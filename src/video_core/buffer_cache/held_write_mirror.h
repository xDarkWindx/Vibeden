// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/draw-path-plan.md 11 (E2a), policy held_write_answer=mirror: a lock-free copy of one answer of
// BufferCache::OnCPUWrite, "this write is held", so the guest thread can give it without buffer_cache.mutex.
//
// Invariant: a bit of `held` is set only if, at the time it was set and until the writer clears it, the page
//   (a) is GPU-modified for the tracker (WordManager: the GPU bit set and the Untracked bit clear, which is what
//       MemoryTracker::IsRegionGpuModified answers),
//   (b) lies inside a registered buffer (ChangeRegister), and
//   (c) is not a known list page of the GpuWrittenRegistry.
// It is conservative: a clear bit asserts nothing, and the caller then takes the lock as before. Buffers are aligned to
// CACHING_PAGESIZE (64 KiB, 4 KiB with YUZU_LEGACY), so a registered 4 KiB page lies wholly inside its buffer and the
// two questions of OnCPUWrite (registered, GPU-modified) hold for any sub-range of the page.
//
// One writer: whoever holds buffer_cache.mutex, in the critical section of the change it mirrors (the tracker's words in
// word_manager.h, ChangeRegister, RegisterGpuWrittenListPages). Readers: the guest threads, relaxed loads, no lock.
// `allowed` (registered pages) and `listed` (list pages, sticky for the session) are the writer's filters; `listed` is
// also read by the guest's recheck after a held answer (CompleteHeldAnswers).
// Not kept at all (no object) with held_write_answer=lock.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "video_core/gpu_written_list.h"
#include "video_core/gpu_written_pages.h"

namespace VideoCommon {

class HeldWriteMirror {
public:
    static constexpr std::uint64_t PageSize = GpuWrittenPages::PageSize;
    static constexpr std::uint64_t PagesPerWord = 64;

    /// The tracker made the pages of `mask` of word `word` (64 pages, aligned like the bitmap) GPU-modified: they count
    /// only if they are registered and not list pages.
    void NoteGpuModified(std::size_t word, std::uint64_t mask) {
        const std::uint64_t eligible = mask & allowed.Word(word) & ~listed.Word(word);
        held.MarkWord(word, eligible);
    }

    /// The tracker no longer reports the pages of `mask` of word `word` as GPU-modified (cleared, or hidden by the
    /// Untracked bit). With held_write_answer=registered, non-list registered pages keep their held bit across GPU
    /// cleanings until unregistered or marked as list pages.
    void NoteNotGpuModified(std::size_t word, std::uint64_t mask) {
        if (!hold_all_registered && mask != 0) {
            held.UnmarkWord(word, mask);
            unmark_epoch.fetch_add(1, std::memory_order_release);
        }
    }

    /// Enable holding all registered non-list pages without waiting for NoteGpuModified (held_write_answer=registered).
    void SetHoldAllRegistered(bool enabled) noexcept {
        hold_all_registered = enabled;
    }

    /// A buffer [address, address + size) was registered: its pages that lie wholly inside become eligible. Bits already
    /// set elsewhere are not touched, and none is set here unless held_write_answer=registered is active (in which case
    /// every non-list registered page becomes held immediately).
    void Registered(std::uint64_t address, std::uint64_t size) {
        const std::uint64_t first = (address + PageSize - 1) & ~(PageSize - 1);
        const std::uint64_t end = (address + size) & ~(PageSize - 1);
        if (size != 0 && end > first) {
            allowed.Mark(first, end - first);
            if (hold_all_registered) {
                MarkAllowedNotListed(first, end - first);
            }
        }
    }

    /// A buffer was unregistered: every page its range touches stops being eligible and loses its bit.
    void Unregistered(std::uint64_t address, std::uint64_t size) {
        allowed.Unmark(address, size);
        held.Unmark(address, size);
        if (size != 0) {
            unmark_epoch.fetch_add(1, std::memory_order_release);
        }
    }

    /// The pages [address, address + size) touches became list pages: never eligible again, and their bit goes now.
    /// The mark is the front's half of the recheck of CompleteHeldAnswers: acq_rel, before the front reads the pages.
    void ListPages(std::uint64_t address, std::uint64_t size) {
        listed.Mark(address, size, std::memory_order_acq_rel);
        has_any_listed.store(true, std::memory_order_release);
        held.Unmark(address, size);
        if (size != 0) {
            unmark_epoch.fetch_add(1, std::memory_order_release);
        }
    }

    [[nodiscard]] std::uint64_t UnmarkEpoch() const noexcept {
        return unmark_epoch.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool HasAnyListed() const noexcept {
        return has_any_listed.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool AnyListed(std::uint64_t address, std::uint64_t size) const noexcept {
        return listed.Any(address, size, std::memory_order_acquire);
    }

    /// Reader, any thread, no lock: true only if EVERY page the range touches has its bit. Empty, wrapping and
    /// out-of-space ranges answer false.
    [[nodiscard]] bool AllHeld(std::uint64_t address, std::uint64_t size) const {
        return held.All(address, size);
    }

    /// The guest's question (HandleRasterizerWrite, held_write_answer=mirror): AllHeld, and on true the range is kept on
    /// this thread for CompleteHeldAnswers after the store. Any thread, no lock.
    [[nodiscard]] bool AnswerHeld(std::uint64_t address, std::uint64_t size) {
        if (!AllHeld(address, size)) {
            return false;
        }
        HeldAnswers& answers = PendingHeldAnswers();
        if (answers.count < HeldAnswers::Slots) {
            answers.ranges[answers.count] = {address, size};
        }
        answers.mirror = this;
        ++answers.count;
        return true;
    }

    /// docs/gpu-produced-data-plan.md 15.68 (LW-B1). A held answer skips OnCPUWrite, so no notice moves the CPU-overwrite
    /// generation; the page can become a list page, and the front take its snapshot, between the answer and the store.
    /// Called after the store on the writing thread: true when a range answered since the last call now touches a list
    /// page (the caller then moves the generation), or when more ranges were answered than kept (conservative).
    /// Exact by a read-modify-write pair on the same word of `listed`: the front's acq_rel Mark (ListPages, before its
    /// snapshot) and this thread's acq_rel fetch_or(0) (AnySynchronized, after the store) are ordered in the word's
    /// modification order. Front first: the RMW here reads the bit, and the generation moves after the store. This
    /// first: the front's RMW reads from this release, so the store happens before the front's snapshot reads the page.
    /// No answer pending: one thread-local read.
    /// When `gate_used` is true, this write executed inside LandingWriteGate::BeginGuestWrite..EndGuestWrite and
    /// BufferCache::RegisterGpuWrittenListPages drained in-flight writes via LandingWriteGate after ListPages(): any write
    /// that started before the drain completed before the snapshot, and any write that started after sees has_any_listed
    /// and listed via acquire loads with zero RMW/MESI bounce on listed.words[].
    [[nodiscard]] static bool CompleteHeldAnswers(bool gate_used = false) {
        HeldAnswers& answers = PendingHeldAnswers();
        if (answers.count == 0) [[likely]] {
            return false;
        }
        bool listed_now = answers.count > HeldAnswers::Slots;
        if (gate_used) [[likely]] {
            if (!listed_now && answers.mirror->has_any_listed.load(std::memory_order_acquire)) [[unlikely]] {
                for (std::uint32_t i = 0; i < answers.count && i < HeldAnswers::Slots && !listed_now; ++i) {
                    listed_now = answers.mirror->listed.Any(answers.ranges[i].address, answers.ranges[i].size,
                                                            std::memory_order_acquire);
                }
            }
        } else {
            for (std::uint32_t i = 0; i < answers.count && i < HeldAnswers::Slots && !listed_now; ++i) {
                listed_now = answers.mirror->listed.AnySynchronized(answers.ranges[i].address, answers.ranges[i].size);
            }
        }
        answers.count = 0;
        answers.mirror = nullptr;
        return listed_now;
    }

    /// For tests: the filters and the bits, word by word.
    [[nodiscard]] std::uint64_t HeldWord(std::size_t index) const {
        return held.Word(index);
    }
    [[nodiscard]] bool IsHeld(std::uint64_t address) const {
        return held.Test(address);
    }
    [[nodiscard]] bool IsAllowed(std::uint64_t address) const {
        return allowed.Test(address);
    }
    [[nodiscard]] bool IsListed(std::uint64_t address) const {
        return listed.Test(address);
    }

    /// A new session, with no reader running.
    void Clear() {
        allowed.Clear();
        listed.Clear();
        held.Clear();
        has_any_listed.store(false, std::memory_order_relaxed);
        unmark_epoch.fetch_add(1, std::memory_order_release);
        hold_all_registered = false;
    }

private:
    void MarkAllowedNotListed(std::uint64_t address, std::uint64_t size) {
        if (size == 0) {
            return;
        }
        const std::uint64_t first = address >> GpuWrittenPages::PageBits;
        if (first >= GpuWrittenPages::Pages) {
            return;
        }
        const std::uint64_t end = address + size - 1;
        const std::uint64_t last =
            end < address ? GpuWrittenPages::Pages - 1
                          : (std::min)(end >> GpuWrittenPages::PageBits, GpuWrittenPages::Pages - 1);
        for (std::uint64_t page = first; page <= last;) {
            const std::uint64_t first_bit = page % 64;
            const std::uint64_t bits = (std::min)(64 - first_bit, last - page + 1);
            const std::uint64_t mask = (bits == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1) << first_bit;
            const std::size_t word = static_cast<std::size_t>(page / 64);
            const std::uint64_t eligible = mask & ~listed.Word(word);
            held.MarkWord(word, eligible);
            page += bits;
        }
    }

    /// The held answers of this thread since its last CompleteHeldAnswers (one per device alias of the written page).
    struct HeldAnswers {
        static constexpr std::uint32_t Slots = 4;
        struct Range {
            std::uint64_t address{};
            std::uint64_t size{};
        };
        std::array<Range, Slots> ranges{};
        std::uint32_t count{}; ///< may pass Slots: the ranges past it are not kept
        HeldWriteMirror* mirror{};
    };
    [[nodiscard]] static HeldAnswers& PendingHeldAnswers() noexcept {
        thread_local HeldAnswers answers;
        return answers;
    }

    GpuWrittenPages allowed;
    GpuWrittenPages listed;
    GpuWrittenPages held;
    alignas(64) std::atomic<bool> has_any_listed{false};
    alignas(64) std::atomic<std::uint64_t> unmark_epoch{1};
    bool hold_all_registered{false};
};

/// What the memory layer runs after the store of a guest CPU write on a rasterizer page (core/memory.cpp): the second
/// bump of a write OnCPUWrite noticed on a list page (15.66), and the recheck of the mirror's held answers (15.68).
inline void CompleteGuestCpuWrite(bool gate_used = false) {
    GpuWrittenList::CompleteCpuOverwrite();
    if (HeldWriteMirror::CompleteHeldAnswers(gate_used)) [[unlikely]] {
        GpuWrittenList::NoteCpuOverwrite();
    }
}

} // namespace VideoCommon

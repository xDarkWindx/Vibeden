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
    /// Untracked bit).
    void NoteNotGpuModified(std::size_t word, std::uint64_t mask) {
        held.UnmarkWord(word, mask);
    }

    /// A buffer [address, address + size) was registered: its pages that lie wholly inside become eligible. Bits already
    /// set elsewhere are not touched, and none is set here: a bit comes only from NoteGpuModified.
    void Registered(std::uint64_t address, std::uint64_t size) {
        const std::uint64_t first = (address + PageSize - 1) & ~(PageSize - 1);
        const std::uint64_t end = (address + size) & ~(PageSize - 1);
        if (size != 0 && end > first) {
            allowed.Mark(first, end - first);
        }
    }

    /// A buffer was unregistered: every page its range touches stops being eligible and loses its bit.
    void Unregistered(std::uint64_t address, std::uint64_t size) {
        allowed.Unmark(address, size);
        held.Unmark(address, size);
    }

    /// The pages [address, address + size) touches became list pages: never eligible again, and their bit goes now.
    /// The mark and the fence after it are the front's half of the recheck of CompleteHeldAnswers, before the front reads
    /// the pages (the argument is there). Rare: once per page that becomes a list page.
    void ListPages(std::uint64_t address, std::uint64_t size) {
        listed.Mark(address, size, std::memory_order_seq_cst);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        held.Unmark(address, size);
        // docs/critical-path-study.md 10.65.1 piece 4: a guest core's clean-page memo of these pages is not used again (a
        // list page always takes the lock). A write that hit the memo just before is rechecked after its store as above.
        SessionCleanMemoGpuEpoch().fetch_add(1, std::memory_order_release);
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
        NoteAnswered(address, size);
        return true;
    }

    /// EXP35 (collect-clean, collect-all): the guest collects a write the mirror did not cover, with no lock. Kept on this
    /// thread exactly as a held answer is, so CompleteHeldAnswers rechecks `listed` after the store (LW-B1): the page can
    /// become a list page between the decision and the store. Any thread, no lock.
    void NoteCollected(std::uint64_t address, std::uint64_t size) {
        NoteAnswered(address, size);
    }

    /// docs/critical-path-study.md 10.65.1 piece 4: a write the clean-page memo of core/memory.cpp held (no rasterizer
    /// question) is kept for the recheck after its store, as NoteCollected keeps it, on `mirror` (the one the memo's page was
    /// collected with). The range is not kept again when it is the last one this thread kept and has not completed yet
    /// (10.66): every store still completes, and the recheck covers every range kept since the last completion.
    static void NoteCollectedBy(HeldWriteMirror& mirror, std::uint64_t address, std::uint64_t size) {
        HeldAnswers& answers = PendingHeldAnswers();
        if (answers.mirror == &mirror && answers.count != 0 && answers.count <= HeldAnswers::Slots &&
            answers.ranges[answers.count - 1].address == address && answers.ranges[answers.count - 1].size == size) {
            return;
        }
        mirror.NoteAnswered(address, size);
    }

    /// The mirror this thread kept an answer on since its last completion (null: none). What the clean-page memo keeps
    /// after the rasterizer answered CoveredClean (NoteCollected ran on this thread).
    [[nodiscard]] static HeldWriteMirror* PendingMirror() noexcept {
        return PendingHeldAnswers().mirror;
    }

    /// EXP35: any page of the range is a list page (relaxed loads; an out-of-space or wrapping range answers true).
    [[nodiscard]] bool AnyListed(std::uint64_t address, std::uint64_t size) const {
        return listed.Any(address, size);
    }

    /// docs/gpu-produced-data-plan.md 15.68 (LW-B1). A held answer skips OnCPUWrite, so no notice moves the CPU-overwrite
    /// generation; the page can become a list page, and the front take its snapshot, between the answer and the store.
    /// Called after the store on the writing thread: true when a range answered since the last call now touches a list
    /// page (the caller then moves the generation), or when more ranges were answered than kept (conservative).
    /// Exact by two seq_cst fences in the single total order S (C++20 [atomics.order] 4; docs/critical-path-study.md
    /// 10.65.1 piece 2): the front does M (the seq_cst Mark of the word in ListPages), then its fence Ff, then reads the
    /// page for its snapshot; this thread does the store, then its fence Fg (one per call, before the loop), then L, the
    /// acquire load of the word. If L reads a value before M, then Fg precedes M in S (4.3), so Fg precedes Ff; then a
    /// snapshot read that missed the store would put Ff before Fg (4.4): impossible, so the snapshot sees the store. If L
    /// reads M's bit (or later), the generation moves after the store, as before. The load writes nothing, so the words
    /// stay shared in the guest cores' caches (the fetch_or(0, acq_rel) it replaced took each line exclusive at every
    /// call). No answer pending: one thread-local read.
    [[nodiscard]] static bool CompleteHeldAnswers() {
        HeldAnswers& answers = PendingHeldAnswers();
        if (answers.count == 0) [[likely]] {
            return false;
        }
        bool listed_now = answers.count > HeldAnswers::Slots;
        // Fg of the argument above: after the store, before every load of `listed`.
        std::atomic_thread_fence(std::memory_order_seq_cst);
        for (std::uint32_t i = 0; i < answers.count && i < HeldAnswers::Slots && !listed_now; ++i) {
            listed_now = answers.mirror->listed.AnyAcquire(answers.ranges[i].address, answers.ranges[i].size);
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
    }

private:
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
    void NoteAnswered(std::uint64_t address, std::uint64_t size) {
        HeldAnswers& answers = PendingHeldAnswers();
        if (answers.count < HeldAnswers::Slots) {
            answers.ranges[answers.count] = {address, size};
        }
        answers.mirror = this;
        ++answers.count;
    }
    [[nodiscard]] static HeldAnswers& PendingHeldAnswers() noexcept {
        thread_local HeldAnswers answers;
        return answers;
    }

    GpuWrittenPages allowed;
    GpuWrittenPages listed;
    GpuWrittenPages held;
};

/// What the memory layer runs after the store of a guest CPU write on a rasterizer page (core/memory.cpp): the second
/// bump of a write OnCPUWrite noticed on a list page (15.66), and the recheck of the mirror's held answers (15.68).
inline void CompleteGuestCpuWrite() {
    GpuWrittenList::CompleteCpuOverwrite();
    if (HeldWriteMirror::CompleteHeldAnswers()) [[unlikely]] {
        GpuWrittenList::NoteCpuOverwrite();
    }
}

} // namespace VideoCommon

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
// `allowed` (registered pages) and `listed` (list pages, sticky for the session) are only the writer's filters.
// Not kept at all (no object) with held_write_answer=lock.

#include <cstddef>
#include <cstdint>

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
    void ListPages(std::uint64_t address, std::uint64_t size) {
        listed.Mark(address, size);
        held.Unmark(address, size);
    }

    /// Reader, any thread, no lock: true only if EVERY page the range touches has its bit. Empty, wrapping and
    /// out-of-space ranges answer false.
    [[nodiscard]] bool AllHeld(std::uint64_t address, std::uint64_t size) const {
        return held.All(address, size);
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
    GpuWrittenPages allowed;
    GpuWrittenPages listed;
    GpuWrittenPages held;
};

} // namespace VideoCommon

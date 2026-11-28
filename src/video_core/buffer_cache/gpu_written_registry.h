// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/gpu-produced-data-plan.md 15.25 (with 15.13, 15.15 and 15.17 where 15.25 does not change them): what the buffer
// cache keeps about the GPU's writes for the consumer of command lists the GPU writes. Owned by the buffer cache, used
// under its lock by the back and, after a full DrainBack, by the front (the exception of AGENTS.md 4).
//
// - The bits (video_core/gpu_written_pages.h, the front's filter) and the provenance (`gpu_written_words`) get what the
//   cache records as written by the GPU, and only that (15.25 item 1): the mark of a written binding (its proven extent
//   or the window of gpu-contract-inventory.md 7.9.22) and the mirror of a copy, as in the reference (Fritchii 4f5c531,
//   MarkWrittenBuffer -> Nx2MarkGpuWritten(device_addr, mark)). Every marked byte was synchronized just before (15.25
//   item 2, PlanNativeStorageUse), so a download never puts bytes older than the CPU's in guest memory.
// - The provenance is sticky for the session against downloads, invalidations and preservations: none of them erases it
//   (15.15 step 1, CL-B2, CL-B9). Only a CPU write the cache applies does, and only on list pages (15.36 with 15.38,
//   which withdraw 15.25 item 6; the reference is Fritchii 4f5c531, Nx2NoteListHostWrite -> Nx2MarkListWords(..., false)):
//   RetireCpuWrite takes out the whole 4-byte words of the applied range, and the entry then reads them from the copy of
//   the submission. Both sets are memoized (idempotent); the provenance's memo is emptied only when a retirement took
//   bytes out, so that a later GPU write of a remembered range adds it again.
// - The reach (15.25 item 3): the whole reach of a written binding, in a second set of bits that only observes the
//   limit the user accepted (GPU bytes past a binding's mark never reach a command list); memoized.
// - The list pages: the pages a positive entry was read from, for the CPU reuse counter (15.13 step 6(iv) with the
//   scope of 15.17: counted only on pages already list pages) and the indicators.
//
// Clear: the buffer cache is built per emulation session; Clear exists for tests and a cache that is reset.

#include <cstdint>
#include <span>
#include <utility>

#include "common/range_sets.h"
#include "common/range_sets.inc"
#include "video_core/gpu_written_list.h"
#include "video_core/gpu_written_pages.h"

namespace VideoCommon {

class GpuWrittenRegistry {
public:
    static constexpr std::size_t MemoSlots = 1024;

    /// What registering the pages of a positive entry found.
    struct ListPages {
        /// Pages that became list pages with this entry.
        std::uint32_t new_pages{};
    };

    /// `reach_`: the observer set of 15.25 item 3 (SessionGpuReachPages).
    GpuWrittenRegistry(GpuWrittenPages& pages_, GpuWrittenPages& reach_) : pages{&pages_}, reach{&reach_} {}

    /// What one NoteWrite did, for the statistics.
    struct Written {
        bool bits_marked{};        ///< false: the memo spared the marking of the bits
        std::uint64_t bit_words{}; ///< words of the bitmap read by the marking
        bool words_added{};        ///< false: the memo spared the Add to the provenance
    };

    /// A GPU write the buffer cache records as GPU-modified: [address, + size), the mark.
    Written NoteWrite(std::uint64_t address, std::uint64_t size) {
        Written written;
        if (!bits_memo.Seen(address, size)) {
            bool set_new = false;
            written.bit_words = pages->Mark(address, size, std::memory_order_relaxed, &set_new);
            written.bits_marked = true;
            if (set_new) {
                // docs/critical-path-study.md 10.65.1 piece 3: a page may have stopped being clean; the clean-page memo
                // of every guest core is not used again for what it remembers. Release: a reader that sees the new
                // value also sees the bit.
                SessionCleanMemoGpuEpoch().fetch_add(1, std::memory_order_release);
            }
        }
        if (!words_memo.Seen(address, size)) {
            gpu_written_words.Add(address, size);
            written.words_added = true;
        }
        return written;
    }

    /// What one NoteReach did, for the statistics (15.27, CL-D10).
    struct Reached {
        bool marked{};         ///< false: the memo spared the marking
        std::uint64_t words{}; ///< words of the bitmap read by the marking
    };

    /// 15.25 item 3: the whole reach of a written binding, only to observe it (never bits nor provenance).
    Reached NoteReach(std::uint64_t address, std::uint64_t size) {
        Reached reached;
        if (!reach_memo.Seen(address, size)) {
            reached.words = reach->Mark(address, size);
            reached.marked = true;
        }
        return reached;
    }

    /// The front, with the back drained: the pages of a positive entry become list pages. Pieces with no device
    /// address are skipped.
    ListPages RegisterListPages(std::span<const GpuWrittenList::Chunk> chunks) {
        ListPages result;
        for (const GpuWrittenList::Chunk& chunk : chunks) {
            if (!chunk.device || chunk.size == 0) {
                continue;
            }
            const std::uint64_t first = *chunk.device & ~(GpuWrittenList::PageSize - 1);
            const std::uint64_t last = (*chunk.device + chunk.size - 1) & ~(GpuWrittenList::PageSize - 1);
            for (std::uint64_t page = first; page <= last; page += GpuWrittenList::PageSize) {
                if (list_pages.Intersects(page, GpuWrittenList::PageSize)) {
                    continue;
                }
                list_pages.Add(page, GpuWrittenList::PageSize);
                ++known_list_pages;
                ++result.new_pages;
            }
        }
        return result;
    }

    /// 15.13 step 6(iv) with the scope of 15.17: whether a CPU write (a notice of OnCPUWrite, applied or held) lands
    /// on bytes the GPU wrote inside a known list page.
    [[nodiscard]] bool CpuWriteOverListWords(std::uint64_t address, std::uint64_t size) const {
        if (list_pages.Empty() || !list_pages.Intersects(address, size)) {
            return false;
        }
        bool hit = false;
        // Clipped to the query by ForEachInRange.
        list_pages.ForEachInRange(address, size, [&](std::uint64_t start, std::uint64_t end) {
            if (!hit && gpu_written_words.Intersects(start, end - start)) {
                hit = true;
            }
        });
        return hit;
    }

    /// Whether [address, + size) meets a list page: what RetireCpuWrite searches. Cheap with no list page (an empty set),
    /// so the cache times only the writes that pass it (15.36, CL-D14).
    [[nodiscard]] bool MeetsListPages(std::uint64_t address, std::uint64_t size) const {
        return !list_pages.Empty() && size != 0 && list_pages.Intersects(address, size);
    }

    /// What one RetireCpuWrite did, for the statistics (15.36, CL-D14).
    struct Retired {
        bool searched{}; ///< the range met a list page: the provenance was searched
        bool removed{};  ///< bytes left the provenance (and the provenance's memo was emptied)
    };

    /// 15.36 with 15.38: a CPU write the buffer cache applies over [address, + size), as the cache applies it (the exact
    /// range of a write OnCPUWrite does not hold; the range CachedWriteMemory receives for a held one, already rounded to
    /// the grain by the collector and joined per page). Inside list pages only, the whole 4-byte words the range covers
    /// leave the provenance (ceil(begin / 4) to floor(end / 4), as the reference): the entry reads them from the copy of
    /// the submission, which may differ from guest memory. A partial word stays: memory holds the GPU's bytes and the
    /// CPU's together. Never for downloads, invalidations or preservations (CL-B9), nor for a held notice before it is
    /// applied. The bits stay (they only filter the front).
    Retired RetireCpuWrite(std::uint64_t address, std::uint64_t size) {
        Retired retired;
        if (!MeetsListPages(address, size)) {
            return retired;
        }
        retired.searched = true;
        constexpr std::uint64_t Word = 4;
        const std::uint64_t end_byte = address + size;
        if (end_byte < address) {
            return retired; // wraps: no device address is that high
        }
        const std::uint64_t begin = (address + Word - 1) & ~(Word - 1);
        const std::uint64_t end = end_byte & ~(Word - 1);
        if (begin >= end) {
            return retired;
        }
        // Clipped to [begin, end) by ForEachInRange; list pages are page-aligned, so the pieces stay word-aligned.
        list_pages.ForEachInRange(begin, end - begin, [&](std::uint64_t start, std::uint64_t stop) {
            if (gpu_written_words.Intersects(start, stop - start)) {
                gpu_written_words.Subtract(start, stop - start);
                retired.removed = true;
            }
        });
        if (retired.removed) {
            words_memo.Clear();
        }
        return retired;
    }

    /// The provenance cutting [address, + size): func(start, end), clipped by ForEachInRange.
    template <typename Func>
    void ForEachGpuWritten(std::uint64_t address, std::uint64_t size, Func&& func) const {
        gpu_written_words.ForEachInRange(address, size, std::forward<Func>(func));
    }

    /// docs/gpu-produced-data-plan.md 15.59 (LW-1): the list pages as runs, func(begin, end), sorted and apart (what the
    /// front's snapshot covers).
    template <typename Func>
    void ForEachListRun(Func&& func) const {
        list_pages.ForEach(std::forward<Func>(func));
    }

    /// docs/draw-path-plan.md 32.42 (LW-2): the pieces of [address, + size) that lie on list pages, func(start, end),
    /// clipped by ForEachInRange (the buffer cache notes a mutation of a list page's content per piece).
    template <typename Func>
    void ForEachListPieceInRange(std::uint64_t address, std::uint64_t size, Func&& func) const {
        if (MeetsListPages(address, size)) {
            list_pages.ForEachInRange(address, size, std::forward<Func>(func));
        }
    }

    [[nodiscard]] bool IsListPage(std::uint64_t address) const {
        return list_pages.Intersects(address & ~(GpuWrittenList::PageSize - 1), GpuWrittenList::PageSize);
    }

    /// The disjoint ranges of the provenance (15.15 step 2, statistics).
    [[nodiscard]] std::size_t ProvenanceIntervals() const {
        return gpu_written_words.IntervalCount();
    }

    /// The pages registered as list pages in this session.
    [[nodiscard]] std::uint64_t KnownListPages() const {
        return known_list_pages;
    }

    void Clear() {
        pages->Clear();
        reach->Clear();
        gpu_written_words.Clear();
        list_pages.Clear();
        bits_memo.Clear();
        words_memo.Clear();
        reach_memo.Clear();
        known_list_pages = 0;
    }

private:
    GpuWrittenPages* pages;
    GpuWrittenPages* reach;
    Common::RangeSet<std::uint64_t> gpu_written_words;
    Common::RangeSet<std::uint64_t> list_pages;
    RangeMemo<MemoSlots> bits_memo;
    RangeMemo<MemoSlots> words_memo;
    RangeMemo<MemoSlots> reach_memo;
    std::uint64_t known_list_pages{};
};

} // namespace VideoCommon

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/gpu-produced-data-plan.md 15.13 steps 2 to 4 and 6, with 15.15 and 15.17: what the buffer cache keeps about the
// GPU's writes for the consumer of command lists the GPU writes (stage 1). Owned by the buffer cache, used under its
// lock by the back and, after a full DrainBack, by the front (the exception of AGENTS.md 4).
//
// - The bits (video_core/gpu_written_pages.h, the front's filter) get the WHOLE reach of a written storage binding, not
//   its window (15.13 step 2), with a memo: the bits are idempotent and a range already marked is not read again.
// - The provenance (`gpu_written_words`, 15.15 step 1): every range the buffer cache records as written by the GPU,
//   from the start of the session, never erased by a download nor by a CPU write. The composition reads memory there.
//   Memoized too (an idempotent Add).
// - The list pages (15.13 step 3): the pages a positive entry was read from. From then on, every write that crosses
//   one applies, ALWAYS (never memoized), the intersection of its whole reach with the page as a GPU write the cache
//   can download (dirty set and tracker, the caller's `apply` callback) and as provenance: the window of
//   gpu-contract-inventory.md 7.9.22 no longer hides list bytes.
// - The ranges past a window (15.13 step 6(i), the fourth limit of 15.15): what a written storage binding reaches past
//   its window, until a page becomes a list page. The first read of a page with such bytes is counted and logged once
//   per page: those bytes come from the copy of the submission in that first read.
// - CPU writes over GPU words on known list pages (15.13 step 6(iv) with the scope of 15.17): counted only on pages
//   already list pages; a write before a page became one is not counted.
//
// Clear: the buffer cache is built per emulation session; Clear exists for tests and a cache that is reset.

#include <algorithm>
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

    /// What registering the pages of a positive entry found (15.13 step 3 and step 6(i)).
    struct ListPages {
        /// Pages that became list pages with this entry.
        std::uint32_t new_pages{};
        /// New list pages that had bytes inside a written storage binding and past its window (the fourth limit).
        std::uint32_t past_window_pages{};
        /// The first of those, for the log line.
        std::uint64_t first_past_window_page{};
    };

    explicit GpuWrittenRegistry(GpuWrittenPages& pages_) : pages{&pages_} {}

    /// What one NoteWrite did, for the statistics.
    struct Written {
        bool bits_marked{};  ///< false: the memo spared the marking of the bits
        std::uint64_t bit_words{}; ///< words of the bitmap read by the marking
        bool words_added{};  ///< false: the memo spared the Add to the provenance
        std::uint32_t list_pieces{}; ///< pieces of list pages applied whole
    };

    /// A GPU write the buffer cache records. [known_address, + known_size) is what it records as written by the GPU
    /// (its dirty set); [whole_address, + whole_size) is the binding's whole reach, equal to the known range for
    /// anything but a written storage binding with a window. `apply(address, size)` records a piece of the whole
    /// reach inside a list page as a GPU write the cache can download (15.13 step 3).
    template <typename Apply>
    Written NoteWrite(std::uint64_t known_address, std::uint64_t known_size, std::uint64_t whole_address,
                      std::uint64_t whole_size, Apply&& apply) {
        Written written;
        if (!bits_memo.Seen(whole_address, whole_size)) {
            written.bit_words = pages->Mark(whole_address, whole_size);
            written.bits_marked = true;
        }
        if (!words_memo.Seen(known_address, known_size)) {
            gpu_written_words.Add(known_address, known_size);
            written.words_added = true;
        }
        NotePastWindow(known_address, known_size, whole_address, whole_size);
        if (list_pages.Empty() || !list_pages.Intersects(whole_address, whole_size)) {
            return written;
        }
        // Common::RangeSet::ForEachInRange clips each range to the query (range_sets.inc).
        list_pages.ForEachInRange(whole_address, whole_size, [&](std::uint64_t start, std::uint64_t end) {
            apply(start, end - start);
            gpu_written_words.Add(start, end - start);
            ++written.list_pieces;
        });
        return written;
    }

    /// The front, with the back drained: the pages of a positive entry become list pages (15.13 step 3). Pieces with
    /// no device address are skipped.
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
                if (past_window.Intersects(page, GpuWrittenList::PageSize)) {
                    if (result.past_window_pages == 0) {
                        result.first_past_window_page = page;
                    }
                    ++result.past_window_pages;
                }
                // From here on the page's writes are applied whole (NoteWrite): what was past the window is not any
                // more, and keeping it would only grow the set.
                past_window.Subtract(page, GpuWrittenList::PageSize);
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

    /// The provenance cutting [address, + size): func(start, end), unclipped.
    template <typename Func>
    void ForEachGpuWritten(std::uint64_t address, std::uint64_t size, Func&& func) const {
        gpu_written_words.ForEachInRange(address, size, std::forward<Func>(func));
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
        gpu_written_words.Clear();
        list_pages.Clear();
        past_window.Clear();
        bits_memo.Clear();
        words_memo.Clear();
        past_memo.Clear();
        known_list_pages = 0;
    }

private:
    /// The bytes of [whole) outside [known), outside the list pages (those are applied whole).
    void NotePastWindow(std::uint64_t known_address, std::uint64_t known_size, std::uint64_t whole_address,
                        std::uint64_t whole_size) {
        const std::uint64_t whole_end = whole_address + whole_size;
        const std::uint64_t known_end = known_address + known_size;
        if (known_address == whole_address && known_end == whole_end) {
            return;
        }
        const auto add = [&](std::uint64_t from, std::uint64_t to) {
            if (from < to && !past_memo.Seen(from, to - from)) {
                past_window.Add(from, to - from);
            }
        };
        add(whole_address, (std::min)(known_address, whole_end));
        add((std::max)(known_end, whole_address), whole_end);
    }

    GpuWrittenPages* pages;
    Common::RangeSet<std::uint64_t> gpu_written_words;
    Common::RangeSet<std::uint64_t> list_pages;
    Common::RangeSet<std::uint64_t> past_window;
    RangeMemo<MemoSlots> bits_memo;
    RangeMemo<MemoSlots> words_memo;
    RangeMemo<MemoSlots> past_memo;
    std::uint64_t known_list_pages{};
};

} // namespace VideoCommon

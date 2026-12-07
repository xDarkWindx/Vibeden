// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <vector>

#include "common/common_types.h"

namespace VideoCommon {

/// Which 64-byte blocks of a buffer a draw or a copy used since the last Reset, one bit per block and one 64-bit word per
/// 4 KiB. Contract (docs/t4-coherence-fix-plan.md, 9.1): a block touched by a non-empty range is marked by Track and is
/// recognised by IsUsed, including ranges that cross 64 B, cross the 4 KiB word, end exactly on an edge, or pass the
/// extent (IsUsed answers true for those). Tracking may be conservative (more blocks), never less. A range of
/// size zero touches nothing. No undefined shift.
class UsageTracker {
    // PAGE_SHIFT is a macro on FreeBSD
    static constexpr size_t BUFFER_BYTES_PER_BITSHIFT = 6;
    static constexpr size_t BUFFER_PAGE_SHIFT = 6 + BUFFER_BYTES_PER_BITSHIFT;
    static constexpr size_t BUFFER_PAGE_BYTES = 1 << BUFFER_PAGE_SHIFT;
public:
    explicit UsageTracker(size_t size) {
        const size_t num_pages = (size >> BUFFER_PAGE_SHIFT) + 1;
        pages.resize(num_pages, 0ULL);
        full.resize((num_pages >> 6) + 1, 0ULL);
    }

    void Reset() noexcept {
        last_offset = (std::numeric_limits<u64>::max)();
        last_size = 0;
        last_offset2 = (std::numeric_limits<u64>::max)();
        last_size2 = 0;
        if (recent_used) {
            recent.fill(NO_RANGE);
            recent_used = false;
        }
        // Clear only the words actually dirtied since the last reset.
        if (dirty_pages_overflow) {
            if (dirty_begin < dirty_end) {
                std::fill(pages.begin() + static_cast<std::ptrdiff_t>(dirty_begin),
                          pages.begin() + static_cast<std::ptrdiff_t>(dirty_end), 0ULL);
            }
            dirty_pages_overflow = false;
        } else if (dirty_page_count != 0) {
            for (u32 i = 0; i < dirty_page_count; ++i) {
                pages[dirty_pages[i]] = 0ULL;
            }
        }
        dirty_page_count = 0;
        dirty_begin = (std::numeric_limits<size_t>::max)();
        dirty_end = 0;
        if (dirty_full_begin < dirty_full_end) {
            std::fill(full.begin() + static_cast<std::ptrdiff_t>(dirty_full_begin),
                      full.begin() + static_cast<std::ptrdiff_t>(dirty_full_end), 0ULL);
            dirty_full_begin = (std::numeric_limits<size_t>::max)();
            dirty_full_end = 0;
        }
        covered_begin = (std::numeric_limits<size_t>::max)();
        covered_end = 0;
    }

    void Track(u64 offset, u64 size) noexcept {
        if (size == 0) {
            return; // touches no block; handled before any `size - 1`
        }
        if ((offset == last_offset && size == last_size) ||
            (offset == last_offset2 && size == last_size2)) [[likely]] {
            return;
        }
        const Blocks blocks = BlocksOf(offset, size);
        // Only the intersection with the pages that exist; none: nothing is touched, dirty_* stay as they are.
        if (pages.empty() || blocks.first_page >= pages.size()) {
            return;
        }
        last_offset2 = last_offset;
        last_size2 = last_size;
        last_offset = offset;
        last_size = size;
        const size_t first = static_cast<size_t>(blocks.first_page);
        const size_t last = static_cast<size_t>((std::min<u64>)(blocks.last_page, pages.size() - 1));
        if (first >= covered_begin && last < covered_end) {
            return;
        }
        const u64 first_mask = FirstMask(blocks);
        const u64 last_mask = LastMask(blocks, last);
        if (first == last) {
            // Single 4 KiB word: direct bitmask update is much cheaper than scanning a recent-range ring.
            const u64 mask = first_mask & last_mask;
            u64& word = pages[first];
            if ((word & mask) != mask) {
                if (word == 0) {
                    MarkDirtyPage(first);
                }
                word |= mask;
            }
            return;
        }
        // Keep the 16-entry O(1) direct-mapped recent-range cache for multi-page bindings (2+ pages).
        if (last != first) {
            const size_t recent_slot =
                static_cast<size_t>(((offset >> 8) ^ (size >> 6) ^ (offset >> 16)) & (recent.size() - 1));
            if (recent_used && recent[recent_slot].offset == offset && recent[recent_slot].size == size) [[likely]] {
                return;
            }
            recent[recent_slot] = Range{offset, size};
            recent_used = true;
        }
        // A mask only on the first and the last word; the words in between are whole and go to the summary, one bit
        // each, so a range of hundreds of MiB costs what its two edges cost plus a few words of `full`.
        u64& first_word = pages[first];
        if ((first_word & first_mask) != first_mask) {
            if (first_word == 0) {
                MarkDirtyPage(first);
            }
            first_word |= first_mask;
        }
        SetFull(first + 1, last);
        u64& last_word = pages[last];
        if ((last_word & last_mask) != last_mask) {
            if (last_word == 0) {
                MarkDirtyPage(last);
            }
            last_word |= last_mask;
        }
    }

    [[nodiscard]] bool IsUsed(u64 offset, u64 size) const noexcept {
        if (size == 0) {
            return false;
        }
        const Blocks blocks = BlocksOf(offset, size);
        if (pages.empty() || blocks.last_page >= pages.size()) {
            return true; // a non-empty range past the extent: unknown counts as in use
        }
        if (dirty_page_count == 0 && !dirty_pages_overflow && dirty_full_begin >= dirty_full_end) {
            return false;
        }
        const size_t first = static_cast<size_t>(blocks.first_page);
        const size_t last = static_cast<size_t>(blocks.last_page);
        const u64 first_mask = FirstMask(blocks);
        const u64 last_mask = LastMask(blocks, last);
        // Only the first word asks the summary. A bit of `full` on a word w comes from a Track whose edges a < w < b
        // wrote a non-empty mask to pages[a]. A query that reaches w either starts after a, and then its first word is
        // one of the whole words of that Track (IsFull answers); or starts on a, and the two suffix masks meet in
        // pages[a]; or starts before a, and the loop over the middle finds pages[a] != 0. Reset clears both together.
        if (first == last) {
            return IsFull(first) || (pages[first] & first_mask & last_mask) != 0;
        }
        if (IsFull(first) || (pages[first] & first_mask) != 0) {
            return true;
        }
        for (size_t page = first + 1; page < last; ++page) {
            if (pages[page] != 0) {
                return true; // the words in between are whole: any bit is a used block of the range
            }
        }
        return (pages[last] & last_mask) != 0;
    }

private:
    struct Blocks {
        u64 first_block;
        u64 last_block;
        u64 first_page;
        u64 last_page;
    };

    void MarkDirtyPage(size_t page) noexcept {
        if (!dirty_pages_overflow) {
            if (dirty_page_count < dirty_pages.size() && page <= (std::numeric_limits<u32>::max)()) {
                dirty_pages[dirty_page_count++] = static_cast<u32>(page);
            } else {
                dirty_pages_overflow = true;
            }
        }
        if (page < dirty_begin) {
            dirty_begin = page;
        }
        if (page + 1 > dirty_end) {
            dirty_end = page + 1;
        }
    }

    /// The blocks of 64 B a non-empty range touches: from the block of its first byte to the block of its last byte
    /// (saturated: `offset + (size - 1)` does not wrap).
    static Blocks BlocksOf(u64 offset, u64 size) noexcept {
        const u64 last_byte = (size - 1) > (std::numeric_limits<u64>::max)() - offset
                                  ? (std::numeric_limits<u64>::max)()
                                  : offset + (size - 1);
        Blocks blocks;
        blocks.first_block = offset >> BUFFER_BYTES_PER_BITSHIFT;
        blocks.last_block = last_byte >> BUFFER_BYTES_PER_BITSHIFT;
        blocks.first_page = blocks.first_block >> 6; // 64 blocks per word
        blocks.last_page = blocks.last_block >> 6;
        return blocks;
    }

    /// The bits of the FIRST word that belong to the range: from the bit of its first block up. The shift is in 0..63.
    static u64 FirstMask(const Blocks& blocks) noexcept {
        return ~u64{0} << static_cast<unsigned>(blocks.first_block & 63);
    }

    /// The bits of the word `page` (the last one of the intersection) that belong to the range: up to the bit of its last
    /// block when `page` is the last word of the range, all of them when the range goes on past `page` (the extent cut it).
    /// `63 - hi` is in 0..63.
    static u64 LastMask(const Blocks& blocks, size_t page) noexcept {
        if (page != blocks.last_page) {
            return ~u64{0};
        }
        return ~u64{0} >> (63 - static_cast<unsigned>(blocks.last_block & 63));
    }

    [[nodiscard]] bool IsFull(size_t word) const noexcept {
        return ((full[word >> 6] >> (word & 63)) & 1) != 0;
    }

    /// Sets bits [begin, end) directly in `full` without watermark checks.
    void SetFullRaw(size_t begin, size_t end) noexcept {
        if (begin >= end) {
            return;
        }
        const size_t first = begin >> 6;
        const size_t last = (end - 1) >> 6;
        if (first < dirty_full_begin) {
            dirty_full_begin = first;
        }
        if (last + 1 > dirty_full_end) {
            dirty_full_end = last + 1;
        }
        const u64 first_mask = ~u64{0} << (begin & 63);
        const u64 last_mask = ~u64{0} >> (63 - ((end - 1) & 63));
        if (first == last) {
            full[first] |= first_mask & last_mask;
            return;
        }
        full[first] |= first_mask;
        std::fill(full.begin() + static_cast<std::ptrdiff_t>(first) + 1,
                  full.begin() + static_cast<std::ptrdiff_t>(last), ~u64{0});
        full[last] |= last_mask;
    }

    /// Marks the words [begin, end) as whole; nothing when begin >= end.
    /// Uses the contiguous [covered_begin, covered_end) watermark to skip redundant memset fills
    /// on repeated large storage-buffer bindings within a frame.
    void SetFull(size_t begin, size_t end) noexcept {
        if (begin >= end) {
            return;
        }
        if (covered_begin < covered_end) {
            if (begin >= covered_begin && end <= covered_end) [[likely]] {
                return;
            }
            if (begin <= covered_end && end >= covered_begin) {
                if (begin < covered_begin) {
                    SetFullRaw(begin, covered_begin);
                    covered_begin = begin;
                }
                if (end > covered_end) {
                    SetFullRaw(covered_end, end);
                    covered_end = end;
                }
                return;
            }
        }
        SetFullRaw(begin, end);
        if (covered_begin >= covered_end || (end - begin) > (covered_end - covered_begin)) {
            covered_begin = begin;
            covered_end = end;
        }
    }

    struct Range {
        u64 offset;
        u64 size;
    };
    static constexpr Range NO_RANGE{(std::numeric_limits<u64>::max)(), 0};

    std::vector<u64> pages;
    /// One bit per word of `pages`: the word is whole (all its 64 blocks in use) without `pages` saying so. A block is
    /// in use when its bit in `pages` is set OR the bit of its word here is set.
    std::vector<u64> full;
    u64 last_offset{(std::numeric_limits<u64>::max)()};
    u64 last_size{};
    u64 last_offset2{(std::numeric_limits<u64>::max)()};
    u64 last_size2{};
    /// Direct-mapped O(1) cache for repeated multi-page storage/vertex bindings.
    std::array<Range, 16> recent = [] {
        std::array<Range, 16> ranges;
        ranges.fill(NO_RANGE);
        return ranges;
    }();
    bool recent_used{};
    /// Sparse list of dirtied `pages` indices so Reset avoids zeroing huge spans between distant draws.
    std::array<u32, 64> dirty_pages{};
    u32 dirty_page_count{};
    bool dirty_pages_overflow{};
    size_t dirty_begin{(std::numeric_limits<size_t>::max)()};
    size_t dirty_end{};
    size_t dirty_full_begin{(std::numeric_limits<size_t>::max)()};
    size_t dirty_full_end{};
    /// Largest contiguous [covered_begin, covered_end) range already marked in `full` since Reset.
    size_t covered_begin{(std::numeric_limits<size_t>::max)()};
    size_t covered_end{};
};

} // namespace VideoCommon

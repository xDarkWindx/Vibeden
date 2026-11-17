// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

// The record of the images discarded without a download (docs/gpu-contract-inventory.md 7.10.16 and 7.10.18, step 2).
//
// When a render target is created by a clear that covers it, the registered images whose guest range lies whole inside
// the new one's are deleted and their bytes are NOT written back to the guest memory. That is a declared mitigation:
// the bytes of the old image that the new layout does not cover keep whatever the guest memory had. This file keeps
// where that happened, so that a later read of those bytes can raise an alarm:
//  - Set: the guest ranges, merged when they touch, never forgotten by age; only an unmap takes a part away.
//  - LosesOldBytes: whether a read touches a byte the old image had and the clear of the new one did not write.
//  - TouchesSorted: the query of the published copy that the readers outside the texture cache use.
//
// Every answer errs towards the alarm, never away from it. Pure on purpose (integers and std containers only):
// tools/clear-cover-harness builds this file alone.
namespace VideoCommon::DiscardedRanges {

/// Bytes of one GOB, the unit of the block-linear layout: 64 bytes wide by 8 rows. A GOB starts at a multiple of this
/// from the image's first byte, and the native tiling only permutes bytes inside one.
inline constexpr std::uint64_t GobBytes = 512;
inline constexpr std::uint64_t GobRowBytes = 64;
inline constexpr std::uint64_t GobRows = 8;
/// The largest block height (log2 of GOB rows per block row) a layout is modeled with.
inline constexpr std::uint32_t MaxBlockHeight = 5;

/// The layout of an image in the guest memory, as far as this file models one.
struct Shape {
    std::uint64_t origin{};       ///< Guest address of the image's first byte: every offset below is from here
    /// Block-linear, 2D, one level, one layer, one sample, no block depth, uncompressed, power-of-two bytes per
    /// texel. Anything else is not modeled, and every touch of it is an alarm.
    bool modeled{};
    std::uint32_t row_bytes{};    ///< Bytes of one row of texels (width times bytes per texel)
    std::uint32_t height{};       ///< Rows of texels
    std::uint32_t gobs_in_x{};    ///< GOB columns of the layout
    std::uint32_t block_height{}; ///< log2 of the GOB rows of a block row, as the swizzle uses it for this image
    // For the log line only.
    std::uint32_t width{};
    std::uint32_t format{};

    bool operator==(const Shape&) const = default;
};

/// Whether the layout can be walked GOB by GOB.
[[nodiscard]] constexpr bool IsModeled(const Shape& shape) {
    // The last test also refuses a layout without GOB columns.
    return shape.modeled && shape.row_bytes != 0 && shape.height != 0 &&
           shape.block_height <= MaxBlockHeight &&
           std::uint64_t{shape.row_bytes} <= std::uint64_t{shape.gobs_in_x} * GobRowBytes;
}

/// The shape to record as the "new" one when nothing proves that the image which took the place of the discarded one
/// wrote all its texels (review Sweep-B1: the superseded target sweep only knows that a newer image of another shape
/// covers the range and was used later; it may have been only read, or drawn in part). Not modeled, so LosesOldBytes
/// answers true for every byte read of the old image: a discard without proof of a full write always alarms. Width
/// and format are kept for the log line.
[[nodiscard]] constexpr Shape UnprovenWrite(const Shape& new_shape) {
    Shape shape{};
    shape.origin = new_shape.origin;
    shape.width = new_shape.width;
    shape.format = new_shape.format;
    return shape;
}

/// The GOB an address falls in, for a modeled shape and an address at or after its origin.
struct Gob {
    std::uint64_t column{}; ///< GOB column
    std::uint64_t row{};    ///< GOB row (8 rows of texels each)
    std::uint64_t end{};    ///< Address one past this GOB
};
[[nodiscard]] constexpr Gob GobAt(const Shape& shape, std::uint64_t address) {
    const std::uint64_t offset = address - shape.origin;
    const std::uint32_t column_shift = 9 + shape.block_height;
    const std::uint64_t block_bytes = std::uint64_t{shape.gobs_in_x} << column_shift;
    const std::uint64_t block_row = offset / block_bytes;
    const std::uint64_t in_block = offset % block_bytes;
    const std::uint64_t row_in_block = (in_block >> 9) & ((std::uint64_t{1} << shape.block_height) - 1);
    return Gob{
        .column = in_block >> column_shift,
        .row = (block_row << shape.block_height) + row_in_block,
        .end = shape.origin + (offset / GobBytes + 1) * GobBytes,
    };
}

/// Whether some byte of [begin, end) may hold a texel byte of `old_shape` that a clear of every texel of `new_shape`
/// does not write. Decided GOB by GOB: a GOB with any texel of the old image counts as the old image's, and only a
/// GOB the new image fills counts as written. A shape that is not modeled answers true for any byte read.
[[nodiscard]] constexpr bool LosesOldBytes(std::uint64_t begin, std::uint64_t end,
                                           const Shape& old_shape, const Shape& new_shape) {
    if (begin >= end) {
        return false;
    }
    if (!IsModeled(old_shape) || !IsModeled(new_shape)) {
        return true;
    }
    // Past the last block row of the old image there is nothing of it: no need to walk a long read to its end.
    const std::uint64_t block_rows =
        (std::uint64_t{old_shape.height} + (GobRows << old_shape.block_height) - 1) /
        (GobRows << old_shape.block_height);
    const std::uint64_t old_end =
        old_shape.origin + block_rows * (std::uint64_t{old_shape.gobs_in_x} << (9 + old_shape.block_height));
    end = (std::min)(end, old_end);
    std::uint64_t address = (std::max)(begin, old_shape.origin);
    while (address < end) {
        const Gob old_gob = GobAt(old_shape, address);
        const bool old_has = old_gob.column * GobRowBytes < old_shape.row_bytes &&
                             old_gob.row * GobRows < old_shape.height;
        std::uint64_t next = old_gob.end;
        bool written = false;
        if (address < new_shape.origin) {
            next = (std::min)(next, new_shape.origin);
        } else {
            const Gob new_gob = GobAt(new_shape, address);
            written = (new_gob.column + 1) * GobRowBytes <= new_shape.row_bytes &&
                      (new_gob.row + 1) * GobRows <= new_shape.height;
            next = (std::min)(next, new_gob.end);
        }
        if (old_has && !written) {
            return true;
        }
        address = next;
    }
    return false;
}

/// One guest range where images were discarded.
struct Interval {
    std::uint64_t begin{};
    std::uint64_t end{};
    Shape old_shape; ///< The image discarded last here
    Shape new_shape; ///< The render target it was discarded for
    /// Discards of other shapes were merged into this range: the two shapes above do not describe all of it, and
    /// every touch is an alarm.
    bool mixed{};

    bool operator==(const Interval&) const = default;
};

/// The ranges, sorted and apart from each other (two that touch are one). Owned by the texture cache.
class Set {
public:
    /// Past this many ranges a discard is refused (the image is kept). An unmap that splits a range may go past it:
    /// nothing recorded is ever dropped to make room.
    static constexpr std::size_t MaxIntervals = 1024;

    /// Records the discard of an image of `old_shape` at [begin, end) for a target of `new_shape`. Ranges that touch
    /// or cross it are merged into one, which keeps these two shapes and is `mixed` if any merged range was or had
    /// other shapes. False, and nothing changes: the range is empty, or the set is full and this would be a new range.
    [[nodiscard]] bool Add(std::uint64_t begin, std::uint64_t end, const Shape& old_shape,
                           const Shape& new_shape) {
        if (begin >= end) {
            return false;
        }
        const auto first = std::ranges::find_if(
            intervals, [begin](const Interval& interval) { return interval.end >= begin; });
        auto last = first;
        Interval merged{begin, end, old_shape, new_shape, false};
        while (last != intervals.end() && last->begin <= end) {
            merged.begin = (std::min)(merged.begin, last->begin);
            merged.end = (std::max)(merged.end, last->end);
            merged.mixed |= last->mixed || last->old_shape != old_shape || last->new_shape != new_shape;
            ++last;
        }
        if (first == last && intervals.size() >= MaxIntervals) {
            return false;
        }
        const auto position = intervals.erase(first, last);
        intervals.insert(position, merged);
        return true;
    }

    /// Forgets [begin, end), which was unmapped. A range it cuts keeps its other part or parts, each with the shapes
    /// (and so the layout origins) of the whole: the start of a part is not the start of an image. True if anything
    /// changed.
    bool Remove(std::uint64_t begin, std::uint64_t end) {
        if (begin >= end) {
            return false;
        }
        bool changed = false;
        std::vector<Interval> kept;
        kept.reserve(intervals.size() + 1);
        for (const Interval& interval : intervals) {
            if (interval.end <= begin || interval.begin >= end) {
                kept.push_back(interval);
                continue;
            }
            changed = true;
            if (interval.begin < begin) {
                Interval left = interval;
                left.end = begin;
                kept.push_back(left);
            }
            if (interval.end > end) {
                Interval right = interval;
                right.begin = end;
                kept.push_back(right);
            }
        }
        if (changed) {
            intervals = std::move(kept);
        }
        return changed;
    }

    /// Calls func(interval) for each range that shares a byte with [begin, end).
    template <typename Func>
    void ForEachTouching(std::uint64_t begin, std::uint64_t end, Func&& func) const {
        if (begin >= end) {
            return;
        }
        auto it = std::ranges::find_if(
            intervals, [begin](const Interval& interval) { return interval.end > begin; });
        for (; it != intervals.end() && it->begin < end; ++it) {
            func(*it);
        }
    }

    [[nodiscard]] bool Empty() const {
        return intervals.empty();
    }
    [[nodiscard]] std::span<const Interval> Intervals() const {
        return intervals;
    }

    /// The ranges alone, sorted, for the copy the readers outside the cache query with TouchesSorted.
    [[nodiscard]] std::vector<std::pair<std::uint64_t, std::uint64_t>> Ranges() const {
        std::vector<std::pair<std::uint64_t, std::uint64_t>> ranges;
        ranges.reserve(intervals.size());
        for (const Interval& interval : intervals) {
            ranges.emplace_back(interval.begin, interval.end);
        }
        return ranges;
    }

private:
    std::vector<Interval> intervals;
};

/// Whether [begin, end) shares a byte with one of `ranges` (sorted by start, apart from each other).
[[nodiscard]] inline bool TouchesSorted(std::span<const std::pair<std::uint64_t, std::uint64_t>> ranges,
                                        std::uint64_t begin, std::uint64_t end) {
    if (begin >= end) {
        return false;
    }
    const auto it = std::ranges::upper_bound(
        ranges, begin, {}, [](const std::pair<std::uint64_t, std::uint64_t>& range) { return range.second; });
    return it != ranges.end() && it->first < end;
}

} // namespace VideoCommon::DiscardedRanges

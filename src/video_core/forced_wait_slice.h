// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// SP-T-M (docs/draw-path-plan.md 32.123 and 32.124, SP-T-D2): the slice a ticket could overlap with a forced fence wait,
// measured without changing anything. After a forced wait of the front ends, the front goes on until its next read of a
// semaphore word (an acquire with a drain, or a poll, on any channel); with a ticket the wait would run during that
// gap. The slice of one wait is the smaller of the wait and the gap, and the work E consumed in the gap is what E would
// have done during the wait. Diagnostic only (EDEN_BACK_THREAD_STATS, medium level of the split group). Pure on purpose:
// tools/clear-cover-harness builds this file. Times are ticks of BackStats::Stamp, E's work is the ticks E spent in the
// entries it finished (a single counter E stores), both read by the front.
namespace VideoCommon::ForcedWaitSlice {

/// Gaps are bucketed by powers of two of microseconds: bucket 0 is under 1 us, bucket n is [2^(n-1), 2^n) us, the last
/// takes everything above.
inline constexpr std::size_t BucketCount = 20;

[[nodiscard]] constexpr std::size_t BucketOf(std::uint64_t gap_us) {
    std::size_t bucket = 0;
    while (gap_us != 0 && bucket + 1 < BucketCount) {
        gap_us >>= 1;
        ++bucket;
    }
    return bucket;
}

/// The upper edge, in us, of a bucket: what a percentile read from the buckets reports (the last bucket has none and
/// reports its lower edge).
[[nodiscard]] constexpr std::uint64_t BucketUpperUs(std::size_t bucket) {
    return bucket + 1 < BucketCount ? (std::uint64_t{1} << bucket) : (std::uint64_t{1} << (BucketCount - 2));
}

/// The upper edge of the bucket that holds the `percent`-th of `total` samples (rounded up), 0 for no samples.
[[nodiscard]] constexpr std::uint64_t PercentileUs(const std::array<std::uint64_t, BucketCount>& buckets,
                                                   std::uint64_t percent) {
    std::uint64_t total = 0;
    for (const std::uint64_t n : buckets) {
        total += n;
    }
    if (total == 0) {
        return 0;
    }
    const std::uint64_t rank = (total * percent + 99) / 100;
    std::uint64_t seen = 0;
    for (std::size_t bucket = 0; bucket < BucketCount; ++bucket) {
        seen += buckets[bucket];
        if (seen >= rank) {
            return BucketUpperUs(bucket);
        }
    }
    return BucketUpperUs(BucketCount - 1);
}

/// What a ticket could overlap: the wait runs while the front goes on, so at most the wait, and at most the gap.
[[nodiscard]] constexpr std::uint64_t SliceTicks(std::uint64_t wait_ticks, std::uint64_t gap_ticks) {
    return wait_ticks < gap_ticks ? wait_ticks : gap_ticks;
}

/// Ticks from `from` to `to`, 0 if the clock reads backwards.
[[nodiscard]] constexpr std::uint64_t Elapsed(std::uint64_t from, std::uint64_t to) {
    return to > from ? to - from : 0;
}

/// The totals of a window (the report takes and zeroes them).
struct Totals {
    std::uint64_t waits{};         ///< forced waits that were closed by a next read
    std::uint64_t open_replaced{}; ///< forced waits whose gap was cut by another forced wait before any read
    std::uint64_t wait_ticks{};
    std::uint64_t gap_ticks{};
    std::uint64_t slice_ticks{};
    std::uint64_t e_ticks{};       ///< E's work in the gaps
    std::uint64_t gap_beyond_wait{}; ///< waits whose gap was longer than the wait (the whole wait would overlap)
    std::array<std::uint64_t, BucketCount> gap_buckets{};
};

/// The open wait and the totals, all relaxed atomics: the front writes them, normally from one thread, but nothing
/// here depends on it (a wait closes once, by exchange).
struct Tracker {
    std::atomic<bool> open{};
    std::atomic<std::uint64_t> wait_ticks{}, end_stamp{}, e_at_end{};
    std::atomic<std::uint64_t> waits{}, open_replaced{}, total_wait{}, total_gap{}, total_slice{}, total_e{},
        beyond{};
    std::array<std::atomic<std::uint64_t>, BucketCount> buckets{};

    /// A forced wait of `wait_ticks` ended at `end` (after its own read of the word); `e_now` is E's work counter then.
    void OnForcedWaitEnd(std::uint64_t wait, std::uint64_t end, std::uint64_t e_now) {
        wait_ticks.store(wait, std::memory_order_relaxed);
        end_stamp.store(end, std::memory_order_relaxed);
        e_at_end.store(e_now, std::memory_order_relaxed);
        if (open.exchange(true, std::memory_order_acq_rel)) {
            open_replaced.fetch_add(1, std::memory_order_relaxed);
        }
    }

    /// The front is about to read a semaphore word. `ticks_per_us` converts the gap for the buckets.
    void OnWordRead(std::uint64_t now, std::uint64_t e_now, double ticks_per_us) {
        if (!open.exchange(false, std::memory_order_acq_rel)) {
            return;
        }
        const std::uint64_t wait = wait_ticks.load(std::memory_order_relaxed);
        const std::uint64_t gap = Elapsed(end_stamp.load(std::memory_order_relaxed), now);
        waits.fetch_add(1, std::memory_order_relaxed);
        total_wait.fetch_add(wait, std::memory_order_relaxed);
        total_gap.fetch_add(gap, std::memory_order_relaxed);
        total_slice.fetch_add(SliceTicks(wait, gap), std::memory_order_relaxed);
        total_e.fetch_add(Elapsed(e_at_end.load(std::memory_order_relaxed), e_now), std::memory_order_relaxed);
        if (gap >= wait) {
            beyond.fetch_add(1, std::memory_order_relaxed);
        }
        const std::uint64_t gap_us = ticks_per_us > 0.0 ? static_cast<std::uint64_t>(static_cast<double>(gap) / ticks_per_us) : 0;
        buckets[BucketOf(gap_us)].fetch_add(1, std::memory_order_relaxed);
    }

    /// Takes the totals of the window and zeroes them (the open wait is kept: its gap belongs to the next window).
    [[nodiscard]] Totals Take() {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Totals totals;
        totals.waits = take(waits);
        totals.open_replaced = take(open_replaced);
        totals.wait_ticks = take(total_wait);
        totals.gap_ticks = take(total_gap);
        totals.slice_ticks = take(total_slice);
        totals.e_ticks = take(total_e);
        totals.gap_beyond_wait = take(beyond);
        for (std::size_t bucket = 0; bucket < BucketCount; ++bucket) {
            totals.gap_buckets[bucket] = take(buckets[bucket]);
        }
        return totals;
    }
};

} // namespace VideoCommon::ForcedWaitSlice

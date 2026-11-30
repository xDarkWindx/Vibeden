// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// The pure parts of the forced fence wait statistics. SP-T-M (draw-path-plan.md 32.123) used to be here and was removed
// (32.134): what stays is NAF-M (32.131, the Tail below) and the helpers it shares (buckets, percentile, Elapsed). The
// name of the file and of the namespace is the old one, kept so that the removal touches nothing of NAF-M. Pure on
// purpose: tools/clear-cover-harness builds this file. Times are ticks of BackStats::Stamp.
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

/// Ticks from `from` to `to`, 0 if the clock reads backwards.
[[nodiscard]] constexpr std::uint64_t Elapsed(std::uint64_t from, std::uint64_t to) {
    return to > from ? to - from : 0;
}

// NAF-M (docs/draw-path-plan.md 32.131): the forced wait of the front is the marker fence SignalFence(func, true) of
// FenceManager::WaitPendingFences. Its wait is the fences queued ahead of it plus what the marker adds by closing a new
// batch at the end of the queue. Per forced wait, stamps of the same clock: the front's start and end of the wait, when
// the marker was queued (`queued`, after SignalFence returned), when the fence thread finished the fence before it
// (`prev_finished`, 0 if none yet) and when it ran the marker's operation (`done`).
struct Tail {
    std::uint64_t start{};
    std::uint64_t queued{};
    std::uint64_t prev_finished{};
    std::uint64_t done{};
    std::uint64_t end{};
    bool stubbed{}; ///< the marker's fence was a stub (no backend fence: it follows the one before it at once)
};

/// What a Tail says, in ticks. `emission` is the front's time up to the marker queued (the coalesced fence, the flush of
/// commands). `ahead` is how long the marker waited for the fences before it: from queued to the previous fence finished,
/// 0 when that finished earlier. `tail` is what is left up to the marker's operation: the part of the wait that exists
/// only because the marker closes a new batch at the end of the queue. `rest` is the front's wake after the operation.
struct TailSplit {
    std::uint64_t total{};
    std::uint64_t emission{};
    std::uint64_t ahead{};
    std::uint64_t tail{};
    std::uint64_t rest{};
    bool queue_empty{}; ///< nothing was ahead of the marker when it was queued (the previous fence had finished)
};

[[nodiscard]] constexpr TailSplit SplitTail(const Tail& tail) {
    TailSplit split;
    split.total = Elapsed(tail.start, tail.end);
    split.emission = Elapsed(tail.start, tail.queued);
    const std::uint64_t ahead_until = tail.prev_finished > tail.queued ? tail.prev_finished : tail.queued;
    split.ahead = Elapsed(tail.queued, ahead_until);
    split.tail = Elapsed(ahead_until, tail.done);
    split.rest = Elapsed(tail.done, tail.end);
    split.queue_empty = tail.prev_finished <= tail.queued;
    return split;
}

/// The totals of a window of forced waits (the report takes and zeroes them); the front writes them.
struct TailTotals {
    std::atomic<std::uint64_t> waits{}, stubs{}, queue_empty{}, total{}, emission{}, ahead{}, tail{}, rest{};
    std::array<std::atomic<std::uint64_t>, BucketCount> tail_buckets{};

    void Note(const Tail& tail_stamps, double ticks_per_us) {
        const TailSplit split = SplitTail(tail_stamps);
        waits.fetch_add(1, std::memory_order_relaxed);
        stubs.fetch_add(tail_stamps.stubbed ? 1 : 0, std::memory_order_relaxed);
        queue_empty.fetch_add(split.queue_empty ? 1 : 0, std::memory_order_relaxed);
        total.fetch_add(split.total, std::memory_order_relaxed);
        emission.fetch_add(split.emission, std::memory_order_relaxed);
        ahead.fetch_add(split.ahead, std::memory_order_relaxed);
        tail.fetch_add(split.tail, std::memory_order_relaxed);
        rest.fetch_add(split.rest, std::memory_order_relaxed);
        const std::uint64_t tail_us =
            ticks_per_us > 0.0 ? static_cast<std::uint64_t>(static_cast<double>(split.tail) / ticks_per_us) : 0;
        tail_buckets[BucketOf(tail_us)].fetch_add(1, std::memory_order_relaxed);
    }

    struct Taken {
        std::uint64_t waits{}, stubs{}, queue_empty{}, total{}, emission{}, ahead{}, tail{}, rest{};
        std::array<std::uint64_t, BucketCount> tail_buckets{};
    };

    [[nodiscard]] Taken Take() {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Taken taken;
        taken.waits = take(waits);
        taken.stubs = take(stubs);
        taken.queue_empty = take(queue_empty);
        taken.total = take(total);
        taken.emission = take(emission);
        taken.ahead = take(ahead);
        taken.tail = take(tail);
        taken.rest = take(rest);
        for (std::size_t bucket = 0; bucket < BucketCount; ++bucket) {
            taken.tail_buckets[bucket] = take(tail_buckets[bucket]);
        }
        return taken;
    }
};

} // namespace VideoCommon::ForcedWaitSlice

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// NAF-M (docs/draw-path-plan.md 32.131): the split of a forced fence wait and the buckets it shares, against the real
// video_core/forced_wait_slice.h (SP-T-M, which was also here, was removed: 32.134). The hook in the fence manager and
// the report line are read in the review.

#include <catch2/catch_test_macros.hpp>
#include "video_core/forced_wait_slice.h"

namespace {
using namespace VideoCommon::ForcedWaitSlice;
}

TEST_CASE("forced wait slice: the gap buckets and the p95 read the upper edge", "[forced-wait-slice]") {
    REQUIRE(BucketOf(0) == 0);
    REQUIRE(BucketOf(1) == 1);
    REQUIRE(BucketOf(2) == 2);
    REQUIRE(BucketOf(3) == 2);
    REQUIRE(BucketOf(4) == 3);
    REQUIRE(BucketOf(1000) == 10);
    REQUIRE(BucketOf(~std::uint64_t{0}) == BucketCount - 1);
    std::array<std::uint64_t, BucketCount> buckets{};
    REQUIRE(PercentileUs(buckets, 95) == 0);
    buckets[3] = 94; // 4..7 us
    buckets[8] = 6;  // 128..255 us
    REQUIRE(PercentileUs(buckets, 50) == BucketUpperUs(3));
    REQUIRE(PercentileUs(buckets, 94) == BucketUpperUs(3));
    REQUIRE(PercentileUs(buckets, 95) == BucketUpperUs(8));
    REQUIRE(PercentileUs(buckets, 100) == BucketUpperUs(8));
}

TEST_CASE("forced wait slice: the tail is bucketed in microseconds by the clock rate", "[forced-wait-slice]") {
    TailTotals totals;
    // A tail of 3000 ticks at 1000 ticks/us is 3 us.
    totals.Note({.start = 0, .queued = 0, .prev_finished = 0, .done = 3000, .end = 3000}, 1000.0);
    const auto taken = totals.Take();
    REQUIRE(taken.tail_buckets[BucketOf(3)] == 1);
}

TEST_CASE("forced wait slice: the percentile rank rounds up", "[forced-wait-slice]") {
    std::array<std::uint64_t, BucketCount> buckets{};
    buckets[3] = 95;
    buckets[8] = 6; // 101 samples: the 95th percent is the 96th sample, in bucket 8
    REQUIRE(PercentileUs(buckets, 95) == BucketUpperUs(8));
}

TEST_CASE("forced wait slice: NAF-M splits a wait into emission, fences ahead, tail and wake", "[forced-wait-slice]") {
    // start 0, queued 100, the fence before the marker finished at 600, the marker's operation ran at 900, wake at 950.
    const TailSplit split = SplitTail({.start = 0, .queued = 100, .prev_finished = 600, .done = 900, .end = 950});
    REQUIRE(split.total == 950);
    REQUIRE(split.emission == 100);
    REQUIRE(split.ahead == 500);
    REQUIRE(split.tail == 300);
    REQUIRE(split.rest == 50);
    REQUIRE_FALSE(split.queue_empty);
    // The parts add up to the total.
    REQUIRE(split.emission + split.ahead + split.tail + split.rest == split.total);
}

TEST_CASE("forced wait slice: NAF-M with nothing ahead, the whole wait after the marker is queued is the tail", "[forced-wait-slice]") {
    // The previous fence finished before the marker was queued (or none ran yet).
    const TailSplit finished = SplitTail({.start = 0, .queued = 100, .prev_finished = 40, .done = 700, .end = 710});
    REQUIRE(finished.queue_empty);
    REQUIRE(finished.ahead == 0);
    REQUIRE(finished.tail == 600);
    const TailSplit none = SplitTail({.start = 0, .queued = 100, .prev_finished = 0, .done = 700, .end = 710});
    REQUIRE(none.queue_empty);
    REQUIRE(none.ahead == 0);
    REQUIRE(none.tail == 600);
    // Finished exactly when the marker was queued: nothing ahead either.
    REQUIRE(SplitTail({.start = 0, .queued = 100, .prev_finished = 100, .done = 300, .end = 300}).queue_empty);
}

TEST_CASE("forced wait slice: NAF-M clock skew does not wrap any part", "[forced-wait-slice]") {
    // The marker's operation read a stamp before the previous fence's (unserialized clock): no negative part.
    const TailSplit split = SplitTail({.start = 10, .queued = 20, .prev_finished = 500, .done = 490, .end = 480});
    REQUIRE(split.tail == 0);
    REQUIRE(split.rest == 0);
    REQUIRE(split.ahead == 480);
}

TEST_CASE("forced wait slice: NAF-M totals count real and stub markers and the empty queue", "[forced-wait-slice]") {
    TailTotals totals;
    totals.Note({.start = 0, .queued = 10, .prev_finished = 50, .done = 80, .end = 90, .stubbed = false}, 1.0);
    totals.Note({.start = 0, .queued = 10, .prev_finished = 0, .done = 30, .end = 30, .stubbed = true}, 1.0);
    const auto taken = totals.Take();
    REQUIRE(taken.waits == 2);
    REQUIRE(taken.stubs == 1);
    REQUIRE(taken.queue_empty == 1);
    REQUIRE(taken.total == 120);
    REQUIRE(taken.emission == 20);
    REQUIRE(taken.ahead == 40);
    REQUIRE(taken.tail == 30 + 20);
    REQUIRE(BucketOf(30) == BucketOf(20)); // both tails (30 and 20 us) fall in the 16 to 31 us bucket
    REQUIRE(taken.tail_buckets[BucketOf(30)] == 2);
    const auto again = totals.Take();
    REQUIRE(again.waits == 0);
    REQUIRE(again.tail == 0);
    REQUIRE(again.total == 0);
    REQUIRE(again.ahead == 0);
}

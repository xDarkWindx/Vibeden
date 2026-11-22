// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// SP-T-M (docs/draw-path-plan.md 32.123): the slice between a forced fence wait and the front's next word read, against
// the real video_core/forced_wait_slice.h. The hooks in the puller and in BackLoop, and the report line, are read in the
// review.

#include <catch2/catch_test_macros.hpp>
#include "video_core/forced_wait_slice.h"

namespace {
using namespace VideoCommon::ForcedWaitSlice;
}

TEST_CASE("forced wait slice: the slice is the smaller of the wait and the gap", "[forced-wait-slice]") {
    REQUIRE(SliceTicks(700, 300) == 300);
    REQUIRE(SliceTicks(300, 700) == 300);
    REQUIRE(SliceTicks(500, 500) == 500);
    REQUIRE(SliceTicks(0, 500) == 0);
    REQUIRE(Elapsed(10, 25) == 15);
    REQUIRE(Elapsed(25, 10) == 0);
}

TEST_CASE("forced wait slice: a wait closes once, at the next word read, with the E work in the gap", "[forced-wait-slice]") {
    Tracker tracker;
    tracker.OnForcedWaitEnd(/*wait*/ 690, /*end*/ 1000, /*e_now*/ 5000);
    tracker.OnWordRead(/*now*/ 1300, /*e_now*/ 5120, 1.0); // gap 300, E consumed 120
    tracker.OnWordRead(1400, 5200, 1.0);                   // nothing open: nothing counted
    const Totals totals = tracker.Take();
    REQUIRE(totals.waits == 1);
    REQUIRE(totals.wait_ticks == 690);
    REQUIRE(totals.gap_ticks == 300);
    REQUIRE(totals.slice_ticks == 300);
    REQUIRE(totals.e_ticks == 120);
    REQUIRE(totals.gap_beyond_wait == 0);
    REQUIRE(totals.open_replaced == 0);
}

TEST_CASE("forced wait slice: a read with no wait open counts nothing", "[forced-wait-slice]") {
    Tracker tracker;
    tracker.OnWordRead(100, 100, 1.0);
    const Totals totals = tracker.Take();
    REQUIRE(totals.waits == 0);
    REQUIRE(totals.gap_ticks == 0);
}

TEST_CASE("forced wait slice: a gap longer than the wait overlaps the whole wait", "[forced-wait-slice]") {
    Tracker tracker;
    tracker.OnForcedWaitEnd(200, 0, 0);
    tracker.OnWordRead(900, 0, 1.0);
    const Totals totals = tracker.Take();
    REQUIRE(totals.slice_ticks == 200);
    REQUIRE(totals.gap_beyond_wait == 1);
}

TEST_CASE("forced wait slice: a second wait before any read replaces the first and is counted", "[forced-wait-slice]") {
    Tracker tracker;
    tracker.OnForcedWaitEnd(100, 1000, 10);
    tracker.OnForcedWaitEnd(200, 1500, 40); // cut the first gap short
    tracker.OnWordRead(1600, 70, 1.0);
    const Totals totals = tracker.Take();
    REQUIRE(totals.open_replaced == 1);
    REQUIRE(totals.waits == 1);
    REQUIRE(totals.wait_ticks == 200);
    REQUIRE(totals.gap_ticks == 100); // from the second wait's end
    REQUIRE(totals.e_ticks == 30);
}

TEST_CASE("forced wait slice: Take zeroes the window but keeps the open wait", "[forced-wait-slice]") {
    Tracker tracker;
    tracker.OnForcedWaitEnd(100, 0, 0);
    (void)tracker.Take();
    tracker.OnWordRead(50, 0, 1.0);
    const Totals totals = tracker.Take();
    REQUIRE(totals.waits == 1);
    REQUIRE(totals.gap_ticks == 50);
    REQUIRE(tracker.Take().waits == 0);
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

TEST_CASE("forced wait slice: the gap is bucketed in microseconds by the clock rate", "[forced-wait-slice]") {
    Tracker tracker;
    tracker.OnForcedWaitEnd(10, 0, 0);
    tracker.OnWordRead(3000, 0, 1000.0); // 3000 ticks at 1000 ticks/us = 3 us
    const Totals totals = tracker.Take();
    REQUIRE(totals.gap_buckets[BucketOf(3)] == 1);
}

TEST_CASE("forced wait slice: a gap equal to the wait still overlaps the whole wait", "[forced-wait-slice]") {
    Tracker tracker;
    tracker.OnForcedWaitEnd(300, 0, 0);
    tracker.OnWordRead(300, 0, 1.0);
    const Totals totals = tracker.Take();
    REQUIRE(totals.gap_beyond_wait == 1);
    REQUIRE(totals.slice_ticks == 300);
}

TEST_CASE("forced wait slice: the totals of one window do not carry into the next", "[forced-wait-slice]") {
    Tracker tracker;
    tracker.OnForcedWaitEnd(100, 0, 0);
    tracker.OnWordRead(40, 7, 1.0);
    const Totals first = tracker.Take();
    REQUIRE(first.wait_ticks == 100);
    tracker.OnForcedWaitEnd(30, 1000, 7);
    tracker.OnWordRead(1010, 9, 1.0);
    const Totals second = tracker.Take();
    REQUIRE(second.waits == 1);
    REQUIRE(second.wait_ticks == 30);
    REQUIRE(second.gap_ticks == 10);
    REQUIRE(second.slice_ticks == 10);
    REQUIRE(second.e_ticks == 2);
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

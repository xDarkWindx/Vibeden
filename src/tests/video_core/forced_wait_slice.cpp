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

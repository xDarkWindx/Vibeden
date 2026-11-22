// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// VM-0 (docs/gpu-contract-inventory.md 7.10.38): the class and the age of a live image, against the real
// video_core/texture_cache/video_memory_census.h. The walk over the slots (TextureCache::MaybeRunVideoMemoryCensus) is
// read in the review.

#include <catch2/catch_test_macros.hpp>
#include "video_core/texture_cache/video_memory_census.h"

namespace {
using namespace VideoCommon::VideoMemoryCensus;
}

TEST_CASE("VM-0: every flag picks its own class", "[video-memory-census]") {
    // (costly_load, downloadable, bad_overlap)
    REQUIRE(Classify(true, false, false) == Class::CostlyLoad);
    REQUIRE(Classify(false, true, false) == Class::NeedsDownload);
    REQUIRE(Classify(false, false, true) == Class::BadOverlap);
    REQUIRE(Classify(false, false, false) == Class::Other);
}

TEST_CASE("VM-0: an image with several properties takes the first class", "[video-memory-census]") {
    // CostlyLoad beats everything: the collector spares it below the critical memory whatever else it is.
    REQUIRE(Classify(true, true, true) == Class::CostlyLoad);
    REQUIRE(Classify(true, true, false) == Class::CostlyLoad);
    REQUIRE(Classify(true, false, true) == Class::CostlyLoad);
    // A bad overlap is deleted without a download, so it is not NeedsDownload even when downloadable.
    REQUIRE(Classify(false, true, true) == Class::BadOverlap);
}

TEST_CASE("VM-0: age buckets and their edges", "[video-memory-census]") {
    REQUIRE(AgeOf(1000, 1000) == Age::Recent);
    REQUIRE(AgeOf(1000, 950) == Age::Recent); // 50 frames idle
    REQUIRE(AgeOf(1000, 949) == Age::Middle); // 51
    REQUIRE(AgeOf(1000, 400) == Age::Middle); // 600
    REQUIRE(AgeOf(1000, 399) == Age::Old);    // 601
    REQUIRE(AgeOf(1000, 0) == Age::Old);
    // A tick ahead of the clock is as recent as now, and nothing wraps around.
    REQUIRE(AgeOf(10, 20) == Age::Recent);
    REQUIRE(AgeOf(0, ~std::uint64_t{0}) == Age::Recent);
}

TEST_CASE("VM-0: the census sums images and bytes in the cell of class and age", "[video-memory-census]") {
    Census census;
    census.Add(Class::CostlyLoad, Age::Old, 100);
    census.Add(Class::CostlyLoad, Age::Old, 50);
    census.Add(Class::BadOverlap, Age::Recent, 7);
    census.Add(Class::Other, Age::Middle, 3);
    REQUIRE(census.images[0][2] == 2);
    REQUIRE(census.bytes[0][2] == 150);
    REQUIRE(census.images[2][0] == 1);
    REQUIRE(census.bytes[2][0] == 7);
    REQUIRE(census.images[3][1] == 1);
    REQUIRE(census.bytes[3][1] == 3);
    REQUIRE(census.images[1][0] == 0);
    REQUIRE(census.bytes[1][2] == 0);
}

TEST_CASE("VM-0-D3: the first window has no sample, then the one asked for is new", "[video-memory-census]") {
    // Nothing was ever published; the first report expects the sample of the request the drain made (1).
    REQUIRE(Judge(0, 0, 1) == SampleState::Absent);
    // A frame took request 1: the second report finds it new.
    REQUIRE(Judge(1, 1, 1) == SampleState::New);
    // The second report asked for 2 and a frame took it: new again.
    REQUIRE(Judge(2, 2, 2) == SampleState::New);
}

TEST_CASE("VM-0-D3: with no frame since the request the old sample is called reused, never new", "[video-memory-census]") {
    // Low FPS or a stalled cache thread: request 3 was made, the last sample published is 2.
    REQUIRE(Judge(2, 2, 3) == SampleState::Reused);
    REQUIRE(Judge(1, 1, 5) == SampleState::Reused);
    // A sample being written is not read: the begin number is ahead of the end number.
    REQUIRE(Judge(3, 2, 3) == SampleState::InProgress);
    REQUIRE(Judge(1, 0, 1) == SampleState::InProgress);
}

TEST_CASE("VM-0-D3: the change of a total is signed and does not wrap", "[video-memory-census]") {
    REQUIRE(Change(100, 160) == 60);
    REQUIRE(Change(160, 100) == -60);
    REQUIRE(Change(7, 7) == 0);
}

TEST_CASE("VM-0-D3: a stable census under a growing collector total explains nothing", "[video-memory-census]") {
    // The estimate of the images is stable while the driver's heaps grow (7.10.40): 0% of 5300 MiB.
    REQUIRE(ExplainedPercent(Change(4000, 4000), Change(5400, 10700)) == 0);
    // A census that grows by half of what the collector grows explains 50%.
    REQUIRE(ExplainedPercent(2650, 5300) == 50);
    // The census may shrink while the collector grows.
    REQUIRE(ExplainedPercent(-100, 500) == -20);
    // The collector total did not grow: nothing to explain.
    REQUIRE(ExplainedPercent(10, 0) == -1);
    REQUIRE(ExplainedPercent(10, -5) == -1);
}

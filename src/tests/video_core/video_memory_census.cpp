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
    REQUIRE(Judge(true, 0, 1) == SampleState::Absent);
    // A frame took request 1: the second report finds it new.
    REQUIRE(Judge(true, 1, 1) == SampleState::New);
    REQUIRE(Judge(true, 2, 2) == SampleState::New);
}

TEST_CASE("VM-0-D3: with no frame since the request the old sample is called reused, never new", "[video-memory-census]") {
    // Low FPS or a stalled cache thread: request 3 was made, the last sample published is 2.
    REQUIRE(Judge(true, 2, 3) == SampleState::Reused);
    REQUIRE(Judge(true, 1, 5) == SampleState::Reused);
    // A sample that could not be read coherently is not read at all, whatever its number.
    REQUIRE(Judge(false, 3, 3) == SampleState::InProgress);
    REQUIRE(Judge(false, 0, 1) == SampleState::InProgress);
}

TEST_CASE("VM-0-D3: the change of a total is signed and does not wrap", "[video-memory-census]") {
    REQUIRE(Change(100, 160) == 60);
    REQUIRE(Change(160, 100) == -60);
    REQUIRE(Change(7, 7) == 0);
}

TEST_CASE("VM-0-D3: a stable census under a growing collector total explains nothing", "[video-memory-census]") {
    // The estimate of the images is stable while the driver's heaps grow (7.10.40): 0% of 5300 MiB.
    REQUIRE(ExplainedPercent(Change(4000, 4000), Change(5400, 10700)) == 0);
    REQUIRE(ExplainedPercent(2650, 5300) == 50);
}

TEST_CASE("VM-0-D5: a falling census under a growing total explains 0%, not a negative share and not nothing",
          "[video-memory-census]") {
    // Heap +50 MiB, census -10 MiB: there is growth to explain and the census explains none of it (7.10.44).
    const auto explained = ExplainedPercent(Change(110, 100), Change(1000, 1050));
    REQUIRE(explained.has_value());
    REQUIRE(*explained == 0);
    // A growing census is still a share, and the held numerator does not touch it.
    REQUIRE(ExplainedPercent(25, 50) == 50);
}

TEST_CASE("VM-0-D4: whether there is growth to explain follows the total, not the census", "[video-memory-census]") {
    REQUIRE_FALSE(ExplainedPercent(10, 0).has_value());
    REQUIRE_FALSE(ExplainedPercent(10, -5).has_value());
    REQUIRE_FALSE(ExplainedPercent(-10, -5).has_value());
    REQUIRE(ExplainedPercent(-10, 1).has_value());
}

namespace {
Sample MakeSample(std::uint64_t generation) {
    // Every field carries the generation, so a mix of two generations shows in the copy.
    Sample sample;
    sample.request = generation;
    sample.stamp = generation * 10;
    sample.pass_ticks = generation * 11;
    sample.passes = generation * 12;
    sample.scaled_bytes = generation * 13;
    sample.collector_total = generation * 14;
    sample.collector_from_driver = (generation & 1) != 0;
    for (std::size_t cell = 0; cell < sample.images.size(); ++cell) {
        sample.images[cell] = generation * 100 + cell;
        sample.bytes[cell] = generation * 1000 + cell;
    }
    return sample;
}

bool SameGeneration(const Sample& sample, std::uint64_t generation) {
    const Sample expected = MakeSample(generation);
    return sample.request == expected.request && sample.stamp == expected.stamp &&
           sample.pass_ticks == expected.pass_ticks && sample.passes == expected.passes &&
           sample.scaled_bytes == expected.scaled_bytes && sample.collector_total == expected.collector_total &&
           sample.collector_from_driver == expected.collector_from_driver && sample.images == expected.images &&
           sample.bytes == expected.bytes;
}
} // namespace

TEST_CASE("VM-0-D4: a sample that is read has every field of one generation", "[video-memory-census]") {
    SampleBox box;
    Sample out;
    box.Publish(MakeSample(1));
    REQUIRE(box.Read(out));
    REQUIRE(SameGeneration(out, 1));
    box.Publish(MakeSample(2));
    REQUIRE(box.Read(out));
    REQUIRE(SameGeneration(out, 2));
}

TEST_CASE("VM-0-D4: a generation change during the copy makes the reader copy again", "[video-memory-census]") {
    SampleBox box;
    box.Publish(MakeSample(1));
    Sample out;
    int copies = 0;
    // The frame publishes generation 2 right after the reader's first copy: that copy is thrown away.
    REQUIRE(box.Read(out, [&] {
        if (++copies == 1) {
            box.Publish(MakeSample(2));
        }
    }));
    REQUIRE(copies == 2);
    REQUIRE(SameGeneration(out, 2));
}

TEST_CASE("VM-0-D4: a sample that keeps changing is not read", "[video-memory-census]") {
    SampleBox box;
    box.Publish(MakeSample(1));
    Sample out = MakeSample(99);
    std::uint64_t generation = 1;
    REQUIRE_FALSE(box.Read(out, [&] { box.Publish(MakeSample(++generation)); }, 3));
    // A failed read leaves the caller's copy alone: nothing of a torn sample is handed over.
    REQUIRE(SameGeneration(out, 99));
}

TEST_CASE("VM-0-D4: a sample completed between the request and the report's read is read whole", "[video-memory-census]") {
    SampleBox box;
    // The report asked for request 2 while sample 1 was the last; the frame publishes 2 before the report reads.
    box.Publish(MakeSample(1));
    box.Publish(MakeSample(2));
    Sample out;
    REQUIRE(box.Read(out));
    REQUIRE(Judge(true, out.request, 2) == SampleState::New);
    REQUIRE(SameGeneration(out, 2));
}

TEST_CASE("VM-0-D4: a reset box reads as absent", "[video-memory-census]") {
    SampleBox box;
    box.Publish(MakeSample(5));
    box.Reset();
    Sample out;
    REQUIRE(box.Read(out));
    REQUIRE(Judge(true, out.request, 1) == SampleState::Absent);
}

TEST_CASE("VM-0-D4: a sample stamped after the report's clock has age zero, not a wrapped one", "[video-memory-census]") {
    REQUIRE(AgeTicks(1000, 400) == 600);
    REQUIRE(AgeTicks(1000, 1000) == 0);
    REQUIRE(AgeTicks(1000, 1500) == 0);
}

TEST_CASE("VM-0-D4: a sample being written is not read, and is read once written", "[video-memory-census]") {
    SampleBox box;
    box.Publish(MakeSample(1));
    box.BeginPublish();
    Sample out = MakeSample(99);
    REQUIRE_FALSE(box.Read(out));
    REQUIRE(SameGeneration(out, 99));
    box.EndPublish(MakeSample(2));
    REQUIRE(box.Read(out));
    REQUIRE(SameGeneration(out, 2));
}

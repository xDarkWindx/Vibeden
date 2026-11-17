// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The decision of the superseded target sweep (docs/gpu-contract-inventory.md 7.10.37) against the real
// video_core/texture_cache/superseded_target.h. The sweep itself (the cursor, the record, the deletion) is in the texture
// cache and seen through the counters of the `View resolution (P8)` line.

#include <array>
#include <cstdint>
#include <span>
#include <catch2/catch_test_macros.hpp>
#include "video_core/texture_cache/superseded_target.h"

namespace {
using namespace VideoCommon::SupersededTarget;

constexpr std::uint64_t Now = 1000;

// An old 640x480 target at [0x10000, 0x40000), last used 100 frames ago: every condition holds but the cover.
constexpr Facts Old{.gpu_modified = true,
                    .cpu_modified = false,
                    .type_2d = true,
                    .levels = 1,
                    .layers = 1,
                    .samples = 1,
                    .excluded_flags = false,
                    .read_by_cpu = false,
                    .bound = false,
                    .download_queued = false,
                    .last_use = Now - 100,
                    .begin = 0x10000,
                    .end = 0x40000,
                    .width = 640,
                    .height = 480,
                    .format = 7};

// The newer 1280x720 target over the same address, covering more.
constexpr Other Newer{.begin = 0x10000, .end = 0x80000, .width = 1280, .height = 720, .format = 7, .last_use = Now};

Reason DecideWith(const Facts& image, const Other& other) {
    const std::array others{other};
    return Decide(image, others, Now);
}
} // namespace

TEST_CASE("superseded target: an old GPU-only target covered by a newer one of another size is deleted",
          "[superseded-target]") {
    CHECK(DecideWith(Old, Newer) == Reason::Delete);
    CHECK(JudgeOwn(Old, Now) == Reason::Delete);
    // Another format of the same size is another shape too.
    Other format = Newer;
    format.width = Old.width;
    format.height = Old.height;
    format.format = 9;
    CHECK(DecideWith(Old, format) == Reason::Delete);
    // Only the height differs.
    Other height = format;
    height.format = Old.format;
    height.height = 481;
    CHECK(DecideWith(Old, height) == Reason::Delete);
    // Only the width differs.
    Other width = format;
    width.format = Old.format;
    width.width = 641;
    CHECK(DecideWith(Old, width) == Reason::Delete);
}

TEST_CASE("superseded target: (1) not GPU-written, or written by the CPU, keeps", "[superseded-target]") {
    Facts image = Old;
    image.gpu_modified = false;
    CHECK(DecideWith(image, Newer) == Reason::NotGpuOnly);
    image = Old;
    image.cpu_modified = true;
    CHECK(DecideWith(image, Newer) == Reason::NotGpuOnly);
}

TEST_CASE("superseded target: (2) only a 2D image of one level, layer and sample, without excluded flags",
          "[superseded-target]") {
    Facts image = Old;
    image.type_2d = false;
    CHECK(DecideWith(image, Newer) == Reason::Shape);
    image = Old;
    image.levels = 2;
    CHECK(DecideWith(image, Newer) == Reason::Shape);
    image = Old;
    image.levels = 0;
    CHECK(DecideWith(image, Newer) == Reason::Shape);
    image = Old;
    image.layers = 6;
    CHECK(DecideWith(image, Newer) == Reason::Shape);
    image = Old;
    image.samples = 4;
    CHECK(DecideWith(image, Newer) == Reason::Shape);
    image = Old;
    image.excluded_flags = true;
    CHECK(DecideWith(image, Newer) == Reason::Shape);
}

TEST_CASE("superseded target: (4) an image the CPU read or a DMA copy downloaded keeps", "[superseded-target]") {
    Facts image = Old;
    image.read_by_cpu = true;
    CHECK(DecideWith(image, Newer) == Reason::ReadByCpu);
}

TEST_CASE("superseded target: (5) 60 frames without use, not 59; a future tick is recent", "[superseded-target]") {
    Facts image = Old;
    image.last_use = Now - MinIdleFrames;
    CHECK(DecideWith(image, Newer) == Reason::Delete);
    image.last_use = Now - MinIdleFrames + 1;
    CHECK(DecideWith(image, Newer) == Reason::Recent);
    image.last_use = Now;
    CHECK(DecideWith(image, Newer) == Reason::Recent);
    image.last_use = Now + 5;
    Other later = Newer;
    later.last_use = Now + 10;
    CHECK(DecideWith(image, later) == Reason::Recent);
    CHECK(MinIdleFrames == 60);
}

TEST_CASE("superseded target: (3) bound as a target or with a queued download keeps", "[superseded-target]") {
    Facts image = Old;
    image.bound = true;
    CHECK(DecideWith(image, Newer) == Reason::Bound);
    image = Old;
    image.download_queued = true;
    CHECK(DecideWith(image, Newer) == Reason::DownloadQueued);
}

TEST_CASE("superseded target: (6) the cover must be whole, of another shape and newer", "[superseded-target]") {
    // The same shape is the same target, not its replacement.
    Other same = Newer;
    same.width = Old.width;
    same.height = Old.height;
    same.format = Old.format;
    CHECK(DecideWith(Old, same) == Reason::NotCovered);
    // Used at the same frame or before: not newer.
    Other tie = Newer;
    tie.last_use = Old.last_use;
    CHECK(DecideWith(Old, tie) == Reason::NotCovered);
    Other older = Newer;
    older.last_use = Old.last_use - 1;
    CHECK(DecideWith(Old, older) == Reason::NotCovered);
    Other just_newer = Newer;
    just_newer.last_use = Old.last_use + 1;
    CHECK(DecideWith(Old, just_newer) == Reason::Delete);
    // Starts one byte after the old image, or ends one byte before its end: not the whole range.
    Other late = Newer;
    late.begin = Old.begin + 1;
    CHECK(DecideWith(Old, late) == Reason::NotCovered);
    Other short_end = Newer;
    short_end.end = Old.end - 1;
    CHECK(DecideWith(Old, short_end) == Reason::NotCovered);
    // Exactly the same range is whole.
    Other exact = Newer;
    exact.begin = Old.begin;
    exact.end = Old.end;
    CHECK(DecideWith(Old, exact) == Reason::Delete);
    // Inside the old one (the new target is smaller): not a cover.
    Other inside = Newer;
    inside.begin = Old.begin + 0x1000;
    inside.end = Old.end - 0x1000;
    CHECK(DecideWith(Old, inside) == Reason::NotCovered);
    // Nothing over it.
    CHECK(Decide(Old, std::span<const Other>{}, Now) == Reason::NotCovered);
    // An empty range is covered by nothing.
    Facts empty = Old;
    empty.end = empty.begin;
    CHECK(DecideWith(empty, Newer) == Reason::NotCovered);
}

TEST_CASE("superseded target: two partial overlaps are not one cover; any one whole cover is enough",
          "[superseded-target]") {
    Other left = Newer;
    left.end = 0x28000;
    Other right = Newer;
    right.begin = 0x28000;
    const std::array halves{left, right};
    CHECK(Decide(Old, halves, Now) == Reason::NotCovered);
    Other same = Newer;
    same.width = Old.width;
    same.height = Old.height;
    const std::array mixed{left, same, Newer};
    CHECK(Decide(Old, mixed, Now) == Reason::Delete);
    // The newest cover is the one named.
    Other newest = Newer;
    newest.last_use = Now + 1;
    newest.format = 3;
    const std::array covers{Newer, newest, left};
    CHECK(Coverer(Old, covers) == 1);
    const std::array covers_reversed{newest, Newer, left};
    CHECK(Coverer(Old, covers_reversed) == 0);
    CHECK(Coverer(Old, halves) == halves.size());
}

TEST_CASE("superseded target: the reasons come in their order", "[superseded-target]") {
    Facts image = Old;
    image.cpu_modified = true;
    image.levels = 2;
    image.read_by_cpu = true;
    image.last_use = Now;
    image.bound = true;
    image.download_queued = true;
    const std::array<Other, 0> none{};
    CHECK(Decide(image, none, Now) == Reason::NotGpuOnly);
    image.cpu_modified = false;
    CHECK(Decide(image, none, Now) == Reason::Shape);
    image.levels = 1;
    CHECK(Decide(image, none, Now) == Reason::ReadByCpu);
    image.read_by_cpu = false;
    CHECK(Decide(image, none, Now) == Reason::Recent);
    image.last_use = Old.last_use;
    CHECK(Decide(image, none, Now) == Reason::Bound);
    image.bound = false;
    CHECK(Decide(image, none, Now) == Reason::DownloadQueued);
    image.download_queued = false;
    CHECK(Decide(image, none, Now) == Reason::NotCovered);
    // JudgeOwn does not look at bound, queued nor cover.
    image.bound = true;
    CHECK(JudgeOwn(image, Now) == Reason::Delete);
}

TEST_CASE("superseded target: the alive gauge counts covered GPU-only targets whatever else keeps them",
          "[superseded-target]") {
    const std::array covering{Newer};
    const std::array<Other, 0> none{};
    CHECK(Superseded(Old, covering, Now));
    CHECK_FALSE(Superseded(Old, none, Now));
    Facts image = Old;
    image.last_use = Now;
    Other later = Newer;
    later.last_use = Now + 1;
    const std::array later_cover{later};
    CHECK(Superseded(image, later_cover, Now));
    image = Old;
    image.read_by_cpu = true;
    CHECK(Superseded(image, covering, Now));
    image = Old;
    image.bound = true;
    CHECK(Superseded(image, covering, Now));
    image = Old;
    image.gpu_modified = false;
    CHECK_FALSE(Superseded(image, covering, Now));
    image = Old;
    image.layers = 2;
    CHECK_FALSE(Superseded(image, covering, Now));
}

TEST_CASE("superseded target: the bounds of the work per frame", "[superseded-target]") {
    CHECK(MaxDeletionsPerFrame == 16);
    CHECK(MaxSlotsPerFrame >= MaxCoverWalksPerFrame);
    CHECK(MaxCoverWalksPerFrame >= MaxDeletionsPerFrame);
}

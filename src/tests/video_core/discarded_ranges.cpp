// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The record of the images discarded without a download and the question an alarm asks of it
// (docs/gpu-contract-inventory.md 7.10.16 and 7.10.18, step 2), against the REAL
// video_core/texture_cache/discarded_ranges.h. What is not here, and has no harness: who fills the shapes
// (TextureCache and Level0SwizzleLayout), the discard itself, the publication of the copy and the six readers that
// query it. That is read in the review of the diff and seen in the log on Windows.

#include <cstdint>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/texture_cache/discarded_ranges.h"

namespace {

using namespace VideoCommon::DiscardedRanges;
using Range = std::pair<std::uint64_t, std::uint64_t>;

constexpr std::uint64_t Base = 0x10000;

/// A modeled RGBA8-like image: 4 bytes per texel, the GOB columns the swizzle gives it (the width rounded up to 2).
Shape Image(std::uint64_t origin, std::uint32_t width, std::uint32_t height, std::uint32_t block_height = 0) {
    Shape shape;
    shape.origin = origin;
    shape.modeled = true;
    shape.row_bytes = width * 4;
    shape.height = height;
    shape.gobs_in_x = (((width + 1) & ~1U) * 4 + 63) / 64;
    shape.block_height = block_height;
    shape.width = width;
    shape.format = 1;
    return shape;
}

/// A shape whose only defect is that it is not modeled (a pitch-linear image, say): the numbers are those of a 16x8
/// image, so that a walk of its GOBs, were it done, would find them all inside a 16x8 target.
Shape NotModeled(std::uint64_t origin) {
    Shape shape = Image(origin, 16, 8);
    shape.modeled = false;
    return shape;
}

std::vector<Range> Ranges(const Set& set) {
    return set.Ranges();
}

} // namespace

// ---- LosesOldBytes ----

TEST_CASE("discard cover: the counterexample of 7.10.9, a linear image inside the GOB of a 1x1 target, loses bytes",
          "[discarded-ranges]") {
    // Old: linear 16x1 (64 B), not modeled. New: block-linear 1x1, whose GOB holds 512 B and whose clear writes 4.
    Shape old_shape = NotModeled(Base);
    old_shape.height = 1;
    const Shape new_shape = Image(Base, 1, 1);
    CHECK(LosesOldBytes(Base + 4, Base + 64, old_shape, new_shape));
    CHECK(LosesOldBytes(Base, Base + 1, old_shape, new_shape));
    // Linear against block-linear is never walked, even when the target fills the GOB the linear row is in: where
    // the bytes of a linear row fall among the texels of a GOB is not modeled.
    CHECK(LosesOldBytes(Base + 4, Base + 64, old_shape, Image(Base, 16, 8)));
}

TEST_CASE("discard cover: a shape that is not modeled loses bytes on either side", "[discarded-ranges]") {
    // The same shapes, modeled, lose nothing: only the flag decides.
    REQUIRE_FALSE(LosesOldBytes(Base, Base + 4, Image(Base, 16, 8), Image(Base, 16, 8)));
    CHECK(LosesOldBytes(Base, Base + 4, Image(Base, 16, 8), NotModeled(Base)));
    CHECK(LosesOldBytes(Base, Base + 4, NotModeled(Base), Image(Base, 16, 8)));
}

TEST_CASE("discard cover: a newer image without proof of a full write alarms on every byte of the old one (Sweep-B1)",
          "[discarded-ranges]") {
    // The sweep of superseded targets knows only that a newer image covers the range. With the newer image's real
    // shape a read of bytes it covers would be called harmless; recorded as an unproven write, every read alarms.
    const Shape old_shape = Image(0x10000, 64, 64);
    const Shape newer = Image(0x10000, 128, 128);
    REQUIRE_FALSE(LosesOldBytes(0x10000, 0x10000 + 512, old_shape, newer));
    const Shape unproven = UnprovenWrite(newer);
    CHECK_FALSE(IsModeled(unproven));
    CHECK(unproven.origin == newer.origin);
    CHECK(unproven.width == newer.width);
    CHECK(unproven.format == newer.format);
    CHECK(LosesOldBytes(0x10000, 0x10000 + 512, old_shape, unproven));
    CHECK(LosesOldBytes(0x10000 + 64 * 64 * 4 - 4, 0x10000 + 64 * 64 * 4, old_shape, unproven));
    // Nothing read, nothing lost.
    CHECK_FALSE(LosesOldBytes(0x10000, 0x10000, old_shape, unproven));
}

TEST_CASE("discard cover: a shape with numbers that cannot be walked is not modeled", "[discarded-ranges]") {
    // A new shape with a block height past the limit, or without rows or bytes, would otherwise count as written.
    Shape broken = Image(Base, 16, 8);
    broken.block_height = MaxBlockHeight + 1;
    CHECK(LosesOldBytes(Base, Base + 4, Image(Base, 16, 8), broken));
    CHECK(LosesOldBytes(Base, Base + 4, broken, Image(Base, 16, 8)));
    // An old shape without rows or without bytes in a row has no texel anywhere if walked.
    broken = Image(Base, 16, 8);
    broken.row_bytes = 0;
    CHECK(LosesOldBytes(Base, Base + 4, broken, Image(Base, 1, 1)));
    broken = Image(Base, 16, 8);
    broken.height = 0;
    CHECK(LosesOldBytes(Base, Base + 4, broken, Image(Base, 1, 1)));
}

TEST_CASE("discard cover: a row wider than its GOB columns is not modeled", "[discarded-ranges]") {
    // A new shape that claims 128 bytes per row in one GOB column: its second half has nowhere to be.
    Shape broken = Image(Base, 16, 8);
    broken.row_bytes = 128;
    REQUIRE(LosesOldBytes(Base, Base + 4, Image(Base, 16, 8), broken) == true);
    // Without GOB columns there is no layout at all (and nothing to divide by).
    broken = Image(Base, 16, 8);
    broken.gobs_in_x = 0;
    CHECK(LosesOldBytes(Base, Base + 4, Image(Base, 16, 8), broken));
    CHECK(LosesOldBytes(Base, Base + 4, broken, Image(Base, 16, 8)));
}

TEST_CASE("discard cover: an empty read loses nothing", "[discarded-ranges]") {
    CHECK_FALSE(LosesOldBytes(Base + 8, Base + 8, NotModeled(Base), NotModeled(Base)));
    CHECK_FALSE(LosesOldBytes(Base + 9, Base + 8, NotModeled(Base), NotModeled(Base)));
    CHECK_FALSE(LosesOldBytes(Base + 8, Base + 8, Image(Base, 16, 8), Image(Base, 1, 1)));
}

TEST_CASE("discard cover: a new width that is a multiple of 16 texels fills its GOB columns", "[discarded-ranges]") {
    // Old 32x8 (two GOBs), new 64x8 (four GOBs, all full).
    const Shape old_shape = Image(Base, 32, 8);
    const Shape new_shape = Image(Base, 64, 8);
    CHECK_FALSE(LosesOldBytes(Base, Base + 1024, old_shape, new_shape));
    CHECK_FALSE(LosesOldBytes(Base + 511, Base + 513, old_shape, new_shape));
    // The last GOB column and the last GOB row are full when the size ends exactly on them.
    CHECK_FALSE(LosesOldBytes(Base, Base + 2048, Image(Base, 64, 8), new_shape));
    CHECK_FALSE(LosesOldBytes(Base, Base + 4096, Image(Base, 64, 16), Image(Base, 64, 16)));
}

TEST_CASE("discard cover: a new width that is not a multiple of 16 texels leaves its last GOB column out",
          "[discarded-ranges]") {
    // Old 48x8 fills three GOBs. New 40x16: three GOB columns, the third holds 32 of its 64 bytes per row.
    const Shape old_shape = Image(Base, 48, 8);
    const Shape new_shape = Image(Base, 40, 16);
    REQUIRE(new_shape.gobs_in_x == 3);
    CHECK_FALSE(LosesOldBytes(Base, Base + 1024, old_shape, new_shape));
    CHECK(LosesOldBytes(Base + 1024, Base + 1025, old_shape, new_shape));
    CHECK(LosesOldBytes(Base + 1535, Base + 1536, old_shape, new_shape));
    CHECK(LosesOldBytes(Base, Base + 1536, old_shape, new_shape));
    // The second GOB row of the new image is full in its first two columns, and the old image has nothing there.
    CHECK_FALSE(LosesOldBytes(Base + 1536, Base + 3072, old_shape, new_shape));
}

TEST_CASE("discard cover: a new height that is not a multiple of 8 leaves its last GOB row out", "[discarded-ranges]") {
    // Both 16 texels wide (one GOB column). Old 16x16: GOB rows 0 and 1. New 16x12: GOB row 1 holds 4 of 8 rows.
    const Shape old_shape = Image(Base, 16, 16);
    const Shape new_shape = Image(Base, 16, 12);
    CHECK_FALSE(LosesOldBytes(Base, Base + 512, old_shape, new_shape));
    CHECK(LosesOldBytes(Base + 512, Base + 513, old_shape, new_shape));
    // New 16x16 fills both.
    CHECK_FALSE(LosesOldBytes(Base, Base + 1024, old_shape, Image(Base, 16, 16)));
    // New 16x8 has no second GOB row at all.
    CHECK(LosesOldBytes(Base + 512, Base + 1024, old_shape, Image(Base, 16, 8)));
}

TEST_CASE("discard cover: the same bytes are another GOB when the widths differ", "[discarded-ranges]") {
    // Old 16x16: one GOB column, GOB rows at 0 and 512. New 32x8: two GOB columns in one GOB row, at 0 and 512. The
    // byte at 512 is row 1 of the old image and column 1 of the new one, which the new one fills.
    const Shape old_shape = Image(Base, 16, 16);
    CHECK_FALSE(LosesOldBytes(Base, Base + 1024, old_shape, Image(Base, 32, 8)));
    // New 24x8: its second column holds 32 of 64 bytes per row.
    CHECK(LosesOldBytes(Base + 512, Base + 1024, old_shape, Image(Base, 24, 8)));
    CHECK_FALSE(LosesOldBytes(Base, Base + 512, old_shape, Image(Base, 24, 8)));
}

TEST_CASE("discard cover: only the GOBs the old image has texels in count", "[discarded-ranges]") {
    // Old 8x4 in one GOB; the read is past it, in the padding of nothing.
    const Shape old_shape = Image(Base, 8, 4);
    const Shape new_shape = Image(Base, 1, 1);
    CHECK(LosesOldBytes(Base, Base + 512, old_shape, new_shape));
    CHECK_FALSE(LosesOldBytes(Base + 512, Base + 4096, old_shape, new_shape));
    // Old 24x8 has two GOB columns; a third GOB does not exist in its layout (the next block row is past its height).
    CHECK_FALSE(LosesOldBytes(Base + 1024, Base + 2048, Image(Base, 24, 8), new_shape));
    // A layout with a GOB column past the last texel (a stride aligned further than the row): nothing of the image
    // is in that column, and the columns before it still count.
    Shape padded = Image(Base, 32, 8);
    padded.gobs_in_x = 3;
    CHECK(LosesOldBytes(Base + 512, Base + 1024, padded, new_shape));
    CHECK_FALSE(LosesOldBytes(Base + 1024, Base + 1536, padded, new_shape));
}

TEST_CASE("discard cover: the old image may start after the new one", "[discarded-ranges]") {
    // New 64x16 at Base: four GOB columns by two GOB rows, all full, 4096 B. Old 16x8 at Base + 512.
    const Shape new_shape = Image(Base, 64, 16);
    const Shape old_shape = Image(Base + 512, 16, 8);
    CHECK_FALSE(LosesOldBytes(Base, Base + 4096, old_shape, new_shape));
    // The bytes before the old image are not its bytes, whatever the new one does there.
    CHECK_FALSE(LosesOldBytes(Base, Base + 512, old_shape, Image(Base, 1, 1)));
    CHECK(LosesOldBytes(Base, Base + 513, old_shape, Image(Base, 1, 1)));
    // Not aligned to the new image's GOBs: the old GOB spans two new ones, the second of which is not full.
    const Shape shifted = Image(Base + 256, 16, 8);
    CHECK_FALSE(LosesOldBytes(Base + 256, Base + 512, shifted, Image(Base, 16, 8)));
    CHECK(LosesOldBytes(Base + 256, Base + 768, shifted, Image(Base, 16, 8)));
    CHECK(LosesOldBytes(Base + 512, Base + 513, shifted, Image(Base, 16, 8)));
}

TEST_CASE("discard cover: an old image that starts before the new one loses what comes before it", "[discarded-ranges]") {
    const Shape old_shape = Image(Base, 16, 16);
    const Shape new_shape = Image(Base + 512, 16, 8);
    CHECK(LosesOldBytes(Base, Base + 1, old_shape, new_shape));
    CHECK(LosesOldBytes(Base + 511, Base + 512, old_shape, new_shape));
    CHECK_FALSE(LosesOldBytes(Base + 512, Base + 1024, old_shape, new_shape));
}

TEST_CASE("discard cover: the block height orders the GOBs by column first", "[discarded-ranges]") {
    // Block height 1: a block row is two GOB rows, laid out column by column. 32x16: column 0 rows 0,1 at 0 and 512,
    // column 1 rows 0,1 at 1024 and 1536.
    const Shape old_shape = Image(Base, 32, 16, 1);
    // New 32x8 with block height 1 has GOB row 0 only: offsets 0 and 1024. The old rows 1 are lost.
    const Shape new_shape = Image(Base, 32, 8, 1);
    CHECK_FALSE(LosesOldBytes(Base, Base + 512, old_shape, new_shape));
    CHECK(LosesOldBytes(Base + 512, Base + 1024, old_shape, new_shape));
    CHECK_FALSE(LosesOldBytes(Base + 1024, Base + 1536, old_shape, new_shape));
    CHECK(LosesOldBytes(Base + 1536, Base + 2048, old_shape, new_shape));
    // With block height 0 on the new side the same 32x8 puts its two GOBs at 0 and 512.
    const Shape flat = Image(Base, 32, 8, 0);
    CHECK_FALSE(LosesOldBytes(Base + 512, Base + 1024, old_shape, flat));
    CHECK(LosesOldBytes(Base + 1024, Base + 1536, old_shape, flat));
    // Old 16x24 with block height 1: block rows of 1024 B; GOB row 2 is at 1024, and 1536 (GOB row 3) is past it.
    const Shape tall = Image(Base, 16, 24, 1);
    CHECK(LosesOldBytes(Base + 1024, Base + 1536, tall, Image(Base, 1, 1)));
    CHECK_FALSE(LosesOldBytes(Base + 1536, Base + 2048, tall, Image(Base, 1, 1)));
    CHECK_FALSE(LosesOldBytes(Base + 2048, Base + 8192, tall, Image(Base, 1, 1)));
}

// ---- Set ----

TEST_CASE("discarded set: ranges apart stay apart and sorted", "[discarded-ranges]") {
    Set set;
    CHECK(set.Empty());
    REQUIRE(set.Add(0x3000, 0x4000, Image(0x3000, 16, 8), Image(0x3000, 32, 8)));
    REQUIRE(set.Add(0x1000, 0x2000, Image(0x1000, 16, 8), Image(0x1000, 32, 8)));
    CHECK_FALSE(set.Empty());
    CHECK(Ranges(set) == std::vector<Range>{{0x1000, 0x2000}, {0x3000, 0x4000}});
    CHECK_FALSE(set.Intervals()[0].mixed);
    CHECK_FALSE(set.Intervals()[1].mixed);
    CHECK(set.Intervals()[0].old_shape == Image(0x1000, 16, 8));
    CHECK(set.Intervals()[1].new_shape == Image(0x3000, 32, 8));
}

TEST_CASE("discarded set: an empty range is refused", "[discarded-ranges]") {
    Set set;
    CHECK_FALSE(set.Add(0x1000, 0x1000, Image(0x1000, 16, 8), Image(0x1000, 32, 8)));
    CHECK_FALSE(set.Add(0x2000, 0x1000, Image(0x1000, 16, 8), Image(0x1000, 32, 8)));
    CHECK(set.Empty());
}

TEST_CASE("discarded set: the same discard again is one range and not mixed", "[discarded-ranges]") {
    Set set;
    const Shape old_shape = Image(0x1000, 16, 8);
    const Shape new_shape = Image(0x1000, 32, 8);
    REQUIRE(set.Add(0x1000, 0x2000, old_shape, new_shape));
    REQUIRE(set.Add(0x1000, 0x2000, old_shape, new_shape));
    REQUIRE(set.Intervals().size() == 1);
    CHECK_FALSE(set.Intervals()[0].mixed);
}

TEST_CASE("discarded set: ranges that cross are merged, keep the latest shapes and are mixed", "[discarded-ranges]") {
    Set set;
    REQUIRE(set.Add(0x1000, 0x3000, Image(0x1000, 16, 8), Image(0x1000, 32, 8)));
    REQUIRE(set.Add(0x2000, 0x5000, Image(0x2000, 24, 8), Image(0x1000, 64, 8)));
    REQUIRE(set.Intervals().size() == 1);
    const Interval& interval = set.Intervals()[0];
    CHECK(interval.begin == 0x1000);
    CHECK(interval.end == 0x5000);
    CHECK(interval.mixed);
    CHECK(interval.old_shape == Image(0x2000, 24, 8));
    CHECK(interval.new_shape == Image(0x1000, 64, 8));
}

TEST_CASE("discarded set: another old shape or another new shape alone makes the range mixed", "[discarded-ranges]") {
    const Shape old_shape = Image(0x1000, 16, 8);
    const Shape new_shape = Image(0x1000, 32, 8);
    {
        Set set;
        REQUIRE(set.Add(0x1000, 0x2000, old_shape, new_shape));
        REQUIRE(set.Add(0x1000, 0x2000, Image(0x1000, 16, 4), new_shape));
        CHECK(set.Intervals()[0].mixed);
    }
    {
        Set set;
        REQUIRE(set.Add(0x1000, 0x2000, old_shape, new_shape));
        REQUIRE(set.Add(0x1000, 0x2000, old_shape, Image(0x1000, 32, 16)));
        CHECK(set.Intervals()[0].mixed);
    }
    {
        // The origin is part of the shape.
        Set set;
        REQUIRE(set.Add(0x1000, 0x2000, old_shape, new_shape));
        REQUIRE(set.Add(0x1000, 0x2000, Image(0x1200, 16, 8), new_shape));
        CHECK(set.Intervals()[0].mixed);
    }
}

TEST_CASE("discarded set: a mixed range stays mixed after the same shapes come again", "[discarded-ranges]") {
    Set set;
    const Shape old_shape = Image(0x1000, 16, 8);
    const Shape new_shape = Image(0x1000, 32, 8);
    REQUIRE(set.Add(0x1000, 0x2000, old_shape, new_shape));
    REQUIRE(set.Add(0x1000, 0x2000, Image(0x1000, 8, 8), new_shape));
    REQUIRE(set.Add(0x1000, 0x2000, Image(0x1000, 8, 8), new_shape));
    CHECK(set.Intervals()[0].mixed);
}

TEST_CASE("discarded set: ranges that only touch are merged", "[discarded-ranges]") {
    Set set;
    const Shape old_shape = Image(0x1000, 16, 8);
    const Shape new_shape = Image(0x1000, 32, 8);
    REQUIRE(set.Add(0x1000, 0x2000, old_shape, new_shape));
    REQUIRE(set.Add(0x2000, 0x3000, old_shape, new_shape));
    REQUIRE(set.Add(0x0800, 0x1000, old_shape, new_shape));
    CHECK(Ranges(set) == std::vector<Range>{{0x0800, 0x3000}});
    CHECK_FALSE(set.Intervals()[0].mixed);
    // One byte apart is apart.
    REQUIRE(set.Add(0x3001, 0x4000, old_shape, new_shape));
    CHECK(Ranges(set) == std::vector<Range>{{0x0800, 0x3000}, {0x3001, 0x4000}});
}

TEST_CASE("discarded set: one range can bridge several", "[discarded-ranges]") {
    Set set;
    const Shape old_shape = Image(0x1000, 16, 8);
    const Shape new_shape = Image(0x1000, 32, 8);
    REQUIRE(set.Add(0x1000, 0x2000, old_shape, new_shape));
    REQUIRE(set.Add(0x3000, 0x4000, old_shape, new_shape));
    REQUIRE(set.Add(0x5000, 0x6000, old_shape, new_shape));
    REQUIRE(set.Add(0x7000, 0x8000, old_shape, new_shape));
    REQUIRE(set.Add(0x1800, 0x5800, old_shape, new_shape));
    CHECK(Ranges(set) == std::vector<Range>{{0x1000, 0x6000}, {0x7000, 0x8000}});
}

TEST_CASE("discarded set: a full set refuses a new range, still merges into the old ones and forgets nothing",
          "[discarded-ranges]") {
    Set set;
    const Shape old_shape = Image(0, 16, 8);
    const Shape new_shape = Image(0, 32, 8);
    for (std::uint64_t i = 0; i < Set::MaxIntervals; ++i) {
        REQUIRE(set.Add(i * 0x1000, i * 0x1000 + 0x800, old_shape, new_shape));
    }
    REQUIRE(set.Intervals().size() == Set::MaxIntervals);
    const std::vector<Range> before = Ranges(set);
    // A new range, apart from all: refused, and nothing changes.
    CHECK_FALSE(set.Add(Set::MaxIntervals * 0x1000, Set::MaxIntervals * 0x1000 + 0x800, old_shape, new_shape));
    CHECK(Ranges(set) == before);
    // A range that lands on a recorded one is not a new range.
    CHECK(set.Add(0x400, 0x900, old_shape, new_shape));
    CHECK(set.Intervals().size() == Set::MaxIntervals);
    CHECK(set.Intervals()[0].end == 0x900);
    // One that joins two makes room for one more.
    CHECK(set.Add(0x900, 0x1000, old_shape, new_shape));
    CHECK(set.Intervals().size() == Set::MaxIntervals - 1);
    CHECK(set.Add(Set::MaxIntervals * 0x1000, Set::MaxIntervals * 0x1000 + 0x800, old_shape, new_shape));
    CHECK(set.Intervals().size() == Set::MaxIntervals);
}

TEST_CASE("discarded set: an unmap of the middle leaves two parts with the shapes and origins of the whole",
          "[discarded-ranges]") {
    Set set;
    const Shape old_shape = Image(0x1000, 16, 8);
    const Shape new_shape = Image(0x1000, 40, 16);
    REQUIRE(set.Add(0x1000, 0x4000, old_shape, new_shape));
    CHECK(set.Remove(0x2000, 0x3000));
    REQUIRE(set.Intervals().size() == 2);
    const Interval& left = set.Intervals()[0];
    const Interval& right = set.Intervals()[1];
    CHECK(left.begin == 0x1000);
    CHECK(left.end == 0x2000);
    CHECK(right.begin == 0x3000);
    CHECK(right.end == 0x4000);
    // The start of a part is not the start of an image.
    CHECK(right.old_shape.origin == 0x1000);
    CHECK(right.new_shape.origin == 0x1000);
    CHECK(left.old_shape == old_shape);
    CHECK(right.old_shape == old_shape);
    CHECK(left.new_shape == new_shape);
    CHECK(right.new_shape == new_shape);
    CHECK_FALSE(left.mixed);
    CHECK_FALSE(right.mixed);
}

TEST_CASE("discarded set: an unmap keeps the mixed mark of what is left", "[discarded-ranges]") {
    Set set;
    REQUIRE(set.Add(0x1000, 0x3000, Image(0x1000, 16, 8), Image(0x1000, 32, 8)));
    REQUIRE(set.Add(0x2000, 0x4000, Image(0x2000, 16, 8), Image(0x1000, 32, 8)));
    CHECK(set.Remove(0x1800, 0x2000));
    REQUIRE(set.Intervals().size() == 2);
    CHECK(set.Intervals()[0].mixed);
    CHECK(set.Intervals()[1].mixed);
}

TEST_CASE("discarded set: an unmap takes only what it covers", "[discarded-ranges]") {
    Set set;
    const Shape old_shape = Image(0x1000, 16, 8);
    const Shape new_shape = Image(0x1000, 32, 8);
    REQUIRE(set.Add(0x1000, 0x2000, old_shape, new_shape));
    REQUIRE(set.Add(0x3000, 0x4000, old_shape, new_shape));
    REQUIRE(set.Add(0x5000, 0x6000, old_shape, new_shape));
    // Beside the ranges, or empty: nothing.
    CHECK_FALSE(set.Remove(0x2000, 0x3000));
    CHECK_FALSE(set.Remove(0x0000, 0x1000));
    CHECK_FALSE(set.Remove(0x6000, 0x7000));
    CHECK_FALSE(set.Remove(0x3800, 0x3800));
    CHECK_FALSE(set.Remove(0x3800, 0x3000));
    CHECK(Ranges(set) == std::vector<Range>{{0x1000, 0x2000}, {0x3000, 0x4000}, {0x5000, 0x6000}});
    // The tail of one, all of the next, the head of the last.
    CHECK(set.Remove(0x1800, 0x5800));
    CHECK(Ranges(set) == std::vector<Range>{{0x1000, 0x1800}, {0x5800, 0x6000}});
    // Exactly one range.
    CHECK(set.Remove(0x1000, 0x1800));
    CHECK(Ranges(set) == std::vector<Range>{{0x5800, 0x6000}});
    CHECK(set.Remove(0x0000, 0x10000));
    CHECK(set.Empty());
}

TEST_CASE("discarded set: an unmap may split a full set past its limit, and nothing is dropped", "[discarded-ranges]") {
    Set set;
    const Shape old_shape = Image(0, 16, 8);
    const Shape new_shape = Image(0, 32, 8);
    for (std::uint64_t i = 0; i < Set::MaxIntervals; ++i) {
        REQUIRE(set.Add(i * 0x1000, i * 0x1000 + 0x800, old_shape, new_shape));
    }
    CHECK(set.Remove(0x200, 0x400));
    CHECK(set.Intervals().size() == Set::MaxIntervals + 1);
    CHECK(set.Intervals()[0].end == 0x200);
    CHECK(set.Intervals()[1].begin == 0x400);
    CHECK(set.Intervals().back().begin == (Set::MaxIntervals - 1) * 0x1000);
}

TEST_CASE("discarded set: the query by range visits what shares a byte, in order", "[discarded-ranges]") {
    Set set;
    const Shape old_shape = Image(0x1000, 16, 8);
    const Shape new_shape = Image(0x1000, 32, 8);
    REQUIRE(set.Add(0x1000, 0x2000, old_shape, new_shape));
    REQUIRE(set.Add(0x3000, 0x4000, old_shape, new_shape));
    REQUIRE(set.Add(0x5000, 0x6000, old_shape, new_shape));
    const auto touched = [&set](std::uint64_t begin, std::uint64_t end) {
        std::vector<std::uint64_t> begins;
        set.ForEachTouching(begin, end, [&begins](const Interval& interval) { begins.push_back(interval.begin); });
        return begins;
    };
    CHECK(touched(0x0000, 0x1000).empty());
    CHECK(touched(0x2000, 0x3000).empty());
    CHECK(touched(0x6000, 0x7000).empty());
    CHECK(touched(0x1800, 0x1800).empty());
    CHECK(touched(0x0000, 0x1001) == std::vector<std::uint64_t>{0x1000});
    CHECK(touched(0x1fff, 0x2000) == std::vector<std::uint64_t>{0x1000});
    CHECK(touched(0x1fff, 0x3001) == std::vector<std::uint64_t>{0x1000, 0x3000});
    CHECK(touched(0x0000, 0x10000) == std::vector<std::uint64_t>{0x1000, 0x3000, 0x5000});
    CHECK(touched(0x3800, 0x3801) == std::vector<std::uint64_t>{0x3000});
}

// ---- TouchesSorted ----

TEST_CASE("published ranges: a read touches when it shares a byte with one of them", "[discarded-ranges]") {
    const std::vector<Range> ranges{{0x1000, 0x2000}, {0x3000, 0x4000}, {0x5000, 0x6000}};
    CHECK_FALSE(TouchesSorted(ranges, 0x0000, 0x1000));
    CHECK(TouchesSorted(ranges, 0x0000, 0x1001));
    CHECK(TouchesSorted(ranges, 0x1fff, 0x2000));
    CHECK_FALSE(TouchesSorted(ranges, 0x2000, 0x3000));
    CHECK(TouchesSorted(ranges, 0x2fff, 0x3001));
    CHECK(TouchesSorted(ranges, 0x3800, 0x3801));
    CHECK(TouchesSorted(ranges, 0x5fff, 0x9000));
    CHECK_FALSE(TouchesSorted(ranges, 0x6000, 0x9000));
    CHECK(TouchesSorted(ranges, 0x0000, 0x9000));
    CHECK_FALSE(TouchesSorted(ranges, 0x3800, 0x3800));
    CHECK_FALSE(TouchesSorted(ranges, 0x3900, 0x3800));
    CHECK_FALSE(TouchesSorted({}, 0x0000, 0x9000));
}

TEST_CASE("published ranges: the copy of a set answers as the set does", "[discarded-ranges]") {
    Set set;
    const Shape old_shape = Image(0x1000, 16, 8);
    const Shape new_shape = Image(0x1000, 32, 8);
    REQUIRE(set.Add(0x1000, 0x2000, old_shape, new_shape));
    REQUIRE(set.Add(0x3000, 0x4000, old_shape, new_shape));
    const std::vector<Range> copy = set.Ranges();
    // The copy is by value: what the set does afterwards does not reach it.
    CHECK(set.Remove(0x1000, 0x2000));
    CHECK(TouchesSorted(copy, 0x1800, 0x1900));
    CHECK_FALSE(TouchesSorted(set.Ranges(), 0x1800, 0x1900));
    CHECK(TouchesSorted(set.Ranges(), 0x3800, 0x3900));
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// D1 (docs/ocarina-walk-design.md 9.2) against the real video_core/texture_cache/alias_cover.h.

#include <array>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/texture_cache/alias_cover.h"

namespace {
using namespace VideoCommon;
using namespace VideoCommon::AliasCover;

constexpr ImageFacts Target{.type_2d = true, .format = 7, .samples = 1, .sparse = false};

Alias GoodAlias() {
    return Alias{.image = Target, .gpu_modified = true, .cpu_modified = false, .safe_gpu_copy = true,
                 .has_copies = true};
}

ImageCopy Whole(s32 level, s32 layers, u32 width, u32 height) {
    ImageCopy copy{};
    copy.dst_subresource = {.base_level = level, .base_layer = 0, .num_layers = layers};
    copy.src_subresource = copy.dst_subresource;
    copy.extent = {width, height, 1};
    return copy;
}

// A 64x32-block image, two levels (64x32 and 32x16), two layers.
constexpr std::array<LevelBlocks, 2> Levels{{{64, 32}, {32, 16}}};
const std::vector<ImageCopy> Covering{Whole(0, 2, 64, 32), Whole(1, 2, 32, 16)};

bool Covers(const Alias& alias, const std::vector<ImageCopy>& copies, const ImageFacts& target = Target,
            s32 layers = 2) {
    return WritesWholeImage(alias, target, Levels, layers, copies);
}
} // namespace

TEST_CASE("alias cover: a copy of every level and layer from the origin covers", "[alias-cover]") {
    CHECK(Covers(GoodAlias(), Covering));
    // Larger than the level still covers; the order of the regions does not matter.
    CHECK(Covers(GoodAlias(), {Whole(1, 3, 40, 20), Whole(0, 2, 65, 33)}));
}

TEST_CASE("alias cover: a level without its region does not cover", "[alias-cover]") {
    CHECK_FALSE(Covers(GoodAlias(), {Whole(0, 2, 64, 32)}));
    CHECK_FALSE(Covers(GoodAlias(), {Whole(1, 2, 32, 16)}));
    // No level at all is not "every level covered".
    CHECK_FALSE(WritesWholeImage(GoodAlias(), Target, {}, 2, Covering));
}

TEST_CASE("alias cover: a region smaller than its level does not cover", "[alias-cover]") {
    CHECK_FALSE(Covers(GoodAlias(), {Whole(0, 2, 63, 32), Whole(1, 2, 32, 16)}));
    CHECK_FALSE(Covers(GoodAlias(), {Whole(0, 2, 64, 31), Whole(1, 2, 32, 16)}));
    CHECK_FALSE(Covers(GoodAlias(), {Whole(0, 2, 64, 32), Whole(1, 2, 31, 16)}));
}

TEST_CASE("alias cover: layers must start at 0 and reach every layer", "[alias-cover]") {
    CHECK_FALSE(Covers(GoodAlias(), {Whole(0, 1, 64, 32), Whole(1, 2, 32, 16)}));
    auto shifted = Covering;
    shifted[0].dst_subresource.base_layer = 1;
    CHECK_FALSE(Covers(GoodAlias(), shifted));
    // One layer is enough for a one-layer image.
    CHECK(Covers(GoodAlias(), {Whole(0, 1, 64, 32), Whole(1, 1, 32, 16)}, Target, 1));
}

TEST_CASE("alias cover: a region away from the origin does not cover", "[alias-cover]") {
    for (const Offset3D offset : {Offset3D{1, 0, 0}, Offset3D{0, 1, 0}, Offset3D{0, 0, 1}}) {
        auto moved = Covering;
        moved[1].dst_offset = offset;
        CHECK_FALSE(Covers(GoodAlias(), moved));
    }
}

TEST_CASE("alias cover: a different format, sample count or type does not cover", "[alias-cover]") {
    Alias other_format = GoodAlias();
    other_format.image.format = 8;
    CHECK_FALSE(Covers(other_format, Covering));
    Alias multisampled = GoodAlias();
    multisampled.image.samples = 4;
    CHECK_FALSE(Covers(multisampled, Covering));
    Alias not_2d = GoodAlias();
    not_2d.image.type_2d = false;
    CHECK_FALSE(Covers(not_2d, Covering));
    ImageFacts target_3d = Target;
    target_3d.type_2d = false;
    CHECK_FALSE(Covers(GoodAlias(), Covering, target_3d));
}

TEST_CASE("alias cover: an alias the copy loop skips does not cover", "[alias-cover]") {
    Alias cpu_modified = GoodAlias();
    cpu_modified.cpu_modified = true;
    CHECK_FALSE(Covers(cpu_modified, Covering));
    Alias not_gpu_modified = GoodAlias();
    not_gpu_modified.gpu_modified = false;
    CHECK_FALSE(Covers(not_gpu_modified, Covering));
    Alias unsafe = GoodAlias();
    unsafe.safe_gpu_copy = false;
    CHECK_FALSE(Covers(unsafe, Covering));
    Alias not_added = GoodAlias();
    not_added.has_copies = false;
    CHECK_FALSE(Covers(not_added, Covering));
    CHECK(IsCopied(GoodAlias(), 1));
    CHECK_FALSE(IsCopied(GoodAlias(), 2));
}

TEST_CASE("alias cover: sparse images on either side do not cover", "[alias-cover]") {
    Alias sparse_source = GoodAlias();
    sparse_source.image.sparse = true;
    CHECK_FALSE(Covers(sparse_source, Covering));
    ImageFacts sparse_target = Target;
    sparse_target.sparse = true;
    CHECK_FALSE(Covers(GoodAlias(), Covering, sparse_target));
}

TEST_CASE("alias cover: the address recreated most and its distinct sizes", "[alias-cover]") {
    RecreatedSizes table;
    table.Note(1, 0x1000, 512, 512);
    auto top = table.Note(1, 0x2000, 256, 256);
    CHECK(top.address == 0x1000); // a tie keeps the first
    table.Note(1, 0x2000, 300, 256);
    top = table.Note(1, 0x2000, 256, 256);
    CHECK(top.address == 0x2000);
    CHECK(top.created == 3);
    CHECK(top.distinct == 2);
    CHECK(top.min_side == 256);
    CHECK(top.max_side == 300);
    CHECK(top.non_square == 1);
    // A new interval starts over.
    top = table.Note(2, 0x3000, 64, 128);
    CHECK(top.address == 0x3000);
    CHECK(top.created == 1);
    CHECK(top.distinct == 1);
    CHECK(top.min_side == 64);
    CHECK(top.max_side == 128);
    // The smallest side can be a height, the largest a width.
    top = table.Note(2, 0x3000, 160, 32);
    CHECK(top.min_side == 32);
    CHECK(top.max_side == 160);
    // The distinct sizes kept per address are bounded; the creations are all counted.
    for (u32 i = 0; i < RecreatedSizes::MaxSizesPerAddress + 10; ++i) {
        top = table.Note(2, 0x3000, 100 + i, 100);
    }
    CHECK(top.distinct == RecreatedSizes::MaxSizesPerAddress);
    CHECK(top.created == RecreatedSizes::MaxSizesPerAddress + 12);
}

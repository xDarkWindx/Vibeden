// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// D1 (docs/ocarina-walk-design.md 9.2) and the upload decision of P-2a (same doc, 39 and 41.2) against the real
// video_core/texture_cache/alias_cover.h.

#include <array>
#include <span>
#include <string>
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

namespace {
// P-2a: the decision of JoinImages for a one-level, one-layer 64x32-block image.
constexpr std::array<LevelBlocks, 1> OneLevel{{{64, 32}}};
const std::vector<ImageCopy> OneLevelCovering{Whole(0, 1, 64, 32)};

Upload Decide(const std::vector<AliasCopy>& aliases, std::span<const LevelBlocks> levels = OneLevel,
              const ImageFacts& target = Target, bool covering_clear = false, bool deferred = false,
              AliasCopyUpload policy = AliasCopyUpload::Skip) {
    return DecideUpload(covering_clear, AnyWritesWholeImage(aliases, target, levels, 1), deferred, policy);
}
} // namespace

TEST_CASE("alias cover: P-2a skips the upload when one copied alias covers the image", "[alias-cover]") {
    CHECK(Decide({{GoodAlias(), OneLevelCovering}}) == Upload::SkippedWholeAliasCopy);
    // One covering alias among others that do not is enough, in any order.
    Alias cpu_modified = GoodAlias();
    cpu_modified.cpu_modified = true;
    const std::vector<ImageCopy> half{Whole(0, 1, 32, 32)};
    CHECK(Decide({{cpu_modified, OneLevelCovering}, {GoodAlias(), half}, {GoodAlias(), OneLevelCovering}}) ==
          Upload::SkippedWholeAliasCopy);
    // No alias: the guest bytes are uploaded.
    CHECK(Decide({}) == Upload::Guest);
}

TEST_CASE("alias cover: P-2a uploads when no copied alias covers the image", "[alias-cover]") {
    Alias cpu_modified = GoodAlias();
    cpu_modified.cpu_modified = true;
    CHECK(Decide({{cpu_modified, OneLevelCovering}}) == Upload::Guest);
    Alias unsafe = GoodAlias();
    unsafe.safe_gpu_copy = false;
    CHECK(Decide({{unsafe, OneLevelCovering}}) == Upload::Guest);
    Alias not_gpu_modified = GoodAlias();
    not_gpu_modified.gpu_modified = false;
    CHECK(Decide({{not_gpu_modified, OneLevelCovering}}) == Upload::Guest);
    Alias multisampled = GoodAlias();
    multisampled.image.samples = 2;
    CHECK(Decide({{multisampled, OneLevelCovering}}) == Upload::Guest);
    // The alias was not added (no entry in join_alias_indices): the copy loop skips it.
    Alias not_added = GoodAlias();
    not_added.has_copies = false;
    CHECK(Decide({{not_added, OneLevelCovering}}) == Upload::Guest);
    // Smaller than the image.
    const std::vector<ImageCopy> narrower{Whole(0, 1, 63, 32)};
    const std::vector<ImageCopy> shorter{Whole(0, 1, 64, 31)};
    CHECK(Decide({{GoodAlias(), narrower}}) == Upload::Guest);
    CHECK(Decide({{GoodAlias(), shorter}}) == Upload::Guest);
    Alias other_format = GoodAlias();
    other_format.image.format = 9;
    CHECK(Decide({{other_format, OneLevelCovering}}) == Upload::Guest);
    // The image has more levels than the copies cover.
    CHECK(Decide({{GoodAlias(), OneLevelCovering}}, Levels) == Upload::Guest);
    Alias sparse = GoodAlias();
    sparse.image.sparse = true;
    CHECK(Decide({{sparse, OneLevelCovering}}) == Upload::Guest);
    ImageFacts sparse_target = Target;
    sparse_target.sparse = true;
    CHECK(Decide({{GoodAlias(), OneLevelCovering}}, OneLevel, sparse_target) == Upload::Guest);
}

TEST_CASE("alias cover: P-2a keeps the covering clear first and the deferred upload", "[alias-cover]") {
    CHECK(DecideUpload(true, false, false, AliasCopyUpload::Skip) == Upload::SkippedCoveringClear);
    CHECK(DecideUpload(true, true, false, AliasCopyUpload::Skip) == Upload::SkippedCoveringClear);
    CHECK(DecideUpload(true, false, true, AliasCopyUpload::Skip) == Upload::SkippedCoveringClear);
    // An asynchronous decode lands after the copies: the upload stays.
    CHECK(Decide({{GoodAlias(), OneLevelCovering}}, OneLevel, Target, false, true) == Upload::Guest);
    CHECK(DecideUpload(false, false, false, AliasCopyUpload::Skip) == Upload::Guest);
}

TEST_CASE("alias cover: with alias_copy_upload=upload the image is uploaded as before P-2a", "[alias-cover]") {
    // docs/native-shader-gaps.md S16.37: the same covering alias that skips the upload by default.
    CHECK(Decide({{GoodAlias(), OneLevelCovering}}) == Upload::SkippedWholeAliasCopy);
    CHECK(Decide({{GoodAlias(), OneLevelCovering}}, OneLevel, Target, false, false, AliasCopyUpload::Upload) ==
          Upload::Guest);
    CHECK(DecideUpload(false, true, false, AliasCopyUpload::Upload) == Upload::Guest);
    // The covering clear is not this policy's: it still skips.
    CHECK(DecideUpload(true, true, false, AliasCopyUpload::Upload) == Upload::SkippedCoveringClear);
    CHECK(DecideUpload(true, false, false, AliasCopyUpload::Upload) == Upload::SkippedCoveringClear);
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
    CHECK(top.saturated);
    // The sides cover every creation, the ones past the list included.
    CHECK(top.min_side == 32);
    CHECK(top.max_side == 100 + RecreatedSizes::MaxSizesPerAddress + 9);
}

TEST_CASE("alias cover: an extreme size after the list is full still counts (Walk-B3)", "[alias-cover]") {
    // The reviewer's probe: 64 sizes of sides 100 to 163, then 1000x2000 at the same address.
    RecreatedSizes table;
    RecreatedSizes::Top top;
    for (u32 side = 100; side < 164; ++side) {
        top = table.Note(7, 0xA000, side, side);
    }
    CHECK_FALSE(top.saturated); // 64 kept: full, not yet saturated
    CHECK(top.distinct == 64);
    top = table.Note(7, 0xA000, 1000, 2000);
    CHECK(top.created == 65);
    CHECK(top.saturated);
    CHECK(top.distinct == 64);  // a lower bound now
    CHECK(top.min_side == 100);
    CHECK(top.max_side == 2000);
    CHECK(top.non_square == 0); // a lower bound: the 1000x2000 was not kept
    const std::string text = DescribeSizes(top);
    CHECK(text.find("at least 64 distinct sizes") != std::string::npos);
    CHECK(text.find("sides 100 to 2000") != std::string::npos);
    CHECK(text.find("at least 0 not square") != std::string::npos);
}

TEST_CASE("alias cover: a full list does not saturate on a size it already has", "[alias-cover]") {
    RecreatedSizes table;
    RecreatedSizes::Top top;
    for (u32 side = 1; side <= RecreatedSizes::MaxSizesPerAddress; ++side) {
        top = table.Note(1, 0x10, side, side + 1);
    }
    top = table.Note(1, 0x10, 5, 6); // kept already
    CHECK_FALSE(top.saturated);
    CHECK(top.distinct == RecreatedSizes::MaxSizesPerAddress);
    CHECK(top.non_square == RecreatedSizes::MaxSizesPerAddress);
    const std::string text = DescribeSizes(top);
    CHECK(text.find("at least") == std::string::npos);
    CHECK(text.find("64 distinct sizes") != std::string::npos);
}

TEST_CASE("alias cover: a new interval and a new top address start without the saturation", "[alias-cover]") {
    RecreatedSizes table;
    RecreatedSizes::Top top;
    for (u32 side = 1; side <= RecreatedSizes::MaxSizesPerAddress + 1; ++side) {
        top = table.Note(3, 0x20, side, side);
    }
    REQUIRE(top.saturated);
    // Another address overtakes it in the same interval: the top is that one, not saturated.
    for (u32 i = 0; i < RecreatedSizes::MaxSizesPerAddress + 2; ++i) {
        top = table.Note(3, 0x30, 8, 8);
    }
    CHECK(top.address == 0x30);
    CHECK_FALSE(top.saturated);
    CHECK(top.max_side == 8);
    // The next interval: the saturated address starts over.
    top = table.Note(4, 0x20, 2, 2);
    CHECK(top.address == 0x20);
    CHECK(top.created == 1);
    CHECK_FALSE(top.saturated);
    CHECK(top.min_side == 2);
    CHECK(top.max_side == 2);
}

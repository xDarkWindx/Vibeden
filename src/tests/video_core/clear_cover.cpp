// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// "The clear covers the image" and "the range lies inside": the two pure decisions of
// docs/gpu-contract-inventory.md 7.10.8 (D4) and 7.10.11, step 1, against the REAL video_core/texture_cache/clear_cover.h.
// What is not here, and has no harness: the wiring in the texture cache and in the two rasterizers (who fills the
// structures, the call of TransitionImageLayout, the order with the rescale). That is read in the review of the diff
// and seen through the counters of the `View resolution (P8)` line.

#include <cstdint>

#include <catch2/catch_test_macros.hpp>

#include "video_core/texture_cache/clear_cover.h"

namespace {

using namespace VideoCommon::ClearCover;

constexpr std::int64_t Unbounded = INT64_C(0x7fffffff);

/// A clear of every channel of color target 0 and of depth and stencil, no scissor, one layer.
Clear WholeClear() {
    Clear clear;
    clear.color_all_channels = true;
    clear.color_index = 0;
    clear.depth = true;
    clear.stencil = true;
    clear.stencil_mask = WholeStencilMask;
    clear.x0 = 0;
    clear.y0 = 0;
    clear.x1 = Unbounded;
    clear.y1 = Unbounded;
    clear.base_layer = 0;
    clear.layer_count = 1;
    return clear;
}

Target Color(std::uint32_t width, std::uint32_t height, std::uint32_t index = 0) {
    return Target{false, index, false, false, width, height, 1, 1, 1, 1};
}

Target DepthStencil(std::uint32_t width, std::uint32_t height, bool has_depth, bool has_stencil) {
    return Target{true, 0, has_depth, has_stencil, width, height, 1, 1, 1, 1};
}

constexpr Area Fb{1280, 720};

} // namespace

TEST_CASE("clear cover: a whole clear covers a one-level color target of the framebuffer's size", "[clear-cover]") {
    CHECK(Evaluate(WholeClear(), Fb, Color(1280, 720)) == Verdict::Covers);
    CHECK(Evaluate(WholeClear(), Fb, Color(1, 1)) == Verdict::Covers);
}

TEST_CASE("clear cover: a channel left out does not cover", "[clear-cover]") {
    Clear clear = WholeClear();
    clear.color_all_channels = false;
    CHECK(Evaluate(clear, Fb, Color(1280, 720)) == Verdict::ChannelOrAspect);
}

TEST_CASE("clear cover: another color target index does not cover", "[clear-cover]") {
    Clear clear = WholeClear();
    clear.color_index = 1;
    CHECK(Evaluate(clear, Fb, Color(1280, 720, 0)) == Verdict::ChannelOrAspect);
    CHECK(Evaluate(clear, Fb, Color(1280, 720, 1)) == Verdict::Covers);
    CHECK(Evaluate(WholeClear(), Fb, Color(1280, 720, 1)) == Verdict::ChannelOrAspect);
}

TEST_CASE("clear cover: a depth target is judged by Z and S and never by the color channels", "[clear-cover]") {
    Clear color_only = WholeClear();
    color_only.depth = false;
    color_only.stencil = false;
    CHECK(Evaluate(color_only, Fb, DepthStencil(1280, 720, true, false)) == Verdict::ChannelOrAspect);
    CHECK(Evaluate(color_only, Fb, DepthStencil(1280, 720, false, true)) == Verdict::ChannelOrAspect);

    Clear depth_only = WholeClear();
    depth_only.color_all_channels = false;
    depth_only.stencil = false;
    CHECK(Evaluate(depth_only, Fb, DepthStencil(1280, 720, true, false)) == Verdict::Covers);
    // The color index of a depth target means nothing.
    depth_only.color_index = 5;
    CHECK(Evaluate(depth_only, Fb, DepthStencil(1280, 720, true, false)) == Verdict::Covers);
}

TEST_CASE("clear cover: only Z on a format with stencil does not cover", "[clear-cover]") {
    Clear clear = WholeClear();
    clear.stencil = false;
    CHECK(Evaluate(clear, Fb, DepthStencil(1280, 720, true, true)) == Verdict::ChannelOrAspect);
    CHECK(Evaluate(WholeClear(), Fb, DepthStencil(1280, 720, true, true)) == Verdict::Covers);
}

TEST_CASE("clear cover: only S on a format with depth does not cover", "[clear-cover]") {
    Clear clear = WholeClear();
    clear.depth = false;
    CHECK(Evaluate(clear, Fb, DepthStencil(1280, 720, true, true)) == Verdict::ChannelOrAspect);
    CHECK(Evaluate(clear, Fb, DepthStencil(1280, 720, false, true)) == Verdict::Covers);
}

TEST_CASE("clear cover: a partial stencil mask does not cover", "[clear-cover]") {
    Clear clear = WholeClear();
    clear.stencil_mask = 0x7F;
    CHECK(Evaluate(clear, Fb, DepthStencil(1280, 720, true, true)) == Verdict::ChannelOrAspect);
    clear.stencil_mask = 0;
    CHECK(Evaluate(clear, Fb, DepthStencil(1280, 720, true, true)) == Verdict::ChannelOrAspect);
    clear.stencil_mask = 0x1FF;
    CHECK(Evaluate(clear, Fb, DepthStencil(1280, 720, true, true)) == Verdict::ChannelOrAspect);
    // The mask does not matter to a format without stencil.
    clear.stencil_mask = 0x7F;
    CHECK(Evaluate(clear, Fb, DepthStencil(1280, 720, true, false)) == Verdict::Covers);
}

TEST_CASE("clear cover: a depth target whose format has neither aspect does not cover", "[clear-cover]") {
    CHECK(Evaluate(WholeClear(), Fb, DepthStencil(1280, 720, false, false)) == Verdict::ChannelOrAspect);
}

TEST_CASE("clear cover: a scissor smaller than the image does not cover", "[clear-cover]") {
    Clear clear = WholeClear();
    clear.x1 = 1279;
    clear.y1 = 720;
    CHECK(Evaluate(clear, Fb, Color(1280, 720)) == Verdict::Area);
    clear.x1 = 1280;
    clear.y1 = 719;
    CHECK(Evaluate(clear, Fb, Color(1280, 720)) == Verdict::Area);
    clear.y1 = 720;
    CHECK(Evaluate(clear, Fb, Color(1280, 720)) == Verdict::Covers);
}

TEST_CASE("clear cover: a scissor that starts past the origin does not cover", "[clear-cover]") {
    Clear clear = WholeClear();
    clear.x0 = 1;
    CHECK(Evaluate(clear, Fb, Color(1280, 720)) == Verdict::Area);
    clear.x0 = 0;
    clear.y0 = 1;
    CHECK(Evaluate(clear, Fb, Color(1280, 720)) == Verdict::Area);
    clear.x0 = -4;
    clear.y0 = -4;
    CHECK(Evaluate(clear, Fb, Color(1280, 720)) == Verdict::Covers);
}

TEST_CASE("clear cover: an empty rectangle covers nothing", "[clear-cover]") {
    Clear clear = WholeClear();
    clear.x1 = 0;
    clear.y1 = 0;
    CHECK(Evaluate(clear, Fb, Color(1, 1)) == Verdict::Area);
}

TEST_CASE("clear cover: a framebuffer area smaller than the image does not cover", "[clear-cover]") {
    CHECK(Evaluate(WholeClear(), Area{1279, 720}, Color(1280, 720)) == Verdict::Area);
    CHECK(Evaluate(WholeClear(), Area{1280, 719}, Color(1280, 720)) == Verdict::Area);
    CHECK(Evaluate(WholeClear(), Area{0, 0}, Color(1280, 720)) == Verdict::Area);
    CHECK(Evaluate(WholeClear(), Area{1920, 1080}, Color(1280, 720)) == Verdict::Covers);
}

TEST_CASE("clear cover: two layers are covered only by a clear that reaches both", "[clear-cover]") {
    Target target = Color(1280, 720);
    target.layers = 2;
    CHECK(Evaluate(WholeClear(), Fb, target) == Verdict::LayersOrLevels);
    Clear clear = WholeClear();
    clear.layer_count = 2;
    CHECK(Evaluate(clear, Fb, target) == Verdict::Covers);
    clear.base_layer = 1;
    CHECK(Evaluate(clear, Fb, target) == Verdict::LayersOrLevels);
}

TEST_CASE("clear cover: a clear that starts at another layer does not cover a one-layer image", "[clear-cover]") {
    Clear clear = WholeClear();
    clear.base_layer = 1;
    CHECK(Evaluate(clear, Fb, Color(1280, 720)) == Verdict::LayersOrLevels);
}

TEST_CASE("clear cover: a clear of no layer does not cover", "[clear-cover]") {
    Clear clear = WholeClear();
    clear.layer_count = 0;
    CHECK(Evaluate(clear, Fb, Color(1280, 720)) == Verdict::LayersOrLevels);
    Target target = Color(1280, 720);
    target.layers = 0;
    CHECK(Evaluate(clear, Fb, target) == Verdict::LayersOrLevels);
}

TEST_CASE("clear cover: two levels do not cover", "[clear-cover]") {
    Target target = Color(1280, 720);
    target.levels = 2;
    CHECK(Evaluate(WholeClear(), Fb, target) == Verdict::LayersOrLevels);
    target.levels = 0;
    CHECK(Evaluate(WholeClear(), Fb, target) == Verdict::LayersOrLevels);
}

TEST_CASE("clear cover: a 3D image does not cover", "[clear-cover]") {
    Target target = Color(1280, 720);
    target.depth = 2;
    CHECK(Evaluate(WholeClear(), Fb, target) == Verdict::LayersOrLevels);
}

TEST_CASE("clear cover: several samples per texel do not cover", "[clear-cover]") {
    Target target = Color(1280, 720);
    target.samples = 4;
    CHECK(Evaluate(WholeClear(), Fb, target) == Verdict::Area);
}

TEST_CASE("clear cover: an image without texels does not cover", "[clear-cover]") {
    CHECK(Evaluate(WholeClear(), Fb, Color(0, 720)) == Verdict::Area);
    CHECK(Evaluate(WholeClear(), Fb, Color(1280, 0)) == Verdict::Area);
}

TEST_CASE("clear cover: the channel is reported before the layers and the layers before the area", "[clear-cover]") {
    Clear clear = WholeClear();
    clear.color_all_channels = false;
    clear.x1 = 1;
    Target target = Color(1280, 720);
    target.layers = 2;
    CHECK(Evaluate(clear, Fb, target) == Verdict::ChannelOrAspect);
    clear.color_all_channels = true;
    CHECK(Evaluate(clear, Fb, target) == Verdict::LayersOrLevels);
}

TEST_CASE("range inside: equal and contained ranges are inside", "[clear-cover]") {
    CHECK(RangeInside(0x1000, 0x2000, 0x1000, 0x2000));
    CHECK(RangeInside(0x1400, 0x1800, 0x1000, 0x2000));
    CHECK(RangeInside(0x1000, 0x1001, 0x1000, 0x2000));
    CHECK(RangeInside(0x1fff, 0x2000, 0x1000, 0x2000));
}

TEST_CASE("range inside: a larger range is not inside", "[clear-cover]") {
    CHECK_FALSE(RangeInside(0x1000, 0x2001, 0x1000, 0x2000));
    CHECK_FALSE(RangeInside(0x0fff, 0x2000, 0x1000, 0x2000));
    CHECK_FALSE(RangeInside(0x0800, 0x2800, 0x1000, 0x2000));
}

TEST_CASE("range inside: a shifted range is not inside", "[clear-cover]") {
    CHECK_FALSE(RangeInside(0x1800, 0x2800, 0x1000, 0x2000));
    CHECK_FALSE(RangeInside(0x0800, 0x1800, 0x1000, 0x2000));
    CHECK_FALSE(RangeInside(0x2000, 0x3000, 0x1000, 0x2000));
    CHECK_FALSE(RangeInside(0x0000, 0x1000, 0x1000, 0x2000));
}

TEST_CASE("range inside: an empty or inverted range is inside nothing", "[clear-cover]") {
    CHECK_FALSE(RangeInside(0x1800, 0x1800, 0x1000, 0x2000));
    CHECK_FALSE(RangeInside(0x1800, 0x1400, 0x1000, 0x2000));
}

TEST_CASE("discard candidate: an idle image is taken, and every reason alone leaves it out", "[clear-cover]") {
    CHECK(Discardable(Candidate{}));
    CHECK_FALSE(Discardable(Candidate{.sparse = true}));
    CHECK_FALSE(Discardable(Candidate{.remapped = true}));
    CHECK_FALSE(Discardable(Candidate{.asynchronous_decode = true}));
}

// 7.10-B7: QueueAsyncUnswizzle sets IsDecoding without AsynchronousDecode and keeps the image id in the unswizzle
// queue; DeleteImage does not purge that queue, so deleting this image would leave the queue on a freed slot.
TEST_CASE("discard candidate: work in flight without an asynchronous decode is left out", "[clear-cover]") {
    CHECK_FALSE(Discardable(Candidate{.decoding = true}));
    CHECK_FALSE(Discardable(Candidate{.asynchronous_decode = true, .decoding = true}));
    // the idle state beside it, so the case tells the two apart
    CHECK(Discardable(Candidate{.decoding = false}));
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// DC3-F1 (docs/critical-path-study.md 10.171 item 3, 10.172 item 1): the pure part of the reading the texture cache
// (CreateImageView) and a posted dispatch's written images (TryPostDispatch) share, ResolveTextureEntry in
// video_core/texture_cache/image_info.h: the view header (TextureViewHeader) and the image address taken from it
// (TextureImageAddress). The image info and its size (image_info.cpp, util.cpp) are the case of image_overlap.cpp, which
// only tests.exe builds. Run by tools/cq-harness and by tests.exe. Does not cover the wiring in the two callers.

#include <catch2/catch_test_macros.hpp>

#include "video_core/texture_cache/image_info.h"

namespace {

using Entry = Tegra::Texture::TICEntry;
using Tegra::Texture::TextureType;

// An entry with base layer 33 in its layer base bits, the bits a native title's header carries as bookkeeping.
Entry EntryWithLayerBase(TextureType type) {
    Entry raw{};
    raw.texture_type.Assign(type);
    raw.address_high.Assign(0x81);
    raw.address_low = 0x870000;
    raw.layer_base_0_2.Assign(1);
    raw.layer_base_3_7.Assign(4);
    return raw;
}

constexpr u32 kLayerStride = 0x10000;

} // namespace

TEST_CASE("texture entry image: a native Texture3D entry names its own address, as the cache and a posted dispatch read it",
          "[texture-entry-image]") {
    const Entry raw = EntryWithLayerBase(TextureType::Texture3D);
    REQUIRE(raw.BaseLayer() == 33);
    const Entry header = VideoCommon::TextureViewHeader(raw, true);
    CHECK(header.BaseLayer() == 0); // ImageInfo asserted BaseLayer() == 0 for Texture3D on the raw entry (10.170)
    CHECK(header.Address() == raw.Address());
    CHECK(VideoCommon::TextureImageAddress(header, false, kLayerStride) == raw.Address());
    // The raw entry would name an address 33 layers below the image: the range the back thread marked before DC3-F1.
    CHECK(VideoCommon::TextureImageAddress(raw, false, kLayerStride) != raw.Address());
}

TEST_CASE("texture entry image: a non-native array entry keeps its layer base, and the image starts that many layers "
          "below",
          "[texture-entry-image]") {
    const Entry raw = EntryWithLayerBase(TextureType::Texture2DArray);
    const Entry header = VideoCommon::TextureViewHeader(raw, false);
    CHECK(header == raw);
    CHECK(VideoCommon::TextureImageAddress(header, false, kLayerStride) == raw.Address() - u64{33} * kLayerStride);
    // Native: the same entry names the image at its own address.
    CHECK(VideoCommon::TextureImageAddress(VideoCommon::TextureViewHeader(raw, true), false, kLayerStride) ==
          raw.Address());
}

TEST_CASE("texture entry image: a buffer entry keeps its own address whatever its layer base bits",
          "[texture-entry-image]") {
    const Entry raw = EntryWithLayerBase(TextureType::Texture1DBuffer);
    CHECK(VideoCommon::TextureImageAddress(VideoCommon::TextureViewHeader(raw, false), true, kLayerStride) ==
          raw.Address());
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// video_core/texture_cache/depth_color_conversion.h: the converter of every (destination, source) view format pair of a
// copy between a depth and a colour image, and the A8B8G8R8 views of a 4-byte colour image aliased with X8_D24 (ported
// from Frizti/Fritchii fritchii-v5.8.4, 4f5c531). Built in the cloud by tools/native-shader-harness/ir_suite.sh with
// NATIVE_IR_TEST=depth_color_conversion.cpp (surface.h needs the logger and assert objects that suite links).

#include <array>
#include <cstddef>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "video_core/surface.h"
#include "video_core/texture_cache/depth_color_conversion.h"

namespace {
using VideoCommon::AliasConversionFormat;
using VideoCommon::DepthColorConversion;
using VideoCommon::SelectDepthColorConversion;
using VideoCore::Surface::MaxPixelFormat;
using VideoCore::Surface::PixelFormat;
using enum DepthColorConversion;

struct Pair {
    PixelFormat dst;
    PixelFormat src;
    DepthColorConversion conversion;
};

// Every pair with a converter, written out: the eighteen the Vulkan runtime had before the port and the two of X8_D24.
constexpr std::array PAIRS{
    Pair{PixelFormat::R16_UNORM, PixelFormat::D16_UNORM, D16ToR16},
    Pair{PixelFormat::A8B8G8R8_SRGB, PixelFormat::D32_FLOAT, D32FToABGR8},
    Pair{PixelFormat::B8G8R8A8_SRGB, PixelFormat::D32_FLOAT, D32FToABGR8},
    Pair{PixelFormat::B8G8R8A8_UNORM, PixelFormat::D32_FLOAT, D32FToABGR8},
    Pair{PixelFormat::A8B8G8R8_UNORM, PixelFormat::X8_D24_UNORM, X8D24ToABGR8},
    Pair{PixelFormat::A8B8G8R8_UNORM, PixelFormat::S8_UINT_D24_UNORM, D24S8ToABGR8},
    Pair{PixelFormat::A8B8G8R8_UNORM, PixelFormat::D24_UNORM_S8_UINT, S8D24ToABGR8},
    Pair{PixelFormat::A8B8G8R8_UNORM, PixelFormat::D32_FLOAT, D32FToABGR8},
    Pair{PixelFormat::R32_FLOAT, PixelFormat::D32_FLOAT, D32ToR32},
    Pair{PixelFormat::D16_UNORM, PixelFormat::R16_UNORM, R16ToD16},
    Pair{PixelFormat::X8_D24_UNORM, PixelFormat::A8B8G8R8_UNORM, ABGR8ToX8D24},
    Pair{PixelFormat::S8_UINT_D24_UNORM, PixelFormat::A8B8G8R8_UNORM, ABGR8ToD24S8},
    Pair{PixelFormat::S8_UINT_D24_UNORM, PixelFormat::B8G8R8A8_UNORM, ABGR8ToD24S8},
    Pair{PixelFormat::D32_FLOAT, PixelFormat::A8B8G8R8_UNORM, ABGR8ToD32F},
    Pair{PixelFormat::D32_FLOAT, PixelFormat::B8G8R8A8_UNORM, ABGR8ToD32F},
    Pair{PixelFormat::D32_FLOAT, PixelFormat::A8B8G8R8_SRGB, ABGR8ToD32F},
    Pair{PixelFormat::D32_FLOAT, PixelFormat::B8G8R8A8_SRGB, ABGR8ToD32F},
    Pair{PixelFormat::D32_FLOAT, PixelFormat::R32_FLOAT, R32ToD32},
    Pair{PixelFormat::D24_UNORM_S8_UINT, PixelFormat::A8B8G8R8_UNORM, ABGR8ToD24S8},
    Pair{PixelFormat::D24_UNORM_S8_UINT, PixelFormat::B8G8R8A8_UNORM, ABGR8ToD24S8},
    Pair{PixelFormat::D24_UNORM_S8_UINT, PixelFormat::A8B8G8R8_SRGB, ABGR8ToD24S8},
    Pair{PixelFormat::D24_UNORM_S8_UINT, PixelFormat::B8G8R8A8_SRGB, ABGR8ToD24S8},
};
} // Anonymous namespace

TEST_CASE("Every depth and colour view pair takes its converter, and no other pair takes one", "[depth-color-conversion]") {
    std::size_t with_converter{};
    for (std::size_t dst = 0; dst < MaxPixelFormat; ++dst) {
        for (std::size_t src = 0; src < MaxPixelFormat; ++src) {
            const auto dst_format = static_cast<PixelFormat>(dst);
            const auto src_format = static_cast<PixelFormat>(src);
            DepthColorConversion expected{None};
            for (const Pair& pair : PAIRS) {
                if (pair.dst == dst_format && pair.src == src_format) expected = pair.conversion;
            }
            INFO("dst " << dst << " src " << src);
            REQUIRE(SelectDepthColorConversion(dst_format, src_format) == expected);
            with_converter += expected != None ? 1 : 0;
        }
    }
    REQUIRE(with_converter == PAIRS.size());
}

TEST_CASE("X8_D24 converts to and from A8B8G8R8, both ways", "[depth-color-conversion]") {
    // The two pairs the port adds (Fritchii 4f5c531): before it both fell through to "no conversion".
    REQUIRE(SelectDepthColorConversion(PixelFormat::A8B8G8R8_UNORM, PixelFormat::X8_D24_UNORM) == X8D24ToABGR8);
    REQUIRE(SelectDepthColorConversion(PixelFormat::X8_D24_UNORM, PixelFormat::A8B8G8R8_UNORM) == ABGR8ToX8D24);
    // Only through the UNORM view: the sRGB and BGR orders would reorder or re-encode the depth bytes.
    REQUIRE(SelectDepthColorConversion(PixelFormat::X8_D24_UNORM, PixelFormat::A8B8G8R8_SRGB) == None);
    REQUIRE(SelectDepthColorConversion(PixelFormat::X8_D24_UNORM, PixelFormat::B8G8R8A8_UNORM) == None);
    REQUIRE(SelectDepthColorConversion(PixelFormat::B8G8R8A8_UNORM, PixelFormat::X8_D24_UNORM) == None);
    REQUIRE(SelectDepthColorConversion(PixelFormat::R32_FLOAT, PixelFormat::X8_D24_UNORM) == None);
}

TEST_CASE("A 4-byte colour image aliased with X8_D24 is viewed as A8B8G8R8_UNORM, and nothing else changes",
          "[depth-color-conversion]") {
    std::size_t changed{};
    for (std::size_t format = 0; format < MaxPixelFormat; ++format) {
        for (std::size_t other = 0; other < MaxPixelFormat; ++other) {
            const auto format_value = static_cast<PixelFormat>(format);
            const auto other_value = static_cast<PixelFormat>(other);
            const bool colour = format_value < PixelFormat::MaxColorFormat;
            const bool four_bytes = VideoCore::Surface::BytesPerBlock(format_value) == 4;
            const PixelFormat expected = other_value == PixelFormat::X8_D24_UNORM && colour && four_bytes
                                             ? PixelFormat::A8B8G8R8_UNORM
                                             : format_value;
            INFO("format " << format << " other " << other);
            REQUIRE(AliasConversionFormat(format_value, other_value) == expected);
            changed += expected != format_value ? 1 : 0;
        }
    }
    // The cases the alias meets, by name.
    REQUIRE(AliasConversionFormat(PixelFormat::R32_FLOAT, PixelFormat::X8_D24_UNORM) == PixelFormat::A8B8G8R8_UNORM);
    REQUIRE(AliasConversionFormat(PixelFormat::R16G16_FLOAT, PixelFormat::X8_D24_UNORM) == PixelFormat::A8B8G8R8_UNORM);
    REQUIRE(AliasConversionFormat(PixelFormat::A8B8G8R8_SRGB, PixelFormat::X8_D24_UNORM) == PixelFormat::A8B8G8R8_UNORM);
    REQUIRE(AliasConversionFormat(PixelFormat::R16_UNORM, PixelFormat::X8_D24_UNORM) == PixelFormat::R16_UNORM);
    REQUIRE(AliasConversionFormat(PixelFormat::R16G16B16A16_FLOAT, PixelFormat::X8_D24_UNORM) ==
            PixelFormat::R16G16B16A16_FLOAT);
    REQUIRE(AliasConversionFormat(PixelFormat::X8_D24_UNORM, PixelFormat::R32_FLOAT) == PixelFormat::X8_D24_UNORM);
    REQUIRE(AliasConversionFormat(PixelFormat::R32_FLOAT, PixelFormat::D32_FLOAT) == PixelFormat::R32_FLOAT);
    REQUIRE(changed > 0);
}

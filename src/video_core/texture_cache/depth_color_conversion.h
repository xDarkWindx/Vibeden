// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Which shader conversion a copy between a depth image and a colour image of the same bytes takes
// (TextureCache::CopyImage, when the two format types differ, and TextureCacheRuntime::ConvertImage).
// Before this header a pair with no converter was dropped with a debug-level line: the destination
// kept its old contents and nothing said so in a normal log. The pairs are the ones the Vulkan
// runtime had, plus X8_D24_UNORM <-> A8B8G8R8_UNORM, ported from Frizti/Fritchii fritchii-v5.8.4
// (4f5c531): renderer_vulkan/vk_texture_cache.cpp, TextureCacheRuntime::ConvertImage, and
// texture_cache/conversion.h, GetAliasConversionFormat. X8Z24 is the 24-bit depth format of the
// Switch 2 depth targets; a 4-byte colour alias of one now goes through A8B8G8R8_UNORM views.

#pragma once

#include "video_core/surface.h"

namespace VideoCommon {

enum class DepthColorConversion {
    None, ///< No converter for the pair: the caller says so (nothing is copied)
    D16ToR16,
    D32FToABGR8,
    X8D24ToABGR8,
    D24S8ToABGR8,
    S8D24ToABGR8,
    D32ToR32,
    R16ToD16,
    ABGR8ToX8D24,
    ABGR8ToD24S8,
    ABGR8ToD32F,
    R32ToD32,
};

/// The format a view of `format` takes when it is copied to or from an image of `other_format` by
/// a shader conversion. A 4-byte colour image aliased with an X8_D24 image is read and written
/// through A8B8G8R8_UNORM, the layout the X8D24 converters pack the 24 depth bits in (bytes 0 to 2,
/// low byte first). Any other pair keeps its format. As Fritchii's GetAliasConversionFormat.
[[nodiscard]] constexpr VideoCore::Surface::PixelFormat AliasConversionFormat(
    VideoCore::Surface::PixelFormat format, VideoCore::Surface::PixelFormat other_format) noexcept {
    using VideoCore::Surface::PixelFormat;
    if (other_format == PixelFormat::X8_D24_UNORM && format < PixelFormat::MaxColorFormat &&
        VideoCore::Surface::BytesPerBlock(format) == 4) {
        return PixelFormat::A8B8G8R8_UNORM;
    }
    return format;
}

/// The converter for a copy into a view of `dst` from a view of `src` (the view formats, after
/// AliasConversionFormat). None when there is none.
[[nodiscard]] constexpr DepthColorConversion SelectDepthColorConversion(
    VideoCore::Surface::PixelFormat dst, VideoCore::Surface::PixelFormat src) noexcept {
    using VideoCore::Surface::PixelFormat;
    using enum DepthColorConversion;
    const auto any_abgr8 = [src](bool srgb) {
        return src == PixelFormat::A8B8G8R8_UNORM || src == PixelFormat::B8G8R8A8_UNORM ||
               (srgb && (src == PixelFormat::A8B8G8R8_SRGB || src == PixelFormat::B8G8R8A8_SRGB));
    };
    switch (dst) {
    case PixelFormat::R16_UNORM:
        return src == PixelFormat::D16_UNORM ? D16ToR16 : None;
    case PixelFormat::A8B8G8R8_SRGB:
    case PixelFormat::B8G8R8A8_SRGB:
    case PixelFormat::B8G8R8A8_UNORM:
        return src == PixelFormat::D32_FLOAT ? D32FToABGR8 : None;
    case PixelFormat::A8B8G8R8_UNORM:
        switch (src) {
        case PixelFormat::X8_D24_UNORM:
            return X8D24ToABGR8;
        case PixelFormat::S8_UINT_D24_UNORM:
            return D24S8ToABGR8;
        case PixelFormat::D24_UNORM_S8_UINT:
            return S8D24ToABGR8;
        case PixelFormat::D32_FLOAT:
            return D32FToABGR8;
        default:
            return None;
        }
    case PixelFormat::R32_FLOAT:
        return src == PixelFormat::D32_FLOAT ? D32ToR32 : None;
    case PixelFormat::D16_UNORM:
        return src == PixelFormat::R16_UNORM ? R16ToD16 : None;
    case PixelFormat::X8_D24_UNORM:
        return src == PixelFormat::A8B8G8R8_UNORM ? ABGR8ToX8D24 : None;
    case PixelFormat::S8_UINT_D24_UNORM:
        return any_abgr8(false) ? ABGR8ToD24S8 : None;
    case PixelFormat::D32_FLOAT:
        if (any_abgr8(true)) {
            return ABGR8ToD32F;
        }
        return src == PixelFormat::R32_FLOAT ? R32ToD32 : None;
    case PixelFormat::D24_UNORM_S8_UINT:
        return any_abgr8(true) ? ABGR8ToD24S8 : None;
    default:
        return None;
    }
}

} // namespace VideoCommon

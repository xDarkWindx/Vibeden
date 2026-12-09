// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Helpers for byte-addressed 32-bit surface stores (SUST.D.BA.2D), ported from zortos293/lichii nx2.

#pragma once

#include <optional>
#include "common/common_types.h"
#include "shader_recompiler/shader_info.h"

namespace Shader {

constexpr bool IsByteAddressed32BitColorFormat(TexturePixelFormat format) noexcept {
    switch (format) {
    case TexturePixelFormat::R32_UINT:
    case TexturePixelFormat::R32_SINT:
    case TexturePixelFormat::R32_FLOAT:
    case TexturePixelFormat::R16G16_UNORM:
    case TexturePixelFormat::R16G16_FLOAT:
    case TexturePixelFormat::R16G16_UINT:
    case TexturePixelFormat::R16G16_SINT:
    case TexturePixelFormat::R16G16_SNORM:
    case TexturePixelFormat::A8B8G8R8_UNORM:
    case TexturePixelFormat::A8B8G8R8_SNORM:
    case TexturePixelFormat::A8B8G8R8_SINT:
    case TexturePixelFormat::A8B8G8R8_UINT:
        return true;
    default:
        return false;
    }
}

struct PackedImageExtent {
    u32 width;
    u32 height;
};

constexpr std::optional<PackedImageExtent> PackedByteAddressedExtent(u32 width, u32 height) noexcept {
    if (width == 0 || height == 0 || (width & 1U) != 0) {
        return std::nullopt;
    }
    return PackedImageExtent{width / 2U, height};
}

} // namespace Shader

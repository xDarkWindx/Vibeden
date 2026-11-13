// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <string_view>

#include "video_core/surface.h"
#include "video_core/textures/texture.h"

namespace VideoCommon {

/// Who asks for the pixel format of a texture descriptor (S15.58 item 5): an image made from it, a view of it, or a
/// shader translated against it. Said in the log and counted when the descriptor names no format.
enum class FormatLookupOrigin : u8 { Image, View, Shader, Count };

[[nodiscard]] constexpr std::string_view Name(FormatLookupOrigin origin) {
    switch (origin) {
    case FormatLookupOrigin::Image:
        return "image";
    case FormatLookupOrigin::View:
        return "image view";
    case FormatLookupOrigin::Shader:
        return "shader translation";
    case FormatLookupOrigin::Count:
        break;
    }
    return "unknown";
}

using FormatOriginTotals = std::array<std::atomic<u64>, static_cast<std::size_t>(FormatLookupOrigin::Count)>;

/// Process totals of descriptors read with format 0 (a TIC entry that names no format, as an unused or cleared one), by
/// origin. They used to raise a soft assert with no origin; the format read is A8B8G8R8_UNORM, as before.
inline FormatOriginTotals null_texture_formats{};

struct NullFormatNote {
    u64 total;
    bool log;
};

/// Counts one descriptor with format 0 for `origin`: its running total and whether to log it (the first 8 of each
/// origin, then every power of two; the line carries the total).
[[nodiscard]] inline NullFormatNote NoteNullTextureFormat(FormatOriginTotals& totals, FormatLookupOrigin origin) {
    const u64 total = ++totals[static_cast<std::size_t>(origin)];
    return {total, total <= 8 || (total & (total - 1)) == 0};
}

VideoCore::Surface::PixelFormat PixelFormatFromTextureInfo(
    Tegra::Texture::TextureFormat format, Tegra::Texture::ComponentType red_component,
    Tegra::Texture::ComponentType green_component, Tegra::Texture::ComponentType blue_component,
    Tegra::Texture::ComponentType alpha_component, bool is_srgb, FormatLookupOrigin origin) noexcept;

} // namespace VideoCommon

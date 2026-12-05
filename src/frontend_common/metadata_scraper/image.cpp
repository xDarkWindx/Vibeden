// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "frontend_common/metadata_scraper/image.h"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <vector>

#include <fmt/format.h>

#include "common/stb.h"

namespace MetadataScraper {

namespace {

// Pixels a JPEG may have before it is decoded to be shrunk: bounds the RGB buffer to 192 MiB.
constexpr std::uint64_t max_decoded_pixels = 64ULL * 1024 * 1024;

bool StartsWith(const std::string& bytes, std::string_view magic) {
    return std::string_view(bytes).starts_with(magic);
}

std::uint32_t BigEndian32(const std::string& bytes, std::size_t at) {
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        value = (value << 8) | static_cast<unsigned char>(bytes[at + i]);
    }
    return value;
}

void AppendBytes(void* context, void* data, int size) {
    auto* out = static_cast<std::string*>(context);
    out->append(static_cast<const char*>(data), static_cast<std::size_t>(size));
}

} // namespace

std::optional<PreparedImage> PrepareImage(std::string bytes, std::string& error) {
    if (bytes.size() > max_image_bytes) {
        error = fmt::format("image of {} bytes is over the {} byte limit", bytes.size(),
                            max_image_bytes);
        return std::nullopt;
    }
    if (StartsWith(bytes, std::string_view("\x89PNG\r\n\x1A\n", 8))) {
        // The first chunk of a PNG is IHDR: width and height, big-endian, at bytes 16 and 20.
        if (bytes.size() < 24 || bytes.compare(12, 4, "IHDR") != 0) {
            error = "PNG without an IHDR header";
            return std::nullopt;
        }
        const auto width = BigEndian32(bytes, 16);
        const auto height = BigEndian32(bytes, 20);
        if (width == 0 || height == 0) {
            error = "PNG of size zero";
            return std::nullopt;
        }
        constexpr auto side = static_cast<std::uint32_t>(max_image_side);
        if (width > side || height > side) {
            error = fmt::format("PNG of {}x{} is over {} px per axis and cannot be shrunk in this "
                                "build (stb decodes JPEG only)",
                                width, height, max_image_side);
            return std::nullopt;
        }
        return PreparedImage{"png", std::move(bytes), std::nullopt};
    }
    if (!StartsWith(bytes, std::string_view("\xFF\xD8\xFF", 3))) {
        error = "not a PNG or JPEG image";
        return std::nullopt;
    }
    const auto* data = reinterpret_cast<const stbi_uc*>(bytes.data());
    const int length = static_cast<int>(bytes.size());
    int width = 0;
    int height = 0;
    int channels = 0;
    if (stbi_info_from_memory(data, length, &width, &height, &channels) == 0 || width <= 0 ||
        height <= 0) {
        error = "JPEG header could not be read";
        return std::nullopt;
    }
    if (width <= max_image_side && height <= max_image_side) {
        return PreparedImage{"jpg", std::move(bytes), std::nullopt};
    }
    if (static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height) >
        max_decoded_pixels) {
        error = fmt::format("JPEG of {}x{} is too large to shrink", width, height);
        return std::nullopt;
    }
    stbi_uc* pixels = stbi_load_from_memory(data, length, &width, &height, &channels, STBI_rgb);
    if (pixels == nullptr) {
        error = "JPEG could not be decoded";
        return std::nullopt;
    }
    const double scale = static_cast<double>(max_image_side) / std::max(width, height);
    const int out_width = std::clamp(static_cast<int>(width * scale), 1, max_image_side);
    const int out_height = std::clamp(static_cast<int>(height * scale), 1, max_image_side);
    std::vector<unsigned char> shrunk(static_cast<std::size_t>(out_width) *
                                      static_cast<std::size_t>(out_height) * STBI_rgb);
    const int resized = stbir_resize_uint8_srgb(pixels, width, height, 0, shrunk.data(), out_width,
                                                out_height, 0, STBI_rgb,
                                                STBIR_ALPHA_CHANNEL_NONE, 0);
    stbi_image_free(pixels);
    std::string encoded;
    if (resized == 0 || stbi_write_jpg_to_func(AppendBytes, &encoded, out_width, out_height,
                                               STBI_rgb, shrunk.data(), 90) == 0) {
        error = "JPEG could not be shrunk";
        return std::nullopt;
    }
    return PreparedImage{"jpg", std::move(encoded),
                         fmt::format("shrunk from {}x{} to {}x{}", width, height, out_width,
                                     out_height)};
}

} // namespace MetadataScraper

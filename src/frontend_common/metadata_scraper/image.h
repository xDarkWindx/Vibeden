// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <optional>
#include <string>

namespace MetadataScraper {

// The catalog's limits on an image (library_metadata.cpp IsLibraryImage).
constexpr int max_image_side = 4096;
constexpr std::size_t max_image_bytes = 16 * 1024 * 1024;

struct PreparedImage {
    std::string extension; // png or jpg, from the bytes, not from the URL
    std::string bytes;
    std::optional<std::string> note; // set when the image was shrunk
};

// Checks a downloaded image and keeps it within max_image_side per axis (8.24 item 4). A JPEG over
// the limit is decoded, shrunk keeping its proportion and encoded again with the existing stb. A
// PNG over the limit is refused: this build's stb decodes JPEG only (common/stb.h), and turning PNG
// decoding on there would change what the emulated services accept. nullopt with `error` on
// anything that is not a PNG or JPEG the catalog would read.
[[nodiscard]] std::optional<PreparedImage> PrepareImage(std::string bytes, std::string& error);

} // namespace MetadataScraper

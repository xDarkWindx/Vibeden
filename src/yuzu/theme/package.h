// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "yuzu/theme/manifest.h"

namespace DesktopTheme {

// The packages in the executable (8.12 item 1). Classic first: it is the fallback of the interface
// and library layers. The overlay packages follow; overlay-padrao (DefaultOverlayPackage) is the
// fallback of the overlay layer. Every other package is data in <exe dir>/themes/ or the player's
// themes/ folder.
inline constexpr std::array<std::string_view, 6> BuiltinIds{
    "classic", "overlay-padrao", "neon", "flat", "compacto", "vidro",
};

[[nodiscard]] bool IsBuiltinId(std::string_view id);

using ResourceMap = std::map<std::string, std::filesystem::path, std::less<>>;

struct PackageEntry {
    Manifest manifest;
    std::filesystem::path listed_dir; // the folder as the themes/ listing named it (may be a link)
    std::filesystem::path root;       // its canonical target: resources are contained in this
    std::filesystem::path manifest_path;
    // Canonical, validated path of every local resource, keyed by the JSON path that names it (for
    // example "$.ui.style.icons.play" or "$.ui.style.font"). Consumers open only files from this map and
    // never compose root / relative path again, so a swap after validation cannot widen what is read.
    ResourceMap resources;
    std::vector<Warning> warnings;
};

struct PackageProblem {
    std::string package;
    std::filesystem::path file;
    std::string json_path;
    std::string message;
};

struct DiscoveryResult {
    std::vector<PackageEntry> packages;
    std::vector<PackageProblem> problems;
};

using ImageDecodeValidator = bool (*)(const std::filesystem::path&, std::string& error);
// Reads the first bytes (at least four) of a built-in resource into `head`; false with `error` when it
// cannot be opened. The catalog passes a Qt reader of ":/" paths.
using FontHeadReader = bool (*)(const std::filesystem::path&, std::string& head, std::string& error);

[[nodiscard]] std::variant<PackageEntry, PackageProblem> LoadPackage(
    const std::filesystem::path& package_dir, ImageDecodeValidator image_validator = nullptr);

// A package shipped in the Qt resources at ":/themes/<expected_id>/". The manifest goes through the same
// reader and 4.0e policy as an external one; its images (icons, background, frame, package sources)
// are checked by `image_validator`, which reads the resource path, and listed in `resources` under
// the same keys. Its font files (the style's and the looks', 8.6 item 6) are checked by the signature
// `font_reader` reads from the resource. A missing or undecodable image, a font file that is missing or
// is no font, or an ID that is not the folder's is a problem: the package is left out instead of
// loading half of it.
[[nodiscard]] std::variant<PackageEntry, PackageProblem> LoadBuiltinPackage(
    std::string_view bytes, std::string_view expected_id, ImageDecodeValidator image_validator,
    FontHeadReader font_reader = nullptr);

[[nodiscard]] DiscoveryResult DiscoverPackages(const std::filesystem::path& themes_dir,
                                               ImageDecodeValidator image_validator = nullptr);

} // namespace DesktopTheme

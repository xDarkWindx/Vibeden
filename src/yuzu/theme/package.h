// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "yuzu/theme/manifest.h"

namespace DesktopTheme {

inline constexpr std::array<std::string_view, 3> BuiltinIds{
    "classic",
    "studio",
    "lounge",
};

[[nodiscard]] bool IsBuiltinId(std::string_view id);

struct PackageEntry {
    Manifest manifest;
    std::filesystem::path root;
    std::filesystem::path manifest_path;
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

[[nodiscard]] std::variant<PackageEntry, PackageProblem> LoadPackage(
    const std::filesystem::path& package_dir);

[[nodiscard]] DiscoveryResult DiscoverPackages(const std::filesystem::path& themes_dir);

} // namespace DesktopTheme

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <optional>
#include <string_view>
#include <vector>

#include "yuzu/theme/choice.h"
#include "yuzu/theme/manifest.h"
#include "yuzu/theme/package.h"

namespace DesktopTheme {

struct CatalogWarning {
    std::string package;
    std::filesystem::path file;
    Warning warning;
};

struct Catalog {
    std::vector<Manifest> manifests; // built-in first, then the external packages that loaded
    std::vector<PackageEntry> externals;
    std::vector<PackageProblem> problems;
    std::vector<CatalogWarning> warnings;
    std::map<std::string, std::size_t, std::less<>> warning_counts;
    std::optional<Error> builtin_error; // the shipped Classic did not parse: a build defect
};

// Resource maps of the external packages keyed by package ID, for ThemeHost::SetPackages.
[[nodiscard]] std::map<std::string, ResourceMap> ResourceIndex(const Catalog& catalog);

// `classic_bytes` is the shipped theme.json of the built-in Classic package; `themes_dir` is the
// user's themes/ folder (missing is fine).
[[nodiscard]] Catalog BuildCatalog(std::string_view classic_bytes,
                                   const std::filesystem::path& themes_dir,
                                   ImageDecodeValidator image_validator = nullptr);

// With no saved variant, the saved list mode picks one: "grid" and "carousel" name a variant of the
// library layer when the package has one; "tree" (and any other mode) is the base layout.
[[nodiscard]] ThemeChoice ChoiceForMode(ThemeChoice choice, std::string_view mode_name,
                                        const std::vector<Manifest>& manifests);

} // namespace DesktopTheme

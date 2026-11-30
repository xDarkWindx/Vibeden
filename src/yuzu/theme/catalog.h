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
    std::vector<PackageEntry> builtins; // the shipped packages that loaded, with their resources
    std::vector<PackageEntry> externals;
    std::vector<PackageProblem> problems;
    std::vector<CatalogWarning> warnings;
    std::map<std::string, std::size_t, std::less<>> warning_counts;
    // The first shipped package (the fallback of every layer) did not load: a build defect.
    std::optional<Error> builtin_error;
};

// Resource maps of the built-in and external packages keyed by package ID, for ThemeHost::SetPackages.
[[nodiscard]] std::map<std::string, ResourceMap> ResourceIndex(const Catalog& catalog);

// `classic_bytes` is the shipped theme.json of the built-in Classic package; `themes_dir` is the
// user's themes/ folder (missing is fine).
// One shipped package: its folder name under ":/themes/" and the bytes of its theme.json.
struct BuiltinSource {
    std::string id;
    std::string bytes;
};

// `builtins` are the shipped packages, the fallback first (Classic); a later one that fails is left
// out with a problem. `themes_dir` is the user's themes/ folder (missing is fine).
// `font_reader` reads the font files of the built-ins (LoadBuiltinPackage).
[[nodiscard]] Catalog BuildCatalog(const std::vector<BuiltinSource>& builtins,
                                   const std::filesystem::path& themes_dir,
                                   ImageDecodeValidator image_validator = nullptr,
                                   FontHeadReader font_reader = nullptr);
// The shipped Classic alone (its theme.json bytes), for callers without the other built-ins.
[[nodiscard]] Catalog BuildCatalog(std::string_view classic_bytes,
                                   const std::filesystem::path& themes_dir,
                                   ImageDecodeValidator image_validator = nullptr);

// 8.6 item 5: picking the interface of a package that also brings a library or an overlay layer takes
// those along, once, at the pick (each on its defaults); afterwards each layer changes on its own.
struct InterfacePick {
    ThemeChoice choice;
    bool library{false}; // the library layer came along
    bool overlay{false}; // the overlay layer came along
};
[[nodiscard]] InterfacePick PickInterface(ThemeChoice choice, std::string_view ui_id,
                                          const std::vector<Manifest>& manifests);
// The log line of a pick that took layers along; empty when none came.
[[nodiscard]] std::string JoinedLayersNote(const InterfacePick& pick);

// With no saved variant, the saved list mode picks one: "grid" and "carousel" name a variant of the
// library layer when the package has one; "tree" (and any other mode) is the base layout.
[[nodiscard]] ThemeChoice ChoiceForMode(ThemeChoice choice, std::string_view mode_name,
                                        const std::vector<Manifest>& manifests);

// The overlay layer the choice names, resolved (base, variant, options); an error when the package is
// not listed, has no overlay layer, or the variant or an option is not declared.
[[nodiscard]] std::variant<OverlaySettings, OverlayResolveError> ResolveOverlayChoice(
    const std::vector<Manifest>& manifests, const ThemeChoice& choice);

} // namespace DesktopTheme

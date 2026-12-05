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

// 8.12 item 3: a package of the player's themes/ folder that has the ID of one shipped next to the
// executable. The player's is listed; the shipped one is left out.
struct PackageOverride {
    std::string id;
    std::filesystem::path player_manifest;
    std::filesystem::path shipped_manifest;
};

struct Catalog {
    // Built-in first, then the shipped packages, then the player's packages that loaded.
    std::vector<Manifest> manifests;
    std::vector<PackageEntry> builtins; // the packages in the executable that loaded, with their resources
    std::vector<PackageEntry> shipped;  // <exe dir>/themes/ (8.12), less the ones the player overrides
    std::vector<PackageEntry> externals; // the player's themes/ folder
    std::vector<PackageOverride> overrides;
    // 8.12: the shipped folder (<exe dir>/themes/) is absent or not a folder, so the packages the
    // build copies there are not listed. Reported as an error, never as an empty folder (AGENTS 5.1).
    std::optional<std::filesystem::path> missing_shipped_dir;
    std::vector<PackageProblem> problems;
    std::vector<CatalogWarning> warnings;
    std::map<std::string, std::size_t, std::less<>> warning_counts;
    // The first shipped package (the fallback of every layer) did not load: a build defect.
    std::optional<Error> builtin_error;
};

// Resource maps of the built-in, shipped and external packages keyed by package ID, for
// ThemeHost::SetPackages.
[[nodiscard]] std::map<std::string, ResourceMap> ResourceIndex(const Catalog& catalog);

// One built-in package: its folder name under ":/themes/" and the bytes of its theme.json.
struct BuiltinSource {
    std::string id;
    std::string bytes;
};

// `builtins` are the packages in the executable, the fallback first (Classic); a later one that fails
// is left out with a problem. 8.12 item 3: packages are looked up in `themes_dir` (the player's
// themes/ folder in the configuration) first, then in `shipped_dir` (<exe dir>/themes/); both go
// through LoadPackage, either may be missing, and on the same ID the player's wins (`overrides`).
[[nodiscard]] Catalog BuildCatalog(const std::vector<BuiltinSource>& builtins,
                                   const std::filesystem::path& themes_dir,
                                   const std::filesystem::path& shipped_dir,
                                   ImageDecodeValidator image_validator = nullptr);
// The built-in Classic alone (its theme.json bytes) and the player's folder, for callers without the
// other built-ins and no shipped folder.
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

// Picking a package as a unified theme applies every layer that package declares (ui, library,
// overlay) on its defaults, leaving layers the package does not declare untouched.
struct PackagePick {
    ThemeChoice choice;
    bool ui{false};
    bool library{false};
    bool overlay{false};
};
[[nodiscard]] PackagePick PickPackage(ThemeChoice choice, std::string_view package_id,
                                      const std::vector<Manifest>& manifests);

// Applies (group_id, option_id) to every active layer of `choice` that belongs to `package_id` and
// declares that group and choice, keeping shared options (e.g. palette or light/dark scheme) in sync.
void SyncSharedOption(ThemeChoice& choice, std::string_view package_id, std::string_view group_id,
                      std::string_view option_id, const std::vector<Manifest>& manifests);

// With no saved variant, the saved list mode picks one: "grid" and "carousel" name a variant of the
// library layer when the package has one; "tree" (and any other mode) is the base layout.
[[nodiscard]] ThemeChoice ChoiceForMode(ThemeChoice choice, std::string_view mode_name,
                                        const std::vector<Manifest>& manifests);

// The overlay layer the choice names, resolved (base, variant, options); an error when the package is
// not listed, has no overlay layer, or the variant or an option is not declared.
[[nodiscard]] std::variant<OverlaySettings, OverlayResolveError> ResolveOverlayChoice(
    const std::vector<Manifest>& manifests, const ThemeChoice& choice);

} // namespace DesktopTheme

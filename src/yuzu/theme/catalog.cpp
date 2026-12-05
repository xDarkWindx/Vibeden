// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/catalog.h"

#include <algorithm>

namespace DesktopTheme {

namespace {

void AddWarnings(Catalog& catalog, const PackageEntry& entry) {
    if (entry.warnings.empty()) {
        return;
    }
    catalog.warning_counts[entry.manifest.id] += entry.warnings.size();
    for (const auto& w : entry.warnings) {
        catalog.warnings.push_back({entry.manifest.id, entry.manifest_path, w});
    }
}

} // namespace

Catalog BuildCatalog(const std::vector<BuiltinSource>& builtins,
                     const std::filesystem::path& themes_dir, const std::filesystem::path& shipped_dir,
                     ImageDecodeValidator image_validator) {
    Catalog catalog;
    for (std::size_t i = 0; i < builtins.size(); ++i) {
        auto loaded = LoadBuiltinPackage(builtins[i].bytes, builtins[i].id, image_validator);
        if (auto* problem = std::get_if<PackageProblem>(&loaded)) {
            if (i == 0) {
                catalog.builtin_error = Error{problem->json_path, problem->message};
            }
            catalog.problems.push_back(std::move(*problem));
            continue;
        }
        auto entry = std::move(std::get<PackageEntry>(loaded));
        AddWarnings(catalog, entry);
        catalog.manifests.push_back(entry.manifest);
        catalog.builtins.push_back(std::move(entry));
    }
    // Both folders through the same loader; a package that failed in one does not hide the other's.
    auto player = DiscoverPackages(themes_dir, image_validator);
    auto shipped = DiscoverPackages(shipped_dir, image_validator);
    if (std::error_code ec; !shipped_dir.empty() && !std::filesystem::is_directory(shipped_dir, ec)) {
        catalog.missing_shipped_dir = shipped_dir;
    }
    for (auto& problem : player.problems) {
        catalog.problems.push_back(std::move(problem));
    }
    for (auto& problem : shipped.problems) {
        catalog.problems.push_back(std::move(problem));
    }
    for (auto& entry : shipped.packages) {
        const auto mine = std::ranges::find(player.packages, entry.manifest.id,
                                            [](const PackageEntry& e) { return e.manifest.id; });
        if (mine != player.packages.end()) {
            catalog.overrides.push_back({entry.manifest.id, mine->manifest_path, entry.manifest_path});
            continue;
        }
        AddWarnings(catalog, entry);
        catalog.manifests.push_back(entry.manifest);
        catalog.shipped.push_back(std::move(entry));
    }
    for (auto& entry : player.packages) {
        AddWarnings(catalog, entry);
        catalog.manifests.push_back(entry.manifest);
        catalog.externals.push_back(std::move(entry));
    }
    return catalog;
}

Catalog BuildCatalog(std::string_view classic_bytes, const std::filesystem::path& themes_dir,
                     ImageDecodeValidator image_validator) {
    return BuildCatalog({BuiltinSource{"classic", std::string(classic_bytes)}}, themes_dir, {},
                        image_validator);
}

std::map<std::string, ResourceMap> ResourceIndex(const Catalog& catalog) {
    std::map<std::string, ResourceMap> index;
    for (const auto& entry : catalog.builtins) {
        index.emplace(entry.manifest.id, entry.resources);
    }
    for (const auto& entry : catalog.shipped) {
        index.emplace(entry.manifest.id, entry.resources);
    }
    for (const auto& entry : catalog.externals) {
        index.emplace(entry.manifest.id, entry.resources);
    }
    return index;
}

std::variant<OverlaySettings, OverlayResolveError> ResolveOverlayChoice(
    const std::vector<Manifest>& manifests, const ThemeChoice& choice) {
    const auto package = std::ranges::find(manifests, choice.overlay_id, &Manifest::id);
    if (package == manifests.end()) {
        return OverlayResolveError{choice.overlay_id, "$", "Theme package is not available"};
    }
    if (!package->overlay) {
        return OverlayResolveError{choice.overlay_id, "$.overlay", "Package has no overlay layer"};
    }
    return ResolveOverlay(choice.overlay_id, *package->overlay, choice.overlay_variant,
                          choice.overlay_options);
}

InterfacePick PickInterface(ThemeChoice choice, std::string_view ui_id,
                            const std::vector<Manifest>& manifests) {
    InterfacePick pick;
    choice.ui_id = std::string(ui_id);
    choice.ui_variant.clear();
    choice.ui_options.clear();
    const auto package = std::ranges::find(manifests, ui_id, &Manifest::id);
    if (package != manifests.end() && package->library) {
        pick.library = true;
        choice.library_id = std::string(ui_id);
        choice.library_variant.clear();
        choice.library_options.clear();
    }
    if (package != manifests.end() && package->overlay) {
        pick.overlay = true;
        choice.overlay_id = std::string(ui_id);
        choice.overlay_variant.clear();
        choice.overlay_options.clear();
    }
    pick.choice = std::move(choice);
    return pick;
}

std::string JoinedLayersNote(const InterfacePick& pick) {
    if (!pick.library && !pick.overlay) {
        return {};
    }
    const char* layers = pick.library && pick.overlay ? "library and overlay layers"
                         : pick.library               ? "library layer"
                                                      : "overlay layer";
    return "Theme '" + pick.choice.ui_id + "' interface picked; its " + layers + " came along";
}

PackagePick PickPackage(ThemeChoice choice, std::string_view package_id,
                        const std::vector<Manifest>& manifests) {
    PackagePick pick;
    const auto package = std::ranges::find(manifests, package_id, &Manifest::id);
    if (package != manifests.end()) {
        if (package->ui) {
            pick.ui = true;
            choice.ui_id = std::string(package_id);
            choice.ui_variant.clear();
            choice.ui_options.clear();
        }
        if (package->library) {
            pick.library = true;
            choice.library_id = std::string(package_id);
            choice.library_variant.clear();
            choice.library_options.clear();
        }
        if (package->overlay) {
            pick.overlay = true;
            choice.overlay_id = std::string(package_id);
            choice.overlay_variant.clear();
            choice.overlay_options.clear();
        }
    }
    pick.choice = std::move(choice);
    return pick;
}

void SyncSharedOption(ThemeChoice& choice, std::string_view package_id, std::string_view group_id,
                      std::string_view option_id, const std::vector<Manifest>& manifests) {
    const auto package = std::ranges::find(manifests, package_id, &Manifest::id);
    if (package == manifests.end()) {
        return;
    }
    const auto has_choice = [&](const auto& options) {
        const auto g = std::ranges::find(options, group_id, &std::decay_t<decltype(options[0])>::id);
        if (g == options.end()) {
            return false;
        }
        return std::ranges::any_of(g->choices, [&](const auto& c) { return c.id == option_id; });
    };
    if (choice.ui_id == package_id && package->ui && has_choice(package->ui->options)) {
        choice.ui_options[std::string(group_id)] = std::string(option_id);
    }
    if (choice.library_id == package_id && package->library && has_choice(package->library->options)) {
        choice.library_options[std::string(group_id)] = std::string(option_id);
    }
    if (choice.overlay_id == package_id && package->overlay && has_choice(package->overlay->options)) {
        choice.overlay_options[std::string(group_id)] = std::string(option_id);
    }
}

ThemeChoice ChoiceForMode(ThemeChoice choice, std::string_view mode_name,
                          const std::vector<Manifest>& manifests) {
    if (!choice.library_variant.empty() || (mode_name != "grid" && mode_name != "carousel")) {
        return choice;
    }
    const auto package = std::ranges::find(manifests, choice.library_id, &Manifest::id);
    if (package != manifests.end() && package->library &&
        package->library->variants.contains(mode_name)) {
        choice.library_variant = std::string(mode_name);
    }
    return choice;
}

} // namespace DesktopTheme

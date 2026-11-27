// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/catalog.h"

#include <algorithm>

namespace DesktopTheme {

Catalog BuildCatalog(std::string_view classic_bytes, const std::filesystem::path& themes_dir,
                     ImageDecodeValidator image_validator) {
    Catalog catalog;
    auto classic = ParseManifest(classic_bytes);
    if (auto* error = std::get_if<Error>(&classic)) {
        catalog.builtin_error = std::move(*error);
    } else {
        auto parsed = std::move(std::get<ParsedManifest>(classic));
        if (!parsed.warnings.empty()) {
            catalog.warning_counts[parsed.manifest.id] += parsed.warnings.size();
            for (auto& w : parsed.warnings) {
                catalog.warnings.push_back({parsed.manifest.id, ":/themes/classic/theme.json",
                                            std::move(w)});
            }
        }
        catalog.manifests.push_back(std::move(parsed.manifest));
    }
    auto discovered = DiscoverPackages(themes_dir, image_validator);
    catalog.problems = std::move(discovered.problems);
    for (auto& entry : discovered.packages) {
        if (!entry.warnings.empty()) {
            catalog.warning_counts[entry.manifest.id] += entry.warnings.size();
            for (const auto& w : entry.warnings) {
                catalog.warnings.push_back({entry.manifest.id, entry.manifest_path, w});
            }
        }
        catalog.manifests.push_back(entry.manifest);
        catalog.externals.push_back(std::move(entry));
    }
    return catalog;
}

std::map<std::string, ResourceMap> ResourceIndex(const Catalog& catalog) {
    std::map<std::string, ResourceMap> index;
    for (const auto& entry : catalog.externals) {
        index.emplace(entry.manifest.id, entry.resources);
    }
    return index;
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

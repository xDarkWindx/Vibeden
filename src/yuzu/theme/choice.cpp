// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/choice.h"

#include <algorithm>

#include <nlohmann/json.hpp>

namespace DesktopTheme {
namespace {

using Json = nlohmann::json;

bool ValidId(std::string_view id) {
    return !id.empty() && std::ranges::all_of(id, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    });
}

} // namespace

std::string FormatChoice(const ThemeChoice& choice) {
    return Json{{"v", 1},
                {"ui", choice.ui_id},
                {"uiVariant", choice.ui_variant},
                {"library", choice.library_id},
                {"libraryVariant", choice.library_variant}}
        .dump();
}

std::variant<ThemeChoice, ChoiceError> ParseChoice(std::string_view text) {
    if (text.empty()) {
        return ThemeChoice{};
    }
    const auto json = Json::parse(text, nullptr, /*allow_exceptions=*/false);
    if (!json.is_object()) {
        return ChoiceError{"Appearance preference is not a JSON object"};
    }
    const auto version = json.find("v");
    if (version == json.end() || !version->is_number_integer() || *version != 1) {
        return ChoiceError{"Unsupported appearance preference version"};
    }
    ThemeChoice choice;
    const auto read = [&](const char* key, std::string& out, bool required_id) -> bool {
        const auto it = json.find(key);
        if (it == json.end() || !it->is_string()) {
            return false;
        }
        out = it->get<std::string>();
        return !required_id || ValidId(out);
    };
    // Variants may be empty (the base layout) but must be valid IDs when present.
    if (!read("ui", choice.ui_id, true) || !read("library", choice.library_id, true) ||
        !read("uiVariant", choice.ui_variant, false) ||
        !read("libraryVariant", choice.library_variant, false) ||
        (!choice.ui_variant.empty() && !ValidId(choice.ui_variant)) ||
        (!choice.library_variant.empty() && !ValidId(choice.library_variant))) {
        return ChoiceError{"Appearance preference has a missing or invalid field"};
    }
    return choice;
}

} // namespace DesktopTheme

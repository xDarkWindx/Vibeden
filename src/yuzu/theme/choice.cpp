// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/choice.h"

#include <algorithm>
#include <array>
#include <span>
#include <vector>

namespace DesktopTheme {
namespace {

bool ValidId(std::string_view id) {
    return !id.empty() && std::ranges::all_of(id, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    });
}

std::vector<std::string_view> Split(std::string_view text, char separator) {
    std::vector<std::string_view> parts;
    std::size_t begin = 0;
    while (true) {
        const auto end = text.find(separator, begin);
        parts.push_back(text.substr(begin, end == std::string_view::npos ? end : end - begin));
        if (end == std::string_view::npos) {
            return parts;
        }
        begin = end + 1;
    }
}

std::string FormatOptions(const std::map<std::string, std::string>& options) {
    std::string out;
    for (const auto& [group, value] : options) {
        if (!out.empty()) {
            out += '+';
        }
        out += group + ':' + value;
    }
    return out;
}

bool ParseOptions(std::string_view text, std::map<std::string, std::string>& out) {
    if (text.empty()) {
        return true;
    }
    for (const auto pair : Split(text, '+')) {
        const auto colon = pair.find(':');
        if (colon == std::string_view::npos) {
            return false;
        }
        const auto group = pair.substr(0, colon);
        const auto value = pair.substr(colon + 1);
        if (!ValidId(group) || !ValidId(value) ||
            !out.emplace(std::string(group), std::string(value)).second) {
            return false;
        }
    }
    return true;
}

} // namespace

bool SameWindowLayers(const ThemeChoice& a, const ThemeChoice& b) {
    return a.ui_id == b.ui_id && a.ui_variant == b.ui_variant && a.ui_options == b.ui_options &&
           a.library_id == b.library_id && a.library_variant == b.library_variant &&
           a.library_options == b.library_options;
}

std::string FormatChoice(const ThemeChoice& choice) {
    return "v3|ui=" + choice.ui_id + "|uiv=" + choice.ui_variant +
           "|uio=" + FormatOptions(choice.ui_options) + "|lib=" + choice.library_id +
           "|libv=" + choice.library_variant + "|libo=" + FormatOptions(choice.library_options) +
           "|ovl=" + choice.overlay_id + "|ovlv=" + choice.overlay_variant +
           "|ovlo=" + FormatOptions(choice.overlay_options);
}

std::variant<ThemeChoice, ChoiceError> ParseChoice(std::string_view text) {
    if (text.empty()) {
        return ThemeChoice{};
    }
    const auto fields = Split(text, '|');
    // v1 was JSON, which the ini layer corrupted (quotes stripped), so it is not read back. v2 has no
    // overlay fields: it reads as the default overlay package.
    const bool v2 = fields.front() == "v2";
    if (!v2 && fields.front() != "v3") {
        return ChoiceError{"Unsupported appearance preference version"};
    }
    std::map<std::string_view, std::string_view> values;
    for (std::size_t i = 1; i < fields.size(); ++i) {
        const auto eq = fields[i].find('=');
        if (eq == std::string_view::npos ||
            !values.emplace(fields[i].substr(0, eq), fields[i].substr(eq + 1)).second) {
            return ChoiceError{"Appearance preference has a malformed or repeated field"};
        }
    }
    constexpr std::array<std::string_view, 9> all_keys{"ui",   "uiv", "uio",  "lib", "libv",
                                                        "libo", "ovl", "ovlv", "ovlo"};
    const auto keys = std::span(all_keys).first(v2 ? 6 : 9);
    if (values.size() != keys.size() ||
        !std::ranges::all_of(keys, [&](std::string_view k) { return values.contains(k); })) {
        return ChoiceError{"Appearance preference has a missing or unknown field"};
    }
    ThemeChoice choice;
    choice.ui_id = values["ui"];
    choice.ui_variant = values["uiv"];
    choice.library_id = values["lib"];
    choice.library_variant = values["libv"];
    // Variants may be empty (the base layout) but must be valid IDs when present.
    if (!ValidId(choice.ui_id) || !ValidId(choice.library_id) ||
        (!choice.ui_variant.empty() && !ValidId(choice.ui_variant)) ||
        (!choice.library_variant.empty() && !ValidId(choice.library_variant)) ||
        !ParseOptions(values["uio"], choice.ui_options) ||
        !ParseOptions(values["libo"], choice.library_options)) {
        return ChoiceError{"Appearance preference has a missing or invalid field"};
    }
    if (!v2) {
        choice.overlay_id = values["ovl"];
        choice.overlay_variant = values["ovlv"];
        if (!ValidId(choice.overlay_id) ||
            (!choice.overlay_variant.empty() && !ValidId(choice.overlay_variant)) ||
            !ParseOptions(values["ovlo"], choice.overlay_options)) {
            return ChoiceError{"Appearance preference has a missing or invalid overlay field"};
        }
    }
    return choice;
}

std::optional<ThemeChoice> MigrateLegacyTheme(std::string_view old_name) {
    // The six Qt styles of the old Configure -> UI combo, each recreated as one of Classic's colors.
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 6> names{{
        {"default", "default"},
        {"colorful", "default-colorful"},
        {"qdarkstyle", "dark"},
        {"colorful_dark", "dark-colorful"},
        {"qdarkstyle_midnight_blue", "midnight-blue"},
        {"colorful_midnight_blue", "midnight-blue-colorful"},
    }};
    for (const auto& [old_id, colors] : names) {
        if (old_id == old_name) {
            ThemeChoice choice;
            choice.ui_options.emplace("colors", std::string(colors));
            return choice;
        }
    }
    return std::nullopt;
}

Migration MigrateAppearance(std::string_view saved_text, std::string_view legacy_theme) {
    Migration out{.choice_text = std::string(saved_text), .log = {}, .warning = false};
    if (legacy_theme.empty()) {
        return out;
    }
    const std::string old_name(legacy_theme);
    const auto migrated = MigrateLegacyTheme(legacy_theme);
    auto saved = ParseChoice(saved_text);
    if (saved_text.empty() || std::holds_alternative<ChoiceError>(saved)) {
        out.choice_text = FormatChoice(migrated.value_or(ThemeChoice{}));
        out.warning = !migrated;
        out.log = migrated ? "Old theme '" + old_name + "' migrated to the appearance choice " +
                                 out.choice_text
                           : "Old theme '" + old_name +
                                 "' is unknown, using Classic with the system colors";
        if (!saved_text.empty()) {
            out.log += " (the saved choice was unreadable: " +
                       std::get<ChoiceError>(saved).message + ")";
        }
        return out;
    }
    auto choice = std::get<ThemeChoice>(saved);
    if (migrated && choice.ui_id == ThemeChoice{}.ui_id && !choice.ui_options.contains("colors")) {
        choice.ui_options.emplace("colors", migrated->ui_options.at("colors"));
        out.choice_text = FormatChoice(choice);
        out.log = "Old theme '" + old_name + "' added as the colors of the saved choice " +
                  out.choice_text;
        return out;
    }
    out.warning = true;
    out.log = "Old theme '" + old_name + "' dropped: " +
              (migrated ? std::string("the saved choice already sets its own interface or colors")
                        : std::string("the name is unknown")) +
              " (" + out.choice_text + ")";
    return out;
}

} // namespace DesktopTheme

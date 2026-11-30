// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "yuzu/theme/overlay.h"

namespace DesktopTheme {

// The three layers: the window, the library and the performance overlay. Variants and per-group
// options are optional; an empty variant means the base layout, and omitted options fall back to
// each group's default.
struct ThemeChoice {
    std::string ui_id = "classic";
    std::string ui_variant;
    std::string library_id = "classic";
    std::string library_variant;
    std::map<std::string, std::string> ui_options{};
    std::map<std::string, std::string> library_options{};
    std::string overlay_id = std::string(DefaultOverlayPackage);
    std::string overlay_variant{};
    std::map<std::string, std::string> overlay_options{};
    bool operator==(const ThemeChoice&) const = default;
};

// True when both choices name the same interface and library layers (package, variant, options):
// a change of the overlay alone rebuilds nothing in the window.
[[nodiscard]] bool SameWindowLayers(const ThemeChoice& a, const ThemeChoice& b);

struct ChoiceError {
    std::string message;
};

// The saved appearance preference is one versioned line of IDs and separators only:
// v3|ui=studio|uiv=titles|uio=scheme:dark|lib=classic|libv=|libo=|ovl=neon|ovlv=|ovlo=color:pink
// It holds no '"', '\\' or "//", because frontend_common/config.cpp strips quotes and rewrites
// backslashes and double slashes on the way through the ini; IDs are [a-z0-9-] so '|', '=', ':'
// and '+' (between options) never occur inside them.
[[nodiscard]] std::string FormatChoice(const ThemeChoice& choice);

// An empty text is the default choice (nothing saved yet). Any other text must parse, or the result
// names why it did not: the caller logs it and uses the default. A v2 line (no overlay fields) reads
// as the same choice with the default overlay package; the next save writes v3.
[[nodiscard]] std::variant<ThemeChoice, ChoiceError> ParseChoice(std::string_view text);

// The Qt style name the old `theme` key saved ("default", "colorful", "qdarkstyle", "colorful_dark",
// "qdarkstyle_midnight_blue", "colorful_midnight_blue") as Classic with the matching `colors`
// option; nullopt for any other name (the caller logs it and keeps the system colors).
[[nodiscard]] std::optional<ThemeChoice> MigrateLegacyTheme(std::string_view old_name);

struct Migration {
    std::string choice_text; // the appearance choice to keep (unchanged unless migrated)
    std::string log;         // one line for the log; empty when nothing happened
    bool warning = false;    // the old name was unknown or its colors could not be kept
};

// The once-only migration of the old `theme` key, which QtConfig::SaveUIValues deletes as soon as
// an appearance choice exists. Empty or unreadable choice: migrate (unknown name keeps the system
// colors). Readable Classic choice without `colors`: add the mapped colors. Any other readable
// choice wins and the log says the old key is dropped. Empty old key: nothing.
[[nodiscard]] Migration MigrateAppearance(std::string_view saved_text, std::string_view legacy_theme);

} // namespace DesktopTheme

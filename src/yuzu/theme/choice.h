// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <map>
#include <string>
#include <string_view>
#include <variant>

namespace DesktopTheme {

// The two layers a window shows. Variants and per-group options are optional; an empty variant
// means the base layout, and omitted options fall back to each group's default.
struct ThemeChoice {
    std::string ui_id = "classic";
    std::string ui_variant;
    std::string library_id = "classic";
    std::string library_variant;
    std::map<std::string, std::string> ui_options{};
    std::map<std::string, std::string> library_options{};
    bool operator==(const ThemeChoice&) const = default;
};

struct ChoiceError {
    std::string message;
};

// The saved appearance preference is one versioned JSON object:
// {"v":1,"ui":"classic","uiVariant":"","library":"classic","libraryVariant":""}
[[nodiscard]] std::string FormatChoice(const ThemeChoice& choice);

// An empty text is the default choice (nothing saved yet). Any other text must parse, or the result
// names why it did not: the caller logs it and uses the default.
[[nodiscard]] std::variant<ThemeChoice, ChoiceError> ParseChoice(std::string_view text);

} // namespace DesktopTheme

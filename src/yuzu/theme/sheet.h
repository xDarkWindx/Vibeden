// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A package's own Qt style sheet (`style.sheet`), without Qt: the reader of its `url(...)` images and
// `@token@` colors, shared by the validator (package.cpp) and the applier (style_apply.cpp), so both
// see the same references.
namespace DesktopTheme {

inline constexpr std::size_t MaxSheetBytes = 1024 * 1024;

struct SheetUrl {
    std::size_t begin = 0;  // offset of "url("
    std::size_t end = 0;    // one past ")"
    std::string target;     // the text inside, quotes removed
};

struct SheetToken {
    std::size_t begin = 0; // offset of the opening '@'
    std::size_t end = 0;   // one past the closing '@'
    std::string name;
};

// Every url(...) of the sheet, outside comments, in order. A url without its ")" is not listed; the
// caller reports it through SheetSyntaxProblem.
[[nodiscard]] std::vector<SheetUrl> FindSheetUrls(std::string_view sheet);

// Every @name@ (name: letters, digits, '-'), outside comments and url(...), in order.
[[nodiscard]] std::vector<SheetToken> FindSheetTokens(std::string_view sheet);

// The first thing that makes the sheet unusable as a package sheet: @import (it would read files the
// validator never saw), an unterminated comment or url(, a NUL byte. nullopt when none.
[[nodiscard]] std::optional<std::string> SheetSyntaxProblem(std::string_view sheet);

// The sheet with each url target replaced by `resolve(target)` (quoted) and each token by its color.
// A url `resolve` refuses and a token missing from `tokens` are left out of the result and named in
// `problems` (the validator already refused both, so here they only mean a stale file).
struct ExpandedSheet {
    std::string text;
    std::vector<std::string> problems;
};
[[nodiscard]] ExpandedSheet ExpandSheet(
    std::string_view sheet, const std::map<std::string, std::string, std::less<>>& tokens,
    const std::function<std::optional<std::string>(std::string_view target)>& resolve);

// A validated `sheetTokens` color as Qt's sheet parser reads it: #rgb and #rrggbb as they are,
// #rrggbbaa as rgba(r,g,b,a).
[[nodiscard]] std::string SheetColor(std::string_view hex);

// A token name as `sheetTokens` accepts it: 1 to 64 of a-z, A-Z, 0-9 and '-'.
[[nodiscard]] bool ValidSheetTokenName(std::string_view name);

} // namespace DesktopTheme

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/sheet.h"

#include <algorithm>
#include <cctype>

namespace DesktopTheme {
namespace {

bool TokenChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-';
}

bool StartsWithUrl(std::string_view sheet, std::size_t at) {
    if (at + 4 > sheet.size()) {
        return false;
    }
    const auto lower = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    return lower(sheet[at]) == 'u' && lower(sheet[at + 1]) == 'r' && lower(sheet[at + 2]) == 'l' &&
           sheet[at + 3] == '(' && (at == 0 || !TokenChar(sheet[at - 1]));
}

std::string Trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.remove_suffix(1);
    }
    if (text.size() >= 2 && (text.front() == '"' || text.front() == '\'') && text.back() == text.front()) {
        text = text.substr(1, text.size() - 2);
    }
    return std::string(text);
}

// Walks the sheet once, calling `on_url` and `on_token` for what lies outside comments. Returns false
// on an unterminated comment or url(.
template <typename OnUrl, typename OnToken>
bool Walk(std::string_view sheet, OnUrl&& on_url, OnToken&& on_token) {
    std::size_t i = 0;
    while (i < sheet.size()) {
        if (sheet.compare(i, 2, "/*") == 0) {
            const auto close = sheet.find("*/", i + 2);
            if (close == std::string_view::npos) {
                return false;
            }
            i = close + 2;
            continue;
        }
        if (StartsWithUrl(sheet, i)) {
            const auto close = sheet.find(')', i + 4);
            if (close == std::string_view::npos) {
                return false;
            }
            on_url(SheetUrl{i, close + 1, Trim(sheet.substr(i + 4, close - i - 4))});
            i = close + 1;
            continue;
        }
        if (sheet[i] == '@') {
            std::size_t j = i + 1;
            while (j < sheet.size() && TokenChar(sheet[j])) {
                ++j;
            }
            if (j < sheet.size() && sheet[j] == '@' && j > i + 1) {
                on_token(SheetToken{i, j + 1, std::string(sheet.substr(i + 1, j - i - 1))});
                i = j + 1;
                continue;
            }
        }
        ++i;
    }
    return true;
}

} // namespace

std::vector<SheetUrl> FindSheetUrls(std::string_view sheet) {
    std::vector<SheetUrl> urls;
    Walk(sheet, [&](SheetUrl url) { urls.push_back(std::move(url)); }, [](const SheetToken&) {});
    return urls;
}

std::vector<SheetToken> FindSheetTokens(std::string_view sheet) {
    std::vector<SheetToken> tokens;
    Walk(sheet, [](const SheetUrl&) {}, [&](SheetToken token) { tokens.push_back(std::move(token)); });
    return tokens;
}

std::optional<std::string> SheetSyntaxProblem(std::string_view sheet) {
    if (sheet.find('\0') != std::string_view::npos) {
        return "The sheet contains a NUL byte";
    }
    bool import = false;
    const bool closed = Walk(sheet, [](const SheetUrl&) {}, [](const SheetToken&) {});
    if (!closed) {
        return "Unterminated comment or url( in the sheet";
    }
    // @import outside comments: strip comments first, then look.
    std::string bare;
    for (std::size_t i = 0; i < sheet.size();) {
        if (sheet.compare(i, 2, "/*") == 0) {
            i = sheet.find("*/", i + 2) + 2;
            continue;
        }
        bare.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(sheet[i]))));
        ++i;
    }
    import = bare.find("@import") != std::string::npos;
    if (import) {
        return "@import is not allowed: put the rules in this sheet";
    }
    return std::nullopt;
}

std::string SheetColor(std::string_view hex) {
    // Qt's sheet parser reads eight hex digits as #AARRGGBB; the format's colors are #RRGGBBAA.
    if (hex.size() != 9 || hex[0] != '#') {
        return std::string(hex);
    }
    const auto byte = [hex](std::size_t at) {
        return std::stoi(std::string(hex.substr(at, 2)), nullptr, 16);
    };
    return "rgba(" + std::to_string(byte(1)) + "," + std::to_string(byte(3)) + "," +
           std::to_string(byte(5)) + "," + std::to_string(byte(7)) + ")";
}

ExpandedSheet ExpandSheet(std::string_view sheet,
                          const std::map<std::string, std::string, std::less<>>& tokens,
                          const std::function<std::optional<std::string>(std::string_view)>& resolve) {
    struct Edit {
        std::size_t begin, end;
        std::string text;
    };
    std::vector<Edit> edits;
    ExpandedSheet out;
    Walk(
        sheet,
        [&](const SheetUrl& url) {
            if (auto path = resolve(url.target)) {
                edits.push_back({url.begin, url.end, "url(\"" + *path + "\")"});
            } else {
                out.problems.push_back("url(" + url.target + ") is not a validated file of the package");
                edits.push_back({url.begin, url.end, "none"});
            }
        },
        [&](const SheetToken& token) {
            if (const auto found = tokens.find(token.name); found != tokens.end()) {
                edits.push_back({token.begin, token.end, SheetColor(found->second)});
            } else {
                out.problems.push_back("@" + token.name + "@ is not among sheetTokens");
                edits.push_back({token.begin, token.end, "transparent"});
            }
        });
    std::size_t at = 0;
    for (const auto& edit : edits) {
        out.text.append(sheet.substr(at, edit.begin - at));
        out.text.append(edit.text);
        at = edit.end;
    }
    out.text.append(sheet.substr(at));
    return out;
}

bool ValidSheetTokenName(std::string_view name) {
    return !name.empty() && name.size() <= 64 && std::ranges::all_of(name, TokenChar);
}

} // namespace DesktopTheme

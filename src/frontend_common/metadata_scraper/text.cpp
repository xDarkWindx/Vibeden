// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "frontend_common/metadata_scraper/text.h"

#include <algorithm>
#include <array>

#include <fmt/format.h>

namespace MetadataScraper {

namespace {

bool IsAsciiAlnum(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

char AsciiLower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool IsDigits(std::string_view text) {
    return !text.empty() && std::ranges::all_of(text, [](char c) { return c >= '0' && c <= '9'; });
}

int ToInt(std::string_view digits) {
    int value = 0;
    for (const char c : digits) {
        value = value * 10 + (c - '0');
    }
    return value;
}

} // namespace

std::string NormalizeTitle(std::string_view title) {
    // Marks dropped outright ("Game™" equals "Game") and typographic punctuation that separates
    // words like its ASCII form (’ and the dashes).
    constexpr std::array<std::string_view, 3> dropped{"\xE2\x84\xA2", "\xC2\xAE", "\xC2\xA9"};
    constexpr std::array<std::string_view, 5> separators{"\xE2\x80\x99", "\xE2\x80\x98",
                                                         "\xE2\x80\x93", "\xE2\x80\x94",
                                                         "\xC2\xA0"};
    std::string out;
    bool pending_space = false;
    std::size_t i = 0;
    while (i < title.size()) {
        const std::string_view rest = title.substr(i);
        const auto starts = [&rest](std::string_view mark) { return rest.starts_with(mark); };
        if (const auto it = std::ranges::find_if(dropped, starts); it != dropped.end()) {
            i += it->size();
            continue;
        }
        if (const auto it = std::ranges::find_if(separators, starts); it != separators.end()) {
            pending_space = true;
            i += it->size();
            continue;
        }
        const char c = title[i];
        const bool other_byte = (static_cast<unsigned char>(c) & 0x80) != 0;
        if (IsAsciiAlnum(c) || other_byte) {
            if (pending_space && !out.empty()) {
                out += ' ';
            }
            pending_space = false;
            out += AsciiLower(c);
        } else {
            pending_space = true;
        }
        ++i;
    }
    return out;
}

std::string UrlEncode(std::string_view value) {
    std::string out;
    for (const char c : value) {
        if (IsAsciiAlnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += c;
        } else {
            out += fmt::format("%{:02X}", static_cast<unsigned char>(c));
        }
    }
    return out;
}

bool IsReleaseDate(std::string_view text) {
    if (text.size() != 4 && text.size() != 7 && text.size() != 10) {
        return false;
    }
    const auto year = text.substr(0, 4);
    if (!IsDigits(year)) {
        return false;
    }
    if (text.size() == 4) {
        return true;
    }
    const auto month_text = text.substr(5, 2);
    if (text[4] != '-' || !IsDigits(month_text)) {
        return false;
    }
    const int month = ToInt(month_text);
    if (month < 1 || month > 12) {
        return false;
    }
    if (text.size() == 7) {
        return true;
    }
    const auto day_text = text.substr(8, 2);
    if (text[7] != '-' || !IsDigits(day_text)) {
        return false;
    }
    const int y = ToInt(year);
    const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    constexpr std::array<int, 12> days{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const int last = days[static_cast<std::size_t>(month - 1)] + (month == 2 && leap ? 1 : 0);
    const int day = ToInt(day_text);
    return day >= 1 && day <= last;
}

std::optional<std::string> LanguageCode(std::string_view code) {
    const auto end = code.find_first_of("_-");
    const auto head = code.substr(0, end);
    if (head.size() < 2 || head.size() > 3) {
        return std::nullopt;
    }
    std::string out;
    for (const char c : head) {
        const char lower = AsciiLower(c);
        if (lower < 'a' || lower > 'z') {
            return std::nullopt;
        }
        out += lower;
    }
    return out;
}

std::optional<u64> ParseProgramId(std::string_view text) {
    if (text.size() != 16) {
        return std::nullopt;
    }
    u64 value = 0;
    for (const char c : text) {
        const char lower = AsciiLower(c);
        u64 digit = 0;
        if (lower >= '0' && lower <= '9') {
            digit = static_cast<u64>(lower - '0');
        } else if (lower >= 'a' && lower <= 'f') {
            digit = static_cast<u64>(lower - 'a' + 10);
        } else {
            return std::nullopt;
        }
        value = (value << 4) | digit;
    }
    if (value == 0) {
        return std::nullopt;
    }
    return value;
}

std::string IdFolderName(u64 program_id) {
    return fmt::format("{:016X}", program_id);
}

std::string TruncateUtf8(std::string_view text, std::size_t max_bytes) {
    if (text.size() <= max_bytes) {
        return std::string(text);
    }
    std::size_t cut = max_bytes;
    // Step back over continuation bytes (10xxxxxx) to the start of the cut character.
    while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) {
        --cut;
    }
    return std::string(text.substr(0, cut));
}

void Redactor::AddSecret(std::string_view secret) {
    if (secret.empty()) {
        return;
    }
    secrets.emplace_back(secret);
    if (const auto encoded = UrlEncode(secret); encoded != secret) {
        secrets.push_back(encoded);
    }
    // Longest first, so a secret that contains another is replaced whole.
    std::ranges::sort(secrets, [](const std::string& a, const std::string& b) {
        return a.size() > b.size();
    });
}

std::string Redactor::Apply(std::string text) const {
    for (const auto& secret : secrets) {
        std::size_t at = 0;
        while ((at = text.find(secret, at)) != std::string::npos) {
            text.replace(at, secret.size(), "***");
            at += 3;
        }
    }
    return text;
}

} // namespace MetadataScraper

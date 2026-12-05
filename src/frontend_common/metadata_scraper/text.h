// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "common/common_types.h"

namespace MetadataScraper {

// The match key (8.24 item 3): ASCII lower case, "™", "®" and "©" dropped, punctuation and runs of
// spaces turned into one space, trimmed. Other non-ASCII bytes stay as they are.
[[nodiscard]] std::string NormalizeTitle(std::string_view title);

// Percent-encoding of a query value (RFC 3986 unreserved characters kept).
[[nodiscard]] std::string UrlEncode(std::string_view value);

// YYYY, YYYY-MM or YYYY-MM-DD naming a real month and day: what the 8.16 reader accepts.
[[nodiscard]] bool IsReleaseDate(std::string_view text);

// "pt_BR", "PT-br" and "pt" all give "pt"; nullopt when the code is not 2 or 3 letters.
[[nodiscard]] std::optional<std::string> LanguageCode(std::string_view code);

// 16 hex digits in either case, never zero (ID zero has no library folder); nullopt otherwise.
[[nodiscard]] std::optional<u64> ParseProgramId(std::string_view text);
// The per-ID folder name the 8.16 chain reads: 16 upper-case hex digits.
[[nodiscard]] std::string IdFolderName(u64 program_id);

// Cuts `text` to at most `max_bytes` without splitting a UTF-8 sequence.
[[nodiscard]] std::string TruncateUtf8(std::string_view text, std::size_t max_bytes);

// Replaces every credential value (and its percent-encoded form) with "***". Every line the
// scraper prints goes through it, on top of never printing a URL.
class Redactor {
public:
    void AddSecret(std::string_view secret);
    [[nodiscard]] std::string Apply(std::string text) const;

private:
    std::vector<std::string> secrets;
};

} // namespace MetadataScraper

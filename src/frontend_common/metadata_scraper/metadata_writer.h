// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "common/common_types.h"

namespace MetadataScraper {

// The 8.16 reader refuses a metadata.json above this (library_metadata.cpp, max_metadata_bytes).
constexpr std::size_t max_metadata_bytes = 16 * 1024;

// What one game's scrape gives, in the reader's keys. An empty text is left out of the file.
struct ScrapedFields {
    std::string title;
    std::string description;
    std::string developer;
    std::string publisher;
    std::string genre;
    std::string release_date; // YYYY, YYYY-MM or YYYY-MM-DD
    std::string players;      // at most 32 characters
    std::optional<double> rating; // 0 to 1
    // Field (JSON key, or cover/screenshot/logo) -> service; written as "source", which the
    // reader accepts without showing.
    std::map<std::string, std::string> source;
};

struct MetadataJson {
    std::string bytes;
    // Set when the description was cut to fit max_metadata_bytes: the line the run prints.
    std::optional<std::string> trim_note;
};
// The scraped/metadata.json text, at most max_metadata_bytes: the description is cut (at a UTF-8
// boundary) when the whole would not fit. nullopt, with `error`, when it cannot fit even so.
[[nodiscard]] std::optional<MetadataJson> BuildMetadataJson(const ScrapedFields& fields,
                                                            std::string& error);

// Writes `bytes` to a temporary file next to `target` and renames it over `target`; on any failure
// the temporary file is removed, `target` is left as it was and the problem is returned.
[[nodiscard]] std::optional<std::string> WriteFileAtomically(const std::filesystem::path& target,
                                                             std::string_view bytes);

// library-metadata/<ID>/scraped/ and media/<ID>/scraped/ under the config folder: the only two
// folders the scraper writes (8.24 item 4).
[[nodiscard]] std::filesystem::path ScrapedMetadataFolder(const std::filesystem::path& config_dir,
                                                          u64 program_id);
[[nodiscard]] std::filesystem::path ScrapedMediaFolder(const std::filesystem::path& config_dir,
                                                       u64 program_id);

struct ScrapedArt {
    std::string kind;      // cover, screenshot or logo
    std::string extension; // png or jpg
    std::string bytes;
};
struct WriteOutcome {
    std::vector<std::string> written; // file names, metadata.json last
    std::optional<std::string> error;
};
// The art first (each file atomically; the same kind with the other extension is removed after, so
// the media chain, which tries .png first, sees the new file), then metadata.json. Stops at the
// first failure; files already written stay.
[[nodiscard]] WriteOutcome WriteScrapedGame(const std::filesystem::path& config_dir,
                                            u64 program_id, std::string_view metadata_json,
                                            const std::vector<ScrapedArt>& art);

[[nodiscard]] std::string PathText(const std::filesystem::path& path);

} // namespace MetadataScraper

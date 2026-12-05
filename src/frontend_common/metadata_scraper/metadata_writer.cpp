// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "frontend_common/metadata_scraper/metadata_writer.h"

#include <fstream>
#include <system_error>

#include <fmt/format.h>
#include <nlohmann/json.hpp>

#include "frontend_common/metadata_scraper/text.h"

namespace MetadataScraper {

namespace {

std::filesystem::path FromUtf8(std::string_view text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

nlohmann::ordered_json ToJson(const ScrapedFields& fields) {
    nlohmann::ordered_json json = nlohmann::ordered_json::object();
    const auto put = [&json](const char* key, const std::string& value) {
        if (!value.empty()) {
            json[key] = value;
        }
    };
    put("title", fields.title);
    put("description", fields.description);
    put("developer", fields.developer);
    put("publisher", fields.publisher);
    put("genre", fields.genre);
    put("releaseDate", fields.release_date);
    put("players", fields.players);
    if (fields.rating) {
        json["rating"] = *fields.rating;
    }
    if (!fields.source.empty()) {
        json["source"] = fields.source;
    }
    return json;
}

} // namespace

std::string PathText(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

std::optional<MetadataJson> BuildMetadataJson(const ScrapedFields& fields, std::string& error) {
    std::string bytes = ToJson(fields).dump(2);
    if (bytes.size() <= max_metadata_bytes) {
        return MetadataJson{std::move(bytes), std::nullopt};
    }
    // The longest description that fits: the file grows with the kept bytes, and escaping makes
    // the growth uneven, so the cut is searched rather than computed.
    ScrapedFields copy = fields;
    std::size_t low = 0;
    std::size_t high = fields.description.size();
    std::string best;
    bool fits = false;
    while (low <= high) {
        const std::size_t middle = low + (high - low) / 2;
        copy.description = TruncateUtf8(fields.description, middle);
        auto candidate = ToJson(copy).dump(2);
        if (candidate.size() <= max_metadata_bytes) {
            best = std::move(candidate);
            fits = true;
            low = middle + 1;
        } else if (middle == 0) {
            break;
        } else {
            high = middle - 1;
        }
    }
    if (!fits) {
        copy.description.clear();
        error = fmt::format("metadata is {} bytes without a description, over the {} byte limit",
                            ToJson(copy).dump(2).size(), max_metadata_bytes);
        return std::nullopt;
    }
    const auto kept = nlohmann::json::parse(best).value("description", std::string{});
    return MetadataJson{
        std::move(best),
        fmt::format("description trimmed from {} to {} bytes to fit the {} byte metadata limit",
                    fields.description.size(), kept.size(), max_metadata_bytes)};
}

std::optional<std::string> WriteFileAtomically(const std::filesystem::path& target,
                                               std::string_view bytes) {
    std::error_code ec;
    std::filesystem::create_directories(target.parent_path(), ec);
    if (ec) {
        return fmt::format("could not create {}: {}", PathText(target.parent_path()), ec.message());
    }
    auto temporary = target;
    temporary += ".vibeden-tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out) {
            out.close();
            std::filesystem::remove(temporary, ec);
            return fmt::format("could not write {}", PathText(temporary));
        }
    }
    // rename replaces an existing regular file (the standard asks it of every platform), so a
    // reader sees the old file or the new one, never a partial one.
    std::filesystem::rename(temporary, target, ec);
    if (ec) {
        const auto message = ec.message();
        std::filesystem::remove(temporary, ec);
        return fmt::format("could not replace {}: {}", PathText(target), message);
    }
    return std::nullopt;
}

std::filesystem::path ScrapedMetadataFolder(const std::filesystem::path& config_dir,
                                            u64 program_id) {
    return config_dir / "library-metadata" / FromUtf8(IdFolderName(program_id)) / "scraped";
}

std::filesystem::path ScrapedMediaFolder(const std::filesystem::path& config_dir,
                                         u64 program_id) {
    return config_dir / "media" / FromUtf8(IdFolderName(program_id)) / "scraped";
}

WriteOutcome WriteScrapedGame(const std::filesystem::path& config_dir, u64 program_id,
                              std::string_view metadata_json, const std::vector<ScrapedArt>& art) {
    WriteOutcome outcome;
    const auto media = ScrapedMediaFolder(config_dir, program_id);
    for (const auto& item : art) {
        const std::string name = item.kind + "." + item.extension;
        if (auto error = WriteFileAtomically(media / FromUtf8(name), item.bytes)) {
            outcome.error = std::move(error);
            return outcome;
        }
        outcome.written.push_back(name);
        const auto other = media / FromUtf8(item.kind + (item.extension == "png" ? ".jpg" : ".png"));
        std::error_code ec;
        std::filesystem::remove(other, ec);
        if (ec) {
            outcome.error =
                fmt::format("could not remove the old {}: {}", PathText(other), ec.message());
            return outcome;
        }
    }
    const auto json_path = ScrapedMetadataFolder(config_dir, program_id) / "metadata.json";
    if (auto error = WriteFileAtomically(json_path, metadata_json)) {
        outcome.error = std::move(error);
        return outcome;
    }
    outcome.written.emplace_back("metadata.json");
    return outcome;
}

} // namespace MetadataScraper

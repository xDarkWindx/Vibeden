// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <QString>

#include "common/common_types.h"

namespace QtCommon::GameList {

struct LibraryMetadata {
    QString title;
    QString description;
    QString icon_path;
    // Read from the files only (no editor field): shown by themes through text.field.
    QString developer;
    QString publisher;
    QString genre;
    QString release_date; // YYYY, YYYY-MM or YYYY-MM-DD
    QString players;      // short text, "1-4"
    std::optional<double> rating; // 0 to 1
    // Files read with a refused field or an unknown key; each logged one line (8.16 item 1).
    int problem_files = 0;
};

// Where a catalog text or image comes from (8.16): the user's files, the game's own control
// data (NACP title, developer and icon) and the scraper's files under scraped/.
enum class MetadataSource : u8 { Manual, Package, Scraper };
using MetadataSourceOrder = std::vector<MetadataSource>;
[[nodiscard]] std::string_view MetadataSourceName(MetadataSource source);
// Texts: manual, package, scraper. Images: manual, scraper, package (a hand-written cover beats a
// scraped one, and both beat the NACP icon, which is small).
[[nodiscard]] const MetadataSourceOrder& DefaultTextSourceOrder();
[[nodiscard]] const MetadataSourceOrder& DefaultImageSourceOrder();

enum class SourceOrderOrigin { Default, Setting, InvalidSetting };
struct ParsedSourceOrder {
    MetadataSourceOrder order;
    SourceOrderOrigin origin = SourceOrderOrigin::Default;
};
// `text` is the UISettings form: source names separated by commas, spaces ignored. "none" is the
// empty list, since the config layer loads a stored empty string as the default
// (Settings::Setting::LoadString). An unknown or repeated name logs an error naming `group` and
// gives `fallback`; a source left out of the list is off.
[[nodiscard]] ParsedSourceOrder ParseMetadataSourceOrder(std::string_view text,
                                                         const MetadataSourceOrder& fallback,
                                                         std::string_view group);
[[nodiscard]] std::string FormatMetadataSourceOrder(const MetadataSourceOrder& order);
// The scan's log line: both orders and where each came from.
[[nodiscard]] std::string DescribeSourceOrders(const ParsedSourceOrder& texts,
                                               const ParsedSourceOrder& images);

[[nodiscard]] bool IsExtractedNCAMain(const std::string& file_name);
[[nodiscard]] QString FormatGameName(const std::string& physical_name);
[[nodiscard]] LibraryMetadata ReadLibraryMetadata(const QString& path);
[[nodiscard]] LibraryMetadata FindLibraryMetadata(const std::string& path, u64 program_id,
                                                  const std::filesystem::path& config_dir);
// The scraper's layer: library-metadata/<16 hex upper ID>/scraped/metadata.json, read like the
// others (nullopt for program ID zero). Written by the scraper (4.1) or by hand.
[[nodiscard]] std::optional<std::filesystem::path> ScrapedMetadataPath(
    u64 program_id, const std::filesystem::path& config_dir);

// The two layers kept apart, so the text and image orders can put the package between them.
struct LibraryMetadataSources {
    LibraryMetadata manual;  // this copy over all copies of the ID, field by field
    LibraryMetadata scraper; // scraped/metadata.json
};
[[nodiscard]] LibraryMetadataSources FindLibraryMetadataSources(
    const std::string& path, u64 program_id, const std::filesystem::path& config_dir);

// What the loader's control data gives: the `package` source of the texts.
struct PackageTexts {
    QString title;
    QString developer;
    QString publisher;
};
// The text fields picked by the order: each from the first enabled source that has it (non-empty
// after trimming). icon_path and problem_files are not set. A source is nullopt when no enabled
// source had the field: the end of the chain (ID or folder name for the title).
struct ResolvedLibraryTexts {
    LibraryMetadata values;
    std::optional<MetadataSource> title_source;
    std::optional<MetadataSource> description_source;
};
[[nodiscard]] ResolvedLibraryTexts ResolveLibraryTexts(const LibraryMetadataSources& sources,
                                                       const PackageTexts& package,
                                                       const MetadataSourceOrder& order);
// The source the icon chain starts with under the image order (the decode and its fallback are
// the MediaProvider's); only for the scan's counter.
[[nodiscard]] std::optional<MetadataSource> FirstIconSource(const LibraryMetadataSources& sources,
                                                            bool has_package_icon,
                                                            const MetadataSourceOrder& order);

// The scan's counter (8.16 item 6): per field, how many entries took it from each source and
// from the end of the chain, and how many metadata files logged a refused field or unknown key.
class MetadataSourceTally {
public:
    void Add(const ResolvedLibraryTexts& texts, std::optional<MetadataSource> icon,
             const LibraryMetadataSources& sources);
    [[nodiscard]] std::string Summary() const;

private:
    // Indexed by MetadataSource, then the end of the chain.
    using Counts = std::array<int, 4>;
    Counts title{};
    Counts description{};
    Counts icon{};
    int problem_files = 0;
};

// The two files FindLibraryMetadata reads: "this copy" is vibeden-game.json next to an extracted
// main, "all copies" is library-metadata/<16 hex upper ID>/metadata.json under the config dir.
// nullopt when the destination does not apply (not an extracted main; program ID zero).
enum class MetadataDestination { ThisCopy, AllCopiesOfId };
[[nodiscard]] std::optional<std::filesystem::path> LibraryMetadataPath(
    const std::string& path, u64 program_id, const std::filesystem::path& config_dir,
    MetadataDestination destination);

// A PNG or JPEG the catalog accepts: extension png/jpg/jpeg, at most 16 MiB, header dimensions
// 1..4096 read by the decoder the extension names.
[[nodiscard]] bool IsLibraryImage(const QString& path);

// What the editor writes. An empty title or description removes the field. `icon_source` empty
// removes "icon"; a file already in the JSON's folder is referenced by name; any other image is
// copied there as icon.png or icon.jpg first.
struct LibraryMetadataEdit {
    QString title;
    QString description;
    QString icon_source;
};
// Writes `json_path` through a temporary file and a rename, keeping the fields it does not edit.
// Refuses (and leaves the file as it was) an existing file that is not a JSON object, an invalid
// icon and a result over the reader's 16 KiB limit. Returns the problem, or nullopt on success.
[[nodiscard]] std::optional<QString> WriteLibraryMetadata(const std::filesystem::path& json_path,
                                                          const LibraryMetadataEdit& edit);

// The cover the media chain reads: <media_dir>/<16 hex upper ID>/cover.png or cover.jpg (empty
// when none, or for program ID zero, which has no media folder).
// The theme's rating text: one decimal on a five-point scale, round(rating * 50) / 10, without a
// trailing ".0" (0.9 -> "4.5/5", 1 -> "5/5").
[[nodiscard]] QString FormatLibraryRating(double rating);

[[nodiscard]] QString FindLibraryCover(const std::filesystem::path& media_dir, u64 program_id);
// Replaces the cover with a copy of `source` (validated as IsLibraryImage), or removes it when
// `source` is empty. Refuses program ID zero. Returns the problem, or nullopt on success.
[[nodiscard]] std::optional<QString> WriteLibraryCover(const std::filesystem::path& media_dir,
                                                       u64 program_id, const QString& source);

[[nodiscard]] QString ResolveDisplayName(const std::string& path, const QString& launch_path,
                                         const QString& custom_title,
                                         const std::string& loader_title, u64 program_id);

} // namespace QtCommon::GameList

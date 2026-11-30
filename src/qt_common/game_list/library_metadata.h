// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include <QString>

#include "common/common_types.h"

namespace QtCommon::GameList {

struct LibraryMetadata {
    QString title;
    QString description;
    QString icon_path;
};

[[nodiscard]] bool IsExtractedNCAMain(const std::string& file_name);
[[nodiscard]] QString FormatGameName(const std::string& physical_name);
[[nodiscard]] LibraryMetadata ReadLibraryMetadata(const QString& path);
[[nodiscard]] LibraryMetadata FindLibraryMetadata(const std::string& path, u64 program_id,
                                                  const std::filesystem::path& config_dir);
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
[[nodiscard]] QString FindLibraryCover(const std::filesystem::path& media_dir, u64 program_id);
// Replaces the cover with a copy of `source` (validated as IsLibraryImage), or removes it when
// `source` is empty. Refuses program ID zero. Returns the problem, or nullopt on success.
[[nodiscard]] std::optional<QString> WriteLibraryCover(const std::filesystem::path& media_dir,
                                                       u64 program_id, const QString& source);

[[nodiscard]] QString ResolveDisplayName(const std::string& path, const QString& launch_path,
                                         const QString& custom_title,
                                         const std::string& loader_title, u64 program_id);

} // namespace QtCommon::GameList

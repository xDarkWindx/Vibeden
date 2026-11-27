// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <filesystem>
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
[[nodiscard]] QString ResolveDisplayName(const std::string& path, const QString& launch_path,
                                         const QString& custom_title,
                                         const std::string& loader_title, u64 program_id);

} // namespace QtCommon::GameList

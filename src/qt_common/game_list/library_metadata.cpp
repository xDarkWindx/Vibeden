// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "qt_common/game_list/library_metadata.h"

#include <utility>

#include <fmt/format.h>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>

#include "common/fs/path_util.h"
#include "common/logging.h"

namespace QtCommon::GameList {

bool IsExtractedNCAMain(const std::string& file_name) {
    return QFileInfo(QString::fromStdString(file_name)).fileName() == QStringLiteral("main");
}

QString FormatGameName(const std::string& physical_name) {
    const QString physical_name_as_qstring = QString::fromStdString(physical_name);
    const QFileInfo file_info(physical_name_as_qstring);

    if (IsExtractedNCAMain(physical_name)) {
        return file_info.dir().path();
    }

    return physical_name_as_qstring;
}

LibraryMetadata ReadLibraryMetadata(const QString& path) {
    QFile file(path);
    if (!file.exists()) {
        return {};
    }

    constexpr qint64 max_metadata_bytes = 16 * 1024;
    const auto bytes =
        file.open(QIODevice::ReadOnly) ? file.read(max_metadata_bytes + 1) : QByteArray{};
    const auto json =
        bytes.size() <= max_metadata_bytes ? QJsonDocument::fromJson(bytes) : QJsonDocument{};
    if (!json.isObject()) {
        LOG_WARNING(Frontend, "Invalid library metadata: {}", path.toStdString());
        return {};
    }

    const auto metadata = json.object();
    LibraryMetadata result;
    const auto title_value = metadata.value(QStringLiteral("title"));
    if (title_value.isString()) {
        result.title = title_value.toString().trimmed();
    } else if (!title_value.isUndefined()) {
        LOG_WARNING(Frontend, "Library metadata {}: field 'title' must be text, ignored",
                    path.toStdString());
    }
    const auto desc_value = metadata.value(QStringLiteral("description"));
    if (desc_value.isString()) {
        result.description = desc_value.toString().trimmed();
    } else if (!desc_value.isUndefined()) {
        LOG_WARNING(Frontend, "Library metadata {}: field 'description' must be text, ignored",
                    path.toStdString());
    }
    const auto icon_value = metadata.value(QStringLiteral("icon"));
    if (!icon_value.isString()) {
        if (!icon_value.isUndefined()) {
            LOG_WARNING(Frontend, "Library metadata {}: field 'icon' must be text, ignored",
                        path.toStdString());
        }
        return result;
    }
    const auto icon_name = icon_value.toString();
    if (icon_name.isEmpty()) {
        return result;
    }

    const QFileInfo manifest(path);
    const QFileInfo icon_file(manifest.dir().filePath(icon_name));
    const auto icon_path = icon_file.canonicalFilePath();
    const auto suffix = icon_file.suffix().toLower();
    constexpr qint64 max_image_bytes = 16 * 1024 * 1024;
    if (!QDir::isAbsolutePath(icon_name) && QFileInfo(icon_name).fileName() == icon_name &&
        !icon_name.contains(QLatin1Char('\\')) && !icon_name.contains(QLatin1Char(':')) &&
        (suffix == QStringLiteral("png") || suffix == QStringLiteral("jpg") ||
         suffix == QStringLiteral("jpeg")) &&
        !icon_path.isEmpty() &&
        QFileInfo(icon_path).absolutePath() == manifest.dir().canonicalPath() &&
        icon_file.isFile() && icon_file.size() <= max_image_bytes) {
        // Validate header dimensions only; defer pixel decode to MediaProvider on demand.
        QImageReader reader(icon_path, suffix == QStringLiteral("png") ? "png" : "jpeg");
        reader.setDecideFormatFromContent(false);
        const auto size = reader.size();
        if (size.isValid() && size.width() > 0 && size.height() > 0 && size.width() <= 4096 &&
            size.height() <= 4096) {
            result.icon_path = icon_path;
        }
    }
    if (result.icon_path.isEmpty()) {
        LOG_WARNING(Frontend, "Invalid library icon in {}", path.toStdString());
    }
    return result;
}

LibraryMetadata FindLibraryMetadata(const std::string& path, u64 program_id,
                                    const std::filesystem::path& config_dir) {
    LibraryMetadata metadata;
    if (IsExtractedNCAMain(path)) {
        const QFileInfo main_file(QString::fromStdString(path));
        metadata =
            ReadLibraryMetadata(main_file.dir().filePath(QStringLiteral("vibeden-game.json")));
    }
    if (program_id != 0 &&
        (metadata.title.isEmpty() || metadata.description.isEmpty() ||
         metadata.icon_path.isEmpty())) {
        const auto directory =
            config_dir / "library-metadata" / fmt::format("{:016X}", program_id);
        auto by_id = ReadLibraryMetadata(
            QString::fromStdString(Common::FS::PathToUTF8String(directory / "metadata.json")));
        if (metadata.title.isEmpty()) {
            metadata.title = std::move(by_id.title);
        }
        if (metadata.description.isEmpty()) {
            metadata.description = std::move(by_id.description);
        }
        if (metadata.icon_path.isEmpty()) {
            metadata.icon_path = std::move(by_id.icon_path);
        }
    }
    return metadata;
}

QString ResolveDisplayName(const std::string& path, const QString& launch_path,
                             const QString& custom_title, const std::string& loader_title,
                             u64 program_id) {
    QString display_name =
        custom_title.isEmpty() ? QString::fromStdString(loader_title) : custom_title;
    if (display_name.trimmed().isEmpty() && program_id != 0 && IsExtractedNCAMain(path)) {
        display_name = QString::fromStdString(fmt::format("{:016X}", program_id));
    }
    if (display_name.trimmed().isEmpty()) {
        display_name = QFileInfo(launch_path).fileName();
        if (display_name.isEmpty()) {
            display_name = launch_path;
        }
    }
    return display_name;
}

} // namespace QtCommon::GameList

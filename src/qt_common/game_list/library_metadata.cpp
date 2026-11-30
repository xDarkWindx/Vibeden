// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "qt_common/game_list/library_metadata.h"

#include <utility>

#include <fmt/format.h>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include "common/fs/fs_util.h"
#include "common/fs/path_util.h"
#include "common/logging.h"

namespace QtCommon::GameList {

namespace {

// The per-ID folder name: 16 upper-case hex digits, ASCII, built as UTF-8 like every other path.
std::u8string IdFolderName(u64 program_id) {
    const std::string hex = fmt::format("{:016X}", program_id);
    return std::u8string(hex.begin(), hex.end());
}

constexpr qint64 max_metadata_bytes = 16 * 1024;
constexpr qint64 max_image_bytes = 16 * 1024 * 1024;
constexpr int max_image_side = 4096;

QString FromPath(const std::filesystem::path& path) {
    return QString::fromStdString(Common::FS::PathToUTF8String(path));
}

QString Translate(const char* text) {
    return QCoreApplication::translate("LibraryMetadata", text);
}

// png for PNG files, jpg for JPEG ones (the media chain reads .jpg, not .jpeg).
QString ImageSuffix(const QString& path) {
    return QFileInfo(path).suffix().toLower() == QStringLiteral("png") ? QStringLiteral("png")
                                                                       : QStringLiteral("jpg");
}

// QSaveFile writes a temporary file next to `target` and renames it over the target on commit;
// on any failure the temporary file is removed and the target is left as it was.
std::optional<QString> SaveAtomically(const QString& target, const QByteArray& bytes) {
    QSaveFile file(target);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        const QString error = file.errorString();
        file.cancelWriting();
        LOG_ERROR(Frontend, "Library metadata: could not write {}: {}", target.toStdString(),
                  error.toStdString());
        return Translate("Could not write %1: %2").arg(target, error);
    }
    return std::nullopt;
}

std::optional<QString> CopyAtomically(const QString& source, const QString& target) {
    QFile in(source);
    if (!in.open(QIODevice::ReadOnly)) {
        return Translate("Could not read %1: %2").arg(source, in.errorString());
    }
    return SaveAtomically(target, in.readAll());
}

} // namespace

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
    // The icon is a plain file name inside the JSON's own folder (no parent, drive or symlink out).
    if (!QDir::isAbsolutePath(icon_name) && QFileInfo(icon_name).fileName() == icon_name &&
        !icon_name.contains(QLatin1Char('\\')) && !icon_name.contains(QLatin1Char(':')) &&
        !icon_path.isEmpty() &&
        QFileInfo(icon_path).absolutePath() == manifest.dir().canonicalPath() &&
        IsLibraryImage(icon_file.filePath())) {
        result.icon_path = icon_path;
    }
    if (result.icon_path.isEmpty()) {
        LOG_WARNING(Frontend, "Invalid library icon in {}", path.toStdString());
    }
    return result;
}

bool IsLibraryImage(const QString& path) {
    const QFileInfo file(path);
    const auto suffix = file.suffix().toLower();
    if (!file.isFile() || file.size() > max_image_bytes ||
        (suffix != QStringLiteral("png") && suffix != QStringLiteral("jpg") &&
         suffix != QStringLiteral("jpeg"))) {
        return false;
    }
    // Header dimensions only; the pixel decode is the MediaProvider's, on demand.
    QImageReader reader(path, suffix == QStringLiteral("png") ? "png" : "jpeg");
    reader.setDecideFormatFromContent(false);
    const auto size = reader.size();
    return size.isValid() && size.width() > 0 && size.height() > 0 &&
           size.width() <= max_image_side && size.height() <= max_image_side;
}

std::optional<std::filesystem::path> LibraryMetadataPath(const std::string& path, u64 program_id,
                                                         const std::filesystem::path& config_dir,
                                                         MetadataDestination destination) {
    if (destination == MetadataDestination::ThisCopy) {
        if (!IsExtractedNCAMain(path)) {
            return std::nullopt;
        }
        return std::filesystem::path(Common::FS::ToU8String(path)).parent_path() /
               "vibeden-game.json";
    }
    if (program_id == 0) {
        return std::nullopt;
    }
    return config_dir / "library-metadata" / std::u8string(IdFolderName(program_id)) / "metadata.json";
}

LibraryMetadata FindLibraryMetadata(const std::string& path, u64 program_id,
                                    const std::filesystem::path& config_dir) {
    LibraryMetadata metadata;
    if (const auto copy =
            LibraryMetadataPath(path, program_id, config_dir, MetadataDestination::ThisCopy)) {
        metadata = ReadLibraryMetadata(FromPath(*copy));
    }
    const auto shared =
        LibraryMetadataPath(path, program_id, config_dir, MetadataDestination::AllCopiesOfId);
    if (shared && (metadata.title.isEmpty() || metadata.description.isEmpty() ||
                   metadata.icon_path.isEmpty())) {
        auto by_id = ReadLibraryMetadata(FromPath(*shared));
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

std::optional<QString> WriteLibraryMetadata(const std::filesystem::path& json_path,
                                            const LibraryMetadataEdit& edit) {
    const QString target = FromPath(json_path);
    const QFileInfo target_info(target);
    QJsonObject object;
    if (target_info.exists()) {
        QFile file(target);
        const auto bytes =
            file.open(QIODevice::ReadOnly) ? file.read(max_metadata_bytes + 1) : QByteArray{};
        const auto json =
            bytes.size() <= max_metadata_bytes ? QJsonDocument::fromJson(bytes) : QJsonDocument{};
        // An unreadable file may hold the user's own edits: refuse rather than replace it.
        if (!json.isObject()) {
            return Translate("%1 is not a valid metadata file; it was left unchanged.").arg(target);
        }
        object = json.object();
    }
    if (!QDir().mkpath(target_info.absolutePath())) {
        return Translate("Could not create the folder %1.").arg(target_info.absolutePath());
    }
    const auto set_text = [&object](const QString& key, const QString& value) {
        const QString trimmed = value.trimmed();
        if (trimmed.isEmpty()) {
            object.remove(key);
        } else {
            object.insert(key, trimmed);
        }
    };
    set_text(QStringLiteral("title"), edit.title);
    set_text(QStringLiteral("description"), edit.description);

    const QDir folder(target_info.absolutePath());
    if (edit.icon_source.isEmpty()) {
        object.remove(QStringLiteral("icon"));
    } else {
        if (!IsLibraryImage(edit.icon_source)) {
            return Translate("The icon must be a PNG or JPEG file up to 4096x4096 and 16 MiB.");
        }
        const QFileInfo source(edit.icon_source);
        QString icon_name = source.fileName();
        if (source.canonicalPath() != folder.canonicalPath()) {
            icon_name = QStringLiteral("icon.") + ImageSuffix(edit.icon_source);
            if (auto problem = CopyAtomically(edit.icon_source, folder.filePath(icon_name))) {
                return problem;
            }
        }
        object.insert(QStringLiteral("icon"), icon_name);
    }

    const QByteArray bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    if (bytes.size() > max_metadata_bytes) {
        return Translate("The metadata is larger than 16 KiB; shorten the description.");
    }
    if (auto problem = SaveAtomically(target, bytes)) {
        return problem;
    }
    LOG_INFO(Frontend, "Library metadata written: {}", target.toStdString());
    return std::nullopt;
}

QString FindLibraryCover(const std::filesystem::path& media_dir, u64 program_id) {
    if (program_id == 0) {
        return {};
    }
    const QDir folder(FromPath(media_dir / std::u8string(IdFolderName(program_id))));
    for (const auto* name : {"cover.png", "cover.jpg"}) {
        const QString candidate = folder.filePath(QString::fromLatin1(name));
        if (QFileInfo(candidate).isFile()) {
            return candidate;
        }
    }
    return {};
}

std::optional<QString> WriteLibraryCover(const std::filesystem::path& media_dir, u64 program_id,
                                         const QString& source) {
    if (program_id == 0) {
        return Translate("An entry without a program ID has no cover folder.");
    }
    const QString current = FindLibraryCover(media_dir, program_id);
    if (!source.isEmpty() && !current.isEmpty() &&
        QFileInfo(source).canonicalFilePath() == QFileInfo(current).canonicalFilePath()) {
        return std::nullopt;
    }
    if (!source.isEmpty() && !IsLibraryImage(source)) {
        return Translate("The cover must be a PNG or JPEG file up to 4096x4096 and 16 MiB.");
    }
    const QString folder = FromPath(media_dir / std::u8string(IdFolderName(program_id)));
    if (!source.isEmpty()) {
        if (!QDir().mkpath(folder)) {
            return Translate("Could not create the folder %1.").arg(folder);
        }
        const QString target = QDir(folder).filePath(QStringLiteral("cover.") + ImageSuffix(source));
        if (auto problem = CopyAtomically(source, target)) {
            return problem;
        }
    }
    // The other extension would shadow or duplicate the new cover in the media chain.
    for (const auto* name : {"cover.png", "cover.jpg"}) {
        const QString other = QDir(folder).filePath(QString::fromLatin1(name));
        if (!source.isEmpty() && other.endsWith(ImageSuffix(source))) {
            continue;
        }
        if (QFileInfo(other).isFile() && !QFile::remove(other)) {
            return Translate("Could not remove %1.").arg(other);
        }
    }
    LOG_INFO(Frontend, "Library cover {} for {:016X}", source.isEmpty() ? "removed" : "written",
             program_id);
    return std::nullopt;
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

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "qt_common/game_list/library_metadata.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <fmt/format.h>
#include <QCoreApplication>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStringList>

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
constexpr qsizetype max_players_length = 32;

// Every key the reader knows; any other is reported, never a reason to refuse the file. "source"
// is the scraper's map field -> service (8.24 item 4): accepted and not shown.
const std::array<QString, 10> known_keys{
    QStringLiteral("title"),     QStringLiteral("description"), QStringLiteral("icon"),
    QStringLiteral("developer"), QStringLiteral("publisher"),   QStringLiteral("genre"),
    QStringLiteral("releaseDate"), QStringLiteral("players"),   QStringLiteral("rating"),
    QStringLiteral("source"),
};

// YYYY, YYYY-MM or YYYY-MM-DD naming a real month and day.
bool IsReleaseDate(const QString& text) {
    static const QRegularExpression pattern(
        QStringLiteral("^([0-9]{4})(?:-([0-9]{2})(?:-([0-9]{2}))?)?$"));
    const auto match = pattern.match(text);
    if (!match.hasMatch()) {
        return false;
    }
    const int year = match.captured(1).toInt();
    const int month = match.hasCaptured(2) ? match.captured(2).toInt() : 1;
    const int day = match.hasCaptured(3) ? match.captured(3).toInt() : 1;
    return QDate::isValid(year, month, day);
}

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
    // A wrong field is refused alone and an unknown key is skipped; both go into one line per
    // file, so a large library with scraped files does not flood the log.
    QStringList refused;
    QStringList unknown;
    for (auto it = metadata.begin(); it != metadata.end(); ++it) {
        if (std::ranges::find(known_keys, it.key()) == known_keys.end()) {
            unknown.append(it.key());
        }
    }
    const auto read_text = [&](const QString& key, QString& out, qsizetype max_length,
                               const char* rule) {
        const auto value = metadata.value(key);
        if (value.isUndefined()) {
            return;
        }
        const QString text = value.isString() ? value.toString().trimmed() : QString{};
        if (!value.isString() || (max_length > 0 && text.size() > max_length)) {
            refused.append(QStringLiteral("'%1' (%2)").arg(key, QLatin1String(rule)));
            return;
        }
        out = text;
    };
    read_text(QStringLiteral("title"), result.title, 0, "must be text");
    read_text(QStringLiteral("description"), result.description, 0, "must be text");
    read_text(QStringLiteral("developer"), result.developer, 0, "must be text");
    read_text(QStringLiteral("publisher"), result.publisher, 0, "must be text");
    read_text(QStringLiteral("genre"), result.genre, 0, "must be text");
    read_text(QStringLiteral("players"), result.players, max_players_length,
              "must be text of at most 32 characters");
    QString release_date;
    read_text(QStringLiteral("releaseDate"), release_date, 0, "must be YYYY, YYYY-MM or YYYY-MM-DD");
    if (!release_date.isEmpty()) {
        if (IsReleaseDate(release_date)) {
            result.release_date = release_date;
        } else {
            refused.append(QStringLiteral("'releaseDate' (must be YYYY, YYYY-MM or YYYY-MM-DD)"));
        }
    }
    const auto rating_value = metadata.value(QStringLiteral("rating"));
    if (rating_value.isDouble() && rating_value.toDouble() >= 0.0 &&
        rating_value.toDouble() <= 1.0) {
        result.rating = rating_value.toDouble();
    } else if (!rating_value.isUndefined()) {
        refused.append(QStringLiteral("'rating' (must be a number from 0 to 1)"));
    }
    // The icon name is used as written (not trimmed): it must name a file exactly.
    const auto icon_value = metadata.value(QStringLiteral("icon"));
    const QString icon_name = icon_value.isString() ? icon_value.toString() : QString{};
    if (!icon_value.isString() && !icon_value.isUndefined()) {
        refused.append(QStringLiteral("'icon' (must be text)"));
    }
    if (!refused.isEmpty() || !unknown.isEmpty()) {
        result.problem_files = 1;
        LOG_WARNING(Frontend, "Library metadata {}: refused fields [{}]; unknown keys [{}]",
                    path.toStdString(), refused.join(QStringLiteral(", ")).toStdString(),
                    unknown.join(QStringLiteral(", ")).toStdString());
    }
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
    if (!shared) {
        return metadata;
    }
    auto by_id = ReadLibraryMetadata(FromPath(*shared));
    // Field by field: the copy's value wins, the ID file fills what the copy left out.
    const auto fill = [](QString& field, QString& fallback) {
        if (field.isEmpty()) {
            field = std::move(fallback);
        }
    };
    fill(metadata.title, by_id.title);
    fill(metadata.description, by_id.description);
    fill(metadata.icon_path, by_id.icon_path);
    fill(metadata.developer, by_id.developer);
    fill(metadata.publisher, by_id.publisher);
    fill(metadata.genre, by_id.genre);
    fill(metadata.release_date, by_id.release_date);
    fill(metadata.players, by_id.players);
    if (!metadata.rating) {
        metadata.rating = by_id.rating;
    }
    metadata.problem_files += by_id.problem_files;
    return metadata;
}

std::optional<std::filesystem::path> ScrapedMetadataPath(u64 program_id,
                                                         const std::filesystem::path& config_dir) {
    if (program_id == 0) {
        return std::nullopt;
    }
    return config_dir / "library-metadata" / std::u8string(IdFolderName(program_id)) / "scraped" /
           "metadata.json";
}

LibraryMetadataSources FindLibraryMetadataSources(const std::string& path, u64 program_id,
                                                  const std::filesystem::path& config_dir) {
    LibraryMetadataSources sources;
    sources.manual = FindLibraryMetadata(path, program_id, config_dir);
    if (const auto scraped = ScrapedMetadataPath(program_id, config_dir)) {
        sources.scraper = ReadLibraryMetadata(FromPath(*scraped));
    }
    return sources;
}

std::string_view MetadataSourceName(MetadataSource source) {
    switch (source) {
    case MetadataSource::Manual:
        return "manual";
    case MetadataSource::Package:
        return "package";
    case MetadataSource::Scraper:
        return "scraper";
    }
    return "unknown";
}

const MetadataSourceOrder& DefaultTextSourceOrder() {
    static const MetadataSourceOrder order{MetadataSource::Manual, MetadataSource::Package,
                                           MetadataSource::Scraper};
    return order;
}

const MetadataSourceOrder& DefaultImageSourceOrder() {
    static const MetadataSourceOrder order{MetadataSource::Manual, MetadataSource::Scraper,
                                           MetadataSource::Package};
    return order;
}

std::string FormatMetadataSourceOrder(const MetadataSourceOrder& order) {
    if (order.empty()) {
        return "none";
    }
    std::string text;
    for (const auto source : order) {
        if (!text.empty()) {
            text += ',';
        }
        text += MetadataSourceName(source);
    }
    return text;
}

ParsedSourceOrder ParseMetadataSourceOrder(std::string_view text,
                                           const MetadataSourceOrder& fallback,
                                           std::string_view group) {
    const auto trim = [](std::string_view part) {
        while (!part.empty() && (part.front() == ' ' || part.front() == '\t')) {
            part.remove_prefix(1);
        }
        while (!part.empty() && (part.back() == ' ' || part.back() == '\t')) {
            part.remove_suffix(1);
        }
        return part;
    };
    MetadataSourceOrder order;
    bool valid = !trim(text).empty();
    if (valid && trim(text) != "none") {
        std::size_t start = 0;
        while (valid && start <= text.size()) {
            const auto comma = text.find(',', start);
            const auto end = comma == std::string_view::npos ? text.size() : comma;
            const auto name = trim(text.substr(start, end - start));
            std::optional<MetadataSource> source;
            for (const auto candidate :
                 {MetadataSource::Manual, MetadataSource::Package, MetadataSource::Scraper}) {
                if (name == MetadataSourceName(candidate)) {
                    source = candidate;
                }
            }
            valid = source && std::ranges::find(order, *source) == order.end();
            if (valid) {
                order.push_back(*source);
            }
            start = end + 1;
        }
    }
    if (!valid) {
        LOG_ERROR(Frontend,
                  "Library metadata {} order '{}' is invalid (names: manual, package, scraper, "
                  "each once, or none); using the default {}",
                  group, text, FormatMetadataSourceOrder(fallback));
        return {fallback, SourceOrderOrigin::InvalidSetting};
    }
    const auto origin = order == fallback ? SourceOrderOrigin::Default : SourceOrderOrigin::Setting;
    return {std::move(order), origin};
}

std::string DescribeSourceOrders(const ParsedSourceOrder& texts, const ParsedSourceOrder& images) {
    const auto origin = [](SourceOrderOrigin value) -> std::string_view {
        switch (value) {
        case SourceOrderOrigin::Default:
            return "default";
        case SourceOrderOrigin::Setting:
            return "setting";
        case SourceOrderOrigin::InvalidSetting:
            return "default, setting invalid";
        }
        return "unknown";
    };
    return fmt::format("Library metadata order: texts {} ({}), images {} ({})",
                       FormatMetadataSourceOrder(texts.order), origin(texts.origin),
                       FormatMetadataSourceOrder(images.order), origin(images.origin));
}

ResolvedLibraryTexts ResolveLibraryTexts(const LibraryMetadataSources& sources,
                                         const PackageTexts& package,
                                         const MetadataSourceOrder& order) {
    ResolvedLibraryTexts resolved;
    // The value of one field in one source; the package has only a title and a developer.
    const auto pick = [&](QString LibraryMetadata::* field, const QString* package_value,
                          std::optional<MetadataSource>* picked_from) {
        for (const auto source : order) {
            const QString* value = nullptr;
            switch (source) {
            case MetadataSource::Manual:
                value = &(sources.manual.*field);
                break;
            case MetadataSource::Package:
                value = package_value;
                break;
            case MetadataSource::Scraper:
                value = &(sources.scraper.*field);
                break;
            }
            if (value != nullptr && !value->trimmed().isEmpty()) {
                resolved.values.*field = *value;
                if (picked_from != nullptr) {
                    *picked_from = source;
                }
                return;
            }
        }
    };
    pick(&LibraryMetadata::title, &package.title, &resolved.title_source);
    pick(&LibraryMetadata::description, nullptr, &resolved.description_source);
    pick(&LibraryMetadata::developer, &package.developer, nullptr);
    pick(&LibraryMetadata::publisher, nullptr, nullptr);
    if (resolved.values.publisher.isEmpty() && !package.publisher.trimmed().isEmpty() &&
        std::ranges::find(order, MetadataSource::Package) != order.end()) {
        resolved.values.publisher = package.publisher;
    }
    pick(&LibraryMetadata::genre, nullptr, nullptr);
    pick(&LibraryMetadata::release_date, nullptr, nullptr);
    pick(&LibraryMetadata::players, nullptr, nullptr);
    for (const auto source : order) {
        const auto& rating = source == MetadataSource::Manual    ? sources.manual.rating
                             : source == MetadataSource::Scraper ? sources.scraper.rating
                                                                 : std::optional<double>{};
        if (rating) {
            resolved.values.rating = rating;
            break;
        }
    }
    return resolved;
}

std::optional<MetadataSource> FirstIconSource(const LibraryMetadataSources& sources,
                                              bool has_package_icon,
                                              const MetadataSourceOrder& order) {
    for (const auto source : order) {
        const bool present = source == MetadataSource::Manual    ? !sources.manual.icon_path.isEmpty()
                             : source == MetadataSource::Scraper ? !sources.scraper.icon_path.isEmpty()
                                                                 : has_package_icon;
        if (present) {
            return source;
        }
    }
    return std::nullopt;
}

void MetadataSourceTally::Add(const ResolvedLibraryTexts& texts, std::optional<MetadataSource> icon_from,
                              const LibraryMetadataSources& sources) {
    const auto slot = [](std::optional<MetadataSource> source) {
        return source ? static_cast<std::size_t>(*source) : std::size_t{3};
    };
    ++title[slot(texts.title_source)];
    ++description[slot(texts.description_source)];
    ++icon[slot(icon_from)];
    problem_files += sources.manual.problem_files + sources.scraper.problem_files;
}

std::string MetadataSourceTally::Summary() const {
    const auto line = [](const Counts& counts) {
        return fmt::format("manual={} package={} scraper={} end={}", counts[0], counts[1],
                           counts[2], counts[3]);
    };
    return fmt::format("Library metadata sources: title {}; description {}; icon {}; files with "
                       "refused fields or unknown keys: {}",
                       line(title), line(description), line(icon), problem_files);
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

QString FormatLibraryRating(double rating) {
    // Tenths of a five-point scale: 0.9 is 4.5, 1 is 5 (shown without ".0").
    const long tenths = std::lround(std::clamp(rating, 0.0, 1.0) * 50.0);
    if (tenths % 10 == 0) {
        return QStringLiteral("%1/5").arg(tenths / 10);
    }
    return QStringLiteral("%1.%2/5").arg(tenths / 10).arg(tenths % 10);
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

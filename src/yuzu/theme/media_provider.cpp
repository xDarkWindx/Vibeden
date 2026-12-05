// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/media_provider.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <string_view>

#include <fmt/format.h>
#include <QBuffer>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMetaObject>

#include "common/fs/path_util.h"
#include "common/logging.h"
#include "yuzu/theme/image.h"
#include "yuzu/theme/path_util.h"

namespace DesktopTheme {
namespace {

double LinearizeChannel(double c) {
    return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double RelativeLuminance(const QColor& c) {
    const double r = LinearizeChannel(c.redF());
    const double g = LinearizeChannel(c.greenF());
    const double b = LinearizeChannel(c.blueF());
    return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

u64 Fnv1a(const void* data, std::size_t len, u64 seed = 14695981039346656037ULL) {
    const auto* bytes = static_cast<const u8*>(data);
    u64 h = seed;
    for (std::size_t i = 0; i < len; ++i) {
        h ^= bytes[i];
        h *= 1099511628211ULL;
    }
    return h;
}

std::string HashEffects(const std::vector<ImageEffect>& effects, double dpr) {
    std::string out = fmt::format("{:.2f}:", dpr);
    for (const auto& ef : effects) {
        out += fmt::format("{}:{}:{}:{:.3f}:", static_cast<int>(ef.type), ef.width, ef.color,
                           ef.amount);
        for (const auto& s : ef.sides) {
            out += s;
            out.push_back(',');
        }
        out.push_back(';');
    }
    return out;
}

std::optional<QColor> ParseHexColor(const std::string& hex) {
    if ((hex.size() != 7 && hex.size() != 9) || hex[0] != '#') {
        return std::nullopt;
    }
    const auto parse_byte = [&](std::size_t pos) -> std::optional<int> {
        unsigned int val = 0;
        const auto res = std::from_chars(hex.data() + pos, hex.data() + pos + 2, val, 16);
        if (res.ec != std::errc{} || res.ptr != hex.data() + pos + 2) {
            return std::nullopt;
        }
        return static_cast<int>(val);
    };
    const auto r = parse_byte(1);
    const auto g = parse_byte(3);
    const auto b = parse_byte(5);
    if (!r || !g || !b) {
        return std::nullopt;
    }
    int a = 255;
    if (hex.size() == 9) {
        const auto parsed_a = parse_byte(7);
        if (!parsed_a) {
            return std::nullopt;
        }
        a = *parsed_a;
    }
    return QColor(*r, *g, *b, a);
}

QImage DecodeWithReader(QImageReader& reader, int phys_w, int phys_h, Fit fit,
                        std::string& error) {
    const QSize orig = reader.size();
    if (!orig.isValid() || orig.width() <= 0 || orig.height() <= 0) {
        error = "Invalid image dimensions";
        return {};
    }
    if (orig.width() > MediaProvider::MaxInputDimension ||
        orig.height() > MediaProvider::MaxInputDimension) {
        error = "Image dimensions exceed 4096x4096 limit";
        return {};
    }

    const double sx = static_cast<double>(phys_w) / static_cast<double>(orig.width());
    const double sy = static_cast<double>(phys_h) / static_cast<double>(orig.height());
    const double scale = (fit == Fit::Cover) ? std::max(sx, sy) : std::min(sx, sy);
    const int scaled_w = std::max(1, static_cast<int>(std::lround(orig.width() * scale)));
    const int scaled_h = std::max(1, static_cast<int>(std::lround(orig.height() * scale)));

    const bool extreme_cover =
        fit == Fit::Cover &&
        (scaled_w > MediaProvider::MaxOutputDimension || scaled_h > MediaProvider::MaxOutputDimension);

    if (!extreme_cover) {
        reader.setScaledSize(QSize(scaled_w, scaled_h));
        if (fit == Fit::Cover && (scaled_w > phys_w || scaled_h > phys_h)) {
            const int crop_w = std::min(scaled_w, phys_w);
            const int crop_h = std::min(scaled_h, phys_h);
            const int crop_x = std::max(0, (scaled_w - crop_w) / 2);
            const int crop_y = std::max(0, (scaled_h - crop_h) / 2);
            reader.setScaledClipRect(QRect(crop_x, crop_y, crop_w, crop_h));
        }
    }

    QImage img = reader.read();
    if (img.isNull()) {
        error = reader.errorString().toStdString();
        return {};
    }
    if (extreme_cover) {
        const double target_aspect = static_cast<double>(phys_w) / static_cast<double>(phys_h);
        const double orig_aspect =
            static_cast<double>(img.width()) / static_cast<double>(img.height());
        int crop_w = img.width();
        int crop_h = img.height();
        if (orig_aspect > target_aspect) {
            crop_w = std::clamp(static_cast<int>(std::lround(img.height() * target_aspect)), 1,
                                img.width());
        } else {
            crop_h = std::clamp(static_cast<int>(std::lround(img.width() / target_aspect)), 1,
                                img.height());
        }
        const int crop_x = std::max(0, (img.width() - crop_w) / 2);
        const int crop_y = std::max(0, (img.height() - crop_h) / 2);
        img = img.copy(crop_x, crop_y, crop_w, crop_h)
                  .scaled(phys_w, phys_h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    if (img.format() != QImage::Format_ARGB32 && img.format() != QImage::Format_ARGB32_Premultiplied) {
        img = img.convertToFormat(QImage::Format_ARGB32);
    }
    return img;
}

QImage DecodeFileBounded(const QString& file_path, int phys_w, int phys_h, Fit fit,
                         std::string& error) {
    const QFileInfo info(file_path);
    if (!info.exists() || !info.isFile()) {
        error = "Missing image file";
        return {};
    }
    if (info.size() > MediaProvider::MaxInputBytes) {
        error = "Image file exceeds 16 MiB limit";
        return {};
    }
    const QString suffix = info.suffix().toLower();
    if (suffix != QStringLiteral("png") && suffix != QStringLiteral("jpg") &&
        suffix != QStringLiteral("jpeg")) {
        error = "Unsupported image extension";
        return {};
    }
    QImageReader reader(file_path, suffix == QStringLiteral("png") ? "png" : "jpeg");
    reader.setDecideFormatFromContent(false);
    return DecodeWithReader(reader, phys_w, phys_h, fit, error);
}

QImage DecodeBytesBounded(const QByteArray& bytes, int phys_w, int phys_h, Fit fit,
                          std::string& error) {
    if (bytes.isEmpty() || bytes.size() > MediaProvider::MaxInputBytes) {
        error = "Empty or oversized encoded icon bytes";
        return {};
    }
    QBuffer buffer;
    buffer.setData(bytes);
    if (!buffer.open(QIODevice::ReadOnly)) {
        error = "Failed to open byte buffer";
        return {};
    }
    const QByteArray fmt = QImageReader::imageFormat(&buffer).toLower();
    if (fmt != "png" && fmt != "jpeg" && fmt != "jpg") {
        error = "Unsupported encoded icon format";
        return {};
    }
    buffer.seek(0);
    QImageReader reader(&buffer, fmt == "png" ? "png" : "jpeg");
    reader.setDecideFormatFromContent(false);
    return DecodeWithReader(reader, phys_w, phys_h, fit, error);
}

void ApplyStaticEffects(QImage& img, const std::vector<ImageEffect>& effects, double dpr) {
    if (img.isNull() || effects.empty()) {
        return;
    }
    if (img.format() != QImage::Format_ARGB32) {
        img = img.convertToFormat(QImage::Format_ARGB32);
    }
    const int w = img.width();
    const int h = img.height();

    for (const auto& ef : effects) {
        if (ef.type == ImageEffect::Type::Dim) {
            const double factor = 1.0 - std::clamp(ef.amount, 0.0, 1.0);
            for (int y = 0; y < h; ++y) {
                auto* row = reinterpret_cast<QRgb*>(img.scanLine(y));
                for (int x = 0; x < w; ++x) {
                    const QRgb p = row[x];
                    const int r = static_cast<int>(std::lround(qRed(p) * factor));
                    const int g = static_cast<int>(std::lround(qGreen(p) * factor));
                    const int b = static_cast<int>(std::lround(qBlue(p) * factor));
                    row[x] = qRgba(r, g, b, qAlpha(p));
                }
            }
            continue;
        }

        if (ef.width <= 0) {
            continue;
        }
        const int band = std::max(1, static_cast<int>(std::lround(ef.width * dpr)));
        bool left = false;
        bool right = false;
        bool top = false;
        bool bottom = false;
        for (const auto& s : ef.sides) {
            left |= (s == "left");
            right |= (s == "right");
            top |= (s == "top");
            bottom |= (s == "bottom");
        }
        const QColor fog_color =
            (ef.type == ImageEffect::Type::Fog)
                ? ParseHexColor(ef.color).value_or(QColor(0, 0, 0, 255))
                : QColor{};

        for (int y = 0; y < h; ++y) {
            auto* row = reinterpret_cast<QRgb*>(img.scanLine(y));
            for (int x = 0; x < w; ++x) {
                double t = 1.0;
                if (left && x < band) {
                    t = std::min(t, static_cast<double>(x) / static_cast<double>(band));
                }
                if (right && (w - 1 - x) < band) {
                    t = std::min(t, static_cast<double>(w - 1 - x) / static_cast<double>(band));
                }
                if (top && y < band) {
                    t = std::min(t, static_cast<double>(y) / static_cast<double>(band));
                }
                if (bottom && (h - 1 - y) < band) {
                    t = std::min(t, static_cast<double>(h - 1 - y) / static_cast<double>(band));
                }
                if (t >= 1.0) {
                    continue;
                }
                const QRgb p = row[x];
                if (ef.type == ImageEffect::Type::Fade) {
                    const int a = static_cast<int>(std::lround(qAlpha(p) * t));
                    row[x] = qRgba(qRed(p), qGreen(p), qBlue(p), a);
                } else {
                    // Fog: blend fog_color over pixel proportionally to (1 - t) * fog_alpha.
                    const double blend = (1.0 - t) * fog_color.alphaF();
                    const int r = static_cast<int>(
                        std::lround(qRed(p) * (1.0 - blend) + fog_color.red() * blend));
                    const int g = static_cast<int>(
                        std::lround(qGreen(p) * (1.0 - blend) + fog_color.green() * blend));
                    const int b = static_cast<int>(
                        std::lround(qBlue(p) * (1.0 - blend) + fog_color.blue() * blend));
                    row[x] = qRgba(r, g, b, qAlpha(p));
                }
            }
        }
    }
}

std::optional<QColor> ExtractDominantColor(const QImage& img) {
    if (img.isNull()) {
        return std::nullopt;
    }
    const int step_x = std::max(1, img.width() / 32);
    const int step_y = std::max(1, img.height() / 32);
    double sum_r = 0.0;
    double sum_g = 0.0;
    double sum_b = 0.0;
    double sum_w = 0.0;
    for (int y = 0; y < img.height(); y += step_y) {
        for (int x = 0; x < img.width(); x += step_x) {
            const QColor c = img.pixelColor(x, y);
            if (c.alpha() < 32) {
                continue;
            }
            const double weight = (0.25 + c.hslSaturationF()) * c.alphaF();
            sum_r += c.redF() * weight;
            sum_g += c.greenF() * weight;
            sum_b += c.blueF() * weight;
            sum_w += weight;
        }
    }
    if (sum_w <= 0.0) {
        return std::nullopt;
    }
    return QColor::fromRgbF(static_cast<float>(sum_r / sum_w),
                            static_cast<float>(sum_g / sum_w),
                            static_cast<float>(sum_b / sum_w));
}

struct SourceCandidate {
    std::string source_name;
    QString file_path;
    QByteArray encoded_bytes;
    std::string identity;
};

std::vector<SourceCandidate> BuildCandidates(
    const std::filesystem::path& media_dir, u64 program_id, const QString& custom_icon_path,
    const QString& scraped_icon_path, const QByteArray& encoded_icon_bytes,
    const std::vector<std::string>& sources,
    const std::map<std::string, std::filesystem::path, std::less<>>& package_resources,
    const QtCommon::GameList::MetadataSourceOrder& image_order) {
    using QtCommon::GameList::MetadataSource;
    std::vector<SourceCandidate> candidates;
    const QString id_dir =
        program_id != 0
            ? QStringFromPath(media_dir / PathFromUtf8(fmt::format("{:016X}", program_id)))
            : QString{};
    const auto add_file = [&candidates](const std::string& name, const QString& path,
                                        std::string_view kind) {
        const QFileInfo fi(path);
        if (fi.exists() && fi.isFile()) {
            const std::string id = fmt::format("{}:{}:{}:{}", kind, path.toStdString(),
                                               fi.lastModified().toMSecsSinceEpoch(), fi.size());
            candidates.push_back({name, path, {}, id});
        }
    };

    // The theme's order between names stays; the image source order applies within each name.
    for (const auto& src : sources) {
        if (src == "cover" || src == "screenshot" || src == "logo") {
            if (id_dir.isEmpty()) {
                continue; // Program ID 0 skips per-title media folder lookup.
            }
            for (const auto source : image_order) {
                QString folder;
                switch (source) {
                case MetadataSource::Manual:
                    folder = id_dir;
                    break;
                case MetadataSource::Scraper:
                    folder = id_dir + QStringLiteral("/scraped");
                    break;
                case MetadataSource::Package:
                    break; // the package carries only an icon
                }
                if (folder.isEmpty()) {
                    continue;
                }
                for (const char* ext : {".png", ".jpg"}) {
                    add_file(src,
                             folder + QLatin1Char('/') + QString::fromStdString(src) +
                                 QLatin1String(ext),
                             "file");
                }
            }
            continue;
        }
        if (src == "icon") {
            for (const auto source : image_order) {
                switch (source) {
                case MetadataSource::Manual:
                    if (!custom_icon_path.isEmpty()) {
                        add_file(src, custom_icon_path, "file");
                    }
                    break;
                case MetadataSource::Scraper:
                    if (!scraped_icon_path.isEmpty()) {
                        add_file(src, scraped_icon_path, "file");
                    }
                    break;
                case MetadataSource::Package:
                    if (!encoded_icon_bytes.isEmpty()) {
                        const u64 h = Fnv1a(encoded_icon_bytes.constData(),
                                            static_cast<std::size_t>(encoded_icon_bytes.size()));
                        const std::string id =
                            fmt::format("bytes:{}:{}", h, encoded_icon_bytes.size());
                        candidates.push_back({src, {}, encoded_icon_bytes, id});
                    }
                    break;
                }
            }
            continue;
        }
        if (src.starts_with("package:")) {
            const auto it = package_resources.find(src);
            if (it != package_resources.end()) {
                add_file(src, QStringFromPath(it->second), "pkg");
            }
        }
    }
    return candidates;
}

} // namespace

double MediaProvider::ContrastRatio(const QColor& a, const QColor& b) {
    const double la = RelativeLuminance(a);
    const double lb = RelativeLuminance(b);
    const double lighter = std::max(la, lb);
    const double darker = std::min(la, lb);
    return (lighter + 0.05) / (darker + 0.05);
}

QColor MediaProvider::BestContrastText(const QColor& background) {
    return ContrastRatio(background, QColor(Qt::white)) >=
                   ContrastRatio(background, QColor(Qt::black))
               ? QColor(Qt::white)
               : QColor(Qt::black);
}

MediaProvider::MediaProvider(std::filesystem::path media_dir_, QObject* parent)
    : QObject(parent), media_dir(std::move(media_dir_)) {
    pool.setMaxThreadCount(2);
}

MediaProvider::~MediaProvider() {
    CancelAll();
    pool.waitForDone();
}

void MediaProvider::Request(MediaRequest request) {
    ++request_count;
    if (suspended || !request.receiver || !request.callback) {
        ++discarded_count;
        return;
    }
    const u64 seq = ++next_seq;
    latest_seq_by_slot[{request.receiver.data(), request.slot_id}] = seq;
    if (request.encoded_icon_bytes.size() > MaxInputBytes) {
        LOG_WARNING(Frontend, "Media request '{}' rejected: encoded icon exceeds 16 MiB limit",
                    request.slot_id.toStdString());
        ++discarded_count;
        return;
    }

    const int phys_w = std::clamp(
        static_cast<int>(std::lround(std::max(1, request.logical_width) * request.dpr)), 1,
        MaxOutputDimension);
    const int phys_h = std::clamp(
        static_cast<int>(std::lround(std::max(1, request.logical_height) * request.dpr)), 1,
        MaxOutputDimension);
    const std::string effects_hash = HashEffects(request.effects, request.dpr);

    auto candidates = BuildCandidates(media_dir, request.program_id, request.custom_icon_path,
                                      request.scraped_icon_path, request.encoded_icon_bytes,
                                      request.sources, request.package_resources, image_order);
    if (candidates.empty()) {
        MediaResult empty;
        if (request.wants_accent && request.fallback_accent.isValid()) {
            empty.accent = request.fallback_accent;
        }
        request.callback(empty);
        return;
    }

    // Check LRU cache synchronously against the first candidate identity; if hit, deliver immediately.
    const std::string primary_key =
        fmt::format("{}|{}x{}|{}|{}|{}", candidates.front().identity, phys_w, phys_h,
                    static_cast<int>(request.fit), effects_hash, request.wants_accent ? 1 : 0);
    if (const auto it = cache_index.find(primary_key); it != cache_index.end()) {
        lru.splice(lru.begin(), lru, it->second);
        MediaResult hit;
        QPixmap pm = QPixmap::fromImage(it->second->image);
        pm.setDevicePixelRatio(request.dpr);
        hit.pixmap = std::move(pm);
        hit.resolved_source = it->second->resolved_source;
        hit.from_cache = true;
        if (request.wants_accent) {
            if (it->second->accent &&
                ContrastRatio(*it->second->accent, request.text_color) >= 4.5) {
                hit.accent = it->second->accent;
            } else if (request.fallback_accent.isValid()) {
                hit.accent = request.fallback_accent;
            }
        }
        request.callback(hit);
        return;
    }

    // Coalesce: a newer request for the same slot supersedes the queued one (a burst of selection or
    // resize keeps only the last), so the bounded queue holds distinct slots that are still wanted.
    const QObject* slot_owner = request.receiver.data();
    const auto superseded = std::ranges::remove_if(queue, [&](const PendingTask& pending) {
        return pending.request.receiver.data() == slot_owner &&
               pending.request.slot_id == request.slot_id;
    });
    discarded_count += static_cast<std::size_t>(std::ranges::distance(superseded));
    queue.erase(superseded.begin(), superseded.end());

    if (queue.size() >= MaxQueueSize) {
        queue.pop_front();
        ++dropped_queue_count;
        ++discarded_count;
    }

    queue.push_back(PendingTask{
        .request = std::move(request),
        .task_generation = generation,
        .task_seq = seq,
        .phys_w = phys_w,
        .phys_h = phys_h,
        .effects_hash = effects_hash,
    });
    PumpQueue();
}

void MediaProvider::PumpQueue() {
    while (active_tasks < pool.maxThreadCount() && !queue.empty() && !suspended) {
        PendingTask task = std::move(queue.front());
        queue.pop_front();
        ++active_tasks;

        const auto media_root = media_dir;
        // A copy: the order may change on the UI thread while the decode runs.
        auto source_order = image_order;
        pool.start([this, task = std::move(task), media_root,
                    source_order = std::move(source_order)]() mutable {
            auto candidates = BuildCandidates(
                media_root, task.request.program_id, task.request.custom_icon_path,
                task.request.scraped_icon_path, task.request.encoded_icon_bytes,
                task.request.sources, task.request.package_resources, source_order);
            QImage decoded;
            std::optional<QColor> dominant;
            std::string resolved_source;
            std::string cache_key;

            for (const auto& cand : candidates) {
                std::string err;
                QImage img = cand.file_path.isEmpty()
                                 ? DecodeBytesBounded(cand.encoded_bytes, task.phys_w, task.phys_h,
                                                      task.request.fit, err)
                                 : DecodeFileBounded(cand.file_path, task.phys_w, task.phys_h,
                                                     task.request.fit, err);
                if (img.isNull()) {
                    if (cand.source_name.starts_with("package:")) {
                        LOG_ERROR(Frontend, "Mandatory package media source '{}' failed: {}",
                                  cand.source_name, err);
                    } else {
                        LOG_WARNING(Frontend, "Media source '{}' skipped: {}", cand.source_name,
                                    err);
                    }
                    continue;
                }
                if (task.request.wants_accent && cand.source_name == "cover") {
                    dominant = ExtractDominantColor(img);
                }
                ApplyStaticEffects(img, task.request.effects, task.request.dpr);
                img.setDevicePixelRatio(task.request.dpr);
                decoded = std::move(img);
                resolved_source = cand.source_name;
                cache_key = fmt::format("{}|{}x{}|{}|{}|{}", cand.identity, task.phys_w,
                                        task.phys_h, static_cast<int>(task.request.fit),
                                        task.effects_hash, task.request.wants_accent ? 1 : 0);
                break;
            }

            QMetaObject::invokeMethod(
                this,
                [this, gen = task.task_generation, seq = task.task_seq,
                 receiver = task.request.receiver, slot_id = std::move(task.request.slot_id),
                 cache_key = std::move(cache_key), decoded = std::move(decoded), dominant,
                 resolved_source = std::move(resolved_source),
                 text_color = task.request.text_color,
                 fallback_accent = task.request.fallback_accent,
                 wants_accent = task.request.wants_accent,
                 callback = std::move(task.request.callback)]() mutable {
                    OnTaskFinished(gen, seq, std::move(receiver), std::move(slot_id),
                                   std::move(cache_key), std::move(decoded), dominant,
                                   std::move(resolved_source), text_color, fallback_accent,
                                   wants_accent, std::move(callback));
                },
                Qt::QueuedConnection);
        });
    }
}

void MediaProvider::OnTaskFinished(u64 task_generation, u64 task_seq, QPointer<QObject> receiver,
                                   QString slot_id, std::string cache_key, QImage image,
                                   std::optional<QColor> accent, std::string resolved_source,
                                   QColor text_color, QColor fallback_accent, bool wants_accent,
                                   std::function<void(const MediaResult&)> callback) {
    --active_tasks;
    PumpQueue();

    if (suspended || task_generation != generation || !receiver) {
        ++discarded_count;
        return;
    }
    const auto slot_it = latest_seq_by_slot.find({receiver.data(), slot_id});
    if (slot_it != latest_seq_by_slot.end() && slot_it->second != task_seq) {
        ++discarded_count;
        return;
    }
    ++decode_count;

    if (!image.isNull() && !cache_key.empty()) {
        InsertCache(cache_key, image, accent, resolved_source);
    }

    MediaResult result;
    if (!image.isNull()) {
        result.pixmap = QPixmap::fromImage(image);
    }
    result.resolved_source = std::move(resolved_source);
    if (wants_accent) {
        if (accent && ContrastRatio(*accent, text_color) >= 4.5) {
            result.accent = accent;
        } else if (fallback_accent.isValid()) {
            result.accent = fallback_accent;
        }
    }
    if (callback) {
        callback(result);
    }
}

void MediaProvider::InsertCache(const std::string& key, const QImage& image,
                                const std::optional<QColor>& accent,
                                const std::string& resolved_source) {
    const std::size_t bytes = static_cast<std::size_t>(image.sizeInBytes());
    if (bytes > MaxCacheBytes) {
        return;
    }
    if (const auto it = cache_index.find(key); it != cache_index.end()) {
        cache_bytes -= it->second->bytes;
        lru.erase(it->second);
        cache_index.erase(it);
    }
    while (cache_bytes + bytes > MaxCacheBytes && !lru.empty()) {
        cache_bytes -= lru.back().bytes;
        cache_index.erase(lru.back().key);
        lru.pop_back();
    }
    lru.push_front(CacheEntry{key, image, accent, resolved_source, bytes});
    cache_index.emplace(key, lru.begin());
    cache_bytes += bytes;
}

void MediaProvider::CancelSlot(const QObject* receiver, QStringView slot_id) {
    const QString slot = slot_id.toString();
    // A fresh sequence number nobody holds: whatever is running for the slot no longer matches.
    latest_seq_by_slot[{receiver, slot}] = ++next_seq;
    const auto dropped = std::ranges::remove_if(queue, [&](const PendingTask& pending) {
        return pending.request.receiver.data() == receiver && pending.request.slot_id == slot;
    });
    discarded_count += static_cast<std::size_t>(std::ranges::distance(dropped));
    queue.erase(dropped.begin(), dropped.end());
}

void MediaProvider::SetMediaDirectory(std::filesystem::path media_dir_) {
    media_dir = std::move(media_dir_);
    CancelAll();
}

void MediaProvider::SetImageSourceOrder(QtCommon::GameList::MetadataSourceOrder order) {
    if (order == image_order) {
        return;
    }
    LOG_INFO(Frontend, "Media image source order: {}",
             QtCommon::GameList::FormatMetadataSourceOrder(order));
    image_order = std::move(order);
    CancelAll();
}

void MediaProvider::CancelAll() {
    ++generation;
    discarded_count += queue.size();
    queue.clear();
}

void MediaProvider::Suspend() {
    suspended = true;
    CancelAll();
}

void MediaProvider::Resume() {
    suspended = false;
    PumpQueue();
}

void MediaProvider::WaitForDone() {
    pool.waitForDone();
}

} // namespace DesktopTheme

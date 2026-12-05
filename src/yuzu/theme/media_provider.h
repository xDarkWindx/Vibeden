// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QObject>
#include <QPixmap>
#include <QPointer>
#include <QString>
#include <QThreadPool>

#include "common/common_types.h"
#include "qt_common/game_list/library_metadata.h"
#include "yuzu/theme/manifest.h"

namespace DesktopTheme {

struct MediaResult {
    QPixmap pixmap;
    std::optional<QColor> accent;
    std::string resolved_source;
    bool from_cache = false;
};

struct MediaRequest {
    QPointer<QObject> receiver;
    QString slot_id;
    u64 program_id = 0;
    QString custom_icon_path;  // the manual source's icon
    QString scraped_icon_path; // the scraper source's icon
    QByteArray encoded_icon_bytes; // the package source's (NACP) icon
    std::vector<std::string> sources;
    std::map<std::string, std::filesystem::path, std::less<>> package_resources;
    int logical_width = 0;
    int logical_height = 0;
    double dpr = 1.0;
    Fit fit = Fit::Contain;
    std::vector<ImageEffect> effects;
    bool wants_accent = false;
    QColor text_color{Qt::white};
    QColor fallback_accent;
    std::function<void(const MediaResult&)> callback;
};

// Asynchronous image decoder and bounded LRU cache for theme media chains.
// Decodes and applies static effects off the UI thread with bounded queue/pool,
// and materializes QPixmap only on the UI thread.
class MediaProvider : public QObject {
    Q_OBJECT

public:
    static constexpr std::size_t MaxQueueSize = 64;
    static constexpr std::size_t MaxCacheBytes = 64ULL * 1024ULL * 1024ULL;
    static constexpr int MaxInputDimension = 4096;
    static constexpr int MaxOutputDimension = 2048;
    static constexpr qint64 MaxInputBytes = 16LL * 1024LL * 1024LL;

    explicit MediaProvider(std::filesystem::path media_dir, QObject* parent = nullptr);
    ~MediaProvider() override;

    void Request(MediaRequest request);
    // A receiver that no longer wants art for `slot_id` (its entry went away): pending work for the
    // slot is dropped and a decode already running is discarded when it finishes.
    void CancelSlot(const QObject* receiver, QStringView slot_id);
    // The `<user dir>/media/` root of the per-title files; work queued for the old root is discarded.
    void SetMediaDirectory(std::filesystem::path media_dir);
    // The image source order (8.16): within each name of a theme's chain, the candidates follow
    // it; a source left out is skipped. Queued work built for the old order is discarded; the
    // cache stays, since its keys name the file or bytes decoded, not the order.
    void SetImageSourceOrder(QtCommon::GameList::MetadataSourceOrder order);
    void CancelAll();
    void Suspend();
    void Resume();
    void WaitForDone();

    [[nodiscard]] bool IsSuspended() const {
        return suspended;
    }
    [[nodiscard]] u64 Generation() const {
        return generation;
    }
    [[nodiscard]] std::size_t DiscardedCount() const {
        return discarded_count;
    }
    [[nodiscard]] std::size_t DroppedQueueCount() const {
        return dropped_queue_count;
    }
    [[nodiscard]] std::size_t CacheBytes() const {
        return cache_bytes;
    }
    [[nodiscard]] std::size_t DecodeCount() const {
        return decode_count;
    }
    // Every Request() call, served from the cache or not: a composition that shows no art makes none.
    [[nodiscard]] std::size_t RequestCount() const {
        return request_count;
    }
    [[nodiscard]] std::size_t PendingCount() const {
        return queue.size();
    }

    // Contrast helpers exposed for unit testing (WCAG 2.x relative luminance, >= 4.5:1 threshold).
    [[nodiscard]] static double ContrastRatio(const QColor& a, const QColor& b);
    [[nodiscard]] static QColor BestContrastText(const QColor& background);

private:
    struct PendingTask {
        MediaRequest request;
        u64 task_generation = 0;
        u64 task_seq = 0;
        int phys_w = 1;
        int phys_h = 1;
        std::string effects_hash;
    };

    struct CacheEntry {
        std::string key;
        QImage image;
        std::optional<QColor> accent;
        std::string resolved_source;
        std::size_t bytes = 0;
    };

    void PumpQueue();
    void OnTaskFinished(u64 task_generation, u64 task_seq, QPointer<QObject> receiver,
                        QString slot_id, std::string cache_key, QImage image,
                        std::optional<QColor> accent, std::string resolved_source,
                        QColor text_color, QColor fallback_accent, bool wants_accent,
                        std::function<void(const MediaResult&)> callback);
    void InsertCache(const std::string& key, const QImage& image,
                     const std::optional<QColor>& accent, const std::string& resolved_source);

    std::filesystem::path media_dir;
    QtCommon::GameList::MetadataSourceOrder image_order =
        QtCommon::GameList::DefaultImageSourceOrder();
    QThreadPool pool;
    u64 generation = 1;
    u64 next_seq = 0;
    bool suspended = false;
    int active_tasks = 0;
    std::deque<PendingTask> queue;
    std::map<std::pair<const QObject*, QString>, u64> latest_seq_by_slot;

    std::list<CacheEntry> lru;
    std::map<std::string, std::list<CacheEntry>::iterator, std::less<>> cache_index;
    std::size_t cache_bytes = 0;

    std::size_t discarded_count = 0;
    std::size_t dropped_queue_count = 0;
    std::size_t decode_count = 0;
    std::size_t request_count = 0;
};

} // namespace DesktopTheme

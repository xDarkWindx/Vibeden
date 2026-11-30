// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <tuple>
#include <unordered_map>

#include "common/common_types.h"
#include "video_core/back_thread_stats.h"

// What the view resolution of a graphics draw (TextureCache::FillImageViews, the `resolve` span) spends its time on:
// docs/perf-ledger.md 4, P8. Statistics only (EDEN_BACK_THREAD_STATS): with them off nothing here stamps, hashes or
// keeps anything; the probes left are one load and a branch each, on the paths that already do work and once per call.
//
// No time stamp is taken on the path of a cache hit (a view already known whose image needs nothing): the stamps are
// in the paths that do work, and the hit path is what is left of the `resolve` span.
namespace VideoCommon::ResolveStats {

/// The work inside one FillImageViews call, exclusive of each other: a scope that opens inside another one stops the
/// outer one's clock (an upload inside the creation of an image counts as upload).
enum Bucket : u32 {
    NewEntry,    ///< VisitImageView with a table entry read for the first time or rewritten, less what is below
    CreateImage, ///< InsertImage: the image and the resolution of its overlaps (JoinImages)
    Upload,      ///< RefreshContents past the test of the modified flag
    Aliases,     ///< SynchronizeAliases with an alias to copy from
    BucketCount,
};

/// The graphics FillImageViews call in progress on this thread. Only the thread that prepares draws runs one (the
/// graphics pipeline's ConfigureImpl), so this and what End folds into BackStats::draw_thread have that one owner. The
/// helper thread of draw_sides=parallel runs none (FillImageViews does not measure there, docs/draw-path-plan.md 26).
struct Call {
    bool active{};
    u32 depth{};
    std::array<u8, 8> stack{};
    u64 last{};
    std::array<u64, BucketCount> ticks{};
    std::array<u64, BucketCount> count{};
    u64 created{};      ///< Images created
    u64 uploads{};      ///< Uploads (first and resent)
    u64 upload_bytes{}; ///< Guest bytes of those
    u64 new_entries{};  ///< Table entries first read or rewritten
};
inline thread_local Call call;

/// Starts the call's tally. `views` is how many views the call was asked for (added once, not per view).
inline void Begin(size_t views) {
    call = Call{};
    call.active = true;
    auto& draw = BackStats::draw_thread;
    ++draw.resolve_calls;
    draw.resolve_views += views;
}

/// Ends it: adds the work to the interval and keeps the call with the most work. That is the time inside the scopes,
/// not the duration of the call (which would take a stamp on every call): a call that only hits the cache has none.
inline void End() {
    auto& draw = BackStats::draw_thread;
    u64 work = 0;
    for (size_t bucket = 0; bucket < BucketCount; ++bucket) {
        draw.resolve_ticks[bucket] += call.ticks[bucket];
        draw.resolve_count[bucket] += call.count[bucket];
        work += call.ticks[bucket];
    }
    if (work > draw.resolve_worst_ticks) {
        draw.resolve_worst_ticks = work;
        draw.resolve_worst_created = call.created;
        draw.resolve_worst_uploads = call.uploads;
        draw.resolve_worst_upload_bytes = call.upload_bytes;
        draw.resolve_worst_new_entries = call.new_entries;
    }
    call.active = false;
}

/// Times one piece of work of the call in progress. Outside a call (statistics off, compute, render targets, another
/// thread) it does nothing and takes no stamp.
class Scope {
public:
    explicit Scope(Bucket bucket) {
        if (!call.active || call.depth == call.stack.size()) {
            return;
        }
        const u64 now = BackStats::Stamp();
        if (call.depth != 0) {
            call.ticks[call.stack[call.depth - 1]] += now - call.last;
        }
        call.stack[call.depth++] = static_cast<u8>(bucket);
        call.last = now;
        ++call.count[bucket];
        armed = true;
    }
    ~Scope() {
        if (!armed) {
            return;
        }
        const u64 now = BackStats::Stamp();
        call.ticks[call.stack[call.depth - 1]] += now - call.last;
        --call.depth;
        call.last = now;
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

private:
    bool armed{};
};

/// The last upload of each image, to tell an upload of the same bytes from one of new bytes. Keyed by the image's GPU
/// address; an image of another size or format at that address is another image. Belongs to the texture cache and is
/// touched under its lock like the rest of it, and only with the statistics on.
class UploadTable {
public:
    enum class Kind : u8 {
        First,     ///< No upload of this image is known
        Same,      ///< The bytes hash as the last upload's did
        Different, ///< They changed
    };
    struct Result {
        Kind kind{};
        u32 resent_in_interval{}; ///< Times this image was resent in this interval, this one included (0 for First)
    };

    /// Records an upload of `bytes` guest bytes hashing to `hash`. `interval` is the report interval now: the count of
    /// resends of an image starts again when it changes.
    [[nodiscard]] Result Note(u64 address, u64 bytes, u32 format, u64 hash, u64 interval) {
        const auto [it, is_new] = entries.try_emplace(address);
        Entry& entry = it->second;
        if (is_new || entry.bytes != bytes || entry.format != format) {
            entry = Entry{hash, bytes, format, interval, 0};
            return {Kind::First, 0};
        }
        if (entry.interval != interval) {
            entry.interval = interval;
            entry.resent = 0;
        }
        ++entry.resent;
        const Kind kind = entry.hash == hash ? Kind::Same : Kind::Different;
        entry.hash = hash;
        return {kind, entry.resent};
    }

    /// The image was deleted: one created later at its address starts with a first upload.
    void Forget(u64 address) {
        entries.erase(address);
    }

private:
    struct Entry {
        u64 hash{};
        u64 bytes{};
        u32 format{};
        u64 interval{};
        u32 resent{};
    };
    std::unordered_map<u64, Entry> entries;
};

/// Who deletes an image (P8, metric 7). The caller names its path just before DeleteImage, with the statistics on.
enum DeletePath : u32 {
    DeleteOther,           ///< Every caller that names none
    DeleteCollector,       ///< RunGarbageCollector, not used for 50 frames
    DeleteCollectorHigh,   ///< ... with the memory above the expected limit (25 frames)
    DeleteCollectorAggressive, ///< ... above the critical limit (10 frames)
    DeleteUnmap,           ///< UnmapMemory: the game unmapped the range
    DeleteOverlapResolved, ///< JoinImages: an overlap copied into the new image
    DeleteOverlapIgnored,  ///< JoinImages: an overlap that is not merged (remapped, or the same range in a sparse one)
    DeleteContained,       ///< JoinImages: inside a render target created by a clear that covers it; no download
    DeleteSuperseded,      ///< TickFrame: a render target superseded by a newer one of another shape; no download
    DeletePathCount,
};

/// What tells one image from another at an address, for the origin of a created image (P8, metric 8).
struct ImageShape {
    u32 format{};
    u32 type{};
    u32 width{};
    u32 height{};
    u32 depth{};
    u32 levels{};
    u32 layers{};
    u32 samples{};

    bool operator==(const ImageShape&) const = default;
    /// The same kind of image with another size (or another count of levels or layers).
    [[nodiscard]] bool SameKind(const ImageShape& other) const {
        return format == other.format && type == other.type && samples == other.samples;
    }
};

/// Where a created image comes from.
enum Origin : u32 {
    OriginNew,         ///< No image was deleted at its address in this report interval or the one before
    OriginRecreated,   ///< One was, with the same shape: the cache deleted an image the game still uses
    OriginResized,     ///< One was, of the same format and type with another size
    OriginOtherFormat, ///< One was, of another format, type or sample count
    OriginCount,
};

/// The images deleted lately, by GPU address (the last one deleted at each). Belongs to the texture cache, under its
/// lock, and only with the statistics on. "Lately" is counted in report intervals, so no clock is read: an image
/// deleted in this interval or the one before (4 to 8 s).
class DeletedTable {
public:
    void Note(u64 address, const ImageShape& shape, u64 interval) {
        Prune(interval);
        entries.insert_or_assign(address, Entry{shape, interval});
    }

    [[nodiscard]] Origin Classify(u64 address, const ImageShape& shape, u64 interval) const {
        const auto it = entries.find(address);
        if (it == entries.end() || interval - it->second.interval > 1) {
            return OriginNew;
        }
        if (it->second.shape == shape) {
            return OriginRecreated;
        }
        return it->second.shape.SameKind(shape) ? OriginResized : OriginOtherFormat;
    }

    [[nodiscard]] size_t Size() const {
        return entries.size();
    }

private:
    struct Entry {
        ImageShape shape;
        u64 interval{};
    };
    /// Once per interval, drops what is too old to be found again, so the table holds a few seconds of deletions.
    void Prune(u64 interval) {
        if (interval == pruned_interval) {
            return;
        }
        pruned_interval = interval;
        std::erase_if(entries, [interval](const auto& item) { return interval - item.second.interval > 1; });
    }
    std::unordered_map<u64, Entry> entries;
    u64 pruned_interval{};
};

/// The steps of an upload of guest bytes (P8, metric 13), each timed from the end of the one before. Exclusive of each
/// other. What UploadImageContents does; the staging buffer's acquisition and the barrier around it are not in any.
enum UploadStage : u32 {
    StageRead,      ///< The guest memory read (with the flush it provokes); for the accelerated upload, its ReadBlock
    StageUnswizzle, ///< UnswizzleImage (the accelerated upload does this on the GPU: inside StageCommand)
    StageConvert,   ///< ConvertImage, for a guest format the host cannot hold
    StageCommand,   ///< Recording the copy into the image (UploadMemory), or the accelerated upload's dispatch
    StageHash,      ///< The diagnostic's own hash of the bytes and its bookkeeping (interference, not the emulator)
    StageCount,
};

/// How the stages of one upload are timed. Does nothing, and takes no stamp, with the statistics off. Only the upload
/// path owns one: the path of a cache hit never reaches it.
class UploadTimer {
public:
    // docs/back-thread-split-plan.md 3.38: the steps of the full upload path line.
    UploadTimer() : on{BackStats::Probes(VideoCommon::BackStatsSelection::Group::Upload, VideoCommon::BackStatsSelection::Level::Full)}, last{on ? BackStats::Stamp() : 0} {}

    /// The time since the last mark belongs to `stage`.
    void Mark(UploadStage stage) {
        if (!on) {
            return;
        }
        const u64 now = BackStats::Stamp();
        ticks[stage] += now - last;
        last = now;
    }

    [[nodiscard]] bool On() const {
        return on;
    }

    /// The upload's own cost: everything but the diagnostic's hash.
    [[nodiscard]] u64 Cost() const {
        return ticks[StageRead] + ticks[StageUnswizzle] + ticks[StageConvert] + ticks[StageCommand];
    }

    std::array<u64, StageCount> ticks{};

private:
    bool on{};
    u64 last{};
};

/// Where a created image comes from, for the image resent most (P8, metric 13).
enum CreatePath : u32 {
    CreatedOther,       ///< No caller named a path
    CreatedSampled,     ///< A texture the game samples (CreateImageView)
    CreatedRenderClear, ///< A render target, created inside a clear
    CreatedRenderDraw,  ///< A render target, created outside a clear
    CreatedBlit,        ///< A 2D engine blit (GetBlitImages)
    CreatePathCount,
};

[[nodiscard]] constexpr const char* CreatePathName(u64 path) {
    switch (path) {
    case CreatedSampled:
        return "sampled texture";
    case CreatedRenderClear:
        return "render target in a clear";
    case CreatedRenderDraw:
        return "render target outside a clear";
    case CreatedBlit:
        return "blit";
    default:
        return "unnamed path";
    }
}

/// The path that created the image at each GPU address (the last one created there). Belongs to the texture cache,
/// under its lock, and only with the statistics on; the deletion forgets it like it does the last upload.
class CreatedTable {
public:
    void Note(u64 address, CreatePath path) {
        entries.insert_or_assign(address, path);
    }
    void Forget(u64 address) {
        entries.erase(address);
    }
    [[nodiscard]] CreatePath Find(u64 address) const {
        const auto it = entries.find(address);
        return it == entries.end() ? CreatedOther : it->second;
    }

private:
    std::unordered_map<u64, CreatePath> entries;
};

/// Names the creation path of every image the owner of this object creates until it ends (a blit, a sampled texture).
/// Does nothing with the statistics off. Not nested: the outer one is restored.
class CreatePathScope {
public:
    CreatePathScope(CreatePath& slot_, CreatePath path)
        : slot{slot_}, previous{slot_}, armed{BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)} {
        if (armed) {
            slot = path;
        }
    }
    ~CreatePathScope() {
        if (armed) {
            slot = previous;
        }
    }
    CreatePathScope(const CreatePathScope&) = delete;
    CreatePathScope& operator=(const CreatePathScope&) = delete;

private:
    CreatePath& slot;
    CreatePath previous;
    bool armed;
};

// The counters of these two are arrays in BackStats::Shared, which cannot name the enumerations.
static_assert(DeletePathCount == std::tuple_size_v<decltype(BackStats::Shared::images_deleted_by)>);
static_assert(OriginCount == std::tuple_size_v<decltype(BackStats::Shared::images_created_from)>);

} // namespace VideoCommon::ResolveStats

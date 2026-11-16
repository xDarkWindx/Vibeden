// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "video_core/shader_build_stats.h"

// docs/draw-path-plan.md 24 (PD-0), statistics only: does today's draw already split into a texture side and a buffer
// side? ConfigureImpl and ComputePipeline::Configure mark the thread with the side each statement belongs to (SideScope in
// back_thread_stats.h); every entry of the other cache, of the scheduler, of the descriptor queue and of the staging
// pool, every read of guest memory and every write to state both sides read is a probe (a load of `current_side` and a
// compare) that counts only while a side is current. Nothing here changes what the emulator does.
//
// Pure (integers and strings; no Vulkan, no log, no clock: the caller passes the time stamps), so that the tests run THE
// tracker and THE line the emulator logs (src/tests/video_core/draw_sides.cpp, built by tools/frame-stats-harness).
//
// Threads: `current_side` is thread-local and is set only by the thread that prepares draws, and only while the line
// prints (BackStats::SidesProbes). Every other thread reads Side::None and counts nothing. The tracker is the draw
// thread's own: plain integers, touched only behind `current_side != None`, taken by the 4 s report on that thread
// (as BackStats::draw_thread is).
//
// Interference, declared: a time stamp at every change of side (about a dozen per draw), a load and a compare in each
// probe, and the counters. The probes are in code that is not on this line's gate (descriptor queue adds, guest
// reads, scheduler records) as one load and one predictable branch.
namespace VideoCommon::DrawSides {

/// Which side the statement being run belongs to. Mixed: a statement that needs both caches (texture buffers), or a shared
/// resource (the descriptor queue acquire, the barrier after buffer uploads); any work it does is a crossing by construction.
enum class Side : std::uint8_t { None, Texture, Buffer, Mixed };
inline constexpr std::size_t SideCount = 4;

enum class Path : std::uint8_t { Graphics, Compute, Count };
inline constexpr std::size_t PathCount = static_cast<std::size_t>(Path::Count);

/// Why a draw could not run its two sides apart; counted by the first one in program order and by every one that happened.
enum class Reason : std::uint8_t {
    BufferCacheFromTexture, ///< a buffer cache entry made while the texture side is current
    TextureCacheFromBuffer, ///< a texture cache entry made while the buffer side is current
    MixedStatement,         ///< a Mixed statement did work (any probe that fired inside it)
    SharedStateWrite,       ///< a write to dirty flags, registers or the descriptor queue's state made by a side
    SharedPool,             ///< both sides took memory from the staging buffer pool in the same draw
    DescriptorInterleave,   ///< the descriptor queue got texture, buffer, texture (or buffer, texture, buffer) additions
    Count,
};
inline constexpr std::size_t ReasonCount = static_cast<std::size_t>(Reason::Count);

enum class Kind : std::uint8_t {
    BufferCache,  ///< an entry point of the buffer cache
    TextureCache, ///< an entry point of the texture cache
    Scheduler,    ///< a scheduler call: counted per side, not a crossing (each side will need its own list)
    SharedWrite,  ///< a write to state both sides read: a crossing
    OwnWrite,     ///< a write to state only the side that made it reads: noted, not a crossing
    Pool,         ///< the staging buffer pool
    Interleave,   ///< the descriptor queue's interleaving
    Statement,    ///< a Mixed statement
    None,
};

/// One id per probe site (and per Mixed statement). `kSites` names them for the line.
enum class Site : std::uint8_t {
    None,
    // Buffer cache entries.
    BcSetUniformBuffersState,
    BcSetComputeUniformBufferState,
    BcUnbindGraphicsStorageBuffers,
    BcBindGraphicsStorageBuffer,
    BcUnbindGraphicsTextureBuffers,
    BcBindGraphicsTextureBuffer,
    BcUnbindComputeStorageBuffers,
    BcBindComputeStorageBuffer,
    BcUnbindComputeTextureBuffers,
    BcBindComputeTextureBuffer,
    BcUpdateGraphicsBuffers,
    BcUpdateComputeBuffers,
    BcBindHostGeometryBuffers,
    BcBindHostStageBuffers,
    BcBindHostComputeBuffers,
    BcDownloadMemory,
    BcWriteMemory,
    BcIsRegionGpuModified,
    BcObtainBuffer,
    // Texture cache entries.
    TcSynchronizeDescriptors,
    TcFillImageViews,
    TcCheckFeedbackLoop,
    TcGetSamplerId,
    TcGetSampler,
    TcGetImageView,
    TcUpdateRenderTargets,
    TcGetFramebuffer,
    TcIsRescaling,
    TcMarkModification,
    TcPrepareImage,
    TcWriteMemory,
    TcDownloadMemory,
    TcIsRegionGpuModified,
    TcViewBank,
    TcSamplerBank,
    // Scheduler.
    SchedRecord,
    SchedRequestRenderpass,
    SchedRequestOutsideRenderPass,
    SchedFlush,
    SchedFinish,
    SchedInvalidateState,
    // Writes to state both sides read (the dirty flags are one std::bitset: a side's flag write is a read-modify-write of
    // a word the other side's flags live in) and the descriptor queue's own state.
    DirtyRenderTargets,
    DirtyRescale,
    DirtyDepthBias,
    DirtyVertexBuffers,
    DirtyIndexBuffer,
    DirtyBufferDeleted,
    DirtyImageDeleted,
    QueueAcquire,
    // Writes to state only the writing side reads.
    PipelineHandleCache,
    // Other shared things.
    QueueInterleave,
    StagingPool,
    // Mixed statements.
    MixedTextureBufferBinds,
    MixedPostCopyBarrier,
    MixedQueueAcquire,
    Count,
};
inline constexpr std::size_t SiteCount = static_cast<std::size_t>(Site::Count);

struct SiteInfo {
    std::string_view name;
    Kind kind;
};

inline constexpr std::array<SiteInfo, SiteCount> kSites{{
    {"none", Kind::None},
    {"BufferCache::SetUniformBuffersState", Kind::BufferCache},
    {"BufferCache::SetComputeUniformBufferState", Kind::BufferCache},
    {"BufferCache::UnbindGraphicsStorageBuffers", Kind::BufferCache},
    {"BufferCache::BindGraphicsStorageBuffer", Kind::BufferCache},
    {"BufferCache::UnbindGraphicsTextureBuffers", Kind::BufferCache},
    {"BufferCache::BindGraphicsTextureBuffer", Kind::BufferCache},
    {"BufferCache::UnbindComputeStorageBuffers", Kind::BufferCache},
    {"BufferCache::BindComputeStorageBuffer", Kind::BufferCache},
    {"BufferCache::UnbindComputeTextureBuffers", Kind::BufferCache},
    {"BufferCache::BindComputeTextureBuffer", Kind::BufferCache},
    {"BufferCache::UpdateGraphicsBuffers", Kind::BufferCache},
    {"BufferCache::UpdateComputeBuffers", Kind::BufferCache},
    {"BufferCache::BindHostGeometryBuffers", Kind::BufferCache},
    {"BufferCache::BindHostStageBuffers", Kind::BufferCache},
    {"BufferCache::BindHostComputeBuffers", Kind::BufferCache},
    {"BufferCache::DownloadMemory", Kind::BufferCache},
    {"BufferCache::WriteMemory", Kind::BufferCache},
    {"BufferCache::IsRegionGpuModified", Kind::BufferCache},
    {"BufferCache::ObtainBuffer", Kind::BufferCache},
    {"TextureCache::SynchronizeDescriptors", Kind::TextureCache},
    {"TextureCache::FillImageViews", Kind::TextureCache},
    {"TextureCache::CheckFeedbackLoop", Kind::TextureCache},
    {"TextureCache::GetSamplerId", Kind::TextureCache},
    {"TextureCache::GetSampler", Kind::TextureCache},
    {"TextureCache::GetImageView", Kind::TextureCache},
    {"TextureCache::UpdateRenderTargets", Kind::TextureCache},
    {"TextureCache::GetFramebuffer", Kind::TextureCache},
    {"TextureCache::IsRescaling", Kind::TextureCache},
    {"TextureCache::MarkModification", Kind::TextureCache},
    {"TextureCache::PrepareImage", Kind::TextureCache},
    {"TextureCache::WriteMemory", Kind::TextureCache},
    {"TextureCache::DownloadMemory", Kind::TextureCache},
    {"TextureCache::IsRegionGpuModified", Kind::TextureCache},
    {"TextureCache::view bank", Kind::TextureCache},
    {"TextureCache::sampler bank", Kind::TextureCache},
    {"Scheduler::Record", Kind::Scheduler},
    {"Scheduler::RequestRenderpass", Kind::Scheduler},
    {"Scheduler::RequestOutsideRenderPassOperationContext", Kind::Scheduler},
    {"Scheduler::Flush", Kind::Scheduler},
    {"Scheduler::Finish", Kind::Scheduler},
    {"Scheduler::InvalidateState", Kind::Scheduler},
    {"dirty flags: render targets", Kind::SharedWrite},
    {"dirty flags: rescale", Kind::SharedWrite},
    {"dirty flags: depth bias", Kind::SharedWrite},
    {"dirty flags: vertex buffers", Kind::SharedWrite},
    {"dirty flags: index buffer", Kind::SharedWrite},
    {"dirty flags: buffer deleted", Kind::SharedWrite},
    {"dirty flags: image deleted", Kind::SharedWrite},
    {"UpdateDescriptorQueue::Acquire", Kind::SharedWrite},
    {"pipeline handle caches", Kind::OwnWrite},
    {"descriptor queue interleave", Kind::Interleave},
    {"StagingBufferPool", Kind::Pool},
    {"mixed: texture buffer binds", Kind::Statement},
    {"mixed: post-copy barrier", Kind::Statement},
    {"mixed: descriptor queue acquire", Kind::Statement},
}};

inline constexpr std::array<std::string_view, ReasonCount> kReasonNames{
    "buffer cache entered from the texture side", "texture cache entered from the buffer side",
    "mixed statement did work",                   "shared state write",
    "staging pool used by both sides",            "descriptor additions interleaved",
};

/// Why a draw of a pipeline took the legacy body although the policy is draw_sides=split (docs/draw-path-plan.md 24.3).
enum class LegacyReason : std::uint8_t {
    TextureBuffers, ///< a stage has texture buffer or image buffer descriptors: the view and the binding need both caches
    RangesDisagree, ///< the pipeline's descriptor ranges do not tile the entries its layout has (a defect, logged)
    Count,
};
inline constexpr std::size_t LegacyReasonCount = static_cast<std::size_t>(LegacyReason::Count);
inline constexpr std::array<std::string_view, LegacyReasonCount> kLegacyReasonNames{
    "texture or image buffer descriptors",
    "descriptor ranges disagree with the layout",
};

/// The side the thread is in; Side::None on every thread but the draw thread's, and outside a SideScope.
inline thread_local Side current_side{Side::None};

[[nodiscard]] constexpr std::size_t Index(Side side) {
    return static_cast<std::size_t>(side);
}

/// What the window holds for one path (graphics draws or compute dispatches).
struct PathTotals {
    std::uint64_t draws{};
    std::uint64_t splittable{};
    std::uint64_t splittable_without_interleave{}; ///< no reason but the descriptor interleave
    std::array<std::uint64_t, ReasonCount> first_reason{}; ///< draws by the first reason in program order
    std::array<std::uint64_t, ReasonCount> any_reason{};   ///< draws that had the reason at all
    std::array<std::uint64_t, SideCount> ticks{};          ///< time by side; None: inside the draw, in no side
    std::array<std::uint64_t, SideCount> sched_records{};  ///< Scheduler::Record by side
    std::array<std::uint64_t, SideCount> sched_other{};    ///< the other scheduler calls by side
    std::array<std::uint64_t, SideCount> entries{};        ///< descriptor queue entries added by side
    std::array<std::uint64_t, SideCount> guest_reads{};    ///< reads of guest memory by side
    std::array<std::uint64_t, SiteCount> crossing_sites{}; ///< crossings by site
    std::array<std::uint64_t, SiteCount> noted_sites{};    ///< events that are not crossings, by site
    // draw_sides=split (docs/draw-path-plan.md 24.3), graphics only.
    std::uint64_t split_draws{};                                         ///< draws prepared by the split body
    std::array<std::uint64_t, LegacyReasonCount> legacy_under_split{};   ///< draws that took the legacy body under split
    std::uint64_t payload_ranges{};                                      ///< (stage, side) ranges whose entry count was checked
    std::uint64_t payload_short{};                                       ///< ranges a side wrote fewer entries into than they hold
    std::uint64_t payload_long{};                                        ///< ranges a side wrote more entries into than they hold
    std::uint64_t payload_unwritten{};                                   ///< entries of a draw no side wrote
    std::uint64_t flag_conflicts{};                                      ///< dirty flags whose order between the sides would show
};

struct Totals {
    std::array<PathTotals, PathCount> path{};
};

class Tracker {
public:
    /// The start of one ConfigureImpl or Configure; `now` is the caller's time stamp.
    void BeginDraw(Path path, std::uint64_t now) {
        scratch = Scratch{};
        scratch.active = true;
        scratch.path = path;
        scratch.last = now;
        current_side = Side::None;
    }

    /// A change of side (SideScope): the time since the last change is charged to the side that was current.
    void Switch(Side to, std::uint64_t now) {
        if (!scratch.active) {
            return;
        }
        Charge(now);
        current_side = to;
    }

    /// Mixed statements name themselves: a crossing inside is counted at the statement, not at the probe that fired.
    void SetStatement(Site statement) {
        scratch.statement = statement;
    }
    [[nodiscard]] Site Statement() const {
        return scratch.statement;
    }

    /// The end of the draw: the verdict is taken here.
    void EndDraw(std::uint64_t now) {
        if (!scratch.active) {
            return;
        }
        Charge(now);
        PathTotals& totals = window.path[static_cast<std::size_t>(scratch.path)];
        ++totals.draws;
        if (scratch.mask == 0) {
            ++totals.splittable;
        } else {
            ++totals.first_reason[scratch.first];
        }
        constexpr unsigned interleave_bit = 1u << static_cast<unsigned>(Reason::DescriptorInterleave);
        if ((scratch.mask & ~interleave_bit) == 0) {
            ++totals.splittable_without_interleave;
        }
        for (std::size_t reason = 0; reason < ReasonCount; ++reason) {
            if ((scratch.mask >> reason) & 1u) {
                ++totals.any_reason[reason];
            }
        }
        scratch.active = false;
        current_side = Side::None;
    }

    [[nodiscard]] bool InDraw() const {
        return scratch.active;
    }

    // The counters of the draw_sides=split body. Not tied to the draw in progress; the draw thread's own, like the rest.

    void NoteSplitDraw() {
        ++GraphicsTotals().split_draws;
    }
    void NoteLegacyUnderSplit(LegacyReason reason) {
        ++GraphicsTotals().legacy_under_split[static_cast<std::size_t>(reason)];
    }
    /// The payload self-check of one draw: ranges checked, how many were short and long, entries nobody wrote.
    void NotePayload(std::uint64_t ranges, std::uint64_t short_ranges, std::uint64_t long_ranges, std::uint64_t unwritten) {
        PathTotals& totals = GraphicsTotals();
        totals.payload_ranges += ranges;
        totals.payload_short += short_ranges;
        totals.payload_long += long_ranges;
        totals.payload_unwritten += unwritten;
    }
    void NoteFlagConflicts(std::uint64_t count) {
        GraphicsTotals().flag_conflicts += count;
    }

    // The probes. Each is called only with a side current (the inline functions below).

    void OnEntry(Kind kind, Site site) {
        if (!scratch.active) {
            return;
        }
        const Side side = current_side;
        PathTotals& totals = Totals_();
        switch (kind) {
        case Kind::BufferCache:
            if (side == Side::Texture) {
                Cross(Reason::BufferCacheFromTexture, site);
            } else if (side == Side::Mixed) {
                CrossMixed(site);
            }
            break;
        case Kind::TextureCache:
            if (side == Side::Buffer) {
                Cross(Reason::TextureCacheFromBuffer, site);
            } else if (side == Side::Mixed) {
                CrossMixed(site);
            }
            break;
        case Kind::Scheduler:
            if (site == Site::SchedRecord) {
                ++totals.sched_records[Index(side)];
            } else {
                ++totals.sched_other[Index(side)];
            }
            ++totals.noted_sites[static_cast<std::size_t>(site)];
            if (side == Side::Mixed) {
                CrossMixed(site);
            }
            break;
        case Kind::SharedWrite:
            if (side == Side::Mixed) {
                CrossMixed(site);
            } else {
                Cross(Reason::SharedStateWrite, site);
            }
            break;
        case Kind::OwnWrite:
            ++totals.noted_sites[static_cast<std::size_t>(site)];
            if (side == Side::Mixed) {
                CrossMixed(site);
            }
            break;
        case Kind::Pool:
            if (side == Side::Mixed) {
                CrossMixed(site);
            } else {
                scratch.pool_sides |= static_cast<std::uint8_t>(1u << Index(side));
                constexpr std::uint8_t both = (1u << Index(Side::Texture)) | (1u << Index(Side::Buffer));
                if ((scratch.pool_sides & both) == both && !scratch.pool_crossed) {
                    scratch.pool_crossed = true; // one crossing per draw: the second side arrived
                    Cross(Reason::SharedPool, site);
                }
            }
            break;
        case Kind::Interleave:
        case Kind::Statement:
        case Kind::None:
            break;
        }
    }

    /// `count` entries added to the descriptor queue by the current side.
    void OnQueueAdd(std::size_t count) {
        if (!scratch.active) {
            return;
        }
        const Side side = current_side;
        PathTotals& totals = Totals_();
        totals.entries[Index(side)] += count;
        if (side != scratch.queue_last) {
            scratch.queue_last = side;
            if (++scratch.queue_runs == 3) {
                Cross(Reason::DescriptorInterleave, Site::QueueInterleave);
            }
        }
        if (side == Side::Mixed) {
            CrossMixed(Site::QueueInterleave);
        }
    }

    void OnGuestRead() {
        if (scratch.active) {
            ++Totals_().guest_reads[Index(current_side)];
        }
    }

    /// The window's counters, emptied. The draw in progress (none, when the report runs) is not touched.
    [[nodiscard]] Totals Take() {
        Totals taken = window;
        window = Totals{};
        return taken;
    }

private:
    struct Scratch {
        bool active{};
        Path path{Path::Graphics};
        std::uint64_t last{};
        unsigned mask{};          ///< bit per Reason that happened in this draw
        std::size_t first{};      ///< the first Reason, valid when mask != 0
        Site statement{Site::None};
        Side queue_last{Side::None};
        unsigned queue_runs{};
        std::uint8_t pool_sides{}; ///< bit per Side that took memory from the staging pool
        bool pool_crossed{};
    };

    PathTotals& GraphicsTotals() {
        return window.path[static_cast<std::size_t>(Path::Graphics)];
    }

    PathTotals& Totals_() {
        return window.path[static_cast<std::size_t>(scratch.path)];
    }

    void Charge(std::uint64_t now) {
        if (now > scratch.last) {
            Totals_().ticks[Index(current_side)] += now - scratch.last;
        }
        scratch.last = now;
    }

    void Cross(Reason reason, Site site) {
        if (scratch.mask == 0) {
            scratch.first = static_cast<std::size_t>(reason);
        }
        scratch.mask |= 1u << static_cast<unsigned>(reason);
        ++Totals_().crossing_sites[static_cast<std::size_t>(site)];
    }

    void CrossMixed(Site site) {
        Cross(Reason::MixedStatement, scratch.statement != Site::None ? scratch.statement : site);
    }

    Scratch scratch{};
    Totals window{};
};

/// The draw thread's own tracker (see the threads note above).
inline Tracker tracker;

// The probes, called from the code the sides run. Each is one load of the thread-local and a compare when no side is current.

inline void BufferCacheEntry(Site site) {
    if (current_side != Side::None) [[unlikely]] {
        tracker.OnEntry(Kind::BufferCache, site);
    }
}
inline void TextureCacheEntry(Site site) {
    if (current_side != Side::None) [[unlikely]] {
        tracker.OnEntry(Kind::TextureCache, site);
    }
}
inline void SchedulerCall(Site site) {
    if (current_side != Side::None) [[unlikely]] {
        tracker.OnEntry(Kind::Scheduler, site);
    }
}
/// A write to state both sides read (dirty flags, the descriptor queue's state).
inline void SharedWrite(Site site) {
    if (current_side != Side::None) [[unlikely]] {
        tracker.OnEntry(Kind::SharedWrite, site);
    }
}
/// A write to state only the writing side reads: noted, a crossing only inside a Mixed statement.
inline void OwnWrite(Site site) {
    if (current_side != Side::None) [[unlikely]] {
        tracker.OnEntry(Kind::OwnWrite, site);
    }
}
inline void PoolUse() {
    if (current_side != Side::None) [[unlikely]] {
        tracker.OnEntry(Kind::Pool, Site::StagingPool);
    }
}
inline void QueueAdd(std::size_t count = 1) {
    if (current_side != Side::None) [[unlikely]] {
        tracker.OnQueueAdd(count);
    }
}
inline void GuestRead() {
    if (current_side != Side::None) [[unlikely]] {
        tracker.OnGuestRead();
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// The line.

namespace Detail {
[[nodiscard]] inline double PerSecond(std::uint64_t value, double seconds) {
    return seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0;
}
[[nodiscard]] inline double Percent(std::uint64_t part, std::uint64_t whole) {
    return whole != 0 ? static_cast<double>(part) * 100.0 / static_cast<double>(whole) : 0.0;
}
} // namespace Detail

using ShaderBuildStats::Fixed;

/// "texture side {t} us, buffer side {b} us, mixed {m} us, neither {x} us", per draw.
[[nodiscard]] inline std::string FormatTimes(const PathTotals& p, double ticks_per_us) {
    const auto us = [&](Side side) {
        return Fixed(ticks_per_us > 0.0 && p.draws != 0 ? static_cast<double>(p.ticks[Index(side)]) / ticks_per_us /
                                                              static_cast<double>(p.draws)
                                                        : 0.0,
                     2);
    };
    return "texture side " + us(Side::Texture) + " us, buffer side " + us(Side::Buffer) + " us, mixed " + us(Side::Mixed) +
           " us, neither " + us(Side::None) + " us";
}

[[nodiscard]] inline std::string FormatPerDraw(const PathTotals& p, const std::array<std::uint64_t, SideCount>& counts) {
    const auto per = [&](Side side) {
        return Fixed(p.draws != 0 ? static_cast<double>(counts[Index(side)]) / static_cast<double>(p.draws) : 0.0, 2);
    };
    return "texture " + per(Side::Texture) + " buffer " + per(Side::Buffer);
}

[[nodiscard]] inline std::string FormatReasons(const PathTotals& p, double seconds) {
    std::string text;
    for (std::size_t reason = 0; reason < ReasonCount; ++reason) {
        text += (reason != 0 ? ", " : "");
        text += std::string{kReasonNames[reason]} + " " + Fixed(Detail::PerSecond(p.first_reason[reason], seconds), 0) + "/s";
    }
    return text;
}

/// "{reason} {n}/s, ...": the draws that took the legacy body under draw_sides=split, by reason.
[[nodiscard]] inline std::string FormatLegacyUnderSplit(const PathTotals& p, double seconds) {
    std::string text;
    for (std::size_t reason = 0; reason < LegacyReasonCount; ++reason) {
        text += (reason != 0 ? ", " : "");
        text += std::string{kLegacyReasonNames[reason]} + " " + Fixed(Detail::PerSecond(p.legacy_under_split[reason], seconds), 0) + "/s";
    }
    return text;
}

/// The draw_sides=split part of the line: how many draws went through the split body, how many took the legacy body under
/// the policy and why, and the self-check counters, which are zero when the ranges and the overlay are right.
[[nodiscard]] inline std::string FormatSplit(const PathTotals& p, double seconds) {
    return "split body " + Fixed(Detail::PerSecond(p.split_draws, seconds), 0) + "/s; legacy body under split by reason: " +
           FormatLegacyUnderSplit(p, seconds) + "; payload check: ranges " + std::to_string(p.payload_ranges) + ", short " +
           std::to_string(p.payload_short) + ", long " + std::to_string(p.payload_long) + ", unwritten entries " +
           std::to_string(p.payload_unwritten) + "; flag conflicts " + std::to_string(p.flag_conflicts);
}

/// The crossing sites with the most events, most first (at most `limit`, none with a zero count).
[[nodiscard]] inline std::string FormatTopSites(const PathTotals& p, double seconds, std::size_t limit) {
    std::array<std::pair<std::uint64_t, std::size_t>, SiteCount> order{};
    for (std::size_t site = 0; site < SiteCount; ++site) {
        order[site] = {p.crossing_sites[site], site};
    }
    std::ranges::sort(order, [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    std::string text;
    for (std::size_t i = 0; i < limit && i < order.size() && order[i].first != 0; ++i) {
        text += (i != 0 ? ", " : "");
        text += std::string{kSites[order[i].second].name} + " " + Fixed(Detail::PerSecond(order[i].first, seconds), 0) + "/s";
    }
    return text.empty() ? std::string{"none"} : text;
}

/// The line of the report (Perf group, full level): graphics draws, then the compute dispatches.
[[nodiscard]] inline std::string FormatLine(const Totals& totals, double ticks_per_us, double seconds) {
    const PathTotals& g = totals.path[static_cast<std::size_t>(Path::Graphics)];
    const PathTotals& c = totals.path[static_cast<std::size_t>(Path::Compute)];
    std::string line = "Draw sides (PD-0, draw-path-plan 24): draws " + Fixed(Detail::PerSecond(g.draws, seconds), 0) +
                       "/s, splittable " + Fixed(Detail::Percent(g.splittable, g.draws), 1) +
                       "%; not splittable by the first reason: " + FormatReasons(g, seconds) +
                       "; splittable if the descriptor interleave is set aside " +
                       Fixed(Detail::Percent(g.splittable_without_interleave, g.draws), 1) + "%; per draw: " +
                       FormatTimes(g, ticks_per_us) + "; scheduler records " + FormatPerDraw(g, g.sched_records) +
                       "; other scheduler calls " + FormatPerDraw(g, g.sched_other) + "; descriptor entries " +
                       FormatPerDraw(g, g.entries) + "; guest memory reads " + FormatPerDraw(g, g.guest_reads) +
                       "; top crossing sites: " + FormatTopSites(g, seconds, 5) + "; " + FormatSplit(g, seconds);
    line += "; compute: ";
    if (c.draws == 0) {
        line += "no dispatches";
    } else {
        line += "dispatches " + Fixed(Detail::PerSecond(c.draws, seconds), 0) + "/s, splittable " +
                Fixed(Detail::Percent(c.splittable, c.draws), 1) + "%; not splittable by the first reason: " +
                FormatReasons(c, seconds) + "; per dispatch: " + FormatTimes(c, ticks_per_us) + "; scheduler records " +
                FormatPerDraw(c, c.sched_records) + "; descriptor entries " + FormatPerDraw(c, c.entries) +
                "; guest memory reads " + FormatPerDraw(c, c.guest_reads) + "; top crossing sites: " +
                FormatTopSites(c, seconds, 3);
    }
    return line;
}

} // namespace VideoCommon::DrawSides

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstring>
#include <deque>
#include <exception>
#include <vector>
#include <utility>
#include <string>
#include <string_view>
#include <map>
#include <chrono>
#include <atomic>
#include <bit>
#include <sstream>
#include <thread>
#include <algorithm>
#include <unordered_map>
#include <set>
#include <tuple>
#include <array>
#include <memory>
#include <cstdlib>
#include <fstream>
#include <filesystem>
#include <mutex>

#include <fmt/format.h>

#include "video_core/gpu.h"
#include "video_core/gpu_thread_placement.h"
#include "video_core/renderer_base.h"
#include "video_core/renderer_vulkan/renderer_vulkan.h"

#include "common/alignment.h"
#include "common/assert.h"
#include "shader_recompiler/exception.h"
#include "common/log_budget.h"
#include "common/logging.h"
#include "common/scope_exit.h"
#include "common/thread.h"
#include "core/policy_registry.h"
#include "common/settings.h"
#include "video_core/textures/decoders.h"
#include "video_core/buffer_cache/buffer_cache.h"
#include "video_core/buffer_cache/guest_write_notice.h"
#include "video_core/buffer_cache/volatile_pages.h"
#include "video_core/buffer_cache/word_manager.h"
#include "video_core/gpu_logging/gpu_logging.h"
#include "video_core/control/channel_state.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/diag_ceiling.h"
#include "video_core/diag_skip.h"
#include "video_core/draw_shortcuts.h"
#include "video_core/ring_shortcuts.h"
#include "video_core/quiet_pages.h"
#include "video_core/health.h"
#include "video_core/host1x/gpu_device_memory_manager.h"
#include "video_core/renderer_vulkan/blit_image.h"
#include "video_core/renderer_vulkan/fixed_pipeline_state.h"
#include "video_core/renderer_vulkan/maxwell_to_vk.h"
#include "video_core/renderer_vulkan/vk_buffer_cache.h"
#include "video_core/renderer_vulkan/vk_compute_pipeline.h"
#include "video_core/renderer_vulkan/vk_descriptor_pool.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/back_thread_stats.h"
#include "video_core/composite_owner.h"
#include "video_core/list_diag/cmd.h"
#include "video_core/list_diag/thread_mark.h"
#include "video_core/lot_census.h"
#include "video_core/render_thread.h"
#include "video_core/gpu_written_pages.h"
#include "video_core/page_ledger.h"
#include "video_core/render_pages.h"
#include "video_core/render_view.h"
#include "video_core/session_lifecycle.h"
#include "video_core/mesh_stats.h"
#include "video_core/query_cache/query_publication.h"
#include "video_core/query_cache/sample_segments.h"
#include "video_core/renderer_vulkan/vk_query_cache.h"
#include "video_core/indirect_reset.h"
#include "video_core/renderer_vulkan/vk_rasterizer.h"
#include "video_core/renderer_vulkan/compute_write_order.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_staging_buffer_pool.h"
#include "video_core/renderer_vulkan/vk_state_tracker.h"
#include "video_core/renderer_vulkan/vk_texture_cache.h"
#include "video_core/renderer_vulkan/vk_update_descriptor.h"
#include "video_core/shader_cache.h"
#include "video_core/texture_cache/compact_texture_table.h"
#include "video_core/texture_cache/discard_watch.h"
#include "video_core/texture_cache/texture_cache_base.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"
#include "video_core/accuracy_parts.h"

namespace Vulkan {

namespace {
// docs/draw-path-plan.md 29 (PD-2 E2, policy render_thread): the thread-locals of the thread that prepares draws (E) that a
// draw body reads or writes, lent to the render thread with each draw and given back after it (render_thread.h
// LentIdentity). Each one, with what it decides: the statistics thread's flags (LockTimer and the scheduler's waits count
// by is_draw_thread; FlushCaching hands its batch origins to InnerInvalidation; the macro-write and wait-origin tags), the
// command list diagnostic's owner (CmdDiag::BeginWork and the producers of a draw), the list diagnostic's thread role and
// the composite owner's token (TickWork, run at the end of every draw, records the owner the present compares with).
#define RENDER_THREAD_SLOT(name, type, expression)                                                                     \
    struct name {                                                                                                      \
        using Type = type;                                                                                             \
        static Type& Get() {                                                                                           \
            return expression;                                                                                         \
        }                                                                                                              \
    }
RENDER_THREAD_SLOT(DrawThreadSlot, bool, VideoCommon::BackStats::is_draw_thread);
RENDER_THREAD_SLOT(FlushOriginsSlot, u8, VideoCommon::BackStats::flush_batch_origins);
RENDER_THREAD_SLOT(MacroWriteSlot, bool, VideoCommon::BackStats::applying_macro_write);
RENDER_THREAD_SLOT(WaitOriginSlot, VideoCommon::GpuWaitOrigins::Origin, VideoCommon::BackStats::wait_origin);
RENDER_THREAD_SLOT(SyncWaitReadSlot, bool, VideoCommon::BackStats::sync_wait_is_read);
RENDER_THREAD_SLOT(OwnerChannelSlot, u64, VideoCommon::CmdDiag::owner_channel);
RENDER_THREAD_SLOT(OwnerPositionSlot, u64, VideoCommon::CmdDiag::owner_position);
RENDER_THREAD_SLOT(OwnerSpaceSlot, u64, VideoCommon::CmdDiag::owner_address_space);
RENDER_THREAD_SLOT(OwnerEpochSlot, u64, VideoCommon::CmdDiag::owner_epoch);
RENDER_THREAD_SLOT(ThreadRoleSlot, VideoCommon::ListDiag::ThreadRole, VideoCommon::ListDiag::t_role);
RENDER_THREAD_SLOT(CompositeTokenSlot, std::uint64_t, VideoCommon::CompositeOwner::ThreadToken());
#undef RENDER_THREAD_SLOT
using DrawIdentity =
    VideoCommon::RenderThread::LentIdentity<DrawThreadSlot, FlushOriginsSlot, MacroWriteSlot, WaitOriginSlot,
                                            SyncWaitReadSlot, OwnerChannelSlot, OwnerPositionSlot, OwnerSpaceSlot,
                                            OwnerEpochSlot, ThreadRoleSlot, CompositeTokenSlot>;

/// The render thread's first statements: its name, priority and registration as a host thread (as GPUBack's).
void StartRenderThread(void* context) {
    Common::SetCurrentThreadName("GPURender");
    Common::SetCurrentThreadPriority(Common::ThreadPriority::Critical);
    Common::SetCurrentThreadToPerformanceCores();
    VideoCommon::GpuThreadPlacement::PinCurrentThread(VideoCommon::GpuThreadPlacement::Role::Render);
    static_cast<Tegra::GPU*>(context)->RegisterHostThread();
}
} // namespace

using Maxwell = Tegra::Engines::Maxwell3D::Regs;
using VideoCommon::ImageViewId;

// docs/draw-path-plan.md 29 (PD-2 E3, render_thread=verify): R's view of the bound 3D engine (render_view.h). E packs the
// delta of the written words before it lends a draw; R, inside the lent packet with E parked, applies it and compares.
namespace {
/// docs/critical-path-study.md 10.145 HD1: the update, its application and E's half of its filling live in render_view.h
/// (tested by the render-view harness); only the counters of the stages line stay here.
using ViewUpdate = VideoCommon::RenderView::ViewUpdate<Tegra::Engines::Maxwell3D>;
using VideoCommon::RenderView::ApplyViewUpdate;

struct ViewFeedStats {
    static void StagesWhole() {
        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.xp3_view_stages_whole, 1);
        }
    }
    static void StagesDelta(u32 count) {
        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.xp3_view_stages_delta, 1);
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.xp3_view_cbuf_changes, count);
        }
    }
};

/// docs/critical-path-study.md 10.135 T2-B1: the mode of the texture notice component for a policy that is not locked.
[[nodiscard]] VideoCommon::DrawShortcuts::TextureNoticeMode NoticeMode(
    Core::Policy::CpuWriteTextureNotice policy) noexcept {
    return policy == Core::Policy::CpuWriteTextureNotice::Verify ? VideoCommon::DrawShortcuts::TextureNoticeMode::Verify
                                                                 : VideoCommon::DrawShortcuts::TextureNoticeMode::Map;
}
} // namespace

struct RasterizerVulkan::RenderViewState : VideoCommon::RenderView::ViewFeed<Tegra::Engines::Maxwell3D, ViewFeedStats> {
    static constexpr std::size_t kWords = Maxwell::NUM_REGS;
    /// Words a packet carries by value; more written words in one packet ask for a seed (E parked: cheap in E3).
    static constexpr std::size_t kPairs = 512;
    using Written = VideoCommon::RenderView::WrittenWords<kWords>;
    /// The tracker an engine notes into. Function-local static storage: an engine keeps its pointer until the next bind and
    /// the engines (GPU::Impl's channels) may outlive the rasterizer, so the tracker must outlive both.
    static Written& SharedWritten() {
        static Written written;
        return written;
    }

    VideoCommon::RenderView::View<kWords> view;
    VideoCommon::RenderView::FlagOwnership owners;
    VideoCommon::RenderView::Delta<kPairs> delta;
    /// E4a: the handle words of the draw (verify: read in the lent draw and compared with the texture side's reads).
    VideoCommon::RenderView::HandleCapture capture;
    /// The engine the tracker is attached to (compared, dereferenced only while it is the bound one).
    Tegra::Engines::Maxwell3D* tracked{};
    /// E4c (render_thread=on): the view engine of each channel (made at its first bind); the bound one's is `engine`.
    std::unordered_map<s32, std::unique_ptr<Tegra::Engines::Maxwell3D>> engines;
    /// E4c: E's scratch for SyncViewEngine (applied at once).
    ViewUpdate sync;
    /// A catch-up entry ran on E since the last packet: it may have consumed or raised R's flags on the engine, which the
    /// delta does not carry; the view takes the engine's flags at the next draw instead of comparing them.
    bool resync{};
    /// PD2-SYNC-DIRTY: the last SyncViewEngine ran at a catch-up entry, for this bound engine and its epoch; a packet, a
    /// lent draw or a bind clears it (the view then moved without a sync).
    bool synced_at_catchup{false};
    const Tegra::Engines::Maxwell3D* synced_bound{nullptr};
    u64 synced_epoch{0};

    RenderViewState()
        : ViewFeed(SharedWritten(), Core::Policy::Session().render_thread == Core::Policy::RenderThread::On) {
        using Owner = VideoCommon::RenderView::FlagOwner;
        namespace CommonDirty = VideoCommon::Dirty;
        const auto assign = [this](std::size_t first, std::size_t last, Owner owner) {
            for (std::size_t flag = first; flag <= last; ++flag) {
                owners.Assign(flag, owner);
            }
        };
        // R: the texture side (descriptors), render targets, the rescale flags and the dynamic state.
        assign(CommonDirty::Descriptors, CommonDirty::RescaleScissors, Owner::R);
        assign(CommonDirty::DepthBiasGlobal, CommonDirty::DepthBiasGlobal, Owner::R);
        assign(Dirty::Viewports, Dirty::AlphaToOneEnable, Owner::R);
        assign(Dirty::BlendEnable, Dirty::ColorMask, Owner::R);
        // Both: read by the pipeline key (E's lookup) and by the dynamic state (R).
        assign(Dirty::VertexInput, Dirty::VertexBinding31, Owner::Both);
        assign(Dirty::Blending, Dirty::Blending, Owner::Both);
        assign(Dirty::ViewportSwizzles, Dirty::ViewportSwizzles, Owner::Both);
        // E (left out): the vertex and index buffers, the shaders and the pipeline key.
        for (std::size_t flag = 0; flag < VideoCommon::RenderView::FlagMask::kFlags; ++flag) {
            r_only_bits[flag] = owners.r_only.Test(flag);
            forwarded_bits[flag] = owners.Forwarded().Test(flag);
            both_bits[flag] = owners.both.Test(flag);
        }
    }
};
using VideoCommon::ImageViewType;


namespace {
/// EDEN_CATCHUP_CENSUS=1 (docs/critical-path-study.md 10.128 E2, measurement counter of AGENTS.md 4.1, removed once
/// consumers 6 and 7 are decided). What the "Render thread" line does not say, per statistics report window:
/// the entries of each CatchUpRender site (the denominator of its "E caught R up" count, which already says how often
/// R was behind, with the wait and sleep time per site); the TryPost* refusals that have no counter yet (draws are in the
/// lend reasons, the WFI in its refusal reasons, both on that line); and the blits: how many are must_accelerate, how many
/// found R behind, how many the texture cache declined. Off: one read of a static bool per site. On: one relaxed
/// fetch_add per counted event, plus a CaughtUp() read at the blit, DMA and inline entries.
namespace CatchUpCensus {
enum class Refused : u32 { Reset, Clear, Query, FragmentBarrier, Count };
constexpr std::array<const char*, static_cast<std::size_t>(Refused::Count)> REFUSED_NAMES{
    "counter reset", "clear", "query report", "fragment barrier"};
enum class Blit : u32 { SurfaceCopy, Dma, InlineToMemory, Count };
constexpr std::array<const char*, static_cast<std::size_t>(Blit::Count)> BLIT_NAMES{"surface copy", "DMA", "inline upload"};
struct Counters {
    std::array<std::atomic<u64>, static_cast<std::size_t>(VideoCommon::RenderView::CatchUpSite::Count)> entries{};
    std::array<std::atomic<u64>, static_cast<std::size_t>(Refused::Count)> refused{};
    std::array<std::atomic<u64>, static_cast<std::size_t>(Blit::Count)> blit_entries{};
    std::array<std::atomic<u64>, static_cast<std::size_t>(Blit::Count)> blit_behind{};
    std::atomic<u64> must_accelerate{}, must_accelerate_behind{}, declined{}, must_accelerate_declined{};
};
Counters counters{};

void Report(double seconds) {
    const auto rate = [&](std::atomic<u64>& value) {
        return fmt::format("{:.1f}", static_cast<double>(value.exchange(0, std::memory_order_relaxed)) / seconds);
    };
    std::string sites;
    for (std::size_t i = 0; i < counters.entries.size(); ++i) {
        const u64 n = counters.entries[i].load(std::memory_order_relaxed);
        if (n != 0) {
            sites += fmt::format("{}{} {}", sites.empty() ? "" : ", ",
                                 VideoCommon::RenderView::CatchUpSiteName(static_cast<VideoCommon::RenderView::CatchUpSite>(i)),
                                 rate(counters.entries[i]));
        }
    }
    std::string refused;
    for (std::size_t i = 0; i < counters.refused.size(); ++i) {
        refused += fmt::format("{}{} {}", refused.empty() ? "" : ", ", REFUSED_NAMES[i], rate(counters.refused[i]));
    }
    std::string blits;
    for (std::size_t i = 0; i < counters.blit_entries.size(); ++i) {
        const std::string entries = rate(counters.blit_entries[i]);
        blits += fmt::format("{}{} {} (R behind {})", blits.empty() ? "" : ", ", BLIT_NAMES[i], entries,
                             rate(counters.blit_behind[i]));
    }
    LOG_INFO(Render_Vulkan,
             "[CatchUpCensus] window {:.1f} s, per second: entries by site (E side, R found behind and the wait are in the "
             "Render thread line): {}; TryPost refused: {}; blit entries: {}; surface copies must_accelerate {} (R behind "
             "{}), declined by the texture cache {} (of those must_accelerate {})",
             seconds, sites.empty() ? std::string{"none"} : sites, refused, blits, rate(counters.must_accelerate),
             rate(counters.must_accelerate_behind), rate(counters.declined), rate(counters.must_accelerate_declined));
}
} // namespace CatchUpCensus
namespace LockHoldCensus {
void Report(double seconds);
}
namespace CatchUpCensus {
bool Enabled() {
    static const bool enabled = [] {
        const char* const value = std::getenv("EDEN_CATCHUP_CENSUS");
        const bool on = value != nullptr && value[0] == '1';
        if (on) {
            LOG_INFO(Render_Vulkan,
                     "[CatchUpCensus] on (EDEN_CATCHUP_CENSUS=1): per CatchUpRender site the entries, the TryPost "
                     "refusals with no counter yet and the blit entries (must_accelerate, R behind, declined), one line "
                     "per statistics report (needs the statistics on and render_thread=on). Interference: one relaxed "
                     "atomic add per counted event and a CaughtUp() read at the blit, DMA and inline entries; the "
                     "report hook is shared with EDEN_LOCK_HOLD_CENSUS");
            // The hook takes one function: LockHoldCensus::Report runs this report too, whichever key is on.
            VideoCommon::BackStats::SetLockHoldCensusReport(&LockHoldCensus::Report);
        }
        return on;
    }();
    return enabled;
}

void NoteEntry(VideoCommon::RenderView::CatchUpSite site) {
    if (Enabled()) [[unlikely]] {
        counters.entries[static_cast<std::size_t>(site)].fetch_add(1, std::memory_order_relaxed);
    }
}

/// A TryPost* that returns without having posted (or carried) anything; Accepted() before each success return. A thrown
/// fatal halt counts as a refusal too (the process ends then).
class Refusal {
public:
    explicit Refusal(Refused kind_) : kind{kind_} {}
    ~Refusal() {
        if (!accepted && Enabled()) [[unlikely]] {
            counters.refused[static_cast<std::size_t>(kind)].fetch_add(1, std::memory_order_relaxed);
        }
    }
    Refusal(const Refusal&) = delete;
    Refusal& operator=(const Refusal&) = delete;
    void Accepted() {
        accepted = true;
    }

private:
    Refused kind;
    bool accepted{};
};

/// Call before the entry's CatchUpRender: R is behind exactly when E would wait there.
void NoteBlit(Blit blit, bool render_thread_on, const VideoCommon::RenderThread::Channel<>* render_thread,
              bool must_accelerate) {
    if (!Enabled()) [[likely]] {
        return;
    }
    const bool behind = render_thread_on && render_thread != nullptr && render_thread->OnLender() &&
                        !render_thread->CaughtUp();
    counters.blit_entries[static_cast<std::size_t>(blit)].fetch_add(1, std::memory_order_relaxed);
    if (behind) {
        counters.blit_behind[static_cast<std::size_t>(blit)].fetch_add(1, std::memory_order_relaxed);
    }
    if (must_accelerate) {
        counters.must_accelerate.fetch_add(1, std::memory_order_relaxed);
        if (behind) {
            counters.must_accelerate_behind.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

void NoteSurfaceCopyDeclined(bool must_accelerate) {
    if (Enabled()) [[unlikely]] {
        counters.declined.fetch_add(1, std::memory_order_relaxed);
        if (must_accelerate) {
            counters.must_accelerate_declined.fetch_add(1, std::memory_order_relaxed);
        }
    }
}
} // namespace CatchUpCensus

/// EDEN_LOT_CENSUS=1 (docs/critical-path-study.md 10.152 SB1, measurement counter of AGENTS.md 4.1, removed once the lot
/// contract SB2 is decided; the counters are video_core/lot_census.h). One line per statistics report window: for each lot a
/// fence commit seals, the additions, the subtractions and the commits by thread and by the thread's state; the commits and
/// submissions of the render thread that find a newer packet queued (a count, not a rate: it is 0 today); the callers of
/// ClearDownload; the render thread's submissions by site. It needs the statistics on (the report hook is the one of
/// EDEN_LOCK_HOLD_CENSUS and EDEN_CATCHUP_CENSUS, which run it too). Nothing changes behaviour.
namespace LotCensusReport {
namespace LC = VideoCommon::LotCensus;
/// The channel the two probes read, set before the render thread starts and cleared when it is joined (StopThreads).
std::atomic<const VideoCommon::RenderThread::Channel<>*> channel{nullptr};

/// The calling thread and its state (thread-local reads, plus two atomic loads of the channel for the back's "R behind").
LC::Where Classify() noexcept {
    if (VideoCommon::RenderThread::Detail::render_of != nullptr) {
        return VideoCommon::RenderPages::playing_packet != 0 ? LC::Where::RenderPacket : LC::Where::RenderLent;
    }
    if (VideoCommon::BackStats::is_draw_thread) {
        if (RenderHalves::phase == RenderHalves::Phase::EHalf) {
            return LC::Where::BackPreparing;
        }
        const auto* const render = channel.load(std::memory_order_acquire);
        return render != nullptr && render->Played() < render->PostedPublished() ? LC::Where::BackBehind
                                                                                 : LC::Where::BackCaughtUp;
    }
    return LC::Where::Core;
}

/// On the render thread: a packet newer than the one it plays is already posted.
bool NewerQueued() noexcept {
    const auto* const render = channel.load(std::memory_order_acquire);
    if (render == nullptr) {
        return false;
    }
    const std::uint64_t playing = render->PlayingNumber();
    return playing != 0 && render->PostedPublished() > playing;
}

/// "bp 12.3, bc 4.5": the non-zero columns of a row, per second; empties the row. "-" when all are zero.
std::string Columns(std::array<std::atomic<u64>, LC::kWheres>& row, double seconds) {
    std::string text;
    for (std::size_t i = 0; i < row.size(); ++i) {
        const u64 n = row[i].exchange(0, std::memory_order_relaxed);
        if (n != 0) {
            text += fmt::format("{}{} {:.1f}", text.empty() ? "" : ", ", LC::WHERE_SHORT[i], static_cast<double>(n) / seconds);
        }
    }
    return text.empty() ? std::string{"-"} : text;
}

void Report(double seconds) {
    auto& c = LC::counters;
    std::string lots;
    for (std::size_t i = 0; i < LC::kLots; ++i) {
        const std::string add = Columns(c.add[i], seconds);
        const std::string sub = Columns(c.sub[i], seconds);
        const std::string sub_nonempty = Columns(c.sub_nonempty[i], seconds);
        const std::string commit = Columns(c.commit[i], seconds);
        const std::string commit_nonempty = Columns(c.commit_nonempty[i], seconds);
        const u64 newer = c.commit_newer[i].exchange(0, std::memory_order_relaxed);
        const u64 newer_nonempty = c.commit_newer_nonempty[i].exchange(0, std::memory_order_relaxed);
        if (add == "-" && sub == "-" && commit == "-" && newer == 0) {
            continue;
        }
        lots += fmt::format("{}{}: add [{}], sub [{}] (lot non-empty [{}]), commit [{}] (non-empty [{}]), on R with a newer "
                            "packet queued {} (non-empty {})",
                            lots.empty() ? "" : "; ", LC::LOT_NAMES[i], add, sub, sub_nonempty, commit, commit_nonempty, newer,
                            newer_nonempty);
    }
    std::string clears;
    for (std::size_t i = 0; i < LC::kClearSites; ++i) {
        const std::string row = Columns(c.clear[i], seconds);
        if (row != "-") {
            clears += fmt::format("{}{} [{}]", clears.empty() ? "" : "; ", LC::CLEAR_SITE_NAMES[i], row);
        }
    }
    std::string submits;
    for (std::size_t i = 0; i < LC::kSubmitSites; ++i) {
        const u64 total = c.submit_render[i].exchange(0, std::memory_order_relaxed);
        const u64 packet = c.submit_packet[i].exchange(0, std::memory_order_relaxed);
        const u64 newer = c.submit_newer[i].exchange(0, std::memory_order_relaxed);
        if (total != 0) {
            submits += fmt::format("{}{} {} (in a packet {}, with a newer packet queued {})", submits.empty() ? "" : "; ",
                                   LC::SUBMIT_SITE_NAMES[i], total, packet, newer);
        }
    }
    const std::string fence_commit = Columns(c.fence_commit, seconds);
    const u64 fence_newer = c.fence_commit_newer.exchange(0, std::memory_order_relaxed);
    const std::string accumulate = Columns(c.accumulate, seconds);
    LOG_INFO(Render_Vulkan,
             "[LotCensus] window {:.1f} s, per second by thread (bp back preparing, bc back caught up, bb back with R behind, "
             "co any other thread, rp render in a packet, rl render in a lent body, fe fence thread); the counts after \"newer\" "
             "and the submissions are window counts. Lots: {}. ClearDownload callers: {}. Fence commits [{}], on R with a "
             "newer packet queued {}; accumulates of a non-empty lot [{}]. R submissions (window counts) by site: {}",
             seconds, lots.empty() ? std::string{"none"} : lots, clears.empty() ? std::string{"none"} : clears, fence_commit,
             fence_newer, accumulate, submits.empty() ? std::string{"none"} : submits);
}

bool Enabled() {
    static const bool enabled = [] {
        const bool on = LC::Enabled();
        if (on) {
            LOG_INFO(Render_Vulkan,
                     "[LotCensus] on (EDEN_LOT_CENSUS=1, docs/critical-path-study.md 10.152 SB1): per lot a fence commit seals "
                     "(buffer download lot, fence copies in flight, early_pending, texture downloads, the query streamers' "
                     "lots) the additions, subtractions and commits by thread and state; commits and render submissions "
                     "that find a newer packet queued; ClearDownload callers; one line per statistics report (needs the "
                     "statistics on). Interference: a thread classification (thread-local reads, two atomic loads of the "
                     "render channel) and one relaxed atomic add per counted event; no lock, no wait, no work moved to "
                     "another thread; the report hook is shared with EDEN_LOCK_HOLD_CENSUS");
            LC::SetProbes(&Classify, &NewerQueued);
            // The hook takes one function: LockHoldCensus::Report runs this report too, whichever key is on.
            VideoCommon::BackStats::SetLockHoldCensusReport(&LockHoldCensus::Report);
        }
        return on;
    }();
    return enabled;
}

/// Before the render thread starts (the rasterizer's channel exists) and when it is joined.
void SetChannel(const VideoCommon::RenderThread::Channel<>* render) {
    channel.store(render, std::memory_order_release);
}
} // namespace LotCensusReport

/// docs/critical-path-study.md 10.152 SB2 (download_lots=positional): where the calling thread stands for the buffer cache's
/// download lots, read under the buffer cache's lock. `context` is the render channel, handed before the render thread
/// starts and taken back after it is joined (BufferCache::SetDownloadLotSeat). Thread-local reads and one acquire load of
/// the channel's played position; no lock, no wait.
namespace DownloadLotSeat {
namespace DL = VideoCommon::DownloadLots;
static_assert(DL::kSlots == VideoCommon::RenderThread::RingCapacity,
              "a pending lot per slot of the render thread's packet ring (SB2-B1)");

DL::Seat Read(const void* context) noexcept {
    const auto& render = *static_cast<const VideoCommon::RenderThread::Channel<>*>(context);
    DL::Seat seat;
    seat.played = render.Played();
    seat.position = seat.played;
    if (render.OnRender()) {
        // Rule 3: inside posted packet p, p once its commands are recorded, p - 1 before; a lent body, what is played.
        seat.in_order = true;
        seat.position = DL::PlayingPosition(render.PlayingNumber(),
                                            VideoCommon::RenderThread::RenderCap::PlayedDone(), seat.played);
    } else if (DL::fence_thread) {
        seat.in_order = true; // rule 2: it delivers fences up to what is played
    } else if (RenderHalves::phase == RenderHalves::Phase::EHalf && RenderHalves::continuation != nullptr) {
        seat.preparing = RenderHalves::continuation->number; // rule 1: the back inside a posted packet's half
    }
    return seat;
}
} // namespace DownloadLotSeat

/// EDEN_LOCK_HOLD_CENSUS=1 (docs/critical-path-study.md 10.125 P3, measurement counter of AGENTS.md 4.1, removed once
/// 10.124 item 4 is answered): how long threads that are neither the back nor the render thread hold the buffer or
/// texture cache mutex, per site. Off: one read of a static bool per site. On: two steady_clock reads per counted take.
///
/// =2 (docs/critical-path-study.md 10.158 item 1) does all of that and also asks, for every take above 1 ms, whether the
/// thread was running during it: the thread's own CPU time over the take (QueryThreadCycleTime) against the wall time.
/// Cycles much below wall mean the thread was off the CPU with the lock in hand (preempted, or blocked in a page fault or
/// a wait); cycles near wall mean the work is inside the take. The cycles are read at the start of every counted take,
/// because whether it will pass 1 ms is not known then: two reads per long take (start and end), one per short take,
/// inside the lock. Estimate, not measured here: one QueryThreadCycleTime call is a kernel transition of the order of
/// 0.2 to 1 us, so every counted take, long or short, is that much longer in mode 2 (OnCPUWrite(buffer), ~160 thousand
/// takes per second in the FE, feels it most; mode 2 is for finding the long takes, not for timing the short ones).
/// The calibration spins the starting thread for about 12 ms once.
#ifdef _WIN32
// Declared by hand, not through <windows.h>, which defines min, max and CreateEvent (core_timing.cpp link break, 2026-11-30).
// Same signature as realtimeapiset.h: BOOL(HANDLE, PULONG64), found in kernel32.
extern "C" __declspec(dllimport) int __stdcall QueryThreadCycleTime(void* thread, unsigned long long* cycles);
#endif
namespace LockHoldCensus {
enum class Site : u32 {
    OnCPUWriteBuffer,
    OnCPUWriteTexture,
    OnCachedWritesTexture,
    OnCachedWritesBuffer,
    OnCacheInvalidationTexture,
    OnCacheInvalidationBuffer,
    InvalidateRegionTexture,
    InvalidateRegionBuffer,
    FlushRegionTexture,
    FlushRegionBuffer,
    FlushRegionForReadTexture,
    FlushRegionForReadBuffer,
    GetFlushAreaTrapTexture,
    GetFlushAreaTrapBuffer,
    GetFlushAreaBuffer,
    GetFlushAreaTexture,
    UnmapMemoryTexture,
    UnmapMemoryBuffer,
    ModifyGPUMemoryTexture,
    Count,
};
constexpr std::array<const char*, static_cast<std::size_t>(Site::Count)> NAMES{
    "OnCPUWrite(buffer)",         "OnCPUWrite(texture)",          "OnCachedWrites(texture)",
    "OnCachedWrites(buffer)",     "OnCacheInvalidation(texture)", "OnCacheInvalidation(buffer)",
    "InvalidateRegion(texture)",  "InvalidateRegion(buffer)",     "FlushRegion(texture)",
    "FlushRegion(buffer)",        "FlushRegionForRead(texture)",  "FlushRegionForRead(buffer)",
    "GetFlushArea.trap(texture)", "GetFlushArea.trap(buffer)",    "GetFlushArea(buffer)",
    "GetFlushArea(texture)",      "UnmapMemory(texture)",         "UnmapMemory(buffer)",
    "ModifyGPUMemory(texture)",
};
struct Counters {
    std::atomic<u64> takes{};
    std::atomic<u64> hold_ns{};
    std::atomic<u64> max_ns{};
    std::atomic<u64> over_100us{};
    // Mode 2, takes above LONG_TAKE_NS.
    std::atomic<u64> long_takes{};
    std::atomic<u64> long_wall_ns{};
    std::atomic<u64> long_cycles{};
    std::atomic<u64> long_low_cpu{};   ///< cycles under LOW_CPU_FRACTION of the wall time
    std::atomic<u64> long_no_cycles{}; ///< no cycles for the take: the read failed, or this platform has none
};
std::array<Counters, static_cast<std::size_t>(Site::Count)> counters{};

/// Mode 2, the GetFlushArea.trap(buffer) takes above LONG_TAKE_NS that went through BufferCache::ReadTrapFlushArea: their
/// wall time split by the stamps of VideoCommon::LockHoldSplit (buffer_cache.h). land: LandDoneReadDownloads. area: the
/// early IsRegionGpuModified check before the landing plus ReadTraps::ReadArea. rest: wall minus the two (the
/// ReadTrapsActive test, the early-served accounting, Forget, cpu_read_ranges, and any time off the CPU between stamps).
struct TrapSplit {
    std::atomic<u64> takes{};
    std::atomic<u64> wall_ns{};
    std::atomic<u64> land_ns{};
    std::atomic<u64> area_ns{};
};
TrapSplit trap_split{};

constexpr u64 LONG_TAKE_NS = 1'000'000;
constexpr double LOW_CPU_FRACTION = 0.1;
/// Cycles per nanosecond of the unit QueryThreadCycleTime counts in, found by CalibrateCyclesPerNs in Mode(); 0 when
/// there are no cycles (not Windows, or the read failed). Written once inside Mode()'s initializer, read after it.
double cycles_per_ns = 0.0;

/// The calling thread's CPU cycles so far (Windows: the pseudo handle GetCurrentThread() returns, -2, so no call to it
/// and no <windows.h>). False where there are no cycles.
bool ReadCycles(unsigned long long& cycles) {
#ifdef _WIN32
    return QueryThreadCycleTime(reinterpret_cast<void*>(static_cast<std::intptr_t>(-2)), &cycles) != 0;
#else
    static_cast<void>(cycles);
    return false;
#endif
}

#ifdef _WIN32
/// Cycles per nanosecond while the thread runs flat out. QueryThreadCycleTime does not say what its unit is (it is not
/// guaranteed to be the core clock; on current Windows it follows the TSC), so the unit is measured instead of assumed:
/// spin 4 ms three times and keep the highest ratio (a preemption inside a spin only lowers it). Cycles to time later
/// is cycles / this value. Returns 0 when the cycles cannot be read.
double CalibrateCyclesPerNs() {
    double best = 0.0;
    for (int i = 0; i < 3; ++i) {
        unsigned long long c0{};
        unsigned long long c1{};
        if (!ReadCycles(c0)) {
            return 0.0;
        }
        const auto t0 = std::chrono::steady_clock::now();
        auto t1 = t0;
        while (t1 - t0 < std::chrono::milliseconds{4}) {
            t1 = std::chrono::steady_clock::now();
        }
        if (!ReadCycles(c1)) {
            return 0.0;
        }
        const double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
        best = (std::max)(best, static_cast<double>(c1 - c0) / ns);
    }
    return best;
}
#endif

/// Called by the statistics report (draw thread), once per window: reads and empties the counters. The report hook holds
/// one function, so this one also runs the E2 report (CatchUpCensus) and the lot report (LotCensusReport, SB1) when their
/// keys are on.
int Mode();
bool Enabled() {
    return Mode() != 0;
}
void Report(double seconds) {
    if (CatchUpCensus::Enabled()) {
        CatchUpCensus::Report(seconds);
    }
    if (LotCensusReport::Enabled()) {
        LotCensusReport::Report(seconds);
    }
    if (!Enabled()) {
        return; // only the E2 key registered the hook
    }
    std::string text;
    std::string long_text;
    u64 all_long = 0;
    u64 all_wall = 0;
    u64 all_cycles = 0;
    u64 all_low = 0;
    u64 all_none = 0;
    for (std::size_t i = 0; i < counters.size(); ++i) {
        Counters& c = counters[i];
        const u64 takes = c.takes.exchange(0, std::memory_order_relaxed);
        const u64 hold = c.hold_ns.exchange(0, std::memory_order_relaxed);
        const u64 max = c.max_ns.exchange(0, std::memory_order_relaxed);
        const u64 over = c.over_100us.exchange(0, std::memory_order_relaxed);
        const u64 long_takes = c.long_takes.exchange(0, std::memory_order_relaxed);
        const u64 long_wall = c.long_wall_ns.exchange(0, std::memory_order_relaxed);
        const u64 long_cycles = c.long_cycles.exchange(0, std::memory_order_relaxed);
        const u64 long_low = c.long_low_cpu.exchange(0, std::memory_order_relaxed);
        const u64 long_none = c.long_no_cycles.exchange(0, std::memory_order_relaxed);
        if (long_takes != 0) {
            all_long += long_takes;
            all_wall += long_wall;
            all_cycles += long_cycles;
            all_low += long_low;
            all_none += long_none;
            long_text += fmt::format("{}{} {} (wall {:.1f} ms, under 10% cpu {})", long_text.empty() ? "" : ", ",
                                     NAMES[i], long_takes, static_cast<double>(long_wall) / 1e6, long_low);
        }
        if (takes == 0) {
            continue;
        }
        text += fmt::format("{}{} {} takes, held {:.1f} us/s (max {:.1f} us, {} over 100 us)", text.empty() ? "" : "; ",
                            NAMES[i], takes, static_cast<double>(hold) / 1e3 / seconds,
                            static_cast<double>(max) / 1e3, over);
    }
    LOG_INFO(Render_Vulkan, "[LockHoldCensus] window {:.1f} s, takes off the back and render threads: {}", seconds,
             text.empty() ? std::string{"none"} : text);
    if (Mode() >= 2) {
        const u64 split_takes = trap_split.takes.exchange(0, std::memory_order_relaxed);
        const u64 split_wall = trap_split.wall_ns.exchange(0, std::memory_order_relaxed);
        const u64 split_land = trap_split.land_ns.exchange(0, std::memory_order_relaxed);
        const u64 split_area = trap_split.area_ns.exchange(0, std::memory_order_relaxed);
        const u64 split_rest = split_wall > split_land + split_area ? split_wall - split_land - split_area : 0;
        const std::string split_text =
            split_takes == 0
                ? std::string{"no long take went through ReadTrapFlushArea"}
                : fmt::format("{} long takes, wall {:.1f} ms = landing {:.1f} ms + area {:.1f} ms + rest {:.1f} ms",
                              split_takes, static_cast<double>(split_wall) / 1e6, static_cast<double>(split_land) / 1e6,
                              static_cast<double>(split_area) / 1e6, static_cast<double>(split_rest) / 1e6);
        // cpu = cycles / cycles_per_ns (measured at start-up): the time the thread ran during the takes, off the CPU
        // (preempted or blocked) otherwise.
        const double wall_ms = static_cast<double>(all_wall) / 1e6;
        const double cpu_ms = cycles_per_ns > 0.0 ? static_cast<double>(all_cycles) / cycles_per_ns / 1e6 : 0.0;
        const std::string cpu = cycles_per_ns > 0.0
                                    ? fmt::format("{:.1f} ms ({:.0f}% of wall)", cpu_ms,
                                                  wall_ms > 0.0 ? 100.0 * cpu_ms / wall_ms : 0.0)
                                    : std::string{"n/a (no cycles on this platform)"};
        LOG_INFO(Render_Vulkan,
                 "[LockHoldCensus] window {:.1f} s, long takes (over 1 ms): {}, wall {:.1f} ms, thread cpu {}, under 10% "
                 "cpu: {}, without cycles: {}; by site: {}; GetFlushArea.trap(buffer) split: {}",
                 seconds, all_long, wall_ms, cpu, all_low, all_none, long_text.empty() ? std::string{"none"} : long_text,
                 split_text);
    }
}

/// 0 off (no key, "0", or an unknown value, which is logged), 1 the census of docs/critical-path-study.md 10.125 P3, 2 the
/// census plus the cycles of every long take. Read once.
int Mode() {
    static const int mode = [] {
        const char* const value = std::getenv("EDEN_LOCK_HOLD_CENSUS");
        if (value == nullptr || value[0] == '\0' || (value[0] == '0' && value[1] == '\0')) {
            return 0;
        }
        if (!((value[0] == '1' || value[0] == '2') && value[1] == '\0')) {
            LOG_WARNING(Render_Vulkan, "[LockHoldCensus] EDEN_LOCK_HOLD_CENSUS={} is not 0, 1 or 2: the census stays off",
                        value);
            return 0;
        }
        const int on = value[0] - '0';
        LOG_INFO(Render_Vulkan,
                 "[LockHoldCensus] on (EDEN_LOCK_HOLD_CENSUS={}): per site, takes of the buffer/texture cache mutex "
                 "by threads that are neither the back nor the render thread, the time held (sum, max) and the "
                 "takes over 100 us, one line per statistics report (needs the statistics on). Interference: two "
                 "steady_clock reads per counted take, inside the lock",
                 on);
        if (on >= 2) {
#ifdef _WIN32
            cycles_per_ns = CalibrateCyclesPerNs();
            LOG_INFO(Render_Vulkan,
                     "[LockHoldCensus] mode 2: per take over 1 ms, the thread's own cpu time (QueryThreadCycleTime) "
                     "against the wall time, and for GetFlushArea.trap(buffer) the wall split into landing the read "
                     "downloads, computing the area (early check plus ReadArea) and the rest. Interference, on top of "
                     "mode 1: one cycle read at the start of every counted take and one more at the end of each take "
                     "over 1 ms (estimated at 0.2 to 1 us each, not measured), two to six clock stamps inside "
                     "ReadTrapFlushArea per GetFlushArea.trap(buffer) take (inside the lock, tens of ns each), and a "
                     "one-time 12 ms spin to calibrate the cycle unit: {:.3f} cycles per ns measured (cycles / that "
                     "= time; the unit is not promised to be the core clock). Under 10% cpu means cycles under 10% of "
                     "the take's wall time",
                     cycles_per_ns);
            if (cycles_per_ns <= 0.0) {
                LOG_ERROR(Render_Vulkan, "[LockHoldCensus] mode 2: the cycle read failed, takes are counted without it");
            }
#else
            LOG_WARNING(Render_Vulkan,
                        "[LockHoldCensus] mode 2: thread cycles do not exist on this platform (QueryThreadCycleTime is "
                        "Windows only): only the wall time and the GetFlushArea.trap(buffer) split are reported");
#endif
        }
        VideoCommon::BackStats::SetLockHoldCensusReport(&Report);
        return on;
    }();
    return mode;
}

/// Built right after the lock (and its CacheLockMark), so it is destroyed before the unlock: it measures the time held,
/// not the wait. The back is the statistics' draw thread (BackStats::is_draw_thread, with or without the render thread)
/// and E (RenderThread::Channel::OnLender) with render_thread=on; R is OnRender.
class Hold {
public:
    Hold(Site site_, const VideoCommon::RenderThread::Channel<>* render_thread) {
        const int mode = Mode();
        if (mode == 0) [[likely]] {
            return;
        }
        if (VideoCommon::BackStats::is_draw_thread ||
            (render_thread != nullptr && (render_thread->OnLender() || render_thread->OnRender()))) {
            return;
        }
        site = &counters[static_cast<std::size_t>(site_)];
        // Cycles before the clock, so the cycle window contains the wall window (the end reads them in the other order).
        if (mode >= 2) {
            cycles_on = true;
            have_start_cycles = ReadCycles(start_cycles);
            if (site_ == Site::GetFlushAreaTrapBuffer) {
                // ReadTrapFlushArea stamps its parts while this is set (buffer_cache_base.h, LockHoldSplit).
                VideoCommon::LockHoldSplit::split = {};
                VideoCommon::LockHoldSplit::split.active = true;
                arm_split = true;
            }
        }
        start = std::chrono::steady_clock::now();
    }
    ~Hold() {
        if (site == nullptr) [[likely]] {
            return;
        }
        const u64 ns = static_cast<u64>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count());
        VideoCommon::LockHoldSplit::Split split{};
        if (arm_split) [[unlikely]] {
            split = VideoCommon::LockHoldSplit::split;
            VideoCommon::LockHoldSplit::split.active = false;
        }
        site->takes.fetch_add(1, std::memory_order_relaxed);
        site->hold_ns.fetch_add(ns, std::memory_order_relaxed);
        if (ns > 100'000) {
            site->over_100us.fetch_add(1, std::memory_order_relaxed);
        }
        u64 max = site->max_ns.load(std::memory_order_relaxed);
        while (ns > max && !site->max_ns.compare_exchange_weak(max, ns, std::memory_order_relaxed)) {
        }
        if (cycles_on && ns > LONG_TAKE_NS) [[unlikely]] {
            site->long_takes.fetch_add(1, std::memory_order_relaxed);
            site->long_wall_ns.fetch_add(ns, std::memory_order_relaxed);
            unsigned long long end_cycles{};
            if (have_start_cycles && cycles_per_ns > 0.0 && ReadCycles(end_cycles) && end_cycles >= start_cycles) {
                const u64 cycles = end_cycles - start_cycles;
                site->long_cycles.fetch_add(cycles, std::memory_order_relaxed);
                if (static_cast<double>(cycles) < LOW_CPU_FRACTION * static_cast<double>(ns) * cycles_per_ns) {
                    site->long_low_cpu.fetch_add(1, std::memory_order_relaxed);
                }
            } else {
                site->long_no_cycles.fetch_add(1, std::memory_order_relaxed);
            }
            if (arm_split && split.entered) {
                trap_split.takes.fetch_add(1, std::memory_order_relaxed);
                trap_split.wall_ns.fetch_add(ns, std::memory_order_relaxed);
                trap_split.land_ns.fetch_add(split.land_ns, std::memory_order_relaxed);
                trap_split.area_ns.fetch_add(split.area_ns, std::memory_order_relaxed);
            }
        }
    }
    Hold(const Hold&) = delete;
    Hold& operator=(const Hold&) = delete;

private:
    Counters* site{};
    std::chrono::steady_clock::time_point start{};
    unsigned long long start_cycles{};
    bool cycles_on{};
    bool have_start_cycles{};
    bool arm_split{}; ///< this take armed VideoCommon::LockHoldSplit::split (the GetFlushArea.trap(buffer) site, mode 2)
};
} // namespace LockHoldCensus

/// The statistics report's source of the device's video memory (the `Video memory` line): the accessor of the performance
/// overlay, one read-only driver query once per report. The renderer outlives the rasterizer's draws.
/// L4-0 (docs/draw-path-plan.md 32.49, 32.53): the counter a wait of E for R is timed into, or null with the statistics
/// off (no clock read then).
std::atomic<u64>* WaitCounter(std::atomic<u64>& counter) {
    return VideoCommon::BackStats::Enabled() ? &counter : nullptr;
}
std::atomic<u64>* OtherWaitCounter(VideoCommon::RenderView::OtherWait site) {
    return WaitCounter(VideoCommon::RenderView::checks.other_wait_ticks[static_cast<std::size_t>(site)]);
}
using TimedWait = VideoCommon::RenderView::WaitSpan<u64 (*)()>;

bool QueryVideoMemoryOf(void* gpu, u64& used, u64& budget) {
    return static_cast<Tegra::GPU*>(gpu)->Renderer().QueryVideoMemory(used, budget);
}

/// docs/draw-path-plan.md 20.1: the pages a range touches, as a range. The quiet bit speaks for a whole page, so the
/// classification that sets it asks each cache about the whole page; an empty range stays empty (nothing to invalidate).
std::pair<DAddr, std::size_t> PageRange(DAddr addr, std::size_t size) {
    if (size == 0) {
        return {addr, 0};
    }
    constexpr u64 page = VideoCommon::QuietPages::PageSize;
    const DAddr begin = addr & ~(page - 1);
    return {begin, static_cast<std::size_t>(((addr + size + page - 1) & ~(page - 1)) - begin)};
}

/// docs/draw-path-plan.md 20.1, the self-check: the quiet bits called a batch quiet and the locked classification found
/// something, with the bits still set afterwards. Counted by the caller; logged here, with a budget.
void LogQuietDisagreement(const char* kind, DAddr addr, std::size_t size, VideoCommon::DrawShortcuts::FirstChange first) {
    static Common::LogBudget budget{16};
    if (const auto note = budget.Next(); note.log) {
        LOG_ERROR(Render_Vulkan,
                  "[QuietInvalidations] self-check disagreement ({}): the quiet bits called the batch quiet (first range "
                  "{:#x}, {} bytes) and the locked classification found {}; the bits of the batch are cleared (disagreements "
                  "in this session: {}; docs/draw-path-plan.md 20.1)",
                  kind, addr, size, VideoCommon::DrawShortcuts::FirstChangeName(first), note.total);
    }
}

struct DrawParams {
    u32 base_instance;
    u32 num_instances;
    u32 base_vertex;
    u32 num_vertices;
    u32 first_index;
    bool is_indexed;
};

VkViewport GetViewportState(const Device& device, const Maxwell& regs, size_t index, float scale) {
    const auto& src = regs.viewport_transform[index];
    const auto conv = [scale](float value) {
        float new_value = value * scale;
        if (scale < 1.0f) {
            const bool sign = std::signbit(value);
            new_value = std::round(std::abs(new_value));
            new_value = sign ? -new_value : new_value;
        }
        return new_value;
    };
    const float x = conv(src.translate_x - src.scale_x);
    const float width = conv(src.scale_x * 2.0f);
    float y = conv(src.translate_y - src.scale_y);
    float height = conv(src.scale_y * 2.0f);

    const bool lower_left = regs.window_origin.mode != Maxwell::WindowOrigin::Mode::UpperLeft;
    const bool y_negate = !device.IsNvViewportSwizzleSupported() &&
                          src.swizzle.y == Maxwell::ViewportSwizzle::NegativeY;

    if (lower_left) {
        // Flip by surface clip height: Y_vk = H - Y_hw, so viewport.y = H - (translate_y - scale_y)
        // and viewport.height = -2 * scale_y. This agrees with y + H when y == 0 and keeps
        // sub-viewports and negative-height LowerLeft viewports inside the render area.
        y = conv(static_cast<f32>(regs.surface_clip.height)) - y;
        height = -height;
    }

    if (y_negate) {
        // Flip by viewport height
        y += height;
        height = -height;
    }

    const float reduce_z = regs.depth_mode == Maxwell::DepthMode::MinusOneToOne ? 1.0f : 0.0f;
    VkViewport viewport{
        .x = x,
        .y = y,
        .width = width != 0.0f ? width : 1.0f,
        .height = height != 0.0f ? height : 1.0f,
        .minDepth = src.translate_z - src.scale_z * reduce_z,
        .maxDepth = src.translate_z + src.scale_z,
    };
    if (!device.IsExtDepthRangeUnrestrictedSupported()) {
        viewport.minDepth = std::clamp(viewport.minDepth, 0.0f, 1.0f);
        viewport.maxDepth = std::clamp(viewport.maxDepth, 0.0f, 1.0f);
    }
    return viewport;
}

VkRect2D GetScissorState(const Maxwell& regs, size_t index, u32 up_scale = 1, u32 down_shift = 0) {
    const auto& src = regs.scissor_test[index];
    VkRect2D scissor{};
    const auto scale_up = [&](s32 value) -> s32 {
        if (value == 0) {
            return 0U;
        }
        const s32 upset = value * up_scale;
        s32 acumm = 0;
        if ((up_scale >> down_shift) == 0) {
            acumm = upset % 2;
        }
        const s32 converted_value = (value * up_scale) >> down_shift;
        return value < 0 ? std::min<s32>(converted_value - acumm, -1)
                         : std::max<s32>(converted_value + acumm, 1);
    };

    const bool lower_left = regs.window_origin.mode != Maxwell::WindowOrigin::Mode::UpperLeft;
    const s32 clip_height = regs.surface_clip.height;

    // Flip coordinates if lower left
    s32 min_y = lower_left ? (clip_height - src.max_y) : src.min_y.Value();
    s32 max_y = lower_left ? (clip_height - src.min_y) : src.max_y.Value();

    // Bound to render area
    min_y = (std::max)(min_y, 0);
    max_y = (std::max)(max_y, 0);

    if (src.enable) {
        scissor.offset.x = scale_up(src.min_x);
        scissor.offset.y = scale_up(min_y);
        scissor.extent.width = scale_up(src.max_x - src.min_x);
        scissor.extent.height = scale_up(max_y - min_y);
    } else {
        scissor.offset.x = 0;
        scissor.offset.y = 0;
        scissor.extent.width = (std::numeric_limits<s32>::max)();
        scissor.extent.height = (std::numeric_limits<s32>::max)();
    }
    return scissor;
}

/// What the clear Clear() is about to record writes, from the registers Clear() itself reads, for the texture cache
/// to tell whether a render target it creates for this clear needs its guest bytes
/// (docs/gpu-contract-inventory.md 7.10.11, step 1). Any register Clear() does not honor that could make the clear
/// smaller gives an empty rectangle: "cannot tell". So does a host conditional rendering in effect: the clear is
/// recorded, but vkCmdClearAttachments under VK_EXT_conditional_rendering is executed only if the condition holds.
VideoCommon::ClearCover::Clear MakeClearCover(const Maxwell& regs, u32 layer_count,
                                              bool host_conditional) {
    VideoCommon::ClearCover::Clear cover{};
    cover.color_all_channels = regs.clear_surface.R && regs.clear_surface.G && regs.clear_surface.B &&
                               regs.clear_surface.A;
    cover.color_index = regs.clear_surface.RT;
    cover.depth = regs.clear_surface.Z != 0;
    cover.stencil = regs.clear_surface.S != 0;
    cover.stencil_mask = regs.stencil_front_mask;
    cover.base_layer = regs.clear_surface.layer;
    cover.layer_count = layer_count;
    if (regs.clear_control.use_viewport_clip0 || host_conditional) {
        return cover;
    }
    constexpr u32 unbounded = static_cast<u32>((std::numeric_limits<s32>::max)());
    if (!regs.clear_control.use_scissor) {
        cover.x1 = unbounded;
        cover.y1 = unbounded;
        return cover;
    }
    // The scissor as Clear() computes it, unscaled. The scaled one of a rescaled framebuffer contains what this one
    // contains: its origin stays at zero and its extent is never below the scaled size of the image.
    const VkRect2D scissor = GetScissorState(regs, 0);
    if (scissor.extent.width > unbounded || scissor.extent.height > unbounded) {
        // An inverted rectangle wrapped around.
        return cover;
    }
    cover.x0 = scissor.offset.x;
    cover.y0 = scissor.offset.y;
    cover.x1 = s64{scissor.offset.x} + scissor.extent.width;
    cover.y1 = s64{scissor.offset.y} + scissor.extent.height;
    return cover;
}

VideoCommon::MeshDraw::Launch MeshLaunchOf(const Tegra::Engines::Maxwell3D::DrawManager::State& draw_state,
                                             bool is_indexed) {
    return VideoCommon::MeshDraw::LaunchOf({
        .indexed = is_indexed,
        .vertex_count = draw_state.vertex_buffer.count,
        .vertex_first = draw_state.vertex_buffer.first,
        .index_count = draw_state.index_buffer.count,
        .index_first = draw_state.index_buffer.first,
        .quad_topology = draw_state.topology == Maxwell::PrimitiveTopology::Quads ||
                         draw_state.topology == Maxwell::PrimitiveTopology::QuadStrip,
    });
}

DrawParams MakeDrawParams(const Tegra::Engines::Maxwell3D::DrawManager::State& draw_state, u32 num_instances, bool is_indexed) {
    DrawParams params{
        .base_instance = draw_state.base_instance,
        .num_instances = num_instances,
        .base_vertex = is_indexed ? draw_state.base_index : draw_state.vertex_buffer.first,
        .num_vertices = is_indexed ? draw_state.index_buffer.count : draw_state.vertex_buffer.count,
        .first_index = is_indexed ? draw_state.index_buffer.first : 0,
        .is_indexed = is_indexed,
    };
    // 6 triangle vertices per quad, base vertex is part of the index
    // See BindQuadIndexBuffer for more details
    if (draw_state.topology == Maxwell::PrimitiveTopology::Quads) {
        params.num_vertices = (params.num_vertices / 4) * 6;
        params.base_vertex = 0;
        params.is_indexed = true;
    } else if (draw_state.topology == Maxwell::PrimitiveTopology::QuadStrip) {
        params.num_vertices = (params.num_vertices - 2) / 2 * 6;
        params.base_vertex = 0;
        params.is_indexed = true;
    }
    return params;
}

bool SupportsPrimitiveRestart(VkPrimitiveTopology topology) {
    switch (topology) {
    case VK_PRIMITIVE_TOPOLOGY_POINT_LIST:
    case VK_PRIMITIVE_TOPOLOGY_LINE_LIST:
    case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST:
    case VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY:
    case VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY:
    case VK_PRIMITIVE_TOPOLOGY_PATCH_LIST:
        return false;
    default:
        return true;
    }
}

bool IsPrimitiveRestartSupported(const Device& device, VkPrimitiveTopology topology) {
    return ((topology != VK_PRIMITIVE_TOPOLOGY_PATCH_LIST &&
             device.IsTopologyListPrimitiveRestartSupported()) ||
            SupportsPrimitiveRestart(topology) ||
            (topology == VK_PRIMITIVE_TOPOLOGY_PATCH_LIST &&
             device.IsPatchListPrimitiveRestartSupported()));
}
} // Anonymous namespace

struct RasterizerVulkan::CommandCapture {
    std::shared_ptr<VideoCommon::CmdDiag::Session> session;
    std::shared_ptr<VideoCommon::CmdDiag::Request> request;
    std::optional<StagingBufferRef> staging;
    u64 tick{};
};

/// Self-verifying speculative handle-table readback cache on the render thread (R).
/// Avoids synchronous WaitTick(HandleTableRead) GPU stalls when GPU-modified handle tables
/// remain unchanged across consecutive frames/draws. Every speculated draw still records its
/// async vkCmdCopyBuffer and verifies the completed GPU bytes against the speculated bytes;
/// any mismatch immediately updates the cache and poisons that region against future speculation.
struct RasterizerVulkan::SpeculativeHandleTableCache {
    struct RegionKey {
        VkBuffer source{VK_NULL_HANDLE};
        VkDeviceSize source_offset{};
        size_t size{};
        u32 table_offset{};
        u32 stride{};
        u32 field_offset{};

        bool operator==(const RegionKey&) const noexcept = default;
    };

    struct RegionKeyHash {
        size_t operator()(const RegionKey& k) const noexcept {
            u64 h = reinterpret_cast<u64>(k.source);
            h ^= static_cast<u64>(k.source_offset) * 0x9E3779B97F4A7C15ULL;
            h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ULL;
            h ^= static_cast<u64>(k.size) * 0x94D049BB133111EBULL;
            h ^= (static_cast<u64>(k.stride) << 32) | k.field_offset;
            h ^= static_cast<u64>(k.table_offset) * 0x517CC1B727220A95ULL;
            return static_cast<size_t>(h ^ (h >> 31));
        }
    };

    struct Entry {
        std::vector<u8> bytes;
        u32 stable_streak{};
        u32 poison_count{};
        u32 recover_streak{};
        u64 last_used{};
        bool poisoned{};
    };

    struct PendingRegion {
        RegionKey key;
        size_t staging_offset{};
        size_t predicted_offset{};
        HandleTableStaging::HandleFieldLayout layout{};
    };

    struct PendingReadback {
        StagingBufferRef slice;
        u64 tick{};
        boost::container::static_vector<PendingRegion, HandleTableStaging::MaxCopies> regions;
        std::vector<u8> predicted;
    };

    std::unordered_map<RegionKey, Entry, RegionKeyHash> entries;
    std::deque<PendingReadback> pending;
    u64 use_seq{};
    u64 sync_reads{};
    u64 speculated{};
    u64 verified_matches{};
    u64 mismatches{};
    u64 poisoned_count{};
    u64 recovered_count{};
    u64 nonhandle_ignored{};
    u64 last_logged_total{};
};

// docs/draw-path-plan.md 29.4 (PD-2 E4d, render_thread=on): one posted draw, by value: what E prepared at its place in the
// stream (the view update, its buffer commands and descriptor payload, the handle words, the draw's parameters) and what R
// plays it with. One slot per ring place; E fills slot n only after R played packet n - slots.
// Hot draw fields come first and rare payloads (staged handle tables, compute dispatch state) live in a lazy ColdPayload
// so the 256-slot ring stays compact inside Zen 3's 512 KiB L2 cache.
struct RasterizerVulkan::PostedSlot {
    struct ColdPayload {
        HandleTableStaging handle_tables;
        ComputePipeline::PostedHalf dispatch_half;
        VideoCommon::BufferCommands::SlotCommands after_commands;
    };

    ColdPayload& Cold() {
        if (!cold) [[unlikely]] {
            cold = std::make_unique<ColdPayload>();
        }
        return *cold;
    }

    VideoCommon::RenderView::PacketKind kind{VideoCommon::RenderView::PacketKind::Draw};
    bool is_indexed{};
    bool configured{}; ///< E's half ran to its end (false: R only replays E's buffer commands)
    /// docs/critical-path-study.md 10.40 (e2_samples_budget): E charged this draw or clear to the samples budget (always
    /// with off); R runs its PrepareCounter by this bit (E2SamplesBudget::RenderPrepares).
    bool zpass_charged{true};
    bool is_mesh{};
    bool native_dispatch{};
    bool early_flush{};
    u32 mesh_groups{};
    u32 layer_count{}; ///< Clear
    std::uint64_t number{};
    GraphicsPipeline* pipeline{};
    GraphicsPipeline* occl_prepass{};
    RasterizerVulkan* rasterizer{};
    DrawParams params{};
    VkBuffer carried_indirect_buffer{VK_NULL_HANDLE};
    VkDeviceSize carried_indirect_offset{};
    ViewUpdate update;
    RenderHalves::Continuation cont;
    VideoCommon::RenderView::HandleCapture capture;
    std::optional<StagingBufferRef> handle_table_slice;
    u64 handle_table_tick{};
    std::unique_ptr<ColdPayload> cold;
    /// PD2-CARRY: the counter resets and reports E accepted before this packet; R plays them first, in order.
    VideoCommon::RenderView::CarriedQueue<> carried{};
    struct ListSnapshotArgs {
        VkBuffer src{VK_NULL_HANDLE};
        VkDeviceSize src_offset{};
        u32 count{};
        u32 slot{};
        std::optional<VideoCommon::ListIndirect::DrawWords> draw{};
    } list_snapshot{};
    std::vector<WfiSyncTarget> wfi_targets;
    /// WaitForIdle with wfi_guest_sync=carry (docs/critical-path-study.md 10.129 W1): the guest streamer's values E took,
    /// in its order; R copies them into `wfi_targets` (their pages were noted before E obtained the targets).
    std::vector<VideoCommon::RenderView::WfiGuestValue> wfi_guest_values;
    struct QueryArgs {
        DAddr address{};
        VideoCommon::QueryType type{};
        VideoCommon::QueryPropertiesFlags flags{};
        u32 payload{};
        u32 subreport{};
    } query{};           ///< Query: the report, its address translated by E
    /// Blit (docs/critical-path-study.md 10.129 B1): the copy as the engine handed it, by value (plain register words:
    /// GPU addresses R translates through the bound channel when it plays, as a posted draw's targets).
    struct BlitArgs {
        Tegra::Engines::Fermi2D::Surface src{};
        Tegra::Engines::Fermi2D::Surface dst{};
        Tegra::Engines::Fermi2D::Config config{};
    } blit{};
    /// Fence (docs/critical-path-study.md 10.176 item 2, FN2): what R signals, a sync point (its value) or a reference fence.
    struct FenceArgs {
        VideoCommon::RenderView::FencePostKind kind{};
        bool has_sync_point{};
        u32 sync_point{};
    } fence{};
    /// Dispatch (docs/critical-path-study.md 10.153 DC3): the pipeline, grid, and cold dispatch_half / after_commands.
    ComputePipeline* compute_pipeline{};
    std::array<u32, 3> grid{};
};

struct RasterizerVulkan::PostedDraws {
    PostedDraws(VideoCommon::RenderPages::Marks& marks_, VideoCommon::PendingPositions& pending_)
        : marks{marks_}, pending{pending_} {}

    std::array<PostedSlot, VideoCommon::RenderThread::RingCapacity> slots;
    // 10.140 U2: E posts at most RingCapacity packets past the one R plays, and a record may hold Posted() + 1, so a
    // live packet number lies within the serial window of any reference (render_pages.h kSerialWindow).
    static_assert(VideoCommon::RenderThread::RingCapacity + 1 < VideoCommon::RenderPages::kSerialWindow);
    /// PD2-CARRY: the resets and reports E accepted that no packet carries yet (E's only), and whether any is pending, for
    /// the split's front (release on every change to or from empty). `draining_carried`: E is running them (BC1-B2).
    VideoCommon::RenderView::CarriedQueue<> pending_carried;
    VideoCommon::RenderView::WfiSyncPages wfi_sync_pages;
    bool tfb_active_since_wfi{}; ///< TFB activity follows the stream across channel switches.
    bool draining_carried{false};
    std::atomic<bool> has_pending_carried{false};
    /// The session's render marks, owned by the page ledger (critical-path-study.md 10.140 U1), which keeps them past this
    /// object until the next session begins.
    VideoCommon::RenderPages::Marks& marks;
    /// critical-path-study.md 10.140 U2: the page ledger's pending positions, raised next to each mark below with the
    /// packet that reads or writes the page (render_marks=ledger reads them, 10.153 U4). E's writes; the post that
    /// follows publishes them (render_thread.h, posted_published, release). A mark skipped because it is sticky skips the
    /// raise too; 10.153 closes both: the render target memo is keyed by the ledger's retire epoch (rt_marked), and a
    /// kept pool keeps its last use (PoolSet::PendingUpTo).
    VideoCommon::PendingPositions& pending;
    /// 10.153 U4: render_marks other than sticky (set once, before the first post): the render target memo takes the
    /// retire epoch in its key, the targets are marked at every post (not only for the exact flush and the macro reads),
    /// and the kept pools' last uses are counted.
    bool ledger_marks{};
    /// PD2-E4-B5: the pools posted draws read (TIC and TSC as SynchronizeDescriptors reads them: the TSC takes the TIC's
    /// limit when bound through the header), followed through the memory manager's mapping generation. E's only.
    VideoCommon::RenderPages::PoolSet pools;

    /// exact_query_flush: the packet that carries the newest report accepted on each hashed word
    /// (render_view.h PostedQueryWords). E's only.
    VideoCommon::RenderView::PostedQueryWords posted_queries;

    /// 1-slot L1 fast cache for consecutive single-page clean stream writes (ProcessCBMultiData):
    /// valid only while `posted_num`, `map_gen`, and `memory` are unchanged and no shader removal is pending.
    struct CleanStreamPageCache {
        const void* memory{};
        DAddr device_page{~DAddr{0}};
        u64 posted_num{};
        u64 map_gen{};
        u64 run_ahead_batch{};
    } clean_stream_cache{};

    /// PD2-E5-M1 (docs/draw-path-plan.md 32.20 item 3, 32.22), only with macro_query_reads=stale: the device pages of the
    /// render targets (color and zeta) the posted draws and clears write, marked by contiguous segment. The registers the
    /// last marking was made for are kept and compared as words, not through the engine's dirty flag: any posted packet's
    /// Fill and a lent draw consume that flag without marking. E's only.
    struct RenderTargetKey {
        std::array<Maxwell::RenderTargetConfig, Maxwell::NumRenderTargets> rt{};
        Maxwell::RtControl rt_control{};
        Maxwell::Zeta zeta{};
        Maxwell::ZetaSize zeta_size{};
        u32 zeta_enable{};
        Tegra::Texture::MsaaMode msaa{};

        template <class T>
        static bool Same(const T& a, const T& b) noexcept {
            static_assert(std::is_trivially_copyable_v<T>);
            return std::memcmp(&a, &b, sizeof(T)) == 0;
        }
        /// PD2-RT-MEMO: only what NoteRenderTargets reads. The control words first (they say how many targets count and
        /// whether the zeta does), then the active targets, then the zeta only when it is enabled.
        [[nodiscard]] static std::size_t ActiveColors(const Maxwell::RtControl& control) noexcept {
            return (std::min<std::size_t>)(control.count, Maxwell::NumRenderTargets);
        }
        [[nodiscard]] bool Matches(const Maxwell& regs) const noexcept {
            if (!Same(rt_control, regs.rt_control) || zeta_enable != regs.zeta_enable ||
                msaa != regs.anti_alias_samples_mode) {
                return false;
            }
            const std::size_t colors = ActiveColors(regs.rt_control);
            for (std::size_t index = 0; index < colors; ++index) {
                if (!Same(rt[index], regs.rt[index])) {
                    return false;
                }
            }
            return zeta_enable == 0 || (Same(zeta, regs.zeta) && Same(zeta_size, regs.zeta_size));
        }
        void Take(const Maxwell& regs) noexcept {
            rt_control = regs.rt_control;
            zeta_enable = regs.zeta_enable;
            msaa = regs.anti_alias_samples_mode;
            const std::size_t colors = ActiveColors(regs.rt_control);
            for (std::size_t index = 0; index < colors; ++index) {
                rt[index] = regs.rt[index];
            }
            if (zeta_enable != 0) {
                zeta = regs.zeta;
                zeta_size = regs.zeta_size;
            }
        }
    } rt_key;
    /// PD2-RT-MEMO: the target ranges already marked in the current mapping generation (a change of one target does not
    /// translate the others again).
    VideoCommon::RenderPages::MarkedRangeCache rt_cache;
    /// The address space, mapping generation and retire epoch (0 under sticky) of the last marking (10.153 U4).
    VideoCommon::RenderPages::MarkingKey rt_marked;
    /// Bound engine whose Dirty::RenderTargets flag tracks changes since rt_marked; reset on catch-up/lent runs.
    const Tegra::Engines::Maxwell3D* rt_fast_engine{};
    /// Cached PoolSet slot indices for steady-state O(1) NotePools updates.
    std::size_t last_header_pool_idx{VideoCommon::RenderPages::PoolSet::kKept};
    std::size_t last_sampler_pool_idx{VideoCommon::RenderPages::PoolSet::kKept};
    /// A target of a posted packet whose pages could not all be named: macro reads are exact until R is caught up (every
    /// posted packet then played), when it clears.
    bool rt_marking_uncertain{};

    /// P2-B (10.256): tracks E-posted render targets, blits, and dispatches in (played .. posted] while
    /// posted_blit is proven or proven-verify.
    bool track_pending_targets{false};
    VideoCommon::ConfirmedGpuImages::PendingTargetExclusions pending_target_exclusions;

    [[nodiscard]] static VideoCommon::ConfirmedGpuImages::SurfaceDescriptor MakeSurfaceDescriptor(
        const VideoCommon::ImageInfo& info) noexcept {
        namespace CGI = VideoCommon::ConfirmedGpuImages;
        CGI::SurfaceDescriptor d;
        d.format = static_cast<std::uint32_t>(info.format);
        d.bytes_per_block = VideoCore::Surface::BytesPerBlock(info.format);
        d.is_color = VideoCore::Surface::GetFormatType(info.format) == VideoCore::Surface::SurfaceType::ColorTexture;
        const bool eligible_shape =
            info.num_samples == 1 && info.resources.levels == 1 && info.resources.layers == 1 &&
            info.tile_width_spacing == 0 && info.size.depth == 1;
        if (!eligible_shape) {
            d.kind = CGI::SurfaceKind::Other;
        } else if (info.type == VideoCommon::ImageType::Linear) {
            d.kind = CGI::SurfaceKind::Linear;
        } else if (info.type == VideoCommon::ImageType::e2D && info.block.depth == 0) {
            d.kind = CGI::SurfaceKind::BlockLinear2D;
        } else {
            d.kind = CGI::SurfaceKind::Other;
        }
        d.width = info.size.width;
        d.height = info.size.height;
        d.pitch = info.pitch;
        d.block_width = info.block.width;
        d.block_height = info.block.height;
        d.block_depth = info.block.depth;
        return d;
    }

    [[nodiscard]] static std::optional<DAddr> TranslateContiguousSurface(Tegra::MemoryManager& memory,
                                                                         GPUVAddr gpu_addr, u64 size) noexcept {
        if (gpu_addr == 0 || size == 0) {
            return std::nullopt;
        }
        const std::optional<DAddr> cpu = memory.GpuToCpuAddress(gpu_addr);
        if (!cpu || *cpu >= ~(u64{1} << 40)) {
            return std::nullopt;
        }
        if (memory.DeviceContiguousSize(gpu_addr, size) < size) {
            return std::nullopt;
        }
        return cpu;
    }

    void RecordPendingRenderTargets(Tegra::MemoryManager& memory, const Maxwell& regs, std::uint64_t packet) {
        if (packet == 0) {
            return;
        }
        const std::uint64_t as_id = memory.GetID();
        const std::uint64_t gen_before = memory.CommandMapGeneration();
        if (!VideoCommon::RenderPages::GuardStable(gen_before, gen_before)) {
            pending_target_exclusions.RecordWildcard(packet);
            return;
        }
        const std::size_t colors = (std::min<std::size_t>)(regs.rt_control.count, Maxwell::NumRenderTargets);
        for (std::size_t index = 0; index < colors; ++index) {
            const auto& rt = regs.rt[index];
            if (rt.Address() == 0 || rt.format == Tegra::RenderTargetFormat::NONE) {
                continue;
            }
            const VideoCommon::ImageInfo info(rt, regs.anti_alias_samples_mode);
            const u64 size = VideoCommon::CalculateGuestSizeInBytes(info);
            const auto cpu_addr = TranslateContiguousSurface(memory, rt.Address(), size);
            if (!cpu_addr) {
                pending_target_exclusions.RecordWildcard(packet);
                return;
            }
            pending_target_exclusions.RecordExactTarget(packet, as_id, rt.Address(), *cpu_addr, size,
                                                        MakeSurfaceDescriptor(info));
        }
        if (regs.zeta_enable && regs.zeta.Address() != 0) {
            const VideoCommon::ImageInfo info(regs.zeta, regs.zeta_size, regs.anti_alias_samples_mode);
            const u64 size = VideoCommon::CalculateGuestSizeInBytes(info);
            const auto cpu_addr = TranslateContiguousSurface(memory, regs.zeta.Address(), size);
            if (!cpu_addr) {
                pending_target_exclusions.RecordWildcard(packet);
                return;
            }
            pending_target_exclusions.RecordExactTarget(packet, as_id, regs.zeta.Address(), *cpu_addr, size,
                                                        MakeSurfaceDescriptor(info));
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        if (!VideoCommon::RenderPages::GuardStable(gen_before, memory.CommandMapGeneration())) {
            pending_target_exclusions.RecordWildcard(packet);
        }
    }

    void RecordPendingFermiSurface(Tegra::MemoryManager& memory, const Tegra::Engines::Fermi2D::Surface& surface,
                                   std::uint64_t packet) {
        if (packet == 0) {
            return;
        }
        const std::uint64_t as_id = memory.GetID();
        const std::uint64_t gen_before = memory.CommandMapGeneration();
        if (!VideoCommon::RenderPages::GuardStable(gen_before, gen_before)) {
            pending_target_exclusions.RecordWildcard(packet);
            return;
        }
        const VideoCommon::ImageInfo info(surface);
        const u64 size = VideoCommon::CalculateGuestSizeInBytes(info);
        const auto cpu_addr = TranslateContiguousSurface(memory, surface.Address(), size);
        if (!cpu_addr) {
            pending_target_exclusions.RecordWildcard(packet);
            return;
        }
        pending_target_exclusions.RecordOpaqueRange(packet, as_id, surface.Address(), *cpu_addr, size);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (!VideoCommon::RenderPages::GuardStable(gen_before, memory.CommandMapGeneration())) {
            pending_target_exclusions.RecordWildcard(packet);
        }
    }

    using ImageSurface = VideoCommon::RenderPages::MarkedRangeCache::Surface;

    struct DispatchImageMemo {
        VideoCommon::RenderPages::MarkingKey mapping;
        GPUVAddr tic_address{};
        Tegra::Texture::TICEntry tic{};
        ImageSurface surface;
    };
    std::array<DispatchImageMemo, 64> dispatch_images;

    bool ReuseImageCoverage(ImageSurface& surface, std::uint64_t epoch, std::uint64_t packet, std::uint8_t kind,
                            bool counting) {
        if (!ledger_marks) {
            return true;
        }
        auto& book = VideoCommon::session_page_ledger;
        const bool was_confirmed = surface.confirmed && surface.confirmed_epoch == epoch;
        const bool confirmed = VideoCommon::RenderMarks::ConfirmImageCoverage(
            surface, *book.LiveImages(), epoch, [&] { return book.RetireEpoch(); });
        if (counting) {
            auto& counters = VideoCommon::RenderMarks::counters;
            auto& counter = confirmed ? (was_confirmed ? counters.memo_hits : counters.memo_confirmed)
                                      : counters.memo_raised;
            counter.fetch_add(1, std::memory_order_relaxed);
        }
        if (!confirmed) {
            for (const auto& range : surface.ranges) {
                pending.Raise(range.address, range.size, packet, kind);
            }
        }
        return confirmed;
    }

    // Publish each translated range even if the descriptor is too fragmented to retain. Never reuse a partial walk.
    bool MarkImageSurface(Tegra::MemoryManager& memory, GPUVAddr addr, std::uint64_t size, std::uint64_t packet,
                          std::uint8_t kind, ImageSurface& surface, bool counting, std::uint64_t& segment_count,
                          std::uint64_t* marked_pages = nullptr) {
        namespace RP = VideoCommon::RenderPages;
        if (addr == 0 || size == 0 || addr + size < addr) {
            return false;
        }
        GPUVAddr expected = addr;
        for (const auto& [gpu_address, length] : memory.GetSubmappedRange(addr, size)) {
            const auto device_address = memory.GpuToCpuAddress(gpu_address);
            if (gpu_address != expected || length == 0 || !device_address) {
                return false;
            }
            if (kind == VideoCommon::PendingKind::Blit) {
                marks.MarkImage(*device_address, length);
            }
            marks.MarkRenderTarget(*device_address, length);
            if (ledger_marks) {
                pending.Raise(*device_address, length, packet, kind);
                if (surface.ranges.size() < RP::MarkedRangeCache::MaxSegments) {
                    if (surface.ranges.size() == surface.ranges.capacity()) {
                        surface.ranges.reserve(RP::MarkedRangeCache::MaxSegments);
                        if (counting) {
                            VideoCommon::RenderMarks::counters.memo_allocations.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                    surface.ranges.push_back({*device_address, length});
                }
            }
            ++segment_count;
            if (marked_pages != nullptr) {
                *marked_pages += VideoCommon::RenderView::PagesSpanned(*device_address, length, Core::DEVICE_PAGEBITS);
            }
            expected += length;
        }
        if (ledger_marks && segment_count > RP::MarkedRangeCache::MaxSegments) {
            surface.ranges.clear();
        }
        return expected == addr + size;
    }

    void NoteRenderTargets(Tegra::MemoryManager& memory, const Tegra::Engines::Maxwell3D& engine,
                           std::uint64_t packet) {
        const Maxwell& regs = engine.regs;
        namespace RV = VideoCommon::RenderView;
        namespace RP = VideoCommon::RenderPages;
        const std::uint64_t memory_id = memory.GetID();
        const std::uint64_t generation = memory.CommandMapGeneration();
        // 10.153 U4: an image that left since the last marking moved the epoch; its pages' position is then passed by
        // this draw's packet, so the targets are marked (and raised) again. A retire after this read raises its pages to
        // PostedPublished() + 1, which covers this packet (10.142 U3-B1).
        const std::uint64_t epoch = ledger_marks ? VideoCommon::session_page_ledger.RetireEpoch() : 0;
        const bool settled = VideoCommon::PageLedger::RetireEpochSettled(epoch);
        // An odd epoch has sampled a retire position but may still be clearing live bits.
        // The fast path of every draw: the same targets in the same mapping, all of them named.
        // When Dirty::RenderTargets is clean and MSAA mode is unchanged on the same bound engine, skip comparing all
        // 8 color target descriptors + zeta via memcmp.
        if (settled && rt_marked.Same(memory_id, generation, epoch) && !rt_marking_uncertain &&
            ((rt_fast_engine == &engine && !engine.dirty.flags[VideoCommon::Dirty::RenderTargets] &&
              rt_key.msaa == regs.anti_alias_samples_mode) ||
             rt_key.Matches(regs))) [[likely]] {
            rt_fast_engine = &engine;
            if (ledger_marks && VideoCommon::BackStats::Enabled()) {
                VideoCommon::RenderMarks::Counters::AddSingleWriter(VideoCommon::RenderMarks::counters.memo_hits, 1);
            }
            return;
        }
        if (ledger_marks && rt_marked.Same(memory_id, generation, rt_marked.epoch) && !rt_marking_uncertain &&
            rt_key.Matches(regs)) {
            VideoCommon::RenderMarks::counters.rt_remarks.fetch_add(1, std::memory_order_relaxed);
        }
        bool uncertain = false;
        bool all_confirmed = true;
        std::uint64_t segments = 0;
        const bool counting = VideoCommon::BackStats::Enabled();
        if (rt_cache.Prepare(generation) && counting) {
            RV::CheckCounters::Add(RV::checks.rt_mark_range_gen_resets, 1);
        }
        const auto mark = [&](GPUVAddr gpu_addr, std::uint64_t size) {
            constexpr auto kind = VideoCommon::PendingKind::RenderTarget;
            if (auto* surface = rt_cache.Find(memory_id, gpu_addr, size)) {
                if (counting) {
                    RV::CheckCounters::Add(RV::checks.rt_mark_range_hits, 1);
                }
                all_confirmed &= ReuseImageCoverage(*surface, epoch, packet, kind, counting);
                return;
            }
            if (counting &&
                rt_cache.Lookup(memory_id, gpu_addr, size) == RP::MarkedRangeCache::LookupOutcome::MissCollision) {
                RV::CheckCounters::Add(RV::checks.rt_mark_range_collisions, 1);
            }
            ImageSurface surface;
            std::uint64_t named_segments = 0;
            uncertain = !MarkImageSurface(memory, gpu_addr, size, packet, kind, surface, counting, named_segments);
            segments += named_segments;
            all_confirmed &= !ledger_marks;
            std::atomic_thread_fence(std::memory_order_acquire);
            // Under render_marks=sticky (!ledger_marks), ReuseImageCoverage never reads surface.ranges, so cache
            // every fully named surface regardless of segment count instead of re-walking GetSubmappedRange per clear.
            if (!uncertain && (!ledger_marks || !surface.ranges.empty()) &&
                RP::GuardStable(generation, memory.CommandMapGeneration())) {
                rt_cache.InsertSurface(memory_id, gpu_addr, size, std::move(surface));
            }
        };
        const std::size_t colors = (std::min<std::size_t>)(regs.rt_control.count, Maxwell::NumRenderTargets);
        for (std::size_t index = 0; index < colors && !uncertain; ++index) {
            const auto& rt = regs.rt[index];
            if (rt.Address() == 0 || rt.format == Tegra::RenderTargetFormat::NONE) {
                continue;
            }
            const VideoCommon::ImageInfo info(rt, regs.anti_alias_samples_mode);
            mark(rt.Address(), VideoCommon::CalculateGuestSizeInBytes(info));
        }
        if (!uncertain && regs.zeta_enable && regs.zeta.Address() != 0) {
            const VideoCommon::ImageInfo info(regs.zeta, regs.zeta_size, regs.anti_alias_samples_mode);
            mark(regs.zeta.Address(), VideoCommon::CalculateGuestSizeInBytes(info));
        }
        // The generation again after the translations (the guard's rule): a change in progress or since `generation`
        // makes what was marked uncertain.
        std::atomic_thread_fence(std::memory_order_acquire);
        const std::uint64_t generation_after = memory.CommandMapGeneration();
        if (!RP::GuardStable(generation, generation_after)) {
            uncertain = true;
        }
        if (counting) {
            RV::CheckCounters::Add(RV::checks.rt_mark_calls, 1);
            RV::CheckCounters::Add(RV::checks.rt_mark_segments, segments);
            if (uncertain) {
                RV::CheckCounters::Add(RV::checks.rt_mark_uncertain, 1);
            }
        }
        if (uncertain) {
            rt_marking_uncertain = true; // retried at the next post, which does not take the fast path meanwhile
            rt_fast_engine = nullptr;
            return;
        }
        if (settled && all_confirmed &&
            (!ledger_marks || VideoCommon::session_page_ledger.RetireEpoch() == epoch)) {
            rt_marked.Take(memory_id, generation, epoch);
            rt_key.Take(regs);
            rt_fast_engine = &engine;
        } else {
            rt_fast_engine = nullptr;
        }
    }

    /// docs/critical-path-study.md 10.129 B1 (posted_blit=on), E before posting a surface copy: the device pages of both
    /// surfaces join the marks, sticky, as an image's (E's stream-write guard reads AnyPostedUse, which has no render
    /// target bit) and as a render target's (as NoteRenderTargets does for a posted draw's targets; the macro reads and
    /// the exact flush ask both). The copy's images may not exist yet: R finds or makes them when it plays the packet,
    /// so a stream write E makes in between must catch R up first rather than land in bytes R then reads as the source.
    /// Returns whether every page was named in a stable mapping generation; false: the caller takes the path of before
    /// (what was marked stays, which only makes later checks stricter).
    [[nodiscard]] bool NoteBlitSurfaces(Tegra::MemoryManager& memory, const Tegra::Engines::Fermi2D::Surface& src,
                                        const Tegra::Engines::Fermi2D::Surface& dst, std::uint64_t packet) {
        const std::uint64_t generation = memory.CommandMapGeneration();
        const auto mark = [&](const Tegra::Engines::Fermi2D::Surface& surface) {
            const VideoCommon::ImageInfo info(surface);
            return MarkSurfacePages(memory, surface.Address(), VideoCommon::CalculateGuestSizeInBytes(info), packet);
        };
        const bool named = mark(src) && mark(dst);
        // The generation again after the translations (the guard's rule, as NoteRenderTargets).
        std::atomic_thread_fence(std::memory_order_acquire);
        return named && VideoCommon::RenderPages::GuardStable(generation, memory.CommandMapGeneration());
    }

    /// One surface's device pages as an image's and a render target's (sticky), with `packet` as their pending position
    /// of kind Blit (a written compute image too: the sticky kind only exaggerates, 10.163 item 4). False: a page not named
    /// (a hole, an unmapped segment or tail); what was marked stays, which only makes later checks stricter. The caller
    /// reads the mapping generation before and after (the guard's rule).
    [[nodiscard]] bool MarkSurfacePages(Tegra::MemoryManager& memory, GPUVAddr gpu_addr, std::uint64_t size,
                                        std::uint64_t packet) {
        if (gpu_addr == 0 || size == 0) {
            return false;
        }
        GPUVAddr expected = gpu_addr;
        for (const auto& [segment_gpu, segment_size] : memory.GetSubmappedRange(gpu_addr, size)) {
            const auto device_address = memory.GpuToCpuAddress(segment_gpu);
            if (segment_gpu != expected || segment_size == 0 || !device_address) {
                return false; // a hole or an unmapped segment
            }
            marks.MarkImage(*device_address, segment_size);
            marks.MarkRenderTarget(*device_address, segment_size);
            if (ledger_marks) {
                pending.Raise(*device_address, segment_size, packet, VideoCommon::PendingKind::Blit);
            }
            expected += segment_size;
        }
        return expected == gpu_addr + size; // false: an unmapped tail
    }

    /// docs/critical-path-study.md 10.147 DC3-B4, E at a posted dispatch: the compute TIC and TSC join the guarded pools as
    /// the 3D's do (NotePools: sticky marks, kind Pool), with this packet as their last use, so that a stream write E makes
    /// over them before R played the dispatch waits for it.
    void NoteComputePools(Tegra::MemoryManager& memory, const VideoCommon::RenderView::ComputeTables& tables,
                          std::uint64_t packet) {
        using PoolSet = VideoCommon::RenderPages::PoolSet;
        const u64 generation = memory.CommandMapGeneration();
        const auto mark = [this, packet](const VideoCommon::RenderPages::PoolParams& params,
                                         std::vector<PoolSet::DeviceRange>& ranges) {
            MarkPool(params, packet, ranges);
        };
        const auto release = [this](std::span<const PoolSet::DeviceRange> ranges, std::uint64_t last_use) {
            ReleasePool(ranges, last_use);
        };
        VideoCommon::RenderView::ForEachComputePool(tables, [&](std::uint64_t address, std::uint32_t limit) {
            pools.Note({address, limit, &memory}, generation, packet, mark, release);
        });
        if (ledger_marks) {
            VideoCommon::RenderMarks::counters.pool_uses.fetch_add(2, std::memory_order_relaxed);
        }
    }

    /// `ranges`: the device ranges marked, contiguous ones joined (the kept pool's, 10.153 U4).
    void MarkPool(const VideoCommon::RenderPages::PoolParams& params, std::uint64_t packet,
                  std::vector<VideoCommon::RenderPages::PoolSet::DeviceRange>& ranges) {
        const auto& memory = *static_cast<const Tegra::MemoryManager*>(params.memory);
        const GPUVAddr end = params.address + (u64{params.limit} + 1) * 32;
        for (GPUVAddr page = params.address & ~GPUVAddr{Core::DEVICE_PAGEMASK}; page < end; page += Core::DEVICE_PAGESIZE) {
            const GPUVAddr from = (std::max)(page, GPUVAddr{params.address});
            const u64 length = (std::min)(page + Core::DEVICE_PAGESIZE, end) - from;
            if (const auto device_address = memory.GpuToCpuAddress(from)) {
                marks.MarkPool(*device_address, length);
                if (ledger_marks) {
                    pending.Raise(*device_address, length, packet, VideoCommon::PendingKind::Pool);
                }
                if (!ranges.empty() && ranges.back().address + ranges.back().size == *device_address) {
                    ranges.back().size += length;
                } else {
                    ranges.push_back({*device_address, length});
                }
            } else {
                VideoCommon::RenderPages::counters.pool_unmapped.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }
    /// 10.153 U4: the ranges a kept pool stops guarding take its last use as their pages' position (a posted packet up to
    /// it still reads them).
    void ReleasePool(std::span<const VideoCommon::RenderPages::PoolSet::DeviceRange> ranges, std::uint64_t last_use) {
        if (!ledger_marks) {
            return;
        }
        for (const auto& range : ranges) {
            pending.Raise(range.address, range.size, last_use, VideoCommon::PendingKind::Pool);
        }
    }

    /// E, at a post: the device pages of the draw's pools join the guarded set (sticky), and each kept pool takes this
    /// packet as its last use. A page unmapped now is counted. `packet`: the draw's.
    void NotePools(Tegra::MemoryManager& memory, const Maxwell& regs, std::uint64_t packet) {
        using PoolSet = VideoCommon::RenderPages::PoolSet;
        const bool linked = regs.sampler_binding == Maxwell::SamplerBinding::ViaHeaderBinding;
        const u64 generation = memory.CommandMapGeneration();
        const VideoCommon::RenderPages::PoolParams header_params{
            regs.tex_header.Address(), regs.tex_header.limit, &memory};
        const VideoCommon::RenderPages::PoolParams sampler_params{
            regs.tex_sampler.Address(), linked ? regs.tex_header.limit : regs.tex_sampler.limit, &memory};
        if (!pools.FastTouchPair(generation, last_header_pool_idx, header_params, last_sampler_pool_idx,
                                 sampler_params, packet)) [[unlikely]] {
            const auto mark = [this, packet](const VideoCommon::RenderPages::PoolParams& params,
                                             std::vector<PoolSet::DeviceRange>& ranges) {
                MarkPool(params, packet, ranges);
            };
            const auto release = [this](std::span<const PoolSet::DeviceRange> ranges, std::uint64_t last_use) {
                ReleasePool(ranges, last_use);
            };
            last_header_pool_idx = pools.Note(header_params, generation, packet, mark, release);
            last_sampler_pool_idx = pools.Note(sampler_params, generation, packet, mark, release);
        }
        if (ledger_marks && VideoCommon::BackStats::Enabled()) {
            VideoCommon::RenderMarks::Counters::AddSingleWriter(VideoCommon::RenderMarks::counters.pool_uses, 2);
        }
    }
    /// E, before a guarded write through `memory`: the kept pools follow a map change made meanwhile. `posted`: the
    /// last packet posted, the newest that may read a kept pool.
    void RefreshPools(Tegra::MemoryManager& memory, std::uint64_t posted) {
        using PoolSet = VideoCommon::RenderPages::PoolSet;
        pools.Refresh(
            memory.CommandMapGeneration(),
            [this, posted](const VideoCommon::RenderPages::PoolParams& params,
                           std::vector<PoolSet::DeviceRange>& ranges) { MarkPool(params, posted, ranges); },
            [this](std::span<const PoolSet::DeviceRange> ranges, std::uint64_t last_use) {
                ReleasePool(ranges, last_use);
            });
    }
};

namespace {
constexpr u32 kMaxDiagDelayUs = 100'000;

u32 ParseDiagDelayUs(const char* name, const char* thread_label) noexcept {
    const char* const raw = std::getenv(name);
    if (raw == nullptr || raw[0] == '\0') {
        return 0;
    }
    if (raw[0] == '-') {
        LOG_ERROR(HW_GPU, "[DiagDelay] invalid {}='{}' (expected 0..{} us); disabled", name, raw, kMaxDiagDelayUs);
        return 0;
    }
    char* end_ptr = nullptr;
    const unsigned long long parsed = std::strtoull(raw, &end_ptr, 10);
    if (end_ptr == raw || *end_ptr != '\0' || parsed > kMaxDiagDelayUs) {
        LOG_ERROR(HW_GPU, "[DiagDelay] invalid {}='{}' (expected 0..{} us); disabled", name, raw, kMaxDiagDelayUs);
        return 0;
    }
    const u32 us = static_cast<u32>(parsed);
    if (us != 0) {
        LOG_WARNING(HW_GPU,
                    "[DiagDelay] {}={} us (diagnostic interference: busy-waits on {} thread outside cache locks; "
                    "not for baseline measurement)",
                    name, us, thread_label);
    }
    return us;
}

u32 DiagDelayRenderUs() noexcept {
    static const u32 us = ParseDiagDelayUs("EDEN_DIAG_DELAY_RENDER_US", "GPURender");
    return us;
}

u32 DiagDelayBackUs() noexcept {
    static const u32 us = ParseDiagDelayUs("EDEN_DIAG_DELAY_BACK_US", "GPUBack");
    return us;
}

u32 DiagDelayFenceUs() noexcept {
    static const u32 us = ParseDiagDelayUs("EDEN_DIAG_DELAY_FENCE_US", "Fence");
    return us;
}

void DiagDelaySpin(u32 us) noexcept {
    if (us == 0) [[likely]] {
        return;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::microseconds(us);
    while (std::chrono::steady_clock::now() < deadline) {
    }
}
} // namespace

RasterizerVulkan::RasterizerVulkan(Core::Frontend::EmuWindow& emu_window_, Tegra::GPU& gpu_,
                                   Tegra::MaxwellDeviceMemoryManager& device_memory_,
                                   const Device& device_, MemoryAllocator& memory_allocator_,
                                   StateTracker& state_tracker_, Scheduler& scheduler_)
    : gpu{gpu_}, device_memory{device_memory_}, device{device_},
      memory_allocator{memory_allocator_}, state_tracker{state_tracker_}, scheduler{scheduler_},
      staging_pool(device, memory_allocator, scheduler), descriptor_pool(device, scheduler),
      guest_descriptor_queue(device, UpdateDescriptorQueue::GUEST_FRAME_PAYLOAD_SIZE,
                             device.IsExtDescriptorBufferSupported()),
      compute_pass_descriptor_queue(device, UpdateDescriptorQueue::COMPUTE_FRAME_PAYLOAD_SIZE),
      descriptor_buffer_ring(device, memory_allocator),
      blit_image(device, scheduler, state_tracker, descriptor_pool), render_pass_cache(device),
      texture_cache_runtime{
          device,     scheduler,         memory_allocator, staging_pool,
          blit_image, render_pass_cache, descriptor_pool,  compute_pass_descriptor_queue},
      texture_cache(texture_cache_runtime, device_memory),
      buffer_cache_runtime(device, memory_allocator, scheduler, staging_pool,
                           guest_descriptor_queue, compute_pass_descriptor_queue, descriptor_pool),
      buffer_cache(device_memory, buffer_cache_runtime),
      query_cache_runtime(this, device_memory, buffer_cache, device, memory_allocator, scheduler,
                          staging_pool, compute_pass_descriptor_queue, descriptor_pool, texture_cache),
      query_cache(gpu, *this, device_memory, query_cache_runtime),
      pipeline_cache(device_memory, device, scheduler, descriptor_pool, guest_descriptor_queue,
                     descriptor_buffer_ring, render_pass_cache, buffer_cache, texture_cache,
                     gpu.ShaderNotify()),
      accelerate_dma(*this, buffer_cache, texture_cache, scheduler),
      fence_manager(*this, gpu, texture_cache, buffer_cache, query_cache, device, scheduler) {
    namespace GuestTraps = Core::Memory::ReadTraps;
    const auto effective_guest_read = GuestTraps::DecideProtection(
        static_cast<GuestTraps::Protection>(Core::Policy::Session().guest_read_protection), read_traps_policy,
        Settings::values.use_reactive_flushing.GetValue(), true, Settings::IsFastmemEnabled(),
        Settings::values.cpu_backend.GetValue() == Settings::CpuBackend::Nce);
    track_guest_read_protection = effective_guest_read.mode == GuestTraps::Protection::Verify ||
                                  effective_guest_read.mode == GuestTraps::Protection::Owner;
    scheduler.SetQueryCache(query_cache);
    write_census_source = {&RasterizerVulkan::TakeWriteCensus, this};
    VideoCommon::BackStats::SetWriteCensusSource(&write_census_source);
    (void)LockHoldCensus::Enabled(); // EDEN_LOCK_HOLD_CENSUS=1: its log line and report hook before the first take
    (void)CatchUpCensus::Enabled();  // EDEN_CATCHUP_CENSUS=1: the same, for the E2 census
    (void)LotCensusReport::Enabled(); // EDEN_LOT_CENSUS=1: the same, for the SB1 census (its probes read the channel set below)
    (void)DiagDelayRenderUs();
    (void)DiagDelayBackUs();
    fence_manager.SetDiagDelayUs(DiagDelayFenceUs());
    VideoCommon::BeginSessionVolatilePages(); // EDEN_VOLATILE_PAGES=1 only (critical-path-study.md 10.113)
    // docs/critical-path-study.md 8.6, SL-5: the slots of carried command list words, with gpu_written_lists=indirect only.
    if (Core::Policy::Session().gpu_written_lists_indirect) {
        list_slots = std::make_unique<ListSlotBuffer>(memory_allocator, scheduler);
    }
    // D2 (docs/ocarina-walk-design.md 12): the GPU's frame statistics, declared before the renderer in GPU::Impl,
    // outlive both caches.
    pipeline_cache.SetFrameStats(&gpu.FrameStats());
    texture_cache.SetFrameStats(&gpu.FrameStats());
    if (Core::Policy::Session().uniform_keep_reuse != Core::Policy::UniformKeepReuse::Off) {
        texture_cache.SetExternalGuestWriteNotices(
            // A swizzle's allocation can include bytes it did not write (for example, row padding).
            [this](DAddr addr, u64 size) {
                buffer_cache.NoteExternalUniformWrite(addr, size, /*approximate=*/true);
            },
            [this] { buffer_cache.NoteExternalQuietUniformWrite(); },
            [this] { return buffer_cache.BeginExternalUniformWrite(); });
    }
    // docs/draw-path-plan.md 20.1: the quiet-bit map of the invalidation readers and the arming sites of the caches. Created
    // before any cache is used; on the other backends it stays null and every hook is one test of a null pointer. The owner
    // maps (texture, shader; docs/critical-path-study.md 10.126) are created with it; the texture one is read and set by
    // the texture half of a guest write when cpu_write_texture_notice is not locked (10.133 T2).
    // 10.140 (U1): the maps are the page ledger's; it creates them the first time and the session lifecycle clears them.
    VideoCommon::session_page_ledger.PublishQuiet();
    LOG_INFO(Render_Vulkan,
             "[QuietInvalidations] a FlushCaching batch or an inline upload whose 4 KiB pages all carry the quiet bit is not "
             "given to the caches and takes none of their locks; the bits are set after a locked pass found nothing to do and "
             "cleared by every site that can make an invalidation do something (docs/draw-path-plan.md 20.1)");
    // docs/critical-path-study.md 10.133 T2: said once when not locked. Locked: nothing is said and every guest write the
    // buffer cache does not hold takes the texture cache lock before its store, as before.
    if (cpu_write_texture_notice == Core::Policy::CpuWriteTextureNotice::Map) {
        LOG_INFO(Render_Vulkan,
                 "[CpuWriteTextureNotice] cpu_write_texture_notice=map (docs/critical-path-study.md 10.133 T2): a guest "
                 "write whose 4 KiB pages all carry the texture owner's quiet bit takes no texture cache lock before its "
                 "store; after the store the bits are tested again behind a full fence and a range the owner armed in "
                 "between is told then; any other write is told before its store, as with locked");
    } else if (cpu_write_texture_notice == Core::Policy::CpuWriteTextureNotice::Verify) {
        LOG_INFO(Render_Vulkan,
                 "[CpuWriteTextureNotice] cpu_write_texture_notice=verify (docs/critical-path-study.md 10.133 T2): every "
                 "guest write takes the texture cache lock before its store, as with locked; a write the texture owner's "
                 "bits call quiet is judged against the classification under the lock (disagree must be 0)");
    }
    // docs/draw-path-plan.md 16.1: a diagnostic that removes the GPU's work to read the ceiling of the frame rate. Read
    // once; with `off` nothing is said and nothing below this line runs differently.
    diag_skip = static_cast<VideoCommon::DiagSkip::Mode>(Core::Policy::Session().diag_skip);
    if (diag_skip != VideoCommon::DiagSkip::Mode::Off) {
        LOG_WARNING(Render_Vulkan,
                    "[DiagSkip] diag_skip={}: {}; the image is wrong on purpose and sample queries return zero{} "
                    "(docs/draw-path-plan.md 16.1)",
                    VideoCommon::DiagSkip::Name(diag_skip), VideoCommon::DiagSkip::What(diag_skip),
                    VideoCommon::DiagSkip::PresentationNote(diag_skip));
    }
    // docs/critical-path-study.md 10.3: a diagnostic that leaves out the submit the early read-back copies force. Read once.
    diag_ceiling = static_cast<VideoCommon::DiagCeiling::Mode>(Core::Policy::Session().diag_ceiling);
    if (diag_ceiling != VideoCommon::DiagCeiling::Mode::Off) {
        LOG_WARNING(Render_Vulkan,
                    "[DiagCeiling] diag_ceiling={}: the early read-back copies do not force a submit after a dispatch or "
                    "at frame end, they ride the next one; read waits may grow, correctness is unchanged (the traps "
                    "still serve every read) (docs/critical-path-study.md 10.3)",
                    VideoCommon::DiagCeiling::Name(diag_ceiling));
    }
    // docs/draw-path-plan.md 29 (PD-2 E2): the render thread. Off: no thread, and a draw entry tests one null pointer.
    namespace RT = VideoCommon::RenderThread;
    RT::fatal_halt.store(false, std::memory_order_relaxed);
    if (Core::Policy::Session().render_thread == Core::Policy::RenderThread::On) {
        const RT::Mode mode = RT::Mode::On;
        RT::stats.mode.store(static_cast<u8>(mode), std::memory_order_relaxed);
        // E4 (render_thread=on): the reference kept its one follower off on AMD's proprietary driver after device losses.
        // PC AMD: those losses were draws with no vertex buffer bound after a render thread submission (a vertex fetch from
        // an unbound binding faults there); Scheduler::NoteVertexBind records the binds again, so no driver is refused.
        {
            // docs/back-thread-split-plan.md 3.38: the clock with the statistics on (E's sleeps, the counts of the basic
            // line); a stamp per packet only from the medium level of perf.
            render_thread = std::make_unique<RT::Channel<>>(
                RT::stats, VideoCommon::BackStats::Enabled() ? &VideoCommon::BackStats::Stamp : nullptr, RT::DefaultSpins,
                VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Perf, VideoCommon::BackStatsSelection::Level::Medium));
            if (LotCensusReport::Enabled()) {
                LotCensusReport::SetChannel(render_thread.get()); // EDEN_LOT_CENSUS (SB1): before the render thread runs
            }
            if (Core::Policy::Session().download_lots == Core::Policy::DownloadLots::Positional) {
                // docs/critical-path-study.md 10.152 SB2: the seat before the render thread runs (taken back in StopThreads).
                std::scoped_lock lock{buffer_cache.mutex};
                if (buffer_cache.SetDownloadLotSeat(&DownloadLotSeat::Read, render_thread.get())) {
                    download_lots_positional = true;
                    LOG_INFO(Render_Vulkan,
                             "[DownloadLots] download_lots=positional (foundation, docs/critical-path-study.md 10.152 SB2): "
                             "a download the back queues while it prepares a posted packet waits in that packet's lot; "
                             "the back folds the lots of played packets before it uses a slot, a commit takes the lots up "
                             "to its position; counters on the \"Download lots\" line (slot refusals and played lots left "
                             "must be 0)");
                }
            }
            render_thread->Start(&StartRenderThread, &gpu);
            // E follows the thread that runs the methods: the split's back when it starts, the front when it stops (a
            // bind does not come when the channel stays the same).
            auto& lifecycle = VideoCommon::SessionLifecycle::Current();
            lifecycle.ArmDrawThread([](void* channel) { static_cast<RT::Channel<>*>(channel)->AdoptLender(); },
                                    render_thread.get(), this);
            render_thread_on = true;
            // XP-3 C2-3: the handle words in stream order, only where draws are posted (before any capture).
            VideoCommon::RenderView::capture_stream_order = render_thread_on;
            {
                // docs/draw-path-plan.md 29 (PD-2 E4): the view engine and posted draws. The buffer runtime records on E
                // without touching the scheduler's gate; the gate catches the render thread up when E reaches it.
                render_view = std::make_unique<RenderViewState>();
                auto& ledger_marks = VideoCommon::session_page_ledger.CreateRenderMarks();
                // 10.151 (U3): the live image's writer raises a leaving page to the packet after the last one posted.
                VideoCommon::session_page_ledger.SetRetireSource(&render_thread->PostedPublishedCounter());
                posted_draws =
                    std::make_unique<PostedDraws>(ledger_marks, *VideoCommon::session_page_ledger.Pending());
                lifecycle.ArmRenderPages(&posted_draws->marks, this);
                lifecycle.ArmStreamWrite(
                    [](void* self, void* memory, std::uint64_t address, std::uint64_t size) {
                        static_cast<RasterizerVulkan*>(self)->GuardStreamWrite(
                            *static_cast<Tegra::MemoryManager*>(memory), address, size);
                    },
                    this, this);
                lifecycle.ArmStreamWriteDevice(
                    [](void* self, void* memory, std::uint64_t address, std::uint64_t device_address,
                       std::uint64_t size) {
                        static_cast<RasterizerVulkan*>(self)->GuardStreamWrite(
                            *static_cast<Tegra::MemoryManager*>(memory), address, size,
                            std::optional<DAddr>{device_address});
                    },
                    this, this);
                // BC1-D7 (PD2-CARRY): the front's drain waits for R and for E's pending carried operations.
                lifecycle.ArmFrontDrain(
                    [](void* self) { return static_cast<RasterizerVulkan*>(self)->WaitRenderAtFrontDrain(); }, this,
                    this);
                lifecycle.ArmFlushCarried(
                    [](void* self, RT::CarriedFlush reason) {
                        static_cast<RasterizerVulkan*>(self)->FlushCarriedOnBack(reason);
                    },
                    this, this);
                buffer_cache.runtime.StartPosting();
                // PD2-E4-B3: completion is capped at the last caught-up tick once E's first post arms the cap (TryPostDraw);
                // nothing is published here: an armed cap at startup holds every completion behind the open tick.
                scheduler.SetCappedTicks(
                    &capped_ticks,
                    [](void* self) { static_cast<RasterizerVulkan*>(self)->ProgressCap(); },
                    this);
                // PD2-E4-B1 / PD2-E5-S1: E's buffer uploads and the render thread's texture uploads share the staging pool;
                // the stream buffer stays lock-free for the current E thread (OnLender).
                staging_pool.Share(
                    [](const void* channel) noexcept {
                        return static_cast<const RT::Channel<>*>(channel)->OnLender();
                    },
                    render_thread.get());
                scheduler.SetOwnerCheck([](void* self) { static_cast<RasterizerVulkan*>(self)->GateOnEngine(); }, this);
                LOG_INFO(Render_Vulkan,
                         "[RenderThread] render_thread=on (relaxed, declared; docs/draw-path-plan.md 29.4): plain draws are "
                         "posted to the GPURender thread from its own view engine while the thread that prepares them runs "
                         "ahead; every other draw is lent (reasons counted); the buffer side is staged; a "
                         "page that becomes an image for a draw not played yet is read ahead of the stream (counted)");
            }
            LOG_INFO(Render_Vulkan,
                     "[RenderThread] render_thread={}: plain draws are posted to the GPURender thread and every other draw "
                     "(Draw, DrawIndirect, DrawTexture) runs there while the thread that prepares it is parked; same code, "
                     "same order (docs/draw-path-plan.md 29 E2, E4)",
                     RT::ModeName(mode));
        }
    }
    if (Core::Policy::Session().download_lots == Core::Policy::DownloadLots::Positional && !render_thread) {
        LOG_WARNING(Render_Vulkan, "[DownloadLots] download_lots=positional is inactive: no render thread (render_thread "
                                   "off or refused); every download goes to the cache's lot, as with direct");
    }
    // PD2-E5-M1: macro_query_reads=stale acts only with render_thread=on (also refused ones count as not on); said when it
    // cannot (nothing fails silently).
    if (Core::Policy::Session().macro_query_reads_stale) {
        macro_query_reads_stale = render_thread_on;
        if (render_thread_on) {
            LOG_INFO(Render_Vulkan,
                     "[RenderThread] macro_query_reads=stale (relaxed, declared; docs/draw-path-plan.md 32.20 item 3): a "
                     "3D macro's read of a counter report's page goes on without catching the render thread up when only "
                     "reports touched the page; the value may lag the reports not played yet; counted on the Render "
                     "thread line");
        } else {
            LOG_WARNING(Render_Vulkan,
                        "[RenderThread] macro_query_reads=stale is inactive: it acts only with render_thread=on (here "
                        "render_thread is not running posted draws); macro reads stay exact");
        }
    }
    // docs/critical-path-study.md 10.153 DC3: posted_dispatch=on acts only with render_thread=on and compute_sides=split;
    // said once either way when it is on (off: nothing is said and every dispatch runs as before).
    static_assert(static_cast<int>(VideoCommon::RenderView::PostedDispatchMode::On) ==
                  static_cast<int>(Core::Policy::PostedDispatch::On));
    if (Core::Policy::Session().posted_dispatch == Core::Policy::PostedDispatch::On) {
        const bool split = Core::Policy::Session().compute_sides == Core::Policy::ComputeSides::Split;
        posted_dispatch_on = render_thread_on && split;
        if (posted_dispatch_on) {
            LOG_INFO(Render_Vulkan,
                     "[PostedDispatch] posted_dispatch=on (relaxed, declared; docs/critical-path-study.md 10.153 DC3): a "
                     "direct compute dispatch is posted to the render thread (buffer half and marks on the back thread, "
                     "texture half and dispatch on the render thread); refusals take the path of before, counted on the "
                     "\"Posted dispatch\" line; list copies and early downloads it leaves catch the render thread up after "
                     "the post (10.168 option A)");
        } else {
            LOG_WARNING(Render_Vulkan,
                        "[PostedDispatch] posted_dispatch=on is inactive: it needs render_thread=on (here {}) and "
                        "compute_sides=split (here {}); every dispatch runs as before",
                        render_thread_on ? "on" : "not running posted draws", split ? "split" : "joint");
        }
    }
    // docs/critical-path-study.md 10.152 SB3: submit_in_packet=on acts only with render_thread=on (posted packets exist only
    // there); said once either way when it is on (off: nothing is said and the samples counter finishes as before).
    static_assert(static_cast<int>(VideoCommon::SubmitInPacket::Mode::On) ==
                  static_cast<int>(Core::Policy::SubmitInPacket::On));
    if (Core::Policy::Session().submit_in_packet == Core::Policy::SubmitInPacket::On) {
        if (render_thread_on) {
            scheduler.SetSubmitInPacket(VideoCommon::SubmitInPacket::Mode::On);
            LOG_INFO(Render_Vulkan,
                     "[SubmitInPacket] submit_in_packet=on (foundation; docs/critical-path-study.md 10.152 SB3): inside a "
                     "posted packet the samples counter's Finish submits without a cap (SubmitInPacket) and waits for the "
                     "tick it recorded into on the device; counted on the \"Submit in packet\" line");
        } else {
            LOG_WARNING(Render_Vulkan,
                        "[SubmitInPacket] submit_in_packet=on is inactive: it acts only with render_thread=on (here "
                        "render_thread is not running posted draws); the samples counter finishes as before");
        }
    }
    // docs/critical-path-study.md 10.37.2 and 10.40: e2_samples_budget acts only on the posted path (render_thread=on);
    // said once either way when it is not off. Off: nothing is said and every path runs as before.
    static_assert(static_cast<int>(VideoCommon::E2SamplesBudget::Mode::Zpass) ==
                      static_cast<int>(Core::Policy::E2SamplesBudget::Zpass) &&
                  static_cast<int>(VideoCommon::E2SamplesBudget::Mode::Full) ==
                      static_cast<int>(Core::Policy::E2SamplesBudget::Full));
    // docs/critical-path-study.md 10.130 (P2-B1): the announcement says where the mode came from, the default (e2-2 since
    // 10.125 P2) or EDEN_POLICY, so a run's arm is identified in its log, an explicit off included.
    const bool e2sb_from_policy =
        Core::Policy::Sel(Core::Policy::Session().resolution, "e2_samples_budget").origin == Common::Policy::Origin::Policy;
    const char* const e2sb_origin = e2sb_from_policy ? "EDEN_POLICY" : "the default";
    if (const auto selected =
            static_cast<VideoCommon::E2SamplesBudget::Mode>(Core::Policy::Session().e2_samples_budget);
        selected == VideoCommon::E2SamplesBudget::Mode::Off) {
        LOG_INFO(Render_Vulkan,
                 "[E2SamplesBudget] e2_samples_budget=off (origin: {}; docs/critical-path-study.md 10.125 P2): every "
                 "posted draw and clear is charged to the samples budget, as before",
                 e2sb_origin);
    } else {
        namespace E2SB = VideoCommon::E2SamplesBudget;
        if (render_thread_on) {
            e2_samples_budget = selected;
            const bool diagnose_values = query_cache_runtime.SamplesDiagnoseValues();
            // E2-2b: before any packet is posted (the budget is E's; the flag is read by the query cache's seal alarm and
            // the statistics).
            const bool recharges = E2SB::Recharges(selected, diagnose_values);
            samples_budget.SetRecharge(recharges);
            samples_budget.SetUniformAlign(true); // promoted from EDEN_SAMPLES_UNIFORM_ALIGN (10.230/10.259)
            E2SB::seals_paid.store(recharges, std::memory_order_relaxed);
            LOG_INFO(Render_Vulkan,
                     "[E2SamplesBudget] e2_samples_budget={} (origin: {}; docs/critical-path-study.md 10.37.2, 10.125 "
                     "P2 and 10.259): a posted draw or clear with its zpass counter off is not charged to the samples "
                     "budget; uniform-aligned reports skip charging a seal{}; counted on the Render thread line",
                     E2SB::Name(selected), e2sb_origin,
                     selected != E2SB::Mode::Full ? ""
                     : diagnose_values
                         ? "; the packet paid at a tail's limit is off (EDEN_QUERY_SEGMENT_VALUES=1: that seal downloads "
                           "on E), the budget refuses there as before"
                         : "; at a tail's limit of steps or reports the budget pays a packet and the samples counter seals "
                           "on the render thread");
        } else {
            LOG_WARNING(Render_Vulkan,
                        "[E2SamplesBudget] e2_samples_budget={} (origin: {}) is inactive: it acts only with "
                        "render_thread=on (here render_thread is not running posted draws); every draw runs as with off",
                        E2SB::Name(selected), e2sb_origin);
        }
    }
    // docs/critical-path-study.md 10.125 P1: exact_query_flush and payload_query_on_engine act only on the posted path
    // (render_thread=on), the second only with the first's report maps fed; said once either way when not off. Off:
    // nothing is said, the maps stay empty and every flush and report catches R up as before.
    const auto exact_selected = Core::Policy::Session().exact_query_flush;
    if (exact_selected != Core::Policy::ExactQueryFlush::Off) {
        const char* const name = exact_selected == Core::Policy::ExactQueryFlush::Verify ? "verify" : "on";
        if (render_thread_on) {
            exact_query_flush = exact_selected == Core::Policy::ExactQueryFlush::Verify ? ExactQueryFlushMode::Verify
                                                                                       : ExactQueryFlushMode::On;
            LOG_INFO(Render_Vulkan, "[ExactQueryFlush] exact_query_flush={} (docs/critical-path-study.md 10.125): {}",
                     name,
                     exact_query_flush == ExactQueryFlushMode::On
                         ? "FlushRegion returns without catching R up when the range is clean in every cache asked"
                         : "full FlushRegion, clean predictions checked against guest memory");
        } else {
            LOG_WARNING(Render_Vulkan,
                        "[ExactQueryFlush] exact_query_flush={} is inactive: it acts only with render_thread=on (here "
                        "render_thread is not running posted draws); every flush catches up as with off",
                        name);
        }
    }
    if (render_thread_on) {
        // docs/critical-path-study.md 10.147 U4-B2: the index of active reports is fed whenever the render thread runs,
        // and the page ledger's active report owner with it (render_marks asks it by page). Once, before any report is
        // made: the query cache counts a report from its creation. With exact_query_flush off its feeds are counted (the
        // cost U4-B2 asks for, on the "Render marks" line).
        query_cache.SetTrackActiveQueries(true, VideoCommon::session_page_ledger.ActiveReports(),
                                          exact_query_flush == ExactQueryFlushMode::Off);
    }
    {
        // docs/critical-path-study.md 10.153 U4: what the stream-write guard asks. Said once whatever the mode.
        namespace RM = VideoCommon::RenderMarks;
        static_assert(static_cast<int>(Core::Policy::RenderMarks::Ledger) == static_cast<int>(RM::Mode::Ledger));
        static_assert(static_cast<int>(Core::Policy::RenderMarks::Verify) == static_cast<int>(RM::Mode::Verify));
        const auto selected = static_cast<RM::Mode>(Core::Policy::Session().render_marks);
        const char* const name = selected == RM::Mode::Ledger   ? "ledger"
                                 : selected == RM::Mode::Verify ? "verify"
                                                                : "sticky";
        if (!render_thread_on) {
            if (selected != RM::Mode::Sticky) {
                LOG_WARNING(Render_Vulkan,
                            "[RenderMarks] render_marks={} is inactive: it acts only with render_thread=on (here "
                            "render_thread is not running posted draws)",
                            name);
            }
        } else {
            render_marks = selected;
            posted_draws->ledger_marks = selected != RM::Mode::Sticky;
            if (selected == RM::Mode::Verify) {
                (void)VideoCommon::session_page_ledger.CreateRegistrationShadow();
            }
            LOG_INFO(Render_Vulkan, "[RenderMarks] render_marks={} (docs/critical-path-study.md 10.153 U4): {}", name,
                     selected == RM::Mode::Ledger
                         ? "the stream-write guard asks the page ledger (live image: everything posted; pending "
                           "position: up to its packet); targets marked at every post; the exact flush, a Payload "
                           "report on E and a macro's report read ask its pending uses by kind (10.163)"
                     : selected == RM::Mode::Verify
                         ? "the sticky marks decide; the ledger's answer is compared, in the guard and in the three "
                           "other consumers (disagree, shadow_read_ahead and uncovered must be 0)"
                         : "the sticky marks decide, as before");
        }
    }
    if (const auto payload_selected =
            static_cast<VideoCommon::RenderView::PayloadOnEngineMode>(Core::Policy::Session().payload_query_on_engine);
        payload_selected != VideoCommon::RenderView::PayloadOnEngineMode::Off) {
        namespace RV = VideoCommon::RenderView;
        static_assert(static_cast<int>(Core::Policy::PayloadQueryOnEngine::Verify) ==
                      static_cast<int>(RV::PayloadOnEngineMode::Verify));
        static_assert(static_cast<int>(Core::Policy::PayloadQueryOnEngine::Fence) ==
                      static_cast<int>(RV::PayloadOnEngineMode::Fence));
        const char* const name = payload_selected == RV::PayloadOnEngineMode::Verify  ? "verify"
                                 : payload_selected == RV::PayloadOnEngineMode::Fence ? "fence"
                                                                                      : "on";
        const RV::PayloadOnEngineEffect effect =
            RV::ResolvePayloadOnEngine(payload_selected, render_thread_on, exact_query_flush);
        payload_query_on_engine = effect.mode;
        switch (effect.inactive) {
        case RV::PayloadInactive::None:
            LOG_INFO(Render_Vulkan, "[RenderThread] payload_query_on_engine={} (docs/critical-path-study.md 10.125, "
                                    "10.133): {}",
                     name,
                     effect.mode == RV::PayloadOnEngineMode::Verify
                         ? "Payload reports on would run on E catch up as with off, their bytes compared around the "
                           "catch-up (disagree counted and logged)"
                     : effect.mode == RV::PayloadOnEngineMode::Fence
                         ? "Payload reports clear of R's work run on E without a catch-up, those with a fence too when "
                           "the fences are not delayed and coalesced_signal_wait=none"
                         : "Payload reports clear of R's work run on E without a catch-up");
            break;
        case RV::PayloadInactive::ExactVerify:
            LOG_WARNING(Render_Vulkan,
                        "[RenderThread] payload_query_on_engine={} is inactive under exact_query_flush=verify "
                        "(docs/critical-path-study.md 10.133): the control keeps the order of before; Payload reports "
                        "catch up as with off",
                        name);
            break;
        case RV::PayloadInactive::RenderThread:
        case RV::PayloadInactive::ExactOff:
            LOG_WARNING(Render_Vulkan,
                        "[RenderThread] payload_query_on_engine={} is inactive: it needs render_thread=on and "
                        "exact_query_flush other than off (here {}); Payload reports catch up as with off",
                        name,
                        effect.inactive == RV::PayloadInactive::ExactOff ? "exact_query_flush=off"
                                                                         : "render_thread is not running posted draws");
            break;
        }
    }
    // docs/critical-path-study.md 10.129 W1: wfi_guest_sync acts only on the posted path (render_thread=on); said once
    // either way when not refuse. Refuse: nothing is said and a WFI with guest values catches R up as before.
    if (const auto guest_selected = Core::Policy::Session().wfi_guest_sync;
        guest_selected != Core::Policy::WfiGuestSync::Refuse) {
        const bool verify = guest_selected == Core::Policy::WfiGuestSync::Verify;
        if (render_thread_on) {
            wfi_guest_sync = verify ? VideoCommon::RenderView::WfiGuestSyncMode::Verify
                                    : VideoCommon::RenderView::WfiGuestSyncMode::Carry;
            LOG_INFO(Render_Vulkan, "[WfiGuestSync] wfi_guest_sync={} (docs/critical-path-study.md 10.129 W1): {}",
                     verify ? "verify" : "carry",
                     verify ? "a WFI with guest values catches the render thread up as with refuse; the values carry "
                              "would take are compared with the ones synchronized after the catch-up"
                            : "a posted WFI carries the guest streamer's pending values, copied by the render thread");
        } else {
            LOG_WARNING(Render_Vulkan,
                        "[WfiGuestSync] wfi_guest_sync={} is inactive: it acts only with render_thread=on (here "
                        "render_thread is not running posted draws); a WFI synchronizes as with refuse",
                        verify ? "verify" : "carry");
        }
    }
    // docs/critical-path-study.md 10.129 B1 and 10.257 (P2-B): posted_blit acts only on the posted path
    // (render_thread=on); said once either way when not off. Off: nothing is said and every surface copy catches R up.
    static_assert(static_cast<int>(Core::Policy::PostedBlit::Off) ==
                  static_cast<int>(VideoCommon::RenderView::PostedBlitMode::Off));
    static_assert(static_cast<int>(Core::Policy::PostedBlit::On) ==
                  static_cast<int>(VideoCommon::RenderView::PostedBlitMode::On));
    static_assert(static_cast<int>(Core::Policy::PostedBlit::Verify) ==
                  static_cast<int>(VideoCommon::RenderView::PostedBlitMode::Verify));
    static_assert(static_cast<int>(Core::Policy::PostedBlit::ProvenVerify) ==
                  static_cast<int>(VideoCommon::RenderView::PostedBlitMode::ProvenVerify));
    static_assert(static_cast<int>(Core::Policy::PostedBlit::Proven) ==
                  static_cast<int>(VideoCommon::RenderView::PostedBlitMode::Proven));
    if (const auto blit_selected = Core::Policy::Session().posted_blit; blit_selected != Core::Policy::PostedBlit::Off) {
        const auto mode = static_cast<VideoCommon::RenderView::PostedBlitMode>(blit_selected);
        const char* const name = VideoCommon::RenderView::PostedBlitModeName(mode);
        if (render_thread_on) {
            posted_blit = mode;
            const bool proven_active = mode == VideoCommon::RenderView::PostedBlitMode::ProvenVerify ||
                                       mode == VideoCommon::RenderView::PostedBlitMode::Proven;
            texture_cache.SetConfirmedGpuImagesActive(proven_active);
            posted_draws->track_pending_targets = proven_active;
            const char* detail =
                mode == VideoCommon::RenderView::PostedBlitMode::Verify
                    ? "every surface copy catches the render thread up as with off; each one that would be posted is checked to answer true"
                : mode == VideoCommon::RenderView::PostedBlitMode::ProvenVerify
                    ? "every surface copy catches the render thread up; proven !must_accelerate candidates are checked against TextureCache::BlitImage"
                : mode == VideoCommon::RenderView::PostedBlitMode::Proven
                    ? "must_accelerate and proven !must_accelerate surface copies are posted to the render thread"
                    : "a must_accelerate surface copy is posted to the render thread, its pages marked first";
            LOG_INFO(Render_Vulkan, "[PostedBlit] posted_blit={} (docs/critical-path-study.md 10.129 B1): {}",
                     name, detail);
        } else {
            LOG_WARNING(Render_Vulkan,
                        "[PostedBlit] posted_blit={} is inactive: it acts only with render_thread=on (here render_thread "
                        "is not running posted draws); every surface copy catches up as with off",
                        name);
        }
    }
    // docs/critical-path-study.md 10.129 F1: coalesced_signal_wait acts only on the posted path (render_thread=on); said once
    // either way when not catchup. Catchup: nothing is said and every coalesced signal catches R up as before.
    if (Core::Policy::Session().coalesced_signal_wait != Core::Policy::CoalescedSignalWait::Catchup) {
        if (render_thread_on) {
            coalesced_signal_wait = VideoCommon::RenderView::CoalescedSignalWaitMode::None;
            LOG_INFO(Render_Vulkan,
                     "[CoalescedSignalWait] coalesced_signal_wait=none (docs/critical-path-study.md 10.129 F1): a coalesced "
                     "signal with the fences not delayed does not catch the render thread up; with the fences delayed it does");
        } else {
            LOG_WARNING(Render_Vulkan,
                        "[CoalescedSignalWait] coalesced_signal_wait=none is inactive: it acts only with render_thread=on "
                        "(here render_thread is not running posted draws); every coalesced signal catches up as with catchup");
        }
    }
    // docs/critical-path-study.md 10.147 FN1: posted_fence acts only on the posted path (render_thread=on); said once either
    // way when not off. Off: nothing is said and every entry of the fence manager reaches R as before.
    if (Core::Policy::Session().posted_fence != Core::Policy::PostedFence::Off) {
        if (render_thread_on && Core::Policy::Session().posted_fence == Core::Policy::PostedFence::Post) {
            // docs/critical-path-study.md 10.176 item 2 (FN2): post needs the lots by position, so that R commits a fence at
            // its packet's place; without them it acts as on.
            if (download_lots_positional) {
                posted_fence = VideoCommon::RenderView::PostedFenceMode::Post;
                fence_manager.SetOwnerCheck(
                    [](void* self) noexcept { static_cast<RasterizerVulkan*>(self)->CheckFenceOwner(); }, this);
                LOG_INFO(Render_Vulkan,
                         "[PostedFence] posted_fence=post (docs/critical-path-study.md 10.176 FN2): on's skip, and a sync "
                         "point, a reference fence and a release owed by the coalesced mark are posted as a Fence packet "
                         "the render thread plays when the back's query streamers are quiet; the rest reaches the render "
                         "thread, counted by reason on the \"Fence post\" line");
            } else {
                LOG_WARNING(Render_Vulkan,
                            "[PostedFence] posted_fence=post acts as on: it needs download_lots=positional (here the "
                            "download lots are direct); nothing is posted");
            }
        }
        if (posted_fence == VideoCommon::RenderView::PostedFenceMode::Post) {
            // said above
        } else if (render_thread_on) {
            posted_fence = VideoCommon::RenderView::PostedFenceMode::On;
            // The owner contract of the queue is checked while the policy is on (a null test per entry otherwise).
            fence_manager.SetOwnerCheck([](void* self) noexcept { static_cast<RasterizerVulkan*>(self)->CheckFenceOwner(); },
                                        this);
            LOG_INFO(Render_Vulkan,
                     "[PostedFence] posted_fence=on (docs/critical-path-study.md 10.147 FN1): a ReleaseFences(false) on the "
                     "back thread with the pending-coalesced mark off and the render thread caught up is skipped; no fence "
                     "is posted and every other entry of the fence manager reaches the render thread as before");
        } else {
            LOG_WARNING(Render_Vulkan,
                        "[PostedFence] posted_fence=on is inactive: it acts only with render_thread=on (here render_thread "
                        "is not running posted draws); every entry of the fence manager reaches as with off");
        }
    }
    // docs/critical-path-study.md 10.133 B2: posted_buffer_ops acts only on the posted path (render_thread=on); said once
    // either way when not off. Off: nothing is said and every DMA catches R up when it asks for the accelerator.
    if (const auto ops_selected = Core::Policy::Session().posted_buffer_ops;
        ops_selected != Core::Policy::PostedBufferOps::Off) {
        const bool staged = ops_selected == Core::Policy::PostedBufferOps::Staged;
        if (render_thread_on) {
            posted_buffer_ops = staged ? VideoCommon::RenderView::PostedBufferOpsMode::Staged
                                       : VideoCommon::RenderView::PostedBufferOpsMode::On;
            LOG_INFO(Render_Vulkan, "[PostedBufferOps] posted_buffer_ops={} (docs/critical-path-study.md 10.133 B2): {}",
                     staged ? "staged" : "on",
                     staged ? "a DMA buffer copy or clear that could be posted catches the render thread up and runs in "
                              "a detached command scope replayed on the back thread; the copies with an image catch up "
                              "themselves"
                            : "a DMA buffer copy or clear with the fences not delayed, no range the stream-write guard "
                              "holds and no list page at its destination is posted to the render thread; the copies with "
                              "an image catch up themselves");
            // docs/critical-path-study.md 10.141 IU1 (10.171 item 4): the third operation, and whether it can act.
            LOG_INFO(Render_Vulkan, "[PostedBufferOps] inline uploads over pages a cache holds: {}",
                     render_marks == VideoCommon::RenderMarks::Mode::Ledger
                         ? "taken like the other two with the same conditions (render_marks=ledger: the guard's answer "
                           "means no live image and no active report on the pages, so no texture notice and no query "
                           "invalidation; the shader notice stays on the back thread)"
                         : "refused (render_marks is not ledger: counted as 'render marks not ledger'); they catch up "
                           "as with off");
        } else {
            LOG_WARNING(Render_Vulkan,
                        "[PostedBufferOps] posted_buffer_ops={} is inactive: it acts only with render_thread=on (here "
                        "render_thread is not running posted draws); every DMA catches up as with off",
                        staged ? "staged" : "on");
        }
    }
}

void RasterizerVulkan::NoteDiagCeilingSkipped(bool skipped) {
    // Only the policy's own mode makes `skipped` true; then the statistics' gate, as the neighbouring counters.
    if (skipped && VideoCommon::BackStats::Enabled()) {
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_flush_skipped, 1);
    }
}

void RasterizerVulkan::NoteDiagSkipped(bool is_draw) {
    namespace BackStats = VideoCommon::BackStats;
    if (is_draw) {
        // PrepareDraw counts the draw and calls MaybeReport: without them the statistics report would never print and
        // the draws per frame, which tell whether two runs are comparable, would read zero.
        BackStats::MaybeReport(&QueryVideoMemoryOf, &gpu);
        if (BackStats::Enabled()) {
            BackStats::is_draw_thread = true;
            ++BackStats::draw_thread.draws;
            ++BackStats::draw_thread.draw_serial;
        }
    }
    // The work a draw, clear or dispatch would have ticked (requests queued by other threads for this one).
    gpu.TickWork();
}

void RasterizerVulkan::CollectCommandCapture() {
    if (!command_capture || !command_capture->tick) return;
    scheduler.RefreshCommandCapture();
    if (!scheduler.IsFree(command_capture->tick)) return;
    if (command_capture->staging) buffer_cache_runtime.FreeDeferredStagingBuffer(*command_capture->staging);
    buffer_cache.ReleaseCommandReference();
    auto retired = std::move(command_capture);
    retired->session->Retire(retired->request);
}

void RasterizerVulkan::CaptureCommandList(
    const std::shared_ptr<VideoCommon::CmdDiag::Session>& session,
    const std::shared_ptr<VideoCommon::CmdDiag::Request>& request,
    const std::shared_ptr<Tegra::MemoryManager>& memory) {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::Other);
    using namespace VideoCommon::CmdDiag;
    if (command_capture) { request->Terminal(State::Unavailable, "quarantine busy"); return; }
    command_capture = std::make_unique<CommandCapture>();
    command_capture->session = session;
    command_capture->request = request;
    struct Env {
        RasterizerVulkan& r;
        std::shared_ptr<Tegra::MemoryManager> memory;
        std::shared_lock<std::shared_mutex> map;
        std::unique_lock<VideoCommon::BufferCacheMutex> cache;
        Buffer* source{};
        DAddr address{};
        std::string reason;
        bool recorded{};
        bool Prepare(Request& q) {
            if (!memory->CommandMapMutex()) { reason = "unsupported-map-lifetime"; return false; }
            map = std::shared_lock{*memory->CommandMapMutex(), std::try_to_lock};
            if (!map.owns_lock()) { reason = "map-busy"; return false; }
            q.generation = memory->CommandMapGeneration();
            if (q.id.generation != q.generation || (q.id.submission_generation &&
                q.id.submission_generation != q.generation)) { reason = "stale-map"; return false; }
            const auto base = memory->GpuToCpuAddress(q.id.address);
            if (!base) { reason = "unmapped"; return false; }
            address = *base;
            q.device_address = address;
            for (u64 offset = 0; offset < q.id.bytes;) {
                auto next = memory->GpuToCpuAddress(q.id.address + offset);
                if (!next || *next != address + offset) { reason = "unsupported-buffer-layout"; return false; }
                offset += std::min<u64>(4096 - ((q.id.address + offset) & 4095), q.id.bytes - offset);
            }
            cache = std::unique_lock{r.buffer_cache.mutex};
            source = r.buffer_cache.CommandReference(address, q.id.bytes);
            if (!source) { reason = "unsupported-buffer-layout"; return false; }
            r.buffer_cache_runtime.command_pin.handle = source->Handle();
            q.pin_bytes = source->SizeBytes();
            auto peak = r.command_capture->session->pin_bytes.load();
            while (peak < q.pin_bytes && !r.command_capture->session->pin_bytes.compare_exchange_weak(peak, q.pin_bytes.load())) {}
            r.command_capture->staging = r.buffer_cache_runtime.DownloadStagingBuffer(q.id.bytes, true);
            q.evidence_overflow = r.command_capture->session->overflow != 0;
            bool pending = r.command_capture->session->channel_overflow;
            for (const auto& check : r.command_capture->session->pending_checks) pending |= check();
            q.pending_engine = pending;
            if (pending) ++r.command_capture->session->pending_engine;
            {
                std::lock_guard lock{r.command_capture->session->mutex};
                q.dependencies = r.command_capture->session->dependencies;
                for (const auto& e : r.command_capture->session->ledger) {
                    if (e.address < address + q.id.bytes && address < e.address + e.size) q.evidence.push_back(e);
                }
            }
            return true;
        }
        std::string Reason() const { return reason; }
        void Copy(Request& q) {
            const auto& staging = *r.command_capture->staging;
            const std::array copies{VideoCommon::BufferCopy{source->Offset(address), staging.offset, q.id.bytes}};
            // Set before recording: an exception may have left commands referencing these resources.
            recorded = true;
            r.buffer_cache_runtime.CopyBuffer(staging.buffer, source->Handle(), copies, true, false);
            r.scheduler.Record([](vk::CommandBuffer cmdbuf) {
                const VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
                cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, barrier);
            });
        }
        void Unlock() { if (cache.owns_lock()) cache.unlock(); if (map.owns_lock()) map.unlock(); }
        u64 Submit() { return r.command_capture->tick = r.scheduler.Flush(); }
        bool Complete(u64 tick) { return r.scheduler.IsFree(tick); }
        void Poll() { r.scheduler.RefreshCommandCapture(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
        bool Validate(Request& q) { return q.generation == memory->CommandMapGeneration(); }
        void Invalidate() { r.buffer_cache_runtime.InvalidateStaging(*r.command_capture->staging); }
        std::vector<u8> Read() {
            const auto& st = *r.command_capture->staging;
            return {st.mapped_span.begin(), st.mapped_span.begin() + r.command_capture->request->id.bytes};
        }
        void ReleaseCompleted() {
            Unlock();
            if (r.command_capture->staging) r.buffer_cache_runtime.FreeDeferredStagingBuffer(*r.command_capture->staging);
            r.buffer_cache.ReleaseCommandReference();
            auto c = std::move(r.command_capture);
            c->session->Retire(c->request);
        }
        void ReleaseUnrecorded() { ReleaseCompleted(); }
        void Quarantine(u64) { Unlock(); if (!recorded) ReleaseCompleted(); }
        void Failure(std::exception_ptr exception) {
            try { std::rethrow_exception(exception); }
            catch (const vk::Exception& error) {
                LOG_ERROR(HW_GPU, "[CmdDiag] Vulkan capture failed: result={}, recorded={}", static_cast<int>(error.GetResult()), recorded);
                if (error.GetResult() == VK_ERROR_DEVICE_LOST) { r.device.ReportLoss(); std::terminate(); }
            } catch (const std::exception& error) {
                LOG_ERROR(HW_GPU, "[CmdDiag] capture failed: {} (recorded={})", error.what(), recorded);
            } catch (...) {
                LOG_ERROR(HW_GPU, "[CmdDiag] capture failed: unknown exception (recorded={})", recorded);
            }
        }
    } env{*this, memory};
    Capture(*session, request, env);
}

void RasterizerVulkan::StopThreads() {
    if (threads_stopped) {
        return;
    }
    threads_stopped = true;
    auto& lifecycle = VideoCommon::SessionLifecycle::Current();
    // docs/draw-path-plan.md 29 (PD-2 E2): no draw is lent past this point (the GPU and back threads are joined); Stop
    // plays what was posted and joins the render thread before any cache goes.
    if (render_thread) {
        render_thread->Stop();
        if (posted_draws) {
            for (auto& slot : posted_draws->slots) {
                ReleaseStagedHandleTables(slot);
            }
        }
        ClearSpeculativeHandleTables();
        if (LotCensusReport::Enabled()) {
            LotCensusReport::SetChannel(nullptr); // EDEN_LOT_CENSUS (SB1): R is joined; the probes read no channel from here on
        }
        if (Core::Policy::Session().download_lots == Core::Policy::DownloadLots::Positional) {
            // docs/critical-path-study.md 10.152 SB2: R is joined; the lots still pending join the cache's.
            std::scoped_lock lock{buffer_cache.mutex};
            (void)buffer_cache.SetDownloadLotSeat(nullptr, nullptr);
        }
        // R is joined and played every posted packet: no position is left to cover, and the counter goes with the
        // channel when the rasterizer is freed (an image leaving after this, at the cache's teardown, raises none).
        VideoCommon::session_page_ledger.SetRetireSource(nullptr);
        if (render_thread_on) {
            scheduler.SetOwnerCheck(nullptr, nullptr);
            fence_manager.SetOwnerCheck(nullptr, nullptr); // the GPU threads are joined: no entry runs while it is cleared
        }
    }
    VideoCommon::RenderThread::fatal_halt.store(false, std::memory_order_relaxed);
    // R is joined: no image registration reads the marks from here on (E1-B2). The destructor's fallback disarmed every
    // hook already (ClearIfOwner).
    if (lifecycle.State() == VideoCommon::SessionState::StoppingRenderFences) {
        lifecycle.ClearRender();
    }
    // The fence thread runs its last fence and goes; what is still queued is dropped, counted (E1-B3).
    lifecycle.NoteDiscards(VideoCommon::SessionDiscard::Fences, fence_manager.Stop());
    // No pipeline worker publishes a build or a refusal after the session's statistics end (E1-B2).
    lifecycle.NoteDiscards(VideoCommon::SessionDiscard::PipelineTasks, pipeline_cache.StopWorkers());
    if (command_capture) {
        if (command_capture->staging) buffer_cache_runtime.FreeDeferredStagingBuffer(*command_capture->staging);
        buffer_cache.ReleaseCommandReference();
        command_capture->session->Retire(command_capture->request);
        command_capture.reset();
    }
}

RasterizerVulkan::~RasterizerVulkan() {
    // The report must not call into a rasterizer that is going away (it runs on a draw thread, which the phases below stop).
    VideoCommon::BackStats::SetWriteCensusSource(nullptr);
    // The shutdown phases stop everything before the renderer goes (docs/critical-path-study.md 10.7.2). Without them (a
    // renderer whose construction failed, or one destroyed outside System's shutdown) the destructor does it in the old
    // order, said.
    auto& lifecycle = VideoCommon::SessionLifecycle::Current();
    if (!threads_stopped) {
        LOG_WARNING(Render_Vulkan, "[SessionLifecycle] the rasterizer is destroyed before shutdown phase 3: its "
                                   "destructor stops its threads");
        lifecycle.ClearIfOwner(this);
        StopThreads();
        scheduler.WaitWorker();
        scheduler.Finish();
        return;
    }
    // Phases 2 and 3 disarmed the hooks: nothing to do here unless one is still armed by this rasterizer (counted).
    lifecycle.ClearIfOwner(this);
}

// Donkey Kong Bananza draws its destructible terrain indirectly, and before that a vertex
// program resets the indirect records ({count 0, instances 1, ...}) through a list of pointers
// in its constant buffer. Its stores do not run as such here, so the records kept stale counts
// and the terrain stayed invisible. Recognised by its native program key, the reset is done on
// the CPU in place of the draw (from Eglantine 7abf1f9546, adapted there from PokeDinner).
// EDEN_NX2_RESETFIX=0 turns it off.
bool RasterizerVulkan::TryNx2IndirectReset() {
    static const bool enabled = [] {
        const char* value = std::getenv("EDEN_NX2_RESETFIX");
        return !value || std::string_view{value} != "0";
    }();
    if (!enabled || !maxwell3d->GetNativeMacroEngine().native_turing ||
        !pipeline_cache.IsIndirectResetShader()) {
        return false;
    }
    const auto reject = [](std::string_view reason) {
        static std::atomic<u32> reported_rejections{};
        if (reported_rejections++ < 8) {
            LOG_WARNING(HW_GPU, "Indirect reset skipped: {}", reason);
        }
        return false;
    };
    const auto in_gpu_range = [this](u64 address, size_t size) {
        return size != 0 && address <= (std::numeric_limits<u64>::max)() - size &&
               gpu_memory->IsWithinGPUAddressRange(address) &&
               gpu_memory->IsWithinGPUAddressRange(address + size - 1);
    };
    const auto& cbuf = maxwell3d->state.shader_stages[0].const_buffers[0];
    if (!cbuf.enabled || cbuf.size < 0x120 || !in_gpu_range(cbuf.address, 0x120) ||
        !gpu_memory->IsFullyMappedRange(cbuf.address + 0x110, 16)) {
        return reject("descriptor unavailable");
    }
    std::array<u64, 2> descriptor{};
    gpu_memory->ReadBlock(cbuf.address + 0x110, descriptor.data(), sizeof(descriptor));
    const u64 list = descriptor[0];
    const auto& draw = maxwell3d->draw_manager.draw_state;
    const u64 first = draw.vertex_buffer.first;
    const u64 count = draw.vertex_buffer.count;
    const auto range = VideoCommon::IndirectResetRange(list, static_cast<u32>(descriptor[1]),
                                                        first, count);
    if (!range || !in_gpu_range(range->begin, range->size) ||
        !gpu_memory->IsFullyMappedRange(range->begin, range->size)) {
        return reject("list outside mapped descriptor");
    }
    if (gpu_memory->IsMemoryDirty(range->begin, range->size, VideoCommon::CacheType::BufferCache)) {
        gpu_memory->FlushRegion(range->begin, range->size, VideoCommon::CacheType::BufferCache);
    }
    std::vector<u64> pointers(count);
    gpu_memory->ReadBlockUnsafe(range->begin, pointers.data(), range->size);
    static constexpr std::array<u32, 5> record{0, 1, 0, 0, 0};
    std::vector<GPUVAddr> gpu_targets;
    std::vector<DAddr> dev_targets;
    gpu_targets.reserve(count);
    dev_targets.reserve(count);
    for (const u64 pointer : pointers) {
        if (!pointer) {
            continue;
        }
        if (!in_gpu_range(pointer, sizeof(record)) ||
            !gpu_memory->IsFullyMappedRange(pointer, sizeof(record))) {
            return reject("record not mapped");
        }
        if (pointer < range->begin + range->size && range->begin < pointer + sizeof(record)) {
            return reject("record overlaps pointer list");
        }
        const auto segments = gpu_memory->GetSubmappedRange(pointer, sizeof(record));
        if (segments.size() != 1 || segments[0].first != pointer ||
            segments[0].second != sizeof(record)) {
            return reject("record crosses a mapping boundary");
        }
        const auto dev_addr = gpu_memory->GpuToCpuAddress(pointer);
        if (!dev_addr) {
            return reject("record not mapped");
        }
        gpu_targets.push_back(pointer);
        dev_targets.push_back(*dev_addr);
    }
    const std::span<const u8> bytes{reinterpret_cast<const u8*>(record.data()), sizeof(record)};
    const auto defer_mode = Core::Policy::Session().inline_upload_defer;
    const bool defer_active = defer_mode != Core::Policy::InlineUploadDefer::Immediate;
    const bool defer_all = defer_mode == Core::Policy::InlineUploadDefer::All;
    const bool compare = VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held,
                                                        VideoCommon::BackStatsSelection::Level::Full);
    if (!gpu_targets.empty()) {
        if (compare || !defer_active) [[unlikely]] {
            for (const u64 pointer : gpu_targets) {
                AccelerateInlineToMemory(pointer, bytes.size(), bytes);
            }
        } else {
            if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split,
                                               VideoCommon::BackStatsSelection::Level::Medium)) {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.inline_upload_runs.uploads,
                                            gpu_targets.size());
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.inline_upload_runs.bytes,
                                            gpu_targets.size() * bytes.size());
                if (render_thread_on) {
                    VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.xp3_inline_caught_up,
                                                gpu_targets.size());
                }
            }
            VideoCommon::Bw3EnterReenteringConsumer(render_thread && render_thread->OnRender(),
                                                    [this] { FlushPendingBw3Fallbacks(); });
            CatchUpCensus::NoteBlit(CatchUpCensus::Blit::InlineToMemory, render_thread_on, render_thread.get(), false);
            CatchUpRender(VideoCommon::RenderView::CatchUpSite::BlitCopy);
            const VideoCommon::BackStats::ScopedSharedTime upload_time{VideoCommon::BackStats::shared.inline_upload};
            for (size_t i = 0; i < gpu_targets.size(); ++i) {
                VideoCommon::RenderPages::NoteStreamWrite(gpu_memory, gpu_targets[i], bytes.size());
                VideoCommon::BackStats::NoteUnifiedMemoryWrite(dev_targets[i], bytes.size());
                device_memory.WriteBlockUnsafe(dev_targets[i], bytes.data(), bytes.size());
            }
            std::vector<u8> uploaded_flags;
            {
                std::unique_lock lock{buffer_cache.mutex};
                buffer_cache.InlineMemoryBatch(dev_targets, bytes, defer_active, uploaded_flags);
            }
            VideoCommon::QuietPages* const seg_tex_quiet =
                VideoCommon::SessionOwnerQuietPages(VideoCommon::QuietOwner::Texture);
            const VideoCommon::LiveImagePages* const seg_live_images =
                VideoCommon::session_page_ledger.LiveImages();
            std::vector<DAddr> tex_targets;
            for (size_t i = 0; i < gpu_targets.size(); ++i) {
                const DAddr seg_device = dev_targets[i];
                const bool uploaded = uploaded_flags[i] != 0;
                if (query_cache.HasActiveQueryInRange(seg_device, bytes.size())) [[unlikely]] {
                    query_cache.InvalidateRegion(seg_device, bytes.size());
                }
                if (!uploaded) {
                    gpu_memory->AccumulateInvalidation(gpu_targets[i], bytes.size());
                    if (defer_all) {
                        continue;
                    }
                }
                const bool skip_texture_write =
                    (seg_tex_quiet != nullptr && seg_tex_quiet->AllQuiet(seg_device, bytes.size())) ||
                    (seg_live_images != nullptr && !seg_live_images->Any(seg_device, bytes.size()));
                if (!skip_texture_write) [[unlikely]] {
                    tex_targets.push_back(seg_device);
                }
                if (uploaded) {
                    pipeline_cache.InvalidateRegion(seg_device, bytes.size());
                }
            }
            if (!tex_targets.empty()) [[unlikely]] {
                std::scoped_lock lock_texture{texture_cache.mutex};
                const VideoCommon::RenderThread::CacheLockMark lock_texture_mark;
                for (const DAddr seg_device : tex_targets) {
                    texture_cache.WriteMemory(seg_device, bytes.size());
                }
            }
        }
    }
    static std::atomic<u32> reported{};
    if (reported++ < 5) {
        LOG_INFO(HW_GPU, "Indirect reset: {} records", count);
    }
    return true;
}

struct RasterizerVulkan::DrawLookup {
    GraphicsPipeline* pipeline{};
    GraphicsPipeline* occl_prepass{};
    u64 invalidation_generation{};
    u64 map_generation{};
    u64 view_epoch{};
    bool squashed_blend{};
};

static void NoteMeshLaunch(const VideoCommon::MeshDraw::Launch& mesh_launch, u32 instances) {
    namespace BackStats = VideoCommon::BackStats;
    // S15-D26: the approximations of a mesh draw leave a line the first time, statistics on or off.
    static std::atomic<bool> warned_first{};
    static std::atomic<bool> warned_instanced{};
    static std::atomic<bool> warned_quads{};
    if (mesh_launch.first_nonzero && !warned_first.exchange(true)) {
        LOG_WARNING(Render_Vulkan, "Mesh draw with a first vertex not zero: ignored, as the reference does "
                                   "(not demonstrated; counted in [Mesh] with the statistics on)");
    }
    if (instances > 1 && !warned_instanced.exchange(true)) {
        LOG_WARNING(Render_Vulkan, "Mesh draw with {} instances: launched once, as the reference does "
                                   "(counted in [Mesh] with the statistics on)",
                    instances);
    }
    if (mesh_launch.quad_topology && !warned_quads.exchange(true)) {
        LOG_WARNING(Render_Vulkan, "Mesh draw with quads in the topology register: {} groups launched as counted, "
                                   "without the quad conversion of vertex draws (counted in [Mesh] with the "
                                   "statistics on)",
                    mesh_launch.groups);
    }
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Mesh, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium [Mesh] line (3.38)
        VideoCommon::MeshStats::NoteDraw(VideoCommon::MeshStats::Get(), mesh_launch, instances > 1);
    }
}

template <typename Func>
void RasterizerVulkan::PrepareDraw(bool is_indexed, bool indirect, u32 instances, Func&& draw_func,
                                   const DrawLookup* lookup, bool allow_carried_mesh) {
    namespace BackStats = VideoCommon::BackStats;
    BackStats::MaybeReport(&QueryVideoMemoryOf, &gpu);
    const u64 prepare_start = BackStats::Enabled() ? BackStats::Stamp() : 0;
    if (prepare_start != 0) {
        BackStats::is_draw_thread = true;
        ++BackStats::draw_thread.draws;
        ++BackStats::draw_thread.draw_serial;
        BackStats::draw_thread.last = prepare_start;
    }
    using WorkEvent = VideoCommon::WorkOutcomes::Event;
    bool outcome_noted = false;
    SCOPE_EXIT {
        if (BackStats::Enabled() && !outcome_noted) {
            BackStats::NoteWorkOutcome(WorkEvent::DrawException);
        }
    };
    const auto command_work_begin = VideoCommon::CmdDiag::BeginWork();
    SCOPE_EXIT {
        if (command_work_begin != VideoCommon::CmdDiag::MaxEvidence)
            VideoCommon::CmdDiag::Outcome(false, command_work_begin);
    };
    const auto note_outcome = [&](WorkEvent event) {
        VideoCommon::CmdDiag::Outcome(event == WorkEvent::DrawRecorded || event == WorkEvent::DispatchRecorded, command_work_begin);
        if (BackStats::Enabled()) {
            BackStats::NoteWorkOutcome(event);
            outcome_noted = true;
        }
    };
    bool locked = false; ///< Statistics: whether the span before TickWork includes releasing the locks
    SCOPE_EXIT {
        BackStats::Mark(locked ? BackStats::Unlock : BackStats::Tail);
        gpu.TickWork();
        BackStats::Mark(BackStats::TickWork);
        if (prepare_start != 0) {
            // docs/back-thread-split-plan.md 3.38: the last span's end with the spans measured, a stamp of its own without.
            BackStats::draw_thread.prepare += BackStats::PrepareEndStamp() - prepare_start;
        }
    };
    bool submitted = false;
    SCOPE_EXIT {
        auto& native = maxwell3d->GetNativeMacroEngine();
        if (native.native_turing && !submitted) {
            native.native_execution_failed = true;
            // Rate-limited: the first 32, then every 1024th with the running total.
            static std::atomic<u64> failed_draws{};
            const u64 count = ++failed_draws;
            if (count <= 32 || count % 1024 == 0) {
                LOG_ERROR(HW_GPU, "Native graphics draw failed; refusing submission completion (failed draws so far: {})", count);
            }
        }
    };
    FlushWork();
    BackStats::Mark(BackStats::FlushWork);
    gpu_memory->FlushCaching();
    BackStats::Mark(BackStats::FlushCaching);

    // The lookup belongs to this draw. FlushCaching may have removed one of its shaders.
    const bool reuse = lookup && lookup->view_epoch == maxwell3d->ViewEpoch() &&
                       lookup->map_generation == gpu_memory->CommandMapGeneration() &&
                       lookup->squashed_blend == Settings::values.use_squashed_iterated_blend &&
                       pipeline_cache.GraphicsStagesUnchanged() &&
                       lookup->invalidation_generation == pipeline_cache.InvalidationGeneration();
    if (lookup && !reuse) {
        (void)pipeline_cache.TakeDeferredDraw(); // A fresh lookup owns the deferred-build result.
    }
    GraphicsPipeline* pipeline = reuse ? lookup->pipeline : pipeline_cache.CurrentGraphicsPipeline();
    GraphicsPipeline* occl_prepass = reuse ? lookup->occl_prepass : nullptr;
    if (!reuse && pipeline != nullptr && pipeline->IsBuilt()) {
        pipeline = pipeline_cache.OcclLeanPipeline(
            pipeline, maxwell3d->regs, (!indirect && !allow_carried_mesh) ? &occl_prepass : nullptr);
    }
    BackStats::Mark(BackStats::Pipeline);
    // docs/draw-path-plan.md 29 (PD-2 E4a, render_thread=verify): the handle words E would capture for a posted draw, read
    // here and compared with every handle read of the texture side below (misses and differences must be 0).
    bool handles_captured = false;
    VideoCommon::RenderView::LendReason capture_reason = VideoCommon::RenderView::LendReason::Posted;
    if (render_view && pipeline != nullptr) [[unlikely]] {
        capture_reason = pipeline->CaptureHandles(*maxwell3d, *gpu_memory, render_view->capture);
        handles_captured = capture_reason == VideoCommon::RenderView::LendReason::Posted;
        if (handles_captured) {
            VideoCommon::RenderView::CheckCounters::Add(VideoCommon::RenderView::checks.handle_words,
                                                        render_view->capture.Size());
        }
    }
    if (render_view) [[unlikely]] {
        ForecastDraw(indirect, false, pipeline, capture_reason);
    }
    if (!pipeline) {
        // A draw withheld for an asynchronous pipeline build is not a failure of the native work.
        submitted = pipeline_cache.TakeDeferredDraw();
        if (!submitted) {
            // R5 (docs/architecture-plan.md 12.6.6): a refusal; a draw deferred for an asynchronous build is not one.
            VideoCommon::NoteHealth(VideoCommon::HealthSign::DrawNoPipeline);
        }
        if (BackStats::Enabled()) {
            note_outcome(!submitted ? WorkEvent::DrawNoPipeline :
                pipeline_cache.LastDeferredDrawReason() == PipelineCache::DeferredDrawReason::Translating
                    ? WorkEvent::DrawTranslating : WorkEvent::DrawNotBuilt);
        }
        return;
    }
    // B4 (docs/native-shader-gaps.md S15.48): a mesh pipeline draws task or mesh workgroups, as many as the draw's
    // vertex (or index) count, as the reference reads them. Refused draws are never drawn as vertices nor truncated.
    const bool mesh{pipeline->IsMeshPipeline()};
    VideoCommon::MeshDraw::Launch mesh_launch{};
    if (mesh) {
        // Smell-D7: the registers, not MakeDrawParams (its quad conversion and index rewrite are for vertices).
        if (!allow_carried_mesh) {
            mesh_launch = MeshLaunchOf(maxwell3d->draw_manager.draw_state, is_indexed);
        }
        const VideoCommon::MeshDraw::Draw mesh_draw{
            .indirect = indirect && !allow_carried_mesh,
            .transform_feedback = maxwell3d->regs.transform_feedback_enabled != 0,
            .has_task = pipeline->HasTaskProgram(),
            .groups = allow_carried_mesh ? 0U : mesh_launch.groups,
        };
        const auto refusal{VideoCommon::MeshDraw::CheckDraw(device.MeshLimits(), mesh_draw)};
        if (refusal != VideoCommon::MeshDraw::DrawRefusal::None) {
            static std::atomic<u32> logged{};
            if (logged++ < 8) {
                LOG_WARNING(Render_Vulkan, "Mesh draw refused: {} ({} groups)", VideoCommon::MeshDraw::Name(refusal),
                            mesh_launch.groups);
            }
            if (BackStats::Enabled()) {
                VideoCommon::MeshStats::NoteDrawRefusal(VideoCommon::MeshStats::Get(), refusal);
            }
            VideoCommon::NoteHealth(VideoCommon::HealthSign::DrawConfigure);
            note_outcome(WorkEvent::DrawConfigure);
            return;
        }
    }
    if (!mesh && !is_indexed && TryNx2IndirectReset()) {
        note_outcome(WorkEvent::DrawReplaced);
        submitted = true;
        return;
    }
    {
        // docs/back-thread-split-plan.md 3.38: the medium sample segments line.
        const BackStats::ScopedSharedTime prepare_time{BackStats::shared.sample_prepare,
                                                       BackStats::Probes(VideoCommon::BackStatsSelection::Group::Queries, VideoCommon::BackStatsSelection::Level::Medium)};
        query_cache.PrepareCounter(VideoCommon::QueryType::ZPassPixelCount64);
    }
    // Its own span: a pressure drain waits for the fencing thread and used to be counted as lock wait.
    BackStats::Mark(BackStats::QueryPrepare);
    std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    const BackStats::DrawLockHold lock_hold;
    locked = true;
    BackStats::Mark(BackStats::LockWait);
    buffer_cache.runtime.BeginStorageBatch(maxwell3d->GetNativeMacroEngine().native_turing);
    // update engine as channel may be different.
    pipeline->SetEngine(maxwell3d, gpu_memory);
    const VideoCommon::RenderView::ActiveCapture capture_before = VideoCommon::RenderView::active_capture;
    if (handles_captured) [[unlikely]] {
        VideoCommon::RenderView::active_capture = {&render_view->capture, VideoCommon::RenderView::CaptureUse::Compare};
    }
    SCOPE_EXIT {
        VideoCommon::RenderView::active_capture = capture_before;
    };
    try {
        if (!pipeline->Configure(is_indexed)) {
            VideoCommon::NoteHealth(VideoCommon::HealthSign::DrawConfigure);
            note_outcome(WorkEvent::DrawConfigure);
            return;
        }
    } catch (const Shader::Exception& exception) {
        VideoCommon::NoteHealth(VideoCommon::HealthSign::DrawException);
        note_outcome(WorkEvent::DrawException);
        // Smell-D3: once per draw while it lasts; the first 8 and then every power of two, with the count, like the
        // native draw failure above (the exception itself stays: Smell-D10).
        static std::atomic<u64> binding_failures{};
        const u64 count{++binding_failures};
        if (count <= 8 || std::has_single_bit(count)) {
            LOG_ERROR(Render_Vulkan, "Graphics descriptor binding failed: {} (failed draws so far: {})",
                      exception.what(), count);
        }
        return;
    }

    UpdateDynamicStates(pipeline);
    BackStats::Mark(BackStats::DynamicStates);

    query_cache.NotifySegment(true);
    HandleTransformFeedback();
    bool occl_prepass_handled = false;
    {
        const auto& regs = RenderEngine()->regs;
        const bool zpass = regs.zpass_pixel_count_enable != 0;
        bool has_prepass = occl_prepass != nullptr && zpass && !mesh && !indirect && !allow_carried_mesh;
        const bool is_occl_flag = pipeline->IsOcclFlag() || has_prepass;
        VkQueryPool verify_pool = VK_NULL_HANDLE;
        u32 verify_slot = 0;
        if (has_prepass && query_cache_runtime.IsOcclVerifyMode()) {
            if (query_cache_runtime.CanDeferVerifyBeginQuery()) {
                query_cache.CounterEnable(VideoCommon::QueryType::ZPassPixelCount64, false);
                query_cache_runtime.DeferNextVerifyBeginQuery();
                query_cache.CounterEnable(VideoCommon::QueryType::ZPassPixelCount64, true);
                std::tie(verify_pool, verify_slot) = query_cache_runtime.TakeDeferredVerifyBeginQuery();
            } else {
                query_cache_runtime.SetNextOcclFlagDraw(false);
                query_cache.CounterEnable(VideoCommon::QueryType::ZPassPixelCount64, true);
                has_prepass = false;
            }
        } else {
            if (zpass) {
                query_cache_runtime.SetNextOcclFlagDraw(is_occl_flag);
            }
            query_cache.CounterEnable(VideoCommon::QueryType::ZPassPixelCount64, zpass);
            // In mode 1, if a HW query is already open in this window, skip the pre-pass and let it count main.
            if (has_prepass && query_cache_runtime.IsOcclHwQueryActive()) {
                has_prepass = false;
            }
        }
        if (has_prepass) {
            const u64 slot_bda = query_cache_runtime.OcclFlagAddress();
            const bool use_eds3_mask = pipeline->Key().state.extended_dynamic_state_3_blend != 0;
            const u32 written_targets = pipeline->WrittenColorTargets();
            std::array<VkColorComponentFlags, Maxwell::NumRenderTargets> orig_masks{};
            std::array<VkBool32, Maxwell::NumRenderTargets> orig_enables{};
            for (size_t index = 0; index < Maxwell::NumRenderTargets; ++index) {
                const auto& mask = regs.color_mask[regs.color_mask_common ? 0 : index];
                orig_enables[index] = (mask.R || mask.G || mask.B || mask.A) ? VK_TRUE : VK_FALSE;
                if (((written_targets >> index) & 1U) == 0) {
                    continue;
                }
                auto& current = orig_masks[index];
                if (mask.R) current |= VK_COLOR_COMPONENT_R_BIT;
                if (mask.G) current |= VK_COLOR_COMPONENT_G_BIT;
                if (mask.B) current |= VK_COLOR_COMPONENT_B_BIT;
                if (mask.A) current |= VK_COLOR_COMPONENT_A_BIT;
            }
            const bool orig_depth_write = regs.depth_write_enabled != 0;
            if (!VideoCommon::DiagSkip::SkipsDrawCall(diag_skip)) {
                scheduler.Record([prepass_vk = occl_prepass->Handle(),
                                  prepass_layout = occl_prepass->PipelineLayout(),
                                  prepass_stages = occl_prepass->PushConstantStages(),
                                  slot_bda, use_eds3_mask](vk::CommandBuffer cmdbuf) {
                    cmdbuf.BindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, prepass_vk);
                    cmdbuf.SetDepthWriteEnableEXT(false);
                    if (use_eds3_mask) {
                        constexpr std::array<VkColorComponentFlags, Maxwell::NumRenderTargets>
                            zero_masks{};
                        cmdbuf.SetColorWriteMaskEXT(0, zero_masks);
                    } else {
                        constexpr std::array<VkBool32, Maxwell::NumRenderTargets> zero_enables{};
                        cmdbuf.SetColorWriteEnableEXT(zero_enables);
                    }
                    cmdbuf.PushConstants(prepass_layout, prepass_stages, 48u,
                                         static_cast<u32>(sizeof(u64)), &slot_bda);
                });
                draw_func();
                scheduler.Record([main_vk = pipeline->Handle(), orig_depth_write, use_eds3_mask,
                                  orig_masks, orig_enables, verify_pool,
                                  verify_slot](vk::CommandBuffer cmdbuf) {
                    if (verify_pool != VK_NULL_HANDLE) {
                        cmdbuf.BeginQuery(verify_pool, verify_slot, 0);
                    }
                    cmdbuf.BindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, main_vk);
                    cmdbuf.SetDepthWriteEnableEXT(orig_depth_write);
                    if (use_eds3_mask) {
                        cmdbuf.SetColorWriteMaskEXT(0, orig_masks);
                    } else {
                        cmdbuf.SetColorWriteEnableEXT(orig_enables);
                    }
                });
                draw_func();
            }
            occl_prepass_handled = true;
        } else if (zpass && pipeline->IsOcclFlagDiscard() &&
                   query_cache_runtime.IsOcclHwQueryActive() &&
                   pipeline->OcclParent() != nullptr) {
            // A HW query is already open in this window: draw parent without EarlyFragmentTests
            // so discarded pixels are not counted by the HW occlusion query.
            GraphicsPipeline* const parent = pipeline->OcclParent();
            scheduler.UpdateGraphicsPipeline(parent);
            scheduler.Record([parent_vk = parent->Handle()](vk::CommandBuffer cmdbuf) {
                cmdbuf.BindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, parent_vk);
            });
        } else if (is_occl_flag) {
            const u64 slot_bda = zpass ? query_cache_runtime.OcclFlagAddress()
                                       : query_cache_runtime.OcclFlagSinkAddress();
            scheduler.Record([layout = pipeline->PipelineLayout(),
                              stages = pipeline->PushConstantStages(),
                              slot_bda](vk::CommandBuffer cmdbuf) {
                cmdbuf.PushConstants(layout, stages, 48u, static_cast<u32>(sizeof(u64)), &slot_bda);
            });
        }
    }
    BackStats::Mark(BackStats::Queries);
    if (occl_prepass_handled) {
        // Both pre-pass and main draw were already recorded above.
    } else if (mesh && !allow_carried_mesh) {
        // diag_skip=draw-calls leaves out the mesh launch as well: it is the draw call of this pipeline.
        if (!VideoCommon::DiagSkip::SkipsDrawCall(diag_skip)) {
            scheduler.Record([groups = mesh_launch.groups](vk::CommandBuffer cmdbuf) {
                cmdbuf.DrawMeshTasksEXT(groups, 1, 1);
            });
        }
        NoteMeshLaunch(mesh_launch, instances);
    } else if (!VideoCommon::DiagSkip::SkipsDrawCall(diag_skip)) {
        draw_func();
    }
    note_outcome(WorkEvent::DrawRecorded);
    BackStats::Mark(BackStats::DrawFunc);
    submitted = true;
    buffer_cache.runtime.FlushStorageWrites();
    BackStats::Mark(BackStats::FlushStorage);
}

template <typename Body>
void RasterizerVulkan::LendDraw(Body&& draw) {
    if (render_thread_on) {
        // E4c: a lent draw reads the view engine on R like a posted one; it is synced first, with R caught up.
        CatchUpRender(VideoCommon::RenderView::CatchUpSite::LendDraw);
        render_view->synced_at_catchup = false; // PD2-SYNC-DIRTY: the lent body moves the engine and the view
        auto viewed = [this, &draw] {
            // PD2-E4-B3: R runs a lent body: a wait inside it may publish the cap (RenderCap).
            const VideoCommon::RenderThread::RenderCap::LentBody lent_body;
            Scheduler::MarkCappedThread();
            Tegra::Engines::Maxwell3D* const before = RenderHalves::view_engine;
            RenderHalves::view_engine = render_view->engine;
            SCOPE_EXIT {
                RenderHalves::view_engine = before;
            };
            draw();
        };
        // L4-0: E parked while R runs the lent body (the body's time included).
        const TimedWait timed{OtherWaitCounter(VideoCommon::RenderView::OtherWait::LentBody),
                              &VideoCommon::BackStats::Stamp};
        DrawIdentity::Lend(*render_thread, viewed);
        return;
    }
    if (render_view) [[unlikely]] {
        // render_thread=verify: the packet carries the delta; R applies and checks it before the draw and takes the flags
        // the draw left after it (an exception included).
        PackRenderView();
        auto viewed = [this, &draw] {
            ApplyRenderView();
            SCOPE_EXIT {
                AfterRenderViewDraw();
            };
            draw();
        };
        DrawIdentity::Lend(*render_thread, viewed);
        return;
    }
    DrawIdentity::Lend(*render_thread, draw);
}

void RasterizerVulkan::PrepareForComposite() {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::Other);
}

void RasterizerVulkan::CatchUpRender(VideoCommon::RenderView::CatchUpSite site) {
    namespace RV = VideoCommon::RenderView;
    namespace BackStats = VideoCommon::BackStats;
    if (!render_thread || render_thread->OnRender()) {
        return;
    }
    if (!render_thread->OnLender()) {
        // render_thread=on: the split's front enters the rasterizer after a drain, which waits for R too; a front entry
        // that finds R still playing (a wait that returned early, or a path without the drain) waits here, before any
        // lock, instead of sharing the scheduler with R (owner checks: the "GPU" thread while R plays). BC1-D7: and for the
        // carried operations E holds (WaitRenderAtFrontDrain), so no entry of the front passes with one pending.
        if (render_thread_on && VideoCommon::RenderThread::OnFront() && WaitRenderAtFrontDrain()) [[unlikely]] {
            RV::CheckCounters::Add(RV::checks.front_catch_ups, 1);
        }
        return;
    }
    // BC1-TRAP-2: a catch-up inside the drain of carried operations (a report's synchronization, a fence) does nothing: the
    // drain's initiator already caught R up, and a nested sync of the view, a refresh mark or a cap move would run in the
    // middle of it.
    if (render_thread_on && posted_draws->draining_carried) [[unlikely]] {
        if (BackStats::Enabled()) {
            RV::CheckCounters::Add(RV::checks.carried_drain_reentries, 1);
        }
        return;
    }
    CatchUpCensus::NoteEntry(site); // E2 census: the denominator of "E caught R up" by site
    const bool was_caught_up = render_thread->CaughtUp(); // PD2-SYNC-DIRTY: before the wait below
    VideoCommon::RenderThread::ThrowIfFatalHalt();
    const auto wait = [&] {
        // Without posted draws (lent, verify) R is never behind here (must be 0). With render_thread=on this is the
        // catch-up every entry below needs before E touches what R owns (counted as E caught R up).
        if (!render_thread_on) {
            RV::CheckCounters::Add(RV::checks.behind_at_entry, 1);
        }
        // E5 (docs/draw-path-plan.md 32, step 4a): which entry made E wait, for the "Render thread" line.
        if (render_thread_on) {
            RV::CheckCounters::Add(RV::checks.catch_up_sites[static_cast<std::size_t>(site)], 1);
        }
        NoteWaitInsideHalf();
        const TimedWait timed{
            render_thread_on ? WaitCounter(RV::checks.catch_up_wait_ticks[static_cast<std::size_t>(site)]) : nullptr,
            &VideoCommon::BackStats::Stamp};
        const std::uint64_t slept = render_thread->WaitPlayedSlept(render_thread->Posted());
        VideoCommon::RenderThread::ThrowIfFatalHalt();
        if (slept != 0 && render_thread_on) { // PD2-E5-D1: the ticks the wait slept (the statistics clock only)
            RV::CheckCounters::Add(RV::checks.catch_up_sleep_ticks[static_cast<std::size_t>(site)], slept);
        }
    };
    if (render_thread_on) {
        // BC1-B1: the wait, then the carried operations (whatever R's state was: they are E's, R never saw them), then the
        // view sync and the refresh mark, in that order (RV::CatchUpSteps).
        RV::CatchUpSteps(
            was_caught_up, !posted_draws->pending_carried.Empty(),
            [&] {
                if (!was_caught_up) [[unlikely]] {
                    wait();
                }
            },
            [&] { DrainCarriedOnEngine(); },
            [&] {
                // PD2-E5-M1: R played every packet posted so far, so no posted draw has an unmarked target any more.
                posted_draws->rt_marking_uncertain = false;
                posted_draws->rt_fast_engine = nullptr;
                posted_draws->pending_target_exclusions.Clear();
                // E4c: what E wrote since the last packet reaches the view engine before E's entry reads it (R is idle).
                // PD2-SYNC-DIRTY: skipped when nothing moved since the last sync (RV::ShouldSyncView).
                const auto& v = *render_view;
                const bool bound = maxwell3d != nullptr;
                if (RV::ShouldSyncView(was_caught_up, v.synced_at_catchup, v.synced_bound == maxwell3d,
                                       bound && v.synced_epoch == maxwell3d->ViewEpoch(), v.need_seed,
                                       bound && maxwell3d->hle_writing, v.written.Count(),
                                       bound && (maxwell3d->dirty.flags & v.forwarded_bits).any())) {
                    SyncViewEngine();
                } else if (BackStats::Enabled()) {
                    RV::CheckCounters::Add(RV::checks.sync_view_skipped, 1);
                }
            },
            // PD2-E5-B2: R is stopped: the next reservation re-reads the samples counter's real room (on demand).
            [&] { samples_budget.MarkCaughtUp(); });
        TakeNativeFailures();
        // PD2-E4-B3: a caught-up moment: every stamp E made so far was recorded in a tick <= the open one.
        Scheduler::MarkCappedThread();
        if (!submit_gate.Preparing()) {
            capped_ticks.Advance(scheduler.CurrentTick());
        }
        return;
    }
    if (!was_caught_up) [[unlikely]] {
        wait();
    }
    if (render_view) [[unlikely]] {
        render_view->resync = true;
    }
}

Tegra::Engines::Maxwell3D* RasterizerVulkan::RenderEngine() const noexcept {
    return render_thread_on && render_view->engine != nullptr ? render_view->engine : maxwell3d;
}

void RasterizerVulkan::SyncViewEngine() {
    auto& v = *render_view;
    if (v.engine == nullptr || maxwell3d == nullptr) {
        return;
    }
    v.Fill(v.sync, *maxwell3d);
    ApplyViewUpdate(v.sync, *v.engine);
    v.synced_at_catchup = true;
    v.synced_bound = maxwell3d;
    v.synced_epoch = maxwell3d->ViewEpoch();
}

void RasterizerVulkan::AttachViewEngine(Tegra::Control::ChannelState& channel) {
    auto& v = *render_view;
    auto& slot = v.engines[channel.bind_id];
    if (!slot) {
        // Never executes a method: its registers, flags and state are only what packets give it.
        slot = std::make_unique<Tegra::Engines::Maxwell3D>(*channel.memory_manager);
        slot->SetNativeMacroContext(channel.native_macro_context);
        slot->BindRasterizer(this);
    }
    v.engine = slot.get();
    // Seeded from the bound engine (R is caught up): every word, every forwarded flag set (the bind invalidates the
    // state, as the state tracker's InvalidateState does), the bindings and the draw state.
    v.need_seed = true;
    v.synced_at_catchup = false;
    v.Fill(v.sync, *maxwell3d);
    v.sync.moved |= v.forwarded_bits;
    ApplyViewUpdate(v.sync, *v.engine);
    texture_cache.UseMaxwell3D(v.engine);
    query_cache.UseView3DEngine(v.engine);
    state_tracker.UseFlags(&v.engine->dirty.flags);
}

void RasterizerVulkan::NoteOwnerViolation(const char* who) {
    // Which thread and which scheduler entry, so a run names the offender without a debugger (first 16, then powers of 2).
    static std::atomic<u64> seen{};
    if (const u64 count = seen.fetch_add(1, std::memory_order_relaxed) + 1; count <= 16 || std::has_single_bit(count)) {
        std::ostringstream id;
        id << std::this_thread::get_id();
        LOG_ERROR(Render_Vulkan, "[RenderThread] scheduler entry {} by {}: thread \"{}\" (id {}) ({} so far)",
                  Scheduler::gate_entry, who, Common::GetCurrentThreadName(), id.str(), count);
    }
}

void RasterizerVulkan::GateOnEngine() {
    if (!render_thread->OnLender() || render_thread->OnRender()) {
        // render_thread=on: neither E nor R shares the scheduler with whichever of the two records now (R playing a
        // packet, or E with R idle); CheckThirdThread accepts the split's front only inside a full-drain interval
        // (PD2-E4-B8), and still counts any other thread (e.g. a syncpoint action's Composite, inventory 7.8).
        if (render_thread->CheckThirdThread()) [[unlikely]] {
            NoteOwnerViolation("a third thread (neither E nor R)");
        }
        return;
    }
    if (!render_thread->CaughtUp()) {
        NoteWaitInsideHalf();
        const TimedWait timed{render_thread_on ? OtherWaitCounter(VideoCommon::RenderView::OtherWait::EngineGate)
                                               : nullptr,
                              &VideoCommon::BackStats::Stamp}; // L4-0
        (void)render_thread->WaitPlayed(render_thread->Posted());
    }
    VideoCommon::RenderThread::ThrowIfFatalHalt();
    // PD2-CARRY (BC1-B1): R is idle here, so E runs what it accepted for R first, whatever R's state was (not from inside
    // E's half, which holds a cache lock the drain's synchronization may need; the pending list waits for the next entry).
    if (render_thread_on && !posted_draws->pending_carried.Empty() && !VideoCommon::RenderThread::CacheLockMark::Held()) {
        DrainCarriedOnEngine();
    }
    // E's own pending buffer commands go first (E records only now, with R idle); not from inside their replay.
    if (buffer_cache.runtime.CommandsPending()) {
        buffer_cache.runtime.FlushPending(VideoCommon::BufferCommands::FlushReason::SchedulerRecord);
    }
}

void RasterizerVulkan::ProgressCap() {
    namespace RV = VideoCommon::RenderView;
    if (render_thread->OnRender()) {
        // R: in a lent body (E parked, nothing posted after it), or in the last posted packet after its replay, every
        // stamp is recorded: the open tick is a cap. Before the replay (PrepareCounter's Finish) it is not (RenderCap).
        if (VideoCommon::RenderThread::RenderCap::MayPublish(
                submit_gate.Preparing(), render_thread->PostedPublished() == render_thread->PlayingNumber())) {
            capped_ticks.Advance(scheduler.CurrentTick());
            return;
        }
    } else if (render_thread->OnLender()) {
        CatchUpRender(VideoCommon::RenderView::CatchUpSite::Other); // publishes the cap unless E prepares a draw
        if (!submit_gate.Preparing()) {
            return;
        }
    } else {
        return; // another thread (a fence, the presentation) waits for the GPU only; it frees nothing E stamped
    }
    // A wait that cannot move the cap (E inside its half, R behind E): it returns once its tick completes, but what it
    // waited for may stay unfreed until the next cap. Counted, logged the first times; never a silent spin.
    if (RV::checks.waits_without_cap.fetch_add(1, std::memory_order_relaxed) < 8) {
        LOG_WARNING(Render_Vulkan, "[RenderThread] a wait for a tick past the cap could not move it (render_thread=on)");
    }
}

void RasterizerVulkan::NoteWaitInsideHalf() {
    if (!VideoCommon::RenderThread::CacheLockMark::Held()) {
        return;
    }
    // PD2-E4-B2 alarm (must be 0): E is about to wait for the render thread holding the buffer or texture cache's mutex
    // (CacheLockMark, kept at every lock site), which the render thread can take (query drain, fences). The waits E's
    // half can reach under its locks are settled before them in TryPostDraw: descriptor room (caught up), index
    // conversion, buffer-backed handle tables and Accurate buffer sync (lent), storage retirements (deferred), the
    // storage scatter (caught up without the lock); packets grow. No known path is left here.
    namespace RV = VideoCommon::RenderView;
    if (RV::checks.e_wait_holding_lock.fetch_add(1, std::memory_order_relaxed) < 8) {
        LOG_ERROR(Render_Vulkan, "[RenderThread] E waited for the render thread holding a cache mutex "
                                 "(render_thread=on): a path TryPostDraw does not check before its locks");
    }
}

void RasterizerVulkan::CatchUpRenderUnlessGuarded() {
    if (render_thread_on) {
        return;
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::Other);
}

void RasterizerVulkan::NoteLend(VideoCommon::RenderView::LendReason reason) {
    namespace RV = VideoCommon::RenderView;
    RV::CheckCounters::Add(RV::checks.lends[static_cast<std::size_t>(reason)], 1);
}

namespace {
// The device ranges of [address, + size), page by page (an unmapped page is skipped: no cache holds it); stops when `visit`
// answers true and answers whether it did.
template <class Visit>
bool ForEachStreamWriteRange(Tegra::MemoryManager& memory, GPUVAddr address, u64 size, Visit&& visit) {
    const GPUVAddr end = address + size;
    for (GPUVAddr page = address & ~GPUVAddr{Core::DEVICE_PAGEMASK}; page < end; page += Core::DEVICE_PAGESIZE) {
        const GPUVAddr from = (std::max)(page, address);
        const u64 length = (std::min)(page + Core::DEVICE_PAGESIZE, end) - from;
        if (const auto device_address = memory.GpuToCpuAddress(from)) {
            if (visit(*device_address, length)) {
                return true;
            }
        }
    }
    return false;
}
} // namespace

RasterizerVulkan::StreamGuardProbe RasterizerVulkan::ProbeStreamWrite(Tegra::MemoryManager& memory, GPUVAddr address,
                                                                      u64 size, std::optional<DAddr> device_range) {
    namespace RP = VideoCommon::RenderPages;
    StreamGuardProbe probe;
    if (size == 0 || !render_thread->OnLender() || render_thread->OnRender() || !HasUnplayedWork()) {
        return probe; // not E, or nothing R could still read before this write (a carried report counts: it registers when played)
    }
    auto& posted = *posted_draws;
    // PD2-E4-B5: a remap made since the last post (any thread) moved pool pages: E marks the new ones first. The mapping
    // generation is read before that and again after the write's page lookup: a remap in between (the alias of the new
    // page already mapped) leaves the marks behind, so E catches R up before writing.
    const u64 generation_before = memory.CommandMapGeneration();
    posted.RefreshPools(memory, render_thread->Posted());
    // PD2-E5-G1: quiet pages hold no shader entry (draw-path-plan.md 20.1); with no entry waiting for removal the pipeline
    // cache is not asked. The map is null with the policy off: the cache is asked, as before.
    VideoCommon::QuietPages* const quiet_pages = VideoCommon::SessionQuietPages();
    const auto shader_hit = [&](DAddr device_address, u64 length) {
        if (!RP::NeedShaderPageCheck(quiet_pages != nullptr && quiet_pages->AllQuiet(device_address, length),
                                     pipeline_cache.HasPendingRemovals())) {
            return false;
        }
        const std::array<std::pair<DAddr, std::size_t>, 1> range{{{device_address, length}}};
        return pipeline_cache.AnyEntryOnPages(range);
    };
    // PD2-E5-B1: a posted counter report's page too (R registers the report when it plays it).
    const auto posted_use = [&](DAddr device_address, u64 length) {
        return posted.marks.AnyPostedUse(device_address, length) || shader_hit(device_address, length);
    };
    // The pages of the write: `visit(device_address, length)` until it answers true; whether it did.
    const auto for_each_range = [&](auto&& visit) {
        if (device_range) {
            // B2-B1: the caller translated a contiguous range; the test looks at exactly the bytes the operation touches.
            probe.contained = true;
            probe.single_page = device_range;
            return visit(*device_range, size);
        }
        if ((address & Core::DEVICE_PAGEMASK) + size <= Core::DEVICE_PAGESIZE) {
            // Contained in one device page (the common stream write): one translation, kept for the stamp.
            probe.contained = true;
            probe.single_page = memory.GpuToCpuAddress(address); // an unmapped page is skipped: no cache holds it
            return probe.single_page.has_value() && visit(*probe.single_page, size);
        }
        return ForEachStreamWriteRange(memory, address, size, visit);
    };
    bool hit = false;
    if (render_marks == VideoCommon::RenderMarks::Mode::Sticky) {
        hit = for_each_range(posted_use);
    } else {
        // docs/critical-path-study.md 10.153 U4: the ledger's answer, over every page of the write (the live image
        // first, then the position, RenderMarks::ReadRange); the kept pools' last uses count as the pages' positions.
        // The parts exist with the render marks (CreateRenderMarks, before the first post).
        namespace RM = VideoCommon::RenderMarks;
        const auto& ledger = VideoCommon::session_page_ledger;
        const VideoCommon::LiveImagePages& live = *ledger.LiveImages();
        const VideoCommon::PendingPositions& pending = *ledger.Pending();
        const VideoCommon::ActiveReportPages* const active = ledger.ActiveReports();
        const bool verify = render_marks == RM::Mode::Verify;
        RM::StreamInputs in;
        in.played = render_thread->Played(); // before the positions: an older reference only waits longer
        in.posted = render_thread->Posted();
        bool sticky = false;
        const auto visit = [&](DAddr device_address, u64 length) {
            if (!in.live_image && !in.shader && !in.active_report) { // until the answer is "everything posted"
                const RM::LedgerRead read = RM::ReadRange(live, pending, device_address, length, in.played);
                in.live_image = read.live_image;
                in.position = (std::max)({in.position, read.position,
                                          posted.pools.PendingUpTo(device_address, length, in.played)});
                // 10.147 U4-B2: a report made and not landed holds its page until its value is in memory; with no
                // active report owner the answer is "active".
                in.active_report = active == nullptr || active->Any(device_address, length);
                if (!in.live_image && !in.active_report) {
                    in.shader = shader_hit(device_address, length);
                }
            }
            if (verify) {
                sticky = sticky || posted_use(device_address, length);
                probe.sticky_target = probe.sticky_target || posted.marks.AnyRenderTarget(device_address, length);
                probe.sticky_image = probe.sticky_image || posted.marks.AnyImage(device_address, length);
                return false; // verify reads every page for both answers
            }
            return in.live_image || in.shader || in.active_report;
        };
        (void)for_each_range(visit);
        const RM::StreamDecision decision = RM::DecideStreamWrite(in);
        if (verify) {
            hit = sticky; // the sticky marks decide
            probe.compared = true;
            probe.ledger_in = in;
            probe.ledger = decision;
        } else {
            hit = decision.wait != RM::Wait::None;
            probe.wait_up_to = decision.up_to;
        }
    }
    if (!RP::GuardStable(generation_before, memory.CommandMapGeneration())) [[unlikely]] {
        probe.answer = StreamGuardAnswer::Remapped;
    } else {
        probe.answer = hit ? StreamGuardAnswer::PostedUse : StreamGuardAnswer::RunAhead;
        if (hit && probe.wait_up_to == 0) {
            probe.wait_up_to = render_thread->Posted(); // the sticky answer (and verify's): everything posted
        }
    }
    return probe;
}

void RasterizerVulkan::CompareRenderMarks(Tegra::MemoryManager& memory, GPUVAddr address, u64 size,
                                          const StreamGuardProbe& probe, bool sticky_waited) {
    namespace RM = VideoCommon::RenderMarks;
    if (!probe.compared) {
        return;
    }
    auto& c = RM::counters;
    c.compared.fetch_add(1, std::memory_order_relaxed);
    const RM::Comparison comparison =
        RM::Compare(sticky_waited, probe.sticky_target, probe.sticky_image, probe.ledger_in, probe.ledger);
    if (comparison.disagree) {
        const std::uint64_t total = c.disagree.fetch_add(1, std::memory_order_relaxed) + 1;
        if (total <= 8 || std::has_single_bit(total)) {
            LOG_ERROR(Render_Vulkan,
                      "[RenderMarks] verify disagree: the ledger waits (live {}, position {}, active report {}, shader "
                      "{}; played {}) where no sticky mark holds the write at {:#x} ({} bytes); {} so far",
                      probe.ledger_in.live_image, probe.ledger_in.position, probe.ledger_in.active_report,
                      probe.ledger_in.shader, probe.ledger_in.played, address, size, total);
        }
        return;
    }
    if (comparison.stricter) {
        c.stricter[static_cast<std::size_t>(comparison.stricter_reason)].fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (!comparison.freed) {
        return;
    }
    c.freed[static_cast<std::size_t>(comparison.reason)].fetch_add(1, std::memory_order_relaxed);
    // 10.142 U3-B2: the sticky wait let R play every packet the ledger would not have waited for; an image R registered
    // over the write's pages for one of them would have taken this write's bytes under the ledger.
    const VideoCommon::PendingPositions* const registrations = VideoCommon::session_page_ledger.RegistrationShadow();
    if (registrations == nullptr) {
        return;
    }
    const auto shadow = [&](DAddr device_address, u64 length) {
        return RM::ShadowReadAhead(*registrations, device_address, length, probe.ledger);
    };
    const bool read_ahead = probe.contained ? probe.single_page.has_value() && shadow(*probe.single_page, size)
                                            : ForEachStreamWriteRange(memory, address, size, shadow);
    if (read_ahead) {
        const std::uint64_t total = c.shadow_read_ahead.fetch_add(1, std::memory_order_relaxed) + 1;
        if (total <= 8 || std::has_single_bit(total)) {
            LOG_WARNING(Render_Vulkan,
                        "[RenderMarks] verify shadow_read_ahead: an image was registered over {:#x} ({} bytes) for a "
                        "packet after {} that the ledger would not have waited for (reason {}); {} so far",
                        address, size, probe.ledger.up_to, static_cast<int>(comparison.reason), total);
        }
    }
}

void RasterizerVulkan::CompareConsumer(VideoCommon::RenderMarks::Consumer consumer, bool sticky_free, bool ledger_free) {
    namespace RM = VideoCommon::RenderMarks;
    auto& c = RM::counters;
    const auto index = static_cast<std::size_t>(consumer);
    c.consumer_compared[index].fetch_add(1, std::memory_order_relaxed);
    const RM::ConsumerComparison comparison = RM::CompareConsumer(sticky_free, ledger_free);
    if (comparison.freed) {
        c.consumer_freed[index].fetch_add(1, std::memory_order_relaxed);
    }
    if (!comparison.disagree) {
        return;
    }
    const std::uint64_t total = c.consumer_disagree[index].fetch_add(1, std::memory_order_relaxed) + 1;
    if (total <= 8 || std::has_single_bit(total)) {
        static constexpr const char* names[] = {"exact flush", "payload on engine", "macro read"};
        LOG_ERROR(Render_Vulkan,
                  "[RenderMarks] verify disagree ({}): the ledger catches R up where the sticky marks go on "
                  "(docs/critical-path-study.md 10.163); {} so far",
                  names[index], total);
    }
}

void RasterizerVulkan::StampStreamWrite(Tegra::MemoryManager& memory, GPUVAddr address, u64 size,
                                        const StreamGuardProbe& probe, std::uint64_t first_after) {
    auto& marks = posted_draws->marks;
    if (probe.contained) {
        if (probe.single_page) {
            marks.StampWrite(*probe.single_page, size, first_after);
        }
        return;
    }
    (void)ForEachStreamWriteRange(memory, address, size, [&](DAddr device_address, u64 length) {
        marks.StampWrite(device_address, length, first_after);
        return false;
    });
}

void RasterizerVulkan::GuardStreamWrite(Tegra::MemoryManager& memory, GPUVAddr address, u64 size,
                                        std::optional<DAddr> device_range) {
    namespace RP = VideoCommon::RenderPages;
    // Ultra-fast 1-slot cache for back-to-back single-page clean stream writes (e.g. ProcessCBMultiData)
    // when render_marks is Sticky: same page, same posted packet, same map generation, no pending shader removals.
    if (device_range && size != 0 && render_marks == VideoCommon::RenderMarks::Mode::Sticky &&
        render_thread->OnLender() && !render_thread->OnRender() && HasUnplayedWork()) [[likely]] {
        const DAddr dev = *device_range;
        if ((dev & Core::DEVICE_PAGEMASK) + size <= Core::DEVICE_PAGESIZE) [[likely]] {
            auto& cache = posted_draws->clean_stream_cache;
            const DAddr page = dev >> Core::DEVICE_PAGEBITS;
            const u64 posted_now = render_thread->Posted();
            const u64 gen_now = memory.CommandMapGeneration();
            if (cache.device_page == page && cache.posted_num == posted_now &&
                cache.map_gen == gen_now && cache.memory == &memory &&
                !pipeline_cache.HasPendingRemovals()) {
                // Re-verify map generation after check? No mapping lookup was done; StampWrite for
                // (page, posted_now + 1) already ran when this page populated `cache`.
                if (++cache.run_ahead_batch >= 64) [[unlikely]] {
                    RP::counters.run_ahead_writes.fetch_add(cache.run_ahead_batch, std::memory_order_relaxed);
                    cache.run_ahead_batch = 0;
                }
                return;
            }
        }
    }
    // The test is ProbeStreamWrite's (docs/critical-path-study.md 10.133 B2 asks it too, for a DMA buffer operation); what
    // follows from each answer is the guard's.
    const StreamGuardProbe probe = ProbeStreamWrite(memory, address, size, device_range);
    if (probe.answer == StreamGuardAnswer::Idle) {
        return;
    }
    auto& posted = *posted_draws;
    if (posted.clean_stream_cache.run_ahead_batch != 0) {
        RP::counters.run_ahead_writes.fetch_add(posted.clean_stream_cache.run_ahead_batch,
                                                std::memory_order_relaxed);
        posted.clean_stream_cache.run_ahead_batch = 0;
    }
    if (probe.answer == StreamGuardAnswer::Remapped) [[unlikely]] {
        posted.clean_stream_cache.device_page = ~DAddr{0};
        VideoCommon::RenderView::CheckCounters::Add(VideoCommon::RenderView::checks.guard_remap_retries, 1);
        NoteWaitInsideHalf();
        const TimedWait timed{OtherWaitCounter(VideoCommon::RenderView::OtherWait::StreamGuard),
                              &VideoCommon::BackStats::Stamp}; // L4-0
        (void)render_thread->WaitPlayed(render_thread->Posted());
        VideoCommon::RenderThread::ThrowIfFatalHalt();
        if (!posted.pending_carried.Empty()) { // PD2-E5-B1 (PD2-CARRY): the carried reports register before the write lands
            DrainCarriedOnEngine();
        }
        return;
    }
    namespace RM = VideoCommon::RenderMarks;
    if (probe.answer == StreamGuardAnswer::PostedUse) {
        posted.clean_stream_cache.device_page = ~DAddr{0};
        // A page R may still read for an earlier draw (an image, a shader, a pool, a counter report it registers): R plays
        // everything first, or (render_marks=ledger, 10.153 U4) up to the newest packet that uses the pages.
        NoteWaitInsideHalf();
        // Only E posts, so Posted() here is the one of the test.
        const bool all = probe.wait_up_to >= render_thread->Posted();
        RP::counters.guard_catch_ups.fetch_add(1, std::memory_order_relaxed);
        if (render_marks == RM::Mode::Ledger) {
            (all ? RM::counters.waits_all : RM::counters.waits_up_to).fetch_add(1, std::memory_order_relaxed);
        }
        {
            const TimedWait timed{OtherWaitCounter(VideoCommon::RenderView::OtherWait::StreamGuard),
                                  &VideoCommon::BackStats::Stamp}; // L4-0
            (void)render_thread->WaitPlayed(probe.wait_up_to);
        }
        VideoCommon::RenderThread::ThrowIfFatalHalt();
        if (!all) {
            // Up to a position: R still has packets that use none of these pages (an image they create would read
            // this write: the declared read_ahead leftover, stamped as a write ahead of R). Nothing carried is on them:
            // a carried report raises its page to Posted() + 1, which waits for everything.
            RP::counters.run_ahead_writes.fetch_add(1, std::memory_order_relaxed);
            StampStreamWrite(memory, address, size, probe, render_thread->Posted() + 1);
            return;
        }
        if (!posted.pending_carried.Empty()) { // PD2-CARRY: the carried reports register before the write lands
            DrainCarriedOnEngine();
        }
        CompareRenderMarks(memory, address, size, probe, true); // verify: R played everything; the shadow is complete
        return;
    }
    if (render_marks == RM::Mode::Ledger) {
        RM::counters.runs_ahead.fetch_add(1, std::memory_order_relaxed);
    }
    CompareRenderMarks(memory, address, size, probe, false);
    RP::counters.run_ahead_writes.fetch_add(1, std::memory_order_relaxed);
    // Only E posts, so Posted() here is the one before the test.
    const u64 posted_now = render_thread->Posted();
    StampStreamWrite(memory, address, size, probe, posted_now + 1);
    if (probe.contained && probe.single_page && render_marks == RM::Mode::Sticky &&
        ((*probe.single_page & Core::DEVICE_PAGEMASK) + size <= Core::DEVICE_PAGESIZE)) {
        auto& cache = posted.clean_stream_cache;
        cache.memory = &memory;
        cache.device_page = *probe.single_page >> Core::DEVICE_PAGEBITS;
        cache.posted_num = posted_now;
        cache.map_gen = memory.CommandMapGeneration();
    }
}

void RasterizerVulkan::TakeNativeFailures() {
    if (native_failures.load(std::memory_order_relaxed) != 0 && native_failures.exchange(0, std::memory_order_acquire) != 0 &&
        maxwell3d != nullptr) [[unlikely]] {
        maxwell3d->GetNativeMacroEngine().native_execution_failed = true;
    }
}

bool RasterizerVulkan::TryPostDraw(bool is_indexed, u32 instance_count, std::optional<DrawLookup>& lookup,
                                   std::optional<CarriedIndirectArgs> carried_indirect) {
    VideoCommon::RenderThread::ThrowIfFatalHalt();
    namespace RV = VideoCommon::RenderView;
    namespace BackStats = VideoCommon::BackStats;
    TakeNativeFailures();
    // PD2-E4-B1: the statistics report closes its window on E, the owner of the plain counters it takes (the buffer
    // commands' Stats); the render thread never reports while E runs (a lent draw reports with E parked).
    BackStats::MaybeReport(&QueryVideoMemoryOf, &gpu);
    if (BackStats::SpanProbes()) {
        // L4-0 (32.49, 32.53): the spans of a posted draw start here (the time since the last one is other busy), and
        // the post entry span ends at Configure.
        BackStats::draw_thread.last = BackStats::Stamp();
    }
    Scheduler::MarkCappedThread(); // PD2-E4-B3: E's waits past the cap catch the render thread up
    auto& v = *render_view;
    auto& posted = *posted_draws;
    RV::DrawFacts facts;
    facts.posting = true;
    facts.view_seeded = v.engine != nullptr && maxwell3d != nullptr;
    // What reads E's state from the draw body, or a statistic that reaches the buffer cache from the texture side.
    facts.diagnostic = diag_skip != VideoCommon::DiagSkip::Mode::Off ||
                       VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed) || BackStats::SidesProbes() ||
                       VideoCommon::CompactTextureStats::Enabled() ||
                       BackStats::Probes(VideoCommon::BackStatsSelection::Group::Descriptors,
                                         VideoCommon::BackStatsSelection::Level::Full) ||
                       BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures,
                                         VideoCommon::BackStatsSelection::Level::Full);
    facts.pipeline_ready = true; // asked below, after the lookup
    bool raw_index_conversion = false;
    if (facts.view_seeded) {
        const auto& draw_state = maxwell3d->draw_manager.draw_state;
        facts.inline_index = !draw_state.inline_index_draw_indexes.empty();
        facts.condition = !maxwell3d->ShouldExecute() || maxwell3d->HostConditionalRendering();
        facts.transform_feedback = maxwell3d->regs.transform_feedback_enabled != 0;
        // PD2-E4-B1: the buffer side would run a compute pass (quad index conversion, the quad table, 8-bit indices the
        // device cannot read), whose descriptor queue, descriptor pool and scheduler the render thread uses too.
        const bool quads = draw_state.topology == Maxwell::PrimitiveTopology::Quads ||
                           draw_state.topology == Maxwell::PrimitiveTopology::QuadStrip;
        const bool byte_indices = is_indexed && draw_state.index_buffer.format == Maxwell::IndexFormat::UnsignedByte &&
                                  !device.IsExtIndexTypeUint8Supported();
        raw_index_conversion = quads || byte_indices;
    }
    // PD2-E4-B2: with Accurate fences FindBuffer waits for each existing buffer's last write (SynchronizeBufferWrites)
    // under the buffer cache's mutex; past the cap that wait would catch R up, which may need the mutex. Lent before the
    // half, with the same setting FindBuffer reads.
    facts.buffer_sync = Settings::IsGPUFenceBehaviorAccurate();
    if (const RV::LendReason reason = RV::ClassifyTwoStage(facts, raw_index_conversion, false); reason != RV::LendReason::Posted) {
        NoteLend(reason);
        return false;
    }
    // The slot of the next packet must be free before E writes into it.
    const std::uint64_t number = render_thread->Posted() + 1;
    if (number > posted.slots.size()) {
        NoteWaitInsideHalf();
        const TimedWait timed{OtherWaitCounter(RV::OtherWait::DrawSlot), &BackStats::Stamp}; // L4-0
        if (const std::uint64_t slept = render_thread->WaitPlayedSlept(number - posted.slots.size()); slept != 0) {
            RV::CheckCounters::Add(RV::checks.slot_wait_sleep_ticks, slept); // PD2-E5-D1
        }
        VideoCommon::RenderThread::ThrowIfFatalHalt();
    }
    PostedSlot& slot = posted.slots[(number - 1) % posted.slots.size()];
    const bool stage_tables = Core::Policy::Session().handle_table_read == Core::Policy::HandleTableRead::Staged;
    const auto release_staged = [&]() {
        if (stage_tables && slot.cold && slot.cold->handle_tables.bytes != 0) [[unlikely]] {
            ReleaseStagedHandleTables(slot);
        }
    };
    // E's part of PrepareDraw: the stream's invalidations, then the lookup. A shader removal may destroy a pipeline an
    // unplayed packet holds: R plays everything first.
    if (pipeline_cache.HasPendingRemovals()) {
        CatchUpRender(VideoCommon::RenderView::CatchUpSite::Other);
    }
    gpu_memory->FlushCaching();
    const u64 lookup_invalidation_gen = pipeline_cache.InvalidationGeneration();
    const u64 lookup_map_gen = gpu_memory->CommandMapGeneration();
    const u64 lookup_view_epoch = maxwell3d->ViewEpoch();
    const bool lookup_squashed_blend = Settings::values.use_squashed_iterated_blend;
    GraphicsPipeline* pipeline = pipeline_cache.CurrentGraphicsPipeline();
    GraphicsPipeline* occl_prepass = nullptr;
    if (pipeline != nullptr && pipeline->IsBuilt()) {
        pipeline = pipeline_cache.OcclLeanPipeline(pipeline, maxwell3d->regs, &occl_prepass);
    }
    const auto store_lookup = [&]() {
        lookup.emplace(DrawLookup{.pipeline = pipeline,
                                   .occl_prepass = occl_prepass,
                                   .invalidation_generation = lookup_invalidation_gen,
                                   .map_generation = lookup_map_gen,
                                   .view_epoch = lookup_view_epoch,
                                   .squashed_blend = lookup_squashed_blend});
    };
    facts.pipeline_ready = pipeline != nullptr && pipeline->IsBuilt();
    if (facts.pipeline_ready) {
        facts.mesh = pipeline->IsMeshPipeline();
        facts.texel_buffers = pipeline->HasTexelBuffers() || !pipeline->UsesSplitBody();
        // E4e: before BeginPrepare and with no cache lock held (CaptureHandles takes the buffer cache's for its lookups).
        BackStats::Mark(BackStats::PostEntry);
        const RV::LendReason capture = pipeline->CaptureHandles(
            *maxwell3d, *gpu_memory, slot.capture, !skip_capture_index_words,
            (stage_tables && pipeline->HasBufferTextureSource()) ? &slot.Cold().handle_tables : nullptr);
        BackStats::Mark(BackStats::CaptureHandles); // docs/critical-path-study.md 10.95 item 5
        facts.handle_tables = capture == RV::LendReason::HandleTables;
        facts.handle_table_gpu_modified = capture == RV::LendReason::HandleTableGpuModified;
        if (!facts.mesh && !is_indexed && maxwell3d->GetNativeMacroEngine().native_turing && pipeline_cache.IsIndirectResetShader()) {
            facts.kind = RV::DrawKind::Indirect; // TryNx2IndirectReset reads guest memory in place of the draw
        }
    }
    if (const RV::LendReason reason = RV::ClassifyTwoStage(facts, raw_index_conversion, true); reason != RV::LendReason::Posted) {
        store_lookup();
        release_staged();
        if (raw_index_conversion && facts.pipeline_ready && !facts.mesh && BackStats::Enabled()) {
            RV::CheckCounters::Add(RV::checks.vertex_lent_after_index_lookup, 1);
        }
        NoteLend(reason);
        return false;
    }
    VideoCommon::MeshDraw::Launch mesh_launch{};
    if (facts.mesh && !carried_indirect) {
        mesh_launch = MeshLaunchOf(maxwell3d->draw_manager.draw_state, is_indexed);
        if (const auto reason = RV::CheckPostedMesh(device.MeshLimits(), pipeline->HasTaskProgram(), mesh_launch);
            reason != RV::LendReason::Posted) {
            store_lookup();
            release_staged();
            NoteLend(reason);
            return false;
        }
    }
    if (BackStats::Enabled()) {
        RV::CheckCounters::AddSingleWriter(RV::checks.handle_words, slot.capture.Size());
    }
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Work, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium D4 line (3.38)
        NoteOcclLeanCandidate(*pipeline); // PD2-E5-D1: a posted draw is counted here, by E
    }
    // PD2-E4-B2: E's half holds the buffer cache's mutex and must not wait for the render thread inside it. The descriptor
    // queue's slice overflow is the one wait in it that is known in advance: R is caught up before the half instead
    // (no lock held), and the overflow then finds nothing to wait for.
    if (!guest_descriptor_queue.Fits(pipeline->NumDescriptorEntries())) [[unlikely]] {
        RV::CheckCounters::Add(RV::checks.room_catch_ups, 1);
        CatchUpRender(VideoCommon::RenderView::CatchUpSite::DescriptorRoom);
    }
    // PD2-E5-B3/B4': R's PrepareCounter for this draw must find room: with a full ring it would drain (a fence and the
    // buffer cache's mutex, with E running), with a full tail it would seal and spend a packet a report reserved. Reserved
    // here, after the last wait that refreshes the budget and before anything is written, so a refusal costs nothing.
    // docs/critical-path-study.md 10.37.2 item 1 and 10.40 (e2_samples_budget not off): only a draw whose zpass counter is
    // on in E's view is charged; the decision rides in the slot and R prepares by it (PlayDraw), never by its own view.
    const bool zpass_charged = VideoCommon::E2SamplesBudget::ChargesSamples(
        e2_samples_budget, maxwell3d->regs.zpass_pixel_count_enable != 0);
    if (zpass_charged && !samples_budget.TryReserveDraw(!HasUnplayedWork(),
                                                        query_cache_runtime.UnbudgetedLedgerMutations(),
                                                        SamplesPressureSource())) {
        store_lookup();
        release_staged();
        RV::CheckCounters::Add(RV::checks.samples_budget_refused, 1);
        return false; // lent: the caller catches R up, which refreshes the budget
    }
    if (!zpass_charged && VideoCommon::BackStats::Enabled()) {
        VideoCommon::E2SamplesBudget::Counters::AddSingleWriter(
            VideoCommon::E2SamplesBudget::counters.uncharged_draws, 1);
    }
    v.synced_at_catchup = false; // PD2-SYNC-DIRTY: the packet carries the view's next move
    // PD2-E4-B3: a caught-up moment before E stamps for this draw (R played every packet, E not preparing yet): the cap
    // moves to the open tick. The first one arms the cap: until then completion is the device's (startup).
    if (render_thread->CaughtUp()) {
        capped_ticks.Arm(scheduler.CurrentTick());
    }
    // PD2-E4-B3: from here to the post E stamps ticks (staging, buffers) for this draw: no submission meanwhile.
    submit_gate.BeginPrepare();
    struct PrepareScope {
        VideoCommon::RenderThread::SubmitGate& gate;
        bool open{true};
        void End() {
            if (std::exchange(open, false)) {
                gate.EndPrepare();
            }
        }
        ~PrepareScope() {
            End();
        }
    } prepare{submit_gate};
    slot.kind = RV::PacketKind::Draw;
    slot.rasterizer = this;
    slot.pipeline = pipeline;
    slot.occl_prepass = (!facts.mesh && !carried_indirect) ? occl_prepass : nullptr;
    slot.number = number;
    slot.zpass_charged = zpass_charged;
    // PD2-E4-B4: the slot's previous commands go; R replays only what this packet's half detached.
    slot.cont.commands.Begin(number);
    slot.cont.retained_wfi_joins.clear();
    slot.cont.number = number;
    slot.cont.replayed = false;
    slot.cont.descriptor_data = nullptr;
    slot.cont.draw_start = nullptr;
    slot.is_indexed = is_indexed;
    slot.is_mesh = facts.mesh;
    slot.mesh_groups = mesh_launch.groups;
    slot.carried_indirect_buffer = carried_indirect ? carried_indirect->buffer : VK_NULL_HANDLE;
    slot.carried_indirect_offset = carried_indirect ? carried_indirect->offset : 0;
    if (!slot.is_mesh && !carried_indirect) {
        slot.params = MakeDrawParams(maxwell3d->draw_manager.draw_state, instance_count, is_indexed);
    }
    slot.configured = false;
    bool scatter = false; ///< E's half wrote grouped storage that R must copy back after the draw
    {
        // E's half of the draw: the buffer side, its descriptor ranges, its commands detached into the slot.
        BackStats::Mark(BackStats::PostEntry);
        std::scoped_lock lock{buffer_cache.mutex};
        BackStats::Mark(BackStats::LockWait); // docs/critical-path-study.md 10.95 item 5
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        if (slot.cold && slot.cold->handle_tables.bytes != 0) [[unlikely]] {
            slot.handle_table_slice =
                buffer_cache.runtime.DownloadStagingBuffer(slot.cold->handle_tables.bytes, /*deferred=*/true);
        }
        buffer_cache.runtime.BeginStorageBatch(maxwell3d->GetNativeMacroEngine().native_turing);
        pipeline->SetEngine(maxwell3d, gpu_memory);
        RenderHalves::phase = RenderHalves::Phase::EHalf;
        RenderHalves::continuation = &slot.cont;
        VideoCommon::RenderPages::preparing_packet = number;
        buffer_cache.runtime.SetDeferRetireWaits(true); // PD2-E4-B3: nothing in the half waits for a tick
        BackStats::Mark(BackStats::PostEntry); // L4-0
        try {
            slot.configured = pipeline->Configure(is_indexed);
        } catch (const Shader::Exception& exception) {
            VideoCommon::NoteHealth(VideoCommon::HealthSign::DrawException);
            static std::atomic<u64> failures{};
            if (const u64 count = ++failures; count <= 8 || std::has_single_bit(count)) {
                LOG_ERROR(Render_Vulkan, "Graphics descriptor binding failed on E's half of a posted draw: {} ({} so far)",
                          exception.what(), count);
            }
        } catch (...) {
            VideoCommon::RenderPages::preparing_packet = 0;
            RenderHalves::phase = RenderHalves::Phase::Whole;
            RenderHalves::continuation = nullptr;
            buffer_cache.runtime.SetDeferRetireWaits(false);
            release_staged();
            throw;
        }
        VideoCommon::RenderPages::preparing_packet = 0;
        RenderHalves::phase = RenderHalves::Phase::Whole;
        RenderHalves::continuation = nullptr;
        buffer_cache.runtime.SetDeferRetireWaits(false);
        // The batch is final here (only this half adds to it, under this lock). Without a scatter, clearing it records
        // nothing and needs no wait for R, so it happens now instead of in a second lock after the post.
        scatter = buffer_cache.runtime.HasStorageScatter();
        if (!scatter) {
            buffer_cache.runtime.FlushStorageWrites(); // clears the batch; records nothing
        }
    }
    if (macro_query_reads_stale || exact_query_flush != ExactQueryFlushMode::Off || posted.ledger_marks) {
        posted.NoteRenderTargets(*gpu_memory, *maxwell3d, slot.number); // PD2-E5-M1: the targets this draw writes
    }
    if (posted.track_pending_targets && slot.configured) {
        if (pipeline->HasWrittenImages()) {
            posted.pending_target_exclusions.RecordWildcard(slot.number);
        } else {
            posted.RecordPendingRenderTargets(*gpu_memory, maxwell3d->regs, slot.number);
        }
    }
    v.Fill(slot.update, *maxwell3d);
    // The shared flags (FlagOwner::Both): this draw's pipeline lookup (CurrentGraphicsPipeline above), E's only reader of
    // them, read them and the packet carries them to R, so E's copy is consumed. Nothing else on E clears VertexInput
    // with dynamic vertex input, VertexBinding* at all, or Blending with dynamic blending (only R's view did): every
    // packet raised them on R again and no catch-up skipped the view sync (docs/critical-path-study.md 10.118).
    maxwell3d->dirty.flags &= ~v.both_bits;
    posted.NotePools(*gpu_memory, maxwell3d->regs, slot.number);
    // PD2-CARRY: past every early return, the pending resets and reports ride in this packet (R plays them first).
    const bool took_carried = !posted.pending_carried.Empty();
    if (took_carried) {
        posted.pending_carried.TakeAll(slot.carried);
        if (BackStats::Enabled()) {
            RV::CheckCounters::AddSingleWriter(RV::checks.carried_in_draws, slot.carried.Size());
        }
    } else {
        slot.carried.Clear();
    }
    (void)render_thread->Post(&RasterizerVulkan::PlayPosted, &slot);
    if (took_carried) {
        // After the post: the split's front, seeing the flag down, then waits for the packet (WaitRenderAtFrontDrain).
        posted.has_pending_carried.store(false, std::memory_order_release);
    }
    prepare.End(); // the packet is known to R: a submission now waits for it (MaybeSubmitAfterPlay)
    if (facts.mesh) {
        NoteMeshLaunch(mesh_launch, instance_count);
        if (raw_index_conversion && BackStats::Enabled()) {
            RV::CheckCounters::Add(RV::checks.mesh_posted_after_index_lookup, 1);
        }
    }
    if (BackStats::Enabled()) {
        RV::CheckCounters::AddSingleWriter(RV::checks.posted, 1);
    }
    // After the draw on R: the scatter of written storage records into the scheduler, after this packet's draw. PD2-E4-B2:
    // the wait for the render thread it needs happens with no cache lock held (a catch-up first), never under the lock.
    if (scatter) {
        RV::CheckCounters::Add(RV::checks.scatter_catch_ups, 1);
        CatchUpRender(VideoCommon::RenderView::CatchUpSite::StorageScatter);
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark;
        buffer_cache.runtime.FlushStorageWrites();
    }
    // The sync requests a draw serves (PD2-E4-B2): on E, holding no lock; what they reach of the render thread's catches
    // it up first.
    gpu.TickWork();
    return true;
}

void RasterizerVulkan::MaybeSubmitAfterPlay(std::uint64_t number, bool force_flush) {
    buffer_cache.RecordPacketTick(number, scheduler.CurrentTick());
    if (force_flush) {
        pending_early_flush = true;
    }
    // Mid-stream non-capping GPU submission (SB3 rule 4): when E stays ahead of R for hundreds of draws
    // (e.g. between GPU-written list cuts), flush recorded work to the GPU without publishing capped_ticks
    // so E's stamped ticks stay protected while the GPU renders in parallel instead of stalling at Finish().
    static const u32 mid_flush_cap = [] {
        const char* const value = std::getenv("EDEN_MID_FLUSH_DRAWS");
        if (value != nullptr) {
            const unsigned long parsed = std::strtoul(value, nullptr, 10);
            LOG_INFO(Render_Vulkan, "[MidStreamFlush] EDEN_MID_FLUSH_DRAWS={}", parsed);
            return static_cast<u32>(parsed);
        }
        return 384U;
    }();
    const auto note_held_and_maybe_flush = [&]() {
        if (VideoCommon::BackStats::Enabled()) {
            VideoCommon::RenderView::CheckCounters::AddSingleWriter(VideoCommon::RenderView::checks.flushes_held, 1);
        }
        ++draw_counter;
        if (mid_flush_cap != 0 && draw_counter >= 128U) [[unlikely]] {
            const bool is_native = maxwell3d != nullptr && maxwell3d->GetNativeMacroEngine().native_turing;
            if (is_native && (draw_counter >= mid_flush_cap || !scheduler.IsRenderPassActive())) {
                draw_counter = 0;
                scheduler.Flush();
            }
        }
    };
    // Fast-reject before touching SubmitGate when E already posted a later packet (monotone: once > number, never == number).
    if (render_thread->PostedPublished() != number) [[likely]] {
        note_held_and_maybe_flush();
        return;
    }
    // Only with nothing posted after this packet (their stamped ticks would complete before their commands are recorded)
    // and E not preparing one (the gate); otherwise held, counted, and a later packet or a catch-up entry submits.
    if (!submit_gate.TryBeginSubmit()) {
        note_held_and_maybe_flush();
        return;
    }
    if (render_thread->PostedPublished() == number) {
        // PD2-E4-B3: caught up with E not preparing: the cap moves to the open tick, which holds this packet's commands.
        capped_ticks.Publish(scheduler.CurrentTick());
        if (pending_early_flush) {
            pending_early_flush = false;
            draw_counter = 0;
            scheduler.Flush();
        } else {
            FlushWork();
        }
    } else {
        note_held_and_maybe_flush();
    }
    submit_gate.EndSubmit();
}

void RasterizerVulkan::PlayPosted(void* slot) {
    PostedSlot& posted_slot = *static_cast<PostedSlot*>(slot);
    if (posted_slot.kind == VideoCommon::RenderView::PacketKind::Draw) {
        DiagDelaySpin(DiagDelayRenderUs());
        posted_slot.rasterizer->PlayDraw(posted_slot);
    } else if (posted_slot.kind == VideoCommon::RenderView::PacketKind::Dispatch) {
        DiagDelaySpin(DiagDelayRenderUs());
        posted_slot.rasterizer->PlayDispatch(posted_slot);
    } else {
        posted_slot.rasterizer->PlayOutsideDraw(posted_slot);
    }
}

RasterizerVulkan::PostedSlot* RasterizerVulkan::BeginPostedPacket() {
    VideoCommon::RenderThread::ThrowIfFatalHalt();
    // Only E posts, with R's view attached (a channel bound): elsewhere the caller catches R up as before.
    if (!render_thread->OnLender() || render_thread->OnRender() || render_view->engine == nullptr ||
        maxwell3d == nullptr) {
        return nullptr;
    }
    Scheduler::MarkCappedThread(); // PD2-E4-B3: E's waits past the cap catch the render thread up
    // BC1-D9: a packet that does not go through a TryReserve (a fragment barrier, an End) still sees the ledger mutations the
    // budget did not pay for (one u64 comparison), so a refresh asked by a catch-up is not lost behind it.
    samples_budget.RefreshIfNeeded(!HasUnplayedWork(), query_cache_runtime.UnbudgetedLedgerMutations(),
                                   SamplesPressureSource());
    auto& posted = *posted_draws;
    const std::uint64_t number = render_thread->Posted() + 1;
    if (number > posted.slots.size()) {
        NoteWaitInsideHalf();
        const TimedWait timed{OtherWaitCounter(VideoCommon::RenderView::OtherWait::PacketSlot),
                              &VideoCommon::BackStats::Stamp}; // L4-0
        if (const std::uint64_t slept = render_thread->WaitPlayedSlept(number - posted.slots.size()); slept != 0) {
            VideoCommon::RenderView::CheckCounters::Add(VideoCommon::RenderView::checks.slot_wait_sleep_ticks, slept);
        }
        VideoCommon::RenderThread::ThrowIfFatalHalt();
    }
    PostedSlot& slot = posted.slots[(number - 1) % posted.slots.size()];
    slot.rasterizer = this;
    slot.number = number;
    slot.pipeline = nullptr;
    // PD2-E4-B4: the slot's previous commands go; a packet outside draws replays none.
    slot.cont.commands.Begin(number);
    slot.cont.retained_wfi_joins.clear();
    slot.cont.number = number;
    slot.cont.replayed = false;
    slot.configured = false;
    return &slot;
}

void RasterizerVulkan::EndPostedPacket(PostedSlot& slot) {
    // PD2-E4-B3: as before a draw's half: a caught-up moment moves the cap to the open tick (the first arms it). E stamps
    // nothing for these packets, so no prepare gate is opened.
    if (render_thread->CaughtUp()) {
        capped_ticks.Arm(scheduler.CurrentTick());
    }
    // What E wrote since the last packet reaches R's view first, in stream order.
    render_view->synced_at_catchup = false; // PD2-SYNC-DIRTY
    render_view->Fill(slot.update, *maxwell3d);
    // PD2-CARRY: the pending resets and reports ride in this packet (R plays them first).
    namespace RV = VideoCommon::RenderView;
    auto& posted = *posted_draws;
    const bool took_carried = !posted.pending_carried.Empty();
    if (took_carried) {
        posted.pending_carried.TakeAll(slot.carried);
        RV::CheckCounters::Add(slot.kind == RV::PacketKind::Clear ? RV::checks.carried_in_clears
                                                                  : RV::checks.carried_in_other,
                               slot.carried.Size());
    } else {
        slot.carried.Clear();
    }
    (void)render_thread->Post(&RasterizerVulkan::PlayPosted, &slot);
    if (took_carried) {
        posted.has_pending_carried.store(false, std::memory_order_release); // after the post (see TryPostDraw)
    }
}

bool RasterizerVulkan::CanPostPacket() const noexcept {
    return render_thread->OnLender() && !render_thread->OnRender() && render_view->engine != nullptr &&
           maxwell3d != nullptr;
}

bool RasterizerVulkan::HasUnplayedWork() const noexcept {
    return !render_thread->CaughtUp() || (posted_draws && !posted_draws->pending_carried.Empty());
}

bool RasterizerVulkan::CarryOp(const VideoCommon::RenderView::CarriedOp& op) {
    namespace RV = VideoCommon::RenderView;
    auto& posted = *posted_draws;
    if (posted.pending_carried.Full()) {
        // Eight are waiting: they leave as a packet of their own (the one case a carried operation costs a packet).
        (void)FlushPendingCarriedAsPacket(VideoCommon::RenderThread::CarriedFlush::Full);
    }
    const bool was_empty = posted.pending_carried.Empty();
    const bool pushed = posted.pending_carried.TryPush(op);
    if (!pushed) [[unlikely]] {
        // CanPostPacket held when the operation was accepted and a flush always empties the list: unreachable. Run it on
        // E rather than lose it (R caught up first), and say so.
        static std::atomic<u64> seen{};
        if (const u64 count = seen.fetch_add(1, std::memory_order_relaxed) + 1; count <= 8 || std::has_single_bit(count)) {
            LOG_ERROR(Render_Vulkan, "[RenderThread] a carried counter operation found the pending list full after a flush ({} so far)",
                      count);
        }
        (void)render_thread->WaitPlayed(render_thread->Posted());
        VideoCommon::RenderThread::ThrowIfFatalHalt();
        VideoCommon::RenderThread::PublishHaltOnFailure([&] { RunCarried(op); });
        return false;
    }
    if (was_empty) {
        posted.has_pending_carried.store(true, std::memory_order_release);
    }
    return true;
}

void RasterizerVulkan::NoteReportCoverage(DAddr address, u64 bytes) {
    namespace RM = VideoCommon::RenderMarks;
    const VideoCommon::PendingPositions* const pending = VideoCommon::session_page_ledger.Pending();
    const std::uint64_t packet = VideoCommon::RenderPages::playing_packet;
    if (pending == nullptr || RM::ReportCovered(*pending, address, bytes, packet)) {
        return;
    }
    const std::uint64_t total = RM::counters.uncovered.fetch_add(1, std::memory_order_relaxed) + 1;
    if (total <= 8 || std::has_single_bit(total)) {
        LOG_ERROR(Render_Vulkan,
                  "[RenderMarks] verify uncovered: R runs a report at {:#x} in packet {} over a page with no pending "
                  "position at that packet; {} so far",
                  address, packet, total);
    }
}

void RasterizerVulkan::RunCarried(const VideoCommon::RenderView::CarriedOp& op) {
    namespace RV = VideoCommon::RenderView;
    switch (op.kind) {
    case RV::CarriedKind::ResetCounter:
        query_cache.CounterReset(static_cast<VideoCommon::QueryType>(op.query.type));
        break;
    case RV::CarriedKind::Query:
        if (render_marks == VideoCommon::RenderMarks::Mode::Verify && render_thread->OnRender()) {
            // 10.153 U4: the back raised the report's page to the packet that carries it; R checks it plays no report
            // the ledger did not cover (a report drained on E is E's, in order with its writes).
            const bool timestamp = True(static_cast<VideoCommon::QueryPropertiesFlags>(op.query.flags) &
                                        VideoCommon::QueryPropertiesFlags::HasTimeout);
            NoteReportCoverage(static_cast<DAddr>(op.query.address), timestamp ? 16 : sizeof(u32));
        }
        ReportAt(static_cast<DAddr>(op.query.address), static_cast<VideoCommon::QueryType>(op.query.type),
                 static_cast<VideoCommon::QueryPropertiesFlags>(op.query.flags), op.query.payload, op.query.subreport,
                 RV::CarriedReportFencesDelayed(op.query)); // the answer E took at the post (10.135 Q1-B1)
        break;
    }
}

bool RasterizerVulkan::FlushPendingCarriedAsPacket(VideoCommon::RenderThread::CarriedFlush reason) {
    namespace RV = VideoCommon::RenderView;
    auto& posted = *posted_draws;
    if (posted.pending_carried.Empty()) {
        return true;
    }
    PostedSlot* const slot = BeginPostedPacket();
    if (slot == nullptr) {
        return false;
    }
    slot->kind = RV::PacketKind::CarriedOnly;
    // No view update: the packet only plays its carried operations (PlayOutsideDraw skips ApplyViewUpdate for it).
    render_view->synced_at_catchup = false;
    if (render_thread->CaughtUp()) {
        capped_ticks.Arm(scheduler.CurrentTick());
    }
    posted.pending_carried.TakeAll(slot->carried);
    RV::CheckCounters::Add(RV::checks.carried_alone, slot->carried.Size());
    (void)render_thread->Post(&RasterizerVulkan::PlayPosted, slot);
    if (VideoCommon::BackStats::Enabled()) {
        RV::CheckCounters::Add(RV::checks.carried_packets[static_cast<std::size_t>(reason)], 1);
    }
    posted.has_pending_carried.store(false, std::memory_order_release); // after the post (see TryPostDraw)
    return true;
}

void RasterizerVulkan::DrainCarriedOnEngine() {
    namespace RV = VideoCommon::RenderView;
    auto& posted = *posted_draws;
    VideoCommon::RenderThread::ThrowIfFatalHalt();
    // exact_query_flush: the drained reports' words leave posted_queries only after every RunCarried of the
    // batch counted them in the query cache's active buckets.
    std::array<std::pair<DAddr, u64>, 8> drained_queries{};
    std::size_t drained_query_count = 0;
    bool drained_query_overflow = false;
    const std::size_t ran = RV::DrainPendingCarried(
        posted.pending_carried, posted.draining_carried, posted.has_pending_carried, RV::checks.carried_drain_reentries,
        [&](const RV::CarriedOp& op) {
            if (exact_query_flush != ExactQueryFlushMode::Off && op.kind == RV::CarriedKind::Query) {
                const bool timestamp = True(static_cast<VideoCommon::QueryPropertiesFlags>(op.query.flags) &
                                            VideoCommon::QueryPropertiesFlags::HasTimeout);
                if (drained_query_count < drained_queries.size()) {
                    drained_queries[drained_query_count++] = {static_cast<DAddr>(op.query.address),
                                                              timestamp ? 16 : sizeof(u32)};
                } else {
                    drained_query_overflow = true; // left marked: only answers "pending" until a later packet number
                }
            }
            RunCarried(op);
        });
    for (std::size_t i = 0; i < drained_query_count; ++i) {
        posted.posted_queries.Clear(drained_queries[i].first, drained_queries[i].second);
    }
    (void)drained_query_overflow;
    if (ran != 0) {
        RV::CheckCounters::Add(RV::checks.carried_drained_on_e, ran);
    }
}

void RasterizerVulkan::PlayCarried(PostedSlot& slot) {
    VideoCommon::RenderThread::PublishHaltOnFailure([&] {
        for (std::size_t i = 0; i < slot.carried.Size(); ++i) {
            RunCarried(slot.carried.At(i));
        }
    });
    slot.carried.Clear();
}

void RasterizerVulkan::FlushCarriedOnBack(VideoCommon::RenderThread::CarriedFlush reason) {
    if (!render_thread_on || posted_draws->pending_carried.Empty() || !render_thread->OnLender() ||
        render_thread->OnRender() || posted_draws->draining_carried || VideoCommon::RenderThread::CacheLockMark::Held()) {
        return;
    }
    if (render_thread->CaughtUp()) {
        // R idle: E runs them (no packet), and the budget re-reads the counter before the next reservation.
        DrainCarriedOnEngine();
        samples_budget.MarkCaughtUp();
    } else if (!FlushPendingCarriedAsPacket(reason)) {
        (void)render_thread->WaitPlayed(render_thread->Posted());
        DrainCarriedOnEngine();
        samples_budget.MarkCaughtUp();
    }
}

bool RasterizerVulkan::WaitRenderAtFrontDrain() {
    std::chrono::steady_clock::time_point start;
    bool logged = false;
    const auto pause = [&](u32 spins) {
        if (spins == 0) {
            start = std::chrono::steady_clock::now();
        }
        if (spins < 2048) {
            std::this_thread::yield();
            return;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(50));
        if (!logged && std::chrono::steady_clock::now() - start > std::chrono::seconds(2)) {
            logged = true;
            LOG_ERROR(Render_Vulkan,
                      "[RenderThread] the split's front has waited over 2 s for the back to flush its carried "
                      "counter operations (still waiting)");
        }
    };
    const auto wait_everything = [&] {
        return VideoCommon::RenderThread::WaitForPostedAndCarried(
            posted_draws->has_pending_carried, [this] { return render_thread->WaitForAllPosted(); }, pause);
    };
    if (VideoCommon::RenderThread::CutRequest* const cut = VideoCommon::RenderThread::cut_request) [[unlikely]] {
        // docs/critical-path-study.md 10.129 N1 (list_cut_render_wait other than all): a list cut waits for R only up
        // to the guest write mark (the split's front sets the request only around this call, on its own thread).
        return VideoCommon::RenderThread::WaitAtCut(*render_thread, posted_draws->has_pending_carried, *cut,
                                                    wait_everything, pause);
    }
    return wait_everything();
}

void RasterizerVulkan::PlayOutsideDraw(PostedSlot& slot) {
    namespace RV = VideoCommon::RenderView;
    namespace RP = VideoCommon::RenderPages;
    Tegra::Engines::Maxwell3D& engine = *render_view->engine;
    Scheduler::MarkCappedThread(); // the render thread records: its waits follow the cap
    if (RV::PacketCarriesViewUpdate(slot.kind)) {
        ApplyViewUpdate(slot.update, engine);
    }
    RP::playing_packet = slot.number;
    Tegra::Engines::Maxwell3D* const view_before = RenderHalves::view_engine;
    RenderHalves::view_engine = &engine;
    SCOPE_EXIT {
        RenderHalves::view_engine = view_before;
        RP::playing_packet = 0;
    };
    // PD2-E4-B3: no E commands to replay here, so the packet's commands are complete as they are recorded: a wait inside
    // it (a samples drain, PrepareCounter's Finish) may publish the cap when nothing was posted after it.
    VideoCommon::RenderThread::RenderCap::Played played;
    if (slot.kind == RV::PacketKind::WaitForIdle) {
        VideoCommon::RenderThread::PublishHaltOnFailure([&] {
            RV::PlayPostedWfi(
                [&] { PlayCarried(slot); },
                [&] { buffer_cache.runtime.ReplayDetached(slot.cont.commands.For(slot.number),
                                                           slot.cont.retained_wfi_joins, slot.number); },
                [&] {
                    query_cache_runtime.NotifyWFISamplesOnly(slot.wfi_targets, slot.wfi_guest_values);
                    buffer_cache.runtime.RecordWfiTargets(slot.wfi_targets);
                },
                [&] { RecordWfiBarrier(); },
                [&] { played.Done(); });
        });
        MaybeSubmitAfterPlay(slot.number);
        return;
    }
    if (slot.kind == RV::PacketKind::BufferOp) {
        // docs/critical-path-study.md 10.133 B2: E's commands of a DMA buffer copy or clear, at the packet's place; as a
        // WFI's, the cap becomes visible only after them.
        VideoCommon::RenderThread::PublishHaltOnFailure([&] {
            PlayCarried(slot);
            buffer_cache.runtime.ReplayDetached(slot.cont.commands.For(slot.number), slot.cont.retained_wfi_joins,
                                                slot.number);
            played.Done();
        });
        MaybeSubmitAfterPlay(slot.number);
        return;
    }
    if (slot.kind == RV::PacketKind::ListSnapshot) {
        VideoCommon::RenderThread::PublishHaltOnFailure([&] {
            PlayCarried(slot);
            buffer_cache.runtime.ReplayDetached(slot.cont.commands.For(slot.number), slot.cont.retained_wfi_joins,
                                                slot.number);
            if (list_slots) {
                if (slot.list_snapshot.draw) {
                    list_slots->RecordSnapshotDraw(slot.list_snapshot.src, slot.list_snapshot.src_offset,
                                                   slot.list_snapshot.slot, *slot.list_snapshot.draw);
                } else {
                    list_slots->RecordSnapshot(slot.list_snapshot.src, slot.list_snapshot.src_offset,
                                               slot.list_snapshot.count, slot.list_snapshot.slot);
                }
            }
            played.Done();
        });
        MaybeSubmitAfterPlay(slot.number);
        return;
    }
    played.Done();
    PlayCarried(slot); // PD2-CARRY: the resets and reports E accepted before this packet, in order
    SCOPE_EXIT {
        MaybeSubmitAfterPlay(slot.number);
    };
    switch (slot.kind) {
    case RV::PacketKind::CarriedOnly:
        break; // nothing of its own
    case RV::PacketKind::Clear: {
        const VideoCommon::BackStats::ScopedSharedTime clear_time{VideoCommon::BackStats::shared.clear};
        ClearOn(engine, slot.layer_count, slot.zpass_charged);
        break;
    }
    case RV::PacketKind::Query:
        ReportAt(slot.query.address, slot.query.type, slot.query.flags, slot.query.payload, slot.query.subreport,
                 VideoCommon::FencesDelayed());
        break;
    case RV::PacketKind::ResetCounter:
        query_cache.CounterReset(slot.query.type);
        break;
    case RV::PacketKind::EndConditionalRendering:
        // PD2-E5-A2: touches neither the samples counter nor the buffer cache (no samples_budget).
        query_cache_runtime.EndHostConditionalRendering();
        break;
    case RV::PacketKind::FragmentBarrier: {
        static const bool defer_fb = [] {
            const char* val = std::getenv("EDEN_DEFER_FRAGMENT_BARRIER");
            const bool on = val == nullptr || *val == '\0' || val[0] != '0';
            LOG_INFO(Render_Vulkan, "[DeferFragmentBarrier] EDEN_DEFER_FRAGMENT_BARRIER={}", on ? 1 : 0);
            return on;
        }();
        if (defer_fb) {
            scheduler.DeferFragmentBarrier();
        } else {
            scheduler.RequestOutsideRenderPassOperationContext();
        }
        break;
    }
    case RV::PacketKind::Blit: {
        // docs/critical-path-study.md 10.129 B1: under the texture cache's lock, as a posted draw's texture side (PlayDraw).
        std::scoped_lock lock{texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        if (!texture_cache.BlitImage(slot.blit.dst, slot.blit.src, slot.blit.config)) [[unlikely]] {
            // E answered the engine true, so its software blit did not run: the destination keeps its old bytes.
            RV::PostedBlitCounters::Add(RV::posted_blit_counters.play_failed, 1);
            static std::atomic<u64> seen{};
            if (const u64 count = seen.fetch_add(1, std::memory_order_relaxed) + 1;
                count <= 8 || std::has_single_bit(count)) {
                LOG_ERROR(Render_Vulkan,
                          "[PostedBlit] posted surface copy (packet {}, dst {:#x}, src {:#x}) declined by the texture "
                          "cache on the render thread; the engine's software blit did not run ({} so far)",
                          slot.number, slot.blit.dst.Address(), slot.blit.src.Address(), count);
            }
        }
        break;
    }
    case RV::PacketKind::Fence:
        // FN2: after the carried operations and with the packet's commands recorded (none of its own), so its place is p.
        PlayPostedFence(slot);
        break;
    case RV::PacketKind::WaitForIdle:
    case RV::PacketKind::Draw:
    case RV::PacketKind::BufferOp: // played above
    case RV::PacketKind::ListSnapshot: // played above
    case RV::PacketKind::Dispatch: // PlayDispatch
        break;
    }
}

bool RasterizerVulkan::TryPostReset(VideoCommon::QueryType type) {
    VideoCommon::RenderThread::ThrowIfFatalHalt();
    namespace RV = VideoCommon::RenderView;
    CatchUpCensus::Refusal census{CatchUpCensus::Refused::Reset};
    // docs/draw-path-plan.md 32.3: the samples counter's reset (its zeroing step) touches neither the buffer cache nor
    // guest memory; with strict room it never seals and drains on R (PD2-E5-B2).
    if (type != VideoCommon::QueryType::ZPassPixelCount64) {
        return false;
    }
    // PD2-CARRY: the reset rides in the next packet E posts. The budget answers for it now, in acceptance order; with R
    // caught up and nothing carried it re-reads the counter first (`!HasUnplayedWork()`).
    if (!CanPostPacket()) {
        return false;
    }
    if (!samples_budget.TryReserveReset(!HasUnplayedWork(), query_cache_runtime.UnbudgetedLedgerMutations(),
                                        SamplesPressureSource())) {
        RV::CheckCounters::Add(RV::checks.samples_budget_refused, 1);
        return false;
    }
    RV::CarriedOp op;
    op.kind = RV::CarriedKind::ResetCounter;
    op.query.type = static_cast<std::uint16_t>(type);
    CarryOp(op);
    if (VideoCommon::BackStats::Enabled()) {
        RV::CheckCounters::AddSingleWriter(RV::checks.posted_resets, 1);
    }
    census.Accepted();
    return true;
}

bool RasterizerVulkan::TryPostClear(u32 layer_count) {
    VideoCommon::RenderThread::ThrowIfFatalHalt();
    CatchUpCensus::Refusal census{CatchUpCensus::Refused::Clear};
    // PD2-E5-B2: the clear's PrepareCounter and slice on R must never reach the samples counter's drain.
    // docs/critical-path-study.md 10.40 (e2_samples_budget not off): charged only with its zpass counter on in E's view;
    // the decision rides in the slot (ClearOn on R prepares by it).
    const bool zpass_charged = VideoCommon::E2SamplesBudget::ChargesSamples(
        e2_samples_budget, maxwell3d != nullptr && maxwell3d->regs.zpass_pixel_count_enable != 0);
    if (zpass_charged && !samples_budget.TryReserveClear(!HasUnplayedWork(),
                                                         query_cache_runtime.UnbudgetedLedgerMutations(),
                                                         SamplesPressureSource())) {
        VideoCommon::RenderView::CheckCounters::Add(VideoCommon::RenderView::checks.samples_budget_refused, 1);
        return false;
    }
    PostedSlot* const slot = BeginPostedPacket();
    if (slot == nullptr) {
        return false;
    }
    slot->zpass_charged = zpass_charged;
    if (!zpass_charged && VideoCommon::BackStats::Enabled()) {
        VideoCommon::E2SamplesBudget::Counters::Add(VideoCommon::E2SamplesBudget::counters.uncharged_clears, 1);
    }
    // E's part of the legacy entry: its memory manager's cache; the periodic submission is R's (MaybeSubmitAfterPlay).
    gpu_memory->FlushCaching();
    slot->kind = VideoCommon::RenderView::PacketKind::Clear;
    slot->layer_count = layer_count;
    const auto& clear = maxwell3d->regs.clear_surface;
    const bool writes = clear.R || clear.G || clear.B || clear.A || clear.Z || clear.S;
    if (writes && (macro_query_reads_stale || exact_query_flush != ExactQueryFlushMode::Off || posted_draws->ledger_marks)) {
        // PD2-E5-M1: with the targets this clear writes (10.153 U4: and their positions, under render_marks).
        posted_draws->NoteRenderTargets(*gpu_memory, *maxwell3d, slot->number);
    }
    if (writes && posted_draws->track_pending_targets) {
        posted_draws->RecordPendingRenderTargets(*gpu_memory, maxwell3d->regs, slot->number);
    }
    EndPostedPacket(*slot);
    if (VideoCommon::BackStats::Enabled()) {
        VideoCommon::RenderView::CheckCounters::AddSingleWriter(VideoCommon::RenderView::checks.posted_clears, 1);
    }
    census.Accepted();
    return true;
}

bool RasterizerVulkan::TryPostQuery(DAddr device_addr, VideoCommon::QueryType type,
                                    VideoCommon::QueryPropertiesFlags flags, u32 payload, u32 subreport) {
    VideoCommon::RenderThread::ThrowIfFatalHalt();
    namespace RV = VideoCommon::RenderView;
    CatchUpCensus::Refusal census{CatchUpCensus::Refused::Query};
    // Read once, here: this decides whether the report is posted and it travels in the packet (10.135 Q1-B1), so the report
    // played later on R acts on this answer, not on the accuracy of that moment.
    const bool fences_delayed = VideoCommon::FencesDelayed();
    if (!RV::PostsQuery(type == VideoCommon::QueryType::ZPassPixelCount64,
                        True(flags & VideoCommon::QueryPropertiesFlags::IsAFence), fences_delayed)) {
        return false;
    }
    // PD2-E5-B2: the report's WriteCounter on R must never reach the samples counter's drain. L4-1: a packet only when the
    // report may cross a region of the tail (query_cache.h CounterReportAt: HasTimeout writes the timestamp too).
    const std::size_t report_width =
        VideoCommon::Samples::ReportWidth(True(flags & VideoCommon::QueryPropertiesFlags::HasTimeout));
    if (!CanPostPacket()) {
        return false;
    }
    if (!samples_budget.TryReserveQuery(device_addr, report_width, !HasUnplayedWork(),
                                        query_cache_runtime.UnbudgetedLedgerMutations(), SamplesPressureSource())) {
        RV::CheckCounters::Add(RV::checks.samples_budget_refused, 1);
        return false;
    }
    if (!samples_budget.LastQuerySpentPacket() && VideoCommon::BackStats::Enabled()) {
        RV::CheckCounters::AddSingleWriter(RV::checks.samples_reports_no_packet, 1);
    }
    // PD2-E5-B1: the value and, with a timestamp, the timestamp after it (query_cache.h CounterReportAt). Marked now, at
    // acceptance: E's later write to the page catches R up first (and drains the carried report) whatever carries it.
    const bool has_timestamp = True(flags & VideoCommon::QueryPropertiesFlags::HasTimeout);
    posted_draws->marks.MarkQuery(device_addr, has_timestamp ? 16 : sizeof(u32));
    RV::CarriedOp op;
    op.kind = RV::CarriedKind::Query;
    op.query.address = static_cast<std::uint64_t>(device_addr);
    op.query.type = static_cast<std::uint16_t>(type);
    op.query.flags = static_cast<std::uint32_t>(flags);
    op.query.payload = payload;
    op.query.subreport = subreport;
    op.query.fences_delayed = fences_delayed;
    NoteSamplesSyncRange(device_addr, report_width);
    // PD2-CARRY: in the next packet, not a packet of its own. exact_query_flush: marked after CarryOp, which may
    // have posted the full list first; every Post takes pending_carried, so this op travels in Posted() + 1.
    if (CarryOp(op)) {
        // 10.140 U2: after CarryOp, as the word index below: the op travels in Posted() + 1, maybe not posted yet.
        if (posted_draws->ledger_marks) {
            posted_draws->pending.Raise(device_addr, has_timestamp ? 16 : sizeof(u32), render_thread->Posted() + 1,
                                        VideoCommon::PendingKind::Report);
        }
        if (exact_query_flush != ExactQueryFlushMode::Off) {
            posted_draws->posted_queries.Mark(device_addr, has_timestamp ? 16 : sizeof(u32), render_thread->Posted() + 1);
        }
        // docs/critical-path-study.md 10.129 N1: R writes this report to guest memory in that packet; a list cut of the
        // split's front waits up to it (list_cut_render_wait). Not when CarryOp ran it here.
        render_thread->PublishGuestWriteMark(render_thread->Posted() + 1);
    }
    if (VideoCommon::BackStats::Enabled()) {
        RV::CheckCounters::AddSingleWriter(RV::checks.posted_queries, 1);
    }
    census.Accepted();
    return true;
}

void RasterizerVulkan::ReleaseStagedHandleTables(PostedSlot& slot) {
    if (slot.cold) {
        auto& handle_tables = slot.cold->handle_tables;
        if (!handle_tables.pinned.empty()) {
            buffer_cache.runtime.ReleaseHandleTableSources(
                std::span{handle_tables.pinned.data(), handle_tables.pinned.size()},
                slot.handle_table_tick);
            handle_tables.pinned.clear();
        }
        handle_tables.copies.clear();
        handle_tables.bytes = 0;
    }
    if (slot.handle_table_slice) {
        buffer_cache.runtime.FreeDeferredStagingBuffer(*slot.handle_table_slice);
        slot.handle_table_slice.reset();
    }
    slot.handle_table_tick = 0;
}

void RasterizerVulkan::ClearSpeculativeHandleTables() {
    if (!speculative_handle_tables) {
        return;
    }
    auto& cache = *speculative_handle_tables;
    if (cache.speculated != 0 || cache.sync_reads != 0 || cache.mismatches != 0) {
        LOG_INFO(Render_Vulkan,
                 "[SpeculativeHandles] shutdown: speculated={} sync={} verified={} mismatches={} "
                 "poisoned={} recovered={} nonhandle_ignored={} pending={} entries={}",
                 cache.speculated, cache.sync_reads, cache.verified_matches, cache.mismatches,
                 cache.poisoned_count, cache.recovered_count, cache.nonhandle_ignored,
                 cache.pending.size(), cache.entries.size());
    }
    for (auto& p : cache.pending) {
        buffer_cache.runtime.FreeDeferredStagingBuffer(p.slice);
    }
    cache.pending.clear();
    cache.entries.clear();
    speculative_handle_tables.reset();
}

void RasterizerVulkan::ReadStagedHandleTables(PostedSlot& slot) {
    namespace SIP = VideoCommon::SubmitInPacket;
    static const bool speculative_enabled = [] {
        const char* const env = std::getenv("EDEN_SPECULATIVE_HANDLES");
        return env == nullptr || std::atoi(env) != 0;
    }();
    static constexpr u32 RequiredStableStreak = 2;
    static constexpr size_t MaxPendingReadbacks = 32;
    static constexpr size_t MaxCachedRegions = 128;

    const auto& slice = *slot.handle_table_slice;
    const auto& handle_tables = slot.cold->handle_tables;
    const auto copies = handle_tables.copies;

    if (speculative_enabled && !speculative_handle_tables) {
        speculative_handle_tables = std::make_unique<SpeculativeHandleTableCache>();
    }

    // Exact strided comparison of only the bytes actually decoded by ConfigureSplitImpl
    // (u32 handle word + masked u32 exclusion words per record), ignoring dynamic non-handle
    // struct fields (e.g. light positions or animation floats) that change every frame.
    const auto handle_bytes_equal = [](const u8* a, const u8* b, size_t size,
                                       const HandleTableStaging::HandleFieldLayout& layout,
                                       bool& raw_differed) noexcept -> bool {
        raw_differed = false;
        if (std::memcmp(a, b, size) == 0) {
            return true;
        }
        raw_differed = true;
        if (layout.stride == 0 || layout.count == 0) {
            return false;
        }
        const u64 copy_begin = layout.table_offset;
        const u64 copy_end = copy_begin + size;
        const auto word_equal = [&](u64 pos, u32 mask) noexcept -> bool {
            if (pos + sizeof(u32) <= copy_begin || pos >= copy_end) {
                return true;
            }
            if (pos >= copy_begin && pos + sizeof(u32) <= copy_end) {
                u32 wa{};
                u32 wb{};
                std::memcpy(&wa, a + (pos - copy_begin), sizeof(u32));
                std::memcpy(&wb, b + (pos - copy_begin), sizeof(u32));
                return (wa & mask) == (wb & mask);
            }
            const u64 lo = (std::max)(pos, copy_begin);
            const u64 hi = (std::min)(pos + sizeof(u32), copy_end);
            return std::memcmp(a + (lo - copy_begin), b + (lo - copy_begin), static_cast<size_t>(hi - lo)) == 0;
        };
        for (u32 i = 0; i < layout.count; ++i) {
            const u64 rec_base = u64{i} * layout.stride;
            if (rec_base >= copy_end) {
                break;
            }
            if (!word_equal(rec_base + layout.field_offset, 0xFFFFFFFFU)) {
                return false;
            }
            for (u32 e = 0; e < layout.excl_count; ++e) {
                if (!word_equal(rec_base + layout.excl_offsets[e], layout.excl_masks[e])) {
                    return false;
                }
            }
        }
        return true;
    };

    // Drain any completed async readbacks before consulting the cache so mismatches immediately
    // poison dynamic regions and staging buffers return to the pool promptly.
    if (speculative_handle_tables) {
        auto& cache = *speculative_handle_tables;
        while (!cache.pending.empty() && scheduler.IsFree(cache.pending.front().tick)) {
            auto& done = cache.pending.front();
            buffer_cache.runtime.InvalidateStaging(done.slice);
            for (const auto& reg : done.regions) {
                const auto actual = done.slice.mapped_span.subspan(reg.staging_offset, reg.key.size);
                bool raw_differed = false;
                const bool same = handle_bytes_equal(
                    actual.data(), done.predicted.data() + reg.predicted_offset, reg.key.size,
                    reg.layout, raw_differed);
                if (same) {
                    ++cache.verified_matches;
                    if (raw_differed) {
                        ++cache.nonhandle_ignored;
                    }
                } else {
                    ++cache.mismatches;
                    auto& entry = cache.entries[reg.key];
                    entry.bytes.assign(actual.begin(), actual.end());
                    entry.stable_streak = 0;
                    entry.recover_streak = 0;
                    if (!entry.poisoned) {
                        entry.poisoned = true;
                        ++entry.poison_count;
                        ++cache.poisoned_count;
                    }
                    if (cache.mismatches <= 8 || std::has_single_bit(cache.mismatches)) {
                        LOG_WARNING(Render_Vulkan,
                                    "[SpeculativeHandles] mismatch #{} on source={} offset={:#x} size={} "
                                    "(stride={} count={} field={:#x} excl={}; poisoned; speculated={} verified={})",
                                    cache.mismatches, fmt::ptr(reg.key.source), reg.key.source_offset,
                                    reg.key.size, reg.layout.stride, reg.layout.count, reg.layout.field_offset,
                                    reg.layout.excl_count, cache.speculated, cache.verified_matches);
                    }
                }
            }
            buffer_cache.runtime.FreeDeferredStagingBuffer(done.slice);
            cache.pending.pop_front();
        }
    }

    bool can_speculate = false;
    if (speculative_handle_tables && !copies.empty() &&
        speculative_handle_tables->pending.size() < MaxPendingReadbacks) {
        auto& cache = *speculative_handle_tables;
        can_speculate = true;
        for (const auto& copy : copies) {
            const SpeculativeHandleTableCache::RegionKey key{
                copy.source, copy.source_offset, copy.size,
                copy.layout.table_offset, copy.layout.stride, copy.layout.field_offset};
            const auto it = cache.entries.find(key);
            if (it == cache.entries.end() || it->second.poisoned ||
                it->second.stable_streak < RequiredStableStreak || it->second.bytes.size() != copy.size) {
                can_speculate = false;
                break;
            }
        }
    }

    scheduler.RequestOutsideRenderPassOperationContext();
    // Mark the tick before recording: exceptions may leave queued references to these buffers.
    const auto recording = scheduler.RecordingTick();
    slot.handle_table_tick = recording.tick;
    scheduler.Record([copies, dest = slice.buffer, dest_offset = slice.offset](vk::CommandBuffer cmdbuf) {
        const VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
                                    VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT};
        cmdbuf.PipelineBarrier(vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER,
                               VK_PIPELINE_STAGE_TRANSFER_BIT, 0, before);
        for (const auto& copy : copies) {
            const VkBufferCopy region{copy.source_offset, dest_offset + copy.staging_offset, copy.size};
            cmdbuf.CopyBuffer(copy.source, dest, region);
        }
        const VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
                                  VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, host);
    });

    if (can_speculate) {
        auto& cache = *speculative_handle_tables;
        const u64 seq = ++cache.use_seq;
        SpeculativeHandleTableCache::PendingReadback pend{};
        pend.slice = *slot.handle_table_slice;
        pend.tick = recording.tick;
        pend.predicted.reserve(handle_tables.bytes);
        for (const auto& copy : copies) {
            const SpeculativeHandleTableCache::RegionKey key{
                copy.source, copy.source_offset, copy.size,
                copy.layout.table_offset, copy.layout.stride, copy.layout.field_offset};
            auto& entry = cache.entries.at(key);
            entry.last_used = seq;
            slot.capture.OverlayBlockBytes(copy.capture_offset, entry.bytes);
            const size_t pred_off = pend.predicted.size();
            pend.predicted.insert(pend.predicted.end(), entry.bytes.begin(), entry.bytes.end());
            pend.regions.push_back({key, copy.staging_offset, pred_off, copy.layout});
        }
        // Ownership of the staging slice moves to `pend` until `recording.tick` completes;
        // ReleaseStagedHandleTables still releases `pinned` at `slot.handle_table_tick`.
        slot.handle_table_slice.reset();
        cache.pending.push_back(std::move(pend));
        ++cache.speculated;
    } else {
        scheduler.WaitTick(recording, SIP::Reason::HandleTableRead);
        buffer_cache.runtime.InvalidateStaging(slice);
        const u64 seq = speculative_handle_tables ? ++speculative_handle_tables->use_seq : 0;
        for (const auto& copy : copies) {
            const auto actual = slice.mapped_span.subspan(copy.staging_offset, copy.size);
            slot.capture.OverlayBlockBytes(copy.capture_offset, actual);
            if (speculative_handle_tables) {
                auto& cache = *speculative_handle_tables;
                const SpeculativeHandleTableCache::RegionKey key{
                    copy.source, copy.source_offset, copy.size,
                    copy.layout.table_offset, copy.layout.stride, copy.layout.field_offset};
                auto it = cache.entries.find(key);
                if (it == cache.entries.end()) {
                    if (cache.entries.size() >= MaxCachedRegions) {
                        auto oldest = cache.entries.begin();
                        for (auto iter = cache.entries.begin(); iter != cache.entries.end(); ++iter) {
                            if (iter->second.last_used < oldest->second.last_used) {
                                oldest = iter;
                            }
                        }
                        cache.entries.erase(oldest);
                    }
                    SpeculativeHandleTableCache::Entry entry;
                    entry.bytes.assign(actual.begin(), actual.end());
                    entry.stable_streak = 1;
                    entry.last_used = seq;
                    cache.entries.emplace(key, std::move(entry));
                } else {
                    auto& entry = it->second;
                    entry.last_used = seq;
                    bool raw_differed = false;
                    const bool same = entry.bytes.size() == actual.size() &&
                                      handle_bytes_equal(entry.bytes.data(), actual.data(), actual.size(),
                                                         copy.layout, raw_differed);
                    if (same && raw_differed) {
                        ++cache.nonhandle_ignored;
                    }
                    if (!entry.poisoned) {
                        if (same) {
                            if (entry.stable_streak < 1000) {
                                ++entry.stable_streak;
                            }
                        } else {
                            entry.bytes.assign(actual.begin(), actual.end());
                            entry.stable_streak = 1;
                        }
                    } else if (same) {
                        // Exponential-backoff recovery (16 -> 32 -> 64 -> 128 -> 256 identical sync reads)
                        // so a one-time scene-load change does not force permanent per-frame GPU waits.
                        const u32 shift = entry.poison_count > 1 ? (std::min)(entry.poison_count - 1, 4U) : 0U;
                        const u32 target = 16U << shift;
                        if (++entry.recover_streak >= target) {
                            entry.poisoned = false;
                            entry.recover_streak = 0;
                            entry.stable_streak = RequiredStableStreak;
                            if (cache.poisoned_count > 0) {
                                --cache.poisoned_count;
                            }
                            ++cache.recovered_count;
                            if (cache.recovered_count <= 16 || std::has_single_bit(cache.recovered_count)) {
                                LOG_INFO(Render_Vulkan,
                                         "[SpeculativeHandles] recovered source={} offset={:#x} size={} "
                                         "after {} identical reads (poison_count={} recovered={})",
                                         fmt::ptr(key.source), key.source_offset, key.size, target,
                                         entry.poison_count, cache.recovered_count);
                            }
                        }
                    } else {
                        entry.bytes.assign(actual.begin(), actual.end());
                        entry.recover_streak = 0;
                    }
                }
            }
        }
        if (speculative_handle_tables) {
            ++speculative_handle_tables->sync_reads;
        }
    }

    if (speculative_handle_tables) {
        auto& cache = *speculative_handle_tables;
        const u64 total = cache.speculated + cache.sync_reads;
        if (total == 1 || total == 16 || total - cache.last_logged_total >= 256) {
            cache.last_logged_total = total;
            LOG_INFO(Render_Vulkan,
                     "[SpeculativeHandles] speculated={} sync={} verified={} mismatches={} "
                     "poisoned={} recovered={} nonhandle_ignored={} pending={} entries={}",
                     cache.speculated, cache.sync_reads, cache.verified_matches, cache.mismatches,
                     cache.poisoned_count, cache.recovered_count, cache.nonhandle_ignored,
                     cache.pending.size(), cache.entries.size());
        }
    }
}

void RasterizerVulkan::PlayDraw(PostedSlot& slot) {
    namespace RV = VideoCommon::RenderView;
    namespace RP = VideoCommon::RenderPages;
    const bool has_staged_tables = slot.handle_table_slice.has_value();
    SCOPE_EXIT {
        if (has_staged_tables) {
            ReleaseStagedHandleTables(slot);
        }
    };
    auto& v = *render_view;
    Tegra::Engines::Maxwell3D& engine = *v.engine;
    // docs/critical-path-study.md 10.95 items 2 and 3: R's half has spans of its own, stamped from here and added to the
    // report's "on R" segment when the play ends (first, so it closes after the submission below).
    const VideoCommon::BackStats::RenderSpans render_spans;
    Scheduler::MarkCappedThread(); // the render thread records: its waits follow the cap
    ApplyViewUpdate(slot.update, engine);
    RP::playing_packet = slot.number;
    Tegra::Engines::Maxwell3D* const view_before = RenderHalves::view_engine;
    RenderHalves::view_engine = &engine;
    SCOPE_EXIT {
        RenderHalves::phase = RenderHalves::Phase::Whole;
        RenderHalves::continuation = nullptr;
        RV::active_capture = {};
        RenderHalves::view_engine = view_before;
        RP::playing_packet = 0;
        // PD2-E4-B2: no TickWork here: its sync requests (flushes that take the buffer cache's mutex) run on E after the
        // post, so the render thread never waits for a lock E may hold while E waits for the render thread.
    };
    // PD2-E4-B3 (fourth round): until Done below (it outlives the submission after the play), a wait R makes (PrepareCounter's Finish first) publishes no cap.
    VideoCommon::RenderThread::RenderCap::Played played;
    // PD2-E4-B3: the periodic submission comes after this draw's commands, E's replayed ones included (MaybeSubmit at the
    // end), never before them.
    PlayCarried(slot); // PD2-CARRY: the resets and reports E accepted before this draw, in order
    SCOPE_EXIT {
        MaybeSubmitAfterPlay(slot.number);
    };
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::PostEntry);
    // docs/critical-path-study.md 10.40: by E's bit (always set with e2_samples_budget=off), never by R's own view.
    if (PreparesZpass(slot.zpass_charged, engine.regs.zpass_pixel_count_enable != 0, slot.number)) {
        const VideoCommon::BackStats::ScopedSharedTime prepare_time{VideoCommon::BackStats::shared.sample_prepare,
                                                                    VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Queries, VideoCommon::BackStatsSelection::Level::Medium)};
        query_cache.PrepareCounter(VideoCommon::QueryType::ZPassPixelCount64);
    }
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::QueryPrepare);
    if (slot.configured && has_staged_tables) {
        try {
            ReadStagedHandleTables(slot);
        } catch (const vk::Exception& exception) {
            if (exception.GetResult() == VK_ERROR_DEVICE_LOST) {
                throw;
            }
            LOG_ERROR(Render_Vulkan, "Handle table staging failed on a posted draw: {}", exception.what());
            slot.configured = false; // the existing failed-draw path replays E's commands once
        } catch (const std::exception& exception) {
            LOG_ERROR(Render_Vulkan, "Handle table staging failed on a posted draw: {}", exception.what());
            slot.configured = false;
        }
    }
    std::scoped_lock lock{texture_cache.mutex};
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::LockWait); // 10.95 item 5
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    bool drawn = false;
    if (slot.configured) {
        // The render thread's half: descriptor tables, texture side, E's buffer commands, descriptors and the pipeline.
        RenderHalves::phase = RenderHalves::Phase::RHalf;
        RenderHalves::continuation = &slot.cont;
        RV::active_capture = {&slot.capture, RV::CaptureUse::Read};
        try {
            drawn = slot.pipeline->Configure(slot.is_indexed);
        } catch (const Shader::Exception& exception) {
            // The texture side threw before the join: E's buffer commands still go in, at the draw's place, once.
            if (!slot.cont.replayed) {
                slot.cont.replayed = true;
                buffer_cache.runtime.ReplayDetached(slot.cont.commands.For(slot.number),
                                                    slot.cont.retained_wfi_joins, slot.number);
            }
            static std::atomic<u64> failures{};
            if (const u64 count = ++failures; count <= 8 || std::has_single_bit(count)) {
                LOG_ERROR(Render_Vulkan, "Graphics descriptor binding failed on a posted draw: {} ({} so far)",
                          exception.what(), count);
            }
        }
        RenderHalves::phase = RenderHalves::Phase::Whole;
        RenderHalves::continuation = nullptr;
        RV::active_capture = {};
    } else {
        buffer_cache.runtime.ReplayDetached(slot.cont.commands.For(slot.number),
                                                    slot.cont.retained_wfi_joins, slot.number);
    }
    if (!drawn) {
        RV::CheckCounters::Add(RV::checks.played_failed, 1);
        VideoCommon::NoteHealth(VideoCommon::HealthSign::DrawConfigure);
        // PD2-E4-B4: the failure goes to E, the owner of the shared native context (DrawManager reads it, GpuSplit clears
        // it); E sets the flag at its next post or catch-up.
        if (engine.GetNativeMacroEngine().native_turing) {
            native_failures.fetch_add(1, std::memory_order_release);
        }
        if (!slot.configured || slot.cont.replayed) {
            played.Done(); // E's commands are in; nothing else of this packet will be recorded
        }
        return;
    }
    UpdateDynamicStates(slot.pipeline);
    query_cache.NotifySegment(true);
    {
        const bool zpass = engine.regs.zpass_pixel_count_enable != 0;
        bool has_prepass = slot.occl_prepass != nullptr && zpass && !slot.is_mesh;
        const bool is_occl_flag = slot.pipeline->IsOcclFlag() || has_prepass;
        VkQueryPool verify_pool = VK_NULL_HANDLE;
        u32 verify_slot = 0;
        if (has_prepass && query_cache_runtime.IsOcclVerifyMode()) {
            if (query_cache_runtime.CanDeferVerifyBeginQuery()) {
                query_cache.CounterEnable(VideoCommon::QueryType::ZPassPixelCount64, false);
                query_cache_runtime.DeferNextVerifyBeginQuery();
                query_cache.CounterEnable(VideoCommon::QueryType::ZPassPixelCount64, true);
                std::tie(verify_pool, verify_slot) = query_cache_runtime.TakeDeferredVerifyBeginQuery();
            } else {
                query_cache_runtime.SetNextOcclFlagDraw(false);
                query_cache.CounterEnable(VideoCommon::QueryType::ZPassPixelCount64, true);
                has_prepass = false;
            }
        } else {
            if (zpass) {
                query_cache_runtime.SetNextOcclFlagDraw(is_occl_flag);
            }
            query_cache.CounterEnable(VideoCommon::QueryType::ZPassPixelCount64, zpass);
            // In mode 1, if a HW query is already open in this window, skip the pre-pass and let it count main.
            if (has_prepass && query_cache_runtime.IsOcclHwQueryActive()) {
                has_prepass = false;
            }
        }
        if (has_prepass) {
            const u64 slot_bda = query_cache_runtime.OcclFlagAddress();
            const bool use_eds3_mask = slot.pipeline->Key().state.extended_dynamic_state_3_blend != 0;
            const u32 written_targets = slot.pipeline->WrittenColorTargets();
            std::array<VkColorComponentFlags, Maxwell::NumRenderTargets> orig_masks{};
            std::array<VkBool32, Maxwell::NumRenderTargets> orig_enables{};
            for (size_t index = 0; index < Maxwell::NumRenderTargets; ++index) {
                const auto& mask =
                    engine.regs.color_mask[engine.regs.color_mask_common ? 0 : index];
                orig_enables[index] = (mask.R || mask.G || mask.B || mask.A) ? VK_TRUE : VK_FALSE;
                if (((written_targets >> index) & 1U) == 0) {
                    continue;
                }
                auto& current = orig_masks[index];
                if (mask.R) current |= VK_COLOR_COMPONENT_R_BIT;
                if (mask.G) current |= VK_COLOR_COMPONENT_G_BIT;
                if (mask.B) current |= VK_COLOR_COMPONENT_B_BIT;
                if (mask.A) current |= VK_COLOR_COMPONENT_A_BIT;
            }
            const bool orig_depth_write = engine.regs.depth_write_enabled != 0;
            const bool skip_draw = VideoCommon::DiagSkip::SkipsDrawCall(diag_skip);
            scheduler.Record([prepass_vk = slot.occl_prepass->Handle(),
                              prepass_layout = slot.occl_prepass->PipelineLayout(),
                              prepass_stages = slot.occl_prepass->PushConstantStages(),
                              main_vk = slot.pipeline->Handle(), slot_bda, orig_depth_write,
                              use_eds3_mask, orig_masks, orig_enables, draw_params = slot.params,
                              carried_buf = slot.carried_indirect_buffer,
                              carried_off = slot.carried_indirect_offset, verify_pool, verify_slot,
                              skip_draw](vk::CommandBuffer cmdbuf) {
                if (skip_draw) {
                    return;
                }
                const auto emit_draw = [&] {
                    if (carried_buf != VK_NULL_HANDLE) {
                        cmdbuf.DrawIndirect(carried_buf, carried_off, 1,
                                            static_cast<u32>(sizeof(VkDrawIndirectCommand)));
                    } else if (draw_params.is_indexed) {
                        cmdbuf.DrawIndexed(draw_params.num_vertices, draw_params.num_instances,
                                           draw_params.first_index, draw_params.base_vertex,
                                           draw_params.base_instance);
                    } else {
                        cmdbuf.Draw(draw_params.num_vertices, draw_params.num_instances,
                                    draw_params.base_vertex, draw_params.base_instance);
                    }
                };
                cmdbuf.BindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, prepass_vk);
                cmdbuf.SetDepthWriteEnableEXT(false);
                if (use_eds3_mask) {
                    constexpr std::array<VkColorComponentFlags, Maxwell::NumRenderTargets>
                        zero_masks{};
                    cmdbuf.SetColorWriteMaskEXT(0, zero_masks);
                } else {
                    constexpr std::array<VkBool32, Maxwell::NumRenderTargets> zero_enables{};
                    cmdbuf.SetColorWriteEnableEXT(zero_enables);
                }
                cmdbuf.PushConstants(prepass_layout, prepass_stages, 48u,
                                     static_cast<u32>(sizeof(u64)), &slot_bda);
                emit_draw();
                if (verify_pool != VK_NULL_HANDLE) {
                    cmdbuf.BeginQuery(verify_pool, verify_slot, 0);
                }
                cmdbuf.BindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, main_vk);
                cmdbuf.SetDepthWriteEnableEXT(orig_depth_write);
                if (use_eds3_mask) {
                    cmdbuf.SetColorWriteMaskEXT(0, orig_masks);
                } else {
                    cmdbuf.SetColorWriteEnableEXT(orig_enables);
                }
                emit_draw();
            });
            played.Done();
            return;
        }
        if (zpass && slot.pipeline->IsOcclFlagDiscard() &&
            query_cache_runtime.IsOcclHwQueryActive() && slot.pipeline->OcclParent() != nullptr) {
            GraphicsPipeline* const parent = slot.pipeline->OcclParent();
            scheduler.UpdateGraphicsPipeline(parent);
            scheduler.Record([parent_vk = parent->Handle()](vk::CommandBuffer cmdbuf) {
                cmdbuf.BindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, parent_vk);
            });
        } else if (is_occl_flag) {
            const u64 slot_bda = zpass ? query_cache_runtime.OcclFlagAddress()
                                       : query_cache_runtime.OcclFlagSinkAddress();
            scheduler.Record([layout = slot.pipeline->PipelineLayout(),
                              stages = slot.pipeline->PushConstantStages(),
                              slot_bda](vk::CommandBuffer cmdbuf) {
                cmdbuf.PushConstants(layout, stages, 48u, static_cast<u32>(sizeof(u64)), &slot_bda);
            });
        }
    }
    if (!VideoCommon::DiagSkip::SkipsDrawCall(diag_skip)) {
        if (slot.carried_indirect_buffer != VK_NULL_HANDLE) {
            scheduler.Record([buf = slot.carried_indirect_buffer, off = slot.carried_indirect_offset,
                              is_mesh = slot.is_mesh](vk::CommandBuffer cmdbuf) {
                if (is_mesh) {
                    cmdbuf.DrawMeshTasksIndirectEXT(buf, off, 1, 0);
                } else {
                    cmdbuf.DrawIndirect(buf, off, 1, static_cast<u32>(sizeof(VkDrawIndirectCommand)));
                }
            });
        } else if (slot.is_mesh) {
            scheduler.Record([groups = slot.mesh_groups](vk::CommandBuffer cmdbuf) {
                cmdbuf.DrawMeshTasksEXT(groups, 1, 1);
            });
        } else {
            scheduler.Record([draw_params = slot.params](vk::CommandBuffer cmdbuf) {
                if (draw_params.is_indexed) {
                    cmdbuf.DrawIndexed(draw_params.num_vertices, draw_params.num_instances, draw_params.first_index,
                                       draw_params.base_vertex, draw_params.base_instance);
                } else {
                    cmdbuf.Draw(draw_params.num_vertices, draw_params.num_instances, draw_params.base_vertex,
                                draw_params.base_instance);
                }
            });
        }
    }
    played.Done();
}

void RasterizerVulkan::PackRenderView() {
    auto& v = *render_view;
    if (maxwell3d == nullptr) [[unlikely]] {
        return;
    }
    if (v.tracked != maxwell3d) [[unlikely]] {
        // Not attached by BindChannel (the first bind came before the view existed): attach now and seed.
        maxwell3d->written_words = &v.written;
        v.tracked = maxwell3d;
        v.written.Clear();
        v.need_seed = true;
    }
    // PD2-E3-B1: inside an HLE program the fields it assigns directly are noted again at each of its draws.
    VideoCommon::RenderView::PackAtDraw(
        v.written, maxwell3d->regs.reg_array.data(), maxwell3d->dirty.tables, v.need_seed, maxwell3d->hle_writing,
        [this](auto&) { maxwell3d->NoteHleMacroFields(); }, v.delta);
    v.need_seed = false;
}

void RasterizerVulkan::ApplyRenderView() {
    namespace RV = VideoCommon::RenderView;
    auto& v = *render_view;
    if (maxwell3d == nullptr) [[unlikely]] {
        return;
    }
    const u32* const words = maxwell3d->regs.reg_array.data();
    const RV::FlagMask engine_flags = RV::FlagMask::From(maxwell3d->dirty.flags);
    bool compare_flags = true;
    if (v.delta.seed) {
        v.view.Seed(words, engine_flags, v.owners);
        RV::CheckCounters::Add(RV::checks.seeds, 1);
        compare_flags = false;
    }
    v.view.Apply(v.delta, v.owners);
    if (v.resync) {
        v.view.TakeFlags(engine_flags, v.owners);
        RV::CheckCounters::Add(RV::checks.resyncs, 1);
        compare_flags = false;
    }
    v.resync = false;
    RV::CheckCounters::Add(RV::checks.compared, 1);
    RV::CheckCounters::Add(RV::checks.pairs, v.delta.count);
    if (const u64 out = std::exchange(v.written.out_of_range, 0); out != 0) [[unlikely]] {
        RV::CheckCounters::Add(RV::checks.out_of_range, out);
    }
    const RV::WordDiff word_diff = v.view.CompareWords(words);
    RV::FlagMask flag_diff{};
    if (compare_flags) {
        flag_diff = v.view.CompareFlags(engine_flags, v.owners);
    }
    if (word_diff.count == 0 && flag_diff.None()) [[likely]] {
        return;
    }
    if (word_diff.count != 0) {
        RV::CheckCounters::Add(RV::checks.word_diffs, 1);
    }
    if (!flag_diff.None()) {
        RV::CheckCounters::Add(RV::checks.flag_diffs, 1);
    }
    // Rate-limited: the first 8 draws that differ; the totals are on the "Render thread" statistics line. The view is seeded
    // again, so that each later difference is a new one.
    static std::atomic<u32> logged{};
    if (logged.fetch_add(1, std::memory_order_relaxed) < 8) {
        LOG_ERROR(Render_Vulkan,
                  "[RenderThread] view check failed: {} words differ (first {:#x}: view {:#x}, engine {:#x}), {} R flags "
                  "differ (first {}); a writer outside the engine's funnel or an R flag changed on E",
                  word_diff.count, word_diff.first, word_diff.view, word_diff.engine, flag_diff.Count(),
                  flag_diff.First());
    }
    v.view.Seed(words, engine_flags, v.owners);
}

void RasterizerVulkan::AfterRenderViewDraw() {
    namespace RV = VideoCommon::RenderView;
    if (maxwell3d != nullptr) {
        render_view->view.TakeFlags(RV::FlagMask::From(maxwell3d->dirty.flags), render_view->owners);
    }
}

void RasterizerVulkan::ForecastDraw(bool indirect, bool texture, const GraphicsPipeline* pipeline,
                                    VideoCommon::RenderView::LendReason capture) {
    namespace RV = VideoCommon::RenderView;
    const auto& draw_state = maxwell3d->draw_manager.draw_state;
    RV::DrawFacts facts;
    facts.kind = texture ? RV::DrawKind::Texture : indirect ? RV::DrawKind::Indirect : RV::DrawKind::Direct;
    facts.inline_index = !draw_state.inline_index_draw_indexes.empty();
    facts.pipeline_ready = pipeline != nullptr;
    facts.mesh = pipeline != nullptr && pipeline->IsMeshPipeline();
    facts.texel_buffers = pipeline != nullptr && pipeline->HasTexelBuffers();
    facts.handle_tables = capture == RV::LendReason::HandleTables;
    facts.handle_table_gpu_modified = capture == RV::LendReason::HandleTableGpuModified;
    facts.condition = !maxwell3d->ShouldExecute() || maxwell3d->HostConditionalRendering();
    facts.transform_feedback = maxwell3d->regs.transform_feedback_enabled != 0;
    facts.diagnostic = diag_skip != VideoCommon::DiagSkip::Mode::Off ||
                       VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed);
    // guest_read stays false: E4 has no rule yet for R reading guest memory E may write ahead (docs/draw-path-plan.md 29).
    RV::CheckCounters::Add(RV::checks.forecast[static_cast<std::size_t>(RV::ClassifyKind(facts))], 1);
}

void RasterizerVulkan::Draw(bool is_indexed, u32 instance_count) {
    // diag_skip=draws|draws-dispatches: before the carried words, the post and the lend. With render_thread=on TryPostDraw
    // refuses a diagnostic draw and the lend would hand every skipped draw to R synchronously, which measured the lend and
    // not the back without draws (docs/critical-path-study.md 10.27). DrawDirect and DrawCarriedDirect keep their own test.
    if (VideoCommon::DiagSkip::SkipsDrawAtEntry(diag_skip)) [[unlikely]] {
        NoteDiagSkipped(true);
        return;
    }
    FlushPendingBw3Fallbacks();
    DiagDelaySpin(DiagDelayBackUs());
    // SL-5 (gpu_written_lists=indirect, the slots exist only then): an array draw may take carried words.
    if (list_slots && !is_indexed) [[unlikely]] {
        if (DrawCarried(instance_count)) {
            return;
        }
    }
    std::optional<DrawLookup> lookup;
    // docs/draw-path-plan.md 29 (PD-2 E2): the whole entry runs on the render thread, this thread parked.
    if (render_thread && !render_thread->OnRender()) [[unlikely]] {
        // docs/draw-path-plan.md 29.4 (PD-2 E4d): a plain draw is posted under render_thread=on; the rest is lent.
        if (render_thread_on && TryPostDraw(is_indexed, instance_count, lookup)) {
            return;
        }
        LendDraw([this, is_indexed, instance_count, &lookup] {
            DrawDirect(is_indexed, instance_count, lookup ? &*lookup : nullptr);
        });
        return;
    }
    DrawDirect(is_indexed, instance_count, nullptr);
}

void RasterizerVulkan::DrawDirect(bool is_indexed, u32 instance_count, const DrawLookup* lookup) {
    if (VideoCommon::DiagSkip::SkipsDraw(diag_skip)) [[unlikely]] {

        NoteDiagSkipped(true);
        return;
    }
    PrepareDraw(is_indexed, false, instance_count, [this, is_indexed, instance_count] {
        const auto& draw_state = maxwell3d->draw_manager.draw_state;
        const u32 num_instances{instance_count};
        const DrawParams draw_params{MakeDrawParams(draw_state, num_instances, is_indexed)};
        // PD2-E5-D1: counted by the thread that prepares the draw (a draw lent to R is not: R does not own the counters).
        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Work, VideoCommon::BackStatsSelection::Level::Medium) && (!render_thread || !render_thread->OnRender())) [[unlikely]] {
            if (const GraphicsPipeline* const current = pipeline_cache.CurrentGraphicsPipeline()) {
                NoteOcclLeanCandidate(*current);
            }
        }

        scheduler.Record([draw_params](vk::CommandBuffer cmdbuf) {
            if (draw_params.is_indexed) {
                cmdbuf.DrawIndexed(draw_params.num_vertices, draw_params.num_instances,
                                   draw_params.first_index, draw_params.base_vertex,
                                   draw_params.base_instance);
            } else {
                cmdbuf.Draw(draw_params.num_vertices, draw_params.num_instances,
                            draw_params.base_vertex, draw_params.base_instance);
            }
        });

        // Log draw call
        if (GPU::Logging::IsActive() &&
            Settings::values.gpu_log_vulkan_calls.GetValue()) {
            const std::string params = is_indexed ?
                fmt::format("vertices={}, instances={}, firstIndex={}, baseVertex={}, baseInstance={}",
                    draw_params.num_vertices, draw_params.num_instances,
                    draw_params.first_index, draw_params.base_vertex, draw_params.base_instance) :
                fmt::format("vertices={}, instances={}, firstVertex={}, firstInstance={}",
                    draw_params.num_vertices, draw_params.num_instances,
                    draw_params.base_vertex, draw_params.base_instance);
            GPU::Logging::GPULogger::GetInstance().LogVulkanCall(
                is_indexed ? "vkCmdDrawIndexed" : "vkCmdDraw", params, VK_SUCCESS);
        }
    }, lookup);
}

bool RasterizerVulkan::DrawCarried(u32 instance_count) {
    // docs/critical-path-study.md 8.6, SL-5, the draw kind. Own port of xDarkWindx/xFritchx c36d853 RasterizerVulkan::
    // DrawListWords: the draw takes its vertex count and first vertex from the slot's draw command, which the host GPU
    // built from the entry's words at its place (SnapshotList); a draw that needs them on the CPU reads them back.
    namespace LI = VideoCommon::ListIndirect;
    namespace BackStats = VideoCommon::BackStats;
    static_assert(LI::DrawFirstRegister == offsetof(Maxwell, vertex_buffer.first) / sizeof(u32) &&
                  LI::DrawCountRegister == offsetof(Maxwell, vertex_buffer.count) / sizeof(u32));
    const auto& draw_state = maxwell3d->draw_manager.draw_state;
    const std::optional<u32> slot = LI::DrawSlot(draw_state.vertex_buffer.count, draw_state.vertex_buffer.first);
    if (!slot) {
        return false;
    }
    const LI::DrawFacts facts{
        .count = draw_state.vertex_buffer.count,
        .first = draw_state.vertex_buffer.first,
        .instances = instance_count,
        .base_instance = draw_state.base_instance,
        .quads = draw_state.topology == Maxwell::PrimitiveTopology::Quads ||
                 draw_state.topology == Maxwell::PrimitiveTopology::QuadStrip,
        .transform_feedback = maxwell3d->regs.transform_feedback_enabled != 0,
        .held = list_slots->Table().Held(*slot),
        .command = list_slots->DrawCommand(*slot),
    };
    if (const std::optional<LI::DrawReadBack> reason = LI::CheckDraw(*slot, facts)) {
        ReadCarriedDraw(*reason);
        return false;
    }
    // The pipeline decides the rest: E's part of PrepareDraw, as TryPostDraw does it, and the draw reuses the lookup.
    if (pipeline_cache.HasPendingRemovals()) {
        CatchUpRender(VideoCommon::RenderView::CatchUpSite::Other);
    }
    gpu_memory->FlushCaching();
    DrawLookup lookup{.invalidation_generation = pipeline_cache.InvalidationGeneration(),
                      .map_generation = gpu_memory->CommandMapGeneration(),
                      .view_epoch = maxwell3d->ViewEpoch(),
                      .squashed_blend = Settings::values.use_squashed_iterated_blend};
    lookup.pipeline = pipeline_cache.CurrentGraphicsPipeline();
    if (lookup.pipeline != nullptr && lookup.pipeline->IsBuilt()) {
        lookup.pipeline = pipeline_cache.OcclLeanPipeline(lookup.pipeline, maxwell3d->regs);
    }
    const bool is_mesh = lookup.pipeline != nullptr && lookup.pipeline->IsMeshPipeline();
    if (is_mesh && (!device.MeshLimits().supported || device.MeshLimits().amd_driver ||
                    device.GetDispatchLoader().vkCmdDrawMeshTasksIndirectEXT == nullptr)) {
        ReadCarriedDraw(LI::DrawReadBack::Mesh);
        return false;
    }
    if (maxwell3d->GetNativeMacroEngine().native_turing && pipeline_cache.IsIndirectResetShader()) {
        ReadCarriedDraw(LI::DrawReadBack::ResetShader); // TryNx2IndirectReset reads the count in place of the draw
        return false;
    }
    const auto [indirect_buf, indirect_off] =
        is_mesh ? list_slots->MeshDrawArguments(*slot) : list_slots->DrawArguments(*slot);
    bool posted = false;
    bool lent = false;
    if (render_thread_on && render_thread && !render_thread->OnRender() && indirect_buf != VK_NULL_HANDLE) {
        std::optional<DrawLookup> post_lookup;
        posted = TryPostDraw(false, 1, post_lookup, CarriedIndirectArgs{indirect_buf, indirect_off});
    }
    if (!posted) {
        lent = render_thread && !render_thread->OnRender();
        if (lent) [[unlikely]] {
            if (render_thread_on) {
                NoteLend(VideoCommon::RenderView::LendReason::Indirect);
            }
            LendDraw([this, carried = *slot, &lookup, is_mesh] { DrawCarriedDirect(carried, &lookup, is_mesh); });
        } else {
            DrawCarriedDirect(*slot, &lookup, is_mesh);
        }
    }
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium indirect lists line (3.38)
        BackStats::Add(BackStats::shared.list_indirect.indirect_draws, 1);
        BackStats::Add(BackStats::shared.list_indirect.indirect_draws_lent, lent ? 1 : 0);
    }
    return true;
}

void RasterizerVulkan::DrawCarriedDirect(u32 slot, const DrawLookup* lookup, bool is_mesh) {
    if (VideoCommon::DiagSkip::SkipsDraw(diag_skip)) [[unlikely]] {
        NoteDiagSkipped(true);
        return;
    }
    const auto [buffer, offset] = is_mesh ? list_slots->MeshDrawArguments(slot) : list_slots->DrawArguments(slot);
    PrepareDraw(
        false, true, 1,
        [this, buffer, offset, is_mesh] {
            scheduler.Record([buffer, offset, is_mesh](vk::CommandBuffer cmdbuf) {
                if (is_mesh) {
                    cmdbuf.DrawMeshTasksIndirectEXT(buffer, offset, 1, 0);
                } else {
                    cmdbuf.DrawIndirect(buffer, offset, 1, static_cast<u32>(sizeof(VkDrawIndirectCommand)));
                }
            });
        },
        lookup, is_mesh);
}

void RasterizerVulkan::ReadCarriedDraw(VideoCommon::ListIndirect::DrawReadBack reason) {
    namespace LI = VideoCommon::ListIndirect;
    namespace BackStats = VideoCommon::BackStats;
    auto& vertex_buffer = maxwell3d->draw_manager.draw_state.vertex_buffer;
    if (reason == LI::DrawReadBack::NotHeld) {
        // Nothing fails in silence (AGENTS.md 5.1): the registers name a slot the front let go.
        static Common::LogBudget budget{16};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(Render_Vulkan, "[ListIndirect] a draw names list slot {} that no hold keeps ({:#010x} {:#010x}): "
                      "its words are read back; {} in this session",
                      LI::DrawSlot(vertex_buffer.count, vertex_buffer.first).value_or(0), vertex_buffer.count,
                      vertex_buffer.first, note.total);
        }
    }
    const u64 read_start = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium) ? BackStats::Stamp() : 0;
    // One read per slot (the two parameters are usually one slot's): each waits for the host GPU.
    std::optional<u32> last_slot;
    std::array<u32, LI::SlotWords> last_words{};
    u64 reads = 0;
    const auto read = [&](u32 slot) {
        if (last_slot != slot) {
            ReadListSlots(std::span<const u32>{&slot, 1}, last_words);
            last_slot = slot;
            ++reads;
        }
        return last_words;
    };
    vertex_buffer.count = LI::ResolveWord(vertex_buffer.count, read);
    vertex_buffer.first = LI::ResolveWord(vertex_buffer.first, read);
    if (read_start != 0) {
        auto& indirect = BackStats::shared.list_indirect;
        BackStats::Add(indirect.draw_read_back[static_cast<size_t>(reason)], 1);
        BackStats::Add(indirect.slots_read, reads);
        BackStats::Add(indirect.read_ticks, BackStats::Stamp() - read_start);
    }
}

void RasterizerVulkan::DrawIndirect() {
    // As Draw: a skipped indirect draw is not lent to R (docs/critical-path-study.md 10.27).
    if (VideoCommon::DiagSkip::SkipsDrawAtEntry(diag_skip)) [[unlikely]] {
        NoteDiagSkipped(true);
        return;
    }
    VideoCommon::Bw3EnterReenteringConsumer(render_thread && render_thread->OnRender(),
                                            [this] { FlushPendingBw3Fallbacks(); });
    if (render_thread && !render_thread->OnRender()) [[unlikely]] {
        if (render_thread_on) {
            NoteLend(VideoCommon::RenderView::LendReason::Indirect);
        }
        LendDraw([this] { DrawIndirect(); });
        return;
    }
    if (VideoCommon::DiagSkip::SkipsDraw(diag_skip)) [[unlikely]] {
        NoteDiagSkipped(true);
        return;
    }
    const auto& params = maxwell3d->draw_manager.indirect_state;
    buffer_cache.SetDrawIndirect(&params);
    PrepareDraw(params.is_indexed, true, 1, [this, &params] {
        const auto indirect_buffer = buffer_cache.GetDrawIndirectBuffer();
        const auto& buffer = indirect_buffer.first;
        const auto& offset = indirect_buffer.second;
        if (params.is_byte_count) {
            scheduler.Record([buffer_obj = buffer->Handle(), offset,
                              stride = params.stride](vk::CommandBuffer cmdbuf) {
                cmdbuf.DrawIndirectByteCountEXT(1, 0, buffer_obj, offset, 0,
                                                static_cast<u32>(stride));
            });
            return;
        }
        if (params.include_count) {
            const auto count = buffer_cache.GetDrawIndirectCount();
            const auto& draw_buffer = count.first;
            const auto& offset_base = count.second;
            scheduler.Record([draw_buffer_obj = draw_buffer->Handle(),
                              buffer_obj = buffer->Handle(), offset_base, offset,
                              params](vk::CommandBuffer cmdbuf) {
                if (params.is_indexed) {
                    cmdbuf.DrawIndexedIndirectCount(
                        buffer_obj, offset, draw_buffer_obj, offset_base,
                        static_cast<u32>(params.max_draw_counts), static_cast<u32>(params.stride));
                } else {
                    cmdbuf.DrawIndirectCount(buffer_obj, offset, draw_buffer_obj, offset_base,
                                             static_cast<u32>(params.max_draw_counts),
                                             static_cast<u32>(params.stride));
                }
            });
            return;
        }
        scheduler.Record([buffer_obj = buffer->Handle(), offset, params](vk::CommandBuffer cmdbuf) {
            if (params.is_indexed) {
                cmdbuf.DrawIndexedIndirect(buffer_obj, offset,
                                           static_cast<u32>(params.max_draw_counts),
                                           static_cast<u32>(params.stride));
            } else {
                cmdbuf.DrawIndirect(buffer_obj, offset, static_cast<u32>(params.max_draw_counts),
                                    static_cast<u32>(params.stride));
            }
        });

        // Log indirect draw call
        if (GPU::Logging::IsActive() &&
            Settings::values.gpu_log_vulkan_calls.GetValue()) {
            const std::string log_params = fmt::format("drawCount={}, stride={}",
                params.max_draw_counts, params.stride);
            GPU::Logging::GPULogger::GetInstance().LogVulkanCall(
                params.is_indexed ? "vkCmdDrawIndexedIndirect" : "vkCmdDrawIndirect",
                log_params, VK_SUCCESS);
        }
    });
    buffer_cache.SetDrawIndirect(nullptr);
}

void RasterizerVulkan::DrawTexture() {
    VideoCommon::Bw3EnterReenteringConsumer(render_thread && render_thread->OnRender(),
                                            [this] { FlushPendingBw3Fallbacks(); });
    if (render_thread && !render_thread->OnRender()) [[unlikely]] {
        if (render_thread_on) {
            NoteLend(VideoCommon::RenderView::LendReason::DrawTexture);
        }
        LendDraw([this] { DrawTexture(); });
        return;
    }
    if (render_view) [[unlikely]] {
        ForecastDraw(false, true, nullptr, VideoCommon::RenderView::LendReason::Posted);
    }
    SCOPE_EXIT {
        gpu.TickWork();
    };
    FlushWork();
    // The engine's accumulated writes reach the caches first, as for the other draws.
    gpu_memory->FlushCaching();

    {
        const VideoCommon::BackStats::ScopedSharedTime prepare_time{VideoCommon::BackStats::shared.sample_prepare,
                                                                    VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Queries, VideoCommon::BackStatsSelection::Level::Medium)};
        query_cache.PrepareCounter(VideoCommon::QueryType::ZPassPixelCount64);
    }
    std::scoped_lock l{texture_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark l_mark; // PD2-E4-B2: waits for R check it
    texture_cache.SynchronizeGraphicsDescriptors();
    texture_cache.UpdateRenderTargets(false);

    UpdateDynamicStates(pipeline_cache.CurrentGraphicsPipeline());

    query_cache.NotifySegment(true);
    if (maxwell3d->regs.zpass_pixel_count_enable != 0) {
        query_cache_runtime.SetNextOcclFlagDraw(false);
    }
    query_cache.CounterEnable(VideoCommon::QueryType::ZPassPixelCount64, maxwell3d->regs.zpass_pixel_count_enable);
    const auto& draw_texture_state = maxwell3d->draw_manager.draw_texture_state;
    const auto& sampler = texture_cache.GetSampler(draw_texture_state.src_sampler, false);
    const auto& texture = texture_cache.GetImageView(draw_texture_state.src_texture);
    const auto* framebuffer = texture_cache.GetFramebuffer();

    const bool src_rescaling = texture_cache.IsRescaling() && texture.IsRescaled();
    const bool dst_rescaling = texture_cache.IsRescaling() && framebuffer->IsRescaled();

    const auto ScaleSrc = [&](auto dim_f) -> s32 {
        auto dim = static_cast<s32>(dim_f);
        return src_rescaling ? Settings::values.resolution_info.ScaleUp(dim) : dim;
    };

    const auto ScaleDst = [&](auto dim_f) -> s32 {
        auto dim = static_cast<s32>(dim_f);
        return dst_rescaling ? Settings::values.resolution_info.ScaleUp(dim) : dim;
    };

    Region2D dst_region = {Offset2D{.x = ScaleDst(draw_texture_state.dst_x0),
                                    .y = ScaleDst(draw_texture_state.dst_y0)},
                           Offset2D{.x = ScaleDst(draw_texture_state.dst_x1),
                                    .y = ScaleDst(draw_texture_state.dst_y1)}};
    Region2D src_region = {Offset2D{.x = ScaleSrc(draw_texture_state.src_x0),
                                    .y = ScaleSrc(draw_texture_state.src_y0)},
                           Offset2D{.x = ScaleSrc(draw_texture_state.src_x1),
                                    .y = ScaleSrc(draw_texture_state.src_y1)}};
    Extent3D src_size = {static_cast<u32>(ScaleSrc(texture.size.width)),
                         static_cast<u32>(ScaleSrc(texture.size.height)), texture.size.depth};
    blit_image.BlitColor(framebuffer, texture.RenderTarget(), texture.ImageHandle(),
                         sampler->Handle(), dst_region, src_region, src_size);
}

void RasterizerVulkan::Clear(u32 layer_count) {
    // docs/draw-path-plan.md 32 (PD-2 E5): under render_thread=on the clear is a packet R plays in stream order.
    if (render_thread_on && TryPostClear(layer_count)) {
        return;
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::Clear);
    const VideoCommon::BackStats::ScopedSharedTime clear_time{VideoCommon::BackStats::shared.clear};
    FlushWork();
    gpu_memory->FlushCaching();
    ClearOn(*RenderEngine(), layer_count);
}

bool RasterizerVulkan::PreparesZpass(bool slot_bit, bool register_enabled, std::uint64_t packet) {
    namespace E2SB = VideoCommon::E2SamplesBudget;
    if (E2SB::Diverges(e2_samples_budget, slot_bit, register_enabled)) [[unlikely]] {
        // E's view and R's view of zpass_pixel_count_enable differ (a view sync defect). Prepared anyway when R's register
        // is on: its StartCounter without a preparation would throw in Ledger::Begin with a full tail.
        E2SB::Counters::Add(E2SB::counters.divergences, 1);
        static std::atomic<std::uint64_t> seen{};
        if (const std::uint64_t count = seen.fetch_add(1, std::memory_order_relaxed); count < 8) {
            LOG_ERROR(Render_Vulkan,
                      "[E2SamplesBudget] posted packet {}: E saw zpass {} (charged the samples budget: {}) but R's "
                      "zpass register is {} (must not differ); PrepareCounter runs ({} so far)",
                      packet, slot_bit ? "on" : "off", slot_bit ? "yes" : "no", register_enabled ? "on" : "off",
                      count + 1);
        }
    }
    return E2SB::RenderPrepares(slot_bit, register_enabled);
}

void RasterizerVulkan::ClearOn(Tegra::Engines::Maxwell3D& engine, u32 layer_count, std::optional<bool> posted_charged) {
    // `engine`: R's view engine under render_thread=on (posted, or E with R caught up: the same words), the bound one
    // otherwise. The texture cache, query cache and state tracker already read the view engine under on.
    auto& regs = engine.regs;
    const bool use_color = regs.clear_surface.R || regs.clear_surface.G || regs.clear_surface.B ||
                           regs.clear_surface.A;
    const bool use_depth = regs.clear_surface.Z;
    const bool use_stencil = regs.clear_surface.S;
    if (!use_color && !use_depth && !use_stencil) {
        return;
    }

    // docs/critical-path-study.md 10.40: a posted clear prepares by E's bit; the synchronous path always.
    if (!posted_charged ||
        PreparesZpass(*posted_charged, regs.zpass_pixel_count_enable != 0, VideoCommon::RenderPages::playing_packet)) {
        const VideoCommon::BackStats::ScopedSharedTime prepare_time{VideoCommon::BackStats::shared.sample_prepare,
                                                                    VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Queries, VideoCommon::BackStatsSelection::Level::Medium)};
        query_cache.PrepareCounter(VideoCommon::QueryType::ZPassPixelCount64);
    }
    std::scoped_lock lock{texture_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    // A target the cache creates here and that this clear covers gets no upload (7.10.11, step 1). Every path below
    // then has to record the clear: the returns after this point are for a clear that writes nothing to such a
    // target (no depth or stencil asked, no such aspect) or whose rectangle misses the render area, and
    // MakeClearCover says "does not cover" for all of them.
    const VideoCommon::ClearCover::Clear clear_cover =
        MakeClearCover(regs, layer_count, engine.HostConditionalRendering());
    texture_cache.UpdateRenderTargets(true, &clear_cover);
    const Framebuffer* const framebuffer = texture_cache.GetFramebuffer();
    const VkExtent2D render_area = framebuffer->RenderArea();

    constexpr bool ENABLE_DEFERRED_CLEAR = true;
    const bool color_full_channels = regs.clear_surface.R && regs.clear_surface.G &&
                                     regs.clear_surface.B && regs.clear_surface.A;
    const bool stencil_partial = use_stencil && framebuffer->HasAspectStencilBit() &&
                                 regs.stencil_front_mask != 0xFF && regs.stencil_front_mask != 0;
    const bool ds_used = use_depth || use_stencil;
    const bool ds_deferrable =
        !ds_used || ((!framebuffer->HasAspectDepthBit() || use_depth) &&
                     (!framebuffer->HasAspectStencilBit() || use_stencil) && !stencil_partial);
    u32 up_scale = 1;
    u32 down_shift = 0;
    if (texture_cache.IsRescaling()) {
        up_scale = Settings::values.resolution_info.up_scale;
        down_shift = Settings::values.resolution_info.down_shift;
    }
    VkRect2D default_scissor{};
    default_scissor.offset.x = 0;
    default_scissor.offset.y = 0;
    default_scissor.extent.width = (std::numeric_limits<s32>::max)();
    default_scissor.extent.height = (std::numeric_limits<s32>::max)();

    VkClearRect clear_rect{
        .rect = regs.clear_control.use_scissor ? GetScissorState(regs, 0, up_scale, down_shift)
                                               : default_scissor,
        .baseArrayLayer = regs.clear_surface.layer,
        .layerCount = layer_count,
    };
    const auto clamp_rect_to_render_area = [render_area](VkRect2D& rect) -> bool {
        const auto clamp_axis = [](s32& offset, u32& extent, u32 limit) {
            auto clamp_offset = [&offset, limit]() {
                if (limit == 0) {
                    offset = 0;
                    return;
                }
                offset = std::clamp(offset, 0, static_cast<s32>(limit));
            };

            if (extent == 0) {
                clamp_offset();
                return;
            }
            if (offset < 0) {
                const u32 shrink = (std::min)(extent, static_cast<u32>(-offset));
                extent -= shrink;
                offset = 0;
            }
            if (limit == 0) {
                extent = 0;
                offset = 0;
                return;
            }
            if (offset >= s32(limit)) {
                offset = s32(limit);
                extent = 0;
                return;
            }
            const u64 end_coord = u64(offset) + extent;
            if (end_coord > limit) {
                extent = limit - u32(offset);
            }
        };

        clamp_axis(rect.offset.x, rect.extent.width, render_area.width);
        clamp_axis(rect.offset.y, rect.extent.height, render_area.height);
        return rect.extent.width != 0 && rect.extent.height != 0;
    };
    if (!clamp_rect_to_render_area(clear_rect.rect)) {
        return;
    }

    const bool clear_covers_render_area =
        clear_rect.rect.offset.x == 0 && clear_rect.rect.offset.y == 0 &&
        clear_rect.rect.extent.width >= render_area.width &&
        clear_rect.rect.extent.height >= render_area.height;
    const bool can_defer_clear = ENABLE_DEFERRED_CLEAR && (!regs.clear_control.use_scissor || clear_covers_render_area) &&
                                 regs.clear_surface.layer == 0 &&
                                 !scheduler.IsRenderPassActive() &&
                                 (!use_color || color_full_channels) && ds_deferrable;
    if (!can_defer_clear) {
        // A color-only clear leaves depth and stencil as the pass loaded them (policy feedback_barrier).
        scheduler.RequestRenderpass(framebuffer, use_depth || use_stencil);
    }

    query_cache.NotifySegment(true);
    // Deferred load-op clears have no render pass yet. Starting a query here
    // would begin it outside the pass and end it inside the next draw's pass.
    if (!can_defer_clear && regs.zpass_pixel_count_enable != 0) {
        query_cache_runtime.SetNextOcclFlagDraw(false);
    }
    query_cache.CounterEnable(VideoCommon::QueryType::ZPassPixelCount64,
                              !can_defer_clear && regs.zpass_pixel_count_enable);
    UpdateViewportsState(regs);

    const u32 color_attachment = regs.clear_surface.RT;
    if (use_color && framebuffer->HasAspectColorBit(color_attachment)) {
        const auto format = VideoCore::Surface::PixelFormatFromRenderTargetFormat(regs.rt[color_attachment].format);
        bool is_integer = IsPixelFormatInteger(format);
        bool is_signed = IsPixelFormatSignedInteger(format);
        size_t int_size = PixelComponentSizeBitsInteger(format);
        VkClearValue clear_value{};
        if (!is_integer) {
            std::memcpy(clear_value.color.float32, regs.clear_color.data(), regs.clear_color.size() * sizeof(f32));
        } else if (!is_signed) {
            for (size_t i = 0; i < 4; i++)
                clear_value.color.uint32[i] = u32(f32(u64(int_size) << 1U) * regs.clear_color[i]);
        } else {
            for (size_t i = 0; i < 4; i++)
                clear_value.color.int32[i] = s32(f32(s64(int_size - 1) << 1) * (regs.clear_color[i] - 0.5f));
        }

        if (color_full_channels) {
            if (can_defer_clear) {
                scheduler.DeferColorClear(framebuffer, color_attachment, clear_value);
            } else {
                scheduler.Record([color_attachment, clear_value, clear_rect](vk::CommandBuffer cmdbuf) {
                    const VkClearAttachment attachment{
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .colorAttachment = color_attachment,
                        .clearValue = clear_value,
                    };
                    cmdbuf.ClearAttachments(attachment, clear_rect);
                });
            }
        } else {
            u8 color_mask = u8(regs.clear_surface.R | regs.clear_surface.G << 1 | regs.clear_surface.B << 2 | regs.clear_surface.A << 3);
            Region2D dst_region = {
                Offset2D{.x = clear_rect.rect.offset.x, .y = clear_rect.rect.offset.y},
                Offset2D{.x = clear_rect.rect.offset.x + s32(clear_rect.rect.extent.width),
                         .y = clear_rect.rect.offset.y + s32(clear_rect.rect.extent.height)}};
            blit_image.ClearColor(framebuffer, color_mask, regs.clear_color, dst_region);
        }
    }

    if (!use_depth && !use_stencil) {
        return;
    }
    VkImageAspectFlags aspect_flags = 0;
    if (use_depth && framebuffer->HasAspectDepthBit()) {
        aspect_flags |= VK_IMAGE_ASPECT_DEPTH_BIT;
    }
    if (use_stencil && framebuffer->HasAspectStencilBit()) {
        aspect_flags |= VK_IMAGE_ASPECT_STENCIL_BIT;
    }
    if (aspect_flags == 0) {
        return;
    }

    if (use_stencil && framebuffer->HasAspectStencilBit() && regs.stencil_front_mask != 0xFF &&
        regs.stencil_front_mask != 0) {
        Region2D dst_region = {
            Offset2D{.x = clear_rect.rect.offset.x, .y = clear_rect.rect.offset.y},
            Offset2D{.x = clear_rect.rect.offset.x + s32(clear_rect.rect.extent.width),
                     .y = clear_rect.rect.offset.y + s32(clear_rect.rect.extent.height)}};
        blit_image.ClearDepthStencil(framebuffer, use_depth, regs.clear_depth,
                                     u8(regs.stencil_front_mask), regs.clear_stencil,
                                     regs.stencil_front_func_mask, dst_region);
    } else if (can_defer_clear) {
        VkClearValue ds_value{};
        ds_value.depthStencil.depth = regs.clear_depth;
        ds_value.depthStencil.stencil = regs.clear_stencil;
        scheduler.DeferDepthStencilClear(framebuffer, ds_value);
    } else {
        scheduler.Record([clear_depth = regs.clear_depth, clear_stencil = regs.clear_stencil,
                          clear_rect, aspect_flags](vk::CommandBuffer cmdbuf) {
            VkClearAttachment attachment;
            attachment.aspectMask = aspect_flags;
            attachment.colorAttachment = 0;
            attachment.clearValue.depthStencil.depth = clear_depth;
            attachment.clearValue.depthStencil.stencil = clear_stencil;
            cmdbuf.ClearAttachments(attachment, clear_rect);
        });
    }
}

namespace {
// S16.44 (docs/native-shader-gaps.md): the barrier before a dispatch, direct or indirect, as compute_write_order.h decides
// it. Called after RequestOutsideRenderPassOperationContext.
void RecordDispatchBarrier(Scheduler& scheduler) {
    namespace CWO = ComputeWriteOrder;
    static_assert(CWO::Stage::GraphicsComputeTransfer == vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER &&
                  CWO::Stage::DrawIndirect == VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT &&
                  CWO::Stage::ComputeShader == VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT &&
                  CWO::Stage::AllCommands == VK_PIPELINE_STAGE_ALL_COMMANDS_BIT &&
                  CWO::Access::MemoryRead == VK_ACCESS_MEMORY_READ_BIT &&
                  CWO::Access::MemoryWrite == VK_ACCESS_MEMORY_WRITE_BIT);
    constexpr CWO::Barrier recipe = CWO::kDispatchBarrier;
    scheduler.Record([](vk::CommandBuffer cmdbuf) {
        const VkMemoryBarrier barrier{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = recipe.src_access,
            .dstAccessMask = recipe.dst_access,
        };
        cmdbuf.PipelineBarrier(recipe.src_stage, recipe.dst_stage, 0, barrier);
    });
}
} // Anonymous namespace

// docs/critical-path-study.md 10.153 DC3 with the decisions of 10.168 item 2. The third rule (10.156): new locks, none (R
// takes only the texture cache's, as for a posted draw, never the buffer cache's); new waits, the packet's slot (as a draw's)
// and nothing else (the option A catch-up below is the entry catch-up of before, in fewer dispatches and later); work that
// leaves E, the texture half, the bind and the dispatch's record (to R), while the capture, the buffer half, the scatter's
// record and the marks stay on E.
// DC3-B1 (10.142): every reader of a buffer range, on any thread, decides by the marks E puts at the post (the GPU-written
// marks of the storage binds, set by the buffer half below at E's place in the stream), never by R's state.
bool RasterizerVulkan::TryPostDispatch() {
    namespace RV = VideoCommon::RenderView;
    namespace RT = VideoCommon::RenderThread;
    namespace BackStats = VideoCommon::BackStats;
    RT::ThrowIfFatalHalt();
    auto& counters = RV::posted_dispatch_counters;
    const auto refuse = [](RV::DispatchPostRefusal reason) {
        RV::posted_dispatch_counters.NoteDecision(reason);
        return false;
    };
    // posted_dispatch_on: the policy, render_thread=on and compute_sides=split, settled at creation.
    RV::DispatchPostFacts facts;
    facts.mode = RV::PostedDispatchMode::On;
    facts.split_sides = true;
    // Only E posts, with R's view attached (as BeginPostedPacket).
    facts.view_ready = render_thread->OnLender() && !render_thread->OnRender() && render_view->engine != nullptr &&
                       maxwell3d != nullptr;
    // The posted draw's set (TryPostDraw): what reads E's state from the body, or a statistic that reaches the buffer cache
    // from the texture side.
    facts.diagnostic = diag_skip != VideoCommon::DiagSkip::Mode::Off ||
                       VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed) || BackStats::SidesProbes() ||
                       VideoCommon::CompactTextureStats::Enabled() ||
                       BackStats::Probes(VideoCommon::BackStatsSelection::Group::Descriptors,
                                         VideoCommon::BackStatsSelection::Level::Full) ||
                       BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures,
                                         VideoCommon::BackStatsSelection::Level::Full);
    facts.buffer_sync = Settings::IsGPUFenceBehaviorAccurate();
    facts.indirect =
        kepler_compute->GetIndirectListSlot().has_value() || kepler_compute->GetIndirectComputeAddress().has_value();
    if (const RV::DispatchPostRefusal reason = RV::DecideDispatchPost(facts); reason != RV::DispatchPostRefusal::Posted) {
        return refuse(reason);
    }
    const VideoCommon::BackStats::ScopedSharedTime compute_time{VideoCommon::BackStats::shared.compute};
    // 10.168 item 3: R's native failures reach the shared context at E's next post or catch-up (PD2-E4-B4).
    TakeNativeFailures();
    Scheduler::MarkCappedThread(); // PD2-E4-B3: E's waits past the cap catch the render thread up
    auto& posted = *posted_draws;
    // A shader removal may destroy a pipeline an unplayed packet holds: R plays everything first (as TryPostDraw).
    if (pipeline_cache.HasPendingRemovals()) {
        CatchUpRender(RV::CatchUpSite::Other);
    }
    // 10.168 item 1: E's part of the entry of before is its memory manager's cache; no FlushWork here (R owns draw_counter
    // and closes the packet's submission by MaybeSubmitAfterPlay).
    gpu_memory->FlushCaching();
    ComputePipeline* const pipeline = pipeline_cache.CurrentComputePipeline();
    facts.pipeline_ready = pipeline != nullptr && pipeline->IsBuilt();
    facts.texel_buffers =
        pipeline != nullptr && (pipeline->HasTexelBuffers() || pipeline->HasByteAddressedImages() ||
                                pipeline->HasBufferTextureHandles() ||
                                pipeline->HasDynamicPointerPool() ||
                                pipeline->HasBindlessTextureHeap());
    const auto& qmd = kepler_compute->launch_description;
    const std::array<u32, 3> grid{qmd.grid_dim_x, qmd.grid_dim_y, qmd.grid_dim_z};
    const std::array<u32, 3> max_grid{device.GetMaxComputeWorkGroupCount()};
    facts.grid_in_limits = grid[0] <= max_grid[0] && grid[1] <= max_grid[1] && grid[2] <= max_grid[2];
    if (const RV::DispatchPostRefusal reason = RV::DecideDispatchPost(facts); reason != RV::DispatchPostRefusal::Posted) {
        return refuse(reason);
    }
    // The slot of the next packet must be free before E writes into it.
    const std::uint64_t number = render_thread->Posted() + 1;
    if (number > posted.slots.size()) {
        NoteWaitInsideHalf();
        const TimedWait timed{OtherWaitCounter(RV::OtherWait::PacketSlot), &BackStats::Stamp}; // L4-0
        const auto wait = render_thread->WaitPlayedTimed(number - posted.slots.size());
        // DC3-F1 (10.171 item 3): only a slot R had not freed yet is a wait (every packet past the ring's first lap
        // reached here and was counted before).
        if (wait.waited) {
            RV::PostedDispatchCounters::Add(counters.slot_waits, 1);
        }
        if (wait.slept != 0) {
            RV::CheckCounters::Add(RV::checks.slot_wait_sleep_ticks, wait.slept); // PD2-E5-D1
        }
        RT::ThrowIfFatalHalt();
    }
    PostedSlot& slot = posted.slots[(number - 1) % posted.slots.size()];
    auto& cold = slot.Cold();
    // 10.141: the handle words before the post, with no cache lock held (the capture reads guest memory only).
    pipeline->CaptureForPost(*kepler_compute, *gpu_memory, cold.dispatch_half);
    // 10.141 DC3: each written image's pages, read from its TIC entry, are marked as a blit's surfaces (NoteBlitSurfaces;
    // the position of kind Blit, 10.168 item 4: the sticky kind only exaggerates), so that E's stream writes over them
    // wait for this packet. An entry past the pool, unmapped or naming pages not all mapped refuses the post (what was
    // marked stays: stricter later checks only).
    // DC3-F1 (10.171 item 3, 10.172 item 1): the entry is read as the texture cache reads it (ResolveTextureEntry: the
    // view header, then the image's address and size); one the cache binds the null view for (IsValidEntry, asked of the
    // raw entry as VisitImageView asks it) names no image R writes: nothing is marked and the post is not refused.
    const std::uint64_t generation = gpu_memory->CommandMapGeneration();
    const auto memory_id = gpu_memory->GetID();
    const auto epoch = posted.ledger_marks ? VideoCommon::session_page_ledger.RetireEpoch() : 0;
    const bool native_tiling = gpu_memory->UsesNativeTiling();
    bool images_named = true;
    std::uint64_t written_images = 0;
    std::uint64_t null_entries = 0;
    std::uint64_t marked_pages = 0;
    // 10.172 item 1: the marking's size (pages, always) and time (with the statistics only: one relaxed load off).
    const bool counting_marks = BackStats::Enabled();
    const std::uint64_t marking_start = counting_marks ? BackStats::Stamp() : 0;
    pipeline->ForEachWrittenImageIndex(cold.dispatch_half, [&](u32 index) {
        if (!images_named) {
            return;
        }
        const std::optional<std::uint64_t> entry_address = RV::ComputeTicEntryAddress(cold.dispatch_half.tables, index);
        if (!entry_address || !gpu_memory->GpuToCpuAddress(*entry_address, sizeof(Tegra::Texture::TICEntry))) {
            images_named = false;
            return;
        }
        Tegra::Texture::TICEntry raw_entry{};
        gpu_memory->ReadBlockUnsafe(*entry_address, &raw_entry, sizeof(raw_entry));
        if (!VideoCommon::IsValidEntry(*gpu_memory, raw_entry)) {
            ++null_entries;
            return;
        }
        const auto tic = VideoCommon::TextureViewHeader(raw_entry, native_tiling);
        auto& memo = posted.dispatch_images[index % posted.dispatch_images.size()];
        constexpr auto kind = VideoCommon::PendingKind::Blit;
        ++written_images;
        if (memo.mapping.Same(memory_id, generation, 0) && memo.tic_address == *entry_address && memo.tic == tic) {
            (void)posted.ReuseImageCoverage(memo.surface, epoch, number, kind, counting_marks);
            return;
        }
        const VideoCommon::TextureEntryImage image = VideoCommon::ResolveTextureEntry(raw_entry, native_tiling);
        const std::uint64_t image_size = VideoCommon::CalculateGuestSizeInBytes(image.info);
        PostedDraws::ImageSurface surface;
        std::uint64_t segments = 0;
        images_named = posted.MarkImageSurface(*gpu_memory, image.image_address, image_size, number, kind, surface,
                                               counting_marks, segments, &marked_pages);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (images_named && !surface.ranges.empty() &&
            VideoCommon::RenderPages::GuardStable(generation, gpu_memory->CommandMapGeneration())) {
            memo.mapping.Take(memory_id, generation, 0);
            memo.tic_address = *entry_address;
            memo.tic = tic;
            memo.surface = std::move(surface);
        }
    });
    // Counted at every post attempt that reached the marking, refused after it or not (what was marked stays).
    RV::PostedDispatchCounters::Add(counters.null_entries, null_entries);
    RV::PostedDispatchCounters::Add(counters.marked_pages, marked_pages);
    if (marking_start != 0) {
        RV::PostedDispatchCounters::Add(counters.marking_ticks, BackStats::Stamp() - marking_start);
    }
    // The generation again after the translations (the guard's rule, as NoteBlitSurfaces).
    std::atomic_thread_fence(std::memory_order_acquire);
    facts.written_images_named =
        images_named && VideoCommon::RenderPages::GuardStable(generation, gpu_memory->CommandMapGeneration());
    if (const RV::DispatchPostRefusal reason = RV::DecideDispatchPost(facts); reason != RV::DispatchPostRefusal::Posted) {
        return refuse(reason);
    }
    // PD2-E4-B2: E's half holds the buffer cache's mutex and must not wait for R inside it: descriptor room is made first.
    if (!guest_descriptor_queue.Fits(pipeline->DescriptorEntryCount())) [[unlikely]] {
        RV::PostedDispatchCounters::Add(counters.room_catch_ups, 1);
        CatchUpRender(RV::CatchUpSite::DescriptorRoom);
    }
    // PD2-E4-B3: a caught-up moment before E stamps for this dispatch moves the cap to the open tick (the first arms it);
    // from here to the post no submission (E stamps ticks for the dispatch's buffers and staging).
    if (render_thread->CaughtUp()) {
        capped_ticks.Arm(scheduler.CurrentTick());
    }
    submit_gate.BeginPrepare();
    struct PrepareScope {
        RT::SubmitGate& gate;
        bool open{true};
        void End() {
            if (std::exchange(open, false)) {
                gate.EndPrepare();
            }
        }
        ~PrepareScope() {
            End();
        }
    } prepare{submit_gate};
    slot.kind = RV::PacketKind::Dispatch;
    slot.rasterizer = this;
    slot.pipeline = nullptr;
    slot.compute_pipeline = pipeline;
    slot.number = number;
    slot.grid = grid;
    slot.native_dispatch = kepler_compute->IsNativeMode();
    slot.early_flush = false;
    slot.cont.commands.Begin(number);
    slot.cont.retained_wfi_joins.clear();
    slot.cont.number = number;
    slot.cont.replayed = false;
    slot.cont.descriptor_data = nullptr;
    slot.cont.draw_start = nullptr;
    cold.after_commands.Begin(number);
    slot.configured = false;
    const bool writes_storage = pipeline->WritesStorage();
    std::exception_ptr half_error; ///< a Shader::Exception of E's half: posted with its commands, rethrown after
    bool list_pending = false;
    bool early_pending = false;
    {
        // E's half: the buffer side and the scatter, each segment detached into the slot, inside the prepare gate and one
        // SetDeferRetireWaits (DC3-B2).
        std::scoped_lock lock{buffer_cache.mutex};
        const RT::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        buffer_cache.runtime.BeginStorageBatch(kepler_compute->IsNativeMode());
        buffer_cache.BeginListCopyProducer();
        RenderHalves::phase = RenderHalves::Phase::EHalf;
        RenderHalves::continuation = &slot.cont;
        VideoCommon::RenderPages::preparing_packet = slot.number;
        buffer_cache.runtime.SetDeferRetireWaits(true); // PD2-E4-B3: nothing in the half waits for a tick
        SCOPE_EXIT {
            VideoCommon::RenderPages::preparing_packet = 0;
            buffer_cache.runtime.SetDeferRetireWaits(false);
            RenderHalves::continuation = nullptr;
            RenderHalves::phase = RenderHalves::Phase::Whole;
            buffer_cache.EndListCopyProducer();
        };
        namespace BC = VideoCommon::BufferCommands;
        // A forced replay inside the half reached the scheduler on E: the line's alarm (counted with the statistics on).
        const bool counting = VideoCommon::BackStats::Enabled();
        const auto forced = [] {
            u64 total = 0;
            for (const u64 count : BC::stats.forced) {
                total += count;
            }
            return total;
        };
        const u64 forced_before = counting ? forced() : 0;
        std::optional<BufferCacheRuntime::DrawCommandsScope> scope;
        const auto detach_into = [&scope](BC::SlotCommands& commands) {
            if (scope) {
                (void)scope->Detach(commands.Target());
                scope.reset();
            }
        };
        try {
            RV::PreparePostedDispatch(
                [&] {
                    scope.emplace(buffer_cache.runtime);
                    pipeline->ConfigureBufferHalf(scheduler, buffer_cache, cold.dispatch_half);
                },
                [&] { detach_into(slot.cont.commands); },
                [&] {
                    // After the dispatch on R: scatter of written grouped storage plus early readback copies so E
                    // does not catch R up after every posted dispatch.
                    scope.emplace(buffer_cache.runtime);
                    buffer_cache.runtime.FlushStorageWrites();
                    if (!buffer_cache.DownloadLotsPositional() && buffer_cache.HasEarlyPending()) {
                        slot.early_flush = buffer_cache.RecordEarlyDownloads();
                    }
                },
                [&] { detach_into(cold.after_commands); });
            slot.configured = true;
        } catch (const Shader::Exception&) {
            half_error = std::current_exception();
        } catch (...) {
            // Anything else leaves E's runtime with commands no packet carries: the session stops (as a posted WFI's).
            RT::PublishFatalHalt();
            slot.cont.commands.Begin(number);
            cold.after_commands.Begin(number);
            LOG_CRITICAL(Render_Vulkan, "[PostedDispatch] the buffer half failed after opening its command scope");
            throw;
        }
        if (counting) {
            RV::PostedDispatchCounters::Add(counters.replayed_early, forced() - forced_before);
        }
        // 10.168 item 2 (option A): what this dispatch leaves to record after it, read under the lock it was made in.
        list_pending = buffer_cache.HasPendingListCopies();
        early_pending = buffer_cache.HasEarlyPending();
    }
    if (slot.configured) {
        // DC3-B4: the compute TIC and TSC R reads join the guarded pools, this packet their last use.
        posted.NoteComputePools(*gpu_memory, cold.dispatch_half.tables, number);
        if (posted.track_pending_targets && written_images > 0) {
            posted.pending_target_exclusions.RecordWildcard(number);
        }
    }
    // PD2-CARRY: the pending resets and reports ride in this packet (R plays them first).
    const bool took_carried = !posted.pending_carried.Empty();
    if (took_carried) {
        posted.pending_carried.TakeAll(slot.carried);
        RV::CheckCounters::Add(RV::checks.carried_in_other, slot.carried.Size());
    } else {
        slot.carried.Clear();
    }
    const std::uint64_t posted_number = render_thread->Post(&RasterizerVulkan::PlayPosted, &slot);
    if (took_carried) {
        posted.has_pending_carried.store(false, std::memory_order_release); // after the post (see TryPostDraw)
    }
    prepare.End(); // the packet is known to R: a submission now waits for it (MaybeSubmitAfterPlay)
    // DC3-B1 item 2: storage written by the dispatch reaches guest memory through this packet; a list cut of the split's
    // front waits up to it (N1). 10.168 item 4: its ranges raise no pending position (no reader asks for that kind yet).
    if (writes_storage && posted_number != 0) {
        render_thread->PublishGuestWriteMark(posted_number);
    }
    counters.NoteDecision(RV::DispatchPostRefusal::Posted);
    RV::PostedDispatchCounters::Add(counters.written_images, written_images);
    if (BackStats::Enabled()) {
        BackStats::NoteWorkOutcome(VideoCommon::WorkOutcomes::Event::DispatchRecorded);
    }
    if (half_error) {
        // As the path of before: the exception reaches the engine (native mode: the dispatch refused, logged there); the
        // list copies and early downloads stay queued for the next producer.
        RV::PostedDispatchCounters::Add(counters.e_half_failed, 1);
        std::rethrow_exception(half_error);
    }
    // 10.168 item 2, option A: the copies of the list pages the dispatch wrote and the early downloads pending must enter
    // the scheduler after its commands. E catches R up with no lock held, then records them as the path of before does.
    const RV::DispatchCatchUp catch_up = RV::DecideDispatchCatchUp(list_pending, early_pending);
    if (catch_up != RV::DispatchCatchUp::None) {
        counters.NoteCatchUp(catch_up);
        CatchUpRender(RV::CatchUpSite::DispatchCompute);
        bool flush = false;
        {
            std::scoped_lock lock{buffer_cache.mutex};
            const RT::CacheLockMark lock_mark;
            const bool list_flush = buffer_cache.RecordListedPageCopies();
            const bool early_flush = buffer_cache.RecordEarlyDownloads();
            flush = VideoCommon::DiagCeiling::Flushes(diag_ceiling, early_flush, list_flush);
            NoteDiagCeilingSkipped(VideoCommon::DiagCeiling::CountsSkippedFlush(diag_ceiling, early_flush, list_flush));
        }
        if (flush) {
            // R caught up: E owns the scheduler again, as on the path of before (docs/draw-path-plan.md 32.42).
            const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::DispatchListCopies};
            scheduler.Flush();
        }
    }
    return true;
}

void RasterizerVulkan::PlayDispatch(PostedSlot& slot) {
    namespace RV = VideoCommon::RenderView;
    namespace RP = VideoCommon::RenderPages;
    auto& counters = RV::posted_dispatch_counters;
    Scheduler::MarkCappedThread(); // the render thread records: its waits follow the cap
    RP::playing_packet = slot.number;
    SCOPE_EXIT {
        RP::playing_dispatch = false;
        RP::playing_packet = 0;
    };
    // PD2-E4-B3: until Done below, a wait R makes publishes no cap; the submission comes after every command of the packet.
    VideoCommon::RenderThread::RenderCap::Played played;
    SCOPE_EXIT {
        MaybeSubmitAfterPlay(slot.number, slot.early_flush);
    };
    std::unique_lock texture_lock{texture_cache.mutex, std::defer_lock};
    std::optional<VideoCommon::RenderThread::CacheLockMark> lock_mark; // PD2-E4-B2: waits for R check it
    RV::PlayPostedDispatch(
        [&] { PlayCarried(slot); }, // PD2-CARRY: before the lock, as a posted draw's
        [&] {
            // Under the texture cache's lock only, as a posted draw's half (never the buffer cache's).
            texture_lock.lock();
            lock_mark.emplace();
            buffer_cache.runtime.ReplayDetached(slot.cont.commands.For(slot.number), {}, slot.number);
        },
        [&] {
            if (!slot.configured) {
                return false; // E's half threw: counted and rethrown there; only its commands are replayed
            }
            RP::playing_dispatch = true;
            bool configured = false;
            try {
                configured = slot.compute_pipeline->ConfigureTextureHalf(scheduler, texture_cache, slot.cold->dispatch_half);
            } catch (const Shader::Exception& exception) {
                static std::atomic<u64> failures{};
                if (const u64 count = ++failures; count <= 8 || std::has_single_bit(count)) {
                    LOG_ERROR(Render_Vulkan, "Compute descriptor binding failed on a posted dispatch: {} ({} so far)",
                              exception.what(), count);
                }
            }
            RP::playing_dispatch = false;
            return configured;
        },
        [&] {
            scheduler.RequestOutsideRenderPassOperationContext();
            RecordDispatchBarrier(scheduler);
            scheduler.Record([pipeline = slot.compute_pipeline, dim = slot.grid](vk::CommandBuffer cmdbuf) {
                if (!pipeline->IsBound()) {
                    return;
                }
                cmdbuf.Dispatch(dim[0], dim[1], dim[2]);
            });
            scheduler.NoteComputeDispatch();
            if (GPU::Logging::IsActive() && Settings::values.gpu_log_vulkan_calls.GetValue()) {
                GPU::Logging::GPULogger::GetInstance().LogVulkanCall(
                    "vkCmdDispatch",
                    fmt::format("groupCountX={}, groupCountY={}, groupCountZ={}", slot.grid[0], slot.grid[1],
                                slot.grid[2]),
                    VK_SUCCESS);
            }
        },
        [&] {
            if (!slot.configured) {
                return;
            }
            // As Configure's false on the path of before: counted, with the health sign; in native mode the failure goes
            // to E, the owner of the shared native context, which sets the flag at its next post or catch-up (10.168
            // item 3, PD2-E4-B4). Residual risk, as the draw's: the engine already answered this dispatch true.
            RV::PostedDispatchCounters::Add(counters.play_failed, 1);
            VideoCommon::NoteHealth(VideoCommon::HealthSign::DispatchConfigure);
            if (slot.native_dispatch) {
                RV::PostedDispatchCounters::Add(counters.native_failures, 1);
                native_failures.fetch_add(1, std::memory_order_release);
            }
        },
        [&] {
            // The scatter of written grouped storage, after the dispatch (DC3-B2: the joins of retained buffers recorded
            // with the packet's last commands).
            buffer_cache.runtime.ReplayDetached(slot.cold->after_commands.For(slot.number), slot.cont.retained_wfi_joins,
                                                slot.number);
        },
        [&] { played.Done(); });
}

void RasterizerVulkan::DispatchCompute() {
    FlushPendingBw3Fallbacks();
    DiagDelaySpin(DiagDelayBackUs());
    // docs/critical-path-study.md 10.153 DC3: a posted dispatch does not catch R up; a refusal takes the path of before.
    if (posted_dispatch_on && TryPostDispatch()) {
        return;
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::DispatchCompute);
    if (VideoCommon::DiagSkip::SkipsDispatch(diag_skip)) [[unlikely]] {
        NoteDiagSkipped(false);
        return;
    }
    namespace BackStats = VideoCommon::BackStats;
    using WorkEvent = VideoCommon::WorkOutcomes::Event;
    bool outcome_noted = false;
    SCOPE_EXIT {
        if (BackStats::Enabled() && !outcome_noted) {
            BackStats::NoteWorkOutcome(WorkEvent::DispatchException);
        }
    };
    const auto command_work_begin = VideoCommon::CmdDiag::BeginWork();
    SCOPE_EXIT {
        if (command_work_begin != VideoCommon::CmdDiag::MaxEvidence)
            VideoCommon::CmdDiag::Outcome(false, command_work_begin);
    };
    const auto note_outcome = [&](WorkEvent event) {
        VideoCommon::CmdDiag::Outcome(event == WorkEvent::DrawRecorded || event == WorkEvent::DispatchRecorded, command_work_begin);
        if (BackStats::Enabled()) {
            BackStats::NoteWorkOutcome(event);
            if (event == WorkEvent::DispatchRecorded && kepler_compute->IsNativeMode() &&
                BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium storage line (3.38)
                BackStats::Add(BackStats::shared.native_dispatches, 1);
            }
            outcome_noted = true;
        }
    };
    const VideoCommon::BackStats::ScopedSharedTime compute_time{VideoCommon::BackStats::shared.compute};
    if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Medium)) { // "draws since the last compute dispatch", medium (3.38)
        VideoCommon::BackStats::draw_thread.last_compute_serial = VideoCommon::BackStats::draw_thread.draw_serial;
    }
    FlushWork();
    gpu_memory->FlushCaching();

    ComputePipeline* const pipeline{pipeline_cache.CurrentComputePipeline()};
    if (!pipeline) {
        // R5 (docs/architecture-plan.md 12.6.6): the refusals of a dispatch, each in its own branch.
        VideoCommon::NoteHealth(VideoCommon::HealthSign::DispatchNoPipeline);
        note_outcome(WorkEvent::DispatchNoPipeline);
        if (kepler_compute->IsNativeMode()) throw Shader::RuntimeError("Native compute pipeline unavailable");
        return;
    }
    // docs/draw-path-plan.md 32.42 (LW-2 step a): the copies of the list pages this dispatch writes are recorded after it
    // (below, under the locks) and the chunk is flushed once the locks are released (PD2-E4-B2), so their tick is
    // submitted before the front, which drains E, can wait for it. Declared before the locks: it runs after them.
    bool flush_list_copies = false;
    SCOPE_EXIT {
        if (flush_list_copies) {
            const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::DispatchListCopies}; // EDEN_LOT_CENSUS (SB1)
            scheduler.Flush();
        }
    };
    // docs/critical-path-study.md 10.141 DC1, statistics only (compute_sides=split): the census of what DC3 would refuse,
    // noted once the dispatch is recorded (the list page copies and early downloads are known after it).
    const bool split_sides = Core::Policy::Session().compute_sides == Core::Policy::ComputeSides::Split;
    std::optional<VideoCommon::RenderView::DispatchCensusFacts> census;
    if (split_sides && BackStats::Enabled()) {
        census.emplace();
        census->texel_buffers = pipeline->HasTexelBuffers() || pipeline->HasByteAddressedImages() ||
                                pipeline->HasBufferTextureHandles() ||
                                pipeline->HasDynamicPointerPool() ||
                                pipeline->HasBindlessTextureHeap();
        census->pipeline_not_built = !pipeline->IsBuilt();
        census->buffer_sync = Settings::IsGPUFenceBehaviorAccurate();
        // The posted draw's set (TryPostDraw): what reads E's state from the body, or a statistic that reaches the
        // buffer cache from the texture side.
        census->diagnostic = diag_skip != VideoCommon::DiagSkip::Mode::Off ||
                             VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed) || BackStats::SidesProbes() ||
                             VideoCommon::CompactTextureStats::Enabled() ||
                             BackStats::Probes(VideoCommon::BackStatsSelection::Group::Descriptors,
                                               VideoCommon::BackStatsSelection::Level::Full) ||
                             BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures,
                                               VideoCommon::BackStatsSelection::Level::Full);
        census->render_view_missing = !render_thread_on || render_view == nullptr || render_view->engine == nullptr;
    }
    std::scoped_lock lock{texture_cache.mutex, buffer_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    std::optional<ByteAddressedShadow> byte_addressed_shadow;
    buffer_cache.runtime.BeginStorageBatch(kepler_compute->IsNativeMode());
    buffer_cache.BeginListCopyProducer();
    bool dispatched = false;
    SCOPE_EXIT {
        if (byte_addressed_shadow) {
            texture_cache_runtime.RetireByteAddressedShadow(*byte_addressed_shadow);
        }
        if (dispatched) {
            texture_cache.MarkBindlessHeapDirty();
            buffer_cache.runtime.FlushStorageWrites();
        }
        buffer_cache.EndListCopyProducer();
        // Not while an exception unwinds: the pages stay queued and the next producer copies them (a copy taken later
        // still stands for its producer's mutation count, so a write in between makes it stale).
        if (std::uncaught_exceptions() == 0) {
            const bool list_flush = buffer_cache.RecordListedPageCopies();
            flush_list_copies = list_flush;
            // docs/draw-path-plan.md 32.188 (native_read_back=trap-early): the copies of what the dispatch wrote over the
            // pages read before, right behind it (R caught up at the entry: nothing posted to it is left unrecorded).
            // diag_ceiling=early-no-flush (critical-path-study.md 10.3) leaves out only the flush the early copies add.
            if (dispatched) {
                // DC3-B3 (10.142): the refusal is a pending early download, recorded or dropped by the bound.
                const bool early_pending = census && buffer_cache.HasEarlyPending();
                const bool early_flush = buffer_cache.RecordEarlyDownloads();
                flush_list_copies = VideoCommon::DiagCeiling::Flushes(diag_ceiling, early_flush, list_flush);
                NoteDiagCeilingSkipped(VideoCommon::DiagCeiling::CountsSkippedFlush(diag_ceiling, early_flush, list_flush));
                if (census) {
                    census->list_page = list_flush;
                    census->early_download = early_pending;
                    VideoCommon::RenderView::compute_sides_counters.NoteDispatch(
                        VideoCommon::RenderView::DispatchRefusals(*census));
                }
            }
        }
    };
    // docs/critical-path-study.md 10.141 DC1 (compute_sides): the order of the configuration's parts; a pipeline with texel
    // buffers stays joint.
    const VideoCommon::RenderView::ComputeSidesPlan sides_plan = VideoCommon::RenderView::DecideComputeSides(
        static_cast<VideoCommon::RenderView::ComputeSidesMode>(Core::Policy::Session().compute_sides),
        pipeline->HasTexelBuffers() || pipeline->HasByteAddressedImages() ||
            pipeline->HasBufferTextureHandles() || pipeline->HasDynamicPointerPool() ||
            pipeline->HasBindlessTextureHeap());
    if (census) {
        VideoCommon::RenderView::compute_sides_counters.NotePlan(sides_plan.reason);
    }
    if (!pipeline->Configure(*kepler_compute, *gpu_memory, scheduler, buffer_cache,
                             texture_cache, sides_plan.mode, &texture_cache_runtime,
                             &byte_addressed_shadow)) {
        VideoCommon::NoteHealth(VideoCommon::HealthSign::DispatchConfigure);
        note_outcome(WorkEvent::DispatchConfigure);
        if (kepler_compute->IsNativeMode()) throw Shader::RuntimeError("Native compute resources unavailable");
        return;
    }

    const auto& qmd{kepler_compute->launch_description};
    if (const std::optional<u32> list_slot = kepler_compute->GetIndirectListSlot()) [[unlikely]] {
        // docs/critical-path-study.md 8.6, SL-5: the grid is a carried entry's words, which the host GPU copied into the
        // slot at the entry's place (in the dispatch form, DispatchNativeCompute's masks applied).
        if (census) {
            census->indirect = true;
        }
        const std::pair<VkBuffer, VkDeviceSize> arguments =
            list_slots ? list_slots->DispatchArguments(*list_slot) : std::pair{VkBuffer{VK_NULL_HANDLE}, VkDeviceSize{}};
        const VkBuffer slot_buffer = arguments.first;
        const VkDeviceSize slot_offset = arguments.second;
        if (slot_buffer == VK_NULL_HANDLE) {
            static std::atomic<u64> refusals{};
            if (const u64 count = ++refusals; count <= 8 || std::has_single_bit(count)) {
                LOG_ERROR(Render_Vulkan, "[ListIndirect] dispatch skipped: no slot buffer for slot {} ({} so far)",
                          *list_slot, count);
            }
            VideoCommon::NoteHealth(VideoCommon::HealthSign::DispatchConfigure);
            note_outcome(WorkEvent::DispatchConfigure);
            return;
        }
        scheduler.RequestOutsideRenderPassOperationContext();
        RecordDispatchBarrier(scheduler);
        scheduler.Record([pipeline, slot_buffer, slot_offset,
                          byte_addressed_shadow](vk::CommandBuffer cmdbuf) {
            if (!pipeline->IsBound()) {
                return;
            }
            if (byte_addressed_shadow) {
                TextureCacheRuntime::CopyByteAddressedShadow(cmdbuf, *byte_addressed_shadow, false);
            }
            cmdbuf.DispatchIndirect(slot_buffer, slot_offset);
            if (byte_addressed_shadow) {
                TextureCacheRuntime::CopyByteAddressedShadow(cmdbuf, *byte_addressed_shadow, true);
            }
        });
        scheduler.NoteComputeDispatch();
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
            BackStats::Add(BackStats::shared.list_indirect.indirect_dispatches, 1);
        }
        note_outcome(WorkEvent::DispatchRecorded);
        dispatched = true;
        return;
    }
    auto indirect_address = kepler_compute->GetIndirectComputeAddress();
    if (indirect_address) {
        // DispatchIndirect
        if (census) {
            census->indirect = true;
        }
        // Observation 2 of docs/gpu-contract-inventory.md 7.10.18: the host reads the dispatch arguments from the
        // buffer synchronized below from the guest memory.
        VideoCommon::DiscardWatch::ObserveGpuRead(*gpu_memory, *indirect_address, 12,
                                                  VideoCommon::DiscardWatch::Reader::DispatchIndirect);
        static constexpr auto sync_info = VideoCommon::ObtainBufferSynchronize::FullSynchronize;
        const auto post_op = VideoCommon::ObtainBufferOperation::DiscardWrite;
        const auto [buffer, offset] =
            buffer_cache.ObtainBuffer(*indirect_address, 12, sync_info, post_op);
        if (!buffer || buffer->Handle() == VK_NULL_HANDLE) {
            // An unmapped indirect address on a device with nullDescriptor: there is no argument buffer to dispatch from.
            // Counted as a configure refusal (no new outcome bucket for a Fritchii 763871b7 port); the log is thinned.
            static std::atomic<u64> refusals{};
            if (const u64 count = ++refusals; count <= 8 || std::has_single_bit(count)) {
                LOG_ERROR(Render_Vulkan, "DispatchIndirect skipped: no buffer behind the indirect address {:#x} ({} so far)",
                          *indirect_address, count);
            }
            VideoCommon::NoteHealth(VideoCommon::HealthSign::DispatchConfigure);
            note_outcome(WorkEvent::DispatchConfigure);
            return;
        }
        scheduler.RequestOutsideRenderPassOperationContext();
        RecordDispatchBarrier(scheduler);
        scheduler.Record([pipeline, indirect_buffer = buffer->Handle(),
                          indirect_offset = offset](vk::CommandBuffer cmdbuf) {
            if (!pipeline->IsBound()) {
                return;
            }
            cmdbuf.DispatchIndirect(indirect_buffer, indirect_offset);
        });
        scheduler.NoteComputeDispatch();
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium compute write order line (3.38)
            BackStats::Add(BackStats::shared.indirect_dispatches, 1);
        }
        note_outcome(WorkEvent::DispatchRecorded);
        dispatched = true;
        return;
    }
    const std::array<u32, 3> dim{qmd.grid_dim_x, qmd.grid_dim_y, qmd.grid_dim_z};
    const std::array<u32, 3> max_dim{device.GetMaxComputeWorkGroupCount()};
    if (dim[0] > max_dim[0] || dim[1] > max_dim[1] || dim[2] > max_dim[2]) {
        VideoCommon::NoteHealth(VideoCommon::HealthSign::DispatchGridLimit);
        note_outcome(WorkEvent::DispatchGridLimit);
        return;
    }
    scheduler.RequestOutsideRenderPassOperationContext();
    RecordDispatchBarrier(scheduler);
    scheduler.Record([pipeline, dim, byte_addressed_shadow](vk::CommandBuffer cmdbuf) {
        if (!pipeline->IsBound()) {
            return;
        }
        if (byte_addressed_shadow) {
            TextureCacheRuntime::CopyByteAddressedShadow(cmdbuf, *byte_addressed_shadow, false);
        }
        cmdbuf.Dispatch(dim[0], dim[1], dim[2]);
        if (byte_addressed_shadow) {
            TextureCacheRuntime::CopyByteAddressedShadow(cmdbuf, *byte_addressed_shadow, true);
        }
    });
    scheduler.NoteComputeDispatch();
    note_outcome(WorkEvent::DispatchRecorded);
    dispatched = true;

    // Log compute dispatch
    if (GPU::Logging::IsActive() &&
        Settings::values.gpu_log_vulkan_calls.GetValue()) {
        const std::string params = fmt::format("groupCountX={}, groupCountY={}, groupCountZ={}",
            dim[0], dim[1], dim[2]);
        GPU::Logging::GPULogger::GetInstance().LogVulkanCall(
            "vkCmdDispatch", params, VK_SUCCESS);
    }
}

void RasterizerVulkan::ResetCounter(VideoCommon::QueryType type) {
    if (render_thread_on && TryPostReset(type)) {
        return;
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::Query);
    switch (type) {
    case VideoCommon::QueryType::ZPassPixelCount64:
    case VideoCommon::QueryType::StreamingByteCount:
    case VideoCommon::QueryType::StreamingPrimitivesSucceeded:
    case VideoCommon::QueryType::VtgPrimitivesOut:
        query_cache.CounterReset(type);
        return;
    default:
        LOG_DEBUG(Render_Vulkan, "Unimplemented counter reset={}", type);
        return;
    }
}

void RasterizerVulkan::NoteSamplesSyncRange(std::optional<DAddr> address, std::size_t width) {
    static_assert(VideoCommon::RenderView::WfiSyncPages::PageSize == Core::DEVICE_PAGESIZE);
    if (posted_draws->wfi_sync_pages.Note(address, width) && VideoCommon::BackStats::Enabled()) {
        namespace RV = VideoCommon::RenderView;
        RV::CheckCounters::Add(RV::checks.wfi_page_budget_exceeded, 1);
    }
}

namespace {
/// docs/critical-path-study.md 10.129 Q1: the FencesDelayed() answer of a Payload report with a fence that
/// TryPayloadQueryOnEngine decided on, for the wrappers of FenceManager::SignalFenceCoalesced* to take (render_view.h
/// HandedFenceDecision). Per thread: it is set and taken inside one CounterReportAt on E.
thread_local VideoCommon::RenderView::HandedFenceDecision handed_fence_decision;
} // namespace

/// What DecideExactFlush and DecidePayloadOnEngine ask of E's bookkeeping, one range, read only when asked (E's only).
struct RasterizerVulkan::QueryFlushProbe {
    RasterizerVulkan& r;
    DAddr addr;
    u64 size;
    /// docs/critical-path-study.md 10.163 U4: the image, pool and render target questions answered by the page ledger
    /// (render_marks=ledger, and verify's second answer) instead of the sticky marks. R's played count is read before the
    /// positions (an older reference only waits longer); a ledger part missing answers "used".
    bool ledger{};
    [[nodiscard]] bool rt_marking_uncertain() const {
        return r.posted_draws->rt_marking_uncertain;
    }
    [[nodiscard]] bool any_image() const {
        if (!ledger) {
            return r.posted_draws->marks.AnyImage(addr, size);
        }
        const auto& book = VideoCommon::session_page_ledger;
        const VideoCommon::LiveImagePages* const live = book.LiveImages();
        const VideoCommon::PendingPositions* const pending = book.Pending();
        return live == nullptr || pending == nullptr ||
               VideoCommon::RenderMarks::LedgerImage(*live, *pending, addr, size, r.render_thread->Played());
    }
    [[nodiscard]] bool any_pool() const {
        if (!ledger) {
            return r.posted_draws->marks.AnyPool(addr, size);
        }
        const std::uint64_t played = r.render_thread->Played();
        const VideoCommon::PendingPositions* const pending = VideoCommon::session_page_ledger.Pending();
        // The kept pools' last uses are E's, as this probe (10.153: a kept pool does not raise its pages at each post).
        return pending == nullptr || VideoCommon::RenderMarks::LedgerPool(*pending, addr, size, played) ||
               r.posted_draws->pools.PendingUpTo(addr, size, played) != 0;
    }
    [[nodiscard]] bool any_render_target() const {
        if (!ledger) {
            return r.posted_draws->marks.AnyRenderTarget(addr, size);
        }
        const VideoCommon::PendingPositions* const pending = VideoCommon::session_page_ledger.Pending();
        return pending == nullptr ||
               VideoCommon::RenderMarks::LedgerRenderTarget(*pending, addr, size, r.render_thread->Played());
    }
    [[nodiscard]] bool pending_posted_query() const {
        return r.posted_draws->posted_queries.HasPending(addr, size, r.render_thread->Played());
    }
    [[nodiscard]] bool active_query() const {
        return r.query_cache.HasActiveQueryInRange(addr, size);
    }
    /// A range past the address space answers true there (the caller cannot rule it out).
    [[nodiscard]] bool any_gpu_written_page() const {
        return VideoCommon::SessionGpuWrittenPages().Any(addr, size);
    }
};

bool RasterizerVulkan::ReportAt(DAddr device_addr, VideoCommon::QueryType type, VideoCommon::QueryPropertiesFlags flags,
                                u32 payload, u32 subreport, bool fences_delayed) {
    if (posted_draws != nullptr) {
        const bool has_timestamp = True(flags & VideoCommon::QueryPropertiesFlags::HasTimeout);
        posted_draws->marks.MarkQuery(device_addr, has_timestamp ? 16 : sizeof(u32));
    }
    const bool fence = True(flags & VideoCommon::QueryPropertiesFlags::IsAFence);
    if (fence) {
        // CounterReportAt hands the report to a coalesced signal, whose wrapper takes this answer instead of reading the
        // settings (SignalFenceCoalesced*): the report and its signal act on one decision (10.135 Q1-B1).
        handed_fence_decision.Hand(fences_delayed);
    }
    SCOPE_EXIT {
        // Whatever the report did, nothing stays handed for the next signal on this thread.
        if (handed_fence_decision.Drop()) [[unlikely]] {
            // Nothing failed silently: the report did not reach a coalesced signal. It ran as CounterReportAt chose.
            VideoCommon::RenderView::CheckCounters::Add(VideoCommon::RenderView::checks.payload_fence_unhanded, 1);
            static Common::LogBudget budget{16};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(Render_Vulkan,
                          "[RenderThread] a report with a fence at {:#x} did not reach a coalesced signal; its fence "
                          "decision was not taken ({} so far)",
                          device_addr, note.total);
            }
        }
    };
    return query_cache.CounterReportAt(device_addr, type, flags, payload, subreport, fences_delayed);
}

bool RasterizerVulkan::TryPayloadQueryOnEngine(DAddr device_addr, VideoCommon::QueryType type,
                                               VideoCommon::QueryPropertiesFlags flags, u32 payload, u32 subreport,
                                               std::optional<PayloadVerifyRead>& verify_read) {
    // payload_query_on_engine=on (docs/critical-path-study.md 10.125 P1): a Payload report that is not a fence is
    // published at once by PublishEarly on E's guest streamer (R never touches it). It goes on without catching R up when
    // R cannot still write or read its bytes: no samples report accepted there that R has not run or that has not landed
    // (the maps of exact_query_flush, which must not be off), and no image, pool or render target a posted packet uses.
    // With a timeout the report is 16 bytes, the widest verify reads.
    const u64 bytes = True(flags & VideoCommon::QueryPropertiesFlags::HasTimeout)
                          ? VideoCommon::RenderView::PayloadReportMaxBytes
                          : sizeof(u32);
    VideoCommon::RenderView::PayloadOnEngineInputs in;
    in.enabled = payload_query_on_engine != VideoCommon::RenderView::PayloadOnEngineMode::Off;
    in.exact_query_flush = exact_query_flush != ExactQueryFlushMode::Off;
    in.payload = type == VideoCommon::QueryType::Payload;
    in.fence = True(flags & VideoCommon::QueryPropertiesFlags::IsAFence);
    // Q1 (10.129): a report with a fence is a candidate only in mode fence, with the fences not delayed and the coalesced
    // signal not reaching R. The answer is read here, once for this report, and travels on: it is handed to the wrapper of
    // SignalFenceCoalesced below, which gives it to the fence manager without reading the settings again.
    in.fence_on_engine = payload_query_on_engine == VideoCommon::RenderView::PayloadOnEngineMode::Fence;
    in.coalesced_signal_none = coalesced_signal_wait == VideoCommon::RenderView::CoalescedSignalWaitMode::None;
    in.fences_delayed = in.fence && in.fence_on_engine ? VideoCommon::FencesDelayed() : false;
    in.query_ordering_accurate = VideoCommon::IsHighAccuracyPart(VideoCommon::HighAccuracyPart::QueryOrdering);
    in.on_lender = render_thread && render_thread->OnLender();
    in.on_render = render_thread && render_thread->OnRender();
    in.fatal_halt = VideoCommon::RenderThread::fatal_halt.load(std::memory_order_acquire);
    namespace RM = VideoCommon::RenderMarks;
    // 10.163 U4: render_marks=ledger asks the page ledger; verify decides by the sticky marks and compares.
    const bool on_engine = VideoCommon::RenderView::DecidePayloadOnEngine(
        in, QueryFlushProbe{*this, device_addr, bytes, render_marks == RM::Mode::Ledger});
    if (render_marks == RM::Mode::Verify && in.enabled) { // with the policy off no mark is asked
        CompareConsumer(RM::Consumer::PayloadOnEngine, on_engine,
                        VideoCommon::RenderView::DecidePayloadOnEngine(in, QueryFlushProbe{*this, device_addr, bytes, true}));
    }
    const VideoCommon::RenderView::PayloadRoute route =
        VideoCommon::RenderView::RoutePayloadOnEngine(payload_query_on_engine, on_engine);
    if (route == VideoCommon::RenderView::PayloadRoute::CatchUp) {
        return false;
    }
    if (route == VideoCommon::RenderView::PayloadRoute::Verify) {
        // payload_query_on_engine=verify (docs/critical-path-study.md 10.133 P1-B1): the path of off, so the report is
        // published at the same point of E's flow as before. The bytes are read here, on E, without a lock, as
        // exact_query_flush=verify reads a flush's: R may be writing them, which is what the comparison after the
        // catch-up looks for; a guest CPU write in between would also show as a disagreement (a false alarm, said in
        // the log line).
        verify_read.emplace();
        verify_read->addr = device_addr;
        verify_read->bytes = bytes;
        device_memory.ReadBlockUnsafe(device_addr, verify_read->before.data(), bytes);
        return false;
    }
    // CounterReportAt hands a report with a fence to SignalFenceCoalesced (is_synced) or to SignalFenceCoalescedDeferred;
    // the answer read above is the one it publishes by and the one the wrapper takes, so the report runs here, on E, as
    // coalesced_signal_wait=none skips R. (A report without a fence ignores it.)
    const bool published_at_once = ReportAt(device_addr, type, flags, payload, subreport, in.fences_delayed);
    if (VideoCommon::BackStats::Enabled()) {
        // Only a report that was published at once counts as run on E (10.135 Q1-B1); one that went to a fence's queue ran nowhere yet.
        const auto counted = VideoCommon::QueryPublication::CountOnEngine(published_at_once, in.fence);
        if (counted.reports != 0) {
            VideoCommon::RenderView::CheckCounters::Add(VideoCommon::RenderView::checks.payload_reports_on_e, counted.reports);
        }
        if (counted.fence_reports != 0) {
            VideoCommon::RenderView::CheckCounters::Add(VideoCommon::RenderView::checks.payload_fence_reports_on_e,
                                                        counted.fence_reports);
        }
    }
    // Written ahead of R, as a stream write is (GuardStreamWrite): the first packet posted after it sees the stamp.
    posted_draws->marks.StampWrite(device_addr, bytes, render_thread->Posted() + 1);
    return true;
}

void RasterizerVulkan::CheckPayloadVerify(const std::optional<PayloadVerifyRead>& verify_read) {
    if (!verify_read) {
        return;
    }
    namespace RV = VideoCommon::RenderView;
    std::array<u8, RV::PayloadReportMaxBytes> after{};
    device_memory.ReadBlockUnsafe(verify_read->addr, after.data(), verify_read->bytes);
    RV::CheckCounters::Add(RV::checks.payload_verify_compared, 1);
    if (std::memcmp(verify_read->before.data(), after.data(), verify_read->bytes) != 0) [[unlikely]] {
        RV::CheckCounters::Add(RV::checks.payload_verify_disagree, 1);
        static Common::LogBudget budget{16};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(Render_Vulkan,
                      "[RenderThread] payload_query_on_engine=verify disagree: addr={:#x} size={} changed during the "
                      "catch-up (R wrote there, or a guest CPU write; on would have run the report before it) ({} so far)",
                      verify_read->addr, verify_read->bytes, note.total);
        }
    }
}

void RasterizerVulkan::Query(GPUVAddr gpu_addr, VideoCommon::QueryType type,
                             VideoCommon::QueryPropertiesFlags flags, u32 payload, u32 subreport) {
    std::optional<PayloadVerifyRead> payload_verify;
    if (render_thread_on) {
        // docs/draw-path-plan.md 32 (PD-2 E5): E translates (R reads no page table); an address with no translation is
        // dropped, as CounterReport drops it.
        if (const auto device_addr = gpu_memory->GpuToCpuAddress(gpu_addr);
            device_addr && (TryPostQuery(*device_addr, type, flags, payload, subreport) ||
                            TryPayloadQueryOnEngine(*device_addr, type, flags, payload, subreport, payload_verify))) {
            return;
        }
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::Query);
    CheckPayloadVerify(payload_verify);
    // CounterReport drops an address with no translation; the translation is E's here, the decision read once, below.
    const auto device_addr = gpu_memory->GpuToCpuAddress(gpu_addr);
    if (render_thread_on && type == VideoCommon::QueryType::ZPassPixelCount64) {
        NoteSamplesSyncRange(device_addr,
                             VideoCommon::Samples::ReportWidth(True(flags & VideoCommon::QueryPropertiesFlags::HasTimeout)));
    }
    if (device_addr) {
        ReportAt(*device_addr, type, flags, payload, subreport, VideoCommon::FencesDelayed());
    }
}

bool RasterizerVulkan::QueryAtDevice(DAddr device_addr, VideoCommon::QueryType type,
                                     VideoCommon::QueryPropertiesFlags flags, u32 payload, u32 subreport) {
    std::optional<PayloadVerifyRead> payload_verify;
    if (render_thread_on && (TryPostQuery(device_addr, type, flags, payload, subreport) ||
                             TryPayloadQueryOnEngine(device_addr, type, flags, payload, subreport, payload_verify))) {
        return true;
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::Query);
    CheckPayloadVerify(payload_verify);
    if (render_thread_on && type == VideoCommon::QueryType::ZPassPixelCount64) {
        NoteSamplesSyncRange(device_addr,
                             VideoCommon::Samples::ReportWidth(True(flags & VideoCommon::QueryPropertiesFlags::HasTimeout)));
    }
    ReportAt(device_addr, type, flags, payload, subreport, VideoCommon::FencesDelayed());
    return true;
}

void RasterizerVulkan::BindGraphicsUniformBuffer(size_t stage, u32 index, GPUVAddr gpu_addr,
                                                 u32 size) {
    buffer_cache.BindGraphicsUniformBuffer(stage, index, gpu_addr, size);
}

void Vulkan::RasterizerVulkan::DisableGraphicsUniformBuffer(size_t stage, u32 index) {
    buffer_cache.DisableGraphicsUniformBuffer(stage, index);
}

void RasterizerVulkan::FlushAll() {}

void RasterizerVulkan::NoteOcclLeanCandidate(const GraphicsPipeline& pipeline) {
    // Statistics only (BackStats::Enabled() at the callers): whether the draw meets the OCCL_LEAN condition.
    const auto& regs = maxwell3d->regs;
    std::array<bool, 8> active{};
    std::array<std::uint8_t, 8> masks{};
    static_assert(Maxwell::NumRenderTargets == 8);
    for (std::size_t i = 0; i < 8; ++i) {
        active[i] = regs.rt[i].Address() != 0 && regs.rt[i].format != Tegra::RenderTargetFormat::NONE;
        const auto& mask = regs.color_mask[i];
        masks[i] = static_cast<std::uint8_t>(mask.R.Value() | (mask.G.Value() << 1) | (mask.B.Value() << 2) |
                                             (mask.A.Value() << 3));
    }
    if (VideoCommon::RenderView::IsOcclLeanDraw(pipeline.IsFragmentOcclLeanEligible(),
                                                regs.anti_alias_alpha_control.alpha_to_coverage != 0,
                                                regs.alpha_test_enabled != 0, regs.color_mask_common != 0,
                                                regs.rt_control.count, active, masks)) {
        ++VideoCommon::BackStats::draw_thread.draw_end.occl_lean_candidates;
    }
}

bool RasterizerVulkan::MacroQueryReadIsStale(DAddr addr, u64 size) {
    namespace RV = VideoCommon::RenderView;
    const auto& posted = *posted_draws;
    RV::MacroQueryReadInputs in;
    in.render_thread_on = render_thread_on;
    in.stale_policy = macro_query_reads_stale;
    in.in_macro_read = RV::MacroQueryReadScope::Active();
    in.on_lender = render_thread->OnLender();
    // Only with the GPU-written page bits fed is a clean bit evidence: as acquire_answer's, the same policy.
    in.lists_fed = Core::Policy::Session().gpu_written_lists_cut;
    in.rt_marking_uncertain = posted.rt_marking_uncertain;
    // A range past the address space answers true there (the caller cannot rule it out).
    in.any_buffer_gpu_written = VideoCommon::SessionGpuWrittenPages().Any(addr, size);
    in.fatal_halt = VideoCommon::RenderThread::fatal_halt.load(std::memory_order_acquire);
    namespace RM = VideoCommon::RenderMarks;
    // docs/critical-path-study.md 10.163 U4: "a report's page and nothing else" by the page ledger (render_marks=ledger,
    // and verify's second answer): the report qualifier is the sticky kind, the rest pending uses by kind.
    const auto by_ledger = [&] {
        RV::MacroQueryReadInputs ledger_in = in;
        const auto& book = VideoCommon::session_page_ledger;
        const VideoCommon::LiveImagePages* const live = book.LiveImages();
        const VideoCommon::PendingPositions* const pending = book.Pending();
        if (live == nullptr || pending == nullptr) {
            return RV::MacroQueryReadVerdict::CatchUp;
        }
        const std::uint64_t played = render_thread->Played();
        ledger_in.any_query = RM::LedgerReportPage(*pending, addr, size);
        ledger_in.any_image = RM::LedgerImage(*live, *pending, addr, size, played);
        ledger_in.any_pool =
            RM::LedgerPool(*pending, addr, size, played) || posted.pools.PendingUpTo(addr, size, played) != 0;
        ledger_in.any_render_target = RM::LedgerRenderTarget(*pending, addr, size, played);
        return RV::DecideMacroQueryRead(ledger_in);
    };
    if (render_marks == RM::Mode::Ledger) {
        return by_ledger() == RV::MacroQueryReadVerdict::StaleHit;
    }
    in.any_query = posted.marks.AnyQuery(addr, size);
    in.any_image = posted.marks.AnyImage(addr, size);
    in.any_pool = posted.marks.AnyPool(addr, size);
    in.any_render_target = posted.marks.AnyRenderTarget(addr, size);
    const bool stale = RV::DecideMacroQueryRead(in) == RV::MacroQueryReadVerdict::StaleHit;
    if (render_marks == RM::Mode::Verify) {
        CompareConsumer(RM::Consumer::MacroRead, stale, by_ledger() == RV::MacroQueryReadVerdict::StaleHit);
    }
    return stale;
}

bool RasterizerVulkan::ExactFlushIsClean(DAddr addr, u64 size, VideoCommon::CacheType which) {
    namespace RV = VideoCommon::RenderView;
    // E only (the bookkeeping the probe reads is E's); a fatal halt takes the full path, which throws.
    RV::ExactFlushInputs in;
    in.render_thread_on = render_thread_on && render_thread;
    in.on_lender = in.render_thread_on && render_thread->OnLender();
    in.on_render = in.render_thread_on && render_thread->OnRender();
    in.fatal_halt = VideoCommon::RenderThread::fatal_halt.load(std::memory_order_acquire);
    in.texture = True(which & VideoCommon::CacheType::TextureCache);
    in.query = True(which & VideoCommon::CacheType::QueryCache);
    in.buffer = True(which & VideoCommon::CacheType::BufferCache);
    in.lists_fed = Core::Policy::Session().gpu_written_lists_cut;
    namespace RM = VideoCommon::RenderMarks;
    // docs/critical-path-study.md 10.163 U4: the texture branch asks the page ledger under render_marks=ledger; verify
    // decides by the sticky marks and compares (the query and buffer branches are the same in both answers).
    const RV::ExactFlushDecision decision =
        RV::DecideExactFlush(in, QueryFlushProbe{*this, addr, size, render_marks == RM::Mode::Ledger});
    if (decision.reason == RV::ExactFlushReason::Thread) {
        last_exact_flush_fail = 5;
        return false;
    }
    if (render_marks == RM::Mode::Verify) {
        const RV::ExactFlushDecision by_ledger = RV::DecideExactFlush(in, QueryFlushProbe{*this, addr, size, true});
        CompareConsumer(RM::Consumer::ExactFlush, decision.verdict != RV::ExactFlushVerdict::CatchUp,
                        by_ledger.verdict != RV::ExactFlushVerdict::CatchUp);
    }
    const bool verify = exact_query_flush == ExactQueryFlushMode::Verify;
    auto& counts = exact_flush_counts; // E's only, as the probe's bookkeeping
    counts.asked += verify;
    switch (decision.reason) {
    case RV::ExactFlushReason::Texture:
        counts.texture += verify;
        last_exact_flush_fail = 1;
        return false;
    case RV::ExactFlushReason::PostedQuery:
        counts.posted += verify;
        last_exact_flush_fail = 2;
        return false;
    case RV::ExactFlushReason::ActiveQuery: {
        counts.active += verify;
        // Texture is clean and R has no pending posted query packet for [addr, addr + size).
        // If BufferCache is also clean, signal query-only flush (last_exact_flush_fail = 3) so
        // FlushRegion can run query_cache.FlushRegion directly without CatchUpRender or cache locks.
        if (!verify && (!in.buffer || !in.lists_fed ||
                        !VideoCommon::SessionGpuWrittenPages().Any(addr, size))) {
            bool buf_dirty = false;
            if (in.buffer && !in.lists_fed) {
                std::scoped_lock lock{buffer_cache.mutex};
                const VideoCommon::RenderThread::CacheLockMark lock_mark;
                buf_dirty = buffer_cache.IsRegionGpuModified(addr, size);
            }
            if (!buf_dirty) {
                last_exact_flush_fail = 3;
                return false;
            }
            last_exact_flush_fail = 4;
            return false;
        }
        if (!verify && in.buffer) {
            bool buf_dirty = false;
            {
                std::scoped_lock lock{buffer_cache.mutex};
                const VideoCommon::RenderThread::CacheLockMark lock_mark;
                buf_dirty = buffer_cache.IsRegionGpuModified(addr, size);
            }
            last_exact_flush_fail = buf_dirty ? 4 : 3;
            return false;
        }
        last_exact_flush_fail = 3;
        return false;
    }
    case RV::ExactFlushReason::None:
    case RV::ExactFlushReason::Thread:
        break;
    }
    // The page bits do not rule the buffer cache out: the exact ranges under the cache's mutex.
    if (decision.verdict == RV::ExactFlushVerdict::AskBuffer) {
        bool modified = false;
        {
            std::scoped_lock lock{buffer_cache.mutex};
            const VideoCommon::RenderThread::CacheLockMark lock_mark;
            modified = buffer_cache.IsRegionGpuModified(addr, size);
        }
        if (modified) {
            counts.buffer += verify;
            last_exact_flush_fail = 4;
            return false;
        }
        counts.buffer_checked_clean += verify;
    }
    last_exact_flush_fail = 0;
    return true;
}

void RasterizerVulkan::FlushRegion(DAddr addr, u64 size, VideoCommon::CacheType which) {
    // PD2-E5-M1: a macro's read of a counter report's page goes on without catching R up (macro_query_reads=stale). The
    // cheap tests first: nothing here runs with the policy exact (the default).
    if (macro_query_reads_stale && addr != 0 && size != 0 && VideoCommon::RenderView::MacroQueryReadScope::Active() &&
        MacroQueryReadIsStale(addr, size)) {
        if (VideoCommon::BackStats::Enabled()) {
            VideoCommon::RenderView::CheckCounters::Add(VideoCommon::RenderView::checks.macro_query_reads_stale, 1);
        }
        // R can publish the halt after the predicate took its snapshot.
        VideoCommon::RenderThread::ThrowIfFatalHalt();
        return;
    }
    // exact_query_flush (docs/critical-path-study.md 10.125 P1): On skips the catch-up for a range clean in every cache
    // asked; Verify runs in full and compares the bytes a clean prediction read before with the ones after. Both only up
    // to ExactFlushComparedBytes (10.133 P1-B1): a wider clean range takes the full flush in either mode, counted as
    // uncovered, so verify covers every range on skips.
    bool verify_clean = false;
    std::array<u8, VideoCommon::RenderView::ExactFlushComparedBytes> verify_before;
    if (exact_query_flush != ExactQueryFlushMode::Off && addr != 0 && size != 0) [[likely]] {
        namespace RV = VideoCommon::RenderView;
        const bool verify = exact_query_flush == ExactQueryFlushMode::Verify;
        const RV::ExactFlushRoute route = RV::RouteExactFlush(ExactFlushIsClean(addr, size, which), verify, size);
        if (verify) {
            exact_flush_counts.NoteRoute(route);
            if (route != RV::ExactFlushRoute::CatchUp && (exact_flush_counts.candidates & 0x3FFF) == 0) {
                LOG_INFO(Render_Vulkan, "[ExactQueryFlush] verify: {}", RV::FormatExactFlushVerify(exact_flush_counts));
            }
        }
        if (route != RV::ExactFlushRoute::CatchUp) {
            if (VideoCommon::BackStats::Enabled()) {
                RV::CheckCounters::Add(route == RV::ExactFlushRoute::Skip       ? RV::checks.exact_flush_clean
                                       : route == RV::ExactFlushRoute::Compare ? RV::checks.exact_flush_compared
                                                                                : RV::checks.exact_flush_uncovered,
                                       1);
            }
        }
        if (route == RV::ExactFlushRoute::Skip) {
            VideoCommon::RenderThread::ThrowIfFatalHalt();
            return;
        }
        // Query-only fast path: texture is clean, buffer is clean, and R has no pending posted query
        // for this range (only an already-registered active query). Run query_cache.FlushRegion directly
        // without CatchUpRender(MemoryFlush) or locking texture/buffer caches.
        static const bool query_only_flush = [] {
            const char* val = std::getenv("EDEN_QUERY_ONLY_FLUSH");
            const bool on = !(val != nullptr && val[0] == '0');
            LOG_INFO(Render_Vulkan, "[QueryFlush] EDEN_QUERY_ONLY_FLUSH={}", on ? 1 : 0);
            return on;
        }();
        if (query_only_flush && !verify && route == RV::ExactFlushRoute::CatchUp &&
            last_exact_flush_fail == 3 && True(which & VideoCommon::CacheType::QueryCache)) {
            VideoCommon::RenderThread::ThrowIfFatalHalt();
            query_cache.FlushRegion(addr, size, "FlushRegionQueryOnly");
            return;
        }
        if (route == RV::ExactFlushRoute::Compare) {
            device_memory.ReadBlockUnsafe(addr, verify_before.data(), size);
            verify_clean = true;
        }
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryFlush);
    if (addr == 0 || size == 0) {
        return;
    }
    u64 buffer_downloaded = 0;
    if (True(which & VideoCommon::CacheType::TextureCache)) {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::FlushRegionTexture, render_thread.get()};
        lock_timer.Acquired();
        texture_cache.DownloadMemory(addr, size);
    }
    if ((True(which & VideoCommon::CacheType::BufferCache))) {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::FlushRegionBuffer, render_thread.get()};
        lock_timer.Acquired();
        buffer_downloaded = buffer_cache.DownloadMemory(addr, size);
    }
    if ((True(which & VideoCommon::CacheType::QueryCache))) {
        query_cache.FlushRegion(addr, size, "FlushRegion");
    }
    if (verify_clean) [[unlikely]] {
        std::array<u8, VideoCommon::RenderView::ExactFlushComparedBytes> verify_after{};
        device_memory.ReadBlockUnsafe(addr, verify_after.data(), size);
        if (buffer_downloaded != 0 || std::memcmp(verify_before.data(), verify_after.data(), size) != 0) {
            static Common::LogBudget budget{16};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(Render_Vulkan,
                          "[ExactQueryFlush] VERIFY MISMATCH: addr={:#x} size={} buffer_downloaded={} ({} so far)", addr,
                          size, buffer_downloaded, note.total);
            }
        }
    }
}

VideoCore::RasterizerInterface::NonBlockingQueryRead RasterizerVulkan::TryFlushQueryReadNonBlocking(
    DAddr addr, u64 size) {
    using Result = VideoCore::RasterizerInterface::NonBlockingQueryRead;
    if (addr == 0 || size == 0 || exact_query_flush != ExactQueryFlushMode::On) {
        return Result::Fallback;
    }
    if (ExactFlushIsClean(addr, size, VideoCommon::CacheType::All)) {
        VideoCommon::RenderThread::ThrowIfFatalHalt();
        return Result::Ready;
    }
    if (last_exact_flush_fail == 3) {
        // Texture & buffer caches are clean and no posted query is pending in R; only an active query
        // exists in query_cache. Semi-flush ready queries without blocking in WaitForFenceSeq.
        // If any overlapping dirty query is still uncommitted (commit_seq == 0), seal it asynchronously
        // with SignalReference() (no GPU wait) so SamplesStreamer never backs up to ReportsFull()/Finish().
        VideoCommon::RenderThread::ThrowIfFatalHalt();
        using Status = decltype(query_cache)::NonBlockingFlushStatus;
        const Status status = query_cache.TryFlushRegionNonBlocking(addr, size);
        if (status == Status::Ready) {
            return Result::Ready;
        }
        if (status == Status::PendingUncommitted) {
            static u64 async_seals{};
            ++async_seals;
            if (async_seals == 100 || (async_seals % 2000) == 0) [[unlikely]] {
                LOG_INFO(Render_Vulkan, "[OcclusionNoStall] async uncommitted query seals={}", async_seals);
            }
            SignalReference();
        }
        return Result::Pending;
    }
    if (last_exact_flush_fail == 2) {
        // Texture cache is clean, and R has a pending posted query packet covering [addr, addr + size).
        // Verify buffer cache is clean before reporting Pending.
        const bool lists_fed = Core::Policy::Session().gpu_written_lists_cut;
        bool buf_dirty = false;
        if (!lists_fed || VideoCommon::SessionGpuWrittenPages().Any(addr, size)) {
            std::scoped_lock lock{buffer_cache.mutex};
            const VideoCommon::RenderThread::CacheLockMark lock_mark;
            buf_dirty = buffer_cache.IsRegionGpuModified(addr, size);
        }
        if (!buf_dirty) {
            VideoCommon::RenderThread::ThrowIfFatalHalt();
            return Result::Pending;
        }
    }
    return Result::Fallback;
}

std::optional<VideoCommon::GpuWrittenList::EntryRead> RasterizerVulkan::ReadGpuWrittenList(
    std::span<const VideoCommon::GpuWrittenList::Chunk> chunks, std::span<const u8> submitted, std::span<u8> out) {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryFlush);
    // docs/gpu-produced-data-plan.md 15.13 step 5 with 15.42 and 15.44: only the buffer cache, as FlushRegion's
    // BufferCache part, in this order: register the entry's pages, apply the held CPU writes, download and compose.
    u32 new_pages{};
    {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        lock_timer.Acquired();
        new_pages = buffer_cache.RegisterGpuWrittenListPages(chunks);
    }
    // 15.42: the held CPU writes go to the host first, or the download puts the GPU's older copy over them in guest
    // memory, as GPU::Impl::OnCPURead does before its flush; their application (CachedWriteMemory) retires the words
    // they cover on the pages just registered (15.44, CL-D18). Outside the cache's lock: OnCachedWrites takes it. The
    // back is drained and sends nothing before this returns (AGENTS.md 4; P0 kept). Writes still in flight are the
    // limit of gpu-contract-inventory.md 7.1 (CL-D20). Timed for the basic line of the item (also in list_start, which
    // InvalidateGPUCache times itself).
    const u64 apply_start = VideoCommon::BackStats::Enabled() ? VideoCommon::BackStats::Stamp() : 0;
    gpu.InvalidateGPUCache();
    if (apply_start != 0) {
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.gpu_lists.apply_ticks,
                                    VideoCommon::BackStats::Stamp() - apply_start);
    }
    const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
    std::scoped_lock lock{buffer_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    lock_timer.Acquired();
    VideoCommon::GpuWrittenList::EntryRead read = buffer_cache.ReadGpuWrittenList(chunks, submitted, out);
    read.new_list_pages = new_pages;
    return read;
}

std::optional<VideoCommon::GpuWrittenList::SnapshotTaken> RasterizerVulkan::TakeGpuWrittenListSnapshot(
    std::span<const VideoCommon::GpuWrittenList::Chunk> chunks, u64 epoch,
    VideoCommon::GpuWrittenList::ListSnapshot& snapshot) {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryFlush);
    // docs/gpu-produced-data-plan.md 15.59 (LW-1): the order of ReadGpuWrittenList (15.42, 15.44): register the entry's
    // pages, apply the held CPU writes outside the cache's lock, then download every list page and take the snapshot.
    VideoCommon::GpuWrittenList::SnapshotTaken taken;
    {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        lock_timer.Acquired();
        taken.new_list_pages = buffer_cache.RegisterGpuWrittenListPages(chunks);
    }
    const u64 apply_begin = VideoCommon::BackStats::Enabled() ? VideoCommon::BackStats::Stamp() : 0;
    gpu.InvalidateGPUCache();
    if (apply_begin != 0) {
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.gpu_lists.apply_ticks,
                                    VideoCommon::BackStats::Stamp() - apply_begin);
    }
    const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
    std::scoped_lock lock{buffer_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    lock_timer.Acquired();
    taken.downloaded_bytes = buffer_cache.SnapshotGpuWrittenLists(epoch, snapshot);
    return taken;
}

VideoCommon::ListIndirect::SlotTable* RasterizerVulkan::ListSlots() {
    return list_slots ? &list_slots->Table() : nullptr;
}

void RasterizerVulkan::SnapshotListWords(GPUVAddr gpu_addr, u32 count, u32 slot) {
    SnapshotList(gpu_addr, count, slot, std::nullopt);
}

void RasterizerVulkan::SnapshotListDraw(GPUVAddr gpu_addr, u32 slot, VideoCommon::ListIndirect::DrawWords words) {
    SnapshotList(gpu_addr, VideoCommon::ListIndirect::DrawCallWords, slot, words);
}

void RasterizerVulkan::SnapshotList(GPUVAddr gpu_addr, u32 count, u32 slot,
                                    std::optional<VideoCommon::ListIndirect::DrawWords> draw) {
    // docs/critical-path-study.md 8.6, SL-5: the back at the carried entry's place. The host GPU copies the words from the
    // buffer cache, synchronized as an indirect dispatch's arguments are (ObtainBuffer, FullSynchronize): the work sent
    // before wrote them there. Recorded in order, outside a posted packet or a draw scope (as the LW-2 copies): for the
    // draw kind this ends the render pass the draw right after it begins again.
    if (!list_slots) {
        return;
    }
    namespace BackStats = VideoCommon::BackStats;
    namespace RV = VideoCommon::RenderView;
    const u32 bytes = count * static_cast<u32>(sizeof(u32));
    // Async posted path: avoid CatchUpRender (DispatchCompute) on E for every carried indirect list entry!
    if (render_thread_on && render_thread && list_slots->HasBuffer() && !buffer_cache.runtime.CommandsOpen() &&
        !Settings::IsGPUFenceBehaviorAccurate() && gpu_memory->GpuToCpuAddress(gpu_addr)) {
        if (PostedSlot* const pslot = BeginPostedPacket()) {
            if (render_thread->CaughtUp()) {
                capped_ticks.Arm(scheduler.CurrentTick());
            }
            submit_gate.BeginPrepare();
            auto end_prepare = SCOPE_GUARD { submit_gate.EndPrepare(); };
            VkBuffer src_handle = VK_NULL_HANDLE;
            VkDeviceSize src_offset = 0;
            {
                std::scoped_lock lock{buffer_cache.mutex};
                const VideoCommon::RenderThread::CacheLockMark lock_mark;
                (void)RunBufferOpDetached(pslot->cont.commands.Target(), pslot, [&] {
                    const auto [buffer, offset] = buffer_cache.ObtainBuffer(
                        gpu_addr, bytes, VideoCommon::ObtainBufferSynchronize::FullSynchronize,
                        VideoCommon::ObtainBufferOperation::DoNothing);
                    if (buffer != nullptr && buffer->Handle() != VK_NULL_HANDLE) {
                        buffer->MarkUsage(offset, bytes);
                        src_handle = buffer->Handle();
                        src_offset = offset;
                        return true;
                    }
                    return false;
                });
            }
            if (src_handle != VK_NULL_HANDLE) {
                if (draw) {
                    list_slots->MarkDrawCommand(slot, *draw);
                } else {
                    list_slots->ClearDrawCommand(slot);
                }
                pslot->kind = RV::PacketKind::ListSnapshot;
                pslot->list_snapshot = PostedSlot::ListSnapshotArgs{
                    .src = src_handle,
                    .src_offset = src_offset,
                    .count = count,
                    .slot = slot,
                    .draw = draw,
                };
                auto& posted = *posted_draws;
                const bool took_carried = !posted.pending_carried.Empty();
                if (took_carried) {
                    posted.pending_carried.TakeAll(pslot->carried);
                    RV::CheckCounters::Add(RV::checks.carried_in_other, pslot->carried.Size());
                } else {
                    pslot->carried.Clear();
                }
                (void)render_thread->Post(&RasterizerVulkan::PlayPosted, pslot);
                if (took_carried) {
                    posted.has_pending_carried.store(false, std::memory_order_release);
                }
                if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split,
                                      VideoCommon::BackStatsSelection::Level::Medium)) {
                    BackStats::Add(BackStats::shared.list_indirect.snapshots, 1);
                }
                return;
            }
            // Buffer unavailable (unmapped race): clear detached commands and fall back below.
            pslot->cont.commands.Begin(pslot->number);
        }
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::DispatchCompute);
    {
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const bool unordered = VideoCommon::RenderPages::playing_packet != 0 || buffer_cache.runtime.CommandsOpen() ||
                               !gpu_memory->GpuToCpuAddress(gpu_addr); // Unmapped: the null buffer is no source
        if (!unordered) {
            const auto [buffer, offset] = buffer_cache.ObtainBuffer(
                gpu_addr, bytes, VideoCommon::ObtainBufferSynchronize::FullSynchronize,
                VideoCommon::ObtainBufferOperation::DoNothing);
            if (buffer != nullptr && buffer->Handle() != VK_NULL_HANDLE) {
                buffer->MarkUsage(offset, bytes);
                if (draw) {
                    list_slots->SnapshotDraw(buffer->Handle(), offset, slot, *draw);
                } else {
                    list_slots->Snapshot(buffer->Handle(), offset, count, slot);
                }
                if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
                    BackStats::Add(BackStats::shared.list_indirect.snapshots, 1);
                }
                return;
            }
        }
    }
    // No buffer (unmapped) or no order: the words through the caches' flush (it waits for the host GPU), counted. The
    // slot then holds what "cut" would read after a drain at this place.
    std::array<u32, VideoCommon::ListIndirect::SlotWords> words{};
    gpu_memory->ReadBlock(gpu_addr, words.data(), bytes);
    if (draw) {
        list_slots->SnapshotDrawWords(std::span<const u32, 2>{words.data(), 2}, slot, *draw);
    } else {
        list_slots->SnapshotWords(std::span<const u32>{words.data(), count}, slot);
    }
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
        BackStats::Add(BackStats::shared.list_indirect.snapshots_read, 1);
    }
}

bool RasterizerVulkan::LandListWord(GPUVAddr gpu_addr, u32 slot, u32 word) {
    // SL-5: an owed word. The upload just wrote the placeholder at gpu_addr (guest memory, and the cache where it holds
    // the page); the word is marked GPU-written (as an engine's write to a buffer, ObtainBuffer MarkAsWritten) and the
    // host GPU copies the slot word over it. Readers bind the buffer from then on; a download lands it in guest memory.
    if (!list_slots) {
        return false;
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::DispatchCompute);
    std::scoped_lock lock{buffer_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    if (VideoCommon::RenderPages::playing_packet != 0 || buffer_cache.runtime.CommandsOpen() ||
        !gpu_memory->GpuToCpuAddress(gpu_addr)) { // Unmapped: never the null buffer
        return false;
    }
    const auto [buffer, offset] =
        buffer_cache.ObtainBuffer(gpu_addr, static_cast<u32>(sizeof(u32)),
                                  VideoCommon::ObtainBufferSynchronize::FullSynchronize,
                                  VideoCommon::ObtainBufferOperation::MarkAsWritten);
    if (buffer == nullptr || buffer->Handle() == VK_NULL_HANDLE) {
        return false;
    }
    buffer->MarkUsage(offset, sizeof(u32));
    list_slots->CopyWord(slot, word, buffer->Handle(), offset);
    return true;
}

void RasterizerVulkan::ReadListSlots(std::span<const u32> slots, std::span<u32> words) {
    // SL-5: by the back (a mixed grid), by the front with the back drained, or with the split stopped.
    if (!list_slots) {
        std::fill(words.begin(), words.end(), 0U);
        return;
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryFlush);
    list_slots->Read(slots, words);
}

bool RasterizerVulkan::MustFlushRegion(DAddr addr, u64 size, VideoCommon::CacheType which) {
    const bool check_texture =
        True(which & VideoCommon::CacheType::TextureCache) &&
        VideoCommon::IsHighAccuracyPart(VideoCommon::HighAccuracyPart::TextureFlush);
    // R never mutates BufferCache GPU-modified ranges (E owns all buffer cache write marks before
    // posting). Skip CatchUpRender when only BufferCache is queried, and fast-out lock-free when
    // the sticky GPU-written page bitmap shows the range was never written by the GPU.
    if (True(which & VideoCommon::CacheType::BufferCache)) {
        const bool maybe_written =
            !Core::Policy::Session().gpu_written_lists_cut ||
            VideoCommon::SessionGpuWrittenPages().Any(addr, size);
        if (maybe_written) {
            const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
            std::scoped_lock lock{buffer_cache.mutex};
            const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
            lock_timer.Acquired();
            if (buffer_cache.IsRegionGpuModified(addr, size)) {
                return true;
            }
        }
    }
    if (!check_texture) {
        return false;
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryFlush);
    if (!texture_cache.MayHaveGpuWrites(addr, size)) {
        return false;
    }
    const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
    std::scoped_lock lock{texture_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    lock_timer.Acquired();
    return texture_cache.IsRegionGpuModified(addr, size);
}

VideoCore::RasterizerDownloadArea RasterizerVulkan::GetFlushArea(DAddr addr, u64 size) {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryFlush);
    if (read_traps_policy) [[unlikely]] {
        // docs/draw-path-plan.md 32.182 (native_read_back=trap): the texture cache first, so the buffer cache answers
        // over the area the core will keep; in a native channel the read then flushes GPU-written buffer bytes too.
        std::optional<VideoCore::RasterizerDownloadArea> texture_area;
        bool buffer_only = false;
        const DAddr page_begin = Common::AlignDown(addr, Core::DEVICE_PAGESIZE);
        const DAddr page_end = Common::AlignUp(addr + size, Core::DEVICE_PAGESIZE);
        const VideoCommon::LiveImagePages* const live_images =
            VideoCommon::session_page_ledger.LiveImages();
        const bool may_have_image =
            live_images == nullptr ||
            (page_end > page_begin && live_images->Any(page_begin, page_end - page_begin));
        if ((track_guest_read_protection && may_have_image) ||
            texture_cache.MayHaveGpuWrites(addr, size)) {
            const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
            std::scoped_lock lock{texture_cache.mutex};
            const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
            const LockHoldCensus::Hold hold{LockHoldCensus::Site::GetFlushAreaTrapTexture, render_thread.get()};
            lock_timer.Acquired();
            texture_area = texture_cache.GetFlushArea(addr, size);
            // Even a short buffer read would disarm whole pages. Keep image protection if they overlap a texture.
            if (track_guest_read_protection && !texture_area) {
                buffer_only = page_end > page_begin && !texture_cache.HasImageInRegion(page_begin, page_end - page_begin);
            }
        } else if (track_guest_read_protection) {
            buffer_only = page_end > page_begin;
        }
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::GetFlushAreaTrapBuffer, render_thread.get()};
        lock_timer.Acquired();
        if (buffer_cache.ReadTrapsActive()) {
            auto area = buffer_cache.ReadTrapFlushArea(addr, size, texture_area);
            area.buffer_only = buffer_only;
            area.ConfirmBufferDisarm(area.preemtive);
            return area;
        }
        // Other channels: as below (their GPU writes are copied back at fences; NoteCpuRead does nothing there).
        VideoCore::RasterizerDownloadArea area =
            texture_area ? *texture_area
                         : VideoCore::RasterizerDownloadArea{
                               .start_address = Common::AlignDown(addr, Core::DEVICE_PAGESIZE),
                               .end_address = Common::AlignUp(addr + size, Core::DEVICE_PAGESIZE),
                               .preemtive = true,
                           };
        // docs/draw-path-plan.md 32.186: the core keeps this area too, so its traps go as in a native channel's read: a
        // later GPU write of a native channel there arms again and drops the area. Without it a page still armed from
        // before kept its stale area through that write (no new part, no arm of the core).
        area.buffer_only = buffer_only;
        if (buffer_only && area.preemtive) {
            area.ConfirmBufferDisarm(!buffer_cache.IsRegionGpuModified(
                area.start_address, area.end_address - area.start_address));
        }
        buffer_cache.ForgetReadTraps(area);
        return area;
    }
    {
        // Guest CPU reads of buffer memory decide which GPU-written buffer data is copied back.
        // NoteCpuRead synchronizes cpu_read_ranges with cpu_read_mutex, avoiding buffer_cache.mutex contention.
        const DAddr aligned_start = Common::AlignDown(addr, Core::DEVICE_PAGESIZE);
        const DAddr aligned_end = Common::AlignUp(addr + size, Core::DEVICE_PAGESIZE);
        buffer_cache.NoteCpuRead(aligned_start, aligned_end - aligned_start);
    }
    if (texture_cache.MayHaveGpuWrites(addr, size)) {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::GetFlushAreaTexture, render_thread.get()};
        lock_timer.Acquired();
        auto area = texture_cache.GetFlushArea(addr, size);
        if (area) {
            return *area;
        }
    }
    VideoCore::RasterizerDownloadArea new_area{
        .start_address = Common::AlignDown(addr, Core::DEVICE_PAGESIZE),
        .end_address = Common::AlignUp(addr + size, Core::DEVICE_PAGESIZE),
        .preemtive = true,
    };
    return new_area;
}

VideoCore::ReadFlushStatus RasterizerVulkan::FlushRegionForRead(DAddr addr, u64 size, DAddr required_addr,
                                                                u64 required_size, bool force_sync) {
    // docs/draw-path-plan.md 32.182 (native_read_back=trap): FlushRegion of every cache, the buffer cache's part through
    // DownloadMemoryForRead. Run by GPU::Impl::OnCPURead's sync operation, after the held CPU writes went in.
    if (!read_traps_policy) {
        FlushRegion(addr, size);
        return {};
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryFlush);
    if (addr == 0 || size == 0) {
        return {};
    }
    VideoCore::ReadFlushStatus status;
    {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::FlushRegionForReadTexture, render_thread.get()};
        lock_timer.Acquired();
        texture_cache.DownloadMemory(addr, size, track_guest_read_protection);
        status.textures_checked = track_guest_read_protection;
        status.textures_clean = track_guest_read_protection && !texture_cache.IsRegionGpuModified(addr, size);
    }
    {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::FlushRegionForReadBuffer, render_thread.get()};
        lock_timer.Acquired();
        buffer_cache.DownloadMemoryForRead(addr, size, required_addr, required_size, force_sync);
        status.buffers_clean = !buffer_cache.IsRegionGpuModified(addr, size);
        status.dropped_required_epoch = buffer_cache.DroppedRequiredEpoch();
    }
    query_cache.FlushRegion(addr, size, "FlushRegionForRead");
    return status;
}

u64 RasterizerVulkan::TakeReadDownloadTick() {
    // docs/draw-path-plan.md 32.186 step 2 (native_read_back=trap-async): by the same sync operation, right after
    // FlushRegionForRead.
    if (!read_traps_policy) {
        return 0;
    }
    std::scoped_lock lock{buffer_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    return buffer_cache.TakeReadDownloadTick();
}

VideoCore::FinishReadResult RasterizerVulkan::FinishRead(u64 tick, DAddr addr, u64 size, DAddr required_addr,
                                                         u64 required_size, u64 claimed_dropped_epoch) {
    // docs/draw-path-plan.md 32.186 step 2: the reading guest thread, after its sync operation. The wait for the device
    // holds no lock; the landing takes only the buffer cache's (the order of GetFlushArea's second lock, nothing under it).
    // It touches no state of the render thread: the read downloads in flight, the GPU-modified ranges, guest memory, the
    // staging's invalidation and the death ring, all under the buffer cache's mutex.
    if (tick == 0) {
        return {};
    }
    buffer_cache.WaitReadDownloadTick(tick);
    const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
    std::scoped_lock lock{buffer_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    lock_timer.Acquired();
    (void)buffer_cache.LandReadDownloads(tick);
    const bool area_clean = !buffer_cache.IsRegionGpuModified(addr, size);
    const DAddr req_addr = required_size != 0 ? required_addr : addr;
    const u64 req_len = required_size != 0 ? required_size : size;
    const bool retry = (buffer_cache.DroppedRequiredEpoch() != claimed_dropped_epoch) && req_len != 0 &&
                       buffer_cache.IsRegionGpuModified(req_addr, req_len);
    return {
        .buffers_clean = area_clean,
        .retry_required = retry,
    };
}

VideoCommon::VerifyUniformWriteLog::WriteScope RasterizerVulkan::BeginExternalUniformWrite() {
    return buffer_cache.BeginExternalUniformWrite();
}

void RasterizerVulkan::NoteExternalUniformWrite(DAddr addr, u64 size) {
    buffer_cache.NoteExternalUniformWrite(addr, size);
}

void RasterizerVulkan::NoteExternalUniformEpoch() {
    buffer_cache.NoteExternalQuietUniformWrite();
}

void RasterizerVulkan::NoteDirectGuestWrite(DAddr addr, u64 size) {
    std::scoped_lock lock{buffer_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark;
    buffer_cache.NoteGuestWrite(addr, size);
}

void RasterizerVulkan::NoteQuietUniformWrite(DAddr addr, u64 size) {
    if (size == 0) {
        return;
    }
    buffer_cache.NoteHandleSnapWriteNoLock(addr, size);
    if (Core::Policy::Session().uniform_keep_reuse == Core::Policy::UniformKeepReuse::Off) {
        return;
    }
    if (!render_thread || (render_thread->OnLender() && !render_thread->OnRender())) {
        buffer_cache.NoteQuietUniformWrite(addr, size);
    } else {
        buffer_cache.NoteExternalUniformWrite(addr, size);
    }
}

void RasterizerVulkan::NoteQuietUniformWriteRange(GPUVAddr gpu_addr, DAddr first_device, u64 size) {
    if (size == 0 || Core::Policy::Session().uniform_keep_reuse == Core::Policy::UniformKeepReuse::Off) {
        return;
    }
    const u64 page_off = gpu_addr & Core::DEVICE_PAGEMASK;
    if (size <= Core::DEVICE_PAGESIZE - page_off) {
        NoteQuietUniformWrite(first_device, size);
        return;
    }
    VideoCommon::NoteMappedGuestWrite(*gpu_memory, gpu_addr, size,
                                      [this](DAddr mapped_addr, u64 mapped_size) {
                                          NoteQuietUniformWrite(mapped_addr, mapped_size);
                                      });
}

void RasterizerVulkan::InvalidateRegion(DAddr addr, u64 size, VideoCommon::CacheType which) {
    CatchUpRenderUnlessGuarded();
    if (addr == 0 || size == 0) {
        return;
    }
    if (True(which & VideoCommon::CacheType::TextureCache)) {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::InvalidateRegionTexture, render_thread.get()};
        lock_timer.Acquired();
        texture_cache.WriteMemory(addr, size);
    }
    if ((True(which & VideoCommon::CacheType::BufferCache))) {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::InvalidateRegionBuffer, render_thread.get()};
        lock_timer.Acquired();
        buffer_cache.WriteMemory(addr, size);
    }
    if ((True(which & VideoCommon::CacheType::QueryCache))) {
        query_cache.InvalidateRegion(addr, size);
    }
    if ((True(which & VideoCommon::CacheType::ShaderCache))) {
        pipeline_cache.InvalidateRegion(addr, size);
    }
}

void RasterizerVulkan::InnerInvalidation(std::span<const std::pair<DAddr, std::size_t>> sequences) {
    CatchUpRenderUnlessGuarded();
    VideoCommon::BackStats::CountInvalidations(VideoCommon::BackStats::shared.flush_caching, sequences);
    // docs/draw-path-plan.md 20.1 (quiet invalidations), the reader: every page of every range carries the quiet bit
    // ("an invalidation of this page changes nothing in any cache") and no entry waits for its removal: no lock, no cache. The
    // map is null with the policy off. Guest memory was written before this call, and AllQuiet fences before it looks.
    VideoCommon::QuietPages* const quiet_pages = VideoCommon::SessionQuietPages();
    const auto bits_quiet = [&] { return quiet_pages->AllQuiet(sequences) && !pipeline_cache.HasPendingRemovals(); };
    const bool bits_say_quiet = quiet_pages != nullptr && bits_quiet();
    // With the full statistics level of the group held the bits do not skip anything: the classification below runs for the
    // batch too and the two are compared (the self-check).
    const bool stats = VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held,
                                                      VideoCommon::BackStatsSelection::Level::Full);
    if (bits_say_quiet && !stats) {
        if (Core::Policy::Session().uniform_keep_reuse != Core::Policy::UniformKeepReuse::Off) {
            for (const auto& [addr, size] : sequences) {
                NoteQuietUniformWrite(addr, size);
            }
        }
        return;
    }
    // V10.3 item 4 (docs/speed-round.md), statistics only: whether the batch marked an image (the bank generation
    // moves only then under this lock) and whether a range lies on a registered buffer.
    // V10.7: only for the full line of the flush caching batches (group held).
    bool texture_changed = false;
    bool buffer_touched = false;
    // docs/draw-path-plan.md 18.2 item 5 (ID-0) and 20.1: what each cache would find in the batch's pages, asked before the
    // cache is told, under the locks the batch takes anyway. With the statistics it is the ID-0 line; with the policy on it
    // is the setter: the epoch is read BEFORE the first cache is asked, and a batch no cache has anything in sets its bits
    // after the last one (QuietPages::SetBatch). Declared interference of the statistics: these queries.
    const bool classify = stats || quiet_pages != nullptr;
    const u64 quiet_epoch = quiet_pages != nullptr ? quiet_pages->Epoch() : 0;
    VideoCommon::DrawShortcuts::QuietProbe quiet{};
    // Skip texture_cache.mutex entirely when lock-free LiveImages proves no range overlaps a live image.
    const VideoCommon::LiveImagePages* const live_images =
        VideoCommon::session_page_ledger.LiveImages();
    bool need_texture_lock = (live_images == nullptr);
    if (!need_texture_lock) {
        for (const auto& [addr, size] : sequences) {
            const auto [page_addr, page_size] = PageRange(addr, size);
            if (page_size != 0 && live_images->Any(page_addr, page_size)) {
                need_texture_lock = true;
                break;
            }
        }
    }
    if (need_texture_lock) {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        lock_timer.Acquired();
        if (classify) {
            for (const auto& [addr, size] : sequences) {
                const auto [page_addr, page_size] = PageRange(addr, size);
                if (page_size != 0 && texture_cache.WriteMemoryWouldMark(page_addr, page_size)) {
                    quiet.image = true;
                    break;
                }
            }
        }
        const u64 generation = stats ? texture_cache.BankGeneration() : 0;
        for (const auto& [addr, size] : sequences) {
            texture_cache.WriteMemory(addr, size);
        }
        texture_changed = stats && texture_cache.BankGeneration() != generation;
    }
    {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        lock_timer.Acquired();
        if (stats) {
            for (const auto& [addr, size] : sequences) {
                if (buffer_cache.IsRegionRegistered(addr, size)) {
                    buffer_touched = true;
                    break;
                }
            }
        }
        if (classify) {
            for (const auto& [addr, size] : sequences) {
                const auto [page_addr, page_size] = PageRange(addr, size);
                if (page_size == 0) {
                    continue;
                }
                const auto impact = buffer_cache.ClassifyWrite(page_addr, page_size);
                quiet.buffer_gpu_modified |= impact == BufferCache::WriteImpact::GpuModified;
                quiet.buffer_armed |= impact == BufferCache::WriteImpact::Armed;
            }
        }
        for (const auto& [addr, size] : sequences) {
            buffer_cache.WriteMemory(addr, size, true);
        }
    }
    if (stats) {
        VideoCommon::DrawPathStats::NoteBatch(VideoCommon::BackStats::shared.flush_batches,
                                              std::exchange(VideoCommon::BackStats::flush_batch_origins, u8{0}),
                                              texture_changed, buffer_touched);
    }
    if (classify) {
        for (const auto& [addr, size] : sequences) {
            const auto [page_addr, page_size] = PageRange(addr, size);
            if (page_size != 0) {
                quiet.query |= query_cache.AnyQueryIn(page_addr, page_size);
            }
        }
        quiet.shader = pipeline_cache.AnyEntryOnPages(sequences);
        const auto first = VideoCommon::DrawShortcuts::ClassifyQuiet(quiet);
        if (stats) {
            VideoCommon::DrawShortcuts::NoteQuiet(VideoCommon::BackStats::shared.quiet_invalidations,
                                                  VideoCommon::DrawShortcuts::QuietKind::FlushBatch, first);
            // Asked again only when the first answer was quiet and the classification disagrees.
            const auto verdict = VideoCommon::DrawShortcuts::JudgeQuietBits(
                bits_say_quiet, first, bits_say_quiet && first != VideoCommon::DrawShortcuts::FirstChange::None && bits_quiet());
            VideoCommon::DrawShortcuts::NoteBitsVerdict(VideoCommon::BackStats::shared.quiet_invalidations,
                                                        VideoCommon::DrawShortcuts::QuietKind::FlushBatch, verdict);
            if (verdict == VideoCommon::DrawShortcuts::BitsVerdict::Disagree) {
                const auto& [addr, size] = sequences.front();
                LogQuietDisagreement("flush caching", addr, size, first);
                for (const auto& [range_addr, range_size] : sequences) {
                    quiet_pages->Arm(range_addr, range_size);
                }
            }
        }
        if (quiet_pages != nullptr && !bits_say_quiet && first == VideoCommon::DrawShortcuts::FirstChange::None) {
            quiet_pages->SetBatch(quiet_epoch, sequences);
        }
    }
    for (const auto& [addr, size] : sequences) {
        query_cache.InvalidateRegion(addr, size);
    }
    pipeline_cache.InvalidateRegions(sequences);
}

bool RasterizerVulkan::CanSkipEqualCommandWrite(DAddr addr, std::size_t size) const {
    if (!Core::Policy::Session().gpu_written_lists_cut || posted_draws == nullptr ||
        VideoCommon::ListDiag::BindingPossible()) {
        return false;
    }
    return !VideoCommon::SessionGpuWrittenPages().Any(addr, size) &&
           !posted_draws->marks.AnyMark(addr, size);
}

bool RasterizerVulkan::QuietCommandWrite(DAddr addr, std::size_t size) {
    CatchUpRenderUnlessGuarded();
    // docs/draw-path-plan.md 23 (RR1 item 2): the reader of InnerInvalidation, asked at the write instead of at the flush: the
    // quiet bit of every page of the range and no shader entry waiting for its removal. The guest words were written before
    // this call, and AllQuiet fences before it looks (the order of 20.1). The map is null on a backend that does not create it.
    VideoCommon::QuietPages* const quiet_pages = VideoCommon::SessionQuietPages();
    if (quiet_pages == nullptr) {
        return false;
    }
    const auto bits_say_quiet = [&] {
        return VideoCommon::RingShortcuts::MaySkipAccumulator(
            [&] { return quiet_pages->AllQuiet(addr, size); }, [&] { return pipeline_cache.HasPendingRemovals(); });
    };
    if (!bits_say_quiet()) {
        return false;
    }
    if (!VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held,
                                        VideoCommon::BackStatsSelection::Level::Full)) {
        NoteQuietUniformWrite(addr, size);
        return true;
    }
    // The self-check (declared interference of the statistics: these queries and their locks): what each cache would find in
    // the pages of the range, asked without telling any of them, as InnerInvalidation's classification does it.
    const auto [page_addr, page_size] = PageRange(addr, size);
    VideoCommon::DrawShortcuts::QuietProbe quiet{};
    {
        std::scoped_lock lock{texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        quiet.image = texture_cache.WriteMemoryWouldMark(page_addr, page_size);
    }
    {
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const auto impact = buffer_cache.ClassifyWrite(page_addr, page_size);
        quiet.buffer_gpu_modified = impact == BufferCache::WriteImpact::GpuModified;
        quiet.buffer_armed = impact == BufferCache::WriteImpact::Armed;
    }
    quiet.query = query_cache.AnyQueryIn(page_addr, page_size);
    const std::pair<DAddr, std::size_t> range{addr, size};
    quiet.shader = pipeline_cache.AnyEntryOnPages(std::span{&range, 1});
    const auto first = VideoCommon::DrawShortcuts::ClassifyQuiet(quiet);
    const auto verdict = VideoCommon::DrawShortcuts::JudgeQuietBits(
        true, first, first != VideoCommon::DrawShortcuts::FirstChange::None && bits_say_quiet());
    VideoCommon::RingShortcuts::NoteConstBufferVerdict(VideoCommon::BackStats::shared.ring_shortcuts, verdict);
    if (verdict == VideoCommon::DrawShortcuts::BitsVerdict::Disagree) {
        static Common::LogBudget budget{16};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(Render_Vulkan,
                      "[RingShortcuts] self-check disagreement (constant buffer word): the quiet bits called {:#x} ({} bytes) "
                      "quiet and the locked classification found {}; the range is accumulated and the bits of its pages are "
                      "cleared (disagreements in this session: {}; docs/draw-path-plan.md 23)",
                      addr, size, VideoCommon::DrawShortcuts::FirstChangeName(first), note.total);
        }
        quiet_pages->Arm(addr, size);
    }
    if (first == VideoCommon::DrawShortcuts::FirstChange::None) {
        NoteQuietUniformWrite(addr, size);
        return true;
    }
    return false;
}

void RasterizerVulkan::OnCachedWrites(std::span<const std::pair<DAddr, u64>> writes) {
    // PD2-E5-I2: the one path of GPU::Impl::InvalidateGPUCache (E, or E drained) catches R up here, only when there are writes.
    if (writes.empty()) {
        return;
    }
    texture_cache.MarkBindlessHeapDirty();
    // Async posted fast path: when none of the held guest writes overlap any live texture, any page marked
    // for an unplayed packet on R, or any shader cache entry, run buffer_cache.CachedWriteMemory detached
    // into a PacketKind::BufferOp on GPURender without catching R up or locking texture_cache.mutex.
    if (render_thread_on && render_thread && posted_draws &&
        posted_buffer_ops != VideoCommon::RenderView::PostedBufferOpsMode::Off &&
        !VideoCommon::FencesDelayed() && !buffer_cache.runtime.CommandsOpen() && CanPostPacket()) {
        const auto* const live_images = VideoCommon::session_page_ledger.LiveImages();
        if (live_images != nullptr && !pipeline_cache.AnyEntryOnPages(writes)) {
            bool buffer_only = true;
            for (const auto& [addr, size] : writes) {
                if (addr == 0 || size == 0) {
                    continue;
                }
                if (live_images->Any(addr, size) || posted_draws->marks.AnyImage(addr, size) ||
                    posted_draws->marks.AnyRenderTarget(addr, size) || posted_draws->marks.AnyPool(addr, size)) {
                    buffer_only = false;
                    break;
                }
            }
            if (buffer_only) {
                if (PostedSlot* const slot = BeginPostedPacket()) {
                    VideoCommon::BackStats::CountInvalidations(VideoCommon::BackStats::shared.held_writes, writes);
                    if (VideoCommon::BackStats::WritePageCensusProbes()) {
                        write_census_epoch.fetch_add(1, std::memory_order_relaxed);
                    }
                    if (render_thread->CaughtUp()) {
                        capped_ticks.Arm(scheduler.CurrentTick());
                    }
                    submit_gate.BeginPrepare();
                    auto end_prepare = SCOPE_GUARD { submit_gate.EndPrepare(); };
                    {
                        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.cached_writes};
                        std::scoped_lock lock{buffer_cache.mutex};
                        const VideoCommon::RenderThread::CacheLockMark lock_mark;
                        const LockHoldCensus::Hold hold{LockHoldCensus::Site::OnCachedWritesBuffer, render_thread.get()};
                        lock_timer.Acquired();
                        (void)RunBufferOpDetached(slot->cont.commands.Target(), slot, [&] {
                            buffer_cache.BeginBufferOpNoGpuWait();
                            SCOPE_EXIT {
                                buffer_cache.EndBufferOpNoGpuWait();
                            };
                            for (const auto& [addr, size] : writes) {
                                if (addr != 0 && size != 0) {
                                    buffer_cache.CachedWriteMemory(addr, size);
                                }
                            }
                            return true;
                        });
                    }
                    slot->kind = VideoCommon::RenderView::PacketKind::BufferOp;
                    auto& posted = *posted_draws;
                    const bool took_carried = !posted.pending_carried.Empty();
                    if (took_carried) {
                        posted.pending_carried.TakeAll(slot->carried);
                        VideoCommon::RenderView::CheckCounters::Add(VideoCommon::RenderView::checks.carried_in_other,
                                                                    slot->carried.Size());
                    } else {
                        slot->carried.Clear();
                    }
                    (void)render_thread->Post(&RasterizerVulkan::PlayPosted, slot);
                    if (took_carried) {
                        posted.has_pending_carried.store(false, std::memory_order_release);
                    }
                    if (VideoCommon::CompactTextureStats::Enabled()) {
                        auto& stats = VideoCommon::CompactTextureStats::Get();
                        ++stats.cached_write_batches;
                        stats.cached_write_regions += writes.size();
                    }
                    return;
                }
            }
        }
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate);
    ++cached_write_catchups; // FN2: E's (or E with R drained), as this path
    VideoCommon::BackStats::CountInvalidations(VideoCommon::BackStats::shared.held_writes, writes);
    if (VideoCommon::BackStats::WritePageCensusProbes()) {
        // The batch boundary of the write page census; this thread is the only writer of the epoch.
        write_census_epoch.fetch_add(1, std::memory_order_relaxed);
    }
    // As OnCachedWrite for each, with each cache locked once: the caches are independent, so
    // their order between regions does not matter.
    {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.cached_writes};
        std::scoped_lock lock{texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::OnCachedWritesTexture, render_thread.get()};
        lock_timer.Acquired();
        for (const auto& [addr, size] : writes) {
            if (addr != 0 && size != 0) {
                texture_cache.WriteMemory(addr, size);
            }
        }
    }
    {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.cached_writes};
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::OnCachedWritesBuffer, render_thread.get()};
        lock_timer.Acquired();
        for (const auto& [addr, size] : writes) {
            if (addr != 0 && size != 0) {
                buffer_cache.CachedWriteMemory(addr, size);
            }
        }
    }
    for (const auto& [addr, size] : writes) {
        if (addr != 0 && size != 0) {
            pipeline_cache.InvalidateRegion(addr, size);
        }
    }
    if (VideoCommon::CompactTextureStats::Enabled()) {
        auto& stats = VideoCommon::CompactTextureStats::Get();
        ++stats.cached_write_batches;
        stats.cached_write_regions += writes.size();
    }
}

VideoCommon::HeldMirrorAnswer RasterizerVulkan::QueryHeldWriteMirror(DAddr addr, u64 size) {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryFlush);
    // docs/draw-path-plan.md 11 (E2a): no lock, relaxed loads of the buffer cache's mirror. With the policy at `lock` (no longer the default)
    // the guest thread never calls this; if the object is missing the renderer says so and the caller asks the lock.
    namespace BackStats = VideoCommon::BackStats;
    if (!buffer_cache.HasHeldWriteMirror()) {
        return VideoCommon::HeldMirrorAnswer::NoMirror;
    }
    if (!buffer_cache.HeldWriteMirrorCovers(addr, size)) {
        return VideoCommon::HeldMirrorAnswer::NotCovered;
    }
    if (BackStats::Enabled()) {
        // The answer OnCPUWrite would have counted as held, and (11.3) the hits of the mirror themselves: both full held
        // lines (docs/back-thread-split-plan.md 3.38); the check of `verify` below runs at every level.
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held, VideoCommon::BackStatsSelection::Level::Full)) {
            BackStats::Add(BackStats::shared.cpu_write_held, 1);
            BackStats::Add(BackStats::shared.held_mirror_hits, 1);
        }
        if (BackStats::VerifyHeldMirror()) {
            // The same question under the lock, without OnCPUWrite's effects. The only explanation of a difference is
            // the race of draw-path-plan.md 11 item 4 (the back clears a bit between the two reads); expected near zero.
            const BackStats::LockTimer lock_timer{BackStats::shared.other_locks};
            std::scoped_lock lock{buffer_cache.mutex};
            const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
            lock_timer.Acquired();
            BackStats::Add(BackStats::shared.held_verify_checks, 1);
            if (!buffer_cache.HeldWriteAnswerLocked(addr, size)) {
                BackStats::Add(BackStats::shared.held_verify_disagree, 1);
                BackStats::Add(BackStats::shared.held_verify_disagree_total, 1);
                static Common::LogBudget budget{16};
                if (const auto note = budget.Next(); note.log) {
                    LOG_WARNING(HW_GPU,
                                "[HeldWriteAnswer] the mirror said held at {:#x} ({} bytes) and the locked question says "
                                "not (registered and GPU-modified); {} in this session",
                                addr, size, note.total);
                }
            }
        }
    }
    return VideoCommon::HeldMirrorAnswer::Covered;
}

bool RasterizerVulkan::OnCPUWrite(DAddr addr, u64 size) {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate);
    DEBUG_ASSERT(addr != 0 || size != 0);
    device_memory.BeginDeferredCachedUpdates();
    SCOPE_EXIT {
        device_memory.EndDeferredCachedUpdates();
    };
    VideoCommon::DeferredPageCaching deferred;
    bool handled = false;
    const bool on_gpu_thread = render_thread && (render_thread->OnLender() || render_thread->OnRender());
    // WritePageCensusProbes() runs at medium stats level and must not disable BW3 self-writes; the census records
    // locked buffer-cache writes only.
    const bool probes_prevent = VideoCommon::SessionVolatilePages() != nullptr;
    if (!VideoCommon::Bw3TryDeferBeforeStore(bw3_self_active, buffer_cache.WriteStates(),
                                             VideoCommon::CurrentBw3CallerCore(), on_gpu_thread, probes_prevent,
                                             VideoCommon::ThreadBufferNotices(), addr, size,
                                             VideoCommon::SessionBw3SelfCounters())) {
        {
            const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.cpu_write};
            std::scoped_lock lock{buffer_cache.mutex};
            const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
            const LockHoldCensus::Hold hold{LockHoldCensus::Site::OnCPUWriteBuffer, render_thread.get()};
            lock_timer.Acquired();
            VideoCommon::t_deferred_page_caching = &deferred;
            SCOPE_EXIT {
                VideoCommon::t_deferred_page_caching = nullptr;
            };
            if (VideoCommon::BackStats::WritePageCensusProbes()) { // statistics only: the one test of the path with them off
                const u64 epoch = write_census_epoch.load(std::memory_order_relaxed);
                const u64 last_page = (size != 0 ? addr + size - 1 : addr) >> 12;
                for (u64 page = addr >> 12; page <= last_page; ++page) {
                    write_census.Note(page, epoch);
                }
            }
            if (VideoCommon::VolatilePages* const volatile_pages = VideoCommon::SessionVolatilePages()) {
                // EDEN_VOLATILE_PAGES=1 (critical-path-study.md 10.113, experiment): classify by lock passages, before this
                // write's own effects. Only pages the GPU never wrote qualify, so the kept page never hides GPU data.
                const s64 now = VideoCommon::VolatilePages::Now();
                const u64 last_page = (size != 0 ? addr + size - 1 : addr) >> 12;
                for (u64 page = addr >> 12; page <= last_page; ++page) {
                    volatile_pages->NotePassage(page, now, [&] {
                        return !VideoCommon::SessionGpuWrittenPages().Test(page << 12) &&
                               !buffer_cache.IsRegionGpuModified(page << 12, 4096);
                    });
                }
                volatile_pages->MaybeReport(now);
            }
            if (cpu_write_buffer_notice == Core::Policy::CpuWriteBufferNotice::Verify &&
                buffer_cache.WriteStateKeeper() != nullptr) [[unlikely]] {
                // docs/critical-path-study.md 10.143 (BW2), cpu_write_buffer_notice=verify: the states before this write's
                // own effects (the write still goes by the lock below).
                buffer_cache.CompareWriteStates(addr, size);
            }
            handled = buffer_cache.OnCPUWrite(addr, size);
        }
        if (!deferred.Empty()) {
            deferred.ApplyAll();
        }
        if (handled) {
            return true;
        }
    }
    // docs/critical-path-study.md 10.133 T2: the texture half. Locked (or no owner map): the code of before. Map and verify:
    // the component of draw_shortcuts.h (10.135 T2-B1), with this owner map and the locked notice. Map: a range whose
    // pages all carry the texture owner's quiet bit is noted on this thread and tested again after the store
    // (CompleteCPUWrite, from the memory layer's CompleteRasterizerWrite); any other range is told now, before the store,
    // with the lock, whose classification may set the bits. Verify: the lock before the store for every range, as locked;
    // the ranges map would have noted are tested again after the store in shadow and judged there.
    VideoCommon::QuietPages* const texture_owner =
        cpu_write_texture_notice != Core::Policy::CpuWriteTextureNotice::Locked
            ? VideoCommon::SessionOwnerQuietPages(VideoCommon::QuietOwner::Texture)
            : nullptr;
    if (texture_owner == nullptr) {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.cpu_write};
        std::scoped_lock lock{texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::OnCPUWriteTexture, render_thread.get()};
        lock_timer.Acquired();
        texture_cache.WriteMemory(addr, size);
    } else {
        VideoCommon::DrawShortcuts::TextureNoticeBeforeStore(
            NoticeMode(cpu_write_texture_notice), static_cast<const VideoCommon::QuietPages*>(texture_owner),
            VideoCommon::DrawShortcuts::ThreadTextureNotices(), addr, size,
            [this, texture_owner](u64 range_addr, u64 range_size) {
                return TextureWriteLocked(range_addr, range_size, texture_owner);
            },
            VideoCommon::DrawShortcuts::texture_notice_counters, VideoCommon::BackStats::Enabled());
    }
    // The shader half does not change (10.130 T-B1): before the store, for every write the buffer cache does not hold.
    pipeline_cache.InvalidateRegion(addr, size);
    return false;
}

void RasterizerVulkan::CompleteCPUWrite() {
    device_memory.BeginDeferredCachedUpdates(); // as OnCPUWrite: an unmap waits for this notice
    SCOPE_EXIT {
        device_memory.EndDeferredCachedUpdates();
    };
    if (bw3_self_active) {
        VideoCommon::Bw3DrainPhase2BBatched(
            VideoCommon::ThreadBufferPhase2B(),
            [this](std::span<const u64> pages) {
                if (pages.size() == 1) {
                    const DAddr page_addr = static_cast<DAddr>(pages[0]) << 12;
                    // Claiming a Clean page skips buffer_cache.OnCPUWrite; notify UniformPool before unprotecting the page.
                    buffer_cache.NoteExternalUniformWrite(page_addr, Core::DEVICE_PAGESIZE);
                    device_memory.UpdatePagesCachedCount(page_addr, Core::DEVICE_PAGESIZE, -1);
                    return;
                }
                boost::container::small_vector<u64, 16> sorted(pages.begin(), pages.end());
                std::sort(sorted.begin(), sorted.end());
                boost::container::small_vector<std::pair<DAddr, size_t>, 16> runs;
                u64 run_start = sorted[0];
                u64 run_len = 1;
                for (size_t i = 1; i < sorted.size(); ++i) {
                    if (sorted[i] == run_start + run_len) {
                        ++run_len;
                    } else if (sorted[i] > run_start + run_len) {
                        runs.emplace_back(static_cast<DAddr>(run_start) << 12,
                                          static_cast<size_t>(run_len) << 12);
                        run_start = sorted[i];
                        run_len = 1;
                    }
                }
                runs.emplace_back(static_cast<DAddr>(run_start) << 12,
                                  static_cast<size_t>(run_len) << 12);
                for (const auto& [addr, sz] : runs) {
                    buffer_cache.NoteExternalUniformWrite(addr, sz);
                }
                device_memory.UpdatePagesCachedBatch(runs, -1);
            },
            [this](std::span<const VideoCommon::Bw3Range> fallbacks) {
                VideoCommon::DeferredPageCaching deferred;
                {
                    const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.cpu_write};
                    std::scoped_lock lock{buffer_cache.mutex};
                    const VideoCommon::RenderThread::CacheLockMark lock_mark;
                    const LockHoldCensus::Hold hold{LockHoldCensus::Site::OnCPUWriteBuffer, render_thread.get()};
                    lock_timer.Acquired();
                    VideoCommon::t_deferred_page_caching = &deferred;
                    SCOPE_EXIT {
                        VideoCommon::t_deferred_page_caching = nullptr;
                    };
                    VideoCommon::SessionBw3SelfCounters().fallback_metadata_locks.fetch_add(
                        1, std::memory_order_relaxed);
                    for (const VideoCommon::Bw3Range& range : fallbacks) {
                        buffer_cache.FinalizeDeferredFallbackMetadata(range.address, range.size);
                    }
                }
                if (!deferred.Empty()) {
                    deferred.ApplyAll();
                }
            });
    }
    if (VideoCommon::DrawShortcuts::ThreadTextureNotices().count == 0) {
        return;
    }
    // docs/critical-path-study.md 10.133 T2, the after-test: the guest's store is in memory (or an exclusive store failed).
    // The flow is the component of draw_shortcuts.h (10.135 T2-B1). The owner map is created before any guest thread runs
    // and never freed; a null one (no Vulkan session) tells every noted range, so none is dropped.
    VideoCommon::QuietPages* const owner = VideoCommon::SessionOwnerQuietPages(VideoCommon::QuietOwner::Texture);
    const VideoCommon::DrawShortcuts::TextureNoticeCompletion completion =
        VideoCommon::DrawShortcuts::TextureNoticeAfterStore(
            NoticeMode(cpu_write_texture_notice), static_cast<const VideoCommon::QuietPages*>(owner),
            VideoCommon::DrawShortcuts::ThreadTextureNotices(),
            [this, owner](u64 range_addr, u64 range_size) { return TextureWriteLocked(range_addr, range_size, owner); },
            VideoCommon::DrawShortcuts::texture_notice_counters, VideoCommon::BackStats::Enabled());
    if (completion.disagree != 0) [[unlikely]] {
        static Common::LogBudget budget{16};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(Render_Vulkan,
                      "[CpuWriteTextureNotice] verify disagreement: the texture owner's bits called {:#x} ({} bytes) quiet "
                      "before and after the store and the classification under the lock found an image the write marks; "
                      "map would not have told the texture cache ({} range(s) in this write; disagreements in this "
                      "session: {}; critical-path-study.md 10.135 T2-B1)",
                      completion.first_disagree.address, completion.first_disagree.size, completion.disagree,
                      note.total);
        }
    }
}

bool RasterizerVulkan::TextureWriteLocked(DAddr addr, u64 size, VideoCommon::QuietPages* owner) {
    const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.cpu_write};
    std::scoped_lock lock{texture_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    const LockHoldCensus::Hold hold{LockHoldCensus::Site::OnCPUWriteTexture, render_thread.get()};
    lock_timer.Acquired();
    if (owner == nullptr) {
        texture_cache.WriteMemory(addr, size);
        return false;
    }
    // The setter, in the mould of InnerInvalidation: the epoch BEFORE the classification; the whole pages, because a bit
    // speaks for a page; the bits after the notice, only when no image of those pages would be marked (every image there
    // is CPU-modified: telling the cache again changes nothing until an arming site, which clears the bit first).
    const u64 epoch = owner->Epoch();
    const auto [page_addr, page_size] = PageRange(addr, static_cast<std::size_t>(size));
    const bool marks = page_size != 0 && texture_cache.WriteMemoryWouldMark(page_addr, page_size);
    texture_cache.WriteMemory(addr, size);
    if (!marks && page_size != 0) {
        const std::pair<DAddr, std::size_t> range{page_addr, page_size};
        (void)owner->SetBatch(epoch, std::span{&range, 1});
    }
    return marks;
}

bool RasterizerVulkan::TakeWriteCensus(void* self, VideoCommon::WritePageCensus::Summary& summary, u64& batches) {
    auto& rasterizer = *static_cast<RasterizerVulkan*>(self);
    // The writers note under this lock, so the table is read and emptied with none of them in it.
    std::scoped_lock lock{rasterizer.buffer_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    const u64 epoch = rasterizer.write_census_epoch.load(std::memory_order_relaxed);
    batches = epoch - rasterizer.write_census_mark;
    summary = rasterizer.write_census.Summarize(batches);
    rasterizer.write_census.Clear();
    rasterizer.write_census_mark = epoch;
    return true;
}

void RasterizerVulkan::OnCacheInvalidation(DAddr addr, u64 size) {
    CatchUpRenderUnlessGuarded();
    if (addr == 0 || size == 0) {
        return;
    }

    {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::OnCacheInvalidationTexture, render_thread.get()};
        lock_timer.Acquired();
        texture_cache.WriteMemory(addr, size);
    }
    {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::OnCacheInvalidationBuffer, render_thread.get()};
        lock_timer.Acquired();
        buffer_cache.WriteMemory(addr, size);
    }
    pipeline_cache.InvalidateRegion(addr, size);
}

void RasterizerVulkan::OnCachedWrite(DAddr addr, u64 size) {
    CatchUpRenderUnlessGuarded();
    if (addr == 0 || size == 0) {
        return;
    }
    {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.cached_writes};
        std::scoped_lock lock{texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        lock_timer.Acquired();
        texture_cache.WriteMemory(addr, size);
    }
    {
        // Copies just these bytes in: marking the pages CPU-modified instead re-uploads them
        // whole from guest memory, over what the GPU wrote there and never copied back.
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.cached_writes};
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        lock_timer.Acquired();
        buffer_cache.CachedWriteMemory(addr, size);
    }
    pipeline_cache.InvalidateRegion(addr, size);
}

bool RasterizerVulkan::TryCacheInvalidation(DAddr addr, u64 size) {
    CatchUpRenderUnlessGuarded();
    if (addr == 0 || size == 0) return true;
    {
        const VideoCommon::BackStats::LockTimer lock_timer{VideoCommon::BackStats::shared.other_locks};
        std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        lock_timer.Acquired();
        if (buffer_cache.IsRegionGpuModified(addr, size)) return false;
        texture_cache.WriteMemory(addr, size);
        buffer_cache.WriteMemory(addr, size);
    }
    pipeline_cache.InvalidateRegion(addr, size);
    return true;
}

void RasterizerVulkan::InvalidateGPUCache() {
    texture_cache.MarkBindlessHeapDirty();
    gpu.InvalidateGPUCache();
}

void RasterizerVulkan::NoteBw3FallbacksApplied(u64 published_epoch) {
    bw3_consumer.NoteFallbacksApplied(published_epoch, render_thread && render_thread->OnRender());
}

void RasterizerVulkan::FlushPendingBw3FallbacksSlow() {
    (void)bw3_consumer.FlushPending(
        bw3_self_active, render_thread && render_thread->OnRender(), VideoCommon::SessionBw3FallbackPublished(),
        VideoCommon::SessionBw3SelfCounters(),
        [] {
            static Common::LogBudget budget{16};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(Render_Vulkan,
                          "[CpuWriteBufferNotice] FlushPendingBw3Fallbacks called on GPURender (must run only on "
                          "GPUBack before posting/lending; {} in this session; critical-path-study.md 10.240)",
                          note.total);
            }
        },
        [this] { gpu.InvalidateGPUCache(); });
}

void RasterizerVulkan::UnmapMemory(DAddr addr, u64 size) {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate);
    {
        std::scoped_lock lock{texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::UnmapMemoryTexture, render_thread.get()};
        texture_cache.UnmapMemory(addr, size);
    }
    {
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::UnmapMemoryBuffer, render_thread.get()};
        buffer_cache.WriteMemory(addr, size);
    }
    pipeline_cache.OnCacheInvalidation(addr, size);
}

void RasterizerVulkan::ModifyGPUMemory(size_t as_id, GPUVAddr addr, u64 size) {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate);
    {
        std::scoped_lock lock{texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        const LockHoldCensus::Hold hold{LockHoldCensus::Site::ModifyGPUMemoryTexture, render_thread.get()};
        texture_cache.UnmapGPUMemory(as_id, addr, size);
    }
    buffer_cache.UnmapGPUMemory(as_id, addr, size);
}

void RasterizerVulkan::NoteFenceEntry(VideoCommon::RenderView::FenceEntry entry) noexcept {
    if (posted_fence != VideoCommon::RenderView::PostedFenceMode::Off) [[unlikely]] {
        VideoCommon::RenderView::fence_post_counters.NoteEntry(entry);
    }
}

void RasterizerVulkan::CheckFenceOwner() noexcept {
    namespace RV = VideoCommon::RenderView;
    // CaughtUp reads E's own count of posted packets: only E asks it. Any other thread asks for the published count.
    const bool on_back = render_thread->OnLender() && !render_thread->OnRender();
    if (!RV::FenceOwnerOk(render_thread->OnRender(), on_back, on_back && render_thread->CaughtUp(),
                          render_thread->Played() >= render_thread->PostedPublished())) {
        RV::fence_post_counters.NoteOwnerOutside();
    }
}

void RasterizerVulkan::SignalFence(std::function<void()>&& func) {
    NoteFenceEntry(VideoCommon::RenderView::FenceEntry::Plain);
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::SignalFence);
    fence_manager.SignalFence(std::move(func));
}

void RasterizerVulkan::ReachRenderForCoalescedSignal(bool fences_delayed, VideoCommon::RenderView::CoalescedSignalEntry entry) {
    namespace RV = VideoCommon::RenderView;
    if (coalesced_signal_wait != RV::CoalescedSignalWaitMode::Catchup) [[unlikely]] {
        // none (render_thread=on). On a thread that is neither E nor R (the front) CatchUpRender's own rule stays: no entry
        // of the front passes while R is still playing.
        const bool on_other_thread = !render_thread->OnLender() && !render_thread->OnRender();
        if (!on_other_thread) {
            switch (RV::DecideCoalescedSignal(fences_delayed, coalesced_signal_wait, entry)) {
            case RV::CoalescedSignalRoute::Skip:
                RV::CoalescedSignalCounters::Add(RV::coalesced_signal_counters.skipped, 1);
                if (HasUnplayedWork()) {
                    RV::CoalescedSignalCounters::Add(RV::coalesced_signal_counters.skipped_behind, 1);
                }
                return;
            case RV::CoalescedSignalRoute::CatchUpForOwner:
                // The Deferred entry appends to the fence manager's list of the queue, which is R's (10.151): it reaches R as
                // it does with catchup. HasUnplayedWork reads E's own count, so only E asks it (R is never behind itself).
                RV::CoalescedSignalCounters::Add(RV::coalesced_signal_counters.deferred_reached, 1);
                if (render_thread->OnLender() && !render_thread->OnRender() && HasUnplayedWork()) {
                    RV::CoalescedSignalCounters::Add(RV::coalesced_signal_counters.deferred_behind, 1);
                }
                CatchUpRender(RV::CatchUpSite::SignalFence);
                return;
            case RV::CoalescedSignalRoute::CatchUp:
                break;
            }
        }
        RV::CoalescedSignalCounters::Add(RV::coalesced_signal_counters.kept, 1);
    }
    CatchUpRender(RV::CatchUpSite::SignalFence);
}

void RasterizerVulkan::SignalFenceCoalesced(std::function<void()>&& func) {
    // Read once, here: this decides whether R is reached and the fence manager gets the same answer and does not read the
    // settings again (the accuracy can change while the game runs, and the two would then disagree about whether a fence is
    // created, with R not caught up).
    // The rule of this wrapper (docs/critical-path-study.md 10.133): whoever hands a signal an operation that writes guest
    // memory through a pointer must have reached R before (as the QMD release does, through the stream-write guard of the
    // memory manager, and as Query and QueryAtDevice do for a report), or have passed the decision of Q1 (the page checked
    // and stamped). Not reaching R here is only for a signal that touches nothing R owns.
    // Q1 (10.129): the decision of a Payload report with a fence arrives handed (TryPayloadQueryOnEngine) and is taken here,
    // not read again.
    const bool fences_delayed = handed_fence_decision.Take([] { return VideoCommon::FencesDelayed(); });
    ReachRenderForCoalescedSignal(fences_delayed, VideoCommon::RenderView::CoalescedSignalEntry::Now);
    fence_manager.SignalFenceCoalesced(std::move(func), fences_delayed);
}

void RasterizerVulkan::SignalFenceCoalescedDeferred(std::function<void()>&& func) {
    // Read once, here: this decides whether R is reached and the fence manager gets the same answer and does not read the
    // settings again (the accuracy can change while the game runs, and the two would then disagree about whether a fence is
    // created, with R not caught up).
    // The rule of this wrapper (docs/critical-path-study.md 10.133): whoever hands a signal an operation that writes guest
    // memory through a pointer must have reached R before (as the QMD release does, through the stream-write guard of the
    // memory manager, and as Query and QueryAtDevice do for a report), or have passed the decision of Q1 (the page checked
    // and stamped). Not reaching R here is only for a signal that touches nothing R owns.
    // Q1 (10.129): the decision of a Payload report with a fence arrives handed (TryPayloadQueryOnEngine) and is taken here,
    // not read again.
    const bool fences_delayed = handed_fence_decision.Take([] { return VideoCommon::FencesDelayed(); });
    ReachRenderForCoalescedSignal(fences_delayed, VideoCommon::RenderView::CoalescedSignalEntry::Deferred);
    fence_manager.SignalFenceCoalescedDeferred(std::move(func), fences_delayed);
}

void RasterizerVulkan::SignalFenceBehind(std::function<void()>&& func) {
    NoteFenceEntry(VideoCommon::RenderView::FenceEntry::Behind);
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::SignalFence);
    if (Core::Policy::Session().uniform_keep_reuse != Core::Policy::UniformKeepReuse::Off) {
        buffer_cache.NoteExternalQuietUniformWrite();
    }
    fence_manager.SignalFence(std::move(func), true); // force_delay: the operation waits for its fence
}

void RasterizerVulkan::SyncOperation(std::function<void()>&& func) {
    NoteFenceEntry(VideoCommon::RenderView::FenceEntry::SyncOperation);
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::SignalFence);
    // Every Vulkan SyncOperation that writes guest memory (QueryCacheBase) already reports its
    // exact range via NoteExternalUniformWrite; keep the coarse epoch bump only for legacy On/Verify.
    const auto keep_mode = Core::Policy::Session().uniform_keep_reuse;
    if (keep_mode == Core::Policy::UniformKeepReuse::On ||
        keep_mode == Core::Policy::UniformKeepReuse::Verify) {
        buffer_cache.NoteExternalQuietUniformWrite();
    }
    fence_manager.SyncOperation(std::move(func));
}

void RasterizerVulkan::SignalSyncPoint(u32 value) {
    if (posted_fence == VideoCommon::RenderView::PostedFenceMode::Post) [[unlikely]] {
        if (TryPostFence(VideoCommon::RenderView::FencePostKind::SyncPoint, value, false)) {
            return;
        }
    }
    NoteFenceEntry(VideoCommon::RenderView::FenceEntry::SyncPoint);
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::SignalFence);
    fence_manager.SignalSyncPoint(value);
}

void RasterizerVulkan::SignalReference() {
    if (posted_fence == VideoCommon::RenderView::PostedFenceMode::Post) [[unlikely]] {
        if (TryPostFence(VideoCommon::RenderView::FencePostKind::Reference, std::nullopt, false)) {
            return;
        }
    }
    NoteFenceEntry(VideoCommon::RenderView::FenceEntry::Reference);
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::SignalFence);
    fence_manager.SignalReference();
}

void RasterizerVulkan::ReleaseFences(bool force) {
    namespace RV = VideoCommon::RenderView;
    if (posted_fence == RV::PostedFenceMode::Post) [[unlikely]] {
        if (TryPostFence(RV::FencePostKind::Release, std::nullopt, force)) {
            return;
        }
    } else if (posted_fence == RV::PostedFenceMode::On) [[unlikely]] {
        // docs/critical-path-study.md 10.147 FN1 (10.142 FN1-B1): the release is skipped only with the mark off and R caught
        // up, on E. E is the only thread that posts, so with R caught up nothing sets the mark between the reads and the
        // return; R is the thread that may set it late (a report with a fence it touches), hence the second condition.
        // 10.159 FN1-B4: R's state is observed first and the mark is read after (DecideFencePostReading calls the two in that
        // order): R sets the mark before it publishes that it played, so the second read sees it.
        const RV::FencePostDecision decision = RV::DecideFencePostReading(
            {.mode = posted_fence,
             .render_on = render_thread_on,
             .forced = force,
             .on_back = render_thread_on && render_thread->OnLender() && !render_thread->OnRender()},
            [this] { return HasUnplayedWork(); }, [this] { return fence_manager.CoalescedPending(); });
        RV::fence_post_counters.NoteRelease(decision);
        if (decision.route == RV::FencePostRoute::Skip) {
            // WaitPendingFences(false) with the fence thread (Vulkan's) and no mark does nothing (fence_manager.h): no
            // fence is created and nothing is released.
            return;
        }
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::ReleaseFences);
    fence_manager.WaitPendingFences(force);
}

u64 RasterizerVulkan::LastQueuedFenceOpSeq() const {
    return fence_manager.LastQueuedOpSeq();
}

u64 RasterizerVulkan::CurrentOperationStamp() const {
    return fence_manager.CurrentOperationStamp();
}

void RasterizerVulkan::WaitForFenceSeq(u64 seq) {
    if (seq != 0 && fence_manager.CompletedCommitSeq() >= seq) {
        return;
    }
    if (seq != 0 && seq < fence_manager.NextCommitSeq()) {
        // Fence `seq` is already committed and queued for GPUFencingThread: wait directly
        // without parking GPURender so R keeps recording and submitting in parallel.
        fence_manager.WaitForCommittedSeqOnly(seq);
    } else {
        CatchUpRender(VideoCommon::RenderView::CatchUpSite::ReleaseFences);
        fence_manager.WaitForCommitSeq(seq);
    }
}

bool RasterizerVulkan::TryPostFence(VideoCommon::RenderView::FencePostKind kind, std::optional<u32> sync_point,
                                    bool forced) {
    namespace RV = VideoCommon::RenderView;
    const bool on_back = render_thread_on && render_thread->OnLender() && !render_thread->OnRender();
    const RV::PostedFenceDecision decision = RV::DecidePostedFenceReading(
        {.kind = kind,
         .render_on = render_thread_on,
         .lots_positional = download_lots_positional,
         .forced = forced,
         .on_back = on_back},
        [this] { return HasUnplayedWork(); }, [this] { return fence_manager.CoalescedPending(); },
        [this] { return fence_manager.CoalescedDue(); }, [this] { return query_cache.BackStreamersQuiet(); },
        [this] { return CanPostPacket(); });
    if (decision.action == RV::FencePostAction::Reach) {
        RV::fence_post_counters.NotePosted(kind, decision);
        return false;
    }
    if (decision.action == RV::FencePostAction::Skip) {
        // As On's skip: WaitPendingFences(false) with the fence thread would do nothing.
        RV::fence_post_counters.NotePosted(kind, decision);
        return true;
    }
    PostedSlot* const slot = BeginPostedPacket();
    if (slot == nullptr) {
        RV::fence_post_counters.NotePosted(kind, {RV::FencePostAction::Reach, RV::FencePostReach::NoSlot, RV::FencePostSkip::Count});
        return false;
    }
    RV::fence_post_counters.NotePosted(kind, decision);
    // The back's half, in the order of docs/critical-path-study.md 10.176 item 2: the guest increment and the reset of the
    // mark, the packet, InvalidateGPUCache (where SignalFenceBody calls it).
    fence_manager.PostFenceOnBack(sync_point);
    slot->kind = RV::PacketKind::Fence;
    slot->fence = {.kind = kind, .has_sync_point = sync_point.has_value(), .sync_point = sync_point.value_or(0)};
    EndPostedPacket(*slot);
    const u64 catchups_before = cached_write_catchups;
    InvalidateGPUCache();
    if (cached_write_catchups != catchups_before) {
        // A held write reached R at the "memory invalidate" site: the reach moved there, counted apart.
        RV::FencePostCounters::Add(RV::fence_post_counters.held_write_reached, 1);
    }
    return true;
}

void RasterizerVulkan::PlayPostedFence(PostedSlot& slot) {
    namespace RV = VideoCommon::RenderView;
    fence_manager.SignalFencePosted(slot.fence.has_sync_point ? std::optional<u32>{slot.fence.sync_point} : std::nullopt);
    if (const auto [waits, ns] = fence_manager.TakePostedLockWaits(); waits != 0) {
        RV::FencePostCounters::Add(RV::fence_post_counters.render_lock_waits, waits);
        RV::FencePostCounters::Add(RV::fence_post_counters.render_lock_wait_ns, ns);
    }
}

std::optional<VideoCommon::FenceWaitStats::FenceWork> RasterizerVulkan::PendingFenceWork() {
    NoteFenceEntry(VideoCommon::RenderView::FenceEntry::PendingWork);
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::ReleaseFences);
    return fence_manager.PendingFenceWork();
}

void RasterizerVulkan::FlushAndInvalidateRegion(DAddr addr, u64 size,
                                                VideoCommon::CacheType which) {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate);
    if (VideoCommon::IsHighAccuracyPart(VideoCommon::HighAccuracyPart::FlushOnInvalidate)) {
        FlushRegion(addr, size, which);
    }
    InvalidateRegion(addr, size, which);
}

bool RasterizerVulkan::TryPostWaitForIdle() {
    namespace RV = VideoCommon::RenderView;
    namespace RT = VideoCommon::RenderThread;
    RT::ThrowIfFatalHalt();
    const auto refuse = [](RV::WfiRefusal reason) {
        if (VideoCommon::BackStats::Enabled()) {
            RV::CheckCounters::Add(RV::checks.wfi_refusals[static_cast<std::size_t>(reason)], 1);
        }
        return false;
    };
    if (!CanPostPacket()) {
        return refuse(RV::WfiRefusal::Context);
    }

    auto& posted = *posted_draws;
    auto& pages = posted.wfi_sync_pages;
    if (const auto reason = RV::WfiReason(
            Settings::IsGPUFenceBehaviorAccurate(), query_cache_runtime.SamplesCpuOnly(),
            maxwell3d->regs.transform_feedback_enabled != 0,
            posted.tfb_active_since_wfi || maxwell3d->TransformFeedbackActiveSinceWfi(),
            pages.Uncertain(), wfi_guest_sync, [this] { return query_cache_runtime.CounterStreamersHavePendingSync(); },
            [this] { return query_cache_runtime.GuestStreamerHasPendingSync(); })) {
        if (*reason == RV::WfiRefusal::GuestSync && wfi_guest_sync == RV::WfiGuestSyncMode::Verify) {
            // docs/critical-path-study.md 10.129 W1, verify: what carry would take here, compared after the catch-up
            // (WaitForIdle, NotifyWfiWithGuestVerify) with what SyncWrites writes then; the effect runs once, there.
            wfi_guest_peek.clear();
            wfi_guest_peek_ids.clear();
            query_cache_runtime.PeekGuestSync(wfi_guest_peek, wfi_guest_peek_ids);
            wfi_guest_verify_armed = true;
        }
        return refuse(*reason);
    }
    const bool carry_guest = wfi_guest_sync == RV::WfiGuestSyncMode::Carry;
    if (carry_guest) {
        // docs/critical-path-study.md 10.129 W1, carry: the pages of the guest values join the window before the targets
        // are obtained, so a target covers each. Peeked only: nothing is taken before the last refusal below (a refused WFI
        // leaves them to SyncWrites after the catch-up, and the window is cleared there). The take after it can only
        // drop a value a guest CPU write invalidated meanwhile, whose page stays covered.
        wfi_guest_peek.clear();
        wfi_guest_peek_ids.clear();
        query_cache_runtime.PeekGuestSync(wfi_guest_peek, wfi_guest_peek_ids);
        for (const auto& value : wfi_guest_peek) {
            NoteSamplesSyncRange(static_cast<DAddr>(value.address), static_cast<std::size_t>(value.size));
        }
        if (pages.Uncertain()) {
            return refuse(RV::WfiRefusal::Uncertain);
        }
    }
    PostedSlot* const slot = BeginPostedPacket();
    if (slot == nullptr) {
        return refuse(RV::WfiRefusal::Context);
    }
    if (!samples_budget.TryReserveWfi(!HasUnplayedWork(), query_cache_runtime.UnbudgetedLedgerMutations(),
                                      SamplesPressureSource())) {
        return refuse(RV::WfiRefusal::Budget);
    }

    slot->kind = RV::PacketKind::WaitForIdle;
    slot->wfi_targets.clear();
    slot->wfi_guest_values.clear();
    if (carry_guest) {
        // Taken with SyncWrites' filter and marked synchronized, as SyncWrites does; nothing reads IsHostSynced, and the
        // values reach the host buffers in this packet, before anything E posts or records after it.
        query_cache_runtime.TakeGuestSync(slot->wfi_guest_values);
        if (!slot->wfi_guest_values.empty()) {
            RV::WfiGuestSyncCounters::Add(RV::wfi_guest_sync_counters.carried_wfis, 1);
            RV::WfiGuestSyncCounters::Add(RV::wfi_guest_sync_counters.carried_values, slot->wfi_guest_values.size());
        }
    }
    const auto ranges = pages.Empty() ? std::vector<RV::WfiSyncPages::Range>{} : pages.Coalesce();
    if (render_thread->CaughtUp()) {
        capped_ticks.Arm(scheduler.CurrentTick());
    }
    submit_gate.BeginPrepare();
    auto end_prepare = SCOPE_GUARD { submit_gate.EndPrepare(); };
    try {
        std::scoped_lock lock{buffer_cache.mutex};
        const RT::CacheLockMark lock_mark;
        RenderHalves::phase = RenderHalves::Phase::EHalf;
        RenderHalves::continuation = &slot->cont;
        VideoCommon::RenderPages::preparing_packet = slot->number;
        buffer_cache.runtime.SetDeferRetireWaits(true);
        SCOPE_EXIT {
            VideoCommon::RenderPages::preparing_packet = 0;
            buffer_cache.runtime.SetDeferRetireWaits(false);
            RenderHalves::continuation = nullptr;
            RenderHalves::phase = RenderHalves::Phase::Whole;
        };
        BufferCacheRuntime::DrawCommandsScope commands{buffer_cache.runtime};
        RV::PreparePostedWfi(
            [&] {
                if (!ranges.empty()) {
                    buffer_cache.BufferOperations([&] {
                        slot->wfi_targets.clear();
                        for (const auto& [first, end] : ranges) {
                            const auto [buffer, offset] = buffer_cache.ObtainCPUBuffer(
                                first, static_cast<u32>(end - first), VideoCommon::ObtainBufferSynchronize::FullSynchronize,
                                RV::WfiDestinationOperation<VideoCommon::ObtainBufferOperation>);
                            // A CPU upload must stay behind the query write in this tick.
                            buffer->MarkUsage(offset, end - first);
                            buffer_cache.NoteUniformWrite(first, end - first);
                            slot->wfi_targets.push_back({first, end, buffer->Handle(), offset});
                        }
                    });
                    if (buffer_cache.any_buffer_uploaded) {
                        buffer_cache.runtime.PostCopyBarrier();
                        buffer_cache.any_buffer_uploaded = false;
                    }
                    buffer_cache.runtime.PinWfiTargets(slot->wfi_targets);
                }
                buffer_cache.AccumulateFlushes();
            },
            [&] { commands.Detach(slot->cont.commands.Target()); });
    } catch (...) {
        RT::PublishFatalHalt();
        slot->cont.commands.Begin(slot->number);
        slot->wfi_targets.clear();
        slot->wfi_guest_values.clear();
        LOG_CRITICAL(Render_Vulkan, "[RenderThread] WFI preparation failed after opening the buffer command scope");
        throw;
    }

    for (const auto& [first, end] : ranges) {
        posted.marks.MarkQuery(first, end - first);
        if (posted.ledger_marks) {
            posted.pending.Raise(first, end - first, slot->number, VideoCommon::PendingKind::Report);
        }
    }
    const bool took_carried = !posted.pending_carried.Empty();
    if (took_carried) {
        posted.pending_carried.TakeAll(slot->carried);
        RV::CheckCounters::Add(RV::checks.carried_in_other, slot->carried.Size());
    } else {
        slot->carried.Clear();
    }
    const std::uint64_t wfi_number = render_thread->Post(&RasterizerVulkan::PlayPosted, slot);
    // docs/critical-path-study.md 10.129 N1: R syncs guest memory in this packet (Posted() + 1 before the post); a list
    // cut of the split's front waits up to it. 0: it ran here, no R to wait for.
    if (wfi_number != 0) {
        render_thread->PublishGuestWriteMark(wfi_number);
    }
    if (took_carried) {
        posted.has_pending_carried.store(false, std::memory_order_release);
    }
    submit_gate.EndPrepare();
    end_prepare.Cancel();
    if (VideoCommon::BackStats::Enabled()) {
        RV::CheckCounters::Add(RV::checks.posted_wfis, 1);
        RV::CheckCounters::Add(RV::checks.wfi_sync_pages, pages.Size());
        RV::CheckCounters::Add(RV::checks.wfi_seals_charged, samples_budget.Room().tail_has_report ? 1 : 0);
    }
    samples_budget.CommitWfi();
    pages.Clear();
    return true;
}

void RasterizerVulkan::WaitForIdle() {
    if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium compute write order line (3.38)
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.wait_for_idle_calls, 1);
    }
    if (render_thread_on && TryPostWaitForIdle()) {
        return;
    }
    if (Core::Policy::Session().uniform_keep_reuse != Core::Policy::UniformKeepReuse::Off) {
        buffer_cache.NoteExternalQuietUniformWrite();
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::WaitForIdle);
    if (wfi_guest_sync == VideoCommon::RenderView::WfiGuestSyncMode::Verify) [[unlikely]] {
        NotifyWfiWithGuestVerify();
    } else {
        query_cache.NotifyWFI();
    }
    RecordWfiBarrier();
    fence_manager.SignalOrdering();
    if (render_thread_on) {
        posted_draws->wfi_sync_pages.Clear();
        posted_draws->tfb_active_since_wfi = false;
        if (maxwell3d) {
            maxwell3d->ClearTransformFeedbackSinceWfi();
        }
    }
}

void RasterizerVulkan::NotifyWfiWithGuestVerify() {
    namespace RV = VideoCommon::RenderView;
    // The same thread as NotifyWFI, after the catch-up: R is idle and never touches the guest streamer anyway.
    const bool armed = std::exchange(wfi_guest_verify_armed, false);
    if (!armed) {
        // Refused before the guest values were asked (or WaitForIdle without the posted path): not compared.
        if (query_cache_runtime.GuestStreamerHasPendingSync()) {
            RV::WfiGuestSyncCounters::Add(RV::wfi_guest_sync_counters.uncompared, 1);
        }
        query_cache.NotifyWFI();
        return;
    }
    wfi_guest_written.clear();
    query_cache_runtime.BeginGuestSyncCapture();
    {
        SCOPE_EXIT {
            query_cache_runtime.EndGuestSyncCapture(wfi_guest_written);
        };
        query_cache.NotifyWFI(); // the effect, once: the path of refuse
    }
    const RV::WfiGuestComparison result = RV::CompareWfiGuestValues(
        wfi_guest_peek, [this](std::size_t i) { return query_cache_runtime.GuestQueryStillSyncs(wfi_guest_peek_ids[i]); },
        wfi_guest_written);
    RV::WfiGuestSyncCounters::Add(RV::wfi_guest_sync_counters.compared, 1);
    RV::WfiGuestSyncCounters::Add(RV::wfi_guest_sync_counters.changed_in_window, result.changed_in_window);
    if (result.disagree) [[unlikely]] {
        RV::WfiGuestSyncCounters::Add(RV::wfi_guest_sync_counters.disagree, 1);
        static std::atomic<u64> seen{};
        if (const u64 count = seen.fetch_add(1, std::memory_order_relaxed) + 1;
            count <= 8 || std::has_single_bit(count)) {
            LOG_ERROR(Render_Vulkan,
                      "[WfiGuestSync] disagree: carry would have taken {} guest values ({} invalidated since), "
                      "SyncWrites wrote {} after the catch-up (first taken {:#x}, first written {:#x}; {} so far)",
                      wfi_guest_peek.size(), result.changed_in_window, wfi_guest_written.size(),
                      wfi_guest_peek.empty() ? u64{0} : wfi_guest_peek.front().address,
                      wfi_guest_written.empty() ? u64{0} : wfi_guest_written.front().address, count);
        }
    }
}

void RasterizerVulkan::RecordWfiBarrier() {
    // Everything but wait pixel operations. This intentionally includes FRAGMENT_SHADER_BIT because
    // fragment shaders can still write storage buffers.
    VkPipelineStageFlags flags =
        VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_VERTEX_INPUT_BIT |
        VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_TESSELLATION_CONTROL_SHADER_BIT |
        VK_PIPELINE_STAGE_TESSELLATION_EVALUATION_SHADER_BIT |
        VK_PIPELINE_STAGE_GEOMETRY_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
    if (device.IsExtTransformFeedbackSupported()) {
        flags |= VK_PIPELINE_STAGE_TRANSFORM_FEEDBACK_BIT_EXT;
    }

    if (device.IsExtMeshShaderSupported()) {
        flags |= VK_PIPELINE_STAGE_TASK_SHADER_BIT_EXT | VK_PIPELINE_STAGE_MESH_SHADER_BIT_EXT;
    }

    scheduler.RequestOutsideRenderPassOperationContext();
    // S16.44 (docs/native-shader-gaps.md): one pipeline barrier with memory visibility to every later command (an event
    // pair would wait for the stages but make no write visible).
    constexpr ComputeWriteOrder::WaitForIdleOrder order = ComputeWriteOrder::kWaitForIdle;
    scheduler.Record([flags](vk::CommandBuffer cmdbuf) {
        const VkMemoryBarrier barrier{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = order.src_access,
            .dstAccessMask = order.dst_access,
        };
        cmdbuf.PipelineBarrier(flags, order.dst_stage, 0, barrier);
    });
}

bool RasterizerVulkan::TryPostFragmentBarrier() {
    CatchUpCensus::Refusal census{CatchUpCensus::Refused::FragmentBarrier};
    PostedSlot* const slot = BeginPostedPacket();
    if (slot == nullptr) {
        return false;
    }
    // Touches neither the samples counter nor the buffer cache (no samples_budget), like the conditional-rendering End.
    slot->kind = VideoCommon::RenderView::PacketKind::FragmentBarrier;
    EndPostedPacket(*slot);
    VideoCommon::RenderView::CheckCounters::Add(VideoCommon::RenderView::checks.posted_fragment_barriers, 1);
    census.Accepted();
    return true;
}

void RasterizerVulkan::FragmentBarrier() {
    texture_cache.MarkBindlessHeapDirty();
    // PD2-E5-B5: with render_thread=on the barrier is a packet R plays in order, instead of E catching R up for it.
    if (render_thread_on && TryPostFragmentBarrier()) {
        return;
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::Other);
    static const bool defer_fb = [] {
        const char* val = std::getenv("EDEN_DEFER_FRAGMENT_BARRIER");
        return val == nullptr || *val == '\0' || val[0] != '0';
    }();
    if (defer_fb) {
        scheduler.DeferFragmentBarrier();
    } else {
        // We already put barriers when a render pass finishes
        scheduler.RequestOutsideRenderPassOperationContext();
    }
}

void RasterizerVulkan::TiledCacheBarrier() {
    texture_cache.MarkBindlessHeapDirty();
    // PD2-E5-B5: a declared no-op, so it does not catch R up either (nothing is recorded that R's order could change).
    // TODO: Implementing tiled barriers requires rewriting a good chunk of the Vulkan backend
}

void RasterizerVulkan::FlushCommands() {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::Submit);
    if (draw_counter == 0) {
        return;
    }
    draw_counter = 0;
    // docs/speed-round.md V3.1 item 1 (our port of Frizti/Fritchii c338269b, default since
    // 0d9dc6e3): nothing recorded since the last submit, nothing to send. A fence with pending
    // draws is flushed by InnerFence::Queue and then again here by SignalFence; the second submit
    // carried an empty command buffer. Nobody reads the tick of this flush (the function returns
    // nothing, and Scheduler::Wait flushes by itself when it waits on the current tick).
    if (!scheduler.RecordedSinceSubmit()) {
        if (VideoCommon::BackStats::Enabled()) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.flushes_skipped, 1);
        }
        return;
    }
    const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::FlushCommands}; // EDEN_LOT_CENSUS (SB1)
    scheduler.Flush();
}

void RasterizerVulkan::OnGpuThreadIdle() {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::Submit);
    CollectCommandCapture();
    fence_manager.FlushCoalesced();
    FlushCommands();
}

void RasterizerVulkan::FlushCommandsBatched() {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::Submit);
    CollectCommandCapture();
    // Hold back small batches: draw_counter counts draws and dispatches since the last submit.
    // Anything that needs the work on the GPU (fences, sync points, presents, readbacks) submits itself.
    static constexpr u32 MAX_HELD_OPS = 192;
    static constexpr auto MAX_HOLD = std::chrono::microseconds{2500};
    const auto now = std::chrono::steady_clock::now();
    if (draw_counter >= MAX_HELD_OPS || now - last_list_flush >= MAX_HOLD) {
        last_list_flush = now;
        FlushCommands();
    }
}

void RasterizerVulkan::TickFrame() {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::Submit);
    if (render_thread && maxwell3d != nullptr) {
        // render_thread=on, R caught up (Scheduler::NoteVertexBind): the back binds every vertex buffer again at its next
        // draw, so the binds the scheduler records again after a submission never name a buffer older than this frame.
        for (u32 index = 0; index < VideoCommon::NUM_VERTEX_BUFFERS; ++index) {
            maxwell3d->dirty.flags[VideoCommon::Dirty::VertexBuffer0 + index] = true;
        }
        scheduler.ForgetVertexBinds();
    }
    VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.frame, 1);
    draw_counter = 0;
    guest_descriptor_queue.TickFrame();
    compute_pass_descriptor_queue.TickFrame();
    descriptor_buffer_ring.TickFrame();
    fence_manager.TickFrame();
    staging_pool.TickFrame();
    {
        std::scoped_lock lock{texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        texture_cache.TickFrame();
    }
    bool flush_early = false;
    {
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        // docs/draw-path-plan.md 32.188 (native_read_back=trap-early): the copies of what the frame's draws wrote over the
        // pages read before (R caught up above: every draw posted is recorded before them).
        flush_early = buffer_cache.RecordEarlyDownloads();
        buffer_cache.TickFrame();
    }
    // Outside the cache's lock (PD2-E4-B2): the early copies go to the device now, not behind the next frame's work.
    // diag_ceiling=early-no-flush (critical-path-study.md 10.3): recorded, not submitted here.
    NoteDiagCeilingSkipped(VideoCommon::DiagCeiling::CountsSkippedFlush(diag_ceiling, flush_early, false));
    if (VideoCommon::DiagCeiling::Flushes(diag_ceiling, flush_early, false)) {
        const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::TickFrame}; // EDEN_LOT_CENSUS (SB1)
        scheduler.Flush();
    }
}

bool RasterizerVulkan::AccelerateConditionalRendering() {
    namespace RV = VideoCommon::RenderView;
    const auto& regs = maxwell3d->regs;
    const u32 override_mode = static_cast<u32>(regs.render_enable_override);
    const u32 render_mode = static_cast<u32>(regs.render_enable.mode);
    if (VideoCommon::BackStats::Enabled()) { // PD2-E5-A1: one read of the flag per call when the statistics are off
        switch (RV::ClassifyAcrKind(override_mode, render_mode)) {
        case RV::AcrKind::Override: RV::CheckCounters::AddSingleWriter(RV::checks.acr_override, 1); break;
        case RV::AcrKind::True: RV::CheckCounters::AddSingleWriter(RV::checks.acr_true, 1); break;
        case RV::AcrKind::False: RV::CheckCounters::AddSingleWriter(RV::checks.acr_false, 1); break;
        case RV::AcrKind::Conditional: RV::CheckCounters::AddSingleWriter(RV::checks.acr_conditional, 1); break;
        case RV::AcrKind::CompareValues: RV::CheckCounters::AddSingleWriter(RV::checks.acr_compare_values, 1); break;
        case RV::AcrKind::Unknown: break; // answered by the slow path's default: false
        }
    }
    if (render_thread_on) {
        // PD2-E5-A2 (docs/draw-path-plan.md 32.11): the non-conditional states read no query and no guest memory; they only
        // end a region R may have open, in stream order. No wait for R, no FlushCaching (the draw flushes its own).
        switch (RV::ClassifyAcr(override_mode, render_mode, hcr_may_be_active)) {
        case RV::AcrPath::FastSkipNoOp:
            if (VideoCommon::BackStats::Enabled()) {
                RV::CheckCounters::AddSingleWriter(RV::checks.acr_fast_skipped, 1);
            }
            return false;
        case RV::AcrPath::FastPostEnd:
            if (PostedSlot* const slot = BeginPostedPacket(); slot != nullptr) {
                slot->kind = RV::PacketKind::EndConditionalRendering;
                EndPostedPacket(*slot);
                hcr_may_be_active = false;
                if (VideoCommon::BackStats::Enabled()) {
                    RV::CheckCounters::AddSingleWriter(RV::checks.acr_fast_posted, 1);
                }
                return false;
            }
            break; // not on E, or no channel: the slow path catches R up and rewrites the flag
        case RV::AcrPath::SlowCatchUp:
            break;
        }
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::Query);
    gpu_memory->FlushCaching();
    const bool active = query_cache.AccelerateHostConditionalRendering();
    hcr_may_be_active = RV::HcrMayBeActiveAfterSlow(override_mode, render_mode, active);
    return active;
}

bool RasterizerVulkan::HasDrawTransformFeedback() {
    return device.IsTransformFeedbackDrawSupported();
}

VideoCommon::ConfirmedGpuImages::BlitProof RasterizerVulkan::ProbeProvenBlit(
    const Tegra::Engines::Fermi2D::Surface& src, const Tegra::Engines::Fermi2D::Surface& dst,
    const Tegra::Engines::Fermi2D::Config& copy_config) {
    namespace CGI = VideoCommon::ConfirmedGpuImages;
    CGI::BlitProof out;
    out.proven = false;
    out.miss_reason = CGI::ProvenMissReason::Unnamed;
    if (gpu_memory == nullptr || render_thread == nullptr || !posted_draws) {
        return out;
    }
    Tegra::MemoryManager& memory = *gpu_memory;
    const u64 as_id = memory.GetID();
    const u64 gen_before = memory.CommandMapGeneration();
    if (!VideoCommon::RenderPages::GuardStable(gen_before, gen_before)) {
        out.miss_reason = CGI::ProvenMissReason::MapChanged;
        return out;
    }
    const VideoCommon::ImageInfo src_info(src);
    const VideoCommon::ImageInfo dst_info(dst);
    const u64 src_size = VideoCommon::CalculateGuestSizeInBytes(src_info);
    const u64 dst_size = VideoCommon::CalculateGuestSizeInBytes(dst_info);
    const auto src_cpu = PostedDraws::TranslateContiguousSurface(memory, src.Address(), src_size);
    const auto dst_cpu = PostedDraws::TranslateContiguousSurface(memory, dst.Address(), dst_size);
    if (!src_cpu || !dst_cpu) {
        out.miss_reason = CGI::ProvenMissReason::Unnamed;
        return out;
    }
    const bool any_mark = posted_draws->marks.AnyImage(*src_cpu, src_size) ||
                          posted_draws->marks.AnyRenderTarget(*src_cpu, src_size) ||
                          posted_draws->marks.AnyImage(*dst_cpu, dst_size) ||
                          posted_draws->marks.AnyRenderTarget(*dst_cpu, dst_size);
    if (!any_mark) {
        out.miss_reason = CGI::ProvenMissReason::CpuOnlyMarks;
        return out;
    }
    const u64 played = render_thread->Played();
    posted_draws->pending_target_exclusions.Prune(played);
    const CGI::SurfaceQuery src_query{
        .as_id = as_id,
        .gpu_addr = src.Address(),
        .cpu_addr = *src_cpu,
        .size = src_size,
        .surface = PostedDraws::MakeSurfaceDescriptor(src_info),
    };
    const CGI::SurfaceQuery dst_query{
        .as_id = as_id,
        .gpu_addr = dst.Address(),
        .cpu_addr = *dst_cpu,
        .size = dst_size,
        .surface = PostedDraws::MakeSurfaceDescriptor(dst_info),
    };
    const bool allow_depth_color_relaxation =
        src_info.format == dst_info.format && copy_config.filter == Tegra::Engines::Fermi2D::Filter::Point;
    out = CGI::ProveBlitFromConfirmed(texture_cache.ConfirmedImages(), posted_draws->pending_target_exclusions,
                                      played, gen_before, src_query, dst_query, allow_depth_color_relaxation);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (!VideoCommon::RenderPages::GuardStable(gen_before, memory.CommandMapGeneration())) {
        out.proven = false;
        out.miss_reason = CGI::ProvenMissReason::MapChanged;
    }
    return out;
}

bool RasterizerVulkan::AccelerateSurfaceCopy(const Tegra::Engines::Fermi2D::Surface& src,
                                             const Tegra::Engines::Fermi2D::Surface& dst,
                                             const Tegra::Engines::Fermi2D::Config& copy_config) {
    namespace RV = VideoCommon::RenderView;
    namespace CGI = VideoCommon::ConfirmedGpuImages;
    CatchUpCensus::NoteBlit(CatchUpCensus::Blit::SurfaceCopy, render_thread_on, render_thread.get(),
                            copy_config.must_accelerate);
    RV::BlitRoute route = RV::BlitRoute::CatchUp;
    CGI::BlitProof proof;
    const bool proven_mode =
        posted_blit == RV::PostedBlitMode::Proven || posted_blit == RV::PostedBlitMode::ProvenVerify;
    bool probed_for_proven = false;
    bool recent_accelerated_hit = false;
    if (posted_blit != RV::PostedBlitMode::Off) [[unlikely]] {
        // docs/critical-path-study.md 10.129 B1 and 10.257 (P2-B): a must_accelerate copy answers true whatever R holds,
        // and under proven a !must_accelerate copy proven clean and GPU-modified does too (posting with
        // must_accelerate=true so a concurrent DownloadMemory cannot make R decline after E answered true).
        // Under posted_blit=on, a zero-per-draw-cost cache of recently accelerated copies (invalidated by
        // CommandMapGeneration or TextureCache::BlitProofRevokeEpoch) posts recurring !must_accelerate blits without
        // catching R up.
        RV::PostedBlitInputs in;
        in.mode = posted_blit;
        in.must_accelerate = copy_config.must_accelerate;
        in.can_post = CanPostPacket();
        if (!in.must_accelerate && in.can_post) {
            if (proven_mode) {
                proof = ProbeProvenBlit(src, dst, copy_config);
                probed_for_proven = true;
                in.proven = proof.proven;
            } else if (posted_blit == RV::PostedBlitMode::On &&
                       recent_accelerated_blits.Matches(gpu_memory->GetID(), gpu_memory->CommandMapGeneration(),
                                                        texture_cache.BlitProofRevokeEpoch(), src, dst,
                                                        copy_config.filter)) {
                recent_accelerated_hit = true;
                in.must_accelerate = true;
            }
        }
        bool unnamed = false;
        route = RV::DecidePostedBlit(in, [&] {
            // The copy rides in the next packet (TryPostBlit posts nothing before it).
            unnamed = !posted_draws->NoteBlitSurfaces(*gpu_memory, src, dst, render_thread->Posted() + 1);
            return !unnamed;
        });
        if (route == RV::BlitRoute::Post) {
            Tegra::Engines::Fermi2D::Config posted_config = copy_config;
            const bool from_proven = !copy_config.must_accelerate && (proof.proven || recent_accelerated_hit);
            if (from_proven) {
                posted_config.must_accelerate = true;
            }
            if (TryPostBlit(src, dst, posted_config)) {
                RV::PostedBlitCounters::Add(RV::posted_blit_counters.posted, 1);
                if (from_proven) {
                    RV::PostedBlitCounters::Add(RV::posted_blit_counters.proven_posted, 1);
                }
                return true;
            }
        }
        RV::PostedBlitCounters::Add(RV::posted_blit_counters.caught_up, 1);
        if (unnamed) {
            RV::PostedBlitCounters::Add(RV::posted_blit_counters.unnamed, 1);
        }
    }
    // The path of before (and of a copy not posted): R caught up, the copy on E, its answer to the engine.
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::BlitCopy);
    std::scoped_lock lock{texture_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    const bool check_proven_verify =
        route == RV::BlitRoute::Verify && !copy_config.must_accelerate && proof.proven;
    const bool still_confirmed =
        check_proven_verify &&
        texture_cache.ConfirmedImages().StillConfirmed(proof.matched_entry.image_id,
                                                       proof.matched_entry.slot_generation);
    const bool accelerated = texture_cache.BlitImage(dst, src, copy_config);
    if (accelerated && !copy_config.must_accelerate && posted_blit == RV::PostedBlitMode::On) {
        recent_accelerated_blits.Record(gpu_memory->GetID(), gpu_memory->CommandMapGeneration(),
                                        texture_cache.BlitProofRevokeEpoch(), src, dst, copy_config.filter);
    }
    if (!accelerated) {
        CatchUpCensus::NoteSurfaceCopyDeclined(copy_config.must_accelerate);
    }
    if (route == RV::BlitRoute::Verify) {
        if (copy_config.must_accelerate) {
            // posted_blit=verify/proven-verify: check must_accelerate copy answers true.
            RV::PostedBlitCounters::Add(RV::posted_blit_counters.compared, 1);
            if (RV::PostedBlitDisagrees(route, accelerated)) [[unlikely]] {
                RV::PostedBlitCounters::Add(RV::posted_blit_counters.disagree, 1);
                static std::atomic<u64> seen{};
                if (const u64 count = seen.fetch_add(1, std::memory_order_relaxed) + 1;
                    count <= 8 || std::has_single_bit(count)) {
                    LOG_ERROR(Render_Vulkan,
                              "[PostedBlit] disagree: a must_accelerate surface copy (dst {:#x}, src {:#x}) answered "
                              "false; posted, the engine's software blit would not have run ({} so far)",
                              dst.Address(), src.Address(), count);
                }
            }
        } else if (proof.proven) {
            if (accelerated) {
                RV::PostedBlitCounters::Add(RV::posted_blit_counters.proven_hit, 1);
            } else if (!still_confirmed) {
                RV::PostedBlitCounters::Add(RV::posted_blit_counters.proven_revoked_during_catchup, 1);
            } else {
                RV::PostedBlitCounters::Add(RV::posted_blit_counters.proven_disagree, 1);
                static std::atomic<u64> proven_seen{};
                if (const u64 count = proven_seen.fetch_add(1, std::memory_order_relaxed) + 1;
                    count <= 8 || std::has_single_bit(count)) {
                    LOG_ERROR(Render_Vulkan,
                              "[PostedBlit] proven-verify disagree: a proven surface copy (dst {:#x}, src {:#x}, "
                              "image {}) answered false while still confirmed ({} so far)",
                              dst.Address(), src.Address(), proof.matched_entry.image_id, count);
                }
            }
        }
    }
    if (!copy_config.must_accelerate && proven_mode && (!probed_for_proven || !proof.proven)) {
        if (!accelerated) {
            RV::PostedBlitCounters::Add(RV::posted_blit_counters.sw_kept_sync, 1);
        } else if (probed_for_proven) {
            RV::PostedBlitCounters::Add(RV::posted_blit_counters.proven_miss_accelerated, 1);
            switch (proof.miss_reason) {
            case CGI::ProvenMissReason::CpuOnlyMarks:
                RV::PostedBlitCounters::Add(RV::posted_blit_counters.miss_cpu_only_marks, 1);
                break;
            case CGI::ProvenMissReason::NotInTable:
                RV::PostedBlitCounters::Add(RV::posted_blit_counters.miss_not_in_table, 1);
                break;
            case CGI::ProvenMissReason::PendingTarget:
                RV::PostedBlitCounters::Add(RV::posted_blit_counters.miss_pending_target, 1);
                break;
            case CGI::ProvenMissReason::ConcurrentUpdate:
                RV::PostedBlitCounters::Add(RV::posted_blit_counters.miss_concurrent_update, 1);
                break;
            case CGI::ProvenMissReason::MapChanged:
                RV::PostedBlitCounters::Add(RV::posted_blit_counters.miss_map_changed, 1);
                break;
            case CGI::ProvenMissReason::GeomOrFormat:
                RV::PostedBlitCounters::Add(RV::posted_blit_counters.miss_geom_or_format, 1);
                break;
            case CGI::ProvenMissReason::Unnamed:
            case CGI::ProvenMissReason::None:
                RV::PostedBlitCounters::Add(RV::posted_blit_counters.miss_unnamed, 1);
                break;
            }
        }
    }
    return accelerated;
}

bool RasterizerVulkan::TryPostBlit(const Tegra::Engines::Fermi2D::Surface& src,
                                   const Tegra::Engines::Fermi2D::Surface& dst,
                                   const Tegra::Engines::Fermi2D::Config& copy_config) {
    // docs/critical-path-study.md 10.129 B1: no cache lock is held here (the engine calls in straight), so the wait for a
    // free slot inside BeginPostedPacket cannot hold a lock R needs.
    PostedSlot* const slot = BeginPostedPacket();
    if (slot == nullptr) {
        return false;
    }
    slot->kind = VideoCommon::RenderView::PacketKind::Blit;
    slot->blit.src = src;
    slot->blit.dst = dst;
    slot->blit.config = copy_config;
    if (posted_draws->track_pending_targets) {
        posted_draws->RecordPendingFermiSurface(*gpu_memory, src, slot->number);
        posted_draws->RecordPendingFermiSurface(*gpu_memory, dst, slot->number);
    }
    EndPostedPacket(*slot);
    return true;
}

Tegra::Engines::AccelerateDMAInterface& RasterizerVulkan::AccessAccelerateDMA() {
    FlushPendingBw3Fallbacks();
    // docs/draw-path-plan.md 29 (PD-2 E3): the DMA engine reaches the buffer cache, the texture cache and the scheduler through
    // this object right after it asks for it.
    CatchUpCensus::NoteBlit(CatchUpCensus::Blit::Dma, render_thread_on, render_thread.get(), false);
    // docs/critical-path-study.md 10.133 B2: with posted_buffer_ops other than off the catch-up moves into the operations:
    // a buffer copy or clear decides (AccelerateBufferOp), a copy with an image catches up first (DmaBufferImageCopy).
    // What the engine does by itself after asking (its software copies) goes through the memory manager, whose reads flush
    // (and catch up) and whose writes pass the stream-write guard.
    if (posted_buffer_ops == VideoCommon::RenderView::PostedBufferOpsMode::Off) {
        CatchUpRender(VideoCommon::RenderView::CatchUpSite::BlitCopy);
    }
    return accelerate_dma;
}

template <class Operation>
bool RasterizerVulkan::RunBufferOpDetached(VideoCommon::BufferCommands::Packet& out, PostedSlot* slot,
                                           Operation&& operation) {
    namespace RV = VideoCommon::RenderView;
    namespace BC = VideoCommon::BufferCommands;
    // The forced replays of the scope (FlushReason) are the runtime's statistics: counted only with them on.
    const bool counting = VideoCommon::BackStats::Enabled();
    const auto forced = [] {
        u64 total = 0;
        for (const u64 count : BC::stats.forced) {
            total += count;
        }
        return total;
    };
    const u64 forced_before = counting ? forced() : 0;
    if (slot != nullptr) {
        // As a posted WFI's E half: the deleted buffers the commands use stay until R records them.
        RenderHalves::phase = RenderHalves::Phase::EHalf;
        RenderHalves::continuation = &slot->cont;
        VideoCommon::RenderPages::preparing_packet = slot->number;
        buffer_cache.runtime.SetDeferRetireWaits(true);
    }
    SCOPE_EXIT {
        if (slot != nullptr) {
            VideoCommon::RenderPages::preparing_packet = 0;
            buffer_cache.runtime.SetDeferRetireWaits(false);
            RenderHalves::continuation = nullptr;
            RenderHalves::phase = RenderHalves::Phase::Whole;
        }
    };
    bool result = false;
    {
        BufferCacheRuntime::DrawCommandsScope commands{buffer_cache.runtime};
        SCOPE_EXIT {
            commands.Detach(out);
        };
        result = operation();
    }
    if (counting) {
        // A caller that reached the scheduler inside the scope replayed the commands early, on E (the gate caught R up
        // first): a buffer operation must record nothing direct, so this is the line's alarm.
        RV::PostedBufferOpCounters::Add(RV::posted_buffer_op_counters.replayed_early, forced() - forced_before);
    }
    return result;
}

bool RasterizerVulkan::AccelerateBufferOp(VideoCommon::RenderView::BufferOpKind kind, GPUVAddr src_address,
                                          GPUVAddr dest_address, u64 amount, u32 value) {
    if (const std::optional<bool> taken = TryPostedBufferOp(kind, src_address, dest_address, amount, value)) {
        return *taken;
    }
    // The path of before: R caught up, the body of before.
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::BlitCopy);
    return kind == VideoCommon::RenderView::BufferOpKind::Copy
               ? accelerate_dma.BufferCopyCaughtUp(src_address, dest_address, amount)
               : accelerate_dma.BufferClearCaughtUp(dest_address, amount, value);
}

std::optional<bool> RasterizerVulkan::TryPostedBufferOp(VideoCommon::RenderView::BufferOpKind kind, GPUVAddr src_address,
                                                        GPUVAddr dest_address, u64 amount, u32 value,
                                                        std::span<const u8> inline_data, bool context_ok) {
    namespace RV = VideoCommon::RenderView;
    namespace RT = VideoCommon::RenderThread;
    const bool copy = kind == RV::BufferOpKind::Copy;
    const bool inline_upload = kind == RV::BufferOpKind::Inline;
    // A clear's amount is in words (BufferCache::DMAClear); a copy's and an inline upload's in bytes.
    const u64 dest_size = kind == RV::BufferOpKind::Clear ? amount * sizeof(u32) : amount;
    RV::BufferOpInputs in;
    in.mode = posted_buffer_ops;
    in.kind = kind;
    static const bool posted_inline_sticky = [] {
        const char* val = std::getenv("EDEN_POSTED_INLINE_STICKY");
        const bool on = val == nullptr || val[0] != '0';
        LOG_INFO(Render_Vulkan, "[PostedInlineSticky] EDEN_POSTED_INLINE_STICKY={} (post inline buffer ops under render_marks=sticky using LiveImages + active/posted query guards)", on ? "on" : "off");
        return on;
    }();
    const VideoCommon::LiveImagePages* const live_images = VideoCommon::session_page_ledger.LiveImages();
    const VideoCommon::PendingPositions* const pending_pos = VideoCommon::session_page_ledger.Pending();
    const bool inline_via_sticky_guard =
        inline_upload && posted_inline_sticky && render_marks != VideoCommon::RenderMarks::Mode::Ledger &&
        live_images != nullptr;
    // IU1 (10.171 item 4): ledger's guard or sticky+LiveImages+query guard proves no image or active query lives on the pages.
    in.ledger = render_marks == VideoCommon::RenderMarks::Mode::Ledger || inline_via_sticky_guard;
    in.can_post = context_ok && CanPostPacket();
    // Read once (as F1), and the decision travels into the operation: while it runs (posted or staged) the cache's write
    // synchronizations follow BeginBufferOpNoGpuWait instead of reading the fence settings again (10.135 B2-B2).
    in.fences_delayed = VideoCommon::FencesDelayed();
    PostedSlot* slot = nullptr;
    bool preparing = false;
    if (in.mode == RV::PostedBufferOpsMode::On && in.can_post && !in.fences_delayed && (!inline_upload || in.ledger)) {
        // Before the cache's lock: the wait for a free slot may wait for R. An operation that then takes the path of
        // before leaves the slot unposted (as a refused WFI does).
        slot = BeginPostedPacket();
        in.can_post = slot != nullptr;
        if (slot != nullptr) {
            if (render_thread->CaughtUp()) {
                capped_ticks.Arm(scheduler.CurrentTick());
            }
            submit_gate.BeginPrepare();
            preparing = true;
        }
    }
    auto end_prepare = SCOPE_GUARD {
        if (preparing) {
            submit_gate.EndPrepare();
        }
    };
    std::unique_lock lock{buffer_cache.mutex, std::defer_lock};
    std::optional<RT::CacheLockMark> lock_mark; // PD2-E4-B2: waits for R check it
    // docs/critical-path-study.md 10.135 B2-B1: DMACopy and DMAClear translate only the start and use the linear device
    // range from it, so the operation leaves the path of before only when that range is the whole GPU range (contiguous)
    // and the mapping generation read before the translations is still the one after the preparation.
    std::uint64_t generation_before = 0;
    std::optional<RV::BufferOpDeviceRange> source_range;
    std::optional<RV::BufferOpDeviceRange> dest_range;
    const auto device_range = [&](GPUVAddr address, u64 size) {
        const std::optional<DAddr> start = gpu_memory->GpuToCpuAddress(address);
        return RV::ContiguousBufferOpRange(start, start ? gpu_memory->DeviceContiguousSize(address, size) : 0, size);
    };
    const RV::BufferOpDecision decision = RV::DecidePostedBufferOp(
        in,
        [&] {
            generation_before = gpu_memory->CommandMapGeneration();
            if (copy) {
                source_range = device_range(src_address, amount);
                if (!source_range) {
                    return false;
                }
            }
            dest_range = device_range(dest_address, dest_size);
            return dest_range.has_value();
        },
        [&](RV::BufferOpRange range) {
            // The stream-write guard's test over the device range the operation touches, nothing waited for and no lock
            // held: R must play first if either range holds a page it may still use for a posted packet (or the mapping
            // moved meanwhile). Idle: R had nothing to play and the guard read no page.
            const RV::BufferOpDeviceRange& tested = range == RV::BufferOpRange::Source ? *source_range : *dest_range;
            if (inline_via_sticky_guard) {
                const bool has_image =
                    pending_pos != nullptr
                        ? VideoCommon::RenderMarks::LedgerImage(*live_images, *pending_pos, tested.address, tested.size,
                                                                render_thread->Played())
                        : (live_images->Any(tested.address, tested.size) ||
                           posted_draws->marks.AnyImage(tested.address, tested.size));
                if (has_image ||
                    query_cache.HasActiveQueryInRange(tested.address, tested.size) ||
                    (exact_query_flush != ExactQueryFlushMode::Off
                         ? posted_draws->posted_queries.HasPending(tested.address, tested.size,
                                                                   render_thread->Played())
                         : posted_draws->marks.AnyQuery(tested.address, tested.size))) {
                    return RV::BufferOpGuard::NeedsRender;
                }
            }
            const GPUVAddr address = range == RV::BufferOpRange::Source ? src_address : dest_address;
            const StreamGuardAnswer answer = ProbeStreamWrite(*gpu_memory, address, tested.size, tested.address).answer;
            return answer == StreamGuardAnswer::Idle ? RV::BufferOpGuard::Unread
                   : StreamWriteNeedsRender(answer)  ? RV::BufferOpGuard::NeedsRender
                                                     : RV::BufferOpGuard::RunAhead;
        },
        [&](RV::BufferOpRoute route) {
            // The take of the cache's lock the operation runs under, held through it: no list page is registered between
            // the test and the operation. Staged catches R up first, without the lock (E never waits for R holding it).
            if (route == RV::BufferOpRoute::Staged) {
                CatchUpRender(RV::CatchUpSite::BlitCopy);
            }
            lock.lock();
            lock_mark.emplace();
        },
        [&] { return buffer_cache.MeetsListPages(dest_range->address, dest_range->size); },
        [&] {
            // The translations' table reads come before the second read of the generation (map_generation.h).
            std::atomic_thread_fence(std::memory_order_acquire);
            return RV::BufferOpMappingStable(generation_before, gpu_memory->CommandMapGeneration());
        },
        [&] {
            // As the guard stamps a stream write: the destination's device range is written ahead of R, and the BufferOp
            // packet is the first posted after it (its slot is Posted() + 1).
            posted_draws->marks.StampWrite(dest_range->address, dest_range->size, render_thread->Posted() + 1);
        });
    if (decision.route == RV::BufferOpRoute::CatchUp && lock.owns_lock()) {
        lock_mark.reset();
        lock.unlock();
    }
    const auto run_inline = [&] {
        const VideoCommon::BackStats::ScopedSharedTime upload_time{VideoCommon::BackStats::shared.inline_upload};
        buffer_cache.BeginBufferOpNoGpuWait(); // B2-B2, as below
        SCOPE_EXIT {
            buffer_cache.EndBufferOpNoGpuWait();
        };
        // 10.147 IU1-B1: the guest write and the buffer cache's part on the one device range the guard, the list page test
        // and the stamp checked; never the GPU address again (a remap after the last check would write pages nobody
        // checked). The guest words first, as on the path of before. No texture notice and no query invalidation follow
        // (10.172 item 4): the ledger's guard found no live image and no active report on the pages.
        const DAddr device_address = dest_range->address;
        VideoCommon::BackStats::NoteUnifiedMemoryWrite(device_address, amount); // UM-1, statistics only
        device_memory.WriteBlockUnsafe(device_address, inline_data.data(), amount);
        const bool uploaded = buffer_cache.InlineMemory(device_address, amount, inline_data);
        if (!uploaded) {
            buffer_cache.WriteMemory(device_address, amount);
        }
        return uploaded;
    };
    const auto run = [&] {
        if (inline_upload) {
            return run_inline();
        }
        const VideoCommon::BackStats::ScopedSharedTime dma_time{VideoCommon::BackStats::shared.dma};
        // B2-B2: run only by the posted and staged routes, which decided "no GPU wait" (fences not delayed); set and
        // cleared under the take of the cache's lock the operation runs in.
        buffer_cache.BeginBufferOpNoGpuWait();
        SCOPE_EXIT {
            buffer_cache.EndBufferOpNoGpuWait();
        };
        // docs/critical-path-study.md 10.138 (B2a): on the device ranges the guard, the list page test and the stamp
        // checked, never a new translation: a remap after the last check (the map's lock, not held here) must not move the
        // operation onto pages nobody checked. Running on the mapping that was verified is one of the two valid orders.
        if (!copy) {
            return buffer_cache.DMAClearDevice(dest_range->address, amount, value);
        }
        // docs/draw-path-plan.md 32.42 (LW-2 step a), as on the path of before: the copy's destination is a producer. It
        // meets no list page here, so no page copy waits and RecordListedPageCopies records nothing (were one waiting,
        // the open scope makes it refuse and log, never record out of order).
        buffer_cache.BeginListCopyProducer();
        SCOPE_EXIT {
            buffer_cache.EndListCopyProducer();
        };
        const bool copied = buffer_cache.DMACopyDevice(source_range->address, dest_range->address, amount);
        buffer_cache.EndListCopyProducer();
        (void)buffer_cache.RecordListedPageCopies();
        return copied;
    };
    switch (decision.route) {
    case RV::BufferOpRoute::Post: {
        bool result = false;
        try {
            result = RunBufferOpDetached(slot->cont.commands.Target(), slot, run);
        } catch (...) {
            RT::PublishFatalHalt();
            slot->cont.commands.Begin(slot->number);
            LOG_CRITICAL(Render_Vulkan, "[PostedBufferOps] a buffer operation failed after opening its command scope");
            throw;
        }
        lock_mark.reset();
        lock.unlock();
        slot->kind = RV::PacketKind::BufferOp;
        auto& posted = *posted_draws;
        const bool took_carried = !posted.pending_carried.Empty();
        if (took_carried) {
            posted.pending_carried.TakeAll(slot->carried);
            RV::CheckCounters::Add(RV::checks.carried_in_other, slot->carried.Size());
        } else {
            slot->carried.Clear();
        }
        (void)render_thread->Post(&RasterizerVulkan::PlayPosted, slot);
        if (took_carried) {
            posted.has_pending_carried.store(false, std::memory_order_release); // after the post (see TryPostDraw)
        }
        NoteInlineShaders(inline_upload, dest_range->address, amount);
        RV::PostedBufferOpCounters::Add(RV::posted_buffer_op_counters.taken, 1);
        RV::PostedBufferOpCounters::Add(RV::posted_buffer_op_counters.copies, copy ? 1 : 0);
        RV::PostedBufferOpCounters::Add(RV::posted_buffer_op_counters.inlines, inline_upload ? 1 : 0);
        return result;
    }
    case RV::BufferOpRoute::Staged: {
        // After the catch-up of before (lock_for_operation), on E, under the take of the lock the list page test ran in:
        // the scope is detached and replayed here, in the same order.
        VideoCommon::BufferCommands::Packet packet;
        bool result = false;
        {
            SCOPE_EXIT {
                lock_mark.reset();
                lock.unlock();
            };
            result = RunBufferOpDetached(packet, nullptr, run);
            buffer_cache.runtime.ReplayDetached(packet, {}, 0);
        }
        NoteInlineShaders(inline_upload, dest_range->address, amount);
        RV::PostedBufferOpCounters::Add(RV::posted_buffer_op_counters.taken, 1);
        RV::PostedBufferOpCounters::Add(RV::posted_buffer_op_counters.copies, copy ? 1 : 0);
        RV::PostedBufferOpCounters::Add(RV::posted_buffer_op_counters.inlines, inline_upload ? 1 : 0);
        return result;
    }
    case RV::BufferOpRoute::CatchUp:
        break;
    }
    // The path of before, the caller's (unposted slot left as it is).
    if (preparing) {
        submit_gate.EndPrepare();
        preparing = false;
    }
    RV::PostedBufferOpCounters::Add(
        RV::posted_buffer_op_counters.fallbacks[static_cast<std::size_t>(decision.fallback)], 1);
    return std::nullopt;
}

void RasterizerVulkan::NoteInlineShaders(bool inline_upload, DAddr device_address, u64 size) {
    // 10.171 item 4: the shader notice of an inline upload stays on E after the write, as on the path of before; the
    // guard's shader test (ProbeStreamWrite) already refused a page with a shader entry or a removal pending.
    if (inline_upload) {
        pipeline_cache.InvalidateRegion(device_address, size);
    }
}

void RasterizerVulkan::AccelerateInlineToMemory(GPUVAddr address, size_t copy_size,
                                                std::span<const u8> memory) {
    // docs/draw-path-plan.md 32.199 (inline_upload_runs=run): the inline uploads made and their bytes, for its line.
    if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split,
                                                      VideoCommon::BackStatsSelection::Level::Medium)) {
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.inline_upload_runs.uploads, 1);
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.inline_upload_runs.bytes, copy_size);
    }
    if (copy_size == 0) {
        return;
    }
    // 10.243 (BW3-B1): Bananza's terrain reset invokes AccelerateInlineToMemory on Thread R inside a lent Draw whose
    // GPUBack entry already drained pending fallbacks before LendDraw; guard re-entry on Thread R.
    VideoCommon::Bw3EnterReenteringConsumer(render_thread && render_thread->OnRender(),
                                            [this] { FlushPendingBw3Fallbacks(); });
    const std::span<const u8> source_bytes = memory.subspan(0, copy_size);
    const auto defer_mode = Core::Policy::Session().inline_upload_defer;
    const bool defer_active = defer_mode != Core::Policy::InlineUploadDefer::Immediate;
    const bool defer_all = defer_mode == Core::Policy::InlineUploadDefer::All;
    // XP-3 C2-4 (docs/draw-path-plan.md 32.136, 32.140; render_thread=on): an inline upload to pages no cache holds
    // anything on (every page quiet, no shader removal pending, the statistics' comparison off) is written by E without
    // catching the render thread up: R's earlier packets reach those pages through no cache. Quiet pages have nothing in
    // any cache, so keeping this active even when inline_upload_defer defers non-quiet invalidations strictly helps.
    const bool without_defer = render_thread_on;
    const bool compare = VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held,
                                                        VideoCommon::BackStatsSelection::Level::Full);
    if (without_defer && !compare) {
        VideoCommon::QuietPages* const pages = VideoCommon::SessionQuietPages();
        static const bool inline_skip_caches = [] {
            const char* val = std::getenv("EDEN_INLINE_SKIP_CACHES");
            const bool on = !(val != nullptr && val[0] == '0');
            LOG_INFO(Render_Vulkan, "[InlineSkip] EDEN_INLINE_SKIP_CACHES={}", on ? 1 : 0);
            return on;
        }();
        const bool can_skip_caches = inline_skip_caches && defer_active &&
                                     Core::Policy::Session().gpu_written_lists_cut &&
                                     posted_draws != nullptr;
        const auto& ledger = VideoCommon::session_page_ledger;
        const VideoCommon::LiveImagePages* const live_images = ledger.LiveImages();
        const VideoCommon::PendingPositions* const pending_pos = ledger.Pending();
        if (pages != nullptr || can_skip_caches) {
            bool need_invalidate = false;
            bool handled = true;
            const auto has_image_or_query = [&](DAddr inline_device) {
                const bool has_image =
                    (live_images != nullptr && pending_pos != nullptr)
                        ? VideoCommon::RenderMarks::LedgerImage(
                              *live_images, *pending_pos, inline_device, copy_size,
                              render_thread->Played())
                        : posted_draws->marks.AnyImage(inline_device, copy_size);
                if (has_image) {
                    return true;
                }
                const bool has_posted_query =
                    exact_query_flush != ExactQueryFlushMode::Off
                        ? posted_draws->posted_queries.HasPending(inline_device, copy_size,
                                                                  render_thread->Played())
                        : posted_draws->marks.AnyQuery(inline_device, copy_size);
                return query_cache.HasActiveQueryInRange(inline_device, copy_size) || has_posted_query;
            };
            // Single-pass TryQuietInlineWrite:
            // 1) AllQuiet: write lock-free with no invalidation.
            // 2) EXP85 lock-free: under inline_upload_defer != Immediate, never-GPU-written pages with
            //    no live/pending image and no active/posted query write lock-free + AccumulateInvalidation.
            //    Pages in SessionGpuWrittenPages stay on the BufferCache::InlineMemory (vkCmdUpdateBuffer)
            //    in-place path so small inline writes do not trigger deferred buffer re-uploads.
            if (VideoCommon::TryQuietInlineWrite(
                    *gpu_memory, address, copy_size,
                    [&](DAddr inline_device) {
                        if (pipeline_cache.HasPendingRemovals()) {
                            return false;
                        }
                        if (pages != nullptr && pages->AllQuiet(inline_device, copy_size)) {
                            need_invalidate = false;
                            return true;
                        }
                        if (!can_skip_caches) {
                            return false;
                        }
                        const auto [p_addr, p_size] = PageRange(inline_device, copy_size);
                        if (p_size == 0 ||
                            VideoCommon::SessionGpuWrittenPages().Any(p_addr, p_size) ||
                            has_image_or_query(inline_device)) {
                            return false;
                        }
                        need_invalidate = true;
                        return true;
                    },
                    [&] { VideoCommon::RenderPages::NoteStreamWrite(gpu_memory, address, copy_size); },
                    [&](DAddr inline_device) {
                        if (need_invalidate && has_image_or_query(inline_device)) [[unlikely]] {
                            handled = false;
                            return;
                        }
                        const VideoCommon::BackStats::ScopedSharedTime upload_time{
                            VideoCommon::BackStats::shared.inline_upload};
                        VideoCommon::BackStats::NoteUnifiedMemoryWrite(inline_device, copy_size);
                        const auto uniform_write = buffer_cache.BeginExternalUniformWrite();
                        device_memory.WriteBlockUnsafe(inline_device, source_bytes.data(), copy_size);
                        NoteQuietUniformWrite(inline_device, copy_size);
                        if (need_invalidate) {
                            gpu_memory->AccumulateInvalidation(address, copy_size);
                        }
                    }) &&
                handled) {
                if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split,
                                                   VideoCommon::BackStatsSelection::Level::Medium)) {
                    VideoCommon::BackStats::Add(
                        VideoCommon::BackStats::shared.xp3_inline_without_catch_up, 1);
                }
                return;
            }
        }
    }
    // docs/critical-path-study.md 10.141 IU1 (posted_buffer_ops other than off, which needs render_thread=on): pages some
    // cache holds, written by E and posted as a buffer operation when the decision allows it (render_marks=ledger, the
    // guard, the fence, the list page, one verified device range); otherwise the path of before below, its reason counted.
    if (posted_buffer_ops != VideoCommon::RenderView::PostedBufferOpsMode::Off) [[unlikely]] {
        if (TryPostedBufferOp(VideoCommon::RenderView::BufferOpKind::Inline, 0, address, copy_size, 0, memory,
                              without_defer && !compare)) {
            return;
        }
    }
    if (without_defer && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split,
                                                        VideoCommon::BackStatsSelection::Level::Medium)) {
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.xp3_inline_caught_up, 1);
    }
    CatchUpCensus::NoteBlit(CatchUpCensus::Blit::InlineToMemory, render_thread_on, render_thread.get(), false);
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::BlitCopy);
    const VideoCommon::BackStats::ScopedSharedTime upload_time{VideoCommon::BackStats::shared.inline_upload};
    // Run the stream-write guard before translating segments so a wait never strands a stale mapping.
    VideoCommon::RenderPages::NoteStreamWrite(gpu_memory, address, copy_size);
    // policy inline_upload_defer (caches is the default; ported/adapted from FEFW 74c9f38e78 / EDEN_INLINE_DEFER): a
    // write the buffer cache did not upload in place leaves caches' invalidation to the next FlushCaching, merged with
    // the engine's other writes, instead of taking each cache's lock for every small inline write between draws.
    //  immediate (0): tells every cache straight away.
    //  caches    (1): the buffer and shader caches only (texture cache still invalidated).
    //  all       (2): the texture cache too (mitigation: guest read or present before FlushCaching could see stale image).
    VideoCommon::QuietPages* const quiet_pages = VideoCommon::SessionQuietPages();
    // With the full statistics level of the group held the bits skip nothing: the classification runs and is compared.
    const bool quiet_stats = !defer_active && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held,
                                                                             VideoCommon::BackStatsSelection::Level::Full);
    // Apply guest write and cache notices per mapped contiguous device segment so discontinuous or sparse GPU
    // mappings never corrupt adjacent device pages or miss non-contiguous targets.
    const auto apply_segment = [&](GPUVAddr seg_gpu, DAddr seg_device, std::span<const u8> seg_bytes) {
        const std::size_t seg_size = seg_bytes.size();
        // UM-1 (docs/unified-memory-plan.md 4.2), statistics only: an inline upload is a write by command.
        VideoCommon::BackStats::NoteUnifiedMemoryWrite(seg_device, seg_size);
        device_memory.WriteBlockUnsafe(seg_device, seg_bytes.data(), seg_size);
        // docs/draw-path-plan.md 20.1 (quiet invalidations), the reader: every page of the range carries the quiet bit and
        // no shader entry waits for its removal: the caches are not told. Kept active even under inline_upload_defer.
        const auto bits_quiet = [&] {
            return quiet_pages->AllQuiet(seg_device, seg_size) && !pipeline_cache.HasPendingRemovals();
        };
        const bool bits_say_quiet = quiet_pages != nullptr && bits_quiet();
        if (bits_say_quiet && !quiet_stats) {
            NoteQuietUniformWrite(seg_device, seg_size);
            return;
        }
        // docs/draw-path-plan.md 18.2 item 5 (ID-0) and 20.1: what each cache finds in the range's pages, asked before it is told,
        // under the locks the upload takes anyway; with the policy on, the setter (the epoch is read before the first cache is
        // asked). Declared interference of the statistics: these queries.
        const auto [page_addr, page_size] = PageRange(seg_device, seg_size);
        const bool classify = !defer_active && (quiet_stats || quiet_pages != nullptr) && page_size != 0;
        const u64 quiet_epoch = classify && quiet_pages != nullptr ? quiet_pages->Epoch() : 0;
        VideoCommon::DrawShortcuts::QuietProbe quiet{};
        const bool never_gpu_written =
            !classify && defer_active && Core::Policy::Session().gpu_written_lists_cut &&
            page_size != 0 && !VideoCommon::SessionGpuWrittenPages().Any(page_addr, page_size);
        bool uploaded = false;
        if (never_gpu_written) {
            NoteQuietUniformWrite(seg_device, seg_size);
        } else {
            std::unique_lock lock{buffer_cache.mutex};
            if (classify) {
                const auto impact = buffer_cache.ClassifyWrite(page_addr, page_size);
                quiet.buffer_gpu_modified = impact == BufferCache::WriteImpact::GpuModified;
                quiet.buffer_armed = impact == BufferCache::WriteImpact::Armed;
            }
            uploaded = buffer_cache.InlineMemory(seg_device, seg_size, seg_bytes);
            if (!uploaded) {
                if (!defer_active) {
                    buffer_cache.WriteMemory(seg_device, seg_size, true);
                } else {
                    // Guest RAM was overwritten above; drop overlapping uniform pool entries now
                    // even though buffer cache WriteMemory is deferred to FlushCaching.
                    buffer_cache.NoteUniformWrite(seg_device, seg_size);
                }
            }
        }
        if (classify) {
            quiet.query = query_cache.AnyQueryIn(page_addr, page_size);
        }
        // Pending query results must not land over the new words later: drop them now.
        if (classify || query_cache.HasActiveQueryInRange(seg_device, seg_size)) {
            query_cache.InvalidateRegion(seg_device, seg_size);
        }
        if (!uploaded && defer_active) {
            // FlushCaching invalidates every cache over the range (texture cache included again in
            // caches mode, which is harmless: the image was already told below).
            gpu_memory->AccumulateInvalidation(seg_gpu, seg_size);
            if (defer_all) {
                return;
            }
        }
        VideoCommon::QuietPages* const seg_tex_quiet =
            VideoCommon::SessionOwnerQuietPages(VideoCommon::QuietOwner::Texture);
        const VideoCommon::LiveImagePages* const seg_live_images =
            VideoCommon::session_page_ledger.LiveImages();
        const bool skip_texture_write =
            !classify &&
            ((seg_tex_quiet != nullptr && seg_tex_quiet->AllQuiet(seg_device, seg_size)) ||
             (seg_live_images != nullptr && !seg_live_images->Any(seg_device, seg_size)));
        if (!skip_texture_write) {
            std::scoped_lock lock_texture{texture_cache.mutex};
            const VideoCommon::RenderThread::CacheLockMark lock_texture_mark; // PD2-E4-B2: waits for R check it
            quiet.image = classify && texture_cache.WriteMemoryWouldMark(page_addr, page_size);
            texture_cache.WriteMemory(seg_device, seg_size);
        }
        if (classify) {
            const std::pair<DAddr, std::size_t> range{seg_device, seg_size};
            quiet.shader = pipeline_cache.AnyEntryOnPages(std::span{&range, 1});
            const auto first = VideoCommon::DrawShortcuts::ClassifyQuiet(quiet);
            if (quiet_stats) {
                VideoCommon::DrawShortcuts::NoteQuiet(VideoCommon::BackStats::shared.quiet_invalidations,
                                                      VideoCommon::DrawShortcuts::QuietKind::InlineUpload, first);
                const auto verdict = VideoCommon::DrawShortcuts::JudgeQuietBits(
                    bits_say_quiet, first, bits_say_quiet && first != VideoCommon::DrawShortcuts::FirstChange::None && bits_quiet());
                VideoCommon::DrawShortcuts::NoteBitsVerdict(VideoCommon::BackStats::shared.quiet_invalidations,
                                                            VideoCommon::DrawShortcuts::QuietKind::InlineUpload, verdict);
                if (verdict == VideoCommon::DrawShortcuts::BitsVerdict::Disagree) {
                    LogQuietDisagreement("inline upload", range.first, range.second, first);
                    quiet_pages->Arm(range.first, range.second);
                }
            }
            if (quiet_pages != nullptr && !bits_say_quiet && first == VideoCommon::DrawShortcuts::FirstChange::None) {
                quiet_pages->SetBatch(quiet_epoch, std::span{&range, 1});
            }
        }
        if (uploaded || !defer_active) {
            pipeline_cache.InvalidateRegion(seg_device, seg_size);
        }
    };
    VideoCommon::ForEachInlineMappedSegment(*gpu_memory, address, source_bytes, apply_segment);
}

std::optional<FramebufferTextureInfo> RasterizerVulkan::AccelerateDisplay(
    const Tegra::FramebufferConfig& config, DAddr framebuffer_addr, u32 pixel_stride) {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::Other);
    if (!framebuffer_addr) {
        return {};
    }
    std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    const auto [image_view, scaled] =
        texture_cache.TryFindFramebufferImageView(config, framebuffer_addr);
    if (!image_view) {
        if (config.native_tiling) {
            // Native display buffers may be written through storage buffers.
            // The CPU unswizzle fallback must observe those GPU writes.
            const size_t size = Tegra::Texture::CalculateSize(true, 4, config.stride, config.height, 1, 4, 0);
            const bool buffer_dirty = buffer_cache.IsRegionGpuModified(framebuffer_addr, size);
            const bool texture_dirty = texture_cache.IsRegionGpuModified(framebuffer_addr, size);
            if (texture_dirty) texture_cache.DownloadMemory(framebuffer_addr, size);
            if (buffer_dirty) buffer_cache.DownloadMemory(framebuffer_addr, size);
        }
        return {};
    }

    query_cache.NotifySegment(false);

    const auto& resolution = Settings::values.resolution_info;

    FramebufferTextureInfo info{};
    info.image = image_view->ImageHandle();
    info.image_view = image_view->Handle(Shader::TextureType::Color2D);
    info.width = image_view->size.width;
    info.height = image_view->size.height;
    info.scaled_width = scaled ? resolution.ScaleUp(info.width) : info.width;
    info.scaled_height = scaled ? resolution.ScaleUp(info.height) : info.height;
    return info;
}

void RasterizerVulkan::LoadDiskResources(u64 title_id, std::stop_token stop_loading,
                                         const VideoCore::DiskResourceLoadCallback& callback) {
    pipeline_cache.LoadDiskResources(title_id, stop_loading, callback);
}

void RasterizerVulkan::FlushWork() {
#ifdef __ANDROID__
    static constexpr u32 DRAWS_TO_DISPATCH = 512;
    static constexpr u32 CHECK_MASK = 3;
#else
    // Every 32 draws (was 8): each dispatch could wake the worker thread with a system call.
    // A full chunk is dispatched on its own (Scheduler::Record). (Eglantine a99484f3.)
    static constexpr u32 DRAWS_TO_DISPATCH = 4096;
    static constexpr u32 CHECK_MASK = 31;
#endif // __ANDROID__

    static_assert(DRAWS_TO_DISPATCH % (CHECK_MASK + 1) == 0);
    // Switch 2 titles submit to the host GPU every NATIVE_FLUSH_DRAWS draws instead of every
    // DRAWS_TO_DISPATCH (from PokeDinner 226162edf, which took it from selevet-eglantine), so the GPU
    // starts on a frame while the rest is still being recorded. In Fortune's Weave the back thread
    // waits once a frame (Finish, for the GPU-written handle table) for all work submitted before
    // it: 760 -> 255 us per wait in the city plaza, with more queue submissions (~240 -> ~860/s).
    // EDEN_FLUSH_DRAWS=N sets the period for every title (32 to 1048576, rounded up to a multiple
    // of CHECK_MASK + 1; 4096 restores the old one for Switch 2 titles).
    // The counter is checked when it reaches CHECK_MASK modulo CHECK_MASK + 1: with the default
    // period the comparison stays as it was (a flush every DRAWS_TO_DISPATCH + CHECK_MASK draws);
    // with a set one the flush comes every N - 1 draws (the counter restarts at zero). Other
    // submissions (FlushCommands) restart the count too.
    static const u32 custom_flush_at = [] {
        const char* const value = std::getenv("EDEN_FLUSH_DRAWS");
        const unsigned long parsed = value != nullptr ? std::strtoul(value, nullptr, 10) : 0;
        if (parsed == 0) {
            return 0U;
        }
        constexpr u32 step = CHECK_MASK + 1;
        const u32 draws = Common::AlignUp(static_cast<u32>(std::clamp(parsed, 32UL, 1'048'576UL)), step);
        LOG_INFO(Render_Vulkan, "EDEN_FLUSH_DRAWS: submitting every {} draws", draws);
        return draws - 1;
    }();
    u32 flush_at = custom_flush_at != 0 ? custom_flush_at : DRAWS_TO_DISPATCH;
    const bool is_native = maxwell3d != nullptr && maxwell3d->GetNativeMacroEngine().native_turing;
#ifndef __ANDROID__
    static constexpr u32 NATIVE_FLUSH_DRAWS = 128;
    static_assert(NATIVE_FLUSH_DRAWS % (CHECK_MASK + 1) == 0);
    if (custom_flush_at == 0 && is_native) {
        flush_at = NATIVE_FLUSH_DRAWS - 1;
    }
#endif
    if ((++draw_counter & CHECK_MASK) != CHECK_MASK) {
#ifndef __ANDROID__
        if (is_native && scheduler.IdleGpuAwaitsWork()) {
        const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::FlushWork}; // EDEN_LOT_CENSUS (SB1)
            scheduler.Flush();
            draw_counter = 0;
        }
#endif
        return;
    }
    if (draw_counter < flush_at) {
#ifndef __ANDROID__
        if (is_native && scheduler.IdleGpuAwaitsWork()) {
        const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::FlushWork}; // EDEN_LOT_CENSUS (SB1)
            scheduler.Flush();
            draw_counter = 0;
            return;
        }
#endif
        scheduler.DispatchWork();
        return;
    }
    const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::FlushWork}; // EDEN_LOT_CENSUS (SB1)
    scheduler.Flush();
    draw_counter = 0;
}

AccelerateDMA::AccelerateDMA(RasterizerVulkan& rasterizer_, BufferCache& buffer_cache_, TextureCache& texture_cache_,
                             Scheduler& scheduler_)
    : rasterizer{rasterizer_}, buffer_cache{buffer_cache_}, texture_cache{texture_cache_}, scheduler{scheduler_} {}

bool AccelerateDMA::BufferClear(GPUVAddr src_address, u64 amount, u32 value) {
    if (rasterizer.posted_buffer_ops != VideoCommon::RenderView::PostedBufferOpsMode::Off) [[unlikely]] {
        return rasterizer.AccelerateBufferOp(VideoCommon::RenderView::BufferOpKind::Clear, 0, src_address, amount, value);
    }
    return BufferClearCaughtUp(src_address, amount, value);
}

bool AccelerateDMA::BufferCopy(GPUVAddr src_address, GPUVAddr dest_address, u64 amount) {
    if (rasterizer.posted_buffer_ops != VideoCommon::RenderView::PostedBufferOpsMode::Off) [[unlikely]] {
        return rasterizer.AccelerateBufferOp(VideoCommon::RenderView::BufferOpKind::Copy, src_address, dest_address,
                                             amount, 0);
    }
    return BufferCopyCaughtUp(src_address, dest_address, amount);
}

bool AccelerateDMA::BufferClearCaughtUp(GPUVAddr src_address, u64 amount, u32 value) {
    const VideoCommon::BackStats::ScopedSharedTime dma_time{VideoCommon::BackStats::shared.dma};
    std::scoped_lock lock{buffer_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    return buffer_cache.DMAClear(src_address, amount, value);
}

bool AccelerateDMA::BufferCopyCaughtUp(GPUVAddr src_address, GPUVAddr dest_address, u64 amount) {
    const VideoCommon::BackStats::ScopedSharedTime dma_time{VideoCommon::BackStats::shared.dma};
    bool copied = false;
    bool flush_list_copies = false;
    {
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        // docs/draw-path-plan.md 32.42 (LW-2 step a): the copy's destination is a producer; its list pages get a copy.
        buffer_cache.BeginListCopyProducer();
        SCOPE_EXIT {
            buffer_cache.EndListCopyProducer();
        };
        copied = buffer_cache.DMACopy(src_address, dest_address, amount);
        buffer_cache.EndListCopyProducer();
        flush_list_copies = buffer_cache.RecordListedPageCopies();
    }
    // Outside the cache's lock (PD2-E4-B2): the tick of the copies is submitted before E finishes this method.
    if (flush_list_copies) {
        const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::DispatchListCopies}; // EDEN_LOT_CENSUS (SB1)
        scheduler.Flush();
    }
    return copied;
}

template <bool IS_IMAGE_UPLOAD>
bool AccelerateDMA::DmaBufferImageCopy(const Tegra::DMA::ImageCopy& copy_info,
                                       const Tegra::DMA::BufferOperand& buffer_operand,
                                       const Tegra::DMA::ImageOperand& image_operand) {
    if (rasterizer.posted_buffer_ops != VideoCommon::RenderView::PostedBufferOpsMode::Off) [[unlikely]] {
        // docs/critical-path-study.md 10.133 B2: AccessAccelerateDMA left the catch-up to the operation; a copy with an
        // image catches up as before, before its locks (the engine's software fallback after a false runs caught up too).
        rasterizer.CatchUpRender(VideoCommon::RenderView::CatchUpSite::BlitCopy);
    }
    const VideoCommon::BackStats::ScopedSharedTime dma_time{VideoCommon::BackStats::shared.dma};
    std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
    const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
    const auto image_id = texture_cache.DmaImageId(image_operand, IS_IMAGE_UPLOAD);
    if (image_id == VideoCommon::NULL_IMAGE_ID) {
        return false;
    }
    const u32 buffer_size = static_cast<u32>(buffer_operand.pitch * buffer_operand.height);
    static constexpr auto sync_info = VideoCommon::ObtainBufferSynchronize::FullSynchronize;
    const auto post_op = IS_IMAGE_UPLOAD ? VideoCommon::ObtainBufferOperation::DoNothing
                                         : VideoCommon::ObtainBufferOperation::MarkAsWritten;
    const auto [buffer, offset] =
        buffer_cache.ObtainBuffer(buffer_operand.address, buffer_size, sync_info, post_op);

    const auto [image, copy] = texture_cache.DmaBufferImageCopy(
        copy_info, buffer_operand, image_operand, image_id, IS_IMAGE_UPLOAD);
    const std::span copy_span{&copy, 1};

    if constexpr (IS_IMAGE_UPLOAD) {
        texture_cache.PrepareImage(image_id, true, false);
        image->UploadMemory(buffer->Handle(), offset, copy_span);
    } else {
        if (offset % BytesPerBlock(image->info.format)) {
            return false;
        }
        texture_cache.DownloadImageIntoBuffer(image, buffer->Handle(), offset, copy_span,
                                              buffer_operand.address, buffer_size);
    }
    return true;
}

bool AccelerateDMA::ImageToBuffer(const Tegra::DMA::ImageCopy& copy_info,
                                  const Tegra::DMA::ImageOperand& image_operand,
                                  const Tegra::DMA::BufferOperand& buffer_operand) {
    return DmaBufferImageCopy<false>(copy_info, buffer_operand, image_operand);
}

bool AccelerateDMA::BufferToImage(const Tegra::DMA::ImageCopy& copy_info,
                                  const Tegra::DMA::BufferOperand& buffer_operand,
                                  const Tegra::DMA::ImageOperand& image_operand) {
    return DmaBufferImageCopy<true>(copy_info, buffer_operand, image_operand);
}

void RasterizerVulkan::UpdateDynamicStates(const GraphicsPipeline* pipeline) {
    // E4c: the render thread's view engine under render_thread=on (its flags are the state tracker's).
    Tegra::Engines::Maxwell3D* const engine = RenderEngine();
    auto& regs = engine->regs;
    auto& flags = engine->dirty.flags;
    // S15-D28 (docs/native-shader-gaps.md S15.52): a mesh pipeline has no topology, primitive restart nor vertex input
    // state, dynamic or not, and by the specification what was set before is undefined after binding it. The first
    // ordinary pipeline after one sets them again. (Patch control points are not a dynamic state here.)
    if (pipeline->IsMeshPipeline()) {
        last_draw_was_mesh = true;
    } else if (last_draw_was_mesh) {
        last_draw_was_mesh = false;
        state_tracker.InvalidatePrimitiveTopology();
        state_tracker.InvalidateVertexInput();
        flags[Dirty::PrimitiveRestartEnable] = true;
        flags[Dirty::VertexInput] = true;
    }
    const auto topology = engine->draw_manager.draw_state.topology;
    const bool topology_changed = state_tracker.ChangePrimitiveTopology(topology);
    if (topology_changed) {
        flags[Dirty::DepthBiasEnable] = true;
        flags[Dirty::PrimitiveRestartEnable] = true;
    }

    UpdateViewportsState(regs);
    UpdateScissorsState(regs);
    UpdateDepthBias(regs);
    UpdateBlendConstants(regs);
    UpdateDepthBounds(regs);
    UpdateStencilFaces(regs);
    UpdateLineWidth(regs);

    if (device.IsExtExtendedDynamicStateSupported()) {
        UpdateCullMode(regs);
        UpdateDepthCompareOp(regs);
        UpdateFrontFace(regs);
        UpdateStencilOp(regs);
        if (state_tracker.TouchStateEnable()) {
            UpdateDepthBoundsTestEnable(regs);
            UpdateDepthTestEnable(regs);
            UpdateDepthWriteEnable(regs);
            UpdateStencilTestEnable(regs);
        }
        if (topology_changed) {
            scheduler.Record([topology_vk = MaxwellToVK::PrimitiveTopology(device, topology)](
                                 vk::CommandBuffer cmdbuf) {
                cmdbuf.SetPrimitiveTopologyEXT(topology_vk);
            });
        }
    }

    if (device.IsExtExtendedDynamicState2Supported()) {
        UpdatePrimitiveRestartEnable(regs);
        UpdateRasterizerDiscardEnable(regs);
        UpdateDepthBiasEnable(regs);
    }

    if (device.IsExtExtendedDynamicState2ExtrasSupported()) {
        UpdateLogicOp(regs);
    }

    if (device.IsExtExtendedDynamicState3EnablesSupported()) {
        using namespace Tegra::Engines;
        // AMD Workaround: LogicOp incompatible with float render targets
        if (device.GetDriverID() == VkDriverIdKHR::VK_DRIVER_ID_AMD_OPEN_SOURCE ||
            device.GetDriverID() == VkDriverIdKHR::VK_DRIVER_ID_AMD_PROPRIETARY) {
            const auto has_float = std::any_of(
                regs.vertex_attrib_format.begin(), regs.vertex_attrib_format.end(),
                [](const auto& attrib) {
                    return attrib.type == Maxwell3D::Regs::VertexAttribute::Type::Float;
                }
            );
            if (regs.logic_op.enable) {
                regs.logic_op.enable = static_cast<u32>(!has_float);
                // A write outside the engine's funnel: the render thread's view takes it (PD2-E3-B1).
                engine->NoteDirectWrite(MAXWELL3D_REG_INDEX(logic_op.enable));
            }
        }
        UpdateLogicOpEnable(regs);
        UpdateDepthClampEnable(regs);
        UpdateLineRasterizationMode(regs);
        UpdateLineStippleEnable(regs);
        UpdateConservativeRasterizationMode(regs);
        UpdateAlphaToCoverageEnable(regs, pipeline);
        UpdateAlphaToOneEnable(regs, pipeline);
    }

    if (device.IsExtExtendedDynamicState3BlendingSupported()) {
        UpdateBlending(regs, pipeline);
    } else if (device.IsExtColorWriteEnableSupported()) {
        UpdateColorWriteEnable(regs);
    }

    if (device.IsExtVertexInputDynamicStateSupported() && pipeline &&
        pipeline->HasDynamicVertexInput()) {
        UpdateVertexInput(regs);
    }
}

void RasterizerVulkan::HandleTransformFeedback() {
    static std::once_flag warn_unsupported;

    const auto& regs = maxwell3d->regs;
    if (render_thread_on && regs.transform_feedback_enabled != 0) {
        posted_draws->tfb_active_since_wfi = true;
    }
    if (!device.IsExtTransformFeedbackSupported()) {
        if (regs.transform_feedback_enabled != 0) {
            std::call_once(warn_unsupported, [&] {
                LOG_WARNING(Render_Vulkan, "Transform feedback requested by guest but VK_EXT_transform_feedback is unavailable; queries disabled");
            });
        } else {
            std::call_once(warn_unsupported, [&] {
                LOG_INFO(Render_Vulkan, "VK_EXT_transform_feedback not available on device");
            });
        }
        return;
    }
    query_cache.CounterEnable(VideoCommon::QueryType::StreamingByteCount,
                              regs.transform_feedback_enabled);
    if (regs.transform_feedback_enabled != 0) {
        // Log extension usage for transform feedback
        if (GPU::Logging::IsActive()) {
            GPU::Logging::GPULogger::GetInstance().LogExtensionUsage(
                "VK_EXT_transform_feedback", "HandleTransformFeedback");
        }
        UNIMPLEMENTED_IF(regs.IsShaderConfigEnabled(Maxwell::ShaderType::TessellationInit) ||
                         regs.IsShaderConfigEnabled(Maxwell::ShaderType::Tessellation));
    }
}

void RasterizerVulkan::UpdateViewportsState(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchViewports()) {
        return;
    }

    RenderEngine()->dirty.flags[Dirty::Scissors] = true;

    if (!regs.viewport_scale_offset_enabled) {
        float x = static_cast<float>(regs.surface_clip.x);
        float y = static_cast<float>(regs.surface_clip.y);
        float width = (std::max)(1.0f, static_cast<float>(regs.surface_clip.width));
        float height = (std::max)(1.0f, static_cast<float>(regs.surface_clip.height));
        if (regs.window_origin.mode != Maxwell::WindowOrigin::Mode::UpperLeft) {
            y += height;
            height = -height;
        }
        VkViewport viewport{
            .x = x,
            .y = y,
            .width = width,
            .height = height,
            .minDepth = 0.0f,
            .maxDepth = 1.0f,
        };
        scheduler.Record([this, viewport](vk::CommandBuffer cmdbuf) {
            const u32 num_viewports = std::min<u32>(device.GetMaxViewports(), Maxwell::NumViewports);
            std::array<VkViewport, Maxwell::NumViewports> viewport_list{};
            viewport_list.fill(viewport);
            const vk::Span<VkViewport> viewports(viewport_list.data(), num_viewports);
            cmdbuf.SetViewport(0, viewports);
        });
        return;
    }
    const bool is_rescaling{texture_cache.IsRescaling()};
    const float scale = is_rescaling ? Settings::values.resolution_info.up_factor : 1.0f;
    const std::array viewport_list{
        GetViewportState(device, regs, 0, scale),  GetViewportState(device, regs, 1, scale),
        GetViewportState(device, regs, 2, scale),  GetViewportState(device, regs, 3, scale),
        GetViewportState(device, regs, 4, scale),  GetViewportState(device, regs, 5, scale),
        GetViewportState(device, regs, 6, scale),  GetViewportState(device, regs, 7, scale),
        GetViewportState(device, regs, 8, scale),  GetViewportState(device, regs, 9, scale),
        GetViewportState(device, regs, 10, scale), GetViewportState(device, regs, 11, scale),
        GetViewportState(device, regs, 12, scale), GetViewportState(device, regs, 13, scale),
        GetViewportState(device, regs, 14, scale), GetViewportState(device, regs, 15, scale),
    };
    scheduler.Record([this, viewport_list](vk::CommandBuffer cmdbuf) {
        const u32 num_viewports = std::min<u32>(device.GetMaxViewports(), Maxwell::NumViewports);
        const vk::Span<VkViewport> viewports(viewport_list.data(), num_viewports);
        cmdbuf.SetViewport(0, viewports);
    });
}

void RasterizerVulkan::UpdateScissorsState(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchScissors()) {
        return;
    }
    if (!regs.viewport_scale_offset_enabled) {
        u32 x = regs.surface_clip.x;
        u32 y = regs.surface_clip.y;
        u32 width = (std::max)(1u, static_cast<u32>(regs.surface_clip.width));
        u32 height = (std::max)(1u, static_cast<u32>(regs.surface_clip.height));
        if (regs.window_origin.mode != Maxwell::WindowOrigin::Mode::UpperLeft) {
            y = regs.surface_clip.height - (y + height);
        }
        VkRect2D scissor{};
        scissor.offset.x = static_cast<int32_t>(x);
        scissor.offset.y = static_cast<int32_t>(y);
        scissor.extent.width  = width;
        scissor.extent.height = height;
        scheduler.Record([this, scissor](vk::CommandBuffer cmdbuf) {
            const u32 num_scissors = std::min<u32>(device.GetMaxViewports(), Maxwell::NumViewports);
            std::array<VkRect2D, Maxwell::NumViewports> scissor_list{};
            scissor_list.fill(scissor);
            const vk::Span<VkRect2D> scissors(scissor_list.data(), num_scissors);
            cmdbuf.SetScissor(0, scissors);
        });
        return;
    }
    u32 up_scale = 1;
    u32 down_shift = 0;
    if (texture_cache.IsRescaling()) {
        up_scale = Settings::values.resolution_info.up_scale;
        down_shift = Settings::values.resolution_info.down_shift;
    }
    const std::array scissor_list{
        GetScissorState(regs, 0, up_scale, down_shift),
        GetScissorState(regs, 1, up_scale, down_shift),
        GetScissorState(regs, 2, up_scale, down_shift),
        GetScissorState(regs, 3, up_scale, down_shift),
        GetScissorState(regs, 4, up_scale, down_shift),
        GetScissorState(regs, 5, up_scale, down_shift),
        GetScissorState(regs, 6, up_scale, down_shift),
        GetScissorState(regs, 7, up_scale, down_shift),
        GetScissorState(regs, 8, up_scale, down_shift),
        GetScissorState(regs, 9, up_scale, down_shift),
        GetScissorState(regs, 10, up_scale, down_shift),
        GetScissorState(regs, 11, up_scale, down_shift),
        GetScissorState(regs, 12, up_scale, down_shift),
        GetScissorState(regs, 13, up_scale, down_shift),
        GetScissorState(regs, 14, up_scale, down_shift),
        GetScissorState(regs, 15, up_scale, down_shift),
    };
    scheduler.Record([this, scissor_list](vk::CommandBuffer cmdbuf) {
        const u32 num_scissors = std::min<u32>(device.GetMaxViewports(), Maxwell::NumViewports);
        const vk::Span<VkRect2D> scissors(scissor_list.data(), num_scissors);
        cmdbuf.SetScissor(0, scissors);
    });
}

void RasterizerVulkan::UpdateDepthBias(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchDepthBias()) {
        return;
    }
    float units = regs.depth_bias / 2.0f;
    const bool is_d24 = regs.zeta.format == Tegra::DepthFormat::Z24_UNORM_S8_UINT ||
                        regs.zeta.format == Tegra::DepthFormat::X8Z24_UNORM ||
                        regs.zeta.format == Tegra::DepthFormat::S8Z24_UNORM ||
                        regs.zeta.format == Tegra::DepthFormat::V8Z24_UNORM;

    if (is_d24 && !device.SupportsD24DepthBuffer()) {
        static constexpr const size_t length = sizeof(NEEDS_D24) / sizeof(NEEDS_D24[0]);

        static constexpr const u64* start = NEEDS_D24;
        static constexpr const u64* end = NEEDS_D24 + length;

        const u64* it = std::find(start, end, program_id);

        if (it != end) {
            // the base formulas can be obtained from here:
            //   https://docs.microsoft.com/en-us/windows/win32/direct3d11/d3d10-graphics-programming-guide-output-merger-stage-depth-bias
            const double rescale_factor =
                static_cast<double>(1ULL << (32 - 24)) / (static_cast<double>(0x1.ep+127));
            units = static_cast<float>(static_cast<double>(units) * rescale_factor);
        }
    }

    scheduler.Record([constant = units, clamp = regs.depth_bias_clamp,
                      factor = regs.slope_scale_depth_bias, this](vk::CommandBuffer cmdbuf) {
        if (device.IsExtDepthBiasControlSupported()) {
            static VkDepthBiasRepresentationInfoEXT bias_info{
                .sType = VK_STRUCTURE_TYPE_DEPTH_BIAS_REPRESENTATION_INFO_EXT,
                .pNext = nullptr,
                .depthBiasRepresentation =
                    VK_DEPTH_BIAS_REPRESENTATION_LEAST_REPRESENTABLE_VALUE_FORCE_UNORM_EXT,
                .depthBiasExact = VK_FALSE,
            };

            cmdbuf.SetDepthBias(constant, clamp, factor, &bias_info);
        } else {
            cmdbuf.SetDepthBias(constant, clamp, factor);
        }
    });
}

void RasterizerVulkan::UpdateBlendConstants(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchBlendConstants()) {
        return;
    }
    const std::array blend_color = {regs.blend_color.r, regs.blend_color.g, regs.blend_color.b,
                                    regs.blend_color.a};
    scheduler.Record(
        [blend_color](vk::CommandBuffer cmdbuf) { cmdbuf.SetBlendConstants(blend_color.data()); });
}

void RasterizerVulkan::UpdateDepthBounds(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchDepthBounds()) {
        return;
    }
    scheduler.Record([min = regs.depth_bounds[0], max = regs.depth_bounds[1]](
                         vk::CommandBuffer cmdbuf) { cmdbuf.SetDepthBounds(min, max); });
}

void RasterizerVulkan::UpdateStencilFaces(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchStencilProperties()) {
        return;
    }
    bool update_references = state_tracker.TouchStencilReference();
    bool update_write_mask = state_tracker.TouchStencilWriteMask();
    bool update_compare_masks = state_tracker.TouchStencilCompare();
    if (state_tracker.TouchStencilSide(regs.stencil_two_side_enable != 0)) {
        update_references = true;
        update_write_mask = true;
        update_compare_masks = true;
    }
    if (update_references) {
        [&]() {
            bool changed;
            if (regs.stencil_two_side_enable) {
                const bool front_changed =
                    state_tracker.CheckStencilReferenceFront(regs.stencil_front_ref);
                const bool back_changed =
                    state_tracker.CheckStencilReferenceBack(regs.stencil_back_ref);
                changed = front_changed || back_changed;
            } else {
                const bool front_changed =
                    state_tracker.CheckStencilReferenceFront(regs.stencil_front_ref);
                const bool back_changed =
                    state_tracker.CheckStencilReferenceBack(regs.stencil_front_ref);
                changed = front_changed || back_changed;
            }
            if (!changed) {
                return;
            }
            scheduler.Record([front_ref = regs.stencil_front_ref, back_ref = regs.stencil_back_ref,
                              two_sided = regs.stencil_two_side_enable](vk::CommandBuffer cmdbuf) {
                const bool set_back = two_sided && front_ref != back_ref;
                // Front face
                cmdbuf.SetStencilReference(set_back ? VK_STENCIL_FACE_FRONT_BIT
                                                    : VK_STENCIL_FACE_FRONT_AND_BACK,
                                           front_ref);
                if (set_back) {
                    cmdbuf.SetStencilReference(VK_STENCIL_FACE_BACK_BIT, back_ref);
                }
            });
        }();
    }
    if (update_write_mask) {
        [&]() {
            bool changed;
            if (regs.stencil_two_side_enable) {
                const bool front_changed =
                    state_tracker.CheckStencilWriteMaskFront(regs.stencil_front_mask);
                const bool back_changed =
                    state_tracker.CheckStencilWriteMaskBack(regs.stencil_back_mask);
                changed = front_changed || back_changed;
            } else {
                const bool front_changed =
                    state_tracker.CheckStencilWriteMaskFront(regs.stencil_front_mask);
                const bool back_changed =
                    state_tracker.CheckStencilWriteMaskBack(regs.stencil_front_mask);
                changed = front_changed || back_changed;
            }
            if (!changed) {
                return;
            }
            scheduler.Record([front_write_mask = regs.stencil_front_mask,
                              back_write_mask = regs.stencil_back_mask,
                              two_sided = regs.stencil_two_side_enable](vk::CommandBuffer cmdbuf) {
                const bool set_back = two_sided && front_write_mask != back_write_mask;
                // Front face
                cmdbuf.SetStencilWriteMask(set_back ? VK_STENCIL_FACE_FRONT_BIT
                                                    : VK_STENCIL_FACE_FRONT_AND_BACK,
                                           front_write_mask);
                if (set_back) {
                    cmdbuf.SetStencilWriteMask(VK_STENCIL_FACE_BACK_BIT, back_write_mask);
                }
            });
        }();
    }
    if (update_compare_masks) {
        [&]() {
            bool changed;
            if (regs.stencil_two_side_enable) {
                const bool front_changed =
                    state_tracker.CheckStencilCompareMaskFront(regs.stencil_front_func_mask);
                const bool back_changed =
                    state_tracker.CheckStencilCompareMaskBack(regs.stencil_back_func_mask);
                changed = front_changed || back_changed;
            } else {
                const bool front_changed =
                    state_tracker.CheckStencilCompareMaskFront(regs.stencil_front_func_mask);
                const bool back_changed =
                    state_tracker.CheckStencilCompareMaskBack(regs.stencil_front_func_mask);
                changed = front_changed || back_changed;
            }
            if (!changed) {
                return;
            }
            scheduler.Record([front_test_mask = regs.stencil_front_func_mask,
                              back_test_mask = regs.stencil_back_func_mask,
                              two_sided = regs.stencil_two_side_enable](vk::CommandBuffer cmdbuf) {
                const bool set_back = two_sided && front_test_mask != back_test_mask;
                // Front face
                cmdbuf.SetStencilCompareMask(set_back ? VK_STENCIL_FACE_FRONT_BIT
                                                      : VK_STENCIL_FACE_FRONT_AND_BACK,
                                             front_test_mask);
                if (set_back) {
                    cmdbuf.SetStencilCompareMask(VK_STENCIL_FACE_BACK_BIT, back_test_mask);
                }
            });
        }();
    }
    state_tracker.ClearStencilReset();
}

void RasterizerVulkan::UpdateLineWidth(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchLineWidth()) {
        return;
    }
    const float width =
        regs.line_anti_alias_enable ? regs.line_width_smooth : regs.line_width_aliased;
    scheduler.Record([width](vk::CommandBuffer cmdbuf) { cmdbuf.SetLineWidth(width); });
}

void RasterizerVulkan::UpdateCullMode(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchCullMode()) {
        return;
    }
    scheduler.Record([enabled = regs.gl_cull_test_enabled,
                      cull_face = regs.gl_cull_face](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetCullModeEXT(enabled ? MaxwellToVK::CullFace(cull_face) : VK_CULL_MODE_NONE);
    });
}

void RasterizerVulkan::UpdateDepthBoundsTestEnable(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchDepthBoundsTestEnable()) {
        return;
    }
    bool enabled = regs.depth_bounds_enable;
    if (enabled && !device.IsDepthBoundsSupported()) {
        LOG_WARNING(Render_Vulkan, "Depth bounds is enabled but not supported");
        enabled = false;
    }
    scheduler.Record([enable = enabled](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetDepthBoundsTestEnableEXT(enable);
    });
}

void RasterizerVulkan::UpdateDepthTestEnable(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchDepthTestEnable()) {
        return;
    }
    scheduler.Record([enable = regs.depth_test_enable](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetDepthTestEnableEXT(enable);
    });
}

void RasterizerVulkan::UpdateDepthWriteEnable(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchDepthWriteEnable()) {
        return;
    }
    scheduler.Record([enable = regs.depth_write_enabled](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetDepthWriteEnableEXT(enable);
    });
}

void RasterizerVulkan::UpdatePrimitiveRestartEnable(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchPrimitiveRestartEnable()) {
        return;
    }

    bool enable = regs.primitive_restart.enabled != 0;
    if (device.IsMoltenVK()) {
        enable = true;
    } else if (enable) {
        const auto topology = MaxwellToVK::PrimitiveTopology(device, RenderEngine()->draw_manager.draw_state.topology);
        enable = IsPrimitiveRestartSupported(device, topology);
    }

    scheduler.Record([enable](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetPrimitiveRestartEnableEXT(enable);
    });
}

void RasterizerVulkan::UpdateRasterizerDiscardEnable(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchRasterizerDiscardEnable()) {
        return;
    }
    scheduler.Record([disable = regs.rasterize_enable](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetRasterizerDiscardEnableEXT(disable == 0);
    });
}

void RasterizerVulkan::UpdateConservativeRasterizationMode(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchConservativeRasterizationMode()) {
        return;
    }

    if (!device.SupportsDynamicState3ConservativeRasterizationMode()) {
        return;
    }

    scheduler.Record([enable = regs.conservative_raster_enable](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetConservativeRasterizationModeEXT(
            enable ? VK_CONSERVATIVE_RASTERIZATION_MODE_OVERESTIMATE_EXT
                   : VK_CONSERVATIVE_RASTERIZATION_MODE_DISABLED_EXT);
    });
}

void RasterizerVulkan::UpdateLineStippleEnable(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchLineStippleEnable()) {
        return;
    }

    if (!device.SupportsDynamicState3LineStippleEnable()) {
        return;
    }

    scheduler.Record([enable = regs.line_stipple_enable](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetLineStippleEnableEXT(enable);
    });
}

void RasterizerVulkan::UpdateLineRasterizationMode(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!device.IsExtLineRasterizationSupported()) {
        return;
    }
    if (!state_tracker.TouchLineRasterizationMode()) {
        return;
    }

    if (!device.SupportsDynamicState3LineRasterizationMode()) {
        static std::once_flag warn_missing_rect;
        std::call_once(warn_missing_rect, [] {
            LOG_WARNING(Render_Vulkan,
                        "Driver lacks rectangular line rasterization support; skipping dynamic "
                        "line state updates");
        });
        return;
    }

    const bool wants_smooth = regs.line_anti_alias_enable != 0;
    VkLineRasterizationModeEXT mode = VK_LINE_RASTERIZATION_MODE_RECTANGULAR_EXT;
    if (wants_smooth) {
        if (device.SupportsSmoothLines()) {
            mode = VK_LINE_RASTERIZATION_MODE_RECTANGULAR_SMOOTH_EXT;
        } else {
            static std::once_flag warn_missing_smooth;
            std::call_once(warn_missing_smooth, [] {
                LOG_WARNING(Render_Vulkan,
                            "Line anti-aliasing requested but smoothLines feature unavailable; "
                            "using rectangular rasterization");
            });
        }
    }
    scheduler.Record([mode](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetLineRasterizationModeEXT(mode);
    });
}

void RasterizerVulkan::UpdateDepthBiasEnable(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchDepthBiasEnable()) {
        return;
    }
    constexpr size_t POINT = 0;
    constexpr size_t LINE = 1;
    constexpr size_t POLYGON = 2;
    static constexpr std::array POLYGON_OFFSET_ENABLE_LUT = {
        POINT,   // Points
        LINE,    // Lines
        LINE,    // LineLoop
        LINE,    // LineStrip
        POLYGON, // Triangles
        POLYGON, // TriangleStrip
        POLYGON, // TriangleFan
        POLYGON, // Quads
        POLYGON, // QuadStrip
        POLYGON, // Polygon
        LINE,    // LinesAdjacency
        LINE,    // LineStripAdjacency
        POLYGON, // TrianglesAdjacency
        POLYGON, // TriangleStripAdjacency
        POLYGON, // Patches
    };
    const std::array enabled_lut{
        regs.polygon_offset_point_enable,
        regs.polygon_offset_line_enable,
        regs.polygon_offset_fill_enable,
    };
    const u32 topology_index = u32(RenderEngine()->draw_manager.draw_state.topology);
    const u32 enable = enabled_lut[POLYGON_OFFSET_ENABLE_LUT[topology_index]];
    scheduler.Record([enable](vk::CommandBuffer cmdbuf) { cmdbuf.SetDepthBiasEnableEXT(enable != 0); });
}

void RasterizerVulkan::UpdateLogicOpEnable(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchLogicOpEnable()) {
        return;
    }
    if (!device.SupportsDynamicState3LogicOpEnable()) {
        return;
    }
    scheduler.Record([enable = regs.logic_op.enable](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetLogicOpEnableEXT(enable != 0);
    });
}

void RasterizerVulkan::UpdateDepthClampEnable(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchDepthClampEnable()) {
        return;
    }
    if (!device.SupportsDynamicState3DepthClampEnable()) {
        return;
    }
    bool is_enabled = !(regs.viewport_clip_control.geometry_clip ==
                            Maxwell::ViewportClipControl::GeometryClip::Passthrough ||
                        regs.viewport_clip_control.geometry_clip ==
                            Maxwell::ViewportClipControl::GeometryClip::FrustumXYZ ||
                        regs.viewport_clip_control.geometry_clip ==
                            Maxwell::ViewportClipControl::GeometryClip::FrustumZ);
    scheduler.Record(
        [is_enabled](vk::CommandBuffer cmdbuf) { cmdbuf.SetDepthClampEnableEXT(is_enabled); });
}

void RasterizerVulkan::UpdateAlphaToCoverageEnable(Tegra::Engines::Maxwell3D::Regs& regs,
                                                   const GraphicsPipeline* pipeline) {
    if (!state_tracker.TouchAlphaToCoverageEnable()) {
        return;
    }
    if (!device.SupportsDynamicState3AlphaToCoverageEnable()) {
        return;
    }
    const bool enable = pipeline != nullptr && pipeline->SupportsAlphaToCoverage() &&
                        regs.anti_alias_alpha_control.alpha_to_coverage != 0;
    scheduler.Record([enable](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetAlphaToCoverageEnableEXT(enable ? VK_TRUE : VK_FALSE);
    });
}

void RasterizerVulkan::UpdateAlphaToOneEnable(Tegra::Engines::Maxwell3D::Regs& regs,
                                              const GraphicsPipeline* pipeline) {
    if (!state_tracker.TouchAlphaToOneEnable()) {
        return;
    }
    if (!device.SupportsDynamicState3AlphaToOneEnable()) {
        static std::once_flag warn_alpha_to_one;
        std::call_once(warn_alpha_to_one, [] {
            LOG_WARNING(Render_Vulkan,
                        "Alpha-to-one is not supported on this device; forcing it disabled");
        });
        return;
    }
    const bool enable = pipeline != nullptr && pipeline->SupportsAlphaToOne() &&
                        regs.anti_alias_alpha_control.alpha_to_one != 0;
    scheduler.Record([enable](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetAlphaToOneEnableEXT(enable ? VK_TRUE : VK_FALSE);
    });
}

void RasterizerVulkan::UpdateDepthCompareOp(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchDepthCompareOp()) {
        return;
    }
    scheduler.Record([func = regs.depth_test_func](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetDepthCompareOpEXT(MaxwellToVK::ComparisonOp(func));
    });
}

void RasterizerVulkan::UpdateFrontFace(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchFrontFace()) {
        return;
    }

    VkFrontFace front_face = MaxwellToVK::FrontFace(regs.gl_front_face);
    if (regs.window_origin.flip_y != 0) {
        front_face = front_face == VK_FRONT_FACE_CLOCKWISE ? VK_FRONT_FACE_COUNTER_CLOCKWISE
                                                           : VK_FRONT_FACE_CLOCKWISE;
    }
    scheduler.Record(
        [front_face](vk::CommandBuffer cmdbuf) { cmdbuf.SetFrontFaceEXT(front_face); });
}

void RasterizerVulkan::UpdateStencilOp(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchStencilOp()) {
        return;
    }
    const Maxwell::StencilOp::Op fail = regs.stencil_front_op.fail;
    const Maxwell::StencilOp::Op zfail = regs.stencil_front_op.zfail;
    const Maxwell::StencilOp::Op zpass = regs.stencil_front_op.zpass;
    const Maxwell::ComparisonOp compare = regs.stencil_front_op.func;
    if (regs.stencil_two_side_enable) {
        // Separate stencil op per face
        const Maxwell::StencilOp::Op back_fail = regs.stencil_back_op.fail;
        const Maxwell::StencilOp::Op back_zfail = regs.stencil_back_op.zfail;
        const Maxwell::StencilOp::Op back_zpass = regs.stencil_back_op.zpass;
        const Maxwell::ComparisonOp back_compare = regs.stencil_back_op.func;
        scheduler.Record([fail, zfail, zpass, compare, back_fail, back_zfail, back_zpass,
                          back_compare](vk::CommandBuffer cmdbuf) {
            cmdbuf.SetStencilOpEXT(VK_STENCIL_FACE_FRONT_BIT, MaxwellToVK::StencilOp(fail),
                                   MaxwellToVK::StencilOp(zpass), MaxwellToVK::StencilOp(zfail),
                                   MaxwellToVK::ComparisonOp(compare));
            cmdbuf.SetStencilOpEXT(VK_STENCIL_FACE_BACK_BIT, MaxwellToVK::StencilOp(back_fail),
                                   MaxwellToVK::StencilOp(back_zpass),
                                   MaxwellToVK::StencilOp(back_zfail),
                                   MaxwellToVK::ComparisonOp(back_compare));
        });
    } else {
        // Front face defines the stencil op of both faces
        scheduler.Record([fail, zfail, zpass, compare](vk::CommandBuffer cmdbuf) {
            cmdbuf.SetStencilOpEXT(VK_STENCIL_FACE_FRONT_AND_BACK, MaxwellToVK::StencilOp(fail),
                                   MaxwellToVK::StencilOp(zpass), MaxwellToVK::StencilOp(zfail),
                                   MaxwellToVK::ComparisonOp(compare));
        });
    }
}

void RasterizerVulkan::UpdateLogicOp(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchLogicOp()) {
        return;
    }
    const auto op_value = static_cast<u32>(regs.logic_op.op);
    auto op = op_value >= 0x1500 && op_value < 0x1510 ? static_cast<VkLogicOp>(op_value - 0x1500)
                                                      : VK_LOGIC_OP_NO_OP;
    scheduler.Record([op](vk::CommandBuffer cmdbuf) { cmdbuf.SetLogicOpEXT(op); });
}

void RasterizerVulkan::UpdateBlending(Tegra::Engines::Maxwell3D::Regs& regs,
                                      const GraphicsPipeline* pipeline) {
    // The dynamic write mask also depends on which targets the bound fragment shader writes.
    const u32 written_targets{pipeline ? pipeline->WrittenColorTargets() : 0xffU};
    const bool written_targets_changed{written_targets != last_written_color_targets};
    last_written_color_targets = written_targets;
    if (!state_tracker.TouchBlending() && !written_targets_changed) {
        return;
    }

    if (state_tracker.TouchColorMask() || written_targets_changed) {
        std::array<VkColorComponentFlags, Maxwell::NumRenderTargets> setup_masks{};
        for (size_t index = 0; index < Maxwell::NumRenderTargets; index++) {
            const auto& mask = regs.color_mask[regs.color_mask_common ? 0 : index];
            auto& current = setup_masks[index];
            if (((written_targets >> index) & 1) == 0) {
                continue;
            }
            if (mask.R) {
                current |= VK_COLOR_COMPONENT_R_BIT;
            }
            if (mask.G) {
                current |= VK_COLOR_COMPONENT_G_BIT;
            }
            if (mask.B) {
                current |= VK_COLOR_COMPONENT_B_BIT;
            }
            if (mask.A) {
                current |= VK_COLOR_COMPONENT_A_BIT;
            }
        }
        scheduler.Record([setup_masks](vk::CommandBuffer cmdbuf) {
            cmdbuf.SetColorWriteMaskEXT(0, setup_masks);
        });
    }

    if (state_tracker.TouchBlendEnable()) {
        std::array<VkBool32, Maxwell::NumRenderTargets> setup_enables{};
        for (size_t index = 0; index < Maxwell::NumRenderTargets; index++) {
            bool is_integer = false;
            if (regs.rt[index].format != Tegra::RenderTargetFormat::NONE) {
                const auto format =
                    VideoCore::Surface::PixelFormatFromRenderTargetFormat(regs.rt[index].format);
                is_integer = IsPixelFormatInteger(format);
            }
            setup_enables[index] =
                (!is_integer && regs.blend.enable[index] != 0) ? VK_TRUE : VK_FALSE;
        }
        scheduler.Record([setup_enables](vk::CommandBuffer cmdbuf) {
            cmdbuf.SetColorBlendEnableEXT(0, setup_enables);
        });
    }

    if (state_tracker.TouchBlendEquations()) {
        std::array<VkColorBlendEquationEXT, Maxwell::NumRenderTargets> setup_blends{};

        const auto blend_setup = [&](auto& host_blend, const auto& guest_blend) {
            host_blend.srcColorBlendFactor = MaxwellToVK::BlendFactor(guest_blend.color_source);
            host_blend.dstColorBlendFactor = MaxwellToVK::BlendFactor(guest_blend.color_dest);
            host_blend.colorBlendOp = MaxwellToVK::BlendEquation(guest_blend.color_op);
            host_blend.srcAlphaBlendFactor = MaxwellToVK::BlendFactor(guest_blend.alpha_source);
            host_blend.dstAlphaBlendFactor = MaxwellToVK::BlendFactor(guest_blend.alpha_dest);
            host_blend.alphaBlendOp = MaxwellToVK::BlendEquation(guest_blend.alpha_op);
        };

        // Single blend equation for all targets
        if (!regs.blend_per_target_enabled) {
            // Temporary workaround for games that use iterated blending
            if (regs.iterated_blend.enable && Settings::values.use_squashed_iterated_blend) {
                setup_blends[0].srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
                setup_blends[0].dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
                setup_blends[0].colorBlendOp = VK_BLEND_OP_ADD;
                setup_blends[0].srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
                setup_blends[0].dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
                setup_blends[0].alphaBlendOp = VK_BLEND_OP_ADD;
            } else {
                blend_setup(setup_blends[0], regs.blend);
            }

            // Copy first blend state to all other targets
            for (size_t index = 1; index < Maxwell::NumRenderTargets; index++) {
                setup_blends[index] = setup_blends[0];
            }
        } else {
            // Per-target blending
            for (size_t index = 0; index < Maxwell::NumRenderTargets; index++) {
                blend_setup(setup_blends[index], regs.blend_per_target[index]);
            }
        }

        scheduler.Record([setup_blends](vk::CommandBuffer cmdbuf) {
            cmdbuf.SetColorBlendEquationEXT(0, setup_blends);
        });
    }
}

void RasterizerVulkan::UpdateColorWriteEnable(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchColorMask()) {
        return;
    }
    std::array<VkBool32, Maxwell::NumRenderTargets> setup_enables{};
    for (size_t index = 0; index < Maxwell::NumRenderTargets; index++) {
        const auto& mask = regs.color_mask[regs.color_mask_common ? 0 : index];
        setup_enables[index] = (mask.R || mask.G || mask.B || mask.A) ? VK_TRUE : VK_FALSE;
    }
    scheduler.Record([setup_enables](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetColorWriteEnableEXT(setup_enables);
    });
}

void RasterizerVulkan::UpdateStencilTestEnable(Tegra::Engines::Maxwell3D::Regs& regs) {
    if (!state_tracker.TouchStencilTestEnable()) {
        return;
    }
    scheduler.Record([enable = regs.stencil_enable](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetStencilTestEnableEXT(enable);
    });
}

namespace {

bool VertexInputCompactEnabled() noexcept {
    static const bool enabled = [] {
        const char* val = std::getenv("EDEN_VERTEX_INPUT_COMPACT");
        if (val != nullptr && val[0] == '0') {
            LOG_INFO(Render_Vulkan, "[VertexInput] EDEN_VERTEX_INPUT_COMPACT=0 (legacy 32-binding path)");
            return false;
        }
        return true;
    }();
    return enabled;
}

template <size_t NumBindings, size_t NumAttributes, typename BindingT, typename AttrT>
struct CompactVertexInputCommand {
    std::array<BindingT, NumBindings> bindings;
    std::array<AttrT, NumAttributes> attributes;
    u8 num_bindings;
    u8 num_attributes;

    void operator()(vk::CommandBuffer cmdbuf) const {
        std::array<VkVertexInputBindingDescription2EXT, NumBindings> vk_bindings;
        std::array<VkVertexInputAttributeDescription2EXT, NumAttributes> vk_attributes;
        for (u32 i = 0; i < num_bindings; ++i) {
            const auto& b = bindings[i];
            vk_bindings[i] = {
                .sType = VK_STRUCTURE_TYPE_VERTEX_INPUT_BINDING_DESCRIPTION_2_EXT,
                .pNext = nullptr,
                .binding = b.binding,
                .stride = b.stride,
                .inputRate = static_cast<VkVertexInputRate>(b.input_rate),
                .divisor = b.divisor,
            };
        }
        for (u32 i = 0; i < num_attributes; ++i) {
            const auto& a = attributes[i];
            vk_attributes[i] = {
                .sType = VK_STRUCTURE_TYPE_VERTEX_INPUT_ATTRIBUTE_DESCRIPTION_2_EXT,
                .pNext = nullptr,
                .location = a.location,
                .binding = a.binding,
                .format = a.format,
                .offset = a.offset,
            };
        }
        cmdbuf.SetVertexInputEXT(
            vk::Span<VkVertexInputBindingDescription2EXT>(vk_bindings.data(), num_bindings),
            vk::Span<VkVertexInputAttributeDescription2EXT>(vk_attributes.data(), num_attributes));
    }
};

template <size_t NumBindings, size_t NumAttributes, typename BindingT, typename AttrT>
void RecordCompactVertexInput(Scheduler& scheduler, const BindingT* bindings, u8 num_bindings,
                              const AttrT* attributes, u8 num_attributes) {
    CompactVertexInputCommand<NumBindings, NumAttributes, BindingT, AttrT> cmd;
    cmd.num_bindings = num_bindings;
    cmd.num_attributes = num_attributes;
    if (num_bindings != 0) {
        std::memcpy(cmd.bindings.data(), bindings, size_t{num_bindings} * sizeof(BindingT));
    }
    if (num_attributes != 0) {
        std::memcpy(cmd.attributes.data(), attributes, size_t{num_attributes} * sizeof(AttrT));
    }
    scheduler.Record(std::move(cmd));
}

} // Anonymous namespace

void RasterizerVulkan::UpdateVertexInput(Tegra::Engines::Maxwell3D::Regs& regs) {
    Tegra::Engines::Maxwell3D* const engine = RenderEngine();
    auto& dirty{engine->dirty.flags};
    const bool vertex_input_dirty = dirty[Dirty::VertexInput];
    const bool vertex_buffers_dirty = dirty[VideoCommon::Dirty::VertexBuffers];
    const bool reset = state_tracker.VertexInputReset();
    // On R's view engine, BufferCache::UpdateVertexBuffers never runs to clear Dirty::VertexBuffers after
    // InvalidateCommandBufferState/InvalidateState; clear it here so it does not stay stuck true on every draw.
    // With EXT_extended_dynamic_state, BindVertexBuffers already updates dynamic strides via BindVertexBuffers2EXT;
    // without it, re-check strides below even if VertexInput was not raised.
    if (engine != maxwell3d && vertex_buffers_dirty) {
        dirty[VideoCommon::Dirty::VertexBuffers] = false;
    }
    const bool check_without_dirty = !device.IsExtExtendedDynamicStateSupported();
    if (!reset && !vertex_input_dirty && !vertex_buffers_dirty && !check_without_dirty) {
        return;
    }
    dirty[Dirty::VertexInput] = false;

    const u32 max_attributes =
        static_cast<u32>(std::min<size_t>(Maxwell::NumVertexAttributes,
                                          device.GetMaxVertexInputAttributes()));
    const u32 max_bindings =
        static_cast<u32>(std::min<size_t>(Maxwell::NumVertexArrays,
                                          device.GetMaxVertexInputBindings()));

    if (vertex_input_dirty || vertex_buffers_dirty || reset) {
        for (size_t index = 0; index < Maxwell::NumVertexAttributes; ++index) {
            dirty[Dirty::VertexAttribute0 + index] = false;
        }
        for (size_t index = 0; index < Maxwell::NumVertexArrays; ++index) {
            dirty[Dirty::VertexBinding0 + index] = false;
        }
    }

    if (VertexInputCompactEnabled()) {
        std::array<PackedVertexAttribute, Maxwell::NumVertexAttributes> packed_attrs;
        std::array<PackedVertexBinding, Maxwell::NumVertexArrays> packed_bindings;
        u8 num_attrs = 0;
        u32 referenced_bindings = 0;
        for (u32 index = 0; index < max_attributes; ++index) {
            const Maxwell::VertexAttribute attribute{regs.vertex_attrib_format[index]};
            const u32 binding{attribute.buffer};
            if (attribute.constant || binding >= max_bindings) {
                continue;
            }
            referenced_bindings |= 1U << binding;
            packed_attrs[num_attrs++] = PackedVertexAttribute{
                .format = MaxwellToVK::VertexFormat(device, attribute.type, attribute.size),
                .offset = attribute.offset,
                .location = static_cast<u8>(index),
                .binding = static_cast<u8>(binding),
                .pad = 0,
            };
        }
        u8 num_bindings = 0;
        for (u32 mask = referenced_bindings; mask != 0; mask &= mask - 1) {
            const u32 binding = static_cast<u32>(std::countr_zero(mask));
            const auto& input_binding{regs.vertex_streams[binding]};
            const bool is_instanced{regs.vertex_stream_instances.IsInstancingEnabled(binding)};
            packed_bindings[num_bindings++] = PackedVertexBinding{
                .stride = static_cast<u32>(input_binding.stride.Value()),
                .divisor = is_instanced ? input_binding.frequency : 1U,
                .binding = static_cast<u8>(binding),
                .input_rate = static_cast<u8>(is_instanced ? VK_VERTEX_INPUT_RATE_INSTANCE
                                                           : VK_VERTEX_INPUT_RATE_VERTEX),
                .pad = 0,
            };
        }
        if (!reset && last_compact_vertex_input.valid &&
            last_compact_vertex_input.num_bindings == num_bindings &&
            last_compact_vertex_input.num_attributes == num_attrs &&
            (num_bindings == 0 ||
             std::memcmp(last_compact_vertex_input.bindings.data(), packed_bindings.data(),
                         size_t{num_bindings} * sizeof(PackedVertexBinding)) == 0) &&
            (num_attrs == 0 ||
             std::memcmp(last_compact_vertex_input.attributes.data(), packed_attrs.data(),
                         size_t{num_attrs} * sizeof(PackedVertexAttribute)) == 0)) {
            return;
        }
        last_compact_vertex_input.num_bindings = num_bindings;
        last_compact_vertex_input.num_attributes = num_attrs;
        last_compact_vertex_input.valid = true;
        if (num_bindings != 0) {
            std::memcpy(last_compact_vertex_input.bindings.data(), packed_bindings.data(),
                        size_t{num_bindings} * sizeof(PackedVertexBinding));
        }
        if (num_attrs != 0) {
            std::memcpy(last_compact_vertex_input.attributes.data(), packed_attrs.data(),
                        size_t{num_attrs} * sizeof(PackedVertexAttribute));
        }
        state_tracker.ClearVertexInputReset();
        if (num_bindings <= 4 && num_attrs <= 8) {
            RecordCompactVertexInput<4, 8>(scheduler, packed_bindings.data(), num_bindings,
                                           packed_attrs.data(), num_attrs);
        } else if (num_bindings <= 8 && num_attrs <= 16) {
            RecordCompactVertexInput<8, 16>(scheduler, packed_bindings.data(), num_bindings,
                                            packed_attrs.data(), num_attrs);
        } else {
            RecordCompactVertexInput<32, 32>(scheduler, packed_bindings.data(), num_bindings,
                                             packed_attrs.data(), num_attrs);
        }
        return;
    }

    VertexInputSnapshot snapshot{};
    snapshot.max_attributes = max_attributes;
    snapshot.max_bindings = max_bindings;
    for (u32 index = 0; index < max_attributes; ++index) {
        snapshot.attrib_raw[index] = regs.vertex_attrib_format[index].hex;
    }
    u32 instancing_mask = 0;
    for (u32 binding = 0; binding < max_bindings; ++binding) {
        const auto& input_binding{regs.vertex_streams[binding]};
        const bool is_instanced{regs.vertex_stream_instances.IsInstancingEnabled(binding)};
        snapshot.strides[binding] = static_cast<u16>(input_binding.stride.Value());
        snapshot.frequencies[binding] = is_instanced ? input_binding.frequency : 1U;
        instancing_mask |= static_cast<u32>(is_instanced) << binding;
    }
    snapshot.instancing_mask = instancing_mask;

    if (!reset && snapshot == last_vertex_input) {
        return;
    }
    last_vertex_input = snapshot;
    state_tracker.ClearVertexInputReset();

    boost::container::static_vector<VkVertexInputBindingDescription2EXT, 32> bindings;
    boost::container::static_vector<VkVertexInputAttributeDescription2EXT, 32> attributes;

    for (u32 index = 0; index < max_attributes; ++index) {
        const Maxwell::VertexAttribute attribute{regs.vertex_attrib_format[index]};
        const u32 binding{attribute.buffer};
        if (attribute.constant || binding >= max_bindings) {
            continue;
        }
        attributes.push_back({
            .sType = VK_STRUCTURE_TYPE_VERTEX_INPUT_ATTRIBUTE_DESCRIPTION_2_EXT,
            .pNext = nullptr,
            .location = index,
            .binding = binding,
            .format = MaxwellToVK::VertexFormat(device, attribute.type, attribute.size),
            .offset = attribute.offset,
        });
    }

    for (u32 binding = 0; binding < max_bindings; ++binding) {
        const bool is_instanced = ((instancing_mask >> binding) & 1U) != 0;
        bindings.push_back({
            .sType = VK_STRUCTURE_TYPE_VERTEX_INPUT_BINDING_DESCRIPTION_2_EXT,
            .pNext = nullptr,
            .binding = binding,
            .stride = snapshot.strides[binding],
            .inputRate = is_instanced ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX,
            .divisor = snapshot.frequencies[binding],
        });
    }

    scheduler.Record([bindings, attributes](vk::CommandBuffer cmdbuf) {
        cmdbuf.SetVertexInputEXT(bindings, attributes);
    });
}

void RasterizerVulkan::InitializeChannel(Tegra::Control::ChannelState& channel) {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::BindChannel);
    CreateChannel(channel);
    {
        std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        texture_cache.CreateChannel(channel);
        buffer_cache.CreateChannel(channel);
    }
    pipeline_cache.CreateChannel(channel);
    query_cache.CreateChannel(channel);
    state_tracker.SetupTables(channel, pipeline_cache.GetDynamicFeatures());
}

void RasterizerVulkan::BindChannel(Tegra::Control::ChannelState& channel) {
    if (VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed)) {
        using namespace VideoCommon::CmdDiag;
        owner_channel = reinterpret_cast<u64>(&channel);
        owner_address_space = channel.memory_manager->GetID();
        if (auto session = active.load()) {
            try {
            if (std::find(session->channels.begin(), session->channels.end(), owner_channel) == session->channels.end()) {
                if (session->channels.size() == MaxChannels) session->channel_overflow = true;
                else {
                    session->channels.push_back(owner_channel);
                    const auto held = channel.shared_from_this();
                    session->pending_checks.push_back([held] {
                        if (!held->payload) return true;
                        auto& p = *held->payload;
                        return !p.maxwell_3d.method_sink.empty() || p.maxwell_3d.draw_manager.HasDeferredDraw() ||
                            !p.kepler_compute.method_sink.empty() || !p.maxwell_dma.method_sink.empty() ||
                            !p.fermi_2d.method_sink.empty() || !p.kepler_memory.method_sink.empty() || !p.nv01_timer.method_sink.empty();
                    });
                }
            }
            } catch (const std::bad_alloc&) {
                session->channel_overflow = true;
                session->disabled = true;
                LOG_ERROR(HW_GPU, "[CmdDiag] failed phase=channel-metadata: captures disabled");
            }
        }
    }
    const s32 channel_id = channel.bind_id;
    if (render_thread) {
        // The thread that binds is the one that draws (Scheduler::BindChannel defers the bind to the split's back): E from
        // here, so that its entries before the first lend or post (a Clear right after the bind) catch R up and sync the
        // view engine the texture cache reads, and a third thread is told apart from E.
        render_thread->AdoptLender();
    }
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::BindChannel);
    Tegra::Engines::Maxwell3D* const previous_engine = maxwell3d;
    if (render_thread_on && previous_engine != nullptr) {
        posted_draws->tfb_active_since_wfi |= previous_engine->TransformFeedbackActiveSinceWfi() ||
                                               previous_engine->regs.transform_feedback_enabled != 0;
        previous_engine->ClearTransformFeedbackSinceWfi();
    }
    BindToChannel(channel_id);
    if (render_view) [[unlikely]] {
        // docs/draw-path-plan.md 29 (PD-2 E3): the tracker follows the bound engine; the view is seeded at the next draw.
        if (render_view->tracked == previous_engine && previous_engine != nullptr) {
            previous_engine->written_words = nullptr;
        }
        if (maxwell3d != nullptr) {
            maxwell3d->written_words = &render_view->written;
        }
        render_view->tracked = maxwell3d;
        render_view->written.Clear();
        render_view->need_seed = true;
    }
    {
        std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        texture_cache.BindToChannel(channel_id);
        buffer_cache.BindToChannel(channel_id);
        if (Core::Policy::Session().uniform_keep_reuse != Core::Policy::UniformKeepReuse::Off) {
            buffer_cache.InvalidateAllUniformKeeps();
        }
    }
    pipeline_cache.BindToChannel(channel_id);
    query_cache.BindToChannel(channel_id);
    state_tracker.ChangeChannel(channel);
    state_tracker.InvalidateState();
    if (render_thread_on) {
        AttachViewEngine(channel);
        posted_draws->rt_marked = {}; // PD2-E5-M1: the next post marks the targets again
    }
}

void RasterizerVulkan::ReleaseChannel(s32 channel_id) {
    CatchUpRender(VideoCommon::RenderView::CatchUpSite::BindChannel);
    EraseChannel(channel_id);
    {
        std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark; // PD2-E4-B2: waits for R check it
        texture_cache.EraseChannel(channel_id);
        buffer_cache.EraseChannel(channel_id);
        if (Core::Policy::Session().uniform_keep_reuse != Core::Policy::UniformKeepReuse::Off) {
            buffer_cache.InvalidateAllUniformKeeps();
        }
    }
    pipeline_cache.EraseChannel(channel_id);
    query_cache.EraseChannel(channel_id);
}

} // namespace Vulkan

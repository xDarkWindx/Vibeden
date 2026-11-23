// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdlib>
#include <thread>

#ifdef _MSC_VER
#include <intrin.h>
#endif

#include "common/logging.h"
#include "common/settings.h"
#include "common/thread.h"
#include "common/thread_budget.h"
#include "core/core.h"
#include "core/policy_registry.h"
#include "video_core/render_route.h"
#include "video_core/render_thread.h"
#include "video_core/back_thread_stats.h"
#include "video_core/accuracy_parts.h"
#include "video_core/engines/engine_interface.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/ring_shortcuts.h"
#include "video_core/gpu_split.h"
#include "video_core/gpu_thread_placement.h"
#include "video_core/macro_turing.h"
#include "video_core/list_diag/cmd.h"
#include "video_core/list_diag/thread_mark.h"

namespace VideoCommon {

// docs/draw-path-plan.md 32.160 (BAL-0): the route table's drain rows follow BackStats::DrainSite.
static_assert(RenderRoute::DrainSiteCount == BackStats::DrainBackMacroVerify + 1);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainBind) == BackStats::DrainBind);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainNativeAcquire) == BackStats::DrainNativeAcquire);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainSemaphoreAcquire) == BackStats::DrainSemaphoreAcquire);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainAcquire) == BackStats::DrainAcquire);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainMacroMemory) == BackStats::DrainMacroMemory);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainFront3D) == BackStats::DrainFront3D);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainFrontCompute) == BackStats::DrainFrontCompute);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainSignalSync) == BackStats::DrainSignalSync);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainListCut) == BackStats::DrainListCut);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainGpuWrittenList) == BackStats::DrainGpuWrittenList);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainBackMacroRead) == BackStats::DrainBackMacroRead);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainBackMacroReplay) == BackStats::DrainBackMacroReplay);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainBackMacroCode) == BackStats::DrainBackMacroCode);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainBackMacroEscape) == BackStats::DrainBackMacroEscape);
static_assert(static_cast<u32>(RenderRoute::Entry::DrainBackMacroVerify) == BackStats::DrainBackMacroVerify);

namespace {

/// The front's wait for R after its wait for E (route e-r), counted and timed by site for the Routes line (statistics
/// only: two clock reads per drain). BAL-1, route e (RenderRoute::active, only installed with render_thread=on): no wait
/// for R here; a fatal halt R published still reaches the caller before it reads anything.
bool WaitForRenderAtSite(u32 site, bool e_only) {
    if (e_only) [[unlikely]] {
        if (BackStats::Enabled()) {
            RenderRoute::Counters::Add(RenderRoute::counters.drains[site], 1);
        }
        RenderThread::ThrowIfFatalHalt();
        return false;
    }
    if (!BackStats::Enabled()) {
        return RenderThread::WaitForRenderAtDrain();
    }
    const u64 start = BackStats::Stamp();
    const bool waited = RenderThread::WaitForRenderAtDrain();
    if (site < RenderRoute::DrainSiteCount) {
        RenderRoute::Counters::Add(RenderRoute::counters.drains[site], 1);
        RenderRoute::Counters::Add(RenderRoute::counters.drain_r_ticks[site], BackStats::Stamp() - start);
    }
    return waited;
}


void Pause() {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    _mm_pause();
#elif defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#elif defined(__aarch64__)
    asm volatile("yield");
#else
    std::this_thread::yield();
#endif
}

/// EDEN_GPU_SPLIT: '0' off, '1' engine methods on the back, '2' (default) macros on the front too.
char SplitMode() {
    static const char mode = [] {
        const char* value = std::getenv("EDEN_GPU_SPLIT");
        return value != nullptr && value[0] != '\0' ? value[0] : '2';
    }();
    return mode;
}

/// Engine::ConsumeSink (the methods queued while not executable), timed with the stats on.
void ConsumeSinkTimed(Tegra::Engines::EngineInterface* engine, Core::System& system) {
    if (engine->method_sink.empty()) {
        return;
    }
    // docs/back-thread-split-plan.md 3.38: only the full ring lines read the method sink's time.
    const VideoCommon::BackStats::ScopedTime sink_time{VideoCommon::BackStats::draw_thread.sink_ticks,
                                                       VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine, VideoCommon::BackStatsSelection::Level::Full)};
    engine->ConsumeSink(system);
}

} // Anonymous namespace

GpuSplit GpuSplit::instance;

void GpuSplit::ClearNativeFailures(Tegra::Engines::EngineInterface* engine) {
    for (bool* const flag : engine->native_failure_flags) {
        if (flag != nullptr) {
            *flag = false;
        }
    }
}

void GpuSplit::MaybeStart(Core::System& system_) {
    const char mode = SplitMode();
    if ((mode != '1' && mode != '2') ||
        !native_channel_seen.load(std::memory_order_relaxed)) {
        return;
    }
    // The front reads command lists straight from guest memory; a read that flushes the caches
    // first (safe DMA, accurate GPU) would touch back-owned state. The settings can change
    // mid-game: hand everything back to one thread (and start again when they allow it).
    const bool safe_reads = Settings::IsDMALevelDefault() ? Settings::IsGPULevelHigh()
                                                          : Settings::IsDMALevelSafe();
    const bool allowed = !safe_reads && !Settings::IsGPULevelHigh() &&
                         Settings::values.renderer_backend.GetValue() ==
                             Settings::RendererBackend::Vulkan;
    if (active && !allowed) {
        if (CmdDiag::enabled.load(std::memory_order_relaxed)) CmdDiag::Cancel(false);
        Drain();
        Stop(false);
        LOG_INFO(HW_GPU, "GPU thread split: stopped, the accuracy settings need one thread");
        return;
    }
    if (active || !allowed) {
        return;
    }
    system = &system_;
    ring = std::make_unique<u64[]>(RingWords);
    cut_target = 0;
    ++list_cut_epoch; // 15.59: the cuts before this start are forgotten
    // docs/draw-path-plan.md 27 (the QMD feed): with acquire_answer other than drain the back publishes the semaphore
    // words it writes; a new ring starts the table empty (its positions are of the old ring). Before the back starts.
    // SL-3 (acquire_equal=latched) needs the published words and the notes too.
    if (Core::Policy::Session().acquire_answer != Core::Policy::AcquireAnswer::Drain ||
        Core::Policy::Session().acquire_equal_latched) {
        Tegra::Engines::AcquireAnswer::SessionPublishedWords().Reset();
        Tegra::Engines::AcquireAnswer::publishing_enabled.store(true, std::memory_order_relaxed);
    }
    // front_publish (ring_publish.h): read at each start; the back has not waited anywhere yet.
    publish_mode = Core::Policy::Session().front_publish == Core::Policy::FrontPublish::BackIdle
                       ? RingPublish::Mode::BackIdle
                       : RingPublish::Mode::Batch;
    SetPublishEvery(PublishEvery);
    back_idle_at.store(RingPublish::NotIdle, std::memory_order_relaxed);
    // P-4 (macro_write_batch, docs/ocarina-walk-design.md 5): the front's 3D engine sends the blocks (its front state reads
    // the policy); the back's verify reads this flag, set before it starts.
    macro_block = {};
    macro_block_verify = Core::Policy::Session().macro_write_batch == Core::Policy::MacroWriteBatch::Verify;
    macro_block_logged = 0;
    if (Core::Policy::Session().macro_write_batch != Core::Policy::MacroWriteBatch::Off) {
        LOG_INFO(HW_GPU,
                 "[MacroWriteBatch] macro_write_batch={}: runs of quiet 3D macro writes go as one ring entry (P-4, "
                 "docs/ocarina-walk-design.md 5){}; only with ring_shortcuts=on ({}) and macros on the front",
                 macro_block_verify ? "verify" : "on",
                 macro_block_verify ? ", each pair applied as its own entry and checked" : "",
                 Core::Policy::Session().ring_shortcuts_on ? "on" : "off: nothing is marked quiet, no block is made");
    }
    back_thread = std::jthread([this](std::stop_token stop_token) { BackLoop(stop_token); });
    active = true;
    RenderThread::LeaveFrontDrain();
    // Statistics: the back prepares draws from here on; this thread (the front) may have before.
    VideoCommon::BackStats::is_draw_thread = false;
#ifdef ARCHITECTURE_x86_64
    // Front macros run compiled (macro_turing_jit.h) only.
    // Macro parameters the GPU wrote are re-read before a macro runs (VideoCommon::NativeMacroRefresh),
    // which flushes the back's caches: macros then stay on the back, as in mode 1.
    front_macros = mode == '2' && Tegra::TuringMacroJitEnabled() && !VideoCommon::NativeMacroRefresh() &&
                   !VideoCommon::IsHighAccuracyPart(VideoCommon::HighAccuracyPart::MacroParameters);
#endif
    // MD-0 (docs/draw-path-plan.md 14.1): reads of macro memory exist only where the front runs macros, and the
    // simulation runs only while the line that prints it does.
    if (front_macros && BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine,
                                          VideoCommon::BackStatsSelection::Level::Full)) {
        macro_sim = std::make_unique<MacroReadSim::Simulation>();
        LOG_INFO(HW_GPU, "[MacroReadSim] the front simulates its macro memory reads (docs/draw-path-plan.md 14.1); every "
                         "read still drains");
    }
    // MD (docs/draw-path-plan.md 14.3): the mechanism exists only with the policy at verify or snapshot, and only where
    // the front runs macros (that is where the reads are). At drain nothing is created and nothing is said.
    if (front_macros) {
        const auto policy = Core::Policy::Session().macro_memory_reads;
        const auto md_mode = policy == Core::Policy::MacroMemoryReads::Verify     ? MacroReadMd::Mode::Verify
                          : policy == Core::Policy::MacroMemoryReads::Snapshot ? MacroReadMd::Mode::Snapshot
                                                                               : MacroReadMd::Mode::Drain;
        if (MacroReadMd::Runs(md_mode)) {
            const bool publish = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine,
                                                   VideoCommon::BackStatsSelection::Level::Full);
            macro_md = std::make_unique<MacroReadMd::Mechanism>(md_mode, publish);
            LOG_INFO(HW_GPU,
                     "[MacroMemoryReads] macro_memory_reads={}: the front answers its macro memory reads {} "
                     "(docs/draw-path-plan.md 14.3); statistics line {}",
                     MacroReadMd::ModeName(md_mode),
                     md_mode == MacroReadMd::Mode::Verify
                         ? "as snapshot would but still drains and returns the drained words, counting the differences"
                         : "without the drain when nothing sent since the last drained read can have changed the words",
                     publish ? "on" : "off");
        }
    }
    front_notes = macro_sim != nullptr || macro_md != nullptr;
    // C-3 relaxed (docs/draw-path-plan.md 27): the release notes exist with acquire_answer at noted or verify; a new ring
    // starts them empty (positions begin again).
    if (Core::Policy::Session().acquire_answer != Core::Policy::AcquireAnswer::Drain ||
        Core::Policy::Session().acquire_equal_latched) {
        release_notes = std::make_unique<Tegra::Engines::AcquireAnswer::ReleaseNotes>();
        BackStats::shared.acquire_answer.mode.store(static_cast<u8>(Core::Policy::Session().acquire_answer),
                                                    std::memory_order_relaxed); // the "Acquire answer" line prints
        // SL-4 (docs/critical-path-study.md 8.6): front_release_notes=all also notes 3D reports, copy semaphores and
        // PCAS-launched QMD releases.
        all_release_notes = Core::Policy::Session().front_release_notes_all;
    }
    ++starts;
    last_compute_entry = 0;
    LOG_INFO(HW_GPU, "GPU thread split: engine methods run on a second thread{}",
             front_macros ? ", macros on the first" : "");
}

void GpuSplit::OnStop(std::function<void()>&& leave) {
    on_stop.push_back(std::move(leave));
}

void GpuSplit::Stop(bool session_end) {
    if (VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed)) VideoCommon::CmdDiag::Cancel(session_end);
    if (!back_thread.joinable()) {
        if (session_end) {
            on_stop.clear();
            native_channel_seen.store(false, std::memory_order_relaxed);
        }
        return;
    }
    back_thread.request_stop();
    wake.fetch_add(1, std::memory_order_seq_cst);
    wake.notify_one();
    back_thread.join();
    Tegra::Engines::AcquireAnswer::publishing_enabled.store(false, std::memory_order_relaxed);
    CmdDiag::AfterSplitJoin();
    active = false;
    RenderThread::LeaveFrontDrain();
    if (!session_end) {
        // The front runs the methods again (after the join: the back's E state passes with it).
        RenderThread::TakeDrawThread();
    }
    // Engines that ran their macros on the front take them back (one thread from here on).
    // At the end of a session they may be gone already: nothing runs on them again anyway.
    auto leave = std::move(on_stop);
    on_stop.clear();
    if (!session_end) {
        for (auto& func : leave) {
            func();
        }
    } else {
        native_channel_seen.store(false, std::memory_order_relaxed);
    }
    // The split is static and outlives the emulation session. The next back thread starts
    // reading at 0: with the old positions kept it would skip through the new, empty ring a
    // wrap at a time and never reach the old write position (Eglantine 092c16d6).
    ring.reset();
    write_position = 0;
    published_local = 0;
    consumed_cache = 0;
    cut_target = 0;
    ++list_cut_epoch; // 15.59: as cut_target, but never back to a value a snapshot was taken at
    SetPublishEvery(PublishEvery);
    back_idle_at.store(RingPublish::NotIdle, std::memory_order_relaxed);
    front_engine = nullptr;
    back_engine = nullptr;
    macro_block = {}; // P-4: its position is of the old ring
    front_macros = false;
    macro_sim.reset(); // positions begin again with the next ring
    macro_md.reset();
    release_notes.reset();
    all_release_notes = false;
    last_compute_entry = 0;
    BackStats::shared.acquire_answer.mode.store(0, std::memory_order_relaxed); // the line stops printing with the notes
    BackStats::shared.macro_md.mode.store(0, std::memory_order_relaxed); // the line stops printing with the mechanism
    front_notes = false;
    other_engine_noted = false;
    published.store(0, std::memory_order_relaxed);
    consumed.store(0, std::memory_order_relaxed);
    back_waiting.store(false, std::memory_order_relaxed);
}

u64* GpuSplit::ReserveSlow(size_t words) {
    size_t index = write_position & RingMask;
    if (index + words > RingWords) {
        // Entries never wrap: skip to the start of the ring.
        const size_t rest = RingWords - index;
        WaitForSpace(rest);
        ring[index] = static_cast<u64>(Kind::Wrap);
        write_position += rest;
        index = 0;
    }
    WaitForSpace(words);
    return &ring[index];
}

void GpuSplit::WaitForSpace(size_t words) {
    if (write_position + words - consumed_cache <= RingWords) {
        return;
    }
    Publish();
    const VideoCommon::BackStats::ScopedSharedTime space_time{VideoCommon::BackStats::shared.space_ticks};
    WaitForBack(4096, front_waiting, [&] { return write_position + words - consumed_cache <= RingWords; });
}

template <typename Done>
void GpuSplit::WaitForBack(u32 spin_limit, std::atomic<bool>& waiting, Done&& done) {
    // Spin briefly (the back often catches up within microseconds), then sleep on `consumed`
    // until the back moves it. Yield-spinning here kept a host thread busy for as long as the back
    // took, often on the same physical core as the back thread itself, which is the bottleneck
    // in draw-heavy scenes. The waiting flag and consumed form a Dekker pair with the back's
    // consumed store and waiting flag load (all seq_cst), so a wake-up is never missed.
    // The overlay's thread rows (common/thread_budget.h): the spin is stamped at its two edges, not per pause.
    u64 spin = 0;
    for (u32 spins = 0;; ++spins) {
        consumed_cache = consumed.load(std::memory_order_acquire);
        if (done()) {
            Common::ThreadBudget::SpinEnd(spin);
            return;
        }
        if (spins < spin_limit) {
            if (spins == 0) {
                spin = Common::ThreadBudget::SpinBegin();
            }
            Pause();
            continue;
        }
        Common::ThreadBudget::SpinEnd(spin);
        // Statistics: a stamp left by a call this front did not sleep through is not this sleep's.
        consumed_notify_stamp.store(0, std::memory_order_relaxed);
        waiting.store(true, std::memory_order_seq_cst);
        consumed_cache = consumed.load(std::memory_order_seq_cst);
        if (!done()) {
            consumed.wait(consumed_cache, std::memory_order_acquire);
            if (VideoCommon::BackStats::Enabled()) {
                namespace BackStats = VideoCommon::BackStats;
                ++front_sleeps;
                if (const u64 stamp = consumed_notify_stamp.exchange(0, std::memory_order_relaxed)) {
                    BackStats::Add(BackStats::shared.front_wake, BackStats::Stamp() - stamp);
                    BackStats::Add(BackStats::shared.front_wake_count, 1);
                }
            }
        }
        waiting.store(false, std::memory_order_relaxed);
    }
}

void GpuSplit::StoreConsumed(u64 position) {
    consumed.store(position, std::memory_order_seq_cst);
    const bool drain = front_waiting_drain.load(std::memory_order_seq_cst);
    if (drain || front_waiting.load(std::memory_order_seq_cst)) {
        if (VideoCommon::BackStats::Enabled()) {
            consumed_notify_stamp.store(VideoCommon::BackStats::Stamp(), std::memory_order_relaxed);
        }
        consumed.notify_one();
    }
    // The front can use the freed ring space immediately. A drain also waits for pending carry before proceeding.
    if (drain || RenderThread::front_asks_carried.load(std::memory_order_acquire)) {
        RenderThread::FlushCarriedOnBack(RenderThread::CarriedFlush::Drain);
    }
}

void GpuSplit::Publish() {
    PublishFor(RingPublish::Cause::None);
}

void GpuSplit::PublishFor(RingPublish::Cause cause) {
    if (published_local == write_position) {
        return;
    }
    RenderThread::LeaveFrontDrain();
    if (VideoCommon::BackStats::Enabled()) {
        RingPublish::Count(VideoCommon::BackStats::shared.ring_publish, cause, write_position - published_local);
    }
    published_local = write_position;
    SetPublishEvery((std::min<size_t>)(publish_every * 2, PublishEvery));
    if (drained_stamp != 0) {
        namespace BackStats = VideoCommon::BackStats;
        BackStats::Add(BackStats::shared.drain_to_publish, BackStats::Stamp() - drained_stamp);
        BackStats::Add(BackStats::shared.drain_to_publish_count, 1);
        drained_stamp = 0;
    }
    published.store(write_position, std::memory_order_seq_cst);
    if (back_waiting.load(std::memory_order_seq_cst)) {
        if (VideoCommon::BackStats::Enabled()) {
            publish_notify_stamp.store(VideoCommon::BackStats::Stamp(), std::memory_order_relaxed);
        }
        wake.fetch_add(1, std::memory_order_seq_cst);
        wake.notify_one();
    }
}

bool GpuSplit::Drain(u32 site) {
    if (!active) {
        return false;
    }
    consumed_cache = consumed.load(std::memory_order_acquire);
    bool waited = false;
    if (consumed_cache != write_position) {
        WaitForPosition(write_position, site);
        SetPublishEvery(8);
        waited = true;
    }
    // docs/draw-path-plan.md 29.4 (PD-2 E4e, render_thread=on): the back done is not the draws done; the render thread
    // plays what the back posted before the front relies on a drained back (a no-op without posted draws). BAL-1: not
    // with route e (the route read once per drain).
    const bool e_only = RenderRoute::active.DrainWaitsForEOnly(site);
    if (WaitForRenderAtSite(site, e_only)) {
        waited = true;
    }
    // PD2-E4-B8: E consumed everything sent and R played every posted packet; the front may use the scheduler safely
    // until it commits or publishes more work (or the split starts/stops). BAL-1, route e: E consumed everything but R
    // was not waited for: the front stands in for E only, until a rasterizer entry catches R up (PromoteFrontDrain).
    if (e_only) [[unlikely]] {
        RenderThread::EnterFrontEDrain(site);
    } else {
        RenderThread::EnterFrontDrain();
    }
    return waited;
}

bool GpuSplit::WaitUntil(u64 position, u32 site) {
    if (!active) {
        return false;
    }
    if (position > write_position) [[unlikely]] {
        // Nothing sent can end such a wait: the caller kept a position of another ring (the split stopped and started).
        LOG_ERROR(HW_GPU, "GPU thread split: WaitUntil({:#x}) past the write position {:#x}; waiting for everything sent",
                  position, write_position);
        position = write_position;
    }
    consumed_cache = consumed.load(std::memory_order_acquire);
    bool waited = false;
    if (consumed_cache < position) {
        WaitForPosition(position, site);
        waited = true;
    }
    // E4e: every packet the back posted so far is played too (it may have posted past `position`: waiting longer is
    // sound, the precise per-entry position is not tracked).
    if (WaitForRenderAtSite(site, RenderRoute::active.DrainWaitsForEOnly(site))) {
        waited = true;
    }
    return waited;
}

void GpuSplit::WaitForPosition(u64 target, u32 site) {
    // The back may be asleep with the entries before `target` unpublished.
    Publish();
    namespace BackStats = VideoCommon::BackStats;
    const u64 wait_start = BackStats::Enabled() ? BackStats::Stamp() : 0;
    const u64 sleeps_before = front_sleeps;
    // `consumed` moves in steps (every 4096 words, and all of it when the back runs dry), always at entry boundaries:
    // waiting past `target` only costs time.
    WaitForBack(16384, front_waiting_drain, [&] { return consumed_cache >= target; });
    if (wait_start != 0) {
        // Only this wait's own sleeps (WaitForSpace sleeps in WaitForBack too).
        BackStats::Add(BackStats::shared.front_slept, front_sleeps - sleeps_before);
        const u64 ticks = BackStats::Stamp() - wait_start;
        last_drain_ticks = ticks;
        if (target == write_position) {
            // Only full drains that waited: those leave the back with nothing to do until the front sends more.
            drained_stamp = BackStats::Stamp();
            BackStats::Add(BackStats::shared.drains, 1);
            BackStats::Add(BackStats::shared.drain_ticks, ticks);
        }
        // 3.38: by caller only while the medium "Split drains by caller" line prints (the drain itself is basic).
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
            auto& counters = BackStats::shared.drain_sites[site < BackStats::shared.drain_sites.size() ? site : 0];
            BackStats::Add(counters.count, 1);
            BackStats::Add(counters.ticks, ticks);
        }
    }
}

void GpuSplit::WaitListCutSlow() {
    consumed_cache = consumed.load(std::memory_order_acquire);
    if (!active || consumed_cache >= cut_target) {
        RenderThread::ThrowIfFatalHalt();
        return;
    }
    // The back may be asleep with the cut's work unpublished.
    Publish();
    namespace BackStats = VideoCommon::BackStats;
    const u64 wait_start = BackStats::Enabled() ? BackStats::Stamp() : 0;
    const u64 sleeps_before = front_sleeps;
    // `consumed` moves in steps (every 4096 words, and all of it when the back runs dry): waiting past the cut only
    // costs time.
    WaitForBack(16384, front_waiting_drain, [&] { return consumed_cache >= cut_target; });
    if (wait_start != 0) {
        BackStats::Add(BackStats::shared.front_slept, front_sleeps - sleeps_before);
        const u64 ticks = BackStats::Stamp() - wait_start;
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
            auto& counters = BackStats::shared.drain_sites[BackStats::DrainListCut];
            BackStats::Add(counters.count, 1);
            BackStats::Add(counters.ticks, ticks);
        }
        BackStats::Add(BackStats::shared.gpu_lists.cut_waits, 1);
        BackStats::Add(BackStats::shared.gpu_lists.cut_ticks, ticks);
    }
    // The drain can throw a fatal halt to the caller before it reads the list.
    (void)WaitForRenderAtSite(BackStats::DrainListCut, RenderRoute::active.DrainWaitsForEOnly(BackStats::DrainListCut));
}

void GpuSplit::NoteEngineSwitch(Tegra::Engines::EngineInterface* engine) {
    // The engine class is what the front's subchannel binds registered (BackStats::engine_registry); one not known is
    // counted as a writer without a range, the conservative reading.
    const auto engine_class = BackStats::engine_registry.Find(engine);
    using VideoCommon::DrawPathStats::EngineClass;
    other_engine_noted = engine_class != EngineClass::Maxwell3D;
    other_engine_class = engine_class;
    other_engine_is_compute = engine_class == EngineClass::Compute;
}

void GpuSplit::NoteComputeEntryClass(u32 method, const u32* words, u32 count) {
    // The table mirrors KeplerCompute's two method paths: keep its constants tied to the engine's registers.
    using Tegra::Engines::KeplerCompute;
    namespace Cls = VideoCommon::ComputeEntryClass;
    static_assert(KEPLER_COMPUTE_REG_INDEX(exec_upload) == Cls::ExecUpload);
    static_assert(KEPLER_COMPUTE_REG_INDEX(data_upload) == Cls::DataUpload);
    static_assert(KEPLER_COMPUTE_REG_INDEX(launch) == Cls::LaunchMethod);
    static_assert(Cls::ReportSemaphoreD < KeplerCompute::Regs::NUM_REGS);
    // The registry (BackStats::engine_registry, filled at the subchannel binds) says the engine is a KeplerCompute; its
    // own mode picks the path the back runs (SetNativeMacroMode runs on this thread at a bind, after the back drained).
    const auto* const compute = static_cast<const KeplerCompute*>(front_engine);
    const Cls::Mode mode = compute->IsNativeMode() ? Cls::Mode::Native : Cls::Mode::Legacy;
    macro_md->NoteComputeEntry(Cls::OfEntry(mode, method, words, count), write_position);
}

void GpuSplit::SwitchEngine(Tegra::Engines::EngineInterface* engine) {
    front_engine = engine;
    if (front_notes || release_notes != nullptr) [[unlikely]] {
        NoteEngineSwitch(engine);
    }
    u64* const entry = Reserve(2);
    entry[0] = static_cast<u64>(Kind::Engine);
    entry[1] = reinterpret_cast<u64>(engine);
    Commit(2);
}

void GpuSplit::MultiMethod(Tegra::Engines::EngineInterface* engine, u32 method, const u32* words,
                           u32 amount, u32 methods_pending, const GPUVAddr* segment,
                           CmdDiag::Observation* observation, size_t word_offset) {
    SelectEngine(engine);
    const u32 noted_method = method; // the whole entry, for the MD what-if's statistics (the loop moves these)
    const u32* const noted_words = words;
    const u32 noted_amount = amount;
    // Runs too long for a quarter of the ring go in pieces, as when a method's data continues
    // in the next GPFIFO entry (see MaxMultiWords).
    while (amount > 0) {
        const u32 piece = (std::min)(amount, MaxMultiWords);
        const size_t head = segment != nullptr ? 3 : 2;
        const size_t size = head + (piece + 1) / 2;
        u64* const entry = Reserve(size);
        entry[0] = static_cast<u64>(Kind::Multi) | (segment != nullptr ? HasSegment : 0) |
                   (u64{method & 0xffff} << 8) | (u64{piece} << 32);
        entry[1] = methods_pending;
        if (segment != nullptr) {
            entry[2] = *segment;
        }
        entry[size - 1] = 0;
        std::memcpy(entry + head, words, size_t{piece} * sizeof(u32));
        if (observation) observation->Ring({reinterpret_cast<const u32*>(entry + head), piece}, word_offset);
        word_offset += piece;
        Commit(size);
        words += piece;
        amount -= piece;
        methods_pending -= piece;
    }
    NoteOtherEngineEntry(noted_method, noted_words, noted_amount);
}

bool GpuSplit::TryCommandCapture(void (*execute)(void*), void* context) {
    struct Call { void (*execute)(void*); void* context; void operator()() const { execute(context); } };
    constexpr size_t payload = (sizeof(Call) + 7) / 8;
    constexpr size_t words = 2 + payload;
    consumed_cache = consumed.load(std::memory_order_acquire);
    const size_t index = write_position & RingMask;
    const size_t padding = index + words > RingWords ? RingWords - index : 0;
    if (write_position + padding + words - consumed_cache > RingWords) return false;
    if (padding) { ring[index] = static_cast<u64>(Kind::Wrap); write_position += padding; }
    auto* entry = &ring[write_position & RingMask];
    entry[0] = static_cast<u64>(Kind::Call) | (u64{payload} << 8);
    entry[1] = reinterpret_cast<u64>(&CallThunk<Call>);
    const Call call{execute, context};
    std::memcpy(entry + 2, &call, sizeof(call));
    Commit(words);
    Publish();
    return true;
}

void GpuSplit::DeferFunction(std::function<void()>&& func) {
    auto* const heap = new std::function<void()>(std::move(func));
    Defer([heap] {
        (*heap)();
        delete heap;
    });
}

size_t GpuSplit::Execute(const u64* entry) {
    const u64 head = entry[0];
    switch (static_cast<Kind>(head & 0xf)) {
    case Kind::Wrap:
        return 0;
    case Kind::Engine:
        back_engine = reinterpret_cast<Tegra::Engines::EngineInterface*>(entry[1]);
        return 2;
    case Kind::Method: {
        const u32 method = static_cast<u32>((head >> 8) & 0xffff);
        const u32 argument = static_cast<u32>(head >> 32);
        auto* const engine = back_engine;
        if ((head & Direct) != 0) {
            // A macro's write: a failure counts until the macro ends (the front sends that).
            ConsumeSinkTimed(engine, *system); // the sink first: its entries come before this write
            const BackStats::MacroWriteScope macro_writes; // D3: applied as a macro's
            // docs/draw-path-plan.md 23 (RR1 item 1): the front marked the write quiet (policy on, method not executable);
            // the mask is asked again here. Then the write is what Maxwell3D::ConsumeSinkImpl does for the same entry. A
            // write that executes nothing cannot set the native failure flags, so leaving ClearNativeFailures out stays as
            // it was for every macro write.
            const bool quiet = VideoCommon::RingShortcuts::RouteQuietMacroWrite(
                (head & Quiet) != 0, engine->execution_mask[method], method,
                static_cast<u32>(Tegra::Engines::Maxwell3D::Regs::NUM_REGS));
            if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held, VideoCommon::BackStatsSelection::Level::Full))
                [[unlikely]] {
                VideoCommon::RingShortcuts::NoteMacroWrite(BackStats::shared.ring_shortcuts, quiet);
            }
            if (quiet) {
                static_cast<Tegra::Engines::Maxwell3D*>(engine)->ApplyQuietMacroWrite(method, argument);
            } else {
                engine->CallMethod(*system, method, argument, true);
            }
        } else if (!engine->execution_mask[method]) {
            engine->method_sink.emplace_back(method, argument);
        } else {
            ConsumeSinkTimed(engine, *system);
            if ((head & HasSegment) != 0) {
                engine->current_dma_segment = entry[1];
            }
            engine->CallMethod(*system, method, argument, (head & IsLast) != 0);
            ClearNativeFailures(engine);
        }
        return (head & HasSegment) != 0 ? 2 : 1;
    }
    case Kind::Multi: {
        const u32 method = static_cast<u32>((head >> 8) & 0xffff);
        const u32 amount = static_cast<u32>(head >> 32);
        const size_t data = (head & HasSegment) != 0 ? 3 : 2;
        auto* const engine = back_engine;
        ConsumeSinkTimed(engine, *system);
        if ((head & HasSegment) != 0) {
            engine->current_dma_segment = entry[2];
        }
        engine->CallMultiMethod(*system, method, reinterpret_cast<const u32*>(entry + data),
                                amount, static_cast<u32>(entry[1]));
        ClearNativeFailures(engine);
        return data + (amount + 1) / 2;
    }
    case Kind::Call: {
        const size_t payload = static_cast<size_t>((head >> 8) & 0xffffff);
        reinterpret_cast<void (*)(const u64*)>(entry[1])(entry + 2);
        return 2 + payload;
    }
    case Kind::MacroEnd:
        ClearNativeFailures(reinterpret_cast<Tegra::Engines::EngineInterface*>(entry[1]));
        return 2;
    case Kind::MacroBlock:
        return ExecuteMacroBlock(entry);
    }
    return 1;
}

size_t GpuSplit::ExecuteMacroBlock(const u64* entry) {
    // P-4 (macro_write_batch; docs/ocarina-walk-design.md 5): a run of 3D macro writes the front marked quiet, each what its
    // own Direct | Quiet entry would be (Execute, Kind::Method). The sink first, once: no entry runs between two pairs, so
    // nothing can add to it (condition (e)). No ClearNativeFailures, as for every macro write (condition (d)).
    auto* const engine = back_engine;
    auto* const maxwell = static_cast<Tegra::Engines::Maxwell3D*>(engine); // only Maxwell3D::FrontWrite sends blocks
    constexpr u32 registers = static_cast<u32>(Tegra::Engines::Maxwell3D::Regs::NUM_REGS);
    const u32 count = MacroWriteBatch::Count(entry[0]);
    const u64* const pairs = entry + 1;
    const bool probes =
        BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held, VideoCommon::BackStatsSelection::Level::Full);
    if (!macro_block_verify) [[likely]] {
        ConsumeSinkTimed(engine, *system);
        const BackStats::MacroWriteScope macro_writes; // D3: applied as a macro's
        const u32 full = maxwell->ApplyQuietMacroWriteBlock(*system, pairs, count);
        if (probes) [[unlikely]] {
            for (u32 i = 0; i < count - full; ++i) {
                VideoCommon::RingShortcuts::NoteMacroWrite(BackStats::shared.ring_shortcuts, true);
            }
            for (u32 i = 0; i < full; ++i) {
                VideoCommon::RingShortcuts::NoteMacroWrite(BackStats::shared.ring_shortcuts, false);
            }
        }
        if (full != 0 && BackStats::Enabled()) [[unlikely]] {
            MacroWriteBatch::NoteBackFull(BackStats::shared.macro_write_batch, full);
        }
        return size_t{1} + count;
    }
    // verify: each pair as its own entry would be (the sink, the scope, the route, the counters), with the block's
    // conditions and the state each pair left checked.
    const auto& dirty = maxwell->dirty;
    u32 index = 0;
    return MacroWriteBatch::ForEachWrite(entry, [&](u32 method, u32 argument) {
        // (e): nothing between two pairs; the sink before the first holds the entries sent before the block.
        const bool sink_empty = engine->method_sink.empty();
        bool same = index++ == 0 || sink_empty;
        ConsumeSinkTimed(engine, *system);
        const BackStats::MacroWriteScope macro_writes;
        const bool quiet =
            VideoCommon::RingShortcuts::RouteQuietMacroWrite(true, engine->execution_mask[method], method, registers);
        if (probes) [[unlikely]] {
            VideoCommon::RingShortcuts::NoteMacroWrite(BackStats::shared.ring_shortcuts, quiet);
        }
        if (quiet) {
            const u32 control = static_cast<u32>(maxwell->shadow_state.shadow_ram_control);
            const u32 shadow_before = maxwell->shadow_state.reg_array[method];
            maxwell->ApplyQuietMacroWrite(method, argument);
            bool flags = true;
            for (const auto& table : dirty.tables) {
                flags = flags && dirty.flags[table[method]];
            }
            same = same && MacroWriteBatch::SameAsQuiet(MacroWriteBatch::ExpectedAfter(control, shadow_before, argument),
                                                        maxwell->regs.reg_array[method],
                                                        maxwell->shadow_state.reg_array[method], flags);
        } else {
            // The front's claim was refused: the block would apply it the same way (CallMethod), but it is counted.
            engine->CallMethod(*system, method, argument, true);
            same = false;
        }
        MacroWriteBatch::NoteVerify(BackStats::shared.macro_write_batch, same);
        if (!same && macro_block_logged < 16) [[unlikely]] {
            ++macro_block_logged; // the first 16 of a split's run; the statistics line counts them all
            LOG_ERROR(HW_GPU,
                      "[MacroWriteBatch] verify: the pair method {:#x} argument {:#x} of a block differs from a quiet "
                      "write (route {}, method sink before it {})",
                      method, argument, quiet ? "quiet" : "refused", sink_empty ? "empty" : "not empty");
        }
    });
}

void GpuSplit::BackLoop(std::stop_token stop_token) {
    if (CmdDiag::enabled.load(std::memory_order_relaxed)) BackLoopImpl<true>(stop_token);
    else BackLoopImpl<false>(stop_token);
}
template<bool Diagnostic>
void GpuSplit::BackLoopImpl(std::stop_token stop_token) {
    Common::SetCurrentThreadName("GPUBack");
    Common::SetCurrentThreadPriority(Common::ThreadPriority::Critical);
    Common::SetCurrentThreadToPerformanceCores();
    GpuThreadPlacement::PinCurrentThread(GpuThreadPlacement::Role::Back);
    system->RegisterHostThread();
    // The methods run here from now on: the render thread's E is this thread, not the front (no bind may come: the
    // channel can stay the same).
    RenderThread::TakeDrawThread();
    // EDEN_LIST_DIAG: this thread uses the rasterizer as the back (3.8.6).
    VideoCommon::ListDiag::MarkThread(VideoCommon::ListDiag::ThreadRole::Back);
    namespace BackStats = VideoCommon::BackStats;
    if constexpr (Diagnostic) {
        if (auto s = CmdDiag::active.load()) CmdDiag::owner_epoch = s->epoch;
    }
    u64 read_position = 0;
    // docs/draw-path-plan.md 27 (the QMD feed): this thread publishes semaphore words (AcquireAnswer::PublishScope), at
    // a position after the entry it runs. Read once: the policy is fixed for the process.
    Tegra::Engines::AcquireAnswer::on_back_thread = true;
    // front_publish: set by the front before this thread started, fixed until it stops.
    const bool idle_hint = publish_mode == RingPublish::Mode::BackIdle;
    const bool publishing = Tegra::Engines::AcquireAnswer::publishing_enabled.load(std::memory_order_relaxed);
    u64 idle_start = BackStats::Enabled() ? BackStats::Stamp() : 0;
    // V10.3 items 5 and 6 (docs/speed-round.md), statistics only: the class of back_engine, looked up in the front's
    // registry of bound engines when an Engine entry changes it.
    VideoCommon::DrawPathStats::EngineClass engine_class = VideoCommon::DrawPathStats::EngineClass::Unknown;
    // V10.7: items 5 and 6 feed the full line of the ring by engine, and run only when it prints (read once, as the
    // selection of the process).
    const bool ring_probes = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine,
                                               VideoCommon::BackStatsSelection::Level::Full);
    // V10.3 item 6: BackStats::TriggeredWork after the last entry, to tell what each entry set off.
    u64 triggered_last = ring_probes ? BackStats::TriggeredWork() : 0;
    while (!stop_token.stop_requested()) {
        u64 available = published.load(std::memory_order_acquire);
        if (available == read_position) {
            // PD2-CARRY (BC1-TRAP-1): the ring ran dry: the carried counter operations E holds leave now, before E spins or
            // sleeps (a no-op without posted draws or without any).
            RenderThread::FlushCarriedOnBack(RenderThread::CarriedFlush::Idle);
            // front_publish=back-idle: the front publishes what it holds once it holds a few words more.
            if (idle_hint) {
                back_idle_at.store(read_position, std::memory_order_relaxed);
            }
            if (idle_start != 0) {
                ++BackStats::draw_thread.back_idle_episodes;
            }
            // The front usually sends more within microseconds: spin briefly before sleeping.
            u64 spin = Common::ThreadBudget::SpinBegin();
            for (u32 spins = 0; spins < 8192 && available == read_position; ++spins) {
                Pause();
                available = published.load(std::memory_order_acquire);
            }
            Common::ThreadBudget::SpinEnd(spin);
            if (available == read_position) {
                // Publish bumps `wake` when it sees back_waiting: read it before the last look
                // at `published`, so a publish in between ends the wait at once.
                publish_notify_stamp.store(0, std::memory_order_relaxed);
                back_waiting.store(true, std::memory_order_seq_cst);
                const u32 seen = wake.load(std::memory_order_seq_cst);
                available = published.load(std::memory_order_seq_cst);
                if (available == read_position && !stop_token.stop_requested()) {
                    const u64 sleep_start = idle_start != 0 ? BackStats::Stamp() : 0;
                    wake.wait(seen, std::memory_order_seq_cst);
                    if (idle_start != 0) {
                        BackStats::draw_thread.back_sleep_ticks += BackStats::Stamp() - sleep_start;
                        ++BackStats::draw_thread.back_slept;
                        if (const u64 stamp = publish_notify_stamp.exchange(0, std::memory_order_relaxed)) {
                            BackStats::draw_thread.back_wake += BackStats::Stamp() - stamp;
                            ++BackStats::draw_thread.back_wake_count;
                        }
                    }
                }
                back_waiting.store(false, std::memory_order_relaxed);
                continue;
            }
        }
        u64 busy_start{};
        if (idle_start != 0) {
            busy_start = BackStats::Stamp();
            BackStats::draw_thread.back_idle += busy_start - idle_start;
            BackStats::draw_thread.back_loop = true;
        }
        u64 last_store = read_position;
        // 3.38: a stamp per ring entry only while the full ring lines print (ring_probes); busy and idle stay basic.
        u64 entry_start = ring_probes ? busy_start : 0;
        while (read_position != available) {
            const size_t index = read_position & RingMask;
            // Statistics: the entry's kind (method, macro write, multi-word method, call, other).
            const u64 head = ring[index];
            // P-4: a block of macro writes counts as a macro write entry.
            const size_t kind = (head & 0xf) == static_cast<u64>(Kind::Method)
                                    ? ((head & Direct) != 0 ? 1 : 0)
                                : (head & 0xf) == static_cast<u64>(Kind::MacroBlock) ? 1
                                : (head & 0xf) == static_cast<u64>(Kind::Multi) ? 2
                                : (head & 0xf) == static_cast<u64>(Kind::Call)  ? 3
                                                                                : 4;
            if constexpr (Diagnostic) CmdDiag::owner_position = read_position;
            if (publishing) {
                Tegra::Engines::AcquireAnswer::back_entry_position = read_position;
            }
            const size_t size = Execute(&ring[index]);
            if (entry_start != 0) {
                const u64 now = BackStats::Stamp();
                BackStats::draw_thread.ring_ticks[kind] += now - entry_start;
                ++BackStats::draw_thread.ring_count[kind];
                if (ring_probes) {
                    if (kind < 3) {
                        BackStats::ring_by_engine.Note(engine_class, kind, now - entry_start);
                    } else if ((head & 0xf) == static_cast<u64>(Kind::Engine)) {
                        engine_class = BackStats::engine_registry.Find(back_engine);
                    }
                    // V10.3 item 6: a 3D single-word entry's time without what it triggered (no stamp of its own).
                    const u64 triggered = BackStats::TriggeredWork();
                    // A block has no method in its head (P-4): its pairs are not costed by method.
                    if (kind < 2 && engine_class == VideoCommon::DrawPathStats::EngineClass::Maxwell3D &&
                        (head & 0xf) == static_cast<u64>(Kind::Method)) {
                        if (triggered >= triggered_last) {
                            BackStats::method_costs.Note(static_cast<u32>((head >> 8) & 0xffff), now - entry_start,
                                                         triggered - triggered_last);
                        } else {
                            BackStats::method_costs.NoteUnmeasured();
                        }
                    }
                    triggered_last = triggered;
                }
                entry_start = now;
            }
            read_position += size != 0 ? size : RingWords - index;
            // Hand ring space back now and then while working through a long batch.
            if (read_position - last_store >= 4096 && read_position != available) {
                StoreConsumed(read_position);
                last_store = read_position;
            }
        }
        StoreConsumed(read_position);
        if (busy_start != 0) {
            idle_start = BackStats::Stamp();
            BackStats::draw_thread.back_busy += idle_start - busy_start;
        }
    }
}

} // namespace VideoCommon

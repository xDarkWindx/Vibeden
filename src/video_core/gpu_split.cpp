// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdlib>
#include <thread>
#include <utility>

#ifdef _MSC_VER
#include <intrin.h>
#endif

#include "common/log_budget.h"
#include "common/logging.h"
#include "common/settings.h"
#include "common/thread.h"
#include "common/thread_budget.h"
#include "core/core.h"
#include "core/policy_registry.h"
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
#include "video_core/session_lifecycle.h"

namespace VideoCommon {

namespace {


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

// Experiment EDEN_CONSUMED_EARLY=1 (docs/env-switches.md, docs/critical-path-study.md 10.119; off by default): while the
// front waits for a GPU-written list's cut (WaitListCutSlow), the back hands `consumed` back every 256 words instead of
// every 4096 or when the ring runs dry, so the front wakes near the cut instead of after everything it published.
bool ConsumedEarly() {
    static const bool on = [] {
        const char* const value = std::getenv("EDEN_CONSUMED_EARLY");
        const bool enabled = value != nullptr && value[0] == '1';
        if (enabled) {
            LOG_INFO(HW_GPU, "[Experiment] EDEN_CONSUMED_EARLY=1: the back hands consumed back every 256 words while "
                             "the front waits for a list cut");
        }
        return enabled;
    }();
    return on;
}

/// EDEN_GPU_SPLIT: '0' off, '1' engine methods on the back, '2' (default) macros on the front too.
char SplitMode() {
    static const char mode = [] {
        const char* value = std::getenv("EDEN_GPU_SPLIT");
        return value != nullptr && value[0] != '\0' ? value[0] : '2';
    }();
    return mode;
}

/// Out-of-line slow path when method_sink is non-empty so the common empty() check always inlines.
void ConsumeSinkSlow(Tegra::Engines::EngineInterface* engine, Core::System& system) {
    // docs/back-thread-split-plan.md 3.38: only the full ring lines read the method sink's time.
    const VideoCommon::BackStats::ScopedTime sink_time{VideoCommon::BackStats::draw_thread.sink_ticks,
                                                       VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine, VideoCommon::BackStatsSelection::Level::Full)};
    engine->ConsumeSink(system);
}

/// Engine::ConsumeSink (the methods queued while not executable), timed with the stats on.
#if defined(_MSC_VER)
__forceinline
#else
inline __attribute__((always_inline))
#endif
void ConsumeSinkTimed(Tegra::Engines::EngineInterface* engine, Core::System& system) {
    if (!engine->method_sink.empty()) [[unlikely]] {
        ConsumeSinkSlow(engine, system);
    }
}

inline void ClearNativeFailuresFast(Tegra::Engines::EngineInterface* engine) noexcept {
    // Only store when a flag is actually set so hot ring entries avoid dirtying cache lines.
    for (bool* const flag : engine->native_failure_flags) {
        if (flag != nullptr && *flag) [[unlikely]] {
            *flag = false;
        }
    }
}

} // Anonymous namespace

GpuSplit GpuSplit::instance;

void GpuSplit::ClearNativeFailures(Tegra::Engines::EngineInterface* engine) {
    ClearNativeFailuresFast(engine);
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
    // front_publish (ring_publish.h; back-idle since E1-B): set at each start; the back has not waited anywhere yet.
    publish_mode = RingPublish::Mode::BackIdle;
    SetPublishEvery(PublishEvery);
    back_idle_at.store(RingPublish::NotIdle, std::memory_order_relaxed);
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
        // SL-4 (docs/critical-path-study.md 8.6): the front also notes 3D reports, copy semaphores and PCAS-launched QMD
        // releases (front_release_notes=all, always since E1-B).
        all_release_notes = true;
    }
    // docs/critical-path-study.md 10.129 N1: the policy's values are the render thread's.
    static_assert(static_cast<int>(Core::Policy::ListCutRenderWait::All) ==
                  static_cast<int>(RenderThread::CutRenderWait::All));
    static_assert(static_cast<int>(Core::Policy::ListCutRenderWait::Mark) ==
                  static_cast<int>(RenderThread::CutRenderWait::Mark));
    static_assert(static_cast<int>(Core::Policy::ListCutRenderWait::Verify) ==
                  static_cast<int>(RenderThread::CutRenderWait::Verify));
    cut_render_wait = static_cast<RenderThread::CutRenderWait>(Core::Policy::Session().list_cut_render_wait);
    if (cut_render_wait != RenderThread::CutRenderWait::All) {
        const bool render_on = Core::Policy::Session().render_thread == Core::Policy::RenderThread::On;
        LOG_INFO(HW_GPU,
                 "[ListCutRenderWait] list_cut_render_wait={}: a list cut waits for the render thread only up to its last "
                 "packet that writes guest memory{} (docs/critical-path-study.md 10.129 N1){}",
                 RenderThread::CutRenderWaitName(cut_render_wait),
                 cut_render_wait == RenderThread::CutRenderWait::Verify
                     ? ", then for everything as before, the entry's words compared around that wait"
                     : "",
                 render_on ? "" : "; inactive: render_thread is not on, there is no render thread to wait for");
    }
    // docs/critical-path-study.md 10.129 N2: the policy's values are the cut's; positions begin again with the ring.
    static_assert(static_cast<int>(Core::Policy::ListCutTarget::Sync) == static_cast<int>(RenderThread::CutTarget::Sync));
    static_assert(static_cast<int>(Core::Policy::ListCutTarget::Writer) ==
                  static_cast<int>(RenderThread::CutTarget::Writer));
    static_assert(static_cast<int>(Core::Policy::ListCutTarget::Verify) ==
                  static_cast<int>(RenderThread::CutTarget::Verify));
    cut_target_mode = static_cast<RenderThread::CutTarget>(Core::Policy::Session().list_cut_target);
    note_writers = cut_target_mode != RenderThread::CutTarget::Sync;
    front_engine_other = true;
    last_writer_position = 0;
    cut_writer_target = 0;
    if (note_writers) {
        LOG_INFO(HW_GPU,
                 "[ListCutTarget] list_cut_target={}: a list cut waits for the back only up to the last entry that may "
                 "write guest memory through the GPU{} (docs/critical-path-study.md 10.129 N2)",
                 RenderThread::CutTargetName(cut_target_mode),
                 cut_target_mode == RenderThread::CutTarget::Verify
                     ? ", verified: the wait stays sync's, the entry classified at both targets"
                     : "");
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
    if (session_end) {
        // E1-B3 (docs/critical-path-study.md 10.7.2, phase 2): the words the front wrote and the back did not run are
        // dropped with the ring below; counted for the session's [SessionLifecycle] line. A Stop that is not the session's
        // end drains first, so nothing is left.
        SessionLifecycle::Current().NoteDiscards(SessionDiscard::Ring,
                                                 write_position - consumed.load(std::memory_order_acquire));
    }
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
    batch_open = false;
    batch_count = 0;
    run_open = false;
    run_count = 0;
    write_position = 0;
    published_local = 0;
    consumed_cache = 0;
    cut_target = 0;
    last_writer_position = 0; // N2: positions begin again with the next ring
    cut_writer_target = 0;
    note_writers = false;
    front_engine_other = true;
    front_engine_is_dma = false;
    last_dma_write_pos = 0;
    dma_unranged_write_pos = 0;
    dma_write_range_seq = 0;
    dma_write_ranges.fill(ExternalQmdRange{});
    front_engine_is_external_qmd_writer = false;
    last_external_qmd_writer_pos = 0;
    last_external_qmd_writer_src = 0;
    external_qmd_range_seq = 0;
    external_qmd_ranges.fill(ExternalQmdRange{});
    ++list_cut_epoch; // 15.59: as cut_target, but never back to a value a snapshot was taken at
    SetPublishEvery(PublishEvery);
    back_idle_at.store(RingPublish::NotIdle, std::memory_order_relaxed);
    front_engine = nullptr;
    back_engine = nullptr;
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
    const bool use_mwaitx = spin_limit >= 256 && Common::SpinMwaitxEnabled();
    const u32 effective_limit = use_mwaitx ? (64u + (spin_limit >> 7)) : spin_limit;
    for (u32 spins = 0;; ++spins) {
        consumed_cache = consumed.load(std::memory_order_acquire);
        if (done()) {
            Common::ThreadBudget::SpinEnd(spin);
            return;
        }
        if (spins < effective_limit) {
            if (spins == 0) {
                spin = Common::ThreadBudget::SpinBegin();
            }
            if (use_mwaitx && spins >= 64) {
                (void)Common::MonitorWaitU64Change(consumed, consumed_cache, 12000u);
            } else {
                Pause();
            }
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
    ClosePending();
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
    ClosePending();
    consumed_cache = consumed.load(std::memory_order_acquire);
    bool waited = false;
    if (consumed_cache != write_position) {
        WaitForPosition(write_position, site);
        SetPublishEvery(8);
        waited = true;
    }
    // docs/draw-path-plan.md 29.4 (PD-2 E4e, render_thread=on): the back done is not the draws done; the render thread
    // plays what the back posted before the front relies on a drained back (a no-op without posted draws).
    if (RenderThread::WaitForRenderAtDrain()) {
        waited = true;
    }
    // PD2-E4-B8: E consumed everything sent and R played every posted packet; the front may use the scheduler safely
    // until it commits or publishes more work (or the split starts/stops).
    RenderThread::EnterFrontDrain();
    return waited;
}

bool GpuSplit::WaitUntil(u64 position, u32 site) {
    if (!active) {
        return false;
    }
    ClosePending();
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
    if (RenderThread::WaitForRenderAtDrain()) {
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

void GpuSplit::WaitListCutSlow(EntryDigest digest, void* digest_context, EntryDigest classify) {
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
    // costs time. EDEN_CONSUMED_EARLY: steps of 256 while this flag is up (a hint: the wait itself is unchanged).
    const bool early = ConsumedEarly();
    if (early) {
        front_wants_cut.store(true, std::memory_order_relaxed);
    }
    // docs/critical-path-study.md 10.129 N2, list_cut_target=verify: the entry classified where writer would read it (the
    // back past the writer's target), then the wait of sync once, and the entry classified again (CompareCutClass). Only
    // a cut whose back stood between the two targets can differ; the others are not counted.
    bool target_candidate = false;
    bool target_covered = false;
    u64 class_at_writer = 0;
    if (cut_target_mode == RenderThread::CutTarget::Verify) [[unlikely]] {
        WaitForBack(16384, front_waiting_drain, [&] { return consumed_cache >= cut_writer_target; });
        target_candidate = consumed_cache < cut_target;
        target_covered = target_candidate && classify != nullptr && classify(digest_context, &class_at_writer);
    }
    WaitForBack(16384, front_waiting_drain, [&] { return consumed_cache >= cut_target; });
    if (target_candidate) [[unlikely]] {
        CompareCutClass(classify, digest_context, target_covered, class_at_writer);
    }
    if (early) {
        front_wants_cut.store(false, std::memory_order_relaxed);
    }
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
    if (cut_render_wait == RenderThread::CutRenderWait::All) {
        (void)RenderThread::WaitForRenderAtDrain();
        return;
    }
    // docs/critical-path-study.md 10.129 N1 (list_cut_render_wait): R only up to the guest write mark, which the hook
    // reads now, after `consumed` reached the cut. The drain request of the wait above (front_waiting_drain, up while
    // the front sleeps) is unchanged; the hook asks for E's carried operations only while they hold the mark.
    RenderThread::CutRequest request{cut_render_wait};
    (void)RenderThread::WaitForRenderAtCut(request);
    auto& counters = RenderThread::cut_counters;
    counters.cuts.fetch_add(1, std::memory_order_relaxed);
    if (request.behind) {
        counters.behind.fetch_add(1, std::memory_order_relaxed);
    }
    if (cut_render_wait != RenderThread::CutRenderWait::Verify) {
        return;
    }
    // verify: the entry's words after the mark's wait, the full wait once (its effect, as all), the words again. Only a
    // cut that left R behind can differ; one whose words cannot be read is counted as not compared.
    u64 before = 0;
    const bool covered = request.behind && digest != nullptr && digest(digest_context, &before);
    [[maybe_unused]] const bool full_waited = RenderThread::WaitForRenderAtDrain();
    if (!request.behind) {
        return;
    }
    u64 after = 0;
    if (!covered || !digest(digest_context, &after)) {
        counters.uncovered.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    counters.compared.fetch_add(1, std::memory_order_relaxed);
    if (after != before) {
        counters.disagree.fetch_add(1, std::memory_order_relaxed);
        static Common::LogBudget budget{16};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(HW_GPU,
                      "[ListCutRenderWait] verify: the words of the entry after a list cut changed while the render "
                      "thread played past the guest write mark (mark would have read them early); {} in this session",
                      note.total);
        }
    }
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
    ClosePending();
    front_engine = engine;
    front_engine_is_dma = engine != nullptr && engine->engine_type == Tegra::Engines::EngineTypes::MaxwellDMA;
    front_engine_is_external_qmd_writer =
        engine == nullptr || (engine->engine_type != Tegra::Engines::EngineTypes::Maxwell3D &&
                              engine->engine_type != Tegra::Engines::EngineTypes::KeplerCompute &&
                              engine->engine_type != Tegra::Engines::EngineTypes::MaxwellDMA &&
                              engine->engine_type != Tegra::Engines::EngineTypes::Fermi2D &&
                              engine->engine_type != Tegra::Engines::EngineTypes::KeplerMemory);
    if (front_notes || release_notes != nullptr) [[unlikely]] {
        NoteEngineSwitch(engine);
    }
    if (note_writers) [[unlikely]] {
        // docs/critical-path-study.md 10.129 N2: by the engine's own type, not by the statistics' registry (it is filled
        // only with the engine statistics or the macro memory reads mechanism on), and not by a dynamic_cast: the build
        // has no RTTI, and the cast threw std::__non_rtti_object in the FE (10.174 item 4). No engine counts as another.
        front_engine_other = engine == nullptr || engine->engine_type != Tegra::Engines::EngineTypes::Maxwell3D;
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
    NoteCutWriter(RenderThread::CutRingEntry::Multi, engine, noted_method);
}

void GpuSplit::NoteCutWriterSlow(RenderThread::CutRingEntry kind, const Tegra::Engines::EngineInterface* engine,
                                 u32 method) {
    const bool executable =
        engine != nullptr && method < engine->execution_mask.size() && engine->execution_mask[method];
    if (RenderThread::CutWriterEntry(kind, front_engine_other, executable)) {
        last_writer_position = write_position;
    }
}

u64 GpuSplit::NoteCutTargets() {
    const bool verify = cut_target_mode == RenderThread::CutTarget::Verify;
    if (verify) {
        cut_writer_target = RenderThread::PlanCutTarget(RenderThread::CutTarget::Writer, cut_writer_target,
                                                        write_position, last_writer_position);
    }
    const u64 target = RenderThread::PlanCutTarget(cut_target_mode, cut_target, write_position, last_writer_position);
    auto& counters = RenderThread::cut_target_counters;
    counters.cuts.fetch_add(1, std::memory_order_relaxed);
    if ((verify ? cut_writer_target : target) < write_position) {
        counters.shortened.fetch_add(1, std::memory_order_relaxed);
    }
    return target;
}

void GpuSplit::CompareCutClass(EntryDigest classify, void* context, bool covered, u64 before) {
    auto& counters = RenderThread::cut_target_counters;
    u64 after = 0;
    if (!covered || !classify(context, &after)) {
        counters.uncovered.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    counters.compared.fetch_add(1, std::memory_order_relaxed);
    if (after != before) {
        counters.disagree.fetch_add(1, std::memory_order_relaxed);
        static Common::LogBudget budget{16};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(HW_GPU,
                      "[ListCutTarget] verify: the entry after a list cut is classified differently once the back ran "
                      "past the last writer (writer would have read it as {:#x}, sync reads it as {:#x}); {} in this "
                      "session",
                      before, after, note.total);
        }
    }
}

bool GpuSplit::TryCommandCapture(void (*execute)(void*), void* context) {
    ClosePending();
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
    NoteCutWriter(RenderThread::CutRingEntry::Call, nullptr, 0);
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

bool GpuSplit::BatchWrite(Tegra::Engines::EngineInterface* engine, u32 method, u32 argument, bool direct) {
    if (!engine->macro_writes_may_sink || method >= engine->execution_mask.size() || engine->execution_mask[method]) {
        return false;
    }
    if (direct && method >= Tegra::Engines::Maxwell3D::Regs::NUM_REGS) {
        return false;
    }
    SelectEngine(engine);
    if (batch_open && (batch_direct != direct || batch_engine != engine)) {
        CloseBatch();
    }
    if (!batch_open) {
        batch_entry = Reserve(1 + MaxBatch);
        batch_open = true;
        batch_direct = direct;
        batch_count = 0;
        batch_engine = engine;
    }
    batch_entry[1 + batch_count] = (u64{method & 0xffff} << 32) | argument;
    if (++batch_count == MaxBatch) {
        CloseBatch();
    }
    return true;
}

bool GpuSplit::RunWrite(Tegra::Engines::EngineInterface* engine, u32 method, u32 argument) {
    if (method != engine->inline_run_method) {
        return false;
    }
    SelectEngine(engine);
    if (run_open && (run_method != method || run_engine != engine)) {
        CloseRun();
    }
    if (!run_open) {
        run_entry = Reserve(1 + (MaxRun + 1) / 2);
        run_open = true;
        run_count = 0;
        run_method = method;
        run_engine = engine;
    }
    std::memcpy(reinterpret_cast<u8*>(run_entry + 1) + size_t{run_count} * sizeof(u32), &argument, sizeof(u32));
    if (++run_count == MaxRun) {
        CloseRun();
    }
    return true;
}

bool GpuSplit::HoldMacroWord(Tegra::Engines::EngineInterface* engine, u32 method, u64 next_head) {
    namespace IR = VideoCommon::InlineUploadRuns;
    const IR::NextEntry next{.published = true,
                             .method = (next_head & 0xf) == static_cast<u64>(Kind::Method),
                             .direct = (next_head & Direct) != 0,
                             .quiet = (next_head & Quiet) != 0,
                             .index = static_cast<u32>((next_head >> 8) & 0xffff)};
    if (!IR::NextContinues(method, next)) {
        return false;
    }
    const IR::Hold hold = engine->HoldMacroWord(method);
    if (hold != IR::Hold::NotPort &&
        BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
        BackStats::Add(hold == IR::Hold::Hold ? BackStats::shared.inline_upload_runs.held
                                              : BackStats::shared.inline_upload_runs.page_or_end,
                       1);
    }
    return hold == IR::Hold::Hold;
}

size_t GpuSplit::ExecuteSlow(const u64* entry, u64 head) {
    switch (static_cast<Kind>(head & 0xf)) {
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
        ClearNativeFailuresFast(engine);
        return data + (amount + 1) / 2;
    }
    case Kind::Call: {
        const size_t payload = static_cast<size_t>((head >> 8) & 0xffffff);
        reinterpret_cast<void (*)(const u64*)>(entry[1])(entry + 2);
        return 2 + payload;
    }
    case Kind::Run: {
        const u32 method = static_cast<u32>((head >> 8) & 0xffff);
        const u32 count = static_cast<u32>(head >> 32);
        auto* const engine = back_engine;
        ConsumeSinkTimed(engine, *system);
        const BackStats::MacroWriteScope macro_writes;
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held, VideoCommon::BackStatsSelection::Level::Full))
            [[unlikely]] {
            VideoCommon::RingShortcuts::NoteMacroWrite(BackStats::shared.ring_shortcuts, false, count);
        }
        engine->CallMacroRun(*system, method, reinterpret_cast<const u32*>(entry + 1), count);
        return 1 + (count + 1) / 2;
    }
    default:
        return 1;
    }
}

#if defined(_MSC_VER)
__forceinline
#else
inline __attribute__((always_inline))
#endif
size_t GpuSplit::Execute(const u64* entry, const u64* next, bool held_full, bool engine_full) {
    const u64 head = entry[0];
    switch (static_cast<Kind>(head & 0xf)) {
    case Kind::Method: {
        const u32 method = static_cast<u32>((head >> 8) & 0xffff);
        const u32 argument = static_cast<u32>(head >> 32);
        auto* const engine = back_engine;
        if ((head & Direct) != 0) {
            // A macro's write: a failure counts until the macro ends (the front sends that).
            ConsumeSinkTimed(engine, *system); // the sink first: its entries come before this write
            const bool quiet = VideoCommon::RingShortcuts::RouteQuietMacroWrite(
                (head & Quiet) != 0, engine->execution_mask[method], method,
                static_cast<u32>(Tegra::Engines::Maxwell3D::Regs::NUM_REGS));
            if (held_full) [[unlikely]] {
                VideoCommon::RingShortcuts::NoteMacroWrite(BackStats::shared.ring_shortcuts, quiet);
            }
            const auto run_direct = [&]() {
                if (quiet) {
                    static_cast<Tegra::Engines::Maxwell3D*>(engine)->ApplyQuietMacroWrite(method, argument);
                } else {
                    // Inline 1-instruction NextContinues check: avoids out-of-line HoldMacroWord + virtual call
                    // on consecutive different methods (millions/sec).
                    static constexpr u64 kSameNonQuietDirectMask = u64{0xFFFF0FULL} | Direct | Quiet;
                    if (next != nullptr && ((*next ^ head) & kSameNonQuietDirectMask) == 0 &&
                        HoldMacroWord(engine, method, *next)) [[unlikely]] {
                        upload_word_held = true;
                        engine->CallMethod(*system, method, argument, false);
                    } else {
                        engine->CallMethod(*system, method, argument, true);
                    }
                }
            };
            if (engine_full) [[unlikely]] {
                const BackStats::MacroWriteScope macro_writes; // D3: applied as a macro's
                run_direct();
            } else {
                run_direct();
            }
        } else if (!engine->execution_mask[method]) {
            engine->method_sink.emplace_back(method, argument);
        } else {
            ConsumeSinkTimed(engine, *system);
            if ((head & HasSegment) != 0) {
                engine->current_dma_segment = entry[1];
            }
            engine->CallMethod(*system, method, argument, (head & IsLast) != 0);
            ClearNativeFailuresFast(engine);
        }
        return (head & HasSegment) != 0 ? 2 : 1;
    }
    case Kind::Regs: {
        const u32 count = static_cast<u32>((head >> 8) & 0xffffff);
        auto* const engine = back_engine;
        if ((head & Direct) != 0) {
            ConsumeSinkTimed(engine, *system);
            if (held_full) [[unlikely]] {
                VideoCommon::RingShortcuts::NoteMacroWrite(BackStats::shared.ring_shortcuts, true, count);
            }
            if (engine_full) [[unlikely]] {
                const BackStats::MacroWriteScope macro_writes;
                static_cast<Tegra::Engines::Maxwell3D*>(engine)->ApplyQuietMacroWrites(
                    std::span<const u64>{entry + 1, count});
            } else {
                static_cast<Tegra::Engines::Maxwell3D*>(engine)->ApplyQuietMacroWrites(
                    std::span<const u64>{entry + 1, count});
            }
        } else {
            auto& sink = engine->method_sink;
            if (sink.capacity() < sink.size() + count) [[unlikely]] {
                sink.reserve(sink.size() + count);
            }
            for (u32 i = 1; i <= count; ++i) {
                const u64 write = entry[i];
                sink.emplace_back(static_cast<u32>(write >> 32), static_cast<u32>(write));
            }
        }
        return 1 + count;
    }
    case Kind::MacroEnd:
        ClearNativeFailuresFast(reinterpret_cast<Tegra::Engines::EngineInterface*>(entry[1]));
        return 2;
    case Kind::Engine:
        back_engine = reinterpret_cast<Tegra::Engines::EngineInterface*>(entry[1]);
        return 2;
    case Kind::Wrap:
        return 0;
    default:
        return ExecuteSlow(entry, head);
    }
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
    const bool held_full = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held,
                                             VideoCommon::BackStatsSelection::Level::Full);
    // V10.3 item 6: BackStats::TriggeredWork after the last entry, to tell what each entry set off.
    u64 triggered_last = ring_probes ? BackStats::TriggeredWork() : 0;
    // docs/draw-path-plan.md 32.199 (inline_upload_runs=run, always since E1-B): Execute sees the next published word, so a
    // macro's upload word that the next entry continues is held.
    const bool upload_runs = true;
    const bool consumed_early = ConsumedEarly(); // EDEN_CONSUMED_EARLY (experiment)
    LOG_INFO(HW_GPU, "[InlineUploadRuns] a compute macro's upload words that follow each other in the ring are written as "
                     "one inline upload per 4 KiB page (docs/draw-path-plan.md 32.199)");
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
            // The front usually sends more within microseconds: spin briefly then low-power MWAITX before OS sleep.
            u64 spin = Common::ThreadBudget::SpinBegin();
            const bool use_mwaitx = Common::SpinMwaitxEnabled();
            const u32 spin_limit = use_mwaitx ? (64u + (8192u >> 7)) : 8192u;
            for (u32 spins = 0; spins < spin_limit && available == read_position; ++spins) {
                if (use_mwaitx && spins >= 64) {
                    (void)Common::MonitorWaitU64Change(published, read_position, 12000u);
                } else {
                    Pause();
                }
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
        const u64 store_step = consumed_early ? ConsumedEarlyStep : 4096;
        const u64* const ring_ptr = ring.get();
        // Fast inline dispatch loop for the common non-diagnostic, non-full-probe path: avoids per-entry
        // Execute() call overhead, entry_start checks, and ConsumeSinkTimed() calls on quiet/sink-empty writes.
        if constexpr (!Diagnostic) {
            if (!held_full && !ring_probes) [[likely]] {
                while (read_position != available) {
                    const size_t index = read_position & RingMask;
                    const u64 head = ring_ptr[index];
                    if (publishing) [[likely]] {
                        Tegra::Engines::AcquireAnswer::back_entry_position = read_position;
                    }
                    const Kind kind = static_cast<Kind>(head & 0xf);
                    bool word_held = false;
                    size_t size = 0;
                    if (kind == Kind::Method) [[likely]] {
                        const u32 method = static_cast<u32>((head >> 8) & 0xffff);
                        const u32 argument = static_cast<u32>(head >> 32);
                        auto* const engine = back_engine;
                        if ((head & Direct) != 0) {
                            if (!engine->method_sink.empty()) [[unlikely]] {
                                engine->ConsumeSink(*system);
                            }
                            if (VideoCommon::RingShortcuts::RouteQuietMacroWrite(
                                    (head & Quiet) != 0, engine->execution_mask[method], method,
                                    static_cast<u32>(Tegra::Engines::Maxwell3D::Regs::NUM_REGS))) [[likely]] {
                                static_cast<Tegra::Engines::Maxwell3D*>(engine)->ApplyQuietMacroWrite(method, argument);
                                size = (head & HasSegment) != 0 ? 2 : 1;
                            } else {
                                static constexpr u64 kSameNonQuietDirectMask = u64{0xFFFF0FULL} | Direct | Quiet;
                                const u64* const next =
                                    upload_runs && read_position + 1 != available
                                        ? &ring_ptr[(read_position + 1) & RingMask]
                                        : nullptr;
                                if (next != nullptr && ((*next ^ head) & kSameNonQuietDirectMask) == 0 &&
                                    HoldMacroWord(engine, method, *next)) [[unlikely]] {
                                    word_held = true;
                                    engine->CallMethod(*system, method, argument, false);
                                } else {
                                    engine->CallMethod(*system, method, argument, true);
                                }
                                size = (head & HasSegment) != 0 ? 2 : 1;
                            }
                        } else if (!engine->execution_mask[method]) {
                            engine->method_sink.emplace_back(method, argument);
                            size = (head & HasSegment) != 0 ? 2 : 1;
                        } else {
                            if (!engine->method_sink.empty()) [[unlikely]] {
                                engine->ConsumeSink(*system);
                            }
                            if ((head & HasSegment) != 0) [[unlikely]] {
                                engine->current_dma_segment = ring_ptr[index + 1];
                            }
                            engine->CallMethod(*system, method, argument, (head & IsLast) != 0);
                            ClearNativeFailuresFast(engine);
                            size = (head & HasSegment) != 0 ? 2 : 1;
                        }
                    } else if (kind == Kind::Regs) {
                        const u32 count = static_cast<u32>((head >> 8) & 0xffffff);
                        auto* const engine = back_engine;
                        if ((head & Direct) != 0) {
                            if (!engine->method_sink.empty()) [[unlikely]] {
                                engine->ConsumeSink(*system);
                            }
                            static_cast<Tegra::Engines::Maxwell3D*>(engine)->ApplyQuietMacroWrites(
                                std::span<const u64>{&ring_ptr[index] + 1, count});
                        } else {
                            auto& sink = engine->method_sink;
                            if (sink.capacity() < sink.size() + count) [[unlikely]] {
                                sink.reserve(sink.size() + count);
                            }
                            const u64* const p = &ring_ptr[index];
                            for (u32 i = 1; i <= count; ++i) {
                                const u64 write = p[i];
                                sink.emplace_back(static_cast<u32>(write >> 32), static_cast<u32>(write));
                            }
                        }
                        size = 1 + count;
                    } else if (kind == Kind::MacroEnd) {
                        ClearNativeFailuresFast(reinterpret_cast<Tegra::Engines::EngineInterface*>(ring_ptr[index + 1]));
                        size = 2;
                    } else if (kind == Kind::Engine) {
                        back_engine = reinterpret_cast<Tegra::Engines::EngineInterface*>(ring_ptr[index + 1]);
                        size = 2;
                    } else if (kind == Kind::Wrap) {
                        size = 0;
                    } else {
                        size = ExecuteSlow(&ring_ptr[index], head);
                    }
                    read_position += size != 0 ? size : RingWords - index;
                    const u64 run = read_position - last_store;
                    if (run >= store_step && read_position != available && !word_held &&
                        (run >= 4096 || (consumed_early && front_wants_cut.load(std::memory_order_relaxed)))) [[unlikely]] {
                        StoreConsumed(read_position);
                        last_store = read_position;
                    }
                }
                StoreConsumed(read_position);
                if (busy_start != 0) {
                    idle_start = BackStats::Stamp();
                    BackStats::draw_thread.back_busy += idle_start - busy_start;
                }
                continue;
            }
        }
        // 3.38: a stamp per ring entry only while the full ring lines print (ring_probes); busy and idle stay basic.
        u64 entry_start = ring_probes ? busy_start : 0;
        while (read_position != available) {
            const size_t index = read_position & RingMask;
            const u64 head = ring_ptr[index];
            if constexpr (Diagnostic) CmdDiag::owner_position = read_position;
            if (publishing) {
                Tegra::Engines::AcquireAnswer::back_entry_position = read_position;
            }
            // inline_upload_runs=run: the next entry's first word, when published (a one-word entry's next one).
            const u64* const next =
                upload_runs && read_position + 1 != available ? &ring_ptr[(read_position + 1) & RingMask] : nullptr;
            const size_t size = Execute(&ring_ptr[index], next, held_full, ring_probes);
            bool word_held = false;
            if (upload_word_held) [[unlikely]] {
                word_held = true;
                upload_word_held = false;
            }
            if (entry_start != 0) [[unlikely]] {
                // Statistics: the entry's kind (method, macro write, multi-word method, call, other).
                const size_t kind = (head & 0xf) == static_cast<u64>(Kind::Method)
                                        ? ((head & Direct) != 0 ? 1 : 0)
                                    : (head & 0xf) == static_cast<u64>(Kind::Run)   ? 1
                                    : (head & 0xf) == static_cast<u64>(Kind::Multi) ? 2
                                    : (head & 0xf) == static_cast<u64>(Kind::Call)  ? 3
                                                                                    : 4;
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
                    if (kind < 2 && engine_class == VideoCommon::DrawPathStats::EngineClass::Maxwell3D) {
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
            // Not between a held upload word and the entry that writes it (inline_upload_runs=run): the front reads the
            // position as "the back ran these entries", the word's write included.
            const u64 run = read_position - last_store;
            if (run >= store_step && read_position != available && !word_held &&
                (run >= 4096 || (consumed_early && front_wants_cut.load(std::memory_order_relaxed)))) [[unlikely]] {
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

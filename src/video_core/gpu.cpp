// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <array>
#include <atomic>
#include <chrono>
#include <algorithm>
#include <cstdlib>
#include <condition_variable>
#include <list>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include "common/assert.h"
#include "common/logging.h"
#include "common/settings.h"
#include "common/settings_enums.h"
#include "common/thread.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/graphics_context.h"
#include "core/gpu_dirty_memory_manager.h"
#include "core/hle/service/nvdrv/nvdata.h"
#include "core/loader/loader.h"
#include "core/perf_stats.h"
#include "core/policy_registry.h"
#include "video_core/back_thread_stats.h"
#include "video_core/buffer_cache/buffer_write_states.h"
#include "video_core/cdma_pusher.h"
#include "video_core/composite_owner.h"
#include "video_core/control/channel_state.h"
#include "video_core/control/scheduler.h"
#include "video_core/dma_pusher.h"
#include "video_core/engines/fermi_2d.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/engines/kepler_memory.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/engines/maxwell_dma.h"
#include "video_core/frame_stats_session.h"
#include "video_core/front_wake.h"
#include "video_core/gpu.h"
#include "video_core/render_thread.h"
#include "video_core/gpu_thread.h"
#include "video_core/gpu_timestamp.h"
#include "video_core/host1x/host1x.h"
#include "video_core/host1x/syncpoint_manager.h"
#include "video_core/list_diag.h"
#include "video_core/memory_manager.h"
#include "video_core/renderer_base.h"
#include "video_core/shader_notify.h"
#include "video_core/sync_requests.h"
#include "video_core/video_core.h"

namespace Tegra {

namespace {
// Startup is the observation boundary: raw values and Settings belong to this game,
// while the registry snapshot remains fixed for the whole process (including later games).
void AnnouncePolicy(const Core::Policy::Snapshot& snapshot) {
    const Core::Policy::StartSettings settings{
        std::string{Settings::CanonicalizeEnum(Settings::values.current_gpu_accuracy)},
        Settings::values.dma_accuracy.Canonicalize(),
        Settings::values.disable_buffer_reorder.GetValue(),
        Settings::values.renderer_backend.Canonicalize(),
    };
    const auto observed = Core::Policy::CollectObserved(Core::Policy::ReadEnvironment);
    for (const auto& line : Core::Policy::Describe(snapshot, observed, settings)) {
        switch (line.level) {
        case Common::Policy::Level::Info:
            LOG_INFO(Core, "{}", line.text);
            break;
        case Common::Policy::Level::Warning:
            LOG_WARNING(Core, "{}", line.text);
            break;
        case Common::Policy::Level::Error:
            LOG_ERROR(Core, "{}", line.text);
            break;
        }
    }
}
} // Anonymous namespace

struct GPU::Impl {
    VideoCommon::CompositeOwner::Tracker composite_owner;

    explicit Impl(Core::System& system_, bool is_async_, bool use_nvdec_)
        : system{system_}
        , gpu_thread{system_}
        , use_nvdec{use_nvdec_}
        , shader_notify()
        , is_async{is_async_}
    {}

    ~Impl() {
        // Session summary of inventory 7.8 step 1 (only when something diverged).
        const u64 off = composite_owner.OffOwnerCount();
        const u64 none = composite_owner.NoOwnerCount();
        if (off != 0 || none != 0) {
            LOG_WARNING(HW_GPU, "Composite ran outside the TickWork thread {} times; before any TickWork {} times",
                        off, none);
        }
        // docs/draw-path-plan.md 32.210: the session's total of sync operations dropped at shutdown (the guest cores
        // are joined by now, so it is final).
        if (const u64 dropped = sync_ops.Abandoned(); dropped != 0) {
            LOG_WARNING(HW_GPU, "[SyncOps] shutdown: {} sync operation(s) dropped without running, {} of them guest "
                                "reads (OnCPURead) that went on with guest memory as it was",
                        dropped, sync_dropped_reads.load(std::memory_order_relaxed));
        }
        // `renderer` is the last member, so it is destroyed first, while channels, shader_notify and the scheduler it
        // points into are alive (docs/draw-path-plan.md 32.209); the shutdown phases stopped and drained its threads.
    }

    std::shared_ptr<Control::ChannelState> CreateChannel(s32 channel_id) {
        auto channel_state = std::make_shared<Tegra::Control::ChannelState>(channel_id);
        channels.emplace(channel_id, channel_state);
        scheduler.DeclareChannel(channel_state);
        return channel_state;
    }

    void BindChannel(s32 channel_id) {
        if (bound_channel != channel_id) {
            auto it = channels.find(channel_id);
            ASSERT(it != channels.end());
            bound_channel = channel_id;
            current_channel = it->second.get();
            renderer->ReadRasterizer()->BindChannel(*current_channel);
        }
    }

    std::shared_ptr<Control::ChannelState> AllocateChannel() {
        return CreateChannel(new_channel_id++);
    }

    void InitChannel(Control::ChannelState& to_init, u64 program_id) {
        to_init.Init(system, program_id);
        to_init.BindRasterizer(renderer->ReadRasterizer());
        renderer->ReadRasterizer()->InitializeChannel(to_init);
        // docs/ocarina-walk-design.md 9.1 (P-1): native_abi is set when the channel's device is opened
        // (nvhost_gpu::OnOpen), before any ioctl that initializes the channel.
        const auto note = timestamp_session.NoteChannel(to_init.native_abi);
        if (note.first_native) {
            const Settings::GpuClock clock = Settings::values.gpu_clock.GetValue();
            if (timestamp_session.PolicyNanoseconds()) {
                LOG_INFO(HW_GPU,
                         "GPU timestamp: native channel, reports in nanoseconds (policy native_gpu_time="
                         "nanoseconds); GPU Clocks={} divides the time since the last present by {}",
                         Settings::values.gpu_clock.Canonicalize(), NativeClockDivisor(clock));
            } else {
                LOG_INFO(HW_GPU,
                         "GPU timestamp: native channel, reports in GPU ticks (policy native_gpu_time="
                         "legacy-ticks); GPU Clocks={} divides them by {}",
                         Settings::values.gpu_clock.Canonicalize(), LegacyClockDivisor(clock));
            }
        }
        if (note.mixed_abis) {
            // Walk-D6: said by the effective mode, so a session with the policy at legacy-ticks is not told it
            // runs on the native clock.
            if (timestamp_session.PolicyNanoseconds()) {
                LOG_WARNING(HW_GPU,
                            "GPU timestamp: this session has native and Switch 1 channels; after the first native "
                            "channel every report of the GPU, a Switch 1 channel's included, is in nanoseconds "
                            "(session rule, docs/ocarina-walk-design.md 9.1)");
            } else {
                LOG_WARNING(HW_GPU,
                            "GPU timestamp: this session has native and Switch 1 channels; with the policy "
                            "native_gpu_time=legacy-ticks every report of the GPU stays in GPU ticks");
            }
        }
    }

    void InitAddressSpace(Tegra::MemoryManager& memory_manager) {
        memory_manager.BindRasterizer(renderer->ReadRasterizer());
    }

    void ReleaseChannel(Control::ChannelState& to_release) {
        UNIMPLEMENTED();
    }

    /// Binds a renderer to the GPU.
    void BindRenderer(std::unique_ptr<VideoCore::RendererBase> renderer_) {
        renderer = std::move(renderer_);
        if (Settings::values.renderer_backend.GetValue() == Settings::RendererBackend::Null &&
            Core::Policy::Session().cpu_write_buffer_notice == Core::Policy::CpuWriteBufferNotice::Self) {
            LOG_INFO(HW_GPU, "[CpuWriteBufferNotice] cpu_write_buffer_notice=self is inactive: Vulkan only; using locked");
        }
        system.Host1x().memory_manager.BindInterface(renderer->ReadRasterizer());
        system.Host1x().gmmu_manager.BindRasterizer(renderer->ReadRasterizer());
    }

    /// Flush all current written commands into the host GPU for execution.
    void FlushCommands() {
        renderer->ReadRasterizer()->FlushCommands();
    }

    void FlushCommandsBatched() {
        renderer->ReadRasterizer()->FlushCommandsBatched();
    }

    /// Synchronizes CPU writes with Host GPU memory.
    void InvalidateGPUCache() {
        // docs/back-thread-split-plan.md 3.38: the full ring line reads this time, the full held lines these counts.
        const VideoCommon::BackStats::ScopedSharedTime list_start{
            VideoCommon::BackStats::shared.list_start, VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine, VideoCommon::BackStatsSelection::Level::Full)};
        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held, VideoCommon::BackStatsSelection::Level::Full)) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.invalidate_total, 1);
        }
        // docs/critical-path-study.md 10.47, 10.50, 10.222, 10.223 and 10.224 (D1-B1): active only when read traps are
        // enabled. While mid-Gather, GatheringApplies() > 0 lets a landing wait via WaitGatheringDone(); once
        // PublishRanges(cached_writes) runs below, the exact ranges stay visible zero-copy to SnapshotApplying until
        // OnCachedWrites finishes. Held to the end, early return included.
        auto apply_guard = Core::SessionDirtyGuardRegistry().BeginGatherApply(read_traps_policy);
        // Collected first and applied as one batch: every region used to lock the texture and
        // buffer caches on its own, and each unlock woke a guest CPU thread waiting for them.
        // Per thread: fences can also apply them (fence_manager.h).
        static thread_local std::vector<std::pair<DAddr, u64>> cached_writes;
        cached_writes.clear();
        std::function<void(PAddr, size_t)> callback_writes([](PAddr address, size_t size) {
            cached_writes.emplace_back(static_cast<DAddr>(address), static_cast<u64>(size));
        });
        // EDEN_LIST_DIAG (parts pop, blk): the same Gather of every manager, in the variant that also
        // takes the lot of each (docs/list-diag-design.md, 3.3); what is applied below is unchanged.
        // The session of this operation is resolved ONCE, here, and every step below is a method of this Op: the operation
        // cannot reach another session if one begins meanwhile (docs/list-diag-design.md 12.1b).
        // BW3 (10.238, 10.240, 10.254 BW3-D1): only when cpu_write_buffer_notice=self is active, observe the
        // published fallback epoch BEFORE GatherGPUDirtyMemory so any fallback up to `bw3_published` is guaranteed
        // gathered and applied by this drain without adding acquire loads or virtual calls in default `locked`.
        const bool bw3_self = VideoCommon::SessionBw3SelfActive();
        const u64 bw3_published =
            bw3_self ? VideoCommon::SessionBw3FallbackPublished().load(std::memory_order_acquire) : 0;
        auto diag_op = VideoCommon::ListDiag::EnterOp();
        const bool diag = diag_op.Notices();
        static thread_local VideoCommon::ListDiag::Impl::Gathered diag_gathered;
        if (diag) {
            diag_op.GatherAll(system.GetGPUDirtyMemoryManager(), diag_gathered);
            for (const auto& range : diag_gathered.pre) {
                cached_writes.emplace_back(static_cast<DAddr>(range.addr), static_cast<u64>(range.size));
            }
        } else {
            system.GatherGPUDirtyMemory(callback_writes);
        }
        if (cached_writes.empty()) {
            if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held, VideoCommon::BackStatsSelection::Level::Full)) {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.invalidate_empty, 1);
            }
            if (diag) {
                diag_op.DrainLog();
            }
            if (bw3_self) {
                renderer->ReadRasterizer()->NoteBw3FallbacksApplied(bw3_published);
            }
            return;
        }
        // Touching and overlapping writes to one 4 KiB page become one range: in the city plaza
        // Fortune's Weave's batches had ~400 ranges that joined to ~38, and each range went through
        // the texture, buffer and shader caches on its own. Joining stays an exact union (the same
        // bytes, copied from guest memory), and within a page, so a range never spans two buffer
        // cache buffers (created on page boundaries). Always on; the diagnostic's session is told so (core.cpp).
        if (cached_writes.size() > 1) {
            std::ranges::sort(cached_writes);
            size_t out = 0;
            for (size_t in = 1; in < cached_writes.size(); ++in) {
                auto& last = cached_writes[out];
                const auto& [address, size] = cached_writes[in];
                const u64 last_end = last.first + last.second;
                if ((address >> 12) == (last.first >> 12) && address <= last_end) {
                    last.second = (std::max)(last_end, address + size) - last.first;
                } else {
                    cached_writes[++out] = cached_writes[in];
                }
            }
            cached_writes.resize(out + 1);
        }
        apply_guard.PublishRanges(cached_writes);
        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held, VideoCommon::BackStatsSelection::Level::Full)) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.invalidate_data, 1);
        }
        if (diag) {
            const std::vector<std::pair<u64, u64>> final_ranges{cached_writes.begin(), cached_writes.end()};
            const auto batch = diag_op.MakeBatch(std::move(diag_gathered), final_ranges);
            diag_op.BeginApply(batch);
            renderer->ReadRasterizer()->OnCachedWrites(cached_writes);
            diag_op.EndApply();
            diag_op.DrainLog();
            if (bw3_self) {
                renderer->ReadRasterizer()->NoteBw3FallbacksApplied(bw3_published);
            }
            return;
        }
        renderer->ReadRasterizer()->OnCachedWrites(cached_writes);
        if (bw3_self) {
            renderer->ReadRasterizer()->NoteBw3FallbacksApplied(bw3_published);
        }
    }

    /// Signal the ending of command list.
    void OnCommandListEnd() {
        renderer->ReadRasterizer()->ReleaseFences(false);
        Settings::UpdateGPUAccuracy();
    }

    /// Request a host GPU memory flush from the CPU.
    template <typename Func>
    [[nodiscard]] u64 RequestSyncOperation(Func&& action) {
        // V3.1 item 2: the flag is set under the lock, with the request already queued (see TickWork).
        return sync_ops.Push(std::forward<Func>(action));
    }

    /// Obtains current flush request fence id.
    [[nodiscard]] u64 CurrentSyncRequestFence() const {
        return sync_ops.CurrentFence();
    }

    /// One serve of the sync requests through the one-at-a-time server (PD2-E4-B2); after shutdown it drops them.
    void ServeSyncRequests() {
        sync_server.ServeUntilEmpty([this] { NoteDroppedSyncRequests(sync_ops.ServeQueued()); },
                                    [this] { return sync_ops.Pending(); });
    }

    /// docs/draw-path-plan.md 32.210: requests dropped because no thread serves them any more (after BeginShutdown).
    /// Never silent: the first drop is logged at once, the total when the GPU goes (~Impl).
    void NoteDroppedSyncRequests(u64 dropped) {
        if (dropped != 0 && !sync_drop_logged.exchange(true, std::memory_order_relaxed)) {
            LOG_WARNING(HW_GPU,
                        "[SyncOps] shutdown: the GPU thread is stopped, so {} sync operation(s) queued after it are "
                        "dropped without running and their threads go on (a guest read gets guest memory as it is, "
                        "which may be older than the GPU's bytes); the total is logged when the GPU goes",
                        dropped);
        }
    }

    void WaitForSyncOperation(const u64 fence) {
        const VideoCommon::BackStats::SyncWaitTimer sync_timer; // GW: by guest core and caller, only with its line
        // docs/draw-path-plan.md 32.210: after BeginShutdown the waiter drops the queue itself (no thread serves it);
        // a wait that passes 2 s says who waits on what, once per wait (the diagnostic of a hang this does not cover).
        sync_ops.Wait(
            fence, [this] { ServeSyncRequests(); },
            [this](u64 wait_fence, u64 current, std::chrono::steady_clock::duration waited) {
                LOG_WARNING(HW_GPU,
                            "[SyncOps] thread '{}' has waited {} ms for sync operation {} (served up to {}, queued up "
                            "to {}; GPU thread stopped: {})",
                            Common::GetCurrentThreadName(),
                            std::chrono::duration_cast<std::chrono::milliseconds>(waited).count(), wait_fence,
                            current, sync_ops.LastFence(), sync_ops.Stopped());
            },
            std::chrono::seconds{2});
    }

    void WaitForIdle() {
        const u64 fence = RequestSyncOperation([] {});
        gpu_thread.TickGPU(is_async);
        WaitForSyncOperation(fence);
    }

    /// Tick pending requests within the GPU.
    void TickWork() {
        // Inventory 7.8: this thread is the owner for the diagnostic. Observation only.
        composite_owner.RecordOwner();
        // docs/speed-round.md V3.1 item 2 (our port of Frizti/Fritchii bc83af56, EXP29 bit 2): TickWork runs for every
        // draw, clear and dispatch, and almost always finds the queue empty; look at the flag before taking the mutex.
        // Why no request is left unserved:
        //  - The flag is true whenever the queue holds a request, as seen under the lock: RequestSyncOperation sets it
        //    under the lock after queueing, and the only clear is below, under the lock, with the queue empty.
        //  - A request whose store this load does not see was queued while this test ran. It is served by the next
        //    TickWork, exactly as a request queued right after the loop below releases the lock is today.
        //  - A caller that queues and then makes this thread tick (TickGPU: the GPU thread's queue, and under the split
        //    the deferral to the back) has its release store ordered before that tick by those queues, so the tick it
        //    asked for sees the flag set (or a later clear, which happens only after that request was served).
        if (!sync_ops.MaybePending()) {
            return;
        }
        // docs/draw-path-plan.md 29.9 (PD2-E4-B2): one thread serves at a time, so that the completions (the fence count)
        // follow the queue's order even when several threads tick; a thread that finds the server busy goes on, and the
        // server looks at the queue again after it lets go, so no request waits for a later tick.
        // Under the lock with the queue empty the flag is cleared (VideoCommon::SyncRequests::ServeQueued).
        ServeSyncRequests();
    }

    [[nodiscard]] u64 GetTicks() const {
        return ReadGpuTimestamp(system.CoreTiming(), timestamp_session.Nanoseconds(),
                                Settings::values.gpu_clock.GetValue(), timestamp_session.PresentNs());
    }

    void RendererFrameEndNotify() {
        timestamp_session.NotePresent(static_cast<u64>(system.CoreTiming().GetGlobalTimeNs().count()));
        system.GetPerfStats().EndGameFrame();
    }

    /// Performs any additional setup necessary in order to begin GPU emulation.
    /// This can be used to launch any necessary threads and register any necessary
    /// core timing events.
    void Start() {
        Settings::UpdateGPUAccuracy();
        // Keep the legacy line byte for byte where compatible, then announce the same registry
        // snapshot. System's managers can freeze it before Log::Initialize (SDL startup).
        if (const Core::HeldWriteGrain& held_write_grain = Core::SessionHeldWriteGrain();
            Core::IsHeldWriteGrainError(held_write_grain)) {
            LOG_ERROR(Core, "{}", Core::DescribeHeldWriteGrain(held_write_grain));
        } else {
            LOG_INFO(Core, "{}", Core::DescribeHeldWriteGrain(held_write_grain));
        }
        AnnouncePolicy(Core::Policy::Session());
        VideoCommon::ListDiag::LogStartup();
        if (VideoCommon::BackStats::Enabled()) {
            frame_stats.Begin();
        }
        gpu_thread.StartThread(*renderer, renderer->Context(), scheduler);
    }

    void BeginShutdown() {
        shutting_down.store(true, std::memory_order::relaxed);
        // docs/draw-path-plan.md 32.210 and E1-B1 (docs/critical-path-study.md 10.7.1): the guest cores still run until
        // Kernel::ShutdownCores joins them, and their waits on a sync operation (OnCPURead, WaitForComposite,
        // WaitForSyncOperation) must return: from here on a request is dropped without running and its waiter goes on.
        // The GPU thread stays alive and keeps consuming command lists (DmaPusher, PushCommand).
        sync_ops.Stop();
        ServeSyncRequests();
        VideoCommon::CmdDiag::Cancel(true);
        WakeFront();
    }

    void StopFrontAndBack() {
        WakeFront();
        // Joins the GPU thread; the end of its loop joins the split's back (GpuSplit::Stop with session_end).
        gpu_thread.NotifyShutdown();
        // What was queued after the GPU thread's last serve is dropped here (its waiters are gone or went on).
        ServeSyncRequests();
    }

    void StopRenderAndFences(u64 program_id, const std::string& title, bool title_known) {
        if (renderer) {
            renderer->StopThreads();
        }
        if (VideoCommon::BackStats::Enabled()) {
            // E1-B2: after the last producers of statistics and pipeline refusals (render thread, pipeline workers).
            frame_stats.End(program_id, title, title_known);
        }
    }

    void DrainWorker() {
        if (renderer) {
            renderer->DrainWorker();
        }
    }

    /// A front waiting with a channel suspended looks at its stop request at once.
    static void WakeFront() {
        if (VideoCommon::FrontWake::enabled.load(std::memory_order_relaxed)) {
            VideoCommon::FrontWake::SessionEvent().Notify(VideoCommon::FrontWake::Origin::Command);
        }
    }

    /// Obtain the CPU Context
    void ObtainContext() {
        if (!cpu_context) {
            cpu_context = renderer->GetRenderWindow().CreateSharedContext();
        }
        cpu_context->MakeCurrent();
    }

    /// Release the CPU Context
    void ReleaseContext() {
        cpu_context->DoneCurrent();
    }

    /// Push GPU command entries to be processed
    void PushGPUEntries(s32 channel, Tegra::CommandList&& entries) {
        gpu_thread.SubmitList(channel, std::move(entries), is_async);
    }

    /// Notify rasterizer that any caches of the specified region should be flushed to Switch memory
    void FlushRegion(DAddr addr, u64 size) {
        gpu_thread.FlushRegion(addr, size, is_async);
    }

    VideoCore::RasterizerDownloadArea OnCPURead(DAddr addr, u64 size) {
        auto raster_area = renderer->ReadRasterizer()->GetFlushArea(addr, size);
        if (raster_area.preemtive) {
            return raster_area;
        }
        raster_area.preemtive = true;
        VideoCommon::BackStats::NoteGuestGpuModifiedRead(); // draw-path-plan 19.1: this read found bytes to flush
        // docs/draw-path-plan.md 32.182 (native_read_back=trap): the flush for a read also takes the GPU writes over the
        // pages read before, and the reading thread's wait is counted.
        const bool read_traps = read_traps_policy;
        namespace BackStats = VideoCommon::BackStats;
        const bool read_stats = read_traps && BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                                VideoCommon::BackStatsSelection::Level::Medium);
        // docs/draw-path-plan.md 32.186: the split of the wait (queue, operation, host GPU, wake), only with the line.
        BackStats::ReadOpStamps stamps{};
        BackStats::ReadOpStamps* const op_stamps = read_stats ? &stamps : nullptr;
        const u64 request = read_stats ? BackStats::Stamp() : 0;
        const DAddr req_start = (std::max)(addr, raster_area.start_address);
        const DAddr req_end = (std::min)(addr + size, raster_area.end_address);
        const u64 req_size = req_end > req_start ? req_end - req_start : 0;
        const u64 area_size = raster_area.end_address - raster_area.start_address;
        // docs/draw-path-plan.md 32.186 step 2 (trap-async): the tick of the read download the operation left in flight,
        // written by the serving thread and read here after the wait (ordered by the sync requests' mutex).
        u64 read_tick = 0;
        // docs/draw-path-plan.md 32.210: false after the wait when the operation was dropped at shutdown.
        bool served = false;
        VideoCore::ReadFlushStatus read_status;
        u64 wait_start = 0;
        u64 op_wait_end = 0;
        for (int attempt = 0; attempt < 2; ++attempt) {
            const bool force_sync = attempt != 0;
            read_tick = 0;
            served = false;
            read_status = {};
            u64* const read_tick_out = &read_tick;
            bool* const served_out = &served;
            auto* const read_status_out = &read_status;
            const auto flush = [this, raster_area, area_size, req_start, req_size, read_traps, force_sync, op_stamps,
                                read_tick_out, served_out, read_status_out]() {
                *served_out = true;
                const u64 op_start = op_stamps != nullptr ? BackStats::Stamp() : 0;
                // Guest writes still held for the caches go in first: the download would otherwise
                // put the GPU's older copy over them (from PokeDinner).
                InvalidateGPUCache();
                if (read_traps) {
                    u64* const outer = BackStats::read_host_ticks;
                    BackStats::read_host_ticks = op_stamps != nullptr ? &op_stamps->host : nullptr;
                    *read_status_out = renderer->ReadRasterizer()->FlushRegionForRead(
                        raster_area.start_address, area_size, req_start, req_size, force_sync);
                    if (read_back_async_policy && !force_sync) {
                        *read_tick_out = renderer->ReadRasterizer()->TakeReadDownloadTick();
                    }
                    BackStats::read_host_ticks = outer;
                } else {
                    renderer->ReadRasterizer()->FlushRegion(raster_area.start_address, area_size);
                }
                if (op_stamps != nullptr) {
                    op_stamps->start = op_start;
                    op_stamps->end = BackStats::Stamp();
                }
            };
            const u64 fence = RequestSyncOperation(flush);
            gpu_thread.TickGPU(is_async);
            if (attempt == 0) {
                wait_start = read_stats ? BackStats::Stamp() : 0;
            }
            {
                const BackStats::SyncReadScope read_scope; // GW: the read path, apart from the other callers
                WaitForSyncOperation(fence);
            }
            op_wait_end = read_stats ? BackStats::Stamp() : 0;
            if (!served) [[unlikely]] {
                // Dropped at shutdown (no thread serves the queue): the read goes on with guest memory as it is. Counted;
                // the first drop and the total are logged (NoteDroppedSyncRequests, ~Impl).
                sync_dropped_reads.fetch_add(1, std::memory_order_relaxed);
                return raster_area;
            }
            if (read_tick != 0) {
                // The GPU side went on: this thread waits for the host GPU and lands the bytes in guest memory.
                const VideoCore::FinishReadResult finish = renderer->ReadRasterizer()->FinishRead(
                    read_tick, raster_area.start_address, area_size, req_start, req_size,
                    read_status.dropped_required_epoch);
                read_status.buffers_clean = finish.buffers_clean;
                if (!finish.retry_required) {
                    break;
                }
                // Defensive recovery: retry once synchronously (InvalidateGPUCache first, then force_sync download).
                continue;
            }
            break;
        }
        raster_area.ConfirmBufferDisarm(read_status.textures_clean && read_status.buffers_clean);
        if (read_status.ShouldClearCachedArea(read_traps)) {
            // Sibling bytes outside [req_start, req_end) stayed GPU-modified (dropped early bytes), or a tracked
            // texture check left a GPU-modified image: clear the cached span so neither blanket, verify, nor owner
            // caches a partially-flushed area in rasterizer_read_areas[core] (critical-path-study.md 10.237 GR2-B3).
            raster_area.start_address = 0;
            raster_area.end_address = 0;
        }
        if (read_stats) {
            const u64 wait_end = read_tick != 0 ? BackStats::Stamp() : op_wait_end;
            BackStats::Add(BackStats::shared.read_back_reads, 1);
            BackStats::Add(BackStats::shared.read_back_wait_ticks, wait_end - wait_start);
            // Stamps of two threads on one clock: a difference that runs backwards counts as zero.
            const auto span = [](u64 from, u64 to) { return to > from ? to - from : u64{0}; };
            const u64 op = span(stamps.start, stamps.end);
            BackStats::Add(BackStats::shared.read_back_queue_ticks, span(request, stamps.start));
            BackStats::Add(BackStats::shared.read_back_op_ticks, op > stamps.host ? op - stamps.host : u64{0});
            // trap: the serving thread's Finish; trap-async: this thread's wait and landing (FinishRead).
            BackStats::Add(BackStats::shared.read_back_host_ticks, stamps.host + (wait_end - op_wait_end));
            BackStats::Add(BackStats::shared.read_back_wake_ticks, span(stamps.end, op_wait_end));
            if (read_tick != 0) {
                BackStats::Add(BackStats::shared.read_back_async_reads, 1);
            }
        }
        return raster_area;
    }

    /// Notify rasterizer that any caches of the specified region should be invalidated
    void InvalidateRegion(DAddr addr, u64 size, bool preserve_gpu_writes) {
        if (preserve_gpu_writes) {
            VideoCore::RasterizerInterface* rasterizer = renderer->ReadRasterizer();
            if (!rasterizer->TryCacheInvalidation(addr, size)) {
                const u64 fence = RequestSyncOperation([rasterizer, addr, size] {
                    rasterizer->FlushRegion(addr, size, VideoCommon::CacheType::BufferCache);
                    rasterizer->OnCacheInvalidation(addr, size);
                });
                gpu_thread.TickGPU(is_async);
                WaitForSyncOperation(fence);
            }
            return;
        }
        gpu_thread.InvalidateRegion(addr, size);
    }

    bool OnCPUWrite(DAddr addr, u64 size) {
        return renderer->ReadRasterizer()->OnCPUWrite(addr, size);
    }

    void CompleteCPUWrite() {
        renderer->ReadRasterizer()->CompleteCPUWrite();
    }

    VideoCommon::HeldMirrorAnswer QueryHeldWriteMirror(DAddr addr, u64 size) {
        return renderer->ReadRasterizer()->QueryHeldWriteMirror(addr, size);
    }

    /// Notify rasterizer that any caches of the specified region should be flushed and invalidated
    void FlushAndInvalidateRegion(DAddr addr, u64 size) {
        gpu_thread.FlushAndInvalidateRegion(addr, size, is_async);
    }

    void RequestComposite(std::vector<Tegra::FramebufferConfig>&& layers, std::vector<Service::Nvidia::NvFence>&& fences) {
        const size_t num_fences{fences.size()};
        size_t current_request_counter{};
        if (num_fences != 0) {
            std::unique_lock<std::mutex> lk(request_swap_mutex);
            if (free_swap_counters.empty()) {
                current_request_counter = request_swap_counters.size();
                request_swap_counters.push_back({num_fences, true, false});
            } else {
                current_request_counter = free_swap_counters.front();
                request_swap_counters[current_request_counter] = {num_fences, true, false};
                free_swap_counters.pop_front();
            }
        }
        pending_composite_fence = RequestSyncOperation(
            [this, current_request_counter, num_fences, composite_layers = std::move(layers),
             composite_fences = std::move(fences)] {
                if (num_fences == 0) {
                    RunCompositeOnOwner(composite_layers, "direct", {});
                    return;
                }
                auto& syncpoint_manager = system.Host1x().GetSyncpointManager();
                const auto executer = [this, current_request_counter, composite_layers,
                                       composite_fences]() {
                    {
                        std::unique_lock<std::mutex> lk(request_swap_mutex);
                        auto& slot = request_swap_counters[current_request_counter];
                        if (--slot.remaining != 0) {
                            return;
                        }
                        if (slot.registering) {
                            slot.ready_inline = true;
                            return;
                        }
                        free_swap_counters.push_back(current_request_counter);
                    }
                    EnqueueComposite(composite_layers, composite_fences);
                };
                for (size_t i = 0; i < num_fences; i++) {
                    syncpoint_manager.RegisterGuestAction(composite_fences[i].id,
                                                          composite_fences[i].value, executer);
                }
                bool run_now;
                {
                    std::scoped_lock lock{request_swap_mutex};
                    auto& slot = request_swap_counters[current_request_counter];
                    slot.registering = false;
                    run_now = std::exchange(slot.ready_inline, false);
                    if (run_now) {
                        free_swap_counters.push_back(current_request_counter);
                    }
                }
                if (run_now) {
                    RunCompositeOnOwner(composite_layers, "syncpoint action", composite_fences);
                }
            });
        gpu_thread.TickGPU(is_async);
    }

    void RunCompositeOnOwner(const std::vector<Tegra::FramebufferConfig>& layers, const char* path,
                             std::span<const Service::Nvidia::NvFence> fences) {
        renderer->ReadRasterizer()->PrepareForComposite();
        CompositeObserved(layers, path, fences);
    }

    void EnqueueComposite(const std::vector<Tegra::FramebufferConfig>& layers,
                          const std::vector<Service::Nvidia::NvFence>& fences) {
        if (sync_ops.TryPushFireAndForget([this, layers, fences] {
                RunCompositeOnOwner(layers, "syncpoint action", fences);
            })) {
            gpu_thread.WakeForSyncWork();
        }
    }

    /// Runs Composite exactly as before; first it compares the calling thread with the TickWork thread
    /// (inventory 7.8 step 1). Always on: an invalid state check, one atomic load and compare per Composite.
    void CompositeObserved(const std::vector<Tegra::FramebufferConfig>& layers, const char* path,
                           std::span<const Service::Nvidia::NvFence> fences) {
        using VideoCommon::CompositeOwner::Verdict;
        const auto obs = composite_owner.Check();
        if (obs.verdict != Verdict::Owner) {
            if (VideoCommon::CmdDiag::enabled.load(std::memory_order_relaxed)) {
                VideoCommon::CmdDiag::Contaminate();
                if (auto s = VideoCommon::CmdDiag::active.load())
                    LOG_WARNING(HW_GPU, "[CmdDiag] session={} owner-unproven: revoking ALL previous historical comparisons", s->serial);
            }
            const bool off = obs.verdict == Verdict::OffOwner;
            VideoCommon::BackStats::Add(off ? VideoCommon::BackStats::shared.composite_off_owner
                                            : VideoCommon::BackStats::shared.composite_no_owner,
                                        1);
            if (obs.first) {
                std::string fence_text;
                for (const auto& fence : fences) {
                    fence_text += fmt::format("{}syncpoint {} value {}", fence_text.empty() ? "" : ", ",
                                              fence.id, fence.value);
                }
                LOG_WARNING(HW_GPU,
                            "Composite {} via {}: calling thread {}, TickWork thread {} ({}; later ones only counted)",
                            off ? "ran off the TickWork thread" : "ran before any TickWork", path, obs.current,
                            obs.owner, fence_text.empty() ? std::string{"no fence"} : fence_text);
            }
        }
        renderer->Composite(layers);
    }

    void WaitForComposite() {
        const u64 fence = pending_composite_fence;
        if (fence == 0) {
            return;
        }
        pending_composite_fence = 0;
        if (shutting_down.load(std::memory_order_relaxed)) {
            return;
        }
        WaitForSyncOperation(fence);
    }

    std::vector<u8> GetAppletCaptureBuffer() {
        std::vector<u8> out;

        const auto wait_fence =
            RequestSyncOperation([&] { out = renderer->GetAppletCaptureBuffer(); });
        gpu_thread.TickGPU(is_async);
        WaitForSyncOperation(wait_fence);

        return out;
    }

    Core::System& system;

    // Declared before gpu_thread and renderer on purpose: members are destroyed in reverse order of
    // declaration, so this outlives both. The renderer (which calls it from Composite) and the GPU
    // thread can still reach it while they are torn down. This is the order inside one Impl; it does
    // not protect a call that arrives after the whole GPU was destroyed.
    VideoCommon::FrameStats::Recorder frame_stats;

    // Destruction of thread must be done before all (non trivial)
    // previous members has been destroyed
    VideoCommon::GPUThread::ThreadManager gpu_thread;

    const bool use_nvdec;

    s32 new_channel_id{1};
    /// Shader build notifier
    VideoCore::ShaderNotify shader_notify;
    /// When true, we are about to shut down emulation session, so terminate outstanding tasks
    std::atomic_bool shutting_down{};

    std::array<std::atomic<u32>, Service::Nvidia::MaxSyncPoints> syncpoints{};

    std::array<std::list<u32>, Service::Nvidia::MaxSyncPoints> syncpt_interrupts;

    std::mutex device_mutex;

    /// The sync operations' queue, its fences and its end at shutdown (docs/draw-path-plan.md 32.210).
    VideoCommon::SyncRequests sync_ops;
    std::atomic<bool> sync_drop_logged{};
    /// Guest reads (OnCPURead) whose operation was dropped at shutdown.
    std::atomic<u64> sync_dropped_reads{};
    /// The report timestamp's session state (docs/ocarina-walk-design.md 9.1, P-1); the policy is frozen per process.
    GpuTimestampSession timestamp_session{Core::Policy::Session().native_gpu_nanoseconds};
    /// docs/draw-path-plan.md 32.182 (native_read_back=trap); the policy is frozen per process, and runs as fence outside
    /// Vulkan (32.216, D6).
    const bool read_traps_policy{Core::Policy::NativeReadBackTraps(VideoCore::EffectiveNativeReadBack())};
    /// docs/draw-path-plan.md 32.186 step 2: native_read_back=trap-async and the early modes of 32.188 (the read's
    /// download may be left in flight).
    const bool read_back_async_policy{Core::Policy::NativeReadBackAsync(VideoCore::EffectiveNativeReadBack())};
    /// PD2-E4-B2: the one thread that serves the sync requests at a time.
    VideoCommon::RenderThread::ExclusiveServer sync_server;

    const bool is_async;

    std::unique_ptr<Core::Frontend::GraphicsContext> cpu_context;

    Tegra::Control::Scheduler scheduler;
    ::Common::unordered_map<s32, std::shared_ptr<Tegra::Control::ChannelState>> channels;
    Tegra::Control::ChannelState* current_channel;
    s32 bound_channel{-1};

    std::deque<size_t> free_swap_counters;
    struct CompositeSwapSlot {
        size_t remaining;
        bool registering;
        bool ready_inline;
    };
    std::deque<CompositeSwapSlot> request_swap_counters;
    std::mutex request_swap_mutex;
    u64 pending_composite_fence{};

    // Last on purpose: members are destroyed in reverse order of declaration, so the renderer goes first, while channels
    // (Maxwell3D's dirty flags), shader_notify (its pipeline workers) and the scheduler are alive
    // (docs/draw-path-plan.md 32.209, docs/critical-path-study.md 10.7.2).
    std::unique_ptr<VideoCore::RendererBase> renderer;
};

GPU::GPU(Core::System& system, bool is_async, bool use_nvdec)
    : impl{std::make_unique<Impl>(system, is_async, use_nvdec)}
{}

GPU::~GPU() = default;

std::shared_ptr<Control::ChannelState> GPU::AllocateChannel() {
    return impl->AllocateChannel();
}

void GPU::InitChannel(Control::ChannelState& to_init, u64 program_id) {
    impl->InitChannel(to_init, program_id);
}

void GPU::BindChannel(s32 channel_id) {
    impl->BindChannel(channel_id);
}

void GPU::ReleaseChannel(Control::ChannelState& to_release) {
    impl->ReleaseChannel(to_release);
}

void GPU::InitAddressSpace(Tegra::MemoryManager& memory_manager) {
    impl->InitAddressSpace(memory_manager);
}

void GPU::BindRenderer(std::unique_ptr<VideoCore::RendererBase> renderer) {
    impl->BindRenderer(std::move(renderer));
}

void GPU::FlushCommandsBatched() {
    impl->FlushCommandsBatched();
}

void GPU::FlushCommands() {
    impl->FlushCommands();
}

void GPU::InvalidateGPUCache() {
    impl->InvalidateGPUCache();
}

void GPU::OnCommandListEnd() {
    impl->OnCommandListEnd();
}

u64 GPU::RequestFlush(DAddr addr, std::size_t size) {
    return impl->RequestSyncOperation([this, addr, size]() {
        impl->renderer->ReadRasterizer()->FlushRegion(addr, size);
    });
}

u64 GPU::CurrentSyncRequestFence() const {
    return impl->CurrentSyncRequestFence();
}

void GPU::WaitForSyncOperation(u64 fence) {
    return impl->WaitForSyncOperation(fence);
}

void GPU::TickWork() {
    impl->TickWork();
}

void GPU::RegisterHostThread() {
    impl->system.RegisterHostThread();
}

/// Gets a mutable reference to the Host1x interface
Host1x::Host1x& GPU::Host1x() {
    return impl->system.Host1x();
}

/// Gets an immutable reference to the Host1x interface.
const Host1x::Host1x& GPU::Host1x() const {
    return impl->system.Host1x();
}

Engines::Maxwell3D& GPU::Maxwell3D() {
    return impl->current_channel->payload->maxwell_3d;
}

const Engines::Maxwell3D& GPU::Maxwell3D() const {
    return impl->current_channel->payload->maxwell_3d;
}

Engines::KeplerCompute& GPU::KeplerCompute() {
    return impl->current_channel->payload->kepler_compute;
}

const Engines::KeplerCompute& GPU::KeplerCompute() const {
    return impl->current_channel->payload->kepler_compute;
}

Tegra::DmaPusher& GPU::DmaPusher() {
    return impl->current_channel->payload->dma_pusher;
}

const Tegra::DmaPusher& GPU::DmaPusher() const {
    return impl->current_channel->payload->dma_pusher;
}

VideoCore::RendererBase& GPU::Renderer() {
    return *impl->renderer;
}

const VideoCore::RendererBase& GPU::Renderer() const {
    return *impl->renderer;
}

VideoCore::ShaderNotify& GPU::ShaderNotify() {
    return impl->shader_notify;
}

const VideoCore::ShaderNotify& GPU::ShaderNotify() const {
    return impl->shader_notify;
}

VideoCommon::FrameStats::Recorder& GPU::FrameStats() {
    return impl->frame_stats;
}

void GPU::RequestComposite(std::vector<Tegra::FramebufferConfig>&& layers,
                           std::vector<Service::Nvidia::NvFence>&& fences) {
    impl->RequestComposite(std::move(layers), std::move(fences));
}

void GPU::WaitForComposite() {
    impl->WaitForComposite();
}

std::vector<u8> GPU::GetAppletCaptureBuffer() {
    return impl->GetAppletCaptureBuffer();
}

u64 GPU::GetTicks() const {
    return impl->GetTicks();
}

bool GPU::IsAsync() const {
    return impl->is_async;
}

bool GPU::UseNvdec() const {
    return impl->use_nvdec;
}

void GPU::RendererFrameEndNotify() {
    impl->RendererFrameEndNotify();
}

void GPU::Start() {
    impl->Start();
}

void GPU::BeginShutdown() {
    impl->BeginShutdown();
}

void GPU::StopFrontAndBack() {
    impl->StopFrontAndBack();
}

void GPU::StopRenderAndFences(u64 program_id, const std::string& title, bool title_known) {
    impl->StopRenderAndFences(program_id, title, title_known);
}

void GPU::DrainWorker() {
    impl->DrainWorker();
}

void GPU::WaitForIdle() {
    impl->WaitForIdle();
}

void GPU::ObtainContext() {
    impl->ObtainContext();
}

void GPU::ReleaseContext() {
    impl->ReleaseContext();
}

void GPU::PushGPUEntries(s32 channel, Tegra::CommandList&& entries) {
    impl->PushGPUEntries(channel, std::move(entries));
}

VideoCore::RasterizerDownloadArea GPU::OnCPURead(PAddr addr, u64 size) {
    return impl->OnCPURead(addr, size);
}

void GPU::FlushRegion(DAddr addr, u64 size) {
    impl->FlushRegion(addr, size);
}

void GPU::InvalidateRegion(DAddr addr, u64 size, bool preserve_gpu_writes) {
    impl->InvalidateRegion(addr, size, preserve_gpu_writes);
}

bool GPU::OnCPUWrite(DAddr addr, u64 size) {
    return impl->OnCPUWrite(addr, size);
}

void GPU::CompleteCPUWrite() {
    impl->CompleteCPUWrite();
}

VideoCommon::HeldMirrorAnswer GPU::QueryHeldWriteMirror(DAddr addr, u64 size) {
    return impl->QueryHeldWriteMirror(addr, size);
}

void GPU::FlushAndInvalidateRegion(DAddr addr, u64 size) {
    impl->FlushAndInvalidateRegion(addr, size);
}

} // namespace Tegra

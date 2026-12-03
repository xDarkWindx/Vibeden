// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <chrono>
#include <thread>

#include "common/assert.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "common/thread.h"
#include "core/core.h"
#include "core/frontend/graphics_context.h"
#include "video_core/control/scheduler.h"
#include "video_core/dma_pusher.h"
#include "video_core/gpu.h"
#include "core/policy_registry.h"
#include "video_core/back_thread_stats.h"
#include "video_core/front_wake.h"
#include "video_core/gpu_split.h"
#include "video_core/gpu_thread.h"
#include "video_core/gpu_thread_placement.h"
#include "video_core/render_thread.h"
#include "video_core/host1x/host1x.h"
#include "video_core/renderer_base.h"
#include "video_core/session_lifecycle.h"
#include "video_core/accuracy_parts.h"

namespace VideoCommon::GPUThread {

ThreadManager::ThreadManager(Core::System& system_)
    : system{system_}
{}

ThreadManager::~ThreadManager() = default;

void ThreadManager::StartThread(VideoCore::RendererBase& renderer, Core::Frontend::GraphicsContext& context, Tegra::Control::Scheduler& scheduler) {
    rasterizer = renderer.ReadRasterizer();
    thread = std::jthread([&](std::stop_token stop_token) {
        Common::SetCurrentThreadName("GPU");
        VideoCommon::RenderThread::MarkFrontThread(); // render_thread=on: its rasterizer entries catch R up
        Common::SetCurrentThreadPriority(Common::ThreadPriority::Critical);
        Common::SetCurrentThreadToPerformanceCores();
        VideoCommon::GpuThreadPlacement::PinCurrentThread(VideoCommon::GpuThreadPlacement::Role::Front);
        system.RegisterHostThread();

        auto current_context = context.Acquire();
        CommandDataContainer next;
        auto& split = VideoCommon::GpuSplit::Get();
        // SL-1 (docs/critical-path-study.md 8.6, front_wake=event always since E1-B; xDarkWindx/xLichx 1d471c6 gpu_thread.cpp 102-178): with a
        // channel suspended and the queue empty the front waits on an event instead of sleeping 1 ms. For 500 us after its
        // last progress (a channel resumed or a command popped) it looks again every 20 us, since a guest CPU store to a
        // semaphore sends nothing; then it sleeps 500 us at a time. A new command or a landed write that meets a waited
        // word ends either wait at once.
        namespace FW = VideoCommon::FrontWake;
        FW::SessionWords().Clear();
        FW::enabled.store(true, std::memory_order_relaxed);
        // SL-3: the latch is lit by the landing writes whether or not it is on (the event wake is always on).
        const bool latch = Core::Policy::Session().acquire_equal_latched;
        FW::latching.store(latch, std::memory_order_relaxed);
        FW::tracking.store(true, std::memory_order_relaxed);
        constexpr auto PendingPoll = std::chrono::microseconds{500};
        constexpr auto PendingPollSlice = std::chrono::microseconds{20};
        constexpr auto PendingSleep = std::chrono::microseconds{500};
        auto last_progress = std::chrono::steady_clock::now();
        // E1-A-B4: whether the loop ends with `next` popped and not run (counted with what the queue still holds).
        bool taken_not_run = false;
        const auto tick_work = [&] {
            if (split.Active()) {
                split.Defer([gpu = &system.GPU()] { gpu->TickWork(); });
                split.Publish();
            } else {
                system.GPU().TickWork();
            }
        };
        using PopResult = decltype(state.queue)::PopWaitResult;
        while (!stop_token.stop_requested()) {
            // Every path below reaches the stop check with `next` popped, except a PopWait the stop request ended.
            bool taken = true;
            split.MaybeStart(system);
            const bool suspended = scheduler.HasPendingNativeChannels();
            if (suspended) {
                FW::SessionEvent().Arm();
            }
            if (state.queue.HasAuxWake() && state.queue.ConsumeAuxWake()) [[unlikely]] {
                tick_work();
                continue;
            }
            if (suspended) {
                const std::size_t pending_before = scheduler.PendingNativeCount();
                scheduler.ResumePending(system.GPU(), false);
                if (scheduler.PendingNativeCount() < pending_before) {
                    last_progress = std::chrono::steady_clock::now();
                }
                if (!state.queue.TryPop(next)) {
                    // Nothing else from the guest to process: check the suspended channels again in the idle form,
                    // where an unmet acquire may wait for the GPU (docs/speed-round.md V1.2), and sleep only if a
                    // channel is still suspended.
                    if (scheduler.HasPendingNativeChannels()) {
                        scheduler.ResumePending(system.GPU(), true);
                    }
                    split.Publish();
                    if (!scheduler.HasPendingNativeChannels()) {
                        continue;
                    }
                    const VideoCommon::BackStats::ScopedSharedTime sleep_time{
                        VideoCommon::BackStats::shared.front_pending_sleep};
                    namespace BackStats = VideoCommon::BackStats;
                    if (scheduler.PendingNativeCount() < pending_before) {
                        last_progress = std::chrono::steady_clock::now();
                    }
                    const auto now = std::chrono::steady_clock::now();
                    bool woken;
                    if (now - last_progress < PendingPoll) {
                        woken = FW::SessionEvent().Poll((std::min)(now + PendingPollSlice, last_progress + PendingPoll));
                        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
                            BackStats::Add(woken ? BackStats::shared.front_wake_poll_woken
                                                 : BackStats::shared.front_wake_poll_slices,
                                           1);
                        }
                    } else {
                        woken = FW::SessionEvent().Sleep(PendingSleep);
                        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
                            BackStats::Add(woken ? BackStats::shared.front_wake_sleep_woken
                                                 : BackStats::shared.front_wake_sleep_timeouts,
                                           1);
                        }
                    }
                    continue;
                }
                last_progress = std::chrono::steady_clock::now();
            } else if (!state.queue.TryPop(next)) {
                if (split.Active()) {
                    split.Defer([r = rasterizer] { r->OnGpuThreadIdle(); });
                    split.Publish();
                } else {
                    rasterizer->OnGpuThreadIdle();
                }
                namespace BackStats = VideoCommon::BackStats;
                const BackStats::ScopedSharedTime wait_time{BackStats::shared.front_guest_wait};
                if (BackStats::Enabled()) {
                    BackStats::Add(BackStats::shared.front_guest_waits, 1);
                }
                const auto result = state.queue.PopOrWakeWait(next, stop_token);
                if (result == PopResult::Woken) {
                    tick_work();
                    continue;
                }
                taken = result == PopResult::Popped;
            }
            if (stop_token.stop_requested()) {
                taken_not_run = taken;
                break;
            }
            if (split.Active()) {
                // Only command lists are parsed here; everything else runs on the back thread
                // in order, and so does the signal that the command ran.
                auto* const rasterizer_ptr = renderer.ReadRasterizer();
                if (auto* submit_list = std::get_if<SubmitListCommand>(&next.data)) {
                    // Held-back guest CPU writes first (see the single-thread path below).
                    split.Defer([gpu = &system.GPU()] { gpu->InvalidateGPUCache(); });
                    scheduler.Push(system.GPU(), submit_list->channel, std::move(submit_list->entries));
                } else if (std::holds_alternative<GPUTickCommand>(next.data)) {
                    split.Defer([gpu = &system.GPU()] { gpu->TickWork(); });
                } else if (const auto* flush = std::get_if<FlushRegionCommand>(&next.data)) {
                    split.Defer([rasterizer_ptr, addr = flush->addr, size = flush->size] {
                        rasterizer_ptr->FlushRegion(addr, size);
                    });
                } else if (const auto* invalidate = std::get_if<InvalidateRegionCommand>(&next.data)) {
                    split.Defer([rasterizer_ptr, addr = invalidate->addr, size = invalidate->size] {
                        rasterizer_ptr->OnCacheInvalidation(addr, size);
                    });
                } else {
                    ASSERT(false);
                }
                split.Defer([state_ptr = &state, fence = next.fence, block = next.block] {
                    SignalCommand(*state_ptr, fence, block);
                });
                split.Publish();
                continue;
            }
            if (auto* submit_list = std::get_if<SubmitListCommand>(&next.data)) {
                // Guest CPU writes to GPU-written memory are held back until the GPU thread
                // applies them, by default at the next fence (rare with fast fences). The guest
                // made them before it submitted this list, which may read them: apply them first.
                // Fortune's Weave's character models broke apart (stale bone data) and its grass
                // flickered without this. From PokeDinner c3be47da (Eden-NS2 15b48a6615).
                system.GPU().InvalidateGPUCache();
                scheduler.Push(system.GPU(), submit_list->channel, std::move(submit_list->entries));
            } else if (std::holds_alternative<GPUTickCommand>(next.data)) {
                system.GPU().TickWork();
            } else if (const auto* flush = std::get_if<FlushRegionCommand>(&next.data)) {
                renderer.ReadRasterizer()->FlushRegion(flush->addr, flush->size);
            } else if (const auto* invalidate = std::get_if<InvalidateRegionCommand>(&next.data)) {
                renderer.ReadRasterizer()->OnCacheInvalidation(invalidate->addr, invalidate->size);
            } else {
                ASSERT(false);
            }
            SignalCommand(state, next.fence, next.block);
        }
        // Shutdown phase 2 (docs/critical-path-study.md 10.7.2): the session ends here; the back is joined without
        // handing the methods back to this thread. The commands accepted and not run are dropped, counted (E1-A-B4).
        VideoCommon::SessionLifecycle::Current().NoteDiscards(
            VideoCommon::SessionDiscard::FrontQueue, VideoCommon::DropUnrunCommands(state.queue, next, taken_not_run));
        split.Stop(/*session_end=*/true);
    });
}

void ThreadManager::SignalCommand(SynchState& sync_state, u64 fence, bool block) {
    sync_state.signaled_fence.store(fence);
    if (block) {
        // We have to lock the write_lock to ensure that the condition_variable wait not get a
        // race between the check and the lock itself.
        std::scoped_lock lk{sync_state.write_lock};
        sync_state.cv.notify_all();
    }
}

void ThreadManager::SubmitList(s32 channel, Tegra::CommandList&& entries, bool is_async) {
    PushCommand(SubmitListCommand(channel, std::move(entries)), false, is_async);
}

void ThreadManager::FlushRegion(DAddr addr, u64 size, bool is_async) {
    if (!is_async) {
        // Always flush with synchronous GPU mode
        PushCommand(FlushRegionCommand(addr, size), false, is_async);
    }
}

void ThreadManager::TickGPU(bool is_async) {
    PushCommand(GPUTickCommand(), false, is_async);
}

void ThreadManager::WakeForSyncWork() {
    state.queue.WakeConsumer();
    namespace FW = VideoCommon::FrontWake;
    if (FW::enabled.load(std::memory_order_relaxed)) {
        FW::SessionEvent().Notify(FW::Origin::Command);
    }
}

void ThreadManager::InvalidateRegion(DAddr addr, u64 size) {
    rasterizer->OnCacheInvalidation(addr, size);
}

void ThreadManager::FlushAndInvalidateRegion(DAddr addr, u64 size, bool is_async) {
    if (VideoCommon::IsHighAccuracyPart(VideoCommon::HighAccuracyPart::FlushOnInvalidate)) {
        if (!is_async) {
            PushCommand(FlushRegionCommand(addr, size), false, is_async);
        } else {
            auto& gpu = system.GPU();
            const u64 fence = gpu.RequestFlush(addr, size);
            TickGPU(is_async);
            gpu.WaitForSyncOperation(fence);
        }
    }
    rasterizer->OnCacheInvalidation(addr, size);
}

u64 ThreadManager::PushCommand(CommandData&& command_data, bool block, bool is_async) {
    if (!is_async) {
        // In synchronous GPU mode, block the caller until the command has executed
        block = true;
    }

    std::unique_lock lk(state.write_lock);
    const u64 fence{++state.last_fence};
    state.queue.EmplaceWait(std::move(command_data), fence, block);
    // SL-1 (front_wake=event): a front waiting with a channel suspended looks at the queue at once.
    if (VideoCommon::FrontWake::enabled.load(std::memory_order_relaxed)) [[unlikely]] {
        VideoCommon::FrontWake::SessionEvent().Notify(VideoCommon::FrontWake::Origin::Command);
    }

    if (block) {
        state.cv.wait(lk, thread.get_stop_token(), [this, fence] {
            return fence <= state.signaled_fence.load(std::memory_order_relaxed);
        });
    }

    return fence;
}

void ThreadManager::NotifyShutdown() {
    VideoCommon::CmdDiag::Cancel(true);
    if (thread.joinable()) {
        thread.request_stop();
        thread.join();
    }
    VideoCommon::CmdDiag::AfterJoin();
}

} // namespace VideoCommon::GPUThread

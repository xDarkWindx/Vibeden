// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <bit>
#include <map>
#include <cstdlib>
#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
#include <immintrin.h>
#endif

#include <fmt/format.h>

#include "video_core/buffer_cache/upload_reorder_flow.h"
#include "video_core/renderer_vulkan/vk_query_cache.h"

#include "common/logging.h"
#include "common/scope_exit.h"
#include "video_core/lot_census.h"
#include "video_core/render_view.h"
#include "common/settings.h"
#include "common/thread.h"
#include "core/policy_registry.h"
#include "video_core/gpu_logging/gpu_logging.h"
#include "video_core/gpu_thread_placement.h"
#include "video_core/renderer_vulkan/vk_command_pool.h"
#include "video_core/renderer_vulkan/vk_graphics_pipeline.h"
#include "video_core/renderer_vulkan/vk_master_semaphore.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_state_tracker.h"
#include "video_core/renderer_vulkan/vk_texture_cache.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {

void Scheduler::CommandChunk::ExecuteAll(vk::CommandBuffer cmdbuf,
                                         vk::CommandBuffer upload_cmdbuf) {
    auto command = first;
    while (command != nullptr) {
        auto next = command->GetNext();
        command->Execute(cmdbuf, upload_cmdbuf);
        command->~Command();
        command = next;
    }
    submit = false;
    command_offset = 0;
    first = nullptr;
    last = nullptr;
}

// EDEN_GPU_TIME=1 (diagnostic experiment, off by default; interference: two timestamps and a query reset per submission, one
// non-waiting results read per completed submission on the worker). Measures how long the device runs each submission
// (upload buffer begin to main buffer end) and the device idle gaps between submissions; logged every 2 s as [GpuTime].
struct Scheduler::GpuTimeProbe {
    static constexpr u32 SLOTS = 512;
    vk::QueryPool pool;
    double period_ns{1.0};
    u32 next{};
    u32 current{};
    struct Pending {
        u64 tick;
        u32 slot;
    };
    std::deque<Pending> pending;
    u64 last_end{};
    u64 submits{};
    u64 dropped{};
    double busy_ns{};
    double gap_ns{};
    double max_ns{};
    u64 gaps_over_100us{};
    std::chrono::steady_clock::time_point window{std::chrono::steady_clock::now()};
};

void Scheduler::GpuTimeOpen() {
    if (!gpu_time) {
        return;
    }
    auto& probe = *gpu_time;
    probe.current = probe.next++ % GpuTimeProbe::SLOTS;
    current_upload_cmdbuf.ResetQueryPool(*probe.pool, probe.current * 2, 2);
    current_upload_cmdbuf.WriteTimestamp(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, *probe.pool, probe.current * 2);
}

void Scheduler::GpuTimeClose(u64 signal_value) {
    if (!gpu_time) {
        return;
    }
    auto& probe = *gpu_time;
    probe.pending.push_back({signal_value, probe.current});
    while (probe.pending.size() > GpuTimeProbe::SLOTS - 16) {
        probe.pending.pop_front();
        ++probe.dropped;
    }
    const auto& dev = device.GetLogical();
    while (!probe.pending.empty() && master_semaphore->IsFree(probe.pending.front().tick)) {
        std::array<u64, 2> stamps{};
        const u32 slot = probe.pending.front().slot;
        if (dev.GetQueryResults(*probe.pool, slot * 2, 2, sizeof(stamps), stamps.data(), sizeof(u64),
                                VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) {
            break;
        }
        probe.pending.pop_front();
        const u64 begin = stamps[0];
        const u64 end = stamps[1];
        if (end < begin) {
            ++probe.dropped;
            continue;
        }
        ++probe.submits;
        const double span = static_cast<double>(end - begin) * probe.period_ns;
        probe.max_ns = (std::max)(probe.max_ns, span);
        if (probe.last_end != 0 && begin > probe.last_end) {
            const double gap = static_cast<double>(begin - probe.last_end) * probe.period_ns;
            probe.gap_ns += gap;
            probe.gaps_over_100us += gap > 100'000.0 ? 1 : 0;
        }
        const u64 from = (std::max)(begin, probe.last_end);
        if (end > from) {
            probe.busy_ns += static_cast<double>(end - from) * probe.period_ns;
        }
        probe.last_end = (std::max)(probe.last_end, end);
    }
    const auto now = std::chrono::steady_clock::now();
    const double seconds = std::chrono::duration<double>(now - probe.window).count();
    if (seconds >= 2.0) {
        LOG_INFO(Render_Vulkan,
                 "[GpuTime] {:.0f} submits/s, device busy {:.1f} ms/s, idle gaps {:.1f} ms/s ({:.0f}/s over 100 us), "
                 "max submission {:.2f} ms, {} dropped",
                 probe.submits / seconds, probe.busy_ns / 1e6 / seconds, probe.gap_ns / 1e6 / seconds,
                 probe.gaps_over_100us / seconds, probe.max_ns / 1e6, probe.dropped);
        probe.submits = 0;
        probe.dropped = 0;
        probe.busy_ns = 0;
        probe.gap_ns = 0;
        probe.max_ns = 0;
        probe.gaps_over_100us = 0;
        probe.window = now;
    }
}

Scheduler::Scheduler(const Device& device_, StateTracker& state_tracker_)
    : device{device_}, state_tracker{state_tracker_},
      master_semaphore{std::make_unique<MasterSemaphore>(device)},
      command_pool{std::make_unique<CommandPool>(*master_semaphore, device)} {
    if (const char* const v = std::getenv("EDEN_GPU_TIME"); v != nullptr && v[0] == '1') {
        gpu_time = std::make_unique<GpuTimeProbe>();
        gpu_time->pool = device.GetLogical().CreateQueryPool({
            .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .queryType = VK_QUERY_TYPE_TIMESTAMP,
            .queryCount = GpuTimeProbe::SLOTS * 2,
            .pipelineStatistics = 0,
        });
        gpu_time->period_ns = device.GetPhysical().GetProperties().limits.timestampPeriod;
        LOG_INFO(Render_Vulkan, "[GpuTime] EDEN_GPU_TIME=1 (experiment), timestamp period {} ns", gpu_time->period_ns);
    }

    AcquireNewChunk();
    AllocateWorkerCommandBuffer();
    worker_thread = std::jthread([this](std::stop_token token) { WorkerThread(token); });
}

Scheduler::~Scheduler() = default;

u64 Scheduler::Flush(VkSemaphore signal_semaphore, VkSemaphore wait_semaphore) {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerSubmit);
    VideoCommon::DrawSides::SchedulerCall(VideoCommon::DrawSides::Site::SchedFlush);
    // When flushing, we only send data to the worker thread; no waiting is necessary.
    const u64 signal_value = SubmitExecution(signal_semaphore, wait_semaphore);
    AllocateNewContext();
    // V3.1 item 1: everything recorded so far, the submission included, went with it.
    submitted_serial = record_serial;
    last_flush = std::chrono::steady_clock::now();
    return signal_value;
}

void Scheduler::Finish(VkSemaphore signal_semaphore, VkSemaphore wait_semaphore) {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerSubmit);
    VideoCommon::DrawSides::SchedulerCall(VideoCommon::DrawSides::Site::SchedFinish);
    const VideoCommon::BackStats::WaitTimer wait_timer{VideoCommon::BackStats::shared.finish,
                                                       StatsQueued(), StatsRetained()};
    // When finishing, we need to wait for the submission to have executed on the device.
    const u64 presubmit_tick = CurrentTick();
    SubmitExecution(signal_semaphore, wait_semaphore);
    Wait(presubmit_tick);
    AllocateNewContext();
    submitted_serial = record_serial; // V3.1 item 1, as in Flush
    last_flush = std::chrono::steady_clock::now();
}

u64 Scheduler::SubmitInPacket(VideoCommon::SubmitInPacket::Reason reason) {
    // docs/critical-path-study.md 10.152 SB3 rule 4: a Flush, never a Finish, and no cap: the back's stamps for later
    // packets stay incomplete for it until a cap published at a caught-up moment covers them (10.159).
    VideoCommon::SubmitInPacket::counters.NoteSubmit(reason);
    return Flush();
}

void Scheduler::WaitTick(VideoCommon::SubmitInPacket::TickRecord record, VideoCommon::SubmitInPacket::Reason reason) {
    namespace SIP = VideoCommon::SubmitInPacket;
    const SIP::Route route = SIP::Wait(
        record, CurrentTick(), reason, [this](SIP::Reason why) { (void)SubmitInPacket(why); },
        [this](u64 tick) { WaitOnDevice(tick); }, [this](u64 tick) { Wait(tick); });
    if (route == SIP::Route::Invalid) [[unlikely]] {
        // Must be 0 (counted on the "Submit in packet" line): a recording tick is read when the thread records, so it is
        // never past the open tick. It was waited for as before.
        static std::atomic<u64> seen{0};
        if (const u64 count = seen.fetch_add(1, std::memory_order_relaxed) + 1; count <= 8 || std::has_single_bit(count)) {
            LOG_ERROR(Render_Vulkan,
                      "[SubmitInPacket] a recording tick {} is past the open tick {}: waited for through the cap "
                      "({} so far)",
                      record.tick, CurrentTick(), count);
        }
    }
}

void Scheduler::WaitOnDevice(u64 tick) {
    // The statistics of Wait, without the cap: the tick was recorded by this thread and is submitted (WaitTick).
    const VideoCommon::BackStats::WaitTimer wait_timer{
        VideoCommon::BackStats::is_draw_thread ? VideoCommon::BackStats::shared.wait_tick
                                               : VideoCommon::BackStats::shared.wait_tick_other,
        StatsQueued(), StatsRetained()};
    const VideoCommon::BackStats::OriginWaitTimer origin_timer; // GW: by origin, off the draw thread
    master_semaphore->Wait(tick);
}

bool Scheduler::IdleGpuAwaitsWork() {
    // Experiment EDEN_IDLE_SUBMIT_US=N (docs/env-switches.md, docs/critical-path-study.md 10.120; 100 without it): how
    // long after the last flush an idle GPU makes the native draw path submit what was recorded.
    static const auto age = [] {
        const char* const value = std::getenv("EDEN_IDLE_SUBMIT_US");
        long us = 100;
        if (value != nullptr) {
            char* end = nullptr;
            const long parsed = std::strtol(value, &end, 10);
            if (end != value && *end == '\0' && parsed >= 10 && parsed <= 100000) {
                us = parsed;
                LOG_INFO(Render_Vulkan, "[Experiment] EDEN_IDLE_SUBMIT_US={}: an idle GPU takes the recorded work {} us "
                                        "after the last flush (100 without the key)", us, us);
            } else {
                LOG_ERROR(Render_Vulkan, "[Experiment] EDEN_IDLE_SUBMIT_US=\"{}\" ignored (10 to 100000): 100 us", value);
            }
        }
        return std::chrono::microseconds{us};
    }();
    if (pending_buffer_commands != nullptr || state.renderpass || deferred_clear.framebuffer ||
        !RecordedSinceSubmit()) {
        return false;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - last_flush < age || now < next_idle_gpu_check) {
        return false;
    }
    next_idle_gpu_check = now + age;
    const u64 last_submitted = CurrentTick() - 1;
    if (!IsFreeOnDevice(last_submitted)) {
        master_semaphore->Refresh();
    }
    return IsFreeOnDevice(last_submitted);
}

void Scheduler::WaitWorker() {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerSubmit);
    const VideoCommon::BackStats::WaitTimer wait_timer{VideoCommon::BackStats::shared.wait_worker,
                                                       StatsQueued(), StatsRetained()};
    DispatchWork();

    // Ensure the queue is drained.
    {
        std::unique_lock ql{queue_mutex};
        event_cv.wait(ql, [this] { return work_queue.empty(); });
    }

    // Now wait for execution to finish.
    std::scoped_lock el{execution_mutex};
}

void Scheduler::NoteSchedulerShared(const char* what) {
    const u64 count = shared_violations.fetch_add(1, std::memory_order_relaxed) + 1;
    if (count <= 8 || std::has_single_bit(count)) {
        LOG_CRITICAL(Render_Vulkan, "[RenderThread] scheduler entered by two threads at once: {} ({} so far)", what,
                     count);
    }
}

void Scheduler::DispatchWork() {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerSubmit);
    // render_thread=on: one dispatching thread at a time (the chunk is null between the push and AcquireNewChunk).
    const void* const self = &capped_thread;
    const bool owner_check = capped_ticks != nullptr;
    if (owner_check) [[unlikely]] {
        if (dispatching.exchange(self, std::memory_order_acq_rel) != nullptr) {
            NoteSchedulerShared("two threads in DispatchWork");
        }
    }
    SCOPE_EXIT {
        if (owner_check) [[unlikely]] {
            dispatching.store(nullptr, std::memory_order_release);
        }
    };
    if (chunk && !chunk->Empty()) {
        // Waking the worker is a system call: skip it while the worker is still busy, it pops
        // the queue before waiting again. (Eglantine a99484f3.)
        bool wake;
        {
            std::scoped_lock ql{queue_mutex};
            if (VideoCommon::BackStats::Enabled()) {
                namespace BackStats = VideoCommon::BackStats;
                const u64 queued = work_queue.size();
                BackStats::Add(BackStats::shared.dispatches, 1);
                BackStats::Add(BackStats::shared.dispatch_queue_sum, queued);
                BackStats::Max(BackStats::shared.dispatch_queue_max, queued);
            }
            work_queue.push(std::move(chunk));
            dispatch_serial.fetch_add(1, std::memory_order_release);
            wake = worker_waiting;
        }
        if (wake) {
            event_cv.notify_all();
        }
        AcquireNewChunk();
    }
}

void Scheduler::BeginRenderPassImpl(const Framebuffer* framebuffer, VkRenderPass renderpass,
                                    const VkClearValue* clear_values, u32 clear_value_count) {
    const VkFramebuffer framebuffer_handle = framebuffer->Handle();
    const VkExtent2D render_area = framebuffer->RenderArea();
    state.renderpass = renderpass;
    state.framebuffer = framebuffer_handle;
    state.render_area = render_area;

    if (GPU::Logging::IsActive() && Settings::values.gpu_log_vulkan_calls.GetValue()) {
        const std::string render_pass_info =
            fmt::format("renderArea={}x{}, numImages={}", render_area.width, render_area.height,
                        framebuffer->NumImages());
        GPU::Logging::GPULogger::GetInstance().LogRenderPassBegin(render_pass_info);
    }

    std::array<VkClearValue, 9> values{};
    for (u32 i = 0; i < clear_value_count && i < values.size(); ++i) {
        values[i] = clear_values[i];
    }
    // S16.44: the draws of this render pass read what earlier dispatches wrote (as indirect arguments, vertices and
    // resources); nothing else orders those reads after the dispatch. Taken here, on the recording thread; the command
    // gets the value by copy.
    const bool after_compute = compute_write_order.TakeRenderPassBarrier();
    if (after_compute && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium compute write order line (3.38)
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.compute_to_graphics_barriers, 1);
    }
    Record([renderpass, framebuffer_handle, render_area, values, clear_value_count, after_compute](
               vk::CommandBuffer cmdbuf) {
        const VkRenderPassBeginInfo renderpass_bi{
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
            .pNext = nullptr,
            .renderPass = renderpass,
            .framebuffer = framebuffer_handle,
            .renderArea =
                {
                    .offset = {.x = 0, .y = 0},
                    .extent = render_area,
                },
            .clearValueCount = clear_value_count,
            .pClearValues = clear_value_count != 0 ? values.data() : nullptr,
        };
        if (after_compute) {
            constexpr ComputeWriteOrder::Barrier recipe = ComputeWriteOrder::kRenderPassBarrier;
            static_assert(recipe.src_stage == VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT &&
                          recipe.dst_stage == VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT &&
                          recipe.src_access == VK_ACCESS_SHADER_WRITE_BIT &&
                          recipe.dst_access == (VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT));
            static constexpr VkMemoryBarrier COMPUTE_TO_GRAPHICS{
                .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = recipe.src_access,
                .dstAccessMask = recipe.dst_access,
            };
            cmdbuf.PipelineBarrier(recipe.src_stage, recipe.dst_stage, 0, COMPUTE_TO_GRAPHICS);
        }
        cmdbuf.BeginRenderPass(renderpass_bi, VK_SUBPASS_CONTENTS_INLINE);
    });
    num_renderpass_images = framebuffer->NumImages();
    renderpass_images = framebuffer->Images();
    renderpass_image_ranges = framebuffer->ImageRanges();
    framebuffer->MarkResolveShadowsUpToDate();
}

void Scheduler::RealizeDeferredClear() {
    if (deferred_clear.framebuffer == nullptr) {
        return;
    }
    const DeferredClear dc = deferred_clear;
    deferred_clear = {};

    std::array<VkClearValue, 9> clear_values{};
    u32 count = 0;
    const RenderPassKey& base = dc.framebuffer->RenderPassKeyBase();
    for (u32 slot = 0; slot < 8; ++slot) {
        if (base.color_formats[slot] == VideoCore::Surface::PixelFormat::Invalid) {
            continue;
        }
        clear_values[count++] = dc.color_values[slot];
    }
    if (base.depth_format != VideoCore::Surface::PixelFormat::Invalid) {
        clear_values[count++] = dc.depth_stencil_value;
    }
    const u32 color_discard_mask =
        dc.framebuffer->DiscardsMsaaColor() ? dc.color_clear_mask : 0u;
    const bool depth_stencil_discard =
        dc.depth_stencil && dc.framebuffer->DiscardsMsaaDepthStencil();
    const VkRenderPass renderpass = dc.framebuffer->RenderPassVariant(
        dc.color_clear_mask, dc.depth_stencil, color_discard_mask, depth_stencil_discard);
    EndRenderPass();
    BeginRenderPassImpl(dc.framebuffer, renderpass, clear_values.data(), count);
    // Without MSAA discards, the clear variant shares store ops, layouts, and attachments with
    // the framebuffer's load render pass, so subsequent draws can stay in the same pass.
    state.clear_variant = color_discard_mask == 0 && !depth_stencil_discard;
}

bool Scheduler::DeferColorClear(const Framebuffer* framebuffer, u32 rt_slot,
                                const VkClearValue& value) {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerRenderPass);
    if (IsRenderPassActive()) {
        return false;
    }
    if (deferred_clear.framebuffer != nullptr && deferred_clear.framebuffer != framebuffer) {
        RealizeDeferredClear();
        EndRenderPass();
    }
    deferred_clear.framebuffer = framebuffer;
    deferred_clear.color_clear_mask |= 1u << rt_slot;
    deferred_clear.color_values[rt_slot] = value;
    return true;
}

bool Scheduler::DeferDepthStencilClear(const Framebuffer* framebuffer, const VkClearValue& value) {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerRenderPass);
    if (IsRenderPassActive()) {
        return false;
    }
    if (deferred_clear.framebuffer != nullptr && deferred_clear.framebuffer != framebuffer) {
        RealizeDeferredClear();
        EndRenderPass();
    }
    deferred_clear.framebuffer = framebuffer;
    deferred_clear.depth_stencil = true;
    deferred_clear.depth_stencil_value = value;
    return true;
}

void Scheduler::FlushDeferredClear() {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerRenderPass);
    if (deferred_clear.framebuffer == nullptr) {
        return;
    }
    RealizeDeferredClear();
    EndRenderPass();
}

void Scheduler::RequestRenderpass(const Framebuffer* framebuffer) {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerRenderPass);
    VideoCommon::DrawSides::SchedulerCall(VideoCommon::DrawSides::Site::SchedRequestRenderpass);
    if (deferred_clear.framebuffer == framebuffer) {
        RealizeDeferredClear();
        return;
    }
    const VkRenderPass renderpass = framebuffer->RenderPass();
    const VkFramebuffer framebuffer_handle = framebuffer->Handle();
    const VkExtent2D render_area = framebuffer->RenderArea();
    if (state.renderpass != VK_NULL_HANDLE &&
        (renderpass == state.renderpass || state.clear_variant) &&
        framebuffer_handle == state.framebuffer &&
        render_area.width == state.render_area.width &&
        render_area.height == state.render_area.height) {
        return;
    }
    // Ends any active pass and realizes a deferred clear
    EndRenderPass();
    BeginRenderPassImpl(framebuffer, renderpass, nullptr, 0);
}

void Scheduler::RequestOutsideRenderPassOperationContext() {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerRenderPass);
    VideoCommon::DrawSides::SchedulerCall(VideoCommon::DrawSides::Site::SchedRequestOutsideRenderPass);
    EndRenderPass();
}

bool Scheduler::UpdateGraphicsPipeline(GraphicsPipeline* pipeline) {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerState);
    if (state.graphics_pipeline == pipeline) {
        if (pipeline && pipeline->UsesExtendedDynamicState() &&
            state.needs_state_enable_refresh) {
            state_tracker.InvalidateStateEnableFlag();
            state.needs_state_enable_refresh = false;
        }
        return false;
    }

    state.graphics_pipeline = pipeline;

    if (!pipeline) {
        return true;
    }

    if (!pipeline->UsesExtendedDynamicState()) {
        state.needs_state_enable_refresh = true;
    } else if (state.needs_state_enable_refresh) {
        state_tracker.InvalidateStateEnableFlag();
        state.needs_state_enable_refresh = false;
    }

    return true;
}

bool Scheduler::UpdateRescaling(bool is_rescaling) {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerState);
    if (state.rescaling_defined && is_rescaling == state.is_rescaling) {
        return false;
    }
    state.rescaling_defined = true;
    state.is_rescaling = is_rescaling;
    return true;
}

bool Scheduler::UpdateIndexBuffer(const VideoCommon::DrawShortcuts::IndexBind& wanted) {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerState);
    if (VideoCommon::DrawShortcuts::MaySkipIndexBind(state.index_bind, wanted)) {
        return false;
    }
    state.index_bind = wanted;
    return true;
}

bool Scheduler::UpdateRescalePush(const VideoCommon::DrawShortcuts::RescalePush& wanted) {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerState);
    if (VideoCommon::DrawShortcuts::MaySkipRescalePush(state.rescale_push, wanted)) {
        return false;
    }
    state.rescale_push = wanted;
    return true;
}

bool Scheduler::UpdateDescriptorBufferChunk(u32 descriptor_chunk) {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerState);
    if (state.descriptor_buffer_bound && descriptor_chunk == state.descriptor_buffer_chunk) {
        return false;
    }
    state.descriptor_buffer_bound = true;
    state.descriptor_buffer_chunk = descriptor_chunk;
    return true;
}

void Scheduler::WorkerThread(std::stop_token stop_token) {
    Common::SetCurrentThreadName("VulkanWorker");
    Common::SetCurrentThreadPriority(Common::ThreadPriority::Critical);
    Common::SetCurrentThreadToPerformanceCores();

    static const int worker_spin_us = [] {
        const char* text = std::getenv("EDEN_WORKER_SPIN_US");
        if (text != nullptr) {
            const int v = std::atoi(text);
            return v > 0 ? v : 0;
        }
        return 0;
    }();

    const auto TryPopQueue{[this](auto& work) -> bool {
        if (work_queue.empty()) {
            return false;
        }

        work = std::move(work_queue.front());
        work_queue.pop();
        event_cv.notify_all();
        return true;
    }};

    u64 idle_start{}; ///< Statistics: when the worker last ran out of work
    while (!stop_token.stop_requested()) {
        std::unique_ptr<CommandChunk> work;

        {
            std::unique_lock lk{queue_mutex};

            // Short unlocked spin before sleeping avoids notify_all() kernel syscalls on GPURender/GPUBack
            // (ported from Frizti/Fritchii v65 FRITCHII_WORKER_SPIN).
            if (worker_spin_us > 0 && work_queue.empty() && !stop_token.stop_requested()) {
                const u64 seen = dispatch_serial.load(std::memory_order_acquire);
                lk.unlock();
                const auto deadline =
                    std::chrono::steady_clock::now() + std::chrono::microseconds{worker_spin_us};
                while (dispatch_serial.load(std::memory_order_acquire) == seen &&
                       !stop_token.stop_requested()) {
                    for (int i = 0; i < 32; ++i) {
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
                        _mm_pause();
#endif
                    }
                    if (std::chrono::steady_clock::now() >= deadline) {
                        break;
                    }
                }
                lk.lock();
            }

            // Wait for work.
            event_cv.wait(lk, stop_token, [&] {
                worker_waiting = !TryPopQueue(work);
                return !worker_waiting;
            });
            worker_waiting = false;

            // If we've been asked to stop, we're done.
            if (stop_token.stop_requested()) {
                return;
            }

            // Exchange lock ownership so that we take the execution lock before
            // the queue lock goes out of scope. This allows us to force execution
            // to complete in the next step.
            void(std::exchange(lk, std::unique_lock{execution_mutex}));

            // Perform the work, tracking whether the chunk was a submission
            // before executing.
            const bool has_submit = work->HasSubmit();
            const u64 busy_start = VideoCommon::BackStats::Enabled() ? VideoCommon::BackStats::Stamp() : 0;
            if (busy_start != 0) {
                namespace BackStats = VideoCommon::BackStats;
                if (idle_start != 0) {
                    BackStats::Add(BackStats::shared.worker_idle, busy_start - idle_start);
                }
                const u64 frame = BackStats::shared.frame.load(std::memory_order_relaxed);
                BackStats::Max(BackStats::shared.worker_age_max,
                               frame > work->FirstFrame() ? frame - work->FirstFrame() : 0);
            }
            work->ExecuteAll(current_cmdbuf, current_upload_cmdbuf);
            if (busy_start != 0) {
                namespace BackStats = VideoCommon::BackStats;
                idle_start = BackStats::Stamp();
                BackStats::Add(BackStats::shared.worker_busy, idle_start - busy_start);
                BackStats::Add(BackStats::shared.worker_chunks, 1);
            }

            // If the chunk was a submission, reallocate the command buffer.
            if (has_submit) {
                AllocateWorkerCommandBuffer();
            }
        }

        {
            std::scoped_lock rl{reserve_mutex};

            // Recycle the chunk back to the reserve.
            chunk_reserve.emplace_back(std::move(work));
        }
    }
}

void Scheduler::AllocateWorkerCommandBuffer() {
    current_cmdbuf = vk::CommandBuffer(command_pool->Commit(), device.GetDispatchLoader());
    current_cmdbuf.Begin({
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .pNext = nullptr,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
        .pInheritanceInfo = nullptr,
    });
    current_upload_cmdbuf = vk::CommandBuffer(command_pool->Commit(), device.GetDispatchLoader());
    current_upload_cmdbuf.Begin({
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .pNext = nullptr,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
        .pInheritanceInfo = nullptr,
    });
    // A new upload command buffer: the next reordered copy recorded into it carries the begin barrier (T4.3 M2). No barrier is emitted
    // here: a submission without a reordered upload records nothing extra.
    upload_begin_gate.Rearm();
    GpuTimeOpen();
    // A new command buffer holds no index buffer bind and no push constants (draw_shortcuts self-check).
    worker_shadow = {};
}

u64 Scheduler::SubmitExecution(VkSemaphore signal_semaphore, VkSemaphore wait_semaphore) {
    VideoCommon::LotCensus::NoteSubmission(); // EDEN_LOT_CENSUS (SB1): the render thread's submissions, by site
    EndPendingOperations();
    InvalidateState();

    const u64 signal_value = master_semaphore->NextTick();
    const u64 recorded = VideoCommon::BackStats::Enabled() ? VideoCommon::BackStats::Stamp() : 0;
    RecordWithUploadBuffer([signal_semaphore, wait_semaphore, signal_value, recorded,
                            this](vk::CommandBuffer cmdbuf, vk::CommandBuffer upload_cmdbuf) {
        if (recorded != 0) {
            namespace BackStats = VideoCommon::BackStats;
            const u64 latency = BackStats::Stamp() - recorded;
            BackStats::Add(BackStats::shared.submits, 1);
            BackStats::Add(BackStats::shared.submit_latency, latency);
            BackStats::Max(BackStats::shared.submit_latency_max, latency);
        }
        static constexpr VkMemoryBarrier WRITE_BARRIER{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
        };
        // The barrier before End and the End of both are a recipe shared with the harness (buffer_cache/upload_reorder_flow.h).
        namespace UF = VideoCommon::UploadFlow;
        static_assert(UF::kBarrierUploadEnd.src_stage == VK_PIPELINE_STAGE_TRANSFER_BIT &&
                      UF::kBarrierUploadEnd.dst_stage == VK_PIPELINE_STAGE_ALL_COMMANDS_BIT &&
                      UF::kBarrierUploadEnd.src_access == WRITE_BARRIER.srcAccessMask &&
                      UF::kBarrierUploadEnd.dst_access == WRITE_BARRIER.dstAccessMask);
        struct EndSink {
            vk::CommandBuffer& upload_cmdbuf;
            vk::CommandBuffer& cmdbuf;
            void UploadEndBarrier() {
                upload_cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0,
                                              WRITE_BARRIER);
            }
            void EndUpload() {
                upload_cmdbuf.End();
            }
            void EndMain() {
                cmdbuf.End();
            }
        } end_sink{upload_cmdbuf, cmdbuf};
        if (gpu_time) {
            cmdbuf.WriteTimestamp(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, *gpu_time->pool, gpu_time->current * 2 + 1);
        }
        UF::EmitSubmissionEnd(end_sink);

        if (on_submit) {
            on_submit();
        }

        std::scoped_lock lock{submit_mutex};
        switch (const VkResult result = master_semaphore->SubmitQueue(
                    cmdbuf, upload_cmdbuf, signal_semaphore, wait_semaphore, signal_value)) {
        case VK_SUCCESS:
            // Log successful queue submission
            if (GPU::Logging::IsActive() &&
                Settings::values.gpu_log_vulkan_calls.GetValue()) {
                GPU::Logging::GPULogger::GetInstance().LogVulkanCall(
                    "vkQueueSubmit", "", VK_SUCCESS);
            }
            break;
        case VK_ERROR_DEVICE_LOST:
            device.ReportLoss();
            [[fallthrough]];
        default:
            vk::Check(result);
            break;
        }
        GpuTimeClose(signal_value);
    });
    chunk->MarkSubmit();
    DispatchWork();
    return signal_value;
}

void Scheduler::AllocateNewContext() {
    // Enable counters once again. These are disabled when a command buffer is finished.
}

void Scheduler::InvalidateState() {
    SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerState);
    VideoCommon::DrawSides::SchedulerCall(VideoCommon::DrawSides::Site::SchedInvalidateState);
    state.graphics_pipeline = nullptr;
    state.rescaling_defined = false;
    state.descriptor_buffer_bound = false;
    state.index_bind = {};
    state.rescale_push = {};
    state_tracker.InvalidateCommandBufferState();
}

void Scheduler::EndPendingOperations() {
    query_cache->CounterEnable(VideoCommon::QueryType::ZPassPixelCount64, false);
    EndRenderPass();
}

void Scheduler::EndRenderPass()
    {
        RealizeDeferredClear();
        if (!state.renderpass) {
            return;
        }

        // Posted WFIs require TFB to be inactive and have no access to its streamer on R.
        if (!VideoCommon::RenderView::PostedWfiScope::Active()) {
            query_cache->CounterClose(VideoCommon::QueryType::StreamingByteCount);
        }

        // Log render pass end
        if (GPU::Logging::IsActive() &&
            Settings::values.gpu_log_vulkan_calls.GetValue()) {
            GPU::Logging::GPULogger::GetInstance().LogRenderPassEnd();
        }

        query_cache->CounterEnable(VideoCommon::QueryType::ZPassPixelCount64, false);
        query_cache->NotifySegment(false);

        Record([num_images = num_renderpass_images,
                       images = renderpass_images,
                       ranges = renderpass_image_ranges,
                       has_transform_feedback = device.IsExtTransformFeedbackSupported()](
                          vk::CommandBuffer cmdbuf) {
            std::array<VkImageMemoryBarrier, 9> barriers;
            for (size_t i = 0; i < num_images; ++i) {
                const VkImageSubresourceRange& range = ranges[i];
                const bool is_color = (range.aspectMask & VK_IMAGE_ASPECT_COLOR_BIT) != 0;
                const bool is_depth_stencil = (range.aspectMask
                                              & (VK_IMAGE_ASPECT_DEPTH_BIT
                                                 | VK_IMAGE_ASPECT_STENCIL_BIT)) !=0;

                VkAccessFlags src_access = 0;

                if (is_color)
                    src_access |= VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                else if (is_depth_stencil)
                    src_access |= VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                else
                    src_access |= VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
                                  | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

                barriers[i] = VkImageMemoryBarrier{
                        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                        .pNext = nullptr,
                        .srcAccessMask = src_access,
                        .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT
                                         | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT
                                         | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
                                         | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT
                                         | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                        .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
                        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                        .image = images[i],
                        .subresourceRange = range,
                };
            }
            cmdbuf.EndRenderPass();
            cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT |
                                   VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, vk::PIPELINE_STAGE_GRAPHICS_COMPUTE,
                                   0, nullptr, nullptr, vk::Span(barriers.data(), num_images));
            if (has_transform_feedback) {
                static constexpr VkMemoryBarrier XFB_OUTPUT_BARRIER{
                    .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                    .pNext = nullptr,
                    .srcAccessMask = VK_ACCESS_TRANSFORM_FEEDBACK_WRITE_BIT_EXT,
                    .dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT,
                };
                cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFORM_FEEDBACK_BIT_EXT,
                                       VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                                       0, XFB_OUTPUT_BARRIER);
            }
        });

        state.renderpass = VkRenderPass{};
        state.clear_variant = false;
        num_renderpass_images = 0;
        fragment_barrier_pending = false;
        render_pass_has_stores = false;
    }


u64 Scheduler::StatsQueued() {
    if (!VideoCommon::BackStats::Enabled()) {
        return 0;
    }
    std::scoped_lock ql{queue_mutex};
    return work_queue.size();
}

void Scheduler::AcquireNewChunk() {
    std::scoped_lock rl{reserve_mutex};

    if (chunk_reserve.empty()) {
        // If we don't have anything reserved, we need to make a new chunk.
        chunk = std::make_unique<CommandChunk>();
    } else {
        // Otherwise, we can just take from the reserve.
        chunk = std::move(chunk_reserve.back());
        chunk_reserve.pop_back();
    }
}

std::mutex& Scheduler::PresentQueueMutex() {
    return device.HasOwnPresentQueue() ? present_queue_mutex : submit_mutex;
}

} // namespace Vulkan

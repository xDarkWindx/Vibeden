// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <bit>
#include <algorithm>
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

// EDEN_GPU_TIME=1 (diagnostic experiment, off by default; interference: a query reset and a timestamp per mark, marks at each
// submission's begin and end and at each render pass's begin and end, one non-waiting results read per completed submission
// on the worker). Measures how long the device runs each submission (upload buffer begin to main buffer end), the idle gaps
// between submissions, and splits the device time by bottom-of-pipe marks into render passes (by render area) and work
// outside render passes; logged every 2 s as [GpuTime] and [GpuTimeArea].
struct Scheduler::GpuTimeProbe {
    static constexpr u32 QUERIES = 32768;
    static constexpr u32 MAX_MARKS = 512;
    enum class Kind : u8 { Begin, PassBegin, PassEnd, End };
    struct Mark {
        Kind kind;
        u32 width;
        u32 height;
    };
    struct Pending {
        u64 tick;
        u32 first;
        std::vector<Mark> marks;
    };
    vk::QueryPool pool;
    double period_ns{1.0};
    u32 next{};
    u32 first{};
    std::vector<Mark> marks;
    bool full{};
    std::deque<Pending> pending;
    std::vector<u64> stamps;
    u64 last_end{};
    u64 submits{};
    u64 dropped{};
    double busy_ns{};
    double gap_ns{};
    double max_ns{};
    double outside_ns{};
    double pass_ns{};
    u64 passes{};
    u64 gaps_over_100us{};
    std::map<u64, std::pair<double, u64>> areas;
    std::chrono::steady_clock::time_point window{std::chrono::steady_clock::now()};

    void Write(vk::CommandBuffer cmdbuf, Kind kind, u32 width, u32 height) {
        if (full || marks.size() >= MAX_MARKS) {
            full = true;
            return;
        }
        const u32 query = first + static_cast<u32>(marks.size());
        cmdbuf.ResetQueryPool(*pool, query, 1);
        cmdbuf.WriteTimestamp(kind == Kind::Begin ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                              *pool, query);
        marks.push_back({kind, width, height});
    }
};

void Scheduler::GpuTimeMark(GpuTimeProbe* probe, vk::CommandBuffer cmdbuf, bool pass_begin, u32 width, u32 height) {
    if (probe != nullptr) {
        probe->Write(cmdbuf, pass_begin ? GpuTimeProbe::Kind::PassBegin : GpuTimeProbe::Kind::PassEnd, width, height);
    }
}

void Scheduler::GpuTimeOpen() {
    if (!gpu_time) {
        return;
    }
    auto& probe = *gpu_time;
    if (probe.next + GpuTimeProbe::MAX_MARKS > GpuTimeProbe::QUERIES) {
        probe.next = 0;
    }
    probe.first = probe.next;
    probe.next += GpuTimeProbe::MAX_MARKS;
    probe.marks.clear();
    probe.full = false;
    probe.Write(current_upload_cmdbuf, GpuTimeProbe::Kind::Begin, 0, 0);
}

void Scheduler::GpuTimeClose(vk::CommandBuffer cmdbuf) {
    if (gpu_time) {
        gpu_time->full = false; // the end mark always has its slot: MAX_MARKS - 1 marks before it at most
        if (gpu_time->marks.size() >= GpuTimeProbe::MAX_MARKS) {
            gpu_time->marks.pop_back();
        }
        gpu_time->Write(cmdbuf, GpuTimeProbe::Kind::End, 0, 0);
    }
}

void Scheduler::GpuTimeSubmitted(u64 signal_value) {
    if (!gpu_time) {
        return;
    }
    auto& probe = *gpu_time;
    probe.pending.push_back({signal_value, probe.first, std::move(probe.marks)});
    probe.marks = {};
    while (probe.pending.size() > GpuTimeProbe::QUERIES / GpuTimeProbe::MAX_MARKS - 4) {
        probe.pending.pop_front();
        ++probe.dropped;
    }
    const auto& dev = device.GetLogical();
    while (!probe.pending.empty() && master_semaphore->IsFree(probe.pending.front().tick)) {
        const auto& entry = probe.pending.front();
        const u32 count = static_cast<u32>(entry.marks.size());
        probe.stamps.resize(count);
        if (count < 2 || dev.GetQueryResults(*probe.pool, entry.first, count, count * sizeof(u64), probe.stamps.data(),
                                             sizeof(u64), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) {
            if (count >= 2) {
                break;
            }
            probe.pending.pop_front();
            ++probe.dropped;
            continue;
        }
        const u64 begin = probe.stamps.front();
        const u64 end = probe.stamps.back();
        if (end < begin) {
            probe.pending.pop_front();
            ++probe.dropped;
            continue;
        }
        ++probe.submits;
        probe.max_ns = (std::max)(probe.max_ns, static_cast<double>(end - begin) * probe.period_ns);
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
        // Bottom-of-pipe marks split the submission: an interval that follows a pass begin belongs to that pass.
        u64 previous = begin;
        const GpuTimeProbe::Mark* open_pass = nullptr;
        for (u32 i = 1; i < count; ++i) {
            const u64 stamp = (std::max)(probe.stamps[i], previous);
            const double span = static_cast<double>(stamp - previous) * probe.period_ns;
            previous = stamp;
            if (open_pass != nullptr) {
                probe.pass_ns += span;
                auto& area = probe.areas[(u64{open_pass->width} << 32) | open_pass->height];
                area.first += span;
            } else {
                probe.outside_ns += span;
            }
            const auto& mark = entry.marks[i];
            if (mark.kind == GpuTimeProbe::Kind::PassBegin) {
                open_pass = &mark;
                ++probe.passes;
                ++probe.areas[(u64{mark.width} << 32) | mark.height].second;
            } else if (mark.kind == GpuTimeProbe::Kind::PassEnd) {
                open_pass = nullptr;
            }
        }
        probe.pending.pop_front();
    }
    const auto now = std::chrono::steady_clock::now();
    const double seconds = std::chrono::duration<double>(now - probe.window).count();
    if (seconds >= 2.0) {
        LOG_INFO(Render_Vulkan,
                 "[GpuTime] {:.0f} submits/s, device busy {:.1f} ms/s, idle gaps {:.1f} ms/s ({:.0f}/s over 100 us), "
                 "max submission {:.2f} ms, {} dropped; in render passes {:.1f} ms/s ({:.0f} passes/s), outside {:.1f} ms/s",
                 probe.submits / seconds, probe.busy_ns / 1e6 / seconds, probe.gap_ns / 1e6 / seconds,
                 probe.gaps_over_100us / seconds, probe.max_ns / 1e6, probe.dropped, probe.pass_ns / 1e6 / seconds,
                 probe.passes / seconds, probe.outside_ns / 1e6 / seconds);
        std::vector<std::pair<u64, std::pair<double, u64>>> sorted(probe.areas.begin(), probe.areas.end());
        std::sort(sorted.begin(), sorted.end(),
                  [](const auto& l, const auto& r) { return l.second.first > r.second.first; });
        std::string text;
        for (std::size_t i = 0; i < sorted.size() && i < 10; ++i) {
            text += fmt::format("{}x{}: {:.2f} ms/s {:.0f}/s; ", sorted[i].first >> 32, sorted[i].first & 0xffffffff,
                                sorted[i].second.first / 1e6 / seconds, sorted[i].second.second / seconds);
        }
        LOG_INFO(Render_Vulkan, "[GpuTimeArea] {}", text);
        probe.submits = 0;
        probe.dropped = 0;
        probe.busy_ns = 0;
        probe.gap_ns = 0;
        probe.max_ns = 0;
        probe.gaps_over_100us = 0;
        probe.pass_ns = 0;
        probe.outside_ns = 0;
        probe.passes = 0;
        probe.areas.clear();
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
            .queryCount = GpuTimeProbe::QUERIES,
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
                                    const VkClearValue* clear_values, u32 clear_value_count,
                                    bool writes_depth_stencil) {
    const VkFramebuffer framebuffer_handle = framebuffer->Handle();
    const VkExtent2D render_area = framebuffer->RenderArea();
    state.renderpass = renderpass;
    state.framebuffer = framebuffer_handle;
    state.render_area = render_area;
    depth_stencil_clean = VideoCommon::FeedbackBarrier::CleanAtBegin(clear_value_count != 0, writes_depth_stencil);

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
    Record([renderpass, framebuffer_handle, render_area, values, clear_value_count, after_compute,
            probe = gpu_time.get()](vk::CommandBuffer cmdbuf) {
        GpuTimeMark(probe, cmdbuf, true, render_area.width, render_area.height);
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
    BeginRenderPassImpl(dc.framebuffer, renderpass, clear_values.data(), count, true);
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

void Scheduler::RequestRenderpass(const Framebuffer* framebuffer, bool writes_depth_stencil) {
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
        if (writes_depth_stencil) {
            depth_stencil_clean = false;
        }
        return;
    }
    // Ends any active pass and realizes a deferred clear
    EndRenderPass();
    BeginRenderPassImpl(framebuffer, renderpass, nullptr, 0, writes_depth_stencil);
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
    // render_thread=on: the vertex buffer binds in effect go again into the next command buffer (below, NoteVertexBind).
    const bool rebind_vertex = capped_ticks != nullptr && vertex_binds.mask != 0;
    const VertexBindShadow binds = rebind_vertex ? vertex_binds : VertexBindShadow{};
    vertex_binds.mask = 0;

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
        GpuTimeClose(cmdbuf);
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
        GpuTimeSubmitted(signal_value);
    });
    chunk->MarkSubmit();
    DispatchWork();
    if (rebind_vertex) [[unlikely]] {
        RecordVertexBindsAgain(binds);
    }
    return signal_value;
}

void Scheduler::RecordVertexBindsAgain(const VertexBindShadow& binds) {
    vertex_binds = binds;
    Record([binds](vk::CommandBuffer cmdbuf) {
        u32 scan = binds.mask;
        while (scan != 0) {
            const u32 index = static_cast<u32>(std::countr_zero(scan));
            scan &= scan - 1;
            const VertexBindShadow::Slot& slot = binds.slots[index];
            if (slot.ext) {
                const VkDeviceSize offset = slot.offset;
                const VkDeviceSize size = slot.size;
                const VkDeviceSize stride = slot.stride;
                cmdbuf.BindVertexBuffers2EXT(index, 1, &slot.buffer, &offset, &size, &stride);
            } else {
                cmdbuf.BindVertexBuffer(index, slot.buffer, slot.offset);
            }
        }
    });
    const u64 count = vertex_bind_replays.fetch_add(1, std::memory_order_relaxed) + 1;
    if (count == 1 || std::has_single_bit(count)) {
        LOG_INFO(Render_Vulkan,
                 "[RenderThread] a submission recorded {} vertex buffer binds again in the next command buffer ({} such "
                 "submissions so far)",
                 std::popcount(binds.mask), count);
    }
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

namespace {
// EDEN_RP_BREAKS=1 (diagnostic experiment, off by default; interference: a stack capture and a locked map update at each end
// of an open render pass, on the recording thread): who ends render passes, by call stack, logged every 4 s as [RpBreaks]
// with absolute return addresses and the address of RpBreaksMarker (symbolize offline against the PDB).
extern "C" __declspec(dllimport) unsigned short __stdcall RtlCaptureStackBackTrace(unsigned long, unsigned long, void**,
                                                                                    unsigned long*);
__declspec(noinline) void RpBreaksMarker() {}

void NoteRenderPassBreak() {
    static const bool on = [] {
        const char* const v = std::getenv("EDEN_RP_BREAKS");
        const bool enabled = v != nullptr && v[0] == '1';
        LOG_INFO(Render_Vulkan, "[RpBreaks] EDEN_RP_BREAKS={} (experiment, diagnostic), marker {}", enabled ? 1 : 0,
                 reinterpret_cast<const void*>(&RpBreaksMarker));
        return enabled;
    }();
    if (!on) {
        return;
    }
    constexpr unsigned long DEPTH = 7;
    struct Entry {
        u64 count;
        std::array<void*, DEPTH> frames;
    };
    static std::mutex mutex;
    static std::map<unsigned long, Entry> stacks;
    static auto window = std::chrono::steady_clock::now();
    std::array<void*, DEPTH> frames{};
    unsigned long hash = 0;
    RtlCaptureStackBackTrace(2, DEPTH, frames.data(), &hash);
    std::scoped_lock lock{mutex};
    auto& entry = stacks[hash];
    ++entry.count;
    entry.frames = frames;
    const auto now = std::chrono::steady_clock::now();
    const double seconds = std::chrono::duration<double>(now - window).count();
    if (seconds < 4.0) {
        return;
    }
    std::vector<const Entry*> sorted;
    for (const auto& [key, value] : stacks) {
        sorted.push_back(&value);
    }
    std::sort(sorted.begin(), sorted.end(), [](const Entry* l, const Entry* r) { return l->count > r->count; });
    for (std::size_t i = 0; i < sorted.size() && i < 16; ++i) {
        std::string text;
        for (void* frame : sorted[i]->frames) {
            text += fmt::format(" {}", frame);
        }
        LOG_INFO(Render_Vulkan, "[RpBreaks] {:.0f}/s:{}", sorted[i]->count / seconds, text);
    }
    stacks.clear();
    window = now;
}
} // namespace

void Scheduler::EndRenderPass()
    {
        RealizeDeferredClear();
        if (!state.renderpass) {
            return;
        }
        NoteRenderPassBreak();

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
                       has_transform_feedback = device.IsExtTransformFeedbackSupported(),
                       probe = gpu_time.get()](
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
            GpuTimeMark(probe, cmdbuf, false, 0, 0);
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

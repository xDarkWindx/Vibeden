// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <memory>
#include <thread>
#include <utility>
#include <queue>

#include "common/alignment.h"
#include "common/assert.h"
#include "common/common_types.h"
#include "video_core/render_thread.h"
#include "common/polyfill_thread.h"
#include "common/settings.h"
#include "video_core/back_thread_stats.h"
#include "video_core/buffer_cache/upload_reorder_flow.h"
#include "video_core/buffer_commands.h"
#include "video_core/draw_shortcuts.h"
#include "video_core/draw_sides.h"
#include "video_core/feedback_barrier.h"
#include "video_core/renderer_vulkan/compute_write_order.h"
#include "video_core/renderer_vulkan/vk_master_semaphore.h"
#include "video_core/submit_in_packet.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace VideoCommon {
template <typename Trait>
class QueryCacheBase;
}

/// docs/draw-path-plan.md 29 (PD-2 E1, buffer commands under render_thread=on): the first statement of every Scheduler entry that
/// records or reads recording state: a packet of the buffer cache runtime that is pending is replayed first, so that what this
/// entry records or reads comes after the commands staged before it, as in the direct order. Null unless a packet is pending
/// (always null when the runtime records direct): one load and a predictable branch.
/// CurrentTick, IsFree, RefreshCommandCapture and Wait are not gated: only Flush and Finish (gated) advance the tick, and a
/// wait for an older tick does not depend on commands of the current one.
#define SCHEDULER_BUFFER_COMMANDS_GATE(reason)                                                                         \
    if (pending_buffer_commands != nullptr) [[unlikely]] {                                                              \
        ::Vulkan::Scheduler::gate_entry = __func__;                                                                     \
        pending_buffer_commands->FlushPending(::VideoCommon::BufferCommands::FlushReason::reason);                       \
    }

namespace Vulkan {

class CommandPool;
class Device;
class Framebuffer;
class GraphicsPipeline;
class StateTracker;

struct QueryCacheParams;

/// The scheduler abstracts command buffer and fence management with an interface that's able to do
/// OpenGL-like operations on Vulkan command buffers.
/// Only the back thread uses the scheduler (the helper thread of draw_sides=parallel, which reached it through a gate, is
/// retired: docs/critical-path-study.md 10.7.3). The worker-thread entries (Worker*, ClaimUploadBegin) run inside recorded
/// commands and are not gated.
class Scheduler {
public:
    explicit Scheduler(const Device& device, StateTracker& state_tracker);
    ~Scheduler();

    /// Sends the current execution context to the GPU.
    u64 Flush(VkSemaphore signal_semaphore = {}, VkSemaphore wait_semaphore = {});

    /// Sends the current execution context to the GPU and waits for it to complete.
    void Finish(VkSemaphore signal_semaphore = {}, VkSemaphore wait_semaphore = {});

    /// Waits for the worker thread to finish executing everything. After this function returns it's
    /// safe to touch worker resources.
    void WaitWorker();

    /// Sends currently recorded work to the worker thread.
    void DispatchWork();

    /// Requests to begin a renderpass. `writes_depth_stencil`: whether what is recorded next in it may write depth or stencil
    /// (policy feedback_barrier; a draw passes its state, everything else keeps the conservative true).
    void RequestRenderpass(const Framebuffer* framebuffer, bool writes_depth_stencil = true);

    /// Defers a full-attachment color clear so it becomes the next render pass.
    bool DeferColorClear(const Framebuffer* framebuffer, u32 rt_slot, const VkClearValue& value);

    /// Defers a full depth/stencil clear so it becomes the next render pass.
    bool DeferDepthStencilClear(const Framebuffer* framebuffer, const VkClearValue& value);

    /// Realizes any pending deferred clear before its framebuffer can be moved or freed.
    void FlushDeferredClear();

    /// Requests the current execution context to be able to execute operations only allowed outside
    /// of a renderpass.
    void RequestOutsideRenderPassOperationContext();

    /// S16.44: a dispatch was recorded, so the next render pass begins after a compute-to-graphics barrier. Recording-thread state, like `state`: call it only from the thread that calls Record.
    void NoteComputeDispatch() {
        SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerState);
        compute_write_order.NoteDispatch();
    }

    /// Returns true when a render pass is currently active in the scheduler state.
    bool IsRenderPassActive() const {
        SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerState);
        return state.renderpass != VK_NULL_HANDLE;
    }

    /// Defers a FragmentBarrier until a subsequent draw actually reads a render target or a
    /// shader in the current render pass writes to storage memory (adapted from Fritchii).
    void DeferFragmentBarrier() {
        SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerState);
        if (state.renderpass != VK_NULL_HANDLE) {
            fragment_barrier_pending = true;
        }
    }

    [[nodiscard]] bool HasFragmentBarrier() const noexcept {
        return fragment_barrier_pending;
    }

    void NoteRenderPassStores() {
        SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerState);
        render_pass_has_stores = true;
    }

    [[nodiscard]] bool RenderPassHasStores() const noexcept {
        return render_pass_has_stores;
    }

    /// Policy feedback_barrier (video_core/feedback_barrier.h): a draw that samples the bound depth image now would read
    /// only what its render pass loaded (no pending clear, and no open pass or one with no depth or stencil write recorded
    /// since it began). Recording-thread state, like `state`.
    [[nodiscard]] bool ReadsLoadedDepth() const {
        SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerState);
        return VideoCommon::FeedbackBarrier::ReadsLoadedDepth(deferred_clear.framebuffer != nullptr,
                                                              state.renderpass != VK_NULL_HANDLE, depth_stencil_clean);
    }

    /// Policy color_feedback (video_core/feedback_barrier.h): a draw that samples one of its colour render targets now
    /// would read only what its render pass loads (no pending clear and no open pass). Recording-thread state, like
    /// `state`.
    [[nodiscard]] bool ReadsLoadedColor() const {
        SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerState);
        return VideoCommon::FeedbackBarrier::ReadsLoadedColor(deferred_clear.framebuffer != nullptr,
                                                              state.renderpass != VK_NULL_HANDLE);
    }

    /// Recording-thread command serial (increments on every Record / RecordWithUploadBuffer).
    [[nodiscard]] u64 RecordSerial() const noexcept {
        return record_serial;
    }

    /// Update the pipeline to the current execution context.
    bool UpdateGraphicsPipeline(GraphicsPipeline* pipeline);

    /// Update the rescaling state. Returns true if the state has to be updated.
    bool UpdateRescaling(bool is_rescaling);

    /// Returns true when the descriptor buffer chunk has to be bound into the command buffer.
    bool UpdateDescriptorBufferChunk(u32 descriptor_chunk);

    /// Invalidates current command buffer state except for render passes
    void InvalidateState();

    // docs/draw-path-plan.md 18.2 items 2 and 4 (draw_shortcuts). The decisions are taken by the recording thread
    // (the caller of Record) on `state`, which InvalidateState resets with every command buffer; the worker runs the
    // commands in that order, so its command buffer holds what `state` says. The self-check (full statistics level of the
    // group descriptors) keeps the same facts on the worker side, in a shadow that only the worker touches and
    // AllocateWorkerCommandBuffer resets, and compares.

    /// Whether each shortcut also checks itself against the worker's own record of the command buffer (the statistics
    /// level, read when asked).
    [[nodiscard]] bool DrawShortcutsCheck() const {
        return VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Descriptors,
                                              VideoCommon::BackStatsSelection::Level::Full);
    }

    /// Item 2, recording thread: true when the index buffer bind has to be recorded (it differs from the last one of this
    /// command buffer, or the shortcut is off); remembers it. Every other place that records a vkCmdBindIndexBuffer
    /// calls ForgetIndexBuffer.
    [[nodiscard]] bool UpdateIndexBuffer(const VideoCommon::DrawShortcuts::IndexBind& wanted);
    void ForgetIndexBuffer() noexcept {
        SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerState);
        state.index_bind = {};
    }
    /// Item 2, worker only (inside a recorded command), self-check only.
    void WorkerNoteIndexBind(const VideoCommon::DrawShortcuts::IndexBind& bound) noexcept {
        worker_shadow.index_bind = bound;
    }
    [[nodiscard]] bool WorkerIndexBindMatches(const VideoCommon::DrawShortcuts::IndexBind& wanted) const noexcept {
        return worker_shadow.index_bind == wanted;
    }

    /// Item 4, recording thread: true when the rescaling push constants have to be pushed (layout or words differ from
    /// the last push of this command buffer, or the shortcut is off); remembers them.
    [[nodiscard]] bool UpdateRescalePush(const VideoCommon::DrawShortcuts::RescalePush& wanted);
    /// Item 4, worker only (inside a recorded command), self-check only.
    void WorkerNoteRescalePush(const VideoCommon::DrawShortcuts::RescalePush& pushed) noexcept {
        worker_shadow.rescale_push = pushed;
    }
    [[nodiscard]] bool WorkerRescalePushMatches(const VideoCommon::DrawShortcuts::RescalePush& wanted) const noexcept {
        return worker_shadow.rescale_push == wanted;
    }

    /// Assigns the query cache.
    void SetQueryCache(VideoCommon::QueryCacheBase<QueryCacheParams>& query_cache_) {
        query_cache = &query_cache_;
    }

    // Registers a callback to perform on queue submission.
    void RegisterOnSubmit(std::function<void()>&& func) {
        on_submit = std::move(func);
    }

    /// Send work to a separate thread.
    template <typename T>
        requires std::is_invocable_v<T, vk::CommandBuffer, vk::CommandBuffer>
    void RecordWithUploadBuffer(T&& command) {
        // docs/draw-path-plan.md 26 (PD-1b): on the texture side's helper thread the record is made by the back thread.
        SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerRecord);
        // Every command reaches the chunk here (Record forwards to this function): counting here
        // is what lets RecordedSinceSubmit see all recorded work, render pass begin and end and
        // the submission itself included.
        ++record_serial;
        // docs/draw-path-plan.md 24 (PD-0): the record count per side of the draw.
        VideoCommon::DrawSides::SchedulerCall(VideoCommon::DrawSides::Site::SchedRecord);
        if (capped_ticks != nullptr && !chunk) [[unlikely]] {
            // render_thread=on: another thread is between DispatchWork's push and its new chunk. Loud, not a null read.
            NoteSchedulerShared("recorded while another thread dispatched the chunk");
            UNREACHABLE_MSG("Vulkan scheduler entered by two threads at once (render_thread=on)");
        }
        if (chunk->Record(command)) {
            return;
        }
        DispatchWork();
        (void)chunk->Record(command);
    }

    template <typename T>
        requires std::is_invocable_v<T, vk::CommandBuffer>
    void Record(T&& c) {
        this->RecordWithUploadBuffer(
            [command = std::move(c)](vk::CommandBuffer cmdbuf, vk::CommandBuffer) {
                command(cmdbuf);
            });
    }

    /// docs/speed-round.md V3.1 item 1 (our port of Frizti/Fritchii c338269b): whether anything
    /// was recorded since the last Flush or Finish. A pending deferred clear counts as recorded:
    /// it is work the next submission realizes, so a flush with one pending is not empty.
    /// Recording-thread state, like `state`: call it only from the thread that calls Record.
    [[nodiscard]] bool RecordedSinceSubmit() const noexcept {
        SCHEDULER_BUFFER_COMMANDS_GATE(SchedulerState);
        return record_serial != submitted_serial || deferred_clear.framebuffer != nullptr;
    }

    /// True when the GPU has finished every submitted tick, >= 100 us elapsed since the last flush,
    /// and there is recorded work outside a render pass ready to submit early.
    [[nodiscard]] bool IdleGpuAwaitsWork();

    /// T4.3 M2: true for the first reordered upload copy that the WORKER records into the current upload command buffer, false for the
    /// rest until the next one is allocated. Call it ONLY from a command that runs on the worker (inside RecordWithUploadBuffer's
    /// lambda); the gate has one owner and no lock (docs/t4-coherence-fix-plan.md, 11.5.11).
    [[nodiscard]] bool ClaimUploadBegin() noexcept {
        return upload_begin_gate.Claim();
    }

    /// Returns the current command buffer tick.
    [[nodiscard]] u64 CurrentTick() const noexcept {
        // docs/draw-path-plan.md 26: on the helper the tick is read by the back, after its buffer side, so that it is the
        // tick of the command buffer the helper's records land in (the buffer side may have flushed meanwhile).
        return master_semaphore->CurrentTick();
    }

    /// Returns true when a tick has been triggered by the GPU.
    [[nodiscard]] bool IsFree(u64 tick) const noexcept {
        if (capped_ticks != nullptr) [[unlikely]] {
            // PD2-E4-B3: under render_thread=on every thread sees a tick complete (free to reuse what it stamped) only
            // past the last caught-up cap: the render thread shares the staging E stamps.
            return capped_ticks->Free(tick, [this](u64 cap) { return master_semaphore->IsFree(cap); });
        }
        return master_semaphore->IsFree(tick);
    }
    /// The device's answer, never the cap: only for what the thread that records stamps at the moment it records
    /// (query banks: R under render_thread=on, or E with R caught up). The cap guards ticks E stamps for a draw R records
    /// later; under it a bank a Finish already completed stayed "in use" inside a posted packet before its replay, and the
    /// next StartCounter threw (budget exhausted). Equal to IsFree with every other mode.
    [[nodiscard]] bool IsFreeOnDevice(u64 tick) const noexcept {
        return master_semaphore->IsFree(tick);
    }

    /// docs/draw-path-plan.md 29.9 (PD2-E4-B3, render_thread=on): the caps E's completion checks follow, and how E catches
    /// the render thread up when it must wait for a tick past the cap. Set once, before any draw.
    void SetCappedTicks(VideoCommon::RenderThread::CappedTicks* ticks, void (*catch_up)(void*), void* context) noexcept {
        capped_ticks = ticks;
        capped_catch_up = catch_up;
        capped_context = context;
    }
    /// The calling thread is E or the render thread (the two that record under render_thread=on): its waits for a tick
    /// past the cap first let it move the cap, then cover the cap. Every other thread (the fence thread, presentation)
    /// waits for its own tick only: it frees nothing E stamped, and raising its tick to the cap made it Flush the open
    /// tick while E records (a moved-out chunk, null, under E's Record).
    static void MarkCappedThread() noexcept {
        capped_thread = true;
    }

    void RefreshCommandCapture() {
        master_semaphore->Refresh();
    }

    /// docs/critical-path-study.md 10.152 SB3 (policy submit_in_packet): the mode, set once by the rasterizer before any
    /// draw, only with render_thread=on (Off otherwise: no posted packet is ever played).
    void SetSubmitInPacket(VideoCommon::SubmitInPacket::Mode mode) noexcept {
        submit_in_packet_mode = mode;
    }
    /// SB3: whether the samples counter's submission, by a thread playing `playing_packet` (0: none), is SubmitInPacket.
    [[nodiscard]] bool CounterSubmitsInPacket(u64 playing_packet) const noexcept {
        return VideoCommon::SubmitInPacket::CounterSubmitsInPacket(submit_in_packet_mode, playing_packet);
    }
    /// SB3 rule 4: the render thread submits inside a packet (a Flush) and publishes no cap; counted by reason. Returns the
    /// tick it submitted.
    u64 SubmitInPacket(VideoCommon::SubmitInPacket::Reason reason);
    /// Recording thread: a vertex buffer bind recorded into the current command buffer (`ext`: with size and stride,
    /// vkCmdBindVertexBuffers2EXT). render_thread=on: every submission records these binds again in the next command buffer
    /// (SubmitExecution). The back stages a bind only for a slot its own dirty flags mark, and a submission of the render
    /// thread dirties the render thread's view, not the back's: without this the back's later draws found nothing bound
    /// (PC AMD: a vertex fetch from an unbound buffer, device lost). The rasterizer's TickFrame, with the render thread
    /// caught up, marks the back's vertex buffers dirty and calls ForgetVertexBinds, so a bind kept here is at most a frame
    /// old and its buffer outlives it (the buffer cache destroys a deleted buffer TICKS_TO_DESTROY frames later).
    void NoteVertexBind(u32 index, VkBuffer buffer, u64 offset, u64 size, u64 stride, bool ext) noexcept {
        if (index >= VERTEX_BIND_SLOTS) [[unlikely]] {
            return;
        }
        vertex_binds.slots[index] = VertexBindShadow::Slot{buffer, offset, size, stride, ext};
        vertex_binds.mask |= 1u << index;
    }
    void ForgetVertexBinds() noexcept {
        vertex_binds.mask = 0;
    }
    static constexpr u32 VERTEX_BIND_SLOTS = 32;
    /// SB3 rule 5: the open tick as a recording tick, read by the thread that records, when it records.
    [[nodiscard]] VideoCommon::SubmitInPacket::TickRecord RecordingTick() const noexcept {
        return VideoCommon::SubmitInPacket::TickRecord::Recorded(CurrentTick());
    }
    /// SB3 rule 5, for the thread that records now: a recording tick is submitted first when it is open (SubmitInPacket,
    /// counted under `reason`) and waited for on the device, never through the cap; a stamp waits as Wait does.
    void WaitTick(VideoCommon::SubmitInPacket::TickRecord record, VideoCommon::SubmitInPacket::Reason reason);


    /// Waits for the given GPU tick, optionally pacing frames.
    void Wait(u64 tick, double target_fps = 0.0) {
        if (capped_ticks != nullptr && capped_thread && tick > 0) [[unlikely]] {
            // PD2-E4-B3 (third round): a wait for a tick at or past the cap must leave its caller able to free what it
            // waited for: the hook moves the cap where the calling thread can (E: the render thread caught up and a cap
            // published, unless E prepares a draw; R in a lent packet: published, E is parked; the alarm otherwise), then
            // the wait covers the cap, flushing it if it is the open tick.
            // Unarmed (before E's first post, Cap 0): completion is the device's, nothing to move; no hook, no alarm.
            // Armed: the wait targets the smallest published cap above the tick, not the newest one, so an old stamp
            // waits for nothing more than its own cover; only a stamp no cap covers yet lets the thread publish one.
            if (capped_ticks->Cap() != 0) {
                u64 target = capped_ticks->WaitTarget(tick);
                if (target == 0) {
                    capped_catch_up(capped_context);
                    target = capped_ticks->WaitTarget(tick);
                }
                if (target != 0) {
                    tick = target; // otherwise the hook counted the alarm: the tick itself
                }
            }
        }
        if (tick > 0) {
            const bool retained = StatsRetained();
            if (tick >= master_semaphore->CurrentTick()) {
                Flush();
            }
            const VideoCommon::BackStats::WaitTimer wait_timer{
                VideoCommon::BackStats::is_draw_thread ? VideoCommon::BackStats::shared.wait_tick
                                                       : VideoCommon::BackStats::shared.wait_tick_other,
                StatsQueued(), retained};
            const VideoCommon::BackStats::OriginWaitTimer origin_timer; // GW: by origin, off the draw thread
            master_semaphore->Wait(tick);
        }
        if (Settings::values.use_speed_limit.GetValue() && target_fps > 0.0) {
            auto now = std::chrono::steady_clock::now();
            if (last_target_fps != target_fps) {
                frame_interval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(1.0 / target_fps));
                max_frame_count = static_cast<int>(0.1 * target_fps);
                last_target_fps = target_fps;
                frame_counter = 0;
                start_time = now;
            }
            frame_counter++;
            auto target_time = start_time + frame_interval * frame_counter;
            if (target_time >= now) {
                constexpr auto spin_tail = std::chrono::milliseconds(1);
                auto sleep_time = target_time - now;
                if (sleep_time > spin_tail * 2) {
                    std::this_thread::sleep_for(sleep_time - spin_tail);
                }
                while (std::chrono::steady_clock::now() < target_time) {
                    std::this_thread::yield();
                }
            } else if (frame_counter > max_frame_count) {
                frame_counter = 0;
                start_time = now;
            }
        }
    }

    /// docs/draw-path-plan.md 29 (PD-2 E1): the buffer cache runtime sets its hook while a packet is pending and clears it
    /// before each replay (video_core/buffer_commands.h Stager). Recording-thread state, like `state`.
    void SetPendingBufferCommands(VideoCommon::BufferCommands::PendingHook* hook) noexcept {
        if (owner_gate.check != nullptr) [[unlikely]] {
            owner_gate.inner = hook; // the owner gate stays armed and forwards to the packet's hook
            return;
        }
        pending_buffer_commands = hook;
    }

    /// docs/draw-path-plan.md 29 (PD-2 E2, render_thread=verify): `check(context)` runs at every gated entry, before the
    /// pending buffer command packet is replayed (the render thread's owner check). Null clears it. The gate stays armed
    /// while it is set, so with render_thread=off or lent nothing changes here. Recording-thread state, like `state`.
    void SetOwnerCheck(void (*check)(void*), void* context) noexcept {
        if (check != nullptr) {
            if (owner_gate.check == nullptr) {
                owner_gate.inner = pending_buffer_commands;
            }
            owner_gate.check = check;
            owner_gate.context = context;
            pending_buffer_commands = &owner_gate;
        } else if (owner_gate.check != nullptr) {
            pending_buffer_commands = owner_gate.inner;
            owner_gate.check = nullptr;
            owner_gate.context = nullptr;
            owner_gate.inner = nullptr;
        }
    }

    /// Returns the master timeline semaphore.
    [[nodiscard]] MasterSemaphore& GetMasterSemaphore() const noexcept {
        return *master_semaphore;
    }

    std::mutex submit_mutex;
    std::mutex present_queue_mutex;

    /// Returns present_queue_mutex when present uses a dedicated VkQueue, else submit_mutex.
    [[nodiscard]] std::mutex& PresentQueueMutex();

private:
    class Command {
    public:
        virtual ~Command() = default;

        virtual void Execute(vk::CommandBuffer cmdbuf, vk::CommandBuffer upload_cmdbuf) const = 0;

        Command* GetNext() const {
            return next;
        }

        void SetNext(Command* next_) {
            next = next_;
        }

    private:
        Command* next = nullptr;
    };

    template <typename T>
    class TypedCommand final : public Command {
    public:
        explicit TypedCommand(T&& command_) : command{std::move(command_)} {}
        ~TypedCommand() override = default;

        TypedCommand(TypedCommand&&) = delete;
        TypedCommand& operator=(TypedCommand&&) = delete;

        void Execute(vk::CommandBuffer cmdbuf, vk::CommandBuffer upload_cmdbuf) const override {

            command(cmdbuf, upload_cmdbuf);
        }

    private:
        T command;
    };

    class CommandChunk final {
    public:
        void ExecuteAll(vk::CommandBuffer cmdbuf, vk::CommandBuffer upload_cmdbuf);

        template <typename T>
        bool Record(T& command) {
            using FuncType = TypedCommand<T>;
            static_assert(sizeof(FuncType) < sizeof(data), "Lambda is too large");
            static_assert(alignof(FuncType) <= DataAlignment, "Lambda is more aligned than the chunk's storage");

            if (command_offset == 0 && VideoCommon::BackStats::Enabled()) {
                first_frame = VideoCommon::BackStats::shared.frame.load(std::memory_order_relaxed);
            }
            command_offset = Common::AlignUp(command_offset, alignof(FuncType));
            if (command_offset > sizeof(data) - sizeof(FuncType)) {
                return false;
            }
            Command* const current_last = last;
            last = new (data.data() + command_offset) FuncType(std::move(command));

            if (current_last) {
                current_last->SetNext(last);
            } else {
                first = last;
            }
            command_offset += sizeof(FuncType);
            return true;
        }

        void MarkSubmit() {
            submit = true;
        }

        bool Empty() const {
            return command_offset == 0;
        }

        bool HasSubmit() const {
            return submit;
        }

        /// The draw thread's frame when the first command was recorded (statistics only).
        u64 FirstFrame() const {
            return first_frame;
        }

    private:
        Command* first = nullptr;
        Command* last = nullptr;

        size_t command_offset = 0;
        u64 first_frame = 0;
        bool submit = false;
        /// The storage's own alignment bounds what a recorded command may ask for: Record aligns the offset, which
        /// only aligns the address when `data` itself is at least as aligned. std::max_align_t is 8 on Windows, and a
        /// command that captures a 16-byte aligned value was then built misaligned: cl moves it unaligned, clang-cl
        /// uses an aligned move and faults (the first clang-cl build, right after the opening video).
        static constexpr size_t DataAlignment = 64;
        alignas(DataAlignment) std::array<u8, 0x8000> data{};
    };

    struct State {
        VkRenderPass renderpass{};
        VkFramebuffer framebuffer{};
        VkExtent2D render_area = {0, 0};
        GraphicsPipeline* graphics_pipeline = nullptr;
        bool clear_variant = false;
        bool is_rescaling = false;
        bool rescaling_defined = false;
        bool needs_state_enable_refresh = false;
        u32 descriptor_buffer_chunk = 0;
        bool descriptor_buffer_bound = false;
        /// Items 2 and 4: the last index buffer bind and rescaling push of this command buffer (unknown at its start).
        VideoCommon::DrawShortcuts::IndexBind index_bind;
        VideoCommon::DrawShortcuts::RescalePush rescale_push;
    };

    /// What the worker last recorded into the current command buffer, kept only by the self-check of the draw shortcuts.
    /// Owned by the worker thread (like upload_begin_gate): written by commands it runs, reset by
    /// AllocateWorkerCommandBuffer, which it also runs; the first call is in the constructor, before the worker exists.
    struct WorkerShadow {
        VideoCommon::DrawShortcuts::IndexBind index_bind;
        VideoCommon::DrawShortcuts::RescalePush rescale_push;
    };

    /// The vertex buffer binds in effect in the current command buffer, recording thread (NoteVertexBind).
    struct VertexBindShadow {
        struct Slot {
            VkBuffer buffer;
            u64 offset;
            u64 size;
            u64 stride;
            bool ext;
        };
        std::array<Slot, VERTEX_BIND_SLOTS> slots;
        u32 mask = 0;
    };

    void RecordVertexBindsAgain(const VertexBindShadow& binds);

    struct DeferredClear {
        const Framebuffer* framebuffer = nullptr;
        u32 color_clear_mask = 0;
        std::array<VkClearValue, 8> color_values{};
        bool depth_stencil = false;
        VkClearValue depth_stencil_value{};
    };

    /// Begins a render pass for the given framebuffer, optionally with clear values.
    void BeginRenderPassImpl(const Framebuffer* framebuffer, VkRenderPass renderpass,
                             const VkClearValue* clear_values, u32 clear_value_count, bool writes_depth_stencil);

    /// If a deferred clear is pending.
    void RealizeDeferredClear();

    void WorkerThread(std::stop_token stop_token);

    void AllocateWorkerCommandBuffer();

    u64 SubmitExecution(VkSemaphore signal_semaphore, VkSemaphore wait_semaphore);

    void AllocateNewContext();

    void EndPendingOperations();

    void EndRenderPass();

    void AcquireNewChunk();

    /// Statistics (EDEN_BACK_THREAD_STATS): chunks queued for the worker, and whether the
    /// producer's chunk holds commands (only read on the draw thread, the producer).
    [[nodiscard]] u64 StatsQueued();
    [[nodiscard]] bool StatsRetained() const {
        return VideoCommon::BackStats::Enabled() && VideoCommon::BackStats::is_draw_thread &&
               chunk && !chunk->Empty();
    }

    const Device& device;
    StateTracker& state_tracker;

    std::unique_ptr<MasterSemaphore> master_semaphore;
    std::unique_ptr<CommandPool> command_pool;

    VideoCommon::QueryCacheBase<QueryCacheParams>* query_cache = nullptr;

    vk::CommandBuffer current_cmdbuf;
    vk::CommandBuffer current_upload_cmdbuf;
    /// EDEN_GPU_TIME=1 (diagnostic experiment, off by default): GPU timestamps around each submission, worker thread only.
    struct GpuTimeProbe;
    std::unique_ptr<GpuTimeProbe> gpu_time;
    void GpuTimeOpen();
    void GpuTimeClose(vk::CommandBuffer cmdbuf);
    void GpuTimeSubmitted(u64 signal_value);
    static void GpuTimeMark(GpuTimeProbe* probe, vk::CommandBuffer cmdbuf, bool pass_begin, u32 width, u32 height);
    /// Owned by the worker thread (claimed by the commands it runs, rearmed by AllocateWorkerCommandBuffer, which it also runs; the
    /// first call is in the constructor, before the worker exists).
    VideoCommon::UploadFlow::UploadBeginGate upload_begin_gate;

    DeferredClear deferred_clear;

    bool fragment_barrier_pending{};
    bool render_pass_has_stores{};
    /// Policy feedback_barrier: no depth or stencil write recorded in the open render pass since it began.
    bool depth_stencil_clean{};

    /// SCHEDULER_BUFFER_COMMANDS_GATE: the runtime whose packet is pending, null otherwise (the owner gate instead while
    /// SetOwnerCheck holds one).
    VideoCommon::BufferCommands::PendingHook* pending_buffer_commands{};

    /// SetOwnerCheck: the check, then the packet's hook, if any.
    class OwnerGate final : public VideoCommon::BufferCommands::PendingHook {
    public:
        void FlushPending(VideoCommon::BufferCommands::FlushReason reason) override {
            check(context);
            if (inner != nullptr) {
                inner->FlushPending(reason);
            }
        }
        void (*check)(void*){};
        void* context{};
        VideoCommon::BufferCommands::PendingHook* inner{};
    };
    OwnerGate owner_gate;

    /// SB3: the device's wait for a tick already submitted, with the statistics of Wait and without the cap.
    void WaitOnDevice(u64 tick);

    /// SB3 (submit_in_packet): set once before any draw (SetSubmitInPacket).
    VideoCommon::SubmitInPacket::Mode submit_in_packet_mode{VideoCommon::SubmitInPacket::Mode::Off};

    /// PD2-E4-B3: E's capped completion (null with every other mode).
    VideoCommon::RenderThread::CappedTicks* capped_ticks{};
    void (*capped_catch_up)(void*){};
    void* capped_context{};
    static inline thread_local bool capped_thread{false};

public:
    /// The scheduler entry that last ran its gate on this thread (the owner checks name it).
    static inline thread_local const char* gate_entry{"?"};

private:
    /// render_thread=on: the thread inside DispatchWork (one at a time), and the violations seen (process).
    std::atomic<const void*> dispatching{nullptr};
    static inline std::atomic<u64> shared_violations{0};
    static void NoteSchedulerShared(const char* what);

    WorkerShadow worker_shadow;
    VertexBindShadow vertex_binds{};
    std::atomic<u64> vertex_bind_replays{0}; ///< render_thread=on submissions that recorded the vertex binds again

    /// V3.1 item 1: commands recorded (RecordWithUploadBuffer), and record_serial at the last
    /// Flush or Finish. Recording-thread state, not atomic: Record, Flush and Finish already run
    /// on that one thread (the chunk they share has no lock either).
    u64 record_serial = 0;
    u64 submitted_serial = 0;

    std::unique_ptr<CommandChunk> chunk;
    std::function<void()> on_submit;


    State state;
    /// S16.44: the "compute writes pending" bit and the mode. Read and written only by the recording thread (Record's
    /// caller): set by RasterizerVulkan::DispatchCompute, taken by BeginRenderPassImpl. Not reset by Flush.
    ComputeWriteOrder::Tracker compute_write_order;

    u32 num_renderpass_images = 0;
    std::array<VkImage, 9> renderpass_images{};
    std::array<VkImageSubresourceRange, 9> renderpass_image_ranges{};

    std::queue<std::unique_ptr<CommandChunk>> work_queue;
    std::vector<std::unique_ptr<CommandChunk>> chunk_reserve;
    std::mutex execution_mutex;
    std::mutex reserve_mutex;
    std::mutex queue_mutex;
    std::condition_variable_any event_cv;
    bool worker_waiting{}; ///< The worker is waiting for work (guarded by queue_mutex)
    std::atomic<u64> dispatch_serial{0}; ///< Bumped on each chunk push for short worker spin
    std::jthread worker_thread;

    std::chrono::steady_clock::duration frame_interval{};
    std::chrono::steady_clock::time_point start_time{};
    std::chrono::steady_clock::time_point last_flush{};
    std::chrono::steady_clock::time_point next_idle_gpu_check{};
    double last_target_fps{};
    u64 max_frame_count{};
    u64 frame_counter{};
};

} // namespace Vulkan

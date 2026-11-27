// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <bit>
#include <limits>
#include <optional>

#include <boost/container/small_vector.hpp>

#include "video_core/buffer_cache/buffer_cache_base.h"
#include "video_core/buffer_cache/memory_tracker_base.h"
#include "video_core/buffer_cache/usage_tracker.h"
#include "video_core/buffer_commands.h"
#include "video_core/e2_buffer_handoff.h"
#include "video_core/list_diag/counters.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/renderer_vulkan/vk_compute_pass.h"
#include "video_core/renderer_vulkan/vk_multi_range_buffer.h"
#include "video_core/renderer_vulkan/vk_staging_buffer_pool.h"
#include "video_core/renderer_vulkan/vk_update_descriptor.h"
#include "video_core/render_view.h"
#include "video_core/surface.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {

class Device;
class DescriptorPool;
class Scheduler;
struct HostVertexBinding;

class BufferCacheRuntime;

class Buffer : public VideoCommon::BufferBase {
public:
    explicit Buffer(BufferCacheRuntime&, VideoCommon::NullBufferParams null_params);
    explicit Buffer(BufferCacheRuntime& runtime, VAddr cpu_addr_, u64 size_bytes_,
                    bool sparse_compatible_);

    [[nodiscard]] VkBufferView View(u32 offset, u32 size, VideoCore::Surface::PixelFormat format);

    [[nodiscard]] VkBuffer Handle() const noexcept {
        return *buffer;
    }

    [[nodiscard]] VkDeviceAddress DeviceAddress() const noexcept {
        return device_address;
    }

    [[nodiscard]] bool IsSparseCompatible() const noexcept {
        return sparse_compatible;
    }

    [[nodiscard]] vk::MemoryLocation Location() const noexcept {
        return buffer.Location();
    }

    [[nodiscard]] bool IsRegionUsed(u64 offset, u64 size) const noexcept {
        return tracker.IsUsed(offset, size);
    }

    void MarkUsage(u64 offset, u64 size) noexcept;

    void ResetUsageTracking() noexcept {
        tracker.Reset();
    }

    [[nodiscard]] u64 LastUsageTick() const noexcept {
        return last_usage_tick;
    }

    operator VkBuffer() const noexcept {
        return *buffer;
    }

private:
    struct BufferView {
        u32 offset;
        u32 size;
        VideoCore::Surface::PixelFormat format;
        vk::BufferView handle;
    };

    const Device* device{};
    Scheduler* scheduler{};
    vk::Buffer buffer;
    std::vector<BufferView> views;
    size_t last_view{}; ///< Index of the view View returned last
    VideoCommon::UsageTracker tracker;
    VkDeviceAddress device_address{};
    u64 last_usage_tick{};
    bool is_null{};
    bool sparse_compatible{};
};

class QuadArrayIndexBuffer;
class QuadStripIndexBuffer;

/// docs/draw-path-plan.md 29 (PD-2 E1, policy buffer_commands): under staged or verify, inside a draw scope
/// (BeginDrawCommands/EndDrawCommands, opened by the graphics pipeline around the buffer side), every command this runtime
/// records into the scheduler is written into a packet (video_core/buffer_commands.h) and replayed in order at the end of
/// the scope or before any other scheduler entry (the scheduler's gate calls FlushPending). Outside a scope, and under
/// direct, it records as before.
using WfiSyncTarget = VideoCommon::RenderView::WfiSyncTarget<VkBuffer>;

/// docs/critical-path-study.md 10.48 (e2_buffer_handoff): the buffer side of one posted draw, in its slot.
using BufferDrawRecord =
    VideoCommon::E2BufferHandoff::BufferDrawRecord<Tegra::Engines::Maxwell3D::Regs::MaxShaderStage>;

class BufferCacheRuntime final : public VideoCommon::BufferCommands::PendingHook {
    friend Buffer;

    using PrimitiveTopology = Tegra::Engines::Maxwell3D::Regs::PrimitiveTopology;
    using IndexFormat = Tegra::Engines::Maxwell3D::Regs::IndexFormat;

public:
    explicit BufferCacheRuntime(const Device& device_, MemoryAllocator& memory_manager_,
                                Scheduler& scheduler_, StagingBufferPool& staging_pool_,
                                GuestDescriptorQueue& guest_descriptor_queue,
                                ComputePassDescriptorQueue& compute_pass_descriptor_queue,
                                DescriptorPool& descriptor_pool);

    void TickFrame(Common::SlotVector<Buffer>& slot_buffers) noexcept;

    u64 CurrentTick();
    bool RetainCommandBuffer(Buffer& buffer);
    /// docs/critical-path-study.md 10.48 item 2 (e2_buffer_handoff): moves a deleted buffer into render_buffer_retention
    /// and returns true; false (nothing moved) with the policy off. Under the buffer cache's mutex.
    bool RetainForRender(Buffer& buffer);
    /// Set once by the rasterizer, before any draw, when e2_buffer_handoff is in effect (render_thread=on): from then on
    /// deleted buffers go to the retention, which reads the render thread's progress through these.
    void StartBufferHandoff(const void* channel, u64 (*posted)(const void*), u64 (*played)(const void*));
    /// E, inside its half of a posted draw (e2_buffer_handoff): the buffer descriptors and the index and vertex binds go
    /// into `record` instead of the guest descriptor queue and the draw's command packet. Null outside the half.
    void SetDrawRecord(BufferDrawRecord* record) noexcept {
        draw_record = record;
    }
    /// R, at the join of its half (e2_buffer_handoff): the index and vertex binds of E's record, through the same
    /// recording (and index bind shortcut) as a replayed packet.
    void ReplayBufferRecord(const BufferDrawRecord& record);
    /// Shutdown only, after the render thread stopped and the device idled (renderer DrainWorker): destroys what the
    /// retention still holds.
    void ClearRenderBufferRetention();
    void PinWfiTargets(std::span<const WfiSyncTarget> targets) { wfi_retention.Pin(targets); }
    void RecordWfiTargets(std::span<const WfiSyncTarget> targets);
    VideoCommon::CmdDiag::AllocationPin<Buffer, VkBuffer> command_pin;


    bool IsFree(u64 tick);

    void Wait(u64 tick);

    /// docs/draw-path-plan.md 32.42 (LW-2 step a): waits for the tick of a list page copy its producer already flushed,
    /// on the master semaphore only (no scheduler wait, no flush). False, with an error line, when the tick is not
    /// submitted yet: the caller downloads the page instead.
    [[nodiscard]] bool WaitSubmittedListCopyTick(u64 tick);

    void Finish();

    /// docs/draw-path-plan.md 32.186 (native_read_back=trap-async): submits what was recorded, without waiting, and
    /// returns the tick of that submission. The recording thread only (as Finish).
    [[nodiscard]] u64 SubmitForHostRead();

    /// Waits for the device to reach a submitted tick, on the master semaphore only (no Flush, no cap): any thread, the
    /// reading guest thread included.
    void WaitForHostRead(u64 tick);

    /// docs/draw-path-plan.md 32.188 (trap-early): the newest tick the device reached, asked of it now (the master
    /// semaphore's counter, never the render thread's cap: a read download's staging is the entry's alone). Any thread.
    [[nodiscard]] u64 HostReadDoneTick();

    u64 GetDeviceLocalMemory() const;

    u64 GetDeviceMemoryUsage() const;

    bool CanReportMemoryUsage() const;

    u32 GetUniformBufferAlignment() const;

    u32 GetStorageBufferAlignment() const;

    /// maxStorageBufferRange; the cache narrows it to what a u32 Binding::size can hold.
    u64 GetMaxStorageBufferRange() const;

    [[nodiscard]] StagingBufferRef UploadStagingBuffer(size_t size);

    [[nodiscard]] StagingBufferRef DownloadStagingBuffer(size_t size, bool deferred = false);

    bool CanReorderUpload(const Buffer& buffer, std::span<const VideoCommon::BufferCopy> copies);

    void FreeDeferredStagingBuffer(StagingBufferRef& ref);

    /// EDEN_LIST_DIAG blkcmp: see StagingBufferPool::IsCoherent / Invalidate.
    [[nodiscard]] VideoCommon::ListDiag::StagingState StagingCoherence(const StagingBufferRef& ref);
    void InvalidateStaging(const StagingBufferRef& ref);

    void PreCopyBarrier();

    void CopyBuffer(VkBuffer dst_buffer, VkBuffer src_buffer,
                    std::span<const VideoCommon::BufferCopy> copies, bool barrier,
                    bool can_reorder_upload = false);

    void PostCopyBarrier();

    void ClearBuffer(VkBuffer dest_buffer, u32 offset, size_t size, u32 value);

    void BindIndexBuffer(PrimitiveTopology topology, IndexFormat index_format, u32 num_indices,
                         u32 base_vertex, VkBuffer buffer, u32 offset, u32 size);

    void BindQuadIndexBuffer(PrimitiveTopology topology, u32 first, u32 count);

    void BindVertexBuffer(u32 index, VkBuffer buffer, u32 offset, u32 size, u32 stride);

    void BindVertexBuffers(VideoCommon::HostBindings<Buffer>& bindings);

    void BindTransformFeedbackBuffer(u32 index, VkBuffer buffer, u32 offset, u32 size);

    void BindTransformFeedbackBuffers(VideoCommon::HostBindings<Buffer>& bindings);

    std::span<u8> BindMappedUniformBuffer([[maybe_unused]] size_t stage,
                                          [[maybe_unused]] u32 binding_index,
                                          u32 size) {
        const StagingBufferRef ref = staging_pool.Request(size, MemoryUsage::Upload);
        AddBufferDescriptor(ref.buffer, ref.device_address, static_cast<u32>(ref.offset), size);
        return ref.mapped_span;
    }

    [[nodiscard]] VkDeviceSize SparseAlignmentFor(bool sparse_compatible) const noexcept {
        if (!sparse_compatible || !multi_range_buffers.use_sparse) {
            return 0;
        }
        return multi_range_buffers.block_size;
    }

    [[nodiscard]] bool PrefersSparseSources() const noexcept {
        return multi_range_buffers.use_sparse;
    }

    void ResetMultiRange() noexcept {
        multi_range_sources.clear();
        multi_range_total = 0;
    }

    void PushMultiRangeSource(const Buffer& buffer, u32 offset, u32 size) {
        const vk::MemoryLocation location = buffer.Location();
        multi_range_sources.push_back(MultiRangeSource{
            .handle = buffer.Handle(),
            .memory = location.memory,
            .memory_offset = location.offset,
            .offset = offset,
            .size = size,
            .write_tick = buffer.getWriteTick(),
            .memory_type = location.memory_type,
        });
        multi_range_total += size;
    }

    void BeginStorageBatch(bool native) {
        grouped_storage = native;
        storage_batch.clear();
    }

    [[nodiscard]] bool UseGroupedStorage() const noexcept { return grouped_storage; }

    void FlushStorageWrites();

    bool BindMultiRangeStorageBuffer(u64 key, bool is_written, u32 offset = 0, u32 size = 0);

    void InvalidateMultiRange(u64 key) {
        multi_range_buffers.Invalidate(key);
    }

    void OnBufferDeleted(const Buffer& buffer) {
        multi_range_buffers.DropOwner(scheduler, buffer.Handle());
    }

    void BindUniformBuffer(const Buffer& buffer, u32 offset, u32 size) {
        BindBuffer(buffer, offset, size);
    }

    void BindStorageBuffer(const Buffer& buffer, u32 offset, u32 size,
                           [[maybe_unused]] bool is_written) {
        BindBuffer(buffer, offset, size);
    }

    void BindTextureBuffer(Buffer& buffer, u32 offset, u32 size,
                           VideoCore::Surface::PixelFormat format) {
        if (draw_record != nullptr) [[unlikely]] {
            // A posted draw has no texel buffers (they keep the draw lent); the record has no room for one.
            RefuseRecord("a texel buffer");
        }
        if (buffer.Handle() == VK_NULL_HANDLE) {
            guest_descriptor_queue.AddTexelBuffer(VK_NULL_HANDLE, 0, 0, VK_WHOLE_SIZE,
                                                  VK_FORMAT_UNDEFINED);
            return;
        }
        // A descriptor buffer takes the address, not a buffer view: none is created then.
        const VkBufferView view = guest_descriptor_queue.UsesDescriptorBuffer()
                                      ? VK_NULL_HANDLE
                                      : buffer.View(offset, size, format);
        guest_descriptor_queue.AddTexelBuffer(view, buffer.DeviceAddress(), offset, size,
                                              TexelBufferFormat(format));
    }

    bool ShouldLimitDynamicStorageBuffers() const {
        return limit_dynamic_storage_buffers;
    }

    u32 GetMaxDynamicStorageBuffers() const {
        return max_dynamic_storage_buffers;
    }

    /// PD-2 E1: the draw scope. No-ops under buffer_commands=direct (and under staged or verify refused by
    /// draw_sides=parallel).
    void BeginDrawCommands();
    void EndDrawCommands();
    /// docs/draw-path-plan.md 29 (PD-2 E4b, render_thread=on): the draw scope closed on E without a replay, its commands
    /// moved into `out`; ReplayDetached records them on the render thread at the draw's place (scheduler only: no state
    /// of this runtime is touched but the executor's).
    bool DetachDrawCommands(VideoCommon::BufferCommands::Packet& out);
    /// Set once by the rasterizer under render_thread=on (before any draw): Arm and Disarm leave the scheduler alone,
    /// and a full packet grows instead of being replayed from E's half (PD2-E4-B2).
    bool posting{};
    void StartPosting() {
        posting = true;
        command_stager.SetGrowOnly(true);
    }
    /// PD2-E4-B3: around E's half of a posted draw, a multi-range retirement at its limit waits for no tick.
    void SetDeferRetireWaits(bool defer) noexcept {
        multi_range_buffers.defer_waits = defer;
    }
    /// PD2-E4-B2: whether FlushStorageWrites would record the scatter of written grouped storage (copies after the draw).
    [[nodiscard]] bool HasStorageScatter() const noexcept {
        for (const auto& entry : storage_batch) {
            if (entry.written && !entry.ref.sparse) {
                return true;
            }
        }
        return false;
    }
    /// AUD-D1 (docs/draw-path-plan.md 32.52, 32.53): whether a draw scope is open, i.e. buffer commands go to a packet the
    /// render thread records later, not to the scheduler now.
    [[nodiscard]] bool CommandsOpen() const noexcept {
        return command_stager.Open();
    }
    /// Whether a staged packet waits for its replay (the render thread's gate on E flushes it after a catch-up).
    [[nodiscard]] bool CommandsPending() const noexcept {
        return command_stager.Pending();
    }
    void ReplayDetached(const VideoCommon::BufferCommands::Packet& packet, std::span<const VkBuffer> joins,
                        u64 number);
    /// The scheduler's gate: replay the pending packet now (a caller outside it reached the scheduler).
    void FlushPending(VideoCommon::BufferCommands::FlushReason reason) override;

    /// Closes the draw scope on every way out of the draw (an exception included); End() closes it earlier.
    class DrawCommandsScope {
    public:
        explicit DrawCommandsScope(BufferCacheRuntime& runtime_) : runtime{runtime_} {
            runtime.BeginDrawCommands();
        }
        ~DrawCommandsScope();
        DrawCommandsScope(const DrawCommandsScope&) = delete;
        DrawCommandsScope& operator=(const DrawCommandsScope&) = delete;
        void End() {
            ended = true;
            runtime.EndDrawCommands();
        }
        /// PD-2 E4b: closes the scope without a replay (DetachDrawCommands).
        bool Detach(VideoCommon::BufferCommands::Packet& out) {
            ended = true;
            return runtime.DetachDrawCommands(out);
        }

    private:
        BufferCacheRuntime& runtime;
        bool ended{};
    };

private:
    VideoCommon::RenderView::WfiTargetRetention<VkBuffer, Buffer> wfi_retention;
    struct CommandExecutor;
    /// Every recording site: the call is staged inside a draw scope, recorded through CommandExecutor otherwise.
    template <class Call>
    void Emit(Call&& call);
    /// A path that records into the scheduler itself (compute passes, the quad table): the pending packet goes first.
    void FlushBeforeDirect(VideoCommon::BufferCommands::FlushReason reason);
    void NoteReplay(const VideoCommon::BufferCommands::ReplayResult& result);

    void BindBuffer(const Buffer& buffer, u32 offset, u32 size) {
        const VkBuffer handle = buffer.Handle();
        if (handle == VK_NULL_HANDLE) {
            AddBufferDescriptor(handle, 0, 0, VK_WHOLE_SIZE);
        } else {
            AddBufferDescriptor(handle, buffer.DeviceAddress(), offset, size);
        }
    }

    /// Every buffer descriptor of this runtime: into E's record inside its half of a posted draw (e2_buffer_handoff),
    /// into the guest descriptor queue otherwise (the render thread writes the record's into the queue the same way).
    void AddBufferDescriptor(VkBuffer handle, VkDeviceAddress address, VkDeviceSize offset, VkDeviceSize size) {
        if (draw_record != nullptr) [[unlikely]] {
            draw_record->AddDescriptor(std::bit_cast<u64>(handle), address, offset, size);
            return;
        }
        guest_descriptor_queue.AddBuffer(handle, address, offset, size);
    }
    /// A bind E's record cannot hold inside a posted draw's half: counted (the line's "must be 0") and thrown, so the
    /// draw fails loudly (TryPostDraw logs it) instead of binding through the queue R owns.
    [[noreturn]] void RefuseRecord(const char* what);
    void CollectRenderBuffers(bool refresh);

    VkFormat TexelBufferFormat(VideoCore::Surface::PixelFormat format) const;

    void ReserveNullBuffer();
    vk::Buffer CreateNullBuffer();

    const Device& device;
    MemoryAllocator& memory_allocator;
    Scheduler& scheduler;
    StagingBufferPool& staging_pool;
    GuestDescriptorQueue& guest_descriptor_queue;

    std::shared_ptr<QuadArrayIndexBuffer> quad_array_index_buffer;
    std::shared_ptr<QuadStripIndexBuffer> quad_strip_index_buffer;

    vk::Buffer null_buffer;

    std::unique_ptr<Uint8Pass> uint8_pass;
    QuadIndexedPass quad_index_pass;

    struct StorageBatchEntry {
        u64 key{};
        MultiRangeRef ref;
        std::vector<MultiRangeSource> sources;
        bool written{};
    };
    std::vector<StorageBatchEntry> storage_batch;
    bool grouped_storage{};

    MultiRangeBufferCache multi_range_buffers;
    boost::container::small_vector<MultiRangeSource, 16> multi_range_sources;
    VkDeviceSize multi_range_total{};

    bool limit_dynamic_storage_buffers = false;
    u32 max_dynamic_storage_buffers = (std::numeric_limits<u32>::max)();

    VideoCommon::BufferCommands::Stager command_stager;

    /// docs/critical-path-study.md 10.48 (e2_buffer_handoff); off: null, false and empty.
    BufferDrawRecord* draw_record{};
    bool buffer_handoff{};
    const void* handoff_channel{};
    u64 (*handoff_posted)(const void*){};
    u64 (*handoff_played)(const void*){};
    VideoCommon::E2BufferHandoff::RenderBufferRetention<Buffer> render_buffer_retention;
};

struct BufferCacheParams {
    using Runtime = Vulkan::BufferCacheRuntime;
    using Buffer = Vulkan::Buffer;
    using Async_Buffer = Vulkan::StagingBufferRef;
    using MemoryTracker = VideoCommon::MemoryTrackerBase<Tegra::MaxwellDeviceMemoryManager>;

    static constexpr bool IS_OPENGL = false;
    static constexpr bool HAS_PERSISTENT_UNIFORM_BUFFER_BINDINGS = false;
    static constexpr bool HAS_FULL_INDEX_AND_PRIMITIVE_SUPPORT = false;
    static constexpr bool NEEDS_BIND_UNIFORM_INDEX = false;
    static constexpr bool NEEDS_BIND_STORAGE_INDEX = false;
    static constexpr bool USE_MEMORY_MAPS = true;
    static constexpr bool SEPARATE_IMAGE_BUFFER_BINDINGS = false;
    static constexpr bool USE_MEMORY_MAPS_FOR_UPLOADS = true;
};

using BufferCache = VideoCommon::BufferCache<BufferCacheParams>;

} // namespace Vulkan

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <limits>
#include <optional>

#include <boost/container/small_vector.hpp>

#include "video_core/page_ledger.h"
#include "video_core/buffer_cache/buffer_cache_base.h"
#include "video_core/buffer_cache/memory_tracker_base.h"
#include "video_core/buffer_cache/usage_tracker.h"
#include "video_core/buffer_commands.h"
#include "video_core/list_diag/counters.h"
#include "video_core/engines/maxwell_3d.h"
#include <array>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "video_core/renderer_vulkan/vk_compute_pass.h"
#include "video_core/renderer_vulkan/vk_master_semaphore.h"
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

    [[nodiscard]] u64 CurrentTick() const noexcept {
        return master_semaphore.CurrentTick();
    }
    bool RetainCommandBuffer(Buffer& buffer);
    void PinWfiTargets(std::span<const WfiSyncTarget> targets) { wfi_retention.Pin(targets); }
    void RecordWfiTargets(std::span<const WfiSyncTarget> targets);
    void ReleaseHandleTableSources(std::span<const WfiSyncTarget> targets, u64 recorded_tick) {
        // A zero tick cancels the reference and preserves any other recorded uses.
        wfi_retention.RecordedTargets(targets, recorded_tick);
    }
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

    std::span<u8> BindMappedUniformBuffer(size_t stage, u32 binding_index, u32 size,
                                          DAddr keep_device_addr = 0, u32 guest_slot = 0) {
        (void)binding_index;
        const StagingBufferRef ref = staging_pool.Request(size, MemoryUsage::Upload);
        guest_descriptor_queue.AddBuffer(ref.buffer, ref.device_address,
                                         static_cast<u32>(ref.offset), size);
        if (Core::Policy::Session().uniform_keep_reuse != Core::Policy::UniformKeepReuse::Off &&
            keep_device_addr != 0 && stage < VideoCommon::NUM_STAGES &&
            guest_slot < VideoCommon::NUM_GRAPHICS_UNIFORM_BUFFERS) {
            KeptUniform& k = kept_uniforms[stage][guest_slot];
            k.buffer = ref.buffer;
            k.device_address = ref.device_address;
            k.offset = static_cast<u32>(ref.offset);
            k.size = size;
            k.guest_device_addr = keep_device_addr;
            k.tick = CurrentTick();
            k.valid = true;
        }
        return ref.mapped_span;
    }

    void RecordKeptUniformShadow(size_t stage, u32 guest_slot, std::span<const u8> bytes) {
        if (stage >= VideoCommon::NUM_STAGES ||
            guest_slot >= VideoCommon::NUM_GRAPHICS_UNIFORM_BUFFERS) {
            return;
        }
        KeptUniform& k = kept_uniforms[stage][guest_slot];
        k.shadow_bytes.assign(bytes.begin(), bytes.end());
    }

    [[nodiscard]] bool RebindKeptUniform(size_t stage, u32 guest_slot, DAddr device_addr,
                                         u32 size) {
        if (stage >= VideoCommon::NUM_STAGES ||
            guest_slot >= VideoCommon::NUM_GRAPHICS_UNIFORM_BUFFERS) {
            return false;
        }
        const KeptUniform& k = kept_uniforms[stage][guest_slot];
        if (!k.valid || k.guest_device_addr != device_addr || k.size != size ||
            k.tick != CurrentTick()) {
            return false;
        }
        guest_descriptor_queue.AddBuffer(k.buffer, k.device_address, k.offset, size);
        return true;
    }

    [[nodiscard]] bool VerifyKeptUniform(size_t stage, u32 guest_slot, DAddr device_addr,
                                         std::span<const u8> guest_bytes,
                                         bool& comparable) const {
        comparable = false;
        if (stage >= VideoCommon::NUM_STAGES ||
            guest_slot >= VideoCommon::NUM_GRAPHICS_UNIFORM_BUFFERS) {
            return true;
        }
        const KeptUniform& k = kept_uniforms[stage][guest_slot];
        if (!k.valid || k.guest_device_addr != device_addr || k.size != guest_bytes.size() ||
            k.tick != CurrentTick() || k.shadow_bytes.size() != guest_bytes.size()) {
            return true;
        }
        comparable = true;
        return std::memcmp(k.shadow_bytes.data(), guest_bytes.data(), guest_bytes.size()) == 0;
    }

    void EnableUniformPool() {
        (void)UniformPoolBetterHash();
        uniform_pool = std::make_unique<UniformPool>();
    }

    void NoteUniformPoolCopy(u32 size) {
        uniform_pool->copied += size;
    }

    bool BindPooledUniform(DAddr addr, u32 size) {
        const auto* entry = FindPooledUniform(addr, size);
        if (!entry) {
            return false;
        }
        guest_descriptor_queue.AddBuffer(entry->buffer, entry->device_address, entry->offset, size);
        return true;
    }

    std::span<const u8> PooledUniformShadow(DAddr addr, u32 size) {
        const auto* entry = FindPooledUniform(addr, size);
        return entry ? std::span<const u8>{entry->shadow_bytes} : std::span<const u8>{};
    }

    std::span<u8> CopyPooledUniform(DAddr addr, u32 size) {
        const StagingBufferRef ref = staging_pool.Request(size, MemoryUsage::Upload);
        const auto offset = static_cast<u32>(ref.offset);
        guest_descriptor_queue.AddBuffer(ref.buffer, ref.device_address, offset, size);
        auto& pool = *uniform_pool;
        const u64 tick = CurrentTick();
        if (pool.tick != tick) {
            ClearUniformPool();
            pool.tick = tick;
        }
        const size_t slot = UniformPoolSlot(addr, size);
        auto& entry = pool.entries[slot];
        pool.evictions += entry.valid && (entry.guest_device_addr != addr || entry.size != size);
        entry.buffer = ref.buffer;
        entry.device_address = ref.device_address;
        entry.offset = offset;
        entry.size = size;
        entry.guest_device_addr = addr;
        entry.valid = true;
        pool.pages.Add(slot, addr, size);
        NoteUniformPoolCopy(size);
        return ref.mapped_span;
    }

    void RecordPooledUniformShadow(DAddr addr, u32 size, std::span<const u8> bytes) {
        auto& shadow = uniform_pool->entries[UniformPoolSlot(addr, size)].shadow_bytes;
        shadow.assign(bytes.begin(), bytes.end());
    }

    void InvalidateUniformPoolRange(DAddr addr, DAddr end) {
        auto& pool = *uniform_pool;
        VideoCommon::UniformKeepPages::SlotMask candidates{};
        const auto answer = pool.pages.Candidates(addr, end - addr, candidates);
        const auto remove = [&](size_t slot) {
            auto& entry = pool.entries[slot];
            if (entry.valid && entry.guest_device_addr < end &&
                addr < entry.guest_device_addr + entry.size) {
                // Drop only the lookup. The allocator retains the upload until its GPU tick completes.
                entry.valid = false;
                pool.pages.Remove(slot);
            }
        };
        if (answer == VideoCommon::UniformKeepPages::Answer::Doubt) {
            for (size_t slot = 0; slot < pool.entries.size(); ++slot) {
                remove(slot);
            }
        } else {
            VideoCommon::UniformKeepIndex::ForEachSlot(candidates, remove);
        }
    }

    void ClearUniformPool() {
        if (uniform_pool) {
            for (auto& entry : uniform_pool->entries) {
                entry.valid = false;
            }
            uniform_pool->pages.Clear();
        }
    }

    void LogUniformPool() const {
        if (uniform_pool) {
            const auto& pool = *uniform_pool;
            LOG_INFO(HW_GPU, "[UniformKeep] pool hits={} hit_bytes={} copied_bytes={} evictions={}",
                     pool.hits, pool.hit_bytes, pool.copied, pool.evictions);
        }
    }

    void InvalidateKeptUniforms() noexcept {
        for (auto& stage_slots : kept_uniforms) {
            for (auto& k : stage_slots) {
                k.valid = false;
                k.size = 0;
            }
        }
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
            guest_descriptor_queue.AddBuffer(handle, 0, 0, VK_WHOLE_SIZE);
        } else {
            guest_descriptor_queue.AddBuffer(handle, buffer.DeviceAddress(), offset, size);
        }
    }

    VkFormat TexelBufferFormat(VideoCore::Surface::PixelFormat format) const;

    void ReserveNullBuffer();
    vk::Buffer CreateNullBuffer();

    struct KeptUniform {
        decltype(StagingBufferRef::buffer) buffer{};
        decltype(StagingBufferRef::device_address) device_address{};
        u32 offset{};
        u32 size{};
        DAddr guest_device_addr{};
        u64 tick{};
        bool valid{};
        std::vector<u8> shadow_bytes;
    };

    struct UniformPool {
        static constexpr size_t Slots = 64;
        std::array<KeptUniform, Slots> entries{};
        VideoCommon::UniformKeepPages pages;
        u64 tick{};
        u64 hits{};
        u64 hit_bytes{};
        u64 copied{};
        u64 evictions{};
    };

    static bool UniformPoolBetterHash() noexcept {
        static const bool better_hash = [] {
            const char* const raw = std::getenv("EDEN_UNIFORM_POOL_HASH");
            if (raw == nullptr || raw[0] == '\0' || (raw[0] == '0' && raw[1] == '\0')) {
                return false;
            }
            if (raw[0] == '1' && raw[1] == '\0') {
                LOG_INFO(HW_GPU,
                         "[UniformKeep] EDEN_UNIFORM_POOL_HASH=1 (experiment): using folded 6-bit address/size hash "
                         "for uniform pool");
                return true;
            }
            LOG_ERROR(HW_GPU,
                      "[UniformKeep] invalid EDEN_UNIFORM_POOL_HASH='{}' (expected 0 or 1); using default hash", raw);
            return false;
        }();
        return better_hash;
    }

    static size_t UniformPoolSlot(DAddr addr, u32 size) noexcept {
        static_assert((UniformPool::Slots & (UniformPool::Slots - 1)) == 0);
        if (UniformPoolBetterHash()) [[unlikely]] {
            const u64 folded = (addr >> 4) ^ (addr >> 10) ^ (addr >> 16) ^ (addr >> 22) ^ (addr >> 28) ^
                               (static_cast<u64>(size) >> 4);
            return static_cast<size_t>(folded) & (UniformPool::Slots - 1);
        }
        return ((addr >> 4) ^ (addr >> 15) ^ size) % UniformPool::Slots;
    }

    const KeptUniform* FindPooledUniform(DAddr addr, u32 size) {
        auto& pool = *uniform_pool;
        const auto& entry = pool.entries[UniformPoolSlot(addr, size)];
        if (pool.tick != CurrentTick() || !entry.valid || entry.guest_device_addr != addr ||
            entry.size != size) {
            return nullptr;
        }
        ++pool.hits;
        pool.hit_bytes += size;
        return &entry;
    }

    std::unique_ptr<UniformPool> uniform_pool;
    const Device& device;
    MemoryAllocator& memory_allocator;
    Scheduler& scheduler;
    const MasterSemaphore& master_semaphore;
    StagingBufferPool& staging_pool;
    GuestDescriptorQueue& guest_descriptor_queue;
    std::array<std::array<KeptUniform, VideoCommon::NUM_GRAPHICS_UNIFORM_BUFFERS>,
               VideoCommon::NUM_STAGES>
        kept_uniforms{};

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

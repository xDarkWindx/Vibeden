// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <climits>
#include <atomic>
#include <vector>

#include "common/common_types.h"

#include "video_core/list_diag/counters.h"
#include "video_core/staging_invalidate.h"
#include "video_core/render_thread.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {

class Device;
class Scheduler;

struct StagingBufferRef {
    VkBuffer buffer;
    VkDeviceAddress device_address;
    VkDeviceSize offset;
    std::span<u8> mapped_span;
    MemoryUsage usage;
    u32 log2_level;
    u64 index;
    /// Immutable copy made when the buffer was created (docs/gpu-contract-inventory.md 7.7.4). Invalidating a
    /// download reads only this, never the pool; Absent for the stream buffer and non-download refs.
    VideoCommon::InvalidateDescriptor<VkDeviceMemory> invalidate{};
};

class StagingBufferPool {
public:
    static constexpr size_t NUM_SYNCS = 16;

    explicit StagingBufferPool(const Device& device, MemoryAllocator& memory_allocator,
                               Scheduler& scheduler);
    ~StagingBufferPool();

    StagingBufferRef Request(size_t size, MemoryUsage usage, bool deferred = false);
    void FreeDeferred(StagingBufferRef& ref);

    /// EDEN_LIST_DIAG blkcmp (docs/list-diag-design.md, 3.8.10): whether the memory behind a staging buffer is
    /// host coherent, and the invalidation that reading it after the GPU wrote it needs when it is not.
    /// Reads the ref's descriptor, not the pool. Three states (VideoCommon::ListDiag::StagingState): coherent, not
    /// coherent (the caller then invalidates), or NotFound (descriptor absent: nothing shows that the mapped span is
    /// valid, so the caller must not read it).
    [[nodiscard]] static VideoCommon::ListDiag::StagingState Coherence(const StagingBufferRef& ref);
    /// Requires GPU completion. Thread-safe by construction: touches no pool or allocator state except the
    /// one-shot log flag. Coherent: nothing; not coherent: vkInvalidateMappedMemoryRanges on the descriptor's range.
    /// An absent descriptor or a failing API call is fatal (declared invariant, no recovery).
    void Invalidate(const StagingBufferRef& ref);

    [[nodiscard]] VkBuffer StreamBuf() const noexcept {
        return *stream_buffer;
    }

    void TickFrame();

    /// Lote A (docs/architecture-plan.md 14, A3): frees every idle entry of the three caches at once (the sweep of
    /// TickFrame is 16 per level per frame), for a guest buffer that ran out of memory. Entries the GPU still uses and
    /// deferred ones (tick == max) stay. Returns how many were freed. Never waits for the GPU.
    size_t ReleaseIdleBuffers();

    /// docs/draw-path-plan.md 29.7 (PD2-E4-B1, render_thread=on) and 32.16 (PD2-E5-S1): E's buffer uploads and the
    /// render thread's texture uploads share this pool. When on_owner is supplied, the stream buffer (disjoint from
    /// the three caches) stays lock-free for that owner thread; R, any other thread, fallback and cache methods take
    /// the pool's mutex.
    void Share(bool (*on_owner)(const void*) noexcept = nullptr, const void* context = nullptr) noexcept {
        guard.Share(on_owner, context);
    }

private:
    VideoCommon::RenderThread::SharedGuard guard;
    struct StreamBufferCommit {
        size_t upper_bound;
        u64 tick;
    };

    struct StagingBuffer {
        vk::Buffer buffer;
        VkDeviceAddress device_address;
        std::span<u8> mapped_span;
        MemoryUsage usage;
        u32 log2_level;
        u64 index;
        u64 tick = 0;
        bool deferred{};
        VideoCommon::InvalidateDescriptor<VkDeviceMemory> invalidate{};

        StagingBufferRef Ref() const noexcept {
            return {
                .buffer = *buffer,
                .device_address = device_address,
                .offset = 0,
                .mapped_span = mapped_span,
                .usage = usage,
                .log2_level = log2_level,
                .index = index,
                .invalidate = invalidate,
            };
        }
    };

    struct StagingBuffers {
        std::vector<StagingBuffer> entries;
        size_t delete_index = 0;
        size_t iterate_index = 0;
    };

    static constexpr size_t NUM_LEVELS = sizeof(size_t) * CHAR_BIT;
    using StagingBuffersCache = std::array<StagingBuffers, NUM_LEVELS>;

    std::optional<StagingBufferRef> TryGetStreamBuffer(size_t size);

    bool AreRegionsActive(size_t region_begin, size_t region_end) const;

    StagingBufferRef GetStagingBuffer(size_t size, MemoryUsage usage, bool deferred = false);

    std::optional<StagingBufferRef> TryGetReservedBuffer(size_t size, MemoryUsage usage,
                                                         bool deferred);

    StagingBufferRef CreateStagingBuffer(size_t size, MemoryUsage usage, bool deferred);

    StagingBuffersCache& GetCache(MemoryUsage usage);

    void ReleaseCache(MemoryUsage usage);

    void ReleaseLevel(StagingBuffersCache& cache, size_t log2);
    size_t Region(size_t iter) const noexcept {
        return iter / region_size;
    }

    const Device& device;
    MemoryAllocator& memory_allocator;
    Scheduler& scheduler;

    vk::Buffer stream_buffer;
    VkDeviceAddress stream_buffer_address{};
    std::span<u8> stream_pointer;
    VkDeviceSize stream_buffer_size;
    VkDeviceSize region_size;

    size_t iterator = 0;
    size_t used_iterator = 0;
    size_t free_iterator = 0;
    std::array<u64, NUM_SYNCS> sync_ticks{};

    StagingBuffersCache device_local_cache;
    StagingBuffersCache upload_cache;
    StagingBuffersCache download_cache;

    size_t current_delete_level = 0;
    u64 buffer_index = 0;
    u64 unique_ids{};
    std::atomic<bool> download_coherence_logged{}; // Pool lifetime is one emulation session.
};

} // namespace Vulkan

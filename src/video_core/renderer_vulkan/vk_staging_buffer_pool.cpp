// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <utility>
#include <vector>

#include <fmt/ranges.h>

#include "common/alignment.h"
#include "common/assert.h"
#include "common/bit_util.h"
#include "common/common_types.h"
#include "common/literals.h"
#include "common/logging.h"
#include "video_core/back_thread_stats.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_staging_buffer_pool.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {
namespace {

using namespace Common::Literals;

// Maximum potential alignment of a Vulkan buffer
constexpr VkDeviceSize MAX_ALIGNMENT = 256;

// Stream buffer size in bytes
// *NIX drivers are more sensitive to increased buffers for streaming.
// Windows ones however, can intake bigger buffers and generally do not OOM.
// - GTX 960 on Windows will not OOM with 256mib
// - GT 1030 on ^NIX will OOM with 256mib
#if defined(__FreeBSD__)
constexpr VkDeviceSize MAX_STREAM_BUFFER_SIZE = 128_MiB;
#else
constexpr VkDeviceSize MAX_STREAM_BUFFER_SIZE = 256_MiB;
#endif

size_t GetStreamBufferSize(const Device& device) {
    if (!device.HasDebuggingToolAttached()) {
        return MAX_STREAM_BUFFER_SIZE;
    }

    VkDeviceSize size{0};
    bool has_device_local_host_visible_heap{};
    ForEachDeviceLocalHostVisibleHeap(device, [&size, &has_device_local_host_visible_heap](
                                                  size_t index, VkMemoryHeap& heap) {
        has_device_local_host_visible_heap = true;
        size = (std::max)(size, heap.size);
    });
    if (has_device_local_host_visible_heap) {
        // If rebar is not supported, cut the max heap size to 40%. This will allow 2 captures to be
        // loaded at the same time in RenderDoc. If rebar is supported, this shouldn't be an issue
        // as the heap will be much larger.
        if (size <= MAX_STREAM_BUFFER_SIZE) {
            size = size * 40 / 100;
        }
    } else {
        size = MAX_STREAM_BUFFER_SIZE;
    }
    return (std::min)(Common::AlignUp(size, MAX_ALIGNMENT), MAX_STREAM_BUFFER_SIZE);
}
} // Anonymous namespace

StagingBufferPool::StagingBufferPool(const Device& device_, MemoryAllocator& memory_allocator_,
                                     Scheduler& scheduler_)
    : device{device_}, memory_allocator{memory_allocator_}, scheduler{scheduler_},
      stream_buffer_size{GetStreamBufferSize(device)}, region_size{stream_buffer_size /
                                                                   StagingBufferPool::NUM_SYNCS} {
    VkBufferCreateInfo stream_ci = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .size = stream_buffer_size,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
                 VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
    };
    if (device.IsExtTransformFeedbackSupported()) {
        stream_ci.usage |= VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT;
    }
    if (device.IsBufferDeviceAddressSupported()) {
        stream_ci.usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    }
    stream_buffer = memory_allocator.CreateBuffer(stream_ci, MemoryUsage::Stream);
    if (device.HasDebuggingToolAttached()) {
        stream_buffer.SetObjectNameEXT("Stream Buffer");
    }
    if (device.IsBufferDeviceAddressSupported()) {
        stream_buffer_address = device.GetLogical().GetBufferDeviceAddress(*stream_buffer);
    }
    stream_pointer = stream_buffer.Mapped();
    ASSERT_MSG(!stream_pointer.empty(), "Stream buffer must be host visible!");
}

StagingBufferPool::~StagingBufferPool() = default;

StagingBufferRef StagingBufferPool::Request(size_t size, MemoryUsage usage, bool deferred) {
    VideoCommon::DrawSides::PoolUse(); // docs/draw-path-plan.md 24 (PD-0): both caches take from this pool
    if (VideoCommon::RenderThread::RouteStagingRequest(guard.Shared(), guard.OnStreamOwner(), deferred,
                                                       usage == MemoryUsage::Upload, size,
                                                       static_cast<size_t>(region_size)) ==
        VideoCommon::RenderThread::StagingRoute::StreamNoLock) {
        if (const std::optional<StagingBufferRef> ref = TryGetStreamBuffer(size)) {
            return *ref;
        }
    }
    const auto shared_lock = guard.Lock(); // PD2-E4-B1 / PD2-E5-S1: R, 3rd thread, fallback, or non-stream
    return GetStagingBuffer(size, usage, deferred);
}

void StagingBufferPool::FreeDeferred(StagingBufferRef& ref) {
    const auto shared_lock = guard.Lock(); // PD2-E4-B1: E and the render thread under render_thread=on
    auto& entries = GetCache(ref.usage)[ref.log2_level].entries;
    const auto is_this_one = [&ref](const StagingBuffer& entry) {
        return entry.index == ref.index;
    };
    auto it = std::find_if(entries.begin(), entries.end(), is_this_one);
    ASSERT(it != entries.end());
    ASSERT(it->deferred);
    it->tick = scheduler.CurrentTick();
    it->deferred = false;
}

VideoCommon::ListDiag::StagingState StagingBufferPool::Coherence(const StagingBufferRef& ref) {
    using State = VideoCommon::InvalidateDescriptor<VkDeviceMemory>::State;
    using VideoCommon::ListDiag::StagingState;
    switch (ref.invalidate.state) {
    case State::Coherent:
        return StagingState::Coherent;
    case State::NonCoherent:
        return StagingState::NonCoherent;
    case State::Absent:
        break;
    }
    return StagingState::NotFound; // not "not coherent": the caller cancels instead of reading
}

namespace {
/// The Vulkan side of VideoCommon::InvalidateForRead. Holds a device reference only: no pool, no allocator.
struct InvalidateApi {
    const Device& device;

    std::int64_t InvalidateRange(VkDeviceMemory memory, u64 offset, u64 size) const {
        const VkMappedMemoryRange range{
            .sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,
            .pNext = nullptr,
            .memory = memory,
            .offset = offset,
            .size = size,
        };
        return device.GetDispatchLoader().vkInvalidateMappedMemoryRanges(*device.GetLogical(), 1, &range);
    }

    [[noreturn]] void Fatal(const char* what, std::int64_t code) const {
        UNREACHABLE_MSG("{} (VkResult {})", what, code);
    }
};
} // namespace

void StagingBufferPool::Invalidate(const StagingBufferRef& ref) {
    if (ref.usage == MemoryUsage::Download &&
        !download_coherence_logged.load(std::memory_order_relaxed) &&
        !download_coherence_logged.exchange(true, std::memory_order_relaxed)) {
        LOG_INFO(Render_Vulkan, "download staging: host-coherent={} (memory type {})",
                 ref.invalidate.state == VideoCommon::InvalidateDescriptor<VkDeviceMemory>::State::Coherent
                     ? "sim"
                     : "não",
                 ref.invalidate.memory_type);
    }
    if (ref.invalidate.state == VideoCommon::InvalidateDescriptor<VkDeviceMemory>::State::NonCoherent &&
        VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Upload, VideoCommon::BackStatsSelection::Level::Full)) { // the full download staging line (3.38)
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.download_invalidations, 1);
    }
    InvalidateApi api{device};
    VideoCommon::InvalidateForRead(ref.invalidate, api);
}

void StagingBufferPool::TickFrame() {
    const auto shared_lock = guard.Lock(); // PD2-E4-B1: E and the render thread under render_thread=on
    current_delete_level = (current_delete_level + 1) % NUM_LEVELS;

    ReleaseCache(MemoryUsage::DeviceLocal);
    ReleaseCache(MemoryUsage::Upload);
    ReleaseCache(MemoryUsage::Download);
}

size_t StagingBufferPool::ReleaseIdleBuffers() {
    const auto shared_lock = guard.Lock(); // same contract as Request/FreeDeferred/TickFrame (A3-B2)
    size_t released = 0;
    for (StagingBuffersCache* cache : {&device_local_cache, &upload_cache, &download_cache}) {
        for (StagingBuffers& staging : *cache) {
            released += std::erase_if(staging.entries, [this](const StagingBuffer& entry) {
                return scheduler.IsFree(entry.tick);
            });
            staging.iterate_index = 0;
            staging.delete_index = 0;
        }
    }
    return released;
}

std::optional<StagingBufferRef> StagingBufferPool::TryGetStreamBuffer(size_t size) {
    if (AreRegionsActive(Region(free_iterator) + 1,
                         (std::min)(Region(iterator + size) + 1, NUM_SYNCS))) {
        // Avoid waiting for the previous usages to be free
        return std::nullopt;
    }
    const bool wraps = iterator + size >= stream_buffer_size;
    if (wraps && AreRegionsActive(0, Region(size) + 1)) {
        // Avoid waiting for the previous usages to be free. Checked before any cursor moves: the wrap used to reset the
        // cursors first, so the next call took offset 0 while the GPU still used it (or scanned a reversed range).
        return std::nullopt;
    }
    const u64 current_tick = scheduler.CurrentTick();
    std::fill(sync_ticks.begin() + Region(used_iterator), sync_ticks.begin() + Region(iterator),
              current_tick);
    used_iterator = iterator;
    free_iterator = (std::max)(free_iterator, iterator + size);

    if (wraps) {
        std::fill(sync_ticks.begin() + Region(used_iterator), sync_ticks.begin() + NUM_SYNCS,
                  current_tick);
        used_iterator = 0;
        iterator = 0;
        free_iterator = size;
    }
    const size_t offset = iterator;
    iterator = Common::AlignUp(iterator + size, MAX_ALIGNMENT);
    return StagingBufferRef{
        .buffer = *stream_buffer,
        .device_address = stream_buffer_address,
        .offset = static_cast<VkDeviceSize>(offset),
        .mapped_span = stream_pointer.subspan(offset, size),
        .usage{},
        .log2_level{},
        .index{},
        .invalidate{},
    };
}

bool StagingBufferPool::AreRegionsActive(size_t region_begin, size_t region_end) const {
    // PD2-E4-B3: through IsFree, so that E's check follows the render thread's cap under render_thread=on (the same
    // answer as the known GPU tick otherwise: IsFree refreshes it when needed).
    return std::any_of(sync_ticks.begin() + region_begin, sync_ticks.begin() + region_end,
                       [this](u64 sync_tick) { return !scheduler.IsFree(sync_tick); });
};

StagingBufferRef StagingBufferPool::GetStagingBuffer(size_t size, MemoryUsage usage,
                                                     bool deferred) {
    if (const std::optional<StagingBufferRef> ref = TryGetReservedBuffer(size, usage, deferred)) {
        return *ref;
    }
    return CreateStagingBuffer(size, usage, deferred);
}

std::optional<StagingBufferRef> StagingBufferPool::TryGetReservedBuffer(size_t size,
                                                                        MemoryUsage usage,
                                                                        bool deferred) {
    StagingBuffers& cache_level = GetCache(usage)[Common::Log2Ceil(size)];

    const auto is_free = [this](const StagingBuffer& entry) {
        return !entry.deferred && scheduler.IsFree(entry.tick);
    };
    auto& entries = cache_level.entries;
    const auto hint_it = entries.begin() + cache_level.iterate_index;
    auto it = std::find_if(entries.begin() + cache_level.iterate_index, entries.end(), is_free);
    if (it == entries.end()) {
        it = std::find_if(entries.begin(), hint_it, is_free);
        if (it == hint_it) {
            return std::nullopt;
        }
    }
    cache_level.iterate_index = std::distance(entries.begin(), it) + 1;
    it->tick = deferred ? (std::numeric_limits<u64>::max)() : scheduler.CurrentTick();
    ASSERT(!it->deferred);
    it->deferred = deferred;
    return it->Ref();
}

StagingBufferRef StagingBufferPool::CreateStagingBuffer(size_t size, MemoryUsage usage, bool deferred) {
    auto const log2_size = Common::Log2Ceil<u32>(u32(size));
    VkBufferCreateInfo buffer_ci = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .size = 1ULL << log2_size,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                 VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                 VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
    };
    if (device.IsExtTransformFeedbackSupported()) {
        buffer_ci.usage |= VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT;
    }
    if (device.IsBufferDeviceAddressSupported()) {
        buffer_ci.usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    }
    vk::Buffer buffer = memory_allocator.CreateBuffer(buffer_ci, usage);
    if (device.HasDebuggingToolAttached()) {
        ++buffer_index;
        buffer.SetObjectNameEXT(fmt::format("Staging Buffer {}", buffer_index).c_str());
    }
    const std::span<u8> mapped_span = buffer.Mapped();
    const VkDeviceAddress buffer_address =
        device.IsBufferDeviceAddressSupported()
            ? device.GetLogical().GetBufferDeviceAddress(*buffer)
            : VkDeviceAddress{};
    // Built here, on the thread that owns the allocator, so readers on other threads never call it.
    VideoCommon::InvalidateDescriptor<VkDeviceMemory> invalidate{};
    if (usage == MemoryUsage::Download) {
        invalidate = VideoCommon::MakeInvalidateDescriptor(buffer.QueryAllocationFacts(),
                                                           device.GetNonCoherentAtomSize());
        if (invalidate.state == VideoCommon::InvalidateDescriptor<VkDeviceMemory>::State::Absent) {
            UNREACHABLE_MSG("download staging allocation is not host visible or has inconsistent allocator facts");
        }
    }
    StagingBuffer& entry = GetCache(usage)[log2_size].entries.emplace_back(StagingBuffer{
        .buffer = std::move(buffer),
        .device_address = buffer_address,
        .mapped_span = mapped_span,
        .usage = usage,
        .log2_level = log2_size,
        .index = unique_ids++,
        .tick = deferred ? (std::numeric_limits<u64>::max)() : scheduler.CurrentTick(),
        .deferred = deferred,
        .invalidate = invalidate,
    });
    return entry.Ref();
}

StagingBufferPool::StagingBuffersCache& StagingBufferPool::GetCache(MemoryUsage usage) {
    switch (usage) {
    case MemoryUsage::DeviceLocal:
        return device_local_cache;
    case MemoryUsage::Upload:
        return upload_cache;
    case MemoryUsage::Download:
        return download_cache;
    default:
        ASSERT_MSG(false, "Invalid memory usage={}", usage);
        return upload_cache;
    }
}

void StagingBufferPool::ReleaseCache(MemoryUsage usage) {
    StagingBuffersCache& cache = GetCache(usage);
    ReleaseLevel(cache, current_delete_level);
    // Promptly reclaim idle large staging buffers (>= 64 MiB) every frame instead of letting
    // them sit in host memory for up to NUM_LEVELS (32) frames.
    constexpr size_t large_min_log2 = 26;
    for (size_t log2 = large_min_log2; log2 < NUM_LEVELS; ++log2) {
        if (log2 != current_delete_level && !cache[log2].entries.empty()) {
            ReleaseLevel(cache, log2);
        }
    }
}

void StagingBufferPool::ReleaseLevel(StagingBuffersCache& cache, size_t log2) {
    constexpr size_t deletions_per_tick = 16;
    auto& staging = cache[log2];
    auto& entries = staging.entries;
    const size_t old_size = entries.size();

    // docs/speed-round.md V3.1 item 3 (our port of bit 1 of Frizti/Fritchii 7d75f913, EXP8): keep two idle upload
    // buffers per level up to 32 MiB instead of freeing every idle one. Each level is swept every 64 frames, so after a
    // pause each upload larger than the stream buffer's region got a new dedicated allocation, written to for the first
    // time. Cost: up to 2 x (32 + 16 + ... ) MiB, under 128 MiB of idle upload staging. Buffers still in use (and
    // deferred ones, whose tick is the maximum) are never deleted, as before; the other caches and larger upload levels
    // keep the sweep below.
    constexpr size_t keep_max_log2 = 25;
    constexpr size_t keep_per_level = 2;
    if (&cache == &upload_cache && log2 <= keep_max_log2) {
        size_t idle = 0;
        std::erase_if(entries, [this, &idle](const StagingBuffer& entry) {
            return scheduler.IsFree(entry.tick) && ++idle > keep_per_level;
        });
        staging.delete_index = 0;
        if (staging.iterate_index > entries.size()) {
            staging.iterate_index = 0;
        }
        return;
    }

    const auto is_deletable = [this](const StagingBuffer& entry) {
        return scheduler.IsFree(entry.tick);
    };
    const size_t begin_offset = staging.delete_index;
    const size_t end_offset = (std::min)(begin_offset + deletions_per_tick, old_size);
    const auto begin = entries.begin() + begin_offset;
    const auto end = entries.begin() + end_offset;
    entries.erase(std::remove_if(begin, end, is_deletable), end);

    const size_t new_size = entries.size();
    staging.delete_index += deletions_per_tick;
    if (staging.delete_index >= new_size) {
        staging.delete_index = 0;
    }
    if (staging.iterate_index > new_size) {
        staging.iterate_index = 0;
    }
}

} // namespace Vulkan

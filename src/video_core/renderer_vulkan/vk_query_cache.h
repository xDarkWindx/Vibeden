// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>

#include "video_core/query_cache/query_cache_base.h"
#include "video_core/render_view.h"
#include "video_core/renderer_vulkan/vk_buffer_cache.h"
#include "video_core/renderer_vulkan/vk_texture_cache.h"
namespace VideoCore {
class RasterizerInterface;
}

namespace VideoCommon {
class StreamerInterface;
}

namespace Vulkan {
class Device;
class Scheduler;
class StagingBufferPool;

struct QueryCacheRuntimeImpl;

class QueryCacheRuntime {
public:
    explicit QueryCacheRuntime(VideoCore::RasterizerInterface* rasterizer,
                               Tegra::MaxwellDeviceMemoryManager& device_memory_,
                               Vulkan::BufferCache& buffer_cache_, const Device& device_,
                               const MemoryAllocator& memory_allocator_, Scheduler& scheduler_,
                               StagingBufferPool& staging_pool_,
                               ComputePassDescriptorQueue& compute_pass_descriptor_queue,
                               DescriptorPool& descriptor_pool, TextureCache& texture_cache_);
    ~QueryCacheRuntime();

    template <typename SyncValuesType>
    void SyncValues(std::span<SyncValuesType> values, VkBuffer base_src_buffer = VkBuffer{});

    void Barriers(bool is_prebarrier);
    [[nodiscard]] bool SamplesCpuOnly() const noexcept;
    /// PD2-WFI: the transform feedback and primitives streamers have values to synchronize (a posted WFI is refused).
    [[nodiscard]] bool CounterStreamersHavePendingSync() const;
    /// docs/critical-path-study.md 10.129 W1 (wfi_guest_sync), E only: the guest (Payload) streamer has values to
    /// synchronize; Peek appends what SyncWrites would write now, with each report's id, changing nothing; Take appends
    /// it and marks it synchronized (the streamer's TakePendingSync); StillSyncs says whether a peeked report is still
    /// to be written; between Begin and End a capture holds what SyncWrites wrote.
    [[nodiscard]] bool GuestStreamerHasPendingSync() const;
    void PeekGuestSync(std::vector<VideoCommon::RenderView::WfiGuestValue>& values, std::vector<std::size_t>& ids) const;
    void TakeGuestSync(std::vector<VideoCommon::RenderView::WfiGuestValue>& values);
    [[nodiscard]] bool GuestQueryStillSyncs(std::size_t query_id) const;
    void BeginGuestSyncCapture();
    void EndGuestSyncCapture(std::vector<VideoCommon::RenderView::WfiGuestValue>& written);
    /// PD2-WFI, R: the samples streamer's values and (W1) the guest values a posted WFI carries, into `targets`.
    void NotifyWFISamplesOnly(std::span<const WfiSyncTarget> targets,
                              std::span<const VideoCommon::RenderView::WfiGuestValue> guest_values);

    void EndHostConditionalRendering();

    void PauseHostConditionalRendering();

    void ResumeHostConditionalRendering();

    bool HostConditionalRenderingCompareValue(VideoCommon::LookupData object_1, bool qc_dirty);

    bool HostConditionalRenderingCompareValues(VideoCommon::LookupData object_1,
                                               VideoCommon::LookupData object_2, bool qc_dirty,
                                               bool equal_check);

    VideoCommon::StreamerInterface* GetStreamerInterface(VideoCommon::QueryType query_type);

    void Bind3DEngine(Tegra::Engines::Maxwell3D* maxwell3d);

    /// PD2-E5-B2: the samples counter's room (E, with the render thread caught up).
    /// L4-1: not const (it retires finished packets first, R stopped); `with_regions`: the tail's report regions too.
    [[nodiscard]] VideoCommon::RenderView::SamplesPressure SamplesPressure(bool with_regions);
    /// In-place variant avoiding zero-initialization and copy of the 1 KiB `regions` array on the common path.
    void FillSamplesPressure(VideoCommon::RenderView::SamplesPressure& out, bool with_regions);
    /// BC1-B3: the count of samples-ledger mutations made outside a posted packet (one relaxed load).
    [[nodiscard]] std::uint64_t UnbudgetedLedgerMutations() const;
    /// docs/critical-path-study.md 10.37.2 (e2_samples_budget=e2-2): EDEN_QUERY_SEGMENT_VALUES=1, whose seals download
    /// (a staging request) and so are not paid on the render thread.
    [[nodiscard]] bool SamplesDiagnoseValues() const noexcept;

    /// EDEN_OCCL_FLAG: configures whether the upcoming counted draw uses an early-Z flag pipeline (R/draw thread only).
    void SetNextOcclFlagDraw(bool is_flag);
    /// EDEN_OCCL_FLAG: 64-bit GPU BDA of the currently open occlusion flag slot (or sink slot if hardware query active).
    [[nodiscard]] u64 OcclFlagAddress() const noexcept;
    /// EDEN_OCCL_FLAG: 64-bit GPU BDA of the safe dummy sink slot (used if an OcclFlag pipeline draws uncounted).
    [[nodiscard]] u64 OcclFlagSinkAddress() const noexcept;
    /// EDEN_OCCL_FLAG: true when a hardware VkQueryPool occlusion query is currently open in this window.
    [[nodiscard]] bool IsOcclHwQueryActive() const noexcept;
    /// EDEN_OCCL_FLAG: true when verify mode (EDEN_OCCL_FLAG=2) is active.
    [[nodiscard]] bool IsOcclVerifyMode() const noexcept;
    /// EDEN_OCCL_FLAG (mode 2 only): true when a fresh verify slot can be opened with deferred BeginQuery.
    [[nodiscard]] bool CanDeferVerifyBeginQuery() const noexcept;
    /// EDEN_OCCL_FLAG (mode 2 only): instructs the next StartCounter() to omit BeginQuery so pre-pass runs uncounted.
    void DeferNextVerifyBeginQuery() noexcept;
    /// EDEN_OCCL_FLAG (mode 2 only): returns the (pool, slot) deferred by StartCounter() for BeginQuery before main draw.
    [[nodiscard]] std::pair<VkQueryPool, u32> TakeDeferredVerifyBeginQuery() noexcept;

    template <typename Func>
    void View3DRegs(Func&& func);

private:
    void HostConditionalRenderingCompareValueImpl(VideoCommon::LookupData object, bool is_equal);
    void HostConditionalRenderingCompareBCImpl(DAddr address, bool is_equal,
                                               bool compare_to_zero = false);
    friend struct QueryCacheRuntimeImpl;
    std::unique_ptr<QueryCacheRuntimeImpl> impl;
};

struct QueryCacheParams {
    using RuntimeType = typename Vulkan::QueryCacheRuntime;
};

using QueryCache = VideoCommon::QueryCacheBase<QueryCacheParams>;

} // namespace Vulkan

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
    [[nodiscard]] bool OtherStreamersHavePendingSync() const;
    void NotifyWFISamplesOnly(std::span<const WfiSyncTarget> targets);

    void EndHostConditionalRendering();

    void PauseHostConditionalRendering();

    void ResumeHostConditionalRendering();

    bool HostConditionalRenderingCompareValue(VideoCommon::LookupData object_1, bool qc_dirty);

    bool HostConditionalRenderingCompareValues(VideoCommon::LookupData object_1,
                                               VideoCommon::LookupData object_2, bool qc_dirty,
                                               bool equal_check);

    /// docs/critical-path-study.md 10.76 (EDEN_MACRO_COND_POST), E: whether HostConditionalRenderingCompareResolved
    /// installs a predicate here (the extension, and not a driver the comparators leave to the CPU).
    [[nodiscard]] bool CanInstallReportCompare() const;
    /// EDEN_MACRO_COND_POST, R: resolves the 64-bit comparison of +0 and +16 at `src` + `offset` (words already synced
    /// there) and installs it as the predicate, at every gpu_accuracy (no shortcut that renders every draw).
    void HostConditionalRenderingCompareResolved(VkBuffer src, u32 offset, bool is_equal);

    VideoCommon::StreamerInterface* GetStreamerInterface(VideoCommon::QueryType query_type);

    void Bind3DEngine(Tegra::Engines::Maxwell3D* maxwell3d);

    /// PD2-E5-B2: the samples counter's room (E, with the render thread caught up).
    /// L4-1: not const (it retires finished packets first, R stopped); `with_regions`: the tail's report regions too.
    [[nodiscard]] VideoCommon::RenderView::SamplesPressure SamplesPressure(bool with_regions);
    /// BC1-B3: the count of samples-ledger mutations made outside a posted packet (one relaxed load).
    [[nodiscard]] std::uint64_t UnbudgetedLedgerMutations() const;
    /// docs/critical-path-study.md 10.37.2 (e2_samples_budget=e2-2): EDEN_QUERY_SEGMENT_VALUES=1, whose seals download
    /// (a staging request) and so are not paid on the render thread.
    [[nodiscard]] bool SamplesDiagnoseValues() const noexcept;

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

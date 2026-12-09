// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <type_traits>
#include "common/container/unordered_map.h"
#include "common/container/unordered_set.h"
#include <vector>

#include "common/common_types.h"
#include "common/thread_worker.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/value.h"
#include "shader_recompiler/frontend/maxwell/control_flow.h"
#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/object_pool.h"
#include "shader_recompiler/profile.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/host1x/gpu_device_memory_manager.h"
#include "video_core/host_shader_caps.h"
#include "video_core/renderer_vulkan/fixed_pipeline_state.h"
#include "video_core/renderer_vulkan/vk_buffer_cache.h"
#include "video_core/renderer_vulkan/vk_compute_pipeline.h"
#include "video_core/renderer_vulkan/vk_graphics_pipeline.h"
#include "video_core/renderer_vulkan/vk_texture_cache.h"
#include "video_core/shader_cache.h"

namespace Core {
class System;
}

namespace Shader::IR {
struct Program;
}

namespace VideoCommon::FrameStats {
class Recorder;
}

namespace VideoCore {
class ShaderNotify;
}

namespace Vulkan {

using Maxwell = Tegra::Engines::Maxwell3D::Regs;

struct ComputePipelineCacheKey {
    u64 unique_hash;
    u32 shared_memory_size;
    std::array<u32, 3> workgroup_size;

    size_t Hash() const noexcept;

    bool operator==(const ComputePipelineCacheKey& rhs) const noexcept;

    bool operator!=(const ComputePipelineCacheKey& rhs) const noexcept {
        return !operator==(rhs);
    }
};
static_assert(std::has_unique_object_representations_v<ComputePipelineCacheKey>);
static_assert(std::is_trivially_copyable_v<ComputePipelineCacheKey>);
static_assert(std::is_trivially_constructible_v<ComputePipelineCacheKey>);

} // namespace Vulkan

namespace std {

template <>
struct hash<Vulkan::ComputePipelineCacheKey> {
    size_t operator()(const Vulkan::ComputePipelineCacheKey& k) const noexcept {
        return k.Hash();
    }
};

} // namespace std

namespace Vulkan {

class ComputePipeline;
class DescriptorPool;
class Device;
class PipelineStatistics;
class RenderPassCache;
class Scheduler;

using VideoCommon::GraphicsEnvironment;
using VideoCommon::ShaderInfo;

struct ShaderPools {
    void ReleaseContents() {
        flow_block.ReleaseContents();
        block.ReleaseContents();
        inst.ReleaseContents();
    }

    Shader::ObjectPool<Shader::IR::Inst> inst{8192};
    Shader::ObjectPool<Shader::IR::Block> block{32};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_block{32};
};

class PipelineCache : public VideoCommon::ShaderCache {
public:
    explicit PipelineCache(Tegra::MaxwellDeviceMemoryManager& device_memory_, const Device& device,
                           Scheduler& scheduler, DescriptorPool& descriptor_pool,
                           GuestDescriptorQueue& guest_descriptor_queue,
                           DescriptorBufferRing& descriptor_buffer_ring,
                           RenderPassCache& render_pass_cache, BufferCache& buffer_cache,
                           TextureCache& texture_cache, VideoCore::ShaderNotify& shader_notify_);
    ~PipelineCache();

    /// Shutdown phase 3 (docs/critical-path-study.md 10.7.2): stops the build, translation and serialization workers
    /// (each finishes its running task; the queued ones are dropped, as the destructor did). Returns the tasks dropped.
    size_t StopWorkers();

    [[nodiscard]] GraphicsPipeline* CurrentGraphicsPipeline();

    [[nodiscard]] const DynamicFeatures& GetDynamicFeatures() const noexcept {
        return dynamic_features;
    }

    /// OCCL_LEAN / EDEN_OCCL_FLAG: returns an early-Z BDA flag sibling/injected pipeline, or sets *out_prepass
    /// to a layout-compatible flag pre-pass pipeline when a 2-pass flag draw is needed (subgroup/quad colour or discard+depth).
    [[nodiscard]] GraphicsPipeline* OcclLeanPipeline(GraphicsPipeline* full, const Maxwell& regs,
                                                     GraphicsPipeline** out_prepass = nullptr);

    [[nodiscard]] ComputePipeline* CurrentComputePipeline();

    /// Diagnostic: a second build of the current compute shader with the given frontend
    /// (Shader::Ampere::FrontendMode as int); never written to the disk cache.

    void LoadDiskResources(u64 title_id, std::stop_token stop_loading,
                           const VideoCore::DiskResourceLoadCallback& callback);

    /// True (once) when the last null pipeline was withheld because it is still being built asynchronously.
    /// Whether the bound vertex program is Donkey Kong Bananza's indirect record reset (11
    /// instructions, recognised by its native program key), from Eglantine.
    [[nodiscard]] bool IsIndirectResetShader() const;

    enum class DeferredDrawReason { Translating, NotBuilt };
    [[nodiscard]] DeferredDrawReason LastDeferredDrawReason() const noexcept {
        return deferred_draw_reason;
    }

    [[nodiscard]] bool TakeDeferredDraw() noexcept {
        return std::exchange(draw_deferred, false);
    }

    /// D2 (docs/ocarina-walk-design.md 12): where pipeline builds and refusals are noted, with the
    /// statistics on. Set once by the rasterizer, before any draw; it outlives this cache.
    void SetFrameStats(VideoCommon::FrameStats::Recorder* recorder) noexcept {
        frame_stats = recorder;
    }

private:
    [[nodiscard]] GraphicsPipeline* CurrentGraphicsPipelineSlowPath();

    /// The refresh of the key and the lookup of its pipeline (after RefreshStages), as every draw did before the shortcut;
    /// with the shortcut on it also records what the next draw compares.
    [[nodiscard]] GraphicsPipeline* LookupCurrentKey();

    [[nodiscard]] GraphicsPipeline* BuiltPipeline(GraphicsPipeline* pipeline) const noexcept;

    /// Whether the current draw may be skipped while its pipeline is being built.
    [[nodiscard]] bool CanSkipDraw() const noexcept;

    /// Builds the pipeline of graphics_key, which is not in graphics_cache. Returns false when it
    /// was left translating on a worker thread (the draw is skipped), true when graphics_cache
    /// now holds it (null if the build failed).
    bool BuildNewGraphicsPipeline();

    /// D2: notes a refused build of `key` (statistics on, from any thread that builds).
    void NoteRefusal(const GraphicsPipelineCacheKey& key, const std::string& message) const;

    /// Builds or looks up the pixel-less sibling of `full` for OCCL_LEAN (not serialized to disk).
    [[nodiscard]] GraphicsPipeline* FindOrMakeOcclSibling(GraphicsPipeline& full);
    /// Builds or looks up the early-fragment-tests flag sibling of `full` for EDEN_OCCL_FLAG (not serialized to disk).
    [[nodiscard]] GraphicsPipeline* FindOrMakeOcclFlagSibling(GraphicsPipeline& full);
    /// Builds or looks up an injected-fragment OcclFlag variant (inject_mode: 1=colour prologue, 2=discard epilogue).
    [[nodiscard]] GraphicsPipeline* FindOrMakeOcclFlagInjected(GraphicsPipeline& full, u8 inject_mode);
    /// Builds or looks up a host-fragment OcclFlag pre-pass keeping full's complete VkDescriptorSetLayout.
    [[nodiscard]] GraphicsPipeline* FindOrMakeOcclFlagPrepassCompat(GraphicsPipeline& full);

    std::unique_ptr<GraphicsPipeline> CreateGraphicsPipeline();

    // Asynchronous translation of native graphics pipelines (NX2_SHADER_STUTTER.md).
    using GraphicsEnvironmentArray = std::array<GraphicsEnvironment, Maxwell::MaxShaderProgram>;

    /// A graphics pipeline translated on a worker thread, waiting for the GPU thread.
    struct TranslatedGraphicsPipeline {
        GraphicsPipelineCacheKey key;
        std::unique_ptr<GraphicsPipeline> pipeline; ///< Null when the build failed.
        GraphicsEnvironmentArray envs;              ///< For the disk cache.
        std::chrono::steady_clock::duration build_time{};
    };

    [[nodiscard]] bool CanTranslateAsynchronously() const;

    /// Queues the translation of graphics_key's pipeline on a worker thread. Returns a future
    /// that becomes ready when the result is waiting to be adopted, or nothing when the
    /// environments could not be detached from the engine.
    std::optional<std::future<void>> QueueGraphicsTranslation();

    /// Waits up to the wait budget for a queued translation. True if it was adopted in time.
    bool WaitForGraphicsTranslation(std::future<void>& done);

    /// Runs on a translation worker thread.
    void TranslateGraphicsPipeline(const GraphicsPipelineCacheKey& key,
                                   GraphicsEnvironmentArray envs, std::promise<void> done);

    /// Moves the pipelines finished by the workers into graphics_cache (GPU thread).
    void AdoptTranslatedGraphicsPipelines();

    void SerializeGraphicsPipeline(const GraphicsPipelineCacheKey& key,
                                   GraphicsEnvironmentArray envs);

    std::unique_ptr<GraphicsPipeline> CreateGraphicsPipeline(
        ShaderPools& pools, const GraphicsPipelineCacheKey& key,
        std::span<Shader::Environment* const> envs, PipelineStatistics* statistics,
        bool build_in_parallel, VkShaderModule occl_flag_module_ = VK_NULL_HANDLE,
        u8 occl_flag_inject_mode = 0);

    std::unique_ptr<ComputePipeline> CreateComputePipeline(const ComputePipelineCacheKey& key,
                                                           const ShaderInfo* shader);

    std::unique_ptr<ComputePipeline> CreateComputePipeline(ShaderPools& pools,
                                                           const ComputePipelineCacheKey& key,
                                                           Shader::Environment& env,
                                                           PipelineStatistics* statistics,
                                                           bool build_in_parallel);

    void SerializeVulkanPipelineCache(const std::filesystem::path& filename,
                                      const vk::PipelineCache& pipeline_cache, u32 cache_version);

    vk::PipelineCache LoadVulkanPipelineCache(const std::filesystem::path& filename,
                                              u32 expected_cache_version);

    void QueueVulkanPipelineCacheFlush();

    const Device& device;
    Scheduler& scheduler;
    DescriptorPool& descriptor_pool;
    GuestDescriptorQueue& guest_descriptor_queue;
    DescriptorBufferRing& descriptor_buffer_ring;
    RenderPassCache& render_pass_cache;
    BufferCache& buffer_cache;
    TextureCache& texture_cache;
    VideoCore::ShaderNotify& shader_notify;
    mutable bool draw_deferred{};
    mutable DeferredDrawReason deferred_draw_reason{};
    bool use_asynchronous_shaders{};
    bool use_vulkan_pipeline_cache{};
    bool use_async_translation{};
    std::chrono::microseconds translation_wait_budget{};
    size_t num_translation_threads{};

    GraphicsPipelineCacheKey graphics_key{};
    GraphicsPipeline* current_pipeline{};

    /// docs/draw-path-plan.md 18.2 item 1 (draw_shortcuts). The draw thread's own state, nothing shared.
    /// `key_reusable`: current_pipeline is the pipeline returned for graphics_key as it stands now; the rest is what that
    /// draw saw of the inputs that are not registers (the registers are the Dirty::PipelineKey flag of the engine).
    bool key_reusable{};
    const Tegra::Engines::Maxwell3D* key_engine{};
    u32 key_topology{};
    u32 key_engine_state{};
    bool key_squashed_blend{};

    SharedCbufTextureArrays shared_cbuf_arrays;
    /// Declared before pipeline caches and worker threads so the host flag module outlives all async builds.
    vk::ShaderModule occl_flag_module;
    ::Common::unordered_map<ComputePipelineCacheKey, std::unique_ptr<ComputePipeline>> compute_cache;
    ::Common::unordered_map<GraphicsPipelineCacheKey, std::unique_ptr<GraphicsPipeline>> graphics_cache;
    ::Common::unordered_map<GraphicsPipelineCacheKey, std::unique_ptr<GraphicsPipeline>> occl_flag_cache;
    ::Common::unordered_map<GraphicsPipelineCacheKey, std::unique_ptr<GraphicsPipeline>> occl_flag_colour_cache;
    ::Common::unordered_map<GraphicsPipelineCacheKey, std::unique_ptr<GraphicsPipeline>> occl_flag_discard_cache;
    ::Common::unordered_map<GraphicsPipelineCacheKey, std::unique_ptr<GraphicsPipeline>> occl_flag_prepass_compat_cache;

    ShaderPools main_pools;

    /// The device facts profile and host_info come from (host_shader_caps.h), kept for compute_profile.
    VideoCommon::HostShaderCaps::DeviceCaps device_caps;
    Shader::Profile profile;
    Shader::HostTranslateInfo host_info;

    std::filesystem::path pipeline_cache_filename;

    std::filesystem::path vulkan_pipeline_cache_filename;
    vk::PipelineCache vulkan_pipeline_cache;
    size_t pipelines_since_flush{};
    std::chrono::steady_clock::time_point last_flush{};
    std::atomic<size_t> last_cache_size{};
    std::atomic_bool flush_in_flight{};

    Common::ThreadWorker workers;
    Common::ThreadWorker serialization_thread;
    DynamicFeatures dynamic_features;

    /// Keys whose pipeline is being translated on a worker (GPU thread only).
    ::Common::unordered_set<GraphicsPipelineCacheKey> translating_graphics;
    /// Finished translations, handed from the workers to the GPU thread.
    std::mutex translated_mutex;
    std::vector<TranslatedGraphicsPipeline> translated_graphics;
    std::atomic<size_t> num_translated{};
    /// Declared last so it is destroyed first: its threads finish the translation they are
    /// running (and drop the queued ones) while everything they use is still alive.
    Common::ThreadWorker translation_workers;
    std::chrono::steady_clock::time_point occl_budget_window{};
    u32 occl_builds_in_window{};
    u64 occl_lean_draws{};
    u64 occl_lean_made{};
    u64 occl_lean_failed{};
    u64 occl_lean_differ{};
    u64 occl_flag_draws{};
    u64 occl_flag_colour_draws{};
    u64 occl_flag_discard_draws{};
    u64 occl_flag_colour_prepass_draws{};
    u64 occl_flag_discard_prepass_draws{};
    u64 occl_flag_made{};
    u64 occl_flag_colour_made{};
    u64 occl_flag_discard_made{};
    u64 occl_flag_prepass_compat_made{};
    u64 occl_flag_failed{};
    u64 occl_flag_differ{};
    u64 occl_reported_anomalies{}; ///< occl_flag_failed + occl_flag_differ at the last look (statistics off)
    u64 occl_flag_refuse_color_on{};
    u64 occl_flag_refuse_discard_depth{};
    u64 occl_flag_refuse_ineligible{};
    u64 occl_flag_refuse_not_built{};
    std::chrono::steady_clock::time_point occl_last_report{};
    VideoCommon::FrameStats::Recorder* frame_stats{};
};

} // namespace Vulkan

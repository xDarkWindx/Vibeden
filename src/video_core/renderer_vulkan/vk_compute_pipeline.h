// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>

#include "common/common_types.h"
#include "common/thread_worker.h"
#include "shader_recompiler/shader_info.h"
#include "video_core/renderer_vulkan/pipeline_helper.h"
#include "video_core/renderer_vulkan/vk_buffer_cache.h"
#include "video_core/renderer_vulkan/vk_descriptor_buffer.h"
#include "video_core/renderer_vulkan/vk_descriptor_pool.h"
#include "video_core/renderer_vulkan/vk_texture_cache.h"
#include "video_core/renderer_vulkan/vk_update_descriptor.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace VideoCore {
class ShaderNotify;
}

namespace VideoCommon::RenderView {
enum class ComputeSidesMode : std::uint8_t; // render_view.h (docs/critical-path-study.md 10.141 DC1)
}

namespace Vulkan {

class Device;
class PipelineStatistics;
class Scheduler;

class ComputePipeline {
public:
    explicit ComputePipeline(const Device& device, Scheduler& scheduler, vk::PipelineCache& pipeline_cache,
                             DescriptorPool& descriptor_pool,
                             GuestDescriptorQueue& guest_descriptor_queue,
                             DescriptorBufferRing& descriptor_buffer_ring,
                             Common::ThreadWorker* thread_worker,
                             PipelineStatistics* pipeline_statistics,
                             VideoCore::ShaderNotify* shader_notify, const Shader::Info& info,
                             vk::ShaderModule spv_module, u64 shader_hash);

    ComputePipeline& operator=(ComputePipeline&&) noexcept = delete;
    ComputePipeline(ComputePipeline&&) noexcept = delete;

    ComputePipeline& operator=(const ComputePipeline&) = delete;
    ComputePipeline(const ComputePipeline&) = delete;

    /// `sides`: the order of the parts (render_view.h DecideComputeSides; Split only without texel buffers).
    [[nodiscard]] bool Configure(Tegra::Engines::KeplerCompute& kepler_compute,
                                 Tegra::MemoryManager& gpu_memory, Scheduler& scheduler,
                                 BufferCache& buffer_cache, TextureCache& texture_cache,
                                 VideoCommon::RenderView::ComputeSidesMode sides);

    bool IsBound() const noexcept {
        return static_cast<bool>(pipeline);
    }

    /// docs/critical-path-study.md 10.141 DC1: texture or image buffer descriptors (their binds take the texture side's
    /// views, so the pipeline stays in the joint order).
    [[nodiscard]] bool HasTexelBuffers() const noexcept {
        return !info.texture_buffer_descriptors.empty() || !info.image_buffer_descriptors.empty();
    }

    /// Whether the asynchronous build finished (relaxed: a census reads it; Configure's wait does not depend on it).
    [[nodiscard]] bool IsBuilt() const noexcept {
        return is_built.load(std::memory_order::relaxed);
    }

    /// The storage descriptors the pipeline binds (inventory 7.9.50 point 8: the shader dump reads their words).
    [[nodiscard]] const auto& StorageBufferDescriptors() const noexcept {
        return info.storage_buffers_descriptors;
    }

private:
    // docs/critical-path-study.md 10.141 DC1: the parts of Configure (the handle capture, the buffer side and the texture
    // side, each side in two steps, and the texel buffer binds between them) and what they hand each other.
    struct SidesScratch;
    void CaptureHandles(const Tegra::Engines::KeplerCompute& kepler_compute, Tegra::MemoryManager& gpu_memory,
                        SidesScratch& scratch) const;
    void BindBufferSide(BufferCache& buffer_cache, SidesScratch& scratch);
    void SyncTextureTables(TextureCache& texture_cache, SidesScratch& scratch);
    void ResolveTextureSide(const Tegra::Engines::KeplerCompute& kepler_compute, TextureCache& texture_cache,
                            SidesScratch& scratch);
    void BindTexelBuffers(BufferCache& buffer_cache, TextureCache& texture_cache, SidesScratch& scratch);
    void UpdateBufferSide(BufferCache& buffer_cache, SidesScratch& scratch);
    void PushTextureSide(TextureCache& texture_cache, SidesScratch& scratch);

    const Device& device;
    vk::PipelineCache& pipeline_cache;
    GuestDescriptorQueue& guest_descriptor_queue;
    DescriptorBufferRing& descriptor_buffer_ring;
    Shader::Info info;
    u64 shader_hash{};
    u32 num_descriptor_entries{};

    VideoCommon::ComputeUniformBufferSizes uniform_buffer_sizes{};

    vk::ShaderModule spv_module;
    vk::DescriptorSetLayout descriptor_set_layout;
    bool uses_push_descriptor{false};
    bool uses_descriptor_buffer{false};
    DescriptorBufferLayout descriptor_buffer_layout;
    DescriptorAllocator descriptor_allocator;
    vk::PipelineLayout pipeline_layout;
    vk::DescriptorUpdateTemplate descriptor_update_template;
    vk::Pipeline pipeline;

    std::condition_variable build_condvar;
    std::mutex build_mutex;
    std::atomic_bool is_built{false};
};

} // namespace Vulkan

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <span>

#include <boost/container/small_vector.hpp>

#include "common/common_types.h"
#include "common/thread_worker.h"
#include "shader_recompiler/shader_info.h"
#include "video_core/renderer_vulkan/pipeline_helper.h"
#include "video_core/renderer_vulkan/vk_buffer_cache.h"
#include "video_core/renderer_vulkan/vk_descriptor_buffer.h"
#include "video_core/renderer_vulkan/vk_descriptor_pool.h"
#include "video_core/renderer_vulkan/vk_texture_cache.h"
#include "video_core/renderer_vulkan/vk_update_descriptor.h"
#include "video_core/render_view.h"
#include "video_core/textures/texture.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace VideoCore {
class ShaderNotify;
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
                             vk::ShaderModule spv_module, u64 shader_hash,
                             VkDescriptorSetLayout bindless_set_layout = VK_NULL_HANDLE);

    ComputePipeline& operator=(ComputePipeline&&) noexcept = delete;
    ComputePipeline(ComputePipeline&&) noexcept = delete;

    ComputePipeline& operator=(const ComputePipeline&) = delete;
    ComputePipeline(const ComputePipeline&) = delete;

    /// `sides`: the order of the parts (render_view.h DecideComputeSides; Split only without texel buffers).
    [[nodiscard]] bool Configure(Tegra::Engines::KeplerCompute& kepler_compute,
                                 Tegra::MemoryManager& gpu_memory, Scheduler& scheduler,
                                 BufferCache& buffer_cache, TextureCache& texture_cache,
                                 VideoCommon::RenderView::ComputeSidesMode sides,
                                 TextureCacheRuntime* texture_runtime = nullptr,
                                 std::optional<ByteAddressedShadow>* byte_addressed_shadow = nullptr);

    bool IsBound() const noexcept {
        return static_cast<bool>(pipeline);
    }

    /// docs/critical-path-study.md 10.141 DC1: texture or image buffer descriptors (their binds take the texture side's
    /// views, so the pipeline stays in the joint order).
    [[nodiscard]] bool HasTexelBuffers() const noexcept {
        return !info.texture_buffer_descriptors.empty() || !info.image_buffer_descriptors.empty();
    }

    /// Byte-addressed 32-bit storage images may require a synchronous R16 shadow copy around the dispatch.
    [[nodiscard]] bool HasByteAddressedImages() const noexcept {
        return std::ranges::any_of(info.image_descriptors,
                                   &Shader::ImageDescriptor::is_byte_addressed);
    }

    /// Buffer-backed texture handles require synchronous download and decoding from guest buffers.
    [[nodiscard]] bool HasBufferTextureHandles() const noexcept {
        return std::ranges::any_of(info.texture_descriptors, [](const auto& desc) {
            return desc.buffer_source.enabled;
        });
    }

    /// Runtime-coalesced dynamic pointer array pool binds directly from guest constant buffers.
    [[nodiscard]] bool HasDynamicPointerPool() const noexcept {
        return info.dynamic_storage_pool_size > 0;
    }

    /// Global Set 1 bindless texture heap requires synchronous TIC/TSC synchronization.
    [[nodiscard]] bool HasBindlessTextureHeap() const noexcept {
        return uses_bindless_texture_heap;
    }

    /// Whether the asynchronous build finished (relaxed: a census reads it; Configure's wait does not depend on it).
    [[nodiscard]] bool IsBuilt() const noexcept {
        return is_built.load(std::memory_order::relaxed);
    }

    /// The storage descriptors the pipeline binds (inventory 7.9.50 point 8: the shader dump reads their words).
    [[nodiscard]] const auto& StorageBufferDescriptors() const noexcept {
        return info.storage_buffers_descriptors;
    }

    /// docs/critical-path-study.md 10.153 DC3 (posted_dispatch=on): what E's half of a posted dispatch leaves for the
    /// render thread's, by value. The texture half reads no compute engine state: the tables, the launch's linked_tsc and
    /// the handle words travel here; the descriptor pointers point into the payload E's Acquire reserved (the queue's
    /// slice stays put: E checked Fits before, as for a posted draw).
    struct PostedHalf {
        boost::container::small_vector<u32, 64> handle_words;
        VideoCommon::RenderView::ComputeTables tables;
        bool via_header_index{};                       ///< the launch's linked_tsc
        DescriptorUpdateEntry* draw_start{};           ///< the first entry Acquire reserved
        const DescriptorUpdateEntry* descriptor_data{}; ///< the payload the bind reads (UpdateData at E's Acquire)
        size_t texture_offset{};                       ///< where the image descriptors go, after the buffer ones
    };
    /// DC3, E before its half (no lock held): the tables, linked_tsc and the handle words, read from the engine and from
    /// guest memory in the order Configure reads them.
    void CaptureForPost(const Tegra::Engines::KeplerCompute& kepler_compute, Tegra::MemoryManager& gpu_memory,
                        PostedHalf& half) const;
    /// DC3, E: the TIC index of each element of a written image descriptor, from the captured words.
    template <class Function>
    void ForEachWrittenImageIndex(const PostedHalf& half, Function&& function) const {
        size_t word = Shader::NumDescriptors(info.texture_buffer_descriptors) +
                      Shader::NumDescriptors(info.image_buffer_descriptors) +
                      Shader::NumDescriptors(info.texture_descriptors);
        for (const auto& desc : info.image_descriptors) {
            for (u32 index = 0; index < desc.count; ++index, ++word) {
                if (desc.is_written && word < half.handle_words.size()) {
                    function(Tegra::Texture::TexturePair(half.handle_words[word], half.via_header_index).first);
                }
            }
        }
    }
    /// DC3: the descriptor entries an Acquire reserves for this pipeline (E checks the queue's room before its half).
    [[nodiscard]] u32 DescriptorEntryCount() const noexcept {
        return num_descriptor_entries;
    }
    /// DC3: whether a storage descriptor is written (the dispatch writes guest memory through the buffer cache).
    [[nodiscard]] bool WritesStorage() const noexcept {
        for (const auto& desc : info.storage_buffers_descriptors) {
            if (desc.is_written) {
                return true;
            }
        }
        for (const auto& arr : info.dynamic_pointer_arrays) {
            if (arr.is_written) {
                return true;
            }
        }
        return false;
    }
    /// DC3, E under the buffer cache's lock, inside the slot's command scope: the descriptor queue's Acquire, the buffer
    /// side (binds, update, buffer descriptors, barrier after copies), and the image descriptors' range reserved after
    /// the buffer ones (the mold of a posted draw's EndDrawRanges). Never with texel buffers (refused before).
    void ConfigureBufferHalf(Scheduler& scheduler, BufferCache& buffer_cache, PostedHalf& half);
    /// DC3, R under the texture cache's lock: the tables, the views and samplers of the captured words, the image
    /// descriptors into the range E reserved, and the bind. False: the dispatch is not recorded (as Configure's false).
    [[nodiscard]] bool ConfigureTextureHalf(Scheduler& scheduler, TextureCache& texture_cache, const PostedHalf& half);

private:
    // docs/critical-path-study.md 10.141 DC1: the parts of Configure (the handle capture, the buffer side and the texture
    // side, each side in two steps, and the texel buffer binds between them) and what they hand each other.
    struct SidesScratch;
    void CaptureHandles(const Tegra::Engines::KeplerCompute& kepler_compute, Tegra::MemoryManager& gpu_memory,
                        boost::container::small_vector<u32, 64>& handle_words, bool sides_on,
                        BufferCache* buffer_cache = nullptr,
                        const VideoCommon::RenderView::ComputeTables* tables = nullptr,
                        boost::container::small_vector<u8, 64>* texture_excluded = nullptr) const;
    void BindBufferSide(BufferCache& buffer_cache, SidesScratch& scratch);
    void SyncTextureTables(TextureCache& texture_cache, SidesScratch& scratch);
    void ResolveTextureSide(bool via_header_index, std::span<const u32> handle_words, TextureCache& texture_cache,
                            SidesScratch& scratch);
    void BindTexelBuffers(BufferCache& buffer_cache, TextureCache& texture_cache, SidesScratch& scratch);
    void UpdateBufferSide(BufferCache& buffer_cache, SidesScratch& scratch);
    void PrepareByteAddressedShadow(Tegra::Engines::KeplerCompute& kepler_compute,
                                    Tegra::MemoryManager& gpu_memory, TextureCache& texture_cache,
                                    TextureCacheRuntime* texture_runtime, SidesScratch& scratch,
                                    std::optional<ByteAddressedShadow>* byte_addressed_shadow);
    void PushTextureSide(TextureCache& texture_cache, SidesScratch& scratch);
    /// The end of Configure, after the sides: the wait for the build, the descriptor buffer and the bind, recorded.
    [[nodiscard]] bool RecordBind(Scheduler& scheduler, const RescalingPushConstant& rescaling,
                                  const DescriptorUpdateEntry* descriptor_data,
                                  VkDescriptorSet bindless_set = VK_NULL_HANDLE);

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
    bool uses_bindless_texture_heap{false};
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

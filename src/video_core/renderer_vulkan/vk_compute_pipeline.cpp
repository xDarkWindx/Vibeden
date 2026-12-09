// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <atomic>
#include <limits>
#include <span>
#include <vector>

#include <boost/container/small_vector.hpp>
#include <fmt/format.h>

#include "shader_recompiler/exception.h"
#include "video_core/texture_cache/cbuf_array_read.h"
#include "video_core/renderer_vulkan/pipeline_helper.h"
#include "video_core/renderer_vulkan/pipeline_statistics.h"
#include "video_core/renderer_vulkan/vk_buffer_cache.h"
#include "video_core/renderer_vulkan/vk_compute_pipeline.h"
#include "video_core/renderer_vulkan/vk_descriptor_pool.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_update_descriptor.h"
#include "video_core/back_thread_stats.h"
#include "video_core/render_view.h"
#include "video_core/shader_notify.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"
#include "video_core/gpu_logging/gpu_logging.h"
#include "common/logging.h"
#include "common/settings.h"

namespace Vulkan {

using Shader::ImageBufferDescriptor;
using Shader::Backend::SPIRV::RESCALING_LAYOUT_WORDS_OFFSET;
using Tegra::Texture::TexturePair;

namespace {
struct ByteAddressedRange {
    VAddr address;
    u64 size;

    [[nodiscard]] constexpr bool Overlaps(const ByteAddressedRange& other) const noexcept {
        return address < other.address + other.size && other.address < address + size;
    }
};

std::vector<ByteAddressedRange> ByteAddressedMappedRanges(Tegra::MemoryManager& memory,
                                                          GPUVAddr address, u64 size) {
    if (size == 0 || address > (std::numeric_limits<u64>::max)() - size ||
        !memory.IsWithinGPUAddressRange(address + size - 1)) {
        throw Shader::RuntimeError("Unknown packed surface access range {:#x}+{:#x}", address,
                                   size);
    }
    std::vector<ByteAddressedRange> ranges;
    while (size != 0) {
        const u64 count{(std::min)(size, u64{0x1000} - (address & 0xfff))};
        const auto mapped{memory.GpuToCpuAddress(address)};
        if (!mapped || *mapped > (std::numeric_limits<u64>::max)() - count) {
            throw Shader::RuntimeError("Unmapped packed surface access range at {:#x}", address);
        }
        if (!ranges.empty() && ranges.back().address + ranges.back().size == *mapped) {
            ranges.back().size += count;
        } else {
            ranges.push_back({*mapped, count});
        }
        address += count;
        size -= count;
    }
    return ranges;
}
} // namespace

ComputePipeline::ComputePipeline(const Device& device_, Scheduler& scheduler, vk::PipelineCache& pipeline_cache_,
                                 DescriptorPool& descriptor_pool,
                                 GuestDescriptorQueue& guest_descriptor_queue_,
                                 DescriptorBufferRing& descriptor_buffer_ring_,
                                 Common::ThreadWorker* thread_worker,
                                 PipelineStatistics* pipeline_statistics,
                                 VideoCore::ShaderNotify* shader_notify, const Shader::Info& info_,
                                 vk::ShaderModule spv_module_, u64 shader_hash_)
    : device{device_},
      pipeline_cache(pipeline_cache_), guest_descriptor_queue{guest_descriptor_queue_},
      descriptor_buffer_ring{descriptor_buffer_ring_}, info{info_},
      shader_hash{shader_hash_}, spv_module(std::move(spv_module_)) {
    if (shader_notify) {
        shader_notify->MarkShaderBuilding();
    }
    std::copy_n(info.constant_buffer_used_sizes.begin(), uniform_buffer_sizes.size(),
                uniform_buffer_sizes.begin());
    num_descriptor_entries = NumDescriptorEntries(info);

    DescriptorLayoutBuilder builder{device};
    builder.Add(info, VK_SHADER_STAGE_COMPUTE_BIT);

    uses_push_descriptor = builder.CanUsePushDescriptor();
    uses_descriptor_buffer = builder.CanUseDescriptorBuffer() && descriptor_buffer_ring.IsValid();
    descriptor_set_layout =
        builder.CreateDescriptorSetLayout(uses_push_descriptor, uses_descriptor_buffer);
    if (uses_descriptor_buffer) {
        descriptor_buffer_layout = builder.MakeDescriptorBufferLayout(*descriptor_set_layout);
        if (!descriptor_buffer_ring.CanAllocate(descriptor_buffer_layout.size)) {
            LOG_DEBUG(Render_Vulkan,
                        "Compute shader {:016X} needs {} descriptor bytes per dispatch, falling "
                        "back to sets",
                        shader_hash, descriptor_buffer_layout.size);
            uses_descriptor_buffer = false;
            descriptor_buffer_layout = {};
            descriptor_set_layout = builder.CreateDescriptorSetLayout(false);
        }
    }
    pipeline_layout = builder.CreatePipelineLayout(*descriptor_set_layout);
    if (!uses_descriptor_buffer) {
        descriptor_update_template =
            builder.CreateTemplate(*descriptor_set_layout, *pipeline_layout, uses_push_descriptor);
        if (!uses_push_descriptor) {
            descriptor_allocator =
                descriptor_pool.Allocator(device, scheduler, *descriptor_set_layout, info);
        }
    }

    auto func{[this, shader_notify, pipeline_statistics] {
        const VkPipelineShaderStageRequiredSubgroupSizeCreateInfoEXT subgroup_size_ci{
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO_EXT,
            .pNext = nullptr,
            .requiredSubgroupSize = GuestWarpSize,
        };
        // Only warp-level ops observe the subgroup size. Forcing 32 on other shaders makes Intel
        // compile SIMD32, which can spill a register-heavy kernel for minutes (Mario Kart World).
        const bool uses_warp_ops = info.uses_subgroup_vote || info.uses_subgroup_invocation_id ||
                                   info.uses_subgroup_shuffles || info.uses_subgroup_mask ||
                                   info.uses_quad_shuffles || info.uses_fswzadd;
        VkPipelineCreateFlags flags{};
        if (device.IsKhrPipelineExecutablePropertiesEnabled() && Settings::values.renderer_debug.GetValue()) {
            flags |= VK_PIPELINE_CREATE_CAPTURE_STATISTICS_BIT_KHR;
        }
        if (uses_descriptor_buffer) {
            flags |= VK_PIPELINE_CREATE_DESCRIPTOR_BUFFER_BIT_EXT;
        }
        const VkComputePipelineCreateInfo compute_ci{
            .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
            .pNext = nullptr,
            .flags = flags,
            .stage{
                .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                .pNext = device.IsExtSubgroupSizeControlSupported() && uses_warp_ops
                             ? &subgroup_size_ci
                             : nullptr,
                .flags = 0,
                .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                .module = *spv_module,
                .pName = "main",
                .pSpecializationInfo = nullptr,
            },
            .layout = *pipeline_layout,
            .basePipelineHandle = 0,
            .basePipelineIndex = 0,
        };
        // V4.3 (docs/speed-round.md, statistics): the driver compile, a stage of the build this thread measures (the
        // load) or an event of its own on a pipeline worker. A failed compile is not counted.
        const bool timed = VideoCommon::BackStats::Enabled();
        const u64 driver_start = timed ? VideoCommon::ShaderBuildStats::NowNs() : 0;
        try {
            pipeline = device.GetLogical().CreateComputePipeline(compute_ci, *pipeline_cache);
        } catch (const vk::Exception& exception) {
            LOG_CRITICAL(Render_Vulkan, "Adreno rejected compute shader {:016X}: {}", shader_hash,
                         exception.what());
            std::scoped_lock lock{build_mutex};
            is_built = true;
            build_condvar.notify_one();
            if (shader_notify) {
                shader_notify->MarkShaderComplete();
            }
            return;
        }

        if (timed) {
            VideoCommon::BackStats::ShaderBuildDone(VideoCommon::ShaderBuildStats::NoteDriver(
                VideoCommon::BackStats::shared.shader_builds, VideoCommon::ShaderBuildStats::Event::ComputeDriver,
                std::span<const u64>{&shader_hash, 1}, VideoCommon::ShaderBuildStats::NowNs() - driver_start));
        }

        // Log compute pipeline creation
        if (GPU::Logging::IsActive()) {
            GPU::Logging::GPULogger::GetInstance().LogPipelineStateChange(
                "ComputePipeline created"
            );
        }

        if (pipeline_statistics) {
            pipeline_statistics->Collect(device, *pipeline);
        }
        std::scoped_lock lock{build_mutex};
        is_built = true;
        build_condvar.notify_one();
        if (shader_notify) {
            shader_notify->MarkShaderComplete();
        }
    }};
    if (thread_worker) {
        thread_worker->QueueWork(std::move(func));
    } else {
        func();
    }
}

// docs/critical-path-study.md 10.141 DC1: what the parts of Configure hand each other. The handle words are captured once and
// the texture side decodes them; the views and samplers go from the texture side's resolution to its descriptors (and, with
// texel buffers, to the buffer cache's texel binds); the rescaling words are filled by the image descriptors.
struct ComputePipeline::SidesScratch {
    boost::container::small_vector<u32, 64> handle_words;
    boost::container::small_vector<VideoCommon::ImageViewInOut, 64> views;
    boost::container::small_vector<VideoCommon::SamplerId, 64> samplers;
    RescalingPushConstant rescaling;
    /// DC2: the compute TIC and TSC, read from the engine before the steps; the texture side takes them from here.
    VideoCommon::RenderView::ComputeTables tables;
    std::optional<std::pair<const VideoCommon::ImageViewInOut*, VkImageView>> shadow_override;
    bool sides_on{};
};

// The handle words, one per array element, in the order of the descriptors (texture buffers, image buffers, textures,
// images): the texture side's guest memory reads besides the tables, so that a later step can take them from the capture
// instead of the memory. Raw: TexturePair splits them where they are used.
void ComputePipeline::CaptureHandles(const Tegra::Engines::KeplerCompute& kepler_compute,
                                     Tegra::MemoryManager& gpu_memory,
                                     boost::container::small_vector<u32, 64>& handle_words, bool sides_on) const {
    const VideoCommon::BackStats::SideScope capture_side{sides_on, VideoCommon::DrawSides::Side::Texture};
    const auto& qmd{kepler_compute.launch_description};
    const auto& cbufs{qmd.const_buffer_config};
    const auto read_word{[&](const auto& desc, u32 index) -> u32 {
        ASSERT(((qmd.const_buffer_enable_mask >> desc.cbuf_index) & 1) != 0);
        const u32 index_offset{index << desc.size_shift};
        const u32 offset{desc.cbuf_offset + index_offset};
        const GPUVAddr addr{cbufs[desc.cbuf_index].Address() + offset};
        // S18 D1: a word past the bound constant buffer reads as 0, as the hardware's out-of-range constant read gives.
        const auto word_in = [&](u32 bank, u32 word_offset, GPUVAddr word_addr) -> u32 {
            return VideoCommon::CbufArrayRead::WordInside(word_offset, cbufs[bank].size) ? gpu_memory.Read<u32>(word_addr) : 0U;
        };
        if constexpr (std::is_same_v<decltype(desc), const Shader::TextureDescriptor&> ||
                      std::is_same_v<decltype(desc), const Shader::TextureBufferDescriptor&>) {
            if (desc.has_secondary) {
                ASSERT(((qmd.const_buffer_enable_mask >> desc.secondary_cbuf_index) & 1) != 0);
                const u32 secondary_offset{desc.secondary_cbuf_offset};
                const GPUVAddr separate_addr{cbufs[desc.secondary_cbuf_index].Address() +
                                             secondary_offset};
                const u32 lhs_raw{word_in(desc.cbuf_index, offset, addr) << desc.shift_left};
                const u32 rhs_raw{word_in(desc.secondary_cbuf_index, secondary_offset, separate_addr)
                                  << desc.secondary_shift_left};
                return lhs_raw | rhs_raw;
            }
        }
        return word_in(desc.cbuf_index, offset, addr);
    }};
    const auto capture{[&](const auto& descriptors) {
        for (const auto& desc : descriptors) {
            for (u32 index = 0; index < desc.count; ++index) {
                handle_words.push_back(read_word(desc, index));
            }
        }
    }};
    handle_words.clear();
    capture(info.texture_buffer_descriptors);
    capture(info.image_buffer_descriptors);
    capture(info.texture_descriptors);
    capture(info.image_descriptors);
}

// Buffer side, first part: the uniform state and the storage binds (their addresses are read from the constant buffers).
void ComputePipeline::BindBufferSide(BufferCache& buffer_cache, SidesScratch& scratch) {
    const VideoCommon::BackStats::SideScope storage_side{scratch.sides_on, VideoCommon::DrawSides::Side::Buffer};
    buffer_cache.SetComputeUniformBufferState(info.constant_buffer_mask, &uniform_buffer_sizes);
    buffer_cache.UnbindComputeStorageBuffers();
    size_t ssbo_index{};
    for (const auto& desc : info.storage_buffers_descriptors) {
        ASSERT(desc.count == 1);
        // The proven write extent goes with the descriptor; the cache resolves it for this dispatch (inventory 7.9.26).
        // Inventory 7.9.42: a buffer behind a pointer table carries the entry's offset in it.
        buffer_cache.BindComputeStorageBuffer(ssbo_index, desc.cbuf_index, desc.cbuf_offset,
                                              desc.is_written, desc.write_extent, desc.indirect_offset);
        ++ssbo_index;
    }
}

// Texture side, first part: the compute tables of the texture cache (TIC and TSC from the engine).
void ComputePipeline::SyncTextureTables(TextureCache& texture_cache, SidesScratch& scratch) {
    const VideoCommon::BackStats::SideScope tables_side{scratch.sides_on, VideoCommon::DrawSides::Side::Texture};
    texture_cache.SynchronizeComputeDescriptors(scratch.tables);
}

// Texture side, second part: the views and samplers of the captured words, the views resolved by the texture cache.
void ComputePipeline::ResolveTextureSide(bool via_header_index, std::span<const u32> handle_words,
                                         TextureCache& texture_cache, SidesScratch& scratch) {
    const VideoCommon::BackStats::SideScope handles_side{scratch.sides_on, VideoCommon::DrawSides::Side::Texture};
    const u32* word{handle_words.data()};
    auto& views{scratch.views};
    auto& samplers{scratch.samplers};
    views.clear();
    samplers.clear();
    const auto add_image{[&](const auto& desc, bool blacklist) {
        for (u32 index = 0; index < desc.count; ++index) {
            const auto handle{TexturePair(*word++, via_header_index)};
            views.push_back({
                .index = handle.first,
                .blacklist = blacklist,
                .id = {},
            });
        }
    }};
    for (const auto& desc : info.texture_buffer_descriptors) {
        add_image(desc, false);
    }
    for (const auto& desc : info.image_buffer_descriptors) {
        add_image(desc, false);
    }
    for (const auto& desc : info.texture_descriptors) {
        for (u32 index = 0; index < desc.count; ++index) {
            const auto handle{TexturePair(*word++, via_header_index)};
            views.push_back({handle.first});

            VideoCommon::SamplerId sampler = texture_cache.GetSamplerId(handle.second, true);
            samplers.push_back(sampler);
        }
    }
    for (const auto& desc : info.image_descriptors) {
        add_image(desc, desc.is_written);
    }
    ASSERT(word == handle_words.data() + handle_words.size());
    texture_cache.FillImageViews(std::span(views.data(), views.size()), true);
}

// Between the sides: the texel buffer binds. The view comes from the texture side and the binding goes to the buffer cache,
// so a pipeline with texel buffers needs the texture side's resolution before the buffer side's update.
void ComputePipeline::BindTexelBuffers(BufferCache& buffer_cache, TextureCache& texture_cache, SidesScratch& scratch) {
    {
        const VideoCommon::BackStats::SideScope unbind_side{scratch.sides_on, VideoCommon::DrawSides::Side::Buffer};
        buffer_cache.UnbindComputeTextureBuffers();
    }
    size_t index{};
    const auto add_buffer{[&](const auto& desc) {
        // The view comes from the texture cache and the binding goes to the buffer cache: Mixed.
        const VideoCommon::BackStats::SideScope mixed_side{scratch.sides_on, VideoCommon::DrawSides::Side::Mixed, VideoCommon::DrawSides::Site::MixedTextureBufferBinds};
        constexpr bool is_image = std::is_same_v<decltype(desc), const ImageBufferDescriptor&>;
        for (u32 i = 0; i < desc.count; ++i) {
            bool is_written{false};
            if constexpr (is_image) {
                is_written = desc.is_written;
            }
            ImageView& image_view = texture_cache.GetImageView(scratch.views[index].id);
            PixelFormat format{image_view.format};
            if constexpr (is_image) {
                if (const auto explicit_format{PixelFormatFromImageFormat(desc.format)}) {
                    format = *explicit_format;
                }
            }
            buffer_cache.BindComputeTextureBuffer(index, image_view.GpuAddr(),
                                                  image_view.BufferSize(), format,
                                                  is_written, is_image);
            ++index;
        }
    }};
    std::ranges::for_each(info.texture_buffer_descriptors, add_buffer);
    std::ranges::for_each(info.image_buffer_descriptors, add_buffer);
}

// Buffer side, second part: the update (uploads, storage resolution), the buffer descriptors and the barrier after copies.
void ComputePipeline::UpdateBufferSide(BufferCache& buffer_cache, SidesScratch& scratch) {
    {
        const VideoCommon::BackStats::SideScope buffers_side{scratch.sides_on, VideoCommon::DrawSides::Side::Buffer};
        buffer_cache.UpdateComputeBuffers(info.stores_global_memory);
        buffer_cache.BindHostComputeBuffers();
    }
    if (buffer_cache.any_buffer_uploaded) {
        const VideoCommon::BackStats::SideScope barrier_side{scratch.sides_on, VideoCommon::DrawSides::Side::Mixed, VideoCommon::DrawSides::Site::MixedPostCopyBarrier};
        buffer_cache.runtime.PostCopyBarrier();
        buffer_cache.any_buffer_uploaded = false;
    }
}

// Prepare a packed half-width R32_UINT shadow when a byte-addressed 32-bit surface store targets an
// R16_FLOAT image (ported from zortos293/lichii nx2 vk_compute_pipeline.cpp).
void ComputePipeline::PrepareByteAddressedShadow(
    Tegra::Engines::KeplerCompute& kepler_compute, Tegra::MemoryManager& gpu_memory,
    TextureCache& texture_cache, TextureCacheRuntime* texture_runtime, SidesScratch& scratch,
    std::optional<ByteAddressedShadow>* byte_addressed_shadow) {
    if (!HasByteAddressedImages()) {
        return;
    }
    const auto& views = scratch.views;
    std::optional<size_t> shadow_index;
    size_t image_index{Shader::NumDescriptors(info.texture_buffer_descriptors) +
                       Shader::NumDescriptors(info.image_buffer_descriptors) +
                       Shader::NumDescriptors(info.texture_descriptors)};
    for (const auto& desc : info.image_descriptors) {
        for (u32 i = 0; i < desc.count; ++i, ++image_index) {
            const auto& view{texture_cache.GetImageView(views[image_index].id)};
            if (!desc.is_byte_addressed || view.format != PixelFormat::R16_FLOAT) {
                continue;
            }
            if (shadow_index || !texture_runtime || !byte_addressed_shadow ||
                !kepler_compute.IsNativeMode() || kepler_compute.GetIndirectComputeAddress() ||
                desc.count != 1 || desc.is_read || !desc.is_written ||
                desc.type != Shader::TextureType::Color2D ||
                desc.format != Shader::ImageFormat::R32_UINT || info.uses_global_memory) {
                throw Shader::RuntimeError(
                    "Unsupported packed R16 surface dispatch or unbounded global access");
            }
            shadow_index = image_index;
        }
    }
    if (!shadow_index) {
        return;
    }
    const auto& qmd = kepler_compute.launch_description;
    if (!kepler_compute.GetIndirectListSlot()) {
        const auto max_dim{device.GetMaxComputeWorkGroupCount()};
        if (qmd.grid_dim_x == 0 || qmd.grid_dim_y == 0 || qmd.grid_dim_z == 0 ||
            qmd.grid_dim_x > max_dim[0] || qmd.grid_dim_y > max_dim[1] ||
            qmd.grid_dim_z > max_dim[2]) {
            throw Shader::RuntimeError("Invalid packed R16 surface dispatch dimensions");
        }
    }
    const auto& target_view{texture_cache.GetImageView(views[*shadow_index].id)};
    const auto* target{target_view.BackingImage()};
    if (!target) {
        throw Shader::RuntimeError("Unknown packed R16 surface backing");
    }
    const auto target_ranges{
        ByteAddressedMappedRanges(gpu_memory, target->gpu_addr, target->guest_size_bytes)};
    for (size_t i = 0; i < views.size(); ++i) {
        if (i == *shadow_index) {
            continue;
        }
        const auto& view{texture_cache.GetImageView(views[i].id)};
        if (view.IsBuffer()) {
            continue;
        }
        const auto* image{view.BackingImage()};
        if (!image) {
            throw Shader::RuntimeError("Unknown packed R16 surface peer image at binding {}", i);
        }
        for (const auto& a : target_ranges) {
            for (const auto& b :
                 ByteAddressedMappedRanges(gpu_memory, image->gpu_addr, image->guest_size_bytes)) {
                if (a.Overlaps(b)) {
                    throw Shader::RuntimeError("Aliased packed R16 surface peer image at binding {}",
                                               i);
                }
            }
        }
    }
    *byte_addressed_shadow = texture_runtime->CreateByteAddressedShadow(target_view);
    scratch.shadow_override = std::make_pair(&views[*shadow_index], (*byte_addressed_shadow)->view);
}

// Texture side, last part: the texture and image descriptors, after the buffer descriptors in the queue.
void ComputePipeline::PushTextureSide(TextureCache& texture_cache, SidesScratch& scratch) {
    const VideoCommon::SamplerId* samplers_it{scratch.samplers.data()};
    const VideoCommon::ImageViewInOut* views_it{scratch.views.data()};
    const VideoCommon::BackStats::SideScope push_side{scratch.sides_on, VideoCommon::DrawSides::Side::Texture};
    PushImageDescriptors(texture_cache, guest_descriptor_queue, info, scratch.rescaling,
                         samplers_it, views_it, nullptr, scratch.shadow_override);
}

// docs/critical-path-study.md 10.153 DC3 (posted_dispatch=on): Configure in two halves on two threads, in the split order
// (kSplitComputeSteps): E captures and runs the buffer side, R runs the texture side and the bind. No sides probes: a
// dispatch is not posted with them on (the diagnostic refusal).
void ComputePipeline::CaptureForPost(const Tegra::Engines::KeplerCompute& kepler_compute,
                                     Tegra::MemoryManager& gpu_memory, PostedHalf& half) const {
    half.tables = VideoCommon::RenderView::ReadComputeTables(kepler_compute);
    half.via_header_index = kepler_compute.launch_description.linked_tsc != 0;
    CaptureHandles(kepler_compute, gpu_memory, half.handle_words, false);
}

void ComputePipeline::ConfigureBufferHalf(Scheduler& scheduler, BufferCache& buffer_cache, PostedHalf& half) {
    ASSERT(!HasTexelBuffers() && !HasByteAddressedImages());
    guest_descriptor_queue.Acquire(scheduler, num_descriptor_entries, uses_descriptor_buffer);
    half.draw_start = guest_descriptor_queue.DrawStart();
    half.descriptor_data = guest_descriptor_queue.UpdateData();
    SidesScratch scratch;
    BindBufferSide(buffer_cache, scratch);
    // BindTexelBuffers' part without texel buffers: the compute texture buffers of an earlier dispatch are unbound, so the
    // update does not take them.
    buffer_cache.UnbindComputeTextureBuffers();
    UpdateBufferSide(buffer_cache, scratch);
    // The buffer descriptors end where the image descriptors begin (the descriptor order of the layout); R writes those
    // into the range reserved here, and the next Acquire starts after it.
    half.texture_offset = guest_descriptor_queue.OffsetInDraw();
    guest_descriptor_queue.EndDrawRanges(half.texture_offset + Shader::NumDescriptors(info.texture_descriptors) +
                                         Shader::NumDescriptors(info.image_descriptors));
}

bool ComputePipeline::ConfigureTextureHalf(Scheduler& scheduler, TextureCache& texture_cache, const PostedHalf& half) {
    SidesScratch scratch;
    scratch.tables = half.tables;
    SyncTextureTables(texture_cache, scratch);
    ResolveTextureSide(half.via_header_index, half.handle_words, texture_cache, scratch);
    const VideoCommon::SamplerId* samplers_it{scratch.samplers.data()};
    const VideoCommon::ImageViewInOut* views_it{scratch.views.data()};
    DescriptorRangeWriter writer{half.draw_start, half.draw_start + half.texture_offset};
    PushImageDescriptors(texture_cache, writer, info, scratch.rescaling, samplers_it, views_it);
    return RecordBind(scheduler, scratch.rescaling, half.descriptor_data);
}

bool ComputePipeline::Configure(Tegra::Engines::KeplerCompute& kepler_compute,
                                Tegra::MemoryManager& gpu_memory, Scheduler& scheduler,
                                BufferCache& buffer_cache, TextureCache& texture_cache,
                                VideoCommon::RenderView::ComputeSidesMode sides,
                                TextureCacheRuntime* texture_runtime,
                                std::optional<ByteAddressedShadow>* byte_addressed_shadow) {
    // docs/draw-path-plan.md 24 (PD-0), statistics only: the sides of the dispatch, as in GraphicsPipeline::ConfigureImpl.
    SidesScratch scratch;
    scratch.sides_on = VideoCommon::BackStats::SidesProbes();
    VideoCommon::BackStats::SidesDraw sides_draw{scratch.sides_on, VideoCommon::DrawSides::Path::Compute};
    {
        const VideoCommon::BackStats::SideScope acquire_side{scratch.sides_on, VideoCommon::DrawSides::Side::Mixed, VideoCommon::DrawSides::Site::MixedQueueAcquire};
        guest_descriptor_queue.Acquire(scheduler, num_descriptor_entries, uses_descriptor_buffer);
    }
    // docs/critical-path-study.md 10.141 DC1: the parts in the order the plan gives (joint: the order of before; split: the
    // buffer side whole before the texture side). A split plan never has texel buffers or byte-addressed images.
    namespace RV = VideoCommon::RenderView;
    ASSERT(sides != RV::ComputeSidesMode::Split || (!HasTexelBuffers() && !HasByteAddressedImages()));
    // docs/critical-path-study.md 10.141 DC2: the tables are read here, on the thread that owns the engine, so that the
    // texture side reads no compute engine state (DC3 carries them to the render thread).
    scratch.tables = RV::ReadComputeTables(kepler_compute);
    const RV::ComputeSteps& steps =
        sides == RV::ComputeSidesMode::Split ? RV::kSplitComputeSteps : RV::kJointComputeSteps;
    for (const RV::ComputeStep step : steps) {
        switch (step) {
        case RV::ComputeStep::CaptureHandles:
            CaptureHandles(kepler_compute, gpu_memory, scratch.handle_words, scratch.sides_on);
            break;
        case RV::ComputeStep::BindBuffers:
            BindBufferSide(buffer_cache, scratch);
            break;
        case RV::ComputeStep::SyncTables:
            SyncTextureTables(texture_cache, scratch);
            break;
        case RV::ComputeStep::ResolveTextures:
            ResolveTextureSide(kepler_compute.launch_description.linked_tsc != 0, scratch.handle_words, texture_cache,
                               scratch);
            PrepareByteAddressedShadow(kepler_compute, gpu_memory, texture_cache, texture_runtime,
                                       scratch, byte_addressed_shadow);
            break;
        case RV::ComputeStep::BindTexelBuffers:
            BindTexelBuffers(buffer_cache, texture_cache, scratch);
            break;
        case RV::ComputeStep::UpdateBuffers:
            UpdateBufferSide(buffer_cache, scratch);
            break;
        case RV::ComputeStep::PushTextures:
            PushTextureSide(texture_cache, scratch);
            break;
        }
    }
    sides_draw.End(); // the record of the dispatch is not part of the sides
    return RecordBind(scheduler, scratch.rescaling, guest_descriptor_queue.UpdateData());
}

bool ComputePipeline::RecordBind(Scheduler& scheduler, const RescalingPushConstant& rescaling,
                                 const DescriptorUpdateEntry* descriptor_data) {
    if (!is_built.load(std::memory_order::relaxed)) {
        // Wait for the pipeline to be built
        scheduler.Record([this](vk::CommandBuffer) {
            // V4.3 (docs/speed-round.md, statistics): how long the Vulkan worker waits here, only when it does.
            u64 wait_start = 0;
            {
                std::unique_lock lock{build_mutex};
                if (!is_built.load(std::memory_order::relaxed)) {
                    VideoCommon::ShaderBuildStats::NotePipelineWait(); // always on (8.4, shader light)
                    if (VideoCommon::BackStats::Enabled()) {
                        wait_start = VideoCommon::ShaderBuildStats::NowNs();
                    }
                }
                build_condvar.wait(lock, [this] { return is_built.load(std::memory_order::relaxed); });
            }
            if (wait_start != 0) {
                VideoCommon::BackStats::ShaderBuildDone(VideoCommon::ShaderBuildStats::NoteWait(
                    VideoCommon::BackStats::shared.shader_builds, VideoCommon::ShaderBuildStats::Event::ComputeWait,
                    std::span<const u64>{&shader_hash, 1}, VideoCommon::ShaderBuildStats::NowNs() - wait_start));
            }
        });
    }

    // Log compute pipeline binding
    if (GPU::Logging::IsActive() &&
        Settings::values.gpu_log_vulkan_calls.GetValue()) {
        GPU::Logging::GPULogger::GetInstance().LogPipelineBind(true, "compute pipeline");
    }

    VkDeviceSize descriptor_buffer_offset{};
    u32 descriptor_buffer_chunk{};
    if (uses_descriptor_buffer) {
        const DescriptorBufferRing::Allocation alloc{
            descriptor_buffer_ring.Allocate(scheduler, descriptor_buffer_layout.size)};
        if (!alloc.host) {
            LOG_DEBUG(Render_Vulkan, "Failed to reserve descriptor memory, skipping dispatch");
            return false;
        }
        WriteDescriptorBuffer(device, descriptor_buffer_layout, descriptor_data, alloc.host);
        descriptor_buffer_offset = alloc.offset;
        descriptor_buffer_chunk = alloc.chunk;
    }

    const bool bind_descriptor_buffer{
        uses_descriptor_buffer && scheduler.UpdateDescriptorBufferChunk(descriptor_buffer_chunk)};

    const bool is_rescaling = !info.texture_descriptors.empty() || !info.image_descriptors.empty();
    scheduler.Record([this, descriptor_data, is_rescaling, descriptor_buffer_offset,
                      descriptor_buffer_chunk, bind_descriptor_buffer,
                      rescaling_data = rescaling.Data()](vk::CommandBuffer cmdbuf) {
        if (bind_descriptor_buffer) {
            const VkDescriptorBufferBindingInfoEXT binding_info{
                descriptor_buffer_ring.BindingInfo(descriptor_buffer_chunk)};
            cmdbuf.BindDescriptorBuffersEXT(binding_info);
        }
        if (!pipeline) {
            return;
        }
        cmdbuf.BindPipeline(VK_PIPELINE_BIND_POINT_COMPUTE, *pipeline);
        if (!descriptor_set_layout) {
            return;
        }
        if (is_rescaling) {
            cmdbuf.PushConstants(*pipeline_layout, VK_SHADER_STAGE_COMPUTE_BIT,
                                 RESCALING_LAYOUT_WORDS_OFFSET, sizeof(rescaling_data),
                                 rescaling_data.data());
        }
        if (uses_descriptor_buffer) {
            const u32 buffer_index{};
            cmdbuf.SetDescriptorBufferOffsetsEXT(VK_PIPELINE_BIND_POINT_COMPUTE, *pipeline_layout,
                                                 0, buffer_index, descriptor_buffer_offset);
        } else if (uses_push_descriptor) {
            cmdbuf.PushDescriptorSetWithTemplateKHR(*descriptor_update_template, *pipeline_layout,
                                                    0, descriptor_data);
        } else {
            const VkDescriptorSet descriptor_set{descriptor_allocator.Commit()};
            const vk::Device& dev{device.GetLogical()};
            dev.UpdateDescriptorSet(descriptor_set, *descriptor_update_template, descriptor_data);
            cmdbuf.BindDescriptorSets(VK_PIPELINE_BIND_POINT_COMPUTE, *pipeline_layout, 0,
                                      descriptor_set, nullptr);
        }
    });
    return true;
}

} // namespace Vulkan

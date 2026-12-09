// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <optional>
#include <bit>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <iterator>
#include <mutex>
#include <span>
#include <string>

#include <boost/container/small_vector.hpp>
#include <boost/container/static_vector.hpp>
#include <fmt/format.h>

#include "video_core/renderer_vulkan/pipeline_helper.h"

#include "common/bit_field.h"
#include "common/log_budget.h"
#include "shader_recompiler/exception.h"
#include "video_core/renderer_vulkan/maxwell_to_vk.h"
#include "video_core/renderer_vulkan/pipeline_statistics.h"
#include "video_core/back_thread_stats.h"
#include "video_core/draw_split.h"
#include "video_core/render_thread.h"
#include "shader_recompiler/index_program.h"
#include "video_core/texture_cache/cbuf_array_read.h"
#include "video_core/texture_cache/buffer_texture_record.h"
#include "video_core/renderer_vulkan/vk_buffer_cache.h"
#include "video_core/renderer_vulkan/vk_graphics_pipeline.h"
#include "video_core/renderer_vulkan/vk_render_pass_cache.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_texture_cache.h"
#include "video_core/renderer_vulkan/vk_update_descriptor.h"
#include "video_core/shader_notify.h"
#include "video_core/native_vprs.h"
#include "video_core/texture_cache/lookup_memo.h"
#include "video_core/texture_cache/texture_cache.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/gpu_logging/gpu_logging.h"
#include "video_core/gpu_written_pages.h"
#include "video_core/feedback_barrier.h"
#include "core/policy_registry.h"
#include "common/settings.h"

#if defined(_MSC_VER) && defined(NDEBUG)
#define LAMBDA_FORCEINLINE [[msvc::forceinline]]
#else
#define LAMBDA_FORCEINLINE
#endif

namespace Vulkan {

namespace {
using boost::container::small_vector;
using boost::container::static_vector;
using Shader::ImageBufferDescriptor;
using Shader::Backend::SPIRV::RENDERAREA_LAYOUT_OFFSET;
using Shader::Backend::SPIRV::RESCALING_LAYOUT_DOWN_FACTOR_OFFSET;
using Shader::Backend::SPIRV::RESCALING_LAYOUT_WORDS_OFFSET;
using Tegra::Texture::TexturePair;
using VideoCore::Surface::PixelFormat;
using VideoCore::Surface::PixelFormatFromDepthFormat;
using VideoCore::Surface::PixelFormatFromRenderTargetFormat;

constexpr size_t NUM_STAGES = Maxwell::MaxShaderStage;

/// The bytes of a buffer-backed table of texture handles a draw reads: its elements, the offset of the field in them and 8
/// more (the posted draw captures the same bytes it would read in the lent draw).
[[nodiscard]] u64 HandleTableSpan(const Shader::TextureDescriptor& desc) {
    const auto& source = desc.buffer_source;
    return (std::min)(u64{source.size}, u64{desc.count} * source.stride + (std::max)(source.offset, source.stride) + 8);
}

enum class StagedHandleTableOutcome : u8 {
    None,
    Staged,
    SingleRecord,
    TableSpanLimit,
    TableCopiesLimit,
    TableBytesLimit,
    TableNoBuffer,
};

struct StagedHandleTableCounters {
    u64 single_record{};
    u64 table_span_limit{};
    u64 table_copies_limit{};
    u64 table_bytes_limit{};
    u64 table_no_buffer{};
    u64 table_staged{};
    u64 max_span{};
    u64 max_gpu_bytes{};
};

/// Diagnostic breakdown for handle_table_read=staged (docs/critical-path-study.md 10.226): called only when
/// staged != nullptr, on Thread E (GPUBack), so plain counters suffice and lend pays zero overhead.
void NoteStagedHandleTableOutcome(StagedHandleTableOutcome outcome, u64 bytes = 0) {
    static StagedHandleTableCounters stats{};
    switch (outcome) {
    case StagedHandleTableOutcome::Staged:
        ++stats.table_staged;
        break;
    case StagedHandleTableOutcome::SingleRecord:
        ++stats.single_record;
        break;
    case StagedHandleTableOutcome::TableSpanLimit:
        ++stats.table_span_limit;
        stats.max_span = (std::max)(stats.max_span, bytes);
        break;
    case StagedHandleTableOutcome::TableCopiesLimit:
        ++stats.table_copies_limit;
        break;
    case StagedHandleTableOutcome::TableBytesLimit:
        ++stats.table_bytes_limit;
        stats.max_gpu_bytes = (std::max)(stats.max_gpu_bytes, bytes);
        break;
    case StagedHandleTableOutcome::TableNoBuffer:
        ++stats.table_no_buffer;
        break;
    case StagedHandleTableOutcome::None:
        return;
    }
    const u64 total = stats.single_record + stats.table_span_limit + stats.table_copies_limit +
                      stats.table_bytes_limit + stats.table_no_buffer + stats.table_staged;
    if (total == 1 || (total & 127) == 0) {
        LOG_INFO(Render_Vulkan,
                 "[HandleTableStaged] staged={} refused(single_record={} span_limit={} copies_limit={} "
                 "bytes_limit={} no_buffer={}) max_span={} max_gpu_bytes={}",
                 stats.table_staged, stats.single_record, stats.table_span_limit, stats.table_copies_limit,
                 stats.table_bytes_limit, stats.table_no_buffer, stats.max_span, stats.max_gpu_bytes);
    }
}

/// Statistics (EDEN_BACK_THREAD_STATS): whether a buffer-backed handle table's bytes changed since
/// its last download at the same address. One table for every ConfigureImpl specialization.
void NoteHandleTableBytes(GPUVAddr base, std::span<const u8> bytes, u64 shared_id = 0) {
    struct LastTable {
        GPUVAddr base;
        u64 hash;
        u64 shared_id;
    };
    static thread_local std::array<LastTable, 16> last_tables{};
    LastTable& slot = last_tables[(base >> 8) & (last_tables.size() - 1)];
    auto& draw_stats = VideoCommon::BackStats::draw_thread;
    if (shared_id != 0 && slot.base == base && slot.shared_id == shared_id) {
        ++draw_stats.table_same;
        return;
    }
    const u64 hash = Common::CityHash64(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    if (slot.base == base) {
        ++(slot.hash == hash ? draw_stats.table_same : draw_stats.table_changed);
    }
    slot = {base, hash, shared_id};
}

/// docs/speed-round.md V10.3 item 1, statistics only: Common::CityHash64 of what a draw's handles resolved from
/// (`handles`) and of what they resolved to (`banks`). Elements outside the compact blocks give their TIC index and
/// blacklist flag, and their sampler through its resolved id (the draw keeps no TSC index of them); each block gives
/// its table's distinct TICs, TSCs and pairs and the pair of every element. The banks are the resolved view ids of the
/// elements outside the blocks, their sampler ids, and the blocks' resolved view and sampler ids. The blocks are in
/// draw order, each covering table->element_tics.size() views and samplers from its first ones.
/// docs/draw-path-plan.md 29 (PD-2 E4a): a handle read of a draw whose words E captured: counted per result (a miss and a
/// difference are the alarms of the "Render thread" line).
/// docs/draw-path-plan.md 29 and 31 (PD-2 E4a, E4e): a miss and a difference are the alarms of the "Render thread" line.
void CountCaptureResult(VideoCommon::RenderView::CaptureResult result) {
    namespace RV = VideoCommon::RenderView;
    if (result == RV::CaptureResult::Miss) [[unlikely]] {
        RV::CheckCounters::Add(RV::checks.handle_misses, 1);
    } else if (result == RV::CaptureResult::Differs) [[unlikely]] {
        RV::CheckCounters::Add(RV::checks.handle_diffs, 1);
    }
}

template <class ReadMemory>
u32 ReadCapturedHandle(const VideoCommon::RenderView::ActiveCapture& active, GPUVAddr address, ReadMemory&& read_memory) {
    namespace RV = VideoCommon::RenderView;
    RV::CaptureResult result{};
    const u32 word = RV::CaptureLookup(*active.capture, active.use, address, read_memory, result);
    CountCaptureResult(result);
    return word;
}

std::pair<u64, u64> HashDrawTextures(std::span<const VideoCommon::ImageViewInOut> views,
                                     std::span<const VideoCommon::SamplerId> samplers,
                                     std::span<const VideoCommon::CompactTextureBlock> blocks,
                                     std::span<const VideoCommon::ImageViewId> view_ids,
                                     std::span<const VideoCommon::SamplerId> sampler_ids) {
    static thread_local std::vector<u64> handles;
    static thread_local std::vector<u64> banks;
    handles.clear();
    banks.clear();
    const auto loose = [&](size_t view_end, size_t sampler_end, size_t& view, size_t& sampler) {
        for (; view < (std::min)(view_end, views.size()); ++view) {
            handles.push_back(u64{views[view].index} | u64{views[view].blacklist} << 32);
            banks.push_back(views[view].id.index);
        }
        for (; sampler < (std::min)(sampler_end, samplers.size()); ++sampler) {
            handles.push_back(u64{samplers[sampler].index} | u64{1} << 33);
            banks.push_back(u64{samplers[sampler].index} | u64{1} << 33);
        }
    };
    size_t view = 0;
    size_t sampler = 0;
    for (const auto& block : blocks) {
        loose(block.first_view, block.first_sampler, view, sampler);
        const auto& table = *block.table;
        handles.push_back(u64{0xb10c} << 48 | table.element_tics.size());
        for (const u32 tic : table.unique_tics) {
            handles.push_back(tic);
        }
        for (const u32 tsc : table.unique_tscs) {
            handles.push_back(u64{tsc} | u64{1} << 33);
        }
        for (const auto& pair : table.pairs) {
            handles.push_back(u64{pair.tic_slot} | u64{pair.tsc_slot} << 32 | u64{pair.excluded} << 63);
        }
        for (const u32 pair : table.element_pairs) {
            handles.push_back(pair);
        }
        for (size_t slot = 0; slot < table.unique_tics.size() && block.view_ids + slot < view_ids.size(); ++slot) {
            banks.push_back(view_ids[block.view_ids + slot].index);
        }
        for (size_t slot = 0; slot < table.unique_tscs.size() && block.sampler_ids + slot < sampler_ids.size(); ++slot) {
            banks.push_back(u64{sampler_ids[block.sampler_ids + slot].index} | u64{1} << 33);
        }
        view = block.first_view + table.element_tics.size();
        sampler = block.first_sampler + table.element_tics.size();
    }
    loose(views.size(), samplers.size(), view, sampler);
    const auto hash = [](const std::vector<u64>& words) {
        return Common::CityHash64(reinterpret_cast<const char*>(words.data()), words.size() * sizeof(u64));
    };
    return {hash(handles), hash(banks)};
}

// The Vulkan stage of the program in a stage slot: task and mesh programs sit in the vertex and tessellation slots
// (B4, docs/native-shader-gaps.md S15.37).
VkShaderStageFlagBits StageFlag(const Shader::Info& info, size_t index) {
    static constexpr std::array stages{
        VK_SHADER_STAGE_VERTEX_BIT,
        VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT,
        VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT,
        VK_SHADER_STAGE_GEOMETRY_BIT,
        VK_SHADER_STAGE_FRAGMENT_BIT,
    };
    if (info.is_task) {
        return VK_SHADER_STAGE_TASK_BIT_EXT;
    }
    if (info.is_mesh) {
        return VK_SHADER_STAGE_MESH_BIT_EXT;
    }
    return stages.at(index);
}

DescriptorLayoutBuilder MakeBuilder(const Device& device, std::span<const Shader::Info> infos) {
    DescriptorLayoutBuilder builder{device};
    for (size_t index = 0; index < infos.size(); ++index) {
        builder.Add(infos[index], StageFlag(infos[index], index));
    }
    return builder;
}

template <class StencilFace>
VkStencilOpState GetStencilFaceState(const StencilFace& face) {
    return {
        .failOp = MaxwellToVK::StencilOp(face.ActionStencilFail()),
        .passOp = MaxwellToVK::StencilOp(face.ActionDepthPass()),
        .depthFailOp = MaxwellToVK::StencilOp(face.ActionDepthFail()),
        .compareOp = MaxwellToVK::ComparisonOp(face.TestFunc()),
        .compareMask = 0,
        .writeMask = 0,
        .reference = 0,
    };
}

bool SupportsPrimitiveRestart(VkPrimitiveTopology topology) {
    static constexpr std::array unsupported_topologies{
        VK_PRIMITIVE_TOPOLOGY_POINT_LIST,
        VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY,
        VK_PRIMITIVE_TOPOLOGY_PATCH_LIST,
        // VK_PRIMITIVE_TOPOLOGY_QUAD_LIST_EXT,
    };
    return std::ranges::find(unsupported_topologies, topology) == unsupported_topologies.end();
}

bool IsLine(VkPrimitiveTopology topology) {
    static constexpr std::array line_topologies{
        VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_STRIP,
        // VK_PRIMITIVE_TOPOLOGY_LINE_LOOP_EXT,
    };
    return std::ranges::find(line_topologies, topology) != line_topologies.end();
}

VkViewportSwizzleNV UnpackViewportSwizzle(u16 swizzle) {
    union Swizzle {
        u32 raw;
        BitField<0, 3, Maxwell::ViewportSwizzle> x;
        BitField<4, 3, Maxwell::ViewportSwizzle> y;
        BitField<8, 3, Maxwell::ViewportSwizzle> z;
        BitField<12, 3, Maxwell::ViewportSwizzle> w;
    };
    const Swizzle unpacked{swizzle};
    return VkViewportSwizzleNV{
        .x = MaxwellToVK::ViewportSwizzle(unpacked.x),
        .y = MaxwellToVK::ViewportSwizzle(unpacked.y),
        .z = MaxwellToVK::ViewportSwizzle(unpacked.z),
        .w = MaxwellToVK::ViewportSwizzle(unpacked.w),
    };
}

PixelFormat DecodeFormat(u8 encoded_format) {
    const auto format{static_cast<Tegra::RenderTargetFormat>(encoded_format)};
    if (format == Tegra::RenderTargetFormat::NONE) {
        return PixelFormat::Invalid;
    }
    return PixelFormatFromRenderTargetFormat(format);
}

RenderPassKey MakeRenderPassKey(const FixedPipelineState& state, const Device& device) {
    RenderPassKey key{};
    std::ranges::transform(state.color_formats, key.color_formats.begin(), DecodeFormat);
    if (state.depth_enabled != 0) {
        const auto depth_format{static_cast<Tegra::DepthFormat>(state.depth_format.Value())};
        key.depth_format = PixelFormatFromDepthFormat(depth_format);
    } else {
        key.depth_format = PixelFormat::Invalid;
    }
    key.samples = MaxwellToVK::MsaaMode(state.msaa_mode);
    const bool has_color = std::ranges::any_of(key.color_formats, [](PixelFormat format) {
        return format != PixelFormat::Invalid;
    });
    key.resolve_color =
        key.samples != VK_SAMPLE_COUNT_1_BIT && has_color && device.IsTiler();
    return key;
}

size_t NumAttachments(const FixedPipelineState& state) {
    size_t num{};
    for (size_t index = 0; index < Maxwell::NumRenderTargets; ++index) {
        const auto format{static_cast<Tegra::RenderTargetFormat>(state.color_formats[index])};
        if (format != Tegra::RenderTargetFormat::NONE) {
            num = index + 1;
        }
    }
    return num;
}

template <typename Spec>
bool Passes(const std::array<vk::ShaderModule, NUM_STAGES>& modules,
            const std::array<Shader::Info, NUM_STAGES>& stage_infos,
            bool replace_fragment) {
    for (size_t stage = 0; stage < NUM_STAGES; ++stage) {
        const bool module_active = modules[stage] && !(replace_fragment && stage == NUM_STAGES - 1);
        if (!Spec::enabled_stages[stage] && module_active) {
            return false;
        }
        const auto& info{stage_infos[stage]};
        if constexpr (!Spec::has_storage_buffers) {
            if (!info.storage_buffers_descriptors.empty()) {
                return false;
            }
        }
        if constexpr (!Spec::has_texture_buffers) {
            if (!info.texture_buffer_descriptors.empty()) {
                return false;
            }
        }
        if constexpr (!Spec::has_image_buffers) {
            if (!info.image_buffer_descriptors.empty()) {
                return false;
            }
        }
        if constexpr (!Spec::has_images) {
            if (!info.image_descriptors.empty()) {
                return false;
            }
        }
    }
    return true;
}

using ConfigureFuncPtr = bool (*)(GraphicsPipeline*, bool);

template <typename Spec, typename... Specs>
ConfigureFuncPtr FindSpec(const std::array<vk::ShaderModule, NUM_STAGES>& modules,
                          const std::array<Shader::Info, NUM_STAGES>& stage_infos,
                          bool replace_fragment) {
    if constexpr (sizeof...(Specs) > 0) {
        if (!Passes<Spec>(modules, stage_infos, replace_fragment)) {
            return FindSpec<Specs...>(modules, stage_infos, replace_fragment);
        }
    }
    return GraphicsPipeline::MakeConfigureSpecFunc<Spec>();
}

struct SimpleVertexFragmentSpec {
    static constexpr std::array<bool, 5> enabled_stages{true, false, false, false, true};
    static constexpr bool has_storage_buffers = false;
    static constexpr bool has_texture_buffers = false;
    static constexpr bool has_image_buffers = false;
    static constexpr bool has_images = false;
};

struct SimpleVertexSpec {
    static constexpr std::array<bool, 5> enabled_stages{true, false, false, false, false};
    static constexpr bool has_storage_buffers = false;
    static constexpr bool has_texture_buffers = false;
    static constexpr bool has_image_buffers = false;
    static constexpr bool has_images = false;
};

struct SimpleStorageSpec {
    static constexpr std::array<bool, 5> enabled_stages{true, false, false, false, true};
    static constexpr bool has_storage_buffers = true;
    static constexpr bool has_texture_buffers = false;
    static constexpr bool has_image_buffers = false;
    static constexpr bool has_images = false;
};

struct SimpleImageSpec {
    static constexpr std::array<bool, 5> enabled_stages{true, false, false, false, true};
    static constexpr bool has_storage_buffers = false;
    static constexpr bool has_texture_buffers = false;
    static constexpr bool has_image_buffers = false;
    static constexpr bool has_images = true;
};

struct DefaultSpec {
    static constexpr std::array<bool, 5> enabled_stages{true, true, true, true, true};
    static constexpr bool has_storage_buffers = true;
    static constexpr bool has_texture_buffers = true;
    static constexpr bool has_image_buffers = true;
    static constexpr bool has_images = true;
};

ConfigureFuncPtr ConfigureFunc(const std::array<vk::ShaderModule, NUM_STAGES>& modules,
                               const std::array<Shader::Info, NUM_STAGES>& infos,
                               bool replace_fragment) {
    return FindSpec<SimpleVertexSpec, SimpleVertexFragmentSpec, SimpleStorageSpec, SimpleImageSpec,
                    DefaultSpec>(modules, infos, replace_fragment);
}

// Policy color_feedback (video_core/feedback_barrier.h): whether a draw that samples one of its colour render targets
// ends the render pass now, when no guest fragment barrier did. The mode is read once per process and logged.
bool ColorFeedbackEndsPass(const Scheduler& scheduler) {
    namespace FB = VideoCommon::FeedbackBarrier;
    static const FB::ColorMode mode = [] {
        const auto m = static_cast<FB::ColorMode>(Core::Policy::Session().color_feedback);
        LOG_INFO(Render_Vulkan, "[ColorFeedback] mode {}", FB::Name(m));
        return m;
    }();
    return FB::EndsRenderPassForColor(mode, scheduler.ReadsLoadedColor());
}

// Counted (5.1): the render passes color_feedback ended, logged at powers of two from 1024.
void EndPassForColorFeedback(Scheduler& scheduler) {
    static std::atomic<u64> ended{};
    const u64 total = ended.fetch_add(1, std::memory_order_relaxed) + 1;
    if (total >= 1024 && std::has_single_bit(total)) {
        LOG_INFO(Render_Vulkan, "[ColorFeedback] render passes ended {} so far", total);
    }
    scheduler.RequestOutsideRenderPassOperationContext();
}

} // Anonymous namespace

// TODO(crueter): This is the worst-formatted code I have EVER seen
GraphicsPipeline::GraphicsPipeline(
    Scheduler& scheduler_, BufferCache& buffer_cache_, TextureCache& texture_cache_,
    vk::PipelineCache& pipeline_cache_, VideoCore::ShaderNotify* shader_notify,
    const Device& device_, DescriptorPool& descriptor_pool,
    GuestDescriptorQueue& guest_descriptor_queue_, DescriptorBufferRing& descriptor_buffer_ring_,
    SharedCbufTextureArrays& shared_cbuf_arrays_, Common::ThreadWorker* worker_thread,
    PipelineStatistics* pipeline_statistics, RenderPassCache& render_pass_cache,
    const GraphicsPipelineCacheKey& key_, std::shared_ptr<const GraphicsShaderModules> modules,
    const std::array<const Shader::Info*, NUM_STAGES>& infos, VkShaderModule occl_flag_module_,
    bool occl_flag_injected_)
    : key{key_}, device{device_}, texture_cache{texture_cache_}, buffer_cache{buffer_cache_},
      pipeline_cache(pipeline_cache_), scheduler{scheduler_},
      guest_descriptor_queue{guest_descriptor_queue_},
      descriptor_buffer_ring{descriptor_buffer_ring_},
      shared_cbuf_arrays{shared_cbuf_arrays_}, spv_modules{std::move(modules)},
      occl_flag_injected{occl_flag_injected_}, occl_flag_module{occl_flag_module_} {
    if (shader_notify) {
        shader_notify->MarkShaderBuilding();
    }
    for (size_t stage = 0; stage < NUM_STAGES; ++stage) {
        const Shader::Info* const info{infos[stage]};
        if (!info) {
            continue;
        }
        stage_infos[stage] = *info;
        enabled_uniform_buffer_masks[stage] = info->constant_buffer_mask;
        std::ranges::copy(info->constant_buffer_used_sizes, uniform_buffer_sizes[stage].begin());
        num_image_elements += Shader::NumDescriptors(info->texture_buffer_descriptors);
        num_image_elements += Shader::NumDescriptors(info->image_buffer_descriptors);
        num_textures += Shader::NumDescriptors(info->texture_descriptors);
        num_image_elements += Shader::NumDescriptors(info->texture_descriptors);
        num_image_elements += Shader::NumDescriptors(info->image_descriptors);
        num_descriptor_entries += Vulkan::NumDescriptorEntries(*info); // the member of the same name hides it
    }
    for (const Shader::Info& info : stage_infos) {
        is_mesh_pipeline |= info.is_task || info.is_mesh;
        has_task_program |= info.is_task;
    }
    if (is_mesh_pipeline) {
        push_constant_stages |= VK_SHADER_STAGE_TASK_BIT_EXT | VK_SHADER_STAGE_MESH_BIT_EXT;
    }
    fragment_has_color0_output = stage_infos[NUM_STAGES - 1].stores_frag_color[0];
    if (infos[NUM_STAGES - 1]) {
        const auto& frag{stage_infos[NUM_STAGES - 1]};
        const bool frag_atomics =
            frag.uses_global_increment || frag.uses_global_decrement ||
            frag.uses_shared_increment || frag.uses_shared_decrement || frag.uses_atomic_f32_add ||
            frag.uses_atomic_f16x2_add || frag.uses_atomic_f16x2_min ||
            frag.uses_atomic_f16x2_max || frag.uses_atomic_f32x2_add ||
            frag.uses_atomic_f32x2_min || frag.uses_atomic_f32x2_max || frag.uses_atomic_s32_min ||
            frag.uses_atomic_s32_max || frag.uses_int64_bit_atomics || frag.uses_atomic_image_u32 ||
            frag.uses_global_atomics;
        const bool key_allows_occl_lean =
            !is_mesh_pipeline && key.unique_hashes[5] != 0 &&
            key.state.alpha_test_func.Value() ==
                FixedPipelineState::PackComparisonOp(Maxwell::ComparisonOp::Always_GL) &&
            key.state.attachment0_dual_source_blend == 0;
        const bool key_allows_occl_inject =
            key.unique_hashes[5] != 0 &&
            key.state.alpha_test_func.Value() ==
                FixedPipelineState::PackComparisonOp(Maxwell::ComparisonOp::Always_GL) &&
            key.state.attachment0_dual_source_blend == 0 &&
            key.state.alpha_to_coverage_enabled == 0;
        const bool writes_storage = std::ranges::any_of(
            frag.storage_buffers_descriptors, [](const auto& desc) { return desc.is_written; });
        const bool writes_images =
            std::ranges::any_of(frag.image_descriptors,
                                [](const auto& desc) { return desc.is_written; }) ||
            std::ranges::any_of(frag.image_buffer_descriptors,
                                [](const auto& desc) { return desc.is_written; });
        const bool frag_side_effect_free =
            !frag.stores_frag_depth && !frag.stores_sample_mask &&
            !frag.stores_global_memory && !frag.uses_typeless_image_writes && !frag_atomics &&
            !writes_storage && !writes_images;
        const bool frag_early_z_safe =
            !frag.uses_subgroup_vote && !frag.uses_subgroup_mask &&
            !frag.uses_subgroup_shuffles && !frag.uses_subgroup_invocation_id &&
            !frag.uses_is_helper_invocation && !frag.uses_quad_shuffles && !frag.uses_fswzadd;
        // PD2-E5-D1 / OCCL_LEAN: what must be false for a fragment stage that has no effect but its color outputs.
        // Read-only storage buffers, read-only images, and global loads have no side effects when color writes are off.
        fragment_occl_lean_eligible =
            key_allows_occl_lean && !frag.uses_demote_to_helper_invocation && frag_side_effect_free;
        const bool already_flag = occl_flag_module != VK_NULL_HANDLE || occl_flag_injected;
        fragment_occl_flag_eligible = fragment_occl_lean_eligible && !already_flag;
        fragment_occl_colour_eligible =
            key_allows_occl_inject && !frag.uses_demote_to_helper_invocation &&
            frag_side_effect_free && frag_early_z_safe && !already_flag;
        fragment_occl_discard_eligible =
            key_allows_occl_inject && key.state.early_z == 0 && key.state.xfb_enabled == 0 &&
            frag.uses_demote_to_helper_invocation && frag_side_effect_free && frag_early_z_safe &&
            !already_flag;
        fragment_store_mask = 0;
        if (occl_flag_module != VK_NULL_HANDLE) {
            fragment_has_color0_output = false;
        } else {
            for (size_t rt = 0; rt < frag.stores_frag_color.size(); ++rt) {
                fragment_store_mask |= frag.stores_frag_color[rt] ? 1u << rt : 0u;
            }
        }
    } else if (occl_flag_module != VK_NULL_HANDLE) {
        // OcclFlag host fragment shader writes no color targets; zero mask guarantees color attachments stay untouched.
        fragment_store_mask = 0;
        fragment_has_color0_output = false;
    } else {
        // Depth-only pipeline with no fragment stage is directly eligible for an early-Z OcclFlag sibling.
        fragment_occl_flag_eligible =
            !is_mesh_pipeline && key.unique_hashes[5] == 0 &&
            key.state.alpha_test_func.Value() ==
                FixedPipelineState::PackComparisonOp(Maxwell::ComparisonOp::Always_GL) &&
            key.state.attachment0_dual_source_blend == 0;
    }

    // docs/draw-path-plan.md 24.3 (PD-1a): the entry range of each (stage, side) in the layout order, from the counts of the
    // stage's descriptors; the split body writes each side into its own ranges. A pipeline it cannot take runs the legacy body.
    {
        std::array<VideoCommon::DrawSplit::StageEntries, VideoCommon::DrawSplit::kMaxStages> entry_counts{};
        bool texture_buffers = false;
        for (size_t stage = 0; stage < NUM_STAGES; ++stage) {
            const Shader::Info& info{stage_infos[stage]};
            if (info.stores_global_memory || info.uses_typeless_image_writes) {
                has_shader_stores = true;
            }
            for (const auto& desc : info.storage_buffers_descriptors) {
                if (desc.is_written) {
                    has_shader_stores = true;
                }
            }
            for (const auto& desc : info.image_descriptors) {
                if (desc.is_written) {
                    has_shader_stores = true;
                }
            }
            for (const auto& desc : info.image_buffer_descriptors) {
                if (desc.is_written) {
                    has_shader_stores = true;
                }
            }
            if (!info.texture_buffer_descriptors.empty() || !info.image_buffer_descriptors.empty()) {
                has_texel_buffers = true;
            }
            if (!info.texture_descriptors.empty() || !info.image_descriptors.empty()) {
                capture_stages_mask |= static_cast<u8>(1u << stage);
            }
            for (const auto& desc : info.texture_descriptors) {
                if (desc.buffer_source.enabled) {
                    has_buffer_texture_source = true;
                }
            }
            // Per DescriptorLayoutBuilder::Add and NumDescriptorEntries: the buffer side writes the constant buffer, storage
            // buffer, texture buffer and image buffer entries of a stage (BindHostStageBuffers); the texture side writes the
            // texture and image entries (PushImageDescriptors).
            entry_counts[stage].buffer = Shader::NumDescriptors(info.constant_buffer_descriptors) +
                                         Shader::NumDescriptors(info.storage_buffers_descriptors) +
                                         Shader::NumDescriptors(info.texture_buffer_descriptors) +
                                         Shader::NumDescriptors(info.image_buffer_descriptors);
            entry_counts[stage].texture = Shader::NumDescriptors(info.texture_descriptors) +
                                          Shader::NumDescriptors(info.image_descriptors);
            texture_buffers |= !info.texture_buffer_descriptors.empty() || !info.image_buffer_descriptors.empty();
        }
        descriptor_ranges = VideoCommon::DrawSplit::ComputeRanges(entry_counts);
        const bool ranges_agree = VideoCommon::DrawSplit::Tiles(descriptor_ranges, entry_counts) &&
                                  descriptor_ranges.total == num_descriptor_entries;
        if (!ranges_agree) {
            LOG_ERROR(Render_Vulkan,
                      "[DrawSides] Graphics pipeline {:016X}: descriptor ranges total {} entries, the layout has {}; the "
                      "pipeline takes the legacy body",
                      key.Hash(), descriptor_ranges.total, num_descriptor_entries);
        }
        legacy_under_split_reason = !ranges_agree ? VideoCommon::DrawSides::LegacyReason::RangesDisagree
                                                  : VideoCommon::DrawSides::LegacyReason::TextureBuffers;
        uses_bindless_texture_heap = std::ranges::any_of(stage_infos, [](const Shader::Info& info) {
            return info.uses_bindless_texture_heap;
        });
        split_body = ranges_agree && !texture_buffers && !uses_bindless_texture_heap;
    }

    DescriptorLayoutBuilder builder{MakeBuilder(device, stage_infos)};
    uses_push_descriptor = builder.CanUsePushDescriptor();
    uses_descriptor_buffer = !uses_bindless_texture_heap && builder.CanUseDescriptorBuffer() &&
                             descriptor_buffer_ring.IsValid();
    descriptor_set_layout = builder.CreateDescriptorSetLayout(
        uses_push_descriptor, uses_descriptor_buffer, uses_bindless_texture_heap);
    if (uses_descriptor_buffer) {
        descriptor_buffer_layout = builder.MakeDescriptorBufferLayout(*descriptor_set_layout);
        if (!descriptor_buffer_ring.CanAllocate(descriptor_buffer_layout.size)) {
            LOG_WARNING(Render_Vulkan,
                        "Graphics pipeline {:016X} needs {} descriptor bytes per draw, falling back "
                        "to sets",
                        key.Hash(), descriptor_buffer_layout.size);
            uses_descriptor_buffer = false;
            descriptor_buffer_layout = {};
            descriptor_set_layout = builder.CreateDescriptorSetLayout(uses_push_descriptor);
        }
    }

    const VkDescriptorSetLayout set_layout{*descriptor_set_layout};
    const VkDescriptorSetLayout bindless_set_layout =
        uses_bindless_texture_heap ? texture_cache.BindlessHeapSetLayout() : VK_NULL_HANDLE;
    ASSERT(!uses_bindless_texture_heap || bindless_set_layout != VK_NULL_HANDLE);
    pipeline_layout = builder.CreatePipelineLayout(
        set_layout, is_mesh_pipeline ? VK_SHADER_STAGE_TASK_BIT_EXT | VK_SHADER_STAGE_MESH_BIT_EXT : 0,
        bindless_set_layout);
    if (!uses_descriptor_buffer) {
        descriptor_update_template =
            builder.CreateTemplate(set_layout, *pipeline_layout, uses_push_descriptor);
        if (!uses_push_descriptor && descriptor_update_template) {
            descriptor_allocator =
                descriptor_pool.Allocator(device, scheduler, set_layout, stage_infos);
        }
    }

    auto func{[this, shader_notify, &render_pass_cache, pipeline_statistics] {
        const VkRenderPass render_pass{render_pass_cache.Get(MakeRenderPassKey(key.state, device))};
        Validate();
        // V4.3 (docs/speed-round.md, statistics): the driver compile, a stage of the build this thread measures
        // (translation worker, load) or an event of its own on a pipeline worker. A failed compile is not counted.
        const bool timed = VideoCommon::BackStats::Enabled();
        const u64 driver_start = timed ? VideoCommon::ShaderBuildStats::NowNs() : 0;
        try {
            MakePipeline(render_pass);
        } catch (const vk::Exception& exception) {
            LOG_CRITICAL(Render_Vulkan, "Graphics pipeline build failed: {}", exception.what());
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
                VideoCommon::BackStats::shared.shader_builds, VideoCommon::ShaderBuildStats::Event::GraphicsDriver,
                key.unique_hashes, VideoCommon::ShaderBuildStats::NowNs() - driver_start));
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
    if (worker_thread) {
        worker_thread->QueueWork(std::move(func));
    } else {
        func();
    }
    configure_func = ConfigureFunc(*spv_modules, stage_infos, occl_flag_module != VK_NULL_HANDLE);
}

void GraphicsPipeline::AddTransition(GraphicsPipeline* transition) {
    transition_hashes.push_back(transition->pipeline_key_hash);
    transition_keys.push_back(transition->key);
    transitions.push_back(transition);
}

const VideoCommon::CompactTextureTable* GraphicsPipeline::LookupOrDecodeSharedCbufArray(
    const Shader::TextureDescriptor& desc, u64 primary_inside, u64 secondary_inside,
    bool via_header_index, std::span<const u8> view, bool stats,
    VideoCommon::CompactTextureStats& compact_stats) {
    auto& shared = shared_cbuf_arrays;
    const auto mix = [](u64 hash, u64 value) {
        hash = (hash ^ value) * 0x9E3779B97F4A7C15ULL;
        return hash ^ (hash >> 31);
    };
    u64 shape = 0x6A09E667F3BCC909ULL;
    shape = mix(shape, static_cast<u64>(desc.type));
    shape = mix(shape, (desc.is_depth ? 1ULL : 0ULL) | (desc.is_multisample ? 2ULL : 0ULL) |
                           (desc.is_integer ? 4ULL : 0ULL) | (desc.has_secondary ? 8ULL : 0ULL) |
                           (via_header_index ? 16ULL : 0ULL));
    shape = mix(shape, desc.count);
    shape = mix(shape, desc.size_shift);
    shape = mix(shape, desc.shift_left);
    shape = mix(shape, desc.secondary_shift_left);
    shape = mix(shape, primary_inside);
    shape = mix(shape, secondary_inside);
    const auto same_array = [&](const SharedCbufTextureArray& entry) {
        return entry.shape == shape && entry.count == desc.count &&
               entry.via_header_index == via_header_index &&
               entry.bytes.size() == view.size() &&
               (view.empty() || std::memcmp(entry.bytes.data(), view.data(), view.size()) == 0);
    };
    auto last_key = std::ranges::find(shared_array_keys, &desc,
                                      &std::pair<const Shader::TextureDescriptor*, u64>::first);
    const auto use = [&](std::list<SharedCbufTextureArray>::iterator it) {
        it->last_draw = shared.draw;
        shared.entries.splice(shared.entries.begin(), shared.entries, it);
        if (last_key != shared_array_keys.end()) {
            last_key->second = it->key;
        } else {
            shared_array_keys.emplace_back(&desc, it->key);
        }
        return &it->compact;
    };
    if (last_key != shared_array_keys.end()) {
        if (const auto it = shared.by_key.find(last_key->second);
            it != shared.by_key.end() && same_array(*it->second)) {
            if (stats) {
                ++compact_stats.cbuf_reused;
            }
            return use(it->second);
        }
    }
    const u64 key_hash =
        mix(Common::CityHash64(reinterpret_cast<const char*>(view.data()), view.size()), shape);
    const auto existing = shared.by_key.find(key_hash);
    if (existing != shared.by_key.end() && same_array(*existing->second)) {
        if (stats) {
            ++compact_stats.cbuf_reused;
        }
        return use(existing->second);
    }
    if (stats) {
        ++compact_stats.cbuf_decoded;
    }
    constexpr size_t max_shared_arrays = 256;
    std::list<SharedCbufTextureArray>::iterator slot;
    if (existing != shared.by_key.end() && existing->second->last_draw != shared.draw) {
        slot = existing->second;
    } else if (shared.entries.size() >= max_shared_arrays &&
               shared.entries.back().last_draw != shared.draw) {
        slot = std::prev(shared.entries.end());
        if (const auto old = shared.by_key.find(slot->key);
            old != shared.by_key.end() && old->second == slot) {
            shared.by_key.erase(old);
        }
    } else {
        shared.entries.emplace_back();
        slot = std::prev(shared.entries.end());
    }
    const auto primary_word = [&](u64 offset) {
        if (offset + sizeof(u32) > primary_inside) {
            return u32{0};
        }
        u32 word;
        std::memcpy(&word, view.data() + offset, sizeof(word));
        return word;
    };
    const auto secondary_word = [&](u64 offset) {
        if (offset + sizeof(u32) > secondary_inside) {
            return u32{0};
        }
        u32 word;
        std::memcpy(&word, view.data() + primary_inside + offset, sizeof(word));
        return word;
    };
    static thread_local std::vector<std::pair<u32, u32>> decode_handles;
    static thread_local std::vector<u8> decode_excluded;
    decode_handles.clear();
    decode_handles.reserve(desc.count);
    for (u32 index = 0; index < desc.count; ++index) {
        const u64 offset = u64{index} << desc.size_shift;
        if (desc.has_secondary) {
            const u32 lhs_raw{primary_word(offset) << desc.shift_left};
            const u32 rhs_raw{secondary_word(0) << desc.secondary_shift_left};
            decode_handles.push_back(TexturePair(lhs_raw | rhs_raw, via_header_index));
        } else {
            decode_handles.push_back(TexturePair(primary_word(offset), via_header_index));
        }
    }
    decode_excluded.assign(desc.count, 0);
    VideoCommon::DrawSides::OwnWrite(VideoCommon::DrawSides::Site::PipelineHandleCache);
    SharedCbufTextureArray& decoded = *slot;
    decoded.key = key_hash;
    decoded.shape = shape;
    decoded.count = desc.count;
    decoded.via_header_index = via_header_index;
    decoded.bytes.assign(view.begin(), view.end());
    decoded.compact.Build(decode_handles, decode_excluded);
    shared.by_key.insert_or_assign(key_hash, slot);
    return use(slot);
}

VideoCommon::RenderView::LendReason GraphicsPipeline::CaptureHandles(const Tegra::Engines::Maxwell3D& engine,
                                                                     Tegra::MemoryManager& memory,
                                                                     VideoCommon::RenderView::HandleCapture& capture,
                                                                     bool record_index_words,
                                                                     HandleTableStaging* staged) const {
    namespace RV = VideoCommon::RenderView;
    // Single-page fast path (default on; opt-out via EDEN_CAPTURE_FAST=0): a range inside one
    // 4 KiB device page skips the submapped walk, and with gpu_written_lists cut a page the GPU
    // never wrote skips buffer_cache.mutex (the bits are a sticky superset of IsRegionGpuModified).
    static const bool fast_capture = [] {
        const char* v = std::getenv("EDEN_CAPTURE_FAST");
        const bool on = v == nullptr || v[0] != '0';
        if (!on) {
            LOG_INFO(Render_Vulkan, "[CaptureHandles] EDEN_CAPTURE_FAST=0: single-page fast path disabled");
        }
        return on;
    }();
    capture.Clear();
    if (capture_stages_mask == 0) {
        return RV::LendReason::Posted;
    }
    const auto& regs{engine.regs};
    const bool via_header_index{regs.sampler_binding == Maxwell::SamplerBinding::ViaHeaderBinding};
    const bool page_bits_fed = fast_capture && Core::Policy::Session().gpu_written_lists_cut;
    const bool fast_read = fast_capture && !VideoCommon::BackStats::SidesProbes() &&
                           memory.PageBits() >= Core::DEVICE_PAGEBITS;
    const auto single_page = [&](GPUVAddr address, u64 size) noexcept {
        return fast_capture && size != 0 && memory.PageBits() >= Core::DEVICE_PAGEBITS &&
               (address & Core::DEVICE_PAGEMASK) + size <= Core::DEVICE_PAGESIZE;
    };
    // Persistent thread-local 64-entry direct-mapped 4 KiB page translation cache validated by
    // (memory_id, CommandMapGeneration()). Trivially constructible (gpu_page == 0 means empty, since
    // page 0 is never a valid guest handle page) to avoid MSVC per-call TLS guard overhead.
    struct LocalPage {
        GPUVAddr gpu_page;
        DAddr dev_page;
        const u8* host_ptr;
        bool overlaps_shim;
    };
    static constexpr std::size_t kCapturePageEntries = 64;
    struct CapturePageCache {
        std::size_t memory_id;
        u64 generation;
        std::array<LocalPage, kCapturePageEntries> entries;

        void Reset(std::size_t id, u64 gen) noexcept {
            for (auto& e : entries) {
                e.gpu_page = 0;
            }
            memory_id = id;
            generation = gen;
        }
    };
    static thread_local CapturePageCache page_cache{};
    const std::size_t memory_id = memory.GetID();
    u64 cache_map_gen = memory.CommandMapGeneration();
    if (page_cache.memory_id != memory_id || page_cache.generation != cache_map_gen ||
        !VideoCommon::MapGeneration::Stable(cache_map_gen)) [[unlikely]] {
        page_cache.Reset(memory_id, cache_map_gen);
    }
    static const bool handle_snap_enabled = [] {
        const char* v = std::getenv("EDEN_HANDLE_SNAP");
        const bool on = v == nullptr || v[0] != '0';
        LOG_INFO(Render_Vulkan, "[HandleSnap] EDEN_HANDLE_SNAP={} (zero-copy clean handle-table snapshots)",
                 on ? "on" : "off");
        return on;
    }();
    static constexpr std::size_t kHandleSnapEntries = 32;
    struct HandleSnapEntry {
        std::size_t memory_id{~std::size_t{0}};
        u64 map_gen{};
        GPUVAddr base{};
        u64 span{};
        u64 source_size{};
        std::shared_ptr<const RV::SharedBlockBytes> data;
    };
    struct HandleSnapLocalCache {
        const void* owner{};
        u64 seen_epoch{};
        std::size_t count{};
        std::size_t next_evict{};
        u64 hits{};
        u64 misses{};
        u64 epoch_resets{};
        u64 bytes_saved{};
        std::array<HandleSnapEntry, kHandleSnapEntries> entries{};

        void Clear(const void* new_owner, u64 new_epoch) noexcept {
            for (std::size_t i = 0; i < count; ++i) {
                entries[i].data.reset();
                entries[i].base = 0;
            }
            if (owner == new_owner && seen_epoch != new_epoch) {
                ++epoch_resets;
            }
            owner = new_owner;
            seen_epoch = new_epoch;
            count = 0;
            next_evict = 0;
        }
    };
    HandleSnapLocalCache* handle_snap_ptr = nullptr;
    if (has_buffer_texture_source && handle_snap_enabled) {
        static thread_local HandleSnapLocalCache handle_snap_cache{};
        handle_snap_ptr = &handle_snap_cache;
        const u64 snap_epoch_entry = buffer_cache.HandleSnapEpoch();
        if (handle_snap_cache.owner != &buffer_cache || handle_snap_cache.seen_epoch != snap_epoch_entry) [[unlikely]] {
            handle_snap_cache.Clear(&buffer_cache, snap_epoch_entry);
        }
    }
    const auto clear_page_cache = [&]() noexcept { page_cache.Reset(memory_id, cache_map_gen); };
    const auto lookup_page = [&](GPUVAddr addr) -> const LocalPage* {
        const GPUVAddr gpu_page = addr & ~Core::DEVICE_PAGEMASK;
        if (gpu_page == 0) [[unlikely]] {
            return nullptr;
        }
        const std::size_t idx =
            static_cast<std::size_t>(((gpu_page >> Core::DEVICE_PAGEBITS) ^ (gpu_page >> (Core::DEVICE_PAGEBITS + 6))) &
                                     (kCapturePageEntries - 1));
        LocalPage& slot = page_cache.entries[idx];
        if (slot.gpu_page == gpu_page) [[likely]] {
            return &slot;
        }
        const auto translated = memory.TranslatePage(gpu_page);
        if (!translated) {
            return nullptr;
        }
        slot = LocalPage{
            .gpu_page = gpu_page,
            .dev_page = translated->device_page,
            .host_ptr = translated->host_ptr,
            .overlaps_shim = memory.OverlapsSyncpointShim(gpu_page, Core::DEVICE_PAGESIZE),
        };
        return &slot;
    };
    const auto read_u32 = [&](GPUVAddr addr) -> u32 {
        if (fast_read && (addr & Core::DEVICE_PAGEMASK) + sizeof(u32) <= Core::DEVICE_PAGESIZE) {
            if (const LocalPage* const page = lookup_page(addr); page && page->host_ptr && !page->overlaps_shim) {
                u32 value;
                std::memcpy(&value, page->host_ptr + (addr & Core::DEVICE_PAGEMASK), sizeof(u32));
                return value;
            }
        }
        return memory.Read<u32>(addr);
    };
    const auto read_u64 = [&](GPUVAddr addr) -> u64 {
        if (fast_read && (addr & Core::DEVICE_PAGEMASK) + sizeof(u64) <= Core::DEVICE_PAGESIZE) {
            if (const LocalPage* const page = lookup_page(addr); page && page->host_ptr) {
                u64 value;
                std::memcpy(&value, page->host_ptr + (addr & Core::DEVICE_PAGEMASK), sizeof(u64));
                return value;
            }
        }
        return memory.Read<u64>(addr);
    };
    // docs/draw-path-plan.md 31 (PD-2 E4e): whether the bytes of [address, address + size) were written by the GPU, walked by
    // device range as the legacy download walks them; false when a range is not mapped in order (the legacy path throws or
    // resolves the record as unmapped: such a draw is lent or keeps that outcome). Asked under the buffer cache's mutex,
    // held only for the walk (page table lookups and IsRegionGpuModified, which downloads nothing and never waits for the
    // render thread: PD2-E4-B2). R never takes this mutex.
    const auto gpu_modified = [&](GPUVAddr address, u64 size, bool& modified) {
        if (single_page(address, size)) {
            // One GPU page (GPU pages are at least a device page): one translation, mapped in order by construction.
            const LocalPage* const page = lookup_page(address);
            if (!page) {
                return false;
            }
            const DAddr device_address = page->dev_page + (address & Core::DEVICE_PAGEMASK);
            if (page_bits_fed && !VideoCommon::SessionGpuWrittenPages().Any(device_address, size)) {
                return true;
            }
            std::scoped_lock lock{buffer_cache.mutex};
            const VideoCommon::RenderThread::CacheLockMark lock_mark;
            modified = modified || buffer_cache.IsRegionGpuModified(device_address, size);
            return true;
        }
        std::scoped_lock lock{buffer_cache.mutex};
        const VideoCommon::RenderThread::CacheLockMark lock_mark;
        GPUVAddr expected = address;
        for (const auto& [range_address, range_size] : memory.GetSubmappedRange(address, size)) {
            const auto device_address = memory.GpuToCpuAddress(range_address);
            if (range_address != expected || !range_size || !device_address) {
                return false;
            }
            modified = modified || buffer_cache.IsRegionGpuModified(*device_address, range_size);
            expected += range_size;
        }
        return expected == address + size;
    };
    // A table or record over GPU-written bytes is lent with its own reason; a path the capture cannot take wins over it
    // (the draw could not be posted even with the bytes clean).
    bool any_gpu_modified = false;
    const auto refuse = [&] {
        capture.Clear();
        return RV::LendReason::HandleTables;
    };
    // PD2-E4e-B1: the proof that a range is clean and its copy go through one translation (render_view.h).
    const auto map_generation = [&] {
        const u64 gen = memory.CommandMapGeneration();
        if (gen != cache_map_gen) [[unlikely]] {
            cache_map_gen = gen;
            clear_page_cache();
        }
        return gen;
    };
    for (u32 stage_bits = capture_stages_mask; stage_bits != 0; stage_bits &= stage_bits - 1) {
        const size_t stage = static_cast<size_t>(std::countr_zero(stage_bits));
        const Shader::Info& info{stage_infos[stage]};
        const auto& cbufs{engine.state.shader_stages[stage].const_buffers};
        const bool native_turing{engine.GetNativeMacroEngine().native_turing};
        const auto is_root = [&](u32 bank) noexcept {
            return native_turing && Tegra::NativeRootTables::IsBank(bank);
        };
        const auto read_root_u64 = [&](u32 bank, u32 offset) noexcept -> u64 {
            const u64 lo = engine.native_root_tables.Read(bank, offset);
            const u64 hi = engine.native_root_tables.Read(bank, offset + 4);
            return lo | (hi << 32);
        };
        // The address read_handle computes for element `index` of a descriptor (a word past the bound buffer reads as 0
        // there without a memory read, so it is not captured).
        const auto add = [&](u32 bank, u32 base_offset, u32 size_shift, u32 index) {
            if (is_root(bank) || bank >= cbufs.size() || !cbufs[bank].enabled) {
                return;
            }
            const u32 offset{base_offset + (index << size_shift)};
            if (!VideoCommon::CbufArrayRead::WordInside(offset, cbufs[bank].size)) {
                return;
            }
            const GPUVAddr address{cbufs[bank].address + offset};
            capture.Add(address, read_u32(address));
        };
        const auto bound = [&](u32 bank) {
            return is_root(bank) || (bank < cbufs.size() && cbufs[bank].enabled);
        };
        for (size_t desc_index = 0; desc_index < info.texture_descriptors.size(); ++desc_index) {
            const auto& desc = info.texture_descriptors[desc_index];
            const u32 desc_key = RV::DescriptorKey(stage, desc_index);
            if (desc.index_program != ~0U) {
                // ConfigureSplitImpl's single_record on E's memory: the index program over the bound words (captured as
                // words, so that verify compares them too), the root, and the record made available only if clean.
                using WordSource = VideoCommon::IndexWordSource;
                const auto program{std::span<const u32>(info.index_programs.at(desc.index_program))};
                RV::RecordCapture resolved;
                WordSource unbound_source{WordSource::Bound};
                const auto index{Shader::EvaluateIndexProgram(program, [&](u32 bank, u32 offset) -> u32 {
                    if (is_root(bank)) {
                        const WordSource source = VideoCommon::ClassifyIndexWord(
                            true, Tegra::NativeRootTables::Size, offset);
                        if (source != WordSource::Bound) {
                            if (!resolved.unbound) {
                                resolved.unbound_bank = bank;
                                unbound_source = source;
                            }
                            resolved.unbound = true;
                            return 0U;
                        }
                        return engine.native_root_tables.Read(bank, offset);
                    }
                    const WordSource source = bank < cbufs.size()
                                                  ? VideoCommon::ClassifyIndexWord(cbufs[bank].enabled, cbufs[bank].size, offset)
                                                  : WordSource::NotBound;
                    if (source != WordSource::Bound) {
                        if (!resolved.unbound) {
                            resolved.unbound_bank = bank;
                            unbound_source = source;
                        }
                        resolved.unbound = true;
                        return 0U;
                    }
                    const GPUVAddr address{cbufs[bank].address + offset};
                    const u32 word = read_u32(address);
                    if (record_index_words) {
                        capture.Add(address, word);
                    }
                    return word;
                })};
                u64 base{}, size{};
                VideoCommon::SingleRecord record{};
                // The root, the proof and the record's words through one stable translation (PD2-E4e-B1); a record
                // over GPU-written bytes is refused by its preparation, so none of its words is read (PD2-E4e-D1).
                const RV::LendReason taken = RV::CaptureCleanRange(
                    map_generation, [] { return RV::LendReason::Posted; },
                    [&] {
                        if (is_root(desc.cbuf_index)) {
                            base = read_root_u64(desc.cbuf_index, desc.cbuf_offset);
                            size = read_root_u64(desc.cbuf_index, desc.cbuf_offset + 8);
                        } else if (bound(desc.cbuf_index)) {
                            const GPUVAddr root = cbufs[desc.cbuf_index].address + desc.cbuf_offset;
                            base = read_u64(root);
                            size = read_u64(root + 8);
                        }
                        bool modified = false;
                        record = VideoCommon::ResolveSingleRecord(
                            index, desc.buffer_source, base, size, regs.tex_header.limit, regs.tex_sampler.limit,
                            [&](GPUVAddr address, u64 bytes) -> bool {
                                const bool known = single_page(address, bytes) ||
                                                   memory.IsFullyMappedRange(address, bytes);
                                const bool walked = known && gpu_modified(address, bytes, modified);
                                return walked && !modified;
                            },
                            [&](GPUVAddr address) -> u32 { return read_u32(address); },
                            [&](u32 raw) { return TexturePair(raw, via_header_index); });
                        if (modified) {
                            return RV::LendReason::HandleTableGpuModified;
                        }
                        // The legacy path throws for an invalid exclusion field.
                        return record.outcome == VideoCommon::SingleRecordOutcome::InvalidExclusion
                                   ? RV::LendReason::HandleTables
                                   : RV::LendReason::Posted;
                    });
                if (taken == RV::LendReason::HandleTables) {
                    return refuse();
                }
                if (taken == RV::LendReason::HandleTableGpuModified) {
                    any_gpu_modified = true;
                    continue;
                }
                RV::RecordCapture& captured = capture.AddRecord(desc_key);
                captured = resolved;
                captured.key = desc_key;
                captured.outcome = static_cast<std::uint8_t>(record.outcome);
                captured.tic = record.tic;
                captured.tsc = record.tsc;
                captured.unbound_source = static_cast<std::uint8_t>(unbound_source);
                captured.has_index = index.has_value();
                captured.index = index.value_or(0);
                captured.base = base;
                captured.size = size;
                continue;
            }
            if (!desc.buffer_source.enabled && desc.count >= 16) {
                // ConfigureSplitImpl's cbuf_handles: the same limits, then the block of words.
                if (is_root(desc.cbuf_index) || !bound(desc.cbuf_index) ||
                    (desc.has_secondary &&
                     (is_root(desc.secondary_cbuf_index) || !bound(desc.secondary_cbuf_index)))) {
                    return refuse();
                }
                const u64 span = (u64{desc.count - 1} << desc.size_shift) + sizeof(u32);
                const u64 s_span = sizeof(u32);
                const GPUVAddr primary = cbufs[desc.cbuf_index].address + desc.cbuf_offset;
                const GPUVAddr secondary =
                    desc.has_secondary ? cbufs[desc.secondary_cbuf_index].address + desc.secondary_cbuf_offset : 0;
                const u64 last_offset = u64{desc.cbuf_offset} + (u64{desc.count - 1} << desc.size_shift);
                if (last_offset > 0xffffffffull ||
                    memory.OverlapsSyncpointShim(primary, span) ||
                    (desc.has_secondary && memory.OverlapsSyncpointShim(secondary, s_span))) {
                    return refuse();
                }
                // Compact capture: only copy bytes actually inside the bound constant buffer(s);
                // trailing out-of-range words implicitly decode as 0 without memset/memcmp padding.
                const u64 p_inside =
                    VideoCommon::CbufArrayRead::BytesInside(span, desc.cbuf_offset, cbufs[desc.cbuf_index].size);
                const u64 s_inside = desc.has_secondary
                                         ? VideoCommon::CbufArrayRead::BytesInside(s_span, desc.secondary_cbuf_offset,
                                                                                   cbufs[desc.secondary_cbuf_index].size)
                                         : u64{0};
                RV::BlockCapture& block = capture.AddBlock(desc_key);
                block.primary_inside_bytes = static_cast<u32>(p_inside);
                block.secondary_inside_bytes = static_cast<u32>(s_inside);
                block.past_bound_bytes = (span - p_inside) + (desc.has_secondary ? (s_span - s_inside) : u64{0});
                const std::span<u8> dst = capture.AllocateBlockBytes(block, p_inside + s_inside);
                const auto read_into = [&](GPUVAddr base, u8* out, u64 bytes) {
                    if (bytes == 0) {
                        return;
                    }
                    if (fast_read && single_page(base, bytes)) {
                        if (const LocalPage* const page = lookup_page(base); page && page->host_ptr) {
                            std::memcpy(out, page->host_ptr + (base & Core::DEVICE_PAGEMASK), bytes);
                            return;
                        }
                    }
                    memory.ReadBlockUnsafe(base, out, bytes);
                };
                read_into(primary, dst.data(), p_inside);
                if (s_inside != 0) {
                    read_into(secondary, dst.data() + p_inside, s_inside);
                }
                continue;
            }
            if (desc.buffer_source.enabled && desc.count > 0) {
                // ConfigureSplitImpl's table_base, download_table and prepare_buffer_table: what the legacy path would
                // throw for is lent; bytes the GPU wrote are lent (R must not download them); clean ones are read here.
                if (!bound(desc.cbuf_index)) {
                    return refuse();
                }
                const auto& source = desc.buffer_source;
                GPUVAddr base{};
                // The bytes of the table the draw reads.
                const u64 span = HandleTableSpan(desc);
                // Commit refusal reason only after CaptureCleanRange succeeds so map-generation changes are not counted.
                StagedHandleTableOutcome table_refusal = StagedHandleTableOutcome::None;
                u64 table_refusal_bytes = 0;
                const HandleSnapEntry* matched_snap = nullptr;
                // The root, the proof and the copy through one stable translation (PD2-E4e-B1).
                const RV::LendReason taken = RV::CaptureCleanRange(
                    map_generation,
                    [&] {
                        matched_snap = nullptr;
                        u64 live_size{};
                        if (is_root(desc.cbuf_index)) {
                            base = read_root_u64(desc.cbuf_index, desc.cbuf_offset);
                            live_size = read_root_u64(desc.cbuf_index, desc.cbuf_offset + 8);
                        } else {
                            const GPUVAddr root = cbufs[desc.cbuf_index].address + desc.cbuf_offset;
                            base = read_u64(root);
                            live_size = read_u64(root + 8);
                        }
                        if (live_size != source.size || !base || base + source.size < base) {
                            return RV::LendReason::HandleTables;
                        }
                        if (staged && handle_snap_ptr != nullptr && page_bits_fed && fast_read &&
                            handle_snap_ptr->count > 0 && handle_snap_ptr->owner == &buffer_cache) {
                            auto& handle_snap_cache = *handle_snap_ptr;
                            for (std::size_t i = 0; i < handle_snap_cache.count; ++i) {
                                const HandleSnapEntry& e = handle_snap_cache.entries[i];
                                if (e.base == base && e.span == span && e.source_size >= source.size &&
                                    e.map_gen == cache_map_gen && e.memory_id == memory_id && e.data) {
                                    if (i > 0) {
                                        std::swap(handle_snap_cache.entries[i], handle_snap_cache.entries[i - 1]);
                                        matched_snap = &handle_snap_cache.entries[i - 1];
                                    } else {
                                        matched_snap = &handle_snap_cache.entries[0];
                                    }
                                    return RV::LendReason::Posted;
                                }
                            }
                        }
                        if (!(single_page(base, source.size) ? (lookup_page(base) != nullptr)
                                                             : memory.IsFullyMappedRange(base, source.size))) {
                            return RV::LendReason::HandleTables;
                        }
                        if (staged) {
                            return RV::LendReason::Posted;
                        }
                        bool modified = false;
                        if (!gpu_modified(base, source.size, modified)) {
                            return RV::LendReason::HandleTables;
                        }
                        return modified ? RV::LendReason::HandleTableGpuModified : RV::LendReason::Posted;
                    },
                    [&] {
                        RV::BlockCapture& block = capture.AddBlock(desc_key);
                        block.base = base;
                        if (staged) {
                            if (matched_snap != nullptr && handle_snap_ptr != nullptr &&
                                handle_snap_ptr->seen_epoch == buffer_cache.HandleSnapEpoch()) [[likely]] {
                                auto& handle_snap_cache = *handle_snap_ptr;
                                capture.AttachSharedBlockBytes(block, matched_snap->data);
                                ++handle_snap_cache.hits;
                                handle_snap_cache.bytes_saved += span;
                                const u64 total = handle_snap_cache.hits + handle_snap_cache.misses;
                                if ((total & 0x3FFFFULL) == 0) [[unlikely]] {
                                    LOG_INFO(Render_Vulkan,
                                             "[HandleSnap] hits={} misses={} ({:.1f}%) resets={} bytes_saved={:.1f} MiB",
                                             handle_snap_cache.hits, handle_snap_cache.misses,
                                             100.0 * static_cast<double>(handle_snap_cache.hits) /
                                                 static_cast<double>(total),
                                             handle_snap_cache.epoch_resets,
                                             static_cast<double>(handle_snap_cache.bytes_saved) / (1024.0 * 1024.0));
                                }
                                return RV::LendReason::Posted;
                            }
                            // Fast path: when SessionGpuWrittenPages proves none of the table's device pages
                            // were ever GPU-written, skip buffer_cache.mutex, GetSubmappedRange, and ForEachGpuModifiedRange.
                            if (page_bits_fed && fast_read) [[likely]] {
                                if (single_page(base, span)) {
                                    if (const LocalPage* const page = lookup_page(base); page && page->host_ptr) {
                                        const DAddr dev_addr = page->dev_page + (base & Core::DEVICE_PAGEMASK);
                                        if (!VideoCommon::SessionGpuWrittenPages().Any(dev_addr, span)) {
                                            if (handle_snap_ptr != nullptr && span >= 64) {
                                                auto& handle_snap_cache = *handle_snap_ptr;
                                                {
                                                    std::scoped_lock lock{buffer_cache.mutex};
                                                    const VideoCommon::RenderThread::CacheLockMark lock_mark;
                                                    const std::array<DAddr, 1> pages{page->dev_page};
                                                    buffer_cache.WatchHandleSnapPages(pages);
                                                }
                                                const u64 epoch_before = buffer_cache.HandleSnapEpochSeqCst();
                                                auto raw = std::make_unique_for_overwrite<u8[]>(span);
                                                std::memcpy(raw.get(), page->host_ptr + (base & Core::DEVICE_PAGEMASK),
                                                            span);
                                                auto shared = std::make_shared<RV::SharedBlockBytes>(
                                                    RV::SharedBlockBytes{std::move(raw), span, RV::NextSharedBlockId()});
                                                if (buffer_cache.HandleSnapEpoch() == epoch_before &&
                                                    memory.CommandMapGeneration() == cache_map_gen &&
                                                    !VideoCommon::SessionGpuWrittenPages().Any(dev_addr, span)) {
                                                    if (handle_snap_cache.owner != &buffer_cache ||
                                                        handle_snap_cache.seen_epoch != epoch_before) {
                                                        handle_snap_cache.Clear(&buffer_cache, epoch_before);
                                                    }
                                                    const std::size_t idx =
                                                        handle_snap_cache.count < kHandleSnapEntries
                                                            ? handle_snap_cache.count++
                                                            : (handle_snap_cache.next_evict++ % kHandleSnapEntries);
                                                    handle_snap_cache.entries[idx] = HandleSnapEntry{
                                                        .memory_id = memory_id,
                                                        .map_gen = cache_map_gen,
                                                        .base = base,
                                                        .span = span,
                                                        .source_size = source.size,
                                                        .data = shared,
                                                    };
                                                }
                                                ++handle_snap_cache.misses;
                                                const u64 total = handle_snap_cache.hits + handle_snap_cache.misses;
                                                if ((total & 0x3FFFFULL) == 0) [[unlikely]] {
                                                    LOG_INFO(Render_Vulkan,
                                                             "[HandleSnap] hits={} misses={} ({:.1f}%) resets={} "
                                                             "bytes_saved={:.1f} MiB",
                                                             handle_snap_cache.hits, handle_snap_cache.misses,
                                                             100.0 * static_cast<double>(handle_snap_cache.hits) /
                                                                 static_cast<double>(total),
                                                             handle_snap_cache.epoch_resets,
                                                             static_cast<double>(handle_snap_cache.bytes_saved) /
                                                                 (1024.0 * 1024.0));
                                                }
                                                capture.AttachSharedBlockBytes(block, std::move(shared));
                                                return RV::LendReason::Posted;
                                            }
                                            const auto dst = capture.AllocateBlockBytes(block, span);
                                            std::memcpy(dst.data(), page->host_ptr + (base & Core::DEVICE_PAGEMASK), span);
                                            return RV::LendReason::Posted;
                                        }
                                    }
                                } else {
                                    bool all_clean = true;
                                    boost::container::small_vector<DAddr, 16> unique_pages;
                                    const bool try_snap = handle_snap_ptr != nullptr && span >= 64 && span <= 256 * 1024;
                                    GPUVAddr cur = base;
                                    u64 rem = span;
                                    while (rem != 0) {
                                        const u64 page_off = cur & Core::DEVICE_PAGEMASK;
                                        const u64 chunk = (std::min)(rem, Core::DEVICE_PAGESIZE - page_off);
                                        const LocalPage* const page = lookup_page(cur);
                                        if (!page || !page->host_ptr ||
                                            VideoCommon::SessionGpuWrittenPages().Any(page->dev_page + page_off, chunk)) {
                                            all_clean = false;
                                            break;
                                        }
                                        if (try_snap &&
                                            std::ranges::find(unique_pages, page->dev_page) == unique_pages.end()) {
                                            unique_pages.push_back(page->dev_page);
                                        }
                                        cur += chunk;
                                        rem -= chunk;
                                    }
                                    if (all_clean) {
                                        if (try_snap && !unique_pages.empty()) {
                                            auto& handle_snap_cache = *handle_snap_ptr;
                                            {
                                                std::scoped_lock lock{buffer_cache.mutex};
                                                const VideoCommon::RenderThread::CacheLockMark lock_mark;
                                                buffer_cache.WatchHandleSnapPages(unique_pages);
                                            }
                                            const u64 epoch_before = buffer_cache.HandleSnapEpochSeqCst();
                                            auto raw = std::make_unique_for_overwrite<u8[]>(span);
                                            u8* out = raw.get();
                                            bool still_clean = true;
                                            cur = base;
                                            rem = span;
                                            while (rem != 0) {
                                                const u64 page_off = cur & Core::DEVICE_PAGEMASK;
                                                const u64 chunk = (std::min)(rem, Core::DEVICE_PAGESIZE - page_off);
                                                const LocalPage* const page = lookup_page(cur);
                                                if (!page || !page->host_ptr ||
                                                    VideoCommon::SessionGpuWrittenPages().Any(page->dev_page + page_off,
                                                                                              chunk)) {
                                                    still_clean = false;
                                                    break;
                                                }
                                                std::memcpy(out, page->host_ptr + page_off, chunk);
                                                out += chunk;
                                                cur += chunk;
                                                rem -= chunk;
                                            }
                                            if (still_clean) {
                                                auto shared = std::make_shared<RV::SharedBlockBytes>(
                                                    RV::SharedBlockBytes{std::move(raw), span, RV::NextSharedBlockId()});
                                                if (buffer_cache.HandleSnapEpoch() == epoch_before &&
                                                    memory.CommandMapGeneration() == cache_map_gen) {
                                                    if (handle_snap_cache.owner != &buffer_cache ||
                                                        handle_snap_cache.seen_epoch != epoch_before) {
                                                        handle_snap_cache.Clear(&buffer_cache, epoch_before);
                                                    }
                                                    const std::size_t idx =
                                                        handle_snap_cache.count < kHandleSnapEntries
                                                            ? handle_snap_cache.count++
                                                            : (handle_snap_cache.next_evict++ % kHandleSnapEntries);
                                                    handle_snap_cache.entries[idx] = HandleSnapEntry{
                                                        .memory_id = memory_id,
                                                        .map_gen = cache_map_gen,
                                                        .base = base,
                                                        .span = span,
                                                        .source_size = source.size,
                                                        .data = shared,
                                                    };
                                                }
                                                ++handle_snap_cache.misses;
                                                const u64 total = handle_snap_cache.hits + handle_snap_cache.misses;
                                                if ((total & 0x3FFFFULL) == 0) [[unlikely]] {
                                                    LOG_INFO(Render_Vulkan,
                                                             "[HandleSnap] hits={} misses={} ({:.1f}%) resets={} "
                                                             "bytes_saved={:.1f} MiB",
                                                             handle_snap_cache.hits, handle_snap_cache.misses,
                                                             100.0 * static_cast<double>(handle_snap_cache.hits) /
                                                                 static_cast<double>(total),
                                                             handle_snap_cache.epoch_resets,
                                                             static_cast<double>(handle_snap_cache.bytes_saved) /
                                                                 (1024.0 * 1024.0));
                                                }
                                                capture.AttachSharedBlockBytes(block, std::move(shared));
                                                return RV::LendReason::Posted;
                                            }
                                        }
                                        const auto dst = capture.AllocateBlockBytes(block, span);
                                        u8* out = dst.data();
                                        cur = base;
                                        rem = span;
                                        while (rem != 0) {
                                            const u64 page_off = cur & Core::DEVICE_PAGEMASK;
                                            const u64 chunk = (std::min)(rem, Core::DEVICE_PAGESIZE - page_off);
                                            const LocalPage* const page = lookup_page(cur);
                                            std::memcpy(out, page->host_ptr + page_off, chunk);
                                            out += chunk;
                                            cur += chunk;
                                            rem -= chunk;
                                        }
                                        return RV::LendReason::Posted;
                                    }
                                }
                            }
                            std::scoped_lock lock{buffer_cache.mutex};
                            const VideoCommon::RenderThread::CacheLockMark lock_mark;
                            const size_t first_copy = staged->copies.size();
                            GPUVAddr expected = base;
                            bool source_missing = false;
                            for (const auto& [gpu, count] : memory.GetSubmappedRange(base, span)) {
                                const auto device_addr = memory.GpuToCpuAddress(gpu);
                                if (gpu != expected || count == 0 || !device_addr) {
                                    return RV::LendReason::HandleTables;
                                }
                                buffer_cache.ForEachGpuModifiedRange(*device_addr, count, [&](DAddr begin, DAddr end) {
                                    if (source_missing) {
                                        return;
                                    }
                                    const auto size = static_cast<size_t>(end - begin);
                                    if (span > HandleTableStaging::MaxBytes) {
                                        table_refusal = StagedHandleTableOutcome::TableSpanLimit;
                                        table_refusal_bytes = span;
                                        source_missing = true;
                                        return;
                                    }
                                    if (staged->copies.size() == HandleTableStaging::MaxCopies) {
                                        table_refusal = StagedHandleTableOutcome::TableCopiesLimit;
                                        source_missing = true;
                                        return;
                                    }
                                    if (size > HandleTableStaging::MaxBytes - staged->bytes) {
                                        table_refusal = StagedHandleTableOutcome::TableBytesLimit;
                                        table_refusal_bytes = static_cast<u64>(staged->bytes) + static_cast<u64>(size);
                                        source_missing = true;
                                        return;
                                    }
                                    auto* buffer = buffer_cache.FindExistingBufferForRead(begin, static_cast<u32>(size));
                                    if (!buffer) {
                                        table_refusal = StagedHandleTableOutcome::TableNoBuffer;
                                        source_missing = true;
                                        return;
                                    }
                                    const auto handle = buffer->Handle();
                                    if (std::ranges::find(staged->pinned, handle, &WfiSyncTarget::handle) ==
                                        staged->pinned.end()) {
                                        const WfiSyncTarget target{.handle = handle};
                                        buffer_cache.runtime.PinWfiTargets(std::span{&target, 1});
                                        staged->pinned.push_back(target);
                                    }
                                    const size_t table_off = static_cast<size_t>(gpu - base + begin - *device_addr);
                                    HandleTableStaging::HandleFieldLayout field_layout{};
                                    if (source.stride > 0 && desc.count > 0) {
                                        field_layout.table_offset = static_cast<u32>(table_off);
                                        field_layout.stride = source.stride;
                                        field_layout.count = desc.count;
                                        field_layout.field_offset = source.offset;
                                        for (const auto& ex : source.exclusions) {
                                            if (ex.mask != 0 && field_layout.excl_count < 4) {
                                                field_layout.excl_offsets[field_layout.excl_count] = ex.offset;
                                                field_layout.excl_masks[field_layout.excl_count] = ex.mask;
                                                ++field_layout.excl_count;
                                            }
                                        }
                                    }
                                    staged->copies.push_back({handle, buffer->Offset(begin), staged->bytes,
                                        table_off, size, field_layout});
                                    staged->bytes += size;
                                });
                                if (source_missing) {
                                    return RV::LendReason::HandleTableGpuModified;
                                }
                                expected += count;
                            }
                            if (expected != base + span) {
                                return RV::LendReason::HandleTables;
                            }
                            const auto dst = capture.AllocateBlockBytes(block, span);
                            memory.ReadBlockUnsafe(base, dst.data(), span);
                            for (size_t i = first_copy; i < staged->copies.size(); ++i) {
                                staged->copies[i].capture_offset += block.offset;
                            }
                        } else {
                            const auto dst = capture.AllocateBlockBytes(block, span);
                            if (fast_read && single_page(base, span)) {
                                if (const LocalPage* const page = lookup_page(base); page && page->host_ptr) {
                                    std::memcpy(dst.data(), page->host_ptr + (base & Core::DEVICE_PAGEMASK), span);
                                    return RV::LendReason::Posted;
                                }
                            }
                            memory.ReadBlockUnsafe(base, dst.data(), span);
                        }
                        return RV::LendReason::Posted;
                    });
                if (taken == RV::LendReason::HandleTables) {
                    return refuse();
                }
                if (taken == RV::LendReason::HandleTableGpuModified) {
                    if (staged) {
                        NoteStagedHandleTableOutcome(table_refusal, table_refusal_bytes);
                        capture.Clear();
                        return taken;
                    }
                    any_gpu_modified = true;
                }
                continue;
            }
            if (desc.buffer_source.enabled) {
                return refuse(); // no element: the legacy body asserts on such a descriptor
            }
            for (u32 index = 0; index < desc.count; ++index) {
                add(desc.cbuf_index, desc.cbuf_offset, desc.size_shift, index);
            }
            if (desc.has_secondary && desc.count > 0) {
                add(desc.secondary_cbuf_index, desc.secondary_cbuf_offset, 0, 0);
            }
        }
        for (const auto& desc : info.image_descriptors) {
            for (u32 index = 0; index < desc.count; ++index) {
                add(desc.cbuf_index, desc.cbuf_offset, desc.size_shift, index);
            }
        }
    }
    if (any_gpu_modified) {
        if (staged) [[unlikely]] {
            // Under staged, table refusals return early above; only single_record leaves any_gpu_modified set.
            NoteStagedHandleTableOutcome(StagedHandleTableOutcome::SingleRecord);
        }
        capture.Clear();
        return RV::LendReason::HandleTableGpuModified;
    }
    capture.Seal();
    if (staged != nullptr && !staged->copies.empty()) [[unlikely]] {
        NoteStagedHandleTableOutcome(StagedHandleTableOutcome::Staged);
    }
    return RV::LendReason::Posted;
}

template <typename Spec>
bool GraphicsPipeline::ConfigureImpl(bool is_indexed) {
    // XP-3 C2-1: E's half of a posted draw goes straight to the lean buffer-side path; the VPRS check reads the
    // texture side's engine and is made by the render thread's half of the same draw.
    if (RenderHalves::phase == RenderHalves::Phase::EHalf && split_body) [[likely]] {
        return ConfigureEHalf<Spec>(is_indexed);
    }
    if (std::any_of(stage_infos.begin(), stage_infos.end(), [](const auto& info) {
            return info.stores[Shader::IR::Attribute::VprsTableIndex];
        })) {
        // E4c: the render thread's half reads its view engine (RenderHalves::view_engine), never the bound one.
        Tegra::Engines::Maxwell3D* const vprs_engine =
            RenderHalves::view_engine != nullptr ? RenderHalves::view_engine : maxwell3d;
        if (!vprs_engine->GetNativeMacroEngine().native_turing)
            throw Shader::RuntimeError("VPRS table-index output requires native graphics state");
        std::array<u32, 16> controls{}, rates_a{}, rates_b{};
        for (u32 table = 0; table < controls.size(); ++table) {
            const u32 base = 0x2a00 / 4 + table * 4;
            controls[table] = vprs_engine->regs.reg_array[base];
            rates_a[table] = vprs_engine->regs.reg_array[base + 1];
            rates_b[table] = vprs_engine->regs.reg_array[base + 2];
        }
        const auto state = Tegra::ClassifyNativeVprs(controls, rates_a, rates_b);
        const auto& fragment = stage_infos.back();
        const auto writable = [](const auto& descriptors) {
            return std::any_of(descriptors.begin(), descriptors.end(), [](const auto& desc) { return desc.is_written; });
        };
        const bool writes = fragment.stores_global_memory || writable(fragment.storage_buffers_descriptors) ||
                            writable(fragment.image_descriptors) || writable(fragment.image_buffer_descriptors);
        if (!state.AllowsFullRate(writes))
            throw Shader::RuntimeError("Native VPRS full-rate fallback is unsafe: enabled={:#x}, coarse={:#x}, unsupported={:#x}, fragment_writes={}",
                                       state.enabled, state.coarse, state.unsupported, writes);
    }

    // docs/draw-path-plan.md 24.3 (PD-1a; draw_sides=split, always since E1-B): the draw is prepared by ConfigureSplitImpl (pre-step,
    // texture side, buffer side, join); a pipeline it cannot take (texture or image buffer descriptors) runs this body and is
    // counted.
    if (split_body) [[unlikely]] {
        return ConfigureSplitImpl<Spec>(is_indexed);
    }
    ++shared_cbuf_arrays.draw;
    if (VideoCommon::BackStats::SidesProbes()) {
        VideoCommon::DrawSides::tracker.NoteLegacyUnderSplit(legacy_under_split_reason);
    }

    // docs/draw-path-plan.md 24 (PD-0), statistics only: which side (texture, buffer, neither) each statement below belongs
    // to, for the "Draw sides" line. The table of statements is in draw-path-plan 24.2. Off, a branch on this bool per scope.
    const bool sides_on = VideoCommon::BackStats::SidesProbes();
    VideoCommon::BackStats::SidesDraw sides_draw{sides_on, VideoCommon::DrawSides::Path::Graphics};

    // docs/speed-round.md V10.3, statistics only; V10.7: each measure runs only when the line it feeds prints. Item 1
    // and DP0 feed the two descriptors lines of the full level; item 3 the textures line of the full level.
    using BackStatsGroup = VideoCommon::BackStatsSelection::Group;
    using BackStatsLevel = VideoCommon::BackStatsSelection::Level;
    const bool measure_coherence = VideoCommon::BackStats::Probes(BackStatsGroup::Descriptors, BackStatsLevel::Full);
    const bool measure_table_split = VideoCommon::BackStats::Probes(BackStatsGroup::Textures, BackStatsLevel::Full);
    // Item 3: the handles, resolve and push images spans before this draw adds to them.
    std::array<u64, VideoCommon::DrawPathStats::TexSpanCount> tex_spans_before{};
    auto& probe_stats = VideoCommon::BackStats::draw_thread;
    if (measure_coherence) {
        probe_stats.uniform_bytes_hash = 0; // item 1, chained by BindHostStageBuffers
    }
    if (measure_table_split) {
        tex_spans_before = {probe_stats.draw[VideoCommon::BackStats::Handles],
                            probe_stats.draw[VideoCommon::BackStats::Resolve],
                            probe_stats.draw[VideoCommon::BackStats::PushImages]};
    }

    // Kept between draws (ConfigureImpl does not nest): buffer-backed arrays add hundreds of
    // records per draw, past the inline capacity of a small_vector, which then allocated on the
    // heap for every draw. Sized up front and written in place.
    static thread_local std::vector<VideoCommon::ImageViewInOut> views;
    static thread_local std::vector<VideoCommon::SamplerId> samplers;
    // Keep high-water sizes so alternating small and large draws never zero-initialize views/samplers per draw.
    if (views.size() < num_image_elements) {
        views.resize(num_image_elements);
    }
    // Buffer-backed texture arrays bound as compact tables (compact_texture_table.h): per array, its
    // place in views/samplers and its resolved ids (one per distinct TIC and TSC).
    static thread_local std::vector<VideoCommon::CompactTextureBlock> compact_blocks;
    // Parallel to compact_blocks: whether the block is the one record of a one-element descriptor (S13c). Those stay out of
    // the resolved banks (a bank of one element that changes with the draw would miss every time and pay for the capture).
    // A record that is not a handle (NullRecord) has the host's null ids put in place and nothing looked up (S13c-D6).
    constexpr u8 TableBlock = 0, RecordBlock = 1, NullRecordBlock = 2;
    static thread_local std::vector<u8> compact_single;
    static thread_local std::vector<VideoCommon::ImageViewId> compact_view_ids;
    static thread_local std::vector<VideoCommon::SamplerId> compact_sampler_ids;
    static thread_local std::vector<VideoCommon::ImageViewInOut> compact_fill;
    static thread_local std::vector<size_t> compact_positions;
    static thread_local std::vector<size_t> compact_fill_offsets;
    VideoCommon::CompactTextureStats& compact_stats = VideoCommon::CompactTextureStats::Get();
    compact_blocks.clear();
    compact_single.clear();
    compact_view_ids.clear();
    compact_sampler_ids.clear();
    size_t view_count{};
    // Whether views/samplers hold every compact block element (see ExpandBlockElements). Writing
    // them cost ~15% of the GPU thread in the city plaza and the compact descriptor path does not
    // read them; the feedback loop check takes the blocks' distinct ids instead.
    bool blocks_expanded{true};
    const auto add_view{[&](const VideoCommon::ImageViewInOut& view) LAMBDA_FORCEINLINE {
        if (view_count < views.size()) {
            views[view_count] = view;
        } else {
            views.push_back(view);
        }
        ++view_count;
    }};
    if (samplers.size() < num_textures) {
        samplers.resize(num_textures);
    }
    size_t sampler_count{};

    {
        const VideoCommon::BackStats::SideScope texture_side{sides_on, VideoCommon::DrawSides::Side::Texture};
        texture_cache.SynchronizeGraphicsDescriptors();
    }

    const bool stats = VideoCommon::CompactTextureStats::Enabled();
    // Resolved banks reused between draws (texture_bank_reuse.h).
    const bool heap_reuse = VideoCommon::HeapReuseEnabled();
    static thread_local VideoCommon::LookupMemo<VideoCommon::SamplerId, 256> sampler_memo;
    sampler_memo.Reset();

    {
        const VideoCommon::BackStats::SideScope buffer_side{sides_on, VideoCommon::DrawSides::Side::Buffer};
        buffer_cache.SetUniformBuffersState(enabled_uniform_buffer_masks, &uniform_buffer_sizes);
    }

    const auto& regs{maxwell3d->regs};
    const bool via_header_index{regs.sampler_binding == Maxwell::SamplerBinding::ViaHeaderBinding};
    // Buffer-backed texture arrays: the root, size and mapping are validated once per descriptor
    // (index 0) and the handle records are read with one block read instead of per element.
    const Shader::TextureDescriptor* buffer_texture_desc{};
    GPUVAddr buffer_texture_base{};
    static thread_local std::vector<u8> buffer_texture_bytes;
    const auto read_buffer_texture_word{[&](u64 offset) {
        if (offset + sizeof(u32) <= buffer_texture_bytes.size()) {
            u32 word;
            std::memcpy(&word, buffer_texture_bytes.data() + offset, sizeof(word));
            return word;
        }
        return gpu_memory->Read<u32>(buffer_texture_base + offset);
    }};
    // Texture handles of a stage usually sit in one constant buffer page; reuse its host pointer
    // instead of translating every handle address.
    GPUVAddr handle_page{~GPUVAddr{0}};
    const u8* handle_page_pointer{};
    const auto read_handle_word{[&](GPUVAddr addr) -> u32 {
        constexpr GPUVAddr page_mask = Core::DEVICE_PAGESIZE - 1;
        if (const auto& active = VideoCommon::RenderView::active_capture; active.capture != nullptr) [[unlikely]] {
            // docs/draw-path-plan.md 29 (PD-2 E4a): the word E captured at the draw's place (posted), or memory compared
            // with it (verify).
            return ReadCapturedHandle(active, addr, [&] { return gpu_memory->Read<u32>(addr); });
        }
        if ((addr & page_mask) > Core::DEVICE_PAGESIZE - sizeof(u32)) {
            return gpu_memory->Read<u32>(addr);
        }
        if ((addr & ~page_mask) != handle_page) {
            handle_page = addr & ~page_mask;
            handle_page_pointer = gpu_memory->GetPointer(handle_page);
        }
        if (!handle_page_pointer) {
            return gpu_memory->Read<u32>(addr);
        }
        u32 word;
        VideoCommon::DrawSides::GuestRead(); // the read through the page pointer (Read<u32> counts itself)
        std::memcpy(&word, handle_page_pointer + (addr & page_mask), sizeof(word));
        return word;
    }};
    const auto config_stage{[&](size_t stage) LAMBDA_FORCEINLINE {
        VideoCommon::BackStats::Mark(VideoCommon::BackStats::Handles);
        const Shader::Info& info{stage_infos[stage]};
        VideoCommon::BackStats::SideScope buffer_side{sides_on, VideoCommon::DrawSides::Side::Buffer};
        buffer_cache.UnbindGraphicsStorageBuffers(stage);
        if constexpr (Spec::has_storage_buffers) {
            size_t ssbo_index{};
            for (const auto& desc : info.storage_buffers_descriptors) {
                ASSERT(desc.count == 1);
                // Inventory 7.9.42: a buffer behind a pointer table carries the entry's offset in it.
                buffer_cache.BindGraphicsStorageBuffer(stage, ssbo_index, desc.cbuf_index,
                                                       desc.cbuf_offset, desc.is_written, desc.indirect_offset,
                                                       desc.is_bindless_cbuf);
                ++ssbo_index;
            }
        }
        buffer_side.End();
        VideoCommon::BackStats::Mark(VideoCommon::BackStats::StorageBind);
        // The rest of the stage reads handles and resolves samplers: the texture side (the table downloads below enter the
        // buffer cache from here: a crossing by construction).
        const VideoCommon::BackStats::SideScope texture_side{sides_on, VideoCommon::DrawSides::Side::Texture};
        const auto& cbufs{maxwell3d->state.shader_stages[stage].const_buffers};
        const bool native_turing{maxwell3d->GetNativeMacroEngine().native_turing};
        const auto is_root = [&](u32 bank) noexcept {
            return native_turing && Tegra::NativeRootTables::IsBank(bank);
        };
        const auto read_root_u64 = [&](u32 bank, u32 offset) noexcept -> u64 {
            const u64 lo = maxwell3d->native_root_tables.Read(bank, offset);
            const u64 hi = maxwell3d->native_root_tables.Read(bank, offset + 4);
            return lo | (hi << 32);
        };
        // Buffer-backed texture array: validates the root, the size and the mapping, downloads the bytes the GPU wrote (when
        // `download`, the first element of the descriptor) and reads the records into buffer_texture_bytes, with the base in
        // buffer_texture_base. It reads no record: what the elements are is decided after it (S13.43, S13d-D4).
        const auto prepare_buffer_table{[&](const Shader::TextureDescriptor& desc, bool download) -> u64 {
            const auto& source = desc.buffer_source;
            GPUVAddr base{};
            u64 live_size{};
            if (is_root(desc.cbuf_index)) {
                base = read_root_u64(desc.cbuf_index, desc.cbuf_offset);
                live_size = read_root_u64(desc.cbuf_index, desc.cbuf_offset + 8);
            } else if (!cbufs[desc.cbuf_index].enabled) {
                static Common::LogBudget unbound_budget;
                if (const auto note = unbound_budget.Next(); note.log) {
                    LOG_WARNING(Render_Vulkan,
                                "Buffer-backed texture table root CB{}+{:#x} (stage {}, count {}) is "
                                "disabled; binding null views (total {})",
                                desc.cbuf_index, desc.cbuf_offset, stage, desc.count, note.total);
                }
                buffer_texture_desc = &desc;
                buffer_texture_base = 0;
                buffer_texture_bytes.clear();
                return 0;
            } else {
                const GPUVAddr root = cbufs[desc.cbuf_index].address + desc.cbuf_offset;
                base = gpu_memory->Read<u64>(root);
                live_size = gpu_memory->Read<u64>(root + 8);
            }
            if (!base || live_size == 0) {
                static Common::LogBudget empty_budget;
                if (const auto note = empty_budget.Next(); note.log) {
                    LOG_WARNING(Render_Vulkan,
                                "Buffer-backed texture table root CB{}+{:#x} (stage {}, count {}) is "
                                "empty (base={:#x}, size={:#x}); binding null views (total {})",
                                desc.cbuf_index, desc.cbuf_offset, stage, desc.count, base,
                                live_size, note.total);
                }
                buffer_texture_desc = &desc;
                buffer_texture_base = 0;
                buffer_texture_bytes.clear();
                return 0;
            }
            if (base + live_size < base || !gpu_memory->IsFullyMappedRange(base, live_size))
                throw Shader::RuntimeError("Buffer-backed texture array changed or is unmapped");
            if (download) {
                GPUVAddr expected = base;
                for (const auto& [range_address, range_size] : gpu_memory->GetSubmappedRange(base, live_size)) {
                    const auto device_address = gpu_memory->GpuToCpuAddress(range_address);
                    if (range_address != expected || !range_size || !device_address)
                        throw Shader::RuntimeError("Unmapped texture-handle buffer segment");
                    namespace BackStats = VideoCommon::BackStats;
                    const u64 download_start = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Medium) ? BackStats::Stamp() : 0;
                    buffer_cache.DownloadMemory(*device_address, range_size);
                    if (download_start != 0) {
                        auto& draw_stats = BackStats::draw_thread;
                        ++draw_stats.table_downloads;
                        draw_stats.table_download_ticks += BackStats::Stamp() - download_start;
                        draw_stats.table_draws_since_compute +=
                            draw_stats.draw_serial - draw_stats.last_compute_serial;
                    }
                    expected += range_size;
                }
                if (expected != base + live_size)
                    throw Shader::RuntimeError("Incomplete texture-handle buffer mapping");
            }
            buffer_texture_desc = &desc;
            buffer_texture_base = base;
            const u64 span = (std::min)(live_size,
                u64{desc.count} * source.stride + (std::max)(source.offset, source.stride) + 8);
            buffer_texture_bytes.resize(span);
            gpu_memory->ReadBlockUnsafe(base, buffer_texture_bytes.data(), span);
            // docs/back-thread-split-plan.md 3.38: a hash per download, for the medium tables and ranges line.
            if (download && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Medium)) {
                NoteHandleTableBytes(base, buffer_texture_bytes);
            }
            return live_size;
        }};
        const auto read_handle{[&](const auto& desc, u32 index) {
            if constexpr (std::is_same_v<decltype(desc), const Shader::TextureDescriptor&>) {
                if (desc.buffer_source.enabled) {
                    const auto& source = desc.buffer_source;
                    if (index == 0 || buffer_texture_desc != &desc) {
                        const u64 live_size = prepare_buffer_table(desc, index == 0);
                        if (live_size == 0) {
                            return std::pair<u32, u32>{0U, 0U};
                        }
                    }
                    if (buffer_texture_base == 0) {
                        return std::pair<u32, u32>{0U, 0U};
                    }
                    const u64 offset = source.offset + u64{index} * source.stride;
                    if (offset + sizeof(u32) > buffer_texture_bytes.size())
                        return std::pair<u32, u32>{0U, 0U};
                    const auto pair = TexturePair(source.TransformHandle(read_buffer_texture_word(offset)),
                                                  via_header_index);
                    if (pair.first > regs.tex_header.limit || pair.second > regs.tex_sampler.limit)
                        throw Shader::RuntimeError("Buffer-backed texture handle outside descriptor tables");
                    return pair;
                }
            }
            ASSERT(is_root(desc.cbuf_index) || cbufs[desc.cbuf_index].enabled);
            const u32 index_offset{index << desc.size_shift};
            const u32 offset{desc.cbuf_offset + index_offset};
            // S18 D1: a word past the bound constant buffer reads as 0, as the hardware's out-of-range constant
            // read (and the SPIR-V backend's bounded dynamic read) gives; an array index never reads past it.
            const auto word_in = [&](u32 bank, u32 word_offset) -> u32 {
                if (is_root(bank)) {
                    return maxwell3d->native_root_tables.Read(bank, word_offset);
                }
                return VideoCommon::CbufArrayRead::WordInside(word_offset, cbufs[bank].size)
                           ? read_handle_word(cbufs[bank].address + word_offset)
                           : 0U;
            };
            if constexpr (std::is_same_v<decltype(desc), const Shader::TextureDescriptor&> ||
                          std::is_same_v<decltype(desc), const Shader::TextureBufferDescriptor&>) {
                if (desc.has_secondary) {
                    ASSERT(is_root(desc.secondary_cbuf_index) || cbufs[desc.secondary_cbuf_index].enabled);
                    const u32 second_offset{desc.secondary_cbuf_offset};
                    const u32 lhs_raw{word_in(desc.cbuf_index, offset) << desc.shift_left};
                    const u32 rhs_raw{word_in(desc.secondary_cbuf_index, second_offset)
                                      << desc.secondary_shift_left};
                    const u32 raw{lhs_raw | rhs_raw};
                    return TexturePair(raw, via_header_index);
                }
            }
            return TexturePair(word_in(desc.cbuf_index, offset), via_header_index);
        }};
        // Buffer-backed texture array: validates, downloads and reads the records (prepare_buffer_table, as read_handle at
        // index 0 did), then reuses the handles and exclusions decoded at the last draw when the records and every other
        // input are unchanged. Records outside the bytes read (a clipped span) are read from memory, so such arrays are
        // always decoded again. Every element, the first included, is classified by ClassifyTableElement: what is not a
        // handle (outside the buffer, excluded, past the TIC or TSC table) is a null element with the pair (0, 0), counted
        // and logged, and the draw goes on (S13.43, item 2). Only an exclusion field outside the record throws.
        static VideoCommon::TableElementWarnings table_element_warnings;
        const auto buffer_handles{[&](const Shader::TextureDescriptor& desc) -> const VideoCommon::CompactTextureTable& {
            auto live_source = desc.buffer_source;
            const u64 live_size = prepare_buffer_table(desc, true);
            live_source.size = static_cast<u32>((std::min)(live_size, u64{(std::numeric_limits<u32>::max)()}));
            const u32 tic_limit = regs.tex_header.limit;
            const u32 tsc_limit = regs.tex_sampler.limit;
            // TC-M1 (docs/draw-path-plan.md 32.96): four tables per descriptor, the last one tested first without hashing.
            const std::span<const u8> view{buffer_texture_bytes};
            const VideoCommon::HandleTableKey table_key{live_source, desc.count, via_header_index, tic_limit, tsc_limit};
            auto& group = buffer_texture_handles.GroupOf(&desc);
            const auto probe = buffer_texture_handles.Find(group, table_key, view);
            if (probe.hit != nullptr) {
                if (stats) {
                    ++compact_stats.reused;
                }
                return probe.hit->compact;
            }
            if (stats) {
                ++compact_stats.decoded;
            }
            // Decoded into scratch reused by every miss: an exclusion field outside the record throws before any entry
            // of the cache is touched.
            static thread_local std::vector<std::pair<u32, u32>> decode_handles;
            static thread_local std::vector<u8> decode_excluded;
            using Outcome = VideoCommon::TableElementOutcome;
            const auto decode = VideoCommon::DecodeTableElementsFromBytes(
                desc.count, live_source, live_size, tic_limit, tsc_limit, view,
                [&](u64 offset) { return read_buffer_texture_word(offset); },
                [&](u32 raw) { return TexturePair(raw, via_header_index); }, decode_handles, decode_excluded,
                [&](u32 index, Outcome outcome) {
                    if (!table_element_warnings.Take(outcome)) return;
                    // The handle word is read only when it is inside the table (it is, for every outcome but OutsideBuffer).
                    const u64 offset = u64{index} * live_source.stride + live_source.offset;
                    const bool readable = outcome != Outcome::OutsideBuffer;
                    LOG_WARNING(Render_Vulkan,
                                "Buffer-backed texture table {:#x} (CB{}+{:#x}, field {:#x}, stride {}, {} bytes, {} elements): element {} is {}; handle {}; sampling a null view",
                                buffer_texture_base, desc.cbuf_index, desc.cbuf_offset, live_source.offset, live_source.stride,
                                live_size, desc.count, index, VideoCommon::TableElementOutcomeName(outcome),
                                readable ? fmt::format("{:#010x}", read_buffer_texture_word(offset))
                                         : std::string{"not read"});
                });
            if (decode.invalid_exclusion) {
                throw Shader::RuntimeError("Invalid buffer texture exclusion field");
            }
            if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Medium)) {
                namespace BackStats = VideoCommon::BackStats;
                const auto& outcomes = decode.outcomes;
                BackStats::Add(BackStats::shared.table_element_outside, outcomes[static_cast<size_t>(Outcome::OutsideBuffer)]);
                BackStats::Add(BackStats::shared.table_element_excluded, outcomes[static_cast<size_t>(Outcome::Excluded)]);
                BackStats::Add(BackStats::shared.table_element_handle_limits,
                               outcomes[static_cast<size_t>(Outcome::HandleOutsideLimits)]);
            }
            // Reusable when the bytes held are everything the table reads (the exact bound, not the shader's widest
            // reading: a table over a smaller buffer than the shader's array reads no more than it has).
            const VideoCommon::TableLayout layout = VideoCommon::PrepareTableLayout(desc.count, live_source, live_size);
            const bool cacheable = VideoCommon::TableBytesNeeded(desc.count, live_source, layout.element_end) <= view.size();
            VideoCommon::DrawSides::OwnWrite(VideoCommon::DrawSides::Site::PipelineHandleCache);
            // BC4-B2: the entry is valid only once the table is built; a failure inside Fill leaves it a miss.
            auto& entry = buffer_texture_handles.Fill(
                group, table_key, cacheable, view, probe.hash,
                [&](VideoCommon::CompactTextureTable& compact) {
                    compact.Build(decode_handles, decode_excluded);
                });
            return entry.compact;
        }};
        // S13c: a one-element descriptor reads the one record the draw uses (native-shader-gaps.md S13.28). The index is the
        // program's value over this draw's constant buffer words (an unbound buffer reads zero), the record is validated
        // against the current size of the table, made available (mapped, and written back if the GPU wrote it) and decoded in
        // place into a table of one element, rebuilt only when its (TIC, TSC, excluded) changes. Nothing here throws for
        // what the draw's data may hold: the cases are the null view, a counter and a limited log line each (item 5).
        // What is made available is the record only. The constant buffer words of the index (and the root) are read from
        // the CPU's view of the game's memory with no download, as ordinary handles are (S13.28 item 8): words the GPU
        // wrote and that were not written back give another index than the shader computes, and nothing here detects it.
        // That the record is available says nothing about the words that chose it.
        const auto single_record{[&](const Shader::TextureDescriptor& desc) -> const SingleRecordHandle& {
            namespace BackStats = VideoCommon::BackStats;
            using Outcome = VideoCommon::SingleRecordOutcome;
            const auto count_case{[&](std::atomic<u64>& counter) {
                if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Medium)) BackStats::Add(counter, 1);
            }};
            const auto program{std::span<const u32>(info.index_programs.at(desc.index_program))};
            // A word of a buffer that is not bound, or past the size the buffer is bound with, reads zero and is said below:
            // the game's memory at that address is not what the shader reads there (S13c-B4, S13.35).
            using WordSource = VideoCommon::IndexWordSource;
            bool unbound{};
            u32 unbound_bank{};
            WordSource unbound_source{WordSource::Bound};
            const auto index{Shader::EvaluateIndexProgram(program, [&](u32 bank, u32 offset) -> u32 {
                if (is_root(bank)) {
                    const WordSource source = VideoCommon::ClassifyIndexWord(
                        true, Tegra::NativeRootTables::Size, offset);
                    if (source != WordSource::Bound) {
                        if (!unbound) {
                            unbound_bank = bank;
                            unbound_source = source;
                        }
                        unbound = true;
                        return 0U;
                    }
                    return maxwell3d->native_root_tables.Read(bank, offset);
                }
                const WordSource source = bank < cbufs.size()
                                              ? VideoCommon::ClassifyIndexWord(cbufs[bank].enabled, cbufs[bank].size, offset)
                                              : WordSource::NotBound;
                if (source != WordSource::Bound) {
                    if (!unbound) {
                        unbound_bank = bank;
                        unbound_source = source;
                    }
                    unbound = true;
                    return 0U;
                }
                return read_handle_word(cbufs[bank].address + offset);
            })};
            if (unbound) count_case(BackStats::shared.single_record_cbuf_unbound);
            u64 base{}, size{};
            if (is_root(desc.cbuf_index)) {
                base = read_root_u64(desc.cbuf_index, desc.cbuf_offset);
                size = read_root_u64(desc.cbuf_index, desc.cbuf_offset + 8);
            } else if (desc.cbuf_index < cbufs.size() && cbufs[desc.cbuf_index].enabled) {
                const GPUVAddr root = cbufs[desc.cbuf_index].address + desc.cbuf_offset;
                base = gpu_memory->Read<u64>(root);
                size = gpu_memory->Read<u64>(root + 8);
            }
            const auto record{VideoCommon::ResolveSingleRecord(
                index, desc.buffer_source, base, size, regs.tex_header.limit, regs.tex_sampler.limit,
                [&](GPUVAddr address, u64 bytes) -> bool {
                    if (!gpu_memory->IsFullyMappedRange(address, bytes)) return false;
                    GPUVAddr expected = address;
                    for (const auto& [range_address, range_size] : gpu_memory->GetSubmappedRange(address, bytes)) {
                        const auto device_address = gpu_memory->GpuToCpuAddress(range_address);
                        if (range_address != expected || !range_size || !device_address) return false;
                        const u64 download_start = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Medium) ? BackStats::Stamp() : 0;
                        buffer_cache.DownloadMemory(*device_address, range_size);
                        if (download_start != 0) {
                            auto& draw_stats = BackStats::draw_thread;
                            ++draw_stats.table_downloads;
                            draw_stats.table_download_ticks += BackStats::Stamp() - download_start;
                            draw_stats.table_draws_since_compute += draw_stats.draw_serial - draw_stats.last_compute_serial;
                        }
                        expected += range_size;
                    }
                    return expected == address + bytes;
                },
                [&](GPUVAddr address) -> u32 { return gpu_memory->Read<u32>(address); },
                [&](u32 raw) { return TexturePair(raw, via_header_index); })};
            // The limited log lines (one counter per case; the draw thread is the only one here).
            static VideoCommon::SingleRecordWarnings warnings;
            // A constant buffer word of the index that is not there read zero: said whatever the record resolved to and whether
            // or not the statistics are on, because that zero may name a valid record (S13.33, S13c-B4).
            if (warnings.TakeCbufUnbound(unbound)) {
                LOG_WARNING(Render_Vulkan,
                            "Buffer-backed texture record (CB{}+{:#x}, field {:#x}, stride {}): constant buffer CB{} of the record index {} and reads zero; index {}, {}",
                            desc.cbuf_index, desc.cbuf_offset, desc.buffer_source.offset, desc.buffer_source.stride, unbound_bank,
                            VideoCommon::IndexWordSourceName(unbound_source),
                            index ? std::to_string(*index) : std::string{"undefined"},
                            VideoCommon::SingleRecordOutcomeName(record.outcome));
            }
            if (record.outcome == Outcome::InvalidExclusion) {
                throw Shader::RuntimeError("Invalid buffer texture exclusion field");
            }
            // A null view for every case that is not a handle: the element is excluded, as a table element is.
            const bool resolved = record.outcome == Outcome::Resolved;
            const bool excluded = !resolved;
            switch (record.outcome) {
            case Outcome::Resolved: count_case(BackStats::shared.single_record_resolved); break;
            case Outcome::Excluded: count_case(BackStats::shared.single_record_excluded); break;
            case Outcome::IndexUndefined: count_case(BackStats::shared.single_record_index_undefined); break;
            case Outcome::IndexOutsideTable: count_case(BackStats::shared.single_record_index_outside); break;
            case Outcome::RecordUnmapped: count_case(BackStats::shared.single_record_unmapped); break;
            case Outcome::HandleOutsideLimits: count_case(BackStats::shared.single_record_handle_limits); break;
            case Outcome::InvalidExclusion: break;
            }
            if (warnings.TakeOutcome(record.outcome)) {
                LOG_WARNING(Render_Vulkan,
                            "Buffer-backed texture record (CB{}+{:#x}, field {:#x}, stride {}): {}; index {}, table {:#x} of {} bytes; sampling a null view",
                            desc.cbuf_index, desc.cbuf_offset, desc.buffer_source.offset, desc.buffer_source.stride,
                            VideoCommon::SingleRecordOutcomeName(record.outcome),
                            index ? std::to_string(*index) : std::string{"undefined"}, base, size);
            }
            auto cached = std::ranges::find(single_record_handles, &desc, &SingleRecordHandle::desc);
            if (cached == single_record_handles.end()) {
                single_record_handles.emplace_back();
                cached = single_record_handles.end() - 1;
                cached->desc = &desc;
            }
            const u32 tic = resolved ? record.tic : 0U;
            const u32 tsc = resolved ? record.tsc : 0U;
            if (cached->key.Matches(tic, tsc, excluded)) {
                count_case(BackStats::shared.single_record_table_reused);
                return *cached;
            }
            const std::pair<u32, u32> pair{tic, tsc};
            const u8 excluded_flag = excluded ? 1 : 0;
            VideoCommon::DrawSides::OwnWrite(VideoCommon::DrawSides::Site::PipelineHandleCache);
            cached->table.Build(std::span(&pair, 1), std::span(&excluded_flag, 1));
            cached->key.Set(tic, tsc, excluded);
            count_case(BackStats::shared.single_record_table_built);
            return *cached;
        }};
        const auto resolve_sampler{[&](u32 tsc_index) LAMBDA_FORCEINLINE {
            if (const auto* const known = sampler_memo.Find(tsc_index)) {
                return *known;
            }
            const VideoCommon::SamplerId sampler = texture_cache.GetSamplerId(tsc_index, false);
            sampler_memo.Store(tsc_index, sampler);
            return sampler;
        }};
        const auto add_sampler{[&](u32 tsc_index) LAMBDA_FORCEINLINE {
            const VideoCommon::SamplerId sampler = resolve_sampler(tsc_index);
            if (sampler_count < samplers.size()) {
                samplers[sampler_count] = sampler;
            } else {
                samplers.push_back(sampler);
            }
            ++sampler_count;
        }};
        // A compact table's block: its samplers resolve here, in binding order, one per distinct TSC
        // (or come from the resolved sampler bank); its views resolve with the draw's other views.
        const auto add_compact_block{[&](const VideoCommon::CompactTextureTable& table, u32 count, u8 kind) {
            const bool single = kind != TableBlock;
            VideoCommon::CompactTextureBlock block{
                .table = &table,
                .first_view = view_count,
                .first_sampler = sampler_count,
                .view_ids = compact_view_ids.size(),
                .sampler_ids = compact_sampler_ids.size(),
            };
            const size_t num_samplers = table.unique_tscs.size();
            compact_sampler_ids.resize(block.sampler_ids + num_samplers);
            const std::span<VideoCommon::SamplerId> ids(compact_sampler_ids.data() + block.sampler_ids,
                                                        num_samplers);
            u64 stamp = heap_reuse && !single ? texture_cache.TryReuseSamplerBank(table.tscs_hash, table.unique_tscs, ids) : 0;
            if (stamp == 0 && kind != NullRecordBlock) {
                for (size_t slot = 0; slot < num_samplers; ++slot) {
                    ids[slot] = resolve_sampler(table.unique_tscs[slot]);
                }
            }
            if (stamp == 0 && heap_reuse && !single) {
                stamp = texture_cache.StoreSamplerBank(table.tscs_hash, table.unique_tscs, ids);
            }
            block.sampler_stamp = stamp;
            if (stats) {
                compact_stats.unique_samplers += num_samplers;
            }
            compact_view_ids.resize(compact_view_ids.size() + table.unique_tics.size());
            if (kind == NullRecordBlock) {
                // The host's null view and sampler, in place: the game's TIC 0 and TSC 0 are not looked up (S13c-D6).
                VideoCommon::BindNullRecord(block, compact_view_ids, compact_sampler_ids);
            }
            compact_blocks.push_back(block);
            compact_single.push_back(kind);
            view_count += count;
            sampler_count += count;
            if (views.size() < view_count) {
                views.resize(view_count);
            }
            if (samplers.size() < sampler_count) {
                samplers.resize(sampler_count);
            }
        }};
        // Texture arrays indexed from a constant buffer (thousands of elements per draw in Fortune's
        // Weave): the words are read in one block and the decoded handles reused while the words are
        // unchanged, as for buffer-backed arrays. Decoding matches read_handle word for word.
        static thread_local std::vector<u8> cbuf_words;
        const auto cbuf_handles{[&](const Shader::TextureDescriptor& desc) -> const VideoCommon::CompactTextureTable* {
            if (is_root(desc.cbuf_index) ||
                (desc.has_secondary && is_root(desc.secondary_cbuf_index))) {
                return nullptr;
            }
            ASSERT(cbufs[desc.cbuf_index].enabled);
            const u64 span = (u64{desc.count - 1} << desc.size_shift) + sizeof(u32);
            const u64 s_span = sizeof(u32);
            const GPUVAddr primary = cbufs[desc.cbuf_index].address + desc.cbuf_offset;
            GPUVAddr secondary{};
            if (desc.has_secondary) {
                ASSERT(cbufs[desc.secondary_cbuf_index].enabled);
                secondary = cbufs[desc.secondary_cbuf_index].address + desc.secondary_cbuf_offset;
            }
            // read_handle computes offsets in 32 bits; keep to arrays where that cannot wrap, and away
            // from the syncpoint shim (Read<u32> serves it from the syncpoint manager).
            const u64 last_offset = u64{desc.cbuf_offset} + (u64{desc.count - 1} << desc.size_shift);
            if (last_offset > 0xffffffffull ||
                gpu_memory->OverlapsSyncpointShim(primary, span) ||
                (desc.has_secondary && gpu_memory->OverlapsSyncpointShim(secondary, s_span))) {
                return nullptr;
            }
            // S18 D1: only the bytes inside the bound constant buffer are read; the rest of the array reads as 0.
            const u64 p_inside =
                VideoCommon::CbufArrayRead::BytesInside(span, desc.cbuf_offset, cbufs[desc.cbuf_index].size);
            const u64 s_inside = desc.has_secondary
                                     ? VideoCommon::CbufArrayRead::BytesInside(s_span, desc.secondary_cbuf_offset,
                                                                               cbufs[desc.secondary_cbuf_index].size)
                                     : u64{0};
            cbuf_words.resize(p_inside + s_inside);
            if (p_inside != 0) {
                gpu_memory->ReadBlockUnsafe(primary, cbuf_words.data(), p_inside);
            }
            if (s_inside != 0) {
                gpu_memory->ReadBlockUnsafe(secondary, cbuf_words.data() + p_inside, s_inside);
            }
            const u64 past_bound = (span - p_inside) + (desc.has_secondary ? (s_span - s_inside) : u64{0});
            if (stats) {
                compact_stats.cbuf_past_bound_bytes += past_bound;
            }
            return LookupOrDecodeSharedCbufArray(desc, p_inside, s_inside, via_header_index,
                                                 std::span<const u8>{cbuf_words}, stats, compact_stats);
        }};
        const auto add_image{[&](const auto& desc, bool blacklist) LAMBDA_FORCEINLINE {
            for (u32 index = 0; index < desc.count; ++index) {
                const auto handle{read_handle(desc, index)};
                add_view({
                    .index = handle.first,
                    .blacklist = blacklist,
                    .id = {}
                });
            }
        }};
        if constexpr (Spec::has_texture_buffers) {
            for (const auto& desc : info.texture_buffer_descriptors) {
                add_image(desc, false);
            }
        }
        if constexpr (Spec::has_image_buffers) {
            for (const auto& desc : info.image_buffer_descriptors) {
                add_image(desc, false);
            }
        }
        for (const auto& desc : info.texture_descriptors) {
            if (desc.index_program != ~0U) {
                // S13c: one element, the record the draw uses; its sampler and view resolve with the draw's others, and a
                // record that is not a handle (the key's pair is the excluded one) binds the null ones with no lookup.
                const SingleRecordHandle& record = single_record(desc);
                add_compact_block(record.table, 1, record.key.excluded ? NullRecordBlock : RecordBlock);
                continue;
            }
            if (!desc.buffer_source.enabled && desc.count >= 16) {
                if (const VideoCommon::CompactTextureTable* const decoded = cbuf_handles(desc)) {
                    add_compact_block(*decoded, desc.count, TableBlock);
                    continue;
                }
            }
            if (desc.buffer_source.enabled && desc.count > 0) {
                const VideoCommon::CompactTextureTable& decoded = buffer_handles(desc);
                // Samplers resolve here, in binding order, one per distinct TSC; views resolve with
                // the draw's other views (FillImageViews), one per distinct TIC.
                add_compact_block(decoded, desc.count, TableBlock);
                continue;
            }
            for (u32 index = 0; index < desc.count; ++index) {
                const auto handle{read_handle(desc, index)};
                add_view({handle.first});
                add_sampler(handle.second);
            }
        }
        if constexpr (Spec::has_images) {
            for (const auto& desc : info.image_descriptors) {
                add_image(desc, desc.is_written);
            }
        }

        return true;
    }};
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::Setup);
    if constexpr (Spec::enabled_stages[0]) {
        config_stage(0);
    }
    if constexpr (Spec::enabled_stages[1]) {
        config_stage(1);
    }
    if constexpr (Spec::enabled_stages[2]) {
        config_stage(2);
    }
    if constexpr (Spec::enabled_stages[3]) {
        config_stage(3);
    }
    if constexpr (Spec::enabled_stages[4]) {
        config_stage(4);
    }
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::Handles);
    VideoCommon::BackStats::SideScope resolve_side{sides_on, VideoCommon::DrawSides::Side::Texture};
    ASSERT(view_count == num_image_elements);
    ASSERT(sampler_count == num_textures);
    const std::span<VideoCommon::ImageViewInOut> views_span(views.data(), view_count);
    const std::span<VideoCommon::SamplerId> samplers_span(samplers.data(), sampler_count);
    if (compact_blocks.empty()) {
        texture_cache.FillImageViews(views_span, false, Spec::has_images);
    } else {
        // Banks resolved at an earlier draw and still valid skip their lookups.
        bool any_reused = false;
        if (heap_reuse) {
            for (size_t block_index = 0; block_index < compact_blocks.size(); ++block_index) {
                if (compact_single[block_index]) {
                    continue;
                }
                auto& block = compact_blocks[block_index];
                const auto& table = *block.table;
                const std::span<VideoCommon::ImageViewId> ids(compact_view_ids.data() + block.view_ids,
                                                              table.unique_tics.size());
                const u64 stamp = texture_cache.TryReuseViewBank(table.tics_hash, table.unique_tics, ids);
                if (stamp == 0) {
                    continue;
                }
                block.views_reused = true;
                block.view_stamp = stamp;
                any_reused = true;
            }
        }
        // A null element of a table with exclusions would be a distinct id of its own: those
        // (buffer-backed arrays, rare) are expanded as before.
        blocks_expanded = std::ranges::any_of(compact_blocks, [](const auto& block) {
            return block.table->has_excluded;
        });
        const auto resolve_views{[&] {
            // Same lookups in the same order as for the elements (first occurrences), minus the
            // repeats and the reused banks.
            if (!VideoCommon::CompactViewLookups<VideoCommon::ImageViewInOut>(
                    views_span, compact_blocks, compact_fill, compact_positions, compact_fill_offsets)) {
                throw Shader::RuntimeError("Compact texture table outside the draw's views");
            }
            texture_cache.FillImageViews(std::span(compact_fill.data(), compact_fill.size()), false,
                                         Spec::has_images);
            VideoCommon::ExpandViewLookups<VideoCommon::ImageViewInOut>(
                views_span, samplers_span, compact_blocks, compact_fill, compact_positions, compact_fill_offsets,
                compact_view_ids, compact_sampler_ids, blocks_expanded);
        }};
        const u64 generation = texture_cache.BankGeneration();
        resolve_views();
        if (any_reused && texture_cache.BankGeneration() != generation) {
            // The other lookups created, deleted or rescaled images: the reused ids may be stale.
            for (size_t block_index = 0; block_index < compact_blocks.size(); ++block_index) {
                if (compact_single[block_index] == NullRecordBlock) {
                    continue; // its ids are the null ones, set in place: nothing was reused and nothing is looked up
                }
                auto& block = compact_blocks[block_index];
                block.views_reused = false;
                block.view_stamp = 0;
            }
            ++compact_stats.view_retries;
            resolve_views();
        }
        if (heap_reuse) {
            for (size_t block_index = 0; block_index < compact_blocks.size(); ++block_index) {
                auto& block = compact_blocks[block_index];
                if (block.views_reused || compact_single[block_index]) {
                    continue;
                }
                const auto& table = *block.table;
                const std::span<const VideoCommon::ImageViewId> ids(
                    compact_view_ids.data() + block.view_ids, table.unique_tics.size());
                block.view_stamp = texture_cache.StoreViewBank(table.tics_hash, table.unique_tics, ids);
            }
        }
    }
    resolve_side.End();
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::Resolve);
    if (stats) {
        const auto [range_hits, range_misses] = buffer_cache.TakeVirtualRangeCounts();
        compact_stats.range_hits += range_hits;
        compact_stats.range_misses += range_misses;
        ++compact_stats.draws;
        if (!compact_blocks.empty()) {
            ++compact_stats.table_draws;
            for (const auto& block : compact_blocks) {
                compact_stats.elements += block.table->element_tics.size();
                compact_stats.pairs += block.table->pairs.size();
                compact_stats.unique_views += block.table->unique_tics.size();
            }
        }
        compact_stats.Report();
    }

    VideoCommon::ImageViewInOut* texture_buffer_it{views.data()};
    const auto bind_stage_info{[&](size_t stage) LAMBDA_FORCEINLINE {
        size_t index{};
        const auto add_buffer{[&](const auto& desc) {
            // Needs the texture cache (the view) and the buffer cache (the binding) for the same record: Mixed.
            const VideoCommon::BackStats::SideScope mixed_side{sides_on, VideoCommon::DrawSides::Side::Mixed, VideoCommon::DrawSides::Site::MixedTextureBufferBinds};
            constexpr bool is_image = std::is_same_v<decltype(desc), const ImageBufferDescriptor&>;
            for (u32 i = 0; i < desc.count; ++i) {
                bool is_written{false};
                if constexpr (is_image) {
                    is_written = desc.is_written;
                }
                ImageView& image_view{texture_cache.GetImageView(texture_buffer_it->id)};
                PixelFormat format{image_view.format};
                if constexpr (is_image) {
                    if (const auto explicit_format{PixelFormatFromImageFormat(desc.format)}) {
                        format = *explicit_format;
                    }
                }
                buffer_cache.BindGraphicsTextureBuffer(stage, index, image_view.GpuAddr(),
                                                       image_view.BufferSize(), format,
                                                       is_written, is_image);
                ++index;
                ++texture_buffer_it;
            }
        }};
        {
            const VideoCommon::BackStats::SideScope buffer_side{sides_on, VideoCommon::DrawSides::Side::Buffer};
            buffer_cache.UnbindGraphicsTextureBuffers(stage);
        }

        const Shader::Info& info{stage_infos[stage]};
        if constexpr (Spec::has_texture_buffers) {
            for (const auto& desc : info.texture_buffer_descriptors) {
                add_buffer(desc);
            }
        }
        if constexpr (Spec::has_image_buffers) {
            for (const auto& desc : info.image_buffer_descriptors) {
                add_buffer(desc);
            }
        }
        texture_buffer_it += Shader::NumDescriptors(info.texture_descriptors);
        if constexpr (Spec::has_images) {
            texture_buffer_it += Shader::NumDescriptors(info.image_descriptors);
        }
    }};
    if constexpr (Spec::enabled_stages[0]) {
        bind_stage_info(0);
    }
    if constexpr (Spec::enabled_stages[1]) {
        bind_stage_info(1);
    }
    if constexpr (Spec::enabled_stages[2]) {
        bind_stage_info(2);
    }
    if constexpr (Spec::enabled_stages[3]) {
        bind_stage_info(3);
    }
    if constexpr (Spec::enabled_stages[4]) {
        bind_stage_info(4);
    }
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::BindStage);

    VideoCommon::BackStats::SideScope geometry_side{sides_on, VideoCommon::DrawSides::Side::Buffer};
    if (regs.transform_feedback_enabled != 0) {
        scheduler.RequestOutsideRenderPassOperationContext();
    }
    // docs/draw-path-plan.md 29 (PD-2 E1, buffer_commands=staged|verify): the buffer side's records go into a packet from
    // here, replayed after the post-copy barrier below (or earlier, by the scheduler's gate, before the texture side's own
    // scheduler calls between the stages). A no-op under direct.
    BufferCacheRuntime::DrawCommandsScope buffer_commands{buffer_cache.runtime};

    // A mesh pipeline has no vertex, index or transform feedback buffers (S15.48: only the geometry part of the
    // update is skipped; the stage resources are updated as for any draw).
    const bool geometry{!is_mesh_pipeline};
    buffer_cache.UpdateGraphicsBuffers(is_indexed && geometry, geometry);
    if (geometry) {
        buffer_cache.BindHostGeometryBuffers(is_indexed);
    }
    geometry_side.End();

    {
        // The queue is shared by both sides' additions and must be acquired before either: Mixed.
        const VideoCommon::BackStats::SideScope acquire_side{sides_on, VideoCommon::DrawSides::Side::Mixed, VideoCommon::DrawSides::Site::MixedQueueAcquire};
        guest_descriptor_queue.Acquire(scheduler, num_descriptor_entries, uses_descriptor_buffer);
    }
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::Buffers);

    RescalingPushConstant rescaling;
    RenderAreaPushConstant render_area;
    const VideoCommon::SamplerId* samplers_it{samplers.data()};
    const VideoCommon::ImageViewInOut* views_it{views.data()};
    CompactTextureBinding compact_binding{
        .blocks = compact_blocks,
        .views_base = views.data(),
        .view_ids = compact_view_ids,
        .sampler_ids = compact_sampler_ids,
    };
    buffer_cache.PrepareGraphicsUniforms();
    const auto prepare_stage{[&](size_t stage) LAMBDA_FORCEINLINE {
        VideoCommon::BackStats::SideScope buffer_side{sides_on, VideoCommon::DrawSides::Side::Buffer};
        buffer_cache.BindHostStageBuffers(stage, false);
        buffer_side.End();
        VideoCommon::BackStats::Mark(VideoCommon::BackStats::StageBuffers);
        VideoCommon::BackStats::SideScope texture_side{sides_on, VideoCommon::DrawSides::Side::Texture};
        PushImageDescriptors(texture_cache, guest_descriptor_queue, stage_infos[stage], rescaling,
                             samplers_it, views_it,
                             compact_blocks.empty() ? nullptr : &compact_binding);
        texture_side.End();
        VideoCommon::BackStats::Mark(VideoCommon::BackStats::PushImages);
        const auto& info{stage_infos[stage]};
        if (info.uses_render_area) {
            render_area.uses_render_area = true;
            render_area.words = {static_cast<float>(regs.surface_clip.width),
                                 static_cast<float>(regs.surface_clip.height)};
        }
    }};
    if constexpr (Spec::enabled_stages[0]) {
        prepare_stage(0);
    }
    if constexpr (Spec::enabled_stages[1]) {
        prepare_stage(1);
    }
    if constexpr (Spec::enabled_stages[2]) {
        prepare_stage(2);
    }
    if constexpr (Spec::enabled_stages[3]) {
        prepare_stage(3);
    }
    if constexpr (Spec::enabled_stages[4]) {
        prepare_stage(4);
    }
    if (buffer_cache.any_buffer_uploaded) {
        // The barrier covers the buffer uploads and is recorded in the one list: Mixed.
        const VideoCommon::BackStats::SideScope barrier_side{sides_on, VideoCommon::DrawSides::Side::Mixed, VideoCommon::DrawSides::Site::MixedPostCopyBarrier};
        buffer_cache.runtime.PostCopyBarrier();
        buffer_cache.any_buffer_uploaded = false;
    }
    // PD-2 E1: the end of the buffer side; the render targets, the descriptors and the draw are recorded after it.
    buffer_commands.End();
    VideoCommon::BackStats::SideScope targets_side{sides_on, VideoCommon::DrawSides::Side::Texture};
    if (uses_bindless_texture_heap) {
        (void)texture_cache.SyncBindlessTextureHeap(false);
    }
    texture_cache.UpdateRenderTargets(false);
    if (blocks_expanded) {
        const std::span<const VideoCommon::ImageViewInOut> view_span{views.data(), view_count};
        texture_cache.CheckFeedbackLoop(view_span);
        if (scheduler.HasFragmentBarrier() &&
            (uses_bindless_texture_heap || scheduler.RenderPassHasStores() ||
             texture_cache.SamplesRenderTarget(view_span))) {
            scheduler.RequestOutsideRenderPassOperationContext();
        } else if (ColorFeedbackEndsPass(scheduler) && texture_cache.SamplesColorTarget(view_span)) {
            EndPassForColorFeedback(scheduler);
        }
    } else {
        // The views outside the blocks and the blocks' lookups (compact_fill), plus every block's
        // resolved ids (reused blocks are not in compact_fill): the same set of ids as the elements.
        boost::container::small_vector<VideoCommon::FeedbackBank, 8> feedback_banks;
        feedback_banks.reserve(compact_blocks.size());
        for (const auto& block : compact_blocks) {
            feedback_banks.push_back(VideoCommon::FeedbackBank{
                .stamp = block.view_stamp,
                .ids = std::span<const VideoCommon::ImageViewId>(
                    compact_view_ids.data() + block.view_ids, block.table->unique_tics.size()),
            });
        }
        const std::span<const VideoCommon::ImageViewInOut> fill_span{compact_fill.data(), compact_fill.size()};
        texture_cache.CheckFeedbackLoop(fill_span, compact_view_ids, feedback_banks);
        if (scheduler.HasFragmentBarrier() &&
            (uses_bindless_texture_heap || scheduler.RenderPassHasStores() ||
             texture_cache.SamplesRenderTarget(fill_span, compact_view_ids, feedback_banks))) {
            scheduler.RequestOutsideRenderPassOperationContext();
        } else if (ColorFeedbackEndsPass(scheduler) &&
                   texture_cache.SamplesColorTarget(fill_span, compact_view_ids, feedback_banks)) {
            EndPassForColorFeedback(scheduler);
        }
    }
    if (has_shader_stores) [[unlikely]] {
        scheduler.NoteRenderPassStores();
    }
    targets_side.End();
    if (measure_coherence) {
        // V10.3 item 1 (docs/speed-round.md), statistics only: this draw against this pipeline's last one. Its cost (the
        // hashes) lands in the post configure span; the uniform bytes' hash in the stage buffers span.
        namespace DrawPathStats = VideoCommon::DrawPathStats;
        const auto [handles_hash, banks_hash] = HashDrawTextures(
            std::span<const VideoCommon::ImageViewInOut>{views.data(), view_count},
            std::span<const VideoCommon::SamplerId>{samplers.data(), sampler_count}, compact_blocks,
            compact_view_ids, compact_sampler_ids);
        const DrawPathStats::BindingHashes bindings = buffer_cache.HashDrawBindings();
        DrawPathStats::Snapshot now;
        now.pipeline = this;
        now.fields[static_cast<size_t>(DrawPathStats::Field::Handles)] = handles_hash;
        now.fields[static_cast<size_t>(DrawPathStats::Field::Banks)] = banks_hash;
        now.fields[static_cast<size_t>(DrawPathStats::Field::Uniform)] = bindings.uniform;
        now.fields[static_cast<size_t>(DrawPathStats::Field::Storage)] = bindings.storage;
        now.fields[static_cast<size_t>(DrawPathStats::Field::Vertex)] = bindings.vertex;
        now.fields[static_cast<size_t>(DrawPathStats::Field::Index)] = bindings.index;
        now.fields[static_cast<size_t>(DrawPathStats::Field::UniformBytes)] =
            VideoCommon::BackStats::draw_thread.uniform_bytes_hash;
        now.epochs[static_cast<size_t>(DrawPathStats::Epoch::Mapping)] = gpu_memory->CommandMapGeneration();
        now.epochs[static_cast<size_t>(DrawPathStats::Epoch::Buffers)] = bindings.epoch;
        now.epochs[static_cast<size_t>(DrawPathStats::Epoch::Textures)] = texture_cache.BankGeneration();
        VideoCommon::BackStats::draw_coherence.Note(coherence_last, now);
        // DP0 (docs/draw-path-plan.md 7.1): the same hashes against the last 8 distinct ones of this pipeline.
        if (!simulation_state) {
            simulation_state = std::make_unique<DrawPathStats::SimulationState>();
        }
        VideoCommon::BackStats::draw_simulation.Note(
            *simulation_state,
            {handles_hash, banks_hash, bindings.uniform, bindings.storage,
             VideoCommon::BackStats::draw_thread.uniform_bytes_hash},
            VideoCommon::BackStats::shared.frame.load(std::memory_order_relaxed), !compact_blocks.empty());
    }
    if (measure_table_split) {
        // V10.3 item 3 (gate G1): what this draw added to the three spans, by whether it had a compact table.
        probe_stats.table_split.Note(!compact_blocks.empty(), tex_spans_before,
                                     {probe_stats.draw[VideoCommon::BackStats::Handles],
                                      probe_stats.draw[VideoCommon::BackStats::Resolve],
                                      probe_stats.draw[VideoCommon::BackStats::PushImages]});
    }
    sides_draw.End(); // the record (ConfigureDraw) is not part of the sides
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::PostConfigure);
    if (IsBuilt() && !pipeline) {
        return false;
    }
    return ConfigureDraw(rescaling, render_area, guest_descriptor_queue.UpdateData(),
                         guest_descriptor_queue.Generation(),
                         VideoCommon::FeedbackBarrier::DrawWritesDepthStencil(
                             regs.depth_test_enable != 0, regs.depth_write_enabled != 0, regs.stencil_enable != 0));
}

// docs/draw-path-plan.md 24.3 (PD-1a, policy draw_sides=split): the same draw as ConfigureImpl, prepared in the order
//   1. pre-step (neither side): the table downloads and the one-record reads of buffer-backed texture arrays, the descriptor
//      queue acquire;
//   2. texture side, every stage: handles, samplers, views, the image descriptors of each stage's range, render targets,
//      feedback loop;
//   3. buffer side, every stage: uniform state, storage binds, vertex and index buffers, the buffer descriptors of each
//      stage's range;
//   4. join (neither side): the dirty flags each side made pending, the barrier after buffer uploads, the statistics.
// One thread runs the sides one after the other (the helper thread that ran the texture side while the back ran the buffer
// side, draw_sides=parallel, is retired: docs/critical-path-study.md 10.7.3). ConfigureImpl stays the order of before and runs
// for pipelines with texture
// or image buffer descriptors (their view comes from the texture cache and their binding from the buffer cache). The body of
// each statement is the one of ConfigureImpl; what differs is where it runs and, for the descriptor queue and the dirty flags,
// where it writes (draw_split.h).
template <typename Spec>
bool GraphicsPipeline::ConfigureSplitImpl(bool is_indexed) {
    namespace Split = VideoCommon::DrawSplit;
    // docs/draw-path-plan.md 29 (PD-2 E4b): the part of the draw this call runs, and the engine the texture side reads (the
    // render thread's view engine under render_thread=on; the bound engine otherwise).
    const RenderHalves::Phase phase = RenderHalves::phase;
    RenderHalves::Continuation* const continuation = RenderHalves::continuation;
    Tegra::Engines::Maxwell3D* const engine = RenderHalves::view_engine != nullptr ? RenderHalves::view_engine : maxwell3d;
    const bool run_texture = phase != RenderHalves::Phase::EHalf;
    const bool run_buffer = phase != RenderHalves::Phase::RHalf;
    const bool sides_on = VideoCommon::BackStats::SidesProbes();
    VideoCommon::BackStats::SidesDraw sides_draw{sides_on, VideoCommon::DrawSides::Path::Graphics};
    if (sides_on) {
        VideoCommon::DrawSides::tracker.NoteSplitDraw();
    }

    using BackStatsGroup = VideoCommon::BackStatsSelection::Group;
    using BackStatsLevel = VideoCommon::BackStatsSelection::Level;
    const bool measure_coherence = VideoCommon::BackStats::Probes(BackStatsGroup::Descriptors, BackStatsLevel::Full);
    // docs/critical-path-study.md 10.95 item 4: the V10.3 texture split reads E's spans (draw_thread.draw), so only a
    // texture side that runs on E measures it; R's half of a posted draw has spans of its own (RenderSpans). With this
    // probe on, TryPostDraw lends every draw; the guard keeps R off E's spans should a posted draw get here with it.
    const bool measure_table_split = VideoCommon::BackStats::Probes(BackStatsGroup::Textures, BackStatsLevel::Full) &&
                                     phase != RenderHalves::Phase::RHalf;
    std::array<u64, VideoCommon::DrawPathStats::TexSpanCount> tex_spans_before{};
    auto& probe_stats = VideoCommon::BackStats::draw_thread;
    if (measure_coherence) {
        probe_stats.uniform_bytes_hash = 0; // item 1, chained by BindHostStageBuffers
    }
    if (measure_table_split) {
        tex_spans_before = {probe_stats.draw[VideoCommon::BackStats::Handles],
                            probe_stats.draw[VideoCommon::BackStats::Resolve],
                            probe_stats.draw[VideoCommon::BackStats::PushImages]};
    }

    // What the pre-step leaves for the texture side, in descriptor order: the record of a one-element descriptor, or the
    // validated and downloaded base of a table.
    struct PreStep {
        const SingleRecordHandle* record;
        GPUVAddr base;
        u64 size;
    };
    // Kept between draws (ConfigureImpl does not nest): buffer-backed arrays add hundreds of records per draw, past the
    // inline capacity of a small_vector, which then allocated on the heap for every draw. Sized up front and written in
    // place. One object of the back thread, reached only through the references below.
    struct DrawScratch {
        std::vector<VideoCommon::ImageViewInOut> views;
        std::vector<VideoCommon::SamplerId> samplers;
        std::vector<VideoCommon::CompactTextureBlock> compact_blocks;
        std::vector<u8> compact_single;
        std::vector<VideoCommon::ImageViewId> compact_view_ids;
        std::vector<VideoCommon::SamplerId> compact_sampler_ids;
        std::vector<VideoCommon::ImageViewInOut> compact_fill;
        std::vector<size_t> compact_positions;
        std::vector<size_t> compact_fill_offsets;
        VideoCommon::LookupMemo<VideoCommon::SamplerId, 256> sampler_memo;
        std::vector<u8> buffer_texture_bytes;
        std::vector<PreStep> pre_steps;
        std::vector<u8> cbuf_words;
    };
    static thread_local DrawScratch back_scratch;
    DrawScratch& scratch = back_scratch;
    auto& views = scratch.views;
    auto& samplers = scratch.samplers;
    // XP-3 C2-1 (docs/draw-path-plan.md 32.136, 32.140; render_thread=on only): E's half runs the buffer side alone and
    // goes straight to it; what only the texture side reads (the views, the samplers, the sampler memo) is not prepared.
    if (run_texture) {
        // Keep high-water sizes so alternating small and large draws never zero-initialize views/samplers per draw.
        if (views.size() < num_image_elements) {
            views.resize(num_image_elements);
        }
    }
    // Buffer-backed texture arrays bound as compact tables (compact_texture_table.h): per array, its
    // place in views/samplers and its resolved ids (one per distinct TIC and TSC).
    auto& compact_blocks = scratch.compact_blocks;
    // Parallel to compact_blocks: whether the block is the one record of a one-element descriptor (S13c). Those stay out of
    // the resolved banks (a bank of one element that changes with the draw would miss every time and pay for the capture).
    // A record that is not a handle (NullRecord) has the host's null ids put in place and nothing looked up (S13c-D6).
    constexpr u8 TableBlock = 0, RecordBlock = 1, NullRecordBlock = 2;
    auto& compact_single = scratch.compact_single;
    auto& compact_view_ids = scratch.compact_view_ids;
    auto& compact_sampler_ids = scratch.compact_sampler_ids;
    auto& compact_fill = scratch.compact_fill;
    auto& compact_positions = scratch.compact_positions;
    auto& compact_fill_offsets = scratch.compact_fill_offsets;
    VideoCommon::CompactTextureStats& compact_stats = VideoCommon::CompactTextureStats::Get();
    compact_blocks.clear();
    compact_single.clear();
    compact_view_ids.clear();
    compact_sampler_ids.clear();
    size_t view_count{};
    // Whether views/samplers hold every compact block element (see ExpandBlockElements). Writing
    // them cost ~15% of the GPU thread in the city plaza and the compact descriptor path does not
    // read them; the feedback loop check takes the blocks' distinct ids instead.
    bool blocks_expanded{true};
    const auto add_view{[&](const VideoCommon::ImageViewInOut& view) LAMBDA_FORCEINLINE {
        if (view_count < views.size()) {
            views[view_count] = view;
        } else {
            views.push_back(view);
        }
        ++view_count;
    }};
    if (run_texture) {
        if (samplers.size() < num_textures) {
            samplers.resize(num_textures);
        }
    }
    size_t sampler_count{};

    // Called as body(stage) for each stage the specialization has, in stage order.
    const auto for_each_stage{[&](auto&& body) LAMBDA_FORCEINLINE {
        if constexpr (Spec::enabled_stages[0]) {
            body(size_t{0});
        }
        if constexpr (Spec::enabled_stages[1]) {
            body(size_t{1});
        }
        if constexpr (Spec::enabled_stages[2]) {
            body(size_t{2});
        }
        if constexpr (Spec::enabled_stages[3]) {
            body(size_t{3});
        }
        if constexpr (Spec::enabled_stages[4]) {
            body(size_t{4});
        }
    }};

    // The self-check of the descriptor ranges (full level of the Draw sides group): each side's write into a range is counted.
    u64 ranges_checked{}, ranges_short{}, ranges_long{};
    // `offset_now`: where the writer of the range is (the texture side's own writer, or the queue's cursor for the buffer side).
    const auto judge_range{[&](std::uint32_t expected, std::uint32_t range_offset, size_t offset_now) {
        if (!sides_on) {
            return;
        }
        const std::uint32_t written = static_cast<std::uint32_t>(offset_now) - range_offset;
        ++ranges_checked;
        switch (Split::JudgeRange(expected, written)) {
        case Split::RangeVerdict::Exact:
            break;
        case Split::RangeVerdict::Short:
            ++ranges_short;
            break;
        case Split::RangeVerdict::Long:
            ++ranges_long;
            break;
        }
    }};

    // --- 1. Pre-step.
    // The descriptor tables are synchronized before the downloads below, as the legacy body does: a download writes the guest
    // memory the tables are read from.
    if (run_texture) {
        texture_cache.SynchronizeGraphicsDescriptors();
    }

    const bool stats = VideoCommon::CompactTextureStats::Enabled();
    // Resolved banks reused between draws (texture_bank_reuse.h).
    const bool heap_reuse = VideoCommon::HeapReuseEnabled();
    auto& sampler_memo = scratch.sampler_memo;
    if (run_texture) {
        sampler_memo.Reset();
    }

    const auto& regs{engine->regs};
    const bool via_header_index{regs.sampler_binding == Maxwell::SamplerBinding::ViaHeaderBinding};
    // Buffer-backed texture arrays: the root, size and mapping are validated once per descriptor
    // (index 0) and the handle records are read with one block read instead of per element.
    GPUVAddr buffer_texture_base{};
    auto& buffer_texture_bytes = scratch.buffer_texture_bytes;
    std::span<const u8> buffer_texture_view{};
    // docs/draw-path-plan.md 31 (PD-2 E4e): the bytes are E's capture (a posted draw): a word past them is read ahead of E.
    bool buffer_texture_captured{};
    u64 buffer_texture_shared_id{};
    const auto read_buffer_texture_word{[&](u64 offset) {
        if (offset + sizeof(u32) <= buffer_texture_view.size()) {
            u32 word;
            std::memcpy(&word, buffer_texture_view.data() + offset, sizeof(word));
            return word;
        }
        if (buffer_texture_captured) [[unlikely]] {
            CountCaptureResult(VideoCommon::RenderView::CaptureResult::Miss);
        }
        return gpu_memory->Read<u32>(buffer_texture_base + offset);
    }};
    // Texture handles of a stage usually sit in one constant buffer page; reuse its host pointer
    // instead of translating every handle address.
    GPUVAddr handle_page{~GPUVAddr{0}};
    const u8* handle_page_pointer{};
    const auto read_handle_word{[&](GPUVAddr addr) -> u32 {
        constexpr GPUVAddr page_mask = Core::DEVICE_PAGESIZE - 1;
        if (const auto& active = VideoCommon::RenderView::active_capture; active.capture != nullptr) [[unlikely]] {
            // docs/draw-path-plan.md 29 (PD-2 E4a): the word E captured at the draw's place (posted), or memory compared
            // with it (verify).
            return ReadCapturedHandle(active, addr, [&] { return gpu_memory->Read<u32>(addr); });
        }
        if ((addr & page_mask) > Core::DEVICE_PAGESIZE - sizeof(u32)) {
            return gpu_memory->Read<u32>(addr);
        }
        if ((addr & ~page_mask) != handle_page) {
            handle_page = addr & ~page_mask;
            handle_page_pointer = gpu_memory->GetPointer(handle_page);
        }
        if (!handle_page_pointer) {
            return gpu_memory->Read<u32>(addr);
        }
        u32 word;
        VideoCommon::DrawSides::GuestRead(); // the read through the page pointer (Read<u32> counts itself)
        std::memcpy(&word, handle_page_pointer + (addr & page_mask), sizeof(word));
        return word;
    }};

    // How the legacy body treats a texture descriptor (its order of tests): one record of a buffer-backed table (S13c), an array
    // read from a constant buffer, a buffer-backed table, or plain elements. The pre-step and the texture side must agree.
    enum class Kind : u8 { Record, CbufArray, Table, Elements };
    const auto classify{[](const Shader::TextureDescriptor& desc) -> Kind {
        if (desc.index_program != ~0U) {
            return Kind::Record;
        }
        if (!desc.buffer_source.enabled && desc.count >= 16) {
            return Kind::CbufArray;
        }
        if (desc.buffer_source.enabled && desc.count > 0) {
            return Kind::Table;
        }
        return Kind::Elements;
    }};
    auto& pre_steps = scratch.pre_steps;
    pre_steps.clear();
    size_t pre_next{};

    const auto texture_stage{[&](size_t stage, bool pre_step) LAMBDA_FORCEINLINE {
        const Shader::Info& info{stage_infos[stage]};
        const auto& cbufs{engine->state.shader_stages[stage].const_buffers};
        const bool native_turing{engine->GetNativeMacroEngine().native_turing};
        const auto is_root = [&](u32 bank) noexcept {
            return native_turing && Tegra::NativeRootTables::IsBank(bank);
        };
        const auto read_root_u64 = [&](u32 bank, u32 offset) noexcept -> u64 {
            const u64 lo = engine->native_root_tables.Read(bank, offset);
            const u64 hi = engine->native_root_tables.Read(bank, offset + 4);
            return lo | (hi << 32);
        };
        // docs/draw-path-plan.md 31 (PD-2 E4e): what E captured for a table, an array or a record of this stage (CaptureHandles,
        // same key). Posted (Read): used in place of memory; a table or record not captured is a miss that throws (R never
        // downloads: the draw is not drawn, counted and logged). Verify (Compare): memory is read and compared with it.
        namespace RV = VideoCommon::RenderView;
        const RV::ActiveCapture& active = RV::active_capture;
        const bool reading_capture = active.capture != nullptr && active.use == RV::CaptureUse::Read;
        const auto key_of{[&](const Shader::TextureDescriptor& desc) {
            return RV::DescriptorKey(stage, static_cast<size_t>(&desc - info.texture_descriptors.data()));
        }};
        const auto captured_block{[&](const Shader::TextureDescriptor& desc) -> const RV::BlockCapture* {
            return active.capture != nullptr ? active.capture->FindBlock(key_of(desc)) : nullptr;
        }};
        const auto captured_record{[&](const Shader::TextureDescriptor& desc) -> const RV::RecordCapture* {
            return active.capture != nullptr ? active.capture->FindRecord(key_of(desc)) : nullptr;
        }};
        const auto require_captured{[&](const void* captured) {
            if (captured == nullptr) [[unlikely]] {
                CountCaptureResult(RV::CaptureResult::Miss);
                throw Shader::RuntimeError("Posted draw without the captured handle table or record");
            }
        }};
        // Buffer-backed texture array, pre-step part: validates the root, the size and the mapping and returns the base and
        // live byte size of the table (0, 0 when the constant buffer is disabled or empty).
        const auto table_base{[&](const Shader::TextureDescriptor& desc) -> std::pair<GPUVAddr, u64> {
            GPUVAddr base{};
            u64 live_size{};
            if (is_root(desc.cbuf_index)) {
                base = read_root_u64(desc.cbuf_index, desc.cbuf_offset);
                live_size = read_root_u64(desc.cbuf_index, desc.cbuf_offset + 8);
            } else if (!cbufs[desc.cbuf_index].enabled) {
                static Common::LogBudget unbound_budget;
                if (const auto note = unbound_budget.Next(); note.log) {
                    LOG_WARNING(Render_Vulkan,
                                "Buffer-backed texture table root CB{}+{:#x} (stage {}, count {}) is "
                                "disabled; binding null views (total {})",
                                desc.cbuf_index, desc.cbuf_offset, stage, desc.count, note.total);
                }
                return {0, 0};
            } else {
                const GPUVAddr root = cbufs[desc.cbuf_index].address + desc.cbuf_offset;
                base = gpu_memory->Read<u64>(root);
                live_size = gpu_memory->Read<u64>(root + 8);
            }
            if (!base || live_size == 0) {
                return {0, 0};
            }
            if (base + live_size < base || !gpu_memory->IsFullyMappedRange(base, live_size))
                throw Shader::RuntimeError("Buffer-backed texture array changed or is unmapped");
            return {base, live_size};
        }};
        // Pre-step part: downloads the bytes the GPU wrote (the buffer cache), so that the texture side only reads memory.
        const auto download_table{[&](const Shader::TextureDescriptor& desc, GPUVAddr base, u64 live_size) {
            if (!base || live_size == 0) {
                return;
            }
            GPUVAddr expected = base;
            for (const auto& [range_address, range_size] : gpu_memory->GetSubmappedRange(base, live_size)) {
                const auto device_address = gpu_memory->GpuToCpuAddress(range_address);
                if (range_address != expected || !range_size || !device_address)
                    throw Shader::RuntimeError("Unmapped texture-handle buffer segment");
                namespace BackStats = VideoCommon::BackStats;
                const u64 download_start = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Medium) ? BackStats::Stamp() : 0;
                buffer_cache.DownloadMemory(*device_address, range_size);
                if (download_start != 0) {
                    auto& draw_stats = BackStats::draw_thread;
                    ++draw_stats.table_downloads;
                    draw_stats.table_download_ticks += BackStats::Stamp() - download_start;
                    draw_stats.table_draws_since_compute +=
                        draw_stats.draw_serial - draw_stats.last_compute_serial;
                }
                expected += range_size;
            }
            if (expected != base + live_size)
                throw Shader::RuntimeError("Incomplete texture-handle buffer mapping");
        }};
        // Texture side part: reads the records into buffer_texture_bytes, with the base (validated and downloaded in the
        // pre-step) in buffer_texture_base. It reads no record: what the elements are is decided after it (S13.43, S13d-D4).
        const auto prepare_buffer_table{[&](const Shader::TextureDescriptor& desc, GPUVAddr base, u64 live_size) {
            buffer_texture_base = base;
            buffer_texture_captured = false;
            buffer_texture_shared_id = 0;
            if (!base || live_size == 0) {
                buffer_texture_bytes.clear();
                buffer_texture_view = {};
                return;
            }
            const auto& source = desc.buffer_source;
            const u64 span = (std::min)(live_size,
                u64{desc.count} * source.stride + (std::max)(source.offset, source.stride) + 8);
            const RV::BlockCapture* const captured = captured_block(desc);
            if (reading_capture) {
                require_captured(captured);
                buffer_texture_view = active.capture->BlockBytes(*captured);
                buffer_texture_shared_id = active.capture->BlockSharedId(*captured);
                buffer_texture_captured = true;
            } else {
                buffer_texture_bytes.resize(span);
                gpu_memory->ReadBlockUnsafe(base, buffer_texture_bytes.data(), span);
                buffer_texture_view = buffer_texture_bytes;
                if (active.capture != nullptr) [[unlikely]] {
                    CountCaptureResult(RV::CompareBlock(*active.capture, captured, base, 0, buffer_texture_view));
                }
            }
            // draw_thread is the back's; docs/back-thread-split-plan.md 3.38: a hash per download, medium line.
            if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Medium)) {
                NoteHandleTableBytes(base, buffer_texture_view, buffer_texture_shared_id);
            }
        }};
        const auto read_handle{[&](const auto& desc, u32 index) {
            ASSERT(is_root(desc.cbuf_index) || cbufs[desc.cbuf_index].enabled);
            if constexpr (std::is_same_v<decltype(desc), const Shader::TextureDescriptor&>) {
                // A texture descriptor with a buffer source is a table or a record, resolved before the elements (PreStep
                // below); one read here would be a descriptor classified wrongly.
                ASSERT(!desc.buffer_source.enabled);
            }
            const u32 index_offset{index << desc.size_shift};
            const u32 offset{desc.cbuf_offset + index_offset};
            // S18 D1: a word past the bound constant buffer reads as 0, as the hardware's out-of-range constant
            // read (and the SPIR-V backend's bounded dynamic read) gives; an array index never reads past it.
            const auto word_in = [&](u32 bank, u32 word_offset) -> u32 {
                if (is_root(bank)) {
                    return engine->native_root_tables.Read(bank, word_offset);
                }
                return VideoCommon::CbufArrayRead::WordInside(word_offset, cbufs[bank].size)
                           ? read_handle_word(cbufs[bank].address + word_offset)
                           : 0U;
            };
            if constexpr (std::is_same_v<decltype(desc), const Shader::TextureDescriptor&> ||
                          std::is_same_v<decltype(desc), const Shader::TextureBufferDescriptor&>) {
                if (desc.has_secondary) {
                    ASSERT(is_root(desc.secondary_cbuf_index) || cbufs[desc.secondary_cbuf_index].enabled);
                    const u32 second_offset{desc.secondary_cbuf_offset};
                    const u32 lhs_raw{word_in(desc.cbuf_index, offset) << desc.shift_left};
                    const u32 rhs_raw{word_in(desc.secondary_cbuf_index, second_offset)
                                      << desc.secondary_shift_left};
                    const u32 raw{lhs_raw | rhs_raw};
                    return TexturePair(raw, via_header_index);
                }
            }
            return TexturePair(word_in(desc.cbuf_index, offset), via_header_index);
        }};
        // Buffer-backed texture array: reads the records (prepare_buffer_table, after the validation and the download of the
        // pre-step), then reuses the handles and exclusions decoded at the last draw when the records and every other
        // input are unchanged. Records outside the bytes read (a clipped span) are read from memory, so such arrays are
        // always decoded again. Every element, the first included, is classified by ClassifyTableElement: what is not a
        // handle (outside the buffer, excluded, past the TIC or TSC table) is a null element with the pair (0, 0), counted
        // and logged, and the draw goes on (S13.43, item 2). Only an exclusion field outside the record throws.
        static VideoCommon::TableElementWarnings table_element_warnings;
        const auto buffer_handles{[&](const Shader::TextureDescriptor& desc, GPUVAddr base, u64 live_size) -> const VideoCommon::CompactTextureTable& {
            auto live_source = desc.buffer_source;
            live_source.size = static_cast<u32>((std::min)(live_size, u64{(std::numeric_limits<u32>::max)()}));
            prepare_buffer_table(desc, base, live_size);
            const u32 tic_limit = regs.tex_header.limit;
            const u32 tsc_limit = regs.tex_sampler.limit;
            // TC-M1 (docs/draw-path-plan.md 32.96): four tables per descriptor, the last one tested first without hashing.
            const std::span<const u8> view{buffer_texture_view};
            const VideoCommon::HandleTableKey table_key{live_source, desc.count, via_header_index, tic_limit, tsc_limit};
            auto& group = buffer_texture_handles.GroupOf(&desc);
            const auto probe = buffer_texture_handles.Find(group, table_key, view, buffer_texture_shared_id);
            if (probe.hit != nullptr) {
                if (stats) {
                    ++compact_stats.reused;
                }
                return probe.hit->compact;
            }
            if (stats) {
                ++compact_stats.decoded;
            }
            // Decoded into scratch reused by every miss: an exclusion field outside the record throws before any entry
            // of the cache is touched.
            static thread_local std::vector<std::pair<u32, u32>> decode_handles;
            static thread_local std::vector<u8> decode_excluded;
            using Outcome = VideoCommon::TableElementOutcome;
            const auto decode = VideoCommon::DecodeTableElementsFromBytes(
                desc.count, live_source, live_size, tic_limit, tsc_limit, view,
                [&](u64 offset) { return read_buffer_texture_word(offset); },
                [&](u32 raw) { return TexturePair(raw, via_header_index); }, decode_handles, decode_excluded,
                [&](u32 index, Outcome outcome) {
                    if (!table_element_warnings.Take(outcome)) return;
                    // The handle word is read only when it is inside the table (it is, for every outcome but OutsideBuffer).
                    const u64 offset = u64{index} * live_source.stride + live_source.offset;
                    const bool readable = outcome != Outcome::OutsideBuffer;
                    LOG_WARNING(Render_Vulkan,
                                "Buffer-backed texture table {:#x} (CB{}+{:#x}, field {:#x}, stride {}, {} bytes, {} elements): element {} is {}; handle {}; sampling a null view",
                                buffer_texture_base, desc.cbuf_index, desc.cbuf_offset, live_source.offset, live_source.stride,
                                live_size, desc.count, index, VideoCommon::TableElementOutcomeName(outcome),
                                readable ? fmt::format("{:#010x}", read_buffer_texture_word(offset))
                                         : std::string{"not read"});
                });
            if (decode.invalid_exclusion) {
                throw Shader::RuntimeError("Invalid buffer texture exclusion field");
            }
            if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Medium)) {
                namespace BackStats = VideoCommon::BackStats;
                const auto& outcomes = decode.outcomes;
                BackStats::Add(BackStats::shared.table_element_outside, outcomes[static_cast<size_t>(Outcome::OutsideBuffer)]);
                BackStats::Add(BackStats::shared.table_element_excluded, outcomes[static_cast<size_t>(Outcome::Excluded)]);
                BackStats::Add(BackStats::shared.table_element_handle_limits,
                               outcomes[static_cast<size_t>(Outcome::HandleOutsideLimits)]);
            }
            // Reusable when the bytes held are everything the table reads (the exact bound, not the shader's widest
            // reading: a table over a smaller buffer than the shader's array reads no more than it has).
            const VideoCommon::TableLayout layout = VideoCommon::PrepareTableLayout(desc.count, live_source, live_size);
            const bool cacheable = VideoCommon::TableBytesNeeded(desc.count, live_source, layout.element_end) <= view.size();
            VideoCommon::DrawSides::OwnWrite(VideoCommon::DrawSides::Site::PipelineHandleCache);
            // BC4-B2: the entry is valid only once the table is built; a failure inside Fill leaves it a miss.
            auto& entry = buffer_texture_handles.Fill(
                group, table_key, cacheable, view, probe.hash,
                [&](VideoCommon::CompactTextureTable& compact) {
                    compact.Build(decode_handles, decode_excluded);
                },
                buffer_texture_shared_id);
            return entry.compact;
        }};
        // S13c: a one-element descriptor reads the one record the draw uses (native-shader-gaps.md S13.28). The index is the
        // program's value over this draw's constant buffer words (an unbound buffer reads zero), the record is validated
        // against the current size of the table, made available (mapped, and written back if the GPU wrote it) and decoded in
        // place into a table of one element, rebuilt only when its (TIC, TSC, excluded) changes. Nothing here throws for
        // what the draw's data may hold: the cases are the null view, a counter and a limited log line each (item 5).
        // What is made available is the record only. The constant buffer words of the index (and the root) are read from
        // the CPU's view of the game's memory with no download, as ordinary handles are (S13.28 item 8): words the GPU
        // wrote and that were not written back give another index than the shader computes, and nothing here detects it.
        // That the record is available says nothing about the words that chose it.
        const auto single_record{[&](const Shader::TextureDescriptor& desc) -> const SingleRecordHandle& {
            namespace BackStats = VideoCommon::BackStats;
            using Outcome = VideoCommon::SingleRecordOutcome;
            const auto count_case{[&](std::atomic<u64>& counter) {
                if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Medium)) BackStats::Add(counter, 1);
            }};
            // A word of a buffer that is not bound, or past the size the buffer is bound with, reads zero and is said below:
            // the game's memory at that address is not what the shader reads there (S13c-B4, S13.35).
            using WordSource = VideoCommon::IndexWordSource;
            bool unbound{};
            u32 unbound_bank{};
            WordSource unbound_source{WordSource::Bound};
            std::optional<u32> index;
            u64 base{}, size{};
            VideoCommon::SingleRecord record{};
            const RV::RecordCapture* const captured = captured_record(desc);
            if (reading_capture) {
                // E4e: the record E resolved at the draw's place (clean bytes, nothing to download); the counters and the
                // log lines below are R's, as for a record resolved here.
                require_captured(captured);
                unbound = captured->unbound;
                unbound_bank = captured->unbound_bank;
                unbound_source = static_cast<WordSource>(captured->unbound_source);
                if (captured->has_index) {
                    index = captured->index;
                }
                base = captured->base;
                size = captured->size;
                record = {static_cast<Outcome>(captured->outcome), captured->tic, captured->tsc};
            } else {
                const auto program{std::span<const u32>(info.index_programs.at(desc.index_program))};
                index = Shader::EvaluateIndexProgram(program, [&](u32 bank, u32 offset) -> u32 {
                    if (is_root(bank)) {
                        const WordSource source = VideoCommon::ClassifyIndexWord(
                            true, Tegra::NativeRootTables::Size, offset);
                        if (source != WordSource::Bound) {
                            if (!unbound) {
                                unbound_bank = bank;
                                unbound_source = source;
                            }
                            unbound = true;
                            return 0U;
                        }
                        return engine->native_root_tables.Read(bank, offset);
                    }
                    const WordSource source = bank < cbufs.size()
                                                  ? VideoCommon::ClassifyIndexWord(cbufs[bank].enabled, cbufs[bank].size, offset)
                                                  : WordSource::NotBound;
                    if (source != WordSource::Bound) {
                        if (!unbound) {
                            unbound_bank = bank;
                            unbound_source = source;
                        }
                        unbound = true;
                        return 0U;
                    }
                    return read_handle_word(cbufs[bank].address + offset);
                });
                if (is_root(desc.cbuf_index)) {
                    base = read_root_u64(desc.cbuf_index, desc.cbuf_offset);
                    size = read_root_u64(desc.cbuf_index, desc.cbuf_offset + 8);
                } else if (desc.cbuf_index < cbufs.size() && cbufs[desc.cbuf_index].enabled) {
                    const GPUVAddr root = cbufs[desc.cbuf_index].address + desc.cbuf_offset;
                    base = gpu_memory->Read<u64>(root);
                    size = gpu_memory->Read<u64>(root + 8);
                }
                record = VideoCommon::ResolveSingleRecord(
                    index, desc.buffer_source, base, size, regs.tex_header.limit, regs.tex_sampler.limit,
                    [&](GPUVAddr address, u64 bytes) -> bool {
                        if (!gpu_memory->IsFullyMappedRange(address, bytes)) return false;
                        GPUVAddr expected = address;
                        for (const auto& [range_address, range_size] : gpu_memory->GetSubmappedRange(address, bytes)) {
                            const auto device_address = gpu_memory->GpuToCpuAddress(range_address);
                            if (range_address != expected || !range_size || !device_address) return false;
                            const u64 download_start = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Medium) ? BackStats::Stamp() : 0;
                            buffer_cache.DownloadMemory(*device_address, range_size);
                            if (download_start != 0) {
                                auto& draw_stats = BackStats::draw_thread;
                                ++draw_stats.table_downloads;
                                draw_stats.table_download_ticks += BackStats::Stamp() - download_start;
                                draw_stats.table_draws_since_compute += draw_stats.draw_serial - draw_stats.last_compute_serial;
                            }
                            expected += range_size;
                        }
                        return expected == address + bytes;
                    },
                    [&](GPUVAddr address) -> u32 { return gpu_memory->Read<u32>(address); },
                    [&](u32 raw) { return TexturePair(raw, via_header_index); });
                if (active.capture != nullptr) [[unlikely]] {
                    RV::RecordCapture resolved;
                    resolved.outcome = static_cast<std::uint8_t>(record.outcome);
                    resolved.tic = record.tic;
                    resolved.tsc = record.tsc;
                    resolved.unbound = unbound;
                    resolved.unbound_bank = unbound ? unbound_bank : 0;
                    resolved.unbound_source = static_cast<std::uint8_t>(unbound_source);
                    resolved.has_index = index.has_value();
                    resolved.index = index.value_or(0);
                    resolved.base = base;
                    resolved.size = size;
                    CountCaptureResult(RV::CompareRecord(captured, resolved));
                }
            }
            if (unbound) count_case(BackStats::shared.single_record_cbuf_unbound);
            // The limited log lines (one counter per case; the draw thread is the only one here).
            static VideoCommon::SingleRecordWarnings warnings;
            // A constant buffer word of the index that is not there read zero: said whatever the record resolved to and whether
            // or not the statistics are on, because that zero may name a valid record (S13.33, S13c-B4).
            if (warnings.TakeCbufUnbound(unbound)) {
                LOG_WARNING(Render_Vulkan,
                            "Buffer-backed texture record (CB{}+{:#x}, field {:#x}, stride {}): constant buffer CB{} of the record index {} and reads zero; index {}, {}",
                            desc.cbuf_index, desc.cbuf_offset, desc.buffer_source.offset, desc.buffer_source.stride, unbound_bank,
                            VideoCommon::IndexWordSourceName(unbound_source),
                            index ? std::to_string(*index) : std::string{"undefined"},
                            VideoCommon::SingleRecordOutcomeName(record.outcome));
            }
            if (record.outcome == Outcome::InvalidExclusion) {
                throw Shader::RuntimeError("Invalid buffer texture exclusion field");
            }
            // A null view for every case that is not a handle: the element is excluded, as a table element is.
            const bool resolved = record.outcome == Outcome::Resolved;
            const bool excluded = !resolved;
            switch (record.outcome) {
            case Outcome::Resolved: count_case(BackStats::shared.single_record_resolved); break;
            case Outcome::Excluded: count_case(BackStats::shared.single_record_excluded); break;
            case Outcome::IndexUndefined: count_case(BackStats::shared.single_record_index_undefined); break;
            case Outcome::IndexOutsideTable: count_case(BackStats::shared.single_record_index_outside); break;
            case Outcome::RecordUnmapped: count_case(BackStats::shared.single_record_unmapped); break;
            case Outcome::HandleOutsideLimits: count_case(BackStats::shared.single_record_handle_limits); break;
            case Outcome::InvalidExclusion: break;
            }
            if (warnings.TakeOutcome(record.outcome)) {
                LOG_WARNING(Render_Vulkan,
                            "Buffer-backed texture record (CB{}+{:#x}, field {:#x}, stride {}): {}; index {}, table {:#x} of {} bytes; sampling a null view",
                            desc.cbuf_index, desc.cbuf_offset, desc.buffer_source.offset, desc.buffer_source.stride,
                            VideoCommon::SingleRecordOutcomeName(record.outcome),
                            index ? std::to_string(*index) : std::string{"undefined"}, base, size);
            }
            auto cached = std::ranges::find(single_record_handles, &desc, &SingleRecordHandle::desc);
            if (cached == single_record_handles.end()) {
                single_record_handles.emplace_back();
                cached = single_record_handles.end() - 1;
                cached->desc = &desc;
            }
            const u32 tic = resolved ? record.tic : 0U;
            const u32 tsc = resolved ? record.tsc : 0U;
            if (cached->key.Matches(tic, tsc, excluded)) {
                count_case(BackStats::shared.single_record_table_reused);
                return *cached;
            }
            const std::pair<u32, u32> pair{tic, tsc};
            const u8 excluded_flag = excluded ? 1 : 0;
            VideoCommon::DrawSides::OwnWrite(VideoCommon::DrawSides::Site::PipelineHandleCache);
            cached->table.Build(std::span(&pair, 1), std::span(&excluded_flag, 1));
            cached->key.Set(tic, tsc, excluded);
            count_case(BackStats::shared.single_record_table_built);
            return *cached;
        }};
        const auto resolve_sampler{[&](u32 tsc_index) LAMBDA_FORCEINLINE {
            if (const auto* const known = sampler_memo.Find(tsc_index)) {
                return *known;
            }
            const VideoCommon::SamplerId sampler = texture_cache.GetSamplerId(tsc_index, false);
            sampler_memo.Store(tsc_index, sampler);
            return sampler;
        }};
        const auto add_sampler{[&](u32 tsc_index) LAMBDA_FORCEINLINE {
            const VideoCommon::SamplerId sampler = resolve_sampler(tsc_index);
            if (sampler_count < samplers.size()) {
                samplers[sampler_count] = sampler;
            } else {
                samplers.push_back(sampler);
            }
            ++sampler_count;
        }};
        // A compact table's block: its samplers resolve here, in binding order, one per distinct TSC
        // (or come from the resolved sampler bank); its views resolve with the draw's other views.
        const auto add_compact_block{[&](const VideoCommon::CompactTextureTable& table, u32 count, u8 kind) {
            const bool single = kind != TableBlock;
            VideoCommon::CompactTextureBlock block{
                .table = &table,
                .first_view = view_count,
                .first_sampler = sampler_count,
                .view_ids = compact_view_ids.size(),
                .sampler_ids = compact_sampler_ids.size(),
            };
            const size_t num_samplers = table.unique_tscs.size();
            compact_sampler_ids.resize(block.sampler_ids + num_samplers);
            const std::span<VideoCommon::SamplerId> ids(compact_sampler_ids.data() + block.sampler_ids,
                                                        num_samplers);
            u64 stamp = heap_reuse && !single ? texture_cache.TryReuseSamplerBank(table.tscs_hash, table.unique_tscs, ids) : 0;
            if (stamp == 0 && kind != NullRecordBlock) {
                for (size_t slot = 0; slot < num_samplers; ++slot) {
                    ids[slot] = resolve_sampler(table.unique_tscs[slot]);
                }
            }
            if (stamp == 0 && heap_reuse && !single) {
                stamp = texture_cache.StoreSamplerBank(table.tscs_hash, table.unique_tscs, ids);
            }
            block.sampler_stamp = stamp;
            if (stats) {
                compact_stats.unique_samplers += num_samplers;
            }
            compact_view_ids.resize(compact_view_ids.size() + table.unique_tics.size());
            if (kind == NullRecordBlock) {
                // The host's null view and sampler, in place: the game's TIC 0 and TSC 0 are not looked up (S13c-D6).
                VideoCommon::BindNullRecord(block, compact_view_ids, compact_sampler_ids);
            }
            compact_blocks.push_back(block);
            compact_single.push_back(kind);
            view_count += count;
            sampler_count += count;
            if (views.size() < view_count) {
                views.resize(view_count);
            }
            if (samplers.size() < sampler_count) {
                samplers.resize(sampler_count);
            }
        }};
        // Texture arrays indexed from a constant buffer (thousands of elements per draw in Fortune's
        // Weave): the words are read in one block and the decoded handles reused while the words are
        // unchanged, as for buffer-backed arrays. Decoding matches read_handle word for word.
        auto& cbuf_words = scratch.cbuf_words;
        const auto cbuf_handles{[&](const Shader::TextureDescriptor& desc) -> const VideoCommon::CompactTextureTable* {
            if (is_root(desc.cbuf_index) ||
                (desc.has_secondary && is_root(desc.secondary_cbuf_index))) {
                return nullptr;
            }
            ASSERT(cbufs[desc.cbuf_index].enabled);
            const u64 span = (u64{desc.count - 1} << desc.size_shift) + sizeof(u32);
            const RV::BlockCapture* const captured = captured_block(desc);
            u64 past_bound{};
            u64 p_inside{};
            u64 s_inside{};
            std::span<const u8> cbuf_words_view{};
            if (reading_capture && captured != nullptr) {
                // E4e: E read the compact in-bounds bytes at the draw's place.
                cbuf_words_view = active.capture->BlockBytes(*captured);
                past_bound = captured->past_bound_bytes;
                p_inside = captured->primary_inside_bytes;
                s_inside = captured->secondary_inside_bytes;
            } else {
                if (reading_capture) [[unlikely]] {
                    CountCaptureResult(RV::CaptureResult::Miss); // read below from memory, ahead of E (declared, counted)
                }
                const GPUVAddr primary = cbufs[desc.cbuf_index].address + desc.cbuf_offset;
                const u64 s_span = sizeof(u32);
                GPUVAddr secondary{};
                if (desc.has_secondary) {
                    ASSERT(cbufs[desc.secondary_cbuf_index].enabled);
                    secondary = cbufs[desc.secondary_cbuf_index].address + desc.secondary_cbuf_offset;
                }
                const u64 last_offset = u64{desc.cbuf_offset} + (u64{desc.count - 1} << desc.size_shift);
                if (last_offset > 0xffffffffull ||
                    gpu_memory->OverlapsSyncpointShim(primary, span) ||
                    (desc.has_secondary && gpu_memory->OverlapsSyncpointShim(secondary, s_span))) {
                    return nullptr;
                }
                p_inside = VideoCommon::CbufArrayRead::BytesInside(span, desc.cbuf_offset, cbufs[desc.cbuf_index].size);
                s_inside = desc.has_secondary
                               ? VideoCommon::CbufArrayRead::BytesInside(s_span, desc.secondary_cbuf_offset,
                                                                         cbufs[desc.secondary_cbuf_index].size)
                               : u64{0};
                cbuf_words.resize(p_inside + s_inside);
                if (p_inside != 0) {
                    gpu_memory->ReadBlockUnsafe(primary, cbuf_words.data(), p_inside);
                }
                if (s_inside != 0) {
                    gpu_memory->ReadBlockUnsafe(secondary, cbuf_words.data() + p_inside, s_inside);
                }
                past_bound = (span - p_inside) + (desc.has_secondary ? (s_span - s_inside) : u64{0});
                cbuf_words_view = cbuf_words;
                if (active.capture != nullptr && !reading_capture) [[unlikely]] {
                    CountCaptureResult(RV::CompareBlock(*active.capture, captured, 0, past_bound, cbuf_words_view));
                }
            }
            if (stats) {
                compact_stats.cbuf_past_bound_bytes += past_bound;
            }
            return LookupOrDecodeSharedCbufArray(desc, p_inside, s_inside, via_header_index, cbuf_words_view,
                                                 stats, compact_stats);
        }};
        const auto add_image{[&](const auto& desc, bool blacklist) LAMBDA_FORCEINLINE {
            for (u32 index = 0; index < desc.count; ++index) {
                const auto handle{read_handle(desc, index)};
                add_view({
                    .index = handle.first,
                    .blacklist = blacklist,
                    .id = {}
                });
            }
        }};
        // Texture and image buffer descriptors make the pipeline take the legacy body (Mixed statement), so none is here.
        ASSERT(info.texture_buffer_descriptors.empty() && info.image_buffer_descriptors.empty());
        if (pre_step) {
            // Pre-step: the work of this stage that is neither side's: the records and the downloads of buffer-backed texture
            // arrays, in the order of the legacy body, kept for the texture side (PreStep, consumed in the same order).
            for (const auto& desc : info.texture_descriptors) {
                switch (classify(desc)) {
                case Kind::Record:
                    pre_steps.push_back({&single_record(desc), 0, 0});
                    break;
                case Kind::Table: {
                    if (reading_capture) {
                        // E4e: E validated the root and found the table clean: nothing to download, the base is E's.
                        const RV::BlockCapture* const captured = captured_block(desc);
                        require_captured(captured);
                        pre_steps.push_back({nullptr, captured->base, desc.buffer_source.size});
                        break;
                    }
                    const auto [base, live_size] = table_base(desc);
                    download_table(desc, base, live_size);
                    pre_steps.push_back({nullptr, base, live_size});
                    break;
                }
                case Kind::CbufArray:
                case Kind::Elements:
                    break;
                }
            }
            return true;
        }
        for (const auto& desc : info.texture_descriptors) {
            switch (classify(desc)) {
            case Kind::Record: {
                // S13c: one element, the record the draw uses; its sampler and view resolve with the draw's others, and a
                // record that is not a handle (the key's pair is the excluded one) binds the null ones with no lookup.
                const SingleRecordHandle& record = *pre_steps.at(pre_next++).record;
                add_compact_block(record.table, 1, record.key.excluded ? NullRecordBlock : RecordBlock);
                continue;
            }
            case Kind::CbufArray:
                if (const VideoCommon::CompactTextureTable* const decoded = cbuf_handles(desc)) {
                    add_compact_block(*decoded, desc.count, TableBlock);
                    continue;
                }
                break;
            case Kind::Table: {
                const auto& step = pre_steps.at(pre_next++);
                const VideoCommon::CompactTextureTable& decoded = buffer_handles(desc, step.base, step.size);
                // Samplers resolve here, in binding order, one per distinct TSC; views resolve with
                // the draw's other views (FillImageViews), one per distinct TIC.
                add_compact_block(decoded, desc.count, TableBlock);
                continue;
            }
            case Kind::Elements:
                break;
            }
            for (u32 index = 0; index < desc.count; ++index) {
                const auto handle{read_handle(desc, index)};
                add_view({handle.first});
                add_sampler(handle.second);
            }
        }
        if constexpr (Spec::has_images) {
            for (const auto& desc : info.image_descriptors) {
                add_image(desc, desc.is_written);
            }
        }

        return true;
    }};
    if (run_texture) {
        for_each_stage([&](size_t stage) { texture_stage(stage, true); });
    }
    if (run_buffer) {
        guest_descriptor_queue.Acquire(scheduler, num_descriptor_entries, uses_descriptor_buffer);
        if (sides_on) {
            guest_descriptor_queue.FillUnwritten(descriptor_ranges.total);
        }
        if (phase == RenderHalves::Phase::EHalf) {
            continuation->descriptor_data = guest_descriptor_queue.UpdateData();
            continuation->descriptor_generation = guest_descriptor_queue.Generation();
            continuation->draw_start = guest_descriptor_queue.DrawStart();
        }
    }
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::Setup);

    // E4b/E4c: the texture side's flags are the view engine's (the render thread owns them under render_thread=on), the
    // buffer side's the bound engine's; the same object otherwise.
    auto& dirty_flags = maxwell3d->dirty.flags;
    auto& texture_dirty_flags = engine->dirty.flags;
    using Flags = std::remove_reference_t<decltype(dirty_flags)>;
    Split::DirtyOverlay texture_overlay;
    Split::DirtyOverlay buffer_overlay;

    // --- 2. Texture side.
    RescalingPushConstant rescaling;
    RenderAreaPushConstant render_area;
    // Run by this thread: it touches only the texture cache, the scratch above, its own descriptor ranges and, through the
    // current overlay, the dirty flags.
    const auto texture_side{[&] {
        ++shared_cbuf_arrays.draw;
        for_each_stage([&](size_t stage) { texture_stage(stage, false); });
        VideoCommon::BackStats::Mark(VideoCommon::BackStats::Handles);
        ASSERT(view_count == num_image_elements);
        ASSERT(sampler_count == num_textures);
        const std::span<VideoCommon::ImageViewInOut> views_span(views.data(), view_count);
        const std::span<VideoCommon::SamplerId> samplers_span(samplers.data(), sampler_count);
        if (compact_blocks.empty()) {
            texture_cache.FillImageViews(views_span, false, Spec::has_images);
        } else {
            // Banks resolved at an earlier draw and still valid skip their lookups.
            bool any_reused = false;
            if (heap_reuse) {
                for (size_t block_index = 0; block_index < compact_blocks.size(); ++block_index) {
                    if (compact_single[block_index]) {
                        continue;
                    }
                    auto& block = compact_blocks[block_index];
                    const auto& table = *block.table;
                    const std::span<VideoCommon::ImageViewId> ids(compact_view_ids.data() + block.view_ids,
                                                                  table.unique_tics.size());
                    const u64 stamp = texture_cache.TryReuseViewBank(table.tics_hash, table.unique_tics, ids);
                    if (stamp == 0) {
                        continue;
                    }
                    block.views_reused = true;
                    block.view_stamp = stamp;
                    any_reused = true;
                }
            }
            // A null element of a table with exclusions would be a distinct id of its own: those
            // (buffer-backed arrays, rare) are expanded as before.
            blocks_expanded = std::ranges::any_of(compact_blocks, [](const auto& block) {
                return block.table->has_excluded;
            });
            const auto resolve_views{[&] {
                // Same lookups in the same order as for the elements (first occurrences), minus the
                // repeats and the reused banks.
                if (!VideoCommon::CompactViewLookups<VideoCommon::ImageViewInOut>(
                        views_span, compact_blocks, compact_fill, compact_positions, compact_fill_offsets)) {
                    throw Shader::RuntimeError("Compact texture table outside the draw's views");
                }
                texture_cache.FillImageViews(std::span(compact_fill.data(), compact_fill.size()), false,
                                             Spec::has_images);
                VideoCommon::ExpandViewLookups<VideoCommon::ImageViewInOut>(
                    views_span, samplers_span, compact_blocks, compact_fill, compact_positions, compact_fill_offsets,
                    compact_view_ids, compact_sampler_ids, blocks_expanded);
            }};
            const u64 generation = texture_cache.BankGeneration();
            resolve_views();
            if (any_reused && texture_cache.BankGeneration() != generation) {
                // The other lookups created, deleted or rescaled images: the reused ids may be stale.
                for (size_t block_index = 0; block_index < compact_blocks.size(); ++block_index) {
                    if (compact_single[block_index] == NullRecordBlock) {
                        continue; // its ids are the null ones, set in place: nothing was reused and nothing is looked up
                    }
                    auto& block = compact_blocks[block_index];
                    block.views_reused = false;
                    block.view_stamp = 0;
                }
                ++compact_stats.view_retries;
                resolve_views();
            }
            if (heap_reuse) {
                for (size_t block_index = 0; block_index < compact_blocks.size(); ++block_index) {
                    auto& block = compact_blocks[block_index];
                    if (block.views_reused || compact_single[block_index]) {
                        continue;
                    }
                    const auto& table = *block.table;
                    const std::span<const VideoCommon::ImageViewId> ids(
                        compact_view_ids.data() + block.view_ids, table.unique_tics.size());
                    block.view_stamp = texture_cache.StoreViewBank(table.tics_hash, table.unique_tics, ids);
                }
            }
        }

        VideoCommon::BackStats::Mark(VideoCommon::BackStats::Resolve);

        const VideoCommon::SamplerId* samplers_it{samplers.data()};
        const VideoCommon::ImageViewInOut* views_it{views.data()};
        CompactTextureBinding compact_binding{
            .blocks = compact_blocks,
            .views_base = views.data(),
            .view_ids = compact_view_ids,
            .sampler_ids = compact_sampler_ids,
        };
        for_each_stage([&](size_t stage) {
            const Split::StageRange& range = descriptor_ranges.stage[stage];
            // Its own cursor over its range (item 4): the queue's cursor is the buffer side's.
            DescriptorRangeWriter writer =
                phase == RenderHalves::Phase::RHalf
                    ? DescriptorRangeWriter{continuation->draw_start, continuation->draw_start + range.texture_offset}
                    : guest_descriptor_queue.RangeWriter(range.texture_offset);
            PushImageDescriptors(texture_cache, writer, stage_infos[stage], rescaling, samplers_it, views_it,
                                 compact_blocks.empty() ? nullptr : &compact_binding);
            judge_range(range.texture_count, range.texture_offset, writer.OffsetInDraw());
            VideoCommon::BackStats::Mark(VideoCommon::BackStats::PushImages);
            if (stage_infos[stage].uses_render_area) {
                render_area.uses_render_area = true;
                render_area.words = {static_cast<float>(regs.surface_clip.width),
                                     static_cast<float>(regs.surface_clip.height)};
            }
        });
        // After the image descriptors: PushImageDescriptors fills the rescaling words that the render target update reads.
        texture_cache.UpdateRenderTargets(false);
        if (blocks_expanded) {
            const std::span<const VideoCommon::ImageViewInOut> view_span{views.data(), view_count};
            texture_cache.CheckFeedbackLoop(view_span);
            if (scheduler.HasFragmentBarrier() &&
                (scheduler.RenderPassHasStores() || texture_cache.SamplesRenderTarget(view_span))) {
                scheduler.RequestOutsideRenderPassOperationContext();
            } else if (ColorFeedbackEndsPass(scheduler) && texture_cache.SamplesColorTarget(view_span)) {
                EndPassForColorFeedback(scheduler);
            }
        } else {
            // The views outside the blocks and the blocks' lookups (compact_fill), plus every block's
            // resolved ids (reused blocks are not in compact_fill): the same set of ids as the elements.
            boost::container::small_vector<VideoCommon::FeedbackBank, 8> feedback_banks;
            feedback_banks.reserve(compact_blocks.size());
            for (const auto& block : compact_blocks) {
                feedback_banks.push_back(VideoCommon::FeedbackBank{
                    .stamp = block.view_stamp,
                    .ids = std::span<const VideoCommon::ImageViewId>(
                        compact_view_ids.data() + block.view_ids, block.table->unique_tics.size()),
                });
            }
            const std::span<const VideoCommon::ImageViewInOut> fill_span{compact_fill.data(), compact_fill.size()};
            texture_cache.CheckFeedbackLoop(fill_span, compact_view_ids, feedback_banks);
            if (scheduler.HasFragmentBarrier() &&
                (scheduler.RenderPassHasStores() ||
                 texture_cache.SamplesRenderTarget(fill_span, compact_view_ids, feedback_banks))) {
                scheduler.RequestOutsideRenderPassOperationContext();
            } else if (ColorFeedbackEndsPass(scheduler) &&
                       texture_cache.SamplesColorTarget(fill_span, compact_view_ids, feedback_banks)) {
                EndPassForColorFeedback(scheduler);
            }
        }
        if (has_shader_stores) [[unlikely]] {
            scheduler.NoteRenderPassStores();
        }
    }};

    // --- 3. Buffer side.
    // Always run by this thread, which holds both cache locks for the whole draw (the helper takes none, item 7).
    const auto buffer_side{[&] {
        buffer_cache.SetUniformBuffersState(enabled_uniform_buffer_masks, &uniform_buffer_sizes);
        for_each_stage([&](size_t stage) {
            buffer_cache.UnbindGraphicsStorageBuffers(stage);
            if constexpr (Spec::has_storage_buffers) {
                size_t ssbo_index{};
                for (const auto& desc : stage_infos[stage].storage_buffers_descriptors) {
                    ASSERT(desc.count == 1);
                    // Inventory 7.9.42: a buffer behind a pointer table carries the entry's offset in it.
                    buffer_cache.BindGraphicsStorageBuffer(stage, ssbo_index, desc.cbuf_index,
                                                           desc.cbuf_offset, desc.is_written, desc.indirect_offset,
                                                           desc.is_bindless_cbuf);
                    ++ssbo_index;
                }
            }
        });
        VideoCommon::BackStats::Mark(VideoCommon::BackStats::StorageBind);
        // The legacy body also clears the texture buffer bindings of every stage; this pipeline has none to add.
        for_each_stage([&](size_t stage) { buffer_cache.UnbindGraphicsTextureBuffers(stage); });
        VideoCommon::BackStats::Mark(VideoCommon::BackStats::BindStage);
        if (regs.transform_feedback_enabled != 0) {
            scheduler.RequestOutsideRenderPassOperationContext();
        }
        // A mesh pipeline has no vertex, index or transform feedback buffers (S15.48: only the geometry part of the
        // update is skipped; the stage resources are updated as for any draw).
        const bool geometry{!is_mesh_pipeline};
        buffer_cache.UpdateGraphicsBuffers(is_indexed && geometry, geometry);
        if (geometry) {
            buffer_cache.BindHostGeometryBuffers(is_indexed);
        }
        VideoCommon::BackStats::Mark(VideoCommon::BackStats::Buffers);
        buffer_cache.PrepareGraphicsUniforms();
        for_each_stage([&](size_t stage) {
            const Split::StageRange& range = descriptor_ranges.stage[stage];
            guest_descriptor_queue.SeekInDraw(range.buffer_offset);
            buffer_cache.BindHostStageBuffers(stage, false);
            judge_range(range.buffer_count, range.buffer_offset, guest_descriptor_queue.OffsetInDraw());
            VideoCommon::BackStats::Mark(VideoCommon::BackStats::StageBuffers);
        });
    }};

    // docs/draw-path-plan.md 29 (PD-2 E1): the buffer side's records go into a packet from here (render_thread=on), replayed at
    // the join after the post-copy barrier (or earlier, by the scheduler's gate). A no-op when the runtime records direct.
    // E4b: the render thread's half opens no scope (the runtime is E's); it replays E's detached commands at the join.
    std::optional<BufferCacheRuntime::DrawCommandsScope> buffer_commands;
    if (run_buffer) {
        buffer_commands.emplace(buffer_cache.runtime);
    }
    if (run_texture) {
        const VideoCommon::BackStats::SideScope texture_scope{sides_on, VideoCommon::DrawSides::Side::Texture};
        const Split::OverlayScope<Flags> texture_flags{texture_overlay, texture_dirty_flags};
        texture_side();
    }
    if (run_buffer) {
        const VideoCommon::BackStats::SideScope buffer_scope{sides_on, VideoCommon::DrawSides::Side::Buffer};
        const Split::OverlayScope<Flags> buffer_flags{buffer_overlay, dirty_flags};
        buffer_side();
    }

    // --- 4. Join.
    // The flags each side made pending. No flag is written by both sides or written by one and read from the flags by the
    // other (draw_split.h Conflicts); the sides' flags are disjoint, so applying the texture side first is not an order the
    // result depends on.
    if (const std::uint32_t conflicts = Split::Conflicts(texture_overlay, buffer_overlay); conflicts != 0) [[unlikely]] {
        if (sides_on) {
            VideoCommon::DrawSides::tracker.NoteFlagConflicts(conflicts);
        }
        static Common::LogBudget budget{8};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(Render_Vulkan,
                      "[DrawSides] {} dirty flag(s) written by one side and written or read by the other in one draw: the order "
                      "of the sides shows; {} in this session",
                      conflicts, note.total);
        }
    }
    if (!texture_overlay.Empty()) {
        texture_overlay.ApplyTo(texture_dirty_flags);
    }
    if (!buffer_overlay.Empty()) {
        buffer_overlay.ApplyTo(dirty_flags);
    }
    if (run_buffer) {
        guest_descriptor_queue.EndDrawRanges(descriptor_ranges.total);
        if (buffer_cache.any_buffer_uploaded) {
            buffer_cache.runtime.PostCopyBarrier();
            buffer_cache.any_buffer_uploaded = false;
        }
    }
    // PD-2 E1: the end of the buffer side; the descriptors and the draw are recorded after it. E4b: E's half hands its
    // commands to the render thread, whose half replays them here, at the same place.
    if (phase == RenderHalves::Phase::EHalf) {
        buffer_commands->Detach(continuation->commands.Target());
    } else if (phase == RenderHalves::Phase::RHalf) {
        continuation->replayed = true;
        buffer_cache.runtime.ReplayDetached(continuation->commands.For(continuation->number),
                                            continuation->retained_wfi_joins, continuation->number);
    } else {
        buffer_commands->End();
    }
    if (sides_on) {
        // Payload self-check: a range a side wrote too few or too many entries into, and an entry no side wrote.
        const u64 unwritten = guest_descriptor_queue.CountUnwritten(descriptor_ranges.total);
        VideoCommon::DrawSides::tracker.NotePayload(ranges_checked, ranges_short, ranges_long, unwritten);
        if (ranges_short != 0 || ranges_long != 0 || unwritten != 0) [[unlikely]] {
            static Common::LogBudget budget{8};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(Render_Vulkan,
                          "[DrawSides] descriptor payload of pipeline {:016x}: {} range(s) short, {} long, {} of {} entries "
                          "written by no side; {} in this session",
                          key.Hash(), ranges_short, ranges_long, unwritten, descriptor_ranges.total, note.total);
            }
        }
    }
    if (stats) {
        const auto [range_hits, range_misses] = buffer_cache.TakeVirtualRangeCounts();
        compact_stats.range_hits += range_hits;
        compact_stats.range_misses += range_misses;
        ++compact_stats.draws;
        if (!compact_blocks.empty()) {
            ++compact_stats.table_draws;
            for (const auto& block : compact_blocks) {
                compact_stats.elements += block.table->element_tics.size();
                compact_stats.pairs += block.table->pairs.size();
                compact_stats.unique_views += block.table->unique_tics.size();
            }
        }
        compact_stats.Report();
    }
    if (measure_coherence) {
        // V10.3 item 1 (docs/speed-round.md), statistics only: this draw against this pipeline's last one. Its cost (the
        // hashes) lands in the post configure span; the uniform bytes' hash in the stage buffers span.
        namespace DrawPathStats = VideoCommon::DrawPathStats;
        const auto [handles_hash, banks_hash] = HashDrawTextures(
            std::span<const VideoCommon::ImageViewInOut>{views.data(), view_count},
            std::span<const VideoCommon::SamplerId>{samplers.data(), sampler_count}, compact_blocks,
            compact_view_ids, compact_sampler_ids);
        const DrawPathStats::BindingHashes bindings = buffer_cache.HashDrawBindings();
        DrawPathStats::Snapshot now;
        now.pipeline = this;
        now.fields[static_cast<size_t>(DrawPathStats::Field::Handles)] = handles_hash;
        now.fields[static_cast<size_t>(DrawPathStats::Field::Banks)] = banks_hash;
        now.fields[static_cast<size_t>(DrawPathStats::Field::Uniform)] = bindings.uniform;
        now.fields[static_cast<size_t>(DrawPathStats::Field::Storage)] = bindings.storage;
        now.fields[static_cast<size_t>(DrawPathStats::Field::Vertex)] = bindings.vertex;
        now.fields[static_cast<size_t>(DrawPathStats::Field::Index)] = bindings.index;
        now.fields[static_cast<size_t>(DrawPathStats::Field::UniformBytes)] =
            VideoCommon::BackStats::draw_thread.uniform_bytes_hash;
        now.epochs[static_cast<size_t>(DrawPathStats::Epoch::Mapping)] = gpu_memory->CommandMapGeneration();
        now.epochs[static_cast<size_t>(DrawPathStats::Epoch::Buffers)] = bindings.epoch;
        now.epochs[static_cast<size_t>(DrawPathStats::Epoch::Textures)] = texture_cache.BankGeneration();
        VideoCommon::BackStats::draw_coherence.Note(coherence_last, now);
        // DP0 (docs/draw-path-plan.md 7.1): the same hashes against the last 8 distinct ones of this pipeline.
        if (!simulation_state) {
            simulation_state = std::make_unique<DrawPathStats::SimulationState>();
        }
        VideoCommon::BackStats::draw_simulation.Note(
            *simulation_state,
            {handles_hash, banks_hash, bindings.uniform, bindings.storage,
             VideoCommon::BackStats::draw_thread.uniform_bytes_hash},
            VideoCommon::BackStats::shared.frame.load(std::memory_order_relaxed), !compact_blocks.empty());
    }
    if (measure_table_split) {
        // V10.3 item 3 (gate G1): what this draw added to the three spans, by whether it had a compact table.
        probe_stats.table_split.Note(!compact_blocks.empty(), tex_spans_before,
                                     {probe_stats.draw[VideoCommon::BackStats::Handles],
                                      probe_stats.draw[VideoCommon::BackStats::Resolve],
                                      probe_stats.draw[VideoCommon::BackStats::PushImages]});
    }

    sides_draw.End(); // the record (ConfigureDraw) is not part of the sides
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::PostConfigure);
    if (IsBuilt() && !pipeline) {
        return false;
    }
    if (phase == RenderHalves::Phase::EHalf) {
        return true; // the descriptors and the draw are the render thread's half
    }
    return ConfigureDraw(rescaling, render_area,
                         phase == RenderHalves::Phase::RHalf ? continuation->descriptor_data
                                                             : guest_descriptor_queue.UpdateData(),
                         phase == RenderHalves::Phase::RHalf ? continuation->descriptor_generation
                                                             : guest_descriptor_queue.Generation(),
                         VideoCommon::FeedbackBarrier::DrawWritesDepthStencil(
                             regs.depth_test_enable != 0, regs.depth_write_enabled != 0, regs.stencil_enable != 0));
}

template <typename Spec>
bool GraphicsPipeline::ConfigureEHalf(bool is_indexed) {
    namespace Split = VideoCommon::DrawSplit;
    using BackStatsGroup = VideoCommon::BackStatsSelection::Group;
    using BackStatsLevel = VideoCommon::BackStatsSelection::Level;
    if (VideoCommon::BackStats::SidesProbes() || VideoCommon::CompactTextureStats::Enabled() ||
        VideoCommon::BackStats::Probes(BackStatsGroup::Descriptors, BackStatsLevel::Full) ||
        VideoCommon::BackStats::Probes(BackStatsGroup::Textures, BackStatsLevel::Full)) [[unlikely]] {
        return ConfigureSplitImpl<Spec>(is_indexed);
    }

    RenderHalves::Continuation* const continuation = RenderHalves::continuation;
    guest_descriptor_queue.Acquire(scheduler, num_descriptor_entries, uses_descriptor_buffer);
    continuation->descriptor_data = guest_descriptor_queue.UpdateData();
    continuation->descriptor_generation = guest_descriptor_queue.Generation();
    continuation->draw_start = guest_descriptor_queue.DrawStart();
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::Setup);

    const auto for_each_stage{[&](auto&& body) LAMBDA_FORCEINLINE {
        if constexpr (Spec::enabled_stages[0]) {
            body(size_t{0});
        }
        if constexpr (Spec::enabled_stages[1]) {
            body(size_t{1});
        }
        if constexpr (Spec::enabled_stages[2]) {
            body(size_t{2});
        }
        if constexpr (Spec::enabled_stages[3]) {
            body(size_t{3});
        }
        if constexpr (Spec::enabled_stages[4]) {
            body(size_t{4});
        }
    }};

    BufferCacheRuntime::DrawCommandsScope buffer_commands{buffer_cache.runtime};
    buffer_cache.SetUniformBuffersState(enabled_uniform_buffer_masks, &uniform_buffer_sizes);
    for_each_stage([&](size_t stage) {
        buffer_cache.UnbindGraphicsStorageBuffers(stage);
        if constexpr (Spec::has_storage_buffers) {
            size_t ssbo_index{};
            for (const auto& desc : stage_infos[stage].storage_buffers_descriptors) {
                DEBUG_ASSERT(desc.count == 1);
                buffer_cache.BindGraphicsStorageBuffer(stage, ssbo_index, desc.cbuf_index,
                                                       desc.cbuf_offset, desc.is_written, desc.indirect_offset,
                                                       desc.is_bindless_cbuf);
                ++ssbo_index;
            }
        }
    });
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::StorageBind);
    for_each_stage([&](size_t stage) { buffer_cache.UnbindGraphicsTextureBuffers(stage); });
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::BindStage);
    if (maxwell3d->regs.transform_feedback_enabled != 0) [[unlikely]] {
        scheduler.RequestOutsideRenderPassOperationContext();
    }
    const bool geometry{!is_mesh_pipeline};
    buffer_cache.UpdateGraphicsBuffers(is_indexed && geometry, geometry);
    if (geometry) {
        buffer_cache.BindHostGeometryBuffers(is_indexed);
    }
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::Buffers);
    buffer_cache.PrepareGraphicsUniforms();
    for_each_stage([&](size_t stage) {
        const Split::StageRange& range = descriptor_ranges.stage[stage];
        guest_descriptor_queue.SeekInDraw(range.buffer_offset);
        buffer_cache.BindHostStageBuffers(stage, false);
        VideoCommon::BackStats::Mark(VideoCommon::BackStats::StageBuffers);
    });
    guest_descriptor_queue.EndDrawRanges(descriptor_ranges.total);
    if (buffer_cache.any_buffer_uploaded) {
        buffer_cache.runtime.PostCopyBarrier();
        buffer_cache.any_buffer_uploaded = false;
    }
    buffer_commands.Detach(continuation->commands.Target());
    VideoCommon::BackStats::Mark(VideoCommon::BackStats::PostConfigure);
    if (IsBuilt() && !pipeline) [[unlikely]] {
        return false;
    }
    return true;
}

bool GraphicsPipeline::ConfigureDraw(const RescalingPushConstant& rescaling,
                                     const RenderAreaPushConstant& render_area,
                                     const void* descriptor_data, u64 descriptor_generation,
                                     bool writes_depth_stencil) {
    namespace BackStats = VideoCommon::BackStats;
    const u64 payload_bytes = u64{num_descriptor_entries} * sizeof(DescriptorUpdateEntry);
    auto& draw_stats = BackStats::draw_thread;
    // docs/back-thread-split-plan.md 3.38: the descriptor figures below feed the full descriptors line only.
    const bool descriptor_stats = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Descriptors, VideoCommon::BackStatsSelection::Level::Full);
    if (descriptor_stats) {
        const BackStats::DescriptorPath path =
            !descriptor_set_layout  ? BackStats::PathNone
            : uses_descriptor_buffer ? BackStats::PathBuffer
            : uses_push_descriptor   ? BackStats::PathPush
                                     : BackStats::PathSet;
        ++draw_stats.paths[path];
    }

    const u64 queue_generation = guest_descriptor_queue.Generation();
    const bool has_last_payload = last_descriptor_payload != nullptr &&
                                  last_descriptor_payload_generation == descriptor_generation &&
                                  descriptor_generation == queue_generation;
    const auto same_as_last_payload = [&](const DescriptorUpdateEntry* entries) {
        return has_last_payload &&
               (payload_bytes == 0 ||
                std::memcmp(last_descriptor_payload, entries, payload_bytes) == 0);
    };
    const auto keep_payload = [&](const DescriptorUpdateEntry* entries) {
        if (descriptor_generation == queue_generation) {
            last_descriptor_payload = entries;
            last_descriptor_payload_generation = descriptor_generation;
        } else {
            last_descriptor_payload = nullptr;
        }
    };

    VkDeviceSize descriptor_buffer_offset{};
    u32 descriptor_buffer_chunk{};
    if (descriptor_set_layout && uses_descriptor_buffer) {
        const auto* const entries = static_cast<const DescriptorUpdateEntry*>(descriptor_data);
        const bool same_generation =
            last_descriptor_buffer_generation == descriptor_buffer_ring.CurrentGeneration() &&
            has_last_payload;
        const bool reuse_allocation =
            same_generation &&
            (payload_bytes == 0 ||
             std::memcmp(last_descriptor_payload, entries, payload_bytes) == 0);
        if (descriptor_stats && same_generation) {
            draw_stats.compared_bytes += payload_bytes;
        }
        BackStats::Mark(BackStats::DescCompare);
        if (reuse_allocation) {
            keep_payload(entries);
            descriptor_buffer_offset = last_descriptor_buffer_offset;
            descriptor_buffer_chunk = last_descriptor_buffer_chunk;
            descriptor_buffer_ring.TouchFrame(scheduler);
            if (descriptor_stats) {
                ++draw_stats.buffer_reused;
            }
        } else {
            const DescriptorBufferRing::Allocation alloc{
                descriptor_buffer_ring.Allocate(scheduler, descriptor_buffer_layout.size)};
            BackStats::Mark(BackStats::DescAllocate);
            if (!alloc.host) {
                LOG_DEBUG(Render_Vulkan, "Failed to reserve descriptor memory, skipping draw");
                return false;
            }
            WriteDescriptorBuffer(device, descriptor_buffer_layout, entries, alloc.host);
            BackStats::Mark(BackStats::DescWrite);
            descriptor_buffer_offset = alloc.offset;
            descriptor_buffer_chunk = alloc.chunk;
            last_descriptor_buffer_offset = alloc.offset;
            last_descriptor_buffer_chunk = alloc.chunk;
            last_descriptor_buffer_generation = alloc.generation;
            keep_payload(entries);
            BackStats::Mark(BackStats::DescAssign);
            if (descriptor_stats) {
                ++draw_stats.buffer_allocated;
                draw_stats.buffer_entries += num_descriptor_entries;
                draw_stats.assigned_bytes += payload_bytes;
            }
        }
    }

    const VkDescriptorSet bindless_set =
        uses_bindless_texture_heap ? texture_cache.SyncBindlessTextureHeap(false) : VK_NULL_HANDLE;
    scheduler.RequestRenderpass(texture_cache.GetFramebuffer(), writes_depth_stencil);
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
                    VideoCommon::BackStats::shared.shader_builds, VideoCommon::ShaderBuildStats::Event::GraphicsWait,
                    key.unique_hashes, VideoCommon::ShaderBuildStats::NowNs() - wait_start));
            }
        });
    }
    const bool is_rescaling{texture_cache.IsRescaling()};
    const bool update_rescaling{scheduler.UpdateRescaling(is_rescaling)};
    const bool bind_pipeline{scheduler.UpdateGraphicsPipeline(this)};
    const bool bind_descriptor_buffer{
        descriptor_set_layout && uses_descriptor_buffer &&
        scheduler.UpdateDescriptorBufferChunk(descriptor_buffer_chunk)};

    // Log graphics pipeline binding
    if (bind_pipeline && GPU::Logging::IsActive() &&
        Settings::values.gpu_log_vulkan_calls.GetValue()) {
        const std::string pipeline_info = fmt::format("hash={:#016x}", key.Hash());
        GPU::Logging::GPULogger::GetInstance().LogPipelineBind(false, pipeline_info);
    }

    bool update_descriptors = true;
    if (descriptor_set_layout && !uses_push_descriptor && !uses_descriptor_buffer &&
        descriptor_update_template) {
        const auto* const entries = static_cast<const DescriptorUpdateEntry*>(descriptor_data);
        // The comparison runs only when the pipeline stays bound and the ring generation still holds.
        const bool compares = !bind_pipeline && has_last_payload;
        if (descriptor_stats && bind_pipeline && same_as_last_payload(entries)) {
            // Statistics: a set this pipeline last wrote would have served (same entries).
            ++draw_stats.set_rebound_same;
        }
        update_descriptors = bind_pipeline || !same_as_last_payload(entries);
        keep_payload(entries);
        if (descriptor_stats) {
            if (compares) {
                draw_stats.compared_bytes += payload_bytes;
            }
            if (update_descriptors) {
                draw_stats.assigned_bytes += payload_bytes;
            } else {
                ++draw_stats.set_reused;
            }
            if (bind_pipeline) {
                ++draw_stats.set_rebound;
            }
        }
        BackStats::Mark(BackStats::DescCompare);
    }
    // docs/draw-path-plan.md 18.2 item 4: the six words are pushed only when they or the layout differ from the last push
    // of this command buffer (decided here, on the recording thread, in the order the worker runs the commands).
    static_assert(NUM_TEXTURE_AND_IMAGE_SCALING_WORDS == VideoCommon::DrawShortcuts::RescaleWords);
    VideoCommon::DrawShortcuts::RescalePush rescale_wanted;
    rescale_wanted.layout = std::bit_cast<u64>(*pipeline_layout);
    std::copy(rescaling.Data().begin(), rescaling.Data().end(), rescale_wanted.words.begin());
    rescale_wanted.known = true;
    const bool push_rescaling = scheduler.UpdateRescalePush(rescale_wanted);
    const bool check_rescaling = scheduler.DrawShortcutsCheck();
    scheduler.Record([this, descriptor_data, bind_pipeline, update_descriptors, bindless_set,
                      descriptor_buffer_offset, descriptor_buffer_chunk, bind_descriptor_buffer,
                      rescaling_data = rescaling.Data(), is_rescaling, update_rescaling,
                      uses_render_area = render_area.uses_render_area,
                      render_area_data = render_area.words, push_rescaling, check_rescaling,
                      rescale_wanted](vk::CommandBuffer cmdbuf) {
        if (bind_descriptor_buffer) {
            const VkDescriptorBufferBindingInfoEXT binding_info{
                descriptor_buffer_ring.BindingInfo(descriptor_buffer_chunk)};
            cmdbuf.BindDescriptorBuffersEXT(binding_info);
        }
        if (bind_pipeline) {
            if (!pipeline) {
                return;
            }
            cmdbuf.BindPipeline(VK_PIPELINE_BIND_POINT_GRAPHICS, *pipeline);
        }
        bool push_words = push_rescaling;
        if (!push_words && check_rescaling) {
            // Self-check: the worker's own record of the command buffer must hold these words for this layout; if it does
            // not, they are pushed (the old result), counted, and the first ones logged.
            namespace DrawShortcuts = VideoCommon::DrawShortcuts;
            const bool matches = scheduler.WorkerRescalePushMatches(rescale_wanted);
            DrawShortcuts::NoteDraw(VideoCommon::BackStats::shared.draw_shortcuts, DrawShortcuts::Item::RescalePush,
                                    !matches);
            if (!matches) {
                static Common::LogBudget budget{8};
                if (const auto note = budget.Next(); note.log) {
                    LOG_ERROR(Render_Vulkan,
                              "[DrawShortcuts] rescaling push: skipped, but the command buffer does not hold these "
                              "words for layout {:#x}; pushed anyway; {} so far",
                              rescale_wanted.layout, note.total);
                }
                push_words = true;
            }
        }
        if (push_words) {
            cmdbuf.PushConstants(*pipeline_layout, push_constant_stages,
                                 RESCALING_LAYOUT_WORDS_OFFSET, sizeof(rescaling_data),
                                 rescaling_data.data());
            if (check_rescaling) {
                scheduler.WorkerNoteRescalePush(rescale_wanted);
            }
        }
        if (update_rescaling) {
            const f32 config_down_factor{Settings::values.resolution_info.down_factor};
            const f32 scale_down_factor{is_rescaling ? config_down_factor : 1.0f};
            cmdbuf.PushConstants(*pipeline_layout, push_constant_stages,
                                 RESCALING_LAYOUT_DOWN_FACTOR_OFFSET, sizeof(scale_down_factor),
                                 &scale_down_factor);
        }
        if (uses_render_area) {
            cmdbuf.PushConstants(*pipeline_layout, push_constant_stages,
                                 RENDERAREA_LAYOUT_OFFSET, sizeof(render_area_data),
                                 &render_area_data);
        }
        if (descriptor_set_layout) {
            if (uses_descriptor_buffer) {
                const u32 buffer_index{};
                cmdbuf.SetDescriptorBufferOffsetsEXT(VK_PIPELINE_BIND_POINT_GRAPHICS,
                                                     *pipeline_layout, 0, buffer_index,
                                                     descriptor_buffer_offset);
            } else if (uses_push_descriptor) {
                if (descriptor_update_template) {
                    cmdbuf.PushDescriptorSetWithTemplateKHR(*descriptor_update_template,
                                                            *pipeline_layout, 0, descriptor_data);
                }
            } else if (update_descriptors && descriptor_update_template) {
                const VkDescriptorSet descriptor_set{descriptor_allocator.Commit()};
                const vk::Device& dev{device.GetLogical()};
                dev.UpdateDescriptorSet(descriptor_set, *descriptor_update_template, descriptor_data);
                cmdbuf.BindDescriptorSets(VK_PIPELINE_BIND_POINT_GRAPHICS, *pipeline_layout, 0,
                                          descriptor_set, nullptr);
            }
        }
        if (bindless_set != VK_NULL_HANDLE) {
            cmdbuf.BindDescriptorSets(VK_PIPELINE_BIND_POINT_GRAPHICS, *pipeline_layout,
                                      Shader::Info::BINDLESS_HEAP_SET, bindless_set, nullptr);
        }
    });
    BackStats::Mark(BackStats::DescRecord);
    return true;
}

void GraphicsPipeline::MakePipeline(VkRenderPass render_pass) {
    FixedPipelineState::DynamicState dynamic{};
    if (!key.state.extended_dynamic_state) {
        dynamic = key.state.dynamic_state;
    } else {
        dynamic.raw1 = key.state.dynamic_state.raw1;
    }
    static_vector<VkVertexInputBindingDescription, 32> vertex_bindings;
    static_vector<VkVertexInputBindingDivisorDescriptionEXT, 32> vertex_binding_divisors;
    static_vector<VkVertexInputAttributeDescription, 32> vertex_attributes;
    if (!key.state.dynamic_vertex_input) {
        const size_t num_vertex_arrays = (std::min)(
            Maxwell::NumVertexArrays, static_cast<size_t>(device.GetMaxVertexInputBindings()));
        for (size_t index = 0; index < num_vertex_arrays; ++index) {
            const bool instanced = key.state.binding_divisors[index] != 0;
            const auto rate =
                instanced ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX;
            vertex_bindings.push_back({
                .binding = static_cast<u32>(index),
                .stride = key.state.vertex_strides[index],
                .inputRate = rate,
            });
            if (instanced) {
                vertex_binding_divisors.push_back({
                    .binding = static_cast<u32>(index),
                    .divisor = key.state.binding_divisors[index],
                });
            }
        }
        for (size_t index = 0; index < key.state.attributes.size(); ++index) {
            const auto& attribute = key.state.attributes[index];
            if (!attribute.enabled || !stage_infos[0].loads.Generic(index)) {
                continue;
            }
            vertex_attributes.push_back({
                .location = static_cast<u32>(index),
                .binding = attribute.buffer,
                .format = MaxwellToVK::VertexFormat(device, attribute.Type(), attribute.Size()),
                .offset = attribute.offset,
            });
        }
    }
    ASSERT(vertex_attributes.size() <= device.GetMaxVertexInputAttributes());

    VkPipelineVertexInputStateCreateInfo vertex_input_ci{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .vertexBindingDescriptionCount = static_cast<u32>(vertex_bindings.size()),
        .pVertexBindingDescriptions = vertex_bindings.data(),
        .vertexAttributeDescriptionCount = static_cast<u32>(vertex_attributes.size()),
        .pVertexAttributeDescriptions = vertex_attributes.data(),
    };
    const VkPipelineVertexInputDivisorStateCreateInfoEXT input_divisor_ci{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_DIVISOR_STATE_CREATE_INFO_EXT,
        .pNext = nullptr,
        .vertexBindingDivisorCount = static_cast<u32>(vertex_binding_divisors.size()),
        .pVertexBindingDivisors = vertex_binding_divisors.data(),
    };
    if (!vertex_binding_divisors.empty()) {
        vertex_input_ci.pNext = &input_divisor_ci;
    }
    const bool has_tess_stages = (*spv_modules)[1] || (*spv_modules)[2];
    auto input_assembly_topology = MaxwellToVK::PrimitiveTopology(device, key.state.topology);
    if (input_assembly_topology == VK_PRIMITIVE_TOPOLOGY_PATCH_LIST) {
        if (!has_tess_stages) {
            LOG_WARNING(Render_Vulkan, "Patch topology used without tessellation, using points");
            input_assembly_topology = VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
        }
    } else {
        if (has_tess_stages) {
            // The Vulkan spec requires patch list IA topology be used with tessellation
            // shader stages. Forcing it fixes a crash on some drivers. Once per pipeline: budgeted (the first 8, then
            // powers of two) so a game's pipeline loads do not fill the default log.
            static Common::LogBudget patch_budget;
            if (const auto note = patch_budget.Next(); note.log) {
                LOG_WARNING(Render_Vulkan,
                            "Patch topology not used with tessellation, using patch list ({} in this session)",
                            note.total);
            }
            input_assembly_topology = VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;
        }
    }
    const VkPipelineInputAssemblyStateCreateInfo input_assembly_ci{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .topology = input_assembly_topology,
        .primitiveRestartEnable =
        // MoltenVK/Metal always has primitive restart enabled and cannot disable it
        device.IsMoltenVK() ? VK_TRUE :
        (dynamic.primitive_restart_enable != 0 &&
                ((input_assembly_topology != VK_PRIMITIVE_TOPOLOGY_PATCH_LIST &&
                  device.IsTopologyListPrimitiveRestartSupported()) ||
                 SupportsPrimitiveRestart(input_assembly_topology) ||
                 (input_assembly_topology == VK_PRIMITIVE_TOPOLOGY_PATCH_LIST &&
                  device.IsPatchListPrimitiveRestartSupported()))
            ? VK_TRUE
            : VK_FALSE),
    };
    const VkPipelineTessellationStateCreateInfo tessellation_ci{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .patchControlPoints = key.state.patch_control_points_minus_one.Value() + 1,
    };
    std::array<VkViewportSwizzleNV, Maxwell::NumViewports> swizzles;
    std::ranges::transform(key.state.viewport_swizzles, swizzles.begin(), UnpackViewportSwizzle);
    VkPipelineViewportSwizzleStateCreateInfoNV swizzle_ci{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_SWIZZLE_STATE_CREATE_INFO_NV,
        .pNext = nullptr,
        .flags = 0,
        .viewportCount = Maxwell::NumViewports,
        .pViewportSwizzles = swizzles.data(),
    };
    VkPipelineViewportDepthClipControlCreateInfoEXT ndc_info{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_DEPTH_CLIP_CONTROL_CREATE_INFO_EXT,
        .pNext = nullptr,
        .negativeOneToOne = key.state.ndc_minus_one_to_one.Value() != 0 ? VK_TRUE : VK_FALSE,
    };
    const u32 num_viewports = std::min<u32>(device.GetMaxViewports(), Maxwell::NumViewports);
    VkPipelineViewportStateCreateInfo viewport_ci{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .viewportCount = num_viewports,
        .pViewports = nullptr,
        .scissorCount = num_viewports,
        .pScissors = nullptr,
    };
    if (device.IsNvViewportSwizzleSupported()) {
        swizzle_ci.pNext = std::exchange(viewport_ci.pNext, &swizzle_ci);
    }
    if (device.IsExtDepthClipControlSupported()) {
        ndc_info.pNext = std::exchange(viewport_ci.pNext, &ndc_info);
    }
    VkPipelineRasterizationStateCreateInfo rasterization_ci{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .depthClampEnable =
        static_cast<VkBool32>(dynamic.depth_clamp_disabled == 0 ? VK_TRUE : VK_FALSE),
        .rasterizerDiscardEnable =
        static_cast<VkBool32>(dynamic.rasterize_enable == 0 ? VK_TRUE : VK_FALSE),
        .polygonMode =
        MaxwellToVK::PolygonMode(FixedPipelineState::UnpackPolygonMode(key.state.polygon_mode)),
        .cullMode = static_cast<VkCullModeFlags>(
            dynamic.cull_enable ? MaxwellToVK::CullFace(dynamic.CullFace()) : VK_CULL_MODE_NONE),
        .frontFace = MaxwellToVK::FrontFace(dynamic.FrontFace()),
        .depthBiasEnable = (dynamic.depth_bias_enable != 0 ? VK_TRUE : VK_FALSE),
        .depthBiasConstantFactor = 0.0f,
        .depthBiasClamp = 0.0f,
        .depthBiasSlopeFactor = 0.0f,
        .lineWidth = 1.0f,
        // TODO(alekpop): Transfer from regs
    };
    const bool smooth_lines_supported =
        device.IsExtLineRasterizationSupported() && device.SupportsSmoothLines();
    const bool stippled_lines_supported =
        device.IsExtLineRasterizationSupported() && device.SupportsStippledRectangularLines();
    VkPipelineRasterizationLineStateCreateInfoEXT line_state{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_LINE_STATE_CREATE_INFO_EXT,
        .pNext = nullptr,
        .lineRasterizationMode = key.state.smooth_lines != 0 && smooth_lines_supported
                                     ? VK_LINE_RASTERIZATION_MODE_RECTANGULAR_SMOOTH_EXT
                                     : VK_LINE_RASTERIZATION_MODE_RECTANGULAR_EXT,
        .stippledLineEnable =
            (dynamic.line_stipple_enable && stippled_lines_supported) ? VK_TRUE : VK_FALSE,
        .lineStippleFactor = key.state.line_stipple_factor,
        .lineStipplePattern = static_cast<uint16_t>(key.state.line_stipple_pattern),
    };
    VkPipelineRasterizationConservativeStateCreateInfoEXT conservative_raster{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_CONSERVATIVE_STATE_CREATE_INFO_EXT,
        .pNext = nullptr,
        .flags = 0,
        .conservativeRasterizationMode = key.state.conservative_raster_enable != 0
                                             ? VK_CONSERVATIVE_RASTERIZATION_MODE_OVERESTIMATE_EXT
                                             : VK_CONSERVATIVE_RASTERIZATION_MODE_DISABLED_EXT,
        .extraPrimitiveOverestimationSize = 0.0f,
    };
    const bool supports_provoking_first_mode = device.SupportsProvokingVertexFirstMode();
    const bool supports_provoking_last_mode = device.SupportsProvokingVertexLastMode();
    const bool requested_provoking_last_mode = key.state.provoking_vertex_last != 0;
    const VkProvokingVertexModeEXT provoking_vertex_mode =
        requested_provoking_last_mode
            ? (supports_provoking_last_mode ? VK_PROVOKING_VERTEX_MODE_LAST_VERTEX_EXT
                                            : VK_PROVOKING_VERTEX_MODE_FIRST_VERTEX_EXT)
            : (supports_provoking_first_mode ? VK_PROVOKING_VERTEX_MODE_FIRST_VERTEX_EXT
                                             : VK_PROVOKING_VERTEX_MODE_LAST_VERTEX_EXT);
    VkPipelineRasterizationProvokingVertexStateCreateInfoEXT provoking_vertex{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_PROVOKING_VERTEX_STATE_CREATE_INFO_EXT,
        .pNext = nullptr,
        .provokingVertexMode = provoking_vertex_mode,
    };

    if (IsLine(input_assembly_topology) && device.IsExtLineRasterizationSupported()) {
        line_state.pNext = std::exchange(rasterization_ci.pNext, &line_state);
    }
    if (device.IsExtConservativeRasterizationSupported()) {
        conservative_raster.pNext = std::exchange(rasterization_ci.pNext, &conservative_raster);
    }
    if (device.IsExtProvokingVertexSupported()) {
        provoking_vertex.pNext = std::exchange(rasterization_ci.pNext, &provoking_vertex);
    }

    const bool supports_alpha_output = fragment_has_color0_output;
    const bool alpha_to_one_supported = device.SupportsAlphaToOne();
    const VkPipelineMultisampleStateCreateInfo multisample_ci{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .rasterizationSamples = MaxwellToVK::MsaaMode(key.state.msaa_mode),
        .sampleShadingEnable = Settings::values.sample_shading.GetValue() > 0 ? VK_TRUE : VK_FALSE,
        .minSampleShading = f32(Settings::values.sample_shading.GetValue()) / 100.0f,
        .pSampleMask = nullptr,
        .alphaToCoverageEnable =
            supports_alpha_output && key.state.alpha_to_coverage_enabled != 0 ? VK_TRUE : VK_FALSE,
        .alphaToOneEnable = supports_alpha_output && alpha_to_one_supported &&
                           key.state.alpha_to_one_enabled != 0 ? VK_TRUE : VK_FALSE,
    };
    const VkPipelineDepthStencilStateCreateInfo depth_stencil_ci{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .depthTestEnable = dynamic.depth_test_enable,
        .depthWriteEnable = dynamic.depth_write_enable,
        .depthCompareOp = dynamic.depth_test_enable
                              ? MaxwellToVK::ComparisonOp(dynamic.DepthTestFunc())
                              : VK_COMPARE_OP_ALWAYS,
        .depthBoundsTestEnable = dynamic.depth_bounds_enable && device.IsDepthBoundsSupported(),
        .stencilTestEnable = dynamic.stencil_enable,
        .front = GetStencilFaceState(dynamic.front),
        .back = GetStencilFaceState(dynamic.back),
        // VK_DYNAMIC_STATE_DEPTH_BOUNDS is always set: the bounds come from the dynamic state (the key held them truncated
        // to integers, unused).
        .minDepthBounds = 0.0f,
        .maxDepthBounds = 1.0f,
    };
    if (dynamic.depth_bounds_enable && !device.IsDepthBoundsSupported()) {
        LOG_WARNING(Render_Vulkan, "Depth bounds is enabled but not supported");
    }
    static_vector<VkPipelineColorBlendAttachmentState, Maxwell::NumRenderTargets> cb_attachments;
    const size_t num_attachments{NumAttachments(key.state)};
    for (size_t index = 0; index < num_attachments; ++index) {
        static constexpr std::array mask_table{
            VK_COLOR_COMPONENT_R_BIT,
            VK_COLOR_COMPONENT_G_BIT,
            VK_COLOR_COMPONENT_B_BIT,
            VK_COLOR_COMPONENT_A_BIT,
        };
        const auto& blend{key.state.attachments[index]};
        const std::array mask{blend.Mask()};
        VkColorComponentFlags write_mask{};
        for (size_t i = 0; i < mask_table.size(); ++i) {
            write_mask |= mask[i] ? mask_table[i] : 0;
        }
        if (((WrittenColorTargets() >> index) & 1) == 0) {
            write_mask = 0;
        }
        cb_attachments.push_back({
            .blendEnable = blend.enable != 0,
            .srcColorBlendFactor = MaxwellToVK::BlendFactor(blend.SourceRGBFactor()),
            .dstColorBlendFactor = MaxwellToVK::BlendFactor(blend.DestRGBFactor()),
            .colorBlendOp = MaxwellToVK::BlendEquation(blend.EquationRGB()),
            .srcAlphaBlendFactor = MaxwellToVK::BlendFactor(blend.SourceAlphaFactor()),
            .dstAlphaBlendFactor = MaxwellToVK::BlendFactor(blend.DestAlphaFactor()),
            .alphaBlendOp = MaxwellToVK::BlendEquation(blend.EquationAlpha()),
            .colorWriteMask = write_mask,
        });
    }
    const VkPipelineColorBlendStateCreateInfo color_blend_ci{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .logicOpEnable = dynamic.logic_op_enable != 0,
        .logicOp = static_cast<VkLogicOp>(dynamic.logic_op.Value()),
        .attachmentCount = static_cast<u32>(cb_attachments.size()),
        .pAttachments = cb_attachments.data(),
        .blendConstants = {}
    };
    static_vector<VkDynamicState, 34> dynamic_states{
        VK_DYNAMIC_STATE_VIEWPORT,           VK_DYNAMIC_STATE_SCISSOR,
        VK_DYNAMIC_STATE_DEPTH_BIAS,         VK_DYNAMIC_STATE_BLEND_CONSTANTS,
        VK_DYNAMIC_STATE_DEPTH_BOUNDS,       VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK,
        VK_DYNAMIC_STATE_STENCIL_WRITE_MASK, VK_DYNAMIC_STATE_STENCIL_REFERENCE,
        VK_DYNAMIC_STATE_LINE_WIDTH,
    };
    if (key.state.extended_dynamic_state) {
        static constexpr std::array extended{
            VK_DYNAMIC_STATE_CULL_MODE_EXT,
            VK_DYNAMIC_STATE_FRONT_FACE_EXT,
            VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE_EXT,
            VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE_EXT,
            VK_DYNAMIC_STATE_DEPTH_COMPARE_OP_EXT,
            VK_DYNAMIC_STATE_DEPTH_BOUNDS_TEST_ENABLE_EXT,
            VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE_EXT,
            VK_DYNAMIC_STATE_STENCIL_OP_EXT,
            VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY_EXT,
        };
        dynamic_states.insert(dynamic_states.end(), extended.begin(), extended.end());

        // VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE_EXT
        if (!key.state.dynamic_vertex_input) {
            dynamic_states.push_back(VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE_EXT);
        }
    }

    // VK_DYNAMIC_STATE_VERTEX_INPUT_EXT
    if (key.state.dynamic_vertex_input) {
        dynamic_states.push_back(VK_DYNAMIC_STATE_VERTEX_INPUT_EXT);
    }

    // EDS2 - Core (3 states)
    if (key.state.extended_dynamic_state_2) {
        static constexpr std::array extended2{
            VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE_EXT,
            VK_DYNAMIC_STATE_PRIMITIVE_RESTART_ENABLE_EXT,
            VK_DYNAMIC_STATE_RASTERIZER_DISCARD_ENABLE_EXT,
        };
        dynamic_states.insert(dynamic_states.end(), extended2.begin(), extended2.end());
    }

    // EDS2 - LogicOp (granular)
    if (key.state.extended_dynamic_state_2_logic_op) {
        dynamic_states.push_back(VK_DYNAMIC_STATE_LOGIC_OP_EXT);
    }

    // EDS3 - Blending (composite: 3 states)
    if (key.state.extended_dynamic_state_3_blend) {
        static constexpr std::array extended3{
            VK_DYNAMIC_STATE_COLOR_BLEND_ENABLE_EXT,
            VK_DYNAMIC_STATE_COLOR_BLEND_EQUATION_EXT,
            VK_DYNAMIC_STATE_COLOR_WRITE_MASK_EXT,
        };
        dynamic_states.insert(dynamic_states.end(), extended3.begin(), extended3.end());
    }

    // VK_EXT_color_write_enable fallback for fully on/off render targets when EDS3 blending is not available.
    if (!key.state.extended_dynamic_state_3_blend && key.state.color_write_enable_dynamic) {
        dynamic_states.push_back(VK_DYNAMIC_STATE_COLOR_WRITE_ENABLE_EXT);
    }

    // EDS3 - Enables (composite: per-feature)
    if (key.state.extended_dynamic_state_3_enables) {
        if (device.SupportsDynamicState3DepthClampEnable()) {
            dynamic_states.push_back(VK_DYNAMIC_STATE_DEPTH_CLAMP_ENABLE_EXT);
        }
        if (device.SupportsDynamicState3LogicOpEnable()) {
            dynamic_states.push_back(VK_DYNAMIC_STATE_LOGIC_OP_ENABLE_EXT);
        }
        if (device.SupportsDynamicState3LineRasterizationMode()) {
            dynamic_states.push_back(VK_DYNAMIC_STATE_LINE_RASTERIZATION_MODE_EXT);
        }
        if (device.SupportsDynamicState3ConservativeRasterizationMode()) {
            dynamic_states.push_back(VK_DYNAMIC_STATE_CONSERVATIVE_RASTERIZATION_MODE_EXT);
        }
        if (device.SupportsDynamicState3LineStippleEnable()) {
            dynamic_states.push_back(VK_DYNAMIC_STATE_LINE_STIPPLE_ENABLE_EXT);
        }
        if (device.SupportsDynamicState3AlphaToCoverageEnable()) {
            dynamic_states.push_back(VK_DYNAMIC_STATE_ALPHA_TO_COVERAGE_ENABLE_EXT);
        }
        if (device.SupportsDynamicState3AlphaToOneEnable()) {
            dynamic_states.push_back(VK_DYNAMIC_STATE_ALPHA_TO_ONE_ENABLE_EXT);
        }
    }

    if (is_mesh_pipeline) {
        // Vertex input and input assembly states do not exist in a mesh pipeline, nor may they be dynamic.
        const auto removed{std::remove_if(dynamic_states.begin(), dynamic_states.end(), [](VkDynamicState state) {
            return state == VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY_EXT ||
                   state == VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE_EXT ||
                   state == VK_DYNAMIC_STATE_VERTEX_INPUT_EXT ||
                   state == VK_DYNAMIC_STATE_PRIMITIVE_RESTART_ENABLE_EXT ||
                   state == VK_DYNAMIC_STATE_PATCH_CONTROL_POINTS_EXT;
        })};
        dynamic_states.erase(removed, dynamic_states.end());
    }
    const VkPipelineDynamicStateCreateInfo dynamic_state_ci{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .dynamicStateCount = static_cast<u32>(dynamic_states.size()),
        .pDynamicStates = dynamic_states.data(),
    };
    [[maybe_unused]] const VkPipelineShaderStageRequiredSubgroupSizeCreateInfoEXT subgroup_size_ci{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO_EXT,
        .pNext = nullptr,
        .requiredSubgroupSize = GuestWarpSize,
    };
    static_vector<VkPipelineShaderStageCreateInfo, 5> shader_stages;
    const size_t max_spv_stage =
        (occl_flag_module != VK_NULL_HANDLE) ? (Maxwell::MaxShaderStage - 1) : Maxwell::MaxShaderStage;
    for (size_t stage = 0; stage < max_spv_stage; ++stage) {
        if (!(*spv_modules)[stage]) {
            continue;
        }
        [[maybe_unused]] auto& stage_ci =
            shader_stages.emplace_back(VkPipelineShaderStageCreateInfo{
                .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .stage = StageFlag(stage_infos[stage], stage),
                .module = *(*spv_modules)[stage],
                .pName = "main",
                .pSpecializationInfo = nullptr,
            });
    }
    if (occl_flag_module != VK_NULL_HANDLE) {
        shader_stages.emplace_back(VkPipelineShaderStageCreateInfo{
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
            .module = occl_flag_module,
            .pName = "main",
            .pSpecializationInfo = nullptr,
        });
    }
    VkPipelineCreateFlags flags{};
    if (device.IsKhrPipelineExecutablePropertiesEnabled() && Settings::values.renderer_debug.GetValue()) {
        flags |= VK_PIPELINE_CREATE_CAPTURE_STATISTICS_BIT_KHR;
    }
    if (uses_descriptor_buffer) {
        flags |= VK_PIPELINE_CREATE_DESCRIPTOR_BUFFER_BIT_EXT;
    }

    pipeline = device.GetLogical().CreateGraphicsPipeline({
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .pNext = nullptr,
        .flags = flags,
        .stageCount = static_cast<u32>(shader_stages.size()),
        .pStages = shader_stages.data(),
        .pVertexInputState = is_mesh_pipeline ? nullptr : &vertex_input_ci,
        .pInputAssemblyState = is_mesh_pipeline ? nullptr : &input_assembly_ci,
        .pTessellationState = is_mesh_pipeline ? nullptr : &tessellation_ci,
        .pViewportState = &viewport_ci,
        .pRasterizationState = &rasterization_ci,
        .pMultisampleState = &multisample_ci,
        .pDepthStencilState = &depth_stencil_ci,
        .pColorBlendState = &color_blend_ci,
        .pDynamicState = &dynamic_state_ci,
        .layout = *pipeline_layout,
        .renderPass = render_pass,
        .subpass = 0,
        .basePipelineHandle = nullptr,
        .basePipelineIndex = 0,
    }, *pipeline_cache);

    // Log graphics pipeline creation
    if (GPU::Logging::IsActive()) {
        const std::string pipeline_info = fmt::format(
            "GraphicsPipeline created: stages={}, attachments={}",
            shader_stages.size(),
            color_blend_ci.attachmentCount
        );
        GPU::Logging::GPULogger::GetInstance().LogPipelineStateChange(pipeline_info);
    }
}

void GraphicsPipeline::Validate() {
    size_t num_images{};
    for (const auto& info : stage_infos) {
        num_images += Shader::NumDescriptors(info.texture_buffer_descriptors);
        num_images += Shader::NumDescriptors(info.image_buffer_descriptors);
        num_images += Shader::NumDescriptors(info.texture_descriptors);
        num_images += Shader::NumDescriptors(info.image_descriptors);
    }
    ASSERT(num_images == num_image_elements);
}

} // namespace Vulkan

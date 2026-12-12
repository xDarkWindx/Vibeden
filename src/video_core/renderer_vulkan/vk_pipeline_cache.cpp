// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <bit>
#include <numeric>
#include "common/cityhash.h"
#include "common/fs/fs.h"
#include "common/fs/path_util.h"
#include "common/thread_worker.h"
#include "core/core.h"
#include "shader_recompiler/frontend/ampere/native.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/environment.h"
#include "shader_recompiler/frontend/ir/opcodes.h"
#include "shader_recompiler/frontend/maxwell/control_flow.h"
#include "shader_recompiler/frontend/maxwell/translate_program.h"
#include "shader_recompiler/ir_opt/passes.h"
#include "shader_recompiler/program_header.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/host_shaders/vulkan_occl_flag_frag_spv.h"
#include "video_core/memory_manager.h"
#include "video_core/renderer_vulkan/fixed_pipeline_state.h"
#include "video_core/renderer_vulkan/maxwell_to_vk.h"
#include "video_core/renderer_vulkan/pipeline_helper.h"
#include "video_core/renderer_vulkan/pipeline_statistics.h"
#include "video_core/renderer_vulkan/vk_compute_pipeline.h"
#include "video_core/renderer_vulkan/vk_descriptor_pool.h"
#include "core/policy_registry.h"
#include "video_core/renderer_vulkan/pipeline_cache_owner.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/frame_stats_session.h"
#include "common/log_budget.h"
#include "video_core/back_thread_stats.h"
#include "video_core/draw_shortcuts.h"
#include "video_core/renderer_vulkan/vk_state_tracker.h"
#include "video_core/mesh_stats.h"
#include "video_core/buffer_cache/storage_buffer_size.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "shader_recompiler/translation_revision.h"
#include "video_core/renderer_vulkan/vk_shader_util.h"
#include "video_core/renderer_vulkan/vk_update_descriptor.h"
#include "video_core/shader_cache.h"
#include "video_core/shader_dump_env.h"
#include "video_core/shader_environment.h"
#include "video_core/shader_notify.h"
#include "video_core/pipeline_cache_compaction.h"
#include "video_core/shader_build_stats.h"
#include "video_core/surface.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"
#include "video_core/gpu_logging/gpu_logging.h"
#include "video_core/host_shader_caps.h"

#ifdef __ANDROID__
#include "../../android/app/src/main/jni/android_settings.h"
#endif

// Policy native_table_pointers reaches the translator by value (PipelineCache constructor).
static_assert(static_cast<u8>(Core::Policy::NativeTablePointers::Off) == static_cast<u8>(Shader::NativeTablePointers::Off));
static_assert(static_cast<u8>(Core::Policy::NativeTablePointers::Bind) == static_cast<u8>(Shader::NativeTablePointers::Bind));

// The Vulkan values host_shader_caps.h compares with, written there as numbers so the header stays free of Vulkan.
namespace HostCapsCheck = VideoCommon::HostShaderCaps;
static_assert(HostCapsCheck::DriverAmdProprietary == VK_DRIVER_ID_AMD_PROPRIETARY);
static_assert(HostCapsCheck::DriverAmdOpenSource == VK_DRIVER_ID_AMD_OPEN_SOURCE);
static_assert(HostCapsCheck::DriverMesaRadv == VK_DRIVER_ID_MESA_RADV);
static_assert(HostCapsCheck::DriverNvidiaProprietary == VK_DRIVER_ID_NVIDIA_PROPRIETARY);
static_assert(HostCapsCheck::DriverIntelProprietaryWindows == VK_DRIVER_ID_INTEL_PROPRIETARY_WINDOWS);
static_assert(HostCapsCheck::DriverIntelOpenSourceMesa == VK_DRIVER_ID_INTEL_OPEN_SOURCE_MESA);
static_assert(HostCapsCheck::DriverQualcommProprietary == VK_DRIVER_ID_QUALCOMM_PROPRIETARY);
static_assert(HostCapsCheck::DriverMesaTurnip == VK_DRIVER_ID_MESA_TURNIP);
static_assert(HostCapsCheck::DriverSamsungProprietary == VK_DRIVER_ID_SAMSUNG_PROPRIETARY);
static_assert(HostCapsCheck::VkStageVertex == VK_SHADER_STAGE_VERTEX_BIT);
static_assert(HostCapsCheck::VkStageTessellationControl == VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT);
static_assert(HostCapsCheck::VkStageTessellationEvaluation == VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT);
static_assert(HostCapsCheck::VkStageGeometry == VK_SHADER_STAGE_GEOMETRY_BIT);
static_assert(HostCapsCheck::VkStageFragment == VK_SHADER_STAGE_FRAGMENT_BIT);
static_assert(HostCapsCheck::VkStageCompute == VK_SHADER_STAGE_COMPUTE_BIT);
static_assert(HostCapsCheck::FloatControlsIndependenceAll == VK_SHADER_FLOAT_CONTROLS_INDEPENDENCE_ALL);
static_assert(HostCapsCheck::NvidiaArchPascal == static_cast<u32>(Vulkan::NvidiaArchitecture::Arch_Pascal));
static_assert(HostCapsCheck::QualcommSubgroupMaskFixedVersion == VK_MAKE_VERSION(512, 672, 0));
static_assert(VideoCommon::MeshDraw::VkTaskStage == VK_SHADER_STAGE_TASK_BIT_EXT);
static_assert(VideoCommon::MeshDraw::VkMeshStage == VK_SHADER_STAGE_MESH_BIT_EXT);

namespace Vulkan {

namespace {
using Shader::Backend::SPIRV::EmitSPIRV;
using Shader::Maxwell::ConvertLegacyToGeneric;
using Shader::Maxwell::GenerateGeometryPassthrough;
using Shader::Maxwell::GenerateTessellationPassthrough;
using Shader::Maxwell::MergeDualVertexPrograms;
using Shader::Maxwell::TranslateProgram;
using VideoCommon::ComputeEnvironment;
using VideoCommon::FileEnvironment;
using VideoCommon::GenericEnvironment;
using VideoCommon::GraphicsEnvironment;

// The pipeline cache version: this backend's base plus the record revision both shader caches share
// (shader_recompiler/translation_revision.h, where the rule and the history of the bumps are). A change of what a
// record means bumps RECORD_REVISION; a change of only what is computed from a record bumps TRANSLATION_REVISION, which
// does not drop the cache (the load translates every record again). Bump this base only for a change of what a record
// means that only the Vulkan translation sees (as the compute storage buffer limit of inventory 7.9.50, 38 -> 39, and the
// Bump this base only for a change of what a record means that only the Vulkan translation sees (38 -> 39 compute
// storage buffer limit of 7.9.50; 39 -> 40 FixedPipelineState layout of 10.121; 40 -> 41 default_tessellation_levels
// in FixedPipelineState for synthesized passthrough TCS).
constexpr u32 CACHE_VERSION_BASE = 41;
constexpr u32 CACHE_VERSION = CACHE_VERSION_BASE + Shader::RECORD_REVISION;
// R1 (docs/architecture-plan.md 12.6) and the split of the record revision (docs/speed-round.md V7.2) kept the number
// the cache had: the caches written before them stay valid.
static_assert(Shader::RECORD_REVISION != 8 || CACHE_VERSION == 47);
constexpr size_t VULKAN_CACHE_FLUSH_PIPELINES = 128;
constexpr size_t VULKAN_CACHE_FLUSH_MIN_SECONDS = 30;
constexpr std::array<char, 8> VULKAN_CACHE_MAGIC_NUMBER{'y', 'u', 'z', 'u', 'v', 'k', 'c', 'h'};

template <typename Container>
auto MakeSpan(Container& container) {
    return std::span(container.data(), container.size());
}

Shader::OutputTopology MaxwellToOutputTopology(Maxwell::PrimitiveTopology topology) {
    switch (topology) {
    case Maxwell::PrimitiveTopology::Points:
        return Shader::OutputTopology::PointList;
    case Maxwell::PrimitiveTopology::LineStrip:
        return Shader::OutputTopology::LineStrip;
    default:
        return Shader::OutputTopology::TriangleStrip;
    }
}

Shader::CompareFunction MaxwellToCompareFunction(Maxwell::ComparisonOp comparison) {
    switch (comparison) {
    case Maxwell::ComparisonOp::Never_D3D:
    case Maxwell::ComparisonOp::Never_GL:
        return Shader::CompareFunction::Never;
    case Maxwell::ComparisonOp::Less_D3D:
    case Maxwell::ComparisonOp::Less_GL:
        return Shader::CompareFunction::Less;
    case Maxwell::ComparisonOp::Equal_D3D:
    case Maxwell::ComparisonOp::Equal_GL:
        return Shader::CompareFunction::Equal;
    case Maxwell::ComparisonOp::LessEqual_D3D:
    case Maxwell::ComparisonOp::LessEqual_GL:
        return Shader::CompareFunction::LessThanEqual;
    case Maxwell::ComparisonOp::Greater_D3D:
    case Maxwell::ComparisonOp::Greater_GL:
        return Shader::CompareFunction::Greater;
    case Maxwell::ComparisonOp::NotEqual_D3D:
    case Maxwell::ComparisonOp::NotEqual_GL:
        return Shader::CompareFunction::NotEqual;
    case Maxwell::ComparisonOp::GreaterEqual_D3D:
    case Maxwell::ComparisonOp::GreaterEqual_GL:
        return Shader::CompareFunction::GreaterThanEqual;
    case Maxwell::ComparisonOp::Always_D3D:
    case Maxwell::ComparisonOp::Always_GL:
        return Shader::CompareFunction::Always;
    }
    UNIMPLEMENTED_MSG("Unimplemented comparison op={}", comparison);
    return {};
}

Shader::AttributeType CastAttributeType(const FixedPipelineState::VertexAttribute& attr) {
    if (attr.enabled == 0) {
        return Shader::AttributeType::Disabled;
    }
    switch (attr.Type()) {
    case Maxwell::VertexAttribute::Type::UnusedEnumDoNotUseBecauseItWillGoAway:
        ASSERT_MSG(false, "Invalid vertex attribute type!");
        return Shader::AttributeType::Disabled;
    case Maxwell::VertexAttribute::Type::SNorm:
    case Maxwell::VertexAttribute::Type::UNorm:
    case Maxwell::VertexAttribute::Type::Float:
        return Shader::AttributeType::Float;
    case Maxwell::VertexAttribute::Type::SInt:
        return Shader::AttributeType::SignedInt;
    case Maxwell::VertexAttribute::Type::UInt:
        return Shader::AttributeType::UnsignedInt;
    case Maxwell::VertexAttribute::Type::UScaled:
        return Shader::AttributeType::UnsignedScaled;
    case Maxwell::VertexAttribute::Type::SScaled:
        return Shader::AttributeType::SignedScaled;
    }
    return Shader::AttributeType::Float;
}

Shader::AttributeType AttributeType(const FixedPipelineState& state, size_t index) {
    switch (state.DynamicAttributeType(index)) {
    case 0:
        return Shader::AttributeType::Disabled;
    case 1:
        return Shader::AttributeType::Float;
    case 2:
        return Shader::AttributeType::SignedInt;
    case 3:
        return Shader::AttributeType::UnsignedInt;
    }
    return Shader::AttributeType::Disabled;
}

Shader::RuntimeInfo MakeRuntimeInfo(std::span<const Shader::IR::Program> programs,
                                    const GraphicsPipelineCacheKey& key,
                                    const Shader::IR::Program& program,
                                    const Shader::IR::Program* previous_program,
                                    const Vulkan::Device& device) {
    Shader::RuntimeInfo info;
    if (previous_program) {
        info.previous_stage_stores = previous_program->info.stores;
        info.previous_stage_legacy_stores_mapping = previous_program->info.legacy_stores_mapping;
        if (previous_program->is_geometry_passthrough) {
            info.previous_stage_stores.mask |= previous_program->info.passthrough.mask;
        }
    } else {
        info.previous_stage_stores.mask.set();
    }
    const Shader::Stage stage{program.stage};
    const bool has_geometry{key.unique_hashes[4] != 0 && !programs[4].is_geometry_passthrough};
    const bool gl_ndc{key.state.ndc_minus_one_to_one != 0};
    const float point_size{std::bit_cast<float>(key.state.point_size)};
    switch (stage) {
    case Shader::Stage::VertexB:
        if (!has_geometry) {
            if (key.state.topology == Maxwell::PrimitiveTopology::Points) {
                info.fixed_state_point_size = point_size;
            }
            if (key.state.xfb_enabled) {
                if (device.IsExtTransformFeedbackSupported()) {
                    auto [varyings, count] =
                        VideoCommon::MakeTransformFeedbackVaryings(key.state.xfb_state);
                    info.xfb_varyings = varyings;
                    info.xfb_count = count;
                } else {
                    LOG_WARNING(Render_Vulkan, "XFB requested in pipeline key but device lacks VK_EXT_transform_feedback; ignoring XFB decorations");
                }
            }
            info.convert_depth_mode = gl_ndc;
        }
        if (key.state.dynamic_vertex_input) {
            for (size_t index = 0; index < Maxwell::NumVertexAttributes; ++index) {
                info.generic_input_types[index] = AttributeType(key.state, index);
            }
        } else {
            std::ranges::transform(key.state.attributes, info.generic_input_types.begin(),
                                   &CastAttributeType);
        }
        break;
    case Shader::Stage::TessellationEval:
        info.tess_clockwise = key.state.tessellation_clockwise != 0;
        info.tess_primitive = [&key] {
            const u32 raw{key.state.tessellation_primitive.Value()};
            switch (static_cast<Maxwell::Tessellation::DomainType>(raw)) {
            case Maxwell::Tessellation::DomainType::Isolines:
                return Shader::TessPrimitive::Isolines;
            case Maxwell::Tessellation::DomainType::Triangles:
                return Shader::TessPrimitive::Triangles;
            case Maxwell::Tessellation::DomainType::Quads:
                return Shader::TessPrimitive::Quads;
            }
            ASSERT(false);
            return Shader::TessPrimitive::Triangles;
        }();
        info.tess_spacing = [&] {
            const u32 raw{key.state.tessellation_spacing};
            switch (static_cast<Maxwell::Tessellation::Spacing>(raw)) {
            case Maxwell::Tessellation::Spacing::Integer:
                return Shader::TessSpacing::Equal;
            case Maxwell::Tessellation::Spacing::FractionalOdd:
                return Shader::TessSpacing::FractionalOdd;
            case Maxwell::Tessellation::Spacing::FractionalEven:
                return Shader::TessSpacing::FractionalEven;
            }
            ASSERT(false);
            return Shader::TessSpacing::Equal;
        }();
        break;
    case Shader::Stage::Geometry:
        if (program.output_topology == Shader::OutputTopology::PointList) {
            info.fixed_state_point_size = point_size;
        }
        if (key.state.xfb_enabled != 0) {
            if (device.IsExtTransformFeedbackSupported()) {
                auto [varyings, count] =
                    VideoCommon::MakeTransformFeedbackVaryings(key.state.xfb_state);
                info.xfb_varyings = varyings;
                info.xfb_count = count;
            } else {
                LOG_WARNING(Render_Vulkan, "XFB requested in pipeline key but device lacks VK_EXT_transform_feedback; ignoring XFB decorations");
            }
        }
        info.convert_depth_mode = gl_ndc;
        break;
    case Shader::Stage::Task:
        info.mesh_max_task_launch = device.MeshLimits().max_mesh_workgroup_count;
        break;
    case Shader::Stage::Mesh: {
        // B4 (docs/native-shader-gaps.md S15.44 P1 and S15.48): what the fragment program of this pipeline reads
        // decides which mesh outputs exist; without a fragment program, only what the rasterizer consumes.
        constexpr size_t fragment_index{static_cast<size_t>(Maxwell::ShaderType::Pixel)};
        if (key.unique_hashes[fragment_index] != 0) {
            info.mesh_consumer_loads = programs[fragment_index].info.loads;
        }
        info.fixed_state_point_size = point_size;
        info.convert_depth_mode = gl_ndc;
        break;
    }
    case Shader::Stage::Fragment: {
        if (previous_program && previous_program->stage == Shader::Stage::Mesh) {
            // S15.44 5c: the generics the mesh program writes per primitive (it declares only the ones read here).
            for (const u32 line : previous_program->mesh.primitive_lines) {
                const auto attribute{static_cast<Shader::IR::Attribute>(line)};
                if (Shader::IR::IsGeneric(attribute)) {
                    info.per_primitive_generics.set(Shader::IR::GenericAttributeIndex(attribute));
                }
            }
        }
        info.alpha_test_func = MaxwellToCompareFunction(
            key.state.UnpackComparisonOp(key.state.alpha_test_func.Value()));
        info.alpha_test_reference = std::bit_cast<float>(key.state.alpha_test_ref);

        info.dual_source_blend = key.state.attachment0_dual_source_blend != 0;

        if (device.IsMoltenVK()) {
            for (size_t i = 0; i < 8; ++i) {
                const auto format = static_cast<Tegra::RenderTargetFormat>(key.state.color_formats[i]);
                const auto pixel_format = VideoCore::Surface::PixelFormatFromRenderTargetFormat(format);
                if (VideoCore::Surface::IsPixelFormatInteger(pixel_format)) {
                    if (VideoCore::Surface::IsPixelFormatSignedInteger(pixel_format)) {
                        info.color_output_types[i] = Shader::AttributeType::SignedInt;
                    } else {
                        info.color_output_types[i] = Shader::AttributeType::UnsignedInt;
                    }
                } else {
                    info.color_output_types[i] = Shader::AttributeType::Float;
                }
            }
        }
        break;
    }
    default:
        break;
    }
    switch (key.state.topology) {
    case Maxwell::PrimitiveTopology::Points:
        info.input_topology = Shader::InputTopology::Points;
        break;
    case Maxwell::PrimitiveTopology::Lines:
    case Maxwell::PrimitiveTopology::LineLoop:
    case Maxwell::PrimitiveTopology::LineStrip:
        info.input_topology = Shader::InputTopology::Lines;
        break;
    case Maxwell::PrimitiveTopology::Triangles:
    case Maxwell::PrimitiveTopology::TriangleStrip:
    case Maxwell::PrimitiveTopology::TriangleFan:
    case Maxwell::PrimitiveTopology::Quads:
    case Maxwell::PrimitiveTopology::QuadStrip:
    case Maxwell::PrimitiveTopology::Polygon:
    case Maxwell::PrimitiveTopology::Patches:
        info.input_topology = Shader::InputTopology::Triangles;
        break;
    case Maxwell::PrimitiveTopology::LinesAdjacency:
    case Maxwell::PrimitiveTopology::LineStripAdjacency:
        info.input_topology = Shader::InputTopology::LinesAdjacency;
        break;
    case Maxwell::PrimitiveTopology::TrianglesAdjacency:
    case Maxwell::PrimitiveTopology::TriangleStripAdjacency:
        info.input_topology = Shader::InputTopology::TrianglesAdjacency;
        break;
    }
    info.force_early_z = key.state.early_z != 0;
    info.y_negate = key.state.y_negate != 0;
    return info;
}

size_t GetTotalPipelineWorkers() {
    const size_t max_core_threads =
        std::max<size_t>(static_cast<size_t>(std::thread::hardware_concurrency()), 2ULL) - 1ULL;
#ifdef __ANDROID__
    const int configured = AndroidSettings::values.pipeline_worker_count.GetValue();
    const int clamped = std::clamp(configured, 2, 8);
    const size_t desired = static_cast<size_t>(clamped);
    if (desired == 0) {
        return 1ULL;
    }
    return std::min(max_core_threads, desired);
#else
    return max_core_threads;
#endif
}

// How long the GPU thread waits for a native graphics pipeline it just queued for translation
// before skipping the draw.
constexpr std::chrono::microseconds TRANSLATION_WAIT_BUDGET{3000};

// Translation threads also run the driver compile of what they translate. They get half of the
// pipeline workers' count, so they cannot hold up the driver compiles queued on those (compute
// pipelines wait for theirs).
size_t GetTotalTranslationWorkers() {
    return std::max<size_t>(1, GetTotalPipelineWorkers() / 2);
}

} // Anonymous namespace

size_t ComputePipelineCacheKey::Hash() const noexcept {
    const u64 hash = Common::CityHash64(reinterpret_cast<const char*>(this), sizeof *this);
    return static_cast<size_t>(hash);
}

bool ComputePipelineCacheKey::operator==(const ComputePipelineCacheKey& rhs) const noexcept {
    return std::memcmp(&rhs, this, sizeof *this) == 0;
}

size_t GraphicsPipelineCacheKey::Hash() const noexcept {
    const u64 hash = Common::CityHash64(reinterpret_cast<const char*>(this), Size());
    return static_cast<size_t>(hash);
}

bool GraphicsPipelineCacheKey::operator==(const GraphicsPipelineCacheKey& rhs) const noexcept {
    return std::memcmp(&rhs, this, Size()) == 0;
}

PipelineCache::PipelineCache(Tegra::MaxwellDeviceMemoryManager& device_memory_,
                             const Device& device_, Scheduler& scheduler_,
                             DescriptorPool& descriptor_pool_,
                             GuestDescriptorQueue& guest_descriptor_queue_,
                             DescriptorBufferRing& descriptor_buffer_ring_,
                             RenderPassCache& render_pass_cache_, BufferCache& buffer_cache_,
                             TextureCache& texture_cache_, VideoCore::ShaderNotify& shader_notify_)
    : VideoCommon::ShaderCache{device_memory_}, device{device_}, scheduler{scheduler_},
      descriptor_pool{descriptor_pool_}, guest_descriptor_queue{guest_descriptor_queue_},
      descriptor_buffer_ring{descriptor_buffer_ring_},
      render_pass_cache{render_pass_cache_}, buffer_cache{buffer_cache_},
      texture_cache{texture_cache_}, shader_notify{shader_notify_},
      use_asynchronous_shaders{!Core::Policy::Session().capture_compat &&
                               Settings::values.use_asynchronous_shaders.GetValue()},
      // docs/speed-round.md V3.1 item 4 (policy vk_pipeline_cache; our port of Frizti/Fritchii 70b39fe1): "app" keeps
      // what this line was before (the setting alone); "auto" on the NVIDIA and AMD proprietary drivers leaves the cache of
      // built pipelines to the driver: no VkPipelineCache is created, loaded or saved.
      use_vulkan_pipeline_cache{
          !Core::Policy::Session().capture_compat &&
          PipelineCacheOwner::Decide(PipelineCacheOwner::FromPolicy(Core::Policy::Session().vk_pipeline_cache),
                                     static_cast<u32>(device_.GetDriverID()),
                                     Settings::values.use_vulkan_driver_pipeline_cache.GetValue())
              .app_cache},
      // Translation threads compile in parallel with the pipeline workers: not on drivers that
      // break with parallel compiles.
      use_async_translation{use_asynchronous_shaders &&
                            !device.HasBrokenParallelShaderCompiling()},
      translation_wait_budget{TRANSLATION_WAIT_BUDGET},
      num_translation_threads{use_async_translation ? GetTotalTranslationWorkers() : 0},
      workers(device.HasBrokenParallelShaderCompiling() ? 1ULL : GetTotalPipelineWorkers(),
              "VkPipelineBuilder", {}, Common::ThreadPlacement::Background),
      serialization_thread(1, "VkPipelineSerialization", {},
                           Common::ThreadPlacement::Background),
      translation_workers(num_translation_threads, "VkPipelineTranslator", {},
                          Common::ThreadPlacement::Background) {
    // The pure header's driver ids are Vulkan's.
    // Cast: the enum is signed for MSVC, and the build turns C4388/C4389 (signed/unsigned mismatch) into errors.
    static_assert(PipelineCacheOwner::DriverIdAmdProprietary == static_cast<u32>(VK_DRIVER_ID_AMD_PROPRIETARY));
    static_assert(PipelineCacheOwner::DriverIdNvidiaProprietary ==
                  static_cast<u32>(VK_DRIVER_ID_NVIDIA_PROPRIETARY));
    LOG_INFO(Render_Vulkan, "{}",
             PipelineCacheOwner::LogLine(PipelineCacheOwner::FromPolicy(Core::Policy::Session().vk_pipeline_cache),
                                         static_cast<u32>(device.GetDriverID()), device.GetDriverName(),
                                         Settings::values.use_vulkan_driver_pipeline_cache.GetValue()));
    if (use_async_translation) {
        LOG_INFO(Render_Vulkan,
                 "Native graphics pipelines are translated on {} worker threads, wait budget "
                 "{:.1f} ms",
                 num_translation_threads, translation_wait_budget.count() / 1000.0);
    }
    // R3 (docs/architecture-plan.md 12.6): the device facts the shader mapping reads, one getter per field; the
    // mapping itself (driver rules, subgroup stages, policies, descriptor limit fallback) is
    // VideoCommon::HostShaderCaps (host_shader_caps.h), which the hidden case of the dumps runs on the facts of real
    // machines.
    const auto& float_control{device.FloatControlProperties()};
    device_caps = VideoCommon::HostShaderCaps::DeviceCaps{
        .driver_id = static_cast<u32>(device.GetDriverID()),
        .driver_version = device.GetDriverVersion(),
        .is_nvidia = device.IsNvidia(),
        .nvidia_arch = static_cast<u32>(device.GetNvidiaArch()),
        .supported_spirv = device.SupportedSpirvVersion(),
        .descriptor_aliasing = device.IsDescriptorAliasingSupported(),
        .int8 = device.IsInt8Supported(),
        .uniform_and_storage_buffer_8bit = device.IsUniformAndStorageBuffer8BitAccessSupported(),
        .storage_buffer_8bit = device.IsStorageBuffer8BitAccessSupported(),
        .int16 = device.IsShaderInt16Supported(),
        .uniform_and_storage_buffer_16bit = device.IsUniformAndStorageBuffer16BitAccessSupported(),
        .storage_buffer_16bit = device.IsStorageBuffer16BitAccessSupported(),
        .int64 = device.IsShaderInt64Supported(),
        .float64 = device.IsFloat64Supported(),
        .float16 = device.IsFloat16Supported(),
        .float_controls = device.IsKhrShaderFloatControlsSupported(),
        .denorm_behavior_independence = static_cast<u32>(float_control.denormBehaviorIndependence),
        .rounding_mode_independence = static_cast<u32>(float_control.roundingModeIndependence),
        .denorm_preserve_float16 = float_control.shaderDenormPreserveFloat16 != VK_FALSE,
        .denorm_preserve_float32 = float_control.shaderDenormPreserveFloat32 != VK_FALSE,
        .denorm_flush_to_zero_float16 = float_control.shaderDenormFlushToZeroFloat16 != VK_FALSE,
        .denorm_flush_to_zero_float32 = float_control.shaderDenormFlushToZeroFloat32 != VK_FALSE,
        .signed_zero_inf_nan_preserve_float16 = float_control.shaderSignedZeroInfNanPreserveFloat16 != VK_FALSE,
        .signed_zero_inf_nan_preserve_float32 = float_control.shaderSignedZeroInfNanPreserveFloat32 != VK_FALSE,
        .signed_zero_inf_nan_preserve_float64 = float_control.shaderSignedZeroInfNanPreserveFloat64 != VK_FALSE,
        .workgroup_memory_explicit_layout = device.IsKhrWorkgroupMemoryExplicitLayoutSupported(),
        .workgroup_memory_explicit_layout_8bit = device.IsWorkgroupMemoryExplicitLayout8BitAccessSupported(),
        .workgroup_memory_explicit_layout_16bit = device.IsWorkgroupMemoryExplicitLayout16BitAccessSupported(),
        .shader_quad_control = device.IsKhrShaderQuadControlSupported(),
        .subgroup_quad = device.IsSubgroupFeatureSupported(VK_SUBGROUP_FEATURE_QUAD_BIT),
        .subgroup_vote = device.IsSubgroupFeatureSupported(VK_SUBGROUP_FEATURE_VOTE_BIT),
        .subgroup_shuffle_relative = device.IsSubgroupFeatureSupported(VK_SUBGROUP_FEATURE_SHUFFLE_RELATIVE_BIT),
        .subgroup_arithmetic = device.IsSubgroupFeatureSupported(VK_SUBGROUP_FEATURE_ARITHMETIC_BIT),
        .subgroup_supported_stages = static_cast<u32>(device.GetSubgroupSupportedStages()),
        .subgroup_size_control = device.IsExtSubgroupSizeControlSupported(),
        .guest_warp_size_compute = device.IsGuestWarpSizeSupported(VK_SHADER_STAGE_COMPUTE_BIT),
        .max_subgroup_size = device.GetMaxSubgroupSize(),
        .warp_size_potentially_bigger = device.IsWarpSizePotentiallyBiggerThanGuest(),
        .shader_viewport_index_layer = device.IsExtShaderViewportIndexLayerSupported(),
        .nv_viewport_array2 = device.IsNvViewportArray2Supported(),
        .formatless_image_load = device.IsFormatlessImageLoadSupported(),
        .demote_to_helper_invocation = device.IsExtShaderDemoteToHelperInvocationSupported(),
        .shader_atomic_int64 = device.IsExtShaderAtomicInt64Supported(),
        .shared_int64_atomics = device.IsSharedInt64AtomicsSupported(),
        .image_int64_atomics = device.IsExtShaderImageAtomicInt64Supported(),
        .nv_geometry_shader_passthrough = device.IsNvGeometryShaderPassthroughSupported(),
        .depth_clip_control = device.IsExtDepthClipControlSupported(),
        .must_emulate_scaled_formats = device.MustEmulateScaledFormats(),
        .multi_viewport = device.SupportsMultiViewport(),
        .transform_feedback_geometry_streams = device.AreTransformFeedbackGeometryStreamsSupported(),
        .sampled_image_array_nonuniform_indexing = device.IsSampledImageArrayNonUniformIndexingSupported(),
        .storage_image_array_nonuniform_indexing = device.IsStorageImageArrayNonUniformIndexingSupported(),
        .uniform_texel_buffer_array_nonuniform_indexing = device.IsUniformTexelBufferArrayNonUniformIndexingSupported(),
        .storage_texel_buffer_array_nonuniform_indexing = device.IsStorageTexelBufferArrayNonUniformIndexingSupported(),
        .bindless_texture_heap = device.IsBindlessTextureHeapSupported(),
        .conditional_barriers = device.SupportsConditionalBarriers(),
        .null_descriptor = device.HasNullDescriptor(),
        .storage_buffer_alignment = device.GetStorageBufferAlignment(),
        .max_user_clip_distances = device.GetMaxUserClipDistances(),
        .max_per_stage_descriptor_sampled_images = device.GetMaxPerStageDescriptorSampledImages(),
        .max_per_stage_resources = device.GetMaxPerStageResources(),
        .max_descriptor_set_samplers = device.GetMaxDescriptorSetSamplers(),
        .max_descriptor_set_uniform_buffers = device.GetMaxDescriptorSetUniformBuffers(),
        .max_descriptor_set_uniform_buffers_dynamic = device.GetMaxDescriptorSetUniformBuffersDynamic(),
        .max_descriptor_set_storage_buffers = device.GetMaxDescriptorSetStorageBuffers(),
        .max_descriptor_set_storage_buffers_dynamic = device.GetMaxDescriptorSetStorageBuffersDynamic(),
        .max_descriptor_set_sampled_images = device.GetMaxDescriptorSetSampledImages(),
        .max_descriptor_set_storage_images = device.GetMaxDescriptorSetStorageImages(),
        .max_descriptor_set_input_attachments = device.GetMaxDescriptorSetInputAttachments(),
    };
    profile = VideoCommon::HostShaderCaps::ProfileFromCaps(device_caps);
    host_info = VideoCommon::HostShaderCaps::HostFromCaps(
        device_caps, profile,
        VideoCommon::HostShaderCaps::HostPolicies{
            .accept_float_handle_arm = Core::Policy::Session().texture_handle_float_arm_accept,
            // Policy native_table_pointers (inventory 7.9.42 and 7.9.46). The two enums share their values
            // (static_assert at the top of this file).
            .native_table_pointers =
                static_cast<Shader::NativeTablePointers>(Core::Policy::Session().native_table_pointers),
            // Inventory 7.9.46 and 7.9.50: the compute storage buffers the Vulkan buffer cache binds.
            .max_compute_storage_buffers = VideoCommon::NUM_COMPUTE_STORAGE_BUFFERS,
        });
    // Which buffer-backed texture forms the translator accepts depends on these two (native-shader-gaps.md S13.11).
    // S13d (S13.43 item 3): a table counts the records whose read words fit in the size, and an index past it reads the
    // last element.
    LOG_INFO(Render_Vulkan, "[BufferTexture] handles {}, null descriptor {} (array and depth-compare forms {}); a table "
             "whose record index is not the same for the whole draw counts the records whose handle and exclusion words fit "
             "in its size (an element that is not a handle samples a null view, an index past the table reads its last "
             "element) and is refused above {} elements (one-record handles have no cap)",
             host_info.support_buffer_texture_handles ? "supported" : "unsupported",
             host_info.support_null_descriptor ? "present" : "absent",
             // Both are needed: a device with the null descriptor and no handle support accepts neither.
             host_info.support_buffer_texture_handles && host_info.support_null_descriptor ? "accepted"
                                                                                           : "refused",
             host_info.max_buffer_texture_elements);

    if (device.GetMaxVertexInputAttributes() < Maxwell::NumVertexAttributes) {
        LOG_WARNING(Render_Vulkan, "maxVertexInputAttributes is too low: {} < {}",
                    device.GetMaxVertexInputAttributes(), Maxwell::NumVertexAttributes);
    }
    if (device.GetMaxVertexInputBindings() < Maxwell::NumVertexArrays) {
        LOG_WARNING(Render_Vulkan, "maxVertexInputBindings is too low: {} < {}",
                    device.GetMaxVertexInputBindings(), Maxwell::NumVertexArrays);
    }

    LOG_INFO(Render_Vulkan, "DynamicState setting value: {}", u32(Settings::values.dyna_state.GetValue()));

    dynamic_features = {};
    dynamic_features.driver_id = device.GetDriverID();
    dynamic_features.driver_version = device.GetDriverVersion();

    // User granularity enforced in vulkan_device.cpp switch statement:
    //   Level 0: Core Dynamic States only
    //   Level 1: Core + EDS1
    //   Level 2: Core + EDS1 + EDS2 (accumulative)
    //   Level 3: Core + EDS1 + EDS2 + EDS3 (accumulative)
    // Here we only verify if extensions were successfully loaded by the device

    dynamic_features.has_extended_dynamic_state =
        device.IsExtExtendedDynamicStateSupported();

    dynamic_features.has_extended_dynamic_state_2 =
        device.IsExtExtendedDynamicState2Supported();
    dynamic_features.has_extended_dynamic_state_2_logic_op =
        device.IsExtExtendedDynamicState2ExtrasSupported();
    dynamic_features.has_extended_dynamic_state_2_patch_control_points = false;

    dynamic_features.has_extended_dynamic_state_3_blend =
        device.IsExtExtendedDynamicState3BlendingSupported();
    dynamic_features.has_extended_dynamic_state_3_enables =
        device.IsExtExtendedDynamicState3EnablesSupported();
    dynamic_features.has_color_write_enable =
        device.IsExtColorWriteEnableSupported();
    dynamic_features.has_dynamic_state3_depth_clamp_enable =
        dynamic_features.has_extended_dynamic_state_3_enables &&
        device.SupportsDynamicState3DepthClampEnable();
    dynamic_features.has_dynamic_state3_logic_op_enable =
        dynamic_features.has_extended_dynamic_state_3_enables &&
        device.SupportsDynamicState3LogicOpEnable();
    dynamic_features.has_dynamic_state3_line_stipple_enable =
        dynamic_features.has_extended_dynamic_state_3_enables &&
        device.SupportsDynamicState3LineStippleEnable();

    // VIDS: Independent toggle (not affected by dyna_state levels)
    dynamic_features.has_dynamic_vertex_input =
        device.IsExtVertexInputDynamicStateSupported() &&
        Settings::values.vertex_input_dynamic_state.GetValue();

    dynamic_features.has_provoking_vertex = device.IsExtProvokingVertexSupported();
    dynamic_features.has_provoking_vertex_first_mode =
        device.SupportsProvokingVertexFirstMode();
    dynamic_features.has_provoking_vertex_last_mode =
        device.SupportsProvokingVertexLastMode();
    dynamic_features.has_provoking_vertex_tf_preserve =
        device.SupportsTransformFeedbackProvokingVertexPreservation();

    if (device.IsOcclFlagDeviceAddressEnabled()) {
        occl_flag_module = BuildShader(device, VULKAN_OCCL_FLAG_FRAG_SPV);
        if (device.HasDebuggingToolAttached()) {
            occl_flag_module.SetObjectNameEXT("OcclFlag Host Fragment Shader");
        }
    }
}

PipelineCache::~PipelineCache() {
    if (use_vulkan_pipeline_cache && !vulkan_pipeline_cache_filename.empty()) {
        SerializeVulkanPipelineCache(vulkan_pipeline_cache_filename, vulkan_pipeline_cache,
                                     CACHE_VERSION);
    }
}

size_t PipelineCache::StopWorkers() {
    return workers.StopAndJoin() + translation_workers.StopAndJoin() + serialization_thread.StopAndJoin();
}

GraphicsPipeline* PipelineCache::CurrentGraphicsPipeline() {
    if (num_translated.load(std::memory_order_acquire) != 0) {
        AdoptTranslatedGraphicsPipelines();
    }
    // docs/draw-path-plan.md 18.2 item 1: the key is refreshed and looked up only when something it reads may have
    // changed. RefreshStages still runs (it is cheap while Dirty::Shaders is clean) and tells whether the programs moved.
    namespace DrawShortcuts = VideoCommon::DrawShortcuts;
    const std::array<u64, 6> previous_hashes{graphics_key.unique_hashes};
    if (!RefreshStages(graphics_key.unique_hashes)) {
        current_pipeline = nullptr;
        key_reusable = false;
        return nullptr;
    }
    const bool collapse_topology =
        dynamic_features.has_extended_dynamic_state && dynamic_features.has_extended_dynamic_state_2;
    const u32 effective_topology = static_cast<u32>(FixedPipelineState::KeyTopology(
        maxwell3d->draw_manager.draw_state.topology, collapse_topology));
    const DrawShortcuts::PipelineKeyReuse reuse{
        .pipeline_valid = key_reusable && current_pipeline != nullptr,
        .same_channel = key_engine == maxwell3d,
        .registers_clean = !maxwell3d->dirty.flags[Dirty::PipelineKey],
        .shaders_clean = previous_hashes == graphics_key.unique_hashes,
        .topology_same = effective_topology == key_topology &&
                         static_cast<u32>(maxwell3d->engine_state) == key_engine_state,
        .settings_same = Settings::values.use_squashed_iterated_blend == key_squashed_blend,
    };
    const bool full_verify = VideoCommon::BackStats::Probes(
        VideoCommon::BackStatsSelection::Group::Descriptors, VideoCommon::BackStatsSelection::Level::Full);
    // EXP55: with dynamic vertex input, vertex_attrib_format is excluded from Dirty::PipelineKey and only
    // affects graphics_key.state.attribute_types (a single u64). Recompute attribute_types directly on
    // Dirty::VertexInput so unchanged types stay a zero-cost hit and changed types skip full Refresh().
    u64 patched_attr_types = graphics_key.state.attribute_types;
    bool attr_types_changed = false;
    const bool can_fast_patch = reuse.pipeline_valid && reuse.same_channel && reuse.registers_clean &&
                                reuse.topology_same && reuse.settings_same;
    if (can_fast_patch && dynamic_features.has_dynamic_vertex_input &&
        maxwell3d->dirty.flags[Dirty::VertexInput]) {
        static constexpr std::array<u32, 8> kAttrTypeLut{0u, 1u, 1u, 2u, 3u, 1u, 1u, 1u};
        const auto& attrs = maxwell3d->regs.vertex_attrib_format;
        u64 computed = 0;
        for (size_t i = 0; i < Maxwell::NumVertexAttributes; ++i) {
            const u32 mask = attrs[i].constant != 0 ? 0u : 3u;
            const u32 type = kAttrTypeLut[static_cast<size_t>(attrs[i].type.Value())];
            computed |= static_cast<u64>(type & mask) << (i * 2);
        }
        patched_attr_types = computed;
        attr_types_changed = computed != graphics_key.state.attribute_types;
    }
    if (attr_types_changed || !DrawShortcuts::MaySkipPipelineKey(reuse)) {
        // EXP52 + EXP55: when only shader programs and/or dynamic vertex attribute types changed and all
        // other fixed-pipeline state inputs are clean, patch attribute_types in place and look up the
        // transition directly without running FixedPipelineState::Refresh().
        if (!full_verify && can_fast_patch) {
            graphics_key.state.attribute_types = patched_attr_types;
            if (GraphicsPipeline* const next = current_pipeline->Next(graphics_key);
                next != nullptr) {
                current_pipeline = next;
                return BuiltPipeline(current_pipeline);
            }
            return CurrentGraphicsPipelineSlowPath();
        }
        return LookupCurrentKey();
    }
    GraphicsPipeline* const held{current_pipeline};
    if (!full_verify) {
        return BuiltPipeline(held);
    }
    // Self-check: the old path runs as well and its result is the one used. The key it builds is the key the shortcut
    // kept, so a register missing from the table shows as a different pipeline.
    GraphicsPipeline* const old_result{LookupCurrentKey()};
    const bool differed = old_result != BuiltPipeline(held);
    DrawShortcuts::NoteDraw(VideoCommon::BackStats::shared.draw_shortcuts, DrawShortcuts::Item::PipelineKey, differed);
    if (differed) {
        static Common::LogBudget budget{8};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(Render_Vulkan,
                      "[DrawShortcuts] pipeline key: the shortcut kept pipeline {} and the full refresh gave {} (a "
                      "register the key reads is missing from pipeline_key_registers.h, or an input is not compared); "
                      "the full result was used; {} so far",
                      static_cast<const void*>(held), static_cast<const void*>(old_result), note.total);
        }
    }
    return old_result;
}

GraphicsPipeline* PipelineCache::LookupCurrentKey() {
    // What the shortcut compares from now on: cleared before Refresh reads the registers, so a write after it (none on
    // this thread between here and the next draw) would set it again.
    key_reusable = false;
    maxwell3d->dirty.flags[Dirty::PipelineKey] = false;
    const bool collapse_topology =
        dynamic_features.has_extended_dynamic_state && dynamic_features.has_extended_dynamic_state_2;
    key_engine = maxwell3d;
    key_topology = static_cast<u32>(FixedPipelineState::KeyTopology(
        maxwell3d->draw_manager.draw_state.topology, collapse_topology));
    key_engine_state = static_cast<u32>(maxwell3d->engine_state);
    key_squashed_blend = Settings::values.use_squashed_iterated_blend;
    graphics_key.state.Refresh(*maxwell3d, dynamic_features);

    if (current_pipeline) {
        GraphicsPipeline* const next{current_pipeline->Next(graphics_key)};
        if (next) {
            current_pipeline = next;
            key_reusable = true;
            return BuiltPipeline(current_pipeline);
        }
    }
    return CurrentGraphicsPipelineSlowPath();
}

namespace {

int OcclLeanMode() noexcept {
    static const int mode = [] {
        const char* val = std::getenv("EDEN_OCCL_LEAN");
        if (val == nullptr || val[0] == '\0') {
            return 1; // Default ON: verified pixel-less sibling for color-off occlusion draws.
        }
        const int parsed = std::atoi(val);
        LOG_INFO(Render_Vulkan, "[OcclLean] EDEN_OCCL_LEAN={}", parsed);
        return parsed >= 0 && parsed <= 2 ? parsed : 1;
    }();
    return mode;
}

bool OcclFlagRegsAllowed(const Maxwell& regs) noexcept {
    if (regs.anti_alias_alpha_control.alpha_to_coverage != 0 ||
        regs.anti_alias_alpha_control.alpha_to_one != 0) {
        return false;
    }
    if (regs.alpha_test_enabled != 0 &&
        regs.alpha_test_func != Maxwell::ComparisonOp::Always_GL &&
        regs.alpha_test_func != Maxwell::ComparisonOp::Always_D3D) {
        return false;
    }
    return true;
}

bool OcclFlagPrepassRegsOk(const Maxwell& regs) noexcept {
    const bool stencil_writes =
        regs.stencil_enable != 0 &&
        (regs.stencil_front_mask != 0 ||
         (regs.stencil_two_side_enable != 0 && regs.stencil_back_mask != 0));
    const bool not_equal = regs.depth_test_func == Maxwell::ComparisonOp::NotEqual_D3D ||
                           regs.depth_test_func == Maxwell::ComparisonOp::NotEqual_GL;
    return regs.rasterize_enable != 0 && regs.transform_feedback_enabled == 0 &&
           regs.depth_bounds_enable == 0 && !stencil_writes &&
           !(regs.depth_test_enable != 0 && regs.depth_write_enabled != 0 && not_equal);
}

bool IsColorWriteOffForOcclLean(const Maxwell& regs) noexcept {
    if (!OcclFlagRegsAllowed(regs)) {
        return false;
    }
    const auto mask_of = [&regs](u32 idx) noexcept -> u32 {
        return regs.color_mask[regs.color_mask_common ? 0U : idx].raw & 0x1111U;
    };
    const u32 count = (std::min)(static_cast<u32>(regs.rt_control.count),
                                 static_cast<u32>(Maxwell::NumRenderTargets));
    // Check both direct slot indexing and rt_control.Map(slot) so no writable color attachment slips through.
    for (u32 slot = 0; slot < count; ++slot) {
        const u32 mask = mask_of(slot);
        if (mask == 0) {
            continue;
        }
        if (regs.rt[slot].Address() != 0 &&
            regs.rt[slot].format != Tegra::RenderTargetFormat::NONE) {
            return false;
        }
        const u32 mapped = regs.rt_control.Map(slot);
        if (mapped < Maxwell::NumRenderTargets && regs.rt[mapped].Address() != 0 &&
            regs.rt[mapped].format != Tegra::RenderTargetFormat::NONE) {
            return false;
        }
    }
    return true;
}

bool OcclVertexSideMatches(const GraphicsPipeline& full, const GraphicsPipeline& sibling) noexcept {
    if (full.HasDynamicVertexInput() != sibling.HasDynamicVertexInput() ||
        full.UsesDescriptorBuffer() != sibling.UsesDescriptorBuffer() ||
        full.HasTexelBuffers() != sibling.HasTexelBuffers() ||
        full.UsesSplitBody() != sibling.UsesSplitBody() ||
        full.IsMeshPipeline() != sibling.IsMeshPipeline()) {
        return false;
    }
    const auto& full_masks = full.UniformBufferMasks();
    const auto& sib_masks = sibling.UniformBufferMasks();
    const auto& full_sizes = full.UniformBufferSizes();
    const auto& sib_sizes = sibling.UniformBufferSizes();
    const auto& full_infos = full.StageInfos();
    const auto& sib_infos = sibling.StageInfos();
    // Stages 0..3 (vertex, tess control, tess eval, geometry) must match identically.
    for (size_t stage = 0; stage + 1 < full_infos.size(); ++stage) {
        if (full_masks[stage] != sib_masks[stage] || full_sizes[stage] != sib_sizes[stage]) {
            return false;
        }
        const Shader::Info& a = full_infos[stage];
        const Shader::Info& b = sib_infos[stage];
        if (a.constant_buffer_mask != b.constant_buffer_mask ||
            a.storage_buffers_descriptors != b.storage_buffers_descriptors ||
            a.texture_descriptors != b.texture_descriptors ||
            a.image_descriptors != b.image_descriptors ||
            a.texture_buffer_descriptors != b.texture_buffer_descriptors ||
            a.image_buffer_descriptors != b.image_buffer_descriptors ||
            a.index_programs != b.index_programs ||
            a.uses_bindless_texture_heap != b.uses_bindless_texture_heap) {
            return false;
        }
    }
    return true;
}

bool OcclAllStagesMatch(const GraphicsPipeline& full, const GraphicsPipeline& variant) noexcept {
    if (!OcclVertexSideMatches(full, variant)) {
        return false;
    }
    const size_t frag = full.StageInfos().size() - 1;
    if (full.UniformBufferMasks()[frag] != variant.UniformBufferMasks()[frag] ||
        full.UniformBufferSizes()[frag] != variant.UniformBufferSizes()[frag]) {
        return false;
    }
    const Shader::Info& a = full.StageInfos()[frag];
    const Shader::Info& b = variant.StageInfos()[frag];
    return a.constant_buffer_mask == b.constant_buffer_mask &&
           a.storage_buffers_descriptors == b.storage_buffers_descriptors &&
           a.texture_descriptors == b.texture_descriptors &&
           a.image_descriptors == b.image_descriptors &&
           a.texture_buffer_descriptors == b.texture_buffer_descriptors &&
           a.image_buffer_descriptors == b.image_buffer_descriptors &&
           a.index_programs == b.index_programs &&
           a.uses_rescaling_uniform == b.uses_rescaling_uniform &&
           a.uses_render_area == b.uses_render_area &&
           a.uses_bindless_texture_heap == b.uses_bindless_texture_heap;
}

} // namespace

GraphicsPipeline* PipelineCache::FindOrMakeOcclSibling(GraphicsPipeline& full) {
    GraphicsPipelineCacheKey sib_key = full.Key();
    sib_key.unique_hashes[5] = 0;
    if (const auto it = graphics_cache.find(sib_key); it != graphics_cache.end()) {
        return it->second.get();
    }
    // Only translate from current shader_infos while graphics_key matches full's programs.
    if (graphics_key.unique_hashes != full.Key().unique_hashes) {
        return nullptr;
    }
    // Cap sibling translations on E to at most 2 per 16 ms window to avoid hitching.
    const auto now = std::chrono::steady_clock::now();
    if (now - occl_budget_window >= std::chrono::milliseconds(16)) {
        occl_budget_window = now;
        occl_builds_in_window = 0;
    }
    if (occl_builds_in_window >= 2) {
        return nullptr;
    }
    ++occl_builds_in_window;

    std::unique_ptr<GraphicsPipeline> made;
    try {
        GraphicsEnvironments environments;
        GetGraphicsEnvironments(environments, sib_key.unique_hashes);
        main_pools.ReleaseContents();
        // Build Vulkan pipeline asynchronously on workers; never serialize lean siblings to disk cache.
        made = CreateGraphicsPipeline(main_pools, sib_key, environments.Span(), nullptr, true);
    } catch (const std::exception& exception) {
        static Common::LogBudget budget{8};
        if (const auto note = budget.Next(); note.log) {
            LOG_WARNING(Render_Vulkan, "[OcclLean] sibling build failed: {} ({} total)",
                        exception.what(), note.total);
        }
        made.reset();
    }
    if (!made) {
        ++occl_lean_failed;
        full.occl_sibling_state = 2;
        return nullptr;
    }
    ++occl_lean_made;
    GraphicsPipeline* const ptr = made.get();
    graphics_cache.emplace(sib_key, std::move(made));
    return ptr;
}

GraphicsPipeline* PipelineCache::FindOrMakeOcclFlagSibling(GraphicsPipeline& full) {
    if (!occl_flag_module) {
        return nullptr;
    }
    GraphicsPipelineCacheKey sib_key = full.Key();
    sib_key.unique_hashes[5] = 0;
    if (const auto it = occl_flag_cache.find(sib_key); it != occl_flag_cache.end()) {
        return it->second.get();
    }
    // Fast path: reuse full's already-compiled vertex/tess/geom ShaderModules directly with zero
    // shader re-translation (GraphicsPipeline ignores (*spv_modules)[4] when occl_flag_module is set).
    const GraphicsPipeline* const reuse_base =
        full.SpvModules() ? &full : full.occl_sibling;
    if (reuse_base != nullptr && reuse_base->SpvModules()) {
        std::array<const Shader::Info*, Maxwell::MaxShaderStage> infos{};
        const auto& base_modules = *reuse_base->SpvModules();
        const auto& base_infos = reuse_base->StageInfos();
        for (size_t stage = 0; stage + 1 < Maxwell::MaxShaderStage; ++stage) {
            if (base_modules[stage]) {
                infos[stage] = &base_infos[stage];
            }
        }
        std::unique_ptr<GraphicsPipeline> made;
        try {
            made = std::make_unique<GraphicsPipeline>(
                scheduler, buffer_cache, texture_cache, vulkan_pipeline_cache, &shader_notify,
                device, descriptor_pool, guest_descriptor_queue, descriptor_buffer_ring,
                shared_cbuf_arrays, &workers, nullptr, render_pass_cache, sib_key,
                reuse_base->SpvModules(), infos, *occl_flag_module);
        } catch (const std::exception& exception) {
            static Common::LogBudget budget{8};
            if (const auto note = budget.Next(); note.log) {
                LOG_WARNING(Render_Vulkan, "[OcclFlag] fast sibling build failed: {} ({} total)",
                            exception.what(), note.total);
            }
            made.reset();
        }
        if (!made) {
            ++occl_flag_failed;
            full.occl_flag_sibling_state = 2;
            return nullptr;
        }
        ++occl_flag_made;
        GraphicsPipeline* const ptr = made.get();
        occl_flag_cache.emplace(sib_key, std::move(made));
        return ptr;
    }
    if (graphics_key.unique_hashes != full.Key().unique_hashes) {
        return nullptr;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - occl_budget_window >= std::chrono::milliseconds(16)) {
        occl_budget_window = now;
        occl_builds_in_window = 0;
    }
    if (occl_builds_in_window >= 2) {
        return nullptr;
    }
    ++occl_builds_in_window;

    std::unique_ptr<GraphicsPipeline> made;
    try {
        GraphicsEnvironments environments;
        GetGraphicsEnvironments(environments, sib_key.unique_hashes);
        main_pools.ReleaseContents();
        made = CreateGraphicsPipeline(main_pools, sib_key, environments.Span(), nullptr, true,
                                      *occl_flag_module);
    } catch (const std::exception& exception) {
        static Common::LogBudget budget{8};
        if (const auto note = budget.Next(); note.log) {
            LOG_WARNING(Render_Vulkan, "[OcclFlag] sibling build failed: {} ({} total)",
                        exception.what(), note.total);
        }
        made.reset();
    }
    if (!made) {
        ++occl_flag_failed;
        full.occl_flag_sibling_state = 2;
        return nullptr;
    }
    ++occl_flag_made;
    GraphicsPipeline* const ptr = made.get();
    occl_flag_cache.emplace(sib_key, std::move(made));
    return ptr;
}

GraphicsPipeline* PipelineCache::FindOrMakeOcclFlagInjected(GraphicsPipeline& full, u8 inject_mode) {
    auto& cache = (inject_mode == 1) ? occl_flag_colour_cache : occl_flag_discard_cache;
    const GraphicsPipelineCacheKey& key = full.Key();
    if (const auto it = cache.find(key); it != cache.end()) {
        return it->second.get();
    }
    if (graphics_key.unique_hashes != key.unique_hashes) {
        return nullptr;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - occl_budget_window >= std::chrono::milliseconds(16)) {
        occl_budget_window = now;
        occl_builds_in_window = 0;
    }
    if (occl_builds_in_window >= 4) {
        return nullptr;
    }
    ++occl_builds_in_window;

    std::unique_ptr<GraphicsPipeline> made;
    try {
        GraphicsEnvironments environments;
        GetGraphicsEnvironments(environments, key.unique_hashes);
        main_pools.ReleaseContents();
        made = CreateGraphicsPipeline(main_pools, key, environments.Span(), nullptr, true,
                                      VK_NULL_HANDLE, inject_mode);
    } catch (const std::exception& exception) {
        static Common::LogBudget budget{8};
        if (const auto note = budget.Next(); note.log) {
            LOG_WARNING(Render_Vulkan, "[OcclFlag] injected variant (mode={}) build failed: {} ({} total)",
                        inject_mode, exception.what(), note.total);
        }
        made.reset();
    }
    if (!made) {
        ++occl_flag_failed;
        if (inject_mode == 1) {
            full.occl_flag_colour_state = 2;
        } else {
            full.occl_flag_discard_state = 2;
        }
        return nullptr;
    }
    if (inject_mode == 1) {
        ++occl_flag_colour_made;
    } else {
        ++occl_flag_discard_made;
    }
    GraphicsPipeline* const ptr = made.get();
    cache.emplace(key, std::move(made));
    return ptr;
}

GraphicsPipeline* PipelineCache::FindOrMakeOcclFlagPrepassCompat(GraphicsPipeline& full) {
    if (!occl_flag_module || !full.SpvModules()) {
        return nullptr;
    }
    const GraphicsPipelineCacheKey& key = full.Key();
    if (const auto it = occl_flag_prepass_compat_cache.find(key);
        it != occl_flag_prepass_compat_cache.end()) {
        return it->second.get();
    }
    std::array<const Shader::Info*, Maxwell::MaxShaderStage> infos{};
    const auto& base_modules = *full.SpvModules();
    const auto& base_infos = full.StageInfos();
    for (size_t stage = 0; stage < Maxwell::MaxShaderStage; ++stage) {
        if (base_modules[stage]) {
            infos[stage] = &base_infos[stage];
        }
    }
    std::unique_ptr<GraphicsPipeline> made;
    try {
        made = std::make_unique<GraphicsPipeline>(
            scheduler, buffer_cache, texture_cache, vulkan_pipeline_cache, &shader_notify,
            device, descriptor_pool, guest_descriptor_queue, descriptor_buffer_ring,
            shared_cbuf_arrays, &workers, nullptr, render_pass_cache, key, full.SpvModules(),
            infos, *occl_flag_module, false);
    } catch (const std::exception& exception) {
        static Common::LogBudget budget{8};
        if (const auto note = budget.Next(); note.log) {
            LOG_WARNING(Render_Vulkan, "[OcclFlag] prepass-compat build failed: {} ({} total)",
                        exception.what(), note.total);
        }
        made.reset();
    }
    if (!made) {
        ++occl_flag_failed;
        full.occl_flag_prepass_compat_state = 2;
        return nullptr;
    }
    ++occl_flag_prepass_compat_made;
    GraphicsPipeline* const ptr = made.get();
    occl_flag_prepass_compat_cache.emplace(key, std::move(made));
    return ptr;
}

GraphicsPipeline* PipelineCache::OcclLeanPipeline(GraphicsPipeline* full, const Maxwell& regs,
                                                  GraphicsPipeline** out_prepass) {
    if (out_prepass != nullptr) {
        *out_prepass = nullptr;
    }
    if (full == nullptr) {
        return nullptr;
    }
    const int flag_mode = device.OcclFlagMode();
    const bool zpass = regs.zpass_pixel_count_enable != 0;
    const auto maybe_log_occl = [&]() {
        const u64 total_flag = occl_flag_draws + occl_flag_colour_draws + occl_flag_discard_draws +
                               occl_flag_colour_prepass_draws + occl_flag_discard_prepass_draws;
        if ((total_flag & 4095U) == 0) [[unlikely]] {
            const auto now = std::chrono::steady_clock::now();
            if (occl_last_report.time_since_epoch().count() == 0) {
                occl_last_report = now;
            } else if (now - occl_last_report >= std::chrono::seconds(10)) {
                // The counter line prints only with the statistics on (a default log has no line on a timer). Off,
                // a rise of the two anomalies (a sibling build that failed, a sibling that differs) still says so.
                const u64 anomalies = occl_flag_failed + occl_flag_differ;
                if (!VideoCommon::BackStats::Enabled()) {
                    if (anomalies != occl_reported_anomalies) {
                        static Common::LogBudget budget{8};
                        if (const auto note = budget.Next(); note.log) {
                            LOG_WARNING(Render_Vulkan,
                                        "[OcclFlag] anomalies rose: failed={} differs={} (mode={}; rise #{} in this "
                                        "session)",
                                        occl_flag_failed, occl_flag_differ, flag_mode, note.total);
                        }
                        occl_reported_anomalies = anomalies;
                    }
                    occl_last_report = now;
                    return;
                }
                occl_reported_anomalies = anomalies;
                LOG_INFO(Render_Vulkan,
                         "[OcclFlag] draws(host={} colour={} discard={} cpre={} dpre={}) "
                         "made(host={} colour={} discard={} cpre={}) failed={} differs={} (mode={}) "
                         "refused(color_on={} discard_depth={} ineligible={} not_built={}) | [OcclLean] draws={} made={}",
                         occl_flag_draws, occl_flag_colour_draws, occl_flag_discard_draws,
                         occl_flag_colour_prepass_draws, occl_flag_discard_prepass_draws,
                         occl_flag_made, occl_flag_colour_made, occl_flag_discard_made,
                         occl_flag_prepass_compat_made, occl_flag_failed, occl_flag_differ, flag_mode,
                         occl_flag_refuse_color_on, occl_flag_refuse_discard_depth,
                         occl_flag_refuse_ineligible, occl_flag_refuse_not_built,
                         occl_lean_draws, occl_lean_made);
                occl_last_report = now;
            }
        }
    };

    const bool regs_allowed = OcclFlagRegsAllowed(regs);
    const bool color_off = regs_allowed && IsColorWriteOffForOcclLean(regs);
    const bool can_flag = flag_mode != 0 && zpass && occl_flag_module && !Settings::IsGPULevelHigh();

    // 1. Counted colour-off Lean draws: fastest path uses the tiny host early-Z BDA flag shader.
    if (can_flag && color_off && full->IsFragmentOcclFlagEligible() &&
        full->occl_flag_sibling_state != 2) {
        GraphicsPipeline* flag_sib = full->occl_flag_sibling;
        if (full->occl_flag_sibling_state == 0) {
            flag_sib = FindOrMakeOcclFlagSibling(*full);
            if (flag_sib != nullptr) {
                if (!OcclVertexSideMatches(*full, *flag_sib)) {
                    ++occl_flag_differ;
                    full->occl_flag_sibling_state = 2;
                    static Common::LogBudget budget{8};
                    if (const auto note = budget.Next(); note.log) {
                        LOG_WARNING(Render_Vulkan,
                                    "[OcclFlag] sibling vertex side differs for pipeline {:016x}; keeping full ({} total)",
                                    full->PipelineHash(), note.total);
                    }
                    flag_sib = nullptr;
                } else {
                    full->occl_flag_sibling = flag_sib;
                    full->occl_flag_sibling_state = 1;
                }
            }
        }
        if (flag_sib != nullptr && flag_sib->IsBuilt()) {
            ++occl_flag_draws;
            maybe_log_occl();
            return flag_sib;
        }
        ++occl_flag_refuse_not_built;
    }

    // 2. Counted colour-writing Lean draws (and discard draws): injected BDA store or 2-pass pre-pass.
    if (can_flag && flag_mode != 3 && regs_allowed) {
        const bool int64_ok = device.IsShaderInt64Supported();
        // 2a. Single-draw colour Lean (no subgroup/quad/A2C): injected prologue BDA store.
        if (int64_ok && !color_off && full->IsFragmentOcclColourEligible() &&
            full->occl_flag_colour_state != 2) {
            GraphicsPipeline* colour_sib = full->occl_flag_colour;
            if (full->occl_flag_colour_state == 0) {
                colour_sib = FindOrMakeOcclFlagInjected(*full, 1);
                if (colour_sib != nullptr) {
                    if (!OcclAllStagesMatch(*full, *colour_sib)) {
                        ++occl_flag_differ;
                        full->occl_flag_colour_state = 2;
                        colour_sib = nullptr;
                    } else {
                        full->occl_flag_colour = colour_sib;
                        full->occl_flag_colour_state = 1;
                    }
                }
            }
            if (colour_sib != nullptr && colour_sib->IsBuilt()) {
                ++occl_flag_colour_draws;
                maybe_log_occl();
                return colour_sib;
            }
            ++occl_flag_refuse_not_built;
            return full;
        }

        const bool can_prepass = out_prepass != nullptr && !full->IsMeshPipeline() &&
                                 full->SupportsPrepassDynamicState() &&
                                 full->Key().state.xfb_enabled == 0 &&
                                 full->Key().state.alpha_to_coverage_enabled == 0 &&
                                 !full->HasShaderStores() && OcclFlagPrepassRegsOk(regs);

        // 2b. Colour Lean with subgroup/quad ops: 2-pass pre-pass using layout-compatible host flag shader.
        if (can_prepass && !color_off && full->IsFragmentOcclFlagEligible() &&
            full->occl_flag_prepass_compat_state != 2) {
            GraphicsPipeline* compat = full->occl_flag_prepass_compat;
            if (full->occl_flag_prepass_compat_state == 0) {
                compat = FindOrMakeOcclFlagPrepassCompat(*full);
                if (compat != nullptr) {
                    full->occl_flag_prepass_compat = compat;
                    full->occl_flag_prepass_compat_state = 1;
                }
            }
            if (compat != nullptr && compat->IsBuilt()) {
                ++occl_flag_colour_prepass_draws;
                maybe_log_occl();
                *out_prepass = compat;
                return full;
            }
            ++occl_flag_refuse_not_built;
            return full;
        }

        // 2c. Discarding fragment shaders: single-draw when no Z/S writes, else 2-pass pre-pass with Z/color off.
        if (int64_ok && full->IsFragmentOcclDiscardEligible() &&
            full->occl_flag_discard_state != 2) {
            const bool stencil_writes =
                regs.stencil_enable != 0 &&
                (regs.stencil_front_mask != 0 ||
                 (regs.stencil_two_side_enable != 0 && regs.stencil_back_mask != 0));
            const bool no_zs_writes = regs.depth_write_enabled == 0 && !stencil_writes;
            // In verify mode (mode == 2), never run discard_direct inside an open HW query because
            // EarlyFragmentTests counts discarded pixels on the HW counter while the epilogue skips them.
            const bool use_discard_direct = no_zs_writes && flag_mode != 2;
            if (use_discard_direct || can_prepass) {
                GraphicsPipeline* discard_sib = full->occl_flag_discard;
                if (full->occl_flag_discard_state == 0) {
                    discard_sib = FindOrMakeOcclFlagInjected(*full, 2);
                    if (discard_sib != nullptr) {
                        if (!OcclAllStagesMatch(*full, *discard_sib)) {
                            ++occl_flag_differ;
                            full->occl_flag_discard_state = 2;
                            discard_sib = nullptr;
                        } else {
                            discard_sib->occl_flag_parent = full;
                            discard_sib->occl_flag_is_discard = true;
                            full->occl_flag_discard = discard_sib;
                            full->occl_flag_discard_state = 1;
                        }
                    }
                }
                if (discard_sib != nullptr && discard_sib->IsBuilt()) {
                    if (use_discard_direct) {
                        ++occl_flag_discard_draws;
                        maybe_log_occl();
                        return discard_sib;
                    }
                    ++occl_flag_discard_prepass_draws;
                    maybe_log_occl();
                    *out_prepass = discard_sib;
                    return full;
                }
                ++occl_flag_refuse_not_built;
                return full;
            }
            ++occl_flag_refuse_discard_depth;
            return full;
        }
    }

    if (!color_off) {
        if (zpass) {
            if (full->IsFragmentOcclFlagEligible() || full->IsFragmentOcclLeanEligible()) {
                ++occl_flag_refuse_color_on;
            } else {
                ++occl_flag_refuse_ineligible;
            }
        }
        return full;
    }
    if (zpass && !full->IsFragmentOcclFlagEligible() && !full->IsFragmentOcclLeanEligible()) {
        ++occl_flag_refuse_ineligible;
        return full;
    }
    const int mode = OcclLeanMode();
    if (mode == 0 || !full->IsFragmentOcclLeanEligible() || full->occl_sibling_state == 2) {
        return full;
    }
    GraphicsPipeline* sibling = full->occl_sibling;
    if (full->occl_sibling_state == 0) {
        sibling = FindOrMakeOcclSibling(*full);
        if (sibling == nullptr) {
            return full;
        }
        if (!OcclVertexSideMatches(*full, *sibling)) {
            ++occl_lean_differ;
            full->occl_sibling_state = 2;
            static Common::LogBudget budget{8};
            if (const auto note = budget.Next(); note.log) {
                LOG_WARNING(Render_Vulkan,
                            "[OcclLean] sibling vertex side differs for pipeline {:016x}; keeping full ({} total)",
                            full->PipelineHash(), note.total);
            }
            return full;
        }
        full->occl_sibling = sibling;
        full->occl_sibling_state = 1;
    }
    if (sibling == nullptr || !sibling->IsBuilt()) {
        return full;
    }
    ++occl_lean_draws;
    if ((occl_lean_draws & 4095U) == 0) [[unlikely]] {
        const auto now = std::chrono::steady_clock::now();
        if (occl_last_report.time_since_epoch().count() == 0) {
            occl_last_report = now;
        } else if (now - occl_last_report >= std::chrono::seconds(10)) {
            LOG_INFO(Render_Vulkan,
                     "[OcclLean] draws={} siblings_made={} failed={} vertex_differs={} (mode={})",
                     occl_lean_draws, occl_lean_made, occl_lean_failed, occl_lean_differ, mode);
            occl_last_report = now;
        }
    }
    return mode == 1 ? sibling : full;
}

ComputePipeline* PipelineCache::CurrentComputePipeline() {

    const ShaderInfo* const shader{ComputeShader()};
    if (!shader) {
        return nullptr;
    }
    const auto& qmd{kepler_compute->launch_description};
    const ComputePipelineCacheKey key{
        .unique_hash = shader->unique_hash,
        .shared_memory_size = qmd.shared_alloc,
        .workgroup_size{qmd.block_dim_x, qmd.block_dim_y, qmd.block_dim_z},
    };
    const auto [pair, is_new]{compute_cache.try_emplace(key)};
    auto& pipeline{pair->second};
    if (!is_new) {
        return pipeline.get();
    }
    // D2 (docs/speed-round.md V4.3 item 5): the build's time on this thread, built or refused.
    const bool timed = frame_stats != nullptr && VideoCommon::BackStats::Enabled();
    const auto build_start = timed ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    pipeline = CreateComputePipeline(key, shader);
    if (timed) {
        frame_stats->NoteWork(VideoCommon::FrameStats::WorkKind::ComputeBuilt,
                              static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                                   std::chrono::steady_clock::now() - build_start)
                                                   .count()));
    }
    return pipeline.get();
}

void PipelineCache::LoadDiskResources(u64 title_id, std::stop_token stop_loading,
                                      const VideoCore::DiskResourceLoadCallback& callback) {
    if (title_id == 0) {
        return;
    }
    // docs/speed-round.md V4.3 item 1: the [Shaders] load line, statistics on or off (one line per run).
    const auto load_start = std::chrono::steady_clock::now();
    if (!pipeline_cache_filename.empty()) {
        serialization_thread.WaitForRequests();
        if (use_vulkan_pipeline_cache && !vulkan_pipeline_cache_filename.empty()) {
            SerializeVulkanPipelineCache(vulkan_pipeline_cache_filename, vulkan_pipeline_cache,
                                         CACHE_VERSION);
        }
    }

    const auto shader_dir{Common::FS::GetEdenPath(Common::FS::EdenPath::ShaderDir)};
    const auto base_dir{shader_dir / fmt::format("{:016x}", title_id)};
    if (!Common::FS::CreateDir(shader_dir) || !Common::FS::CreateDir(base_dir)) {
        LOG_ERROR(Common_Filesystem, "Failed to create pipeline cache directories");
        return;
    }
    pipeline_cache_filename = base_dir / "vulkan.bin";

    if (use_vulkan_pipeline_cache) {
        vulkan_pipeline_cache_filename = base_dir / "vulkan_pipelines.bin";
        vulkan_pipeline_cache =
            LoadVulkanPipelineCache(vulkan_pipeline_cache_filename, CACHE_VERSION);
    }

    using VideoCommon::PipelineCacheCompaction::NoGroup;
    using Outcome = VideoCommon::PipelineCacheCompaction::Outcome;
    // V7.2 items 3 and 4: the record of the file that holds a graphics key (the first one read, or the one read after
    // it failed), and its group (the records of one key).
    struct KeyOwner {
        u32 group{};
        size_t record{};
    };
    struct {
        std::mutex mutex;
        size_t total{};
        size_t built{};
        bool has_loaded{};
        std::unique_ptr<PipelineStatistics> statistics;
        // On this thread only (LoadPipelines calls back here).
        std::unordered_map<GraphicsPipelineCacheKey, KeyOwner> graphics_owners;
        std::unordered_map<ComputePipelineCacheKey, u32> compute_groups;
        u32 next_group{};
        // V7.2 item 3: one entry per record, in file order: pushed by this thread, the outcome of a queued one set by
        // its worker; under `mutex` both.
        std::vector<VideoCommon::PipelineCacheCompaction::Record> records_out;
        size_t duplicates{};
        // V4.3 item 1. Read and skipped: on this thread (LoadPipelines calls back here). Built and failed: on the
        // workers, under `mutex` like `built`.
        size_t records{};
        size_t stale{};
        size_t device_skipped{};
        size_t graphics_built{};
        size_t compute_built{};
        size_t failed{};
    } state;

    if (device.IsKhrPipelineExecutablePropertiesEnabled()) {
        state.statistics = std::make_unique<PipelineStatistics>(device);
    }
    // The record just read (its index is its place in the file, as LoadPipelines' ranges count them).
    const auto add_record{[&state](u32 group, Outcome outcome) {
        std::scoped_lock lock{state.mutex};
        state.records_out.push_back({.group = group, .outcome = outcome});
        return state.records_out.size() - 1;
    }};
    const auto load_compute{[&](std::ifstream& file, FileEnvironment env) {
        ComputePipelineCacheKey key;
        file.read(reinterpret_cast<char*>(&key), sizeof(key));
        ++state.records;
        if (env.IsStale()) {
            ++state.stale;
            add_record(NoGroup, Outcome::Stale);
            return;
        }
        const auto emplaced = state.compute_groups.try_emplace(key, state.next_group);
        state.next_group += emplaced.second ? 1 : 0;
        const size_t record = add_record(emplaced.first->second, Outcome::Pending);

        workers.QueueWork([this, key, record, env_ = std::move(env), &state, &callback]() mutable {
            // V4.3: a load build keeps its stages and its inline driver compile out of the in-game totals.
            VideoCommon::ShaderBuildStats::Scope measure{VideoCommon::BackStats::Enabled(),
                                                         VideoCommon::ShaderBuildStats::Event::Load};
            ShaderPools pools;
            auto pipeline{CreateComputePipeline(pools, key, env_, state.statistics.get(), false)};
            std::scoped_lock lock{state.mutex};
            ++(pipeline ? state.compute_built : state.failed);
            state.records_out[record].outcome = pipeline ? Outcome::Built : Outcome::Failed;
            if (pipeline) {
                compute_cache.emplace(key, std::move(pipeline));
            }
            ++state.built;
            if (state.has_loaded) {
                callback(VideoCore::LoadCallbackStage::Build, state.built, state.total);
            }
        });
        ++state.total;
    }};
    const auto load_graphics{[&](std::ifstream& file, std::vector<FileEnvironment> envs) {
        GraphicsPipelineCacheKey key;
        file.read(reinterpret_cast<char*>(&key), sizeof(key));
        ++state.records;

        if (std::ranges::any_of(envs, &FileEnvironment::IsStale)) {
            ++state.stale;
            add_record(NoGroup, Outcome::Stale);
            return;
        }
        // Older caches stored the alpha reference even with the test off (see
        // FixedPipelineState::Refresh); those keys are never requested again as stored.
        if (key.state.alpha_test_func.Value() ==
            FixedPipelineState::PackComparisonOp(Maxwell::ComparisonOp::Always_GL)) {
            key.state.alpha_test_ref = 0;
        }
        const auto emplaced = state.graphics_owners.try_emplace(key, KeyOwner{.group = state.next_group});
        const auto owner = emplaced.first;
        const bool is_new = emplaced.second;
        state.next_group += is_new ? 1 : 0;
        if (!is_new) {
            // V7.2 item 4: a later record of a key whose earlier record already failed is built in its place, so the
            // new write of a pipeline that an old record could not build is used in this load and not only after the
            // file is rewritten. An earlier record still building, built or skipped keeps the key.
            bool earlier_failed{};
            {
                std::scoped_lock lock{state.mutex};
                earlier_failed = VideoCommon::PipelineCacheCompaction::ReplacesEarlier(
                    state.records_out[owner->second.record].outcome);
            }
            if (!earlier_failed) {
                ++state.duplicates;
                add_record(owner->second.group, Outcome::Duplicate);
                return;
            }
        }
        const auto skip_for_device = [&] {
            ++state.device_skipped;
            owner->second.record = add_record(owner->second.group, Outcome::Device);
        };
        if ((key.state.extended_dynamic_state != 0) !=
                dynamic_features.has_extended_dynamic_state ||
            (key.state.extended_dynamic_state_2 != 0) !=
                dynamic_features.has_extended_dynamic_state_2 ||
            (key.state.extended_dynamic_state_2_logic_op != 0) !=
                dynamic_features.has_extended_dynamic_state_2_logic_op ||
            (key.state.extended_dynamic_state_3_blend != 0) !=
                dynamic_features.has_extended_dynamic_state_3_blend ||
            (key.state.extended_dynamic_state_3_enables != 0) !=
                dynamic_features.has_extended_dynamic_state_3_enables ||
            (key.state.color_write_enable_dynamic != 0) !=
                dynamic_features.has_color_write_enable ||
            (key.state.dynamic_vertex_input != 0) !=
                dynamic_features.has_dynamic_vertex_input) {
            skip_for_device();
            return;
        }

        const bool key_requests_provoking_last = key.state.provoking_vertex_last != 0;
        if (key_requests_provoking_last && !dynamic_features.has_provoking_vertex_last_mode) {
            skip_for_device();
            return;
        }

        const bool key_uses_transform_feedback = key.state.xfb_enabled != 0;
        if (key_uses_transform_feedback && key_requests_provoking_last &&
            !dynamic_features.has_provoking_vertex_tf_preserve) {
            skip_for_device();
            return;
        }
        const size_t record = add_record(owner->second.group, Outcome::Pending);
        owner->second.record = record;

        workers.QueueWork([this, key, record, envs_ = std::move(envs), &state, &callback]() mutable {
            // V4.3: a load build keeps its stages and its inline driver compile out of the in-game totals.
            VideoCommon::ShaderBuildStats::Scope measure{VideoCommon::BackStats::Enabled(),
                                                         VideoCommon::ShaderBuildStats::Event::Load};
            ShaderPools pools;
            boost::container::static_vector<Shader::Environment*, 5> env_ptrs;
            for (auto& env : envs_) {
                env_ptrs.push_back(&env);
            }
            auto pipeline{CreateGraphicsPipeline(pools, key, MakeSpan(env_ptrs),
                                                 state.statistics.get(), false)};

            std::scoped_lock lock{state.mutex};
            ++(pipeline ? state.graphics_built : state.failed);
            state.records_out[record].outcome = pipeline ? Outcome::Built : Outcome::Failed;
            if (pipeline) {
                graphics_cache.emplace(key, std::move(pipeline));
            }
            ++state.built;
            if (state.has_loaded) {
                callback(VideoCore::LoadCallbackStage::Build, state.built, state.total);
            }
        });
        ++state.total;
    }};
    const VideoCommon::PipelineFileRead file_read{VideoCommon::LoadPipelines(
        stop_loading, pipeline_cache_filename, CACHE_VERSION, load_compute, load_graphics)};

    LOG_INFO(Render_Vulkan, "Total Pipeline Count: {} ({} duplicate keys skipped)", state.total,
             state.duplicates);
    state.graphics_owners = {};
    state.compute_groups = {};

    std::unique_lock lock{state.mutex};
    callback(VideoCore::LoadCallbackStage::Build, 0, state.total);
    state.has_loaded = true;
    lock.unlock();

    workers.WaitForRequests(stop_loading);
    // The workers are done (or the load was stopped and a few may still run: read under their mutex, log outside it).
    lock.lock();
    std::vector<VideoCommon::PipelineCacheCompaction::Record> records = state.records_out;
    lock.unlock();
    // V7.2 item 3: rewrite the file without the records this load could not use, before the game writes to it. Nothing
    // else writes the file now: SerializePipeline runs on serialization_thread, fed only by the back thread's builds
    // (CreateGraphicsPipeline(), AdoptTranslatedGraphicsPipelines, CreateComputePipeline), and every frontend calls this
    // before the guest runs (emu_thread.cpp: before gpu.Start and OnGpuReady, or with the system paused and the GPU
    // idle on a reload; yuzu_cmd and android: before System::Run); the serialization worker was drained above. A stop
    // rewrites nothing (the plan says so).
    VideoCommon::ShaderBuildStats::LoadTotals compaction;
    using File = VideoCommon::ShaderBuildStats::LoadTotals::File;
    compaction.bytes_before = file_read.file_size;
    if (!file_read.read) {
        compaction.file = File::None;
    } else if (records.size() != file_read.records.size()) {
        // A callback that did not end its record (an exception between the key and the outcome): never guess.
        compaction.file = File::NotRewritten;
        compaction.reason = VideoCommon::PipelineCacheCompaction::ReasonRanges;
    } else {
        for (size_t index = 0; index < records.size(); ++index) {
            records[index].begin = file_read.records[index].begin;
            records[index].end = file_read.records[index].end;
        }
        const auto plan = VideoCommon::PipelineCacheCompaction::MakePlan(
            records, file_read.header_size, file_read.file_size, stop_loading.stop_requested(),
            file_read.read_to_end);
        if (plan.rewrite) {
            const bool rewritten = VideoCommon::RewritePipelineFile(pipeline_cache_filename, plan.keep,
                                                                    plan.bytes_before, plan.bytes_after);
            compaction.file = rewritten ? File::Rewritten : File::RewriteFailed;
            if (rewritten) {
                compaction.removed = plan.removed;
                compaction.removed_failed = plan.removed_failed;
                compaction.removed_stale = plan.removed_stale;
                compaction.removed_duplicates = plan.removed_duplicates;
                compaction.bytes_after = plan.bytes_after;
            }
        } else if (!plan.reason.empty()) {
            compaction.file = File::NotRewritten;
            compaction.reason = plan.reason;
        } else {
            compaction.file = File::NothingToRemove;
        }
    }
    lock.lock();
    const VideoCommon::ShaderBuildStats::LoadTotals load_totals{
        .records = state.records,
        .graphics_built = state.graphics_built,
        .compute_built = state.compute_built,
        .failed = state.failed,
        .stale = state.stale,
        .device = state.device_skipped,
        .duplicates = state.duplicates,
        .seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - load_start).count(),
        .threads = device.HasBrokenParallelShaderCompiling() ? size_t{1} : GetTotalPipelineWorkers(),
        .stopped = stop_loading.stop_requested(),
        .file = compaction.file,
        .reason = compaction.reason,
        .removed = compaction.removed,
        .removed_failed = compaction.removed_failed,
        .removed_stale = compaction.removed_stale,
        .removed_duplicates = compaction.removed_duplicates,
        .bytes_before = compaction.bytes_before,
        .bytes_after = compaction.bytes_after,
    };
    lock.unlock();
    LOG_INFO(Render_Vulkan, "{}", VideoCommon::ShaderBuildStats::FormatLoad(load_totals));

    if (use_vulkan_pipeline_cache) {
        SerializeVulkanPipelineCache(vulkan_pipeline_cache_filename, vulkan_pipeline_cache,
                                     CACHE_VERSION);
        size_t size = 0;
        vulkan_pipeline_cache.Read(&size, nullptr);
        last_cache_size.store(size, std::memory_order_relaxed);
        last_flush = std::chrono::steady_clock::now();
    }

    if (state.statistics) {
        state.statistics->Report();
    }
}

void PipelineCache::QueueVulkanPipelineCacheFlush() {
    if (!use_vulkan_pipeline_cache || vulkan_pipeline_cache_filename.empty()) {
        return;
    }
    if (++pipelines_since_flush < VULKAN_CACHE_FLUSH_PIPELINES) {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    const auto megabytes = last_cache_size.load(std::memory_order_relaxed) / (1024 * 1024);
    const std::chrono::seconds interval{
        std::max<size_t>(VULKAN_CACHE_FLUSH_MIN_SECONDS, megabytes)};
    if (last_flush.time_since_epoch().count() != 0 && now - last_flush < interval) {
        return;
    }
    if (flush_in_flight.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    pipelines_since_flush = 0;
    last_flush = now;
    serialization_thread.QueueWork([this] {
        SerializeVulkanPipelineCache(vulkan_pipeline_cache_filename, vulkan_pipeline_cache,
                                     CACHE_VERSION);
        size_t size = 0;
        vulkan_pipeline_cache.Read(&size, nullptr);
        last_cache_size.store(size, std::memory_order_relaxed);
        flush_in_flight.store(false, std::memory_order_release);
    });
}

GraphicsPipeline* PipelineCache::CurrentGraphicsPipelineSlowPath() {
    auto it{graphics_cache.find(graphics_key)};
    if (it == graphics_cache.end()) {
        if (translating_graphics.contains(graphics_key)) {
            // Its translation is still running on a worker thread: the draw is dropped on
            // purpose, as for a pipeline the driver has not built yet.
            if (VideoCommon::BackStats::Enabled()) {
                deferred_draw_reason = DeferredDrawReason::Translating;
            }
            draw_deferred = true;
            return nullptr;
        }
        // D2: the build's CPU time on this thread, with its outcome as the cache holds it after.
        const bool timed = frame_stats != nullptr && VideoCommon::BackStats::Enabled();
        const auto build_start = timed ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
        const bool built = BuildNewGraphicsPipeline();
        if (timed) {
            using VideoCommon::FrameStats::WorkKind;
            const auto found = graphics_cache.find(graphics_key);
            const WorkKind kind = found == graphics_cache.end() ? WorkKind::PipelineQueued
                                  : found->second             ? WorkKind::PipelineBuilt
                                                              : WorkKind::PipelineRefused;
            frame_stats->NoteWork(kind, static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                                             std::chrono::steady_clock::now() - build_start)
                                                             .count()));
        }
        if (!built) {
            if (VideoCommon::BackStats::Enabled()) {
                deferred_draw_reason = DeferredDrawReason::Translating;
            }
            draw_deferred = true;
            return nullptr;
        }
        it = graphics_cache.find(graphics_key);
    }
    auto& pipeline{it->second};
    if (!pipeline) {
        return nullptr;
    }
    if (current_pipeline) {
        current_pipeline->AddTransition(pipeline.get());
    }
    current_pipeline = pipeline.get();
    key_reusable = true;
    return BuiltPipeline(current_pipeline);
}

GraphicsPipeline* PipelineCache::BuiltPipeline(GraphicsPipeline* pipeline) const noexcept {
    if (pipeline->IsBuilt()) {
        return pipeline;
    }
    if (!use_asynchronous_shaders) {
        return pipeline;
    }
    if (!CanSkipDraw()) {
        return pipeline;
    }
    // The draw is dropped until the pipeline exists. Native draws are dropped on purpose here, so
    // the rasterizer must not report them as failed native work.
    if (VideoCommon::BackStats::Enabled()) {
        deferred_draw_reason = DeferredDrawReason::NotBuilt;
    }
    draw_deferred = true;
    return nullptr;
}

bool PipelineCache::CanSkipDraw() const noexcept {
    // If games are using a small index count, we can assume these are full screen quads.
    // Usually these shaders are only used once for building textures so we can assume they
    // can't be built async
    const auto& draw_state = maxwell3d->draw_manager.draw_state;
    if (draw_state.index_buffer.count <= 6 || draw_state.vertex_buffer.count <= 6) {
        return false;
    }
    // Switch 2 titles also populate persistent atlases (e.g. font glyphs) with >6 vertices and no
    // depth test; skipping those draws loses the glyph for the session (Eglantine #785 / 7a940ca1).
    if (maxwell3d->GetNativeMacroEngine().native_turing &&
        (maxwell3d->regs.zeta_enable == 0 || maxwell3d->regs.depth_test_enable == 0)) {
        return false;
    }
    return true;
}

bool PipelineCache::BuildNewGraphicsPipeline() {
    if (CanTranslateAsynchronously()) {
        if (std::optional<std::future<void>> done{QueueGraphicsTranslation()}) {
            return WaitForGraphicsTranslation(*done);
        }
    }
    graphics_cache.emplace(graphics_key, CreateGraphicsPipeline());
    return true;
}

bool PipelineCache::IsIndirectResetShader() const {
    constexpr size_t vertex_b = static_cast<size_t>(Maxwell::ShaderType::VertexB);
    constexpr u64 reset_key = 0x72fd62555e7196cdULL;
    const auto* info = shader_infos[vertex_b];
    return maxwell3d->regs.IsShaderConfigEnabled(vertex_b) && info && info->lowered_native &&
           info->lowered_native->source_size == 128 + 11 * 16 &&
           info->lowered_native->diagnostic_key == reset_key;
}

std::unique_ptr<GraphicsPipeline> PipelineCache::CreateGraphicsPipeline(
    ShaderPools& pools, const GraphicsPipelineCacheKey& key,
    std::span<Shader::Environment* const> envs, PipelineStatistics* statistics,
    bool build_in_parallel, VkShaderModule occl_flag_module_, u8 occl_flag_inject_mode) try {
    auto hash = key.Hash();
    LOG_DEBUG(Render_Vulkan, "{:#016x}", hash);
    size_t env_index{0};
    std::array<Shader::IR::Program, Maxwell::MaxShaderProgram> programs;
    const bool uses_vertex_a{key.unique_hashes[0] != 0};
    const bool uses_vertex_b{key.unique_hashes[1] != 0};

    // Layer passthrough generation for devices without VK_EXT_shader_viewport_index_layer
    Shader::IR::Program* layer_source_program{};
    std::array<bool, Maxwell::MaxShaderProgram> native_stage{};

    for (size_t index = 0; index < Maxwell::MaxShaderProgram; ++index) {
        const bool is_emulated_stage = layer_source_program != nullptr &&
                                       index == static_cast<u32>(Maxwell::ShaderType::Geometry);
        if (key.unique_hashes[index] == 0 && is_emulated_stage) {
            auto topology = MaxwellToOutputTopology(key.state.topology);
            programs[index] = GenerateGeometryPassthrough(pools.inst, pools.block, host_info,
                                                          *layer_source_program, topology);
            continue;
        }
        if (key.unique_hashes[index] == 0) {
            continue;
        }
        if (index == static_cast<size_t>(Maxwell::ShaderType::Geometry) &&
            !device.IsGeometryShaderSupported() && maxwell3d != nullptr &&
            maxwell3d->GetNativeMacroEngine().native_turing) {
            // A native (Switch 2) geometry program on a device without geometry shaders: the
            // pipeline cannot run it, so its draws are skipped (from Eglantine 45bd8157e4).
            static std::atomic<bool> logged{};
            if (!logged.exchange(true)) {
                LOG_WARNING(Render_Vulkan, "Skipping native geometry shader pipelines: the device has no geometry shaders");
            }
            NoteRefusal(key, "native geometry program on a device without geometry shaders");
            return nullptr;
        }
        Shader::Environment& env{*envs[env_index]};
        ++env_index;

        {
            // V4.3 (statistics): the translation stage of the build this thread measures, if any.
            VideoCommon::ShaderBuildStats::StageTimer stage{VideoCommon::ShaderBuildStats::Stage::Translation};
            const u32 cfg_offset{static_cast<u32>(env.StartAddress() + sizeof(Shader::ProgramHeader))};
            Shader::Maxwell::Flow::CFG cfg(env, pools.flow_block, cfg_offset, index == 0);
            if (!uses_vertex_a || index != 1) {
                // Normal path
                programs[index] = TranslateProgram(pools.inst, pools.block, env, cfg, host_info);
            } else {
                // VertexB path when VertexA is present.
                auto& program_va{programs[0]};
                auto program_vb{TranslateProgram(pools.inst, pools.block, env, cfg, host_info)};
                programs[index] = MergeDualVertexPrograms(program_va, program_vb, env);
            }
        }
        // R4: what the translation gave up is said once the emission has added its own (NoteProgramDegradations).
        native_stage[index] = env.HasNativeRegisterCopies();

        if (device.GetDriverID() != VK_DRIVER_ID_NVIDIA_PROPRIETARY && Shader::Optimization::HasBrokenPattern(programs[index])) {
            LOG_WARNING(Render_Vulkan, "0x{:016x}: Skipping shader with known issues", key.unique_hashes[index]);
            NoteRefusal(key, "shader with known issues");
            return nullptr;
        }

        if (Settings::values.dump_guest_shaders) {
            env.Dump(hash, key.unique_hashes[index]);
        }

        if (programs[index].info.requires_layer_emulation) {
            layer_source_program = &programs[index];
        }
    }
    bool synthesize_control = false;
    {
        const Shader::IR::Program* control{};
        const Shader::IR::Program* evaluation{};
        for (size_t index = 0; index < Maxwell::MaxShaderProgram; ++index) {
            if (key.unique_hashes[index] == 0) {
                continue;
            }
            if (programs[index].stage == Shader::Stage::TessellationControl) {
                control = &programs[index];
            } else if (programs[index].stage == Shader::Stage::TessellationEval) {
                evaluation = &programs[index];
            }
        }
        if (control != nullptr || evaluation != nullptr) {
            const u32 max_patch_size = device.GetMaxTessellationPatchSize();
            const char* reason = nullptr;
            if (!device.IsTessellationSupported()) {
                reason = "the device has no tessellation shaders";
            } else if (evaluation == nullptr) {
                reason = "it has no evaluation stage";
            } else if (control == nullptr) {
                synthesize_control = true;
                if (key.state.patch_control_points_minus_one.Value() + 1 > max_patch_size) {
                    reason = "the input patch size is out of range";
                }
            } else if (control->invocations == 0 || control->invocations > max_patch_size) {
                reason = "the control shader's output vertex count is out of range";
            }
            if (reason != nullptr) {
                LOG_WARNING(Render_Vulkan,
                            "Skipping tessellation pipeline: {} (tcs={} tes={}, tcs output "
                            "vertices {}, patch control points {}, device max patch size {})",
                            reason, control != nullptr, evaluation != nullptr,
                            control != nullptr ? control->invocations : 0,
                            key.state.patch_control_points_minus_one.Value() + 1, max_patch_size);
                NoteRefusal(key, reason);
                return nullptr;
            }
        }
    }
    constexpr auto vertex_index = static_cast<size_t>(Maxwell::ShaderType::VertexB);
    constexpr auto control_index = static_cast<size_t>(Maxwell::ShaderType::TessellationInit);
    constexpr auto evaluation_index = static_cast<size_t>(Maxwell::ShaderType::Tessellation);
    const auto& vertex_info = programs[vertex_index].info;
    const auto& control_info = programs[control_index].info;
    const auto& evaluation_info = programs[evaluation_index].info;
    const bool evaluation_reads_clip =
        key.unique_hashes[evaluation_index] &&
        programs[evaluation_index].stage == Shader::Stage::TessellationEval &&
        evaluation_info.loads.ClipDistances();
    const bool control_reads_clip =
        key.unique_hashes[control_index] &&
        programs[control_index].stage == Shader::Stage::TessellationControl &&
        control_info.loads.ClipDistances();
    const bool vertex_sends_clip = vertex_info.stores.ClipDistances() &&
                                   (synthesize_control ? evaluation_reads_clip : control_reads_clip);
    const bool control_sends_clip =
        evaluation_reads_clip &&
        (synthesize_control ? vertex_sends_clip : control_info.stores.ClipDistances());
    std::array<u32, 2> clip_locations{~0U, ~0U};
    if (vertex_sends_clip || control_sends_clip) {
        // Clip distances are carried as per-vertex data until the evaluation stage.
        std::bitset<Shader::IR::NUM_GENERICS> occupied;
        for (const auto* stage_info : {&vertex_info, &control_info, &evaluation_info}) {
            for (u32 i = 0; i < occupied.size(); ++i) {
                if (stage_info->loads.Generic(i) || stage_info->stores.Generic(i)) {
                    occupied.set(i);
                }
            }
            for (const auto& [attribute, generic] : stage_info->legacy_stores_mapping) {
                occupied.set(Shader::IR::GenericAttributeIndex(generic));
            }
        }
        for (auto& location : clip_locations) {
            for (u32 i = 0; i < occupied.size(); ++i) {
                if (!occupied.test(i)) {
                    location = i;
                    occupied.set(i);
                    break;
                }
            }
            if (location == ~0U) {
                LOG_WARNING(Render_Vulkan, "No free tessellation varying for clip distances");
                NoteRefusal(key, "no free tessellation varying for clip distances");
                return nullptr;
            }
        }
    }
    std::array<const Shader::Info*, Maxwell::MaxShaderStage> infos{};
    std::array<vk::ShaderModule, Maxwell::MaxShaderStage> modules;

    const Shader::IR::Program* previous_stage{};
    Shader::Backend::Bindings binding;
    for (size_t index = uses_vertex_a && uses_vertex_b ? 1 : 0; index < Maxwell::MaxShaderProgram;
         ++index) {
        const bool is_emulated_stage = layer_source_program != nullptr &&
                                       index == static_cast<u32>(Maxwell::ShaderType::Geometry);
        const bool is_synthetic_control =
            synthesize_control &&
            index == static_cast<size_t>(Maxwell::ShaderType::TessellationInit);
        if (key.unique_hashes[index] == 0 && !is_emulated_stage && !is_synthetic_control) {
            continue;
        }
        UNIMPLEMENTED_IF(index == 0);

        Shader::IR::Program& program{programs[index]};
        if (is_synthetic_control) {
            if (previous_stage == nullptr) {
                NoteRefusal(key, "missing vertex stage for passthrough tessellation control");
                return nullptr;
            }
            program = GenerateTessellationPassthrough(
                pools.inst, pools.block, *previous_stage,
                key.state.patch_control_points_minus_one.Value() + 1,
                key.state.default_tessellation_levels, control_sends_clip);
        }
        const size_t stage_index{index - 1};
        infos[stage_index] = &program.info;

        if ((program.stage == Shader::Stage::Task || program.stage == Shader::Stage::Mesh) &&
            !device.IsExtMeshShaderSupported()) {
            // S15.37 contract 3: no task or mesh pipeline without the extension; its draws are skipped as draws
            // without a pipeline, with this reason.
            const auto refusal{device.MeshLimits().amd_driver ? VideoCommon::MeshDraw::PipelineRefusal::AmdDriver
                                                              : VideoCommon::MeshDraw::PipelineRefusal::NoExtension};
            if (VideoCommon::BackStats::Enabled()) {
                VideoCommon::MeshStats::NotePipeline(VideoCommon::MeshStats::Get(),
                                                     program.stage == Shader::Stage::Task, refusal, 0);
            }
            NoteRefusal(key, VideoCommon::MeshDraw::Name(refusal));
            return nullptr;
        }
        VideoCommon::ShaderBuildStats::StageTimer spirv_stage{VideoCommon::ShaderBuildStats::Stage::Spirv};
        auto runtime_info{MakeRuntimeInfo(programs, key, program, previous_stage, device)};
        runtime_info.clip_distance_varying_input =
            (index == control_index && vertex_sends_clip) ||
            (index == evaluation_index && control_sends_clip);
        runtime_info.clip_distance_varying_output =
            (index == vertex_index && vertex_sends_clip) ||
            (index == control_index && control_sends_clip);
        if (runtime_info.clip_distance_varying_input || runtime_info.clip_distance_varying_output) {
            runtime_info.clip_distance_locations = clip_locations;
        }
        if (occl_flag_inject_mode != 0 && program.stage == Shader::Stage::Fragment) {
            runtime_info.force_early_z = true;
            runtime_info.occl_flag_store = (occl_flag_inject_mode == 1);
            runtime_info.occl_flag_store_at_end = (occl_flag_inject_mode == 2);
        }
        ConvertLegacyToGeneric(program, runtime_info);
        const std::vector<u32> code{EmitSPIRV(profile, runtime_info, program, binding)};
        spirv_stage.Stop();
        if (key.unique_hashes[index] != 0) {
            VideoCommon::NoteProgramDegradations(program.info, key.unique_hashes[index], native_stage[index]);
        }
        if (program.stage == Shader::Stage::Task || program.stage == Shader::Stage::Mesh) {
            // S15-D15: checked against the device once the emission knows the module's memory.
            const auto& stats{program.mesh.emit_stats};
            const std::array mesh_program{VideoCommon::MeshDraw::Program{
                .task = program.stage == Shader::Stage::Task,
                .workgroup_size = program.workgroup_size[0],
                .payload_bytes = stats.payload_bytes,
                .workgroup_bytes = stats.workgroup_bytes,
                .max_vertices = program.mesh.max_vertices,
                .max_primitives = program.mesh.max_primitives,
                .vertex_output_locations = stats.vertex_locations,
                .primitive_output_locations = stats.primitive_locations,
            }};
            const auto refusal{VideoCommon::MeshDraw::CheckPipeline(device.MeshLimits(), mesh_program)};
            // S15-D26: the approximations of the emission leave a line, statistics on or off.
            if (stats.constant_clamps != 0) {
                LOG_WARNING(Render_Vulkan,
                            "{} program {:016x}: {} constant stage buffer addresses past their region clamped to its "
                            "last element at translation, as the reference does",
                            program.stage == Shader::Stage::Task ? "Task" : "Mesh", key.unique_hashes[index],
                            stats.constant_clamps);
            }
            static std::atomic<bool> warned_launch{};
            if (program.stage == Shader::Stage::Task && !warned_launch.exchange(true)) {
                LOG_WARNING(Render_Vulkan, "Task programs launch at most {} mesh workgroups (maxMeshWorkGroupCount); "
                                           "a larger count is clamped",
                            device.MeshLimits().max_mesh_workgroup_count);
            }
            if (VideoCommon::BackStats::Enabled()) {
                const bool task{program.stage == Shader::Stage::Task};
                VideoCommon::MeshStats::NotePipeline(VideoCommon::MeshStats::Get(), task, refusal,
                                                     stats.constant_clamps);
                // P1 and P4 per new program: the lines it writes against the ones it declares, and its memory. The
                // line follows the group `mesh` of the statistics (level medium, docs/back-thread-split-plan.md 3.29):
                // read here, once per pipeline built, never per draw.
                const auto& limits{device.MeshLimits()};
                const u64 output{task ? 0 : VideoCommon::MeshDraw::OutputMemoryBytes(limits, mesh_program[0])};
                if (VideoCommon::BackStats::LinePrints(VideoCommon::BackStatsSelection::Group::Mesh,
                                                       VideoCommon::BackStatsSelection::Level::Medium)) {
                    LOG_INFO(Render_Vulkan,
                             "[Mesh] {} program {:016x}: lines written {}, declared {}, kept without output {}; "
                             "workgroup memory {} of {} bytes, payload {} of {} bytes, payload and workgroup {} of {}; "
                             "outputs {} of {} bytes ({} vertex and {} primitive locations), payload and outputs {} of {}; "
                             "constant addresses clamped {}; {}",
                             task ? "task" : "mesh", key.unique_hashes[index], stats.written_lines,
                             stats.declared_lines, program.mesh.dropped_lines, stats.workgroup_bytes,
                             task ? limits.max_task_shared_memory_size : limits.max_mesh_shared_memory_size,
                             stats.payload_bytes, limits.max_task_payload_size,
                             stats.payload_bytes + stats.workgroup_bytes,
                             task ? limits.max_task_payload_and_shared_memory_size
                                  : limits.max_mesh_payload_and_shared_memory_size,
                             output, limits.max_mesh_output_memory_size, stats.vertex_locations,
                             stats.primitive_locations, stats.payload_bytes + output,
                             limits.max_mesh_payload_and_output_memory_size, stats.constant_clamps,
                             VideoCommon::MeshDraw::Name(refusal));
                }
            }
            if (refusal != VideoCommon::MeshDraw::PipelineRefusal::None) {
                NoteRefusal(key, VideoCommon::MeshDraw::Name(refusal));
                return nullptr;
            }
        }
        {
            VideoCommon::ShaderBuildStats::StageTimer stage{VideoCommon::ShaderBuildStats::Stage::Module};
            device.SaveShader(code);
            modules[stage_index] = BuildShader(device, code);
        }

        // Text log + .spv dump. Text log is gated by gpu_log_level != Off; .spv dump
        // is independent and gated only by gpu_log_shader_dumps.
        const bool should_log = GPU::Logging::IsActive();
        const bool should_dump = Settings::values.gpu_log_shader_dumps.GetValue();
        if (should_log || should_dump) {
            static constexpr std::array stage_names{"vertex", "tess_control", "tess_eval", "geometry", "fragment"};
            const std::string shader_name = fmt::format("shader_{:016x}_{}", key.unique_hashes[index], stage_names[stage_index]);
            if (should_log) {
                const std::string shader_info = fmt::format("SPIR-V size: {} bytes, hash: {:016x}",
                    code.size() * sizeof(u32), key.unique_hashes[index]);
                GPU::Logging::GPULogger::GetInstance().LogShaderCompilation(shader_name, shader_info);
            }
            if (should_dump) {
                GPU::Logging::DumpSpirvShader(key.unique_hashes[index],
                                              std::span<const u32>(code.data(), code.size()));
            }
        }

        if (device.HasDebuggingToolAttached()) {
            const std::string name{fmt::format("Shader {:016x}", key.unique_hashes[index])};
            modules[stage_index].SetObjectNameEXT(name.c_str());
        }
        previous_stage = &program;
    }
    Common::ThreadWorker* const thread_worker{build_in_parallel ? &workers : nullptr};
    return std::make_unique<GraphicsPipeline>(
        scheduler, buffer_cache, texture_cache, vulkan_pipeline_cache, &shader_notify, device,
        descriptor_pool, guest_descriptor_queue, descriptor_buffer_ring, shared_cbuf_arrays,
        thread_worker, statistics, render_pass_cache, key,
        std::make_shared<GraphicsShaderModules>(std::move(modules)), infos, occl_flag_module_,
        occl_flag_inject_mode != 0);

} catch (const Shader::Exception& exception) {
    auto hash = key.Hash();
    size_t env_index{0};
    for (size_t index = 0; index < Maxwell::MaxShaderProgram; ++index) {
        if (key.unique_hashes[index] == 0) {
            continue;
        }
        Shader::Environment& env{*envs[env_index]};
        ++env_index;

        const u32 cfg_offset{static_cast<u32>(env.StartAddress() + sizeof(Shader::ProgramHeader))};
        // Rebuilding the CFG for the dump can throw the same error again; never let that escape
        // the handler, or a single bad shader terminates the emulator instead of skipping a draw.
        try {
            Shader::Maxwell::Flow::CFG cfg(env, pools.flow_block, cfg_offset, index == 0);
            env.Dump(hash, key.unique_hashes[index]);
        } catch (const Shader::Exception&) {
        }
    }
    // Name the programs (S15.60): without them a refused pipeline cannot be found in a shader dump.
    std::string programs;
    for (const u64 unique_hash : key.unique_hashes) {
        if (unique_hash != 0) {
            programs += fmt::format("{}{:016x}", programs.empty() ? "" : " ", unique_hash);
        }
    }
    LOG_ERROR(Render_Vulkan, "{} (graphics pipeline {:016x}, programs {})", exception.what(), key.Hash(), programs);
    NoteRefusal(key, exception.what());
    return nullptr;
}

void PipelineCache::NoteRefusal(const GraphicsPipelineCacheKey& key, const std::string& message) const {
    if (frame_stats == nullptr || !VideoCommon::BackStats::Enabled()) {
        return;
    }
    // The combination of programs (unique_hashes only, not the fixed state), folded FNV-1a style.
    u64 combination = 0xcbf29ce484222325ULL;
    for (const u64 hash : key.unique_hashes) {
        combination = (combination ^ hash) * 0x100000001b3ULL;
    }
    frame_stats->NoteRefusal(message, combination);
}

namespace {
// Graphics pipelines translated on worker threads: what they still cost the GPU thread
// (environments and snapshots, waiting within the budget) and the workers, logged every 10 s.
// Used on the GPU thread only.
class TranslationReport {
public:
    using Duration = std::chrono::steady_clock::duration;

    void Queued(Duration preparation, size_t snapshot_bytes) {
        ++queued;
        preparation_time += preparation;
        copied_bytes += snapshot_bytes;
        LogEvery10Seconds();
    }

    void NotDetached() {
        ++not_detached;
        LogEvery10Seconds();
    }

    void Waited(Duration wait, bool in_time) {
        wait_time += wait;
        if (in_time) {
            ++ready_in_time;
        }
        LogEvery10Seconds();
    }

    void Adopted(Duration build) {
        ++adopted;
        build_time += build;
        LogEvery10Seconds();
    }

private:
    void LogEvery10Seconds() {
        const auto now = std::chrono::steady_clock::now();
        if (now - window < std::chrono::seconds{10}) {
            return;
        }
        const auto ms = [](Duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
        LOG_INFO(Render_Vulkan,
                 "Graphics pipelines translated on workers in the last 10 s: {} queued ({} KiB "
                 "of state copied), {} ready within the wait budget, {} adopted ({:.1f} ms on "
                 "workers), {} built on the GPU thread (texture pool not contiguous); GPU "
                 "thread: {:.1f} ms preparing, {:.1f} ms waiting",
                 queued, copied_bytes / 1024, ready_in_time, adopted, ms(build_time),
                 not_detached, ms(preparation_time), ms(wait_time));
        // Start a new window.
        *this = TranslationReport{};
    }

    u32 queued{};
    u32 not_detached{};
    u32 ready_in_time{};
    u32 adopted{};
    size_t copied_bytes{};
    Duration preparation_time{};
    Duration wait_time{};
    Duration build_time{};
    std::chrono::steady_clock::time_point window{std::chrono::steady_clock::now()};
};

TranslationReport& GetTranslationReport() {
    static TranslationReport report;
    return report;
}
} // Anonymous namespace

std::unique_ptr<GraphicsPipeline> PipelineCache::CreateGraphicsPipeline() {
    // V4.3 (statistics): a graphics build on this thread, by stage; its driver compile is queued to the workers and
    // counted there.
    VideoCommon::ShaderBuildStats::Scope measure{VideoCommon::BackStats::Enabled(),
                                                 VideoCommon::ShaderBuildStats::Event::GraphicsSync};
    measure.AddPrograms(graphics_key.unique_hashes);
    GraphicsEnvironments environments;
    {
        VideoCommon::ShaderBuildStats::StageTimer stage{VideoCommon::ShaderBuildStats::Stage::Environment};
        GetGraphicsEnvironments(environments, graphics_key.unique_hashes);
    }

    main_pools.ReleaseContents();
    auto pipeline{
        CreateGraphicsPipeline(main_pools, graphics_key, environments.Span(), nullptr, true)};
    if (pipeline && !pipeline_cache_filename.empty()) {
        SerializeGraphicsPipeline(graphics_key, std::move(environments.envs));
        QueueVulkanPipelineCacheFlush();
    }
    VideoCommon::BackStats::ShaderBuildDone(measure.Finish(VideoCommon::BackStats::shared.shader_builds));
    return pipeline;
}

void PipelineCache::SerializeGraphicsPipeline(const GraphicsPipelineCacheKey& key,
                                              GraphicsEnvironmentArray envs) {
    serialization_thread.QueueWork([this, key, envs = std::move(envs)] {
        boost::container::static_vector<const GenericEnvironment*, Maxwell::MaxShaderProgram>
            env_ptrs;
        for (size_t index = 0; index < Maxwell::MaxShaderProgram; ++index) {
            if (key.unique_hashes[index] != 0) {
                env_ptrs.push_back(&envs[index]);
            }
        }
        SerializePipeline(key, env_ptrs, pipeline_cache_filename, CACHE_VERSION);
    });
}

// Asynchronous translation of native graphics pipelines (NX2_SHADER_STUTTER.md).
//
// The GPU thread used to translate a new pipeline (Maxwell code to IR to SPIR-V) before its
// draw, ~2-4 ms each. Now it builds the environments, detaches them from the 3D engine (copies
// what translation reads, see GraphicsEnvironment::Detach) and queues the translation and the
// driver compile on translation_workers. It then waits up to translation_wait_budget for the
// result; if the pipeline is not ready by then the draw is skipped, like a draw whose driver
// compile is not done yet, and a later draw adopts the pipeline.
//
// Only native (Switch 2) programs take this path: their code was lowered when the shader cache
// met them, so translation never reads guest memory for instructions. Compute pipelines stay
// synchronous: a skipped dispatch would lose its outputs.
bool PipelineCache::CanTranslateAsynchronously() const {
    if (!use_async_translation || !CanSkipDraw()) {
        return false;
    }
    if (!maxwell3d->GetNativeMacroEngine().native_turing) {
        return false;
    }
    for (size_t index = 0; index < Maxwell::MaxShaderProgram; ++index) {
        if (graphics_key.unique_hashes[index] == 0) {
            continue;
        }
        if (!shader_infos[index] || !shader_infos[index]->lowered_native) {
            return false;
        }
    }
    return true;
}

std::optional<std::future<void>> PipelineCache::QueueGraphicsTranslation() {
    const auto begin = std::chrono::steady_clock::now();
    GraphicsEnvironments environments;
    GetGraphicsEnvironments(environments, graphics_key.unique_hashes);

    size_t snapshot_bytes{};
    for (size_t index = 0; index < Maxwell::MaxShaderProgram; ++index) {
        if (graphics_key.unique_hashes[index] == 0) {
            continue;
        }
        if (!environments.envs[index].Detach(device_memory)) {
            GetTranslationReport().NotDetached();
            return std::nullopt;
        }
        snapshot_bytes += environments.envs[index].SnapshotSizeBytes();
    }

    std::promise<void> done;
    std::future<void> result{done.get_future()};
    translating_graphics.insert(graphics_key);
    translation_workers.QueueWork([this, key = graphics_key, envs = std::move(environments.envs),
                                   done = std::move(done)]() mutable {
        TranslateGraphicsPipeline(key, std::move(envs), std::move(done));
    });
    GetTranslationReport().Queued(std::chrono::steady_clock::now() - begin, snapshot_bytes);
    return result;
}

bool PipelineCache::WaitForGraphicsTranslation(std::future<void>& done) {
    // Waiting only helps when the job starts right away: behind a backlog it would spend the
    // whole budget without getting the pipeline.
    if (translation_wait_budget.count() == 0 ||
        translating_graphics.size() > num_translation_threads) {
        return false;
    }
    const auto begin = std::chrono::steady_clock::now();
    const bool in_time = done.wait_for(translation_wait_budget) == std::future_status::ready;
    GetTranslationReport().Waited(std::chrono::steady_clock::now() - begin, in_time);
    if (!in_time) {
        return false;
    }
    AdoptTranslatedGraphicsPipelines();
    return graphics_cache.contains(graphics_key);
}

void PipelineCache::TranslateGraphicsPipeline(const GraphicsPipelineCacheKey& key,
                                              GraphicsEnvironmentArray envs,
                                              std::promise<void> done) {
    const auto begin = std::chrono::steady_clock::now();
    ShaderPools pools;
    boost::container::static_vector<Shader::Environment*, Maxwell::MaxShaderProgram> env_ptrs;
    for (size_t index = 0; index < Maxwell::MaxShaderProgram; ++index) {
        if (key.unique_hashes[index] != 0) {
            env_ptrs.push_back(&envs[index]);
        }
    }
    std::unique_ptr<GraphicsPipeline> pipeline;
    // V4.3 (statistics): the build on this worker by stage, its driver compile included.
    VideoCommon::ShaderBuildStats::Scope measure{VideoCommon::BackStats::Enabled(),
                                                 VideoCommon::ShaderBuildStats::Event::GraphicsWorker};
    measure.AddPrograms(key.unique_hashes);
    try {
        // Not built in parallel: the driver compile runs here too, so the pipeline can be drawn
        // with as soon as the GPU thread adopts it.
        pipeline = CreateGraphicsPipeline(pools, key, MakeSpan(env_ptrs), nullptr, false);
    } catch (const std::exception& exception) {
        // Shader errors are handled inside; nothing else may end the worker thread.
        LOG_ERROR(Render_Vulkan, "Graphics pipeline translation failed: {}", exception.what());
        NoteRefusal(key, std::string{"translation failed: "} + exception.what());
    }
    VideoCommon::BackStats::ShaderBuildDone(measure.Finish(VideoCommon::BackStats::shared.shader_builds));
    {
        std::scoped_lock lock{translated_mutex};
        translated_graphics.push_back({
            .key = key,
            .pipeline = std::move(pipeline),
            .envs = std::move(envs),
            .build_time = std::chrono::steady_clock::now() - begin,
        });
        num_translated.store(translated_graphics.size(), std::memory_order_release);
    }
    // Signalled after the lock is released: the GPU thread may be waiting to adopt this result.
    done.set_value();
}

void PipelineCache::AdoptTranslatedGraphicsPipelines() {
    std::vector<TranslatedGraphicsPipeline> translated;
    {
        std::scoped_lock lock{translated_mutex};
        translated.swap(translated_graphics);
        num_translated.store(0, std::memory_order_relaxed);
    }
    for (TranslatedGraphicsPipeline& result : translated) {
        translating_graphics.erase(result.key);
        GetTranslationReport().Adopted(result.build_time);
        // What CreateGraphicsPipeline() does after building on the GPU thread.
        if (result.pipeline && !pipeline_cache_filename.empty()) {
            SerializeGraphicsPipeline(result.key, std::move(result.envs));
            QueueVulkanPipelineCacheFlush();
        }
        graphics_cache.emplace(result.key, std::move(result.pipeline));
    }
}

std::unique_ptr<ComputePipeline> PipelineCache::CreateComputePipeline(
    const ComputePipelineCacheKey& key, const ShaderInfo* shader) {
    // V4.3 (statistics): a compute build on this thread, by stage; its driver compile is queued to the workers and
    // counted there (the Vulkan worker waits for it before the dispatch).
    VideoCommon::ShaderBuildStats::Scope measure{VideoCommon::BackStats::Enabled(),
                                                 VideoCommon::ShaderBuildStats::Event::Compute};
    measure.AddProgram(key.unique_hash);
    VideoCommon::ShaderBuildStats::StageTimer env_stage{VideoCommon::ShaderBuildStats::Stage::Environment};
    const GPUVAddr program_base{kepler_compute->regs.code_loc.Address()};
    const auto& qmd{kepler_compute->launch_description};
    ComputeEnvironment env{*kepler_compute, *gpu_memory, program_base, qmd.program_start,
                           shader->lowered_native};
    env.SetCachedSize(shader->size_bytes);
    env_stage.Stop();

    main_pools.ReleaseContents();
    auto pipeline{CreateComputePipeline(main_pools, key, env, nullptr, true)};
    // Inventory 7.9.50 point 8: with the shader dump on, the .env of a native program also keeps the constant buffer
    // words of every storage descriptor (the pointers its bindings take), which the translation may not have read.
    // Only here, with the live environment: a program loaded from the disk cache has a FileEnvironment, which would
    // refuse a word it never recorded. The words are more constant buffer reads of this environment, so the pipeline
    // cache record below keeps them too (same format). Without the dump nothing here runs.
    if (pipeline && Settings::values.dump_guest_shaders && env.HasNativeRegisterCopies()) {
        VideoCommon::ShaderDumpEnv::ReadStorageDescriptorWords(
            pipeline->StorageBufferDescriptors(), qmd.const_buffer_enable_mask.Value(),
            [&env](u32 bank, u32 offset) { (void)env.ReadCbufValue(bank, offset); });
        env.Dump(key.Hash(), key.unique_hash);
    }
    if (pipeline && !pipeline_cache_filename.empty()) {
        serialization_thread.QueueWork([this, key, env_ = std::move(env)] {
            SerializePipeline(key, std::array<const GenericEnvironment*, 1>{&env_},
                              pipeline_cache_filename, CACHE_VERSION);
        });
        QueueVulkanPipelineCacheFlush();
    }
    VideoCommon::BackStats::ShaderBuildDone(measure.Finish(VideoCommon::BackStats::shared.shader_builds));
    return pipeline;
}

std::unique_ptr<ComputePipeline> PipelineCache::CreateComputePipeline(
    ShaderPools& pools, const ComputePipelineCacheKey& key, Shader::Environment& env,
    PipelineStatistics* statistics, bool build_in_parallel) try {
    auto hash = key.Hash();
    if (device.HasBrokenCompute()) {
        LOG_ERROR(Render_Vulkan, "Skipping {:#016x}", hash);
        return nullptr;
    }

    LOG_DEBUG(Render_Vulkan, "{:#016x}", hash);

    // V4.3 (statistics): the translation stage of the build this thread measures, if any (the dump inside it only
    // with dump_guest_shaders).
    VideoCommon::ShaderBuildStats::StageTimer translation_stage{VideoCommon::ShaderBuildStats::Stage::Translation};
    Shader::Maxwell::Flow::CFG cfg{env, pools.flow_block, env.StartAddress()};

    // Dump it before error.
    if (Settings::values.dump_guest_shaders) {
        env.Dump(hash, key.unique_hash);
    }

    auto program{TranslateProgram(pools.inst, pools.block, env, cfg, host_info)};
    translation_stage.Stop();
    // S15-D34: the dump above keeps the program if the translation crashes; this one rewrites it with the constant
    // buffer reads the translation made, which the environment of the first one lacks (54 of 89 in S15.61).
    if (Settings::values.dump_guest_shaders) {
        env.Dump(hash, key.unique_hash);
    }
    if (env.HasNativeRegisterCopies()) {
        // Inventory 7.9.26: a written descriptor without a proven write extent keeps the mark window; say which
        // program and why. This is the only place that has the program's hash. Limited by a pure function, with the
        // process totals in every line.
        VideoCommon::NoteNativeStorageWriteProofs(
            program.info.storage_buffers_descriptors,
            [&key](const Shader::StorageBufferDescriptor& desc, u64 unproven, u64 proven) {
                // The detail is an opcode only for NotAffine (zero is Phi there, and "none" for the other reasons).
                const bool has_opcode = desc.write_proof == Shader::StorageWriteProof::NotAffine;
                LOG_INFO(Render_Vulkan,
                         "[NativeStorage] no proven write extent: program {:016x} descriptor ({}, {:#x}) reason {} "
                         "(IR opcode refused: {}); written descriptors of native programs so far: {} proven, {} not",
                         key.unique_hash, desc.cbuf_index, desc.cbuf_offset,
                         Shader::StorageWriteProofName(desc.write_proof),
                         has_opcode ? Shader::IR::NameOf(static_cast<Shader::IR::Opcode>(desc.write_proof_detail))
                                    : std::string_view{"none"},
                         proven, unproven);
            });
    }
    const VkDriverIdKHR driver_id = device.GetDriverID();
    const bool needs_shared_mem_clamp =
        driver_id == VK_DRIVER_ID_QUALCOMM_PROPRIETARY ||
        driver_id == VK_DRIVER_ID_ARM_PROPRIETARY;
    const u32 max_shared_memory = device.GetMaxComputeSharedMemorySize();
    if (needs_shared_mem_clamp && program.shared_memory_size > max_shared_memory) {
        LOG_WARNING(Render_Vulkan,
                    "Compute shader {:#016x} requests {}KB shared memory but device max is {}KB - clamping",
                    key.unique_hash,
                    program.shared_memory_size / 1024,
                    max_shared_memory / 1024);
        program.shared_memory_size = max_shared_memory;
    }
    VideoCommon::ShaderBuildStats::StageTimer spirv_stage{VideoCommon::ShaderBuildStats::Stage::Spirv};
    const Shader::Profile compute_profile{
        VideoCommon::HostShaderCaps::ComputeProfileFromCaps(device_caps, profile, env.HasNativeRegisterCopies())};
    const std::vector<u32> code{EmitSPIRV(compute_profile, program)};
    spirv_stage.Stop();
    // R4: once per program, after the emission recorded its own degradations.
    VideoCommon::NoteProgramDegradations(program.info, key.unique_hash, env.HasNativeRegisterCopies());
    VideoCommon::ShaderBuildStats::StageTimer module_stage{VideoCommon::ShaderBuildStats::Stage::Module};
    device.SaveShader(code);
    vk::ShaderModule spv_module{BuildShader(device, code)};
    module_stage.Stop();

    // Text log + .spv dump. Same split as the graphics path.
    const bool should_log = GPU::Logging::IsActive();
    const bool should_dump = Settings::values.gpu_log_shader_dumps.GetValue();
    if (should_log || should_dump) {
        const std::string shader_name = fmt::format("shader_{:016x}_compute", key.unique_hash);
        if (should_log) {
            const std::string shader_info = fmt::format("SPIR-V size: {} bytes, hash: {:016x}",
                code.size() * sizeof(u32), key.unique_hash);
            GPU::Logging::GPULogger::GetInstance().LogShaderCompilation(shader_name, shader_info);
        }
        if (should_dump) {
            GPU::Logging::DumpSpirvShader(key.unique_hash,
                                          std::span<const u32>(code.data(), code.size()));
        }
    }

    if (device.HasDebuggingToolAttached()) {
        const auto name{fmt::format("Shader {:016x}", key.unique_hash)};
        spv_module.SetObjectNameEXT(name.c_str());
    }
    Common::ThreadWorker* const thread_worker{build_in_parallel ? &workers : nullptr};
    return std::make_unique<ComputePipeline>(device, scheduler, vulkan_pipeline_cache, descriptor_pool,
                                             guest_descriptor_queue, descriptor_buffer_ring,
                                             thread_worker, statistics,
                                             &shader_notify, program.info, std::move(spv_module),
                                             key.unique_hash, texture_cache.BindlessHeapSetLayout());

} catch (const Shader::Exception& exception) {
    // Name the program: without the key a failed compute pipeline cannot be found in a shader dump.
    LOG_ERROR(Render_Vulkan, "Compute pipeline {:016x} (key hash {:016x}) failed: {}", key.unique_hash, key.Hash(),
              exception.what());
    // S15-D33: the dump above comes after the CFG, so a program the CFG refuses ("Failed to track indirect branch")
    // never reached it. Dump it here, with the constant buffer reads made up to the failure (the code was read
    // whole when the environment was built), so the cloud can translate it as the emulator did.
    if (Settings::values.dump_guest_shaders) {
        try {
            env.Dump(key.Hash(), key.unique_hash);
            LOG_INFO(Render_Vulkan, "Compute program {:016x} dumped after its failure", key.unique_hash);
        } catch (const std::exception& dump_error) {
            LOG_ERROR(Render_Vulkan, "Compute program {:016x} could not be dumped after its failure: {}",
                      key.unique_hash, dump_error.what());
        }
    }
    return nullptr;
}

void PipelineCache::SerializeVulkanPipelineCache(const std::filesystem::path& filename,
                                                 const vk::PipelineCache& pipeline_cache,
                                                 u32 cache_version) try {
    // Write to a temporary file and rename it over the old cache, so a stop in the middle of the
    // write keeps the previous cache instead of leaving an empty file that fails to load.
    const std::filesystem::path temporary{filename.string() + ".tmp"};
    std::ofstream file(temporary, std::ios::binary);
    file.exceptions(std::ifstream::failbit);
    if (!file.is_open()) {
        LOG_ERROR(Common_Filesystem, "Failed to open Vulkan driver pipeline cache file {}",
                  Common::FS::PathToUTF8String(temporary));
        return;
    }
    file.write(VULKAN_CACHE_MAGIC_NUMBER.data(), VULKAN_CACHE_MAGIC_NUMBER.size())
        .write(reinterpret_cast<const char*>(&cache_version), sizeof(cache_version));

    size_t cache_size = 0;
    std::vector<char> cache_data;
    if (pipeline_cache) {
        pipeline_cache.Read(&cache_size, nullptr);
        cache_data.resize(cache_size);
        pipeline_cache.Read(&cache_size, cache_data.data());
    }
    file.write(cache_data.data(), cache_size);
    file.close();

    // RenameFile refuses to overwrite, so drop the old cache first. The temporary file is already
    // complete at this point, so a stop here loses the cache but never leaves a truncated one.
    Common::FS::RemoveFile(filename);
    if (!Common::FS::RenameFile(temporary, filename)) {
        LOG_ERROR(Common_Filesystem, "Failed to replace Vulkan driver pipeline cache file {}",
                  Common::FS::PathToUTF8String(filename));
        return;
    }

    LOG_INFO(Render_Vulkan, "Vulkan driver pipelines cached at: {}",
             Common::FS::PathToUTF8String(filename));

} catch (const std::ios_base::failure& e) {
    LOG_ERROR(Common_Filesystem, "{}", e.what());
    const std::filesystem::path temporary{filename.string() + ".tmp"};
    if (!Common::FS::RemoveFile(temporary)) {
        LOG_ERROR(Common_Filesystem, "Failed to delete Vulkan driver pipeline cache file {}",
                  Common::FS::PathToUTF8String(temporary));
    }
}

vk::PipelineCache PipelineCache::LoadVulkanPipelineCache(const std::filesystem::path& filename,
                                                         u32 expected_cache_version) {
    const auto create_pipeline_cache = [this](size_t data_size, const void* data) {
        VkPipelineCacheCreateInfo pipeline_cache_ci = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .initialDataSize = data_size,
            .pInitialData = data};
        return device.GetLogical().CreatePipelineCache(pipeline_cache_ci);
    };
    try {
        std::ifstream file(filename, std::ios::binary | std::ios::ate);
        if (!file.is_open()) {
            return create_pipeline_cache(0, nullptr);
        }
        file.exceptions(std::ifstream::failbit);
        const auto end{file.tellg()};
        static constexpr size_t header_size =
            VULKAN_CACHE_MAGIC_NUMBER.size() + sizeof(u32);
        if (end < 0 || static_cast<size_t>(end) < header_size) {
            // A stop in the middle of a write used to leave an empty file; recreate it instead of
            // reading past its end.
            file.close();
            LOG_ERROR(Common_Filesystem,
                      "Truncated Vulkan driver pipeline cache file, recreating it");
            Common::FS::RemoveFile(filename);
            return create_pipeline_cache(0, nullptr);
        }
        file.seekg(0, std::ios::beg);

        std::array<char, 8> magic_number;
        u32 cache_version;
        file.read(magic_number.data(), magic_number.size())
            .read(reinterpret_cast<char*>(&cache_version), sizeof(cache_version));
        if (magic_number != VULKAN_CACHE_MAGIC_NUMBER || cache_version != expected_cache_version) {
            file.close();
            if (Common::FS::RemoveFile(filename)) {
                if (magic_number != VULKAN_CACHE_MAGIC_NUMBER) {
                    LOG_ERROR(Common_Filesystem, "Invalid Vulkan driver pipeline cache file");
                }
                if (cache_version != expected_cache_version) {
                    LOG_INFO(Common_Filesystem, "Deleting old Vulkan driver pipeline cache");
                }
            } else {
                LOG_ERROR(Common_Filesystem,
                          "Invalid Vulkan pipeline cache file and failed to delete it in \"{}\"",
                          Common::FS::PathToUTF8String(filename));
            }
            return create_pipeline_cache(0, nullptr);
        }

        const size_t cache_size = static_cast<size_t>(end) - header_size;
        std::vector<char> cache_data(cache_size);
        file.read(cache_data.data(), cache_size);

        LOG_INFO(Render_Vulkan,
                 "Loaded Vulkan driver pipeline cache: {}", Common::FS::PathToUTF8String(filename));

        return create_pipeline_cache(cache_size, cache_data.data());

    } catch (const std::ios_base::failure& e) {
        LOG_ERROR(Common_Filesystem, "{}", e.what());
        if (!Common::FS::RemoveFile(filename)) {
            LOG_ERROR(Common_Filesystem, "Failed to delete Vulkan driver pipeline cache file {}",
                      Common::FS::PathToUTF8String(filename));
        }

        return create_pipeline_cache(0, nullptr);
    }
}

} // namespace Vulkan

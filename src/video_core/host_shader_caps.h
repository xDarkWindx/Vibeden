// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef> // shader_recompiler/stage.h uses size_t without including it

#include "common/common_types.h"
#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/profile.h"
#include "shader_recompiler/stage.h"
#include "video_core/mesh_draw.h"

// The mapping from the Vulkan device to the translator's Shader::Profile and Shader::HostTranslateInfo
// (docs/architecture-plan.md 12.6, R3). It was written inline in the Vulkan PipelineCache constructor and in
// CreateComputePipeline, which the cloud does not compile, and the hidden case of the dumps
// (src/tests/video_core/native_shader_captured.cpp) kept a copy of it that had to agree by hand. Now both call these
// functions: the pipeline cache fills DeviceCaps from the Device getters, one getter per field; the hidden case fills
// it from a facts file of a real machine (docs/reference/host-*/host-facts.txt) through its replica of
// vulkan_device.cpp. This header has no Vulkan include: the few Vulkan values the rules compare with are constants
// below, checked against vulkan_core.h by static_assert in vk_pipeline_cache.cpp.
namespace VideoCommon::HostShaderCaps {

// VkDriverId values the driver rules test (vulkan_core.h).
inline constexpr u32 DriverAmdProprietary = 1;
inline constexpr u32 DriverAmdOpenSource = 2;
inline constexpr u32 DriverMesaRadv = 3;
inline constexpr u32 DriverNvidiaProprietary = 4;
inline constexpr u32 DriverIntelProprietaryWindows = 5;
inline constexpr u32 DriverIntelOpenSourceMesa = 6;
inline constexpr u32 DriverQualcommProprietary = 8;
inline constexpr u32 DriverMesaTurnip = 18;
inline constexpr u32 DriverSamsungProprietary = 21;
// VkShaderStageFlagBits of the stages the profile maps.
inline constexpr u32 VkStageVertex = 0x1;
inline constexpr u32 VkStageTessellationControl = 0x2;
inline constexpr u32 VkStageTessellationEvaluation = 0x4;
inline constexpr u32 VkStageGeometry = 0x8;
inline constexpr u32 VkStageFragment = 0x10;
inline constexpr u32 VkStageCompute = 0x20;
// VK_SHADER_FLOAT_CONTROLS_INDEPENDENCE_ALL.
inline constexpr u32 FloatControlsIndependenceAll = 1;
// NvidiaArchitecture::Arch_Pascal (vulkan_device.h), as a number.
inline constexpr u32 NvidiaArchPascal = 2;
// VK_MAKE_VERSION(512, 672, 0): the Qualcomm driver before it breaks OpVectorExtractDynamic on subgroup masks.
inline constexpr u32 QualcommSubgroupMaskFixedVersion = (512U << 22) | (672U << 12);

/// The device facts the mapping reads, each named after the Device getter that gives it in vk_pipeline_cache.cpp.
struct DeviceCaps {
    u32 driver_id{};                                         ///< GetDriverID
    u32 driver_version{};                                    ///< GetDriverVersion
    bool is_nvidia{};                                        ///< IsNvidia
    u32 nvidia_arch{};                                       ///< GetNvidiaArch, as a number
    u32 supported_spirv{};                                   ///< SupportedSpirvVersion
    bool descriptor_aliasing{};                              ///< IsDescriptorAliasingSupported
    bool int8{};                                             ///< IsInt8Supported
    bool uniform_and_storage_buffer_8bit{};                  ///< IsUniformAndStorageBuffer8BitAccessSupported
    bool storage_buffer_8bit{};                              ///< IsStorageBuffer8BitAccessSupported
    bool int16{};                                            ///< IsShaderInt16Supported
    bool uniform_and_storage_buffer_16bit{};                 ///< IsUniformAndStorageBuffer16BitAccessSupported
    bool storage_buffer_16bit{};                             ///< IsStorageBuffer16BitAccessSupported
    bool int64{};                                            ///< IsShaderInt64Supported
    bool float64{};                                          ///< IsFloat64Supported
    bool float16{};                                          ///< IsFloat16Supported
    bool float_controls{};                                   ///< IsKhrShaderFloatControlsSupported
    // FloatControlProperties(): the two independence enums as numbers, the VkBool32 members as bools.
    u32 denorm_behavior_independence{};                      ///< .denormBehaviorIndependence
    u32 rounding_mode_independence{};                        ///< .roundingModeIndependence
    bool denorm_preserve_float16{};                          ///< .shaderDenormPreserveFloat16
    bool denorm_preserve_float32{};                          ///< .shaderDenormPreserveFloat32
    bool denorm_flush_to_zero_float16{};                     ///< .shaderDenormFlushToZeroFloat16
    bool denorm_flush_to_zero_float32{};                     ///< .shaderDenormFlushToZeroFloat32
    bool signed_zero_inf_nan_preserve_float16{};             ///< .shaderSignedZeroInfNanPreserveFloat16
    bool signed_zero_inf_nan_preserve_float32{};             ///< .shaderSignedZeroInfNanPreserveFloat32
    bool signed_zero_inf_nan_preserve_float64{};             ///< .shaderSignedZeroInfNanPreserveFloat64
    bool workgroup_memory_explicit_layout{};                 ///< IsKhrWorkgroupMemoryExplicitLayoutSupported
    bool workgroup_memory_explicit_layout_8bit{};            ///< IsWorkgroupMemoryExplicitLayout8BitAccessSupported
    bool workgroup_memory_explicit_layout_16bit{};           ///< IsWorkgroupMemoryExplicitLayout16BitAccessSupported
    bool shader_quad_control{};                              ///< IsKhrShaderQuadControlSupported
    bool subgroup_quad{};                                    ///< IsSubgroupFeatureSupported(QUAD)
    bool subgroup_vote{};                                    ///< IsSubgroupFeatureSupported(VOTE)
    bool subgroup_shuffle_relative{};                        ///< IsSubgroupFeatureSupported(SHUFFLE_RELATIVE)
    bool subgroup_arithmetic{};                              ///< IsSubgroupFeatureSupported(ARITHMETIC)
    u32 subgroup_supported_stages{};                         ///< GetSubgroupSupportedStages (VkShaderStageFlags)
    bool subgroup_size_control{};                            ///< IsExtSubgroupSizeControlSupported
    bool guest_warp_size_compute{};                          ///< IsGuestWarpSizeSupported(COMPUTE)
    u32 max_subgroup_size{};                                 ///< GetMaxSubgroupSize
    bool warp_size_potentially_bigger{};                     ///< IsWarpSizePotentiallyBiggerThanGuest
    bool shader_viewport_index_layer{};                      ///< IsExtShaderViewportIndexLayerSupported
    bool nv_viewport_array2{};                               ///< IsNvViewportArray2Supported
    bool formatless_image_load{};                            ///< IsFormatlessImageLoadSupported
    bool demote_to_helper_invocation{};                      ///< IsExtShaderDemoteToHelperInvocationSupported
    bool shader_atomic_int64{};                              ///< IsExtShaderAtomicInt64Supported
    bool shared_int64_atomics{};                             ///< IsSharedInt64AtomicsSupported
    bool image_int64_atomics{};                              ///< IsExtShaderImageAtomicInt64Supported
    bool nv_geometry_shader_passthrough{};                   ///< IsNvGeometryShaderPassthroughSupported
    bool depth_clip_control{};                               ///< IsExtDepthClipControlSupported
    bool must_emulate_scaled_formats{};                      ///< MustEmulateScaledFormats
    bool multi_viewport{};                                   ///< SupportsMultiViewport
    bool transform_feedback_geometry_streams{};              ///< AreTransformFeedbackGeometryStreamsSupported
    bool sampled_image_array_nonuniform_indexing{};          ///< IsSampledImageArrayNonUniformIndexingSupported
    bool storage_image_array_nonuniform_indexing{};          ///< IsStorageImageArrayNonUniformIndexingSupported
    bool uniform_texel_buffer_array_nonuniform_indexing{};   ///< IsUniformTexelBufferArrayNonUniformIndexingSupported
    bool storage_texel_buffer_array_nonuniform_indexing{};   ///< IsStorageTexelBufferArrayNonUniformIndexingSupported
    bool bindless_texture_heap{};                            ///< IsBindlessTextureHeapSupported
    bool conditional_barriers{};                             ///< SupportsConditionalBarriers
    bool null_descriptor{};                                  ///< HasNullDescriptor
    u64 storage_buffer_alignment{};                          ///< GetStorageBufferAlignment
    u32 max_user_clip_distances{};                           ///< GetMaxUserClipDistances
    u32 max_per_stage_descriptor_sampled_images{};           ///< GetMaxPerStageDescriptorSampledImages
    u32 max_per_stage_resources{};                           ///< GetMaxPerStageResources
    u32 max_descriptor_set_samplers{};                       ///< GetMaxDescriptorSetSamplers
    u32 max_descriptor_set_uniform_buffers{};                ///< GetMaxDescriptorSetUniformBuffers
    u32 max_descriptor_set_uniform_buffers_dynamic{};        ///< GetMaxDescriptorSetUniformBuffersDynamic
    u32 max_descriptor_set_storage_buffers{};                ///< GetMaxDescriptorSetStorageBuffers
    u32 max_descriptor_set_storage_buffers_dynamic{};        ///< GetMaxDescriptorSetStorageBuffersDynamic
    u32 max_descriptor_set_sampled_images{};                 ///< GetMaxDescriptorSetSampledImages
    u32 max_descriptor_set_storage_images{};                 ///< GetMaxDescriptorSetStorageImages
    u32 max_descriptor_set_input_attachments{};              ///< GetMaxDescriptorSetInputAttachments
};

/// What the host takes from outside the device: the policies (read by the caller from Core::Policy::Session) and the
/// compute storage buffer limit of the backend's buffer cache. A view, so the mapping reads no global state.
struct HostPolicies {
    bool accept_float_handle_arm{};          ///< texture_handle_float_arm_accept
    Shader::NativeTablePointers native_table_pointers{}; ///< native_table_pointers
    u32 max_compute_storage_buffers{};       ///< VideoCommon::NUM_COMPUTE_STORAGE_BUFFERS on Vulkan
};

/// The profile every Vulkan pipeline is emitted with (the PipelineCache constructor's `profile`).
[[nodiscard]] inline Shader::Profile ProfileFromCaps(const DeviceCaps& caps) {
    const u32 subgroup_stages = caps.subgroup_supported_stages;
    const auto subgroup_stage_bit = [subgroup_stages](u32 flag, Shader::Stage stage) {
        return (subgroup_stages & flag) != 0 ? (1u << static_cast<u32>(stage)) : 0u;
    };
    u32 supported_subgroup_stages{
        subgroup_stage_bit(VkStageVertex, Shader::Stage::VertexA) |
        subgroup_stage_bit(VkStageVertex, Shader::Stage::VertexB) |
        subgroup_stage_bit(VkStageTessellationControl, Shader::Stage::TessellationControl) |
        subgroup_stage_bit(VkStageTessellationEvaluation, Shader::Stage::TessellationEval) |
        subgroup_stage_bit(VkStageGeometry, Shader::Stage::Geometry) |
        subgroup_stage_bit(VkStageFragment, Shader::Stage::Fragment) |
        subgroup_stage_bit(VkStageCompute, Shader::Stage::Compute) |
        // S15.74 (Frizti/Fritchii fritchii-v5.8.4 4f5c531): task and mesh programs read their lane and vote across the
        // warp like compute ones. Without these two bits the backend emitted the lane as the constant 0 for all 32
        // invocations, so a mesh program wrote only the vertices of lane 0 (the Ocarina's wedges).
        MeshDraw::ProfileSubgroupStages(subgroup_stages)};
    static_assert(MeshDraw::TaskStageNumber == static_cast<u32>(Shader::Stage::Task));
    static_assert(MeshDraw::MeshStageNumber == static_cast<u32>(Shader::Stage::Mesh));
    const u32 driver_id = caps.driver_id;
    if (driver_id == DriverMesaTurnip) {
        supported_subgroup_stages &= ~(1u << static_cast<u32>(Shader::Stage::Geometry));
    }
    // Only ComputePipeline chains requiredSubgroupSize = 32 (for programs with warp operations, which every
    // program that relies on this bit has); graphics pipelines leave it unchained, so no graphics stage is listed.
    const u32 required_guest_warp_size_stages{caps.subgroup_size_control && caps.guest_warp_size_compute
                                                  ? 1u << static_cast<u32>(Shader::Stage::Compute)
                                                  : 0u};
    return Shader::Profile{
        .supported_spirv = caps.supported_spirv,
        .unified_descriptor_binding = true,
        .support_descriptor_aliasing = caps.descriptor_aliasing,
        .support_int8 = caps.int8,
        .support_uniform_and_storage_buffer_8bit = caps.uniform_and_storage_buffer_8bit,
        .support_storage_buffer_8bit = caps.storage_buffer_8bit,
        .support_int16 = caps.int16,
        .support_uniform_and_storage_buffer_16bit = caps.uniform_and_storage_buffer_16bit,
        .support_storage_buffer_16bit = caps.storage_buffer_16bit,
        .support_int64 = caps.int64,
        .support_vertex_instance_id = false,
        .support_float_controls = caps.float_controls,
        .support_separate_denorm_behavior = caps.denorm_behavior_independence == FloatControlsIndependenceAll,
        .support_separate_rounding_mode = caps.rounding_mode_independence == FloatControlsIndependenceAll,
        .support_fp16_denorm_preserve = caps.denorm_preserve_float16,
        .support_fp32_denorm_preserve = caps.denorm_preserve_float32,
        .support_fp16_denorm_flush = caps.denorm_flush_to_zero_float16,
        .support_fp32_denorm_flush = caps.denorm_flush_to_zero_float32,
        .support_fp16_signed_zero_nan_preserve = caps.signed_zero_inf_nan_preserve_float16,
        .support_fp32_signed_zero_nan_preserve = caps.signed_zero_inf_nan_preserve_float32,
        .support_fp64_signed_zero_nan_preserve = caps.signed_zero_inf_nan_preserve_float64,
        .support_explicit_workgroup_layout = caps.workgroup_memory_explicit_layout,
        .support_workgroup_layout_8bit_access = caps.workgroup_memory_explicit_layout_8bit,
        .support_workgroup_layout_16bit_access = caps.workgroup_memory_explicit_layout_16bit,
        .support_shader_quad_control = caps.shader_quad_control,
        .support_quad_shuffles = caps.subgroup_quad,
        .support_vote = caps.subgroup_vote,
        .support_shuffle_relative = caps.subgroup_shuffle_relative,
        .supported_subgroup_stages = supported_subgroup_stages,
        .support_viewport_index_layer_non_geometry = caps.shader_viewport_index_layer,
        .support_viewport_mask = caps.nv_viewport_array2,
        .support_typeless_image_loads = caps.formatless_image_load,
        .support_demote_to_helper_invocation = caps.demote_to_helper_invocation,
        .support_int64_atomics = caps.shader_atomic_int64,
        .support_shared_int64_atomics = caps.shared_int64_atomics,
        .support_image_int64_atomics = caps.image_int64_atomics,
        .support_derivative_control = true,
        .support_geometry_shader_passthrough = caps.nv_geometry_shader_passthrough,
        .support_native_ndc = caps.depth_clip_control,
        .support_scaled_attributes = !caps.must_emulate_scaled_formats,
        .support_multi_viewport = caps.multi_viewport,
        .support_geometry_streams = caps.transform_feedback_geometry_streams,
        .support_sampled_image_array_nonuniform_indexing = caps.sampled_image_array_nonuniform_indexing,
        .support_storage_image_array_nonuniform_indexing = caps.storage_image_array_nonuniform_indexing,
        .support_uniform_texel_buffer_array_nonuniform_indexing = caps.uniform_texel_buffer_array_nonuniform_indexing,
        .support_storage_texel_buffer_array_nonuniform_indexing = caps.storage_texel_buffer_array_nonuniform_indexing,
        .support_bindless_texture_heap = caps.bindless_texture_heap,

        .warp_size_potentially_larger_than_guest = caps.warp_size_potentially_bigger,

        .lower_left_origin_mode = false,
        .need_declared_frag_colors = false,
        .need_gather_subpixel_offset = driver_id == DriverAmdProprietary || driver_id == DriverAmdOpenSource ||
                                       driver_id == DriverMesaRadv || driver_id == DriverIntelProprietaryWindows ||
                                       driver_id == DriverIntelOpenSourceMesa ||
                                       driver_id == DriverQualcommProprietary || driver_id == DriverMesaTurnip,

        .has_broken_spirv_clamp = driver_id == DriverIntelProprietaryWindows,
        .has_broken_spirv_position_input = driver_id == DriverQualcommProprietary,
        .has_broken_unsigned_image_offsets = false,
        .has_broken_signed_operations = false,
        .has_broken_fp16_float_controls = driver_id == DriverNvidiaProprietary,
        .has_broken_fp32_denorm_flush = driver_id == DriverQualcommProprietary,
        .ignore_nan_fp_comparisons = false,
        .has_broken_spirv_subgroup_mask_vector_extract_dynamic =
            driver_id == DriverQualcommProprietary && caps.driver_version < QualcommSubgroupMaskFixedVersion,
        .has_broken_spirv_subgroup_shuffle = driver_id == DriverQualcommProprietary,
        .max_subgroup_size = caps.max_subgroup_size,
        .required_guest_warp_size_stages = required_guest_warp_size_stages,
        .has_broken_robust = caps.is_nvidia && caps.nvidia_arch <= NvidiaArchPascal,
        .min_ssbo_alignment = caps.storage_buffer_alignment,
        .max_user_clip_distances = caps.max_user_clip_distances,
    };
}

/// What the translator may assume of the host (the PipelineCache constructor's `host_info`), from the device, the
/// profile ProfileFromCaps gave it and the policies, ApplyDescriptorLimitPolicy included.
[[nodiscard]] inline Shader::HostTranslateInfo HostFromCaps(const DeviceCaps& caps, const Shader::Profile& profile,
                                                           const HostPolicies& policies) {
    const u32 driver_id = caps.driver_id;
    Shader::HostTranslateInfo host_info{
        .min_ssbo_alignment = caps.storage_buffer_alignment,
        .max_per_stage_descriptor_sampled_images = caps.max_per_stage_descriptor_sampled_images,
        .max_per_stage_resources = caps.max_per_stage_resources,
        .max_descriptor_set_samplers = caps.max_descriptor_set_samplers,
        .max_descriptor_set_uniform_buffers = caps.max_descriptor_set_uniform_buffers,
        .max_descriptor_set_uniform_buffers_dynamic = caps.max_descriptor_set_uniform_buffers_dynamic,
        .max_descriptor_set_storage_buffers = caps.max_descriptor_set_storage_buffers,
        .max_descriptor_set_storage_buffers_dynamic = caps.max_descriptor_set_storage_buffers_dynamic,
        .max_descriptor_set_sampled_images = caps.max_descriptor_set_sampled_images,
        .max_descriptor_set_storage_images = caps.max_descriptor_set_storage_images,
        .max_descriptor_set_input_attachements = caps.max_descriptor_set_input_attachments,
        .support_float64 = caps.float64,
        .support_float16 = caps.float16,
        .support_int64 = caps.int64,
        .needs_demote_reorder = driver_id == DriverAmdProprietary || driver_id == DriverAmdOpenSource ||
                                driver_id == DriverSamsungProprietary,
        .support_snorm_render_buffer = true,
        .support_viewport_index_layer = caps.shader_viewport_index_layer,
        .support_viewport_mask = caps.nv_viewport_array2,
        .support_geometry_shader_passthrough = caps.nv_geometry_shader_passthrough,
        .support_conditional_barrier = caps.conditional_barriers,
        .single_lane_geometry_subgroups = !profile.SupportsSubgroupStage(Shader::Stage::Geometry),
        .support_buffer_texture_handles = profile.support_sampled_image_array_nonuniform_indexing,
        .support_null_descriptor = caps.null_descriptor,
        .accept_float_handle_arm = policies.accept_float_handle_arm,
        // Policy native_table_pointers (inventory 7.9.42 and 7.9.46): storage buffers behind a pointer table or in a
        // pointer array.
        .native_table_pointers = policies.native_table_pointers,
        // Inventory 7.9.46 and 7.9.50 (M17 phase 2, stage B): the compute storage buffers the buffer cache binds, 128 on
        // Vulkan; the translator budgets the phase 2 candidates in it and counts what does not fit.
        .max_compute_storage_buffers = policies.max_compute_storage_buffers,
        .support_byte_addressed_r16 = true,
        .support_dynamic_pointer_pool = true,
        .support_bindless_texture_heap = caps.bindless_texture_heap,
    };
    host_info.ApplyDescriptorLimitPolicy();
    return host_info;
}

/// The profile a compute pipeline is emitted with (CreateComputePipeline's `compute_profile`): ballot reductions for a
/// program with native register copies on NVIDIA with arithmetic subgroup operations.
[[nodiscard]] inline Shader::Profile ComputeProfileFromCaps(const DeviceCaps& caps, const Shader::Profile& profile,
                                                            bool has_native_register_copies) {
    Shader::Profile compute_profile = profile;
    compute_profile.prefer_subgroup_ballot_reduction =
        has_native_register_copies && caps.is_nvidia && caps.subgroup_arithmetic;
    return compute_profile;
}

} // namespace VideoCommon::HostShaderCaps

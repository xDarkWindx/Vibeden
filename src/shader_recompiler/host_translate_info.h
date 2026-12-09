// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "common/common_types.h"

namespace Shader {

/// Policy native_table_pointers (docs/gpu-contract-inventory.md 7.9.42 and 7.9.46), as the host passes it: what a
/// native program's global accesses through loaded or dynamically indexed pointers bind. The values are those of
/// Core::Policy::NativeTablePointers.
enum class NativeTablePointers : u8 {
    Off = 0,    ///< nothing: those accesses stay global without a buffer, as before 7.9.42
    Direct = 1, ///< phase 1: the entry of a table whose holder is a constant buffer word (any stage)
    Bind = 2,   ///< phases 1 and 2: also pointer arrays and tables behind a phi, a select or an array slot (compute)
};

// Try to keep entries here to a minimum
// They can accidentally change the cached information in a shader

/// Misc information about the host
struct HostTranslateInfo {
    static constexpr u32 DEFAULT_DESCRIPTOR_LIMIT = 1024;

    u64 min_ssbo_alignment{};            ///< Minimum alignment supported by the device for SSBOs
    u32 max_per_stage_descriptor_sampled_images{}; ///< maximum sampled descriptors per stage
    u32 max_per_stage_resources{};                 ///< maximum resources per stage
    u32 max_descriptor_set_samplers{};
    u32 max_descriptor_set_uniform_buffers{};
    u32 max_descriptor_set_uniform_buffers_dynamic{};
    u32 max_descriptor_set_storage_buffers{};
    u32 max_descriptor_set_storage_buffers_dynamic{};
    u32 max_descriptor_set_sampled_images{};
    u32 max_descriptor_set_storage_images{};
    u32 max_descriptor_set_input_attachements{};
    bool support_float64{};      ///< True when the device supports 64-bit floats
    bool support_float16{};      ///< True when the device supports 16-bit floats
    bool support_int64{};        ///< True when the device supports 64-bit integers
    bool needs_demote_reorder{}; ///< True when the device needs DemoteToHelperInvocation reordered
    bool support_snorm_render_buffer{};  ///< True when the device supports SNORM render buffers
    bool support_viewport_index_layer{}; ///< True when the device supports gl_Layer in VS
    bool support_viewport_mask{};
    bool support_geometry_shader_passthrough{}; ///< True when the device supports geometry
                                                ///< passthrough shaders
    bool support_conditional_barrier{}; ///< True when the device supports barriers in conditional
                                        ///< control flow
    bool single_lane_geometry_subgroups{};
    bool support_buffer_texture_handles{};
    /// The most elements a buffer-backed texture table may have when its record index is not the same for the whole
    /// draw (docs/native-shader-gaps.md S13.28); a bigger one is refused and counted. The Fortune's Weave tables have
    /// about 2.4 thousand, the Ocarina one 180 thousand.
    u32 max_buffer_texture_elements{16384};
    /// The host binds a typed null view (Vulkan nullDescriptor). Buffer-backed array and depth-compare sampling need it
    /// (docs/native-shader-gaps.md S13.11): a table slot whose view cannot serve the form binds that null view.
    bool support_null_descriptor{};
    /// Policy texture_handle_float_arm=accept (native-shader-gaps.md S15.21, S15.25, a declared mitigation): a handle Phi
    /// whose one unproven arm is a listed arithmetic or depth-compare sample result resolves to the other arms' handle.
    bool accept_float_handle_arm{};
    /// Policy native_table_pointers (docs/gpu-contract-inventory.md 7.9.42, M17 phase 1; 7.9.46, phase 2): from Direct
    /// on, a native program's global access through a pointer loaded from a table a constant buffer pointer points to
    /// binds the table entry as a storage buffer (Shader::StorageBufferDescriptor::indirect_offset); with Bind, a native
    /// compute program also binds the slots of pointer arrays read at a computed constant buffer offset and the entries
    /// of tables whose holder is behind a phi, a select or such a slot. Off unless the host says (the backend must read
    /// the entry through the holder's buffer: SPIR-V only).
    NativeTablePointers native_table_pointers{NativeTablePointers::Off};
    /// Inventory 7.9.46 (M17 phase 2): the storage buffers the host binds for one compute program, at most
    /// Info::MAX_SSBOS; zero is Info::MAX_GRAPHICS_SSBOS. The pipeline caches pass the buffer cache's compute limit.
    u32 max_compute_storage_buffers{};
    /// True when the host supports packed 2xR16_FLOAT shadow backing for byte-addressed B32 compute image stores.
    bool support_byte_addressed_r16{};
    /// True when the host supports runtime-coalesced dynamic pointer array pools (metadata UBO + pooled SSBOs).
    bool support_dynamic_pointer_pool{};
    /// True when the host provides the Set 1 global bindless sampled-image/sampler heap for unresolved handles.
    bool support_bindless_texture_heap{};

    void ApplyDescriptorLimitPolicy() noexcept {
        if (min_ssbo_alignment == 0) {
            min_ssbo_alignment = 1;
        }
        ApplyDescriptorLimitFallback(max_per_stage_descriptor_sampled_images);
        ApplyDescriptorLimitFallback(max_per_stage_resources);
        ApplyDescriptorLimitFallback(max_descriptor_set_samplers);
        ApplyDescriptorLimitFallback(max_descriptor_set_uniform_buffers);
        ApplyDescriptorLimitFallback(max_descriptor_set_uniform_buffers_dynamic);
        ApplyDescriptorLimitFallback(max_descriptor_set_storage_buffers);
        ApplyDescriptorLimitFallback(max_descriptor_set_storage_buffers_dynamic);
        ApplyDescriptorLimitFallback(max_descriptor_set_sampled_images);
        ApplyDescriptorLimitFallback(max_descriptor_set_storage_images);
        ApplyDescriptorLimitFallback(max_descriptor_set_input_attachements);
    }

private:
    static void ApplyDescriptorLimitFallback(u32& limit) noexcept {
        if (limit == 0) {
            limit = DEFAULT_DESCRIPTOR_LIMIT;
        }
    }
};

} // namespace Shader

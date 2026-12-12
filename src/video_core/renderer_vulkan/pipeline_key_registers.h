// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>

#include "common/common_types.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/renderer_vulkan/fixed_pipeline_state.h"

// docs/draw-path-plan.md 18.2 item 1: the registers that FixedPipelineState::Refresh (fixed_pipeline_state.cpp) and its
// sub-blocks read, taken line by line from that function, including every register behind the three sub-blocks that
// have flags of their own (VertexInput, ViewportSwizzles, Blending): the shortcut honours none of those flags, it uses
// its own. Whole structures are listed where Refresh reads some of their fields (a write to any field sets the flag:
// a superset only costs a refresh). A register that Refresh reads and is not here is a defect that the self-check of the
// draw shortcuts (full statistics level) counts; the test (src/tests/video_core/pipeline_key_registers.cpp) checks that
// every listed method sets the flag.
//
// Not registers, and so compared by value by PipelineCache::CurrentGraphicsPipeline: the draw topology
// (maxwell3d.draw_manager.draw_state.topology, read for the topology bits and for depth_bias_enable) and
// Settings::values.use_squashed_iterated_blend (BlendingAttachment::Refresh). Constant after the cache is built, so not
// compared: DynamicFeatures (set in the PipelineCache constructor) and the driver id and version. The 3D engine itself
// is compared by address (a channel change). `engine_state` (app_stage) is a hint set around HLE macros: compared by
// value too.
namespace Vulkan::PipelineKeyRegisters {

using Tegra::Engines::Maxwell3D;

struct Range {
    std::size_t first;
    std::size_t count;
};

#define PIPELINE_KEY_REGISTER(field)                                                                                   \
    Range {                                                                                                            \
        MAXWELL3D_REG_INDEX(field), sizeof(Maxwell3D::Regs::field) / sizeof(u32)                                       \
    }

inline constexpr std::array kRanges{
    // The first block of Refresh.
    PIPELINE_KEY_REGISTER(transform_feedback_enabled),
    PIPELINE_KEY_REGISTER(depth_mode),
    PIPELINE_KEY_REGISTER(polygon_mode_front),
    PIPELINE_KEY_REGISTER(tessellation),
    Range{MAXWELL3D_REG_INDEX(pipelines) +
              static_cast<std::size_t>(Maxwell3D::Regs::ShaderType::TessellationInit) *
                  (sizeof(Maxwell3D::Regs::Pipeline) / sizeof(u32)),
          1},
    Range{MAXWELL3D_REG_INDEX(pipelines) +
              static_cast<std::size_t>(Maxwell3D::Regs::ShaderType::Tessellation) *
                  (sizeof(Maxwell3D::Regs::Pipeline) / sizeof(u32)),
          1},
    PIPELINE_KEY_REGISTER(patch_vertices),
    PIPELINE_KEY_REGISTER(anti_alias_samples_mode),
    PIPELINE_KEY_REGISTER(blend), // ComputeAttachment0DualSourceBlend and BlendingAttachment::Refresh (blend.enable too)
    PIPELINE_KEY_REGISTER(blend_per_target),
    PIPELINE_KEY_REGISTER(blend_per_target_enabled),
    PIPELINE_KEY_REGISTER(iterated_blend),
    // The second block.
    PIPELINE_KEY_REGISTER(alpha_test_enabled),
    PIPELINE_KEY_REGISTER(alpha_test_func),
    PIPELINE_KEY_REGISTER(alpha_test_ref),
    PIPELINE_KEY_REGISTER(mandated_early_z),
    PIPELINE_KEY_REGISTER(zeta_enable),
    PIPELINE_KEY_REGISTER(zeta),
    PIPELINE_KEY_REGISTER(window_origin),
    PIPELINE_KEY_REGISTER(provoking_vertex),
    PIPELINE_KEY_REGISTER(conservative_raster_enable),
    PIPELINE_KEY_REGISTER(line_anti_alias_enable),
    PIPELINE_KEY_REGISTER(anti_alias_alpha_control),
    PIPELINE_KEY_REGISTER(depth_bounds),
    PIPELINE_KEY_REGISTER(line_stipple_params),
    PIPELINE_KEY_REGISTER(rt),
    PIPELINE_KEY_REGISTER(point_size),
    // VertexInput sub-block (attribute formats, instancing, divisors) and the strides of DynamicState::Refresh.
    // vertex_streams is handled per-word in Fill/IsListed so address_high/address_low writes do not dirty PipelineKey.
    PIPELINE_KEY_REGISTER(vertex_attrib_format),
    PIPELINE_KEY_REGISTER(vertex_stream_instances),
    // ViewportSwizzles sub-block.
    PIPELINE_KEY_REGISTER(viewport_transform),
    // DynamicState::Refresh, Refresh2, Refresh3.
    PIPELINE_KEY_REGISTER(gl_front_face),
    PIPELINE_KEY_REGISTER(stencil_front_op),
    PIPELINE_KEY_REGISTER(stencil_back_op),
    PIPELINE_KEY_REGISTER(stencil_two_side_enable),
    PIPELINE_KEY_REGISTER(stencil_enable),
    PIPELINE_KEY_REGISTER(depth_write_enabled),
    PIPELINE_KEY_REGISTER(depth_bounds_enable),
    PIPELINE_KEY_REGISTER(depth_test_enable),
    PIPELINE_KEY_REGISTER(depth_test_func),
    PIPELINE_KEY_REGISTER(gl_cull_face),
    PIPELINE_KEY_REGISTER(gl_cull_test_enabled),
    PIPELINE_KEY_REGISTER(logic_op),
    PIPELINE_KEY_REGISTER(polygon_offset_point_enable),
    PIPELINE_KEY_REGISTER(polygon_offset_line_enable),
    PIPELINE_KEY_REGISTER(polygon_offset_fill_enable),
    PIPELINE_KEY_REGISTER(rasterize_enable),
    PIPELINE_KEY_REGISTER(primitive_restart),
    PIPELINE_KEY_REGISTER(viewport_clip_control),
    PIPELINE_KEY_REGISTER(line_stipple_enable),
    // Blending sub-block.
    PIPELINE_KEY_REGISTER(color_mask_common),
    PIPELINE_KEY_REGISTER(color_mask),
    // Transform feedback state (RefreshXfbState).
    PIPELINE_KEY_REGISTER(transform_feedback),
    PIPELINE_KEY_REGISTER(stream_out_layout),
};

#undef PIPELINE_KEY_REGISTER

/// Puts `flag` in `table` (one of the dirty tables of the 3D engine) for every listed method.
template <typename Table>
constexpr void Fill(Table& table, u8 flag) {
    for (const Range& range : kRanges) {
        for (std::size_t method = range.first; method < range.first + range.count; ++method) {
            table[method] = flag;
        }
    }
    // FixedPipelineState::Refresh reads only word 0 (stride) and word 3 (frequency) of each VertexStream, never
    // address_high (word 1) or address_low (word 2).
    constexpr std::size_t vs_base = MAXWELL3D_REG_INDEX(vertex_streams);
    constexpr std::size_t vs_words = sizeof(Maxwell3D::Regs::VertexStream) / sizeof(u32);
    static_assert(vs_words == 4);
    for (std::size_t i = 0; i < Maxwell3D::Regs::NumVertexArrays; ++i) {
        table[vs_base + i * vs_words + 0] = flag;
        table[vs_base + i * vs_words + 3] = flag;
    }
}

[[nodiscard]] constexpr bool IsListed(std::size_t method) noexcept {
    for (const Range& range : kRanges) {
        if (method >= range.first && method < range.first + range.count) {
            return true;
        }
    }
    constexpr std::size_t vs_base = MAXWELL3D_REG_INDEX(vertex_streams);
    constexpr std::size_t vs_words = sizeof(Maxwell3D::Regs::VertexStream) / sizeof(u32);
    constexpr std::size_t vs_end = vs_base + Maxwell3D::Regs::NumVertexArrays * vs_words;
    if (method >= vs_base && method < vs_end) {
        const std::size_t word = (method - vs_base) % vs_words;
        return word == 0 || word == 3;
    }
    return false;
}

/// Dynamic-feature-aware table fill: marks only the register words FixedPipelineState::Refresh actually reads for
/// `features` (and omits vertex_attrib_format when has_dynamic_vertex_input is true, because PipelineCache patches
/// attribute_types directly on Dirty::VertexInput). Keeps Fill() conservative for callers without DynamicFeatures.
template <typename Table>
inline void FillDynamic(Table& table, u8 flag, const DynamicFeatures& features) {
    const auto mark = [&](std::size_t first, std::size_t count) {
        for (std::size_t m = first; m < first + count; ++m) {
            table[m] = flag;
        }
    };
#define PKD_REG(field)                                                                                                 \
    mark(MAXWELL3D_REG_INDEX(field), sizeof(static_cast<const Maxwell3D::Regs*>(nullptr)->field) / sizeof(u32))

    // Always read by FixedPipelineState::Refresh.
    PKD_REG(transform_feedback_enabled);
    PKD_REG(depth_mode);
    PKD_REG(polygon_mode_front);
    PKD_REG(tessellation);
    mark(MAXWELL3D_REG_INDEX(pipelines) +
             static_cast<std::size_t>(Maxwell3D::Regs::ShaderType::TessellationInit) *
                 (sizeof(Maxwell3D::Regs::Pipeline) / sizeof(u32)),
         1);
    mark(MAXWELL3D_REG_INDEX(pipelines) +
             static_cast<std::size_t>(Maxwell3D::Regs::ShaderType::Tessellation) *
                 (sizeof(Maxwell3D::Regs::Pipeline) / sizeof(u32)),
         1);
    PKD_REG(patch_vertices);
    PKD_REG(anti_alias_samples_mode);
    PKD_REG(blend); // ComputeAttachment0DualSourceBlend (and blend.enable[])
    PKD_REG(blend_per_target_enabled);
    PKD_REG(blend_per_target[0]); // ComputeAttachment0DualSourceBlend reads slot 0 only
    PKD_REG(alpha_test_enabled);
    PKD_REG(alpha_test_func);
    PKD_REG(alpha_test_ref);
    PKD_REG(mandated_early_z);
    PKD_REG(zeta_enable);
    // Whole zeta and rt structures, as in Fill: Refresh reads only their format words, but with the format words alone
    // the EXP52/55 shortcut kept a stale color_formats[0] (NONE against the register's format) on the PC AMD (RX,
    // EDS2, dynamic vertex input) and Fortune's Weave lost its sun light and shadows (bisected to aee35175). Which write
    // reaches the format without its own word raising the flag is not found yet; the writes of the other words do.
    PKD_REG(zeta);
    PKD_REG(window_origin);
    PKD_REG(provoking_vertex);
    PKD_REG(conservative_raster_enable);
    PKD_REG(line_anti_alias_enable);
    PKD_REG(anti_alias_alpha_control);
    PKD_REG(line_stipple_params);
    PKD_REG(point_size);
    PKD_REG(transform_feedback);
    PKD_REG(stream_out_layout);

    PKD_REG(rt); // whole structures: see zeta above

    // Per-slot swizzle word of each viewport transform (skip scale_x/y/z and translate_x/y/z).
    constexpr std::size_t vp_words = sizeof(Maxwell3D::Regs::ViewportTransform) / sizeof(u32);
    constexpr std::size_t vp_swizzle_base = MAXWELL3D_REG_INDEX(viewport_transform[0].swizzle);
    for (std::size_t i = 0; i < Maxwell3D::Regs::NumViewports; ++i) {
        table[vp_swizzle_base + i * vp_words] = flag;
    }

    constexpr std::size_t vs_base = MAXWELL3D_REG_INDEX(vertex_streams);
    constexpr std::size_t vs_words = sizeof(Maxwell3D::Regs::VertexStream) / sizeof(u32);
    static_assert(vs_words == 4);

    if (!features.has_dynamic_vertex_input) {
        PKD_REG(vertex_attrib_format);
        PKD_REG(vertex_stream_instances);
        for (std::size_t i = 0; i < Maxwell3D::Regs::NumVertexArrays; ++i) {
            table[vs_base + i * vs_words + 3] = flag;
        }
    }

    if (!features.has_extended_dynamic_state) {
        PKD_REG(gl_front_face);
        PKD_REG(stencil_front_op);
        PKD_REG(stencil_back_op);
        PKD_REG(stencil_two_side_enable);
        PKD_REG(stencil_enable);
        PKD_REG(depth_write_enabled);
        PKD_REG(depth_bounds_enable);
        PKD_REG(depth_test_enable);
        PKD_REG(depth_test_func);
        PKD_REG(gl_cull_face);
        PKD_REG(gl_cull_test_enabled);
        for (std::size_t i = 0; i < Maxwell3D::Regs::NumVertexArrays; ++i) {
            table[vs_base + i * vs_words + 0] = flag;
        }
    }

    if (!features.has_extended_dynamic_state_2_logic_op) {
        PKD_REG(logic_op);
        if (!features.has_extended_dynamic_state_2) {
            PKD_REG(polygon_offset_point_enable);
            PKD_REG(polygon_offset_line_enable);
            PKD_REG(polygon_offset_fill_enable);
            PKD_REG(rasterize_enable);
            PKD_REG(primitive_restart);
        }
    }

    if (!features.has_extended_dynamic_state_3_blend) {
        PKD_REG(blend_per_target);
        PKD_REG(iterated_blend);
        PKD_REG(color_mask_common);
        PKD_REG(color_mask);
    }

    if (!features.has_dynamic_state3_logic_op_enable) {
        PKD_REG(logic_op);
    }
    if (!features.has_dynamic_state3_depth_clamp_enable) {
        PKD_REG(viewport_clip_control);
    }
    if (!features.has_dynamic_state3_line_stipple_enable) {
        PKD_REG(line_stipple_enable);
    }

#undef PKD_REG
}

} // namespace Vulkan::PipelineKeyRegisters

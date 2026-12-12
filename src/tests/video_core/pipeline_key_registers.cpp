// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 18.2 item 1: the table of registers behind the pipeline key shortcut. Run by
// tools/pipeline-key-harness and by the emulator's test target.

#include <cstddef>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/renderer_vulkan/pipeline_key_registers.h"

namespace PKR = Vulkan::PipelineKeyRegisters;
using Tegra::Engines::Maxwell3D;

namespace {
// offsetof cannot name an element, so the last word of an array is its first word plus its size.
#define LAST_REGISTER(field) (MAXWELL3D_REG_INDEX(field) + sizeof(Maxwell3D::Regs::field) / sizeof(u32) - 1)
} // namespace

TEST_CASE("pipeline key registers: every listed method sets the flag and nothing else does", "[pipeline-key]") {
    constexpr u8 flag = 77;
    std::vector<u8> table(Maxwell3D::Regs::NUM_REGS, 0);
    PKR::Fill(table, flag);
    std::size_t listed = 0;
    for (std::size_t method = 0; method < table.size(); ++method) {
        INFO(method);
        CHECK((table[method] == flag) == PKR::IsListed(method));
        listed += table[method] == flag ? 1 : 0;
    }
    CHECK(listed > 100);
    for (const PKR::Range& range : PKR::kRanges) {
        CHECK(range.count >= 1);
        CHECK(range.first + range.count <= Maxwell3D::Regs::NUM_REGS);
    }
}

TEST_CASE("pipeline key registers: the registers FixedPipelineState::Refresh reads are listed", "[pipeline-key]") {
    // One method per field that Refresh reads (the last element of arrays included), not an exhaustive copy of the table:
    // the self-check at run time is what proves the list complete.
    const std::size_t must_be_listed[] = {
        MAXWELL3D_REG_INDEX(transform_feedback_enabled),
        MAXWELL3D_REG_INDEX(depth_mode),
        MAXWELL3D_REG_INDEX(polygon_mode_front),
        MAXWELL3D_REG_INDEX(tessellation.params),
        MAXWELL3D_REG_INDEX(tessellation.lod),
        MAXWELL3D_REG_INDEX(pipelines) +
            static_cast<std::size_t>(Maxwell3D::Regs::ShaderType::TessellationInit) *
                (sizeof(Maxwell3D::Regs::Pipeline) / sizeof(u32)),
        MAXWELL3D_REG_INDEX(pipelines) +
            static_cast<std::size_t>(Maxwell3D::Regs::ShaderType::Tessellation) *
                (sizeof(Maxwell3D::Regs::Pipeline) / sizeof(u32)),
        MAXWELL3D_REG_INDEX(patch_vertices),
        MAXWELL3D_REG_INDEX(anti_alias_samples_mode),
        MAXWELL3D_REG_INDEX(blend.enable),
        MAXWELL3D_REG_INDEX(blend.color_source),
        MAXWELL3D_REG_INDEX(blend_per_target),
        MAXWELL3D_REG_INDEX(blend_per_target_enabled),
        MAXWELL3D_REG_INDEX(iterated_blend.enable),
        MAXWELL3D_REG_INDEX(alpha_test_enabled),
        MAXWELL3D_REG_INDEX(alpha_test_func),
        MAXWELL3D_REG_INDEX(alpha_test_ref),
        MAXWELL3D_REG_INDEX(mandated_early_z),
        MAXWELL3D_REG_INDEX(zeta_enable),
        MAXWELL3D_REG_INDEX(zeta),
        MAXWELL3D_REG_INDEX(window_origin),
        MAXWELL3D_REG_INDEX(provoking_vertex),
        MAXWELL3D_REG_INDEX(conservative_raster_enable),
        MAXWELL3D_REG_INDEX(line_anti_alias_enable),
        MAXWELL3D_REG_INDEX(anti_alias_alpha_control),
        MAXWELL3D_REG_INDEX(depth_bounds),
        MAXWELL3D_REG_INDEX(line_stipple_params),
        MAXWELL3D_REG_INDEX(rt),
        LAST_REGISTER(rt),
        MAXWELL3D_REG_INDEX(point_size),
        MAXWELL3D_REG_INDEX(vertex_attrib_format),
        LAST_REGISTER(vertex_attrib_format),
        MAXWELL3D_REG_INDEX(vertex_stream_instances),
        MAXWELL3D_REG_INDEX(vertex_streams),
        LAST_REGISTER(vertex_streams),
        MAXWELL3D_REG_INDEX(viewport_transform),
        LAST_REGISTER(viewport_transform),
        MAXWELL3D_REG_INDEX(gl_front_face),
        MAXWELL3D_REG_INDEX(stencil_front_op.fail),
        MAXWELL3D_REG_INDEX(stencil_back_op.func),
        MAXWELL3D_REG_INDEX(stencil_two_side_enable),
        MAXWELL3D_REG_INDEX(stencil_enable),
        MAXWELL3D_REG_INDEX(depth_write_enabled),
        MAXWELL3D_REG_INDEX(depth_bounds_enable),
        MAXWELL3D_REG_INDEX(depth_test_enable),
        MAXWELL3D_REG_INDEX(depth_test_func),
        MAXWELL3D_REG_INDEX(gl_cull_face),
        MAXWELL3D_REG_INDEX(gl_cull_test_enabled),
        MAXWELL3D_REG_INDEX(logic_op.op),
        MAXWELL3D_REG_INDEX(logic_op.enable),
        MAXWELL3D_REG_INDEX(polygon_offset_point_enable),
        MAXWELL3D_REG_INDEX(polygon_offset_line_enable),
        MAXWELL3D_REG_INDEX(polygon_offset_fill_enable),
        MAXWELL3D_REG_INDEX(rasterize_enable),
        MAXWELL3D_REG_INDEX(primitive_restart.enabled),
        MAXWELL3D_REG_INDEX(viewport_clip_control.geometry_clip),
        MAXWELL3D_REG_INDEX(line_stipple_enable),
        MAXWELL3D_REG_INDEX(color_mask_common),
        MAXWELL3D_REG_INDEX(color_mask),
        LAST_REGISTER(color_mask),
        MAXWELL3D_REG_INDEX(transform_feedback.controls),
        MAXWELL3D_REG_INDEX(stream_out_layout),
    };
    for (const std::size_t method : must_be_listed) {
        INFO(method);
        CHECK(PKR::IsListed(method));
    }
    // Registers the key does not read stay out (a write to them must not defeat the shortcut).
    const std::size_t must_not_be_listed[] = {
        MAXWELL3D_REG_INDEX(clear_color),
        MAXWELL3D_REG_INDEX(scissor_test),
        MAXWELL3D_REG_INDEX(index_buffer),
        MAXWELL3D_REG_INDEX(tex_header),
        MAXWELL3D_REG_INDEX(blend_color),
        MAXWELL3D_REG_INDEX(vertex_streams) + 1,
        MAXWELL3D_REG_INDEX(vertex_streams) + 2,
    };
    for (const std::size_t method : must_not_be_listed) {
        INFO(method);
        CHECK_FALSE(PKR::IsListed(method));
    }
}

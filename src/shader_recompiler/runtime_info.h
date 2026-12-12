// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <bitset>
#include <map>
#include <optional>
#include <vector>

#include "common/common_types.h"
#include "shader_recompiler/varying_state.h"

namespace Shader {

enum class AttributeType : u8 {
    Float,
    SignedInt,
    UnsignedInt,
    SignedScaled,
    UnsignedScaled,
    Disabled,
};

enum class InputTopology {
    Points,
    Lines,
    LinesAdjacency,
    Triangles,
    TrianglesAdjacency,
};

struct InputTopologyVertices {
    static u32 vertices(InputTopology input_topology) {
        switch (input_topology) {
        case InputTopology::Lines:
            return 2;
        case InputTopology::LinesAdjacency:
            return 4;
        case InputTopology::Triangles:
            return 3;
        case InputTopology::TrianglesAdjacency:
            return 6;
        case InputTopology::Points:
        default:
            return 1;
        }
    }
};

enum class CompareFunction {
    Never,
    Less,
    Equal,
    LessThanEqual,
    Greater,
    NotEqual,
    GreaterThanEqual,
    Always,
};

enum class TessPrimitive {
    Isolines,
    Triangles,
    Quads,
};

enum class TessSpacing {
    Equal,
    FractionalOdd,
    FractionalEven,
};

struct TransformFeedbackVarying {
    u32 buffer{};
    u32 stream{};
    u32 stride{};
    u32 offset{};
    u32 components{};
};

struct RuntimeInfo {
    std::array<AttributeType, 32> generic_input_types{};
    VaryingState previous_stage_stores;
    std::map<IR::Attribute, IR::Attribute> previous_stage_legacy_stores_mapping;
    std::array<u32, 2> clip_distance_locations{~0U, ~0U};
    bool clip_distance_varying_input{};
    bool clip_distance_varying_output{};

    bool convert_depth_mode{};
    bool force_early_z{};

    TessPrimitive tess_primitive{};
    TessSpacing tess_spacing{};
    bool tess_clockwise{};

    InputTopology input_topology{};

    std::optional<float> fixed_state_point_size;
    std::optional<CompareFunction> alpha_test_func;
    float alpha_test_reference{};

    /// Static Y negate value
    bool y_negate{};
    /// Use storage buffers instead of global pointers on GLASM
    bool glasm_use_storage_buffers{};

    /// Transform feedback state for each varying
    std::array<TransformFeedbackVarying, 256> xfb_varyings{};
    u32 xfb_count{0};

    /// Output types for each color attachment
    std::array<AttributeType, 8> color_output_types{};

    /// Dual source blending
    bool dual_source_blend{};

    /// Mesh program (B4, docs/native-shader-gaps.md S15.44 P1 and S15.48): the attributes the fragment program of the
    /// same pipeline reads (empty without one). Only the generics and the fragment-read builtins it names, plus what
    /// the rasterizer consumes, are declared and copied; the stage buffer layout does not change.
    VaryingState mesh_consumer_loads;
    /// Fragment program after a mesh program: the generic inputs the mesh writes per primitive (PerPrimitiveEXT).
    std::bitset<32> per_primitive_generics{};
    /// Task program (S15-D29, docs/native-shader-gaps.md S15.52): the mesh workgroup count it launches is clamped to
    /// this device limit (maxMeshWorkGroupCount x); 0 leaves it as the program wrote it.
    u32 mesh_max_task_launch{};
    /// EDEN_OCCL_FLAG (fragment, Vulkan): emit a 64-bit BDA store of 4096 to push constant offset 48 at prologue
    /// (with early fragment tests) for colour-writing Lean draws so no host VkQueryPool is needed.
    bool occl_flag_store{};
    /// EDEN_OCCL_FLAG (fragment, Vulkan): as occl_flag_store, but emitted at epilogue after alpha-test/discards
    /// for discarding draws that write neither depth nor stencil.
    bool occl_flag_store_at_end{};
};

} // namespace Shader

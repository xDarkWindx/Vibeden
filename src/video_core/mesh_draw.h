// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstdint>
#include <span>

// Task and mesh pipelines and draws (B4 step 7, docs/native-shader-gaps.md S15.44 and S15.48; S15-D15 in S15.37):
// which pipelines the device can build and which draws are refused, and why. Pure on purpose (integers only):
// tools/mesh-state-harness builds it with its cases; the Vulkan pipeline cache and rasterizer fill the inputs.
namespace VideoCommon::MeshDraw {

/// What the device offers for VK_EXT_mesh_shader, read once when it is created.
struct Limits {
    bool supported{};  ///< the extension with taskShader and meshShader, enabled
    bool amd_driver{}; ///< refused on AMD drivers (S15-D15: hangs reported by the reference)
    std::uint32_t max_task_workgroup_size{};
    std::uint32_t max_mesh_workgroup_size{};
    std::uint32_t max_task_payload_size{};
    std::uint32_t max_task_shared_memory_size{};
    std::uint32_t max_mesh_shared_memory_size{};
    std::uint32_t max_mesh_output_vertices{};
    std::uint32_t max_mesh_output_primitives{};
    std::uint32_t max_task_workgroup_count{}; ///< x of maxTaskWorkGroupCount
    std::uint32_t max_mesh_workgroup_count{}; ///< x of maxMeshWorkGroupCount
};

/// One task or mesh program of a pipeline, as the translation and the emission left it.
struct Program {
    bool task{};
    std::uint32_t workgroup_size{};
    std::uint32_t payload_bytes{};
    std::uint32_t workgroup_bytes{}; ///< stage buffer regions and the program's own shared memory
    std::uint32_t max_vertices{};
    std::uint32_t max_primitives{};
};

enum class PipelineRefusal : std::uint8_t {
    None,
    NoExtension,
    AmdDriver,
    TaskWorkgroupSize,
    MeshWorkgroupSize,
    TaskPayload,
    SharedMemory,
    OutputVertices,
    OutputPrimitives,
    Count,
};

enum class DrawRefusal : std::uint8_t {
    None,
    Indirect,
    TransformFeedback,
    TooManyGroups,
    Count,
};

[[nodiscard]] constexpr const char* Name(PipelineRefusal refusal) {
    constexpr std::array<const char*, static_cast<std::size_t>(PipelineRefusal::Count)> names{
        "none",
        "task/mesh program without VK_EXT_mesh_shader",
        "task/mesh program on an AMD driver",
        "task workgroup above maxTaskWorkGroupSize",
        "mesh workgroup above maxMeshWorkGroupSize",
        "task payload above maxTaskPayloadSize",
        "task/mesh shared memory above the device limit",
        "mesh vertices above maxMeshOutputVertices",
        "mesh primitives above maxMeshOutputPrimitives",
    };
    return names[static_cast<std::size_t>(refusal)];
}

[[nodiscard]] constexpr const char* Name(DrawRefusal refusal) {
    constexpr std::array<const char*, static_cast<std::size_t>(DrawRefusal::Count)> names{
        "none",
        "indirect mesh draw",
        "mesh draw with transform feedback",
        "mesh draw with more groups than the device launches",
    };
    return names[static_cast<std::size_t>(refusal)];
}

/// S15-D15: a task or mesh program past a device limit is refused when its pipeline is built, never clamped.
[[nodiscard]] constexpr PipelineRefusal CheckPipeline(const Limits& limits, std::span<const Program> programs) {
    if (programs.empty()) {
        return PipelineRefusal::None;
    }
    if (limits.amd_driver) {
        return PipelineRefusal::AmdDriver;
    }
    if (!limits.supported) {
        return PipelineRefusal::NoExtension;
    }
    for (const Program& program : programs) {
        if (program.task) {
            if (program.workgroup_size > limits.max_task_workgroup_size) {
                return PipelineRefusal::TaskWorkgroupSize;
            }
            if (program.payload_bytes > limits.max_task_payload_size) {
                return PipelineRefusal::TaskPayload;
            }
            if (program.workgroup_bytes > limits.max_task_shared_memory_size) {
                return PipelineRefusal::SharedMemory;
            }
            continue;
        }
        if (program.workgroup_size > limits.max_mesh_workgroup_size) {
            return PipelineRefusal::MeshWorkgroupSize;
        }
        if (program.workgroup_bytes > limits.max_mesh_shared_memory_size) {
            return PipelineRefusal::SharedMemory;
        }
        if (program.max_vertices > limits.max_mesh_output_vertices) {
            return PipelineRefusal::OutputVertices;
        }
        if (program.max_primitives > limits.max_mesh_output_primitives) {
            return PipelineRefusal::OutputPrimitives;
        }
    }
    return PipelineRefusal::None;
}

/// One draw of a mesh pipeline. The groups are the draw's vertex (or index) count, as the reference reads them.
struct Draw {
    bool indirect{};
    bool transform_feedback{};
    bool has_task{};
    std::uint32_t groups{};
};

/// S15.37 contract 3 and 4, S15-D15: refused draws are counted by reason, never drawn as vertices nor truncated.
[[nodiscard]] constexpr DrawRefusal CheckDraw(const Limits& limits, const Draw& draw) {
    if (draw.indirect) {
        return DrawRefusal::Indirect;
    }
    if (draw.transform_feedback) {
        return DrawRefusal::TransformFeedback;
    }
    const std::uint32_t limit{draw.has_task ? limits.max_task_workgroup_count : limits.max_mesh_workgroup_count};
    if (draw.groups > limit) {
        return DrawRefusal::TooManyGroups;
    }
    return DrawRefusal::None;
}

} // namespace VideoCommon::MeshDraw

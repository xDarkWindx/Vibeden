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
    // S15-B6 (docs/native-shader-gaps.md S15.52): the combined limits and the output memory.
    std::uint32_t max_task_payload_and_shared_memory_size{};
    std::uint32_t max_mesh_payload_and_shared_memory_size{};
    std::uint32_t max_mesh_output_memory_size{};
    std::uint32_t max_mesh_payload_and_output_memory_size{};
    std::uint32_t mesh_output_per_vertex_granularity{1};
    std::uint32_t mesh_output_per_primitive_granularity{1};
    /// VkPhysicalDeviceSubgroupProperties::supportedStages: where the device runs subgroup operations (S15.74).
    std::uint32_t subgroup_stages{};
};

/// S15.74: the two stages in VkPhysicalDeviceSubgroupProperties::supportedStages (VK_SHADER_STAGE_TASK_BIT_EXT and
/// VK_SHADER_STAGE_MESH_BIT_EXT) and as numbers of Shader::Stage (Task, Mesh), the bit of each in
/// Shader::Profile::supported_subgroup_stages. The Vulkan pipeline cache asserts that they match the real enumerators.
inline constexpr std::uint32_t VkTaskStage = 0x40;
inline constexpr std::uint32_t VkMeshStage = 0x80;
inline constexpr std::uint32_t TaskStageNumber = 7;
inline constexpr std::uint32_t MeshStageNumber = 8;

/// The profile's subgroup stage bits of task and mesh programs. A task or mesh program reads its lane and votes across
/// its warp like a compute one; without its bit the backend takes the stage as one without subgroups (the lane was
/// the constant 0 for all 32 invocations: the Ocarina's mesh wedges). As Frizti/Fritchii fritchii-v5.8.4 4f5c531.
[[nodiscard]] constexpr std::uint32_t ProfileSubgroupStages(std::uint32_t vk_supported_stages) {
    return ((vk_supported_stages & VkTaskStage) != 0 ? 1U << TaskStageNumber : 0U) |
           ((vk_supported_stages & VkMeshStage) != 0 ? 1U << MeshStageNumber : 0U);
}

/// One task or mesh program of a pipeline, as the translation and the emission left it.
struct Program {
    bool task{};
    std::uint32_t workgroup_size{};
    std::uint32_t payload_bytes{};
    std::uint32_t workgroup_bytes{}; ///< stage buffer regions and the program's own shared memory
    std::uint32_t max_vertices{};
    std::uint32_t max_primitives{};
    std::uint32_t vertex_output_locations{};    ///< output variables per vertex the module declares, after pruning
    std::uint32_t primitive_output_locations{}; ///< per primitive, primitive indices excluded
};

/// Output memory of a mesh program by the rule of VK_EXT_mesh_shader ("Mesh Shader Output"): every output except the
/// primitive indices counts, at four scalars per location, over the vertex and primitive counts padded to the device
/// granularities: n_v * 4 * align(m_v, g_v) + n_p * 4 * align(m_p, g_p), with n = 4 * locations. A built-in counts as a
/// whole location (an upper bound for the scalar ones: an assumption, the rule does not say how built-ins are packed).
[[nodiscard]] constexpr std::uint64_t OutputMemoryBytes(const Limits& limits, const Program& program) {
    const auto align = [](std::uint64_t value, std::uint64_t granularity) {
        granularity = granularity == 0 ? 1 : granularity;
        return (value + granularity - 1) / granularity * granularity;
    };
    return std::uint64_t{program.vertex_output_locations} * 16 *
               align(program.max_vertices, limits.mesh_output_per_vertex_granularity) +
           std::uint64_t{program.primitive_output_locations} * 16 *
               align(program.max_primitives, limits.mesh_output_per_primitive_granularity);
}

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
    TaskPayloadAndShared,
    MeshPayloadAndShared,
    OutputMemory,
    PayloadAndOutput,
    NoSubgroups,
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
        "task payload and shared memory above maxTaskPayloadAndSharedMemorySize",
        "mesh payload and shared memory above maxMeshPayloadAndSharedMemorySize",
        "mesh outputs above maxMeshOutputMemorySize",
        "mesh payload and outputs above maxMeshPayloadAndOutputMemorySize",
        "task/mesh program on a device without subgroup operations in that stage",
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
        // S15.74: the lanes of a task or mesh program are the invocations of one subgroup; a device that has none in
        // the stage would run every invocation as lane 0.
        if ((limits.subgroup_stages & (program.task ? VkTaskStage : VkMeshStage)) == 0) {
            return PipelineRefusal::NoSubgroups;
        }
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
            if (std::uint64_t{program.payload_bytes} + program.workgroup_bytes >
                limits.max_task_payload_and_shared_memory_size) {
                return PipelineRefusal::TaskPayloadAndShared;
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
        // The mesh module declares the task payload too (its input region), so it counts in both combined limits.
        if (std::uint64_t{program.payload_bytes} + program.workgroup_bytes >
            limits.max_mesh_payload_and_shared_memory_size) {
            return PipelineRefusal::MeshPayloadAndShared;
        }
        const std::uint64_t output{OutputMemoryBytes(limits, program)};
        if (output > limits.max_mesh_output_memory_size) {
            return PipelineRefusal::OutputMemory;
        }
        if (program.payload_bytes + output > limits.max_mesh_payload_and_output_memory_size) {
            return PipelineRefusal::PayloadAndOutput;
        }
    }
    return PipelineRefusal::None;
}

/// The registers of a direct draw that a mesh draw reads (Smell-D7, docs/history/code-smells-2026-11-12.md 6).
struct DrawRegisters {
    bool indexed{};
    std::uint32_t vertex_count{};
    std::uint32_t vertex_first{};
    std::uint32_t index_count{};
    std::uint32_t index_first{};
    bool quad_topology{}; ///< Quads or QuadStrip in the topology register
};

/// What a mesh draw launches: the draw's raw vertex (or index) count as groups, as the reference reads them, and the
/// two approximations it carries.
struct Launch {
    std::uint32_t groups{};
    bool first_nonzero{}; ///< the first vertex (or index) is ignored (S15-D21, not demonstrated)
    bool quad_topology{}; ///< the topology register held quads; counted, the groups do not change
};

/// Smell-D7: the vertex draw path turns a quad count into triangle vertices (6 per 4) and drops the first vertex into
/// an index buffer; neither applies to workgroups, so a mesh draw reads the registers, not the vertex draw parameters.
[[nodiscard]] constexpr Launch LaunchOf(const DrawRegisters& regs) {
    return {
        .groups = regs.indexed ? regs.index_count : regs.vertex_count,
        .first_nonzero = (regs.indexed ? regs.index_first : regs.vertex_first) != 0,
        .quad_topology = regs.quad_topology,
    };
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

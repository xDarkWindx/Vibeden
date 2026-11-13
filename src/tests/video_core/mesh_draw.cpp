// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// B4 step 7 (docs/native-shader-gaps.md S15.44, S15-D15): video_core/mesh_draw.h, the pipeline and draw refusals of
// task and mesh programs. tools/mesh-state-harness builds this file alone.

#include <array>
#include <functional>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "video_core/mesh_draw.h"

namespace {
using namespace VideoCommon::MeshDraw;

constexpr Limits Device() {
    Limits limits;
    limits.supported = true;
    limits.max_task_workgroup_size = 128;
    limits.max_mesh_workgroup_size = 128;
    limits.max_task_payload_size = 16384;
    limits.max_task_shared_memory_size = 32768;
    limits.max_mesh_shared_memory_size = 28672;
    limits.max_mesh_output_vertices = 256;
    limits.max_mesh_output_primitives = 256;
    limits.max_task_workgroup_count = 4194304;
    limits.max_mesh_workgroup_count = 4194304;
    limits.max_task_payload_and_shared_memory_size = 32768;
    limits.max_mesh_payload_and_shared_memory_size = 45056;
    limits.max_mesh_output_memory_size = 32768;
    limits.max_mesh_payload_and_output_memory_size = 48128;
    limits.mesh_output_per_vertex_granularity = 32;
    limits.mesh_output_per_primitive_granularity = 32;
    limits.subgroup_stages = 0xff;
    return limits;
}

constexpr Program Task() {
    return {.task = true, .workgroup_size = 32, .payload_bytes = 4096, .workgroup_bytes = 0};
}

constexpr Program Mesh() {
    // 64 vertices (two groups of 32) with 3 locations, 126 primitives (padded to 128) with 1: 16 bytes per location
    // per element, 3072 + 2048 bytes.
    return {.workgroup_size = 32, .payload_bytes = 4096, .workgroup_bytes = 16384, .max_vertices = 64,
            .max_primitives = 126, .vertex_output_locations = 3, .primitive_output_locations = 1};
}

PipelineRefusal Check(const std::function<void(Limits&, Program&, Program&)>& change) {
    Limits limits{Device()};
    std::array programs{Task(), Mesh()};
    change(limits, programs[0], programs[1]);
    return CheckPipeline(limits, programs);
}
} // Anonymous namespace

TEST_CASE("Task and mesh stages enter the profile's subgroup stages when the device has them", "[mesh-state][mesh-draw]") {
    // S15.74: without these bits the backend emitted every invocation of a task or mesh program as lane 0.
    using namespace VideoCommon::MeshDraw;
    REQUIRE(ProfileSubgroupStages(0) == 0);
    REQUIRE(ProfileSubgroupStages(VkTaskStage) == 1U << TaskStageNumber);
    REQUIRE(ProfileSubgroupStages(VkMeshStage) == 1U << MeshStageNumber);
    REQUIRE(ProfileSubgroupStages(0xff) == ((1U << TaskStageNumber) | (1U << MeshStageNumber)));
    // The bits of the other stages are the caller's: vertex to compute alone give nothing here.
    REQUIRE(ProfileSubgroupStages(0x3f) == 0);
    // Past the seven stages a default profile has (0x7f), so they are not on by accident.
    REQUIRE((ProfileSubgroupStages(0xff) & 0x7f) == 0);
}

TEST_CASE("A task or mesh program is refused on a device without subgroups in its stage", "[mesh-state][mesh-draw]") {
    using namespace VideoCommon::MeshDraw;
    REQUIRE(Check([](Limits& l, Program&, Program&) { l.subgroup_stages = VkTaskStage | VkMeshStage; }) ==
            PipelineRefusal::None);
    REQUIRE(Check([](Limits& l, Program&, Program&) { l.subgroup_stages = VkMeshStage; }) == PipelineRefusal::NoSubgroups);
    REQUIRE(Check([](Limits& l, Program&, Program&) { l.subgroup_stages = VkTaskStage; }) == PipelineRefusal::NoSubgroups);
    REQUIRE(Check([](Limits& l, Program&, Program&) { l.subgroup_stages = 0x3f; }) == PipelineRefusal::NoSubgroups);
    // A mesh program without a task needs only its own stage.
    Limits limits{Device()};
    limits.subgroup_stages = VkMeshStage;
    const std::array mesh_only{Mesh()};
    REQUIRE(CheckPipeline(limits, mesh_only) == PipelineRefusal::None);
    REQUIRE(std::string_view{Name(PipelineRefusal::NoSubgroups)}.find("subgroup") != std::string_view::npos);
}

TEST_CASE("Task and mesh pipelines past a device limit are refused by reason", "[mesh-state][mesh-draw]") {
    REQUIRE(CheckPipeline(Device(), {}) == PipelineRefusal::None);
    REQUIRE(Check([](Limits&, Program&, Program&) {}) == PipelineRefusal::None);
    REQUIRE(Check([](Limits& l, Program&, Program&) { l.supported = false; }) == PipelineRefusal::NoExtension);
    REQUIRE(Check([](Limits& l, Program&, Program&) { l.amd_driver = true; }) == PipelineRefusal::AmdDriver);
    // At the limit is accepted, one past it is refused, each by its own reason.
    REQUIRE(Check([](Limits&, Program& t, Program&) { t.workgroup_size = 128; }) == PipelineRefusal::None);
    REQUIRE(Check([](Limits&, Program& t, Program&) { t.workgroup_size = 129; }) ==
            PipelineRefusal::TaskWorkgroupSize);
    REQUIRE(Check([](Limits&, Program&, Program& m) { m.workgroup_size = 129; }) ==
            PipelineRefusal::MeshWorkgroupSize);
    REQUIRE(Check([](Limits&, Program& t, Program&) { t.payload_bytes = 16384; }) == PipelineRefusal::None);
    REQUIRE(Check([](Limits&, Program& t, Program&) { t.payload_bytes = 16388; }) == PipelineRefusal::TaskPayload);
    REQUIRE(Check([](Limits&, Program& t, Program&) { t.workgroup_bytes = 32772; }) == PipelineRefusal::SharedMemory);
    REQUIRE(Check([](Limits&, Program&, Program& m) { m.workgroup_bytes = 28672; }) == PipelineRefusal::None);
    REQUIRE(Check([](Limits&, Program&, Program& m) { m.workgroup_bytes = 28676; }) == PipelineRefusal::SharedMemory);
    REQUIRE(Check([](Limits&, Program&, Program& m) { m.max_vertices = 257; }) == PipelineRefusal::OutputVertices);
    REQUIRE(Check([](Limits&, Program&, Program& m) { m.max_primitives = 257; }) ==
            PipelineRefusal::OutputPrimitives);
}

TEST_CASE("Combined payload, shared and output memory limits of task and mesh pipelines", "[mesh-state][mesh-draw]") {
    // S15-B6: at the limit is accepted, one word past it is refused, each by its own reason.
    REQUIRE(OutputMemoryBytes(Device(), Mesh()) == 3072 + 2048);
    REQUIRE(Check([](Limits& l, Program& t, Program&) {
                l.max_task_payload_and_shared_memory_size = t.payload_bytes + t.workgroup_bytes;
            }) == PipelineRefusal::None);
    REQUIRE(Check([](Limits& l, Program& t, Program&) {
                l.max_task_payload_and_shared_memory_size = t.payload_bytes + t.workgroup_bytes - 4;
            }) == PipelineRefusal::TaskPayloadAndShared);
    REQUIRE(Check([](Limits& l, Program&, Program& m) {
                l.max_mesh_payload_and_shared_memory_size = m.payload_bytes + m.workgroup_bytes;
            }) == PipelineRefusal::None);
    REQUIRE(Check([](Limits& l, Program&, Program& m) {
                l.max_mesh_payload_and_shared_memory_size = m.payload_bytes + m.workgroup_bytes - 4;
            }) == PipelineRefusal::MeshPayloadAndShared);
    REQUIRE(Check([](Limits& l, Program&, Program&) { l.max_mesh_output_memory_size = 5120; }) ==
            PipelineRefusal::None);
    REQUIRE(Check([](Limits& l, Program&, Program&) { l.max_mesh_output_memory_size = 5116; }) ==
            PipelineRefusal::OutputMemory);
    // The granularity pads the counts: 33 vertices take two groups of 32, like 64.
    REQUIRE(Check([](Limits& l, Program&, Program& m) {
                m.max_vertices = 33;
                l.max_mesh_output_memory_size = 5116;
            }) == PipelineRefusal::OutputMemory);
    REQUIRE(Check([](Limits& l, Program&, Program&) { l.max_mesh_payload_and_output_memory_size = 9216; }) ==
            PipelineRefusal::None);
    REQUIRE(Check([](Limits& l, Program&, Program&) { l.max_mesh_payload_and_output_memory_size = 9212; }) ==
            PipelineRefusal::PayloadAndOutput);
}

TEST_CASE("Mesh draws are refused by reason, never truncated", "[mesh-state][mesh-draw]") {
    Limits limits{Device()};
    limits.max_task_workgroup_count = 1000;
    limits.max_mesh_workgroup_count = 2000;
    REQUIRE(CheckDraw(limits, {.groups = 5}) == DrawRefusal::None);
    REQUIRE(CheckDraw(limits, {.indirect = true, .groups = 5}) == DrawRefusal::Indirect);
    REQUIRE(CheckDraw(limits, {.transform_feedback = true, .groups = 5}) == DrawRefusal::TransformFeedback);
    REQUIRE(CheckDraw(limits, {.has_task = true, .groups = 1000}) == DrawRefusal::None);
    REQUIRE(CheckDraw(limits, {.has_task = true, .groups = 1001}) == DrawRefusal::TooManyGroups);
    REQUIRE(CheckDraw(limits, {.groups = 1001}) == DrawRefusal::None); // without a task, the mesh limit
    REQUIRE(CheckDraw(limits, {.groups = 2001}) == DrawRefusal::TooManyGroups);
    REQUIRE(CheckDraw(limits, {.groups = 0}) == DrawRefusal::None);
}

TEST_CASE("A mesh draw launches the raw count of the registers, whatever the topology", "[mesh-state][mesh-draw]") {
    // Smell-D7: the quad conversion of vertex draws (6 per 4, first vertex folded into an index buffer) is not applied.
    constexpr DrawRegisters vertices{.vertex_count = 40, .vertex_first = 3, .index_count = 9, .index_first = 0};
    REQUIRE(LaunchOf(vertices).groups == 40);
    REQUIRE(LaunchOf(vertices).first_nonzero);
    REQUIRE_FALSE(LaunchOf(vertices).quad_topology);
    DrawRegisters quads{vertices};
    quads.quad_topology = true;
    REQUIRE(LaunchOf(quads).groups == 40);
    REQUIRE(LaunchOf(quads).first_nonzero);
    REQUIRE(LaunchOf(quads).quad_topology);
    constexpr DrawRegisters indexed{.indexed = true, .vertex_count = 40, .vertex_first = 3, .index_count = 9,
                                    .index_first = 0, .quad_topology = true};
    REQUIRE(LaunchOf(indexed).groups == 9);
    REQUIRE_FALSE(LaunchOf(indexed).first_nonzero);
    REQUIRE(LaunchOf(indexed).quad_topology);
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// B4 step 5 (docs/native-shader-gaps.md S15.44, closed in S15.48): SPIR-V emission of task and mesh programs, read
// back from the serialized module (the S15-D17 oracle). The programs are built in the IR directly; the translation of
// the headers and registers has its own cases in native_shader.cpp. tools/native-mesh-harness runs these with the
// real backend and Sirit, and passes the modules (NATIVE_MESH_SPIRV_OUT) through spirv-val.

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <spirv/unified1/spirv.hpp11>

#include "shader_recompiler/backend/bindings.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/exception.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/ir_emitter.h"
#include "shader_recompiler/frontend/ir/program.h"
#include "shader_recompiler/profile.h"
#include "shader_recompiler/runtime_info.h"

namespace {
namespace IR = Shader::IR;

struct SpvInst {
    spv::Op op;
    std::vector<u32> operands;
};

std::vector<SpvInst> Parse(const std::vector<u32>& code) {
    std::vector<SpvInst> result;
    for (size_t offset = 5; offset < code.size();) {
        const u32 count{code.at(offset) >> 16};
        REQUIRE(count != 0);
        result.push_back({static_cast<spv::Op>(code[offset] & 0xffff),
                          std::vector<u32>(code.begin() + offset + 1, code.begin() + offset + count)});
        offset += count;
    }
    return result;
}

size_t Count(const std::vector<SpvInst>& insts, spv::Op op) {
    return static_cast<size_t>(std::ranges::count(insts, op, &SpvInst::op));
}

// Every compare-exchange loop expects the word the previous exchange returned: no load of the exchanged word between
// the loop's header and the exchange (a stale reload never matched on AMD and hung the GPU, docs/findings.md). Returns
// the number of exchanges checked.
size_t RequireCasLoopsCarryExpected(const std::vector<SpvInst>& insts) {
    size_t exchanges{};
    for (size_t index = 0; index < insts.size(); ++index) {
        if (insts[index].op != spv::Op::OpAtomicCompareExchange) {
            continue;
        }
        const u32 pointer{insts[index].operands.at(2)};
        ptrdiff_t header{-1};
        for (size_t back = index; back-- > 0;) {
            if (insts[back].op == spv::Op::OpLoopMerge) {
                header = static_cast<ptrdiff_t>(back);
                break;
            }
        }
        REQUIRE(header >= 0);
        for (size_t inside = static_cast<size_t>(header); inside < index; ++inside) {
            INFO("exchange at instruction " << index << ", load at " << inside);
            REQUIRE(!(insts[inside].op == spv::Op::OpLoad && insts[inside].operands.at(2) == pointer));
        }
        ++exchanges;
    }
    return exchanges;
}

// Index of the last instruction with this opcode, or -1.
ptrdiff_t Last(const std::vector<SpvInst>& insts, spv::Op op) {
    for (size_t index = insts.size(); index-- > 0;) {
        if (insts[index].op == op) {
            return static_cast<ptrdiff_t>(index);
        }
    }
    return -1;
}

// GLSL.std.450 UMin (38), which Sirit's OpUMin emits as an extended instruction.
size_t CountUMin(const std::vector<SpvInst>& insts) {
    return static_cast<size_t>(std::ranges::count_if(insts, [](const SpvInst& inst) {
        return inst.op == spv::Op::OpExtInst && inst.operands.size() >= 4 && inst.operands[3] == 38;
    }));
}

bool HasConstant(const std::vector<SpvInst>& insts, u32 value) {
    return std::ranges::any_of(insts, [&](const SpvInst& inst) {
        return inst.op == spv::Op::OpConstant && inst.operands.size() == 3 && inst.operands[2] == value;
    });
}

// Ids decorated with `decoration` (and, if given, its first literal).
std::vector<u32> Decorated(const std::vector<SpvInst>& insts, spv::Decoration decoration,
                           std::optional<u32> literal = std::nullopt) {
    std::vector<u32> ids;
    for (const SpvInst& inst : insts) {
        if (inst.op == spv::Op::OpDecorate && inst.operands.size() >= 2 &&
            inst.operands[1] == static_cast<u32>(decoration) &&
            (!literal || (inst.operands.size() >= 3 && inst.operands[2] == *literal))) {
            ids.push_back(inst.operands[0]);
        }
    }
    return ids;
}

bool IsDecorated(const std::vector<SpvInst>& insts, u32 id, spv::Decoration decoration) {
    const std::vector<u32> ids{Decorated(insts, decoration)};
    return std::ranges::find(ids, id) != ids.end();
}

u32 VariableOfClass(const std::vector<SpvInst>& insts, spv::StorageClass storage) {
    for (const SpvInst& inst : insts) {
        if (inst.op == spv::Op::OpVariable && inst.operands.at(2) == static_cast<u32>(storage)) {
            return inst.operands[1];
        }
    }
    return 0;
}

size_t AccessChainsOn(const std::vector<SpvInst>& insts, u32 base) {
    return static_cast<size_t>(std::ranges::count_if(insts, [&](const SpvInst& inst) {
        return inst.op == spv::Op::OpAccessChain && inst.operands.at(2) == base;
    }));
}

void Save(const std::vector<u32>& code, const std::string& name) {
    if (const char* const dir = std::getenv("NATIVE_MESH_SPIRV_OUT")) {
        std::filesystem::create_directories(dir);
        std::ofstream file{std::filesystem::path{dir} / (name + ".spv"), std::ios::binary};
        file.write(reinterpret_cast<const char*>(code.data()), static_cast<std::streamsize>(code.size() * 4));
    }
}

// A one-block task or mesh program, with the prologue and the epilogue the structurizer puts around its body.
struct MeshProgram {
    explicit MeshProgram(Shader::Stage stage) {
        program.stage = stage;
        program.workgroup_size = {32, 1, 1};
        program.info.uses_workgroup_id = true;
        program.info.uses_local_invocation_id = true;
        program.mesh.payload_words = 32;
        program.mesh.topology = 4;
        program.mesh.max_vertices = 32;
        program.mesh.max_primitives = 16;
        ir.Prologue();
    }

    IR::U32 Dynamic() {
        return ir.LocalInvocationIdX();
    }

    /// The subgroup stage bits of Shader::Stage::Task and Mesh, as the Vulkan profile has them on a device with both.
    static constexpr u32 TaskAndMeshSubgroups{(1U << static_cast<u32>(Shader::Stage::Task)) |
                                              (1U << static_cast<u32>(Shader::Stage::Mesh))};

    std::vector<u32> Emit(const Shader::RuntimeInfo& runtime_info = {}, u32 subgroup_stages = 0) {
        ir.Epilogue();
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        program.syntax_list.push_back({{.block = &block}, IR::AbstractSyntaxNode::Type::Block});
        program.syntax_list.push_back({{}, IR::AbstractSyntaxNode::Type::Return});
        Shader::Profile profile{};
        profile.supported_spirv = 0x00010600;
        profile.supported_subgroup_stages |= subgroup_stages;
        Shader::Backend::Bindings bindings;
        return Shader::Backend::SPIRV::EmitSPIRV(profile, runtime_info, program, bindings);
    }

    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    IR::Program program;
};

constexpr u32 PositionLines[]{28, 29, 30, 31};

u32 Generic(u32 index, u32 element) {
    return static_cast<u32>(IR::Attribute::Generic0X) + index * 4 + element;
}

// A mesh program that writes vertex 0's first four lines (the position lines of these cases) and one triangle. The
// copy offsets of the epilogue are the only word indices past 4 * 32 in the module.
std::vector<u32> EmitMesh(MeshProgram& mesh, const Shader::RuntimeInfo& runtime_info = {}) {
    for (u32 line = 0; line < (std::min)(4U, static_cast<u32>(mesh.program.mesh.vertex_lines.size())); ++line) {
        mesh.ir.IsbeWriteAttribute(mesh.ir.Imm32(line * 128), mesh.ir.Imm32(0x3f800000U));
    }
    for (u32 byte = 4; byte < 7; ++byte) {
        mesh.ir.IsbeWriteMapU8(mesh.ir.Imm32(byte), mesh.ir.Imm32(byte - 4));
    }
    mesh.ir.IsbeWriteMapU32(mesh.ir.Imm32(3), mesh.ir.Imm32(1));
    return mesh.Emit(runtime_info);
}
} // Anonymous namespace

TEST_CASE("Mesh module publishes its outputs after the barrier, at its single return", "[native-mesh-spirv]") {
    MeshProgram mesh{Shader::Stage::Mesh};
    mesh.program.mesh.vertex_lines.assign(std::begin(PositionLines), std::end(PositionLines));
    const std::vector<u32> code{EmitMesh(mesh)};
    Save(code, "mesh_epilogue");
    const auto insts{Parse(code)};
    REQUIRE(Count(insts, spv::Op::OpSetMeshOutputsEXT) == 1);
    REQUIRE(Count(insts, spv::Op::OpReturn) == 1);
    REQUIRE(Count(insts, spv::Op::OpEmitMeshTasksEXT) == 0);
    // Prologue barrier, then the epilogue's barrier right before the publication.
    REQUIRE(Count(insts, spv::Op::OpControlBarrier) == 2);
    REQUIRE(Last(insts, spv::Op::OpControlBarrier) < Last(insts, spv::Op::OpSetMeshOutputsEXT));
    REQUIRE(Last(insts, spv::Op::OpSetMeshOutputsEXT) < Last(insts, spv::Op::OpReturn));
    const auto entry{std::ranges::find(insts, spv::Op::OpEntryPoint, &SpvInst::op)};
    REQUIRE(entry != insts.end());
    REQUIRE(entry->operands.at(0) == static_cast<u32>(spv::ExecutionModel::MeshEXT));
    REQUIRE(Decorated(insts, spv::Decoration::BuiltIn, static_cast<u32>(spv::BuiltIn::PrimitiveTriangleIndicesEXT))
                .size() == 1);
    REQUIRE(Decorated(insts, spv::Decoration::BuiltIn, static_cast<u32>(spv::BuiltIn::Position)).size() == 1);
    REQUIRE(mesh.program.mesh.emit_stats.written_lines == 4);
    REQUIRE(mesh.program.mesh.emit_stats.declared_lines == 4);
    // Attributes (32 vertices x 4 lines), the map (4 + 3 x 16 bytes, a word each) and the primitive count.
    REQUIRE(mesh.program.mesh.emit_stats.workgroup_bytes == (128 + 52 + 1) * 4);
}

TEST_CASE("Task module ends in the mesh task launch after the barrier", "[native-mesh-spirv]") {
    MeshProgram task{Shader::Stage::Task};
    task.ir.IsbeWriteAttribute(task.ir.Imm32(4), task.ir.Imm32(3)); // three mesh workgroups
    const std::vector<u32> code{task.Emit()};
    Save(code, "task_epilogue");
    const auto insts{Parse(code)};
    REQUIRE(Count(insts, spv::Op::OpEmitMeshTasksEXT) == 1);
    REQUIRE(Count(insts, spv::Op::OpReturn) == 0);
    const ptrdiff_t launch{Last(insts, spv::Op::OpEmitMeshTasksEXT)};
    REQUIRE(insts.at(static_cast<size_t>(launch) + 1).op == spv::Op::OpFunctionEnd);
    REQUIRE(Last(insts, spv::Op::OpControlBarrier) < launch);
    const auto entry{std::ranges::find(insts, spv::Op::OpEntryPoint, &SpvInst::op)};
    REQUIRE(entry->operands.at(0) == static_cast<u32>(spv::ExecutionModel::TaskEXT));
    REQUIRE(task.program.mesh.emit_stats.payload_bytes == 128);
    REQUIRE(CountUMin(insts) == 0); // no device limit given: the count is the program's
}

TEST_CASE("Task launches are clamped to the device's mesh workgroup count", "[native-mesh-spirv]") {
    // S15-D29: the count the task leaves in its payload goes through OpUMin with maxMeshWorkGroupCount.
    MeshProgram task{Shader::Stage::Task};
    task.ir.IsbeWriteAttribute(task.ir.Imm32(4), task.ir.Imm32(3));
    Shader::RuntimeInfo runtime_info{};
    runtime_info.mesh_max_task_launch = 65535;
    const std::vector<u32> code{task.Emit(runtime_info)};
    Save(code, "task_launch_clamped");
    const auto insts{Parse(code)};
    REQUIRE(CountUMin(insts) == 1);
    REQUIRE(HasConstant(insts, 65535));
    REQUIRE(Count(insts, spv::Op::OpEmitMeshTasksEXT) == 1);
}

TEST_CASE("Mesh outputs no consumer reads are pruned, the line layout is kept", "[native-mesh-spirv]") {
    // S15.44 P1 with S15-D19: lines position x..w (0..3), generic 0.x (4), generic 1.x (5), generic 2.x (6). The
    // fragment reads generics 0 and 2: generic 1 is neither declared nor copied, and generic 2 is still read from line 6
    // (word offset 192), never from a compacted line 5 (160).
    MeshProgram mesh{Shader::Stage::Mesh};
    mesh.program.mesh.vertex_lines.assign(std::begin(PositionLines), std::end(PositionLines));
    for (const u32 generic : {0U, 1U, 2U}) {
        mesh.program.mesh.vertex_lines.push_back(Generic(generic, 0));
    }
    Shader::RuntimeInfo runtime_info{};
    runtime_info.mesh_consumer_loads.Set(static_cast<IR::Attribute>(Generic(0, 0)), true);
    runtime_info.mesh_consumer_loads.Set(static_cast<IR::Attribute>(Generic(2, 0)), true);
    const std::vector<u32> code{EmitMesh(mesh, runtime_info)};
    Save(code, "mesh_pruned");
    const auto insts{Parse(code)};
    REQUIRE(Decorated(insts, spv::Decoration::Location, 0).size() == 1);
    REQUIRE(Decorated(insts, spv::Decoration::Location, 1).empty());
    REQUIRE(Decorated(insts, spv::Decoration::Location, 2).size() == 1);
    REQUIRE(HasConstant(insts, 6 * 32));
    REQUIRE_FALSE(HasConstant(insts, 5 * 32));
    REQUIRE(mesh.program.mesh.emit_stats.written_lines == 7);
    REQUIRE(mesh.program.mesh.emit_stats.declared_lines == 6);
    // S15-B6: output memory counts the declared locations: position, generic 0 and generic 2.
    REQUIRE(mesh.program.mesh.emit_stats.vertex_locations == 3);
    REQUIRE(mesh.program.mesh.emit_stats.primitive_locations == 0);
}

TEST_CASE("Mesh lines with no output in the extension stay in the layout without one", "[native-mesh-spirv]") {
    // S15-D23: a layer line per vertex and a position line per primitive (the translation warns and counts them);
    // the other lines keep their places: the generic after the layer is still read from line 5 (word offset 160).
    MeshProgram mesh{Shader::Stage::Mesh};
    mesh.program.mesh.vertex_lines.assign(std::begin(PositionLines), std::end(PositionLines));
    mesh.program.mesh.vertex_lines.insert(mesh.program.mesh.vertex_lines.begin(),
                                          static_cast<u32>(IR::Attribute::Layer));
    mesh.program.mesh.vertex_lines.push_back(Generic(1, 0));
    mesh.program.mesh.primitive_lines.push_back(static_cast<u32>(IR::Attribute::PositionX));
    mesh.program.mesh.primitive_lines.push_back(static_cast<u32>(IR::Attribute::PrimitiveId));
    Shader::RuntimeInfo runtime_info{};
    runtime_info.mesh_consumer_loads.Set(static_cast<IR::Attribute>(Generic(1, 0)), true);
    runtime_info.mesh_consumer_loads.Set(IR::Attribute::PrimitiveId, true);
    const std::vector<u32> code{EmitMesh(mesh, runtime_info)};
    Save(code, "mesh_lines_without_output");
    const auto insts{Parse(code)};
    REQUIRE(Decorated(insts, spv::Decoration::BuiltIn, static_cast<u32>(spv::BuiltIn::Layer)).empty());
    REQUIRE(Decorated(insts, spv::Decoration::BuiltIn, static_cast<u32>(spv::BuiltIn::PrimitiveId)).size() == 1);
    REQUIRE(Decorated(insts, spv::Decoration::Location, 1).size() == 1);
    REQUIRE(HasConstant(insts, 5 * 32));
    REQUIRE(mesh.program.mesh.emit_stats.written_lines == 8);
    REQUIRE(mesh.program.mesh.emit_stats.declared_lines == 6);
    REQUIRE(mesh.program.mesh.emit_stats.vertex_locations == 2);
    REQUIRE(mesh.program.mesh.emit_stats.primitive_locations == 1);
}

TEST_CASE("Mesh PrimitiveId is kept when the fragment reads it, and only then", "[native-mesh-spirv]") {
    // S15-B5: the per-primitive lines are PrimitiveId, the layer and generic 3.x.
    const auto emit = [](IR::Attribute consumer_reads) {
        MeshProgram mesh{Shader::Stage::Mesh};
        mesh.program.mesh.vertex_lines.assign(std::begin(PositionLines), std::end(PositionLines));
        mesh.program.mesh.primitive_lines.push_back(static_cast<u32>(IR::Attribute::PrimitiveId));
        mesh.program.mesh.primitive_lines.push_back(static_cast<u32>(IR::Attribute::Layer));
        mesh.program.mesh.primitive_lines.push_back(Generic(3, 0));
        Shader::RuntimeInfo runtime_info{};
        runtime_info.mesh_consumer_loads.Set(consumer_reads, true);
        const std::vector<u32> code{EmitMesh(mesh, runtime_info)};
        Save(code, consumer_reads == IR::Attribute::PrimitiveId ? "mesh_primitive_id" : "mesh_per_primitive_generic");
        return Parse(code);
    };
    const auto builtin = [](const std::vector<SpvInst>& insts, spv::BuiltIn which) {
        return Decorated(insts, spv::Decoration::BuiltIn, static_cast<u32>(which));
    };
    const auto reads_id{emit(IR::Attribute::PrimitiveId)};
    REQUIRE(builtin(reads_id, spv::BuiltIn::PrimitiveId).size() == 1);
    REQUIRE(IsDecorated(reads_id, builtin(reads_id, spv::BuiltIn::PrimitiveId)[0], spv::Decoration::PerPrimitiveEXT));
    REQUIRE(builtin(reads_id, spv::BuiltIn::Layer).size() == 1); // the rasterizer consumes it
    REQUIRE(Decorated(reads_id, spv::Decoration::Location, 3).empty());

    const auto reads_generic{emit(static_cast<IR::Attribute>(Generic(3, 0)))};
    REQUIRE(builtin(reads_generic, spv::BuiltIn::PrimitiveId).empty());
    REQUIRE(builtin(reads_generic, spv::BuiltIn::Layer).size() == 1);
    const auto location{Decorated(reads_generic, spv::Decoration::Location, 3)};
    REQUIRE(location.size() == 1);
    REQUIRE(IsDecorated(reads_generic, location[0], spv::Decoration::PerPrimitiveEXT));
}

TEST_CASE("Constant stage buffer addresses index directly and clamp past their region", "[native-mesh-spirv]") {
    // S15.44 P2 and S15-D20. A task payload of 32 words: bytes 0 and 124 are its first and last words; 128 is past it.
    const auto task_write = [](const std::function<IR::U32(MeshProgram&)>& address) {
        MeshProgram task{Shader::Stage::Task};
        task.ir.IsbeWriteAttribute(address(task), task.ir.Imm32(7));
        const auto insts{Parse(task.Emit())};
        return std::pair{CountUMin(insts), task.program.mesh.emit_stats.constant_clamps};
    };
    // The clamped constant is the last word (31), which no other part of this task module uses.
    const auto task_constants = [](u32 byte) {
        MeshProgram task{Shader::Stage::Task};
        task.ir.IsbeWriteAttribute(task.ir.Imm32(byte), task.ir.Imm32(7));
        return Parse(task.Emit());
    };
    REQUIRE_FALSE(HasConstant(task_constants(0), 31));
    REQUIRE(HasConstant(task_constants(128), 31));
    REQUIRE(task_write([](MeshProgram& p) { return p.ir.Imm32(0); }) == std::pair<size_t, u32>{0, 0});
    REQUIRE(task_write([](MeshProgram& p) { return p.ir.Imm32(124); }) == std::pair<size_t, u32>{0, 0});
    REQUIRE(task_write([](MeshProgram& p) { return p.ir.Imm32(128); }) == std::pair<size_t, u32>{0, 1});
    REQUIRE(task_write([](MeshProgram& p) { return p.Dynamic(); }).first == 1);

    // Mesh regions, in their own units: attributes 32 vertices x 4 lines = 128 words (byte 508 is the last), the map
    // 4 + 3 x 16 = 52 bytes (byte 51 is the last).
    const auto mesh_clamps = [](u32 attribute_byte, u32 map_byte) {
        MeshProgram mesh{Shader::Stage::Mesh};
        mesh.program.mesh.vertex_lines.assign(std::begin(PositionLines), std::end(PositionLines));
        mesh.ir.IsbeWriteAttribute(mesh.ir.Imm32(attribute_byte), mesh.ir.Imm32(0));
        mesh.ir.IsbeWriteMapU8(mesh.ir.Imm32(map_byte), mesh.ir.Imm32(0));
        mesh.ir.IsbeWriteMapU32(mesh.ir.Imm32(3), mesh.ir.Imm32(0));
        (void)mesh.Emit();
        return mesh.program.mesh.emit_stats.constant_clamps;
    };
    REQUIRE(mesh_clamps(0, 4) == 0);
    REQUIRE(mesh_clamps(508, 51) == 0);
    REQUIRE(mesh_clamps(512, 51) == 1);
    REQUIRE(mesh_clamps(508, 52) == 1);
    REQUIRE(mesh_clamps(512, 52) == 2);

    // Byte 3 of the map as a 32-bit write is the primitive count, outside the bounds rule; any other 32-bit map write
    // is refused.
    MeshProgram other{Shader::Stage::Mesh};
    other.program.mesh.vertex_lines.assign(std::begin(PositionLines), std::end(PositionLines));
    other.ir.IsbeWriteMapU32(other.ir.Imm32(7), other.ir.Imm32(1));
    REQUIRE_THROWS_AS(other.Emit(), Shader::NotImplementedException);
}

TEST_CASE("The lane of a task or mesh program is its subgroup invocation, never a constant", "[native-mesh-spirv]") {
    // S15.74: the Ocarina's mesh programs write the vertices of their own lane. With the stage out of the profile's
    // subgroup stages the backend emitted the lane as the constant 0, so every invocation wrote the vertices of lane 0.
    for (const Shader::Stage stage : {Shader::Stage::Task, Shader::Stage::Mesh}) {
        const auto emit = [&](u32 subgroup_stages) {
            MeshProgram mesh{stage};
            mesh.program.info.uses_subgroup_invocation_id = true;
            if (stage == Shader::Stage::Mesh) {
                mesh.program.mesh.vertex_lines.assign(std::begin(PositionLines), std::end(PositionLines));
                mesh.ir.IsbeWriteMapU32(mesh.ir.Imm32(3), mesh.ir.Imm32(0));
            }
            mesh.ir.IsbeWriteAttribute(mesh.ir.Imm32(8), mesh.ir.LaneId());
            return mesh.Emit({}, subgroup_stages);
        };
        // Without subgroups in the stage the program is refused, not emitted with one lane.
        const auto refused = [&] {
            try {
                emit(0);
            } catch (const Shader::NotImplementedException&) {
                return true;
            }
            return false;
        };
        REQUIRE(refused());
        const auto code{emit(MeshProgram::TaskAndMeshSubgroups)};
        Save(code, stage == Shader::Stage::Task ? "task_lane" : "mesh_lane");
        const auto insts{Parse(code)};
        u32 lane_variable{};
        for (const SpvInst& inst : insts) {
            if (inst.op == spv::Op::OpDecorate && inst.operands.size() == 3 &&
                inst.operands[1] == static_cast<u32>(spv::Decoration::BuiltIn) &&
                inst.operands[2] == static_cast<u32>(spv::BuiltIn::SubgroupLocalInvocationId)) {
                lane_variable = inst.operands[0];
            }
        }
        REQUIRE(lane_variable != 0);
        // The value written is the load of that builtin.
        const auto loads{std::ranges::count_if(insts, [&](const SpvInst& inst) {
            return inst.op == spv::Op::OpLoad && inst.operands.at(2) == lane_variable;
        })};
        REQUIRE(loads == 1);
    }
}

TEST_CASE("Mesh read of the workgroup index loads nothing", "[native-mesh-spirv]") {
    // S15.44 P3: address 0 is the workgroup's own index, a constant elsewhere is a plain load, a dynamic one selects.
    const auto read = [](const std::function<IR::U32(MeshProgram&)>& address) {
        MeshProgram mesh{Shader::Stage::Mesh};
        mesh.program.mesh.vertex_lines.assign(std::begin(PositionLines), std::end(PositionLines));
        mesh.ir.IsbeWriteAttribute(mesh.ir.Imm32(0), mesh.ir.IsbeRead(address(mesh)));
        mesh.ir.IsbeWriteMapU32(mesh.ir.Imm32(3), mesh.ir.Imm32(0));
        const auto insts{Parse(mesh.Emit())};
        const u32 payload{VariableOfClass(insts, spv::StorageClass::TaskPayloadWorkgroupEXT)};
        REQUIRE(payload != 0);
        return std::pair{AccessChainsOn(insts, payload), Count(insts, spv::Op::OpSelect)};
    };
    REQUIRE(read([](MeshProgram& p) { return p.ir.Imm32(0); }) == std::pair<size_t, size_t>{0, 0});
    REQUIRE(read([](MeshProgram& p) { return p.ir.Imm32(8); }) == std::pair<size_t, size_t>{1, 0});
    REQUIRE(read([](MeshProgram& p) { return p.Dynamic(); }) == std::pair<size_t, size_t>{1, 1});
}

TEST_CASE("Fragment inputs a mesh writes per primitive are PerPrimitiveEXT, and only those", "[native-mesh-spirv]") {
    // S15.44 5c: generic 0 is read by the fragment; with the mesh writing it per primitive the input is decorated and
    // the module asks for the mesh capability; without, the fragment module has neither.
    const auto emit = [](bool per_primitive) {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        IR::Program program;
        program.stage = Shader::Stage::Fragment;
        ir.SetFragColor(0, 0, ir.GetAttribute(IR::Attribute::Generic0X));
        program.info.loads.Set(IR::Attribute::Generic0X, true);
        program.info.stores_frag_color[0] = true;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        program.syntax_list.push_back({{.block = &block}, IR::AbstractSyntaxNode::Type::Block});
        program.syntax_list.push_back({{}, IR::AbstractSyntaxNode::Type::Return});
        Shader::RuntimeInfo runtime_info{};
        runtime_info.previous_stage_stores.Set(IR::Attribute::Generic0X, true);
        runtime_info.generic_input_types[0] = Shader::AttributeType::Float;
        runtime_info.per_primitive_generics.set(0, per_primitive);
        Shader::Profile profile{};
        profile.supported_spirv = 0x00010600;
        Shader::Backend::Bindings bindings;
        const auto code{Shader::Backend::SPIRV::EmitSPIRV(profile, runtime_info, program, bindings)};
        Save(code, per_primitive ? "fragment_per_primitive" : "fragment_plain");
        return Parse(code);
    };
    const auto has_capability = [](const std::vector<SpvInst>& insts) {
        return std::ranges::any_of(insts, [](const SpvInst& inst) {
            return inst.op == spv::Op::OpCapability &&
                   inst.operands.at(0) == static_cast<u32>(spv::Capability::MeshShadingEXT);
        });
    };
    const auto per_primitive{emit(true)};
    const auto decorated{Decorated(per_primitive, spv::Decoration::PerPrimitiveEXT)};
    REQUIRE(decorated.size() == 1);
    REQUIRE(decorated[0] == VariableOfClass(per_primitive, spv::StorageClass::Input));
    REQUIRE(IsDecorated(per_primitive, decorated[0], spv::Decoration::Location));
    REQUIRE(has_capability(per_primitive));
    const auto plain{emit(false)};
    REQUIRE(Decorated(plain, spv::Decoration::PerPrimitiveEXT).empty());
    REQUIRE_FALSE(has_capability(plain));
}

TEST_CASE("Raw global accesses read their storage descriptor through the constant buffer view the module has",
          "[native-spirv-emit]") {
    // S15-I3 (docs/native-shader-gaps.md S15.52): without descriptor aliasing the module declares only the 16-byte view
    // of a constant buffer and the 32-bit view of a storage buffer; the raw global functions read the descriptor's base
    // and size and the buffer's 64-bit words through those views. Before, they used undefined types (a Sirit assertion,
    // or an id of 0 in Release). The float atomic add of c9cc7f3 goes through the same functions.
    for (const bool aliasing : {false, true}) {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        IR::Program program;
        program.stage = Shader::Stage::Compute;
        program.workgroup_size = {32, 1, 1};
        const IR::U64 address{ir.PackUint2x32(ir.CompositeConstruct(ir.LocalInvocationIdX(), ir.Imm32(0x10)))};
        const IR::F32 old_value{ir.GlobalAtomicF32Add(address, ir.Imm32(1.5f), IR::FpControl{})};
        ir.WriteGlobal64(address, IR::Value{ir.CompositeConstruct(ir.BitCast<IR::U32>(old_value), ir.Imm32(7))});
        auto& info{program.info};
        info.uses_global_memory = true;
        info.uses_global_atomics = true;
        info.uses_int64 = true;
        info.uses_local_invocation_id = true;
        info.stores_global_memory = true;
        // NVN storage slot 0 of a compute program: its base address and size in constant buffer 0 at 0x310.
        info.storage_buffers_descriptors.push_back({.cbuf_index = 0, .cbuf_offset = 0x310, .count = 1, .is_written = true});
        info.nvn_buffer_base = 0x310;
        info.nvn_buffer_used.set(0);
        info.constant_buffer_mask = 1;
        info.constant_buffer_used_sizes[0] = 0x400;
        info.constant_buffer_descriptors.push_back({.index = 0, .count = 1});
        info.used_constant_buffer_types = IR::Type::U32 | IR::Type::U32x2;
        info.used_storage_buffer_types = IR::Type::U32 | IR::Type::U32x2 | IR::Type::U32x4;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        program.syntax_list.push_back({{.block = &block}, IR::AbstractSyntaxNode::Type::Block});
        program.syntax_list.push_back({{}, IR::AbstractSyntaxNode::Type::Return});
        Shader::Profile profile{};
        profile.supported_spirv = 0x00010600;
        profile.support_int64 = true;
        profile.support_descriptor_aliasing = aliasing;
        profile.min_ssbo_alignment = 16;
        const std::vector<u32> code{Shader::Backend::SPIRV::EmitSPIRV(profile, program)};
        Save(code, aliasing ? "compute_global_aliasing" : "compute_global_no_aliasing");
        const auto insts{Parse(code)};
        INFO("aliasing=" << aliasing);
        REQUIRE(Count(insts, spv::Op::OpAtomicCompareExchange) >= 1);
        REQUIRE(Count(insts, spv::Op::OpFAdd) >= 1);
        REQUIRE(RequireCasLoopsCarryExpected(insts) >= 1);
    }
}

TEST_CASE("Compare-exchange loops of storage and shared atomics expect the word the last exchange returned",
          "[native-spirv-emit]") {
    // The emulated atomics (float adds, f16x2 and f32x2, wrapping increments) loop on a compare-exchange. They reloaded
    // the word with a plain load each turn, which stayed stale on an RX 9070 XT: an Ocarina compute program never left
    // the loop (GPU hang, device lost). The f16x2 functions also stored the exchange's U32 result through an f16x2
    // pointer (invalid SPIR-V); the harness's spirv-val pass over the saved module checks that.
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    IR::Program program;
    program.stage = Shader::Stage::Compute;
    program.workgroup_size = {16, 16, 1};
    program.shared_memory_size = 64;
    const auto add{[&](IR::Opcode opcode, std::initializer_list<IR::Value> args) {
        return IR::Value{&*block.PrependNewInst(block.end(), opcode, args)};
    }};
    const IR::Value f32_old{add(IR::Opcode::StorageAtomicAddF32, {ir.Imm32(0), ir.Imm32(0x10), ir.Imm32(1.5f)})};
    const IR::Value f16x2{ir.CompositeConstruct(ir.FPConvert(16, ir.Imm32(1.0f)), ir.FPConvert(16, ir.Imm32(2.0f)))};
    const IR::Value f16x2_old{add(IR::Opcode::StorageAtomicAddF16x2, {ir.Imm32(0), ir.Imm32(0x20), f16x2})};
    const IR::Value f32x2{ir.CompositeConstruct(ir.Imm32(1.0f), ir.Imm32(2.0f))};
    const IR::Value f32x2_old{add(IR::Opcode::StorageAtomicAddF32x2, {ir.Imm32(0), ir.Imm32(0x30), f32x2})};
    const IR::Value inc_old{add(IR::Opcode::StorageAtomicInc32, {ir.Imm32(0), ir.Imm32(0x40), ir.Imm32(7)})};
    const IR::Value shared_old{add(IR::Opcode::SharedAtomicInc32, {ir.Imm32(4), ir.Imm32(7)})};
    const IR::U32 sum{ir.IAdd(ir.IAdd(ir.BitCast<IR::U32>(IR::F32{f32_old}), IR::U32{f16x2_old}),
                              ir.IAdd(IR::U32{f32x2_old}, ir.IAdd(IR::U32{inc_old}, IR::U32{shared_old})))};
    add(IR::Opcode::WriteStorage32, {ir.Imm32(0), ir.Imm32(0x50), sum});
    auto& info{program.info};
    info.uses_fp16 = true;
    info.uses_atomic_f32_add = true;
    info.uses_atomic_f16x2_add = true;
    info.uses_atomic_f32x2_add = true;
    info.uses_global_increment = true;
    info.uses_shared_increment = true;
    info.storage_buffers_descriptors.push_back({.cbuf_index = 0, .cbuf_offset = 0x310, .count = 1, .is_written = true});
    info.used_storage_buffer_types = IR::Type::U32;
    program.blocks = {&block};
    program.post_order_blocks = {&block};
    program.syntax_list.push_back({{.block = &block}, IR::AbstractSyntaxNode::Type::Block});
    program.syntax_list.push_back({{}, IR::AbstractSyntaxNode::Type::Return});
    Shader::Profile profile{};
    profile.supported_spirv = 0x00010600;
    profile.min_ssbo_alignment = 16;
    const std::vector<u32> code{Shader::Backend::SPIRV::EmitSPIRV(profile, program)};
    Save(code, "compute_cas_loops");
    const auto insts{Parse(code)};
    // One exchange per emulated atomic: f32 add, f16x2 add, f32x2 add, storage and shared increments.
    REQUIRE(RequireCasLoopsCarryExpected(insts) == 5);
}

TEST_CASE("Task and mesh programs that read a constant buffer and a storage buffer emit", "[native-spirv-emit]") {
    // S15.58 item 1: every real task or mesh program reads a constant buffer, and naming its variables went through
    // StageName, which threw for both stages ("Invalid stage 8" in the log): no mesh pipeline was ever built. The
    // programs above are assembled without buffers, which is why they did not see it (the blind spot of S15-D24).
    for (const Shader::Stage stage : {Shader::Stage::Task, Shader::Stage::Mesh}) {
        INFO("stage=" << static_cast<u32>(stage));
        MeshProgram program{stage};
        auto& ir{program.ir};
        const IR::U32 constant{ir.GetCbuf(ir.Imm32(0), ir.Imm32(0x10))};
        const IR::U32 stored{IR::Value{&*program.block.PrependNewInst(program.block.end(), IR::Opcode::LoadStorage32,
                                                                       {ir.Imm32(0), ir.Imm32(0x20)})}};
        const IR::U32 sum{ir.IAdd(constant, stored)};
        auto& info{program.program.info};
        info.constant_buffer_mask = 1;
        info.constant_buffer_used_sizes[0] = 0x100;
        info.constant_buffer_descriptors.push_back({.index = 0, .count = 1});
        info.used_constant_buffer_types = IR::Type::U32;
        info.storage_buffers_descriptors.push_back({.cbuf_index = 0, .cbuf_offset = 0x40, .count = 1});
        info.used_storage_buffer_types = IR::Type::U32;
        std::vector<u32> code;
        std::string error; // a message, so that a throw fails by assertion (the mutation runner counts only those)
        try {
            if (stage == Shader::Stage::Task) {
                // The value reaches the payload, so neither read is dead.
                ir.IsbeWriteAttribute(ir.Imm32(0), sum);
                code = program.Emit();
            } else {
                program.program.mesh.vertex_lines.assign(std::begin(PositionLines), std::end(PositionLines));
                ir.IsbeWriteAttribute(ir.Imm32(0), sum);
                code = EmitMesh(program);
            }
        } catch (const std::exception& exception) {
            error = exception.what();
        }
        REQUIRE(error == "");
        Save(code, stage == Shader::Stage::Task ? "task_buffers" : "mesh_buffers");
        const auto insts{Parse(code)};
        REQUIRE(VariableOfClass(insts, spv::StorageClass::Uniform) != 0);
        REQUIRE(VariableOfClass(insts, spv::StorageClass::StorageBuffer) != 0);
    }
}

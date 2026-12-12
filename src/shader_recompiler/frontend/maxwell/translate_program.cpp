// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <bit>
#include <bitset>
#include <cstddef>
#include <memory>
#include <optional>
#include <vector>
#include <queue>

#include "common/settings.h"
#include "shader_recompiler/exception.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/ir_emitter.h"
#include "shader_recompiler/frontend/ir/post_order.h"
#include "shader_recompiler/frontend/maxwell/structured_control_flow.h"
#include "shader_recompiler/frontend/maxwell/translate/translate.h"
#include "shader_recompiler/frontend/maxwell/translate_program.h"
#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/ir_opt/passes.h"
#include "shader_recompiler/ir_opt/conditional_phi.h"

namespace Shader::Maxwell {
namespace {
IR::BlockList GenerateBlocks(const IR::AbstractSyntaxList& syntax_list) {
    size_t num_syntax_blocks{};
    for (const auto& node : syntax_list) {
        if (node.type == IR::AbstractSyntaxNode::Type::Block) {
            ++num_syntax_blocks;
        }
    }
    IR::BlockList blocks;
    blocks.reserve(num_syntax_blocks);
    u32 order_index{};
    for (const auto& node : syntax_list) {
        if (node.type == IR::AbstractSyntaxNode::Type::Block) {
            blocks.push_back(node.data.block);
            blocks.back()->SetOrder(order_index++);
        }
    }
    return blocks;
}

void RemoveUnreachableBlocks(IR::Program& program) {
    // Some blocks might be unreachable if a function call exists unconditionally
    // If this happens the number of blocks and post order blocks will mismatch
    if (program.blocks.size() == program.post_order_blocks.size()) {
        return;
    }
    const auto begin{program.blocks.begin() + 1};
    const auto end{program.blocks.end()};
    const auto pred{[](IR::Block* block) { return block->ImmPredecessors().empty(); }};
    program.blocks.erase(std::remove_if(begin, end, pred), end);
}

void CollectInterpolationInfo(Environment& env, IR::Program& program) {
    if (program.stage != Stage::Fragment) {
        return;
    }
    const ProgramHeader& sph{env.SPH()};
    for (size_t index = 0; index < IR::NUM_GENERICS; ++index) {
        std::optional<PixelImap> imap;
        for (const PixelImap value : sph.ps.GenericInputMap(static_cast<u32>(index))) {
            if (value == PixelImap::Unused) {
                continue;
            }
            if (imap && imap != value) {
                throw NotImplementedException("Per component interpolation");
            }
            imap = value;
        }
        if (!imap) {
            continue;
        }
        program.info.interpolation[index] = [&] {
            switch (*imap) {
            case PixelImap::Unused:
            case PixelImap::Perspective:
                return Interpolation::Smooth;
            case PixelImap::Constant:
                return Interpolation::Flat;
            case PixelImap::ScreenLinear:
                return Interpolation::NoPerspective;
            }
            throw NotImplementedException("Unknown interpolation {}", *imap);
        }();
    }
}

void AddNVNStorageBuffers(IR::Program& program) {
    if (!program.info.uses_global_memory) {
        return;
    }
    const u32 driver_cbuf{0};
    const u32 descriptor_size{0x10};
    const u32 num_buffers{16};
    const u32 base{[&] {
        switch (program.stage) {
        case Stage::VertexA:
        case Stage::VertexB:
        case Stage::Task: // bound in the vertex slot (B4, docs/native-shader-gaps.md S15.44 5a)
            return 0x110u;
        case Stage::TessellationControl:
            return 0x210u;
        case Stage::TessellationEval:
        case Stage::Mesh: // bound in the tessellation slot
            return 0x310u;
        case Stage::Geometry:
            return 0x410u;
        case Stage::Fragment:
            return 0x510u;
        case Stage::Compute:
            return 0x310u;
        }
        throw InvalidArgument("Invalid stage {}", program.stage);
    }()};
    auto& descs{program.info.storage_buffers_descriptors};
    for (u32 index = 0; index < num_buffers; ++index) {
        if (!program.info.nvn_buffer_used[index]) {
            continue;
        }
        const u32 offset{base + index * descriptor_size};
        const auto it{std::ranges::find_if(descs, [=](const StorageBufferDescriptor& desc) {
            // Inventory 7.9.42: a table entry at the same constant buffer word is another buffer.
            return desc.cbuf_index == driver_cbuf && desc.cbuf_offset == offset &&
                   desc.indirect_offset == ~0U && !desc.is_bindless_cbuf;
        })};
        // A descriptor written through here is written by a store that stayed global: no extent (inventory 7.9.26).
        const auto write_proof{program.info.stores_global_memory ? StorageWriteProof::GlobalWriteLeft
                                                                 : StorageWriteProof::NotWritten};
        if (it != descs.end()) {
            if (program.info.stores_global_memory) {
                it->write_extent = StorageWriteExtent{};
                it->write_proof = write_proof;
                it->write_proof_detail = 0;
            }
            it->is_written |= program.info.stores_global_memory;
            continue;
        }
        descs.push_back({
            .cbuf_index = driver_cbuf,
            .cbuf_offset = offset,
            .count = 1,
            .is_written = program.info.stores_global_memory,
            .write_extent = {},
            .write_proof = write_proof,
            .write_proof_detail = 0,
        });
    }
}

using IR::IsLegacyAttribute; //rescoped to attribute.h to make it visible in load_store_attribute.cpp IPA

std::map<IR::Attribute, IR::Attribute> GenerateLegacyToGenericMappings(
    const VaryingState& state, std::queue<IR::Attribute> unused_generics,
    const std::map<IR::Attribute, IR::Attribute>& previous_stage_mapping) {
    std::map<IR::Attribute, IR::Attribute> mapping;
    auto update_mapping = [&mapping, &unused_generics, previous_stage_mapping](IR::Attribute attr,
                                                                               size_t count) {
        if (previous_stage_mapping.find(attr) != previous_stage_mapping.end()) {
            for (size_t i = 0; i < count; ++i) {
                mapping.insert({attr + i, previous_stage_mapping.at(attr + i)});
            }
        } else {
            for (size_t i = 0; i < count; ++i) {
                mapping.insert({attr + i, unused_generics.front() + i});
            }
            unused_generics.pop();
        }
    };
    for (size_t index = 0; index < 4; ++index) {
        auto attr = IR::Attribute::ColorFrontDiffuseR + index * 4;
        if (state.AnyComponent(attr)) {
            update_mapping(attr, 4);
        }
    }
    if (state[IR::Attribute::FogCoordinate]) {
        update_mapping(IR::Attribute::FogCoordinate, 1);
    }
    for (size_t index = 0; index < IR::NUM_FIXEDFNCTEXTURE; ++index) {
        auto attr = IR::Attribute::FixedFncTexture0S + index * 4;
        if (state.AnyComponent(attr)) {
            update_mapping(attr, 4);
        }
    }
    return mapping;
}

void EmitGeometryPassthrough(IR::IREmitter& ir, const IR::Program& program,
                             const Shader::VaryingState& passthrough_mask,
                             bool passthrough_position,
                             std::optional<IR::Attribute> passthrough_layer_attr,
                             std::optional<IR::Reg> viewport_mask_reg) {
    constexpr std::array CULLED_POSITION{2.0f, 2.0f, 2.0f, 1.0f};
    IR::U1 culled{ir.Imm1(false)};
    IR::U32 viewport{ir.Imm32(0)};
    if (viewport_mask_reg) {
        const IR::U32 mask{ir.GetReg(*viewport_mask_reg)};
        const IR::U32 lowest_bit{ir.BitwiseAnd(mask, IR::U32{ir.INeg(mask)})};
        culled = ir.IEqual(mask, ir.Imm32(0));
        viewport = IR::U32{ir.Select(culled, ir.Imm32(0), ir.FindUMsb(lowest_bit))};
    }
    for (u32 i = 0; i < program.output_vertices; i++) {
        // Assign generics from input
        for (u32 j = 0; j < 32; j++) {
            if (!passthrough_mask.Generic(j)) {
                continue;
            }

            const IR::Attribute attr = IR::Attribute::Generic0X + (j * 4);
            ir.SetAttribute(attr + 0, ir.GetAttribute(attr + 0, ir.Imm32(i)), ir.Imm32(0));
            ir.SetAttribute(attr + 1, ir.GetAttribute(attr + 1, ir.Imm32(i)), ir.Imm32(0));
            ir.SetAttribute(attr + 2, ir.GetAttribute(attr + 2, ir.Imm32(i)), ir.Imm32(0));
            ir.SetAttribute(attr + 3, ir.GetAttribute(attr + 3, ir.Imm32(i)), ir.Imm32(0));
        }

        if (passthrough_position) {
            // Assign position from input
            const IR::Attribute attr = IR::Attribute::PositionX;
            for (u32 component = 0; component < 4; ++component) {
                IR::F32 value{ir.GetAttribute(attr + component, ir.Imm32(i))};
                if (viewport_mask_reg) {
                    value = IR::F32{
                        ir.Select(culled, ir.Imm32(CULLED_POSITION[component]), value)};
                }
                ir.SetAttribute(attr + component, value, ir.Imm32(0));
            }
        }

        if (viewport_mask_reg) {
            ir.SetAttribute(IR::Attribute::ViewportIndex, ir.BitCast<IR::F32>(viewport),
                            ir.Imm32(0));
        }

        if (passthrough_layer_attr) {
            // Assign layer
            ir.SetAttribute(IR::Attribute::Layer, ir.GetAttribute(*passthrough_layer_attr),
                            ir.Imm32(0));
        }

        // Emit vertex
        ir.EmitVertex(ir.Imm32(0));
    }
    ir.EndPrimitive(ir.Imm32(0));
}

u32 GetOutputTopologyVertices(OutputTopology output_topology) {
    switch (output_topology) {
    case OutputTopology::PointList:
        return 1;
    case OutputTopology::LineStrip:
        return 2;
    default:
        return 3;
    }
}

std::optional<IR::Reg> FindFreeRegister(const IR::Program& program) {
    std::bitset<IR::NUM_REGS> used;
    for (IR::Block* const block : program.blocks) {
        for (const IR::Inst& inst : block->Instructions()) {
            const IR::Opcode opcode{inst.GetOpcode()};
            if (opcode == IR::Opcode::GetRegister || opcode == IR::Opcode::SetRegister) {
                used.set(IR::RegIndex(inst.Arg(0).Reg()));
            }
        }
    }
    for (size_t index = IR::NUM_USER_REGS; index-- > 0;) {
        if (!used.test(index)) {
            return static_cast<IR::Reg>(index);
        }
    }
    return std::nullopt;
}

std::optional<IR::Reg> LowerViewportMask(const IR::Program& program) {
    const std::optional<IR::Reg> reg{FindFreeRegister(program)};
    if (!reg || program.blocks.empty()) {
        return std::nullopt;
    }
    bool stores_mask{};
    for (IR::Block* const block : program.blocks) {
        for (IR::Inst& inst : block->Instructions()) {
            if (inst.GetOpcode() != IR::Opcode::SetAttribute ||
                inst.Arg(0).Attribute() != IR::Attribute::ViewportMask) {
                continue;
            }
            IR::IREmitter ir{*block, IR::Block::InstructionList::s_iterator_to(inst)};
            ir.SetReg(*reg, ir.BitCast<IR::U32>(IR::F32{inst.Arg(1)}));
            inst.Invalidate();
            stores_mask = true;
        }
    }
    if (!stores_mask) {
        return std::nullopt;
    }
    IR::Block& entry{*program.blocks.front()};
    IR::IREmitter ir{entry, entry.begin()};
    ir.SetReg(*reg, ir.Imm32(1));
    return reg;
}

void LowerGeometryPassthrough(const IR::Program& program, const HostTranslateInfo& host_info) {
    std::optional<IR::Reg> viewport_mask_reg;
    if (!host_info.support_viewport_mask) {
        viewport_mask_reg = LowerViewportMask(program);
    }
    for (IR::Block* const block : program.blocks) {
        for (IR::Inst& inst : block->Instructions()) {
            if (inst.GetOpcode() == IR::Opcode::Epilogue) {
                IR::IREmitter ir{*block, IR::Block::InstructionList::s_iterator_to(inst)};
                EmitGeometryPassthrough(
                    ir, program, program.info.passthrough,
                    program.info.passthrough.AnyComponent(IR::Attribute::PositionX), {},
                    viewport_mask_reg);
            }
        }
    }
}

void TightenOutputVertices(IR::Program& program) {
    if (program.stage != Stage::Geometry || program.is_geometry_passthrough) {
        return;
    }
    const bool has_loops = std::ranges::any_of(program.syntax_list, [](const auto& node) {
        return node.type == IR::AbstractSyntaxNode::Type::Loop;
    });
    if (has_loops) {
        return;
    }
    u32 num_emits = 0;
    for (IR::Block* const block : program.blocks) {
        for (const IR::Inst& inst : block->Instructions()) {
            if (inst.GetOpcode() == IR::Opcode::EmitVertex) {
                ++num_emits;
            }
        }
    }
    if (num_emits != 0) {
        program.output_vertices = (std::min)(program.output_vertices, num_emits);
    }
}
// The lines of a 32-element group in a mesh program's stage buffer: one per attribute an output map enables, in
// attribute order (system values B, then generics), as Frizti/Fritchii fritchii-v5.8.4 (4f5c531) AddMeshLines.
// S15-B5 (docs/native-shader-gaps.md S15.48): an output nothing can carry is refused with its own reason, never dropped
// as a dead generic. S15-D23 (S15.52): PrimitiveId, layer and viewport per vertex, and point size and position per
// primitive, have no output in VK_EXT_mesh_shader; like the reference, their lines stay in the layout without an
// output, and the count is returned for a warning.
u32 AddMeshLines(const ProgramHeader& sph, bool per_primitive, boost::container::static_vector<u32, 136>& lines) {
    const char* const kind{per_primitive ? "primitive header" : "mesh program header"};
    const auto* const bytes{reinterpret_cast<const u8*>(&sph)};
    const size_t systemb{offsetof(ProgramHeader, vtg.omap_systemb)};
    const size_t systemc{offsetof(ProgramHeader, vtg.omap_systemc)};
    // OmapSystemValuesA (3 bytes before B: tessellation factors, VprsTableIndex and the like), OmapColor (2 bytes
    // before C), OmapFixedFncTexture (5 bytes after C) and OmapReserved (the last byte) have no mesh output here.
    const auto refuse_bytes = [&](size_t offset, size_t count, const char* what) {
        for (size_t index = 0; index < count; ++index) {
            if (bytes[offset + index] != 0) {
                throw NotImplementedException("Mesh output in {} of the {} (byte {:#x} is {:#04x})", what, kind,
                                              offset + index, bytes[offset + index]);
            }
        }
    };
    refuse_bytes(systemb - 3, 3, "system values A");
    refuse_bytes(systemc - 2, 2, "colors");
    refuse_bytes(systemc + 2, 6, "fixed function textures or the reserved byte");
    const auto& c{sph.vtg.omap_systemc};
    if (c.clip_distances != 0) {
        throw NotImplementedException("Mesh clip distance outputs in the {} (mask {:#x})", kind,
                                      c.clip_distances.Value());
    }
    if (c.point_sprite_s != 0 || c.point_sprite_t != 0 || c.fog_coordinate != 0 || c.tessellation_eval_point_u != 0 ||
        c.tessellation_eval_point_v != 0 || c.instance_id != 0 || c.vertex_id != 0) {
        throw NotImplementedException("Mesh system value C outputs in the {} ({:#06x})", kind,
                                      static_cast<u32>(bytes[systemc]) | (static_cast<u32>(bytes[systemc + 1]) << 8));
    }
    const u32 systemb_bits{sph.vtg.omap_systemb.raw};
    // Bits 0..2: PrimitiveId, Layer, ViewportIndex; 3: PointSize; 4..7: position.
    const u32 without_output{per_primitive ? (systemb_bits & 0xf8u) : (systemb_bits & 0x07u)};
    for (u32 bit = 0; bit < 8; ++bit) {
        if (((systemb_bits >> bit) & 1) != 0) {
            lines.push_back(static_cast<u32>(IR::Attribute::PrimitiveId) + bit);
        }
    }
    for (u32 generic = 0; generic < 32; ++generic) {
        const std::array<bool, 4> mask{sph.vtg.OutputGeneric(generic)};
        for (u32 element = 0; element < 4; ++element) {
            if (mask[element]) {
                lines.push_back(static_cast<u32>(IR::Attribute::Generic0X) + generic * 4 + element);
            }
        }
    }
    return static_cast<u32>(std::popcount(without_output));
}

} // Anonymous namespace

// Task and mesh programs (B4, docs/native-shader-gaps.md S15.44 5a), from the mesh registers of the environment:
// SET_MESH_SHADER_A: topology 3:0, max vertex 12:4, max primitive 22:13; SET_MESH_SHADER_B: mesh threads 25:20;
// SET_MESH_INIT_SHADER: task threads 5:0, local buffer lines 20:12, lines passed to the mesh stage 30:22 (lines are
// 128 bytes). As Frizti/Fritchii fritchii-v5.8.4 (4f5c531) TranslateProgram.
void SetMeshInfo(IR::Program& program, Environment& env) {
    const auto& registers{env.MeshRegisters()};
    const u32 shader_a{registers[0]};
    const u32 shader_b{registers[1]};
    const u32 init{registers[2]};
    const u32 lines{(std::max)((init >> 12) & 0x1ff, (init >> 22) & 0x1ff)};
    program.mesh.payload_words = (std::max)(lines, 1U) * 32;
    program.mesh.topology = shader_a & 0xf;
    program.mesh.max_vertices = (shader_a >> 4) & 0x1ff;
    program.mesh.max_primitives = (shader_a >> 13) & 0x3ff;
    const u32 threads{program.stage == Stage::Task ? init & 0x3f : (shader_b >> 20) & 0x3f};
    program.workgroup_size = {(std::max)(threads, 1U), 1, 1};
    // The program's own shared memory has no known size here (no QMD), so a shared access would have no variable.
    for (const IR::Block* const block : program.blocks) {
        for (const IR::Inst& inst : block->Instructions()) {
            if (IR::NameOf(inst.GetOpcode()).find("Shared") != std::string_view::npos) {
                throw NotImplementedException("Shared memory access {} in a {} program", inst.GetOpcode(),
                                              program.stage == Stage::Task ? "task" : "mesh");
            }
        }
    }
    if (program.stage != Stage::Mesh) {
        return;
    }
    if (program.mesh.topology != 0 && program.mesh.topology != 1 && program.mesh.topology != 4) {
        throw NotImplementedException("Mesh output topology {} (SET_MESH_SHADER_A {:#010x})", program.mesh.topology,
                                      shader_a);
    }
    if (program.mesh.max_vertices == 0 || program.mesh.max_primitives == 0) {
        throw NotImplementedException("Mesh output limits of {} vertices and {} primitives (SET_MESH_SHADER_A "
                                      "{:#010x})",
                                      program.mesh.max_vertices, program.mesh.max_primitives, shader_a);
    }
    program.mesh.dropped_lines = AddMeshLines(env.SPH(), false, program.mesh.vertex_lines) +
                                 AddMeshLines(env.MeshPrimitiveHeader(), true, program.mesh.primitive_lines);
    if (program.mesh.dropped_lines != 0) {
        program.info.degradations.Record(Degradation::MeshHeaderLineWithoutOutput, program.mesh.dropped_lines);
    }
    // A generic location is either per vertex or per primitive: two outputs at one location are invalid SPIR-V.
    const auto generic_of = [](u32 line) -> std::optional<u32> {
        const auto attribute{static_cast<IR::Attribute>(line)};
        return IR::IsGeneric(attribute) ? std::optional<u32>{IR::GenericAttributeIndex(attribute)} : std::nullopt;
    };
    for (const u32 primitive_line : program.mesh.primitive_lines) {
        const std::optional<u32> generic{generic_of(primitive_line)};
        for (const u32 vertex_line : program.mesh.vertex_lines) {
            if (generic && generic == generic_of(vertex_line)) {
                throw NotImplementedException("Mesh generic {} written both per vertex and per primitive", *generic);
            }
        }
    }
}
IR::Program TranslateProgram(ObjectPool<IR::Inst>& inst_pool, ObjectPool<IR::Block>& block_pool,
                             Environment& env, Flow::CFG& cfg, const HostTranslateInfo& host_info) {
    HostTranslateInfo normalized_host_info{host_info};
    normalized_host_info.ApplyDescriptorLimitPolicy();

    IR::Program program;
    program.syntax_list = BuildASL(inst_pool, block_pool, env, cfg, normalized_host_info, program.info.degradations);
    program.blocks = GenerateBlocks(program.syntax_list);
    program.post_order_blocks = PostOrder(program.syntax_list.front());
    program.stage = env.ShaderStage();
    program.local_memory_size = env.LocalMemorySize();
    switch (program.stage) {
    case Stage::TessellationControl: {
        const ProgramHeader& sph{env.SPH()};
        program.invocations = sph.common2.threads_per_input_primitive;
        break;
    }
    case Stage::Geometry: {
        const ProgramHeader& sph{env.SPH()};
        program.output_topology = sph.common3.output_topology;
        program.output_vertices = sph.common4.max_output_vertices;
        program.invocations = sph.common2.threads_per_input_primitive;
        program.is_geometry_passthrough = sph.common0.geometry_passthrough != 0;
        if (program.is_geometry_passthrough) {
            const auto& mask{env.GpPassthroughMask()};
            for (size_t i = 0; i < mask.size() * 32; ++i) {
                program.info.passthrough.mask[i] = ((mask[i / 32] >> (i % 32)) & 1) == 0;
            }

            if (!normalized_host_info.support_geometry_shader_passthrough) {
                program.output_vertices = GetOutputTopologyVertices(program.output_topology);
                LowerGeometryPassthrough(program, normalized_host_info);
            }
        }
        break;
    }
    case Stage::Compute:
        program.workgroup_size = env.WorkgroupSize();
        program.shared_memory_size = env.SharedMemorySize();
        break;
    case Stage::Task:
    case Stage::Mesh:
        SetMeshInfo(program, env);
        break;
    default:
        break;
    }
    RemoveUnreachableBlocks(program);

    // Replace instructions before the SSA rewrite
    if (!normalized_host_info.support_float64) {
        Optimization::LowerFp64ToFp32(program);
    }
    if (!normalized_host_info.support_float16) {
        Optimization::LowerFp16ToFp32(program);
    }
    if (!normalized_host_info.support_int64) {
        Optimization::LowerInt64ToInt32(program);
    }
    if (!normalized_host_info.support_conditional_barrier) {
        Optimization::ConditionalBarrierPass(program);
    }
    Optimization::SsaRewritePass(program);
    Optimization::ConditionalPhi::Fold(program);

    Optimization::ConstantPropagationPass(env, program);

    Optimization::PositionPass(env, program);

    Optimization::GlobalMemoryToStorageBufferPass(env, program, normalized_host_info);
    Optimization::GeometryCompactionPass(program, normalized_host_info);
    Optimization::TexturePass(env, program, normalized_host_info);

    if (Settings::values.resolution_info.active) {
        Optimization::RescalingPass(program);
    }
    Optimization::DeadCodeEliminationPass(program);
    TightenOutputVertices(program);
    if (Settings::values.renderer_debug) {
        Optimization::VerificationPass(program);
    }
    Optimization::CollectShaderInfoPass(env, program);
    program.info.is_task = program.stage == Stage::Task;
    program.info.is_mesh = program.stage == Stage::Mesh;
    if (program.stage == Stage::Mesh) {
        // Its outputs come from the stage buffer lines, not attribute stores; the next stage reads what they name.
        for (const u32 line : program.mesh.vertex_lines) {
            program.info.stores.Set(static_cast<IR::Attribute>(line), true);
        }
        for (const u32 line : program.mesh.primitive_lines) {
            program.info.stores.Set(static_cast<IR::Attribute>(line), true);
        }
    }
    Optimization::LayerPass(program, normalized_host_info);
    Optimization::VendorWorkaroundPass(program);

    CollectInterpolationInfo(env, program);
    AddNVNStorageBuffers(program);
    return program;
}

IR::Program MergeDualVertexPrograms(IR::Program& vertex_a, IR::Program& vertex_b,
                                    Environment& env_vertex_b) {
    IR::Program result{};
    Optimization::VertexATransformPass(vertex_a);
    Optimization::VertexBTransformPass(vertex_b);
    for (const auto& term : vertex_a.syntax_list) {
        if (term.type != IR::AbstractSyntaxNode::Type::Return) {
            result.syntax_list.push_back(term);
        }
    }
    result.syntax_list.insert(result.syntax_list.end(), vertex_b.syntax_list.begin(),
                              vertex_b.syntax_list.end());
    result.blocks = GenerateBlocks(result.syntax_list);
    result.post_order_blocks = vertex_b.post_order_blocks;
    for (const auto& block : vertex_a.post_order_blocks) {
        result.post_order_blocks.push_back(block);
    }
    result.stage = Stage::VertexB;
    result.info = vertex_a.info;
    result.local_memory_size = (std::max)(vertex_a.local_memory_size, vertex_b.local_memory_size);
    result.info.loads.mask |= vertex_b.info.loads.mask;
    result.info.stores.mask |= vertex_b.info.stores.mask;

    Optimization::JoinTextureInfo(result.info, vertex_b.info);
    Optimization::JoinStorageInfo(result.info, vertex_b.info);
    // R4: the degradations the passes recorded for VertexB (the mirrored fields keep their own join, S16.17).
    result.info.degradations.Join(vertex_b.info.degradations);
    Optimization::DeadCodeEliminationPass(result);
    if (Settings::values.renderer_debug) {
        Optimization::VerificationPass(result);
    }
    Optimization::CollectShaderInfoPass(env_vertex_b, result);
    return result;
}

void ConvertLegacyToGeneric(IR::Program& program, const Shader::RuntimeInfo& runtime_info) {
    auto& stores = program.info.stores;
    if (stores.Legacy()) {
        std::queue<IR::Attribute> unused_output_generics{};
        for (size_t index = 0; index < IR::NUM_GENERICS; ++index) {
            if (!stores.Generic(index)) {
                unused_output_generics.push(IR::Attribute::Generic0X + index * 4);
            }
        }
        program.info.legacy_stores_mapping =
            GenerateLegacyToGenericMappings(stores, unused_output_generics, {});
        for (IR::Block* const block : program.post_order_blocks) {
            for (IR::Inst& inst : block->Instructions()) {
                switch (inst.GetOpcode()) {
                case IR::Opcode::SetAttribute: {
                    const auto attr = inst.Arg(0).Attribute();
                    if (IsLegacyAttribute(attr)) {
                        stores.Set(program.info.legacy_stores_mapping[attr], true);
                        inst.SetArg(0, Shader::IR::Value(program.info.legacy_stores_mapping[attr]));
                    }
                    break;
                }
                default:
                    break;
                }
            }
        }
    }

    auto& loads = program.info.loads;
    if (loads.Legacy()) {
        std::queue<IR::Attribute> unused_input_generics{};
        for (size_t index = 0; index < IR::NUM_GENERICS; ++index) {
            const AttributeType input_type{runtime_info.generic_input_types[index]};
            if (!runtime_info.previous_stage_stores.Generic(index) || !loads.Generic(index) ||
                input_type == AttributeType::Disabled) {
                unused_input_generics.push(IR::Attribute::Generic0X + index * 4);
            }
        }
        auto mappings = GenerateLegacyToGenericMappings(
            loads, unused_input_generics, runtime_info.previous_stage_legacy_stores_mapping);
        for (IR::Block* const block : program.post_order_blocks) {
            for (IR::Inst& inst : block->Instructions()) {
                switch (inst.GetOpcode()) {
                case IR::Opcode::GetAttribute: {
                    const auto attr = inst.Arg(0).Attribute();
                    if (IsLegacyAttribute(attr)) {
                        loads.Set(mappings[attr], true);
                        inst.SetArg(0, Shader::IR::Value(mappings[attr]));
                    }
                    break;
                }
                default:
                    break;
                }
            }
        }
    }
}

IR::Program GenerateGeometryPassthrough(ObjectPool<IR::Inst>& inst_pool,
                                        ObjectPool<IR::Block>& block_pool,
                                        const HostTranslateInfo& host_info,
                                        IR::Program& source_program,
                                        Shader::OutputTopology output_topology) {
    IR::Program program;
    program.stage = Stage::Geometry;
    program.output_topology = output_topology;
    program.output_vertices = GetOutputTopologyVertices(output_topology);

    program.is_geometry_passthrough = false;
    program.info.loads.mask = source_program.info.stores.mask;
    program.info.stores.mask = source_program.info.stores.mask;
    program.info.stores.Set(IR::Attribute::Layer, true);
    program.info.stores.Set(source_program.info.emulated_layer, false);

    IR::Block* current_block = block_pool.Create(inst_pool);
    auto& node{program.syntax_list.emplace_back()};
    node.type = IR::AbstractSyntaxNode::Type::Block;
    node.data.block = current_block;

    IR::IREmitter ir{*current_block};
    EmitGeometryPassthrough(ir, program, program.info.stores, true,
                            source_program.info.emulated_layer, std::nullopt);

    IR::Block* return_block{block_pool.Create(inst_pool)};
    IR::IREmitter{*return_block}.Epilogue();
    current_block->AddBranch(return_block);

    auto& merge{program.syntax_list.emplace_back()};
    merge.type = IR::AbstractSyntaxNode::Type::Block;
    merge.data.block = return_block;
    program.syntax_list.emplace_back().type = IR::AbstractSyntaxNode::Type::Return;

    program.blocks = GenerateBlocks(program.syntax_list);
    program.post_order_blocks = PostOrder(program.syntax_list.front());
    Optimization::SsaRewritePass(program);
    Optimization::ConditionalPhi::Fold(program);

    return program;
}

IR::Program GenerateTessellationPassthrough(ObjectPool<IR::Inst>& inst_pool,
                                            ObjectPool<IR::Block>& block_pool,
                                            const IR::Program& vertex, u32 patch_size,
                                            const std::array<u32, 6>& levels,
                                            bool copy_clip_distances) {
    using Type = IR::AbstractSyntaxNode::Type;
    IR::Program program;
    program.stage = Stage::TessellationControl;
    program.invocations = patch_size;
    program.info.uses_invocation_id = true;
    program.info.stores_tess_level_outer = true;
    program.info.stores_tess_level_inner = true;
    program.info.legacy_stores_mapping = vertex.info.legacy_stores_mapping;

    IR::Block* const entry = block_pool.Create(inst_pool);
    IR::Block* const patch = block_pool.Create(inst_pool);
    IR::Block* const exit = block_pool.Create(inst_pool);
    IR::IREmitter ir{*entry};
    const auto invocation = ir.InvocationId();
    for (size_t i = 0; i < vertex.info.stores.mask.size(); ++i) {
        const auto attr = static_cast<IR::Attribute>(i);
        const bool per_vertex = IR::IsGeneric(attr) ||
                                (attr >= IR::Attribute::PositionX && attr <= IR::Attribute::PositionW);
        const bool clip_distance = attr >= IR::Attribute::ClipDistance0 &&
                                   attr <= IR::Attribute::ClipDistance7;
        if ((per_vertex && vertex.info.stores[attr]) ||
            (clip_distance && copy_clip_distances)) {
            program.info.loads.Set(attr, true);
            program.info.stores.Set(attr, true);
            ir.SetAttribute(attr, ir.GetAttribute(attr, invocation), invocation);
        }
    }
    const auto first_invocation = ir.IEqual(invocation, ir.Imm32(0));
    entry->AddBranch(patch);
    entry->AddBranch(exit);
    patch->AddBranch(exit);
    IR::IREmitter patch_ir{*patch};
    for (size_t i = 0; i < levels.size(); ++i) {
        const auto attr = static_cast<IR::Patch>(static_cast<u64>(IR::Patch::TessellationLodLeft) + i);
        patch_ir.SetPatch(attr, patch_ir.Imm32(std::bit_cast<float>(levels[i])));
    }
    IR::IREmitter{*exit}.Epilogue();
    program.syntax_list = {
        {.data = {.block = entry}, .type = Type::Block},
        {.data = {.if_node = {first_invocation, patch, exit}}, .type = Type::If},
        {.data = {.block = patch}, .type = Type::Block},
        {.data = {.end_if = {exit}}, .type = Type::EndIf},
        {.data = {.block = exit}, .type = Type::Block},
        {.type = Type::Return},
    };
    program.blocks = GenerateBlocks(program.syntax_list);
    program.post_order_blocks = PostOrder(program.syntax_list.front());
    return program;
}

} // namespace Shader::Maxwell

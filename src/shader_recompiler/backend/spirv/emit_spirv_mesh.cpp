// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Switch 2 task and mesh programs (B4, docs/native-shader-gaps.md S15.44, closed in S15.48). Port of the native
// VK_EXT_mesh_shader path of Frizti/Fritchii fritchii-v5.8.4 (4f5c531) emit_spirv_mesh.cpp; its compute emulation and
// its draw base push constant are not ported (S15.44 P5).
//
// The programs talk to the hardware through the stage buffer (ISBE): a task program writes the number of mesh
// workgroups at byte 4 of its output region and its payload after it; each mesh workgroup reads that region (its own
// index at byte 0) and writes its vertices and primitives to an attribute region in groups of 32, one 32-word line per
// attribute, plus the primitive count and the vertex index bytes to a map region. Here the task's output region is
// the task payload, the mesh output regions live in workgroup memory, and the epilogue (at the single exit of the
// program, structured_control_flow.cpp converge_exits) hands them to Vulkan.
//
// Changes from the reference, for speed (S15.44): a constant address indexes its region directly, without the clamp
// and the shift (P2), and a mesh read of constant address 0 is the workgroup index without a load (P3). A constant
// address past its region is clamped to the last element as the reference does, and counted (S15-D20: a declared
// approximation, not hardware behaviour). A dynamic address keeps the run time clamp: an access past workgroup memory is
// undefined. Outputs no consumer reads are neither declared nor copied (P1, spirv_emit_context.cpp DefineMesh).
// Deviation: the task prologue zeroes the mesh workgroup count, so a task that writes none launches no mesh workgroup
// (S15.37) instead of reading uninitialized payload memory.

#include <algorithm>
#include <span>

#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/backend/spirv/emit_spirv_instructions.h"
#include "shader_recompiler/backend/spirv/spirv_emit_context.h"
#include "shader_recompiler/exception.h"

namespace Shader::Backend::SPIRV {
namespace {
void Barrier(EmitContext& ctx) {
    ctx.OpControlBarrier(ctx.Const(static_cast<u32>(spv::Scope::Workgroup)),
                         ctx.Const(static_cast<u32>(spv::Scope::Workgroup)),
                         ctx.Const(static_cast<u32>(spv::MemorySemanticsMask::AcquireRelease |
                                                    spv::MemorySemanticsMask::WorkgroupMemory)));
}

Id LocalInvocation(EmitContext& ctx) {
    return ctx.OpCompositeExtract(ctx.U32[1], ctx.OpLoad(ctx.U32[3], ctx.local_invocation_id), 0U);
}

Id WorkgroupX(EmitContext& ctx) {
    return ctx.OpCompositeExtract(ctx.U32[1], ctx.OpLoad(ctx.U32[3], ctx.workgroup_id), 0U);
}

// Element of a stage buffer region of `count` elements addressed by `address >> shift` (S15.44 P2, S15-D20).
Id RegionIndex(EmitContext& ctx, const IR::Value& address, u32 shift, u32 count) {
    if (address.IsImmediate()) {
        u32 index{address.U32() >> shift};
        if (index >= count) {
            ++ctx.mesh_constant_clamps;
            index = count - 1;
        }
        return ctx.Const(index);
    }
    Id index{ctx.Def(address)};
    if (shift != 0) {
        index = ctx.OpShiftRightLogical(ctx.U32[1], index, ctx.Const(shift));
    }
    return ctx.OpUMin(ctx.U32[1], index, ctx.Const(count - 1));
}

Id PayloadWord(EmitContext& ctx, Id index) {
    return ctx.OpAccessChain(ctx.mesh_payload_u32, ctx.mesh_payload, index);
}

Id SharedWord(EmitContext& ctx, Id array, Id index) {
    return ctx.OpAccessChain(ctx.mesh_shared_u32, array, index);
}

// Runs body under `if (condition)`.
template <typename Func>
void If(EmitContext& ctx, Id condition, Func&& body) {
    const Id then_label{ctx.OpLabel()};
    const Id merge_label{ctx.OpLabel()};
    ctx.OpSelectionMerge(merge_label, spv::SelectionControlMask::MaskNone);
    ctx.OpBranchConditional(condition, then_label, merge_label);
    ctx.AddLabel(then_label);
    body();
    ctx.OpBranch(merge_label);
    ctx.AddLabel(merge_label);
}

// First word of element `index` (a vertex or a primitive) in its group: base + (index / 32) * lines * 32 + index % 32.
Id FirstWord(EmitContext& ctx, Id index, u32 base, u32 num_lines) {
    const Id group{ctx.OpShiftRightLogical(ctx.U32[1], index, ctx.Const(5U))};
    const Id slot{ctx.OpBitwiseAnd(ctx.U32[1], index, ctx.Const(31U))};
    return ctx.OpIAdd(ctx.U32[1], ctx.OpIMul(ctx.U32[1], group, ctx.Const(num_lines * 32)),
                      ctx.OpIAdd(ctx.U32[1], slot, ctx.Const(base)));
}

// Copies the kept lines of element `index` from the attribute region; a pruned line costs nothing (P1).
void CopyLines(EmitContext& ctx, Id index, u32 base, std::span<const EmitContext::MeshLineTarget> targets) {
    bool any{};
    for (const auto& target : targets) {
        any |= Sirit::ValidId(target.variable);
    }
    if (!any) {
        return;
    }
    const u32 num_lines{static_cast<u32>(targets.size())};
    const Id first{FirstWord(ctx, index, base, num_lines)};
    for (u32 line = 0; line < num_lines; ++line) {
        const EmitContext::MeshLineTarget& target{targets[line]};
        if (!Sirit::ValidId(target.variable)) {
            continue;
        }
        const Id word{ctx.OpLoad(ctx.U32[1], SharedWord(ctx, ctx.mesh_attributes,
                                                         ctx.OpIAdd(ctx.U32[1], first, ctx.Const(line * 32))))};
        const Id value{target.is_float ? ctx.OpBitcast(ctx.F32[1], word) : word};
        const Id pointer_type{target.is_float ? ctx.output_f32 : ctx.output_u32};
        const Id pointer{target.element == ~0U
                             ? ctx.OpAccessChain(pointer_type, target.variable, index)
                             : ctx.OpAccessChain(pointer_type, target.variable, index, ctx.Const(target.element))};
        ctx.OpStore(pointer, value);
    }
}

// OpenGL-style clip space: z = (z + w) / 2, from the stage buffer's position lines.
void ConvertDepth(EmitContext& ctx, Id vertex) {
    const auto& lines{ctx.mesh_info.vertex_lines};
    const auto z_line{std::ranges::find(lines, static_cast<u32>(IR::Attribute::PositionZ))};
    const auto w_line{std::ranges::find(lines, static_cast<u32>(IR::Attribute::PositionW))};
    if (z_line == lines.end() || w_line == lines.end()) {
        return;
    }
    const Id first{FirstWord(ctx, vertex, 0, static_cast<u32>(lines.size()))};
    const auto read = [&](auto line) {
        const u32 offset{static_cast<u32>(line - lines.begin()) * 32};
        return ctx.OpBitcast(ctx.F32[1],
                             ctx.OpLoad(ctx.U32[1], SharedWord(ctx, ctx.mesh_attributes,
                                                               ctx.OpIAdd(ctx.U32[1], first, ctx.Const(offset)))));
    };
    const Id z{ctx.OpFMul(ctx.F32[1], ctx.OpFAdd(ctx.F32[1], read(z_line), read(w_line)), ctx.Const(0.5f))};
    ctx.OpStore(ctx.OpAccessChain(ctx.output_f32, ctx.output_position, vertex, ctx.Const(2U)), z);
}

void TaskEpilogue(EmitContext& ctx) {
    Barrier(ctx);
    // The mesh workgroup count is word 1 of the output region (byte 4). Above the device limit the launch is undefined
    // behaviour, so it is clamped to it (S15-D29: a declared clamp, as the primitive count's).
    Id count{ctx.OpLoad(ctx.U32[1], PayloadWord(ctx, ctx.Const(1U)))};
    if (ctx.runtime_info.mesh_max_task_launch != 0) {
        count = ctx.OpUMin(ctx.U32[1], count, ctx.Const(ctx.runtime_info.mesh_max_task_launch));
    }
    const Id one{ctx.Const(1U)};
    // Marker for OpEmitMeshTasksEXT count, 1, 1, payload (PatchMeshInstructions).
    ctx.OpStore(count, one);
    ctx.OpStore(one, ctx.mesh_payload);
    ctx.mesh_tasks_marker = {count, one, one, ctx.mesh_payload};
}

void MeshEpilogue(EmitContext& ctx) {
    const MeshInfo& mesh{ctx.mesh_info};
    Barrier(ctx);
    const Id count{ctx.OpUMin(ctx.U32[1], ctx.OpLoad(ctx.U32[1], ctx.mesh_primitive_count),
                              ctx.Const(mesh.max_primitives))};
    const Id max_vertices{ctx.Const(mesh.max_vertices)};
    // Marker for OpSetMeshOutputsEXT max_vertices, count (PatchMeshInstructions).
    ctx.OpStore(max_vertices, count);
    ctx.mesh_outputs_marker = {max_vertices, count};

    const Id invocation{LocalInvocation(ctx)};
    const u32 threads{ctx.mesh_threads};
    const bool convert_depth{ctx.runtime_info.convert_depth_mode && !ctx.profile.support_native_ndc &&
                             Sirit::ValidId(ctx.output_position)};
    // Points need a size per vertex: the fixed state one, unless the program writes its own.
    const bool points{mesh.PrimitiveVertices() == 1};
    const Id point_size{ctx.Const(ctx.runtime_info.fixed_state_point_size.value_or(1.0f))};
    for (u32 first = 0; first < mesh.max_vertices; first += threads) {
        const Id vertex{ctx.OpIAdd(ctx.U32[1], invocation, ctx.Const(first))};
        const auto copy = [&] {
            if (points) {
                ctx.OpStore(ctx.OpAccessChain(ctx.output_f32, ctx.mesh_point_size, vertex), point_size);
            }
            CopyLines(ctx, vertex, 0, ctx.mesh_vertex_targets);
            if (convert_depth) {
                ConvertDepth(ctx, vertex);
            }
        };
        if (first + threads > mesh.max_vertices) {
            If(ctx, ctx.OpULessThan(ctx.U1, vertex, max_vertices), copy);
        } else {
            copy();
        }
    }
    const u32 primitive_vertices{mesh.PrimitiveVertices()};
    for (u32 first = 0; first < mesh.max_primitives; first += threads) {
        const Id primitive{ctx.OpIAdd(ctx.U32[1], invocation, ctx.Const(first))};
        If(ctx, ctx.OpULessThan(ctx.U1, primitive, count), [&] {
            // Vertex indices: map bytes 4 + primitive_vertices * primitive.
            const Id byte{ctx.OpIAdd(ctx.U32[1], ctx.OpIMul(ctx.U32[1], primitive, ctx.Const(primitive_vertices)),
                                     ctx.Const(4U))};
            std::array<Id, 3> indices;
            for (u32 element = 0; element < primitive_vertices; ++element) {
                const Id address{ctx.OpIAdd(ctx.U32[1], byte, ctx.Const(element))};
                indices[element] = ctx.OpLoad(ctx.U32[1], SharedWord(ctx, ctx.mesh_map, address));
            }
            const Id index_type{ctx.U32[primitive_vertices]};
            const Id output_indices{ctx.TypePointer(spv::StorageClass::Output, index_type)};
            ctx.OpStore(ctx.OpAccessChain(output_indices, ctx.mesh_primitive_indices, primitive),
                        primitive_vertices == 1
                            ? indices[0]
                            : ctx.OpCompositeConstruct(index_type,
                                                       std::span<const Id>(indices.data(), primitive_vertices)));
            CopyLines(ctx, primitive, ctx.mesh_primitive_base, ctx.mesh_primitive_targets);
        });
    }
}
} // Anonymous namespace

Id EmitIsbeRead(EmitContext& ctx, const IR::Value& address) {
    if (ctx.stage == Stage::Task) {
        return WorkgroupX(ctx); // the input region holds the workgroup index (VERTEX_ID)
    }
    if (address.IsImmediate()) {
        // P3: address 0 is the workgroup's own index; any other constant is a direct load.
        if (address.U32() == 0) {
            return WorkgroupX(ctx);
        }
        return ctx.OpLoad(ctx.U32[1],
                          PayloadWord(ctx, RegionIndex(ctx, address, 2, ctx.mesh_info.payload_words)));
    }
    const Id word{ctx.OpLoad(ctx.U32[1],
                             PayloadWord(ctx, RegionIndex(ctx, address, 2, ctx.mesh_info.payload_words)))};
    return ctx.OpSelect(ctx.U32[1], ctx.OpIEqual(ctx.U1, ctx.Def(address), ctx.u32_zero_value), WorkgroupX(ctx),
                        word);
}

Id EmitIsbeReadOutput(EmitContext& ctx, const IR::Value& address) {
    if (ctx.stage == Stage::Task) {
        return ctx.OpLoad(ctx.U32[1],
                          PayloadWord(ctx, RegionIndex(ctx, address, 2, ctx.mesh_info.payload_words)));
    }
    return ctx.OpLoad(
        ctx.U32[1],
        SharedWord(ctx, ctx.mesh_attributes, RegionIndex(ctx, address, 2, ctx.mesh_attribute_words)));
}

void EmitIsbeWriteAttribute(EmitContext& ctx, const IR::Value& address, Id value) {
    if (ctx.stage == Stage::Task) {
        ctx.OpStore(PayloadWord(ctx, RegionIndex(ctx, address, 2, ctx.mesh_info.payload_words)), value);
        return;
    }
    ctx.OpStore(SharedWord(ctx, ctx.mesh_attributes, RegionIndex(ctx, address, 2, ctx.mesh_attribute_words)), value);
}

void EmitIsbeWriteMapU8(EmitContext& ctx, const IR::Value& address, Id value) {
    if (ctx.stage != Stage::Mesh) {
        throw NotImplementedException("Stage buffer map write outside mesh programs");
    }
    // Map addresses are bytes; each byte has its own word.
    ctx.OpStore(SharedWord(ctx, ctx.mesh_map, RegionIndex(ctx, address, 0, ctx.mesh_map_bytes)),
                ctx.OpBitwiseAnd(ctx.U32[1], value, ctx.Const(0xffU)));
}

void EmitIsbeWriteMapU32(EmitContext& ctx, const IR::Value& address, Id value) {
    if (ctx.stage != Stage::Mesh) {
        throw NotImplementedException("Stage buffer map write outside mesh programs");
    }
    // Map writes are addressed by their highest byte (base + size - 1): byte 3 is the 32-bit
    // primitive count (bytes 0..3), and addresses >= 7 pack four 8-bit vertex indices into
    // bytes [addr - 3 .. addr] (writePackedPrimitiveIndices4x8NV).
    if (address.IsImmediate()) {
        const u32 addr{address.U32()};
        if (addr == 3) {
            ctx.OpStore(ctx.mesh_primitive_count, value);
            return;
        }
        if (addr < 7) {
            throw NotImplementedException(
                "32-bit stage buffer map write at invalid header byte {:#x}", addr);
        }
        const u32 base{addr - 3};
        for (u32 byte = 0; byte < 4; ++byte) {
            const Id idx{RegionIndex(ctx, IR::Value{base + byte}, 0, ctx.mesh_map_bytes)};
            const Id shifted{byte == 0 ? value
                                       : ctx.OpShiftRightLogical(ctx.U32[1], value, ctx.Const(byte * 8U))};
            ctx.OpStore(SharedWord(ctx, ctx.mesh_map, idx),
                        ctx.OpBitwiseAnd(ctx.U32[1], shifted, ctx.Const(0xffU)));
        }
        return;
    }
    const Id addr_id{ctx.Def(address)};
    const Id is_prim_count{ctx.OpIEqual(ctx.U1, addr_id, ctx.Const(3U))};
    const Id then_label{ctx.OpLabel()};
    const Id else_label{ctx.OpLabel()};
    const Id merge_label{ctx.OpLabel()};
    ctx.OpSelectionMerge(merge_label, spv::SelectionControlMask::MaskNone);
    ctx.OpBranchConditional(is_prim_count, then_label, else_label);

    ctx.AddLabel(then_label);
    ctx.OpStore(ctx.mesh_primitive_count, value);
    ctx.OpBranch(merge_label);

    ctx.AddLabel(else_label);
    const Id base{ctx.OpISub(ctx.U32[1], addr_id, ctx.Const(3U))};
    const Id max_idx{ctx.Const(ctx.mesh_map_bytes - 1)};
    for (u32 byte = 0; byte < 4; ++byte) {
        const Id byte_addr{byte == 0 ? base : ctx.OpIAdd(ctx.U32[1], base, ctx.Const(byte))};
        const Id clamped{ctx.OpUMin(ctx.U32[1], byte_addr, max_idx)};
        const Id shifted{byte == 0 ? value
                                   : ctx.OpShiftRightLogical(ctx.U32[1], value, ctx.Const(byte * 8U))};
        ctx.OpStore(SharedWord(ctx, ctx.mesh_map, clamped),
                    ctx.OpBitwiseAnd(ctx.U32[1], shifted, ctx.Const(0xffU)));
    }
    ctx.OpBranch(merge_label);

    ctx.AddLabel(merge_label);
}

void EmitMeshPrologue(EmitContext& ctx) {
    // No branches here: the entry block's label is a phi predecessor for later blocks.
    if (ctx.stage == Stage::Task) {
        // Every invocation stores the same zero (see the deviation at the top of the file).
        ctx.OpStore(PayloadWord(ctx, ctx.Const(1U)), ctx.u32_zero_value);
    } else {
        ctx.OpStore(ctx.mesh_primitive_count, ctx.u32_zero_value);
    }
    Barrier(ctx);
}

void EmitMeshEpilogue(EmitContext& ctx) {
    if (ctx.stage == Stage::Task) {
        TaskEpilogue(ctx);
    } else {
        MeshEpilogue(ctx);
    }
}

} // namespace Shader::Backend::SPIRV

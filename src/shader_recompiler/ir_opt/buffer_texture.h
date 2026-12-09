// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "shader_recompiler/frontend/ir/ir_emitter.h"
#include "shader_recompiler/frontend/ir/program.h"
#include "shader_recompiler/index_program.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/shader_info.h"
#include "shader_recompiler/ir_opt/control_flow_reachability.h"

namespace Shader::Optimization {
/// Which of the forms of inventory S13 (docs/native-shader-gaps.md S13.1, S13.2) a resolved handle needed. Kept in the
/// address so the pass can count them: nothing the Tracker accepts beyond the original shapes is silent.
enum BufferTextureForm : u32 {
    FormShiftProduct = 1,   ///< The record index is multiplied by a power of two written as a left shift
    FormNextRecord = 2,     ///< The field offset reaches into the following record(s): index + offset / stride
    FormAddressSelect = 4,  ///< The load address is a select between two addresses of the same array and field
    FormUniformWrapper = 8, ///< A Select(VoteAny(true), ...) and/or a first-lane ShuffleIndex around a uniform load
};

struct BufferTextureAddress {
    u32 cbuf_index;
    u32 cbuf_offset;
    u32 offset;
    u32 stride;
    /// The record index the consumer uses. After the Tracker returns it, this includes `index_bias`.
    IR::U32 index;
    /// The record index before `index_bias` is added. Two addresses name the same record when this and the bias match.
    IR::U32 base_index;
    u32 index_bias{};
    u32 forms{};
    u32 handle_and_mask{0xffffffffu};
    u32 handle_umin{};
    u32 handle_or_bits{};
};

namespace BufferTexture {
/// What the buffer-backed path does with a sampling form (docs/native-shader-gaps.md S13.11 and S13.15).
enum class SampleSupport {
    Accepted,            ///< Sampled from the table
    NeedsNullDescriptor, ///< Sampled only where the host has nullDescriptor (a slot of another type binds a typed null)
    Refused,             ///< Not on the table
};

/// The declared table of (operation, type, depth) the buffer-backed path samples. Rows:
/// - SampleImplicitLod and SampleExplicitLod of Color2D or ColorCube without depth: always (the forms before S13b);
/// - the same of ColorArray2D without depth, and SampleDrefImplicitLod and SampleDrefExplicitLod of Color2D with depth:
///   only with nullDescriptor. A record whose view cannot serve the form binds a null view of the descriptor's type,
///   which only the null descriptor provides as such (without it the stand-in is a 2D color image, S13b-B1);
/// - everything else, a Dref of an array included, is refused.
inline SampleSupport Support(IR::Opcode op, TextureType type, bool is_depth, bool null_descriptor) {
    bool sample{}, dref{};
    switch (op) {
    case IR::Opcode::BindlessImageSampleImplicitLod:
    case IR::Opcode::BindlessImageSampleExplicitLod:
        sample = true;
        break;
    case IR::Opcode::BindlessImageSampleDrefImplicitLod:
    case IR::Opcode::BindlessImageSampleDrefExplicitLod:
        dref = true;
        break;
    default:
        return SampleSupport::Refused;
    }
    bool needs_null{};
    if (sample && !is_depth && (type == TextureType::Color2D || type == TextureType::ColorCube)) {
        needs_null = false;
    } else if (sample && !is_depth && type == TextureType::ColorArray2D) {
        needs_null = true;
    } else if (dref && is_depth && type == TextureType::Color2D) {
        needs_null = true;
    } else {
        return SampleSupport::Refused;
    }
    if (needs_null && !null_descriptor) return SampleSupport::NeedsNullDescriptor;
    return SampleSupport::Accepted;
}

/// How many elements a buffer-backed table whose record index is not the same for the whole draw has, or why it has none
/// (docs/native-shader-gaps.md S13.43, item 3). The table holds the records whose read words (the handle, at `offset`,
/// and each active exclusion field) end inside `size` bytes: the buffer may be shared with records of another stride, so
/// its size need not be a multiple of this one. Computed in 64 bits; the caller compares it with the cap and the limits
/// of the device before narrowing it. A refusal leaves `elements` at zero.
struct TableRecordCount {
    u64 elements{};
    const char* refusal{};
};

[[nodiscard]] inline TableRecordCount CountTableRecords(u32 size, u32 size_high, u32 offset, u32 stride,
                                                       const std::array<BufferTextureExclusion, 4>& exclusions) {
    if (!size) return {0, "the size word is zero"};
    if (size_high) return {0, "the size does not fit in 32 bits"};
    if (!stride) return {0, "the stride is zero"};
    u64 record_end = u64{offset} + sizeof(u32);
    for (const auto& field : exclusions) {
        if (!field.mask) continue;
        if (field.offset > stride || stride - field.offset < sizeof(u32))
            return {0, "an exclusion field is outside the record"};
        record_end = (std::max)(record_end, u64{field.offset} + sizeof(u32));
    }
    if (u64{size} < record_end) return {0, "no whole record fits"};
    return {(u64{size} - record_end) / stride + 1, nullptr};
}

inline std::optional<u32> Constant(IR::Value value) {
    value = value.Resolve();
    if (!value.IsImmediate() || value.Type() != IR::Type::U32) return {};
    return value.U32();
}
inline bool Zero(IR::Value value, u32 depth = 0) {
    if (depth > 4) return false;
    if (const auto constant = Constant(value)) return *constant == 0;
    const auto* inst = value.TryInstRecursive();
    if (!inst) return false;
    if (inst->GetOpcode() == IR::Opcode::IMul32)
        return Zero(inst->Arg(0), depth + 1) || Zero(inst->Arg(1), depth + 1);
    return false;
}
inline IR::Value RemoveZeroAdd(IR::Value value) {
    value = value.Resolve();
    const auto* inst = value.TryInstRecursive();
    if (inst && inst->GetOpcode() == IR::Opcode::IAdd32) {
        if (Zero(inst->Arg(0))) return inst->Arg(1).Resolve();
        if (Zero(inst->Arg(1))) return inst->Arg(0).Resolve();
    }
    return value;
}
inline bool CbufLow(IR::Value value, u32 bank, u32 offset) {
    auto* inst = value.TryInstRecursive();
    if (!inst) return false;
    if (inst->GetOpcode() == IR::Opcode::CompositeExtractU32x2) {
        if (Constant(inst->Arg(1)) != 0U) return false;
        inst = inst->Arg(0).TryInstRecursive();
        if (!inst || inst->GetOpcode() != IR::Opcode::GetCbufU32x2) return false;
    } else if (inst->GetOpcode() != IR::Opcode::GetCbufU32) return false;
    return Constant(inst->Arg(0)) == bank && Constant(inst->Arg(1)) == offset;
}
inline bool Half(IR::Value value, u32 position, IR::Value& source) {
    const auto* inst = value.TryInstRecursive();
    if (!inst || inst->GetOpcode() != IR::Opcode::BitFieldUExtract ||
        Constant(inst->Arg(1)) != position || Constant(inst->Arg(2)) != 16U) return false;
    source = inst->Arg(0).Resolve();
    return true;
}
struct Product { IR::Value index; u32 stride; bool shifted{}; };
inline std::optional<Product> Multiply(IR::Value value) {
    const auto* inst = value.TryInstRecursive();
    if (!inst) return {};
    if (inst->GetOpcode() == IR::Opcode::ShiftLeftLogical32) {
        // index << k is index * (1 << k). The 16-bit split below is an IAdd of two products, never a lone shift.
        const auto k = Constant(inst->Arg(1));
        if (!k || *k < 2 || *k > 16) return {};
        return Product{inst->Arg(0), 1U << *k, true};
    }
    if (inst->GetOpcode() == IR::Opcode::IMul32) {
        if (const auto k = Constant(inst->Arg(1))) return Product{inst->Arg(0), *k};
        if (const auto k = Constant(inst->Arg(0))) return Product{inst->Arg(1), *k};
        return {};
    }
    if (inst->GetOpcode() != IR::Opcode::IAdd32) return {};
    for (u32 side = 0; side < 2; ++side) {
        const auto* shift = inst->Arg(side).TryInstRecursive();
        if (!shift || shift->GetOpcode() != IR::Opcode::ShiftLeftLogical32 ||
            Constant(shift->Arg(1)) != 16U) continue;
        const auto high = Multiply(RemoveZeroAdd(shift->Arg(0)));
        const auto low = Multiply(inst->Arg(1 - side));
        IR::Value high_source, low_source;
        if (high && low && high->stride == low->stride &&
            Half(high->index, 16, high_source) && Half(low->index, 0, low_source) &&
            high_source == low_source) return Product{high_source, high->stride};
    }
    return {};
}

/// What a handle load looks like up to its address: the descriptor it reads, the byte offset of the component inside the
/// loaded vector, and the part of the address that is added to the root pointer (`relative`).
struct LoadShape {
    u32 cbuf_index;
    u32 cbuf_offset;
    u64 component;
    IR::Value relative;
};

inline std::optional<LoadShape> ParseLoad(IR::Value value, const Info& info) {
    value = value.Resolve();
    auto* load = value.TryInstRecursive();
    u32 component{};
    if (!load) return {};
    if (load->GetOpcode() == IR::Opcode::CompositeExtractU32x2 ||
        load->GetOpcode() == IR::Opcode::CompositeExtractU32x4) {
        const auto field = Constant(load->Arg(1));
        if (!field || *field > 3) return {};
        component = *field * 4;
        load = load->Arg(0).TryInstRecursive();
    }
    if (!load || (load->GetOpcode() != IR::Opcode::LoadStorage32 &&
                  load->GetOpcode() != IR::Opcode::LoadStorage64 &&
                  load->GetOpcode() != IR::Opcode::LoadStorage128)) return {};
    const auto binding = Constant(load->Arg(0));
    if (!binding || *binding >= info.storage_buffers_descriptors.size()) return {};
    const auto& buffer = info.storage_buffers_descriptors[*binding];
    // Inventory 7.9.42: a table entry's pointer or bindless cbuf is not the constant buffer word CbufLow compares with.
    if (buffer.count != 1 || buffer.is_written || buffer.indirect_offset != ~0U || buffer.is_bindless_cbuf) return {};
    const auto* subtract = load->Arg(1).TryInstRecursive();
    if (!subtract || subtract->GetOpcode() != IR::Opcode::ISub32) return {};
    const auto* align = subtract->Arg(1).TryInstRecursive();
    if (!align || align->GetOpcode() != IR::Opcode::BitwiseAnd32 ||
        !CbufLow(align->Arg(0), buffer.cbuf_index, buffer.cbuf_offset)) return {};
    const auto mask = Constant(align->Arg(1));
    if (!mask || !*mask || ((~*mask + 1U) & ~*mask) != 0) return {};
    const auto* address = subtract->Arg(0).TryInstRecursive();
    IR::Value relative;
    if (CbufLow(subtract->Arg(0), buffer.cbuf_index, buffer.cbuf_offset)) {
        relative = IR::Value{0U};
    } else if (address && address->GetOpcode() == IR::Opcode::IAdd32) {
        if (CbufLow(address->Arg(0), buffer.cbuf_index, buffer.cbuf_offset)) relative = address->Arg(1);
        else if (CbufLow(address->Arg(1), buffer.cbuf_index, buffer.cbuf_offset)) relative = address->Arg(0);
        else return {};
    } else {
        return {};
    }
    return LoadShape{buffer.cbuf_index, buffer.cbuf_offset, component, relative};
}

/// A field `total` bytes from the start of the record named by `index`. Past the end of the record it is the same field of a
/// later record: index + total / stride, field total % stride. The bias only points beyond the last element of the table when
/// the program itself reads outside it, which holds for any dynamic index (S13.2). A misaligned field is refused.
inline std::optional<BufferTextureAddress> MakeAddress(const LoadShape& shape, IR::Value index, u32 stride, u64 total,
                                                       u32 forms) {
    if (!stride || (stride & 3)) return {};
    u32 bias = 0;
    u64 offset = total;
    if (offset >= stride) {
        if (offset & 3) return {};
        const u64 records = offset / stride;
        if (records > 0xffff) return {};
        bias = static_cast<u32>(records);
        offset %= stride;
        forms |= FormNextRecord;
    }
    if (stride - offset < 4) return {};
    return BufferTextureAddress{shape.cbuf_index, shape.cbuf_offset, static_cast<u32>(offset), stride,
                                IR::U32{index}, IR::U32{index}, bias, forms};
}

/// `relative` as index * stride + field: the optional constant on the right is the field, the rest must be a product.
/// A constant `relative` addresses a single fixed field in record 0 (stride = total + 4).
inline std::optional<BufferTextureAddress> ResolveRelative(const LoadShape& shape, IR::Value relative) {
    u64 offset = shape.component;
    if (const auto fixed = Constant(relative)) {
        const u64 total = offset + *fixed;
        if ((total & 3) || total > 0xfffffff0ULL) return {};
        return BufferTextureAddress{shape.cbuf_index, shape.cbuf_offset, static_cast<u32>(total),
                                    static_cast<u32>(total + 4), IR::U32{IR::Value{0U}},
                                    IR::U32{IR::Value{0U}}, 0, 0};
    }
    const auto* add = relative.TryInstRecursive();
    if (add && add->GetOpcode() == IR::Opcode::IAdd32) {
        if (const auto right_constant = Constant(add->Arg(1))) { offset += *right_constant; relative = add->Arg(0); }
        else if (const auto left_constant = Constant(add->Arg(0))) { offset += *left_constant; relative = add->Arg(1); }
    }
    const auto product = Multiply(relative);
    if (!product) return {};
    return MakeAddress(shape, product->index, product->stride, offset, product->shifted ? FormShiftProduct : 0U);
}

inline std::optional<BufferTextureAddress> Track(IR::Value value, const Info& info) {
    const auto shape = ParseLoad(value, info);
    if (!shape) return {};
    return ResolveRelative(*shape, shape->relative);
}
inline bool SameRecord(const BufferTextureAddress& field, const BufferTextureAddress& source) {
    return field.cbuf_index == source.cbuf_index && field.cbuf_offset == source.cbuf_offset &&
           field.stride == source.stride && field.base_index.Resolve() == source.base_index.Resolve() &&
           field.index_bias == source.index_bias;
}
inline bool SameArray(const BufferTextureAddress& a, const BufferTextureAddress& b) {
    return a.cbuf_index == b.cbuf_index && a.cbuf_offset == b.cbuf_offset &&
           a.offset == b.offset && a.stride == b.stride && a.index_bias == b.index_bias &&
           a.handle_and_mask == b.handle_and_mask && a.handle_umin == b.handle_umin &&
           a.handle_or_bits == b.handle_or_bits;
}

/// How many handle uses each form of S13 acted on in one pass, and how many B wrappers were refused for lack of the
/// uniformity proof. The pass reports them with the other counts of a program (nothing here is silent).
struct FormCounts {
    u32 next_record{}, uniform_wrapper{}, shift_product{}, address_select{}, refused_non_uniform{};
    /// S15.21/S15.25 (policy texture_handle_float_arm=accept, a declared mitigation): uses resolved although a Phi arm
    /// that is not a handle could not be proven unreachable, because that arm is one of the listed producers.
    u32 float_arms_accepted{};
    /// Smell-D20: searches for tag exclusions that stopped at a ceiling, by ceiling (a handle with an exclusion the
    /// search did not reach would sample a record it should have excluded): more than 32 candidate compares, the list
    /// of four exclusions full, the walk past depth 32 or 256 instructions, an evaluation past depth 32 or its budget.
    u32 exclusion_candidates_capped{}, exclusion_list_full{}, exclusion_walk_capped{}, exclusion_evaluation_capped{};
    [[nodiscard]] bool Any() const {
        return next_record || uniform_wrapper || shift_product || address_select || refused_non_uniform ||
               float_arms_accepted || exclusion_candidates_capped || exclusion_list_full || exclusion_walk_capped ||
               exclusion_evaluation_capped;
    }
};

/// The producers whose result, as the one non-handle arm of a handle Phi that the reachability proof cannot exclude,
/// the policy texture_handle_float_arm=accept lets through (native-shader-gaps.md S15.21, S15.25): the arithmetic and
/// the depth-compare sample seen in the Ocarina's shadow programs. A closed list: any other producer keeps refusing.
/// `arm` is the arm with its BitCasts already removed. The type proves nothing (a float's bits can be a valid handle);
/// accepting it is the declared relaxation.
inline bool AcceptedUnprovenArm(IR::Value arm) {
    arm = arm.Resolve();
    const auto* inst = arm.TryInstRecursive();
    if (!inst) return false;
    switch (inst->GetOpcode()) {
    case IR::Opcode::FPAdd32:
    case IR::Opcode::FPMul32:
    case IR::Opcode::FPFma32:
    case IR::Opcode::BindlessImageSampleDrefImplicitLod:
        return true;
    default:
        return false;
    }
}

inline bool IsTrue(IR::Value value) {
    value = value.Resolve();
    return value.IsImmediate() && value.Type() == IR::Type::U1 && value.U1();
}

/// The lane operand of the compiler's read-first-lane: FindUMsb32(ballot & -ballot) with ballot = SubgroupBallot(true).
/// The lowest set bit of the active mask, i.e. the first active lane; the clamp and segmentation mask are those of a
/// whole-warp shuffle.
inline bool FirstActiveBroadcast(const IR::Inst& shuffle) {
    if (shuffle.GetOpcode() != IR::Opcode::ShuffleIndex || Constant(shuffle.Arg(2)) != 31U ||
        Constant(shuffle.Arg(3)) != 0U) return false;
    const auto* lane = shuffle.Arg(1).TryInstRecursive();
    if (!lane || lane->GetOpcode() != IR::Opcode::FindUMsb32) return false;
    const auto* conjunction = lane->Arg(0).TryInstRecursive();
    if (!conjunction || conjunction->GetOpcode() != IR::Opcode::BitwiseAnd32) return false;
    for (u32 side = 0; side < 2; ++side) {
        const auto* ballot = conjunction->Arg(side).TryInstRecursive();
        const auto* negation = conjunction->Arg(1 - side).TryInstRecursive();
        if (ballot && negation && ballot->GetOpcode() == IR::Opcode::SubgroupBallot && IsTrue(ballot->Arg(0)) &&
            negation->GetOpcode() == IR::Opcode::INeg32 && negation->Arg(0).TryInstRecursive() == ballot)
            return true;
    }
    return false;
}

/// True when the value is the same in every lane because it is built only from constants and constant buffer words
/// (which are one per draw). A scan of the expression: no loads, registers, attributes, Phi or lane operations, except
/// the vote of a condition that is itself uniform: VoteAny(c) and VoteAll(c) are c in every lane that runs them (each
/// running lane holds c, so some and all of them do). The Ocarina's fragment program 30fc73a642a0053b selects its record
/// index under VoteAny(true) (native-shader-gaps.md S15.70).
inline bool UniformExpression(IR::Value value, u32& budget, u32 depth = 0) {
    value = value.Resolve();
    if (value.IsImmediate()) return true;
    const auto* inst = value.TryInstRecursive();
    if (!inst || depth > 64 || !budget) return false;
    --budget;
    switch (inst->GetOpcode()) {
    case IR::Opcode::GetCbufU32: case IR::Opcode::GetCbufU32x2:
    case IR::Opcode::CompositeExtractU32x2:
    case IR::Opcode::IAdd32: case IR::Opcode::ISub32: case IR::Opcode::IMul32: case IR::Opcode::INeg32:
    case IR::Opcode::BitwiseAnd32: case IR::Opcode::BitwiseOr32: case IR::Opcode::BitwiseXor32:
    case IR::Opcode::BitwiseNot32: case IR::Opcode::ShiftLeftLogical32: case IR::Opcode::ShiftRightLogical32:
    case IR::Opcode::ShiftRightArithmetic32: case IR::Opcode::BitFieldUExtract: case IR::Opcode::BitFieldSExtract:
    case IR::Opcode::UMin32: case IR::Opcode::UMax32: case IR::Opcode::SMin32: case IR::Opcode::SMax32:
    case IR::Opcode::SelectU32: case IR::Opcode::SelectU1:
    case IR::Opcode::IEqual: case IR::Opcode::INotEqual:
    case IR::Opcode::ULessThan: case IR::Opcode::ULessThanEqual: case IR::Opcode::UGreaterThan:
    case IR::Opcode::UGreaterThanEqual: case IR::Opcode::SLessThan: case IR::Opcode::SLessThanEqual:
    case IR::Opcode::SGreaterThan: case IR::Opcode::SGreaterThanEqual:
    case IR::Opcode::LogicalAnd: case IR::Opcode::LogicalOr: case IR::Opcode::LogicalXor: case IR::Opcode::LogicalNot:
    case IR::Opcode::VoteAny: case IR::Opcode::VoteAll:
        for (size_t i = 0; i < inst->NumArgs(); ++i)
            if (!UniformExpression(inst->Arg(i), budget, depth + 1)) return false;
        return true;
    default:
        return false;
    }
}

/// The index program (index_program.h) of an expression made of the operations UniformExpression accepts, or false when
/// it is not one of them, when a constant buffer index is not a constant, or when it has more than
/// MAX_INDEX_PROGRAM_NODES nodes (S13.28: the program has no shared subexpression, so a large expression is a table).
/// `code` is appended to and is only meaningful on success. `nodes` counts what was emitted.
inline bool BuildIndexProgram(IR::Value value, std::vector<u32>& code, u32& nodes, u32 depth = 0) {
    using Op = IndexOp;
    const auto emit = [&](Op op) {
        if (++nodes > MAX_INDEX_PROGRAM_NODES) return false;
        code.push_back(static_cast<u32>(op));
        return true;
    };
    const auto immediate = [&](u32 word) {
        if (!emit(Op::Immediate)) return false;
        code.push_back(word);
        return true;
    };
    value = value.Resolve();
    if (value.IsImmediate()) {
        switch (value.Type()) {
        case IR::Type::U1: return immediate(value.U1() ? 1U : 0U);
        case IR::Type::U32: return immediate(value.U32());
        default: return false;
        }
    }
    const auto* inst = value.TryInstRecursive();
    if (!inst || depth > MAX_INDEX_PROGRAM_NODES) return false;
    const auto build = [&](size_t arg) { return BuildIndexProgram(inst->Arg(arg), code, nodes, depth + 1); };
    const auto unary = [&](Op op) { return build(0) && emit(op); };
    const auto binary = [&](Op op) { return build(0) && build(1) && emit(op); };
    // The word a constant buffer read gives: the one at `extra` bytes into a read of `width` bytes. The shader reads the
    // aligned element (backend/spirv/emit_spirv_context_get_set.cpp, GetCbuf: the offset is divided by the width of the
    // element, an immediate at translation and a computed one in the shader, and the path without descriptor aliasing
    // lands on the same word), so the program must name that word and not the bytes at the offset (S13.33, S13c-B1):
    // - a 32-bit read at an aligned immediate offset is that word; at a computed offset the evaluator aligns it down;
    // - a 32-bit read at an unaligned immediate offset, and a 64-bit read that is not at an immediate offset aligned to
    //   its 8 bytes (where the word depends on the backend's profile), are not promoted: the use stays a table.
    const auto cbuf_word = [&](const IR::Inst* source, u32 width, u32 extra) {
        const auto index = Constant(source->Arg(0));
        if (!index) return false;
        const IR::Value offset = source->Arg(1).Resolve();
        if (offset.IsImmediate()) {
            if (offset.Type() != IR::Type::U32 || offset.U32() % width != 0 || !emit(Op::Cbuf)) return false;
            code.push_back(*index);
            code.push_back(offset.U32() + extra);
            return true;
        }
        if (width != sizeof(u32)) return false;
        if (!BuildIndexProgram(offset, code, nodes, depth + 1)) return false;
        if (!emit(Op::CbufDynamic)) return false;
        code.push_back(*index);
        return true;
    };
    switch (inst->GetOpcode()) {
    case IR::Opcode::GetCbufU32:
        return cbuf_word(inst, sizeof(u32), 0);
    case IR::Opcode::CompositeExtractU32x2: {
        const auto element = Constant(inst->Arg(1));
        const auto* source = inst->Arg(0).Resolve().TryInstRecursive();
        if (!element || !source || source->GetOpcode() != IR::Opcode::GetCbufU32x2) return false;
        return cbuf_word(source, sizeof(u64), *element * 4);
    }
    case IR::Opcode::IAdd32: return binary(Op::Add);
    case IR::Opcode::ISub32: return binary(Op::Sub);
    case IR::Opcode::IMul32: return binary(Op::Mul);
    case IR::Opcode::INeg32: return unary(Op::Neg);
    case IR::Opcode::BitwiseAnd32: return binary(Op::And);
    case IR::Opcode::BitwiseOr32: return binary(Op::Or);
    case IR::Opcode::BitwiseXor32: return binary(Op::Xor);
    case IR::Opcode::BitwiseNot32: return unary(Op::Not);
    case IR::Opcode::ShiftLeftLogical32: return binary(Op::Shl);
    case IR::Opcode::ShiftRightLogical32: return binary(Op::Shr);
    case IR::Opcode::ShiftRightArithmetic32: return binary(Op::Sar);
    case IR::Opcode::BitFieldUExtract: return build(0) && build(1) && build(2) && emit(Op::BitFieldU);
    case IR::Opcode::BitFieldSExtract: return build(0) && build(1) && build(2) && emit(Op::BitFieldS);
    case IR::Opcode::UMin32: return binary(Op::UMin);
    case IR::Opcode::UMax32: return binary(Op::UMax);
    case IR::Opcode::SMin32: return binary(Op::SMin);
    case IR::Opcode::SMax32: return binary(Op::SMax);
    case IR::Opcode::SelectU32:
    case IR::Opcode::SelectU1: return build(0) && build(1) && build(2) && emit(Op::Select);
    case IR::Opcode::IEqual: return binary(Op::Eq);
    case IR::Opcode::INotEqual: return binary(Op::Ne);
    case IR::Opcode::ULessThan: return binary(Op::ULt);
    case IR::Opcode::ULessThanEqual: return binary(Op::ULe);
    case IR::Opcode::UGreaterThan: return binary(Op::UGt);
    case IR::Opcode::UGreaterThanEqual: return binary(Op::UGe);
    case IR::Opcode::SLessThan: return binary(Op::SLt);
    case IR::Opcode::SLessThanEqual: return binary(Op::SLe);
    case IR::Opcode::SGreaterThan: return binary(Op::SGt);
    case IR::Opcode::SGreaterThanEqual: return binary(Op::SGe);
    case IR::Opcode::LogicalAnd: return binary(Op::LAnd);
    case IR::Opcode::LogicalOr: return binary(Op::LOr);
    case IR::Opcode::LogicalXor: return binary(Op::LXor);
    case IR::Opcode::LogicalNot: return unary(Op::LNot);
    // The vote of a uniform condition is the condition (UniformExpression): no node of its own.
    case IR::Opcode::VoteAny:
    case IR::Opcode::VoteAll: return build(0);
    default:
        return false;
    }
}

class Tracker {
public:
    /// `accept_unproven_arms`: policy texture_handle_float_arm=accept (FindForUse, AcceptedUnprovenArm).
    explicit Tracker(IR::Program& program_, bool accept_unproven_arms_ = false)
        : program{program_}, index{program_}, accept_unproven_arms{accept_unproven_arms_} {}

    /// The address of a handle, with its record index ready for the consumer (the bias of S13.2 form A added).
    std::optional<BufferTextureAddress> Find(IR::Value value) {
        value = value.Resolve();
        auto* inst = value.TryInstRecursive();
        if (!inst) return {};
        if (const auto found = final_cache.find(inst); found != final_cache.end()) return Counted(found->second);
        auto result = FindRaw(value);
        if (result) result = Materialize(inst, *result);
        final_cache.emplace(inst, result);
        return Counted(result);
    }

    [[nodiscard]] const FormCounts& Forms() const { return counts; }

private:
    /// The address as the tracked expression gives it: `index` and `base_index` are the same value, the bias is apart.
    std::optional<BufferTextureAddress> FindRaw(IR::Value value) {
        value = value.Resolve();
        auto* inst = value.TryInstRecursive();
        if (!inst) return {};
        if (const auto found = cache.find(inst); found != cache.end()) return found->second;
        if (active.size() >= 128 || !active.insert(inst).second) return {};
        auto result = Track(value, program.info);
        if (!result && (inst->GetOpcode() == IR::Opcode::BitCastU32F32 || inst->GetOpcode() == IR::Opcode::BitCastF32U32))
            result = FindRaw(inst->Arg(0));
        // Unwrap constant word transforms applied to a buffer-loaded handle:
        // BitwiseOr32(UMax32(BitwiseAnd32(load, mask), umin), or_bits).
        if (!result && (inst->GetOpcode() == IR::Opcode::BitwiseOr32 ||
                        inst->GetOpcode() == IR::Opcode::UMax32 ||
                        inst->GetOpcode() == IR::Opcode::BitwiseAnd32)) {
            for (u32 side = 0; side < 2; ++side) {
                const auto imm = Constant(inst->Arg(1 - side));
                if (!imm) continue;
                auto inner = FindRaw(inst->Arg(side));
                if (!inner) continue;
                if (inst->GetOpcode() == IR::Opcode::BitwiseOr32) {
                    inner->handle_or_bits |= *imm;
                    result = std::move(inner);
                    break;
                }
                if (inst->GetOpcode() == IR::Opcode::UMax32 && inner->handle_or_bits == 0) {
                    inner->handle_umin = (std::max)(inner->handle_umin, *imm);
                    result = std::move(inner);
                    break;
                }
                if (inst->GetOpcode() == IR::Opcode::BitwiseAnd32 &&
                    inner->handle_or_bits == 0 && inner->handle_umin == 0) {
                    inner->handle_and_mask &= *imm;
                    result = std::move(inner);
                    break;
                }
            }
        }
        if (!result && inst->GetOpcode() == IR::Opcode::SelectU32) {
            const auto a = FindRaw(inst->Arg(1)), b = FindRaw(inst->Arg(2));
            if (a && b && SameArray(*a, *b)) {
                if (auto* block = Owner(inst)) {
                    IR::IREmitter ir{*block, IR::Block::InstructionList::s_iterator_to(*inst)};
                    result = *a;
                    result->forms |= b->forms;
                    if (a->base_index.Resolve() != b->base_index.Resolve()) {
                        result->index = IR::U32{ir.Select(IR::U1{inst->Arg(0)}, a->base_index, b->base_index)};
                        result->base_index = result->index;
                        index.AddInst(result->index.InstRecursive(), block);
                    }
                }
            }
        }
        // S13.2 form B. Select(VoteAny(true), x, _): the executing lane is active, so the condition holds and x is the
        // value; the other side never runs. Exact, so it needs no proof.
        if (!result && inst->GetOpcode() == IR::Opcode::SelectU32) {
            const auto* condition = inst->Arg(0).TryInstRecursive();
            if (condition && condition->GetOpcode() == IR::Opcode::VoteAny && IsTrue(condition->Arg(0))) {
                result = FindRaw(inst->Arg(1));
                if (result) result->forms |= FormUniformWrapper;
            }
        }
        // S13.2 form B. The first-lane broadcast of a value is that value when every lane holds the same one. The proof is
        // a scan of the load address (constants, constant buffer words and arithmetic only). Without it the shuffle stays
        // an opaque operation and the handle is refused, as before, and counted.
        if (!result && FirstActiveBroadcast(*inst)) {
            if (UniformLoad(inst->Arg(0))) {
                result = FindRaw(inst->Arg(0));
                if (result) result->forms |= FormUniformWrapper;
            } else {
                ++counts.refused_non_uniform;
            }
        }
        if (!result) result = FindSelectedAddress(inst);
        if (!result && inst->GetOpcode() == IR::Opcode::Phi && inst->NumArgs()) {
            std::vector<BufferTextureAddress> inputs;
            for (size_t i = 0; i < inst->NumArgs(); ++i) {
                const auto input = FindRaw(inst->Arg(i));
                if (!input || (!inputs.empty() && !SameArray(inputs.front(), *input))) break;
                inputs.push_back(*input);
            }
            if (inputs.size() == inst->NumArgs()) {
                if (std::ranges::all_of(inputs, [&](const auto& input) {
                    return input.base_index.Resolve() == inputs.front().base_index.Resolve();
                })) result = inputs.front();
                else if (auto* block = Owner(inst)) {
                    auto phi = block->PrependNewInst(block->begin(), IR::Opcode::Phi);
                    index.AddInst(&*phi, block);
                    phi->SetFlags(IR::Type::U32);
                    for (size_t i = 0; i < inputs.size(); ++i)
                        phi->AddPhiOperand(inst->PhiBlock(i), inputs[i].base_index);
                    result = inputs.front();
                    result->index = IR::U32{IR::Value{&*phi}};
                    result->base_index = result->index;
                }
                if (result) for (const auto& input : inputs) result->forms |= input.forms;
            }
        }
        active.erase(inst);
        cache.emplace(inst, result);
        return result;
    }

    /// S13.2 form B2: the load address is Select(c, p, q) with p and q addresses of the same array and field (a constant
    /// is record index 0 or the like at that stride and field). The record index is Select(c, index_p, index_q).
    std::optional<BufferTextureAddress> FindSelectedAddress(IR::Inst* inst) {
        const auto shape = ParseLoad(IR::Value{inst}, program.info);
        if (!shape) return {};
        const auto* select = shape->relative.TryInstRecursive();
        if (!select || select->GetOpcode() != IR::Opcode::SelectU32) return {};
        std::array<std::optional<BufferTextureAddress>, 2> arms;
        std::array<std::optional<u32>, 2> constants;
        u32 stride{};
        for (u32 side = 0; side < 2; ++side) {
            constants[side] = Constant(select->Arg(1 + side));
            if (constants[side]) continue;
            arms[side] = ResolveRelative(*shape, select->Arg(1 + side));
            if (!arms[side] || (stride && stride != arms[side]->stride)) return {};
            stride = arms[side]->stride;
        }
        if (!stride) return {};
        for (u32 side = 0; side < 2; ++side) {
            if (!constants[side]) continue;
            const u64 total = shape->component + *constants[side];
            const u64 record = total / stride;
            if (record > 0xffff) return {};
            const u64 field = total % stride;
            if ((total & 3) || stride - field < 4) return {};
            arms[side] = BufferTextureAddress{shape->cbuf_index, shape->cbuf_offset, static_cast<u32>(field), stride,
                                              IR::U32{IR::Value{static_cast<u32>(record)}},
                                              IR::U32{IR::Value{static_cast<u32>(record)}}, 0, 0};
        }
        if (arms[0]->offset != arms[1]->offset) return {};
        auto* block = Owner(inst);
        if (!block) return {};
        IR::IREmitter ir{*block, IndexInsertPoint(*block, inst)};
        const auto record_of = [&](const BufferTextureAddress& arm) {
            if (!arm.index_bias) return arm.base_index;
            const IR::U32 sum = ir.IAdd(arm.base_index, ir.Imm32(arm.index_bias));
            index.AddInst(sum.InstRecursive(), block);
            return sum;
        };
        const IR::U32 first = record_of(*arms[0]), second = record_of(*arms[1]);
        BufferTextureAddress result = *arms[0];
        result.index_bias = 0;
        result.forms = arms[0]->forms | arms[1]->forms | FormAddressSelect;
        result.index = first;
        if (first.Resolve() != second.Resolve()) {
            result.index = IR::U32{ir.Select(IR::U1{select->Arg(0)}, first, second)};
            index.AddInst(result.index.InstRecursive(), block);
        }
        result.base_index = result.index;
        return result;
    }

    /// The proof of form B: `value` is a load (or one component of one) whose address is built only from constants and
    /// constant buffer words, so every lane reads the same word and a shuffle from any active lane returns it.
    bool UniformLoad(IR::Value value) const {
        const auto* load = value.Resolve().TryInstRecursive();
        if (load && (load->GetOpcode() == IR::Opcode::CompositeExtractU32x2 ||
                     load->GetOpcode() == IR::Opcode::CompositeExtractU32x4))
            load = load->Arg(0).TryInstRecursive();
        if (!load || (load->GetOpcode() != IR::Opcode::LoadStorage32 &&
                      load->GetOpcode() != IR::Opcode::LoadStorage64 &&
                      load->GetOpcode() != IR::Opcode::LoadStorage128)) return false;
        u32 budget = 1024;
        return UniformExpression(load->Arg(1), budget);
    }

    /// Where an index computed for the value of `at` goes: in front of `at`, or, when `at` is a Phi, after the leading
    /// Phi of its block. An ordinary instruction among the Phi is invalid IR (ValidatePhiNodes) and the SPIR-V backend
    /// patches only the leading run of Phi (PatchPhiNodes), so the Phi after it would be lost (S13-B1). The new
    /// instruction still dominates every non-Phi use of `at`, and its operands (the tracked index, or a Phi of
    /// indices in this block) are defined before it.
    static IR::Block::iterator IndexInsertPoint(IR::Block& block, IR::Inst* at) {
        if (IR::IsPhi(*at)) return std::ranges::find_if_not(block.Instructions(), IR::IsPhi);
        return IR::Block::InstructionList::s_iterator_to(*at);
    }

    /// Adds the record bias for the handle `at` so the consumer reads one index (placed by IndexInsertPoint).
    std::optional<BufferTextureAddress> Materialize(IR::Inst* at, BufferTextureAddress address) {
        if (!address.index_bias) return address;
        auto* block = Owner(at);
        if (!block) return {};
        IR::IREmitter ir{*block, IndexInsertPoint(*block, at)};
        address.index = ir.IAdd(address.base_index, ir.Imm32(address.index_bias));
        index.AddInst(address.index.InstRecursive(), block);
        return address;
    }

    std::optional<BufferTextureAddress> Counted(const std::optional<BufferTextureAddress>& address) {
        if (address) {
            counts.next_record += (address->forms & FormNextRecord) != 0;
            counts.uniform_wrapper += (address->forms & FormUniformWrapper) != 0;
            counts.shift_product += (address->forms & FormShiftProduct) != 0;
            counts.address_select += (address->forms & FormAddressSelect) != 0;
        }
        return address;
    }

public:
    std::optional<BufferTextureAddress> FindForUse(IR::Value value, const IR::Block* use) {
        if (const auto result = Find(value)) return result;
        std::optional<BufferTextureAddress> source;
        IR::Inst* source_inst{};
        const IR::Block* root{};
        std::vector<std::pair<const IR::Block*, const IR::Block*>> invalid_edges;
        std::vector<IR::Value> invalid_arms; // the value of each invalid edge's arm, its BitCasts removed
        std::unordered_set<const IR::Inst*> visiting;
        size_t budget = 4096;
        const auto collect = [&](auto&& self, IR::Value current,
                                 std::pair<const IR::Block*, const IR::Block*> edge, u32 depth) -> bool {
            if (depth > 128 || !budget) return false;
            --budget;
            current = current.Resolve();
            auto* inst = current.TryInstRecursive();
            if (const auto origin = Track(current, program.info)) {
                const auto* owner = Owner(inst);
                if (!owner || (source && (!SameArray(*source, *origin) ||
                    source->base_index.Resolve() != origin->base_index.Resolve() || root != owner))) return false;
                if (!source) source_inst = inst;
                source = *origin;
                root = owner;
                return true;
            }
            if (inst && (inst->GetOpcode() == IR::Opcode::BitCastU32F32 ||
                         inst->GetOpcode() == IR::Opcode::BitCastF32U32))
                return self(self, inst->Arg(0), edge, depth + 1);
            if (inst && inst->GetOpcode() == IR::Opcode::Phi && inst->NumArgs()) {
                const auto* owner = Owner(inst);
                if (!owner || !visiting.insert(inst).second) return false;
                for (size_t i = 0; i < inst->NumArgs(); ++i)
                    if (!self(self, inst->Arg(i), {inst->PhiBlock(i), owner}, depth + 1)) return false;
                visiting.erase(inst);
                return true;
            }
            if (!edge.first || !edge.second) return false;
            invalid_edges.push_back(edge);
            invalid_arms.push_back(current);
            return true;
        };
        if (!collect(collect, value, {}, 0) || !source || invalid_edges.empty()) return {};
        ControlFlowReachability paths{program, index, root, use};
        // The proof first; an arm it cannot exclude passes only under the policy and only for a listed producer.
        bool unproven = false;
        for (size_t i = 0; i < invalid_edges.size(); ++i) {
            if (paths.ExcludesEdge(invalid_edges[i].first, invalid_edges[i].second)) continue;
            if (!accept_unproven_arms || !AcceptedUnprovenArm(invalid_arms[i])) return {};
            unproven = true;
        }
        const auto result = Counted(Materialize(source_inst, *source));
        if (result && unproven) ++counts.float_arms_accepted;
        return result;
    }

    using CbufReader = std::function<std::optional<u32>(u32, u32)>;
    /// The tag exclusions proven for `source` at `use`; a ceiling that stopped the search is counted (Forms()).
    std::array<BufferTextureExclusion, 4> Exclusions(const BufferTextureAddress& source,
                                                   const IR::Block* use, CbufReader read = {}) {
        ExclusionCeilings hit{};
        const auto result = FindExclusions(source, use, std::move(read), hit);
        counts.exclusion_candidates_capped += hit.candidates ? 1 : 0;
        counts.exclusion_walk_capped += hit.walk ? 1 : 0;
        counts.exclusion_evaluation_capped += hit.evaluation ? 1 : 0;
        if (std::ranges::all_of(result, [](const BufferTextureExclusion& guard) { return guard.mask != 0; })) {
            ++counts.exclusion_list_full;
        }
        return result;
    }

    size_t ResolvedCount() const {
        return static_cast<size_t>(std::ranges::count_if(cache, [](const auto& entry) { return entry.second.has_value(); }));
    }

private:
    struct ExclusionCeilings {
        bool candidates{}, walk{}, evaluation{};
    };
    std::array<BufferTextureExclusion, 4> FindExclusions(const BufferTextureAddress& source, const IR::Block* use,
                                                       CbufReader read, ExclusionCeilings& hit) const {
        std::array<BufferTextureExclusion, 4> result{};
        size_t count{}, candidates{};
        for (const auto* block : program.blocks) for (const auto& compare : block->Instructions()) {
            if (compare.GetOpcode() != IR::Opcode::IEqual &&
                compare.GetOpcode() != IR::Opcode::INotEqual) continue;
            IR::Value value = compare.Arg(0).Resolve();
            auto constant = Constant(compare.Arg(1));
            if (!constant) { value = compare.Arg(1).Resolve(); constant = Constant(compare.Arg(0)); }
            if (!constant) continue;
            IR::Value loaded = value;
            u32 mask = ~0U;
            if (const auto* operation = value.TryInstRecursive(); operation &&
                operation->GetOpcode() == IR::Opcode::BitwiseAnd32) {
                auto bits = Constant(operation->Arg(1));
                loaded = operation->Arg(0);
                if (!bits) { bits = Constant(operation->Arg(0)); loaded = operation->Arg(1); }
                if (!bits || !*bits) continue;
                mask = *bits;
            }
            const auto field = Track(loaded, program.info);
            if (!field || !SameRecord(*field, source) || (*constant & ~mask)) continue;
            const auto* owner = Owner(value.TryInstRecursive());
            if (!owner) return result;
            if (++candidates > 32) {
                hit.candidates = true;
                return result;
            }
            ControlFlowReachability paths{program, index, owner, use};
            for (bool not_equal : {false, true}) {
                const BufferTextureExclusion exclusion{field->offset, mask, *constant, not_equal};
                if (std::ranges::find(result, exclusion) != result.end() ||
                    !paths.ExcludesEquality(value, *constant, not_equal)) continue;
                result[count++] = exclusion;
                if (count == result.size()) return result;
            }
        }
        if (!read || count) return result;
        std::unordered_set<const IR::Inst*> visited;
        const auto discover = [&](auto&& self, IR::Value value, u32 depth) -> void {
            const auto* inst = value.TryInstRecursive();
            if (!inst) return;
            if (depth > 32 || visited.size() >= 256) {
                hit.walk = true;
                return;
            }
            if (!visited.insert(inst).second || count == result.size()) return;
            const auto field = Track(value, program.info);
            if (field && SameRecord(*field, source)) {
                const auto* owner = Owner(inst);
                if (!owner) return;
                for (u32 tag = 0; tag < 8 && count < result.size(); ++tag) {
                    size_t budget = 4096;
                    const auto evaluate = [&](auto&& eval, IR::Value input, u32 level) -> std::optional<u32> {
                        input = input.Resolve();
                        if (input == value.Resolve()) return tag;
                        if (const auto constant = Constant(input)) return constant;
                        const auto* operation = input.TryInstRecursive();
                        if (!operation) return {};
                        if (level > 32 || !budget) {
                            hit.evaluation = true;
                            return {};
                        }
                        --budget;
                        const auto op = operation->GetOpcode();
                        if (op != IR::Opcode::IAdd32 && op != IR::Opcode::ISub32 &&
                            op != IR::Opcode::IMul32 && op != IR::Opcode::UMin32 &&
                            op != IR::Opcode::BitwiseAnd32 && op != IR::Opcode::ShiftLeftLogical32 &&
                            op != IR::Opcode::ShiftRightLogical32 && op != IR::Opcode::GetCbufU32) return {};
                        const auto a = eval(eval, operation->Arg(0), level + 1);
                        const auto b = eval(eval, operation->Arg(1), level + 1);
                        if (!a || !b) return {};
                        switch (op) {
                        case IR::Opcode::IAdd32: return *a + *b;
                        case IR::Opcode::ISub32: return *a - *b;
                        case IR::Opcode::IMul32: return *a * *b;
                        case IR::Opcode::UMin32: return std::min(*a, *b);
                        case IR::Opcode::BitwiseAnd32: return *a & *b;
                        case IR::Opcode::ShiftLeftLogical32: return *b < 32 ? std::optional<u32>{*a << *b} : std::nullopt;
                        case IR::Opcode::ShiftRightLogical32: return *b < 32 ? std::optional<u32>{*a >> *b} : std::nullopt;
                        case IR::Opcode::GetCbufU32:
                            return *a < Info::MAX_CBUFS && *b < 65536 && !(*b & 3) ? read(*a, *b) : std::nullopt;
                        default: return {};
                        }
                    };
                    ControlFlowReachability paths{program, index, owner, use,
                        [&](IR::Value input) { return evaluate(evaluate, input, 0); }};
                    if (paths.IsUnreachable()) result[count++] = {field->offset, ~0U, tag};
                }
                return;
            }
            // Follow only expressions whose values we can evaluate. Memory
            // addresses and unrelated Phi inputs must not supply a record tag.
            switch (inst->GetOpcode()) {
            case IR::Opcode::IAdd32: case IR::Opcode::ISub32: case IR::Opcode::IMul32:
            case IR::Opcode::UMin32: case IR::Opcode::BitwiseAnd32:
            case IR::Opcode::ShiftLeftLogical32: case IR::Opcode::ShiftRightLogical32:
            case IR::Opcode::GetCbufU32:
                for (size_t arg = 0; arg < inst->NumArgs(); ++arg) self(self, inst->Arg(arg), depth + 1);
                break;
            default: break;
            }
        };
        for (const auto* block : program.blocks) for (const auto& compare : block->Instructions())
            if (compare.GetOpcode() == IR::Opcode::IEqual || compare.GetOpcode() == IR::Opcode::INotEqual)
                for (size_t arg = 0; arg < compare.NumArgs(); ++arg) discover(discover, compare.Arg(arg), 0);
        return result;
    }

    IR::Block* Owner(const IR::Inst* inst) const {
        const auto& owners = index.Owners();
        const auto found = owners.find(inst);
        return found != owners.end() ? found->second : nullptr;
    }
    IR::Program& program;
    /// Shared by Owner and the reachability proofs; lazily built, so mutable for const queries.
    mutable ProgramIndex index;
    std::unordered_map<const IR::Inst*, std::optional<BufferTextureAddress>> cache;
    /// What Find hands out: `cache` with the record bias added, built once per handle instruction.
    std::unordered_map<const IR::Inst*, std::optional<BufferTextureAddress>> final_cache;
    std::unordered_set<const IR::Inst*> active;
    FormCounts counts;
    bool accept_unproven_arms{};
};

template <typename Resolve>
inline bool ContainsLoadedHandle(IR::Value value, Resolve&& resolve) {
    std::vector<IR::Value> pending{resolve(value)};
    std::unordered_set<const IR::Inst*> visited;
    while (!pending.empty()) {
        const auto current = resolve(pending.back()); pending.pop_back();
        const auto* inst = current.TryInstRecursive();
        if (!inst || !visited.insert(inst).second) continue;
        switch (inst->GetOpcode()) {
        case IR::Opcode::GetCbufU32: case IR::Opcode::GetCbufU32x2: break;
        case IR::Opcode::LoadStorageU8: case IR::Opcode::LoadStorageS8:
        case IR::Opcode::LoadStorageU16: case IR::Opcode::LoadStorageS16:
        case IR::Opcode::LoadStorage32: case IR::Opcode::LoadStorage64: case IR::Opcode::LoadStorage128:
        case IR::Opcode::LoadGlobalU8: case IR::Opcode::LoadGlobalS8:
        case IR::Opcode::LoadGlobalU16: case IR::Opcode::LoadGlobalS16:
        case IR::Opcode::LoadGlobal32: case IR::Opcode::LoadGlobal64: case IR::Opcode::LoadGlobal128:
            return true;
        default:
            for (size_t i = 0; i < inst->NumArgs(); ++i) pending.push_back(inst->Arg(i));
        }
    }
    return false;
}

inline bool ContainsLoadedHandle(IR::Value value) {
    return ContainsLoadedHandle(value, [](IR::Value v) { return v; });
}

} // namespace BufferTexture
} // namespace Shader::Optimization

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <bit>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <functional>
#include <limits>
#include <stdexcept>
#include <span>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <spirv/unified1/spirv.hpp11>
#include "shader_recompiler/frontend/maxwell/structured_control_flow.h"
#include "shader_recompiler/backend/stage_support.h"
#include "video_core/texture_cache/format_lookup_table.h"
#include "video_core/buffer_cache/storage_range_groups.h"
#include "video_core/texture_cache/buffer_texture_view.h"
#include "video_core/texture_cache/buffer_texture_record.h"
#include "video_core/shader_environment.h"
#include "video_core/buffer_cache/storage_buffer_size.h"
#include "shader_recompiler/environment.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/exception.h"
#include "shader_recompiler/frontend/ir/program.h"
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"
#include "tests/video_core/native_lowering/scratch_collision.h"
#include "shader_recompiler/frontend/ampere/trap_guards.h"
#include "shader_recompiler/frontend/ampere/program_override.h"
#include "shader_recompiler/frontend/ampere/program_capture.h"
#include "shader_recompiler/frontend/ampere/program_address_map.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/modifiers.h"
#include "shader_recompiler/frontend/maxwell/decode.h"
#include "shader_recompiler/frontend/maxwell/instruction.h"
#include "shader_recompiler/frontend/maxwell/translate_program.h"
#include "shader_recompiler/frontend/maxwell/indirect_branch_table_track.h"
#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/ir_opt/passes.h"
#include "shader_recompiler/ir_opt/global_memory/address_tracking.h"
#include "shader_recompiler/ir_opt/global_memory/store_extent_prover.h"
#include "shader_recompiler/ir_opt/buffer_texture.h"
#include "shader_recompiler/index_program.h"
#include "shader_recompiler/ir_opt/conditional_phi.h"
#include "shader_recompiler/frontend/maxwell/translate/impl/impl.h"
#include "native_shader_environment.h"

namespace {
namespace IR = Shader::IR;
using Native = Shader::Ampere::Instruction;

// Independent truth tables from NAK OpHSetP2's contract (Mesa 06751eb48c6e9cd361721663f79886b4a5825a00, ir.rs).
// The table encodes (output A in bit 0, output B in bit 1); it does not call or reproduce the frontend's IR recipe.
std::pair<bool,bool> HalfPredicateOracle(bool low, bool high, bool accumulator, bool horizontal, u32 combine) {
    static constexpr u8 horizontal_outputs[3][2][4] = {
        {{0,0,0,0},{2,2,2,1}}, // AND: accumulator false always clears BOTH outputs
        {{2,2,2,1},{3,3,3,3}}, // OR
        {{2,2,2,1},{1,1,1,2}}, // XOR
    };
    if (horizontal) {
        const u8 outputs=horizontal_outputs[combine][accumulator][(u32{low}<<1)|u32{high}];
        return {(outputs&1)!=0,(outputs&2)!=0};
    }
    static constexpr u8 bit_tables[3]={0x8,0xe,0x6}; // AND/OR/XOR indexed by (comparison,accumulator)
    const auto lookup=[&](bool comparison){return ((bit_tables[combine]>>((u32{comparison}<<1)|u32{accumulator}))&1)!=0;};
    return {lookup(low),lookup(high)};
}


// S15.22, S15.33: a program the reconvergence-token mode refuses. Without the fallback it stays refused; with it, the two
// barrier refusals and the EXIT inside an open scope open the no-op mode (accepted or not, with the token refusal kept)
// and every other refusal stays as it was.
void RequireTokenRefusal(std::span<const Shader::Ampere::Instruction> program) {
    const auto tokens = Shader::Ampere::LowerToMaxwell(program);
    INFO("token refusal at " << tokens.error_offset << ": " << tokens.error);
    REQUIRE_FALSE(tokens);
    const auto fallback = Shader::Ampere::LowerToMaxwell(program, {}, false, false, 0, true);
    if (tokens.error == "native barrier cancellation exit path" || tokens.error == "native barrier cancellation mode" ||
        tokens.error == "native unclosed reconvergence scope") {
        REQUIRE(fallback.barrier_mode == Shader::Ampere::BarrierMode::NoOp);
        REQUIRE(fallback.token_refusal == tokens.error);
        REQUIRE(fallback.token_refusal_offset == tokens.error_offset);
    } else {
        REQUIRE(fallback.barrier_mode == Shader::Ampere::BarrierMode::Tokens);
        REQUIRE(fallback.error == tokens.error);
    }
}


using NativeShaderTests::EmptyEnvironment;

constexpr std::array<Native, 7> VertexTransform{{
    {{0xff007321, 0x000080ff, 0x00000400, 0x000e2200}}, // load two input components
    {{0x00037a02, 0x00c00000, 0x00000f00, 0x000fe400}}, // scale X
    {{0x00027a02, 0x00c00100, 0x00000f00, 0x000fe200}}, // scale Y
    {{0x00007623, 0x00c00200, 0x00010003, 0x001fe200}}, // X * scale X + offset X
    {{0x01017623, 0x00c00300, 0x00010002, 0x000fc400}}, // Y * scale Y + offset Y
    {{0xff007322, 0x00007000, 0x000004ff, 0x000fe200}}, // store position X/Y
    {{0x0000794d, 0x00000000, 0x03800000, 0x000fea00}},
}};

// Evaluate the existing frontend's emitted IR, independently of native bit
// decoding, to check actual attribute/constant/register data flow.
std::array<float, 2> EvaluateVertex(IR::Block& block, std::array<float, 2> input,
                                  std::array<float, 4> constants, s32 vertex_id = 0) {
    std::unordered_map<const IR::Inst*, u32> values;
    std::unordered_map<const IR::Inst*, std::array<u32, 2>> pairs;
    std::array<u32, IR::NUM_REGS> regs{};
    std::array<float, 2> output{};
    const auto get = [&](const IR::Value& value) {
        if (!value.IsImmediate()) return values.at(value.Inst());
        if (value.Type() == IR::Type::U1) return static_cast<u32>(value.U1());
        return value.Type() == IR::Type::F32 ? std::bit_cast<u32>(value.F32()) : value.U32();
    };
    for (const auto& inst : block.Instructions()) {
        const auto arg = [&](size_t i) { return get(inst.Arg(i)); };
        switch (inst.GetOpcode()) {
        case IR::Opcode::GetRegister:
            values[&inst] = regs[static_cast<u32>(inst.Arg(0).Reg())];
            break;
        case IR::Opcode::SetRegister:
            if (inst.Arg(0).Reg() != IR::Reg::RZ) regs[static_cast<u32>(inst.Arg(0).Reg())] = arg(1);
            break;
        case IR::Opcode::GetAttributeU32:
            REQUIRE(static_cast<u32>(inst.Arg(0).Attribute()) == 0x2fc / 4);
            values[&inst] = static_cast<u32>(vertex_id);
            break;
        case IR::Opcode::ShiftLeftLogical32:
            values[&inst] = arg(0) << arg(1);
            break;
        case IR::Opcode::ShiftRightArithmetic32:
            values[&inst] = static_cast<u32>(static_cast<s32>(arg(0)) >> arg(1));
            break;
        case IR::Opcode::SLessThan:
            values[&inst] = static_cast<s32>(arg(0)) < static_cast<s32>(arg(1));
            break;
        case IR::Opcode::ULessThan:
            values[&inst] = arg(0) < arg(1);
            break;
        case IR::Opcode::SelectU32:
            values[&inst] = arg(0) ? arg(1) : arg(2);
            break;
        case IR::Opcode::SMin32:
            values[&inst] = static_cast<u32>(std::min(static_cast<s32>(arg(0)), static_cast<s32>(arg(1))));
            break;
        case IR::Opcode::SMax32:
            values[&inst] = static_cast<u32>(std::max(static_cast<s32>(arg(0)), static_cast<s32>(arg(1))));
            break;
        case IR::Opcode::INeg32:
            values[&inst] = 0U - arg(0);
            break;
        case IR::Opcode::IAdd32:
            values[&inst] = arg(0) + arg(1);
            break;
        case IR::Opcode::ConvertF32S32:
            values[&inst] = std::bit_cast<u32>(static_cast<float>(static_cast<s32>(arg(0))));
            break;
        case IR::Opcode::GetAttribute: {
            const auto attr = static_cast<u32>(inst.Arg(0).Attribute());
            if (attr == 0x2fc / 4) {
                values[&inst] = static_cast<u32>(vertex_id);
                break;
            }
            REQUIRE(attr >= 0x80 / 4);
            REQUIRE(attr < 0x88 / 4);
            values[&inst] = std::bit_cast<u32>(input[attr - 0x80 / 4]);
            break;
        }
        case IR::Opcode::GetCbufU32x2:
            REQUIRE(arg(0) == 3);
            REQUIRE(arg(1) % 4 == 0);
            REQUIRE(arg(1) + 8 <= sizeof(constants));
            pairs[&inst] = {std::bit_cast<u32>(constants[arg(1) / 4]), std::bit_cast<u32>(constants[arg(1) / 4 + 1])};
            break;
        case IR::Opcode::CompositeExtractU32x2:
            values[&inst] = pairs.at(inst.Arg(0).Inst()).at(arg(1));
            break;
        case IR::Opcode::GetCbufF32:
        case IR::Opcode::GetCbufU32:
            REQUIRE(arg(0) == 3);
            REQUIRE(arg(1) < 16);
            values[&inst] = std::bit_cast<u32>(constants[arg(1) / 4]);
            break;
        case IR::Opcode::BitCastF32U32:
        case IR::Opcode::BitCastU32F32:
            values[&inst] = arg(0);
            break;
        case IR::Opcode::LogicalAnd:
            values[&inst] = arg(0) && arg(1);
            break;
        case IR::Opcode::LogicalOr:
            values[&inst] = arg(0) || arg(1);
            break;
        case IR::Opcode::LogicalNot:
            values[&inst] = !arg(0);
            break;
        case IR::Opcode::FPIsNan32:
            values[&inst] = std::isnan(std::bit_cast<float>(arg(0)));
            break;
        case IR::Opcode::FPOrdGreaterThanEqual32:
            values[&inst] = std::bit_cast<float>(arg(0)) >= std::bit_cast<float>(arg(1));
            break;
        case IR::Opcode::FPRoundEven32:
            values[&inst] = std::bit_cast<u32>(std::nearbyint(std::bit_cast<float>(arg(0))));
            break;
        case IR::Opcode::FPFloor32:
            values[&inst] = std::bit_cast<u32>(std::floor(std::bit_cast<float>(arg(0))));
            break;
        case IR::Opcode::FPTrunc32:
            values[&inst] = std::bit_cast<u32>(std::trunc(std::bit_cast<float>(arg(0))));
            break;
        case IR::Opcode::FPClamp32:
            values[&inst] = std::bit_cast<u32>(std::clamp(std::bit_cast<float>(arg(0)),
                std::bit_cast<float>(arg(1)), std::bit_cast<float>(arg(2))));
            break;
        case IR::Opcode::ConvertU32F32:
            values[&inst] = static_cast<u32>(std::bit_cast<float>(arg(0)));
            break;
        case IR::Opcode::ConvertF32U32:
            values[&inst] = std::bit_cast<u32>(static_cast<float>(arg(0)));
            break;
        case IR::Opcode::BitFieldUExtract:
            values[&inst] = (arg(0) >> arg(1)) & ((1U << arg(2)) - 1);
            break;
        case IR::Opcode::BitwiseOr32:
            values[&inst] = arg(0) | arg(1);
            break;
        case IR::Opcode::FPOrdLessThan32:
            values[&inst] = std::bit_cast<float>(arg(0)) < std::bit_cast<float>(arg(1));
            break;
        case IR::Opcode::BitwiseXor32:
            values[&inst] = arg(0) ^ arg(1);
            break;
        case IR::Opcode::BitwiseNot32:
            values[&inst] = ~arg(0);
            break;
        case IR::Opcode::BitwiseAnd32:
            values[&inst] = arg(0) & arg(1);
            break;
        case IR::Opcode::FPAdd32:
            values[&inst] = std::bit_cast<u32>(std::bit_cast<float>(arg(0)) + std::bit_cast<float>(arg(1)));
            break;
        case IR::Opcode::FPMul32:
            values[&inst] = std::bit_cast<u32>(std::bit_cast<float>(arg(0)) * std::bit_cast<float>(arg(1)));
            break;
        case IR::Opcode::FPMin32:
            values[&inst] = std::bit_cast<u32>(std::fmin(std::bit_cast<float>(arg(0)), std::bit_cast<float>(arg(1))));
            break;
        case IR::Opcode::FPMax32:
            values[&inst] = std::bit_cast<u32>(std::fmax(std::bit_cast<float>(arg(0)), std::bit_cast<float>(arg(1))));
            break;
        case IR::Opcode::SelectF32:
            values[&inst] = arg(0) ? arg(1) : arg(2);
            break;
        case IR::Opcode::FPFma32: {
            const auto control = inst.Flags<IR::FpControl>();
            REQUIRE(control.fmz_mode == IR::FmzMode::FTZ);
            REQUIRE(control.rounding == IR::FpRounding::RN);
            values[&inst] = std::bit_cast<u32>(std::fma(std::bit_cast<float>(arg(0)),
                std::bit_cast<float>(arg(1)), std::bit_cast<float>(arg(2))));
            break;
        }
        case IR::Opcode::SetAttribute: {
            const auto attr = static_cast<u32>(inst.Arg(0).Attribute());
            REQUIRE(attr >= 0x70 / 4);
            REQUIRE(attr < 0x78 / 4);
            output[attr - 0x70 / 4] = std::bit_cast<float>(arg(1));
            break;
        }
        default:
            FAIL("Unexpected IR operation " << IR::NameOf(inst.GetOpcode()));
        }
    }
    return output;
}
} // namespace

namespace {
double DecodeTestHalf(u16 bits);
u16 EncodeTestHalf(double value);
using Warp = std::array<u32, 32>;
void ExecuteNativeWarp(IR::Block& block, u32 active,
                       std::array<std::array<u32, IR::NUM_REGS>, 32>& registers,
                       std::array<std::array<bool, 7>, 32>& predicates,
                       const std::unordered_map<u32, u32>* shared = nullptr) {
    std::unordered_map<const IR::Inst*, Warp> values;
    std::unordered_map<const IR::Inst*, std::array<Warp, 4>> vectors;
    const auto get = [&](const IR::Value& value) -> Warp {
        if (!value.IsImmediate()) return values.at(value.Inst());
        Warp result;
        result.fill(value.Type() == IR::Type::U1 ? static_cast<u32>(value.U1()) :
                    value.Type() == IR::Type::F16 || value.Type() == IR::Type::U16 ? value.U16() : value.U32());
        return result;
    };
    for (const auto& inst : block.Instructions()) {
        std::array<Warp, 4> args{};
        for (size_t i = 0; i < inst.NumArgs(); ++i) {
            if (inst.Arg(i).Type() != IR::Type::Reg && inst.Arg(i).Type() != IR::Type::Pred &&
                inst.Arg(i).Type() != IR::Type::U32x2 && inst.Arg(i).Type() != IR::Type::U32x4)
                args[i] = get(inst.Arg(i));
        }
        Warp result{};
        const auto op = inst.GetOpcode();
        if (op == IR::Opcode::CompositeConstructU32x2 || op == IR::Opcode::CompositeConstructU32x4) {
            vectors.emplace(&inst, args);
            continue;
        }
        if (op == IR::Opcode::TensorMulAdd) {
            // Test interpreter for the IR contract. The backend's emitted SPIR-V is executed independently by the S11 harness.
            REQUIRE(active == 0xffffffffU);
            const auto& a = vectors.at(inst.Arg(0).Inst());
            const auto& b = vectors.at(inst.Arg(1).Inst());
            const auto& c = vectors.at(inst.Arg(2).Inst());
            auto& out = vectors[&inst];
            for (u32 lane = 0; lane < 32; ++lane) for (u32 row = 0; row < 2; ++row) {
                for (u32 col = 0; col < 2; ++col) {
                    float sum = static_cast<float>(DecodeTestHalf(static_cast<u16>(c[row][lane] >> (col * 16))));
                    for (u32 k = 0; k < inst.Flags<u32>(); ++k) {
                        const u32 av = a[(k / 8) * 2 + row][(lane / 4) * 4 + (k % 8) / 2];
                        const u32 bv = b[k / 8][(lane % 4) * 8 + (k % 8) / 2 + col * 4];
                        sum = std::fma(static_cast<float>(DecodeTestHalf(static_cast<u16>(av >> ((k & 1) * 16)))),
                                       static_cast<float>(DecodeTestHalf(static_cast<u16>(bv >> ((k & 1) * 16)))), sum);
                        if ((k & 7) == 7) sum = static_cast<float>(DecodeTestHalf(EncodeTestHalf(sum)));
                    }
                    out[row][lane] |= u32{EncodeTestHalf(sum)} << (col * 16);
                }
            }
            continue;
        }
        if (op == IR::Opcode::SubgroupBallot || op == IR::Opcode::VoteAny || op == IR::Opcode::VoteAll) {
            u32 mask = 0;
            for (u32 lane = 0; lane < 32; ++lane)
                if ((active & (1U << lane)) && args[0][lane]) mask |= 1U << lane;
            result.fill(op == IR::Opcode::SubgroupBallot ? mask : op == IR::Opcode::VoteAny ? mask != 0 : mask == active);
        } else {
            for (u32 lane = 0; lane < 32; ++lane) {
                const auto a = args[0][lane], b = args[1][lane], c = args[2][lane];
                switch (op) {
                case IR::Opcode::GetRegister: result[lane] = static_cast<u32>(inst.Arg(0).Reg()) == 255 ? 0 : registers[lane][static_cast<u32>(inst.Arg(0).Reg())]; break;
                case IR::Opcode::SetRegister:
                    if ((active & (1U << lane)) && static_cast<u32>(inst.Arg(0).Reg()) != 255) registers[lane][static_cast<u32>(inst.Arg(0).Reg())] = b;
                    break;
                case IR::Opcode::GetPred: result[lane] = predicates[lane][static_cast<u32>(inst.Arg(0).Pred())]; break;
                case IR::Opcode::SetPred:
                    if (active & (1U << lane)) predicates[lane][static_cast<u32>(inst.Arg(0).Pred())] = b != 0;
                    break;
                case IR::Opcode::CompositeExtractU32x2:
                    result[lane] = vectors.at(inst.Arg(0).Inst()).at(b)[lane]; break;
                case IR::Opcode::LaneId: result[lane] = lane; break;
                case IR::Opcode::LoadSharedU32:
                    REQUIRE(shared != nullptr);
                    result[lane] = shared->at(a);
                    break;
                case IR::Opcode::UnpackFloat2x16: case IR::Opcode::PackFloat2x16: result[lane] = a; break;
                case IR::Opcode::CompositeExtractF16x2: result[lane] = (a >> (b * 16)) & 0xffff; break;
                case IR::Opcode::CompositeConstructF16x2: result[lane] = a | (b << 16); break;
                case IR::Opcode::FPNeg16: result[lane] = a ^ 0x8000; break;
                case IR::Opcode::FPAbs16: result[lane] = a & 0x7fff; break;
                case IR::Opcode::ConvertF32F16: result[lane] = std::bit_cast<u32>(static_cast<float>(DecodeTestHalf(static_cast<u16>(a)))); break;
                case IR::Opcode::ConvertF16F32: result[lane] = EncodeTestHalf(std::bit_cast<float>(a)); break;
                case IR::Opcode::FPFma32: result[lane] = std::bit_cast<u32>(std::fma(std::bit_cast<float>(a), std::bit_cast<float>(b), std::bit_cast<float>(c))); break;
                case IR::Opcode::FPFma16: result[lane] = EncodeTestHalf(std::fma(DecodeTestHalf(static_cast<u16>(a)),
                    DecodeTestHalf(static_cast<u16>(b)), DecodeTestHalf(static_cast<u16>(c)))); break;
                case IR::Opcode::BitCastF32U32: case IR::Opcode::BitCastU32F32: result[lane] = a; break;
                case IR::Opcode::SelectU32: case IR::Opcode::SelectU1: result[lane] = a ? b : c; break;
                case IR::Opcode::BitwiseAnd32: result[lane] = a & b; break;
                case IR::Opcode::BitwiseOr32: result[lane] = a | b; break;
                case IR::Opcode::BitwiseXor32: result[lane] = a ^ b; break; // signed REDUX flips the sign bit (S10.2)
                case IR::Opcode::BitwiseNot32: result[lane] = ~a; break;
                case IR::Opcode::UMin32: result[lane] = std::min(a, b); break;
                case IR::Opcode::UMax32: result[lane] = std::max(a, b); break;
                case IR::Opcode::ShiftRightLogical32: result[lane] = b < 32 ? a >> b : 0; break;
                case IR::Opcode::ShiftLeftLogical32: result[lane] = b < 32 ? a << b : 0; break;
                case IR::Opcode::INeg32: result[lane] = 0U - a; break;
                case IR::Opcode::IAdd32: result[lane] = a + b; break;
                case IR::Opcode::FindUMsb32: result[lane] = a ? 31U - std::countl_zero(a) : ~0U; break;
                case IR::Opcode::BitFieldUExtract: result[lane] = (a >> b) & ((1U << c) - 1); break;
                case IR::Opcode::ULessThan: result[lane] = a < b; break;
                case IR::Opcode::SLessThan: result[lane] = static_cast<s32>(a) < static_cast<s32>(b); break;
                case IR::Opcode::IEqual: result[lane] = a == b; break;
                case IR::Opcode::GetZeroFromOp: result[lane] = a == 0; break;
                case IR::Opcode::LogicalAnd: result[lane] = a && b; break;
                case IR::Opcode::LogicalNot: result[lane] = !a; break;
                case IR::Opcode::GetInBoundsFromOp: {
                    const auto* shuffle = inst.Arg(0).Inst();
                    const u32 index = get(shuffle->Arg(1))[lane] & 31;
                    const u32 clamp = get(shuffle->Arg(2))[lane], segment = get(shuffle->Arg(3))[lane];
                    const bool upward = shuffle->GetOpcode() == IR::Opcode::ShuffleUp;
                    const u32 target = upward ? lane - index : shuffle->GetOpcode() == IR::Opcode::ShuffleButterfly
                        ? lane ^ index : (index & ~segment) | (lane & segment);
                    const u32 bound = (lane & segment) | (clamp & ~segment);
                    result[lane] = upward ? static_cast<s32>(target) >= static_cast<s32>(bound) : target <= bound;
                    break;
                }
                case IR::Opcode::FSwizzleAdd: {
                    // The multipliers of the backend's table (spirv_emit_context.cpp, fswzadd_lut_a and fswzadd_lut_b),
                    // indexed by the 2-bit code of the lane: code 3 is -b, not zero (native-shader-gaps.md S15-B1, S15.7).
                    static constexpr std::array<float, 4> lut_a{-1.0f, 1.0f, -1.0f, 0.0f};
                    static constexpr std::array<float, 4> lut_b{-1.0f, -1.0f, 1.0f, -1.0f};
                    const u32 mode = (c >> ((lane & 3) * 2)) & 3;
                    const float x = std::bit_cast<float>(a), y = std::bit_cast<float>(b);
                    result[lane] = std::bit_cast<u32>(x * lut_a[mode] + y * lut_b[mode]);
                    break;
                }
                case IR::Opcode::ShuffleDown: result[lane] = args[0][lane + b <= c ? lane + b : lane]; break;
                case IR::Opcode::ShuffleButterfly: case IR::Opcode::ShuffleIndex: case IR::Opcode::ShuffleUp: {
                    const u32 segment = args[3][lane];
                    const bool upward = op == IR::Opcode::ShuffleUp;
                    const u32 target = upward ? lane - (b & 31) : op == IR::Opcode::ShuffleButterfly
                        ? lane ^ (b & 31) : ((b & 31) & ~segment) | (lane & segment);
                    const u32 bound = (lane & segment) | (c & ~segment);
                    const bool valid = upward ? static_cast<s32>(target) >= static_cast<s32>(bound) : target <= bound;
                    result[lane] = !valid ? a
                        : (active & (1U << target)) ? args[0][target] : 0xdeadbeefU;
                    break;
                }
                default: FAIL("Unexpected warp-uniform IR " << IR::NameOf(op));
                }
            }
        }
        values.emplace(&inst, result);
    }
}
}


namespace {
double DecodeTestHalf(u16 bits) {
    const u32 exponent = (bits >> 10) & 31, mantissa = bits & 1023;
    const double value = exponent == 31 ? (mantissa ? std::numeric_limits<double>::quiet_NaN()
                                                   : std::numeric_limits<double>::infinity())
                        : exponent == 0 ? std::ldexp(static_cast<double>(mantissa), -24)
                                        : std::ldexp(static_cast<double>(1024 + mantissa), static_cast<int>(exponent) - 25);
    return (bits & 0x8000) ? -value : value;
}
u16 EncodeTestHalf(double value) {
    const u16 sign = std::signbit(value) ? 0x8000 : 0;
    value = std::abs(value);
    if (std::isnan(value)) return 0xfe01; // Deliberately noncanonical: ReLU must canonicalize it.
    if (value >= 65520) return sign | 0x7c00;
    if (value < std::ldexp(1.0, -14))
        return sign | static_cast<u16>(std::nearbyint(std::ldexp(value, 24)));
    int exponent{};
    std::frexp(value, &exponent);
    --exponent;
    u32 mantissa = static_cast<u32>(std::nearbyint(std::ldexp(value, 10 - exponent)));
    if (mantissa == 2048) { ++exponent; mantissa = 1024; }
    return sign | static_cast<u16>(((exponent + 15) << 10) | (mantissa - 1024));
}
struct ScalarNativeMachine {
    /// S15.68: a 32-bit shift by 32 or more is undefined in SPIR-V and the NVIDIA hardware takes the amount & 31; with
    /// this set the machine does the same, so a translation that relies on such a shift shows what the GPU gives.
    bool gpu_shift_mask{};
    std::array<u32, IR::NUM_REGS> regs{};
    std::array<bool, 7> predicates{};
    std::unordered_map<u64, u32> constants, global, shared, local;
    std::unordered_map<u32, u32> attributes, centroid_attributes;
    u32 workgroup_barriers{}, device_barriers{}, shared_memory_barriers{};
    bool carry{}, zero{}, sign{}, overflow{};
    void Execute(IR::Block& block) {
        std::unordered_map<const IR::Inst*, u64> values;
        std::unordered_map<const IR::Inst*, std::array<u32, 4>> vectors;
        const auto get = [&](const IR::Value& value) -> u64 {
            if (!value.IsImmediate()) return values.at(value.Inst());
            if (value.Type() == IR::Type::U1) return value.U1();
            if (value.Type() == IR::Type::F16 || value.Type() == IR::Type::U16) return value.U16();
            if (value.Type() == IR::Type::U64) return value.U64();
            if (value.Type() == IR::Type::F32) return std::bit_cast<u32>(value.F32());
            return value.U32();
        };
        for (const auto& inst : block.Instructions()) {
            const auto arg = [&](size_t i) { return get(inst.Arg(i)); };
            u64 result{};
            switch (inst.GetOpcode()) {
            case IR::Opcode::GetAttribute: case IR::Opcode::GetAttributeU32:
                result = (inst.Flags<IR::AttributeSample>() == IR::AttributeSample::Centroid ? centroid_attributes : attributes)
                    .at(static_cast<u32>(inst.Arg(0).Attribute())); break;
            case IR::Opcode::SetAttribute:
                attributes[static_cast<u32>(inst.Arg(0).Attribute())] = static_cast<u32>(arg(1)); break;
            case IR::Opcode::BitCastF32U32: case IR::Opcode::BitCastU32F32: result = arg(0); break;
            case IR::Opcode::UnpackFloat2x16: result = (arg(0) & 0xffff) | ((arg(0) >> 16) << 32); break;
            case IR::Opcode::PackFloat2x16: result = (arg(0) & 0xffff) | ((arg(0) >> 32) << 16); break;
            case IR::Opcode::CompositeConstructF16x2: result = arg(0) | (arg(1) << 32); break;
            case IR::Opcode::CompositeExtractF16x2: result = (arg(0) >> (arg(1) * 32)) & 0xffff; break;
            case IR::Opcode::FPNeg16: result = arg(0) ^ 0x8000; break;
            case IR::Opcode::FPAbs16: result = arg(0) & 0x7fff; break;
            case IR::Opcode::FPMul32: result = std::bit_cast<u32>(std::bit_cast<float>(static_cast<u32>(arg(0))) * std::bit_cast<float>(static_cast<u32>(arg(1)))); break;
            case IR::Opcode::FPAdd32: result = std::bit_cast<u32>(std::bit_cast<float>(static_cast<u32>(arg(0))) + std::bit_cast<float>(static_cast<u32>(arg(1)))); break;
            case IR::Opcode::FPFma32: result = std::bit_cast<u32>(std::fma(std::bit_cast<float>(static_cast<u32>(arg(0))),
                std::bit_cast<float>(static_cast<u32>(arg(1))), std::bit_cast<float>(static_cast<u32>(arg(2))))); break;
            case IR::Opcode::FPSaturate32: {
                const float value = std::bit_cast<float>(static_cast<u32>(arg(0)));
                result = std::bit_cast<u32>(std::isnan(value) ? 0.0f : std::clamp(value, 0.0f, 1.0f));
                break;
            }
            case IR::Opcode::FPFma16: result = EncodeTestHalf(std::fma(DecodeTestHalf(static_cast<u16>(arg(0))),
                DecodeTestHalf(static_cast<u16>(arg(1))), DecodeTestHalf(static_cast<u16>(arg(2))))); break;
            case IR::Opcode::FPRecip32: result = std::bit_cast<u32>(1.0f / std::bit_cast<float>(static_cast<u32>(arg(0)))); break;
            case IR::Opcode::FPFloor32: result = std::bit_cast<u32>(std::floor(std::bit_cast<float>(static_cast<u32>(arg(0))))); break;
            case IR::Opcode::ConvertF32F16: result = std::bit_cast<u32>(static_cast<float>(DecodeTestHalf(static_cast<u16>(arg(0))))); break;
            case IR::Opcode::FPUnordGreaterThanEqual16: {
                const float a = DecodeTestHalf(static_cast<u16>(arg(0)));
                const float b = DecodeTestHalf(static_cast<u16>(arg(1)));
                result = std::isnan(a) || std::isnan(b) || a >= b;
                break;
            }
            // Half comparisons (S10.2): Ord* is false and Unord* true when either operand is NaN.
#define TEST_HALF_COMPARE(name, nan_result, expression) \
            case IR::Opcode::name: { \
                const float a = DecodeTestHalf(static_cast<u16>(arg(0))), b = DecodeTestHalf(static_cast<u16>(arg(1))); \
                result = (std::isnan(a) || std::isnan(b)) ? nan_result : (expression); \
                break; \
            }
            TEST_HALF_COMPARE(FPOrdEqual16, false, a == b)
            TEST_HALF_COMPARE(FPOrdNotEqual16, false, a != b)
            TEST_HALF_COMPARE(FPUnordNotEqual16, true, a != b)
            TEST_HALF_COMPARE(FPOrdLessThan16, false, a < b)
            TEST_HALF_COMPARE(FPUnordLessThan16, true, a < b)
            TEST_HALF_COMPARE(FPOrdGreaterThan16, false, a > b)
            TEST_HALF_COMPARE(FPUnordGreaterThan16, true, a > b)
            TEST_HALF_COMPARE(FPOrdLessThanEqual16, false, a <= b)
            TEST_HALF_COMPARE(FPUnordLessThanEqual16, true, a <= b)
            TEST_HALF_COMPARE(FPOrdGreaterThanEqual16, false, a >= b)
#undef TEST_HALF_COMPARE
            case IR::Opcode::FPUnordEqual16: {
                const double a = DecodeTestHalf(static_cast<u16>(arg(0))), b = DecodeTestHalf(static_cast<u16>(arg(1)));
                result = std::isnan(a) || std::isnan(b) || a == b;
                break;
            }
            case IR::Opcode::FPOrdEqual32: result = std::bit_cast<float>(static_cast<u32>(arg(0))) == std::bit_cast<float>(static_cast<u32>(arg(1))); break;
            case IR::Opcode::FPOrdLessThanEqual32: result = std::bit_cast<float>(static_cast<u32>(arg(0))) <= std::bit_cast<float>(static_cast<u32>(arg(1))); break;
            case IR::Opcode::FPOrdGreaterThanEqual32: result = std::bit_cast<float>(static_cast<u32>(arg(0))) >= std::bit_cast<float>(static_cast<u32>(arg(1))); break;
            case IR::Opcode::FPMax32: result = std::bit_cast<u32>(std::fmax(std::bit_cast<float>(static_cast<u32>(arg(0))), std::bit_cast<float>(static_cast<u32>(arg(1))))); break;
            case IR::Opcode::FPMin32: result = std::bit_cast<u32>(std::fmin(std::bit_cast<float>(static_cast<u32>(arg(0))), std::bit_cast<float>(static_cast<u32>(arg(1))))); break;
            case IR::Opcode::ConvertU64F32: {
                const float value = std::bit_cast<float>(static_cast<u32>(arg(0)));
                REQUIRE(std::isfinite(value));
                REQUIRE(value >= 0.0f);
                REQUIRE(static_cast<double>(value) < 0x1p64);
                result = static_cast<u64>(value);
                break;
            }
            case IR::Opcode::ConvertF32U32: result = std::bit_cast<u32>(static_cast<float>(static_cast<u32>(arg(0)))); break;
            case IR::Opcode::ConvertF32S32: result = std::bit_cast<u32>(static_cast<float>(static_cast<s32>(static_cast<u32>(arg(0))))); break;
            case IR::Opcode::ConvertU32F32: result = static_cast<u32>(std::bit_cast<float>(static_cast<u32>(arg(0)))); break;
            case IR::Opcode::FPTrunc32: result = std::bit_cast<u32>(std::trunc(std::bit_cast<float>(static_cast<u32>(arg(0))))); break;
            case IR::Opcode::FPTanh: result = std::bit_cast<u32>(std::tanh(std::bit_cast<float>(static_cast<u32>(arg(0))))); break;
            case IR::Opcode::FPNeg32: result = arg(0) ^ 0x80000000U; break;
            case IR::Opcode::IAbs32: result = static_cast<s32>(arg(0)) < 0 ? 0U - static_cast<u32>(arg(0)) : static_cast<u32>(arg(0)); break;
            case IR::Opcode::FPAbs32: result = arg(0) & 0x7fffffffU; break;
            case IR::Opcode::ConvertF16F32: result = EncodeTestHalf(std::bit_cast<float>(static_cast<u32>(arg(0)))); break;
            case IR::Opcode::FPRoundEven32: result = std::bit_cast<u32>(std::nearbyint(std::bit_cast<float>(static_cast<u32>(arg(0))))); break;
            case IR::Opcode::FPIsNan32: result = std::isnan(std::bit_cast<float>(static_cast<u32>(arg(0)))); break;
            case IR::Opcode::FPClamp32: result = std::bit_cast<u32>(std::clamp(std::bit_cast<float>(static_cast<u32>(arg(0))), std::bit_cast<float>(static_cast<u32>(arg(1))), std::bit_cast<float>(static_cast<u32>(arg(2))))); break;
            case IR::Opcode::ConvertS32F32: {
                const float value = std::bit_cast<float>(static_cast<u32>(arg(0)));
                // A value the signed 32-bit integer cannot hold has no defined conversion, in SPIR-V as in C++: the
                // machine gives the marker 0x80000000 (what x86 gives), so a translation that converts one shows.
                result = std::isnan(value)                           ? 0x87654321U
                         : value >= 0x1p31f || value < -0x1p31f     ? 0x80000000U
                                                                     : static_cast<u32>(static_cast<s32>(value));
                break;
            }
            case IR::Opcode::GetRegister: result = inst.Arg(0).Reg() == IR::Reg::RZ ? 0 : regs[static_cast<u32>(inst.Arg(0).Reg())]; break;
            case IR::Opcode::SetRegister: if (inst.Arg(0).Reg() != IR::Reg::RZ) regs[static_cast<u32>(inst.Arg(0).Reg())] = static_cast<u32>(arg(1)); break;
            case IR::Opcode::GetPred: result = predicates[static_cast<u32>(inst.Arg(0).Pred())]; break;
            case IR::Opcode::SetPred: predicates[static_cast<u32>(inst.Arg(0).Pred())] = arg(1) != 0; break;
            case IR::Opcode::IAdd32: result = static_cast<u32>(arg(0) + arg(1)); break;
            case IR::Opcode::ISub32: result = static_cast<u32>(arg(0) - arg(1)); break;
            case IR::Opcode::IMul32: result = static_cast<u32>(arg(0) * arg(1)); break;
            case IR::Opcode::IAdd64: result = arg(0) + arg(1); break;
            case IR::Opcode::UMax32: result = std::max(arg(0), arg(1)); break;
            case IR::Opcode::UMin32: result = std::min(arg(0), arg(1)); break;
            case IR::Opcode::FindUMsb32: result = arg(0) ? 31U - std::countl_zero(static_cast<u32>(arg(0))) : ~0U; break;
            case IR::Opcode::BitReverse32: {
                const u32 source = static_cast<u32>(arg(0));
                for (u32 bit = 0; bit < 32; ++bit) result |= u64{(source >> bit) & 1U} << (31 - bit);
                break;
            }
            case IR::Opcode::ShiftLeftLogical64: result = arg(1) < 64 ? arg(0) << arg(1) : 0; break;
            case IR::Opcode::ShiftRightLogical64: result = arg(1) < 64 ? arg(0) >> arg(1) : 0; break;
            case IR::Opcode::INeg32: result = 0U - static_cast<u32>(arg(0)); break;
            case IR::Opcode::ShiftLeftLogical32:
                result = gpu_shift_mask ? static_cast<u32>(arg(0) << (arg(1) & 31))
                                        : arg(1) < 32 ? static_cast<u32>(arg(0) << arg(1)) : 0;
                break;
            case IR::Opcode::ShiftRightArithmetic32:
                result = static_cast<u32>(static_cast<s32>(arg(0)) >> (gpu_shift_mask ? arg(1) & 31 : std::min<u64>(arg(1), 31)));
                break;
            case IR::Opcode::ShiftRightLogical32:
                result = gpu_shift_mask ? static_cast<u32>(arg(0)) >> (arg(1) & 31)
                                        : arg(1) < 32 ? static_cast<u32>(arg(0)) >> arg(1) : 0;
                break;
            case IR::Opcode::BitwiseAnd32: result = arg(0) & arg(1); break;
            case IR::Opcode::BitwiseOr32: result = arg(0) | arg(1); break;
            case IR::Opcode::BitwiseXor32: result = arg(0) ^ arg(1); break;
            case IR::Opcode::BitwiseNot32: result = arg(0) ^ 0xffffffffULL; break;
            case IR::Opcode::BitFieldSExtract: {
                const u32 value = static_cast<u32>(arg(0)) >> arg(1);
                const u32 width = static_cast<u32>(arg(2));
                result = width == 0 ? 0 : width == 32 ? value :
                    static_cast<u32>(static_cast<s32>(value << (32 - width)) >> (32 - width));
                break;
            }
            case IR::Opcode::BitFieldUExtract: result = (arg(0) >> arg(1)) & ((u64{1} << arg(2)) - 1); break;
            case IR::Opcode::BitFieldInsert: { const u64 mask = ((u64{1} << arg(3)) - 1) << arg(2); result = (arg(0) & ~mask) | ((arg(1) << arg(2)) & mask); break; }
            case IR::Opcode::SelectF32: case IR::Opcode::SelectU64: case IR::Opcode::SelectU32: case IR::Opcode::SelectU1: result = arg(0) ? arg(1) : arg(2); break;
            case IR::Opcode::LogicalAnd: result = arg(0) && arg(1); break;
            case IR::Opcode::LogicalOr: result = arg(0) || arg(1); break;
            case IR::Opcode::LogicalXor: result = (arg(0) != 0) != (arg(1) != 0); break;
            case IR::Opcode::LogicalNot: result = !arg(0); break;
            case IR::Opcode::SMin32: result = static_cast<u32>(std::min(static_cast<s32>(arg(0)), static_cast<s32>(arg(1)))); break;
            case IR::Opcode::SMax32: result = static_cast<u32>(std::max(static_cast<s32>(arg(0)), static_cast<s32>(arg(1)))); break;
            case IR::Opcode::SLessThan: result = static_cast<s32>(arg(0)) < static_cast<s32>(arg(1)); break;
            case IR::Opcode::ULessThan: result = arg(0) < arg(1); break;
            case IR::Opcode::SLessThanEqual: result = static_cast<s32>(arg(0)) <= static_cast<s32>(arg(1)); break;
            case IR::Opcode::SGreaterThan: result = static_cast<s32>(arg(0)) > static_cast<s32>(arg(1)); break;
            case IR::Opcode::SGreaterThanEqual: result = static_cast<s32>(arg(0)) >= static_cast<s32>(arg(1)); break;
            case IR::Opcode::ULessThanEqual: result = arg(0) <= arg(1); break;
            case IR::Opcode::UGreaterThan: result = arg(0) > arg(1); break;
            case IR::Opcode::UGreaterThanEqual: result = arg(0) >= arg(1); break;
            case IR::Opcode::IEqual: result = arg(0) == arg(1); break;
            case IR::Opcode::INotEqual: result = arg(0) != arg(1); break;
            case IR::Opcode::GetCFlag: result = carry; break;
            case IR::Opcode::SetCFlag: carry = arg(0) != 0; break;
            case IR::Opcode::GetZFlag: result = zero; break;
            case IR::Opcode::SetZFlag: zero = arg(0) != 0; break;
            case IR::Opcode::GetSFlag: result = sign; break;
            case IR::Opcode::SetSFlag: sign = arg(0) != 0; break;
            case IR::Opcode::GetOFlag: result = overflow; break;
            case IR::Opcode::SetOFlag: overflow = arg(0) != 0; break;
            case IR::Opcode::GetCarryFromOp: { const auto* sum = inst.Arg(0).Inst(); result = get(sum->Arg(0)) + get(sum->Arg(1)) > 0xffffffffULL; break; }
            case IR::Opcode::GetZeroFromOp: result = arg(0) == 0; break;
            case IR::Opcode::GetSignFromOp: result = (arg(0) & 0x80000000U) != 0; break;
            case IR::Opcode::GetOverflowFromOp: { const auto* sum = inst.Arg(0).Inst(); result = ((get(sum->Arg(0)) ^ arg(0)) & (get(sum->Arg(1)) ^ arg(0)) & 0x80000000U) != 0; break; }
            case IR::Opcode::GetCbufU8: result = constants.at((arg(0) << 32) | arg(1)) & 0xff; break;
            case IR::Opcode::GetCbufU16: result = constants.at((arg(0) << 32) | arg(1)) & 0xffff; break;
            case IR::Opcode::GetCbufU32: result = constants.at((arg(0) << 32) | arg(1)); break;
            case IR::Opcode::GetCbufU32x2: result = constants.at((arg(0) << 32) | arg(1)) | (u64{constants.at((arg(0) << 32) | (arg(1) + 4))} << 32); break;
            case IR::Opcode::CompositeConstructU32x2: result = arg(0) | (arg(1) << 32); break;
            case IR::Opcode::PackUint2x32: case IR::Opcode::UnpackUint2x32: result = arg(0); break;
            case IR::Opcode::CompositeExtractU32x2: result = static_cast<u32>(arg(0) >> (arg(1) * 32)); break;
            case IR::Opcode::CompositeConstructU32x4:
                vectors[&inst] = {static_cast<u32>(arg(0)), static_cast<u32>(arg(1)), static_cast<u32>(arg(2)), static_cast<u32>(arg(3))};
                break;
            case IR::Opcode::WriteSharedU128:
                for (u32 component = 0; component < 4; ++component) shared[arg(0) + component * 4] = vectors.at(inst.Arg(1).Inst())[component];
                break;
            case IR::Opcode::WriteSharedU64: shared[arg(0)] = static_cast<u32>(arg(1)); shared[arg(0) + 4] = static_cast<u32>(arg(1) >> 32); break;
            case IR::Opcode::LoadSharedU64: result = shared.at(arg(0)) | (u64{shared.at(arg(0) + 4)} << 32); break;
            case IR::Opcode::LoadLocal: result = local.at(arg(0)); break;
            case IR::Opcode::WriteLocal: local[arg(0)] = static_cast<u32>(arg(1)); break;
            case IR::Opcode::LoadGlobalU16: result = global.at(arg(0)) & 0xffff; break;
            case IR::Opcode::LoadGlobal32: result = global.at(arg(0)); break;
            case IR::Opcode::LoadGlobal64: result = global.at(arg(0)) | (u64{global.at(arg(0) + 4)} << 32); break;
            case IR::Opcode::WriteGlobal64: global[arg(0)] = static_cast<u32>(arg(1)); global[arg(0) + 4] = static_cast<u32>(arg(1) >> 32); break;
            case IR::Opcode::WriteGlobalU16: global[arg(0)] = static_cast<u32>(arg(1)) & 0xffff; break;
            case IR::Opcode::WriteGlobalU8: global[arg(0)] = static_cast<u32>(arg(1)) & 0xff; break;
            case IR::Opcode::WriteGlobal32: global[arg(0)] = static_cast<u32>(arg(1)); break;
            case IR::Opcode::WriteSharedU32: shared[arg(0)] = static_cast<u32>(arg(1)); break;
            case IR::Opcode::LoadSharedU32: result = shared.at(arg(0)); break;
            case IR::Opcode::GlobalAtomicIAdd32: result = global.at(arg(0)); global[arg(0)] += static_cast<u32>(arg(1)); break;
            case IR::Opcode::GlobalAtomicUMax32: result = global.at(arg(0)); global[arg(0)] = std::max(global[arg(0)], static_cast<u32>(arg(1))); break;
            case IR::Opcode::GlobalAtomicUMin32: result = global.at(arg(0)); global[arg(0)] = std::min(global[arg(0)], static_cast<u32>(arg(1))); break;
            case IR::Opcode::SharedAtomicUMin32: result = shared.at(arg(0)); shared[arg(0)] = std::min(shared[arg(0)], static_cast<u32>(arg(1))); break;
            case IR::Opcode::SharedAtomicUMax32: result = shared.at(arg(0)); shared[arg(0)] = std::max(shared[arg(0)], static_cast<u32>(arg(1))); break;
            case IR::Opcode::SharedAtomicOr32: result = shared.at(arg(0)); shared[arg(0)] |= static_cast<u32>(arg(1)); break;
            case IR::Opcode::SharedAtomicIAdd32: result = shared.at(arg(0)); shared[arg(0)] += static_cast<u32>(arg(1)); break;
            case IR::Opcode::BitCount32: result = std::popcount(static_cast<u32>(arg(0))); break;
            case IR::Opcode::Barrier: ++workgroup_barriers; break;
            case IR::Opcode::DeviceMemoryBarrier: ++device_barriers; break;
            case IR::Opcode::WorkgroupMemoryBarrier: ++shared_memory_barriers; break;
            default: FAIL("Unexpected scalar compute IR " << IR::NameOf(inst.GetOpcode()));
            }
            values[&inst] = result;
        }
    }
};
void TranslateScalarNative(std::span<const Native> input, IR::Block& block, bool shadow = false, u32 local_size = 0) {
    const auto lowered = Shader::Ampere::LowerToMaxwell(input, {}, shadow);
    INFO("offset=" << lowered.error_offset << " error=" << lowered.error);
    REQUIRE(lowered);
    EmptyEnvironment env;
    env.local_size = local_size;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (u64 word : lowered.instructions) {
        const auto opcode = Shader::Maxwell::Decode(word);
        if (opcode == Shader::Maxwell::Opcode::EXIT) continue;
        switch (opcode) {
#define INST(name, cute, encode) case Shader::Maxwell::Opcode::name: visitor.name(word); break;
#include "shader_recompiler/frontend/maxwell/maxwell.inc"
#undef INST
        }
    }
}
}


namespace {
void ExecutePredicatedScalarNative(std::span<const Native> input, ScalarNativeMachine& machine, bool shadow = false, u32 local_size = 0) {
    const auto lowered = Shader::Ampere::LowerToMaxwell(input, {}, shadow);
    INFO(lowered.error << " offset=" << lowered.error_offset);
    REQUIRE(lowered);
    for (size_t position = 0; position < lowered.instructions.size(); ++position) {
        const u64 word = lowered.instructions[position];
        const auto opcode = Shader::Maxwell::Decode(word);
        if (opcode == Shader::Maxwell::Opcode::EXIT) continue;
        const auto pred = Shader::Maxwell::Instruction{word}.Pred();
        const bool active = (pred.index == 7 ? true : machine.predicates[pred.index]) != pred.negated;
        if (!active) continue;
        if (opcode == Shader::Maxwell::Opcode::BRA) {
            const auto address = [](size_t index) { return 0x50U + index * 8 + ((index + 1) / 3) * 8; };
            const s32 relative = static_cast<s32>(static_cast<u32>((word >> 20) & 0xffffff) << 8) >> 8;
            const s64 target_address = static_cast<s64>(address(position)) + 8 + relative;
            size_t target = position + 1;
            while (target < lowered.instructions.size() && static_cast<s64>(address(target)) != target_address) ++target;
            REQUIRE(target < lowered.instructions.size());
            position = target - 1;
            continue;
        }
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        EmptyEnvironment env;
        env.local_size = local_size;
        Shader::Degradations degradations;
        Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
        switch (opcode) {
#define INST(name, cute, encode) case Shader::Maxwell::Opcode::name: visitor.name(word); break;
#include "shader_recompiler/frontend/maxwell/maxwell.inc"
#undef INST
        }
        machine.Execute(block);
    }
}
}


TEST_CASE("Native vertex lowering preserves attribute transforms through existing shader IR", "[native-shader]") {
    const auto lowered = Shader::Ampere::LowerToMaxwell(VertexTransform);
    REQUIRE(lowered);
    REQUIRE(lowered.source_size == VertexTransform.size() * 16);
    REQUIRE(lowered.instructions.size() >= VertexTransform.size());
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (const u64 word : lowered.instructions) {
        using Shader::Maxwell::Opcode;
        switch (Shader::Maxwell::Decode(word)) {
        case Opcode::ALD: visitor.ALD(word); break;
        case Opcode::AST: visitor.AST(word); break;
        case Opcode::MOV_cbuf: visitor.MOV_cbuf(word); break;
        case Opcode::FFMA_rc: visitor.FFMA_rc(word); break;
        case Opcode::FFMA_reg: visitor.FFMA_reg(word); break;
        case Opcode::MOV_reg: visitor.MOV_reg(word); break;
        case Opcode::EXIT: break;
        default: FAIL("Unexpected lowered vertex instruction");
        }
    }
    REQUIRE(EvaluateVertex(block, {2, 4}, {3, 7, 5, 11}) == std::array<float, 2>{11, 39});
    REQUIRE(EvaluateVertex(block, {-4, 0.5f}, {-2, 4, 1, -3}) == std::array<float, 2>{9, -1});
}


TEST_CASE("Native lowering rejects unsupported forms without a partial executable", "[native-shader]") {
    auto code = VertexTransform;
    code[3].words[2] |= 1U << 12; // DNZ has no accepted lowering yet.
    auto result = Shader::Ampere::LowerToMaxwell(code);
    REQUIRE_FALSE(result);
    REQUIRE(result.error_offset == 3 * 16);
    REQUIRE(result.instructions.empty());
    code = VertexTransform;
    code[1].words[2] &= ~(15U << 8); // Partial quad-lane mask.
    result = Shader::Ampere::LowerToMaxwell(code);
    REQUIRE_FALSE(result);
    REQUIRE(result.instructions.empty());
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell({}));
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(std::span{VertexTransform}.first(6)));
}


TEST_CASE("Native instruction predicates survive lowering", "[native-shader]") {
    auto code = VertexTransform;
    code[3].words[0] = (code[3].words[0] & ~0xf000U) | 0x9000U;
    const auto result = Shader::Ampere::LowerToMaxwell(code);
    REQUIRE(result);
    const auto pred = Shader::Maxwell::Instruction{result.instructions[result.source_instruction_offsets[3]]}.Pred();
    REQUIRE(pred.index == 1);
    REQUIRE(pred.negated);
}


TEST_CASE("Native scalar texture sampling preserves coordinates and split outputs", "[native-shader]") {
    std::array<Native, 2> input{{
        {{0x04007b60, 0x30800805, 0x041e0f02, 0x100fc200}},
        VertexTransform.back(),
    }};
    const u32 binding = GENERATE(0U, 2U, 17U);
    input[0].words[1] = (input[0].words[1] & ~(31U << 22)) | (binding << 22);
    const bool predicated = GENERATE(false, true);
    if (predicated) input[0].words[0] = (input[0].words[0] & ~0xf000U) | 0x3000;
    const bool explicit_lod = GENERATE(false, true);
    if (explicit_lod) input[0].words[2] |= 1U << 23;
    const auto result = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(result);
    REQUIRE(result.required_texture_buffer == binding);
    REQUIRE(Shader::Maxwell::Instruction{result.instructions.front()}.Pred().index == (predicated ? 3U : 7U));
    REQUIRE_FALSE(Shader::Maxwell::Instruction{result.instructions.front()}.Pred().negated);
    REQUIRE(Shader::Maxwell::Decode(result.instructions.front()) == Shader::Maxwell::Opcode::TEXS);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.TEXS(result.instructions.front());
    std::vector<u32> reads;
    std::vector<u32> writes;
    u32 samples = 0;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::GetRegister) reads.push_back(static_cast<u32>(inst.Arg(0).Reg()));
        if (inst.GetOpcode() == IR::Opcode::SetRegister) writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
        if (inst.GetOpcode() == (explicit_lod ? IR::Opcode::BoundImageSampleExplicitLod : IR::Opcode::BoundImageSampleImplicitLod)) {
            ++samples;
            if (explicit_lod) REQUIRE(inst.Arg(2).F32() == 0.0f);
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(coords->GetOpcode() == IR::Opcode::CompositeConstructF32x2);
            for (size_t component = 0; component < 2; ++component) {
                const auto* cast = coords->Arg(component).Inst();
                REQUIRE(cast->GetOpcode() == IR::Opcode::BitCastF32U32);
                const auto* reg = cast->Arg(0).Inst();
                REQUIRE(reg->GetOpcode() == IR::Opcode::GetRegister);
                REQUIRE(static_cast<u32>(reg->Arg(0).Reg()) == 4 + component);
            }
            REQUIRE(inst.Arg(0).U32() == 0x20);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type == Shader::TextureType::Color2D);
        }
    }
    REQUIRE(samples == 1);
    std::ranges::sort(reads);
    REQUIRE(reads == std::vector<u32>{4, 5});
    REQUIRE(writes == std::vector<u32>{0, 1, 2, 3});
    // Reject unsupported LOD modes and sparse results.
    for (u32 bit : {89U, 81U}) {
        auto unsupported = input;
        unsupported[0].words[bit / 32] ^= 1U << (bit % 32);
        const auto rejected = Shader::Ampere::LowerToMaxwell(unsupported);
        REQUIRE_FALSE(rejected);
        REQUIRE(rejected.instructions.empty());
    }
    auto unsupported = input;
    unsupported[0].words[1] = (unsupported[0].words[1] & ~(31U << 22)) | (18U << 22);
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(unsupported));
}


TEST_CASE("F2I to a signed 32-bit integer converts only in-range values and saturates", "[native-shader][native-f2i]") {
    // S15.71: the Ocarina's task program 81abcecd05b16242 has eight of these. The clamp to INT32_MAX as a float is a
    // clamp to 2^31, which the conversion cannot represent: its result is undefined in SPIR-V (Fritchii 4f5c531).
    const std::array<Native, 2> input{{
        {{0x00027305, 0x00000004, 0x0021f100, 0x001ff000}}, // F2I.TRUNC R2 = R4
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(Shader::Maxwell::Decode(lowered.instructions[0]) == Shader::Maxwell::Opcode::F2I_reg);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.F2I_reg(lowered.instructions[0]);
    // No conversion of a value outside the integer's range: every ConvertS32F32 reads a clamp below 2^31.
    u32 conversions{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() != IR::Opcode::ConvertS32F32) continue;
        ++conversions;
        const auto* clamp = inst.Arg(0).InstRecursive();
        REQUIRE(clamp->GetOpcode() == IR::Opcode::FPClamp32);
        REQUIRE(clamp->Arg(1).F32() == -0x1p31f);
        REQUIRE(clamp->Arg(2).F32() == 0x1.fffffep30f);
        // Nor of a NaN: it is replaced before the clamp, not only selected away after the conversion.
        const auto* not_nan = clamp->Arg(0).InstRecursive();
        REQUIRE(not_nan->GetOpcode() == IR::Opcode::SelectF32);
        REQUIRE(not_nan->Arg(0).InstRecursive()->GetOpcode() == IR::Opcode::FPIsNan32);
    }
    REQUIRE(conversions == 1);
    const auto convert = [&](float value) {
        ScalarNativeMachine machine;
        machine.regs[4] = std::bit_cast<u32>(value);
        machine.Execute(block);
        return machine.regs[2];
    };
    const float infinity = std::numeric_limits<float>::infinity();
    CHECK(convert(1.75f) == 1);
    CHECK(convert(-1.75f) == 0xffffffffU);
    CHECK(convert(0x1.fffffep30f) == 2147483520U);
    CHECK(convert(0x1p31f) == 0x7fffffffU);
    CHECK(convert(3.0e9f) == 0x7fffffffU);
    CHECK(convert(infinity) == 0x7fffffffU);
    CHECK(convert(-0x1p31f) == 0x80000000U);
    CHECK(convert(-3.0e9f) == 0x80000000U);
    CHECK(convert(-infinity) == 0x80000000U);
    CHECK(convert(std::numeric_limits<float>::quiet_NaN()) == 0);
}

TEST_CASE("Native texel fetch keeps integer coordinates and RGB outputs", "[native-shader]") {
    std::array<Native, 3> input{{
        {{0x00027305, 0x00000004, 0x0021f100, 0x001ff000}},
        {{0x02007b66, 0x30800a05, 0x049e0702, 0x101fc200}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == 2);
    REQUIRE(Shader::Maxwell::Decode(lowered.instructions[0]) == Shader::Maxwell::Opcode::F2I_reg);
    REQUIRE(Shader::Maxwell::Decode(lowered.instructions[1]) == Shader::Maxwell::Opcode::TLDS);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.F2I_reg(lowered.instructions[0]);
    visitor.TLDS(lowered.instructions[1]);
    std::vector<u32> writes;
    u32 fetches = 0;
    bool truncates = false;
    bool handles_nan = false;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::SetRegister) writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
        if (inst.GetOpcode() == IR::Opcode::FPTrunc32) {
            truncates = true;
            REQUIRE(inst.Flags<IR::FpControl>().fmz_mode == IR::FmzMode::FTZ);
        }
        if (inst.GetOpcode() == IR::Opcode::FPIsNan32) handles_nan = true;
        if (inst.GetOpcode() == IR::Opcode::BoundImageFetch) {
            ++fetches;
            REQUIRE(inst.Arg(0).U32() == 0x28);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type == Shader::TextureType::Color2D);
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(coords->GetOpcode() == IR::Opcode::CompositeConstructU32x2);
            REQUIRE(coords->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{2});
            REQUIRE(coords->Arg(1).Inst()->Arg(0).Reg() == IR::Reg{5});
            REQUIRE(inst.Arg(3).U32() == 0);
        }
    }
    REQUIRE(fetches == 1);
    REQUIRE(truncates);
    REQUIRE(handles_nan);
    REQUIRE(writes == std::vector<u32>{2, 0, 1, 2});
    auto unsupported = input;
    unsupported[0].words[2] ^= 1U << 13; // NTZ is required by this conversion lowering.
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(unsupported));
    unsupported = input;
    unsupported[1].words[2] ^= 1U << 14; // multisample fetch is not implemented here.
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(unsupported));
}


TEST_CASE("Native texture component masks preserve sampled components", "[native-shader]") {
    for (const u32 mask : {1U, 2U, 4U, 8U, 3U, 9U, 10U, 12U, 7U, 11U, 13U, 14U, 15U}) {
        const bool split = std::popcount(mask) > 2;
        std::array<Native, 2> input{{
            {{0x04007b60, 0x30800805, 0x041e0f02, 0x100fc200}}, VertexTransform.back(),
        }};
        input[0].words[2] = (input[0].words[2] & ~0xfffU) | (split ? 6U : 255U) | (mask << 8);
        const auto lowered = Shader::Ampere::LowerToMaxwell(input);
        REQUIRE(lowered);
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        EmptyEnvironment env;
        Shader::Degradations degradations;
        Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
        visitor.TEXS(lowered.instructions.front());
        std::vector<u32> extracted;
        std::vector<u32> writes;
        for (const auto& inst : block.Instructions()) {
            if (inst.GetOpcode() == IR::Opcode::CompositeExtractF32x4) extracted.push_back(inst.Arg(1).U32());
            if (inst.GetOpcode() == IR::Opcode::SetRegister) writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
        }
        std::vector<u32> expected;
        for (u32 component = 0; component < 4; ++component) if (mask & (1U << component)) expected.push_back(component);
        REQUIRE(extracted == expected);
        REQUIRE(writes.size() == expected.size());
        for (u32 i = 0; i < writes.size(); ++i) REQUIRE(writes[i] == (i < 2 ? i : i + 4));
    }
}


TEST_CASE("Native half packing and arithmetic preserve lane order numerically", "[native-shader]") {
    const std::array<Native, 15> input{{
        {{0x0102723e, 0x00000000, 0x000000ff, 0}}, // PACK_AB R2, R1, R0
        {{0x02027232, 0x00000002, 0x00000000, 0}}, // HMUL2 R2, R2, R2
        {{0xff037230, 0x20000002, 0x00004100, 0}}, // extract low half to F32 R3
        {{0xff047230, 0x30000002, 0x00004100, 0}}, // extract high half to F32 R4
        {{0xff05723e, 0x00000000, 0x00004002, 0}}, // MERGE_C R5, R0, R2
        {{0x02067230, 0x20000002, 0x00000800, 0}}, // add two low halves: (2,2)
        {{0x02077231, 0x20000002, 0x00040802, 0}}, // fused 1*1+1: (2,2)
        {{0x02087240, 0x30000002, 0x03800800, 0}}, // min of low/high: (1,1)
        {{0x02097840, 0x3c003c00, 0x07800c00, 0}}, // max of high/one: (4,4)
        {{0x000a7308, 0x00000008, 0x00001200, 0}}, // reciprocal of half one
        {{0x020b7816, 0x00005410, 0x00000007, 0}}, // concatenate low halves
        {{0xff0c7230, 0xa0000008, 0x00004100, 0}}, // extract negated low half
        {{0x020d7230, 0x30000002, 0x00000f00, 0}}, // -abs(high) + high: (0,0)
        {{0x020e7431, 0x3c003c00, 0x00400802, 0}}, // (1,1) * (1,-4) + (1,1)
        VertexTransform.back(),
    }};
    auto code = input;
    const u32 selector = GENERATE(0x5410U, 0x5432U, 0x7610U, 0x7632U);
    code[10].words[1] = selector;
    if (selector == 0x7610 || selector == 0x7632) code[10].words[2] = 2;
    const auto lowered = Shader::Ampere::LowerToMaxwell(code);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (const u64 word : lowered.instructions) {
        using Shader::Maxwell::Opcode;
        switch (Shader::Maxwell::Decode(word)) {
        case Opcode::F2F_reg: visitor.F2F_reg(word); break;
        case Opcode::IADD_reg: visitor.IADD_reg(word); break;
        case Opcode::ISCADD_reg: visitor.ISCADD_reg(word); break;
        case Opcode::HMUL2_reg: visitor.HMUL2_reg(word); break;
        case Opcode::HADD2_reg: visitor.HADD2_reg(word); break;
        case Opcode::HFMA2_reg: visitor.HFMA2_reg(word); break;
        case Opcode::FMNMX_reg: visitor.FMNMX_reg(word); break;
        case Opcode::MUFU: visitor.MUFU(word); break;
        case Opcode::MOV32I: visitor.MOV32I(word); break;
        case Opcode::SHR_imm: visitor.SHR_imm(word); break;
        case Opcode::LOP32I: visitor.LOP32I(word); break;
        case Opcode::MOV_reg: visitor.MOV_reg(word); break;
        case Opcode::EXIT: break;
        default: FAIL("Unexpected canonical half instruction");
        }
    }
    // Independent values with exact binary16 representations exercise packing,
    // multiplication and extraction through the actual emitted IR data flow.
    const std::array<std::pair<u16, float>, 5> halves{{{u16{0x4200}, 3.0f}, {u16{0}, 0.0f}, {u16{0x3c00}, 1.0f}, {u16{0x4000}, 2.0f}, {u16{0x4400}, 4.0f}}};
    const auto from_half = [&](u16 bits) {
        for (const auto& [encoded, value] : halves) if (encoded == (bits & 0x7fff)) return (bits & 0x8000) ? -value : value;
        throw std::logic_error("unexpected half value");
    };
    const auto to_half = [&](float value) {
        for (const auto& [encoded, reference] : halves) if (std::abs(value) == reference) return static_cast<u16>(encoded | (std::signbit(value) ? 0x8000 : 0));
        throw std::logic_error("unexpected float value");
    };
    std::array<u32, IR::NUM_REGS> regs{};
    regs[0] = std::bit_cast<u32>(1.0f);
    regs[1] = std::bit_cast<u32>(2.0f);
    std::unordered_map<const IR::Inst*, u64> values;
    const auto get = [&](const IR::Value& value) -> u64 {
        if (!value.IsImmediate()) return values.at(value.Inst());
        if (value.Type() == IR::Type::U1) return value.U1();
        if (value.Type() == IR::Type::F32) return std::bit_cast<u32>(value.F32());
        if (value.Type() == IR::Type::U16 || value.Type() == IR::Type::F16) return value.U16();
        return value.U32();
    };
    for (const auto& inst : block.Instructions()) {
        const auto arg = [&](size_t i) { return get(inst.Arg(i)); };
        switch (inst.GetOpcode()) {
        case IR::Opcode::GetRegister: values[&inst] = regs[static_cast<u32>(inst.Arg(0).Reg())]; break;
        case IR::Opcode::SetRegister: regs[static_cast<u32>(inst.Arg(0).Reg())] = static_cast<u32>(arg(1)); break;
        case IR::Opcode::BitCastF32U32:
        case IR::Opcode::BitCastU32F32: values[&inst] = arg(0); break;
        case IR::Opcode::ConvertF16F32: values[&inst] = to_half(std::bit_cast<float>(static_cast<u32>(arg(0)))); break;
        case IR::Opcode::ConvertF32F16: values[&inst] = std::bit_cast<u32>(from_half(static_cast<u16>(arg(0)))); break;
        case IR::Opcode::CompositeConstructF16x2: values[&inst] = arg(0) | (arg(1) << 32); break;
        case IR::Opcode::CompositeExtractF16x2: values[&inst] = (arg(0) >> (arg(1) * 32)) & 0xffff; break;
        case IR::Opcode::PackFloat2x16: values[&inst] = (arg(0) & 0xffff) | ((arg(0) >> 32) << 16); break;
        case IR::Opcode::UnpackFloat2x16: values[&inst] = (arg(0) & 0xffff) | ((arg(0) >> 16) << 32); break;
        case IR::Opcode::FPMul16: values[&inst] = to_half(from_half(static_cast<u16>(arg(0))) * from_half(static_cast<u16>(arg(1)))); break;
        case IR::Opcode::FPAdd16: values[&inst] = to_half(from_half(static_cast<u16>(arg(0))) + from_half(static_cast<u16>(arg(1)))); break;
        case IR::Opcode::FPFma16: values[&inst] = to_half(std::fma(from_half(static_cast<u16>(arg(0))), from_half(static_cast<u16>(arg(1))), from_half(static_cast<u16>(arg(2))))); break;
        case IR::Opcode::FPNeg16: values[&inst] = arg(0) ^ 0x8000; break;
        case IR::Opcode::FPAbs16: values[&inst] = arg(0) & 0x7fff; break;
        case IR::Opcode::FPAdd32: values[&inst] = std::bit_cast<u32>(std::bit_cast<float>(static_cast<u32>(arg(0))) + std::bit_cast<float>(static_cast<u32>(arg(1)))); break;
        case IR::Opcode::FPMin32: values[&inst] = std::bit_cast<u32>(std::fmin(std::bit_cast<float>(static_cast<u32>(arg(0))), std::bit_cast<float>(static_cast<u32>(arg(1))))); break;
        case IR::Opcode::FPMax32: values[&inst] = std::bit_cast<u32>(std::fmax(std::bit_cast<float>(static_cast<u32>(arg(0))), std::bit_cast<float>(static_cast<u32>(arg(1))))); break;
        case IR::Opcode::FPRecip32: values[&inst] = std::bit_cast<u32>(1.0f / std::bit_cast<float>(static_cast<u32>(arg(0)))); break;
        case IR::Opcode::SelectF32: values[&inst] = arg(0) ? arg(1) : arg(2); break;
        case IR::Opcode::BitwiseAnd32: values[&inst] = arg(0) & arg(1); break;
        case IR::Opcode::BitwiseXor32: values[&inst] = arg(0) ^ arg(1); break;

        case IR::Opcode::ShiftRightLogical32: values[&inst] = static_cast<u32>(arg(0)) >> arg(1); break;
        case IR::Opcode::SLessThan: values[&inst] = static_cast<s32>(arg(0)) < static_cast<s32>(arg(1)); break;
        case IR::Opcode::ULessThan: values[&inst] = static_cast<u32>(arg(0)) < static_cast<u32>(arg(1)); break;
        case IR::Opcode::SelectU32: values[&inst] = arg(0) ? arg(1) : arg(2); break;
        case IR::Opcode::IAdd32: values[&inst] = static_cast<u32>(arg(0) + arg(1)); break;
        case IR::Opcode::ShiftLeftLogical32: values[&inst] = static_cast<u32>(arg(0) << arg(1)); break;
        default: FAIL("Unexpected IR operation in half arithmetic");
        }
    }
    REQUIRE(regs[2] == 0x44003c00);
    REQUIRE(regs[5] == 0x3c003c00);
    REQUIRE(regs[6] == 0x40004000U);
    REQUIRE(regs[7] == 0x40004000U);
    REQUIRE(regs[8] == 0x3c003c00U);
    REQUIRE(regs[9] == 0x44004400U);
    REQUIRE(regs[10] == 0x3c00U);
    REQUIRE(regs[11] == (selector == 0x7632 ? 0x44004400U : selector == 0x7610 ? 0x44003c00U : selector == 0x5432 ? 0x40004400U : 0x40003c00U));
    REQUIRE(std::bit_cast<float>(regs[12]) == -1.0f);
    REQUIRE(regs[13] == 0U);
    REQUIRE(regs[14] == 0xc2004000U);

    REQUIRE(std::bit_cast<float>(regs[3]) == 1.0f);
    REQUIRE(std::bit_cast<float>(regs[4]) == 4.0f);
}


TEST_CASE("Live shader overrides require the exact original instructions", "[native-shader]") {
    const auto program = Shader::Ampere::LowerToMaxwell(VertexTransform);
    REQUIRE(program);
    const auto bytes = Shader::Ampere::EncodeProgramOverride(VertexTransform, program);
    REQUIRE_FALSE(bytes.empty());
    REQUIRE(Shader::Ampere::ProgramOverrideSourceSize(bytes) == VertexTransform.size() * 16);
    REQUIRE(Shader::Ampere::ProgramOverrideSourceSize(std::span{bytes}.first(12)) == 0);
    auto invalid_source = bytes;
    invalid_source[8] ^= 1;
    REQUIRE(Shader::Ampere::ProgramOverrideSourceSize(invalid_source) == 0);
    const auto decoded = Shader::Ampere::DecodeProgramOverride(bytes, VertexTransform);
    REQUIRE(decoded);
    REQUIRE(decoded.instructions == program.instructions);
    REQUIRE(decoded.source_instruction_offsets == program.source_instruction_offsets);
    auto invalid_map = bytes;
    const u32 invalid_target = static_cast<u32>(program.instructions.size());
    std::memcpy(invalid_map.data() + invalid_map.size() - program.source_instruction_offsets.size() * 4,
                &invalid_target, sizeof(invalid_target));
    const auto invalid_mapping = Shader::Ampere::DecodeProgramOverride(invalid_map, VertexTransform);
    REQUIRE_FALSE(invalid_mapping);
    REQUIRE(invalid_mapping.instructions.empty());

    REQUIRE(decoded.source_size == program.source_size);
    REQUIRE(decoded.required_texture_buffer == program.required_texture_buffer);
    auto different = VertexTransform;
    different[0].words[1] ^= 4;
    REQUIRE(Shader::Ampere::NativeProgramKey(different) != Shader::Ampere::NativeProgramKey(VertexTransform));
    const auto mismatch = Shader::Ampere::DecodeProgramOverride(bytes, different);
    REQUIRE_FALSE(mismatch);
    REQUIRE(mismatch.instructions.empty());
    REQUIRE_FALSE(Shader::Ampere::DecodeProgramOverride(std::span{bytes}.first(12), VertexTransform));
    REQUIRE_FALSE(Shader::Ampere::DecodeProgramOverride(std::span{bytes}.first(bytes.size() - 1), VertexTransform));
    auto wrong_version = bytes;
    wrong_version[4] ^= 1;
    REQUIRE_FALSE(Shader::Ampere::DecodeProgramOverride(wrong_version, VertexTransform));
    auto wrong_binding = bytes;
    const u32 bank = 18;
    std::memcpy(wrong_binding.data() + 16, &bank, sizeof(bank));
    REQUIRE_FALSE(Shader::Ampere::DecodeProgramOverride(wrong_binding, VertexTransform));
}


TEST_CASE("Native integer shader forms preserve signed arithmetic and immediate values", "[native-shader]") {
    // Synthetic vertex program: output (id + arithmetic_shift(id, 1), 4.0).
    const std::array<Native, 7> input{{
        {{0xff007321, 0x0002fcff, 0x00000000, 0x000e2200}},
        {{0xff017819, 0x00000001, 0x00011400, 0x000fe400}},
        {{0x00007824, 0x00000001, 0x078e0201, 0x000fe200}},
        {{0x00007245, 0x00000000, 0x00201400, 0x000fc600}},
        {{0xff017424, 0x40800000, 0x078e00ff, 0x000fe200}},
        {{0xff007322, 0x00007000, 0x000004ff, 0x000fe200}},
        VertexTransform.back(),
    }};
    auto program = input;
    const u32 mode = GENERATE(0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U);
    if (mode == 7) program[2] = Native{{0x00007217, 1, 0x03800200, 0}};
    if (mode == 8) program[2] = Native{{0x00007217, 1, 0x07800200, 0}};
    if (mode == 5) program[2] = Native{{0x00007210, 0x00000001, 0x07ffe1ff, 0}};
    if (mode == 6) program[2] = Native{{0x00007817, 0x0000003f, 0x07800200, 0}};
    if (mode == 4) program[2] = Native{{0x00007817, 0x0000003f, 0x03800200, 0}};
    if (mode == 1) program[2] = Native{{0x00007210, 0x00000001, 0x07ffe0ff, 0x000fe200}};
    if (mode == 3) program[2] = Native{{0x00007210, 0x80000001, 0x07ffe0ff, 0x000fe200}};
    if (mode == 2) program[1] = Native{{0x00017819, 0x00000001, 0x000006ff, 0x000fe200}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(program);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (const u64 word : lowered.instructions) {
        using Shader::Maxwell::Opcode;
        switch (Shader::Maxwell::Decode(word)) {
        case Opcode::ALD: visitor.ALD(word); break;
        case Opcode::AST: visitor.AST(word); break;
        case Opcode::MOV32I: visitor.MOV32I(word); break;
        case Opcode::SHR_imm: visitor.SHR_imm(word); break;
        case Opcode::SHL_imm: visitor.SHL_imm(word); break;
        case Opcode::IMNMX_reg: visitor.IMNMX_reg(word); break;
        case Opcode::IMNMX_imm: visitor.IMNMX_imm(word); break;
        case Opcode::IADD_reg: visitor.IADD_reg(word); break;
        case Opcode::I2F_reg: visitor.I2F_reg(word); break;
        case Opcode::EXIT: break;
        default: FAIL("Unexpected lowered integer shader instruction");
        }
    }
    for (const s32 id : {0, 1, 2, -1, -3, 12345}) {
        REQUIRE(EvaluateVertex(block, {}, {}, id) ==
                std::array<float, 2>{static_cast<float>(mode == 2 ? id * 3 : mode == 3 ? id - (id >> 1) : mode == 4 ? std::min<s32>(id, 63) : mode == 5 ? -id + (id >> 1) : mode == 6 ? std::max<s32>(id, 63) : mode == 7 ? std::min<s32>(id, id >> 1) : mode == 8 ? std::max<s32>(id, id >> 1) : id + (id >> 1)), 4.0f});
    }
}


TEST_CASE("Native single-channel texel fetch writes only its selected result", "[native-shader]") {
    std::array<Native, 2> input{{
        {{0x04017b66, 0x30800805, 0x049e01ff, 0x001fc200}},
        VertexTransform.back(),
    }};
    const u32 component = GENERATE(0U, 1U, 2U, 3U);
    input[0].words[2] = (input[0].words[2] & ~0xf00U) | (1U << (8 + component));
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == 2);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.TLDS(lowered.instructions.front());
    std::vector<u32> writes;
    u32 fetches = 0;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::SetRegister)
            writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
        if (inst.GetOpcode() == IR::Opcode::BoundImageFetch) {
            ++fetches;
            REQUIRE(inst.Arg(0).U32() == 0x20);
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(coords->GetOpcode() == IR::Opcode::CompositeConstructU32x2);
            REQUIRE(coords->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{4});
            REQUIRE(coords->Arg(1).Inst()->Arg(0).Reg() == IR::Reg{5});
        }
        if (inst.GetOpcode() == IR::Opcode::CompositeExtractF32x4)
            REQUIRE(inst.Arg(1).U32() == component);
    }
    REQUIRE(fetches == 1);
    REQUIRE(writes == std::vector<u32>{1});
}


TEST_CASE("Native ALU constants preserve high buffer slots and byte offsets", "[native-shader]") {
    const u32 bank = GENERATE(18U, 24U, 31U);
    const u32 offset = GENERATE(0U, 4U, 0xfffcU);
    std::array<Native, 2> input{{
        {{0x0d117a20, (bank << 22) | (offset << 6), 0x00410000, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (const u64 word : lowered.instructions) {
        using Shader::Maxwell::Opcode;
        switch (Shader::Maxwell::Decode(word)) {
        case Opcode::MOV_cbuf: visitor.MOV_cbuf(word); break;
        case Opcode::FMUL_reg: visitor.FMUL_reg(word); break;
        case Opcode::EXIT: break;
        default: FAIL("Unexpected high-slot constant instruction");
        }
    }
    u32 loads{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::GetCbufU32) {
            REQUIRE(inst.Arg(0).U32() == bank);
            REQUIRE(inst.Arg(1).U32() == offset);
            ++loads;
        }
    }
    REQUIRE(loads == 1);
    input[0].words[1] |= 1U << 6;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}


TEST_CASE("Native IMAD move loads the actual constant-buffer value", "[native-shader]") {
    const std::array<Native, 3> input{{
        {{0xff007624, 0x00c00100, 0x078e00ff, 0x000fe200}},
        {{0xff007322, 0x00007000, 0x000000ff, 0x000fe200}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    REQUIRE(Shader::Maxwell::Decode(lowered.instructions.front()) == Shader::Maxwell::Opcode::MOV_cbuf);
    visitor.MOV_cbuf(lowered.instructions[0]);
    visitor.AST(lowered.instructions[1]);
    REQUIRE(EvaluateVertex(block, {}, {13, -2.5f, 99, 7}) == std::array<float, 2>{-2.5f, 0.0f});
    auto unsupported = input;
    unsupported[0].words[1] |= 1U << 30;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(unsupported));
}


TEST_CASE("Depth-stencil descriptors ignore the unused blue and alpha component types", "[native-gpu]") {
    using Tegra::Texture::ComponentType;
    using Tegra::Texture::TextureFormat;
    using VideoCore::Surface::PixelFormat;
    for (const auto unused : {ComponentType::UNORM, ComponentType::UINT}) {
        REQUIRE(VideoCommon::PixelFormatFromTextureInfo(TextureFormat::S8Z24,
            ComponentType::UNORM, ComponentType::UINT, unused, unused, false, VideoCommon::FormatLookupOrigin::Image) ==
            PixelFormat::D24_UNORM_S8_UINT);
    }
}

TEST_CASE("Texture descriptors with format 0 are counted by who read them, and logged with a limit",
          "[native-gpu][texture-format-origin]") {
    // S15.58 item 5: four soft asserts a round, with no origin; now a count per origin (image, view, shader).
    using VideoCommon::FormatLookupOrigin;
    VideoCommon::FormatOriginTotals totals{};
    for (u64 total = 1; total <= 8; ++total) {
        const auto note = VideoCommon::NoteNullTextureFormat(totals, FormatLookupOrigin::Shader);
        REQUIRE(note.total == total);
        REQUIRE(note.log);
    }
    REQUIRE_FALSE(VideoCommon::NoteNullTextureFormat(totals, FormatLookupOrigin::Shader).log); // 9
    for (u64 total = 10; total < 16; ++total) {
        REQUIRE_FALSE(VideoCommon::NoteNullTextureFormat(totals, FormatLookupOrigin::Shader).log);
    }
    REQUIRE(VideoCommon::NoteNullTextureFormat(totals, FormatLookupOrigin::Shader).log); // 16
    REQUIRE(VideoCommon::NoteNullTextureFormat(totals, FormatLookupOrigin::Image).total == 1);
    REQUIRE(totals[static_cast<size_t>(FormatLookupOrigin::View)] == 0);
    REQUIRE(VideoCommon::Name(FormatLookupOrigin::Shader) == "shader translation");
}


TEST_CASE("Native floating min/max clamps actual shader input", "[native-shader]") {
    const std::array<Native, 5> input{{
        {{0xff007321, 0x000080ff, 0x00000000, 0x000e2200}},
        {{0x00007a09, 0x00c00000, 0x07810000, 0x000fe400}},
        {{0x00007a09, 0x00c00100, 0x03810000, 0x000fe400}},
        {{0xff007322, 0x00007000, 0x000000ff, 0x000fe200}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (const auto word : lowered.instructions) {
        using Shader::Maxwell::Opcode;
        switch (Shader::Maxwell::Decode(word)) {
        case Opcode::ALD: visitor.ALD(word); break;
        case Opcode::AST: visitor.AST(word); break;
        case Opcode::MOV_cbuf: visitor.MOV_cbuf(word); break;
        case Opcode::FMNMX_reg: visitor.FMNMX_reg(word); break;
        case Opcode::EXIT: break;
        default: FAIL("Unexpected native min/max lowering");
        }
    }
    for (const float value : {-20.0f, -1.0f, 0.25f, 2.0f, 100.0f})
        REQUIRE(EvaluateVertex(block, {value, 0}, {-1, 2, 0, 0}) ==
                std::array<float, 2>{std::clamp(value, -1.0f, 2.0f), 0});
}


TEST_CASE("Native boolean float comparison preserves register moves and absolute inputs", "[native-shader]") {
    const std::array<Native, 5> input{{
        {{0xff007321, 0x000080ff, 0x00000000, 0}},
        {{0xff017224, 0x000000ff, 0x078e0000, 0}},
        {{0x01007a0a, 0x00c00000, 0x03811200, 0}},
        {{0xff007322, 0x00007000, 0x000000ff, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (const auto word : lowered.instructions) {
        using Shader::Maxwell::Opcode;
        switch (Shader::Maxwell::Decode(word)) {
        case Opcode::ALD: visitor.ALD(word); break;
        case Opcode::AST: visitor.AST(word); break;
        case Opcode::MOV_reg: visitor.MOV_reg(word); break;
        case Opcode::MOV_cbuf: visitor.MOV_cbuf(word); break;
        case Opcode::LOP32I: visitor.LOP32I(word); break;
        case Opcode::FSET_reg: visitor.FSET_reg(word); break;
        case Opcode::EXIT: break;
        default: FAIL("Unexpected native boolean float comparison lowering");
        }
    }
    for (const float value : {-3.0f, -1.0f, 0.0f, 2.0f, 4.0f})
        REQUIRE(EvaluateVertex(block, {value, 0}, {2, 0, 0, 0}) ==
                std::array<float, 2>{std::abs(value) < 2.0f ? 1.0f : 0.0f, 0});
}


TEST_CASE("Native unsigned conversion saturates, clears NaNs, and extracts the low byte", "[native-shader]") {
    std::array<Native, 5> input{{
        {{0xff007321, 0x000080ff, 0x00000000, 0}},
        {{0x00017305, 0x00000000, 0x0021f000, 0}},
        {{0x00007306, 0x00000001, 0x00001000, 0}},
        {{0xff007322, 0x00007000, 0x000000ff, 0}},
        VertexTransform.back(),
    }};
    const bool constant_source = GENERATE(false, true);
    if (constant_source) input[1] = Native{{0x00017b05, 0x00c00000, 0x0021f000, 0}};
    const u32 conversion_mode = GENERATE(0U, 1U, 2U);
    const bool short_round = conversion_mode == 1;
    if (conversion_mode == 2) input[1].words[2] = 0x00207000;
    if (short_round) input[1].words[2] = 0x00212800;
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (const auto word : lowered.instructions) {
        using Shader::Maxwell::Opcode;
        switch (Shader::Maxwell::Decode(word)) {
        case Opcode::ALD: visitor.ALD(word); break;
        case Opcode::AST: visitor.AST(word); break;
        case Opcode::MOV_cbuf: visitor.MOV_cbuf(word); break;
        case Opcode::MOV32I: visitor.MOV32I(word); break;
        case Opcode::FSET_reg: visitor.FSET_reg(word); break;
        case Opcode::FMNMX_reg: visitor.FMNMX_reg(word); break;
        case Opcode::LOP_reg: visitor.LOP_reg(word); break;
        case Opcode::F2I_reg: visitor.F2I_reg(word); break;
        case Opcode::I2F_reg: visitor.I2F_reg(word); break;
        case Opcode::EXIT: break;
        default: FAIL("Unexpected unsigned conversion lowering");
        }
    }
    const std::array<std::pair<float, float>, 9> cases{{
        {std::numeric_limits<float>::quiet_NaN(), 0.0f},
        {-std::numeric_limits<float>::infinity(), 0.0f}, {-3.0f, 0.0f}, {1.9f, 1.0f},
        {300.75f, 44.0f}, {65535.0f, 255.0f}, {4294967040.0f, 0.0f},
        {4294967296.0f, 255.0f}, {std::numeric_limits<float>::infinity(), 255.0f},
    }};
    for (const auto& [value, expected] : cases) {
        const float rounded = std::isnan(value) ? 0.0f : static_cast<float>(static_cast<u32>(
            std::clamp(std::nearbyint(static_cast<double>(value)), 0.0, 65535.0)) & 255);
        REQUIRE(EvaluateVertex(block, {value, 0}, {value, 0, 0, 0}) == std::array<float, 2>{short_round ? rounded : expected, 0});
    }
}


TEST_CASE("Native depth-comparison sample preserves XY coordinates and reference depth", "[native-shader]") {
    const std::array<Native, 2> input{{
        {{0x04017b60, 0x30800806, 0x041e41ff, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.TEXS(lowered.instructions.front());
    u32 samples = 0;
    std::vector<u32> writes;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::SetRegister)
            writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
        if (inst.GetOpcode() == IR::Opcode::BoundImageSampleDrefImplicitLod) {
            ++samples;
            REQUIRE(inst.Arg(0).U32() == 0x20);
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(coords->GetOpcode() == IR::Opcode::CompositeConstructF32x2);
            for (u32 i = 0; i < 2; ++i)
                REQUIRE(coords->Arg(i).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{4 + i});
            REQUIRE(inst.Arg(2).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{6});
            REQUIRE(inst.Flags<IR::TextureInstInfo>().is_depth == 1);
        }
    }
    REQUIRE(samples == 1);
    REQUIRE(writes == std::vector<u32>{1});
}


TEST_CASE("Native array texel fetch preserves layer and separates XY registers", "[native-shader]") {
    std::array<Native, 2> input{{
        {{0x06007b66, 0xb0800809, 0x009e0f02, 0}},
        VertexTransform.back(),
    }};
    const bool sparse = GENERATE(false, true);
    if (sparse) input[0].words[2] = 0x009e0b23;
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.MOV_reg(lowered.instructions[0]);
    visitor.MOV_reg(lowered.instructions[1]);
    visitor.TLDS(lowered.instructions[2]);
    u32 fetches = 0;
    std::vector<u32> writes, components;
    std::vector<std::pair<u32, u32>> copies;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::SetRegister && static_cast<u32>(inst.Arg(0).Reg()) < 250)
            writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
        if (inst.GetOpcode() == IR::Opcode::CompositeExtractF32x4)
            components.push_back(inst.Arg(1).U32());
        if (inst.GetOpcode() == IR::Opcode::SetRegister &&
            static_cast<u32>(inst.Arg(0).Reg()) >= 250) {
            REQUIRE(inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister);
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()),
                                static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
        }
        if (inst.GetOpcode() == IR::Opcode::BoundImageFetch) {
            ++fetches;
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type == Shader::TextureType::ColorArray2D);
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(coords->GetOpcode() == IR::Opcode::CompositeConstructU32x3);
            REQUIRE(coords->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{250});
            REQUIRE(coords->Arg(1).Inst()->Arg(0).Reg() == IR::Reg{251});
            const auto* layer = coords->Arg(2).Inst();
            REQUIRE(layer->GetOpcode() == IR::Opcode::BitFieldUExtract);
            REQUIRE(layer->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{6});
            REQUIRE(layer->Arg(1).U32() == 0);
            REQUIRE(layer->Arg(2).U32() == 16);
        }
    }
    REQUIRE(fetches == 1);
    REQUIRE(writes == (sparse ? std::vector<u32>{0, 1, 35} : std::vector<u32>{0, 1, 2, 3}));
    REQUIRE(components == (sparse ? std::vector<u32>{0, 1, 3} : std::vector<u32>{0, 1, 2, 3}));
    REQUIRE(copies == std::vector<std::pair<u32, u32>>{{250, 7}, {251, 9}});
}


TEST_CASE("Native bitwise LUT forms preserve source bits without changing predicates", "[native-shader]") {
    std::array<Native, 5> input{{
        {{0x00007a02, 0x00c00000, 0x00000f00, 0}},
        {{0x00027a02, 0x00c00200, 0x00000f00, 0}},
        {{0x00007812, 0x80000000, 0x078ef802, 0}},
        {{0xff007322, 0x00007000, 0x000000ff, 0}},
        VertexTransform.back(),
    }};
    const u32 mode = GENERATE(0U, 1U, 2U, 3U);
    if (mode == 3) input[2] = Native{{0x00007812, 0x80000000, 0x078efe02, 0}};
    if (mode == 2) input[2] = Native{{0x00007812, 0x80000000, 0x078ee202, 0}};
    if (mode == 1) input[2] = Native{{0x00007212, 0x00000002, 0x078efcff, 0}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (const auto word : lowered.instructions) {
        using Shader::Maxwell::Opcode;
        switch (Shader::Maxwell::Decode(word)) {
        case Opcode::AST: visitor.AST(word); break;
        case Opcode::MOV_cbuf: visitor.MOV_cbuf(word); break;
        case Opcode::MOV32I: visitor.MOV32I(word); break;
        case Opcode::LOP_reg: visitor.LOP_reg(word); break;
        case Opcode::EXIT: break;
        default: FAIL("Unexpected native bitwise LUT lowering");
        }
    }
    for (const auto& inst : block.Instructions()) REQUIRE(inst.GetOpcode() != IR::Opcode::SetPred);
    for (const float a : {-1.0f, 1.0f}) for (const float c : {-2.0f, 2.0f}) {
        const u32 c_bits = std::bit_cast<u32>(c);
        const u32 a_bits = std::bit_cast<u32>(a);
        const u32 expected = mode == 3 ? a_bits | c_bits | 0x80000000U : mode == 2 ? (a_bits & 0x80000000U) | (c_bits & 0x7fffffffU) :
            a_bits | (mode == 1 ? c_bits : c_bits & 0x80000000U);
        REQUIRE(EvaluateVertex(block, {}, {a, 0, c, 0}) ==
                std::array<float, 2>{std::bit_cast<float>(expected), 0});
    }
}


TEST_CASE("Native texture gathers preserve coordinates component and split result pairs", "[native-shader]") {
    const u32 binding = GENERATE(0U, 5U, 17U);
    const u32 component = GENERATE(0U, 1U, 2U, 3U);
    const std::array<Native, 2> input{{
        {{0x04047b63, 0x30000703U | (binding << 22), 0x041e0f06U | (component << 23), 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == binding);
    REQUIRE(Shader::Maxwell::Decode(lowered.instructions.front()) == Shader::Maxwell::Opcode::TLD4S);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.TLD4S(lowered.instructions.front());
    u32 gathers{};
    std::vector<u32> writes, channels;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageGather) {
            ++gathers;
            REQUIRE(inst.Arg(0).U32() == 28);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color2D);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().gather_component.Value() == component);
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(coords->Arg(0).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{4});
            REQUIRE(coords->Arg(1).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{3});
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
        if (inst.GetOpcode() == IR::Opcode::CompositeExtractF32x4) channels.push_back(inst.Arg(1).U32());
    }
    REQUIRE(gathers == 1);
    REQUIRE(writes == std::vector<u32>{4, 5, 6, 7});
    REQUIRE(channels == std::vector<u32>{0, 1, 2, 3});
    auto invalid = input;
    // A dimension the gather does not take (bit 62 makes the 2D field 61-63 another one), refused by the form itself;
    // bit 80, which this case set before, is now refused earlier as a bit the Tld4 row does not know (S16.9 M14).
    invalid[0].words[1] |= 1U << 30;
    const auto refused = Shader::Ampere::LowerToMaxwell(invalid);
    REQUIRE_FALSE(refused);
    REQUIRE(refused.error == "native texture gather mode");
}


TEST_CASE("Native array image stores retain a descriptor bank distinct from texture gathers", "[native-shader]") {
    const std::array<Native, 3> input{{
        {{0x04047b63, 0x31400003, 0x041e0f06, 0}},
        {{0x00007b9b, 0x8080480c, 0x00100f00, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == 5);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.TLD4S(lowered.instructions[0]);
    REQUIRE(Shader::Maxwell::Decode(lowered.instructions[1]) == Shader::Maxwell::Opcode::MOV_cbuf);
    visitor.MOV_cbuf(lowered.instructions[1]);
    visitor.SUST(lowered.instructions[2]);
    u32 descriptors{}, stores{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::GetCbufU32) {
            ++descriptors;
            REQUIRE(inst.Arg(0).U32() == 2);
            REQUIRE(inst.Arg(1).U32() == 0x120);
        }
        if (inst.GetOpcode() == IR::Opcode::BindlessImageWrite) {
            ++stores;
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorArray2D);
            REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{250});
            REQUIRE(inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::CompositeConstructU32x3);
            const auto* color = inst.Arg(2).Inst();
            for (u32 i = 0; i < 4; ++i) REQUIRE(color->Arg(i).Inst()->Arg(0).Reg() == IR::Reg{12 + i});
        }
    }
    REQUIRE(descriptors == 1);
    REQUIRE(stores == 1);
}


TEST_CASE("Native one-dimensional texel fetch preserves its integer coordinate", "[native-shader]") {
    const std::array<Native, 2> input{{
        {{0x04017b66, 0x108008ff, 0x009e01ff, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.TLDS(lowered.instructions.front());
    u32 fetches = 0;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageFetch) {
            ++fetches;
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type == Shader::TextureType::Color1D);
            REQUIRE(inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister);
            REQUIRE(inst.Arg(1).Inst()->Arg(0).Reg() == IR::Reg{4});
        }
    }
    REQUIRE(fetches == 1);
}


TEST_CASE("Native scalar attribute stores accept the zero register without wrapping", "[native-shader]") {
    const std::array<Native, 2> input{{
        {{0xff007322, 0x000070ff, 0x000000ff, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.AST(lowered.instructions.front());
    u32 stores = 0;
    for (const auto& instruction : block.Instructions()) {
        if (instruction.GetOpcode() != IR::Opcode::SetAttribute) continue;
        ++stores;
        REQUIRE(instruction.Arg(0).Attribute() == IR::Attribute::PositionX);
    }
    REQUIRE(stores == 1);
    REQUIRE(EvaluateVertex(block, {8.0f, 9.0f}, {}) == std::array<float, 2>{0.0f, 0.0f});
    // Bits 74-75 select 2 or 4 components. Maxwell would increment the source register of a vector store and wrap RZ,
    // so the lowering ([merge-ast-rz]) emits one scalar RZ store per component. Each must reach its own attribute with
    // the value zero, in order; a single store would silently drop the other components.
    for (const u32 components : {2U, 4U}) {
        auto wide = input;
        wide[0].words[2] |= (components - 1) << 10;
        const auto wide_lowered = Shader::Ampere::LowerToMaxwell(wide);
        REQUIRE(wide_lowered);
        Shader::ObjectPool<IR::Inst> wide_pool;
        IR::Block wide_block{wide_pool};
        Shader::Degradations wide_visitor_degradations;
        Shader::Maxwell::TranslatorVisitor wide_visitor{env, wide_block, wide_visitor_degradations};
        u32 translated = 0;
        for (const u64 word : wide_lowered.instructions) {
            if (Shader::Maxwell::Decode(word) != Shader::Maxwell::Opcode::AST) continue;
            wide_visitor.AST(word);
            ++translated;
        }
        REQUIRE(translated == components);
        u32 component = 0;
        for (const auto& instruction : wide_block.Instructions()) {
            if (instruction.GetOpcode() != IR::Opcode::SetAttribute) continue;
            REQUIRE(instruction.Arg(0).Attribute() == static_cast<IR::Attribute>(static_cast<u32>(IR::Attribute::PositionX) + component));
            // The stored value is the zero register: an unchanged read of RZ, never a neighbouring register.
            const IR::Value stored = instruction.Arg(1);
            REQUIRE(!stored.IsImmediate());
            const IR::Inst* source = stored.InstRecursive();
            INFO("opcode " << IR::NameOf(source->GetOpcode()));
            if (source->GetOpcode() == IR::Opcode::BitCastF32U32) source = source->Arg(0).InstRecursive();
            REQUIRE(source->GetOpcode() == IR::Opcode::GetRegister);
            REQUIRE(source->Arg(0).Reg() == IR::Reg::RZ);
            ++component;
        }
        REQUIRE(component == components);
    }
    // Indexed/patch access (bits 76-79) stays rejected.
    auto broken = input;
    broken[0].words[2] |= 1U << 12;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(broken));
}


TEST_CASE("Native call and return preserve values through the actual shader frontend", "[native-shader]") {
    std::array<Native, 9> input{{
        {{0x00007802, 0x40000000, 0x00000f00, 0}}, // argument 2.0
        {{0x00377802, 0x00000030, 0x00000f00, 0}}, // native return PC
        {{0x00007944, 0x00000020, 0x03c00000, 0}}, // call offset0x50
        {{0xff007322, 0x00007003, 0x000000ff, 0}},
        VertexTransform.back(),
        {{0x00037421, 0x40400000, 0x00010000, 0}}, // callee: add 3.0
        {{0x00087202, 0x00000037, 0x00000f00, 0}},
        {{0x00097802, 0x00000000, 0x00000f00, 0}},
        {{0x08007950, 0xffffff70, 0x03c3ffff, 0}},
    }};
    const bool alternate_link = GENERATE(false, true);
    if (alternate_link) {
        input[1].words[0] = 0x00397802;
        input[6] = Native{{0x00007202, 0x00000039, 0x00000f00, 0}};
        input[7].words[0] = 0x00017802;
        input[8].words[0] = 0x00007950;
    }
    const bool inplace = GENERATE(false, true);
    if (inplace) {
        const u32 link = alternate_link ? 10U : 8U;
        input[1].words[0] = 0x7802U | (link << 16);
        input[6] = Native{{0x7947, 0, 0x03800000, 0}};
        input[7].words[0] = 0x7802U | ((link + 1) << 16);
        input[8].words[0] = 0x7950U | (link << 24);
    }
    const bool synchronize = GENERATE(false, true);
    std::vector<Native> program_input(input.begin(), input.end());
    if (synchronize) {
        program_input.insert(program_input.begin(), Native{{0x27945, 64, 0x03800000, 0}});
        program_input.insert(program_input.begin() + 4, Native{{0x27941, 0, 0x03800000, 0}});
        program_input.insert(program_input.begin() + 5, Native{{0x7948, 0xffffffff, 0x03800000, 0}});
        program_input[2].words[1] = 64;
        program_input[3].words[1] = 64;
        program_input.back().words[1] = 0xffffff40;
    }
    const auto lowered = Shader::Ampere::LowerToMaxwell(program_input);
    REQUIRE(lowered);
    REQUIRE(lowered.source_size == program_input.size() * 16);
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(std::span{input}.first(5)));
    auto broken = input;
    broken[1].words[1] += 16;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(broken));
    broken = input;
    broken.back().words[1] += 16;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(broken));
    if (inplace) {
        auto corrupt = input;
        corrupt[5].words[0] = (corrupt[5].words[0] & ~0xff0000U) | (input[1].words[0] & 0xff0000U);
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(corrupt));
        corrupt = input;
        corrupt[6].words[1] = 16;
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(corrupt));
    }
    std::vector<u64> code(0x50 / 8);
    for (const auto word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class CallEnvironment final : public EmptyEnvironment {
    public:
        explicit CallEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::ObjectPool<IR::Inst> inst_pool;
    Shader::ObjectPool<IR::Block> block_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    REQUIRE(cfg.Functions().size() == 2);
    Shader::HostTranslateInfo host;
    const auto program = Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, host);
    u32 stores = 0;
    for (const auto* block : program.blocks) {
        for (const auto& inst : block->Instructions()) {
            if (inst.GetOpcode() != IR::Opcode::SetAttribute) continue;
            ++stores;
            REQUIRE(inst.Arg(1).IsImmediate());
            REQUIRE(inst.Arg(1).F32() == 5.0f);
        }
    }
    REQUIRE(stores == 1);
}


TEST_CASE("Native barrier cancellation exits the inner scope without revisiting it", "[native-shader]") {
    std::array<Native, 10> input{{
        {{0x7945, 128, 0x03800000, 0}},
        {{0x17945, 80, 0x03800000, 0}},
        {{0x18942, 0, 0x03800000, 0}},
        {{0xff028424, 1, 0x078e00ff, 0}},
        {{0x8947, 48, 0x03800000, 0}},
        {{0x27802, 2, 0xf00, 0}},
        {{0x17941, 0, 0x03800000, 0}},
        {{0x27802, 3, 0xf00, 0}},
        {{0x7941, 0, 0x03800000, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    auto broken = input;
    broken[3].words[0] ^= 0x8000;
    RequireTokenRefusal(broken);
    broken = input;
    broken[4].words[1] = 32;
    RequireTokenRefusal(broken);
    broken = input;
    broken[2].words[0] = 0x8942;
    RequireTokenRefusal(broken);
    std::vector<u64> code(0x50 / 8);
    for (const auto word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class BarrierEnvironment final : public EmptyEnvironment {
    public:
        explicit BarrierEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    INFO(cfg.Dot());
    const u32 offset = lowered.source_instruction_offsets[7];
    const Shader::Maxwell::Location continuation{0x50 + offset * 8 + ((offset + 1) / 3) * 8};
    for (bool predicate : {false, true}) {
        const auto* block = &*cfg.Functions().front().blocks.begin();
        bool visited_continuation = false, exited = false;
        std::string trace;
        for (u32 step = 0; step < 64 && block; ++step) {
            trace += std::to_string(block->begin.Offset()) + ":" + std::to_string(block->end.Offset()) + " ";
            visited_continuation |= !block->begin.IsVirtual() && block->Contains(continuation);
            if (block->end_class == Shader::Maxwell::Flow::EndClass::Exit) { exited = true; break; }
            const auto [pred, inverted] = block->cond.GetPred();
            REQUIRE(block->cond.GetFlowTest() == IR::FlowTest::T);
            REQUIRE((pred == IR::Pred::P0 || pred == IR::Pred::PT));
            const bool taken = (pred == IR::Pred::PT || predicate) != inverted;
            block = taken ? block->branch_true : block->branch_false;
        }
        REQUIRE(exited);
        INFO("path=" << trace << " marker=" << continuation.Offset());
        REQUIRE(visited_continuation == predicate);
    }
}


TEST_CASE("Native cancellation of two nested barriers preserves the outer join", "[native-shader]") {
    const std::array<Native, 15> input{{
        {{0x27945, 208, 0x03800000, 0}},
        {{0x7945, 160, 0x03800000, 0}},
        {{0x17945, 96, 0x03800000, 0}},
        {{0x18942, 0, 0x03800000, 0}},
        {{0x8942, 0, 0x03800000, 0}},
        {{0x8947, 96, 0x03800000, 0}},
        {{0x27802, 2, 0xf00, 0}},
        {{0x7918, 0, 0, 0}},
        {{0x17941, 0, 0x03800000, 0}},
        {{0x27802, 3, 0xf00, 0}},
        {{0x7918, 0, 0, 0}},
        {{0x7941, 0, 0x03800000, 0}},
        {{0x37802, 4, 0xf00, 0}},
        {{0x27941, 0, 0x03800000, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    auto invalid = input;
    invalid[4].words[0] ^= 0x8000;
    RequireTokenRefusal(invalid);
    invalid = input;
    invalid[5].words[1] = 16;
    RequireTokenRefusal(invalid);
    std::vector<u64> code(0x50 / 8);
    for (const auto word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class NestedBarrierEnvironment final : public EmptyEnvironment {
    public:
        explicit NestedBarrierEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    INFO(cfg.Dot());
    const auto location = [&](u32 index) {
        const u32 offset = lowered.source_instruction_offsets[index];
        return Shader::Maxwell::Location{0x50 + offset * 8 + ((offset + 1) / 3) * 8};
    };
    for (bool predicate : {false, true}) {
        const auto* block = &*cfg.Functions().front().blocks.begin();
        bool continued{}, cleaned{}, exited{};
        for (u32 step = 0; step < 64 && block; ++step) {
            continued |= !block->begin.IsVirtual() && block->Contains(location(9));
            cleaned |= !block->begin.IsVirtual() && block->Contains(location(12));
            if (block->end_class == Shader::Maxwell::Flow::EndClass::Exit) { exited = true; break; }
            const auto [pred, inverted] = block->cond.GetPred();
            REQUIRE(block->cond.GetFlowTest() == IR::FlowTest::T);
            REQUIRE((pred == IR::Pred::P0 || pred == IR::Pred::PT));
            block = ((pred == IR::Pred::PT || predicate) != inverted) ? block->branch_true : block->branch_false;
        }
        REQUIRE(exited);
        REQUIRE(cleaned);
        REQUIRE(continued == predicate);
    }
}


TEST_CASE("Native conditional cancellation leaves the inner scope through exclusive cleanup", "[native-shader]") {
    // Donkey Kong Bananza's compute pattern: @P0 BREAK P1, B1 and @P0 BRA P1 to two moves that
    // run into the outer BSYNC; the fall-through path branches over them.
    const std::array<Native, 12> input{{
        {{0x7945, 160, 0x03800000, 0}},  // 0x00 BSSY B0, join after 0xa0
        {{0x17945, 64, 0x03800000, 0}},  // 0x10 BSSY B1, join after 0x50
        {{0x10942, 0, 0x00800000, 0}},   // 0x20 @P0 BREAK P1, B1
        {{0x0947, 64, 0x00800000, 0}},   // 0x30 @P0 BRA P1, 0x80
        {{0x27802, 2, 0xf00, 0}},        // 0x40 MOV R2, 2
        {{0x17941, 0, 0x03800000, 0}},   // 0x50 BSYNC B1
        {{0x27802, 3, 0xf00, 0}},        // 0x60 MOV R2, 3
        {{0x7947, 32, 0x03800000, 0}},   // 0x70 BRA 0xa0
        {{0x37802, 4, 0xf00, 0}},        // 0x80 MOV R3, 4 (cleanup)
        {{0x47802, 5, 0xf00, 0}},        // 0x90 MOV R4, 5 (cleanup)
        {{0x7941, 0, 0x03800000, 0}},    // 0xa0 BSYNC B0
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    INFO("offset=" << lowered.error_offset << " error=" << lowered.error);
    REQUIRE(lowered);
    auto invalid = input;
    invalid[3].words[2] = 0x03800000; // the branch drops the second condition
    RequireTokenRefusal(invalid);
    invalid = input;
    invalid[3].words[2] = 0x01000000; // the branch tests another predicate
    RequireTokenRefusal(invalid);
    invalid = input;
    invalid[8] = {{0x7947, 0, 0x03800000, 0}}; // control flow inside the cleanup
    RequireTokenRefusal(invalid);
    invalid = input;
    invalid[7].words[0] = 0x8947; // the normal path can fall into the cleanup
    RequireTokenRefusal(invalid);
    std::vector<u64> code(0x50 / 8);
    for (const auto word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class CleanupEnvironment final : public EmptyEnvironment {
    public:
        explicit CleanupEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    INFO(cfg.Dot());
    const auto location = [&](u32 index) {
        const u32 offset = lowered.source_instruction_offsets[index];
        return Shader::Maxwell::Location{0x50 + offset * 8 + ((offset + 1) / 3) * 8};
    };
    for (const bool p0 : {false, true}) for (const bool p1 : {false, true}) {
        const auto* block = &*cfg.Functions().front().blocks.begin();
        bool continued{}, cleaned{}, exited{};
        for (u32 step = 0; step < 64 && block; ++step) {
            continued |= !block->begin.IsVirtual() && block->Contains(location(6));
            cleaned |= !block->begin.IsVirtual() && block->Contains(location(8));
            if (block->end_class == Shader::Maxwell::Flow::EndClass::Exit) { exited = true; break; }
            const auto [pred, inverted] = block->cond.GetPred();
            REQUIRE(block->cond.GetFlowTest() == IR::FlowTest::T);
            REQUIRE((pred == IR::Pred::P0 || pred == IR::Pred::P1 || pred == IR::Pred::PT));
            const bool value = pred == IR::Pred::PT || (pred == IR::Pred::P0 ? p0 : p1);
            block = value != inverted ? block->branch_true : block->branch_false;
        }
        INFO("P0=" << p0 << " P1=" << p1);
        REQUIRE(exited);
        REQUIRE(cleaned == (p0 && p1));
        REQUIRE(continued == !(p0 && p1));
    }
}


TEST_CASE("Native inner cancellation reaches the parent join through exclusive code", "[native-shader]") {
    // Donkey Kong Bananza's loop break, with scopes left open around the parent: @P0 BREAK B2 and
    // @P0 BRA to moves that branch to the parent's BSYNC B1; the normal path branches over them.
    const std::array<Native, 13> input{{
        {{0x7945, 176, 0x03800000, 0}},  // 0x00 BSSY B0, join after 0xb0
        {{0x17945, 144, 0x03800000, 0}}, // 0x10 BSSY B1, join after 0xa0
        {{0x27945, 48, 0x03800000, 0}},  // 0x20 BSSY B2, join after 0x50
        {{0x20942, 0, 0x03800000, 0}},   // 0x30 @P0 BREAK B2
        {{0x0947, 48, 0x03800000, 0}},   // 0x40 @P0 BRA 0x80
        {{0x27941, 0, 0x03800000, 0}},   // 0x50 BSYNC B2
        {{0x27802, 3, 0xf00, 0}},        // 0x60 MOV R2, 3
        {{0x7947, 32, 0x03800000, 0}},   // 0x70 BRA 0xa0
        {{0x37802, 4, 0xf00, 0}},        // 0x80 MOV R3, 4 (cleanup)
        {{0x7947, 0, 0x03800000, 0}},    // 0x90 BRA 0xa0
        {{0x17941, 0, 0x03800000, 0}},   // 0xa0 BSYNC B1
        {{0x7941, 0, 0x03800000, 0}},    // 0xb0 BSYNC B0
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    INFO("offset=" << lowered.error_offset << " error=" << lowered.error);
    REQUIRE(lowered);
    auto invalid = input;
    invalid[9] = {{0x7947, 0xffffffc0U, 0x0383ffff, 0}}; // the cleanup branches back into B2
    RequireTokenRefusal(invalid);
    invalid = input;
    invalid[7] = {{0x7918, 0, 0, 0}}; // the normal path falls into the cleanup (NOP; a whole NOP word, S16.9 M14)
    RequireTokenRefusal(invalid);
    std::vector<u64> code(0x50 / 8);
    for (const auto word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class ParentEnvironment final : public EmptyEnvironment {
    public:
        explicit ParentEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    INFO(cfg.Dot());
    const auto location = [&](u32 index) {
        const u32 offset = lowered.source_instruction_offsets[index];
        return Shader::Maxwell::Location{0x50 + offset * 8 + ((offset + 1) / 3) * 8};
    };
    for (const bool p0 : {false, true}) {
        const auto* block = &*cfg.Functions().front().blocks.begin();
        bool cleaned{}, continued{}, exited{};
        for (u32 step = 0; step < 64 && block; ++step) {
            cleaned |= !block->begin.IsVirtual() && block->Contains(location(8));
            continued |= !block->begin.IsVirtual() && block->Contains(location(6));
            if (block->end_class == Shader::Maxwell::Flow::EndClass::Exit) { exited = true; break; }
            const auto [pred, inverted] = block->cond.GetPred();
            REQUIRE(block->cond.GetFlowTest() == IR::FlowTest::T);
            REQUIRE((pred == IR::Pred::P0 || pred == IR::Pred::PT));
            block = ((pred == IR::Pred::PT || p0) != inverted) ? block->branch_true : block->branch_false;
        }
        INFO("P0=" << p0);
        REQUIRE(exited);
        REQUIRE(cleaned == p0);
        REQUIRE(continued == !p0);
    }
}


TEST_CASE("Native full warp synchronization retains ordering after reconvergence", "[native-shader]") {
    std::array<Native, 4> input{{
        {{0x7945, 16, 0x03800000, 0}},
        {{0x7941, 0, 0x03800000, 0}},
        {{0x7948, 0xffffffff, 0x03800000, 0}},
        VertexTransform.back(),
    }};
    const u32 token = GENERATE(0U, 2U, 7U);
    input[0].words[0] |= token << 16;
    input[1].words[0] |= token << 16;
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.MEMBAR(lowered.instructions.at(lowered.source_instruction_offsets[2]));
    REQUIRE(block.Instructions().front().GetOpcode() == IR::Opcode::DeviceMemoryBarrier);
    auto broken = input;
    broken[2].words[1] = 1;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(broken));
    // [merge-warpsync-bare]: with the reconvergence target moved past the WARPSYNC, nothing reaches it (the SYNC jumps
    // over it). It has nothing to join, lanes are emulated together, so it lowers to a NOP that adds no barrier; the
    // opener still lowers to SSY and the closer to SYNC.
    broken = input;
    broken[0].words[1] = 32;
    const auto bare = Shader::Ampere::LowerToMaxwell(broken);
    REQUIRE(bare);
    REQUIRE(bare.instructions.size() == 4);
    REQUIRE(Shader::Maxwell::Decode(bare.instructions[0]) == Shader::Maxwell::Opcode::SSY);
    REQUIRE(Shader::Maxwell::Decode(bare.instructions[1]) == Shader::Maxwell::Opcode::SYNC);
    REQUIRE(Shader::Maxwell::Decode(bare.instructions.at(bare.source_instruction_offsets[2])) == Shader::Maxwell::Opcode::NOP);
    Shader::ObjectPool<IR::Inst> bare_pool;
    IR::Block bare_block{bare_pool};
    EmptyEnvironment bare_env;
    Shader::Degradations bare_visitor_degradations;
    Shader::Maxwell::TranslatorVisitor bare_visitor{bare_env, bare_block, bare_visitor_degradations};
    bare_visitor.NOP(bare.instructions.at(bare.source_instruction_offsets[2]));
    REQUIRE(bare_block.Instructions().empty());
    // A WARPSYNC that a branch does reach is not bare: the lowering still rejects it.
    const std::array<Native, 4> reached{{
        {{0x7947, 16, 0x03800000, 0}},
        {{0x7948, 0xffffffff, 0x03800000, 0}},
        {{0x7948, 0xffffffff, 0x03800000, 0}},
        VertexTransform.back(),
    }};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(reached));
    broken = input;
    broken[1].words[0] = 0x7947;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(broken));
}


TEST_CASE("Native EXIT retains its execution and branch predicates", "[native-shader]") {
    const u32 execution = GENERATE(7U, 9U);
    const std::array<Native, 3> input{{
        {{0x94dU | (execution << 12), 0, 0, 0}},
        {{0x27802, 1, 0xf00, 0}},
        VertexTransform.back(),
    }};
    Shader::Ampere::ProgramCaptureState capture;
    REQUIRE(capture.Observe(input[0], 0) == Shader::Ampere::ProgramCaptureState::Result::Continue);
    REQUIRE(capture.Observe(input[1], 1) == Shader::Ampere::ProgramCaptureState::Result::Continue);
    REQUIRE(capture.Observe(input[2], 2) == Shader::Ampere::ProgramCaptureState::Result::Complete);
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.source_size == sizeof(input));
    std::vector<u64> code(0x50 / 8);
    for (const auto word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class ExitEnvironment final : public EmptyEnvironment {
    public:
        explicit ExitEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    const u32 offset = lowered.source_instruction_offsets[1];
    const Shader::Maxwell::Location continuation{0x50 + offset * 8 + ((offset + 1) / 3) * 8};
    for (bool p0 : {false, true}) for (bool p1 : {false, true}) {
        const auto* block = &*cfg.Functions().front().blocks.begin();
        bool continued = false, exited = false;
        for (u32 step = 0; step < 32 && block; ++step) {
            continued |= !block->begin.IsVirtual() && block->Contains(continuation);
            if (block->end_class == Shader::Maxwell::Flow::EndClass::Exit) { exited = true; break; }
            const auto [pred, inverted] = block->cond.GetPred();
            REQUIRE(block->cond.GetFlowTest() == IR::FlowTest::T);
            REQUIRE((pred == IR::Pred::P0 || pred == IR::Pred::P1 || pred == IR::Pred::PT));
            const bool taken = (pred == IR::Pred::PT ? true : pred == IR::Pred::P0 ? p0 : p1) != inverted;
            block = taken ? block->branch_true : block->branch_false;
        }
        REQUIRE(exited);
        REQUIRE(continued == !(p0 && (execution == 7 || !p1)));
    }
}


TEST_CASE("Native reconvergence register names are independent of nesting depth", "[native-shader]") {
    const u32 outer = GENERATE(1U, 4U), inner = GENERATE(0U, 2U);
    const std::array<Native, 8> input{{
        {{0x27802, 0x3f800000, 0xf00, 0}},
        {{0x7945U | (outer << 16), 64, 0x03800000, 0}},
        {{0x7945U | (inner << 16), 16, 0x03800000, 0}},
        {{0x7941U | (inner << 16), 0, 0x03800000, 0}},
        {{0x27802, 0x40000000, 0xf00, 0}},
        {{0x7941U | (outer << 16), 0, 0x03800000, 0}},
        {{0xff007322, 0x7002, 0xff, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    auto broken = input;
    broken[2].words[0] = 0x7945U | (outer << 16);
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(broken));
    broken = input;
    broken[3].words[0] = 0x7941U | (outer << 16);
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(broken));
    std::vector<u64> code(0x50 / 8);
    for (const auto word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class ScopeEnvironment final : public EmptyEnvironment {
    public:
        explicit ScopeEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::ObjectPool<IR::Inst> inst_pool;
    Shader::ObjectPool<IR::Block> block_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    Shader::HostTranslateInfo host;
    const auto program = Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, host);
    u32 stores = 0;
    for (const auto* block : program.blocks) for (const auto& instruction : block->Instructions()) {
        if (instruction.GetOpcode() != IR::Opcode::SetAttribute) continue;
        ++stores;
        REQUIRE(instruction.Arg(1).IsImmediate());
        REQUIRE(instruction.Arg(1).F32() == 2.0f);
    }
    REQUIRE(stores == 1);
}


TEST_CASE("Native scaled multiplication preserves captured power-of-two scales", "[native-shader]") {
    std::array<Native, 4> input{{
        VertexTransform.front(),
        {{0x00007220, 0x00000001, 0x00310000, 0}},
        {{0xff007322, 0x00007000, 0x000000ff, 0}},
        VertexTransform.back(),
    }};
    const u32 scale = GENERATE(1U, 2U, 3U, 4U, 5U, 6U, 7U);
    input[1].words[2] = (scale << 20) | 0x10000;
    const float factor = std::ldexp(1.0f, static_cast<int>(scale) - 4);
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.ALD(lowered.instructions[0]);
    visitor.FMUL_reg(lowered.instructions[1]);
    visitor.AST(lowered.instructions[2]);
    REQUIRE(EvaluateVertex(block, {8, 4}, {}) == std::array<float, 2>{32 * factor, 0});
    REQUIRE(EvaluateVertex(block, {-2, 3}, {}) == std::array<float, 2>{-6 * factor, 0});
}


TEST_CASE("Native integer multiply preserves high words and modular multiply-add", "[native-shader]") {
    const u32 mode = GENERATE(0U, 1U, 2U, 3U, 4U, 5U);
    Native instruction{{0x00037827, 0xcccccccd, 0x078e00ff, 0}};
    if (mode == 1) instruction = Native{{0x00037824, 0xfffffff6, 0x078e0202, 0}};
    if (mode == 2) instruction = Native{{0x00037a24, 0x00c00000, 0x078e0202, 0}};
    if (mode == 4) instruction = Native{{0x00037811, 0x00000070, 0x078e20ff, 0}};
    if (mode == 3) instruction = Native{{0x00037224, 0x00000001, 0x078e0202, 0}};
    if (mode == 5) instruction = Native{{0x00037824, 0x00000001, 0x078e0a02, 0}};
    const std::array<Native, 2> input{{instruction, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (const auto word : lowered.instructions) {
        using Shader::Maxwell::Opcode;
        switch (Shader::Maxwell::Decode(word)) {
        case Opcode::XMAD_imm: visitor.XMAD_imm(word); break;
        case Opcode::XMAD_reg: visitor.XMAD_reg(word); break;
        case Opcode::MOV32I: visitor.MOV32I(word); break;
        case Opcode::MOV_cbuf: visitor.MOV_cbuf(word); break;
        case Opcode::ISCADD_reg: visitor.ISCADD_reg(word); break;
        case Opcode::SHR_imm: visitor.SHR_imm(word); break;
        case Opcode::IADD_reg: visitor.IADD_reg(word); break;
        case Opcode::EXIT: break;
        default: FAIL("Unexpected canonical integer multiplication instruction");
        }
    }
    for (u32 a : {0U, 1U, 9U, 10U, 65535U, 65536U, 0x80000000U, 0xfffffffeU, 0xffffffffU, 0x12345678U}) {
        std::array<u32, IR::NUM_REGS> regs{};
        regs[0] = a;
        regs[1] = 0x76543210;
        regs[2] = 0xfedcba98;
        std::unordered_map<const IR::Inst*, u32> values;
        const auto get = [&](const IR::Value& value) -> u32 {
            if (!value.IsImmediate()) return values.at(value.Inst());
            return value.Type() == IR::Type::U1 ? static_cast<u32>(value.U1()) : value.U32();
        };
        for (const auto& inst : block.Instructions()) {
            const auto arg = [&](size_t i) { return get(inst.Arg(i)); };
            switch (inst.GetOpcode()) {
            case IR::Opcode::GetRegister: values[&inst] = regs[static_cast<u32>(inst.Arg(0).Reg())]; break;
            case IR::Opcode::SetRegister: regs[static_cast<u32>(inst.Arg(0).Reg())] = arg(1); break;
            case IR::Opcode::GetCbufU32:
                REQUIRE(arg(0) == 3);
                REQUIRE(arg(1) == 0);
                values[&inst] = 0x76543210;
                break;
            case IR::Opcode::BitFieldUExtract: values[&inst] = (arg(0) >> arg(1)) & ((1U << arg(2)) - 1); break;
            case IR::Opcode::INeg32: values[&inst] = 0U - arg(0); break;
            case IR::Opcode::IMul32: values[&inst] = arg(0) * arg(1); break;
            case IR::Opcode::IAdd32: values[&inst] = arg(0) + arg(1); break;
            case IR::Opcode::ShiftLeftLogical32: values[&inst] = arg(0) << arg(1); break;
            case IR::Opcode::ShiftRightLogical32: values[&inst] = arg(0) >> arg(1); break;
            case IR::Opcode::ULessThan: values[&inst] = arg(0) < arg(1); break;
            case IR::Opcode::SLessThan: values[&inst] = static_cast<s32>(arg(0)) < static_cast<s32>(arg(1)); break;
            case IR::Opcode::SelectU32: values[&inst] = arg(0) ? arg(1) : arg(2); break;
            default: FAIL("Unexpected multiplication IR operation " << IR::NameOf(inst.GetOpcode()));
            }
        }
        const u32 b = mode == 0 ? 0xcccccccd : mode == 1 ? 0xfffffff6 : 0x76543210;
        const u64 product = u64{a} * b;
        const u32 expected = mode == 5 ? a - 0xfedcba98U : mode == 4 ? (a << 4) + 0x70U : mode == 0 ? static_cast<u32>(product >> 32)
                                       : static_cast<u32>(product + 0xfedcba98U);
        REQUIRE(regs[3] == expected);
    }
}


TEST_CASE("Native uniform constants keep their indexed load and arithmetic values", "[native-shader]") {
    const std::array<Native, 7> input{{
        {{0xff007321, 0x000080ff, 0x00000000, 0}},
        {{0x00047ab9, 0x00c00000, 0x00000800, 0}},
        {{0x04047899, 0x00000002, 0x0800063f, 0}},
        {{0x04057abb, 0x00c00000, 0x08000800, 0}},
        {{0x00007c20, 0x00000005, 0x08410000, 0}},
        {{0x00007e21, 0x80000005, 0x08010000, 0}},
        VertexTransform.back(),
    }};
    auto code = input;
    // Store the computed scalar instead of ending immediately.
    std::vector<Native> program(code.begin(), code.end() - 1);
    program.push_back(Native{{0xff007322, 0x00007000, 0x000000ff, 0}});
    program.push_back(VertexTransform.back());
    const auto lowered = Shader::Ampere::LowerToMaxwell(program);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (const auto word : lowered.instructions) {
        using Shader::Maxwell::Opcode;
        switch (Shader::Maxwell::Decode(word)) {
        case Opcode::ALD: visitor.ALD(word); break;
        case Opcode::AST: visitor.AST(word); break;
        case Opcode::MOV_cbuf: visitor.MOV_cbuf(word); break;
        case Opcode::MOV_reg: visitor.MOV_reg(word); break;
        case Opcode::LOP32I: visitor.LOP32I(word); break;
        case Opcode::SHL_imm: visitor.SHL_imm(word); break;
        case Opcode::LDC: visitor.LDC(word); break;
        case Opcode::FMUL_reg: visitor.FMUL_reg(word); break;
        case Opcode::FADD_reg: visitor.FADD_reg(word); break;
        case Opcode::EXIT: break;
        default: FAIL("Unexpected uniform instruction lowering");
        }
    }
    const std::array<float, 4> constants{std::bit_cast<float>(1U), 3.0f, 7.0f, 9.0f};
    REQUIRE(EvaluateVertex(block, {2, 0}, constants) == std::array<float, 2>{3, 0});
    REQUIRE(EvaluateVertex(block, {4, 0}, constants) == std::array<float, 2>{9, 0});
    auto conflict = program;
    conflict[0].words[0] = 0xfff87321; // Native R248 conflicts with the reserved uniform bank.
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(conflict));
}


TEST_CASE("Native predicate-output LUTs preserve boolean bit tests", "[native-shader]") {
    const std::array<Native, 3> input{{
        {{0x00ff7812, 0x00000001, 0x0780c0ff, 0}},
        {{0x01ff7812, 0x00000001, 0x07824802, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (const auto word : lowered.instructions) {
        using Shader::Maxwell::Opcode;
        switch (Shader::Maxwell::Decode(word)) {
        case Opcode::MOV32I: visitor.MOV32I(word); break;
        case Opcode::LOP_reg: visitor.LOP_reg(word); break;
        case Opcode::EXIT: break;
        default: FAIL("Unexpected predicate LUT lowering");
        }
    }
    for (u32 a = 0; a < 4; ++a) for (u32 b = 0; b < 4; ++b) for (u32 c = 0; c < 4; ++c) {
        std::array<u32, IR::NUM_REGS> regs{};
        regs[0] = a; regs[1] = b; regs[2] = c;
        std::array<bool, 7> predicates{false, false, true, false, true, false, true};
        std::unordered_map<const IR::Inst*, u32> values;
        const auto get = [&](const IR::Value& value) -> u32 {
            if (!value.IsImmediate()) return values.at(value.Inst());
            return value.Type() == IR::Type::U1 ? static_cast<u32>(value.U1()) : value.U32();
        };
        for (const auto& inst : block.Instructions()) {
            const auto arg = [&](size_t i) { return get(inst.Arg(i)); };
            switch (inst.GetOpcode()) {
            case IR::Opcode::GetRegister: values[&inst] = regs[static_cast<u32>(inst.Arg(0).Reg())]; break;
            case IR::Opcode::SetRegister: regs[static_cast<u32>(inst.Arg(0).Reg())] = arg(1); break;
            case IR::Opcode::BitwiseAnd32: values[&inst] = arg(0) & arg(1); break;
            case IR::Opcode::BitwiseOr32: values[&inst] = arg(0) | arg(1); break;
            case IR::Opcode::BitwiseXor32: values[&inst] = arg(0) ^ arg(1); break;
            case IR::Opcode::INotEqual: values[&inst] = arg(0) != arg(1); break;
            case IR::Opcode::SetPred: predicates[static_cast<u32>(inst.Arg(0).Pred())] = arg(1) != 0; break;
            default: FAIL("Unexpected predicate LUT IR " << IR::NameOf(inst.GetOpcode()));
            }
        }
        REQUIRE(predicates[0] == ((a & 1) != 0));
        REQUIRE(predicates[1] == (((b ^ c) & 1) != 0));
        REQUIRE(std::array<bool, 5>{predicates[2], predicates[3], predicates[4], predicates[5], predicates[6]} ==
                std::array<bool, 5>{true, false, true, false, true});
    }
}


TEST_CASE("Native cube sampling preserves XYZ, explicit LOD, and split color destinations", "[native-shader]") {
    std::array<Native, 2> input{{
        {{0x04007b60, 0x70800808, 0x059e0703, 0}},
        VertexTransform.back(),
    }};
    const u32 binding = GENERATE(0U, 2U);
    input[0].words[1] = (input[0].words[1] & ~(31U << 22)) | (binding << 22);
    const bool zero_lod = GENERATE(false, true);
    const bool volume = GENERATE(false, true);
    if (volume) {
        input[0].words[1] = (input[0].words[1] & ~(7U << 29)) | (2U << 29);
        input[0].words[2] = (input[0].words[2] & ~(7U << 23)) | (1U << 23);
    }
    if (zero_lod) {
        input[0].words[2] = (input[0].words[2] & ~(7U << 23)) | (1U << 23);
        input[0].words[1] = (input[0].words[1] & ~0xffU) | 9;
    }
    const bool rgba = GENERATE(false, true);
    if (rgba) input[0].words[2] = (input[0].words[2] & ~0xffffU) | 0x0f02;
    const bool pair = GENERATE(false, true);
    if (pair) input[0].words[2] = (input[0].words[2] & ~0xffffU) | 0x03ff;
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == binding);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (const auto word : lowered.instructions) {
        using Shader::Maxwell::Opcode;
        switch (Shader::Maxwell::Decode(word)) {
        case Opcode::MOV_reg: visitor.MOV_reg(word); break;
        case Opcode::TEX: visitor.TEX(word); break;
        case Opcode::EXIT: break;
        default: FAIL("Unexpected cube sampling lowering");
        }
    }
    u32 samples = 0;
    std::vector<std::pair<u32, u32>> copies;
    std::vector<u32> writes, channels;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::CompositeExtractF32x4) channels.push_back(inst.Arg(1).U32());
        if (inst.GetOpcode() == IR::Opcode::SetRegister) {
            const u32 target = static_cast<u32>(inst.Arg(0).Reg());
            if (target < 248) writes.push_back(target);
            if (inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
                copies.emplace_back(target, static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
        }
        if (inst.GetOpcode() == IR::Opcode::BoundImageSampleExplicitLod) {
            ++samples;
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type == (volume ? Shader::TextureType::Color3D : Shader::TextureType::ColorCube));
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(coords->GetOpcode() == IR::Opcode::CompositeConstructF32x3);
            for (u32 i = 0; i < 3; ++i)
                REQUIRE(coords->Arg(i).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{250 + i});
            if (volume || zero_lod) REQUIRE(inst.Arg(2).F32() == 0.0f);
            else REQUIRE(inst.Arg(2).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{9});
        }
    }
    REQUIRE(samples == 1);
    REQUIRE(writes == (pair ? std::vector<u32>{0, 1} : rgba ? std::vector<u32>{0, 1, 2, 3} : std::vector<u32>{0, 1, 3}));
    REQUIRE(channels == (pair ? std::vector<u32>{0, 1} : rgba ? std::vector<u32>{0, 1, 2, 3} : std::vector<u32>{0, 1, 2}));
    REQUIRE(copies == (pair ? std::vector<std::pair<u32, u32>>{{250, 4}, {251, 5}, {252, zero_lod ? 9U : 8U}, {0, 250}, {1, 251}} : rgba ? std::vector<std::pair<u32, u32>>{{250, 4}, {251, 5}, {252, zero_lod ? 9U : 8U}, {0, 250}, {1, 251}, {2, 252}, {3, 253}} :
                             std::vector<std::pair<u32, u32>>{{250, 4}, {251, 5}, {252, zero_lod ? 9U : 8U}, {0, 250}, {1, 251}, {3, 252}}));
}


TEST_CASE("Native branch maps survive code caching and reject invalid addresses", "[native-shader]") {
    std::vector<u64> code(64);
    const std::array<u32, 4> offsets{0, 2, 4, 8};
    Shader::Ampere::AppendNativeAddressMap(code, offsets);
    REQUIRE(Shader::Ampere::HasNativeAddressMap(code));
    REQUIRE(Shader::Ampere::NativeProgramAddress(code, 0) == 0x50U);
    REQUIRE(Shader::Ampere::NativeProgramAddress(code, 16) == 0x68U);
    const auto restored = code;
    REQUIRE(Shader::Ampere::NativeProgramAddress(restored, 48) == 0xa8U);
    REQUIRE_FALSE(Shader::Ampere::NativeProgramAddress(code, 1));
    REQUIRE_FALSE(Shader::Ampere::NativeProgramAddress(code, 64));
    code[code.size() - 2] = 100000;
    REQUIRE_FALSE(Shader::Ampere::NativeProgramAddress(code, 0));
}


TEST_CASE("Native computed jumps retain table values while mapping code destinations", "[native-shader]") {
    const std::array<Native, 12> input{{
        {{0xff007321, 0x0002fcff, 0x00000000, 0}},
        {{0x00007817, 0x00000001, 0x03800000, 0}},
        {{0x00027819, 0x00000002, 0x000006ff, 0}},
        {{0x02007b82, 0x00400000, 0x00000800, 0}},
        {{0xff037421, 0x3f000000, 0x00010000, 0}},
        {{0x00007949, 0xffffffa0, 0x0383ffff, 0}},
        {{0x00007802, 0x3f800000, 0x00000f00, 0}},
        {{0x00007947, 0x00000020, 0x03800000, 0}},
        {{0x00007802, 0x40000000, 0x00000f00, 0}},
        {{0x00007947, 0x00000000, 0x03800000, 0}},
        {{0xff007322, 0x00007000, 0x000000ff, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    std::vector<u64> code(0x50 / 8);
    for (const auto word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    code.push_back(0);
    Shader::Ampere::AppendNativeAddressMap(code, lowered.source_instruction_offsets);
    class BranchEnvironment final : public EmptyEnvironment {
    public:
        explicit BranchEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        u32 ReadCbufValue(u32 bank, u32 offset) override {
            REQUIRE(bank == 1);
            REQUIRE((offset == 0 || offset == 4));
            return offset == 0 ? 0x60 : 0x80;
        }
        u32 TranslateProgramAddress(u32 address) const override {
            const auto target = Shader::Ampere::NativeProgramAddress(code, address);
            if (!target) throw std::logic_error("invalid synthetic branch target");
            return *target;
        }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::ObjectPool<IR::Inst> inst_pool;
    Shader::ObjectPool<IR::Block> block_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    u32 jumps = 0;
    for (const auto& block : cfg.Functions().front().blocks) {
        if (block.end_class != Shader::Maxwell::Flow::EndClass::IndirectBranch) continue;
        ++jumps;
        REQUIRE(block.branch_offset == 0);
        REQUIRE(block.indirect_branches.size() == 2);
        for (const auto& branch : block.indirect_branches) {
            REQUIRE((branch.address == 0x60 || branch.address == 0x80));
            REQUIRE(branch.block->begin.Offset() == env.TranslateProgramAddress(branch.address));
            REQUIRE(branch.block->begin.Offset() != branch.address);
        }
    }
    REQUIRE(jumps == 1);
    Shader::HostTranslateInfo host;
    const auto program = Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, host);
    REQUIRE_FALSE(program.blocks.empty());
}


TEST_CASE("Native forward branches retain paths beyond an early unconditional exit", "[native-shader]") {
    const Native exit{{0x0000794d, 0, 0x03800000, 0x000fea00}};
    const std::array<Native, 4> source{{
        {{0x00000947, 0x20, 0x03800000, 0x000fea00}},
        exit,
        {{0x00017802, 42, 0x00000f00, 0x000fe400}},
        exit,
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(source);
    REQUIRE(lowered);
    REQUIRE(lowered.source_size == sizeof(source));
    REQUIRE(lowered.source_instruction_offsets.size() == source.size());
    REQUIRE(lowered.instructions.size() == 4);
    const auto truncated = Shader::Ampere::LowerToMaxwell(std::span{source}.first(2));
    REQUIRE_FALSE(truncated);
    REQUIRE(truncated.instructions.empty());
}


TEST_CASE("Native register-to-predicate writes only masked predicate bits", "[native-shader]") {
    const u32 byte = GENERATE(0U, 1U, 2U, 3U);
    const std::array<Native, 2> source{{{{0x05007804, 7, byte << 12, 0x000fe200}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(source);
    REQUIRE(lowered);
    REQUIRE(Shader::Maxwell::Decode(lowered.instructions[0]) == Shader::Maxwell::Opcode::R2P_imm);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.R2P_imm(lowered.instructions[0]);
    for (u32 value = 0; value < 128; ++value) {
        std::array<bool, 7> predicates{true, false, true, false, true, false, true};
        std::unordered_map<const IR::Inst*, u32> values;
        const auto get = [&](const IR::Value& v) -> u32 {
            if (!v.IsImmediate()) return values.at(v.Inst());
            return v.Type() == IR::Type::U1 ? static_cast<u32>(v.U1()) : v.U32();
        };
        for (const auto& inst : block.Instructions()) {
            const auto arg = [&](size_t i) { return get(inst.Arg(i)); };
            switch (inst.GetOpcode()) {
            case IR::Opcode::GetRegister:
                REQUIRE(static_cast<u32>(inst.Arg(0).Reg()) == 5);
                values[&inst] = (value << (byte * 8)) | (0xa5a5a5a5U & ~(0xffU << (byte * 8))); break;
            case IR::Opcode::GetPred: values[&inst] = predicates[static_cast<u32>(inst.Arg(0).Pred())]; break;
            case IR::Opcode::SetPred: predicates[static_cast<u32>(inst.Arg(0).Pred())] = arg(1) != 0; break;
            case IR::Opcode::BitFieldUExtract: values[&inst] = (arg(0) >> arg(1)) & ((1U << arg(2)) - 1); break;
            case IR::Opcode::GetZeroFromOp: values[&inst] = arg(0) == 0; break;
            case IR::Opcode::IEqual: values[&inst] = arg(0) == arg(1); break;
            case IR::Opcode::LogicalNot: values[&inst] = !arg(0); break;
            case IR::Opcode::SelectU1: values[&inst] = arg(0) ? arg(1) : arg(2); break;
            default: FAIL("Unexpected R2P IR " << IR::NameOf(inst.GetOpcode()));
            }
        }
        for (u32 bit = 0; bit < 7; ++bit)
            REQUIRE(predicates[bit] == (bit < 3 ? bool(value & (1U << bit)) : bool(bit % 2 == 0)));
    }
    auto invalid = source;
    // A destination register (16-23), which the R2P row names and the form does not take; bit 64, set here before, is
    // now refused earlier as a bit the row does not know (S16.9 M14).
    invalid[0].words[0] |= 1U << 16;
    REQUIRE(Shader::Ampere::LowerToMaxwell(invalid).error == "native register-to-predicate mode");
}


TEST_CASE("Native 2D explicit LOD sampling preserves its paired coordinates", "[native-shader]") {
    const std::array<Native, 2> input{{{{0xc007b60, 0x30800812, 0x59e070b, 0x100f4200}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.TEXS(lowered.instructions[0]);
    u32 samples = 0;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() != IR::Opcode::BoundImageSampleExplicitLod) continue;
        ++samples;
        REQUIRE(inst.Flags<IR::TextureInstInfo>().type == Shader::TextureType::Color2D);
        const auto* coords = inst.Arg(1).Inst();
        REQUIRE(coords->GetOpcode() == IR::Opcode::CompositeConstructF32x2);
        for (u32 i = 0; i < 2; ++i)
            REQUIRE(coords->Arg(i).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{12 + i});
        REQUIRE(inst.Arg(2).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{18});
    }
    REQUIRE(samples == 1);
}


TEST_CASE("Native warp uniform transfers use the first selected active lane and preserve predicates", "[native-shader]") {
    const u32 operation = GENERATE(0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U);
    const Native instruction = operation < 2
        ? Native{{operation == 0 ? 0x020513c2U : 0x020593c2U, 0, 0x000e0000, 0}}
        : operation < 4 ? Native{{0x003f7886, 0, operation == 2 ? 0x00800100U : 0x00800000U, 0}}
        : Native{{0x0000781c, 0, operation == 4 ? 0x03f2f008U : operation == 5 ? 0x03f0f070U : operation == 6 ? 0x03f0e170U : 0x00f41070U, 0}};
    const std::array<Native, 2> source{{instruction, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(source);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (const auto word : lowered.instructions) {
        using Shader::Maxwell::Opcode;
        switch (Shader::Maxwell::Decode(word)) {
        case Opcode::PSETP: visitor.PSETP(word); break;
        case Opcode::SHR_imm: visitor.SHR_imm(word); break;
        case Opcode::SHL_imm: visitor.SHL_imm(word); break;
        case Opcode::MOV32I: visitor.MOV32I(word); break;
        case Opcode::P2R_imm: visitor.P2R_imm(word); break;
        case Opcode::R2P_imm: visitor.R2P_imm(word); break;
        case Opcode::VOTE: visitor.VOTE(word); break;
        case Opcode::IADD_reg: visitor.IADD_reg(word); break;
        case Opcode::LOP_reg: visitor.LOP_reg(word); break;
        case Opcode::FLO_reg: visitor.FLO_reg(word); break;
        case Opcode::TENSOR_MUL_ADD: visitor.TENSOR_MUL_ADD(word); break;
        case Opcode::SHFL: visitor.SHFL(word); break;
        case Opcode::SEL_reg: visitor.SEL_reg(word); break;
        case Opcode::EXIT: break;
        default: FAIL("Unexpected warp-uniform lowering");
        }
    }
    double DecodeTestHalf(u16 bits);
u16 EncodeTestHalf(double value);
using Warp = std::array<u32, 32>;
    for (const u32 active : {1U, 0x80000000U, 0x80000001U, 0x55555555U, 0xffffffffU}) {
        for (const u32 selected : {0U, 1U, 0x80000000U, 0xaaaaaaaaU, 0xffffffffU}) {
            std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
            std::array<std::array<bool, 7>, 32> predicates{};
            for (u32 lane = 0; lane < 32; ++lane) {
                registers[lane][2] = 100 + lane * 17;
                registers[lane][221] = 0xcafebeef;
                registers[lane][239] = (selected & (1U << lane)) ? 64 : 0;
                for (u32 p = 0; p < 7; ++p) predicates[lane][p] = ((lane + p) & 1) != 0;
                predicates[lane][1] = ((selected & (1U << lane)) != 0) != (operation == 4);
            }
            const auto original_predicates = predicates;
            ExecuteNativeWarp(block, active, registers, predicates);
            const u32 ballot = active & (operation == 1 ? ~selected : selected);
            const u32 first = ballot ? std::countr_zero(ballot) : 0;
            for (u32 lane = 0; lane < 32; ++lane) {
                if (!(active & (1U << lane))) continue;
                auto expected_predicates = original_predicates[lane];
                if (operation == 7) expected_predicates[2] = original_predicates[lane][1] && original_predicates[lane][0];
                if (operation == 4) expected_predicates[1] = (selected & (1U << lane)) != 0;
                if (operation == 5 || operation == 6) expected_predicates[0] = operation == 5;
                REQUIRE(predicates[lane] == expected_predicates);
                if (operation < 2) REQUIRE(registers[lane][221] == (ballot ? 100 + first * 17 : 0xcafebeef));
                else if (operation < 4) REQUIRE(registers[lane][239] == (operation == 2 ? (ballot ? 64U : 0U) : (ballot == active ? 64U : 0U)));
            }
        }
    }
}


TEST_CASE("Native uniform 64-bit loads populate consecutive registers", "[native-shader]") {
    const std::array<Native, 6> input{{
        {{0x00057ab9, 0x00c00000, 0x00000800, 0}},
        {{0x05067abb, 0x00c00100, 0x08000a00, 0}},
        {{0x00007c02, 6, 0x08000f00, 0}},
        {{0x00017c02, 7, 0x08000f00, 0}},
        {{0xff007322, 0x00007000, 0x000004ff, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    for (const auto word : lowered.instructions) {
        using Shader::Maxwell::Opcode;
        switch (Shader::Maxwell::Decode(word)) {
        case Opcode::MOV_cbuf: visitor.MOV_cbuf(word); break;
        case Opcode::MOV_reg: visitor.MOV_reg(word); break;
        case Opcode::LDC: visitor.LDC(word); break;
        case Opcode::AST: visitor.AST(word); break;
        case Opcode::EXIT: break;
        default: FAIL("Unexpected uniform pair lowering");
        }
    }
    REQUIRE(EvaluateVertex(block, {}, {std::bit_cast<float>(0U), 3, 7, 9}) == std::array<float, 2>{3, 7});
}


TEST_CASE("Native texture dimension queries retain mip input and width-height outputs", "[native-shader]") {
    const u32 binding = GENERATE(0U, 2U, 17U);
    const std::array<Native, 2> source{{{{0x03027b6f, 0x00000800U | (binding << 22), 0x000003ff, 0}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(source);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == binding);
    REQUIRE(Shader::Maxwell::Decode(lowered.instructions[0]) == Shader::Maxwell::Opcode::TXQ);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.TXQ(lowered.instructions[0]);
    std::vector<std::pair<u32, u32>> outputs;
    u32 queries = 0;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageQueryDimensions) {
            ++queries;
            REQUIRE(inst.Arg(0).U32() == 32);
            REQUIRE(inst.Arg(1).Inst()->Arg(0).Reg() == IR::Reg{3});
            REQUIRE(inst.Arg(2).U1());
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) {
            const auto* extract = inst.Arg(1).Inst();
            REQUIRE(extract->GetOpcode() == IR::Opcode::CompositeExtractU32x4);
            outputs.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), extract->Arg(1).U32());
        }
    }
    REQUIRE(queries == 1);
    REQUIRE(outputs == std::vector<std::pair<u32, u32>>{{2, 0}, {3, 1}});
    auto invalid = source;
    invalid[0].words[1] |= 1U << 30;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
    invalid = source;
    invalid[0].words[1] = (invalid[0].words[1] & ~(31U << 22)) | (18U << 22);
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
    const std::array<Native, 3> conflict{{source[0], source[0], source[1]}};
    auto mixed = conflict;
    mixed[1].words[1] ^= 1U << 22;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(mixed));
}


TEST_CASE("Native scalar global stores retain both uniform address words and source data", "[native-shader]") {
    std::array<Native, 2> input{{
        {{0xff007986, 7, 0x0c10a904, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(Shader::Maxwell::Decode(lowered.instructions.front()) == Shader::Maxwell::Opcode::STG);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.STG(lowered.instructions.front());
    std::vector<u32> registers;
    u32 stores{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::GetRegister)
            registers.push_back(static_cast<u32>(inst.Arg(0).Reg()));
        if (inst.GetOpcode() == IR::Opcode::CompositeConstructU32x2) {
            REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg::R220);
            REQUIRE(inst.Arg(1).Inst()->Arg(0).Reg() == IR::Reg::R221);
        }
        if (inst.GetOpcode() == IR::Opcode::WriteGlobal32) {
            REQUIRE(inst.Arg(1).Inst()->Arg(0).Reg() == IR::Reg::R7);
            ++stores;
        }
    }
    std::sort(registers.begin(), registers.end());
    REQUIRE(registers == std::vector<u32>{7, 220, 221});
    REQUIRE(stores == 1);
    input[0].words[2] |= 1; // An unaligned uniform address pair is unsupported.
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
    input[0].words[2] = 0x0c10ab04; // A different store width must not become scalar.
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}


TEST_CASE("Captured native compute compiles with shared memory and atomics", "[.native-compute-captured]") {
    const char* directory = std::getenv("EDEN_NATIVE_SHADER_FIXTURES");
    REQUIRE(directory != nullptr);
    std::ifstream file(std::filesystem::path{directory} / "compute.source.bin", std::ios::binary | std::ios::ate);
    REQUIRE(file.good());
    const auto size = static_cast<size_t>(file.tellg());
    REQUIRE(size % 16 == 0);
    std::vector<Native> input(size / 16);
    file.seekg(0);
    file.read(reinterpret_cast<char*>(input.data()), size);
    std::vector<u32> traps;
    for (u32 index = 0; index < input.size(); ++index)
        if (input[index].Bits(0, 12) == 0x95c) traps.push_back(index * sizeof(Native));
    if (!traps.empty()) {
        std::ifstream constants(std::filesystem::path{directory} / "compute.guard-constants.bin", std::ios::binary);
        REQUIRE(constants.good());
        std::unordered_map<u64, u32> values;
        std::array<u32, 3> record{};
        while (constants.read(reinterpret_cast<char*>(record.data()), sizeof(record)))
            values[(u64{record[0]} << 32) | record[1]] = record[2];
        const Shader::Ampere::TrapGuardReader read = [&](u32 bank, u32 offset) -> std::optional<u32> {
            const auto it = values.find((u64{bank} << 32) | offset);
            return it == values.end() ? std::nullopt : std::optional<u32>{it->second};
        };
        REQUIRE(Shader::Ampere::VerifyTrapGuards(std::span{input}.first(traps.back() / sizeof(Native) + 1), read));
    }
    const auto lowered = Shader::Ampere::LowerToMaxwell(input, traps, true);
    INFO("offset=" << lowered.error_offset << " error=" << lowered.error);
    REQUIRE(lowered);
    std::vector<u64> code(0x50 / 8);
    for (u64 word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    code.push_back(0);
    Shader::Ampere::AppendNativeAddressMap(code, lowered.source_instruction_offsets);
    std::array<u32, 64> qmd{};
    std::ifstream descriptor(std::filesystem::path{directory} / "compute.qmd.bin", std::ios::binary);
    REQUIRE(descriptor.good());
    descriptor.read(reinterpret_cast<char*>(qmd.data()), sizeof(qmd));
    const std::array<u32, 3> group{qmd[18] >> 16, qmd[19] & 0xffff, qmd[19] >> 16};
    const u32 shared_size = qmd[17] & 0x3ffff;
    class ComputeFixtureEnvironment final : public EmptyEnvironment {
    public:
        ComputeFixtureEnvironment(const std::vector<u64>& code_, u32 shared_, std::array<u32, 3> group_, Shader::TextureType texture_, u32 local_)
            : code{code_}, shared{shared_}, group{group_}, texture{texture_} {
            local_size = local_;
            stage = Shader::Stage::Compute;
            start_address = 0x50;
            is_proprietary_driver = true;
        }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        u32 TranslateProgramAddress(u32 address) const override {
            const auto translated = Shader::Ampere::NativeProgramAddress(code, address);
            if (!translated) throw std::logic_error("invalid compute branch target");
            return *translated;
        }
        bool IsCbufStorageBufferPointer(u32 bank, u32 offset) override {
            if (storage_cbuf.empty()) return true;
            if (bank != 0 || offset + 8 > storage_cbuf.size()) return false;
            u64 pointer{};
            std::memcpy(&pointer, storage_cbuf.data() + offset, sizeof(pointer));
            return std::find(mapped_addresses.begin(), mapped_addresses.end(), pointer) != mapped_addresses.end();
        }
        std::vector<char> storage_cbuf;
        std::vector<u64> mapped_addresses;
        u32 ReadCbufValue(u32, u32) override { return 0; }
        u32 TextureBoundBuffer() const override { return 0; }
        u32 SharedMemorySize() const override { return shared; }
        std::array<u32, 3> WorkgroupSize() const override { return group; }
        Shader::TextureType ReadTextureType(u32) override { return texture; }
        const std::vector<u64>& code;
        u32 shared;
        std::array<u32, 3> group;
        Shader::TextureType texture;
    } env{code, shared_size, group,
        std::any_of(input.begin(), input.end(), [](const auto& instruction) {
            return instruction.Bits(0, 12) == 0xb66 && instruction.Bits(61, 3) == 2;
        }) ? Shader::TextureType::Color3D : std::any_of(input.begin(), input.end(), [](const auto& instruction) {
            return (instruction.Bits(0, 12) == 0xb66 && instruction.Bits(61, 3) == 1) ||
                   instruction.Bits(0, 12) == 0xb97 || instruction.Bits(0, 12) == 0xb9b;
        }) ? Shader::TextureType::Color2D : Shader::TextureType::Color1D, (qmd[23] & 0xffffffU) + (qmd[50] & 0xffffffU)};
    std::ifstream storage_cbuf_file(std::filesystem::path{directory} / "compute.cbuf0.bin", std::ios::binary);
    env.storage_cbuf.assign(std::istreambuf_iterator<char>{storage_cbuf_file}, {});
    std::ifstream mapped_file(std::filesystem::path{directory} / "mapped-addresses.txt");
    u64 mapped_address{};
    while (mapped_file >> std::hex >> mapped_address) env.mapped_addresses.push_back(mapped_address);
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::ObjectPool<IR::Inst> inst_pool;
    Shader::ObjectPool<IR::Block> block_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, env.StartAddress()};
    Shader::HostTranslateInfo host;
    host.support_int64 = true;
    host.support_float64 = true;
    host.support_float16 = true;
    host.support_conditional_barrier = true;
    const auto program = Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, host);
    REQUIRE(program.stage == Shader::Stage::Compute);
    std::ifstream expected_storage(std::filesystem::path{directory} / "storage-pointers.txt");
    if (expected_storage) {
        std::vector<u32> offsets;
        u32 offset{};
        while (expected_storage >> std::hex >> offset) offsets.push_back(offset);
        REQUIRE_FALSE(offsets.empty());
        REQUIRE_FALSE(program.info.storage_buffers_descriptors.empty());
        for (const auto* block : program.blocks) for (const auto& inst : block->Instructions()) {
            REQUIRE(inst.GetOpcode() != IR::Opcode::LoadGlobal32);
            REQUIRE(inst.GetOpcode() != IR::Opcode::LoadGlobal64);
            REQUIRE(inst.GetOpcode() != IR::Opcode::LoadGlobal128);
            REQUIRE(inst.GetOpcode() != IR::Opcode::WriteGlobal32);
            REQUIRE(inst.GetOpcode() != IR::Opcode::WriteGlobal64);
            REQUIRE(inst.GetOpcode() != IR::Opcode::WriteGlobal128);
        }
        for (const auto& storage_descriptor : program.info.storage_buffers_descriptors) {
            INFO("storage bank=" << storage_descriptor.cbuf_index << " offset=" << storage_descriptor.cbuf_offset);
            REQUIRE(storage_descriptor.cbuf_index == 0);
            REQUIRE(std::find(offsets.begin(), offsets.end(), storage_descriptor.cbuf_offset) != offsets.end());
        }
    }
    REQUIRE_FALSE(program.blocks.empty());
    u32 barriers{}, shared_atomics{}, global_atomics{}, stores{}, image_stores{}, image_loads{};
    for (const auto* block : program.blocks) for (const auto& inst : block->Instructions()) {
        image_loads += inst.GetOpcode() == IR::Opcode::ImageRead || inst.GetOpcode() == IR::Opcode::BoundImageRead;
        barriers += inst.GetOpcode() == IR::Opcode::Barrier;
        shared_atomics += inst.GetOpcode() == IR::Opcode::SharedAtomicIAdd32;
        global_atomics += inst.GetOpcode() == IR::Opcode::GlobalAtomicIAdd32 || inst.GetOpcode() == IR::Opcode::StorageAtomicIAdd32;
        stores += inst.GetOpcode() == IR::Opcode::WriteGlobal32 || inst.GetOpcode() == IR::Opcode::WriteStorage32 ||
                  inst.GetOpcode() == IR::Opcode::WriteGlobalU8 || inst.GetOpcode() == IR::Opcode::WriteStorageU8 ||
                  inst.GetOpcode() == IR::Opcode::WriteGlobalU16 || inst.GetOpcode() == IR::Opcode::WriteStorageU16 ||
                  inst.GetOpcode() == IR::Opcode::WriteGlobal64 || inst.GetOpcode() == IR::Opcode::WriteStorage64;
        image_stores += inst.GetOpcode() == IR::Opcode::ImageWrite || inst.GetOpcode() == IR::Opcode::BoundImageWrite;
    }
    const bool surface = std::any_of(input.begin(), input.end(), [](const auto& instruction) { return instruction.Bits(0, 12) == 0xb9b; });
    if (surface) {
        const auto expected_barriers = std::count_if(input.begin(), input.end(), [](const auto& instruction) {
            return instruction.Bits(0, 12) == 0xb1d;
        });
        REQUIRE(barriers >= expected_barriers);
        REQUIRE(image_stores >= 1);
        const auto expected_loads = std::count_if(input.begin(), input.end(), [](const auto& instruction) {
            return instruction.Bits(0, 12) == 0xb97;
        });
        REQUIRE(image_loads >= expected_loads);
    } else if (std::any_of(input.begin(), input.end(), [](const auto& instruction) { return instruction.Bits(0, 12) == 0xf8c; })) {
        REQUIRE(barriers >= 2);
        REQUIRE(shared_atomics >= 4);
        REQUIRE(global_atomics >= 2);
    } else if (std::any_of(input.begin(), input.end(), [](const auto& instruction) { const u32 op = instruction.Bits(0, 12); return op == 0xfae || op == 0x83b || op == 0x23c || (op == 0x388 && instruction.Bits(32, 8) == 255 && instruction.Bits(73, 3) >= 5); })) {
        const auto expected_barriers = std::count_if(input.begin(), input.end(), [](const auto& instruction) {
            return instruction.Bits(0, 12) == 0xb1d;
        });
        REQUIRE(barriers >= expected_barriers);
        REQUIRE(stores >= 1);
    } else if (!traps.empty()) {
        REQUIRE(barriers == 0);
        REQUIRE(stores >= 1);
    } else if (shared_size) {
        REQUIRE(barriers >= 5);
        REQUIRE(shared_atomics >= 2);
        REQUIRE(global_atomics >= 1);
        REQUIRE(stores >= 8);
    } else {
        REQUIRE(barriers == 0);
        const auto expected_stores = std::count_if(input.begin(), input.end(), [](const auto& instruction) {
            return instruction.Bits(0, 12) == 0x986;
        });
        REQUIRE(expected_stores >= 1);
        REQUIRE(stores >= expected_stores);
    }
}


TEST_CASE("Native mixed-bank texel fetches retain descriptor coordinates and split channels", "[native-shader]") {
    const u32 dimension = GENERATE(0U, 1U, 2U, 5U);
    const u32 mask = GENERATE(1U, 3U, 7U, 15U);
    const u32 second = mask >= 7 ? 12U : 255U;
    const std::array<Native, 3> input{{
        {{0x03027b6f, 0x01c00800, 0x000003ff, 0}},
        {{0x04107b66, (dimension << 29) | 0x10c00808U, 0x049e0000U | (mask << 8) | second, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == 7);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 handles{}, fetches{};
    std::vector<std::pair<u32, u32>> copies;
    std::vector<u32> channels;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::GetCbufU32) {
            REQUIRE(inst.Arg(0).U32() == 3);
            REQUIRE(inst.Arg(1).U32() == 32);
            ++handles;
        }
        if (inst.GetOpcode() == IR::Opcode::BindlessImageFetch) {
            ++fetches;
            REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{253});
            const auto type = dimension == 0 ? Shader::TextureType::Color1D :
                dimension == 1 ? Shader::TextureType::Color2D :
                dimension == 2 ? Shader::TextureType::Color3D : Shader::TextureType::ColorArray2D;
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == type);
            REQUIRE(inst.Arg(3).U32() == 0);
        }
        if (inst.GetOpcode() == IR::Opcode::CompositeExtractF32x4) channels.push_back(inst.Arg(1).U32());
        if (inst.GetOpcode() == IR::Opcode::SetRegister && !inst.Arg(1).IsImmediate() &&
            inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    }
    REQUIRE(handles == 1);
    REQUIRE(fetches == 1);
    REQUIRE(copies.front() == std::pair<u32, u32>{250, 4});
    if (dimension == 1) REQUIRE(copies[1] == std::pair<u32, u32>{251, 8});
    if (dimension == 2 || dimension == 5) {
        REQUIRE(copies[1] == std::pair<u32, u32>{251, 5});
        REQUIRE(copies[2] == std::pair<u32, u32>{252, 8});
    }
    std::vector<u32> expected_channels;
    for (u32 i = 0; i < 4; ++i) if (mask & (1U << i)) expected_channels.push_back(i);
    REQUIRE(channels == expected_channels);
    for (u32 i = 0; i < expected_channels.size(); ++i)
        REQUIRE(copies[copies.size() - expected_channels.size() + i] ==
                std::pair<u32, u32>{i < 2 ? 16U + i : 12U + i - 2, 250U + i});
}


TEST_CASE("Native mixed-bank samples preserve 2D and cube sampling modes", "[native-shader]") {
    const bool cube = GENERATE(false, true);
    const bool explicit_lod = GENERATE(false, true);
    const bool rgba = GENERATE(false, true);
    const u32 mask = rgba ? 15U : 3U;
    const std::array<Native, 3> input{{
        {{0x03027b6f, 0x01c00800, 0x000003ff, 0}},
        {{0x04107b60, (cube ? 0x70c00808U : 0x30c00808U),
          0x041e0000U | ((cube ? explicit_lod ? 3U : 1U : explicit_lod ? 1U : 0U) << 23) | (mask << 8) | (rgba ? 12U : 255U), 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{}, handles{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::GetCbufU32) {
            REQUIRE(inst.Arg(0).U32() == 3);
            REQUIRE(inst.Arg(1).U32() == 32);
            ++handles;
        }
        if (inst.GetOpcode() == IR::Opcode::BindlessImageSampleExplicitLod ||
            inst.GetOpcode() == IR::Opcode::BindlessImageSampleImplicitLod) {
            REQUIRE(inst.GetOpcode() == (cube || explicit_lod ? IR::Opcode::BindlessImageSampleExplicitLod : IR::Opcode::BindlessImageSampleImplicitLod));
            ++samples;
            REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{cube ? 250U : 253U});
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() ==
                    (cube ? Shader::TextureType::ColorCube : Shader::TextureType::Color2D));
            if (cube && explicit_lod)
                REQUIRE(inst.Arg(2).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{251});
            else if (cube || explicit_lod) REQUIRE(inst.Arg(2).F32() == 0.0f);
        }
    }
    REQUIRE(samples == 1);
    REQUIRE(handles == 1);
}


TEST_CASE("Native zero-high logical shifts preserve bits at every immediate boundary", "[native-shader]") {
    const bool right = GENERATE(false, true);
    const u32 destination = GENERATE(0U, 8U, 12U);
    std::vector<u32> values{0, 1, 0xffffffff, 0x80000000, 0xaaaaaaaa, 0x55555555};
    for (u32 bit = 0; bit < 32; ++bit) values.push_back(1U << bit);
    for (u32 shift = 0; shift <= 32; ++shift) {
        const Native instruction{{0x08007819U | (destination << 16), shift,
                                  0x000006ffU | (right ? 0x1000U : 0), 0}};
        const std::array<Native, 2> input{instruction, VertexTransform.back()};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 value : values) {
            ScalarNativeMachine machine;
            machine.regs.fill(0x12345678);
            machine.regs[8] = value;
            machine.predicates = {true, false, true, false, false, true, true};
            auto expected = machine.regs;
            expected[destination] = shift == 32 ? 0 : right ? value >> shift : value << shift;
            const auto predicates = machine.predicates;
            machine.Execute(block);
            REQUIRE(machine.regs == expected);
            REQUIRE(machine.predicates == predicates);
        }
    }
    for (const Native invalid : {
            Native{{0x08007819, 8, 0x00001609, 0}},
            Native{{0x08007819, 33, 0x000016ff, 0}},
            Native{{0x08007819, 8, 0x000014ff, 0}},
            Native{{0x08007819, 8, 0x00001eff, 0}}}) {
        const std::array<Native, 2> input{invalid, VertexTransform.back()};
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
    }
}


TEST_CASE("Native CTA-strong global loads retain memory ordering around the read", "[native-shader]") {
    const std::array<Native, 2> input{{{{0xff247981, 4, 0x081ead00, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 barriers{}, loads{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::DeviceMemoryBarrier) {
            REQUIRE(loads == barriers);
            ++barriers;
        }
        if (inst.GetOpcode() == IR::Opcode::LoadGlobal128) {
            REQUIRE(barriers == 1);
            ++loads;
        }
    }
    REQUIRE(loads == 1);
    REQUIRE(barriers == 2);
}


TEST_CASE("Native C8 bitwise LUT preserves each bit and predicate output", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x00037212, 1, 0x0782c802, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 a : {0U, 1U, 0xaaaaaaaaU, 0xffffffffU})
        for (u32 b : {0U, 1U, 0x55555555U, 0xffffffffU})
            for (u32 c : {0U, 1U, 0xccccccccU, 0xffffffffU}) {
                ScalarNativeMachine machine;
                machine.regs[0] = a; machine.regs[1] = b; machine.regs[2] = c;
                machine.predicates = {true, false, true, false, true, false, true};
                auto expected = machine.predicates;
                expected[1] = ((a | c) & b) != 0;
                machine.Execute(block);
                REQUIRE(machine.regs[3] == ((a | c) & b));
                REQUIRE(machine.predicates == expected);
            }
}


TEST_CASE("Native extended equality comparisons retain the low-word predicate", "[native-shader]") {
    const bool equal = GENERATE(false, true);
    const u32 comparison = equal ? 2U : 5U;
    const std::array<Native, 3> input{{
        {{0x0000720c, 2, 0x03f00070U | (comparison << 12), 0}},
        {{0x0100720c, 3, 0x03f00100U | (comparison << 12), 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u64 a : {0ULL, 1ULL, 0xffffffffULL, 0x100000000ULL, 0xffffffffffffffffULL})
        for (u64 b : {0ULL, 1ULL, 0xffffffffULL, 0x100000000ULL, 0xffffffffffffffffULL}) {
            ScalarNativeMachine machine;
            machine.regs[0] = static_cast<u32>(a); machine.regs[1] = static_cast<u32>(a >> 32);
            machine.regs[2] = static_cast<u32>(b); machine.regs[3] = static_cast<u32>(b >> 32);
            machine.predicates = {false, true, false, true, false, true, false};
            auto expected = machine.predicates;
            expected[0] = equal ? a == b : a != b;
            machine.Execute(block);
            REQUIRE(machine.predicates == expected);
            REQUIRE(machine.regs[0] == static_cast<u32>(a));
            REQUIRE(machine.regs[1] == static_cast<u32>(a >> 32));
        }
    auto invalid = input;
    // Bit 23 (the accumulator predicate) is a supported form since S9 family 1; combine = 3 is still refused.
    invalid[1].words[2] ^= 0xc00U;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
}


TEST_CASE("Native bindless dimension queries keep handle mip and overlapping destinations", "[native-shader]") {
    const u32 mask = GENERATE(1U, 3U, 8U);
    const std::array<Native, 2> input{{{{0x1c1d7370, 0x08000000, 0xffU | (mask << 8), 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 queries{};
    std::vector<u32> writes, channels;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BindlessImageQueryDimensions) {
            ++queries;
            REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{28});
            REQUIRE(inst.Arg(1).Inst()->Arg(0).Reg() == IR::Reg{29});
            REQUIRE(inst.Arg(2).U1() == (mask != 8));
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) {
            writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
            channels.push_back(inst.Arg(1).Inst()->Arg(1).U32());
        }
    }
    REQUIRE(queries == 1);
    REQUIRE(writes == (mask == 3 ? std::vector<u32>{29, 30} : std::vector<u32>{29}));
    REQUIRE(channels == (mask == 3 ? std::vector<u32>{0, 1} : mask == 8 ? std::vector<u32>{3} : std::vector<u32>{0}));
}


TEST_CASE("Native scalar bindless cube sampling keeps XYZ and the trailing handle", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x28707361, 0x7800002a, 0x041e01ff, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<std::pair<u32, u32>> copies;
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BindlessImageSampleImplicitLod) {
            ++samples;
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorCube);
            REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{250});
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(coords->GetOpcode() == IR::Opcode::CompositeConstructF32x3);
            for (u32 i = 0; i < 3; ++i)
                REQUIRE(coords->Arg(i).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{252 + i});
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    REQUIRE(copies == std::vector<std::pair<u32, u32>>{{252, 40}, {253, 41}, {254, 42}, {250, 43}, {112, 250}});
}


TEST_CASE("Native scalar bindless 2D sampling retains packed offsets and handle aliases", "[native-shader]") {
    const bool offset = GENERATE(false, true);
    const std::array<Native, 2> input{{{{0x1c1e7361, 0x3800001e, 0x041e01ffU | (u32{offset} << 12), 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BindlessImageSampleImplicitLod) {
            ++samples;
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color2D);
            REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{30});
            const auto* coords = inst.Arg(1).Inst();
            for (u32 i = 0; i < 2; ++i)
                REQUIRE(coords->Arg(i).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{28 + i});
            if (offset) {
                const auto* offsets = inst.Arg(3).Inst();
                REQUIRE(offsets->GetOpcode() == IR::Opcode::CompositeConstructU32x2);
                for (u32 i = 0; i < 2; ++i) {
                    const auto* field = offsets->Arg(i).Inst();
                    REQUIRE(field->GetOpcode() == IR::Opcode::BitFieldSExtract);
                    REQUIRE(field->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{31});
                    REQUIRE(field->Arg(1).U32() == i * 4);
                    REQUIRE(field->Arg(2).U32() == 4);
                }
            } else REQUIRE(inst.Arg(3).IsEmpty());
        }
    }
    REQUIRE(samples == 1);
}


TEST_CASE("Native bindless cube sampling retains packed channels and explicit LOD", "[native-shader]") {
    const u32 form = GENERATE(0U, 1U, 2U, 3U, 4U);
    const u32 mask = GENERATE(1U, 3U, 7U, 15U);
    const bool scalar = form < 2;
    const u32 lod = form == 2 ? 3U : form == 1 || form == 4 ? 1U : 0U;
    const u32 second = mask == 7 ? 19U : mask == 15 ? 18U : 255U;
    const std::array<Native, 2> input{{
        {{0x04107361, (scalar ? 0x78000008U : 0x68000008U),
          0x041e0000U | (lod << 23) | (mask << 8) | second, 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<std::pair<u32, u32>> copies;
    std::vector<u32> channels;
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BindlessImageSampleImplicitLod ||
            inst.GetOpcode() == IR::Opcode::BindlessImageSampleExplicitLod) {
            ++samples;
            REQUIRE(inst.GetOpcode() == (lod ? IR::Opcode::BindlessImageSampleExplicitLod : IR::Opcode::BindlessImageSampleImplicitLod));
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorCube);
            REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{250});
            if (lod == 3) REQUIRE(inst.Arg(2).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{251});
            else if (lod == 1) REQUIRE(inst.Arg(2).F32() == 0.0f);
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
        if (inst.GetOpcode() == IR::Opcode::CompositeExtractF32x4) channels.push_back(inst.Arg(1).U32());
    }
    REQUIRE(samples == 1);
    REQUIRE(copies[0] == std::pair<u32, u32>{252, 4});
    REQUIRE(copies[1] == std::pair<u32, u32>{253, 5});
    REQUIRE(copies[2] == std::pair<u32, u32>{254, scalar ? 8U : 6U});
    REQUIRE(copies[3] == std::pair<u32, u32>{250, scalar ? 9U : 8U});
    if (lod == 3) REQUIRE(copies[4] == std::pair<u32, u32>{251, 9});
    std::vector<u32> expected;
    for (u32 i = 0; i < 4; ++i) if (mask & (1U << i)) expected.push_back(i);
    REQUIRE(channels == expected);
    for (u32 i = 0; i < expected.size(); ++i)
        REQUIRE(copies[copies.size() - expected.size() + i] ==
                std::pair<u32, u32>{i < 2 ? 16U + i : second + i - 2, 250U + i});
}


TEST_CASE("Native predicated loop exits retain cleanup and the active reconvergence", "[native-shader]") {
    std::array<Native, 11> input{{
        {{0x27945, 144, 0x03800000, 0}},
        {{0x00007202, 1, 0xf00, 0}},
        {{0x8944, 16, 0x03c00000, 0}},
        {{0x7947, 0xffffffd0, 0x0383ffff, 0}},
        {{0x00057202, 0, 0xf00, 0}},
        {{0x7947, 48, 0x03800000, 0}},
        {{0x00057202, 1, 0xf00, 0}},
        {{0x00057202, 1, 0xf00, 0}},
        {{0x00057202, 1, 0xf00, 0}},
        {{0x27941, 0, 0x03800000, 0}}, VertexTransform.back(),
    }};
    const bool arithmetic = GENERATE(false, true);
    if (arithmetic) {
        input[4] = Native{{0x05057220, 6, 0x00410000, 0}};
        input[6] = Native{{0x05057223, 6, 0x00010007, 0}};
    }
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    auto invalid = input;
    invalid[5].words[1] = 0xffffffe0;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
    // The loop-back branch may also re-enter the reconvergence opener itself (relative -0x40 from instruction 3 reaches
    // instruction 0); that form is no longer a rejection, see "Native predicated loop may re-enter its reconvergence
    // opener" below, which proves it on the Flow CFG.
    // A loop-back target before the start of the program is still rejected ("native branch destination alignment").
    invalid = input;
    invalid[3].words[1] = 0xffffff00;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
    // Swapping the cleanup's MOV R5,R0 (0x202) for the immediate form (0x802) is a different, valid instruction: it
    // lowers to MOV32I R5 with the word-1 immediate, and the IR must write exactly that constant into R5. The
    // arithmetic generation keeps word-2 bits that the immediate form rejects: the FMUL's own (80, 86) are now refused
    // earlier as bits the Mov row does not know, so the case gives it a lane mask other than 0xf (72-75), which the row
    // names and the form refuses (S16.9 M14).
    invalid = input;
    invalid[4].words[0] = 0x00057802;
    if (arithmetic) {
        invalid[4].words[2] = 0x00000700;
        REQUIRE(Shader::Ampere::LowerToMaxwell(invalid).error == "native MOV modifiers");
    } else {
        const auto immediate = Shader::Ampere::LowerToMaxwell(invalid);
        REQUIRE(immediate);
        const u64 word = immediate.instructions.at(immediate.source_instruction_offsets[4]);
        REQUIRE(Shader::Maxwell::Decode(word) == Shader::Maxwell::Opcode::MOV32I);
        Shader::ObjectPool<IR::Inst> immediate_pool;
        IR::Block immediate_block{immediate_pool};
        EmptyEnvironment immediate_env;
        Shader::Degradations immediate_visitor_degradations;
        Shader::Maxwell::TranslatorVisitor immediate_visitor{immediate_env, immediate_block, immediate_visitor_degradations};
        immediate_visitor.MOV32I(word);
        u32 immediate_writes = 0;
        for (const auto& inst : immediate_block.Instructions()) {
            if (inst.GetOpcode() != IR::Opcode::SetRegister) continue;
            ++immediate_writes;
            REQUIRE(inst.Arg(0).Reg() == IR::Reg::R5);
            REQUIRE(inst.Arg(1).IsImmediate());
            REQUIRE(inst.Arg(1).U32() == input[4].words[1]);
        }
        REQUIRE(immediate_writes == 1);
    }
    std::vector<u64> code(0x50 / 8);
    for (const u64 word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class LoopEnvironment final : public EmptyEnvironment {
    public:
        explicit LoopEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    INFO(cfg.Dot());
    const auto location = [&](u32 index) {
        const u32 offset = lowered.source_instruction_offsets[index];
        return Shader::Maxwell::Location{0x50 + offset * 8 + ((offset + 1) / 3) * 8};
    };
    for (bool initial : {false, true}) {
        bool predicate = initial, cleaned{}, joined{}, exited{}, repeated{};
        const auto* block = &*cfg.Functions().front().blocks.begin();
        for (u32 step = 0; step < 32 && block; ++step) {
            if (block->begin == location(3)) { repeated = true; predicate = false; }
            cleaned |= block->Contains(location(4));
            if (block->begin == location(9)) {
                joined = true;
                REQUIRE(block->stack.Peek(Shader::Maxwell::Flow::Token::SSY).has_value());
                REQUIRE(block->branch_true != nullptr);
                REQUIRE(block->branch_true->begin == location(10));
                REQUIRE_FALSE(block->branch_true->stack.Peek(Shader::Maxwell::Flow::Token::SSY).has_value());
            }
            if (block->end_class == Shader::Maxwell::Flow::EndClass::Exit) { exited = true; break; }
            const auto [pred, inverted] = block->cond.GetPred();
            REQUIRE(block->cond.GetFlowTest() == IR::FlowTest::T);
            REQUIRE((pred == IR::Pred::P0 || pred == IR::Pred::PT));
            block = ((pred == IR::Pred::PT || predicate) != inverted) ? block->branch_true : block->branch_false;
        }
        REQUIRE(exited);
        REQUIRE(cleaned);
        REQUIRE(joined);
        REQUIRE(repeated == initial);
    }
}


TEST_CASE("Native shared atomic extrema retain unsigned values and optional old results", "[native-shader]") {
    const bool minimum = GENERATE(false, true);
    const bool discard = GENERATE(false, true);
    const std::array<Native, 2> input{{{{discard ? 0xffff738cU : 0xff05738cU, 0x801,
        minimum ? 0x00800000U : 0x01000000U, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 old : {0U, 1U, 0x80000000U, 0xffffffffU})
        for (u32 value : {0U, 1U, 0x80000000U, 0xffffffffU}) {
            ScalarNativeMachine machine;
            machine.shared[8] = old;
            machine.regs[1] = value;
            machine.regs[5] = 0x12345678;
            machine.Execute(block);
            REQUIRE(machine.shared[8] == (minimum ? std::min(old, value) : std::max(old, value)));
            REQUIRE(machine.regs[1] == value);
            REQUIRE(machine.regs[5] == (discard ? 0x12345678U : old));
        }
    auto guarded = input;
    guarded[0].words[0] = (guarded[0].words[0] & ~0xf000U) | 0x3000;
    const auto lowered = Shader::Ampere::LowerToMaxwell(guarded);
    REQUIRE(lowered);
    REQUIRE(Shader::Maxwell::Instruction{lowered.instructions.front()}.Pred().index == 3);
}


TEST_CASE("Texture handle tracking cannot substitute a buffer address for loaded data", "[native-shader]") {
    const u32 mode = GENERATE(0U, 1U, 2U, 3U, 4U);
    class HandleEnvironment final : public EmptyEnvironment {
    public:
        u32 reads{};
        u32 ReadCbufValue(u32 bank, u32 offset) override {
            ++reads;
            REQUIRE(bank == 0);
            REQUIRE(offset == 0x510);
            return 7;
        }
        Shader::TextureType ReadTextureType(u32 handle) override {
            REQUIRE(handle == 7);
            return Shader::TextureType::Color2D;
        }
    } env;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    const IR::U32 pointer{ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x510U))};
    IR::U32 handle = pointer;
    const auto storage_load = [&](IR::Opcode opcode) {
        const auto it = block.PrependNewInst(block.end(), opcode, {ir.Imm32(0U), pointer});
        return IR::Value{&*it};
    };
    if (mode == 1 || mode == 4) handle = IR::U32{storage_load(IR::Opcode::LoadStorage32)};
    if (mode == 2) handle = IR::U32{ir.CompositeExtract(storage_load(IR::Opcode::LoadStorage64), 0)};
    if (mode == 3) {
        const IR::U64 address{ir.PackUint2x32(ir.CompositeConstruct(pointer, ir.Imm32(0x19U)))};
        handle = ir.LoadGlobal32(address);
    }
    if (mode == 4) handle = ir.BitwiseOr(handle, pointer);
    IR::TextureInstInfo info{};
    info.type.Assign(Shader::TextureType::Color2D);
    (void)ir.ImageSampleImplicitLod(handle, ir.CompositeConstruct(ir.Imm32(0.0f), ir.Imm32(0.0f)), {}, {}, {}, info);
    IR::Program program;
    program.blocks.push_back(&block);
    program.post_order_blocks.push_back(&block);
    Shader::HostTranslateInfo host;
    if (mode == 0) {
        REQUIRE_NOTHROW(Shader::Optimization::TexturePass(env, program, host));
        REQUIRE(program.info.texture_descriptors.size() == 1);
        REQUIRE(program.info.texture_descriptors[0].cbuf_index == 0);
        REQUIRE(program.info.texture_descriptors[0].cbuf_offset == 0x510);
        REQUIRE(env.reads == 1);
    } else {
        REQUIRE_THROWS_AS(Shader::Optimization::TexturePass(env, program, host), Shader::NotImplementedException);
        REQUIRE(env.reads == 0);
    }
}


namespace {
// S13.43 item 1: the record index of a buffer-backed table reaches the sampling instruction through UMin(index, count - 1),
// count being the elements of the instruction's descriptor. Gives the index under the clamp.
IR::Value TableIndex(const IR::Inst& inst, const Shader::Info& info) {
    const auto* clamp = inst.Arg(0).Resolve().TryInstRecursive();
    REQUIRE(clamp);
    REQUIRE(clamp->GetOpcode() == IR::Opcode::UMin32);
    const auto& desc = info.texture_descriptors.at(inst.Flags<IR::TextureInstInfo>().descriptor_index);
    REQUIRE(clamp->Arg(1).IsImmediate());
    REQUIRE(clamp->Arg(1).U32() == desc.count - 1);
    return clamp->Arg(0).Resolve();
}
} // namespace

TEST_CASE("Buffer-backed texture arrays retain record indices and root descriptor bounds", "[native-shader]") {
    const bool decomposed = GENERATE(false, true);
    const bool constant_index = GENERATE(false, true);
    const bool query = GENERATE(false, true);
    const u32 failure = GENERATE(0U, 1U, 2U, 3U, 4U);
    class BufferEnvironment final : public EmptyEnvironment {
    public:
        u32 size{40960};
        u32 high{};
        u32 ReadCbufValue(u32 bank, u32 offset) override {
            REQUIRE(bank == 0);
            if (offset == 0x518) return size;
            REQUIRE(offset == 0x51c);
            return high;
        }
        Shader::TextureType ReadTextureType(u32) override {
            FAIL("A buffer address must not be resolved as a texture handle");
            return {};
        }
    } env;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    const IR::U32 index = constant_index ? ir.Imm32(4U) : ir.GetReg(IR::Reg::R1);
    const auto constant = [&](u32 value) { return ir.Imm32(value); };
    IR::U32 product = ir.IMul(index, constant(160));
    if (decomposed) {
        const auto low = ir.BitFieldExtract(index, constant(0), constant(16));
        const auto high = ir.BitFieldExtract(index, constant(16), constant(16));
        product = ir.IAdd(ir.ShiftLeftLogical(ir.IAdd(ir.IMul(low, constant(0)), ir.IMul(high, constant(160))), constant(16)),
                         ir.IMul(low, constant(160)));
    }
    const IR::U32 pointer{ir.CompositeExtract(ir.GetCbuf(constant(0), constant(0x510), 64, false), 0)};
    const auto relative = ir.IAdd(product, constant(152));
    const auto offset = ir.ISub(ir.IAdd(pointer, relative), ir.BitwiseAnd(ir.GetCbuf(constant(0), constant(0x510)), constant(0xfffffff0)));
    const auto load = block.PrependNewInst(block.end(), IR::Opcode::LoadStorage64, {constant(0), offset});
    const IR::U32 handle{ir.CompositeExtract(IR::Value{&*load}, 0)};
    IR::TextureInstInfo flags{};
    flags.type.Assign(Shader::TextureType::ColorCube);
    const auto coordinates = ir.CompositeConstruct(ir.Imm32(0.0f), ir.Imm32(1.0f), ir.Imm32(0.0f));
    if (query) {
        const auto dimensions = ir.ImageQueryDimension(handle, constant(0), ir.Imm1(true));
        ir.SetReg(IR::Reg::R2, IR::U32{ir.CompositeExtract(dimensions, 0)});
    } else {
        (void)ir.ImageSampleExplicitLod(handle, coordinates, ir.Imm32(0.0f), {}, flags);
    }
    IR::Program program;
    program.stage = Shader::Stage::Fragment;
    program.blocks.push_back(&block);
    program.post_order_blocks.push_back(&block);
    program.info.storage_buffers_descriptors.push_back({0, 0x510, 1, false});
    const auto tracked = Shader::Optimization::BufferTexture::Track(handle, program.info);
    REQUIRE(tracked);
    REQUIRE(tracked->index.Resolve() == index.Resolve());
    REQUIRE(tracked->stride == 160);
    REQUIRE(tracked->offset == 152);
    Shader::HostTranslateInfo host;
    host.ApplyDescriptorLimitPolicy();
    host.support_buffer_texture_handles = true;
    if (failure == 1) env.size -= 1;
    if (failure == 2) env.high = 1;
    if (failure == 3) host.max_per_stage_descriptor_sampled_images = 255;
    if (failure == 4) host.support_buffer_texture_handles = false;
    // S13c: a constant index is the same for the whole draw, so it is one record read at each draw and the size of the
    // table (read here as a failing word, a size that is not a multiple, a limit) is not looked at.
    // S13d (S13.43 item 3): a size that is not a multiple of the stride is a table of the records whose handle fits in it,
    // 256 here (the last handle ends at byte 255 * 160 + 156 = 40956).
    const bool refused = failure == 4 || (!constant_index && (failure == 2 || failure == 3));
    if (refused) {
        REQUIRE_THROWS_AS(Shader::Optimization::TexturePass(env, program, host), Shader::NotImplementedException);
    } else {
        REQUIRE_NOTHROW(Shader::Optimization::TexturePass(env, program, host));
        REQUIRE(program.info.texture_descriptors.size() == 1);
        const auto& desc = program.info.texture_descriptors.front();
        REQUIRE(desc.cbuf_index == 0);
        REQUIRE(desc.cbuf_offset == 0x510);
        REQUIRE(desc.buffer_source.enabled);
        REQUIRE(desc.buffer_source.offset == 152);
        REQUIRE(desc.buffer_source.stride == 160);
        REQUIRE(desc.buffer_source.width_query == query);
        if (constant_index) {
            REQUIRE(desc.count == 1);
            REQUIRE(desc.index_program == 0);
            REQUIRE(program.info.index_programs.size() == 1);
            REQUIRE(desc.buffer_source.size == 0);
            for (const auto& inst : block.Instructions()) {
                if (inst.GetOpcode() == IR::Opcode::ImageSampleExplicitLod || inst.GetOpcode() == IR::Opcode::ImageQueryDimensions)
                    REQUIRE(inst.Arg(0).IsEmpty());
            }
        } else {
            REQUIRE(desc.count == 256);
            REQUIRE(desc.index_program == ~0U);
            REQUIRE(desc.buffer_source.size == (failure == 1 ? 40959U : 40960U));
            for (const auto& inst : block.Instructions()) {
                if (inst.GetOpcode() == IR::Opcode::ImageSampleExplicitLod || inst.GetOpcode() == IR::Opcode::ImageQueryDimensions)
                    REQUIRE(TableIndex(inst, program.info) == index.Resolve());
            }
        }
    }
}


TEST_CASE("Buffer texture choices preserve their select and Phi indices", "[native-shader]") {
    const bool phi_choice = GENERATE(false, true);
    const u32 invalid = GENERATE(0U, 1U, 2U);
    class RootEnvironment final : public EmptyEnvironment {
    public:
        u32 ReadCbufValue(u32 bank, u32 offset) override {
            REQUIRE(bank == 0);
            if (offset == 0x518) return 40960;
            REQUIRE(offset == 0x51c);
            return 0;
        }
    } env;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block left{pool}, right{pool}, merge{pool};
    IR::Value first_index, second_index;
    const auto make_handle = [&](IR::Block& block, IR::Reg reg, u32 field, IR::Value& original_index) {
        IR::IREmitter ir{block};
        const auto pointer = ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x510U));
        const auto index = ir.GetReg(reg);
        original_index = index;
        const auto relative = ir.IAdd(ir.IMul(index, ir.Imm32(160U)), ir.Imm32(field));
        const auto offset = ir.ISub(ir.IAdd(pointer, relative), ir.BitwiseAnd(pointer, ir.Imm32(0xfffffff0U)));
        const auto load = block.PrependNewInst(block.end(), IR::Opcode::LoadStorage64, {ir.Imm32(0U), offset});
        return IR::U32{ir.CompositeExtract(IR::Value{&*load}, 0)};
    };
    const auto first = make_handle(left, IR::Reg::R1, 152, first_index);
    const auto second = make_handle(phi_choice ? right : left, IR::Reg::R2, invalid == 2 ? 144 : 152, second_index);
    IR::IREmitter ir{merge};
    IR::IREmitter other_ir{phi_choice ? right : merge};
    const IR::U32 other = invalid == 1 ? other_ir.GetReg(IR::Reg::R8) : second;
    IR::U32 handle;
    if (phi_choice) {
        const auto phi = merge.PrependNewInst(merge.begin(), IR::Opcode::Phi);
        phi->SetFlags(IR::Type::U32);
        phi->AddPhiOperand(&left, first);
        phi->AddPhiOperand(&right, other);
        handle = IR::U32{IR::Value{&*phi}};
    } else handle = IR::U32{ir.Select(ir.GetPred(IR::Pred::P0), first, other)};
    IR::TextureInstInfo flags{};
    flags.type.Assign(Shader::TextureType::ColorCube);
    (void)ir.ImageSampleExplicitLod(handle,
        ir.CompositeConstruct(ir.Imm32(0.0f), ir.Imm32(1.0f), ir.Imm32(0.0f)), ir.Imm32(0.0f), {}, flags);
    IR::Program program;
    program.stage = Shader::Stage::Fragment;
    program.blocks = {&left, &right, &merge};
    program.post_order_blocks = {&merge, &right, &left};
    program.info.storage_buffers_descriptors.push_back({0, 0x510, 1, false});
    Shader::HostTranslateInfo host;
    host.ApplyDescriptorLimitPolicy();
    host.support_buffer_texture_handles = true;
    if (invalid) REQUIRE_THROWS_AS(Shader::Optimization::TexturePass(env, program, host), Shader::NotImplementedException);
    else {
        REQUIRE_NOTHROW(Shader::Optimization::TexturePass(env, program, host));
        u32 samples{};
        for (const auto& inst : merge.Instructions()) if (inst.GetOpcode() == IR::Opcode::ImageSampleExplicitLod) {
            ++samples;
            const auto* choice = TableIndex(inst, program.info).InstRecursive();
            REQUIRE(choice->GetOpcode() == (phi_choice ? IR::Opcode::Phi : IR::Opcode::SelectU32));
            if (phi_choice) {
                REQUIRE(choice->PhiBlock(0) == &left);
                REQUIRE(choice->PhiBlock(1) == &right);
                REQUIRE(choice->Arg(0).Resolve() == first_index.Resolve());
                REQUIRE(choice->Arg(1).Resolve() == second_index.Resolve());
            } else {
                REQUIRE(choice->Arg(0).InstRecursive()->GetOpcode() == IR::Opcode::GetPred);
                REQUIRE(choice->Arg(1).Resolve() == first_index.Resolve());
                REQUIRE(choice->Arg(2).Resolve() == second_index.Resolve());
            }
        }
        REQUIRE(samples == 1);
    }
}


TEST_CASE("Native uniform comparisons and selects preserve independent predicate banks", "[native-shader]") {
    const std::array<Native, 7> input{{
        {{0x09057891, 0x40, 0x0f8e303f, 0}},
        {{0x0500728c, 7, 0x0bf21070, 0}},
        {{0x05057287, 7, 0x08800000, 0}},
        {{0x05057290, 7, 0x0fffe13f, 0}},
        {{0x0400728c, 6, 0x0bf01070, 0}},
        {{0x04047287, 6, 0x08000000, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 width : {100U, 256U}) {
        ScalarNativeMachine machine;
        machine.regs[225] = 2;
        machine.regs[223] = width;
        machine.regs[220] = 40;
        machine.regs[222] = 32;
        for (u32 p = 0; p < 7; ++p) machine.predicates[p] = (p & 1) != 0;
        const auto original = machine.predicates;
        machine.Execute(block);
        REQUIRE(machine.regs[221] == width - std::min(192U, width));
        REQUIRE(machine.regs[220] == 32);
        REQUIRE(((machine.regs[239] & 0x20) != 0) == (192U < width));
        REQUIRE((machine.regs[239] & 0x40) == 0);
        REQUIRE(machine.predicates == original);
    }
}


TEST_CASE("Native global stores carry a register offset into the high address word", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x02007986, 9, 0x0810a906, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[222] = 0xfffffff0;
    machine.regs[223] = 0x21;
    machine.regs[2] = 0x30;
    machine.regs[9] = 0xdeadbeef;
    machine.Execute(block);
    REQUIRE(machine.global == std::unordered_map<u64, u32>{{0x2200000020ULL, 0xdeadbeef}});
}


TEST_CASE("Native high LEA adds the base after unsigned scaling", "[native-shader]") {
    const bool uniform = GENERATE(false, true);
    const bool signed_scale = GENERATE(false, true);
    std::array<Native, 2> input{{
        {{0x00007211, 1, 0x078ff8ff, 0}},
        VertexTransform.back(),
    }};
    if (uniform) {
        input[0].words[0] = 0x7c11;
        input[0].words[1] = 4;
        input[0].words[2] |= 0x08000000;
    }
    if (signed_scale) input[0].words[2] |= 0x200;
    const u32 shift = GENERATE(0U, 1U, 16U, 28U, 31U);
    input[0].words[2] = (input[0].words[2] & ~(31U << 11)) | (shift << 11);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 value : {0U, 1U, 0x80000000U, 0xffffffffU}) {
        for (u32 base : {0U, 1U, 0xffffffffU}) {
            ScalarNativeMachine machine;
            machine.regs[0] = value;
            machine.regs[uniform ? 220 : 1] = base;
            machine.Execute(block);
            const u64 extended = signed_scale ? static_cast<u64>(static_cast<s64>(static_cast<s32>(value))) : u64{value};
            REQUIRE(machine.regs[0] == static_cast<u32>((extended << shift) >> 32) + base);
        }
    }
}


TEST_CASE("Native LEA predicate carry reaches the high pointer word", "[native-shader]") {
    const std::array<Native, 4> input{{
        {{0x00007a11, 0x800, 0x078010ff, 0}},
        {{0xff017a10, 0x900, 0x007fe4ff, 0}},
        {{0x00007386, 7, 0x0010a900, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 base : {0x100U, 0xfffffff0U}) {
        ScalarNativeMachine machine;
        machine.regs[0] = 8;
        machine.regs[7] = 0x12345678;
        machine.constants[0x20] = base;
        machine.constants[0x24] = 0x21;
        machine.Execute(block);
        REQUIRE(machine.global == std::unordered_map<u64, u32>{{(u64{0x21} << 32) + base + 32, 0x12345678}});
    }
}


TEST_CASE("Native shared atomics and barriers retain real shared-memory effects", "[native-shader]") {
    const std::array<Native, 6> input{{
        {{0x03007388, 0x407, 0x4800, 0}},
        {{0x03097984, 0x400, 0x4800, 0}},
        {{0xff0a738c, 0x7fc09, 0, 0}},
        {{0x00007992, 0, 0x5000, 0}},
        {{0x00007b1d, 0, 0, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[3] = 3;
    machine.regs[7] = 5;
    machine.shared[0x7fc] = 100;
    machine.Execute(block);
    REQUIRE(machine.shared.at(16) == 5);
    REQUIRE(machine.shared.at(0x7fc) == 105);
    REQUIRE(machine.regs[10] == 100);
    REQUIRE(machine.workgroup_barriers == 1);
    REQUIRE(machine.device_barriers == 1);
}


TEST_CASE("Native uniform high shifts and multiply operands retain numeric values", "[native-shader]") {
    std::array<Native, 7> input{{
        {{0x00057882, 123, 0, 0}},
        {{0x3f047899, 5, 0x08010605, 0}},
        {{0x05057899, 5, 0x0800063f, 0}},
        {{0x01027c24, 5, 0x0f8e0202, 0}},
        {{0x00007c17, 4, 0x0b800200, 0}},
        {{0x000a7424, 4, 0x078e0205, 0}},
        VertexTransform.back(),
    }};
    for (u32 value : {0U, 1U, 123U, 0x07ffffffU, 0xffffffffU}) {
        input[0].words[1] = value;
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        ScalarNativeMachine machine;
        machine.regs[0] = 5000;
        machine.regs[1] = 11;
        machine.regs[2] = 7;
        machine.regs[5] = 3;
        machine.Execute(block);
        const u32 shifted = value << 5;
        const u32 minimum = static_cast<u32>(std::min(5000, static_cast<s32>(shifted)));
        REQUIRE(machine.regs[220] == shifted);
        REQUIRE(machine.regs[221] == shifted);
        REQUIRE(machine.regs[2] == 11U * shifted + 7);
        REQUIRE(machine.regs[0] == minimum);
        REQUIRE(machine.regs[10] == minimum * 3U + 4);
    }
}


TEST_CASE("Native uniform immediate multiply preserves wraparound and aliased operands", "[native-shader]") {
    const u32 multiplier = GENERATE(0U, 1U, 5U, 48U, 0xffffffffU);
    const std::array<Native, 2> input{{
        {{0x040478a4, multiplier, 0x0f8e023f, 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 value : {0U, 1U, 123U, 0x80000000U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[220] = value;
        machine.regs[221] = 0xcafebeef;
        machine.predicates.fill(true);
        machine.Execute(block);
        REQUIRE(machine.regs[220] == value * multiplier);
        REQUIRE(machine.regs[221] == 0xcafebeef);
        REQUIRE(std::ranges::all_of(machine.predicates, [](bool p) { return p; }));
    }
}


TEST_CASE("Native integer absolute values preserve the minimum integer and source aliases", "[native-shader]") {
    const u32 destination = GENERATE(5U, 17U);
    const std::array<Native, 2> input{{
        {{0x7213U | (destination << 16), 17, 0, 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 bits : {0U, 1U, 0xffffffffU, 0x80000000U, 0x7fffffffU, 0xfedcba98U}) {
        ScalarNativeMachine machine;
        machine.regs[17] = bits;
        machine.regs[18] = 0x12345678;
        machine.Execute(block);
        const u32 expected = bits & 0x80000000U ? 0U - bits : bits;
        REQUIRE(machine.regs[destination] == expected);
        REQUIRE(machine.regs[17] == (destination == 17 ? expected : bits));
        REQUIRE(machine.regs[18] == 0x12345678);
    }
}


TEST_CASE("Native constant integer absolute values preserve signed boundaries", "[native-shader]") {
    const u32 destination = GENERATE(5U, 17U);
    const std::array<Native, 2> input{{
        {{0x7a13U | (destination << 16), 0x00c00100, 0, 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 bits : {0U, 1U, 0xffffffffU, 0x80000000U, 0x7fffffffU, 0xfedcba98U}) {
        ScalarNativeMachine machine;
        machine.constants[(u64{3} << 32) | 4] = bits;
        machine.regs[18] = 0x12345678;
        machine.Execute(block);
        REQUIRE(machine.regs[destination] == ((bits & 0x80000000U) ? 0U - bits : bits));
        REQUIRE(machine.regs[18] == 0x12345678);
    }
    for (const Native invalid : {
             Native{{0x00057a13, 0x00c00140, 0, 0}}, // Unaligned constant address.
             Native{{0x00057a13, 0x40c00100, 0, 0}}, // Unsupported source modifier.
             // A reserved source register (24) and a word-2 bit (64), the two before, are now refused earlier as bits
             // the IAbs row does not know (S16.9 M14); the negation and the uniform marker are row bits the form refuses.
             Native{{0x00057a13, 0x80c00100, 0, 0}},           // Unsupported negation.
             Native{{0x00057a13, 0x00c00100, 0x08000000, 0}}}) { // Uniform marker on the constant form.
        const std::array<Native, 2> rejected{{invalid, VertexTransform.back()}};
        REQUIRE(Shader::Ampere::LowerToMaxwell(rejected).error == "native integer absolute mode");
    }
}


TEST_CASE("Native uniform integer absolute values preserve signed boundaries", "[native-shader]") {
    // IABS R79, UR4, from a Donkey Kong Bananza draw shader. UR4 lives in R220.
    const u32 destination = GENERATE(5U, 79U);
    const std::array<Native, 2> input{{
        {{0x7c13U | (destination << 16), 4, 0x08000000, 0x000fe200}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 bits : {0U, 1U, 0xffffffffU, 0x80000000U, 0x7fffffffU, 0xfedcba98U}) {
        ScalarNativeMachine machine;
        machine.regs[220] = bits;
        machine.regs[18] = 0x12345678;
        machine.Execute(block);
        REQUIRE(machine.regs[destination] == ((bits & 0x80000000U) ? 0U - bits : bits));
        REQUIRE(machine.regs[220] == bits);
        REQUIRE(machine.regs[18] == 0x12345678);
    }
    for (const Native invalid : {
             Native{{0x00057c13, 0x00000004, 0, 0}},          // Uniform form without its marker.
             Native{{0x00057c13, 0x40000004, 0x08000000, 0}}, // Unsupported source modifier.
             // A reserved source register (24), the case before, is now refused earlier as a bit the IAbs row does not
             // know (S16.9 M14); the negation is a row bit the form refuses.
             Native{{0x00057c13, 0x80000004, 0x08000000, 0}}}) { // Unsupported negation.
        const std::array<Native, 2> rejected{{invalid, VertexTransform.back()}};
        REQUIRE(Shader::Ampere::LowerToMaxwell(rejected).error == "native integer absolute mode");
    }
}


TEST_CASE("Native predicate AND with an inverted aliased input preserves other predicates", "[native-shader]") {
    const std::array<Native, 2> input{{
        {{0x781c, 0, 0x00f20170, 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (bool p0 : {false, true}) for (bool p1 : {false, true}) {
        ScalarNativeMachine machine;
        for (u32 i = 0; i < 7; ++i) machine.predicates[i] = (i & 1) != 0;
        machine.predicates[0] = p0;
        machine.predicates[1] = p1;
        auto expected = machine.predicates;
        expected[1] = p0 && !p1;
        machine.Execute(block);
        REQUIRE(machine.predicates == expected);
    }
}


TEST_CASE("Native bit reversal and register shifts preserve FFT indexing", "[native-shader]") {
    const std::array<Native, 6> input{{
        {{0x00037301, 19, 0, 0}},
        {{0x03017211, 255, 0x078f50ff, 0}},
        {{0xff087219, 4, 0x00011613, 0}},
        {{0x0f0f7219, 12, 0x00000eff, 0}},
        {{0xff047224, 255, 0x078e0a0c, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 shift : {0U, 1U, 10U, 31U, 32U, 33U, 63U}) {
        ScalarNativeMachine machine;
        machine.regs[19] = 0x12345678;
        machine.regs[4] = shift;
        machine.regs[12] = shift;
        machine.regs[15] = 0x9abcdef0;
        machine.Execute(block);
        REQUIRE(machine.regs[3] == 0x1e6a2c48);
        REQUIRE(machine.regs[1] == (0x1e6a2c48U >> 22));
        REQUIRE(machine.regs[8] == (shift < 32 ? 0x12345678U >> shift : 0));
        REQUIRE(machine.regs[15] == (0x9abcdef0U << (shift & 31)));
        REQUIRE(machine.regs[4] == 0U - shift);
    }
}


TEST_CASE("Native constant shift counts wrap at the word width", "[native-shader]") {
    const std::array<Native, 2> input{{
        {{0xff097a19, 0x01003500, 0x00011e0a, 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 shift : {0U, 1U, 10U, 31U, 32U, 33U, 63U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[10] = 0xfedcba98;
        machine.constants[(u64{4} << 32) | 0xd4] = shift;
        machine.Execute(block);
        REQUIRE(machine.regs[9] == (0xfedcba98U >> (shift & 31)));
        REQUIRE(machine.regs[10] == 0xfedcba98);
    }
}


TEST_CASE("Native global vector loads preserve both address words and each result channel", "[native-shader]") {
    const bool pair = GENERATE(false, true);
    const u32 offset = GENERATE(0U, 16U, 0xfffff0U);
    const u32 destination = GENERATE(8U, 16U);
    const std::array<Native, 2> input{{
        {{0x08007381U | (destination << 16), offset << 8, pair ? 0x001e8b00U : 0x001e8d00U, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<u32> reads, writes, channels;
    u32 loads{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::GetRegister) reads.push_back(static_cast<u32>(inst.Arg(0).Reg()));
        if (inst.GetOpcode() == (pair ? IR::Opcode::LoadGlobal64 : IR::Opcode::LoadGlobal128)) {
            ++loads;
            const auto* address = inst.Arg(0).Inst();
            REQUIRE(address->GetOpcode() == IR::Opcode::IAdd64);
            REQUIRE(address->Arg(1).U64() == static_cast<u64>(static_cast<s64>(static_cast<s32>(offset << 8) >> 8)));
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) {
            writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
            const auto* extract = inst.Arg(1).Inst();
            REQUIRE(extract->GetOpcode() == (pair ? IR::Opcode::CompositeExtractU32x2 : IR::Opcode::CompositeExtractU32x4));
            channels.push_back(extract->Arg(1).U32());
        }
    }
    REQUIRE(loads == 1);
    std::ranges::sort(reads);
    REQUIRE(reads == std::vector<u32>{8, 9});
    REQUIRE(writes == (pair ? std::vector<u32>{destination, destination + 1} : std::vector<u32>{destination, destination + 1, destination + 2, destination + 3}));
    REQUIRE(channels == (pair ? std::vector<u32>{0, 1} : std::vector<u32>{0, 1, 2, 3}));
    auto invalid = input;
    invalid[0].words[0] |= 1U << 24;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
}


TEST_CASE("Native shared atomic OR retains the shared offset and source bits", "[native-shader]") {
    const std::array<Native, 2> input{{
        {{0xffff738c, 0x6807, 0x03000000, 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 initial : {0U, 0x12345678U, 0xffffffffU}) {
        for (u32 operand : {0U, 0x87654321U, 0xffffffffU}) {
            ScalarNativeMachine machine;
            machine.regs[7] = operand;
            machine.shared[0x68] = initial;
            machine.Execute(block);
            REQUIRE(machine.shared.at(0x68) == (initial | operand));
            REQUIRE(machine.regs[7] == operand);
        }
    }
}


TEST_CASE("Native immediate high-word shifts preserve wrapped and clamped bit masks", "[native-shader]") {
    const bool wrap = GENERATE(false, true);
    const u32 value = GENERATE(1U, 0x87654321U, 0xffffffffU);
    const std::array<Native, 2> input{{
        {{0xff057419, value, 0x00010603U | (u32{wrap} << 11), 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 shift : {0U, 1U, 10U, 31U, 32U, 33U, 63U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[3] = shift;
        machine.Execute(block);
        REQUIRE(machine.regs[5] == (wrap ? (value << (shift & 31)) :
                                             (shift < 32 ? value << shift : 0U)));
        REQUIRE(machine.regs[3] == shift);
    }
}


TEST_CASE("Native scalar global loads retain address carry and signed offsets", "[native-shader]") {
    const u32 offset = GENERATE(0U, 16U, 0xfffff0U);
    const std::array<Native, 2> input{{
        {{0x001d7381, offset << 8, 0x001e8900, 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[0] = 0xfffffff8;
    machine.regs[1] = 0x21;
    const u64 displacement = static_cast<u64>(static_cast<s64>(static_cast<s32>(offset << 8) >> 8));
    machine.global[0x21fffffff8ULL + displacement] = 0x87654321;
    machine.Execute(block);
    REQUIRE(machine.regs[29] == 0x87654321);
    REQUIRE(machine.regs[0] == 0xfffffff8);
    REQUIRE(machine.regs[1] == 0x21);
}


TEST_CASE("Native global loads combine a uniform pointer with the scalar byte displacement", "[native-shader]") {
    const bool wide_offset = GENERATE(false, true);
    const u32 offset = GENERATE(0U, 16U, 0xfffff0U);
    const u32 source = wide_offset ? 32U : 33U;
    const std::array<Native, 2> input{{
        {{0x001d7981U | (source << 24), 4U | (offset << 8),
          0x081e8900U | (u32{wide_offset} << 26), 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[220] = 0xfffffff8;
    machine.regs[221] = 0x21;
    machine.regs[32] = 16;
    machine.regs[33] = wide_offset ? 1 : 16;
    const u64 displacement = static_cast<u64>(static_cast<s64>(static_cast<s32>(offset << 8) >> 8));
    machine.global[0x21fffffff8ULL + (wide_offset ? 0x100000010ULL : 16ULL) + displacement] = 0x87654321;
    machine.Execute(block);
    REQUIRE(machine.regs[29] == 0x87654321);
    REQUIRE(machine.regs[220] == 0xfffffff8);
    REQUIRE(machine.regs[221] == 0x21);
    REQUIRE(machine.regs[source] == 16);
}


TEST_CASE("Native paired shared values keep both words under scaled addressing", "[native-shader]") {
    const std::array<Native, 3> input{{
        {{0x13007388, 4, 0x8a00, 0}},
        {{0x13027984, 0, 0x8a00, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[19] = 17;
    machine.regs[4] = 0x12345678;
    machine.regs[5] = 0x9abcdef0;
    machine.Execute(block);
    REQUIRE(machine.shared.at(17 * 8) == 0x12345678);
    REQUIRE(machine.shared.at(17 * 8 + 4) == 0x9abcdef0);
    REQUIRE(machine.regs[2] == 0x12345678);
    REQUIRE(machine.regs[3] == 0x9abcdef0);
}


TEST_CASE("Native formatted surface stores retain coordinates channels and descriptor", "[native-shader]") {
    const bool strong = GENERATE(false, true);
    const std::array<Native, 2> input{{{{0x00007b9b, 0x60000a04, strong ? 0x0010af00U : 0x00100f00U, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 writes{}, barriers{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::DeviceMemoryBarrier) {
            REQUIRE(barriers == writes);
            ++barriers;
        }
        if (inst.GetOpcode() == IR::Opcode::BoundImageWrite) {
        REQUIRE(barriers == static_cast<u32>(strong));
        REQUIRE(inst.Arg(0).U32() == 40);
        const auto info = inst.Flags<IR::TextureInstInfo>();
        REQUIRE(info.type.Value() == Shader::TextureType::Color2D);
        const auto* coordinates = inst.Arg(1).Inst();
        REQUIRE(coordinates->Arg(0).Inst()->Arg(0).Reg() == IR::Reg::R0);
        REQUIRE(coordinates->Arg(1).Inst()->Arg(0).Reg() == IR::Reg::R1);
        const auto* color = inst.Arg(2).Inst();
        for (u32 component = 0; component < 4; ++component)
            REQUIRE(static_cast<u32>(color->Arg(component).Inst()->Arg(0).Reg()) == 4 + component);
        ++writes;
    }
    }
    REQUIRE(writes == 1);
    REQUIRE(barriers == (strong ? 2U : 0U));
}


TEST_CASE("Native formatted surface stores to a 1D array read x and the layer from the coordinate pair", "[native-shader]") {
    // Real word 04007b9b 40000800 00100f00 (PRAGMATA compute 1ae3649100@90): SUST.P.1D-array (dimension 2), RGBA from
    // R0..R3, coordinate pair R4 (x) and R5 (layer), descriptor at word 8 of bank 0.
    const std::array<Native, 2> input{{{{0x04007b9b, 0x40000800, 0x00100f00, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 writes{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() != IR::Opcode::BoundImageWrite) continue;
        REQUIRE(inst.Arg(0).U32() == 32);
        REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorArray1D);
        const auto* coordinates = inst.Arg(1).Inst();
        REQUIRE(coordinates->Arg(0).Inst()->Arg(0).Reg() == IR::Reg::R4);
        const auto* layer = coordinates->Arg(1).Inst();
        REQUIRE(layer->GetOpcode() == IR::Opcode::BitFieldUExtract);
        REQUIRE(layer->Arg(0).Inst()->Arg(0).Reg() == IR::Reg::R5);
        const auto* color = inst.Arg(2).Inst();
        for (u32 component = 0; component < 4; ++component)
            REQUIRE(static_cast<u32>(color->Arg(component).Inst()->Arg(0).Reg()) == component);
        ++writes;
    }
    REQUIRE(writes == 1);
    // A pair at the top of the file stays refused (the register reserve refuses it before the form's own pair guard,
    // which is the 2D one), and the 1D and buffer dimensions stay refused.
    auto high = input;
    high[0].words[0] = (high[0].words[0] & 0x00ffffffU) | (254U << 24);
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(high));
    for (u32 dimension : {0U, 1U}) {
        auto other = input;
        other[0].words[1] = (other[0].words[1] & ~(7U << 29)) | (dimension << 29);
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(other));
    }
}


// Kirby Air Riders forms (dump of 2026-11-15): the words are real; the comments say which program and offset.
static const IR::Inst* RegisterRead(IR::Value value);
static std::vector<std::pair<u32, u32>> RegisterCopies(IR::Block& block) {
    std::vector<std::pair<u32, u32>> copies;
    for (const auto& inst : block.Instructions())
        if (inst.GetOpcode() == IR::Opcode::SetRegister && !inst.Arg(1).IsImmediate() &&
            inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    return copies;
}

TEST_CASE("Native global atomic adds apply their signed immediate byte offset", "[native-shader]") {
    struct Form { std::array<u32, 3> words; u32 dest, data; s32 offset; bool uniform; };
    const auto form = GENERATE(
        Form{{0xff2f79a8, 0xfffff82f, 0x081ee144}, 47, 47, -8, true},  // 12a32f6400: R47 = ATOM.ADD [UR4 - 8], R47
        Form{{0xff0379a8, 0x000004ff, 0x081ee14a}, 3, 255, 4, true},   // R3 = ATOM.ADD [UR10 + 4], RZ (an atomic read)
        Form{{0x1c1f03a8, 0x000004ff, 0x001ee100}, 31, 255, 4, false}); // P0 R31 = ATOM.ADD [R28:R29 + 4], RZ
    const std::array<Native, 2> input{{{{form.words[0], form.words[1], form.words[2], 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const u64 base = 0x1'2345'6780ULL;
    const u32 pair = form.uniform ? (form.words[2] & 0x3fU) == 4 ? 216U + 4 : 216U + 10 : 28U;
    ScalarNativeMachine machine;
    machine.predicates[0] = true;
    machine.regs[pair] = static_cast<u32>(base);
    machine.regs[pair + 1] = static_cast<u32>(base >> 32);
    if (form.data != 255) machine.regs[form.data] = 5;
    const u64 target = base + static_cast<u64>(static_cast<s64>(form.offset));
    machine.global[base] = 0x1111;
    machine.global[target] = 100;
    machine.Execute(block);
    REQUIRE(machine.regs[form.dest] == 100);
    REQUIRE(machine.global[target] == (form.data == 255 ? 100U : 105U));
    REQUIRE(machine.global[base] == 0x1111);
    // Maxwell ATOM keeps 20 signed bits of the offset: one beyond them stays refused.
    auto far = input;
    far[0].words[1] = (far[0].words[1] & 0xffU) | (0x080000U << 8);
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(far));
}

TEST_CASE("Native wide local spills move every word and keep an aliased address until the last load", "[native-shader]") {
    // 64-bit STL (P0, 12a32f6400: [RZ + 0x90] from R28:R29), 128-bit STL ([RZ + 0x10] from R8..R11), and the LDL.64 of
    // 12b74ac900@2c00 whose address register is its own first destination (R94:R95 = [R94 + 0x90]); LDL's 0x00300a00
    // carries the eviction hint of its 32-bit form.
    const u32 load_hint = GENERATE(0U, 0x00200000U);
    const std::array<Native, 4> input{{
        {{0xff000387, 0x0000901c, 0x00100a00, 0}},
        {{0xff007387, 0x00001008, 0x00100c00, 0}},
        {{0x5e5e7983, 0x00009000, 0x00100a00U | load_hint, 0}},
        VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block, false, 0x400);
    ScalarNativeMachine machine;
    machine.predicates[0] = true;
    for (u32 reg = 0; reg < 16; ++reg) machine.regs[reg] = 0x100 + reg;
    machine.regs[28] = 0xaaa;
    machine.regs[29] = 0xbbb;
    machine.regs[94] = 0x10; // the load reads bytes 0xa0 and 0xa4
    machine.local[0xa0 / 4] = 0x4444;
    machine.local[0xa4 / 4] = 0x5555;
    machine.Execute(block);
    REQUIRE(machine.local[0x90 / 4] == 0xaaa);
    REQUIRE(machine.local[0x94 / 4] == 0xbbb);
    for (u32 word = 0; word < 4; ++word) REQUIRE(machine.local[0x10 / 4 + word] == 0x108 + word);
    REQUIRE(machine.regs[94] == 0x4444);
    REQUIRE(machine.regs[95] == 0x5555);
    // An unaligned pair stays refused.
    auto odd = input;
    odd[0].words[1] = 0x0000901d;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(odd));
}

TEST_CASE("Native scalar bindless 2D sampling with three or four channels splits them over both destinations", "[native-shader]") {
    struct Form { std::array<u32, 3> words; std::vector<std::pair<u32, u32>> results; };
    const auto form = GENERATE(
        // RGB: R40, R41 and R125 from (R32, R33), handle R39.
        Form{{0x20281361, 0x38000027, 0x041e077d}, {{40, 250}, {41, 251}, {125, 252}}},
        // P3 RGBA: R22, R23 and R4, R5 (the handle register itself, written after the sample) from (R18, R19).
        Form{{0x12163361, 0x38000004, 0x041e0f04}, {{22, 250}, {23, 251}, {4, 252}, {5, 253}}});
    const std::array<Native, 2> input{{{{form.words[0], form.words[1], form.words[2], 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const u32 a = form.words[0] >> 24, handle = form.words[1] & 0xff;
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() != IR::Opcode::BindlessImageSampleImplicitLod) continue;
        ++samples;
        REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color2D);
        REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{handle});
        const auto* coords = inst.Arg(1).Inst();
        for (u32 i = 0; i < 2; ++i) REQUIRE(RegisterRead(coords->Arg(i))->Arg(0).Reg() == IR::Reg{a + i});
    }
    REQUIRE(samples == 1);
    REQUIRE(RegisterCopies(block) == form.results);
}

TEST_CASE("Native uniform-handle 2D sampling with a depth reference or an explicit LOD passes it after the handle", "[native-shader]") {
    struct Form { std::array<u32, 3> words; IR::Opcode opcode; std::vector<std::pair<u32, u32>> copies; };
    const auto form = GENERATE(
        // R42 = TEX.DC (R14, R15), reference R38, handle UR6.
        Form{{0x0e2a7f60, 0x30000626, 0x0c1e41ff}, IR::Opcode::BindlessImageSampleDrefImplicitLod,
             {{250, 14}, {251, 15}, {252, 216 + 6}, {253, 38}, {42, 250}}},
        // R3 = TEX.LL (R2, R3), LOD R4, handle UR4.
        Form{{0x02037f60, 0x30000404, 0x0d9e01ff}, IR::Opcode::BindlessImageSampleExplicitLod,
             {{250, 2}, {251, 3}, {252, 216 + 4}, {253, 4}, {3, 250}}},
        // Cube LL: R34, R35 and R32 = TEX (R32, R33, R34), LOD R35, handle UR4.
        Form{{0x20227f60, 0x70000422, 0x0d9e0720}, IR::Opcode::BindlessImageSampleExplicitLod,
             {{250, 32}, {251, 33}, {252, 34}, {246, 216 + 4}, {247, 35}, {34, 250}, {35, 251}, {32, 252}}});
    const std::array<Native, 2> input{{{{form.words[0], form.words[1], form.words[2], 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const bool cube = (form.words[1] >> 29) == 3;
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() != form.opcode) continue;
        ++samples;
        REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() ==
                (cube ? Shader::TextureType::ColorCube : Shader::TextureType::Color2D));
        REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{cube ? 246U : 252U});
        if (form.opcode == IR::Opcode::BindlessImageSampleDrefImplicitLod)
            REQUIRE(RegisterRead(inst.Arg(2))->Arg(0).Reg() == IR::Reg{253});
        else
            REQUIRE(RegisterRead(inst.Arg(2))->Arg(0).Reg() == IR::Reg{cube ? 247U : 253U});
    }
    REQUIRE(samples == 1);
    REQUIRE(RegisterCopies(block) == form.copies);
    // The 2D pair must be aligned (TEXS 2D_DC and 2D_LL read Ra, Ra + 1).
    auto odd = input;
    odd[0].words[0] = (odd[0].words[0] & 0x00ffffffU) | ((form.words[0] >> 24 | 1U) << 24);
    if (!cube) REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(odd));
}

TEST_CASE("Native uniform-handle gathers pass bit 90 through and still refuse bit 89", "[native-shader]") {
    // 0c107f63 3000040d 0c9e0f12: RGBA gather of component G into R16, R17 and R18, R19, bit 90 set.
    const std::array<Native, 2> input{{{{0x0c107f63, 0x3000040d, 0x0c9e0f12, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 gathers{};
    for (const auto& inst : block.Instructions()) gathers += inst.GetOpcode() == IR::Opcode::BindlessImageGather;
    REQUIRE(gathers == 1);
    auto other = input;
    other[0].words[2] |= 0x02000000U;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(other));
}

TEST_CASE("Native returns accept the link copied by IMAD.MOV", "[native-shader]") {
    // 12a32f6400@bdc0: R4 = IMAD.MOV.U32 RZ, RZ, R11; R5 = IMAD.MOV.U32 RZ, RZ, 0; RET R4. Here the link is R12; the
    // MOV and MOV32I spellings are the forms accepted before, the control.
    const bool imad_copy = GENERATE(false, true);
    const bool imad_upper = GENERATE(false, true);
    const std::array<Native, 6> input{{
        {{0x000c7802, 0x20, 0xf00, 0}},           // R12 = 0x20, the return address
        {{0x00007944, 0x10, 0x03c00000, 0}},      // CAL to 3
        VertexTransform.back(),                   // EXIT
        imad_copy ? Native{{0xff047224, 0xff, 0x078e000c, 0}} : Native{{0x00047202, 0x0c, 0xf00, 0}},
        imad_upper ? Native{{0xff057424, 0, 0x078e00ff, 0}} : Native{{0x00057802, 0, 0xf00, 0}},
        {{0x04007950, 0xffffffa0, 0x03c3ffff, 0}}, // RET.REL R4 to 0
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    INFO("error=" << lowered.error);
    REQUIRE(lowered);
    u32 calls{}, returns{};
    for (auto word : lowered.instructions) {
        calls += Shader::Maxwell::Decode(word) == Shader::Maxwell::Opcode::CAL;
        returns += Shader::Maxwell::Decode(word) == Shader::Maxwell::Opcode::RET;
    }
    REQUIRE(calls == 1);
    REQUIRE(returns == 1);
    // A copy from another register is not the link.
    auto other = input;
    other[3].words[imad_copy ? 2 : 1] ^= 1U;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(other));
}

TEST_CASE("Native bindless array 2D fetch and sample split (layer, x | y, handle) as TEX.B", "[native-shader]") {
    // Kirby Air Riders: 02027367 b8000022 009e08ff, R2 = TLD.B.LZ ARRAY_2D (R2, R3 | R34), handle R35, A; and
    // 26247361 b8000028 009e03ff, R36, R37 = TEX.B.LZ ARRAY_2D (R38, R39 | R40), handle R41. Both ported from the Lichii.
    struct Form { std::array<u32, 3> words; IR::Opcode opcode; std::vector<std::pair<u32, u32>> copies; };
    const auto form = GENERATE(
        Form{{0x02027367, 0xb8000022, 0x009e08ff}, IR::Opcode::BindlessImageFetch,
             {{250, 2}, {251, 3}, {252, 34}, {246, 35}, {2, 250}}},
        Form{{0x26247361, 0xb8000028, 0x009e03ff}, IR::Opcode::BindlessImageSampleExplicitLod,
             {{250, 38}, {251, 39}, {252, 40}, {246, 41}, {36, 250}, {37, 251}}},
        // 28227361 b8000022 009e03ff: Rb (R34) is not Ra + 2.
        Form{{0x28227361, 0xb8000022, 0x009e03ff}, IR::Opcode::BindlessImageSampleExplicitLod,
             {{250, 40}, {251, 41}, {252, 34}, {246, 35}, {34, 250}, {35, 251}}});
    const std::array<Native, 2> input{{{{form.words[0], form.words[1], form.words[2], 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 operations{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() != form.opcode) continue;
        ++operations;
        REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorArray2D);
        REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{246});
    }
    REQUIRE(operations == 1);
    REQUIRE(RegisterCopies(block) == form.copies);
    // An explicit LOD (LL) or texel offsets are not this form.
    for (const u32 bits : {0x01000000U, 0x00001000U}) {
        auto other = input;
        other[0].words[2] |= bits;
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(other));
    }
}

TEST_CASE("Native LEA with a negated Rb computes Ra << s - Rb", "[native-shader]") {
    // Kirby Air Riders 1175569500@50: 6a027211 8000006a 078e18ff, R2 = LEA R106, -R106, 3 (R106 * 7).
    const std::array<Native, 2> input{{{{0x6a027211, 0x8000006a, 0x078e18ff, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (const u32 value : {10U, 0U, 0x80000001U}) {
        ScalarNativeMachine machine;
        machine.regs[106] = value;
        machine.Execute(block);
        REQUIRE(machine.regs[2] == static_cast<u32>((value << 3) - value));
    }
    auto absolute = input;
    absolute[0].words[1] |= 0x40000000U; // |Rb| stays refused
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(absolute));
}

TEST_CASE("Native bindless mipmap level query reads the coordinates from Ra and the handle from Rb", "[native-shader]") {
    // Kirby Air Riders 1384761d00@4050: 0c12736a 68000010 000002ff, R18 = TMML.B cube (R12, R13, R14), handle R16, G.
    const std::array<Native, 2> input{{{{0x0c12736a, 0x68000010, 0x000002ff, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 queries{};
    std::vector<u32> writes;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BindlessImageQueryLod) {
            ++queries;
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorCube);
            REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{16});
            const auto* coords = inst.Arg(1).Inst();
            for (u32 i = 0; i < 3; ++i) REQUIRE(RegisterRead(coords->Arg(i))->Arg(0).Reg() == IR::Reg{12 + i});
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
    }
    REQUIRE(queries == 1);
    REQUIRE(writes == std::vector<u32>{18});
}

// Forms whose registers may sit in the reserve (Shadow::Borrow), with Kirby Air Riders words that name such registers;
// UR16 = UR4 * 5 first drops the reserve to R200, as the attribute load case does. The machine keeps a high guest
// register at 256 + its number (the copies of the shadowing go through the second bank).
static constexpr Native ReserveAtR200{{(4U << 24) | (16U << 16) | 0x78a4U, 5, 0x0f8e023f, 0}};
static u32& HighRegister(ScalarNativeMachine& machine, u32 reg) {
    return machine.regs[reg >= 200 ? 256 + reg : reg];
}

TEST_CASE("Native forms borrow low registers for operands in the reserve", "[native-shader]") {
    const std::array<u32, 3> word = GENERATE(
        std::array<u32, 3>{0x13e57208, 0x000000f0, 0x06800000}, // FSEL R229
        std::array<u32, 3>{0xe900720b, 0x000000dd, 0x03f16000}, // FSETP R233, R221
        std::array<u32, 3>{0x04de7212, 0x00000009, 0x078e3cff}, // LOP3 R222
        std::array<u32, 3>{0x00107305, 0x000000e7, 0x0021f000}, // F2I from R231
        std::array<u32, 3>{0x00b77307, 0x000000e4, 0x00205000}, // FRND from R228
        std::array<u32, 3>{0x9a007386, 0x000000c9, 0x0010a900}, // STG from R201
        std::array<u32, 3>{0xefef7423, 0x3f000000, 0x000100f0}, // FFMA R239, R239, imm, R240
        std::array<u32, 3>{0xe2007804, 0x00000018, 0x00001000}, // R2P from R226
        std::array<u32, 3>{0xdc00780b, 0x3c23d70a, 0x03f14000}, // FSETP R220, imm
        std::array<u32, 3>{0xec117817, 0x00000001, 0x07800200}, // SHF/IMNMX family: R236
        std::array<u32, 3>{0xe3bd7823, 0x3c8efa35, 0x000100b1}, // FFMA R227, imm, R177
        std::array<u32, 3>{0xf8f87a10, 0x00001000, 0x07f9e0ff}, // IADD3 R248 + c[0][0x40]
        std::array<u32, 3>{0xb9dc7820, 0x42700000, 0x00410000}, // FMUL R220 = R185 * 60
        std::array<u32, 3>{0x00e87805, 0x00000000, 0x0001ff00}, // CS2R R232:R233 = 0
        std::array<u32, 3>{0xebeb7981, 0x00000004, 0x081ea900}); // LDG R235 = [UR4 + R235], Ra one register
    INFO("word " << std::hex << word[0]);
    const std::array<Native, 3> input{{ReserveAtR200, {{word[0], word[1], word[2], 0}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input, {}, true);
    INFO("error=" << lowered.error);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block, true);
}

TEST_CASE("Native shadowed FMUL, CS2R and LDG keep their values through the borrowed registers", "[native-shader]") {
    const u32 form = GENERATE(0U, 1U, 2U);
    const std::array<u32, 3> words[]{{0xb9dc7820, 0x42700000, 0x00410000},
                                     {0x00e87805, 0x00000000, 0x0001ff00},
                                     {0xebeb7981, 0x00000004, 0x081ea900}};
    const std::array<Native, 3> input{{ReserveAtR200, {{words[form][0], words[form][1], words[form][2], 0}},
                                       VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block, true);
    ScalarNativeMachine machine;
    machine.regs[216 + 4] = 0x1000; // UR4:UR5, the LDG base
    machine.regs[216 + 5] = 0x2;
    for (u32 reg = 0; reg < 200; ++reg) machine.regs[reg] = 0x5000 + reg;
    HighRegister(machine, 185) = std::bit_cast<u32>(2.0f);
    HighRegister(machine, 220) = HighRegister(machine, 232) = HighRegister(machine, 233) = 0xdead;
    HighRegister(machine, 235) = 0x10;
    HighRegister(machine, 236) = 0xbeef; // the LDG must not read it
    machine.global[0x2'0000'1010ULL] = 0x77;
    const auto before = machine.regs;
    machine.Execute(block);
    if (form == 0) REQUIRE(HighRegister(machine, 220) == std::bit_cast<u32>(120.0f));
    if (form == 1) REQUIRE((HighRegister(machine, 232) == 0 && HighRegister(machine, 233) == 0));
    if (form == 2) REQUIRE(HighRegister(machine, 235) == 0x77);
    // The borrowed low registers come back as they were.
    for (u32 reg = 0; reg < 200; ++reg) REQUIRE(machine.regs[reg] == before[reg]);
}

TEST_CASE("Native uniform-handle mipmap level query reads the cube coordinates and the uniform handle", "[native-shader]") {
    // 20277f69 600004ff 080002ff (25 Kirby Air Riders programs): R39 = TMML.UR cube (R32, R33, R34), handle UR4, G.
    const u32 mask = GENERATE(1U, 2U, 3U);
    const u32 dest = mask == 3 ? 38U : 39U;
    const std::array<Native, 2> input{{{{0x20007f69U | (dest << 16), 0x600004ff, 0x080000ffU | (mask << 8), 0}},
                                       VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 queries{};
    std::vector<u32> writes;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BindlessImageQueryLod) {
            ++queries;
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorCube);
            REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{216 + 4});
            const auto* coords = inst.Arg(1).Inst();
            for (u32 i = 0; i < 3; ++i) REQUIRE(RegisterRead(coords->Arg(i))->Arg(0).Reg() == IR::Reg{32 + i});
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
    }
    REQUIRE(queries == 1);
    REQUIRE(writes == (mask == 3 ? std::vector<u32>{38, 39} : std::vector<u32>{39}));
    // The BA results (Maxwell TMML has none) and a second destination stay refused.
    for (const u32 bad : {0x080004ffU, 0x08000210U}) {
        auto other = input;
        other[0].words[2] = bad;
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(other));
    }
}


TEST_CASE("Native predicated predicate copies retain their guard and source", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x0000281c, 0, 0x01f0f070, 0}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    const auto predicate = Shader::Maxwell::Instruction{lowered.instructions.front()}.Pred();
    REQUIRE(predicate.index == 2);
    REQUIRE_FALSE(predicate.negated);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (bool source : {false, true}) {
        ScalarNativeMachine machine;
        machine.predicates[3] = source;
        machine.Execute(block);
        REQUIRE(machine.predicates[0] == source);
    }
}


TEST_CASE("Native NTZ nearest conversion rounds ties to even and clears NaNs", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x00117305, 2, 0x00203100, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 rounds{};
    for (const auto& inst : block.Instructions()) if (inst.GetOpcode() == IR::Opcode::FPRoundEven32) {
        REQUIRE(inst.Flags<IR::FpControl>().fmz_mode == IR::FmzMode::None);
        ++rounds;
    }
    REQUIRE(rounds == 1);
    for (const auto [value, expected] : std::array<std::pair<float, s32>, 9>{{
        {0.5f, 0}, {1.5f, 2}, {2.5f, 2}, {-0.5f, 0}, {-1.5f, -2}, {-2.5f, -2},
        {0.9f, 1}, {-0.9f, -1}, {std::numeric_limits<float>::quiet_NaN(), 0},
    }}) {
        ScalarNativeMachine machine;
        machine.regs[2] = std::bit_cast<u32>(value);
        machine.Execute(block);
        REQUIRE(machine.regs[17] == static_cast<u32>(expected));
    }
    auto unsupported = input;
    unsupported[0].words[2] ^= 1U << 13;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(unsupported));
}


TEST_CASE("Native predicate packing merges only selected predicate bits", "[native-shader]") {
    for (u32 mask : {0U, 8U, 16U, 0x55U, 0x7fU}) {
        const std::array<Native, 2> input{{{{0x02137803, mask, 0, 0}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 bits = 0; bits < 128; ++bits) {
            ScalarNativeMachine machine;
            machine.regs[2] = 0xa5a5a5a5U;
            for (u32 i = 0; i < 7; ++i) machine.predicates[i] = (bits >> i) & 1;
            const auto saved = machine.predicates;
            machine.Execute(block);
            REQUIRE(machine.regs[19] == ((0xa5a5a5a5U & ~mask) | (bits & mask)));
            REQUIRE(machine.predicates == saved);
        }
    }
}


TEST_CASE("Native signed NTZ floor conversion rounds negative fractions down", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x00237305, 0x24, 0x00207100, 0x000e2400}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (const auto [value, expected] : std::array<std::pair<float, s32>, 8>{{
        {1.9f, 1}, {-1.1f, -2}, {-0.1f, -1}, {0.9f, 0},
        {0.0f, 0}, {-2.0f, -2}, {12345.5f, 12345},
        {std::numeric_limits<float>::quiet_NaN(), 0},
    }}) {
        ScalarNativeMachine machine;
        machine.regs[36] = std::bit_cast<u32>(value);
        machine.Execute(block);
        REQUIRE(machine.regs[35] == static_cast<u32>(expected));
    }
}


TEST_CASE("Native dependency waits retain the full six-bit pending-operation count", "[native-shader]") {
    for (u32 count : {0U, 1U, 15U, 22U, 63U}) {
        const std::array<Native, 2> input{{{{0x0000791a, 0xd000U | (count << 6), 0, 0}}, VertexTransform.back()}};
        const auto lowered = Shader::Ampere::LowerToMaxwell(input);
        REQUIRE(lowered);
        REQUIRE(lowered.instructions.size() == 1);
    }
    const std::array<Native, 2> unsupported{{{{0x0000791a, 0xc000, 0, 0}}, VertexTransform.back()}};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(unsupported));
}


TEST_CASE("Native histogram warp match compares both address words and preserves predicates", "[native-shader]") {
    const bool wide = GENERATE(false, true);
    const u32 target = GENERATE(0U, 1U, 5U, 6U); // P6 is the expansion's scratch predicate (Kirby Air Riders targets it)
    const u32 source = wide ? 0U : 3U;
    const std::array<Native, 2> input{{{{0x00ff73a1U | (source << 24), 0,
        (target << 17) | (wide ? 0x200U : 0U), 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 active : {1U, 0x80000000U, 0x80000001U, 0x55555555U, 0xffffffffU}) {
        for (u32 mismatch : {0U, 1U, 2U}) {
            std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
            std::array<std::array<bool, 7>, 32> predicates{};
            const u32 first = std::countr_zero(active);
            for (u32 lane = 0; lane < 32; ++lane) {
                registers[lane][source] = 0xfffffff0U + (mismatch == 1 && lane != first ? 4 : 0);
                registers[lane][source + 1] = 0x21U + (mismatch == 2 && lane != first ? 1 : 0);
                for (u32 p = 0; p < 7; ++p) predicates[lane][p] = ((lane + p) & 1) != 0;
            }
            const auto original = predicates;
            ExecuteNativeWarp(block, active, registers, predicates);
            for (u32 lane = 0; lane < 32; ++lane) {
                auto expected = original[lane];
                if (active & (1U << lane)) expected[target] = mismatch == 0 || (!wide && mismatch == 2) || std::popcount(active) == 1;
                REQUIRE(predicates[lane] == expected);
            }
        }
    }
}


TEST_CASE("Native warp sum OR and unsigned extrema reduce only active lanes", "[native-shader]") {
    const u32 operation = GENERATE(0U, 1U, 2U, 3U);
    std::array<Native, 2> input{{{{0x030573c4, 0, 0x0000c000, 0}}, VertexTransform.back()}};
    if (operation == 1) input[0].words[2] = 0x4000;
    if (operation == 2) input[0].words[2] = 0x10000;
    if (operation == 3) input[0].words[2] = 0x14000;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 active : {1U, 0x80000000U, 0x80000001U, 0x55555555U, 0xffffffffU}) {
        std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
        std::array<std::array<bool, 7>, 32> predicates{};
        u32 sum = operation == 2 ? 0xffffffffU : 0U;
        for (u32 lane = 0; lane < 32; ++lane) {
            registers[lane][3] = 0xfffffff0U + lane * 17;
            registers[lane][221] = 0xcafebeef;
            if (active & (1U << lane)) sum = operation == 3 ? std::max(sum, registers[lane][3]) : operation == 2 ? std::min(sum, registers[lane][3]) : operation == 1 ? sum | registers[lane][3] : sum + registers[lane][3];
            for (u32 p = 0; p < 7; ++p) predicates[lane][p] = ((lane + p) & 1) != 0;
        }
        const auto original = predicates;
        ExecuteNativeWarp(block, active, registers, predicates);
        REQUIRE(predicates == original);
        for (u32 lane = 0; lane < 32; ++lane)
            REQUIRE(registers[lane][221] == ((active & (1U << lane)) ? sum : 0xcafebeef));
    }
}


TEST_CASE("Native histogram pointer carry and global reduction retain the address and addend", "[native-shader]") {
    const std::array<Native, 4> input{{
        {{0x00007a10, 0x00001000, 0x07f1e0ff, 0}},
        {{0xff017624, 0x00001100, 0x000e06ff, 0}},
        {{0x0000798e, 3, 0x0010e100, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 low : {0U, 0xfffffff0U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[0] = 32;
        machine.regs[3] = 17;
        machine.constants[0x40] = low;
        machine.constants[0x44] = 0x21;
        const u64 address = 0x2100000000ULL + low + 32;
        machine.global[address] = 0xfffffff8U;
        machine.Execute(block);
        REQUIRE(machine.regs[0] == static_cast<u32>(address));
        REQUIRE(machine.regs[1] == address >> 32);
        REQUIRE(machine.predicates[0] == (low > 0xffffffdfU));
        REQUIRE(machine.global == std::unordered_map<u64, u32>{{address, 9}});
    }
}


TEST_CASE("Native histogram shared increment scales its address and increments once", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x03ff7f8c, 0, 0x0d00403f, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[3] = 63;
    machine.shared[252] = 0xffffffffU;
    machine.Execute(block);
    REQUIRE(machine.shared == std::unordered_map<u64, u32>{{252, 0}});
}


TEST_CASE("Native shared increment keeps an aligned immediate offset and refuses the others", "[native-shader]") {
    // native-shader-gaps.md S15 A1: the Ocarina word (2026-11-12 dump), ATOMS.POPC.INC [R10 + 4] with no stride.
    const std::array<Native, 2> input{{{{0x0aff7f8c, 0x00000400, 0x0d00003f, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    // Every word around the target is seeded, so a misplaced increment changes a word instead of reading an unknown one.
    ScalarNativeMachine machine;
    machine.regs[10] = 16;
    std::unordered_map<u64, u32> expected;
    for (u64 address = 0; address <= 128; address += 4) expected[address] = machine.shared[address] = 100 + static_cast<u32>(address);
    machine.Execute(block);
    expected[20] += 1;
    REQUIRE(machine.shared == expected);
    // An offset that is not word aligned, and an offset with a scaled address, stay refused.
    for (const Native refused : {Native{{0x0aff7f8c, 0x00000200, 0x0d00003f, 0}}, Native{{0x0aff7f8c, 0x00000400, 0x0d00403f, 0}}}) {
        const std::array<Native, 2> other{{refused, VertexTransform.back()}};
        const auto lowered = Shader::Ampere::LowerToMaxwell(other);
        REQUIRE_FALSE(lowered);
        REQUIRE(lowered.error == "native shared increment mode");
    }
}

TEST_CASE("Native histogram uniform leading bit and comparison select the highest active lane", "[native-shader]") {
    const std::array<Native, 3> input{{{{0x000472bd, 4, 0x080e0000, 0}},
        {{0x02007c0c, 4, 0x0bf02070, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 mask : {1U, 0x80000000U, 0x55555555U, 0xffffffffU}) {
        for (u32 lane = 0; lane < 32; ++lane) {
            ScalarNativeMachine machine;
            machine.regs[220] = mask;
            machine.regs[2] = lane;
            machine.Execute(block);
            REQUIRE(machine.regs[220] == 31U - std::countl_zero(mask));
            REQUIRE(machine.predicates[0] == (lane == 31U - std::countl_zero(mask)));
        }
    }
}


TEST_CASE("Native formatted surface loads retain selected channels coordinates descriptor and guard", "[native-shader]") {
    const Native instruction = GENERATE(Native{{0x400a0b97, 0x60001200, 0x001e0100, 0}},
                                        Native{{0x12250b97, 0x60001200, 0x001e0100, 0}},
                                        Native{{0x06087b97, 0x60002000, 0x001e0f00, 0}},
                                        Native{{0x06047b97, 0x60000800, 0x001e0300, 0}});
    const std::array<Native, 2> input{{instruction, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == 0);
    const auto guard = Shader::Maxwell::Instruction{lowered.instructions.front()}.Pred();
    REQUIRE(guard.index == instruction.Bits(12, 3));
    REQUIRE_FALSE(guard.negated);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 loads{}, writes{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageRead) {
            REQUIRE(inst.Arg(0).U32() == instruction.Bits(40, 14) * 4);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color2D);
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(static_cast<u32>(coords->Arg(0).Inst()->Arg(0).Reg()) == instruction.Bits(24, 8));
            REQUIRE(static_cast<u32>(coords->Arg(1).Inst()->Arg(0).Reg()) == instruction.Bits(24, 8) + 1);
            ++loads;
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) {
            REQUIRE(static_cast<u32>(inst.Arg(0).Reg()) == instruction.Bits(16, 8) + writes);
            const auto* red = inst.Arg(1).Inst();
            REQUIRE(red->GetOpcode() == IR::Opcode::CompositeExtractU32x4);
            REQUIRE(red->Arg(1).U32() == writes);
            REQUIRE(red->Arg(0).Inst()->GetOpcode() == IR::Opcode::BoundImageRead);
            ++writes;
        }
    }
    REQUIRE(loads == 1);
    REQUIRE(writes == static_cast<u32>(std::popcount(instruction.Bits(72, 4))));
    auto invalid = input;
    invalid[0].words[2] |= 0x1000; // Unsupported surface-load modifier.
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
}


TEST_CASE("Native volume texel fetch preserves XYZ LOD descriptor and split RGBA outputs", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x00087b66, 0x50000a02, 0x049e0f0a, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 fetches{};
    std::vector<u32> writes;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageFetch) {
            REQUIRE(inst.Arg(0).U32() == 40);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color3D);
            const auto* coords = inst.Arg(1).Inst();
            for (u32 i = 0; i < 3; ++i)
                REQUIRE(static_cast<u32>(coords->Arg(i).Inst()->Arg(0).Reg()) == i);
            REQUIRE(inst.Arg(3).U32() == 0);
            ++fetches;
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) {
            writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
            const auto* extract = inst.Arg(1).Inst()->Arg(0).Inst();
            REQUIRE(extract->GetOpcode() == IR::Opcode::CompositeExtractF32x4);
            REQUIRE(extract->Arg(1).U32() == writes.size() - 1);
        }
    }
    REQUIRE(fetches == 1);
    REQUIRE(writes == std::vector<u32>{8, 9, 10, 11});
    auto invalid = input;
    invalid[0].words[0] |= 1U << 24;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
}


TEST_CASE("Native volume surface store retains XYZ and all four data channels", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x00007b9b, 0xa0000c04, 0x00100f00, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 stores{};
    for (const auto& inst : block.Instructions()) if (inst.GetOpcode() == IR::Opcode::BoundImageWrite) {
        REQUIRE(inst.Arg(0).U32() == 48);
        REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color3D);
        for (u32 i = 0; i < 3; ++i)
            REQUIRE(static_cast<u32>(inst.Arg(1).Inst()->Arg(i).Inst()->Arg(0).Reg()) == i);
        for (u32 i = 0; i < 4; ++i)
            REQUIRE(static_cast<u32>(inst.Arg(2).Inst()->Arg(i).Inst()->Arg(0).Reg()) == 4 + i);
        ++stores;
    }
    REQUIRE(stores == 1);
}


TEST_CASE("Native half FMA ReLU preserves fusion values above one and canonical NaNs", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x0d127231, 0x3000000d, 0x03848d10, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const std::array<std::array<u16, 3>, 9> cases{{
        {{0x3c00, 0x4400, 0x4200}}, // -1*1+4 = 3, not saturated to one
        {{0x4000, 0x3c00, 0x0000}}, // -2*2+1 < 0
        {{0x3c00, 0x3c00, 0x0000}},
        {{0x0000, 0x0001, 0x0001}}, // smallest positive subnormal survives
        {{0x7c00, 0x0000, 0x0000}},
        {{0x0000, 0x7c00, 0x7c00}},
        {{0x7e01, 0x3c00, 0x7fff}},
        {{0xfe01, 0x3c00, 0x7fff}},
        {{0x8000, 0x8000, 0x0000}},
    }};
    for (const auto& values : cases) {
        ScalarNativeMachine machine;
        machine.regs[13] = (u32{values[0]} << 16) | 0x4400;
        machine.regs[16] = 0xc0000000 | values[1];
        machine.predicates = {true, false, true, false, true, false, true};
        const auto predicates = machine.predicates;
        machine.Execute(block);
        REQUIRE(machine.regs[18] == (u32{values[2]} | (u32{values[2]} << 16)));
        REQUIRE(machine.predicates == predicates);
    }
    // A separate register operand permits a fused product residual that would
    // vanish if the multiplication rounded before adding its third operand.
    auto fused = input;
    fused[0].words[1] = 0x3000000e;
    IR::Block fused_block{pool};
    TranslateScalarNative(fused, fused_block);
    ScalarNativeMachine machine;
    machine.regs[13] = 0x3c013c01;
    machine.regs[14] = 0x3bfe3bfe;
    machine.regs[16] = 0x3c003c00;
    machine.Execute(fused_block);
    REQUIRE(machine.regs[18] == 0x00100010); // 2^-20 in each half
}


TEST_CASE("Native half FMA ReLU accepts packed immediates without losing input aliases", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x02027831, 0x3c003c00, 0x03968805, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (const auto [source, addend, expected] : std::array<std::array<u16, 3>, 4>{{
        {{0x4000, 0x3c00, 0x3c00}}, {{0x3c00, 0x4400, 0x0000}},
        {{0x4400, 0x3c00, 0x4200}}, {{0x7e01, 0x3c00, 0x7fff}},
    }}) {
        ScalarNativeMachine machine;
        machine.regs[2] = source | 0xc4000000U;
        machine.regs[5] = (u32{addend} << 16) | 0x4800;
        machine.Execute(block);
        REQUIRE(machine.regs[2] == (u32{expected} | (u32{expected} << 16)));
    }
}


// S15.7 commit 1 (S15-B1): the warp executor's FSwizzleAdd is the backend's table, checked on IR built by hand (no native
// translation): each of the four codes in lanes of its own, with a and b distinct and non-zero, so code 3 tells -b from 0.
TEST_CASE("Warp executor swizzled add follows the backend table for every code", "[native-shader]") {
    // 0xe4: lane 0 code 0, lane 1 code 1, lane 2 code 2, lane 3 code 3; the others put one code in every lane.
    const u32 swizzle = GENERATE(0xe4U, 0x00U, 0x55U, 0xaaU, 0xffU);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    const IR::F32 a{ir.BitCast<IR::F32>(ir.GetReg(IR::Reg::R1))};
    const IR::F32 b{ir.BitCast<IR::F32>(ir.GetReg(IR::Reg::R2))};
    ir.SetReg(IR::Reg::R3, ir.BitCast<IR::U32>(ir.FSwizzleAdd(a, b, ir.Imm32(swizzle))));
    std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
    std::array<std::array<bool, 7>, 32> predicates{};
    for (u32 lane = 0; lane < 32; ++lane) {
        registers[lane][1] = std::bit_cast<u32>(3.0f + static_cast<float>(lane));
        registers[lane][2] = std::bit_cast<u32>(100.0f + static_cast<float>(lane) * 7.0f);
    }
    ExecuteNativeWarp(block, 0xffffffffU, registers, predicates);
    for (u32 lane = 0; lane < 32; ++lane) {
        const float x = 3.0f + static_cast<float>(lane), y = 100.0f + static_cast<float>(lane) * 7.0f;
        const u32 code = (swizzle >> ((lane & 3) * 2)) & 3;
        const float expected = code == 0 ? -x - y : code == 1 ? x - y : code == 2 ? y - x : -y;
        INFO("lane " << lane << " code " << code);
        REQUIRE(std::bit_cast<float>(registers[lane][3]) == expected);
    }
}

// S15.7 T1: FSWZADD 0xeb, lane by lane over 32 lanes. By the NAK semantics (S15.4), lanes with id & 3 in {0, 3} receive
// exactly b and lanes in {1, 2} receive b - a. The expected values come from that semantics, not from the executor.
// The destination is R12, or R16 (the a source itself). The guard is checked word by word in T2 (red-type): the warp
// executor runs one block and does not model a predicated instruction.
TEST_CASE("Native swizzled add with move lanes gives b and b minus a by lane", "[native-shader]") {
    const u32 word0 = GENERATE(0x100c7822U, 0x10107822U); // @PT R12; @PT R16 = a
    const std::array<Native, 2> input{{{{word0, 0xebU, 5, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const u32 dest = (word0 >> 16) & 0xff;
    std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
    std::array<std::array<bool, 7>, 32> predicates{};
    for (u32 lane = 0; lane < 32; ++lane) {
        registers[lane][16] = std::bit_cast<u32>(1.5f + static_cast<float>(lane) * 3.0f);   // a
        registers[lane][5] = std::bit_cast<u32>(-200.0f + static_cast<float>(lane) * 11.0f); // b
        if (dest != 16) registers[lane][dest] = 0x12345678U;
    }
    const auto before = registers;
    ExecuteNativeWarp(block, 0xffffffffU, registers, predicates);
    for (u32 lane = 0; lane < 32; ++lane) {
        INFO("lane " << lane);
        const float a = std::bit_cast<float>(before[lane][16]), b = std::bit_cast<float>(before[lane][5]);
        const bool move = (lane & 3) == 0 || (lane & 3) == 3;
        REQUIRE(std::bit_cast<float>(registers[lane][dest]) == (move ? b : b - a));
    }
}

// S15.7 T1b: the edges where the lowering of 0xeb (the negation of 0xd7) is not the hardware. This is the declared
// mitigation of S15.7 (S15-D1): the hardware gives +0, +0 and b; the lowering gives -0, -0 and NaN.
TEST_CASE("Native swizzled add with move lanes differs from hardware only at the documented edges", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x100c7822U, 0xebU, 5, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const auto run = [&](float a, float b) {
        std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
        std::array<std::array<bool, 7>, 32> predicates{};
        for (u32 lane = 0; lane < 32; ++lane) {
            registers[lane][16] = std::bit_cast<u32>(a);
            registers[lane][5] = std::bit_cast<u32>(b);
        }
        ExecuteNativeWarp(block, 0xffffffffU, registers, predicates);
        return registers;
    };
    // a == b in lanes 1 and 2: the hardware's b - a is +0; the lowering gives -(a - b) = -0.
    const auto equal = run(2.5f, 2.5f);
    REQUIRE(equal[1][12] == 0x80000000U);
    REQUIRE(equal[2][12] == 0x80000000U);
    // b == +0 in lanes 0 and 3: the hardware moves +0; the lowering gives -(0 * a - b) = -0.
    const auto zero = run(4.0f, 0.0f);
    REQUIRE(zero[0][12] == 0x80000000U);
    REQUIRE(zero[3][12] == 0x80000000U);
    // a infinite in lanes 0 and 3: the hardware moves b; the lowering gives -(inf * 0 - b), a NaN.
    const auto infinite = run(std::numeric_limits<float>::infinity(), 7.0f);
    REQUIRE(std::isnan(std::bit_cast<float>(infinite[0][12])));
    REQUIRE(std::isnan(std::bit_cast<float>(infinite[3][12])));
    REQUIRE(std::bit_cast<float>(infinite[1][12]) == -std::numeric_limits<float>::infinity()); // b - a, as the hardware
}

TEST_CASE("Native quad butterfly and swizzled add retain horizontal and vertical differences", "[native-shader]") {
    const bool vertical = GENERATE(false, true);
    const std::array<Native, 3> input{{
        {{0x05107f89, vertical ? 0x0c5c0300U : 0x0c3c0300U, 0x000e0000, 0}},
        {{0x100c7822, vertical ? 0x5aU : 0x66U, 5, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
    std::array<std::array<bool, 7>, 32> predicates{};
    for (u32 lane = 0; lane < 32; ++lane)
        registers[lane][5] = std::bit_cast<u32>(static_cast<float>(lane / 4 * 100 + (lane & 1) * 3 + ((lane >> 1) & 1) * 11));
    ExecuteNativeWarp(block, 0xffffffffU, registers, predicates);
    for (u32 lane = 0; lane < 32; ++lane) {
        REQUIRE(registers[lane][16] == registers[lane ^ (vertical ? 2 : 1)][5]);
        REQUIRE(std::bit_cast<float>(registers[lane][12]) == (vertical ? 11.0f : 3.0f));
    }
}


TEST_CASE("Native array gradient fetch retains array index XY derivatives descriptor and RGBA", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x04047b6c, 0xa080080c, 0x001e0f06, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{};
    std::vector<u32> writes;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageGradient) {
            REQUIRE(inst.Arg(0).U32() == 32);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorArray2D);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().num_derivatives.Value() == 2);
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(coords->Arg(0).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{4});
            REQUIRE(coords->Arg(1).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{5});
            const auto* layer = coords->Arg(2).Inst()->Arg(0).Inst();
            REQUIRE(layer->GetOpcode() == IR::Opcode::BitFieldUExtract);
            REQUIRE(layer->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{6});
            REQUIRE(layer->Arg(2).U32() == 16);
            for (u32 component = 0; component < 4; ++component)
                REQUIRE(inst.Arg(2).Inst()->Arg(component).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{12 + component});
            ++samples;
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    REQUIRE(writes == std::vector<u32>{4, 5, 6, 7});
}


TEST_CASE("Native capture distinguishes forward branches from call targets beyond main EXIT", "[native-shader]") {
    using Capture = Shader::Ampere::ProgramCaptureState;
    Capture calls;
    REQUIRE(calls.Observe(Native{{0x7944, 48, 0x03c00000, 0}}, 1) == Capture::Result::Continue);
    REQUIRE(calls.Observe(VertexTransform.back(), 2) == Capture::Result::Continue);
    REQUIRE(calls.Observe(Native{{0x08007950, 0, 0, 0}}, 6) == Capture::Result::Complete);
    Capture branches;
    REQUIRE(branches.Observe(Native{{0x7947, 48, 0x03800000, 0}}, 0) == Capture::Result::Continue);
    REQUIRE(branches.Observe(VertexTransform.back(), 1) == Capture::Result::Continue);
    REQUIRE(branches.Observe(VertexTransform.back(), 4) == Capture::Result::Complete);
    Capture multiple;
    REQUIRE(multiple.Observe(Native{{0x7944, 96, 0x03c00000, 0}}, 1) == Capture::Result::Continue);
    REQUIRE(multiple.Observe(Native{{0x7944, 128, 0x03c00000, 0}}, 3) == Capture::Result::Continue);
    REQUIRE(multiple.Observe(VertexTransform.back(), 4) == Capture::Result::Continue);
    REQUIRE(multiple.Observe(Native{{0x08007950, 0, 0, 0}}, 9) == Capture::Result::Continue);
    REQUIRE(multiple.Observe(Native{{0x08007950, 0, 0, 0}}, 13) == Capture::Result::Complete);
    Capture invalid;
    REQUIRE(invalid.Observe(Native{{0x7947, 1, 0x03800000, 0}}, 0) == Capture::Result::InvalidTarget);
}


TEST_CASE("Native capture takes BRX targets as the run-time does, whatever the header", "[native-shader]") {
    // S15.27: a table value is the byte offset from instruction 0, the address the BRX branches to (relative base 0), and
    // the translated program branches to value / 16 (NativeProgramAddress). With a 0x80-byte header the capture used to
    // take the header off and put the targets 8 instructions early, so it did not reach the tail block they select.
    using Capture = Shader::Ampere::ProgramCaptureState;
    const Native exit = VertexTransform.back();
    const Native move{{0x00087802, 9, 0xf00, 0}};
    std::vector<Native> memory{
        {{0x00017817, 3, 0x03800000, 0}},                  // 0 IMNMX R1 = min(.., 3)
        {{0x01027819, 2, 0x000006ff, 0}},                  // 1 SHF R2 = R1 << 2
        {{0x02037b82, (2U << 22) | (0x40U << 6), 0x00000800, 0}}, // 2 LDC R3 = c2[R2 + 0x40]
        {{0x03007949, 0xffffffc0, 0x0383ffff, 0}},        // 3 BRX R3, relative base instruction 0
        exit,                                              // 4 the first EXIT: the first capture ends here
        move, exit, move, exit,                            // 5 to 8
        move, exit};                                       // 9, 10: the tail block the table selects
    for (const u32 header : {0x80U, 0U}) {
        INFO("header=" << header);
        std::vector<Native> native;
        Capture capture;
        for (u32 index = 0; index < memory.size(); ++index) {
            native.push_back(memory[index]);
            if (capture.Observe(memory[index], index) == Capture::Result::Complete) break;
        }
        REQUIRE(native.size() == 5);
        const auto result = Shader::Ampere::ResolveCaptureIndirectBranches(
            native, capture, header,
            [&](u32 index) -> std::optional<Native> {
                if (index < memory.size()) return memory[index];
                return std::nullopt;
            },
            [](u32 bank, u32 offset) -> u32 {
                REQUIRE(bank == 2);
                // The table: instructions 9 and 10, the same entry twice; its values are 0x90 and 0xa0, both above the
                // header, so the old rule took 0x80 off and got 1 and 2.
                const std::array<u32, 4> table{0x90, 0xa0, 0x90, 0xa0};
                REQUIRE(offset >= 0x40);
                REQUIRE((offset - 0x40) / 4 < table.size());
                return table[(offset - 0x40) / 4];
            });
        REQUIRE(result.tables.size() == 1);
        REQUIRE(result.base == 0);
        REQUIRE(result.extended);
        REQUIRE(native.size() == 11);
        REQUIRE(result.tables[0].targets == std::vector<u32>{9, 10});
    }
}


TEST_CASE("Native implicit volume sample preserves XYZ and all four split channels", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x0a0a7b60, 0x5080400e, 0x041e0f0c, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{};
    std::vector<std::pair<u32, u32>> copies;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageSampleImplicitLod) {
            REQUIRE(inst.Arg(0).U32() == 256);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color3D);
            for (u32 i = 0; i < 3; ++i)
                REQUIRE(inst.Arg(1).Inst()->Arg(i).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{250 + i});
            ++samples;
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    REQUIRE(copies == std::vector<std::pair<u32, u32>>{{250, 10}, {251, 11}, {252, 14}, {10, 250}, {11, 251}, {12, 252}, {13, 253}});
}


TEST_CASE("Native array shadow sampling retains layer XY depth reference and scalar destination", "[native-shader]") {
    const bool zero_lod = GENERATE(false, true);
    const u32 destination = GENERATE(8U, 10U, 46U);
    const std::array<Native, 2> input{{{{0x08007b60U | (destination << 16), 0xb080140a,
        zero_lod ? 0x009e41ffU : 0x001e41ffU, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{};
    std::vector<std::pair<u32, u32>> copies;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == (zero_lod ? IR::Opcode::BoundImageSampleDrefExplicitLod : IR::Opcode::BoundImageSampleDrefImplicitLod)) {
            REQUIRE(inst.Arg(0).U32() == 80);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorArray2D);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().is_depth.Value() == 1);
            REQUIRE(inst.Arg(1).Inst()->Arg(0).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{251});
            REQUIRE(inst.Arg(1).Inst()->Arg(1).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{252});
            REQUIRE(inst.Arg(2).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{11});
            if (zero_lod) REQUIRE(inst.Arg(3).F32() == 0.0f);
            ++samples;
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    REQUIRE(copies == std::vector<std::pair<u32, u32>>{{250, 8}, {251, 9}, {252, 10}});
    REQUIRE(block.Instructions().back().Arg(0).Reg() == IR::Reg{destination});
}


TEST_CASE("Native immediate uniform comparison and select preserve predicates at unsigned boundaries", "[native-shader]") {
    const std::array<Native, 3> input{{{{0x0400788c, 6, 0x0bf01070, 0}}, {{0x04057887, 6, 0x08000000, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 value : {0U, 5U, 6U, 7U, 0x80000000U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[220] = value;
        for (u32 i = 0; i < 7; ++i) machine.predicates[i] = (i & 1) != 0;
        const auto saved = machine.predicates;
        machine.Execute(block);
        REQUIRE(((machine.regs[239] >> 6) & 1) == (value < 6));
        REQUIRE(machine.regs[221] == std::min(value, 6U));
        REQUIRE(machine.predicates == saved);
    }
}


TEST_CASE("Native uniform signed right shift sign extends the high word", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x3f057899, 31, 0x08011404, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 value : {0U, 1U, 0x7fffffffU, 0x80000000U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[220] = value;
        machine.Execute(block);
        REQUIRE(machine.regs[221] == ((value & 0x80000000U) ? 0xffffffffU : 0U));
    }
}


TEST_CASE("Native indexed constant load adds a signed byte displacement", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x30077b82, 0x00fe0500, 0x00000800, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[48] = 0x800;
    machine.constants[(u64{3} << 32) | 0x14] = 0x12345678;
    machine.Execute(block);
    REQUIRE(machine.regs[7] == 0x12345678);
}


TEST_CASE("Native indexed constant load reads an unsigned half and keeps refusing the signed widths", "[native-shader]") {
    // The Ocarina computes' form (S15.22): width 2 (U16) in bits 73-75. The word has both halves set so a 32-bit read,
    // a sign extension or the high half would each give another value.
    std::array<Native, 2> input{{{{0x30077b82, 0x00fe0500, 0x00000400, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[48] = 0x800;
    machine.constants[(u64{3} << 32) | 0x14] = 0x1234f678;
    machine.Execute(block);
    REQUIRE(machine.regs[7] == 0xf678);
    for (const u32 width : {1U, 3U, 6U, 7U}) {
        input[0].words[2] = width << 9 | 0x000U;
        INFO("width=" << width);
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
    }
}


TEST_CASE("Native local spill retains byte address data and execution predicate", "[native-shader]") {
    const u32 offset = GENERATE(0U, 4U, 28U);
    std::array<Native, 3> input{{{{0xff001387, 85, 0x00100800, 0}},
        {{0xff2a7983, 0, 0x00300800, 0}}, VertexTransform.back()}};
    input[0].words[1] |= offset << 8;
    input[1].words[1] |= offset << 8;
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(Shader::Maxwell::Decode(lowered.instructions[0]) == Shader::Maxwell::Opcode::STL);
    REQUIRE(Shader::Maxwell::Instruction{lowered.instructions[0]}.Pred().index == 1);
    REQUIRE((lowered.instructions[0] & 255) == 85);
    REQUIRE((lowered.instructions[1] & 255) == 42);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    class LocalEnvironment : public EmptyEnvironment {
    public:
        u32 LocalMemorySize() const override { return 32; }
    } env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.STL(lowered.instructions[0]);
    visitor.LDL(lowered.instructions[1]);
    u32 loads{}, stores{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::LoadLocal) {
            REQUIRE(inst.Arg(0).U32() == offset / 4);
            ++loads;
        }
        if (inst.GetOpcode() == IR::Opcode::WriteLocal) {
            REQUIRE(inst.Arg(0).U32() == offset / 4);
            REQUIRE(inst.Arg(1).Inst()->Arg(0).Reg() == IR::Reg{85});
            ++stores;
        }
    }
    REQUIRE(loads == 1);
    REQUIRE(stores == 1);
    input[0].words[1] |= 1U << 8;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}


TEST_CASE("Native scalar half conversion applies absolute value before rounding", "[native-shader]") {
    const bool negate = GENERATE(false, true);
    const std::array<Native, 2> input{{{{0x00047304, negate ? 0x80000000U : 0x40000000U, 0x00200800, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (const auto [value, expected] : std::array<std::pair<float, u32>, 7>{{
        {-1.0f, 0x3c00}, {-0.0f, 0}, {-2.5f, 0x4100},
        {1.00048828125f, 0x3c00}, {1.00146484375f, 0x3c02},
        {-0x1p-24f, 1}, {-std::numeric_limits<float>::infinity(), 0x7c00},
    }}) {
        ScalarNativeMachine machine;
        machine.regs[0] = std::bit_cast<u32>(value);
        machine.Execute(block);
        REQUIRE(machine.regs[4] == (expected | (negate && !std::signbit(value) ? 0x8000U : 0U)));
    }
}


TEST_CASE("Native predicated half ReLU guards its complete expansion including predicate scratch", "[native-shader]") {
    for (u32 pred : {1U, 6U, 9U, 14U}) {
        const std::array<Native, 2> input{{{{0x12140231U | (pred << 12), 0x20000012, 0x03848914, 0}}, VertexTransform.back()}};
        const auto lowered = Shader::Ampere::LowerToMaxwell(input);
        REQUIRE(lowered);
        REQUIRE(Shader::Maxwell::Decode(lowered.instructions.front()) == Shader::Maxwell::Opcode::BRA);
        REQUIRE(((lowered.instructions.front() >> 16) & 15) == (pred ^ 8));
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        EmptyEnvironment env;
        Shader::Degradations degradations;
        Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
        for (size_t i = 1; i + 1 < lowered.instructions.size(); ++i) {
            const u64 word = lowered.instructions[i];
            REQUIRE(((word >> 16) & 15) == 7);
            switch (Shader::Maxwell::Decode(word)) {
#define INST(name, cute, encode) case Shader::Maxwell::Opcode::name: visitor.name(word); break;
#include "shader_recompiler/frontend/maxwell/maxwell.inc"
#undef INST
            }
        }
        for (bool value : {false, true}) {
            ScalarNativeMachine machine;
            machine.regs[18] = 0x3c003c00;
            machine.regs[20] = 0x44004400;
            machine.predicates.fill(true);
            machine.predicates[pred & 7] = value;
            const auto saved = machine.predicates;
            if (value != ((pred & 8) != 0)) machine.Execute(block);
            REQUIRE(machine.regs[20] == (value != ((pred & 8) != 0) ? 0x42004200U : 0x44004400U));
            REQUIRE(machine.predicates == saved);
        }
    }
}


TEST_CASE("Native unsigned half conversion truncates and saturates NTZ edge cases", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x000e7305, 13, 0x0010f000, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (const auto [value, expected] : std::array<std::pair<u32, u32>, 8>{{
        {0x3e00, 1}, {0x4100, 2}, {0xbe00, 0}, {0x0001, 0},
        {0x7bff, 65504}, {0x7c00, 0xffffffffU}, {0xfc00, 0}, {0x7e00, 0},
    }}) {
        ScalarNativeMachine machine;
        machine.regs[13] = 0xdead0000 | value;
        machine.Execute(block);
        REQUIRE(machine.regs[14] == expected);
    }
}


TEST_CASE("Native predicate LUT OR combines three inputs while preserving other predicates", "[native-shader]") {
    const std::array<Native, 3> input{{{{0x0000781c, 0, 0x01f25f16, 0}}, {{0x0000781c, 0, 0x00703570, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 bits = 0; bits < 128; ++bits) {
        ScalarNativeMachine machine;
        for (u32 i = 0; i < 7; ++i) machine.predicates[i] = (bits >> i) & 1;
        auto expected = machine.predicates;
        expected[1] = expected[1] || expected[2] || expected[3];
        expected[0] = expected[0] || expected[1];
        machine.Execute(block);
        REQUIRE(machine.predicates == expected);
    }
}


TEST_CASE("Native half FMA absolute source clears each half sign before broadcast", "[native-shader]") {
    for (bool broadcast : {false, true}) {
        const std::array<Native, 2> input{{{{0x1a087231, 0x20000008,
            broadcast ? 0x00040a0dU : 0x0004020dU, 0}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        ScalarNativeMachine machine;
        machine.regs[26] = 0xc400c000;
        machine.regs[8] = 0x40003c00;
        machine.regs[13] = 0x44004200;
        machine.Execute(block);
        REQUIRE(machine.regs[8] == (broadcast ? 0x45004500U : 0x47004500U));
    }
}


TEST_CASE("Native SGXT retains signed low bits unsigned masks aliases and shadow values", "[native-shader]") {
    // Real words: 114ecc8400@14b0 U32 R123,R111,1; 115d82fc00@f20 S32 R22,R20,1.
    struct Form { u32 destination, source, mode; };
    for (const Form form : {Form{123,111,0},Form{22,20,0x200},Form{20,20,0x200},Form{22,255,0x200},
                            Form{206,210,0},Form{206,210,0x200},Form{210,210,0x200}}) {
        for (u32 width : {0U,1U,2U,7U,8U,16U,31U,32U}) {
            const bool shadow = form.destination >= 200 || (form.source >= 200 && form.source != 255);
            const std::array<Native,3> input{{
                {{0x041078a4,5,0x0f8e023f,0}}, // UR16 lowers the reserve to R200.
                {{(form.source<<24)|(form.destination<<16)|0x781aU,width,form.mode,0x000fe400}},
                VertexTransform.back()}};
            Shader::ObjectPool<IR::Inst> pool; IR::Block block{pool};
            TranslateScalarNative(input,block,shadow);
            for (u32 value : {0U,1U,2U,3U,0x80U,0x8000U,0x7fffffffU,0x80000000U,0xffffffffU}) {
                ScalarNativeMachine machine;
                for (u32 r=0;r<IR::NUM_REGS;++r) machine.regs[r] = r * 0x10101U + 0x1234U;
                const auto slot = [](u32 r) {return r >= 200 && r < 255 ? r+256 : r;};
                if (form.source != 255) machine.regs[slot(form.source)] = value;
                const auto before = machine.regs;
                const u32 source = form.source == 255 ? 0 : value;
                const u32 mask = width == 32 ? 0xffffffffU : width == 0 ? 0 : (1U<<width)-1;
                u32 expected = source & mask;
                if (form.mode && width && width < 32 && (expected & (1U<<(width-1)))) expected |= ~mask;
                machine.Execute(block);
                REQUIRE(machine.regs[slot(form.destination)] == expected);
                for (u32 r=0;r<200;++r) if (r != form.destination) REQUIRE(machine.regs[r] == before[r]);
                for (u32 r=200;r<255;++r) if (r != form.destination) REQUIRE(machine.regs[r+256] == before[r+256]);
            }
        }
    }
}

TEST_CASE("Native SGXT keeps unsupported sizes modifiers and zero destinations refused", "[native-shader]") {
    const std::array<Native,2> valid{{{{0x1416781a,1,0x200,0x000fe400}},VertexTransform.back()}};
    for (u32 width : {33U,0xffffffffU}) {
        auto input=valid; input[0].words[1]=width;
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
    }
    for (u32 bit : {0x100U,0x800U}) {
        auto input=valid; input[0].words[2] |= bit;
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
    }
    auto input=valid; input[0].words[0]=(input[0].words[0]&~0xff0000U)|0xff0000U;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}

TEST_CASE("Native IPA centroid preserves the varying and reciprocal W sampling location", "[native-shader]") {
    // Real dump words: 115a4fc900@8f0 reads PositionW into R34; 115a4fc900@b90 reads attribute 84 into R35.
    // The variants change only sampling (center/centroid), input map and constant mode.
    for (u32 attribute : {31U, 84U}) for (bool centroid : {false, true})
        for (const auto imap : {Shader::PixelImap::Constant, Shader::PixelImap::ScreenLinear, Shader::PixelImap::Perspective}) {
            const u32 mode = (centroid ? 1U : 0U) | (imap == Shader::PixelImap::Constant ? 4U : 0U);
            const std::array<Native, 2> input{{
                {{(attribute == 31 ? 34U : 35U) << 16 | 0x7326U, 255, 0x000e0000U | (mode << 12) | attribute, 0x000e6200}},
                VertexTransform.back()}};
            class IpaEnvironment : public EmptyEnvironment {
            public:
                explicit IpaEnvironment(Shader::PixelImap imap) {
                    sph.ps.imap_generic_vector[13].raw = static_cast<u8>(imap) * 0x55;
                }
            } env{imap};
            const auto lowered = Shader::Ampere::LowerToMaxwell(input);
            REQUIRE(lowered);
            Shader::ObjectPool<IR::Inst> pool;
            IR::Block block{pool};
            Shader::Degradations degradations;
            Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
            visitor.IPA(lowered.instructions.front());
            ScalarNativeMachine machine;
            const auto bits = [](float x) { return std::bit_cast<u32>(x); };
            for (u32 attr = 0; attr < 128; ++attr) {
                machine.attributes[attr] = bits(99.0f);
                machine.centroid_attributes[attr] = bits(101.0f);
            }
            machine.attributes[31] = bits(0.5f);
            machine.centroid_attributes[31] = bits(0.25f);
            machine.attributes[84] = bits(4.0f);
            machine.centroid_attributes[84] = bits(imap == Shader::PixelImap::Constant ? 4.0f : 12.0f);
            // Different neighbouring attribute values expose a changed attribute index.
            machine.attributes[85] = bits(99.0f);
            machine.centroid_attributes[85] = bits(101.0f);
            machine.Execute(block);
            const float expected = attribute == 31 ? (centroid ? 0.25f : 0.5f) :
                imap == Shader::PixelImap::Constant ? 4.0f :
                imap == Shader::PixelImap::Perspective ? (centroid ? 3.0f : 2.0f) : (centroid ? 12.0f : 4.0f);
            REQUIRE(machine.regs[attribute == 31 ? 34 : 35] == bits(expected));
            u32 reads{};
            for (const auto& inst : block.Instructions()) if (inst.GetOpcode() == IR::Opcode::GetAttribute) {
                REQUIRE(inst.Flags<IR::AttributeSample>() == (centroid ? IR::AttributeSample::Centroid : IR::AttributeSample::Default));
                ++reads;
            }
            REQUIRE(reads == (attribute == 84 && imap == Shader::PixelImap::Perspective ? 2 : 1));
        }
}

TEST_CASE("Native IPA location extension leaves legacy Maxwell attribute reads unchanged", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x00237326,255,0x000e1054,0x000e6200}},VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    class LegacyEnvironment : public EmptyEnvironment {
    public:
        bool HasNativeRegisterCopies() const override { return false; }
    } env;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.IPA(lowered.instructions.front());
    ScalarNativeMachine machine;
    for (u32 attr = 0; attr < 128; ++attr) {
        machine.attributes[attr] = std::bit_cast<u32>(99.0f);
        machine.centroid_attributes[attr] = std::bit_cast<u32>(101.0f);
    }
    machine.centroid_attributes[84] = std::bit_cast<u32>(12.0f);
    machine.centroid_attributes[31] = std::bit_cast<u32>(0.25f);
    machine.attributes[84] = std::bit_cast<u32>(4.0f);
    machine.attributes[31] = std::bit_cast<u32>(0.5f);
    machine.Execute(block);
    REQUIRE(machine.regs[35] == std::bit_cast<u32>(2.0f));
    for (auto& inst : block.Instructions()) if (inst.GetOpcode() == IR::Opcode::GetAttribute)
        REQUIRE(inst.Flags<IR::AttributeSample>() == IR::AttributeSample::Default);
}

TEST_CASE("Native IPA keeps offset sample modes and extra operands refused", "[native-shader]") {
    const std::array<Native, 2> original{{{{0x00237326, 255, 0x000e1054, 0x000e6200}}, VertexTransform.back()}};
    for (u32 sample : {2U, 3U, 8U}) {
        auto input = original;
        input[0].words[2] = (input[0].words[2] & ~0xf000U) | (sample << 12);
        const auto lowered = Shader::Ampere::LowerToMaxwell(input);
        REQUIRE_FALSE(lowered);
        REQUIRE(lowered.error == "native IPA interpolation mode");
    }
    auto input = original;
    input[0].words[1] = 2; // the multiplier/extra operand is not part of IPA.PASS
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
    input = original;
    input[0].words[2] &= ~(7U << 17); // predicate destination is not PT
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}

TEST_CASE("Native constant interpolation retains attribute and flat input behavior", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x00047326, 255, 0x000e403c, 0}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(((lowered.instructions[0] >> 54) & 3) == 2);
    class FlatEnvironment : public EmptyEnvironment {
    public:
        FlatEnvironment() { sph.ps.imap_generic_vector[7].raw = 0x55; }
    } env;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.IPA(lowered.instructions[0]);
    u32 reads{};
    for (const auto& inst : block.Instructions()) {
        REQUIRE(inst.GetOpcode() != IR::Opcode::FPMul32);
        if (inst.GetOpcode() == IR::Opcode::GetAttribute) {
            REQUIRE(inst.Arg(0).Attribute() == IR::Attribute{60});
            ++reads;
        }
    }
    REQUIRE(reads == 1);
}


TEST_CASE("Native uniform predicate comparisons preserve all seven predicates and accumulation", "[native-shader]") {
    for (u32 output = 0; output < 7; ++output) {
        for (u32 combine = 0; combine < 3; ++combine) {
            for (bool invert : {false, true}) {
                std::array<Native, 2> input{{{{0x0700788c, 1, 0x0bfa5070, 0}}, VertexTransform.back()}};
                auto& w = input[0].words[2];
                w = (w & ~((7U << 17) | (15U << 23) | (3U << 10))) |
                    (output << 17) | (output << 23) | (u32{invert} << 26) | (combine << 10);
                Shader::ObjectPool<IR::Inst> pool;
                IR::Block block{pool};
                TranslateScalarNative(input, block);
                for (u32 bank : {0U, 0x2aU, 0x55U, 0x7fU}) {
                    for (u32 value : {0U, 1U, 2U, 0xffffffffU}) {
                        ScalarNativeMachine machine;
                        machine.regs[223] = value;
                        machine.regs[239] = bank;
                        for (u32 p = 0; p < 7; ++p) machine.predicates[p] = (p & 1) != 0;
                        const auto original = machine.predicates;
                        machine.Execute(block);
                        const bool a = value != 1;
                        const bool b = ((bank & (1U << (6 - output))) != 0) != invert;
                        const bool expected = combine == 0 ? a && b : combine == 1 ? a || b : a != b;
                        const u32 mask = 1U << (6 - output);
                        REQUIRE(machine.regs[239] == ((bank & ~mask) | (expected ? mask : 0U)));
                        REQUIRE(machine.predicates == original);
                        REQUIRE(machine.regs[223] == value);
                    }
                }
            }
        }
    }
}


TEST_CASE("Native uniform predicate LUT and ordinary copies keep separate banks", "[native-shader]") {
    for (u32 output = 0; output < 7; ++output) {
        for (u32 lut : {0x80U, 0x40U}) {
            std::array<Native, 2> input{{{{0x0000789c, 0, 0x00fce820, 0}}, VertexTransform.back()}};
            auto& w = input[0].words[2];
            w = (w & ~((7U << 17) | 7U | (31U << 8))) | (output << 17) | (lut & 7) | ((lut >> 3) << 8);
            Shader::ObjectPool<IR::Inst> pool;
            IR::Block block{pool};
            TranslateScalarNative(input, block);
            for (u32 bank = 0; bank < 128; ++bank) {
                ScalarNativeMachine machine;
                machine.regs[239] = bank;
                for (u32 p = 0; p < 7; ++p) machine.predicates[p] = (p & 1) != 0;
                const auto original = machine.predicates;
                machine.Execute(block);
                const bool expected = (bank & (1U << 5)) && (((bank & (1U << 4)) != 0) != (lut == 0x40));
                const u32 mask = 1U << (6 - output);
                REQUIRE(machine.regs[239] == ((bank & ~mask) | (expected ? mask : 0U)));
                REQUIRE(machine.predicates == original);
            }
        }
    }
    for (u32 source = 0; source < 7; ++source) {
        for (bool invert : {false, true}) {
            std::array<Native, 2> input{{{{0x0000781c, 0, 0x03f4f058, 0}}, VertexTransform.back()}};
            auto& w = input[0].words[2];
            const u32 lut = invert ? 0x40U : 0x80U;
            w = (w & ~((15U << 4) | 7U | (31U << 8))) | (source << 4) | (lut & 7) | ((lut >> 3) << 8);
            Shader::ObjectPool<IR::Inst> pool;
            IR::Block block{pool};
            TranslateScalarNative(input, block);
            for (u32 bank : {0U, 0x2aU, 0x55U, 0x7fU}) {
                ScalarNativeMachine machine;
                machine.regs[239] = bank;
                machine.predicates.fill(true);
                machine.Execute(block);
                REQUIRE(machine.predicates[2] == (((bank & (1U << (6 - source))) != 0) != invert));
                REQUIRE(machine.regs[239] == bank);
                for (u32 p = 0; p < 7; ++p) if (p != 2) REQUIRE(machine.predicates[p]);
            }
        }
    }
}


TEST_CASE("Native predicated uniform address arithmetic uses the selected uniform predicate", "[native-shader]") {
    const std::array<Native, 2> unsupported{{{{0x0405f891, 1, 0x0f8e103f, 0}}, VertexTransform.back()}};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(unsupported));
    for (u32 condition = 0; condition < 7; ++condition) {
        for (bool invert : {false, true}) {
            std::array<Native, 2> input{{{{0x04057891, 1, 0x0f8e103f, 0}}, VertexTransform.back()}};
            input[0].words[0] = (input[0].words[0] & ~0xf000U) | ((condition | (invert ? 8U : 0U)) << 12);
            const auto lowered = Shader::Ampere::LowerToMaxwell(input);
            REQUIRE(lowered);
            // The scalar evaluator ignores execution predicates, so check the real emitted guards separately.
            REQUIRE(((lowered.instructions[4] >> 16) & 15) == (6U | (invert ? 8U : 0U)));
            Shader::ObjectPool<IR::Inst> pool;
            IR::Block block{pool};
            const std::span prefix{lowered.instructions.data(), size_t{4}};
            EmptyEnvironment env;
            Shader::Degradations degradations;
            Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
            visitor.P2R_imm(prefix[0]);
            visitor.SHR_imm(prefix[1]);
            visitor.SHL_imm(prefix[2]);
            visitor.R2P_imm(prefix[3]);
            for (u32 bank : {0U, 0x2aU, 0x55U, 0x7fU}) {
                ScalarNativeMachine machine;
                machine.regs[239] = bank;
                machine.predicates.fill(true);
                machine.Execute(block);
                REQUIRE(machine.predicates[6] == ((bank & (1U << (6 - condition))) != 0));
                REQUIRE(machine.regs[239] == bank);
            }
        }
    }
}


TEST_CASE("Native unsigned clamp tracks the selected uniform predicate", "[native-shader]") {
    for (u32 condition = 0; condition < 7; ++condition) {
        std::array<Native, 3> input{{
            {{0x0400788c, 2, 0x0bf01070, 0}},
            {{0x04047287, 2, 0x08000000, 0}},
            VertexTransform.back(),
        }};
        input[1].words[0] = (input[1].words[0] & ~0xfffU) | 0x887;
        input[0].words[2] |= condition << 17;
        input[1].words[2] |= condition << 23;
        const auto lowered = Shader::Ampere::LowerToMaxwell(input);
        REQUIRE(lowered);
        REQUIRE(Shader::Maxwell::Decode(lowered.instructions[lowered.source_instruction_offsets[1]]) ==
                Shader::Maxwell::Opcode::IMNMX_imm);
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 value : {0U, 1U, 2U, 3U, 0xffffffffU}) {
            ScalarNativeMachine machine;
            machine.regs[220] = value;
            machine.regs[239] = 0x55;
            machine.predicates.fill(true);
            machine.Execute(block);
            REQUIRE(machine.regs[220] == std::min(value, 2U));
            for (bool pred : machine.predicates) REQUIRE(pred);
        }
        input[1].words[2] ^= 1U << 23;
        if (condition != 6) {
            const auto mismatch = Shader::Ampere::LowerToMaxwell(input);
            REQUIRE(mismatch);
            REQUIRE(Shader::Maxwell::Decode(mismatch.instructions[mismatch.source_instruction_offsets[1]]) !=
                    Shader::Maxwell::Opcode::IMNMX_imm);
        }
    }
}


TEST_CASE("Native predicate LUT masks its inverted middle input", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x0000781c, 0, 0x01fac470, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 bits = 0; bits < 128; ++bits) {
        ScalarNativeMachine machine;
        for (u32 p = 0; p < 7; ++p) machine.predicates[p] = ((bits >> p) & 1) != 0;
        auto expected = machine.predicates;
        expected[5] = expected[3] && !expected[6];
        machine.Execute(block);
        REQUIRE(machine.predicates == expected);
    }
}


TEST_CASE("Native cancellation retains its enclosing scopes at a parent join", "[native-shader]") {
    std::array<Native, 14> input{{
        {{0x27945, 192, 0x03800000, 0}},
        {{0x17945, 160, 0x03800000, 0}},
        {{0x7945, 128, 0x03800000, 0}},
        {{0x37945, 64, 0x03800000, 0}},
        {{0x38942, 0, 0x03800000, 0}},
        {{0x8947, 64, 0x03800000, 0}},
        {{0x27802, 1, 0xf00, 0}},
        {{0x37941, 0, 0x03800000, 0}},
        {{0x27802, 3, 0xf00, 0}},
        {{0x7918, 0, 0, 0}},
        {{0x7941, 0, 0x03800000, 0}},
        {{0x17941, 0, 0x03800000, 0}},
        {{0x27941, 0, 0x03800000, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    auto broken = input;
    broken[5].words[1] = 48;
    RequireTokenRefusal(broken);
    broken = input;
    broken[4].words[0] = 0x18942;
    RequireTokenRefusal(broken);
    std::vector<u64> code(0x50 / 8);
    for (const auto word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class BarrierEnvironment final : public EmptyEnvironment {
    public:
        explicit BarrierEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    INFO(cfg.Dot());
    const u32 offset = lowered.source_instruction_offsets[8];
    const Shader::Maxwell::Location continuation{0x50 + offset * 8 + ((offset + 1) / 3) * 8};
    for (bool predicate : {false, true}) {
        const auto* block = &*cfg.Functions().front().blocks.begin();
        bool visited_continuation = false, exited = false;
        std::string trace;
        for (u32 step = 0; step < 64 && block; ++step) {
            trace += std::to_string(block->begin.Offset()) + ":" + std::to_string(block->end.Offset()) + " ";
            visited_continuation |= !block->begin.IsVirtual() && block->Contains(continuation);
            if (block->end_class == Shader::Maxwell::Flow::EndClass::Exit) { exited = true; break; }
            const auto [pred, inverted] = block->cond.GetPred();
            REQUIRE(block->cond.GetFlowTest() == IR::FlowTest::T);
            REQUIRE((pred == IR::Pred::P0 || pred == IR::Pred::PT));
            const bool taken = (pred == IR::Pred::PT || predicate) != inverted;
            block = taken ? block->branch_true : block->branch_false;
        }
        REQUIRE(exited);
        INFO("path=" << trace << " marker=" << continuation.Offset());
        REQUIRE(visited_continuation == predicate);
    }
}


TEST_CASE("Native cube array shadow sample preserves layer XYZ reference and destination", "[native-shader]") {
    std::array<Native, 2> input{{{{0x20217b60, 0xe0801a44, 0x001e41ff, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<u32> reads;
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::GetRegister) reads.push_back(static_cast<u32>(inst.Arg(0).Reg()));
        if (inst.GetOpcode() == IR::Opcode::BoundImageSampleDrefImplicitLod) {
            REQUIRE(inst.Arg(0).U32() == 104);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorArrayCube);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().is_depth.Value() == 1);
            REQUIRE(inst.Arg(2).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{68});
            ++samples;
        }
    }
    REQUIRE(samples == 1);
    std::sort(reads.begin(), reads.end());
    REQUIRE(reads == std::vector<u32>{32, 33, 34, 35, 68});
    REQUIRE(block.Instructions().back().Arg(0).Reg() == IR::Reg{33});
    input[0].words[1] |= 1U << 28;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}


TEST_CASE("Native computed entry cannot bypass the sync before a warp memory barrier", "[native-shader]") {
    std::vector<u64> code(64);
    const std::array<u32, 4> offsets{0, 2, 4, 8};
    code[0x50 / 8] = 0xf0f800000007000fULL;
    code[0x68 / 8] = 0xef98000000070100ULL;
    Shader::Ampere::AppendNativeAddressMap(code, offsets);
    REQUIRE(Shader::Ampere::NativeProgramAddress(code, 0) == 0x50U);
    REQUIRE_FALSE(Shader::Ampere::NativeProgramAddress(code, 16));
    REQUIRE(Shader::Ampere::NativeProgramAddress(code, 32) == 0x78U);
    const auto restored = code;
    REQUIRE_FALSE(Shader::Ampere::NativeProgramAddress(restored, 16));
}


TEST_CASE("Native float predicate comparisons retain uniform values and source modifiers", "[native-shader]") {
    const auto ur = [](u32 index) { return 216U - (index / 16) * 16 + index % 16; };
    const bool absolute = GENERATE(false, true);
    const bool negate = GENERATE(false, true);
    for (u32 source : {0U, 5U, 15U, 16U, 17U, 18U, 30U, 32U, 46U, 48U, 62U, 63U}) {
        std::array<Native, 2> input{{{{0xff007c0b, source, 0x0bf53000, 0}}, VertexTransform.back()}};
        input[0].words[1] |= (u32{absolute} << 30) | (u32{negate} << 31);
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (float value : {-2.0f, -0.0f, 0.0f, 3.0f, std::numeric_limits<float>::infinity(),
                           -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
            ScalarNativeMachine machine;
            if (source != 63) machine.regs[ur(source)] = std::bit_cast<u32>(value);
            for (u32 p = 0; p < 7; ++p) machine.predicates[p] = (p & 1) != 0;
            auto expected = machine.predicates;
            float operand = source == 63 ? 0.0f : value;
            if (absolute) operand = std::abs(operand);
            if (negate) operand = -operand;
            expected[2] = 0.0f <= operand;
            machine.Execute(block);
            REQUIRE(machine.predicates == expected);
            if (source != 63) REQUIRE(machine.regs[ur(source)] == std::bit_cast<u32>(value));
        }
        // UR64 does not exist. Its bit (38) is outside the FSetP row's 6-bit uniform register field, so the unknown-bit
        // rule refuses it before the form's own range check, which no row bit can reach any more (S16.9 M14).
        input[0].words[1] = 64;
        REQUIRE(Shader::Ampere::LowerToMaxwell(input).error == "native bit 38 not known for FSetP");
    }
}


TEST_CASE("Native fused multiply add retains its uniform multiplier and aliased accumulator", "[native-shader]") {
    const bool saturate = GENERATE(false, true);
    std::array<Native, 2> input{{{{0x05127c23, 8, 0x08012012, 0}}, VertexTransform.back()}};
    if (!saturate) input[0].words[2] &= ~(1U << 13);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (const auto& values : std::array<std::array<float, 3>, 5>{{
        {{-1, 3, 2}}, {{3, 2, 0}}, {{0.25f, 2, 0.25f}}, {{-2, -3, -5}},
        {{1.0f + 0x1p-23f, 1.0f - 0x1p-23f, -1.0f}},
    }}) {
        ScalarNativeMachine machine;
        machine.regs[5] = std::bit_cast<u32>(values[0]);
        machine.regs[224] = std::bit_cast<u32>(values[1]);
        machine.regs[18] = std::bit_cast<u32>(values[2]);
        machine.predicates.fill(true);
        float expected = std::fma(values[0], values[1], values[2]);
        if (saturate) expected = std::clamp(expected, 0.0f, 1.0f);
        machine.Execute(block);
        REQUIRE(machine.regs[18] == std::bit_cast<u32>(expected));
        REQUIRE(machine.regs[5] == std::bit_cast<u32>(values[0]));
        REQUIRE(machine.regs[224] == std::bit_cast<u32>(values[1]));
        for (bool p : machine.predicates) REQUIRE(p);
    }
}


TEST_CASE("Native high LEA retains its constant base and high scaled word", "[native-shader]") {
    const u32 shift = GENERATE(0U, 1U, 16U, 30U, 31U);
    for (u32 destination : {5U, 7U}) {
        std::array<Native, 2> input{{{{0x05077a11, 0x00c00000, 0x078ff0ff, 0}}, VertexTransform.back()}};
        input[0].words[0] = (input[0].words[0] & ~0xff0000U) | (destination << 16);
        input[0].words[2] = (input[0].words[2] & ~(31U << 11)) | (shift << 11);
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 value : {0U, 1U, 0x80000000U, 0xffffffffU}) {
            for (u32 base : {0U, 1U, 0xffffffffU}) {
                ScalarNativeMachine machine;
                machine.regs[5] = value;
                machine.constants[u64{3} << 32] = base;
                machine.predicates.fill(true);
                machine.Execute(block);
                REQUIRE(machine.regs[destination] == static_cast<u32>((u64{value} << shift) >> 32) + base);
                if (destination != 5) REQUIRE(machine.regs[5] == value);
                for (bool pred : machine.predicates) REQUIRE(pred);
            }
        }
        input[0].words[2] &= ~(7U << 17);
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
    }
}


TEST_CASE("Native capture treats predicated NOINC forward exits as branches", "[native-shader]") {
    using Capture = Shader::Ampere::ProgramCaptureState;
    Capture loop;
    REQUIRE(loop.Observe(Native{{0x3944, 16, 0x03c00000, 0}}, 0) == Capture::Result::Continue);
    REQUIRE(loop.Observe(Native{{0x7947, 0xffffffe0, 0x0383ffff, 0}}, 1) == Capture::Result::Continue);
    REQUIRE(loop.Observe(VertexTransform.back(), 2) == Capture::Result::Complete);
    Capture forward;
    REQUIRE(forward.Observe(Native{{0x3944, 48, 0x03c00000, 0}}, 0) == Capture::Result::Continue);
    REQUIRE(forward.Observe(VertexTransform.back(), 1) == Capture::Result::Continue);
    REQUIRE(forward.Observe(VertexTransform.back(), 4) == Capture::Result::Complete);
}


TEST_CASE("Native uniform LUT preserves its bank and aliases its source", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x04047892, 0x3fffffff, 0x0f8ec03f, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 value : {0U, 1U, 0x3fffffffU, 0x80000000U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[220] = value;
        machine.regs[239] = 0x55;
        machine.predicates.fill(true);
        machine.Execute(block);
        REQUIRE(machine.regs[220] == (value & 0x3fffffffU));
        REQUIRE(machine.regs[239] == 0x55);
        for (bool p : machine.predicates) REQUIRE(p);
    }
}


TEST_CASE("Native unsigned conversion toward zero is exact at float precision boundaries", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x00077245, 2, 0x0020d000, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const std::array<std::pair<u32, u32>, 10> cases{{
        {0, 0}, {1, 0x3f800000}, {0x00ffffff, 0x4b7fffff}, {0x01000000, 0x4b800000},
        {0x01000001, 0x4b800000}, {0x01000003, 0x4b800001}, {0x7fffffff, 0x4effffff},
        {0x80000000, 0x4f000000}, {0x800000ff, 0x4f000000}, {0xffffffff, 0x4f7fffff},
    }};
    for (const auto& [source, expected] : cases) {
        ScalarNativeMachine machine;
        machine.regs[2] = source;
        machine.predicates.fill(true);
        machine.Execute(block);
        REQUIRE(machine.regs[7] == expected);
        REQUIRE(machine.regs[2] == source);
        for (bool p : machine.predicates) REQUIRE(p);
    }
}


TEST_CASE("Native scalar uniform add preserves wraparound and its source", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x00147c10, 4, 0x0fffe0ff, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 a : {0U, 1U, 0xffffffffU}) for (u32 b : {0U, 1U, 0x80000000U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[0] = a;
        machine.regs[220] = b;
        machine.Execute(block);
        REQUIRE(machine.regs[20] == a + b);
        REQUIRE(machine.regs[0] == a);
        REQUIRE(machine.regs[220] == b);
    }
}


TEST_CASE("Native scalar strong global loads retain device memory ordering", "[native-shader]") {
    const bool strong = GENERATE(false, true);
    const std::array<Native, 2> input{{{{0x14067381, 0, strong ? 0x001ea900U : 0x001e8900U, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[20] = 0x1000;
    machine.regs[21] = 0x22;
    machine.global[0x2200001000ULL] = 0xdeadbeef;
    machine.Execute(block);
    REQUIRE(machine.regs[6] == 0xdeadbeef);
    REQUIRE(machine.device_barriers == (strong ? 2U : 0U));
}


TEST_CASE("Native three source addition keeps negative immediates and negated third inputs", "[native-shader]") {
    const bool negate_c = GENERATE(false, true);
    for (u32 immediate : {0U, 33U, 0xffffff82U}) {
        std::array<Native, 2> input{{{{0x232b7810, immediate, 0x07ffe024, 0}}, VertexTransform.back()}};
        input[0].words[2] |= u32{negate_c} << 11;
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 a : {0U, 1U, 0x80000000U, 0xffffffffU}) for (u32 c : {0U, 1U, 0x80000000U, 0xffffffffU}) {
            ScalarNativeMachine machine;
            machine.regs[35] = a;
            machine.regs[36] = c;
            machine.Execute(block);
            REQUIRE(machine.regs[43] == a + immediate + (negate_c ? 0U - c : c));
            REQUIRE(machine.regs[35] == a);
            REQUIRE(machine.regs[36] == c);
        }
    }
}


TEST_CASE("Native permutation sign extends the low half without changing its source", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x3a377816, 0x9910, 0xff, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 value : {0U, 1U, 0x7fffU, 0x8000U, 0xffffU, 0xdead8000U, 0xabcd7fffU}) {
        ScalarNativeMachine machine;
        machine.regs[58] = value;
        machine.Execute(block);
        REQUIRE(machine.regs[55] == static_cast<u32>(static_cast<s32>(static_cast<s16>(value))));
        REQUIRE(machine.regs[58] == value);
    }
}


TEST_CASE("Native byte float conversions select all four bytes", "[native-shader]") {
    for (u32 byte = 0; byte < 4; ++byte) {
        const std::array<Native, 2> input{{{{0x003b7306, 33U | (byte << 28), 0x1000, 0}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        ScalarNativeMachine machine;
        machine.regs[33] = 0xff807f00;
        machine.Execute(block);
        REQUIRE(machine.regs[59] == std::bit_cast<u32>(static_cast<float>((0xff807f00U >> (byte * 8)) & 255U)));
        REQUIRE(machine.regs[33] == 0xff807f00);
    }
}


TEST_CASE("Native half float conversions select both halves, signed and unsigned", "[native-shader]") {
    // I2F.F32.{U,S}16 (bits 84-85 = 1) with the half in bits 60-61: the Ocarina's barrier computes read the high half
    // (S15.22). Each half has its sign bit set, so the wrong half or the wrong signedness gives another value.
    constexpr u32 source = 0x8001f00e;
    for (u32 half = 0; half < 2; ++half) {
        for (const bool is_signed : {false, true}) {
            const std::array<Native, 2> input{{{{0x003b7306, 33U | (half << 28), 0x00101000U | (is_signed ? 0x400U : 0U), 0}},
                                               VertexTransform.back()}};
            Shader::ObjectPool<IR::Inst> pool;
            IR::Block block{pool};
            TranslateScalarNative(input, block);
            ScalarNativeMachine machine;
            machine.regs[33] = source;
            machine.Execute(block);
            const u32 bits = (source >> (half * 16)) & 0xffff;
            const float expected = is_signed ? static_cast<float>(static_cast<s16>(bits)) : static_cast<float>(bits);
            INFO("half=" << half << " signed=" << is_signed);
            REQUIRE(machine.regs[59] == std::bit_cast<u32>(expected));
            REQUIRE(machine.regs[33] == source);
        }
    }
}


TEST_CASE("Native predicate LUT negates both first inputs", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x0000781c, 0, 0x027c0072, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 bits = 0; bits < 128; ++bits) {
        ScalarNativeMachine machine;
        for (u32 p = 0; p < 7; ++p) machine.predicates[p] = ((bits >> p) & 1) != 0;
        auto expected = machine.predicates;
        expected[6] = !expected[4] && !expected[0];
        machine.Execute(block);
        REQUIRE(machine.predicates == expected);
    }
}


TEST_CASE("Native uniform moves read the zero register without aliasing the bank", "[native-shader]") {
    const auto ur = [](u32 index) { return 216U - (index / 16) * 16 + index % 16; };
    for (u32 source : {0U, 5U, 15U, 16U, 17U, 18U, 30U, 32U, 46U, 48U, 62U, 63U}) {
        const std::array<Native, 2> input{{{{0x00047c82, source, 0x08000000, 0}}, VertexTransform.back()}};
        const auto lowered = Shader::Ampere::LowerToMaxwell(input);
        REQUIRE(lowered);
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        EmptyEnvironment env;
        Shader::Degradations degradations;
        Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
        visitor.MOV_reg(lowered.instructions[0]);
        ScalarNativeMachine machine;
        machine.regs.fill(0xa5a5a5a5);
        if (source != 63) machine.regs[ur(source)] = 0x12340000U | source;
        machine.Execute(block);
        REQUIRE(machine.regs[220] == (source == 63 ? 0U : 0x12340000U | source));
        REQUIRE(machine.regs[239] == 0xa5a5a5a5U);
    }
    for (u32 source : {64U, 255U}) {
        const std::array<Native, 2> input{{{{0x00047c82, source, 0x08000000, 0}}, VertexTransform.back()}};
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
    }
}


TEST_CASE("Native LUT30 clears selected bits and preserves aliased sources", "[native-shader]") {
    for (u32 destination : {0U, 1U, 3U}) {
        const std::array<Native, 2> input{{{{0x00007212U | (destination << 16), 1, 0x078e3002, 0}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 a : {0U, 1U, 0xaaaaaaaaU, 0xffffffffU})
            for (u32 b : {0U, 1U, 0x55555555U, 0xffffffffU}) {
                ScalarNativeMachine machine;
                machine.regs[0] = a; machine.regs[1] = b; machine.regs[2] = 0xffffffff;
                machine.predicates.fill(true);
                machine.Execute(block);
                REQUIRE(machine.regs[destination] == (a & ~b));
                for (bool predicate : machine.predicates) REQUIRE(predicate);
            }
    }
}


TEST_CASE("Native uniform logical right shift retains unsigned high bits", "[native-shader]") {
    for (u32 shift : {0U, 1U, 2U, 16U, 31U, 32U}) {
        const std::array<Native, 2> input{{{{0x3f057899, shift, 0x08011604, 0}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 value : {0U, 1U, 0x7fffffffU, 0x80000000U, 0xffffffffU}) {
            ScalarNativeMachine machine;
            machine.regs[220] = value;
            machine.Execute(block);
            REQUIRE(machine.regs[221] == (shift < 32 ? value >> shift : 0U));
            REQUIRE(machine.regs[220] == value);
        }
    }
}


TEST_CASE("Native uniform permutation sign extends its low half and supports aliasing", "[native-shader]") {
    for (u32 destination : {6U, 8U}) {
        const std::array<Native, 2> input{{{{0x08007896U | (destination << 16), 0x9910, 0x0800003f, 0}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 value : {0U, 1U, 0x7fffU, 0x8000U, 0xffffU, 0xdead8000U, 0xabcd7fffU}) {
            ScalarNativeMachine machine;
            machine.regs[224] = value;
            machine.Execute(block);
            REQUIRE(machine.regs[destination + 216] == static_cast<u32>(static_cast<s32>(static_cast<s16>(value))));
            if (destination != 8) REQUIRE(machine.regs[224] == value);
        }
    }
}


TEST_CASE("Native uniform bit tests update one uniform predicate and preserve scalar predicates", "[native-shader]") {
    const u32 bit_mask = GENERATE(0U, 1U, 0x20000U, 0x40000U, 0xffffffffU);
    for (u32 output = 0; output < 7; ++output) {
        const std::array<Native, 2> input{{{{0x0a3f7892, bit_mask, 0x0f80c03fU | (output << 17), 0}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 value : {0U, 1U, 2U, 0x20000U, 0x40000U, 0x80000000U, 0xffffffffU})
            for (u32 bank : {0U, 0x55U, 0x7fU}) {
                ScalarNativeMachine machine;
                machine.regs[226] = value; machine.regs[239] = bank;
                machine.predicates = {true, false, true, false, true, false, true};
                const auto original = machine.predicates;
                machine.Execute(block);
                const u32 mask = 1U << (6 - output);
                REQUIRE(machine.regs[239] == ((bank & ~mask) | ((value & bit_mask) ? mask : 0U)));
                REQUIRE(machine.predicates == original);
                REQUIRE(machine.regs[226] == value);
            }
    }
}


TEST_CASE("Native uniform register effective addresses preserve scaled addition and aliasing", "[native-shader]") {
    for (u32 shift : {0U, 1U, 2U, 16U, 31U}) {
        const std::array<Native, 2> input{{{{0x05047291, 8, 0x0f8e003fU | (shift << 11), 0}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 value : {0U, 1U, 0x80000000U, 0xffffffffU}) {
            ScalarNativeMachine machine;
            machine.regs[221] = value; machine.regs[224] = 0xfffffff0;
            machine.Execute(block);
            REQUIRE(machine.regs[220] == ((value << shift) + 0xfffffff0U));
            REQUIRE(machine.regs[221] == value);
            REQUIRE(machine.regs[224] == 0xfffffff0U);
        }
    }
}


TEST_CASE("Native uniform global reduction preserves its full pointer and wrapping addend", "[native-shader]") {
    const std::array<Native, 2> input{{{{0xff00798e, 0, 0x0c10e104, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 low : {0U, 0xfffffff0U, 0xfffffffcU}) {
        ScalarNativeMachine machine;
        machine.regs[220] = low; machine.regs[221] = 0x21; machine.regs[0] = 17;
        const u64 address = 0x2100000000ULL | low;
        machine.global[address] = 0xfffffff8;
        machine.Execute(block);
        REQUIRE(machine.global == std::unordered_map<u64, u32>{{address, 9}});
        REQUIRE(machine.regs[220] == low);
        REQUIRE(machine.regs[221] == 0x21);
        REQUIRE(machine.regs[0] == 17);
    }
}


TEST_CASE("Native XOR and inverted outer-input LUTs retain data and predicate truth tables", "[native-shader]") {
    for (u32 lut : {4U, 0x0cU, 0x3cU}) {
        for (u32 destination : {0U, 1U, 2U, 3U}) {
            const std::array<Native, 2> input{{{{0x00007212U | (destination << 16), 1, 0x07820002U | (lut << 8), 0}}, VertexTransform.back()}};
            Shader::ObjectPool<IR::Inst> pool;
            IR::Block block{pool};
            TranslateScalarNative(input, block);
            for (u32 a : {0U, 1U, 0xaaaaaaaaU, 0xffffffffU})
                for (u32 b : {0U, 1U, 0x55555555U, 0xffffffffU})
                    for (u32 c : {0U, 1U, 0xccccccccU, 0xffffffffU}) {
                        ScalarNativeMachine machine;
                        machine.regs[0] = a; machine.regs[1] = b; machine.regs[2] = c;
                        machine.predicates.fill(true);
                        machine.Execute(block);
                        const u32 expected = lut == 4 ? (~a & b & ~c) : lut == 0x0c ? (~a & b) : (a ^ b);
                        REQUIRE(machine.regs[destination] == expected);
                        REQUIRE(machine.predicates[1] == (expected != 0));
                        for (u32 p = 0; p < 7; ++p) if (p != 1) REQUIRE(machine.predicates[p]);
                    }
        }
    }
}


TEST_CASE("Native uniform carry chains preserve 64-bit overflow and both predicate banks", "[native-shader]") {
    for (u32 output = 0; output < 7; ++output) {
        const std::array<Native, 3> input{{
            {{0x04047290, 8, 0x0ff1e03fU | (output << 17), 0}},
            {{0x3f057290, 9, 0x087fe43fU | (output << 23), 0}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 a : {0U, 1U, 0xfffffff0U, 0xffffffffU})
            for (u32 b : {0U, 1U, 32U, 0xffffffffU})
                for (u32 high : {0U, 0xffffffffU}) {
                    ScalarNativeMachine machine;
                    machine.regs[220] = a; machine.regs[224] = b; machine.regs[225] = high;
                    machine.regs[239] = 0x55;
                    machine.predicates = {true, false, true, false, true, false, true};
                    const auto predicates = machine.predicates;
                    machine.Execute(block);
                    const u64 sum = u64{a} + b;
                    const u32 mask = 1U << (6 - output);
                    REQUIRE(machine.regs[220] == static_cast<u32>(sum));
                    REQUIRE(machine.regs[221] == high + static_cast<u32>(sum >> 32));
                    REQUIRE(machine.regs[239] == ((0x55U & ~mask) | ((sum >> 32) ? mask : 0U)));
                    REQUIRE(machine.predicates == predicates);
                    REQUIRE(machine.regs[224] == b);
                }
    }
}


TEST_CASE("Native upper uniform registers remain separate from predicate state", "[native-shader]") {
    const std::array<Native, 4> input{{
        {{0x00107882, 0xffffffff, 0, 0}},
        {{0x00117882, 0x12345678, 0, 0}},
        {{0x10107890, 2, 0x0fffe03f, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[239] = 0x55;
    machine.regs[232] = 0xabcdef12;
    machine.regs[233] = 0x76543210;
    machine.Execute(block);
    REQUIRE(machine.regs[200] == 1);
    REQUIRE(machine.regs[201] == 0x12345678);
    REQUIRE(machine.regs[239] == 0x55);
    REQUIRE(machine.regs[232] == 0xabcdef12);
    REQUIRE(machine.regs[233] == 0x76543210);
}


TEST_CASE("Native uniform predicate extraction selects UP0 without changing either bank", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x3f067883, 1, 0x08000000, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 bank = 0; bank < 128; ++bank) {
        ScalarNativeMachine machine;
        machine.regs[239] = bank;
        machine.predicates.fill(true);
        machine.Execute(block);
        REQUIRE(machine.regs[222] == ((bank >> 6) & 1));
        REQUIRE(machine.regs[239] == bank);
        for (bool predicate : machine.predicates) REQUIRE(predicate);
    }
}


TEST_CASE("Native multi-scoreboard dependency waits retain surrounding dataflow", "[native-shader]") {
    const std::array<Native, 3> input{{{{0x00007802, 17, 0x00000f00, 0}},
        {{0x0000791a, 0x800e, 0, 0}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.instructions.size() == 2);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.Execute(block);
    REQUIRE(machine.regs[0] == 17);
}


TEST_CASE("Native scalar effective addresses add the selected uniform base", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x351c7c11, 5, 0x0f8e10ff, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 value : {0U, 1U, 0x80000000U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[53] = value; machine.regs[221] = 0xfffffff0;
        machine.Execute(block);
        REQUIRE(machine.regs[28] == ((value << 2) + 0xfffffff0U));
        REQUIRE(machine.regs[53] == value);
        REQUIRE(machine.regs[221] == 0xfffffff0U);
    }
}


TEST_CASE("Native mixed predicate AND retains its scalar input and uniform bank", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x0000781c, 0, 0x00f4e848, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 bank = 0; bank < 128; ++bank)
        for (bool scalar : {false, true}) {
            ScalarNativeMachine machine;
            machine.regs[239] = bank;
            machine.predicates.fill(true); machine.predicates[1] = scalar;
            auto expected = machine.predicates;
            expected[2] = scalar && !(bank & (1U << 2));
            machine.Execute(block);
            REQUIRE(machine.predicates == expected);
            REQUIRE(machine.regs[239] == bank);
        }
}


TEST_CASE("Native uniform shifts honor their uniform execution predicate", "[native-shader]") {
    for (u32 condition = 0; condition < 7; ++condition)
        for (bool invert : {false, true}) {
            const std::array<Native, 2> input{{{{0x3f070899U | ((condition | (invert ? 8U : 0U)) << 12), 2, 0x08011606, 0}}, VertexTransform.back()}};
            const auto lowered = Shader::Ampere::LowerToMaxwell(input);
            REQUIRE(lowered);
            REQUIRE(((lowered.instructions[4] >> 16) & 15) == (6U | (invert ? 8U : 0U)));
            REQUIRE(Shader::Maxwell::Decode(lowered.instructions[4]) == Shader::Maxwell::Opcode::SHR_imm);
            REQUIRE(Shader::Maxwell::Decode(lowered.instructions[5]) == Shader::Maxwell::Opcode::R2P_imm);
        }
}


TEST_CASE("Native shared loads retain uniform offsets and their byte displacement", "[native-shader]") {
    const std::array<Native, 2> input{{{{0xff1c7984, 0x13009, 0x08000800, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 address : {0U, 4U, 128U}) {
        ScalarNativeMachine machine;
        machine.regs[225] = address;
        machine.shared[address + 0x130] = 0x12345678;
        machine.Execute(block);
        REQUIRE(machine.regs[28] == 0x12345678);
        REQUIRE(machine.regs[225] == address);
    }
}


TEST_CASE("Native uniform shared stores and loads retain their data and displacement", "[native-shader]") {
    const std::array<Native, 3> input{{{{0xff007988, 0x13020, 0x08000809, 0}},
        {{0xff1c7984, 0x13009, 0x08000800, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[225] = 64; machine.regs[32] = 0x12345678;
    machine.Execute(block);
    REQUIRE(machine.shared == std::unordered_map<u64, u32>{{64 + 0x130, 0x12345678}});
    REQUIRE(machine.regs[28] == 0x12345678);
    REQUIRE(machine.regs[225] == 64);
}


TEST_CASE("Native constant signed minmax retains negative bounds and execution predicates", "[native-shader]") {
    const std::array<Native, 2> input{{{{0xff017a17, 0xa00, 0x07800200, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (s32 value : {-10, -1, 0, 1, 100}) {
        ScalarNativeMachine machine;
        machine.constants[0x28] = static_cast<u32>(value);
        machine.Execute(block);
        REQUIRE(machine.regs[1] == static_cast<u32>(std::max(0, value)));
    }
    auto predicated = input;
    predicated[0].words[0] = 0xff01aa17;
    const auto lowered = Shader::Ampere::LowerToMaxwell(predicated);
    REQUIRE(lowered);
    for (u64 instruction : std::span{lowered.instructions}.first(lowered.instructions.size() - 1))
        REQUIRE(((instruction >> 16) & 15) == 10);
}


TEST_CASE("Native wide global stores preserve all words across a low-address carry", "[native-shader]") {
    for (u32 width : {4U, 5U, 6U}) {
        const std::array<Native, 2> input{{{{0x00007386, 12, 0x0010a100U | (width << 9), 0}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        ScalarNativeMachine machine;
        machine.regs[0] = 0xfffffffc; machine.regs[1] = 0x21;
        const u32 words = 1U << (width - 4);
        for (u32 i = 0; i < words; ++i) machine.regs[12 + i] = 0x12345678 + i;
        machine.Execute(block);
        REQUIRE(machine.global.size() == words);
        for (u32 i = 0; i < words; ++i)
            REQUIRE(machine.global.at(0x21fffffffcULL + i * 4) == 0x12345678 + i);
    }
}


TEST_CASE("Native split cancellation visits only its selected cleanup path", "[native-shader]") {
    std::array<Native, 14> input{{
        {{0x7945, 192, 0x03800000, 0}},
        {{0x17945, 80, 0x03800000, 0}},
        {{0x10942, 0, 0x03800000, 0}},
        {{0x8947, 32, 0x03800000, 0}},
        {{0x7947, 64, 0x03800000, 0}},
        {{0x27802, 99, 0xf00, 0}},
        {{0x17941, 0, 0x03800000, 0}},
        {{0x27802, 2, 0xf00, 0}},
        {{0x7947, 48, 0x03800000, 0}},
        {{0x27802, 3, 0xf00, 0}},
        {{0x7947, 16, 0x03800000, 0}},
        {{0x27802, 99, 0xf00, 0}},
        {{0x7941, 0, 0x03800000, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    auto broken = input;
    broken[3].words[0] ^= 0x8000;
    RequireTokenRefusal(broken);
    broken = input;
    broken[10].words[1] = static_cast<u32>(-32);
    RequireTokenRefusal(broken);
    std::vector<u64> code(0x50 / 8);
    for (const auto word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class BarrierEnvironment final : public EmptyEnvironment {
    public:
        explicit BarrierEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    INFO(cfg.Dot());
    const u32 offset = lowered.source_instruction_offsets[9];
    const Shader::Maxwell::Location continuation{0x50 + offset * 8 + ((offset + 1) / 3) * 8};
    for (bool predicate : {false, true}) {
        const auto* block = &*cfg.Functions().front().blocks.begin();
        bool visited_continuation = false, exited = false;
        std::string trace;
        for (u32 step = 0; step < 64 && block; ++step) {
            trace += std::to_string(block->begin.Offset()) + ":" + std::to_string(block->end.Offset()) + " ";
            visited_continuation |= !block->begin.IsVirtual() && block->Contains(continuation);
            if (block->end_class == Shader::Maxwell::Flow::EndClass::Exit) { exited = true; break; }
            const auto [pred, inverted] = block->cond.GetPred();
            REQUIRE(block->cond.GetFlowTest() == IR::FlowTest::T);
            REQUIRE((pred == IR::Pred::P0 || pred == IR::Pred::PT));
            const bool taken = (pred == IR::Pred::PT || predicate) != inverted;
            block = taken ? block->branch_true : block->branch_false;
        }
        REQUIRE(exited);
        INFO("path=" << trace << " marker=" << continuation.Offset());
        REQUIRE(visited_continuation == predicate);
    }
}


TEST_CASE("Native split cancellation proves a forward cleanup after intervening data", "[native-shader]") {
    std::array<Native, 14> input{{
        {{0x7945, 192, 0x03800000, 0}},
        {{0x17945, 80, 0x03800000, 0}},
        {{0x10942, 0, 0x03800000, 0}},
        {{0x8947, 32, 0x03800000, 0}},
        {{0x27802, 1, 0xf00, 0}},
        {{0x7947, 48, 0x03800000, 0}},
        {{0x17941, 0, 0x03800000, 0}},
        {{0x27802, 2, 0xf00, 0}},
        {{0x7947, 48, 0x03800000, 0}},
        {{0x27802, 3, 0xf00, 0}},
        {{0x7947, 16, 0x03800000, 0}},
        {{0x27802, 99, 0xf00, 0}},
        {{0x7941, 0, 0x03800000, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    auto broken = input;
    broken[3].words[0] ^= 0x8000;
    RequireTokenRefusal(broken);
    broken = input;
    broken[10].words[1] = static_cast<u32>(-32);
    RequireTokenRefusal(broken);
    std::vector<u64> code(0x50 / 8);
    for (const auto word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class BarrierEnvironment final : public EmptyEnvironment {
    public:
        explicit BarrierEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    INFO(cfg.Dot());
    const u32 offset = lowered.source_instruction_offsets[9];
    const Shader::Maxwell::Location continuation{0x50 + offset * 8 + ((offset + 1) / 3) * 8};
    for (bool predicate : {false, true}) {
        const auto* block = &*cfg.Functions().front().blocks.begin();
        bool visited_continuation = false, exited = false;
        std::string trace;
        for (u32 step = 0; step < 64 && block; ++step) {
            trace += std::to_string(block->begin.Offset()) + ":" + std::to_string(block->end.Offset()) + " ";
            visited_continuation |= !block->begin.IsVirtual() && block->Contains(continuation);
            if (block->end_class == Shader::Maxwell::Flow::EndClass::Exit) { exited = true; break; }
            const auto [pred, inverted] = block->cond.GetPred();
            REQUIRE(block->cond.GetFlowTest() == IR::FlowTest::T);
            REQUIRE((pred == IR::Pred::P0 || pred == IR::Pred::PT));
            const bool taken = (pred == IR::Pred::PT || predicate) != inverted;
            block = taken ? block->branch_true : block->branch_false;
        }
        REQUIRE(exited);
        INFO("path=" << trace << " marker=" << continuation.Offset());
        REQUIRE(visited_continuation == predicate);
    }
}


namespace {
// S15.5 and S15.8 (B2a): BSSY B0, BSSY B1, BREAK B1 under `guard`, the `moves`, BRA under `guard` to the outer join,
// BSYNC B1, MOV R8 = 9 (the normal path's work), BSYNC B0. The branch goes straight to the outer join, so only the run
// of moves between the BREAK and the branch is under test.
std::vector<Native> BreakRunProgram(const std::vector<Native>& moves, u32 guard = 0) {
    const u32 n = static_cast<u32>(moves.size());
    const u32 sync1 = 4 + n, sync0 = 6 + n;
    std::vector<Native> program;
    program.push_back({{0x7945, sync0 * 16, 0x03800000, 0}});
    program.push_back({{0x17945, sync1 * 16 - 16, 0x03800000, 0}});
    program.push_back({{0x10942U | (guard << 12), 0, 0x03800000, 0}});
    program.insert(program.end(), moves.begin(), moves.end());
    program.push_back({{0x0947U | (guard << 12), 32, 0x03800000, 0}});
    program.push_back({{0x17941, 0, 0x03800000, 0}});
    program.push_back({{0x00087802, 9, 0xf00, 0}});
    program.push_back({{0x7941, 0, 0x03800000, 0}});
    program.push_back(VertexTransform.back());
    return program;
}
// The four move forms of S15.5, under `guard`: MOV R2 = R4, MOV R3 = 0x1234, IMAD R5 (move form), IMAD R7 (immediate).
std::vector<Native> FourMoves(u32 guard = 0) {
    return {{{0x00020202U | (guard << 12), 4, 0xf00, 0}},
            {{0x00030802U | (guard << 12), 0x1234, 0xf00, 0}},
            {{0xff050224U | (guard << 12), 255, 0x078e00ff, 0}},
            {{0xff070424U | (guard << 12), 0x55, 0x078e00ff, 0}}};
}
} // namespace

TEST_CASE("Native cancellation accepts a run of guarded moves before the exit branch", "[native-shader]") {
    // T1 (S15.5): the four forms, one each, with the BREAK's guard; and the sibling with no guard on either.
    const u32 guard = GENERATE(0U, 7U);
    const auto input = BreakRunProgram(FourMoves(guard), guard);
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    INFO("guard=" << guard << " offset=" << lowered.error_offset << " error=" << lowered.error);
    REQUIRE(lowered);
    // The moves keep their own guard in the emitted code.
    for (u32 index = 3; index < 7; ++index) {
        const u64 word = lowered.instructions.at(lowered.source_instruction_offsets.at(index));
        REQUIRE(((word >> 16) & 0xf) == guard);
    }
    std::vector<u64> code(0x50 / 8);
    for (const auto word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class RunEnvironment final : public EmptyEnvironment {
    public:
        explicit RunEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    INFO(cfg.Dot());
    const u32 offset = lowered.source_instruction_offsets[9];
    const Shader::Maxwell::Location normal_work{0x50 + offset * 8 + ((offset + 1) / 3) * 8};
    for (const bool p0 : {false, true}) {
        const auto* block = &*cfg.Functions().front().blocks.begin();
        bool worked{}, exited{};
        for (u32 step = 0; step < 64 && block; ++step) {
            worked |= !block->begin.IsVirtual() && block->Contains(normal_work);
            if (block->end_class == Shader::Maxwell::Flow::EndClass::Exit) { exited = true; break; }
            const auto [pred, inverted] = block->cond.GetPred();
            REQUIRE(block->cond.GetFlowTest() == IR::FlowTest::T);
            REQUIRE((pred == IR::Pred::P0 || pred == IR::Pred::PT));
            const bool value = pred == IR::Pred::PT || p0;
            block = value != inverted ? block->branch_true : block->branch_false;
        }
        INFO("P0=" << p0);
        REQUIRE(exited);
        // The lanes that take the BREAK leave by the branch and skip the normal path's work; the others do it.
        REQUIRE(worked == (guard != 7 && !p0));
    }
}

namespace {
// S15.22, form D of S15.11: a BREAK of the innermost of three scopes with the middle one still open, which the token mode
// refuses ("native barrier cancellation mode"). BSSY B0, B1, B2; @P0 BREAK B2; @P0 BRA to BSYNC B0; BSYNC B2; BSYNC B1;
// MOV R8 = 9 (the normal path's work); BSYNC B0; EXIT. The lanes of P0 skip the work, the others do it.
std::vector<Native> FormDProgram() {
    return {{{0x00007945, 9 * 16 - 16, 0x03800000, 0}},  // 0 BSSY B0, join 9
            {{0x00017945, 7 * 16 - 32, 0x03800000, 0}},  // 1 BSSY B1, join 7
            {{0x00027945, 6 * 16 - 48, 0x03800000, 0}},  // 2 BSSY B2, join 6
            {{0x00020942, 0, 0x03800000, 0}},            // 3 @P0 BREAK B2
            {{0x00000947, 3 * 16, 0x03800000, 0}},       // 4 @P0 BRA to 8
            {{0x00027941, 0, 0x03800000, 0}},            // 5 BSYNC B2
            {{0x00017941, 0, 0x03800000, 0}},            // 6 BSYNC B1
            {{0x00087802, 9, 0xf00, 0}},                 // 7 MOV R8 = 9
            {{0x00007941, 0, 0x03800000, 0}},            // 8 BSYNC B0
            VertexTransform.back()};                     // 9 EXIT
}
bool HasFlowToken(const Shader::Ampere::LoweredProgram& lowered) {
    return std::ranges::any_of(lowered.instructions, [](u64 word) {
        const u64 top = word >> 52; // SSY, PBK, SYNC, BRK
        return top == 0xe29 || top == 0xe2a || top == 0xf0f || top == 0xe34;
    });
}
} // namespace

TEST_CASE("Native barrier no-op mode never takes a program the token mode accepts", "[native-shader]") {
    // T1 (S15.16, S15.22): with the fallback on, an accepted program keeps the token mode and its words.
    for (const u32 guard : {0U, 7U}) {
        const auto input = BreakRunProgram(FourMoves(guard), guard);
        const auto tokens = Shader::Ampere::LowerToMaxwell(input);
        const auto fallback = Shader::Ampere::LowerToMaxwell(input, {}, false, false, 0, true);
        INFO("guard=" << guard);
        REQUIRE(tokens);
        REQUIRE(fallback);
        REQUIRE(fallback.barrier_mode == Shader::Ampere::BarrierMode::Tokens);
        REQUIRE(fallback.barrier_noops == 0);
        REQUIRE(fallback.token_refusal.empty());
        REQUIRE(fallback.instructions == tokens.instructions);
        REQUIRE(fallback.source_instruction_offsets == tokens.source_instruction_offsets);
        REQUIRE(HasFlowToken(fallback));
    }
}

TEST_CASE("Native barrier no-op mode lowers a break with another inner scope open", "[native-shader]") {
    // T2 (S15.22): the token mode refuses form D; without the fallback it stays refused; with it, the no-op mode lowers
    // the program with no Maxwell flow token, keeps the token refusal, and the lanes of P0 still skip the work.
    const auto input = FormDProgram();
    const auto pass = Shader::Ampere::LowerToMaxwellPass(input, {}, false, false, 0, 216);
    REQUIRE_FALSE(pass);
    REQUIRE(pass.error == "native barrier cancellation mode");
    REQUIRE(pass.error_offset == 3 * 16);
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
    const auto lowered = Shader::Ampere::LowerToMaxwell(input, {}, false, false, 0, true);
    INFO("offset=" << lowered.error_offset << " error=" << lowered.error);
    REQUIRE(lowered);
    REQUIRE(lowered.barrier_mode == Shader::Ampere::BarrierMode::NoOp);
    REQUIRE(lowered.barrier_noops == 7); // three BSSY, three BSYNC, one BREAK
    REQUIRE(lowered.token_refusal == "native barrier cancellation mode");
    REQUIRE(lowered.token_refusal_offset == 3 * 16);
    REQUIRE_FALSE(HasFlowToken(lowered));
    std::vector<u64> code(0x50 / 8);
    for (const auto word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class RunEnvironment final : public EmptyEnvironment {
    public:
        explicit RunEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    INFO(cfg.Dot());
    const u32 offset = lowered.source_instruction_offsets[7];
    const Shader::Maxwell::Location normal_work{0x50 + offset * 8 + ((offset + 1) / 3) * 8};
    for (const bool p0 : {false, true}) {
        const auto* block = &*cfg.Functions().front().blocks.begin();
        bool worked{}, exited{};
        for (u32 step = 0; step < 64 && block; ++step) {
            worked |= !block->begin.IsVirtual() && block->Contains(normal_work);
            if (block->end_class == Shader::Maxwell::Flow::EndClass::Exit) { exited = true; break; }
            const auto [pred, inverted] = block->cond.GetPred();
            REQUIRE(block->cond.GetFlowTest() == IR::FlowTest::T);
            REQUIRE((pred == IR::Pred::P0 || pred == IR::Pred::PT));
            const bool value = pred == IR::Pred::PT || p0;
            block = value != inverted ? block->branch_true : block->branch_false;
        }
        INFO("P0=" << p0);
        REQUIRE(exited);
        REQUIRE(worked == !p0);
    }
}

TEST_CASE("Native exit inside an open reconvergence scope is lowered in the barrier no-op mode", "[native-shader]") {
    // S15.33 (B5): the Bananza's fragment program 0x29173bc200 from its BSSY to the instruction after the BSYNC (dump
    // 2026-11-11-jogos, rejected_at_180): branches, a discard, then an unconditional EXIT before the BSYNC.
    const std::vector<Native> program{
        {{0x00007945, 0x00000090, 0x03800000, 0x000fe200}}, // BSSY B0, join after the BSYNC
        {{0x00009947, 0x00000030, 0x03800000, 0x000fea00}},
        {{0x0600780c, 0x00000003, 0x03f05070, 0x000fda00}},
        {{0x00008947, 0x00000030, 0x03800000, 0x000fea00}},
        {{0x00007947, 0x00000040, 0x03800000, 0x000fea00}},
        {{0x0600780c, 0x00000001, 0x03f05070, 0x000fda00}},
        {{0x00000947, 0x00000020, 0x03800000, 0x000fea00}},
        {{0x0000795b, 0x00000000, 0x03800000, 0x000fea00}}, // discard
        {{0x0000794d, 0x00000000, 0x03800000, 0x000fea00}}, // EXIT with B0 open
        {{0x00007941, 0x00000000, 0x03800000, 0x000fea00}}, // BSYNC B0
        VertexTransform.back(),
    };
    const auto tokens = Shader::Ampere::LowerToMaxwell(program, {}, false, false, 0, false);
    INFO("tokens: offset=" << tokens.error_offset << " error=" << tokens.error);
    REQUIRE_FALSE(tokens);
    REQUIRE(tokens.error == "native unclosed reconvergence scope");
    REQUIRE(tokens.error_offset == 8 * 16);
    const auto lowered = Shader::Ampere::LowerToMaxwell(program, {}, false, false, 0, true);
    INFO("no-op: offset=" << lowered.error_offset << " error=" << lowered.error);
    REQUIRE(lowered);
    REQUIRE(lowered.barrier_mode == Shader::Ampere::BarrierMode::NoOp);
    REQUIRE(lowered.token_refusal == "native unclosed reconvergence scope");
    REQUIRE(lowered.token_refusal_offset == 8 * 16);
}

TEST_CASE("Native barrier no-op mode is not opened by other refusals and still refuses a malformed program", "[native-shader]") {
    // T3 (S15.22, S15.33): refusals other than the two barrier ones and the exit inside an open scope keep the token mode
    // and its message.
    const auto keeps_tokens = [](const char* what, const std::vector<Native>& program, std::string_view error) {
        const auto lowered = Shader::Ampere::LowerToMaxwell(program, {}, false, false, 0, true);
        INFO(what << ": offset=" << lowered.error_offset << " error=" << lowered.error);
        REQUIRE_FALSE(lowered);
        REQUIRE(lowered.error == error);
        REQUIRE(lowered.barrier_mode == Shader::Ampere::BarrierMode::Tokens);
        REQUIRE(lowered.token_refusal.empty());
    };
    keeps_tokens("sync of another token",
                 {{{0x00007945, 3 * 16 - 16, 0x03800000, 0}}, {{0x00017941, 0, 0x03800000, 0}},
                  {{0x00007941, 0, 0x03800000, 0}}, VertexTransform.back()},
                 "native reconvergence token");
    keeps_tokens("unsupported opcode", {{{0x00007fff, 0, 0, 0}}, VertexTransform.back()}, "unsupported native opcode");
    // T4 (S15.22): form D with a defect after the BREAK: the token mode refuses at the BREAK, the no-op mode at the defect.
    const auto refuses_noop = [](const char* what, const std::vector<Native>& program, std::string_view error, u32 at) {
        const auto lowered = Shader::Ampere::LowerToMaxwell(program, {}, false, false, 0, true);
        INFO(what << ": offset=" << lowered.error_offset << " error=" << lowered.error);
        REQUIRE_FALSE(lowered);
        REQUIRE(lowered.barrier_mode == Shader::Ampere::BarrierMode::NoOp);
        REQUIRE(lowered.error == error);
        REQUIRE(lowered.error_offset == at * 16);
        REQUIRE(lowered.token_refusal == "native barrier cancellation mode");
    };
    auto order = FormDProgram();
    std::swap(order[5], order[6]); // BSYNC B1 before BSYNC B2
    refuses_noop("syncs out of order", order, "native reconvergence token", 5);
    auto closed = FormDProgram();
    closed[3].words[0] = 0x00030942; // BREAK B3, never opened
    refuses_noop("break of a closed token", closed, "native barrier cancellation scope", 3);
    auto twice = FormDProgram();
    twice[2].words[0] = 0x00017945; // BSSY B1 inside B1
    // The token mode refuses the nested token first, so the no-op mode is not opened.
    keeps_tokens("token opened twice", twice, "native nested reconvergence token");
    auto bmov = FormDProgram();
    bmov[7] = Native{{0x00087355, 0, 0x00000000, 0}}; // BMOV reads a barrier register: no lowering
    refuses_noop("barrier register read", bmov, "unsupported native opcode", 7);
}

TEST_CASE("Native cancellation refuses a run with another guard, another instruction or too many moves", "[native-shader]") {
    // T2 (S15.5, S15.8): each a change of the accepted program; all refused by the name of today.
    const auto refused = [](const char* what, const std::vector<Native>& program) {
        const auto lowered = Shader::Ampere::LowerToMaxwell(program);
        INFO(what << ": offset=" << lowered.error_offset << " error=" << lowered.error);
        REQUIRE_FALSE(lowered);
        REQUIRE(lowered.error == "native barrier cancellation exit path");
        // Every word passes the form check, so the run itself is what is refused (S16.9 M14).
        for (const Native& instruction : program)
            REQUIRE(Shader::Ampere::Lowering::FormCheck(instruction, instruction.Bits(0, 12)).empty());
        RequireTokenRefusal(program);
    };
    REQUIRE(Shader::Ampere::LowerToMaxwell(BreakRunProgram(FourMoves())));
    const auto with = [](u32 at, Native instruction) {
        auto moves = FourMoves();
        moves[at] = instruction;
        return BreakRunProgram(moves);
    };
    refused("!P0", with(1, {{0x00038802, 0x1234, 0xf00, 0}}));  // !P0
    refused("P1", with(1, {{0x00031802, 0x1234, 0xf00, 0}}));  // P1
    refused("no guard", with(1, {{0x00037802, 0x1234, 0xf00, 0}}));  // no guard while the BREAK has one
    refused("0x820", with(2, {{0x021b0820, 0x3c88888a, 0x00410000, 0}})); // a 0x820 (FMUL with an immediate)
    refused("comparison", with(2, {{0x0000020c, 0x00000005, 0x00000070, 0}})); // an integer comparison, which writes a predicate
    refused("branch", with(2, {{0x00000947, 16, 0x03800000, 0}}));         // a branch inside the run
    refused("other 0x202 form", with(0, {{0x00020202, 4, 0x700, 0}}));               // a 0x202 of another form (lane mask 7)
    // 64 moves are accepted, 65 are not.
    std::vector<Native> moves(64, Native{{0x00020202, 4, 0xf00, 0}});
    REQUIRE(Shader::Ampere::LowerToMaxwell(BreakRunProgram(moves)));
    moves.push_back(moves.back());
    refused("65 moves", BreakRunProgram(moves));
    // A run that reaches the end of the program, with no branch after it: refused, with no read past the end.
    const auto whole = BreakRunProgram(FourMoves());
    const std::vector<Native> truncated(whole.begin(), whole.begin() + 7);
    refused("truncated", truncated);
}

TEST_CASE("Native byte permutation inserts the low source byte without clobbering aliases", "[native-shader]") {
    for (u32 destination : {0U, 1U, 2U}) {
        const std::array<Native, 2> input{{{{0x00007816U | (destination << 16), 0x7054, 1, 0}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 a : {0U, 0x12345678U, 0xffffffffU})
            for (u32 b : {0U, 0x89abcdefU, 0xffffffffU}) {
                ScalarNativeMachine machine;
                machine.regs[0] = a; machine.regs[1] = b;
                machine.Execute(block);
                REQUIRE(machine.regs[destination] == ((b & 0xff00ffffU) | ((a & 0xffU) << 16)));
            }
    }
}


TEST_CASE("Native constant effective addresses allow an unused carry output", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x00007a11, 0x01002e00, 0x078e40ff, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 value : {0U, 1U, 0x80000000U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[0] = value;
        machine.constants[(u64{4} << 32) | 0xb8] = 0x12345678;
        machine.predicates.fill(true);
        machine.Execute(block);
        REQUIRE(machine.regs[0] == ((value << 8) + 0x12345678U));
        for (bool predicate : machine.predicates) REQUIRE(predicate);
    }
}


TEST_CASE("Native scalar cube array sampling preserves layer XYZ and split RGBA", "[native-shader]") {
    std::array<Native, 2> input{{{{0x08007b60, 0xf0800804, 0x041e0f04, 0x100f4400}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == 2);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{};
    std::vector<std::pair<u32, u32>> copies;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageSampleImplicitLod) {
            REQUIRE(inst.Arg(0).U32() == 32);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorArrayCube);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().is_depth.Value() == 0);
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(coords->GetOpcode() == IR::Opcode::CompositeConstructF32x4);
            for (u32 i = 0; i < 3; ++i)
                REQUIRE(coords->Arg(i).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{251 + i});
            REQUIRE(coords->Arg(3).Inst()->GetOpcode() == IR::Opcode::ConvertF32U16);
            ++samples;
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    REQUIRE(copies == std::vector<std::pair<u32, u32>>{{250, 8}, {251, 9}, {252, 4}, {253, 5}, {0, 250}, {1, 251}, {4, 252}, {5, 253}});
    input[0].words[0] |= 1U << 24;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
    input[0].words[0] &= ~(1U << 24);
    input[0].words[2] |= 1U << 23;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}


TEST_CASE("Native indexed interpolation adds the uniform byte offset to the attribute base", "[native-shader]") {
    const auto ur = [](u32 index) { return 216U - (index / 16) * 16 + index % 16; };
    const u32 source = GENERATE(0U, 4U, 17U, 18U, 32U, 62U);
    std::array<Native, 2> input{{{{0x04307526, 0xff, 0x080e0021, 0x000e6200}}, VertexTransform.back()}};
    input[0].words[0] = (input[0].words[0] & 0x00ffffffU) | (source << 24);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 index = 0; index < 6; ++index) {
        std::array<u32, 256> registers{};
        registers[ur(source)] = index * 16;
        std::unordered_map<const IR::Inst*, u32> values;
        const auto value = [&](const IR::Value& v) { return v.IsImmediate() ? v.U32() : values.at(v.Inst()); };
        bool found{};
        for (const auto& inst : block.Instructions()) {
            switch (inst.GetOpcode()) {
            case IR::Opcode::GetRegister: values[&inst] = registers[static_cast<u32>(inst.Arg(0).Reg())]; break;
            case IR::Opcode::SetRegister: registers[static_cast<u32>(inst.Arg(0).Reg())] = value(inst.Arg(1)); break;
            case IR::Opcode::IAdd32: values[&inst] = value(inst.Arg(0)) + value(inst.Arg(1)); break;
            case IR::Opcode::GetAttributeIndexed:
                REQUIRE(value(inst.Arg(0)) == 0x84 + index * 16);
                found = true;
                break;
            default: FAIL("unexpected instruction before indexed attribute read");
            }
            if (found) break;
        }
        REQUIRE(found);
    }
    input[0].words[0] = (input[0].words[0] & 0x00ffffffU) | (64U << 24);
    REQUIRE(Shader::Ampere::LowerToMaxwell(input).error == "native uniform indexed interpolation mode");
    // A base register other than RZ (32-39), which the form requires; bit 76, set here before, is now refused earlier
    // as a bit the opcode's own mask does not know (S16.9 M14).
    input[0].words[0] = 0x04307526;
    input[0].words[1] = 0xfe;
    REQUIRE(Shader::Ampere::LowerToMaxwell(input).error == "native uniform indexed interpolation mode");
}


TEST_CASE("Native cube array explicit LOD preserves the four coordinates and independent LOD", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x04007b60, 0xe0800809, 0x059e0f02, 0x100fc200}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<std::pair<u32, u32>> copies;
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageSampleExplicitLod) {
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorArrayCube);
            REQUIRE(inst.Arg(2).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{9});
            REQUIRE(inst.Arg(0).U32() == 32);
            ++samples;
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    REQUIRE(copies == std::vector<std::pair<u32, u32>>{{250, 4}, {251, 5}, {252, 6}, {253, 7}, {0, 250}, {1, 251}, {2, 252}, {3, 253}});
}


TEST_CASE("Native uniform bit reverse preserves every bit and permits source destination aliases", "[native-shader]") {
    const auto ur = [](u32 index) { return 216U - (index / 16) * 16 + index % 16; };
    for (u32 dest : {4U, 17U, 18U, 30U, 32U, 46U, 48U, 62U}) {
        std::array<Native, 2> input{{{{0x000072be | (dest << 16), 4, 0x08000000, 0}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        std::vector<u32> inputs{0, ~0U, 0x01234567, 0x89abcdef};
        for (u32 bit = 0; bit < 32; ++bit) inputs.push_back(1U << bit);
        for (const u32 value : inputs) {
            ScalarNativeMachine machine;
            machine.regs[220] = value;
            machine.Execute(block);
            u32 expected{};
            for (u32 bit = 0; bit < 32; ++bit) expected = (expected << 1) | ((value >> bit) & 1);
            REQUIRE(machine.regs[ur(dest)] == expected);
        }
        input[0].words[1] = 63;
        Shader::ObjectPool<IR::Inst> zero_pool;
        IR::Block zero_block{zero_pool};
        TranslateScalarNative(input, zero_block);
        ScalarNativeMachine zero;
        zero.Execute(zero_block);
        REQUIRE(zero.regs[ur(dest)] == 0);
        // UR64 does not exist: its bit (38) is outside the BRev row's 6-bit uniform register field, so the unknown-bit
        // rule refuses it before the form's own range check (S16.9 M14). Without the uniform marker (91), a row bit,
        // the form refuses by itself.
        input[0].words[1] = 64;
        REQUIRE(Shader::Ampere::LowerToMaxwell(input).error == "native bit 38 not known for BRev");
        input[0].words[1] = 63;
        input[0].words[2] = 0;
        REQUIRE(Shader::Ampere::LowerToMaxwell(input).error == "native uniform bit reverse mode");
    }
}


TEST_CASE("Native reversed ballot with UFLO shift selects the lowest active lane", "[native-shader]") {
    const std::array<Native, 3> input{{{{0x000472be, 4, 0x08000000, 0}},
        {{0x000472bd, 4, 0x080e0400, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<u32> masks{0, ~0U, 0x12345678, 0x80000000};
    for (u32 bit = 0; bit < 32; ++bit) masks.push_back(1U << bit);
    for (u32 mask : masks) {
        ScalarNativeMachine machine;
        machine.regs[220] = mask;
        machine.Execute(block);
        REQUIRE(machine.regs[220] == (mask ? static_cast<u32>(std::countr_zero(mask)) : ~0U));
    }
}


TEST_CASE("Native register ballots retain the active predicate mask", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x001b7806, 0, 0x000e0000, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 active : {1U, 0x80000001U, 0x55555555U, ~0U}) {
        for (u32 selected : {0U, 0xaaaaaaaaU, ~0U}) {
            std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
            std::array<std::array<bool, 7>, 32> predicates{};
            for (u32 lane = 0; lane < 32; ++lane) predicates[lane][0] = (selected >> lane) & 1;
            const auto saved = predicates;
            ExecuteNativeWarp(block, active, registers, predicates);
            for (u32 lane = 0; lane < 32; ++lane) {
                if ((active >> lane) & 1) REQUIRE(registers[lane][27] == (active & selected));
            }
            REQUIRE(predicates == saved);
        }
    }
}


TEST_CASE("Native full warp butterfly reads the XOR partner in every lane", "[native-shader]") {
    for (u32 offset : {1U, 2U, 4U, 8U, 16U}) {
        const std::array<Native, 2> input{{{{0x181b7f89, 0x0c001f00 | (offset << 21), 0x000e0000, 0}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
        std::array<std::array<bool, 7>, 32> predicates{};
        for (u32 lane = 0; lane < 32; ++lane) registers[lane][24] = 0x1000 + lane * 17;
        ExecuteNativeWarp(block, ~0U, registers, predicates);
        for (u32 lane = 0; lane < 32; ++lane) REQUIRE(registers[lane][27] == 0x1000 + (lane ^ offset) * 17);
    }
}


TEST_CASE("Native indexed shuffle retains its predicate at the last valid lane", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x181e7589, 0x00001e1b, 0, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 target : {0U, 15U, 30U, 31U}) {
        std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
        std::array<std::array<bool, 7>, 32> predicates{};
        for (u32 lane = 0; lane < 32; ++lane) { registers[lane][24] = 100 + lane; registers[lane][27] = target; }
        ExecuteNativeWarp(block, ~0U, registers, predicates);
        for (u32 lane = 0; lane < 32; ++lane) {
            REQUIRE(registers[lane][30] == 100 + (target <= 30 ? target : lane));
            REQUIRE(predicates[lane][0] == (target <= 30));
        }
    }
}


TEST_CASE("Native upward and immediate indexed shuffles preserve boundary predicates", "[native-shader]") {
    const bool upward = GENERATE(false, true);
    const u32 distance = GENERATE(0U, 1U, 16U, 31U);
    const std::array<Native, 2> input{{
        {{upward ? 0x0b027989U : 0x0b027f89U,
          upward ? 0x04000000U | (distance << 21) : (distance << 21) | 0x1f00U,
          upward ? 0xffU : 0U, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
    std::array<std::array<bool, 7>, 32> predicates{};
    for (u32 lane = 0; lane < 32; ++lane) registers[lane][11] = 100 + lane;
    ExecuteNativeWarp(block, ~0U, registers, predicates);
    for (u32 lane = 0; lane < 32; ++lane) {
        const bool valid = !upward || lane >= distance;
        REQUIRE(registers[lane][2] == 100 + (upward ? valid ? lane - distance : lane : distance));
        REQUIRE(predicates[lane][0] == valid);
    }
}


TEST_CASE("Native constant bitwise logic reads the selected bank and preserves aliases", "[native-shader]") {
    const u32 destination = GENERATE(0U, 8U);
    const std::array<Native, 2> input{{
        {{0x08007a12U | (destination << 16), 0x00c00100, 0x078e3cff, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 value : {0U, 0xffffffffU, 0x80000000U, 0x12345678U}) {
        ScalarNativeMachine machine;
        machine.constants[(u64{3} << 32) | 4] = value;
        machine.regs[8] = 0x5aa5ff00;
        machine.Execute(block);
        REQUIRE(machine.regs[destination] == (0x5aa5ff00U ^ value));
    }
}


TEST_CASE("Native explicit-LOD 2D samples retain packed signed offsets and aliased outputs", "[native-shader]") {
    const u32 mask = GENERATE(1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U, 11U, 12U, 13U, 14U, 15U);
    const u32 destination = GENERATE(8U, 36U);
    const u32 count = static_cast<u32>(std::popcount(mask));
    const u32 second = count > 2 ? 40 : 255;
    const std::array<Native, 2> input{{
        {{0x08008b60U | (destination << 16), 0x30800824,
          0x019e1000U | (mask << 8) | second, 0}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == 2);
    for (size_t i = 0; i + 1 < lowered.instructions.size(); ++i) {
        const auto pred = Shader::Maxwell::Instruction{lowered.instructions[i]}.Pred();
        REQUIRE(pred.index == 0);
        REQUIRE(pred.negated);
    }
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<std::pair<u32, u32>> copies;
    std::vector<u32> channels;
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageSampleExplicitLod) {
            ++samples;
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color2D);
            REQUIRE(inst.Arg(0).U32() == 32);
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(coords->GetOpcode() == IR::Opcode::CompositeConstructF32x2);
            for (u32 i = 0; i < 2; ++i)
                REQUIRE(coords->Arg(i).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{250 + i});
            REQUIRE(inst.Arg(2).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{252});
            const auto* offsets = inst.Arg(3).Inst();
            REQUIRE(offsets->GetOpcode() == IR::Opcode::CompositeConstructU32x2);
            for (u32 i = 0; i < 2; ++i) {
                const auto* field = offsets->Arg(i).Inst();
                REQUIRE(field->GetOpcode() == IR::Opcode::BitFieldSExtract);
                REQUIRE(field->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{253});
                REQUIRE(field->Arg(1).U32() == i * 4);
                REQUIRE(field->Arg(2).U32() == 4);
            }
        }
        if (inst.GetOpcode() == IR::Opcode::CompositeExtractF32x4) channels.push_back(inst.Arg(1).U32());
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    REQUIRE(copies.size() == 4 + count);
    REQUIRE(copies[0] == std::pair<u32, u32>{250, 8});
    REQUIRE(copies[1] == std::pair<u32, u32>{251, 9});
    REQUIRE(copies[2] == std::pair<u32, u32>{252, 36});
    REQUIRE(copies[3] == std::pair<u32, u32>{253, 37});
    std::vector<u32> expected;
    for (u32 i = 0; i < 4; ++i) if (mask & (1U << i)) expected.push_back(i);
    REQUIRE(channels == expected);
    for (u32 i = 0; i < count; ++i)
        REQUIRE(copies[4 + i] == std::pair<u32, u32>{i < 2 ? destination + i : second + i - 2, 250 + i});
}


TEST_CASE("Native explicit-LOD offset samples reject unimplemented layouts", "[native-shader]") {
    const Native valid{{0x00247b60, 0x30800824, 0x019e13ff, 0}};
    for (u32 mode = 0; mode < 10; ++mode) {
        auto invalid = valid;
        switch (mode) {
        case 0: invalid.words[0] |= 1U << 24; break; // Odd coordinate pair.
        case 1: invalid.words[1] |= 1; break; // Odd LOD/offset pair.
        case 2: invalid.words[0] |= 1U << 16; break; // Odd paired result.
        case 3: invalid.words[2] |= 0x4000; break; // Depth comparison.
        case 4: invalid.words[2] |= 0x8000; break; // Packed-half offset result.
        case 5: invalid.words[2] |= 0x2000; break; // Unknown offset mode.
        case 6: invalid.words[2] = 0x019e17ff; break; // Missing split destination.
        case 7: invalid.words[2] = 0x019e10ff; break; // Empty result mask.
        case 8: invalid.words[1] = (invalid.words[1] & ~0x0fc00000U) | (18U << 22); break;
        case 9: invalid.words[1] = (invalid.words[1] & ~0x003fff00U) | (0x2000U << 8); break;
        }
        const std::array<Native, 2> source{invalid, VertexTransform.back()};
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(source));
    }
}


TEST_CASE("Native volume samples pack exactly the selected channels without clobbering aliases", "[native-shader]") {
    const u32 mask = GENERATE(1U, 2U, 4U, 8U, 3U, 9U, 10U, 12U, 7U, 11U, 13U, 14U, 15U);
    const u32 count = static_cast<u32>(std::popcount(mask));
    const u32 dest = count == 1 ? 31 : 30;
    const u32 second = count > 2 ? 40 : 255;
    const std::array<Native, 2> input{{{{0x20008b60 | (dest << 16), 0x5000101f, 0x049e0000 | (mask << 8) | second, 0}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == 0);
    for (size_t i = 0; i + 1 < lowered.instructions.size(); ++i) {
        const auto pred = Shader::Maxwell::Instruction{lowered.instructions[i]}.Pred();
        REQUIRE(pred.index == 0);
        REQUIRE(pred.negated);
    }
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<std::pair<u32, u32>> copies;
    std::vector<u32> channels;
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageSampleExplicitLod) {
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color3D);
            REQUIRE(inst.Arg(0).U32() == 64);
            REQUIRE(inst.Arg(2).F32() == 0);
            ++samples;
        }
        if (inst.GetOpcode() == IR::Opcode::CompositeExtractF32x4) channels.push_back(inst.Arg(1).U32());
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    REQUIRE(copies.size() == 3 + count);
    REQUIRE(copies[0] == std::pair<u32, u32>{250, 32});
    REQUIRE(copies[1] == std::pair<u32, u32>{251, 33});
    REQUIRE(copies[2] == std::pair<u32, u32>{252, 31});
    std::vector<u32> expected;
    for (u32 i = 0; i < 4; ++i) if (mask & (1U << i)) expected.push_back(i);
    REQUIRE(channels == expected);
    for (u32 i = 0; i < count; ++i)
        REQUIRE(copies[3 + i] == std::pair<u32, u32>{i < 2 ? dest + i : second + i - 2, 250 + i});
}


TEST_CASE("Native half texture samples pack RG and BA into separate registers", "[native-shader]") {
    const bool half = GENERATE(false, true);
    const std::array<Native, 2> input{{{{0x06047b60, 0xb0800804, half ? 0x001e8f06U : 0x001e0f06U, 0x101f4400}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{}, packs{};
    std::vector<u32> destinations;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageSampleImplicitLod) {
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorArray2D);
            ++samples;
        }
        if (inst.GetOpcode() == IR::Opcode::PackHalf2x16) ++packs;
        if (inst.GetOpcode() == IR::Opcode::SetRegister)
            destinations.push_back(static_cast<u32>(inst.Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    REQUIRE(packs == (half ? 2U : 0U));
    REQUIRE(destinations == (half ? std::vector<u32>{4, 6} : std::vector<u32>{4, 5, 6, 7}));
}


TEST_CASE("Native unsigned 64-bit float conversion preserves both output words", "[native-shader]") {
    const u32 destination = GENERATE(4U, 6U);
    const bool overlap = GENERATE(false, true);
    const u32 source = overlap ? destination : 12U;
    const std::array<Native, 2> input{{
        {{(destination << 16) | 0x7311U, source, 0x0021d800, 0x000e3000}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const std::array<std::pair<u32, u64>, 16> cases{{
        {0x00000000U, 0}, {0x80000000U, 0}, {0x00000001U, 0}, {0x80000001U, 0},
        {0x3ff33333U, 1}, {0xbff33333U, 0},
        {0x4f800000U, 0x0000000100000000ULL},
        {0x4f800001U, 0x0000000100000200ULL},
        {0x53800002U, 0x0000010000040000ULL},
        {0x5f7fffffU, 0xffffff0000000000ULL},
        {0x5f800000U, ~u64{0}}, {0x7f800000U, ~u64{0}}, {0xff800000U, 0},
        {0x7fc12345U, 0x8000000000000000ULL}, {0xffc12345U, 0x8000000000000000ULL},
        {0x7f7fffffU, ~u64{0}},
    }};
    for (const auto& [bits, expected] : cases) {
        INFO("input bits=" << bits);
        ScalarNativeMachine machine;
        machine.regs.fill(0x13579bdfU);
        machine.regs[source] = bits;
        machine.predicates = {true, false, true, false, true, false, true};
        const auto predicates = machine.predicates;
        machine.Execute(block);
        REQUIRE(machine.regs[destination] == static_cast<u32>(expected));
        REQUIRE(machine.regs[destination + 1] == static_cast<u32>(expected >> 32));
        REQUIRE(machine.regs[destination + 2] == 0x13579bdfU);
        REQUIRE(machine.predicates == predicates);
        if (!overlap) REQUIRE(machine.regs[source] == bits);
    }
}


TEST_CASE("Native 64-bit float conversion retains predicates and rejects other modes", "[native-shader]") {
    const u32 predicate = GENERATE(0U, 7U, 8U);
    const std::array<Native, 2> input{{
        {{(4U << 16) | (predicate << 12) | 0x311U, 4, 0x0021d800, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.instructions.size() == 2);
    REQUIRE(Shader::Maxwell::Decode(lowered.instructions.front()) == Shader::Maxwell::Opcode::F2I_reg);
    const auto actual = Shader::Maxwell::Instruction{lowered.instructions.front()}.Pred();
    REQUIRE(actual.index == (predicate & 7));
    REQUIRE(actual.negated == ((predicate & 8) != 0));
    for (u32 invalid = 0; invalid < 6; ++invalid) {
        auto modified = input;
        if (invalid == 0) modified[0].words[2] ^= 1U << 8;
        if (invalid == 1) modified[0].words[2] ^= 1U << 16;
        if (invalid == 2) modified[0].words[0] ^= 1U << 16;
        if (invalid == 3) modified[0].words[0] = (254U << 16) | (predicate << 12) | 0x311U;
        // The source's abs and negation (62, 63), row bits the form refuses; bits 40 and 24, set here before, are now
        // refused earlier as bits the F2I row does not know (S16.9 M14).
        if (invalid == 4) modified[0].words[1] |= 1U << 30;
        if (invalid == 5) modified[0].words[1] |= 1U << 31;
        const auto refused = Shader::Ampere::LowerToMaxwell(modified);
        REQUIRE_FALSE(refused);
        if (invalid != 3) REQUIRE(refused.error == "native unsigned 64-bit float conversion mode");
    }
}


TEST_CASE("Native three-input addition produces both cumulative carry predicates", "[native-shader]") {
    const bool extended = GENERATE(false, true);
    const bool constant_b = GENERATE(false, true);
    const u32 negatives = GENERATE(0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U);
    const u32 destination = GENERATE(0U, 1U, 2U, 4U, 255U);
    const u32 carry_mode = GENERATE(0U, 1U, 2U, 3U);
    const u32 first_carry = carry_mode == 2 ? 7U : carry_mode == 3 ? 15U : carry_mode == 1 ? 8U : 0U;
    const u32 second_carry = carry_mode == 2 ? 15U : carry_mode == 3 ? 7U : 1U;
    u32 flags = 0x07ffe002U & ~((7U << 17) | (7U << 20));
    flags |= 1U << 20;
    if (negatives & 1) flags |= 1U << 8;
    if (negatives & 4) flags |= 1U << 11;
    if (extended) {
        flags &= ~((15U << 23) | (15U << 13));
        flags |= (1U << 10) | (first_carry << 23) | (second_carry << 13);
    }
    const std::array<Native, 2> input{{
        {{(destination << 16) | (constant_b ? 0x7a10U : 0x7210U),
          (constant_b ? 0x00c04000U : 1U) | ((negatives & 2) ? 0x80000000U : 0U), flags, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const std::array<std::array<u32, 3>, 8> cases{{
        {{0, 0, 0}}, {{0xffffffffU, 0xffffffffU, 0xffffffffU}},
        {{0xffffffffU, 1, 0}}, {{0xffffffffU, 0xffffffffU, 1}},
        {{0, 1, 0xffffffffU}}, {{1, 0xffffffffU, 0}},
        {{0x80000000U, 0x7fffffffU, 1}}, {{0x12345678U, 0x87654321U, 0xabcdef01U}},
    }};
    for (const auto& values : cases) for (u32 carry_values = 0; carry_values < 4; ++carry_values) {
        ScalarNativeMachine machine;
        std::copy(values.begin(), values.end(), machine.regs.begin());
        if (constant_b) machine.constants[(u64{3} << 32) | 0x100] = values[1];
        machine.predicates = {bool(carry_values & 1), bool(carry_values & 2), true, false, true, false, true};
        auto expected_predicates = machine.predicates;
        u64 expected{};
        for (u32 i = 0; i < 3; ++i) {
            if (negatives & (1U << i)) expected += u64{values[i] ^ 0xffffffffU} + (extended ? 0U : 1U);
            else expected += values[i];
        }
        const auto carry = [&](u32 code) {
            const bool value = (code & 7) == 7 ? true : machine.predicates[code & 7];
            return value != ((code & 8) != 0);
        };
        if (extended) expected += static_cast<u32>(carry(first_carry)) + static_cast<u32>(carry(second_carry));
        expected_predicates[0] = expected >= 0x100000000ULL;
        expected_predicates[1] = expected >= 0x200000000ULL;
        machine.Execute(block);
        if (destination != 255) REQUIRE(machine.regs[destination] == static_cast<u32>(expected));
        REQUIRE(machine.predicates == expected_predicates);
        for (u32 i = 0; i < 3; ++i) if (i != destination) REQUIRE(machine.regs[i] == values[i]);
    }
}


TEST_CASE("Captured unsigned division helper preserves the full quotient", "[.native-division-captured]") {
    const char* directory = std::getenv("EDEN_NATIVE_SHADER_FIXTURES");
    REQUIRE(directory != nullptr);
    std::ifstream file(std::filesystem::path{directory} / "division.source.bin", std::ios::binary | std::ios::ate);
    REQUIRE(file.good());
    const auto size = static_cast<size_t>(file.tellg());
    REQUIRE(size % sizeof(Native) == 0);
    std::vector<Native> input(size / sizeof(Native));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(input.data()), size);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const auto check = [&](u64 dividend, u64 divisor) {
        ScalarNativeMachine machine;
        machine.regs[2] = static_cast<u32>(dividend); machine.regs[3] = static_cast<u32>(dividend >> 32);
        machine.regs[4] = static_cast<u32>(divisor); machine.regs[1] = static_cast<u32>(divisor >> 32);
        machine.Execute(block);
        const u64 expected = divisor ? dividend / divisor : ~u64{0};
        INFO("dividend=" << dividend << " divisor=" << divisor);
        if (((u64{machine.regs[3]} << 32) | machine.regs[2]) != expected) {
            if (const char* path = std::getenv("EDEN_NATIVE_ARITHMETIC_REPORT")) {
                std::ofstream report(path);
                ScalarNativeMachine trace;
                trace.regs[2] = static_cast<u32>(dividend); trace.regs[3] = static_cast<u32>(dividend >> 32);
                trace.regs[4] = static_cast<u32>(divisor); trace.regs[1] = static_cast<u32>(divisor >> 32);
                for (size_t index = 0; index + 1 < input.size(); ++index) {
                    const std::array<Native, 2> step{{input[index], VertexTransform.back()}};
                    Shader::ObjectPool<IR::Inst> step_pool;
                    IR::Block step_block{step_pool};
                    TranslateScalarNative(step, step_block);
                    trace.Execute(step_block);
                    report << index;
                    for (u32 reg = 0; reg < 16; ++reg) report << ',' << trace.regs[reg];
                    for (bool pred : trace.predicates) report << ',' << pred;
                    report << '\n';
                }
            }
        }
        REQUIRE(((u64{machine.regs[3]} << 32) | machine.regs[2]) == expected);
    };
    const std::array<u64, 12> values{{0, 1, 2, 3, 0xffffU, 0xffffffffULL, 0x100000000ULL,
        0x100000001ULL, 0x7fffffffffffffffULL, 0x8000000000000000ULL, 0xfffffffffffffffeULL, ~u64{0}}};
    for (u64 dividend : values) for (u64 divisor : values) check(dividend, divisor);
    u64 random = 0x817421ac679adb3fULL;
    const auto next = [&]() { random ^= random << 13; random ^= random >> 7; random ^= random << 17; return random; };
    for (u32 i = 0; i < 1024; ++i) {
        const u64 dividend = next(), divisor = next();
        check(dividend, divisor);
        check(dividend, divisor >> 32);
    }
}


TEST_CASE("Native predicated carry chains snapshot their guard until the final output", "[native-shader]") {
    const u32 guard = GENERATE(0U, 8U, 1U, 9U, 4U, 12U, 7U, 15U);
    const bool constant_b = GENERATE(false, true);
    const bool extended = GENERATE(false, true);
    const u32 flags = extended ? ((0x07ffe002U & ~((7U << 17) | (7U << 20) | (15U << 23) | (15U << 13))) |
        (1U << 20) | (1U << 10) | (1U << 13)) : ((0x07ffe002U & ~((7U << 17) | (7U << 20))) | (1U << 20));
    const std::array<Native, 2> input{{
        {{(4U << 16) | (guard << 12) | (constant_b ? 0xa10U : 0x210U), constant_b ? 0x00c04000U : 1U, flags, 0}},
        VertexTransform.back(),
    }};
    for (bool enabled : {false, true})
        for (const auto& operands : std::array<std::array<u32, 3>, 3>{{{{0, 0, 0}}, {{0xffffffffU, 1, 0}}, {{0xffffffffU, 0xffffffffU, 2}}}}) {
            ScalarNativeMachine machine;
            std::copy(operands.begin(), operands.end(), machine.regs.begin());
            machine.regs[4] = 0xdeadbeef;
            machine.constants[(u64{3} << 32) | 0x100] = operands[1];
            machine.predicates = {false, true, true, false, true, false, true};
            if ((guard & 7) != 7) machine.predicates[guard & 7] = enabled != bool(guard & 8);
            auto expected_predicates = machine.predicates;
            const bool active = ((guard & 7) == 7 ? true : machine.predicates[guard & 7]) != bool(guard & 8);
            u64 sum = u64{operands[0]} + operands[1] + operands[2];
            if (extended) sum += static_cast<u32>(machine.predicates[0]) + static_cast<u32>(machine.predicates[1]);
            if (active) {
                expected_predicates[0] = sum >= 0x100000000ULL;
                expected_predicates[1] = sum >= 0x200000000ULL;
            }
            ExecutePredicatedScalarNative(input, machine);
            REQUIRE(machine.regs[4] == (active ? static_cast<u32>(sum) : 0xdeadbeefU));
            REQUIRE(machine.predicates == expected_predicates);
        }
}


TEST_CASE("Native predicated loop exit is a forward transfer with no pending return", "[native-shader]") {
    const u32 predicate = GENERATE(3U, 11U);
    const std::array<Native, 6> input{{
        {{0x00007802, 0, 0xf00, 0}},
        {{0x00007810, 1, 0x07ffe0ff, 0}},
        {{0x0000780c, 4, 0x03f66270, 0}},
        {{(predicate << 12) | 0x944U, 16, 0x03c00000, 0}},
        {{0x7947, 0xffffffc0, 0x0383ffff, 0}},
        VertexTransform.back(),
    }};
    Shader::Ampere::ProgramCaptureState capture;
    for (u32 index = 0; index < input.size(); ++index)
        REQUIRE(capture.Observe(input[index], index) == (index + 1 == input.size()
            ? Shader::Ampere::ProgramCaptureState::Result::Complete : Shader::Ampere::ProgramCaptureState::Result::Continue));
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    INFO(lowered.error << " offset=" << lowered.error_offset);
    REQUIRE(lowered);
    u32 calls{};
    for (u64 word : lowered.instructions) calls += Shader::Maxwell::Decode(word) == Shader::Maxwell::Opcode::CAL;
    REQUIRE(calls == 0);
    auto invalid = input;
    invalid[4].words[1] = 0;
    invalid[4].words[2] = 0x03800000;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
    invalid = input;
    invalid[4].words[1] = 0xffffffa0;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
}


TEST_CASE("Native byte permutation retains selectors repeated bytes and input aliases", "[native-shader]") {
    const u32 selector = GENERATE(0x4431U, 0x7531U, 0x0000U, 0x7777U, 0x3210U, 0x7654U, 0x1357U, 0x6420U);
    const u32 destination = GENERATE(0U, 1U, 2U);
    const bool zero_second = GENERATE(false, true);
    const std::array<Native, 2> input{{
        {{(destination << 16) | 0x7816U, selector, zero_second ? 255U : 1U, 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 a : {0U, 0xffffffffU, 0x01234567U, 0x89abcdefU, 0x80000000U})
        for (u32 b : {0U, 0xffffffffU, 0x01234567U, 0x89abcdefU, 0x80000000U}) {
            ScalarNativeMachine machine;
            machine.regs[0] = a; machine.regs[1] = b;
            machine.predicates = {true, false, true, false, true, false, true};
            const auto predicates = machine.predicates;
            const u64 bytes = (u64{zero_second ? 0U : b} << 32) | a;
            u32 expected{};
            for (u32 byte = 0; byte < 4; ++byte)
                expected |= static_cast<u32>((bytes >> (((selector >> (byte * 4)) & 7) * 8)) & 0xff) << (byte * 8);
            machine.Execute(block);
            REQUIRE(machine.regs[destination] == expected);
            REQUIRE(machine.predicates == predicates);
        }
    auto unsupported = input;
    unsupported[0].words[1] |= 0x8000;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(unsupported));
}


TEST_CASE("Native extended constant-buffer addition retains its register source and carry", "[native-shader]") {
    const u32 destination = GENERATE(0U, 4U);
    const u32 carry = GENERATE(0U, 7U, 8U, 15U);
    const std::array<Native, 2> input{{
        {{(destination << 16) | 0x7a10U, 0x00c04000, 0x007fe4ffU | (carry << 23), 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 a : {0U, 1U, 0x80000000U, 0xffffffffU})
        for (u32 b : {0U, 1U, 0x76543210U, 0xffffffffU}) for (bool active : {false, true}) {
            ScalarNativeMachine machine;
            machine.regs[0] = a;
            machine.constants[(u64{3} << 32) | 0x100] = b;
            machine.predicates.fill(active);
            const auto predicates = machine.predicates;
            const bool enabled = ((carry & 7) == 7 ? true : active) != bool(carry & 8);
            machine.Execute(block);
            REQUIRE(machine.regs[destination] == a + b + static_cast<u32>(enabled));
            REQUIRE(machine.predicates == predicates);
        }
}


TEST_CASE("Native shared matrix loads distribute each row across the correct warp lanes", "[native-shader]") {
    const bool transpose = GENERATE(false, true);
    const u32 destination = GENERATE(8U, 12U);
    const u32 matrices = GENERATE(2U, 4U);
    const u32 displacement = GENERATE(0U, 0x4c80U);
    const bool uniform = GENERATE(false, true);
    const std::array<Native, 2> input{{
        {{(12U << 24) | (destination << 16) | 0x783bU, (displacement << 8) | (uniform ? 5U : 0U),
            (uniform ? 0x08000000U : 0U) | (transpose ? 0x4000U : 0U) | (matrices == 2 ? 0x100U : 0x200U), 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
    std::array<std::array<bool, 7>, 32> predicates{};
    std::unordered_map<u32, u32> shared;
    const auto packed = [](u32 matrix, u32 row, u32 column) {
        const u32 value = matrix * 1000 + row * 100 + column;
        return value | ((value + 1) << 16);
    };
    for (u32 lane = 0; lane < 32; ++lane) {
        const u32 matrix = lane / 8, row = lane % 8;
        registers[lane][12] = 0x1000 + matrix * 0x200 + row * 32;
        registers[lane][221] = 0x80;
        predicates[lane] = {true, false, true, false, true, false, true};
        for (u32 pair = 0; pair < 4; ++pair)
            shared[registers[lane][12] + (uniform ? 0x80 : 0) + displacement + pair * 4] = packed(matrix, row, pair * 2);
    }
    const auto original = registers;
    const auto original_predicates = predicates;
    ExecuteNativeWarp(block, 0xffffffffU, registers, predicates, &shared);
    for (u32 lane = 0; lane < 32; ++lane) {
        for (u32 matrix = 0; matrix < matrices; ++matrix)
            REQUIRE(registers[lane][destination + matrix] == (transpose ? ((matrix * 1000 + (lane % 4) * 200 + lane / 4) | ((matrix * 1000 + ((lane % 4) * 2 + 1) * 100 + lane / 4) << 16)) : packed(matrix, lane / 4, (lane % 4) * 2)));
        for (u32 reg = 0; reg < 240; ++reg)
            if (reg < destination || reg >= destination + matrices) REQUIRE(registers[lane][reg] == original[lane][reg]);
    }
    REQUIRE(predicates == original_predicates);
    auto unsupported = input;
    unsupported[0].words[2] ^= 0x100;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(unsupported));
}


TEST_CASE("Native half matrix multiply matches dense and identity matrix products", "[native-shader]") {
    const u32 original_destination = GENERATE(8U, 10U, 16U, 18U, 24U, 32U);
    const bool shadow = GENERATE(false, true);
    const u32 destination = shadow ? 250U : original_destination;
    const u32 source_a = shadow ? 240U : 8U, source_b = shadow ? 248U : 16U, source_c = shadow ? 244U : 24U;
    const auto guest = [&](u32 reg) { return shadow && reg >= 240 ? reg + 256 : reg; };
    const u32 depth = GENERATE(8U, 16U);
    const bool zero_accumulator = GENERATE(false, true);
    const bool identity = GENERATE(false, true);
    const std::array<Native, 2> input{{
        {{(source_a << 24) | (destination << 16) | 0x723cU, source_b, (depth == 16 ? 0x800U : 0U) | (zero_accumulator ? 255U : source_c), 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block, shadow);
    std::array<std::array<double, 16>, 16> a{};
    std::array<std::array<double, 8>, 16> b{}, c{}, expected{};
    for (u32 row = 0; row < 16; ++row) {
        for (u32 k = 0; k < depth; ++k)
            a[row][k] = identity ? static_cast<double>(row == k) : (static_cast<int>((row * 17 + k * 5) % 9) - 4) * 0.25;
        for (u32 col = 0; col < 8; ++col) {
            b[row][col] = (static_cast<int>((row * 7 + col * 3) % 11) - 5) * 0.25;
            c[row][col] = (static_cast<int>((row * 3 + col) % 7) - 3) * 0.5;
        }
    }
    for (u32 row = 0; row < 16; ++row) for (u32 col = 0; col < 8; ++col) {
        double result = zero_accumulator ? 0.0 : c[row][col];
        for (u32 k = 0; k < depth; ++k) result += a[row][k] * b[k][col];
        expected[row][col] = result;
    }
    const auto pack = [](double low, double high) { return u32{EncodeTestHalf(low)} | (u32{EncodeTestHalf(high)} << 16); };
    std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
    std::array<std::array<bool, 7>, 32> predicates{};
    for (u32 lane = 0; lane < 32; ++lane) {
        const u32 group = lane / 4, thread = lane % 4;
        for (u32 fragment = 0; fragment < depth / 4; ++fragment) {
            const u32 row = group + ((fragment & 1) ? 8 : 0), col = thread * 2 + (fragment >= 2 ? 8 : 0);
            registers[lane][guest(source_a + fragment)] = pack(a[row][col], a[row][col + 1]);
        }
        for (u32 fragment = 0; fragment < 2; ++fragment) {
            const u32 row = thread * 2 + fragment * 8;
            if (fragment < depth / 8) registers[lane][guest(source_b + fragment)] = pack(b[row][group], b[row + 1][group]);
            registers[lane][guest(source_c + fragment)] = pack(c[group + fragment * 8][thread * 2], c[group + fragment * 8][thread * 2 + 1]);
        }
        predicates[lane] = {true, false, true, false, true, false, true};
    }
    const auto original = registers;
    const auto original_predicates = predicates;
    ExecuteNativeWarp(block, 0xffffffffU, registers, predicates);
    for (u32 lane = 0; lane < 32; ++lane) {
        const u32 group = lane / 4, thread = lane % 4;
        for (u32 fragment = 0; fragment < 2; ++fragment) {
            const u32 row = group + fragment * 8;
            REQUIRE(registers[lane][guest(destination + fragment)] == pack(expected[row][thread * 2], expected[row][thread * 2 + 1]));
        }
        for (u32 reg = 0; reg < (shadow ? 255U : 240U); ++reg)
            if (reg < destination || reg >= destination + 2) REQUIRE(registers[lane][guest(reg)] == original[lane][guest(reg)]);
    }
    REQUIRE(predicates == original_predicates);
}


TEST_CASE("Native packed dot product selects unsigned halves bytes and accumulator", "[native-shader]") {
    const u32 destination = GENERATE(0U, 1U, 2U, 4U);
    const bool zero_accumulator = GENERATE(false, true);
    const std::array<Native, 2> input{{
        {{(destination << 16) | 0x7226U, 1, 0x1000U | (zero_accumulator ? 255U : 2U), 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 a : {0U, 0x0001ffffU, 0xffff0001U, 0x80008000U, 0xffffffffU})
        for (u32 b : {0U, 0x01020304U, 0xabcd0102U, 0xffffffffU})
            for (u32 c : {0U, 1U, 0xffffffffU}) {
                ScalarNativeMachine machine;
                machine.regs[0] = a; machine.regs[1] = b; machine.regs[2] = c;
                machine.predicates = {true, false, true, false, true, false, true};
                const auto predicates = machine.predicates;
                const u32 expected = (a & 0xffff) * (b & 0xff) + (a >> 16) * ((b >> 8) & 0xff) +
                    (zero_accumulator ? 0U : c);
                machine.Execute(block);
                REQUIRE(machine.regs[destination] == expected);
                REQUIRE(machine.predicates == predicates);
            }
    auto unsupported = input;
    unsupported[0].words[2] ^= 0x200;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(unsupported));
}


TEST_CASE("Native descriptor-addressed global loads retain the explicit 64-bit pointer", "[native-shader]") {
    const u32 width = GENERATE(4U, 5U);
    const std::array<Native, 2> input{{
        {{0x02047981, 0x2008, 0x0c1e1100U | (width << 9), 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[2] = 0xfffffff0; machine.regs[3] = 0x12345678;
    machine.regs[224] = 0xabcdef01; machine.regs[225] = 0x87654321;
    machine.global[0x1234567900000010ULL] = 0x13579bdf;
    machine.global[0x1234567900000014ULL] = 0x2468ace0;
    machine.Execute(block);
    REQUIRE(machine.regs[4] == 0x13579bdfU);
    if (width == 5) REQUIRE(machine.regs[5] == 0x2468ace0U);
    REQUIRE(machine.regs[224] == 0xabcdef01U);
    REQUIRE(machine.regs[225] == 0x87654321U);
}


TEST_CASE("Native global-to-shared copies transfer four words or zero-fill without reading", "[native-shader]") {
    const bool zero_fill = GENERATE(false, true);
    const s32 global_offset = GENERATE(0, 32, 512, -16);
    const s32 shared_offset = GENERATE(0, 16, 4096, -16);
    const std::array<Native, 4> input{{
        {{0x02047fae, ((static_cast<u32>(shared_offset / 16) & 0xffffU) << 16) | (static_cast<u32>(global_offset) & 0xfffU),
            0x0f901c08U | (zero_fill ? 0x40U : 0U), 0}},
        {{0x79af, 0, 0, 0}},
        {{0x791a, 0x8000, 0, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[2] = 0xfffffff0; machine.regs[3] = 1; machine.regs[4] = 64;
    machine.regs[224] = 0xabcdef12; machine.regs[225] = 0x76543210;
    machine.predicates = {true, false, true, false, true, false, true};
    const auto predicates = machine.predicates;
    const std::array<u32, 4> data{0x12345678, 0x9abcdef0, 0x76543210, 0xfedcba98};
    if (!zero_fill) for (u32 component = 0; component < 4; ++component)
        machine.global[0x1fffffff0ULL + global_offset + component * 4] = data[component];
    machine.shared[64 + shared_offset - 4] = 0xabababab;
    machine.shared[64 + shared_offset + 16] = 0xcdcdcdcd;
    machine.Execute(block);
    for (u32 component = 0; component < 4; ++component)
        REQUIRE(machine.shared.at(64 + shared_offset + component * 4) == (zero_fill ? 0U : data[component]));
    REQUIRE(machine.shared.size() == 6);
    REQUIRE(machine.shared.at(64 + shared_offset - 4) == 0xabababab);
    REQUIRE(machine.shared.at(64 + shared_offset + 16) == 0xcdcdcdcd);
    REQUIRE(machine.predicates == predicates);
    REQUIRE(machine.shared_memory_barriers == 3);
    REQUIRE(machine.regs[2] == 0xfffffff0U);
    REQUIRE(machine.regs[3] == 1);
    REQUIRE(machine.regs[4] == 64);
    REQUIRE(machine.regs[224] == 0xabcdef12U);
    REQUIRE(machine.regs[225] == 0x76543210U);
}


TEST_CASE("Native global-to-shared copy retains its source predicate and rejects other modes", "[native-shader]") {
    const u32 condition = GENERATE(0U, 4U, 7U, 8U, 12U);
    std::array<Native, 2> input{{
        {{0x02047fae, 0, 0x0c101c08U | ((condition & 7) << 23) | ((condition >> 3) << 6), 0}},
        VertexTransform.back(),
    }};
    const auto result = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(result);
    u32 loads{};
    for (u64 word : result.instructions) {
        if (Shader::Maxwell::Decode(word) != Shader::Maxwell::Opcode::LDG) continue;
        const auto pred = Shader::Maxwell::Instruction{word}.Pred();
        REQUIRE(pred.index == (condition & 7));
        REQUIRE(pred.negated == bool(condition & 8));
        ++loads;
    }
    REQUIRE(loads == 4);
    auto invalid = input;
    invalid[0].words[0] ^= 0x1000;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
    invalid = input;
    invalid[0].words[0] |= 1U << 24;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
    invalid = input;
    invalid[0].words[2] ^= 0x200;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
}


TEST_CASE("Native high multiplication reads a full constant-buffer multiplier", "[native-shader]") {
    const u32 destination = GENERATE(0U, 2U);
    const std::array<Native, 2> input{{
        {{(destination << 16) | 0x7a27U, 0x00c0b300, 0x078e00ff, 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 a : {0U, 1U, 0x12345678U, 0x80000000U, 0xffffffffU})
        for (u32 b : {0U, 1U, 0x87654321U, 0x80000000U, 0xffffffffU}) {
            ScalarNativeMachine machine;
            machine.regs[0] = a;
            machine.constants[(u64{3} << 32) | 0x2cc] = b;
            machine.Execute(block);
            REQUIRE(machine.regs[destination] == static_cast<u32>((u64{a} * b) >> 32));
        }
}


TEST_CASE("Native multiple main exits retain forward paths and shared library calls", "[native-shader]") {
    const std::array<Native, 10> input{{
        {{0x7947, 48, 0x03800000, 0}},
        {{0x00087802, 48, 0xf00, 0}},
        {{0x7944, 64, 0x03c00000, 0}},
        VertexTransform.back(),
        {{0x00087802, 96, 0xf00, 0}},
        {{0x7944, 16, 0x03c00000, 0}},
        VertexTransform.back(),
        {{0x00037421, 0x40400000, 0x00010000, 0}},
        {{0x00097802, 0, 0xf00, 0}},
        {{0x08007950, 0xffffff60, 0x03c3ffff, 0}},
    }};
    const auto result = Shader::Ampere::LowerToMaxwell(input);
    INFO(result.error << " offset=" << result.error_offset);
    REQUIRE(result);
    REQUIRE(result.source_size == input.size() * sizeof(Native));
    auto invalid = input;
    invalid[0].words[1] = 112;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
}


TEST_CASE("Native global stores preserve scalar widths paired data and signed displacement", "[native-shader]") {
    const u32 width = GENERATE(0U, 2U, 4U, 5U);
    const u32 displacement = GENERATE(0U, 8U, 0xfffff8U);
    const std::array<Native, 2> input{{
        {{0x02007986, (displacement << 8) | 6U, 0x0c101104U | (width << 9), 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[2] = 0xfffffffc; machine.regs[3] = 0x10;
    machine.regs[220] = 0x1000; machine.regs[221] = 2;
    machine.regs[6] = 0x89abcdef; machine.regs[7] = 0x76543210;
    const u64 address = 0x10fffffffcULL +
        static_cast<u64>(static_cast<s64>(static_cast<s32>(displacement << 8) >> 8));
    machine.Execute(block);
    REQUIRE(machine.global.size() == (width == 5 ? 2U : 1U));
    REQUIRE(machine.global.at(address) == (width == 0 ? 0xefU : width == 2 ? 0xcdefU : 0x89abcdefU));
    if (width == 5) {
        REQUIRE(machine.global.at(address + 4) == 0x76543210U);
        auto invalid = input;
        invalid[0].words[1] += 1;
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
    }
}


TEST_CASE("Native wide multiply reads both words of a constant-buffer addend", "[native-shader]") {
    const u32 destination = GENERATE(0U, 2U, 4U);
    const bool signed_product = GENERATE(false, true);
    const u32 output = GENERATE(0U, 7U);
    const std::array<Native, 2> input{{
        {{(destination << 16) | 0x7625U, 0x8000, 0x07800002U | (output << 17) | (signed_product ? 0x200U : 0U), 0}}, VertexTransform.back(),
    }};
    if (signed_product && output != 7) {
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
        return;
    }
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 a : {0U, 1U, 0x80000000U, 0xffffffffU})
        for (u32 b : {0U, 1U, 0x87654321U, 0xffffffffU})
            for (u64 c : {0ULL, 0xffffffffULL, 0x1234567887654321ULL, 0xffffffffffffffffULL}) {
                ScalarNativeMachine machine;
                machine.regs[0] = a; machine.regs[2] = b;
                machine.constants[0x200] = static_cast<u32>(c);
                machine.constants[0x204] = static_cast<u32>(c >> 32);
                const u64 product = signed_product ? static_cast<u64>(s64{static_cast<s32>(a)} * static_cast<s32>(b)) : u64{a} * b;
                const u64 expected = product + c;
                auto predicates = machine.predicates;
                if (output != 7) predicates[output] = expected < product;
                machine.Execute(block);
                REQUIRE(((u64{machine.regs[destination + 1]} << 32) | machine.regs[destination]) == expected);
                REQUIRE(machine.predicates == predicates);
            }
    auto invalid = input;
    invalid[0].words[1] += 0x100;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
}


TEST_CASE("Native downward shuffle retains warp bounds and aliased source values", "[native-shader]") {
    const u32 destination = GENERATE(3U, 8U);
    const u32 distance = GENERATE(1U, 2U, 16U, 31U);
    const std::array<Native, 2> input{{
        {{(8U << 24) | (destination << 16) | 0x7f89U, 0x08001f00U | (distance << 21), 0x000e0000, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 active : {0xffffffffU, 0x55555555U, 0x80000001U}) {
        std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
        std::array<std::array<bool, 7>, 32> predicates{};
        for (u32 lane = 0; lane < 32; ++lane) registers[lane][8] = lane * 17 + 7;
        const auto original = registers;
        ExecuteNativeWarp(block, active, registers, predicates);
        for (u32 lane = 0; lane < 32; ++lane) {
            if (!(active & (1U << lane))) { REQUIRE(registers[lane] == original[lane]); continue; }
            const u32 source = lane + distance <= 31 ? lane + distance : lane;
            if (active & (1U << source)) REQUIRE(registers[lane][destination] == original[source][8]);
        }
        REQUIRE(predicates == std::array<std::array<bool, 7>, 32>{});
    }
}


TEST_CASE("Native NaN-propagating floating min/max preserves finite values and aliases", "[native-shader]") {
    const bool maximum = GENERATE(false, true);
    const u32 destination = GENERATE(0U, 1U, 2U);
    const std::array<Native, 2> input{{
        {{(destination << 16) | 0x7209U, 1, 0x03820000U | (maximum ? 0x04000000U : 0U), 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const std::array<float, 8> values{{0.0f, 1.0f, -1.0f, 123.5f, -23.5f,
        std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::quiet_NaN()}};
    for (float a : values) for (float b : values) {
        ScalarNativeMachine machine;
        machine.regs[0] = std::bit_cast<u32>(a); machine.regs[1] = std::bit_cast<u32>(b);
        machine.predicates = {true, false, true, false, true, false, true};
        const auto predicates = machine.predicates;
        machine.Execute(block);
        if (std::isnan(a) || std::isnan(b)) REQUIRE(std::isnan(std::bit_cast<float>(machine.regs[destination])));
        else REQUIRE(machine.regs[destination] == std::bit_cast<u32>(maximum ? std::fmax(a, b) : std::fmin(a, b)));
        REQUIRE(machine.predicates == predicates);
    }
}


TEST_CASE("Native predicate LUTs preserve inverted inputs and aliased outputs", "[native-shader]") {
    const u32 lut = GENERATE(2U, 0xefU);
    const u32 target = GENERATE(0U, 1U, 2U, 6U);
    const u32 constants = GENERATE(0U, 1U, 2U, 3U);
    for (u32 invert = 0; invert < 8; ++invert) {
        const u32 a = (constants == 1 ? 7U : 0U) | ((invert & 1) ? 8U : 0U);
        const u32 b = (constants == 2 ? 7U : 1U) | ((invert & 2) ? 8U : 0U);
        const u32 c = (constants == 3 ? 7U : 2U) | ((invert & 4) ? 8U : 0U);
        const u32 flags = (lut & 7) | ((lut >> 3) << 8) | (c << 4) | (b << 13) |
            (target << 17) | (7U << 20) | (a << 23);
        const std::array<Native, 2> input{{{{0x781c, 0, flags, 0}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 values = 0; values < 8; ++values) {
            ScalarNativeMachine machine;
            machine.predicates = {bool(values & 1), bool(values & 2), bool(values & 4), true, false, true, false};
            auto expected = machine.predicates;
            const auto get = [&](u32 code) { return ((code & 7) == 7 ? true : machine.predicates[code & 7]) != bool(code & 8); };
            const u32 index = (static_cast<u32>(get(a)) << 2) | (static_cast<u32>(get(b)) << 1) | static_cast<u32>(get(c));
            expected[target] = ((lut >> index) & 1) != 0;
            machine.Execute(block);
            REQUIRE(machine.predicates == expected);
        }
    }
}


TEST_CASE("Native signed NTZ truncation preserves denormal control and aliases", "[native-shader]") {
    const bool ftz = GENERATE(false, true);
    const u32 destination = GENERATE(0U, 2U);
    const std::array<Native, 2> input{{
        {{(destination << 16) | 0x7305U, 0, 0x0020f100U | (ftz ? 0x10000U : 0U), 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 rounds{};
    for (const auto& inst : block.Instructions()) if (inst.GetOpcode() == IR::Opcode::FPTrunc32) {
        REQUIRE(inst.Flags<IR::FpControl>().fmz_mode == (ftz ? IR::FmzMode::FTZ : IR::FmzMode::None));
        ++rounds;
    }
    REQUIRE(rounds == 1);
    for (float value : {0.0f, -0.0f, 0.9f, -0.9f, 1.9f, -1.9f, 12345.75f, -12345.75f,
                       std::numeric_limits<float>::denorm_min(), -std::numeric_limits<float>::denorm_min(),
                       std::numeric_limits<float>::quiet_NaN()}) {
        ScalarNativeMachine machine;
        machine.regs[0] = std::bit_cast<u32>(value);
        machine.Execute(block);
        REQUIRE(machine.regs[destination] == (std::isnan(value) ? 0U : static_cast<u32>(static_cast<s32>(value))));
    }
}


TEST_CASE("Native three-input uniform addition retains all operands and aliases", "[native-shader]") {
    const u32 destination = GENERATE(0U, 2U, 4U);
    const bool zero_third = GENERATE(false, true);
    const bool carry_output = GENERATE(false, true);
    const u32 flags = (0x0fffe000U & ~0xe0000U) | (carry_output ? 0U : 0xe0000U) | (zero_third ? 255U : 2U);
    const std::array<Native, 2> input{{
        {{(destination << 16) | 0x7c10U, 3, flags, 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 a : {0U, 1U, 0x80000000U, 0xffffffffU})
        for (u32 b : {0U, 1U, 0x12345678U, 0xffffffffU})
            for (u32 c : {0U, 1U, 0x87654321U, 0xffffffffU}) {
                ScalarNativeMachine machine;
                machine.regs[0] = a; machine.regs[219] = b; machine.regs[2] = c;
                machine.predicates = {true, false, true, false, true, false, true};
                auto predicates = machine.predicates;
                const u64 sum = u64{a} + b + (zero_third ? 0U : c);
                if (carry_output) predicates[0] = sum >= 0x100000000ULL;
                machine.Execute(block);
                REQUIRE(machine.regs[destination] == static_cast<u32>(sum));
                REQUIRE(machine.regs[219] == b);
                REQUIRE(machine.predicates == predicates);
            }
}


TEST_CASE("Native deferred-blocking barrier remains a full workgroup synchronization", "[native-shader]") {
    const u32 mode = GENERATE(0U, 0x10000U);
    const std::array<Native, 2> input{{{{0x7b1d, 0, mode, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.Execute(block);
    REQUIRE(machine.workgroup_barriers == 1);
    auto invalid = input;
    invalid[0].words[1] = 1;
    REQUIRE(Shader::Ampere::LowerToMaxwell(invalid).error == "native workgroup barrier mode");
    // A word-2 bit the Bar row names (74) and the form refuses; bit 64, set here before, is now refused earlier as a bit
    // the row does not know (S16.9 M14).
    invalid = input;
    invalid[0].words[2] |= 1U << 10;
    REQUIRE(Shader::Ampere::LowerToMaxwell(invalid).error == "native workgroup barrier mode");
}


TEST_CASE("Native signed high multiplication preserves signs and input aliases", "[native-shader]") {
    const u32 destination = GENERATE(0U, 3U);
    const std::array<u32, 9> values{{0, 1, 9, 10, 0x66666667U, 0x7fffffffU, 0x80000000U, 0xffffffc0U, 0xffffffffU}};
    for (u32 b : values) {
        const std::array<Native, 2> input{{
            {{(destination << 16) | 0x7827U, b, 0x078e02ff, 0}}, VertexTransform.back(),
        }};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 a : values) {
            ScalarNativeMachine machine;
            machine.regs[0] = a;
            const s64 product = s64{static_cast<s32>(a)} * static_cast<s32>(b);
            machine.Execute(block);
            REQUIRE(machine.regs[destination] == static_cast<u32>(static_cast<u64>(product) >> 32));
        }
    }
}


TEST_CASE("Native min/max immediate preserves full signed and unsigned values", "[native-shader]") {
    const bool constant = GENERATE(false, true);
    const bool signed_compare = GENERATE(false, true);
    const bool maximum = GENERATE(false, true);
    const u32 destination = GENERATE(0U, 2U);
    const std::array<u32, 8> values{{0, 1, 0x7ffffU, 0x80000U, 0x7fffffffU, 0x80000000U, 0xffffffc0U, 0xffffffffU}};
    for (u32 b : values) {
        const std::array<Native, 2> input{{
            {{(destination << 16) | (constant ? 0x7a17U : 0x7817U), constant ? 0x00c04000U : b, 0x03800000U | (signed_compare ? 0x200U : 0U) |
                (maximum ? 0x04000000U : 0U), 0}},
            VertexTransform.back(),
        }};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 a : values) {
            ScalarNativeMachine machine;
            machine.regs[0] = a;
            machine.constants[(u64{3} << 32) | 0x100] = b;
            machine.predicates = {true, false, true, false, true, false, true};
            const auto predicates = machine.predicates;
            const bool less = signed_compare ? static_cast<s32>(a) < static_cast<s32>(b) : a < b;
            const u32 expected = (less != maximum) ? a : b;
            machine.Execute(block);
            REQUIRE(machine.regs[destination] == expected);
            REQUIRE(machine.predicates == predicates);
        }
    }
}


TEST_CASE("Native signed address carry and byte stores preserve pointer and width", "[native-shader]") {
    const u32 destination = GENERATE(0U, 2U);
    const bool constant_high = GENERATE(false, true);
    const std::array<Native, 4> input{{
        {{(6U << 24) | (destination << 16) | 0x7a10U, 0x6000, 0x07f1e0ff, 0}},
        {{(6U << 24) | ((destination + 1) << 16) | (constant_high ? 0x7a11U : 0x7211U), constant_high ? 0x6100U : 7U, 0x000f0eff, 0}},
        {{(destination << 24) | 0x7986U, 5, 0x0c101104, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 offset : {0U, 1U, 0x7fffffffU, 0x80000000U, 0xffffffffU})
        for (u64 base : {0ULL, 0xffffffffULL, 0x12345678ffffffffULL}) {
            ScalarNativeMachine machine;
            machine.regs[6] = offset;
            machine.regs[7] = static_cast<u32>(base >> 32);
            machine.regs[5] = 0x876543ab;
            machine.regs[220] = 0x1000; machine.regs[221] = 2;
            machine.constants[0x180] = static_cast<u32>(base);
            machine.constants[0x184] = static_cast<u32>(base >> 32);
            machine.Execute(block);
            const u64 expected = base + static_cast<u64>(static_cast<s64>(static_cast<s32>(offset)));
            REQUIRE(((u64{machine.regs[destination + 1]} << 32) | machine.regs[destination]) == expected);
            REQUIRE(machine.global.size() == 1);
            REQUIRE(machine.global.at(expected) == 0xab);
        }
}


TEST_CASE("Native constant-buffer logic and byte loads retain their values", "[native-shader]") {
    const std::array<Native, 3> input{{
        {{0x03027a12, 0x5a00, 0x078efcff, 0}},
        {{0xff057b82, 0x5e00, 0, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 a : {0U, 0xaaaaaaaaU, 0xffffffffU}) for (u32 b : {0U, 0x12345678U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[3] = a;
        machine.constants[0x168] = b;
        machine.constants[0x178] = 0xffffffab;
        machine.Execute(block);
        REQUIRE(machine.regs[2] == (a | b));
        REQUIRE(machine.regs[5] == 0xab);
    }
}


TEST_CASE("Uniform native trap guards reject changed constants and unknown inputs", "[native-shader]") {
    std::array<Native, 5> input{{
        {{0xff037624, 0, 0x078e00ff, 0}},
        {{0x0300720c, 255, 0x03f06270, 0}},
        {{0x0947, 16, 0x03800000, 0}},
        {{0x795c, 4, 0x00300000, 0}},
        VertexTransform.back(),
    }};
    u32 constant{};
    const Shader::Ampere::TrapGuardReader read = [&](u32 bank, u32 offset) -> std::optional<u32> {
        REQUIRE(bank == 0); REQUIRE(offset == 0);
        return constant;
    };
    const auto prefix = std::span{input}.first(4);
    for (u32 value : {0U, 1U, 0x7fffffffU, 0x80000000U, 0xffffffffU}) {
        constant = value;
        REQUIRE(Shader::Ampere::VerifyTrapGuards(prefix, read) == (value < 0x80000000U));
    }
    REQUIRE_FALSE(Shader::Ampere::VerifyTrapGuards(prefix, {}));
    REQUIRE_FALSE(Shader::Ampere::VerifyTrapGuards(prefix, [](u32, u32) { return std::optional<u32>{}; }));
    constant = 0;
    auto unknown = input;
    unknown[0] = Native{{0xff037224, 255, 0x078e0004, 0}};
    REQUIRE_FALSE(Shader::Ampere::VerifyTrapGuards(std::span{unknown}.first(4), read));
    unknown = input;
    unknown[0] = Native{{0x00037919, 0, 0x2100, 0}};
    REQUIRE_FALSE(Shader::Ampere::VerifyTrapGuards(std::span{unknown}.first(4), read));
    unknown = input;
    unknown[2].words[1] = 0xfffffff0;
    REQUIRE_FALSE(Shader::Ampere::VerifyTrapGuards(std::span{unknown}.first(4), read));
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
    const std::array<u32, 1> traps{48};
    REQUIRE(Shader::Ampere::LowerToMaxwell(input, traps));
}


TEST_CASE("Native arithmetic callees distinguish predicate destinations from return links", "[native-shader]") {
    const u32 link = GENERATE(0U, 3U, 8U);
    std::array<Native, 9> input{{
        {{0x7802U | (link << 16), 32, 0xf00, 0}},
        {{0x7944, 32, 0x03c00000, 0}},
        VertexTransform.back(),
        {{0x7918, 0, 0, 0}},
        {{0x720cU | (2U << 24), 4, 0x03f06070U, 0}},
        {{0x02067210, 4, 0x07ffe0ff, 0}},
        {{0x7802U | ((link + 1) << 16), 0, 0xf00, 0}},
        {{0x02067210, 4, 0x07ffe0ff, 0}},
        {{0x7950U | (link << 24), 0xffffff70, 0x03c3ffff, 0}},
    }};
    const auto result = Shader::Ampere::LowerToMaxwell(input);
    INFO(result.error << " offset=" << result.error_offset);
    REQUIRE(result);
    auto corrupt = input;
    corrupt[7].words[0] = (corrupt[7].words[0] & ~0xff0000U) | ((link + 1) << 16);
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(corrupt));
    corrupt = input;
    corrupt[5] = Native{{0x7210U | (link << 16) | (2U << 24), 4, 0x07ffe0ff, 0}};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(corrupt));
    if (link > 0) {
        corrupt = input;
        corrupt[5] = Native{{0x7225U | ((link - 1) << 16) | (2U << 24), 4, 0x078e00ff, 0}};
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(corrupt));
    }
}


TEST_CASE("Native unsigned integer-to-float conversion honors nearest and upward rounding", "[native-shader]") {
    const bool upward = GENERATE(false, true);
    const u32 destination = GENERATE(2U, 3U, 6U);
    const std::array<Native, 2> input{{
        {{(destination << 16) | 0x7312U, 2, upward ? 0x00309000U : 0x00301000U, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<u64> inputs{0, 1, 2, 3, 0xffffffffULL, 0x100000000ULL, ~u64{0}};
    for (u32 bit = 1; bit < 64; ++bit) {
        const u64 power = u64{1} << bit;
        inputs.insert(inputs.end(), {power - 1, power, power + 1});
        if (bit >= 24) {
            const u64 half = u64{1} << (bit - 24);
            inputs.insert(inputs.end(), {power + half - 1, power + half, power + half + 1,
                power + 3 * half - 1, power + 3 * half, power + 3 * half + 1});
        }
    }
    u64 random = 0x98479a67b545ff21ULL;
    for (u32 i = 0; i < 1024; ++i) {
        random ^= random << 13; random ^= random >> 7; random ^= random << 17;
        inputs.push_back(random);
    }
    for (u64 source : inputs) {
        float expected = static_cast<float>(source);
        if (upward && static_cast<double>(expected) < 0x1p64 && static_cast<u64>(expected) < source)
            expected = std::nextafter(expected, std::numeric_limits<float>::infinity());
        ScalarNativeMachine machine;
        machine.regs[2] = static_cast<u32>(source);
        machine.regs[3] = static_cast<u32>(source >> 32);
        machine.predicates = {true, false, true, false, true, false, true};
        const auto predicates = machine.predicates;
        machine.Execute(block);
        REQUIRE(machine.regs[destination] == std::bit_cast<u32>(expected));
        REQUIRE(machine.predicates == predicates);
    }
}


TEST_CASE("Native uniform wide multiply-add keeps the 64-bit sum with an aliased addend", "[native-shader]") {
    // UIMAD.WIDE.U32 UR10 = UR12 * UR14 + UR10:UR11 (Donkey Kong Bananza compute). UR10..UR15
    // live in R226..R231.
    const std::array<Native, 2> input{{{{0x0c0a72a5, 0x0000000e, 0x0f8e000a, 0x000fe200}},
                                       VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const std::array<u32, 6> values{{0, 1, 0xffffU, 0x10000U, 0x80000000U, 0xffffffffU}};
    for (u32 a : values) for (u32 b : values) for (u32 low : values) for (u32 high : {0U, 7U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[228] = a;
        machine.regs[230] = b;
        machine.regs[226] = low;
        machine.regs[227] = high;
        machine.Execute(block);
        const u64 expected = u64{a} * b + ((u64{high} << 32) | low);
        REQUIRE(machine.regs[226] == static_cast<u32>(expected));
        REQUIRE(machine.regs[227] == static_cast<u32>(expected >> 32));
        REQUIRE(machine.regs[228] == a);
        REQUIRE(machine.regs[230] == b);
    }
}

TEST_CASE("Native uniform wide immediate multiply keeps the 64-bit product and the addend pair", "[native-shader]") {
    // UIMAD.WIDE.U32 UR4 = UR6 * 0x88888889 + URZ (the Ocarina compute shaders' divide-by-15 constant, O0.3/S3), and the
    // same with the addend pair UR8:UR9. UR4..UR9 live in R220..R225: URn is R(216 + n) below UR16.
    const std::array<u32, 6> values{{0, 1, 0xffffU, 0x10000U, 0x80000000U, 0xffffffffU}};
    {
        const std::array<Native, 2> input{{{{0x060478a5, 0x88888889, 0x0f8e003f, 0x002fc600}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (const u32 a : values) {
            ScalarNativeMachine machine;
            machine.regs[222] = a;
            machine.Execute(block);
            const u64 expected = u64{a} * 0x88888889U;
            REQUIRE(machine.regs[220] == static_cast<u32>(expected));
            REQUIRE(machine.regs[221] == static_cast<u32>(expected >> 32));
            REQUIRE(machine.regs[222] == a);
        }
    }
    {
        const std::array<Native, 2> input{{{{0x060478a5, 0x88888889, 0x0f8e0008, 0x002fc600}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (const u32 a : values) for (const u32 low : values) for (const u32 high : {0U, 7U, 0xffffffffU}) {
            ScalarNativeMachine machine;
            machine.regs[222] = a;
            machine.regs[224] = low;
            machine.regs[225] = high;
            machine.Execute(block);
            const u64 expected = u64{a} * 0x88888889U + ((u64{high} << 32) | low);
            REQUIRE(machine.regs[220] == static_cast<u32>(expected));
            REQUIRE(machine.regs[221] == static_cast<u32>(expected >> 32));
            REQUIRE(machine.regs[222] == a);
        }
    }
}

TEST_CASE("Native uniform wide immediate pairs map UR63 to zero independently of R183", "[native-shader]") {
    const u32 destination = GENERATE(4U, 62U);
    const u32 addend = GENERATE(8U, 62U);
    const bool spills = GENERATE(false, true);
    const std::array<Native, 2> input{{
        {{(6U << 24) | (destination << 16) | 0x78a5U, 0x88888889, 0x0f8e0000U | addend, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block, spills);
    for (u32 a : {0U, 1U, 0xffffffffU}) for (u32 low : {0U, 0xffffffffU, 0x12345678U}) {
        ScalarNativeMachine machine;
        machine.regs[222] = a;
        machine.regs[183] = 0xdeadbeef; // neither UR63 nor its destination, even with spills
        machine.regs[255] = 0xcafebabe; // RZ is still zero; writes to it must be discarded
        const u32 c = addend == 62 ? 182 : 224;
        machine.regs[c] = low;
        machine.regs[225] = 7;
        const u64 expected = u64{a} * 0x88888889U + low + (addend == 62 ? 0 : u64{7} << 32);
        machine.Execute(block);
        const u32 d = destination == 62 ? 182 : 220;
        REQUIRE(machine.regs[d] == static_cast<u32>(expected));
        if (destination != 62) REQUIRE(machine.regs[d + 1] == static_cast<u32>(expected >> 32));
        REQUIRE(machine.regs[183] == 0xdeadbeef);
        REQUIRE(machine.regs[255] == 0xcafebabe);
        REQUIRE(machine.regs[222] == a);
        if (destination != addend) REQUIRE(machine.regs[c] == low);
    }
}

TEST_CASE("Native uniform wide immediate multiply refuses a guard", "[native-shader]") {
    // The same word with a P0 guard (bits 12-15 = 0 instead of 7): the guard would be read as a vector predicate by the
    // wide multiply, so it stays rejected with a message, like the register form (0x2a5).
    const std::array<Native, 2> guarded{{{{0x060408a5, 0x88888889, 0x0f8e003f, 0x002fc600}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(guarded);
    REQUIRE_FALSE(lowered);
    REQUIRE(std::string(lowered.error).find("native uniform wide multiply mode") != std::string::npos);
}

TEST_CASE("Native uniform immediate multiply-add of the Ocarina words puts the immediate in the addend", "[native-shader]") {
    // UIMAD UR14 = UR4 * UR14 + 0x3c00, UR4 = UR4 * UR8 + 0x3c00 and UR4 = UR4 * UR6 + 0x3c00 (opcode 0x4a4, S5; the three
    // words from the Ocarina log). Like the vector 0x424, the 0x4 form multiplies Ra by the register in bits 64-71 and adds the
    // immediate in words[1]; the 0x8 form (0x8a4) is the other way round. A first version of S5 read it as UR4 * 0x3c00 + URc,
    // which compiled and passed its own test but computed other uniforms (purple output in the Ocarina intro, O0.7).
    // URn is R(216 + n) below UR16, so UR4 = R220, UR6 = R222, UR8 = R224, UR14 = R230.
    struct Form { u32 word0, word2, dest, multiplier; };
    const std::array<Form, 3> forms{{{0x040e74a4, 0x0f8e020e, 230, 230}, {0x040474a4, 0x0f8e0208, 220, 224},
                                     {0x040474a4, 0x0f8e0206, 220, 222}}};
    const std::array<u32, 6> values{{0, 1, 0xffffU, 0x10000U, 0x80000000U, 0xffffffffU}};
    for (const Form& form : forms) {
        const std::array<Native, 2> input{{{{form.word0, 0x00003c00, form.word2, 0x000fc400}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (const u32 a : values) for (const u32 m : values) {
            ScalarNativeMachine machine;
            machine.regs[220] = a;
            machine.regs[form.multiplier] = m;
            machine.Execute(block);
            // The product and the sum wrap at 32 bits; when the destination is the multiplicand or the multiplier it is read first.
            const u32 expected = a * m + 0x3c00U;
            INFO("word0=" << std::hex << form.word0 << " a=" << a << " multiplier=" << m);
            REQUIRE(machine.regs[form.dest] == expected);
        }
    }
}

TEST_CASE("Native uniform immediate multiply-add honors its uniform execution predicate", "[native-shader]") {
    // The first Ocarina word with UPn as its guard (bits 12-15): the scalar evaluator ignores execution predicates, so this
    // checks the emitted guard like the other uniform guards do: UPn is swapped into P6 before the body and every body
    // instruction runs under @P6 (@!P6 when inverted), and the arithmetic itself is proved by the unguarded case above.
    for (u32 condition = 0; condition < 7; ++condition) {
        for (const bool invert : {false, true}) {
            std::array<Native, 2> input{{{{0x040e74a4, 0x00003c00, 0x0f8e020e, 0x000fc400}}, VertexTransform.back()}};
            input[0].words[0] = (input[0].words[0] & ~0xf000U) | ((condition | (invert ? 8U : 0U)) << 12);
            const auto lowered = Shader::Ampere::LowerToMaxwell(input);
            REQUIRE(lowered);
            REQUIRE(Shader::Maxwell::Decode(lowered.instructions[0]) == Shader::Maxwell::Opcode::P2R_imm);
            REQUIRE(Shader::Maxwell::Decode(lowered.instructions[3]) == Shader::Maxwell::Opcode::R2P_imm);
            // Body: from the instruction after the swap to the one before the restore and the exit.
            const size_t body_end = lowered.instructions.size() - 2;
            REQUIRE(body_end > 4);
            for (size_t at = 4; at < body_end; ++at) {
                REQUIRE(((lowered.instructions[at] >> 16) & 15) == (6U | (invert ? 8U : 0U)));
            }
            REQUIRE(Shader::Maxwell::Decode(lowered.instructions[body_end]) == Shader::Maxwell::Opcode::R2P_imm);
        }
    }
}

TEST_CASE("Native extended uniform reserve stops at the lowest register the program uses", "[native-shader]") {
    // IADD3 R206 = R152 + 0x20 (the Ocarina word 98ce7810 that was rejected with "register shadowing mode") next to a
    // UIMAD that writes UR[uniform] (S5). UR16..UR31 are R200..R215: the program reserves down to the lowest of them it
    // names, not down to R168. R206 is UR22 itself, so without spills a program that names UR22 or a lower register must refuse it.
    const u32 uniform = GENERATE(16U, 21U, 22U, 23U, 24U, 28U, 31U, 32U, 48U);
    const bool spills = GENERATE(false, true); // the emulator lowers with spills (shader_environment.cpp), which round the reserve down to 4
    const std::array<Native, 3> input{{
        {{0x98ce7810, 0x00000020, 0x07ffe0ff, 0x044fe200}},
        {{(4U << 24) | (uniform << 16) | 0x78a4U, 5, 0x0f8e023f, 0}},
        VertexTransform.back(),
    }};
    const u32 lowest_register = 216 - (uniform / 16) * 16 + uniform % 16;
    const auto lowered = Shader::Ampere::LowerToMaxwell(input, {}, spills);
    INFO("uniform=" << uniform << " spills=" << spills << " error=" << lowered.error);
    // S6: with spills the word is shadowed (R206 lives in the shadow bank), so only the no-spill lowering still refuses it.
    REQUIRE(static_cast<bool>(lowered) == (spills || 206 < lowest_register));
}

TEST_CASE("Native extended uniform reserve keeps the register values of the Ocarina word", "[native-shader]") {
    // Same word with UR28 (R212) as the only extended uniform: R206 = R152 + 0x20 is lowered directly and UR28 = UR4 * 5.
    const std::array<Native, 3> input{{
        {{0x98ce7810, 0x00000020, 0x07ffe0ff, 0x044fe200}},
        {{(4U << 24) | (28U << 16) | 0x78a4U, 5, 0x0f8e023f, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (const u32 x : {0U, 1U, 0x7fffffe0U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[152] = x;
        machine.regs[220] = x ^ 0x1234U;
        machine.Execute(block);
        REQUIRE(machine.regs[206] == x + 0x20U);
        REQUIRE(machine.regs[212] == (x ^ 0x1234U) * 5U);
        REQUIRE(machine.regs[152] == x);
    }
}

TEST_CASE("Native extended uniform reserve retries skipped sources and preserves shadow values", "[native-shader]") {
    // The scan's a || c skips c when a is extended. The first pass must refuse the partial
    // result; the wrapper rebuilds from the original code, including all shadow copies.
    const u32 c = GENERATE(32U, 48U);
    const u32 a = GENERATE(16U, 32U);
    if (a >= c) return;
    const bool spills = GENERATE(false, true);
    const u32 mapped_a = 216 - (a / 16) * 16;
    const u32 floor = 216 - (c / 16) * 16;
    const u32 native = spills ? floor : floor - 1;
    const std::array<Native, 5> input{{
        {{(a << 24) | (4U << 16) | 0x78a4U, 7, 0x0f8e0200U | c, 0}},
        {{((floor - 2) << 24) | (native << 16) | 0x7824U, 2, 0x078e0200U | (floor - 3), 0}},
        {{(a << 24) | (5U << 16) | 0x78a4U, 7, 0x0f8e0200U | c, 0}},
        {{(native << 24) | (10U << 16) | 0x7824U, 1, 0x078e02ff, 0}},
        VertexTransform.back(),
    }};
    const auto first = Shader::Ampere::LowerToMaxwellPass(input, {}, spills, false, 0, 216);
    REQUIRE_FALSE(first);
    REQUIRE(first.uniform_floor_needed == floor);
    REQUIRE(first.instructions.empty());
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block, spills);
    ScalarNativeMachine machine;
    for (u32 reg = 0; reg < 250; ++reg) {
        machine.regs[reg] = reg * 0x10101U;
        machine.regs[256 + reg] = 0xdead0000U + reg;
    }
    machine.regs[mapped_a] = 3;
    machine.regs[floor] = 5;
    const auto before = machine.regs;
    machine.Execute(block);
    REQUIRE(machine.regs[220] == 26); // 3*7+5, not the native register sharing c's number.
    REQUIRE(machine.regs[221] == 26);
    REQUIRE(machine.regs[mapped_a] == 3);
    REQUIRE(machine.regs[floor] == 5);
    const u32 expected_native = before[floor - 2] * 2 + before[floor - 3];
    REQUIRE(machine.regs[10] == expected_native);
    REQUIRE(machine.regs[(spills ? 256 : 0) + native] == expected_native);
    // Every borrowed low quartet is restored; the non-spilled destination alone may change.
    for (u32 reg = 11; reg < floor; ++reg)
        if (spills || reg != native) REQUIRE(machine.regs[reg] == before[reg]);
}

TEST_CASE("Native floating min/max reads a uniform register source", "[native-shader]") {
    // FMNMX.FTZ R34 = min(R34, UR6) (Donkey Kong Bananza graphics). UR6 lives in R222.
    const std::array<Native, 2> input{{{{0x22227c09, 0x00000006, 0x0b810000, 0x000fe200}},
                                       VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (const float x : {-3.0f, 0.5f, 2.0f}) for (const float y : {-1.0f, 1.0f, 4.0f}) {
        ScalarNativeMachine machine;
        machine.regs[34] = std::bit_cast<u32>(x);
        machine.regs[222] = std::bit_cast<u32>(y);
        machine.Execute(block);
        REQUIRE(std::bit_cast<float>(machine.regs[34]) == std::fmin(x, y));
        REQUIRE(std::bit_cast<float>(machine.regs[222]) == y);
    }
}

TEST_CASE("Native Array2D explicit-LOD sample keeps layer XY LOD and a source-aliased destination", "[native-shader]") {
    // TEX.LL ARRAY_2D R4 = tex(R6 = {layer, x}, R4 = {y, lod}), red only (Donkey Kong Bananza).
    const std::array<Native, 2> input{{{{0x06047b60, 0xb0800804, 0x059e01ff, 0x100f4200}},
                                       VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{};
    std::vector<std::pair<u32, u32>> copies;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageSampleExplicitLod) {
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorArray2D);
            ++samples;
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    // The sources are copied out before the sample, and only the red result is written back.
    REQUIRE(copies == std::vector<std::pair<u32, u32>>{{250, 6}, {251, 7}, {252, 4}, {253, 5}, {4, 250}});
}

TEST_CASE("Native float to signed byte conversion saturates through a 16-bit conversion", "[native-shader]") {
    // F2I.S8 R21 = R3 (Donkey Kong Bananza graphics): F2I to S16, then I2I.SAT to S8 in place.
    const std::array<Native, 2> input{{{{0x00157305, 0x00000003, 0x0021e100, 0x0001e400}},
                                       VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    INFO("offset=" << lowered.error_offset << " error=" << lowered.error);
    REQUIRE(lowered);
    std::vector<u64> conversions;
    for (const u64 word : lowered.instructions) {
        const auto opcode = Shader::Maxwell::Decode(word);
        if (opcode == Shader::Maxwell::Opcode::F2I_reg || opcode == Shader::Maxwell::Opcode::I2I_reg)
            conversions.push_back(word);
    }
    REQUIRE(conversions.size() == 2);
    REQUIRE(Shader::Maxwell::Decode(conversions[0]) == Shader::Maxwell::Opcode::F2I_reg);
    REQUIRE((conversions[0] & 0xff) == 21);           // destination
    REQUIRE(((conversions[0] >> 20) & 0xff) == 3);    // source
    REQUIRE(((conversions[0] >> 8) & 3) == 1);        // 16-bit result
    REQUIRE(((conversions[0] >> 12) & 1) == 1);       // signed
    REQUIRE(Shader::Maxwell::Decode(conversions[1]) == Shader::Maxwell::Opcode::I2I_reg);
    REQUIRE((conversions[1] & 0xff) == 21);
    REQUIRE(((conversions[1] >> 20) & 0xff) == 21);
    REQUIRE(((conversions[1] >> 50) & 1) == 1);       // saturate
}

TEST_CASE("Native Donkey Kong Bananza instructions lower to the matching Maxwell operation", "[native-shader]") {
    using Shader::Maxwell::Opcode;
    struct Case {
        Native instruction;
        Opcode expected;
        u32 size_shift;  // bit of the Maxwell size field, or 0 to skip the size check
        u32 size;
    };
    const auto [instruction, expected, size_shift, size] = GENERATE(
        // LDG.E.S8 R78 = [UR4 + R78]
        Case{{{0x4e4e7981, 0x00000004, 0x081ea300, 0x000ea200}}, Opcode::LDG, 48, 1},
        // STG.E.U8 [R2.64] = R17
        Case{{{0x02007386, 0x00000011, 0x0010a100, 0x001fe800}}, Opcode::STG, 48, 0},
        // F2I.TRUNC R2 = UR7
        Case{{{0x00027d05, 0x00000007, 0x0821f100, 0x000ef000}}, Opcode::F2I_reg, 0, 0},
        // HSETP2.EQ.AND P0 = R52.H1 == R52.H1 && P0
        Case{{{0x34007234, 0x30000034, 0x00702800, 0x000fe400}}, Opcode::HSETP2_reg, 0, 0},
        // TEX.LB CUBE R8, R43 = tex({R8, R9}, {R24, bias R25}), RGB
        Case{{{0x08087b60, 0x70800c18, 0x051e072b, 0x000fc200}}, Opcode::TEX, 0, 0},
        // TXQ R0 = width of the texture at R2, the only component queried
        Case{{{0x02007b6f, 0x00800c00, 0x000001ff, 0x000f4200}}, Opcode::TXQ, 0, 0});
    const std::array<Native, 2> input{{instruction, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    INFO("offset=" << lowered.error_offset << " error=" << lowered.error);
    REQUIRE(lowered);
    const auto found = std::ranges::find_if(lowered.instructions, [&](u64 word) {
        return Shader::Maxwell::Decode(word) == expected;
    });
    REQUIRE(found != lowered.instructions.end());
    if (size_shift != 0) REQUIRE(((*found >> size_shift) & 7) == size);
}

TEST_CASE("Native float set combines the comparison with an input predicate", "[native-shader]") {
    // FSET.BF.LE.<op> R5 = (R1 <= R2) <op> P0; Donkey Kong Bananza uses the AND form (with LT).
    const u32 operation = GENERATE(0U, 1U, 2U); // AND, OR, XOR
    const bool p0 = GENERATE(false, true);
    const std::array<Native, 2> input{{{{0x0105720aU, 0x00000002U,
                                         0x00013200U | (operation << 10), 0}},
                                       VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (const auto [a, b] : {std::pair{1.0f, 2.0f}, std::pair{2.0f, 2.0f}, std::pair{2.0f, 1.0f}}) {
        ScalarNativeMachine machine;
        machine.regs[1] = std::bit_cast<u32>(a);
        machine.regs[2] = std::bit_cast<u32>(b);
        machine.predicates.fill(true);
        machine.predicates[0] = p0;
        machine.Execute(block);
        const bool less = a <= b;
        const bool expected = operation == 0 ? (less && p0) : operation == 1 ? (less || p0) : (less != p0);
        REQUIRE(std::bit_cast<float>(machine.regs[5]) == (expected ? 1.0f : 0.0f));
    }
}

TEST_CASE("Native geometry program counter loads the native instruction address", "[native-shader]") {
    // From Eglantine's ampere_geometry tests: LEPC R20 at the second instruction.
    const Native nop{{0x00007918, 0, 0, 0}};
    const Native lepc{{0x0014734e, 0, 0, 0}};
    const std::array code{nop, lepc, VertexTransform.back()};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(code));
    const auto result = Shader::Ampere::LowerToMaxwell(code, {}, false, true, 0x00000012fffffff0ULL);
    INFO("offset=" << result.error_offset << " error=" << result.error);
    REQUIRE(result);
    REQUIRE(result.instructions.size() == 4);
    REQUIRE((result.instructions[1] & 0xff) == 20);
    REQUIRE(((result.instructions[1] >> 20) & 0xffffffffULL) == 0);
    REQUIRE((result.instructions[2] & 0xff) == 21);
    REQUIRE(((result.instructions[2] >> 20) & 0xffffffffULL) == 0x13);
    // LEPC has no ISA row: its own mask is exactly what the form takes, so a bit outside it is refused as unknown
    // (S16.9 M14: no row bit is left for the form's own check).
    Native unsupported = lepc;
    unsupported.words[1] = 1;
    REQUIRE(Shader::Ampere::LowerToMaxwell(std::array{unsupported, VertexTransform.back()}, {}, false, true).error ==
            "native bit 32 not known for LEPC (no ISA row)");
}

TEST_CASE("Native geometry stage map and exit setup are geometry only", "[native-shader]") {
    const Native map_read{{0x05127923, 0, 0, 0}};   // ISBERD R18, [R5]
    const Native exit_setup{{0x03007357, 0, 0, 0}};
    const std::array code{map_read, exit_setup, VertexTransform.back()};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(code));
    const auto result = Shader::Ampere::LowerToMaxwell(code, {}, false, true);
    INFO("offset=" << result.error_offset << " error=" << result.error);
    REQUIRE(result);
    REQUIRE(result.instructions.size() == 2);
    REQUIRE((result.instructions[0] & 0xff) == 18);
    REQUIRE(((result.instructions[0] >> 20) & 0xff) == 5);
    // No ISA row: the opcode's own mask is exactly what the form takes, so a bit outside it is refused as unknown
    // (S16.9 M14: no row bit is left for the form's own check).
    Native unsupported = exit_setup;
    unsupported.words[1] = 1;
    REQUIRE(Shader::Ampere::LowerToMaxwell(std::array{unsupported, VertexTransform.back()}, {}, false, true).error ==
            "native bit 32 not known for geometry exit setup (no ISA row)");
}

TEST_CASE("Native geometry programs lower their output instructions", "[native-shader]") {
    const std::array<Native, 5> program{{
        {{0x0004734e, 0, 0, 0}},         // LEPC R4
        {{0x00017923, 0, 0, 0}},         // ISBERD R1, [R0]
        {{0x00027324, 0xff, 0x4000, 0}}, // OUT.EMIT R2, R0, RZ
        {{0x02037924, 0, 0x8000, 0}},    // OUT.CUT R3, R2, 0
        VertexTransform.back(),
    }};
    const auto outside = Shader::Ampere::LowerToMaxwell(program);
    REQUIRE_FALSE(outside);
    REQUIRE(outside.error == "unsupported native opcode");
    const auto lowered = Shader::Ampere::LowerToMaxwell(program, {}, false, true);
    INFO("offset=" << lowered.error_offset << " error=" << lowered.error);
    REQUIRE(lowered);
    using Shader::Maxwell::Opcode;
    std::vector<u64> outputs;
    for (const u64 word : lowered.instructions) {
        const auto opcode = Shader::Maxwell::Decode(word);
        if (opcode == Opcode::OUT_reg || opcode == Opcode::OUT_imm) outputs.push_back(word);
    }
    REQUIRE(outputs.size() == 2);
    REQUIRE(Shader::Maxwell::Decode(outputs[0]) == Opcode::OUT_reg);
    REQUIRE((outputs[0] & 0xff) == 2);              // Rd
    REQUIRE(((outputs[0] >> 8) & 0xff) == 0);       // Ra
    REQUIRE(((outputs[0] >> 20) & 0xff) == 255);    // stream RZ
    REQUIRE(((outputs[0] >> 39) & 3) == 1);         // emit
    REQUIRE(Shader::Maxwell::Decode(outputs[1]) == Opcode::OUT_imm);
    REQUIRE((outputs[1] & 0xff) == 3);
    REQUIRE(((outputs[1] >> 8) & 0xff) == 2);
    REQUIRE(((outputs[1] >> 39) & 3) == 2);         // cut
}

TEST_CASE("Native special registers include invocation info and variable rate", "[native-shader]") {
    // S2R R0 = SR_INVOCATION_INFO (Donkey Kong Bananza geometry programs).
    const std::array<Native, 2> info{{{{0x00007919, 0, 0x00001d00, 0x001e2200}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(info);
    INFO("offset=" << lowered.error_offset << " error=" << lowered.error);
    REQUIRE(lowered);
    const auto s2r = std::ranges::find_if(lowered.instructions, [](u64 word) {
        return Shader::Maxwell::Decode(word) == Shader::Maxwell::Opcode::S2R;
    });
    REQUIRE(s2r != lowered.instructions.end());
    REQUIRE(((*s2r >> 20) & 0xff) == 29);
    // SR_VARIABLE_RATE (132) reads as a 1x1 fragment.
    const std::array<Native, 2> rate{{{{0x00057919, 0, 0x00008400, 0}}, VertexTransform.back()}};
    REQUIRE(Shader::Ampere::LowerToMaxwell(rate));
    // An unknown special register stays rejected.
    const std::array<Native, 2> unknown{{{{0x00007919, 0, 0x00002800, 0}}, VertexTransform.back()}};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(unknown));
}

TEST_CASE("Native wide and high multiply-add retain carries and aliased inputs", "[native-shader]") {
    const bool wide = GENERATE(false, true);
    const bool signed_product = GENERATE(false, true);
    const u32 destination = GENERATE(0U, 2U, 4U, 8U);
    const u32 output = GENERATE(0U, 6U, 7U);
    const std::array<Native, 2> input{{
        {{(destination << 16) | (wide ? 0x7225U : 0x7227U), 2, 0x07800004U | (output << 17) | (signed_product ? 0x200U : 0U), 0}},
        VertexTransform.back(),
    }};
    if (signed_product && output != 7) {
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
        return;
    }
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const std::array<u32, 8> values{{0, 1, 0xffffU, 0x10000U, 0x7fffffffU, 0x80000000U, 0xfffffffeU, 0xffffffffU}};
    for (u32 a : values) for (u32 b : values) for (u32 c : values) {
        ScalarNativeMachine machine;
        machine.regs[0] = a;
        machine.regs[2] = b;
        machine.regs[4] = c;
        machine.regs[5] = b;
        machine.predicates = {true, false, true, false, true, false, true};
        auto predicates = machine.predicates;
        const u64 product = signed_product ? static_cast<u64>(s64{static_cast<s32>(a)} * static_cast<s32>(b)) : u64{a} * b;
        const u64 addend = (u64{b} << 32) | c;
        const u64 sum = product + addend;
        const u64 expected = wide ? sum : sum >> 32;
        const bool carry = sum < product;
        if (output != 7) predicates[output] = carry;
        machine.Execute(block);
        REQUIRE(machine.regs[destination] == static_cast<u32>(expected));
        if (wide) REQUIRE(machine.regs[destination + 1] == static_cast<u32>(expected >> 32));
        REQUIRE(machine.predicates == predicates);
    }
}


TEST_CASE("Native subtraction carry chains retain the full unsigned 64-bit difference", "[native-shader]") {
    const u32 destination = GENERATE(0U, 2U, 4U);
    const u32 extended = (0x07ffe0ffU & ~((15U << 23) | (15U << 13))) | (1U << 10) | (15U << 13);
    const std::array<Native, 3> input{{
        {{(destination << 16) | 0x7210U, 0x80000002, 0x07f1e0ff, 0}},
        {{(1U << 24) | ((destination + 1) << 16) | 0x7210U, 0x80000003, extended, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const std::array<u64, 8> values{{0, 1, 0xffffffffULL, 0x100000000ULL,
        0x7fffffffffffffffULL, 0x8000000000000000ULL, 0xffffffffffffffffULL, 0x1234567887654321ULL}};
    for (u64 a : values) for (u64 b : values) {
        ScalarNativeMachine machine;
        machine.regs[0] = static_cast<u32>(a); machine.regs[1] = static_cast<u32>(a >> 32);
        machine.regs[2] = static_cast<u32>(b); machine.regs[3] = static_cast<u32>(b >> 32);
        machine.predicates = {true, false, true, false, true, false, true};
        auto predicates = machine.predicates;
        predicates[0] = static_cast<u32>(a) >= static_cast<u32>(b);
        machine.Execute(block);
        REQUIRE((u64{machine.regs[destination + 1]} << 32 | machine.regs[destination]) == a - b);
        REQUIRE(machine.predicates == predicates);
    }
}


TEST_CASE("Native low carry and zero-product high add preserve 64-bit sums", "[native-shader]") {
    const u32 destination = GENERATE(0U, 2U, 4U, 255U);
    const bool immediate = GENERATE(false, true);
    const bool high_overlap = GENERATE(false, true);
    const u32 high_destination = high_overlap ? 1U : 6U;
    const std::array<u32, 5> values{{0, 1, 0x7fffffffU, 0x80000000U, 0xffffffffU}};
    for (u32 b : values) {
        const std::array<Native, 3> input{{
            {{(destination << 16) | (immediate ? 0x7810U : 0x7210U), immediate ? b : 2U, 0x07f3e0ff, 0}},
            {{0xff007224U | (high_destination << 16), 255, 0x008e0601, 0}},
            VertexTransform.back(),
        }};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 a : values) for (u32 high : values) {
            const u64 sum = u64{a} + b;
            ScalarNativeMachine machine;
            machine.regs[0] = a;
            machine.regs[1] = high;
            machine.regs[2] = b;
            machine.predicates = {true, false, true, false, true, false, true};
            auto expected = machine.predicates;
            expected[1] = (sum >> 32) != 0;
            machine.Execute(block);
            if (destination != 255) REQUIRE(machine.regs[destination] == static_cast<u32>(sum));
            REQUIRE(machine.regs[high_destination] == static_cast<u32>(u64{high} + (sum >> 32)));
            REQUIRE(machine.predicates == expected);
        }
    }
}


TEST_CASE("Native zero-product carry additions retain predicate polarity", "[native-shader]") {
    const u32 carry_predicate = GENERATE(0U, 1U, 6U, 7U);
    const bool negate = GENERATE(false, true);
    const bool complement = GENERATE(false, true);
    const std::array<Native, 2> input{{
        {{0xff067224, 255, 0x000e0601U | (complement ? 0x800U : 0U) | ((carry_predicate | (negate ? 8U : 0U)) << 23), 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 value : {0U, 1U, 0xffffffffU}) for (bool carry : {false, true}) {
        ScalarNativeMachine machine;
        machine.regs[1] = value;
        machine.predicates.fill(carry);
        const auto predicates = machine.predicates;
        machine.Execute(block);
        const bool active = (carry_predicate == 7 ? true : carry) != negate;
        REQUIRE(machine.regs[6] == (complement ? ~value : value) + static_cast<u32>(active));
        REQUIRE(machine.regs[1] == value);
        REQUIRE(machine.predicates == predicates);
    }
}


TEST_CASE("Native unit-multiplier extended addition preserves aliases and carry polarity", "[native-shader]") {
    const bool complement = GENERATE(false, true);
    const u32 destination = GENERATE(0U, 2U, 6U);
    const u32 carry_predicate = GENERATE(0U, 6U, 7U, 15U);
    const std::array<Native, 2> input{{
        {{(destination << 16) | 0x7824U, 1, 0x000e0602U | (complement ? 0x800U : 0U) | (carry_predicate << 23), 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 a : {0U, 1U, 0x80000000U, 0xffffffffU})
        for (u32 b : {0U, 1U, 0x80000000U, 0xffffffffU}) for (bool active : {false, true}) {
            ScalarNativeMachine machine;
            machine.regs[0] = a; machine.regs[2] = b;
            machine.predicates.fill(active);
            const auto predicates = machine.predicates;
            const bool carry = ((carry_predicate & 7) == 7 ? true : active) != bool(carry_predicate & 8);
            machine.Execute(block);
            REQUIRE(machine.regs[destination] == a + (complement ? ~b : b) + static_cast<u32>(carry));
            REQUIRE(machine.predicates == predicates);
        }
}


TEST_CASE("Native ordered extended comparisons preserve low-word decisions and predicates", "[native-shader]") {
    const u32 comparison = GENERATE(1U, 3U, 4U, 6U);
    const u32 output = GENERATE(0U, 6U);
    const bool alias = GENERATE(false, true);
    const bool negate_low = GENERATE(false, true);
    const u32 low_input = alias ? output : 3U;
    const std::array<Native, 2> input{{
        {{0x0100720c, 2, 0x03f00100U | (comparison << 12) | (output << 17) |
            ((low_input | (negate_low ? 8U : 0U)) << 4), 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const auto compare = [&](u64 a, u64 b) {
        if (comparison == 1) return a < b;
        if (comparison == 3) return a <= b;
        if (comparison == 4) return a > b;
        return a >= b;
    };
    const std::array<u64, 8> values{{0, 1, 0xffffffffULL, 0x100000000ULL,
        0x100000001ULL, 0x7fffffff00000000ULL, 0x8000000000000000ULL, ~u64{0}}};
    for (u64 a : values) for (u64 b : values) {
        ScalarNativeMachine machine;
        machine.regs[1] = static_cast<u32>(a >> 32);
        machine.regs[2] = static_cast<u32>(b >> 32);
        machine.predicates = {true, false, true, false, true, false, true};
        machine.predicates[low_input] = compare(static_cast<u32>(a), static_cast<u32>(b)) != negate_low;
        auto expected = machine.predicates;
        expected[output] = compare(a, b);
        machine.Execute(block);
        REQUIRE(machine.predicates == expected);
        REQUIRE(machine.regs[1] == static_cast<u32>(a >> 32));
        REQUIRE(machine.regs[2] == static_cast<u32>(b >> 32));
    }
}


TEST_CASE("Native ordered extended comparisons retain execution guards", "[native-shader]") {
    const u32 execution = GENERATE(0U, 7U, 8U);
    const std::array<Native, 2> input{{
        {{(1U << 24) | (execution << 12) | 0x20cU, 2, 0x03f01100U, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.instructions.size() > 2);
    for (size_t i = 0; i + 1 < lowered.instructions.size(); ++i) {
        const auto predicate = Shader::Maxwell::Instruction{lowered.instructions[i]}.Pred();
        REQUIRE(predicate.index == (execution & 7));
        REQUIRE(predicate.negated == ((execution & 8) != 0));
    }
    // 0x400 (combine) and 0x800000 (accumulator) are supported forms since S9 family 1; combine = 3 is still refused.
    for (u32 field : {0x200U, 0xc00U}) {
        auto invalid = input;
        invalid[0].words[2] ^= field;
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
    }
}


TEST_CASE("Branch-edge facts preserve loop predicate definitions", "[native-shader]") {
    const bool initial = GENERATE(false, true);
    const bool reset = GENERATE(false, true);
    const bool describe_branch = GENERATE(false, true);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block entry{pool}, header{pool}, body{pool}, tail{pool};
    entry.AddBranch(&header);
    header.AddBranch(&body);
    header.AddBranch(&tail);
    body.AddBranch(&tail);
    tail.AddBranch(&header);
    const auto flag = header.PrependNewInst(header.begin(), IR::Opcode::Phi);
    const auto next = tail.PrependNewInst(tail.begin(), IR::Opcode::Phi);
    flag->SetFlags(IR::Type::U1);
    next->SetFlags(IR::Type::U1);
    flag->AddPhiOperand(&entry, IR::Value{initial});
    flag->AddPhiOperand(&tail, IR::Value{&*next});
    next->AddPhiOperand(&header, IR::Value{&*flag});
    next->AddPhiOperand(&body, IR::Value{reset});
    const auto numeric = header.PrependNewInst(header.end(), IR::Opcode::Phi);
    numeric->SetFlags(IR::Type::U32);
    numeric->AddPhiOperand(&entry, IR::Value{17U});
    numeric->AddPhiOperand(&tail, IR::Value{23U});
    IR::IREmitter ir{header};
    const auto condition = ir.ConditionRef(ir.LogicalOr(IR::U1{IR::Value{&*flag}}, ir.GetPred(IR::Pred::P0)));
    IR::Program program;
    program.blocks = {&entry, &header, &body, &tail};
    if (describe_branch) {
        IR::AbstractSyntaxNode node;
        node.type = IR::AbstractSyntaxNode::Type::If;
        node.data.if_node = {condition, &body, &tail};
        program.syntax_list.push_back(node);
    }
    const auto folded = Shader::Optimization::ConditionalPhi::Fold(program);
    bool after_phi{};
    for (const auto& inst : header.Instructions()) {
        if (inst.GetOpcode() != IR::Opcode::Phi) after_phi = true;
        else REQUIRE_FALSE(after_phi);
    }
    REQUIRE(numeric->GetOpcode() == IR::Opcode::Phi);
    const auto first = IR::Value{&*flag}.Resolve();
    const auto second = IR::Value{&*next}.Resolve();
    if (!describe_branch && initial == reset) {
        REQUIRE(first.IsImmediate());
        REQUIRE(second.IsImmediate());
        REQUIRE(first.U1() == initial);
        REQUIRE(second.U1() == initial);
        REQUIRE(folded == 2);
    } else if (describe_branch && !reset) {
        REQUIRE(second.IsImmediate());
        REQUIRE_FALSE(second.U1());
        if (!initial) {
            REQUIRE(first.IsImmediate());
            REQUIRE_FALSE(first.U1());
            REQUIRE(folded == 2);
        } else {
            REQUIRE_FALSE(first.IsImmediate());
            REQUIRE(folded == 1);
        }
    } else {
        REQUIRE_FALSE(first.IsImmediate());
        REQUIRE_FALSE(second.IsImmediate());
        REQUIRE(folded == 0);
    }
}


TEST_CASE("Boolean edge implications do not assume ambiguous operands", "[native-shader]") {
    const bool conjunction = GENERATE(false, true);
    const bool taken = GENERATE(false, true);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool}, yes{pool}, no{pool};
    block.AddBranch(&yes);
    block.AddBranch(&no);
    IR::IREmitter ir{block};
    const auto p = ir.GetPred(IR::Pred::P0), q = ir.GetPred(IR::Pred::P1);
    const auto condition = ir.ConditionRef(conjunction ? ir.LogicalAnd(p, ir.LogicalNot(q)) : ir.LogicalOr(p, ir.LogicalNot(q)));
    const Shader::Optimization::ConditionalPhi::Branch branch{condition, &yes, &no};
    const auto facts = Shader::Optimization::ConditionalPhi::EdgeFacts(branch, taken ? &yes : &no);
    if (conjunction == taken) {
        REQUIRE(facts.at(p.InstRecursive()) == taken);
        REQUIRE(facts.at(q.InstRecursive()) == !taken);
    } else {
        REQUIRE_FALSE(facts.contains(p.InstRecursive()));
        REQUIRE_FALSE(facts.contains(q.InstRecursive()));
    }
}


TEST_CASE("Unanchored boolean Phi cycles do not become constants", "[native-shader]") {
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    block.AddBranch(&block);
    const auto phi = block.PrependNewInst(block.begin(), IR::Opcode::Phi);
    phi->SetFlags(IR::Type::U1);
    phi->AddPhiOperand(&block, IR::Value{&*phi});
    IR::Program program;
    program.blocks = {&block};
    REQUIRE(Shader::Optimization::ConditionalPhi::Fold(program) == 0);
    REQUIRE_FALSE(IR::Value{&*phi}.Resolve().IsImmediate());
}


TEST_CASE("Texture Phi specialization requires an infeasible incoming edge", "[native-shader][buffer-texture-forms]") {
    const u32 mode = GENERATE(0U, 1U, 2U, 3U, 4U, 5U, 6U);
    // 1: the handle field lies one record past the stride (S13.2 form A): the specialization must keep the biased index.
    const u32 records = GENERATE(0U, 1U);
    class RootEnvironment final : public EmptyEnvironment {
    public:
        u32 ReadCbufValue(u32 bank, u32 offset) override {
            REQUIRE(bank == 0);
            if (offset == 0x518) return 40960;
            REQUIRE(offset == 0x51c);
            return 0;
        }
    } env;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block entry{pool}, root{pool}, clobber{pool}, merge{pool}, sample{pool}, exit{pool};
    entry.AddBranch(&root);
    if (mode == 4) entry.AddBranch(&sample);
    root.AddBranch(&clobber);
    root.AddBranch(&merge);
    clobber.AddBranch(&merge);
    merge.AddBranch(&sample);
    merge.AddBranch(&exit);
    sample.AddBranch(&exit);
    if (mode == 3) exit.AddBranch(&clobber);
    IR::IREmitter ir{root};
    const auto index = ir.GetReg(IR::Reg::R1);
    const auto pointer = ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x510U));
    const auto relative = ir.IAdd(ir.IMul(index, ir.Imm32(160U)), ir.Imm32(152U + 160U * records));
    const auto offset = ir.ISub(ir.IAdd(pointer, relative), ir.BitwiseAnd(pointer, ir.Imm32(0xfffffff0U)));
    const auto load = root.PrependNewInst(root.end(), IR::Opcode::LoadStorage64, {ir.Imm32(0U), offset});
    const IR::U32 handle{ir.CompositeExtract(IR::Value{&*load}, 0)};
    const auto selector = ir.GetReg(IR::Reg::R2);
    const auto first_condition = ir.ConditionRef(ir.IEqual(selector, ir.Imm32(1U)));
    IR::IREmitter bad_ir{clobber};
    const IR::U32 invalid = mode == 5 ? bad_ir.Imm32(0U) : bad_ir.BitCast<IR::U32>(IR::F32{bad_ir.FPAdd(bad_ir.Imm32(0.1f), bad_ir.Imm32(0.2f))});
    const auto phi = merge.PrependNewInst(merge.begin(), IR::Opcode::Phi);
    phi->SetFlags(IR::Type::U32);
    phi->AddPhiOperand(&root, handle);
    phi->AddPhiOperand(&clobber, invalid);
    IR::IREmitter merge_ir{merge};
    IR::U32 second_selector = mode == 2 ? merge_ir.GetReg(IR::Reg::R3) : selector;
    if (mode == 6) {
        const auto selected = merge.PrependNewInst(merge.begin(), IR::Opcode::Phi);
        selected->SetFlags(IR::Type::U32);
        selected->AddPhiOperand(&root, selector);
        selected->AddPhiOperand(&clobber, selector);
        second_selector = IR::U32{IR::Value{&*selected}};
    }
    const auto second_condition = merge_ir.ConditionRef(merge_ir.IEqual(second_selector, merge_ir.Imm32(mode == 1 ? 1U : 2U)));
    IR::IREmitter sample_ir{sample};
    IR::TextureInstInfo flags{};
    flags.type.Assign(Shader::TextureType::Color2D);
    (void)sample_ir.ImageSampleExplicitLod(IR::U32{IR::Value{&*phi}},
        sample_ir.CompositeConstruct(sample_ir.Imm32(0.0f), sample_ir.Imm32(1.0f)), sample_ir.Imm32(0.0f), {}, flags);
    IR::Program program;
    program.stage = Shader::Stage::Fragment;
    program.blocks = {&entry, &root, &clobber, &merge, &sample, &exit};
    program.post_order_blocks = {&exit, &sample, &merge, &clobber, &root, &entry};
    program.info.storage_buffers_descriptors.push_back({0, 0x510, 1, false});
    IR::AbstractSyntaxNode first, second;
    first.type = second.type = IR::AbstractSyntaxNode::Type::If;
    first.data.if_node = {first_condition, &clobber, &merge};
    second.data.if_node = {second_condition, &sample, &exit};
    program.syntax_list = {first, second};
    Shader::HostTranslateInfo host;
    host.ApplyDescriptorLimitPolicy();
    host.support_buffer_texture_handles = true;
    if (mode == 0 || mode == 5 || mode == 6) {
        REQUIRE_NOTHROW(Shader::Optimization::TexturePass(env, program, host));
        REQUIRE(program.info.texture_descriptors.size() == 1);
        for (const auto& inst : sample.Instructions()) if (inst.GetOpcode() == IR::Opcode::ImageSampleExplicitLod) {
            if (records == 0) {
                REQUIRE(TableIndex(inst, program.info) == index.Resolve());
                continue;
            }
            const auto* sum = TableIndex(inst, program.info).TryInstRecursive();
            REQUIRE(sum);
            REQUIRE(sum->GetOpcode() == IR::Opcode::IAdd32);
            REQUIRE(sum->Arg(0).Resolve() == index.Resolve());
            REQUIRE(Shader::Optimization::BufferTexture::Constant(sum->Arg(1)) == records);
        }
    } else {
        REQUIRE_THROWS_AS(Shader::Optimization::TexturePass(env, program, host), Shader::NotImplementedException);
    }
}


namespace {
// S15.21 and S15.25 (B3): the shape of the Ocarina's shadow programs. A handle H from a table reaches the sample through a
// Phi whose other arm, on the edge clobber -> merge, is not a handle; the second branch depends on another register (R3),
// so the reachability proof cannot exclude that edge. `arm` builds the other arm in the clobber block.
enum class UnprovenArm {
    FPAdd, FPAddOne, FPMul, FPFma, DepthSample, ColorSample, LoadStorage, CbufWord, Constant, IntegerBehindCasts,
    Undefined, OtherTable, FPNeg, FPMax,
};
struct UnprovenArmProgram {
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block entry{pool}, root{pool}, clobber{pool}, merge{pool}, sample{pool}, exit{pool};
    IR::Program program;
    IR::Inst* phi{};
    explicit UnprovenArmProgram(UnprovenArm arm) {
        entry.AddBranch(&root);
        root.AddBranch(&clobber);
        root.AddBranch(&merge);
        clobber.AddBranch(&merge);
        merge.AddBranch(&sample);
        merge.AddBranch(&exit);
        sample.AddBranch(&exit);
        IR::IREmitter ir{root};
        const auto load_at = [&](IR::IREmitter& at, IR::Block& block, u32 root_offset) {
            const auto index = at.GetReg(IR::Reg::R1);
            const auto pointer = at.GetCbuf(at.Imm32(0U), at.Imm32(root_offset));
            const auto relative = at.IAdd(at.IMul(index, at.Imm32(160U)), at.Imm32(152U));
            const auto offset = at.ISub(at.IAdd(pointer, relative), at.BitwiseAnd(pointer, at.Imm32(0xfffffff0U)));
            const auto load = block.PrependNewInst(block.end(), IR::Opcode::LoadStorage64, {at.Imm32(0U), offset});
            return IR::U32{at.CompositeExtract(IR::Value{&*load}, 0)};
        };
        const IR::U32 handle = load_at(ir, root, 0x510U);
        const auto first_condition = ir.ConditionRef(ir.IEqual(ir.GetReg(IR::Reg::R2), ir.Imm32(1U)));
        IR::IREmitter bad{clobber};
        const auto as_handle = [&](IR::F32 value) { return bad.BitCast<IR::U32>(value); };
        const auto x = bad.BitCast<IR::F32>(bad.GetReg(IR::Reg::R4));
        IR::U32 invalid;
        switch (arm) {
        case UnprovenArm::FPAdd: invalid = as_handle(bad.FPAdd(x, bad.Imm32(0.25f))); break;
        // Bits 0x3f800000: TIC 0, TSC 1016, a valid handle by its packing (S15-B2).
        case UnprovenArm::FPAddOne: invalid = as_handle(bad.FPAdd(bad.Imm32(1.0f), bad.Imm32(0.0f))); break;
        case UnprovenArm::FPMul: invalid = as_handle(bad.FPMul(x, bad.Imm32(0.5f))); break;
        case UnprovenArm::FPFma: invalid = as_handle(bad.FPFma(x, bad.Imm32(0.5f), bad.Imm32(1.0f))); break;
        case UnprovenArm::DepthSample: {
            const auto sampled = clobber.PrependNewInst(clobber.end(), IR::Opcode::BindlessImageSampleDrefImplicitLod,
                {handle, bad.CompositeConstruct(x, x), x, IR::Value{}, IR::Value{}});
            sampled->SetFlags(IR::TextureInstInfo{});
            invalid = as_handle(IR::F32{IR::Value{&*sampled}});
            break;
        }
        case UnprovenArm::ColorSample: {
            const auto sampled = clobber.PrependNewInst(clobber.end(), IR::Opcode::BindlessImageSampleImplicitLod,
                {handle, bad.CompositeConstruct(x, x), IR::Value{}, IR::Value{}});
            sampled->SetFlags(IR::TextureInstInfo{});
            invalid = as_handle(IR::F32{bad.CompositeExtract(IR::Value{&*sampled}, 0)});
            break;
        }
        case UnprovenArm::LoadStorage: {
            const auto load = clobber.PrependNewInst(clobber.end(), IR::Opcode::LoadStorage32,
                {bad.Imm32(0U), bad.GetReg(IR::Reg::R5)});
            invalid = IR::U32{IR::Value{&*load}};
            break;
        }
        case UnprovenArm::CbufWord: invalid = bad.GetCbuf(bad.Imm32(2U), bad.Imm32(16U)); break;
        case UnprovenArm::Constant: invalid = bad.Imm32(0x1234U); break;
        case UnprovenArm::IntegerBehindCasts: {
            const auto load = clobber.PrependNewInst(clobber.end(), IR::Opcode::LoadStorage32,
                {bad.Imm32(0U), bad.GetReg(IR::Reg::R5)});
            invalid = bad.BitCast<IR::U32>(bad.BitCast<IR::F32>(IR::U32{IR::Value{&*load}}));
            break;
        }
        case UnprovenArm::Undefined: invalid = IR::U32{IR::Value{&*clobber.PrependNewInst(clobber.end(), IR::Opcode::UndefU32, {})}}; break;
        case UnprovenArm::OtherTable: invalid = load_at(bad, clobber, 0x520U); break;
        case UnprovenArm::FPNeg: invalid = as_handle(bad.FPNeg(x)); break;
        case UnprovenArm::FPMax: invalid = as_handle(bad.FPMax(x, bad.Imm32(0.5f), {})); break;
        }
        phi = &*merge.PrependNewInst(merge.begin(), IR::Opcode::Phi);
        phi->SetFlags(IR::Type::U32);
        phi->AddPhiOperand(&root, handle);
        phi->AddPhiOperand(&clobber, invalid);
        IR::IREmitter merge_ir{merge};
        const auto second_condition = merge_ir.ConditionRef(merge_ir.IEqual(merge_ir.GetReg(IR::Reg::R3), merge_ir.Imm32(2U)));
        IR::IREmitter sample_ir{sample};
        IR::TextureInstInfo flags{};
        flags.type.Assign(Shader::TextureType::Color2D);
        (void)sample_ir.ImageSampleExplicitLod(IR::U32{IR::Value{phi}},
            sample_ir.CompositeConstruct(sample_ir.Imm32(0.0f), sample_ir.Imm32(1.0f)), sample_ir.Imm32(0.0f), {}, flags);
        program.stage = Shader::Stage::Fragment;
        program.blocks = {&entry, &root, &clobber, &merge, &sample, &exit};
        program.post_order_blocks = {&exit, &sample, &merge, &clobber, &root, &entry};
        program.info.storage_buffers_descriptors.push_back({0, 0x510, 1, false});
        program.info.storage_buffers_descriptors.push_back({0, 0x520, 1, false});
        IR::AbstractSyntaxNode first, second;
        first.type = second.type = IR::AbstractSyntaxNode::Type::If;
        first.data.if_node = {first_condition, &clobber, &merge};
        second.data.if_node = {second_condition, &sample, &exit};
        program.syntax_list = {first, second};
    }
    std::optional<Shader::Optimization::BufferTextureAddress> Find(bool accept, u32* accepted = nullptr) {
        Shader::Optimization::BufferTexture::Tracker tracker{program, accept};
        auto result = tracker.FindForUse(IR::Value{phi}, &sample);
        if (accepted) *accepted = tracker.Forms().float_arms_accepted;
        return result;
    }
};
} // namespace

TEST_CASE("Texture handle Phi with an unproven arithmetic or depth-sample arm resolves only under the policy",
          "[native-shader][buffer-texture-forms]") {
    // T1, T1c, T1d (S15.21, S15.25). The refusal without the policy is what shows the proof fails on this edge.
    for (const auto arm : {UnprovenArm::FPAdd, UnprovenArm::FPAddOne, UnprovenArm::FPMul, UnprovenArm::FPFma,
                           UnprovenArm::DepthSample}) {
        INFO("arm=" << static_cast<int>(arm));
        UnprovenArmProgram refused{arm};
        u32 accepted = 99;
        REQUIRE_FALSE(refused.Find(false, &accepted));
        REQUIRE(accepted == 0);
        UnprovenArmProgram resolved{arm};
        const auto source = resolved.Find(true, &accepted);
        REQUIRE(source);
        // The handle of the table arm (root 0x510). For FPAddOne the arm's bits 0x3f800000 are a valid handle (TIC 0,
        // TSC 1016) the console would sample if the edge ran; resolving to H is the chosen, declared behaviour (T1c).
        REQUIRE(source->cbuf_offset == 0x510);
        REQUIRE(accepted == 1);
    }
}

TEST_CASE("Texture handle Phi keeps refusing every other unproven arm under the policy", "[native-shader][buffer-texture-forms]") {
    // T2 (S15.21, S15.25): integers, loads, words, constants, Undefined, another table, a colour sample, and F32 outside
    // the list.
    for (const auto arm : {UnprovenArm::LoadStorage, UnprovenArm::CbufWord, UnprovenArm::Constant,
                           UnprovenArm::IntegerBehindCasts, UnprovenArm::Undefined, UnprovenArm::OtherTable,
                           UnprovenArm::ColorSample, UnprovenArm::FPNeg, UnprovenArm::FPMax}) {
        INFO("arm=" << static_cast<int>(arm));
        UnprovenArmProgram program{arm};
        u32 accepted = 99;
        REQUIRE_FALSE(program.Find(true, &accepted));
        REQUIRE(accepted == 0);
    }
}

TEST_CASE("Texture pass takes the unproven-arm choice from the host", "[native-shader][buffer-texture-forms]") {
    // The policy reaches the Tracker through HostTranslateInfo; without it the pass refuses as before.
    class RootEnvironment final : public EmptyEnvironment {
    public:
        u32 ReadCbufValue(u32 bank, u32 offset) override {
            REQUIRE(bank == 0);
            if (offset == 0x518) return 40960;
            REQUIRE(offset == 0x51c);
            return 0;
        }
    };
    for (const bool accept : {false, true}) {
        INFO("accept=" << accept);
        RootEnvironment env;
        UnprovenArmProgram program{UnprovenArm::FPFma};
        Shader::HostTranslateInfo host;
        host.ApplyDescriptorLimitPolicy();
        host.support_buffer_texture_handles = true;
        host.accept_float_handle_arm = accept;
        if (accept) {
            REQUIRE_NOTHROW(Shader::Optimization::TexturePass(env, program.program, host));
            REQUIRE(program.program.info.texture_descriptors.size() == 1);
        } else {
            REQUIRE_THROWS_AS(Shader::Optimization::TexturePass(env, program.program, host), Shader::NotImplementedException);
        }
    }
}


TEST_CASE("A repeated buffer handle keeps its original index through Phi", "[native-shader]") {
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block root{pool}, left{pool}, right{pool}, merge{pool}, sample{pool}, exit{pool};
    root.AddBranch(&left);
    root.AddBranch(&right);
    left.AddBranch(&merge);
    right.AddBranch(&merge);
    merge.AddBranch(&sample);
    merge.AddBranch(&exit);
    sample.AddBranch(&exit);
    IR::IREmitter ir{root};
    const auto index = ir.GetReg(IR::Reg::R1);
    const auto pointer = ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x510U));
    const auto relative = ir.IAdd(ir.IMul(index, ir.Imm32(160U)), ir.Imm32(152U));
    const auto offset = ir.ISub(ir.IAdd(pointer, relative), ir.BitwiseAnd(pointer, ir.Imm32(0xfffffff0U)));
    const auto load = root.PrependNewInst(root.end(), IR::Opcode::LoadStorage64, {ir.Imm32(0U), offset});
    const IR::U32 low{ir.CompositeExtract(IR::Value{&*load}, 0)};
    const auto first_condition = ir.ConditionRef(ir.GetPred(IR::Pred::P0));
    const auto phi = merge.PrependNewInst(merge.begin(), IR::Opcode::Phi);
    phi->SetFlags(IR::Type::U32);
    phi->AddPhiOperand(&left, low);
    phi->AddPhiOperand(&right, low);
    IR::IREmitter merge_ir{merge};
    const auto second_condition = merge_ir.ConditionRef(merge_ir.INotEqual(IR::U32{IR::Value{&*phi}}, merge_ir.Imm32(0U)));
    IR::Program program;
    program.blocks = {&root, &left, &right, &merge, &sample, &exit};
    program.info.storage_buffers_descriptors.push_back({0, 0x510, 1, false});
    IR::AbstractSyntaxNode first, second;
    first.type = second.type = IR::AbstractSyntaxNode::Type::If;
    first.data.if_node = {first_condition, &left, &right};
    second.data.if_node = {second_condition, &sample, &exit};
    program.syntax_list = {first, second};
    Shader::Optimization::BufferTexture::Tracker tracker{program};
    const auto source = tracker.FindForUse(IR::Value{&*phi}, &sample);
    REQUIRE(source);
    REQUIRE(source->index.Resolve() == index.Resolve());
}


// Inventory S13 (docs/native-shader-gaps.md S13.1, S13.2): the three forms of a buffer-backed handle that the Tracker did
// not resolve in the Ocarina scene. Each case builds the IR by hand; the negatives are the shapes each rule must keep refusing.
namespace {
struct HandleBuilder {
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    IR::Program program;
    HandleBuilder() { program.info.storage_buffers_descriptors.push_back({0, 0x510, 1, false}); }
    IR::U32 Pointer() { return ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x510U)); }
    // The load of a handle at `relative` bytes from the root pointer, as the translator writes it.
    IR::Value Load(IR::Value relative, IR::Opcode opcode = IR::Opcode::LoadStorage64) {
        const auto pointer = Pointer();
        const auto offset = ir.ISub(ir.IAdd(pointer, IR::U32{relative}), ir.BitwiseAnd(pointer, ir.Imm32(0xfffffff0U)));
        const auto load = block.PrependNewInst(block.end(), opcode, {ir.Imm32(0U), offset});
        return IR::Value{&*load};
    }
    // The compiler's index: only constant buffer words, so the same in every lane.
    IR::U32 UniformIndex() {
        const auto word = ir.GetCbuf(ir.Imm32(4U), ir.Imm32(136U));
        return ir.IAdd(ir.BitwiseAnd(word, ir.Imm32(0xfffffU)), ir.GetCbuf(ir.Imm32(5U), ir.Imm32(748U)));
    }
    IR::U1 UniformCondition() {
        const auto word = ir.GetCbuf(ir.Imm32(4U), ir.Imm32(136U));
        return ir.INotEqual(ir.BitwiseAnd(word, ir.Imm32(0xc0000000U)), ir.Imm32(0x80000000U));
    }
    IR::U32 FirstLane(bool predicate_ballot = false, bool other_negated = false) {
        const auto ballot = ir.SubgroupBallot(predicate_ballot ? ir.GetPred(IR::Pred::P0) : ir.Imm1(true));
        const auto negated = other_negated ? ir.SubgroupBallot(ir.Imm1(true)) : ballot;
        return ir.FindUMsb(ir.BitwiseAnd(ballot, IR::U32{ir.INeg(negated)}));
    }
    IR::U32 Broadcast(IR::U32 value, IR::U32 lane, u32 clamp = 31U, u32 segmentation = 0U) {
        return ir.ShuffleIndex(value, lane, ir.Imm32(clamp), ir.Imm32(segmentation));
    }
    IR::U32 Wrapped(IR::U32 broadcast, IR::U1 condition) {
        return IR::U32{ir.Select(condition, broadcast, ir.Imm32(0x4d2U))};
    }
    Shader::Optimization::BufferTexture::Tracker MakeTracker() {
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        return Shader::Optimization::BufferTexture::Tracker{program};
    }
    size_t Count(IR::Opcode opcode) {
        size_t n = 0;
        for (const auto& inst : block.Instructions()) n += inst.GetOpcode() == opcode;
        return n;
    }
};
} // namespace

TEST_CASE("A handle field past the record reads the same field of a later record", "[native-shader][buffer-texture-forms]") {
    namespace BT = Shader::Optimization::BufferTexture;
    constexpr u32 stride = 96;
    const u32 field = GENERATE(0U, 96U, 100U, 192U + 8U, 94U, 98U, 97U, 96U * 0x10000U, 96U * 0xffffU);
    // 0: the usual shape, nothing to add. 96/100/200: the next records (A). 94 and 98 and 97: a field that does not fit the
    // record or is not word aligned; they stay refused, as they were.
    // 96 * 0x10000 is 65536 records past: past the limit of 0xffff records that the bias accepts.
    const bool expected = field == 0 || field == 96 || field == 100 || field == 200 || field == 96U * 0xffffU;
    HandleBuilder h;
    const IR::U32 index = h.ir.GetReg(IR::Reg::R1);
    const IR::U32 handle{h.ir.CompositeExtract(
        h.Load(h.ir.IAdd(h.ir.IMul(index, h.ir.Imm32(stride)), h.ir.Imm32(field)), IR::Opcode::LoadStorage128), 0)};
    const auto tracked = BT::Track(handle, h.program.info);
    REQUIRE(tracked.has_value() == expected);
    if (!expected) return;
    REQUIRE(tracked->stride == stride);
    REQUIRE(tracked->offset == field % stride);
    REQUIRE(tracked->index_bias == field / stride);
    REQUIRE(tracked->base_index.Resolve() == index.Resolve());
    REQUIRE(((tracked->forms & Shader::Optimization::FormNextRecord) != 0) == (field >= stride));
    auto tracker = h.MakeTracker();
    const size_t adds_before = h.Count(IR::Opcode::IAdd32);
    const auto source = tracker.Find(handle);
    REQUIRE(source);
    REQUIRE(source->base_index.Resolve() == index.Resolve());
    if (field < stride) {
        REQUIRE(source->index.Resolve() == index.Resolve());
        REQUIRE(h.Count(IR::Opcode::IAdd32) == adds_before);
        REQUIRE(tracker.Forms().next_record == 0);
    } else {
        // The consumer reads one index: base + records, emitted once in front of the handle.
        const auto* sum = source->index.Resolve().TryInstRecursive();
        REQUIRE(sum);
        REQUIRE(sum->GetOpcode() == IR::Opcode::IAdd32);
        REQUIRE(sum->Arg(0).Resolve() == index.Resolve());
        REQUIRE(BT::Constant(sum->Arg(1)) == field / stride);
        REQUIRE(h.Count(IR::Opcode::IAdd32) == adds_before + 1);
        (void)tracker.Find(handle); // a second use of the same handle does not emit again
        REQUIRE(h.Count(IR::Opcode::IAdd32) == adds_before + 1);
        REQUIRE(tracker.Forms().next_record == 2);
    }
}

TEST_CASE("A shifted record index is a product with a power of two", "[native-shader][buffer-texture-forms]") {
    namespace BT = Shader::Optimization::BufferTexture;
    const u32 shift = GENERATE(1U, 2U, 5U, 16U, 17U);
    HandleBuilder h;
    const IR::U32 index = h.ir.GetReg(IR::Reg::R1);
    const IR::U32 handle{h.ir.CompositeExtract(
        h.Load(h.ir.IAdd(h.ir.ShiftLeftLogical(index, h.ir.Imm32(shift)), h.ir.Imm32(0U))), 0)};
    const auto tracked = BT::Track(handle, h.program.info);
    // 1 would be a stride of 2 (not word aligned) and 17 is out of the supported range: both stay refused.
    REQUIRE(tracked.has_value() == (shift >= 2 && shift <= 16));
    if (!tracked) return;
    REQUIRE(tracked->stride == (1U << shift));
    REQUIRE(tracked->index.Resolve() == index.Resolve());
    REQUIRE((tracked->forms & Shader::Optimization::FormShiftProduct) != 0);
}

TEST_CASE("A first-lane broadcast of a uniform handle is the handle", "[native-shader][buffer-texture-forms]") {
    namespace BT = Shader::Optimization::BufferTexture;
    // 0: the shape of the Ocarina scene. 1: the index is a register (not uniform). 2: VoteAny of a predicate, not of true.
    // 3: the lane is not the first active one. 4: the clamp is not a whole warp. 5: the address reads memory.
    // 6: the segmentation mask is not zero. 7: the ballot is of a predicate, not of true. 8: the negated ballot is another one.
    const u32 mode = GENERATE(0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U);
    const bool address_select = GENERATE(false, true);
    INFO("mode " << mode << " address_select " << address_select);
    HandleBuilder h;
    IR::U32 index = mode == 1 ? IR::U32{h.ir.GetReg(IR::Reg::R1)} : h.UniformIndex();
    IR::Value relative = h.ir.IAdd(h.ir.ShiftLeftLogical(index, h.ir.Imm32(5U)), h.ir.Imm32(16U));
    if (mode == 5) {
        const auto first = h.Load(h.ir.IMul(h.ir.Imm32(1U), h.ir.Imm32(32U)), IR::Opcode::LoadStorage32);
        index = IR::U32{first};
        relative = h.ir.IAdd(h.ir.ShiftLeftLogical(index, h.ir.Imm32(5U)), h.ir.Imm32(16U));
    }
    if (address_select) relative = h.ir.Select(h.UniformCondition(), h.ir.Imm32(16U), relative);
    const IR::U32 loaded{h.ir.CompositeExtract(h.Load(relative), 0)};
    const IR::U32 lane = mode == 3 ? h.ir.Imm32(0U) : h.FirstLane(mode == 7, mode == 8);
    const IR::U32 broadcast = h.Broadcast(loaded, lane, mode == 4 ? 15U : 31U, mode == 6 ? 1U : 0U);
    const IR::U1 vote = h.ir.VoteAny(mode == 2 ? IR::U1{h.ir.GetPred(IR::Pred::P0)} : h.ir.Imm1(true));
    const IR::U32 handle = h.Wrapped(broadcast, vote);
    auto tracker = h.MakeTracker();
    const auto source = tracker.Find(handle);
    REQUIRE(source.has_value() == (mode == 0));
    if (mode != 0) {
        REQUIRE(tracker.Forms().uniform_wrapper == 0);
        // Only the broadcast whose index is not provably uniform counts as a refusal for lack of the proof.
        REQUIRE(tracker.Forms().refused_non_uniform == ((mode == 1 || mode == 5) ? 1U : 0U));
        return;
    }
    REQUIRE(source->stride == 32);
    REQUIRE(source->offset == 16);
    REQUIRE((source->forms & Shader::Optimization::FormUniformWrapper) != 0);
    REQUIRE((source->forms & Shader::Optimization::FormShiftProduct) != 0);
    REQUIRE(((source->forms & Shader::Optimization::FormAddressSelect) != 0) == address_select);
    REQUIRE(tracker.Forms().uniform_wrapper == 1);
    REQUIRE(tracker.Forms().shift_product == 1);
    REQUIRE(tracker.Forms().refused_non_uniform == 0);
    if (!address_select) {
        REQUIRE(source->index.Resolve() == index.Resolve());
    }
}

TEST_CASE("A select of two handles keeps the forms of both sides and the bias of each", "[native-shader][buffer-texture-forms]") {
    namespace BT = Shader::Optimization::BufferTexture;
    // 0: same array and field, the second side written with a shift. 1: the second side is a record later.
    const bool other_record = GENERATE(false, true);
    HandleBuilder h;
    const IR::U32 first_index = h.ir.GetReg(IR::Reg::R1), second_index = h.ir.GetReg(IR::Reg::R2);
    const IR::U32 first{h.ir.CompositeExtract(h.Load(h.ir.IAdd(h.ir.IMul(first_index, h.ir.Imm32(32U)), h.ir.Imm32(16U))), 0)};
    const IR::U32 second{h.ir.CompositeExtract(
        h.Load(h.ir.IAdd(h.ir.ShiftLeftLogical(second_index, h.ir.Imm32(5U)), h.ir.Imm32(other_record ? 48U : 16U))), 0)};
    const IR::U32 handle{h.ir.Select(h.ir.GetPred(IR::Pred::P0), first, second)};
    auto tracker = h.MakeTracker();
    const auto source = tracker.Find(handle);
    // Different biases are different records: the two sides are not one array position and the handle stays refused.
    REQUIRE(source.has_value() == !other_record);
    if (other_record) return;
    REQUIRE((source->forms & Shader::Optimization::FormShiftProduct) != 0);
    REQUIRE(tracker.Forms().shift_product == 1);
    const auto* chosen = source->index.Resolve().TryInstRecursive();
    REQUIRE(chosen);
    REQUIRE(chosen->GetOpcode() == IR::Opcode::SelectU32);
    REQUIRE(chosen->Arg(1).Resolve() == first_index.Resolve());
    REQUIRE(chosen->Arg(2).Resolve() == second_index.Resolve());
}

TEST_CASE("A select of two handles under a vote of a uniform condition has a uniform record index",
          "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    namespace BT = Shader::Optimization::BufferTexture;
    // S15.70, the Ocarina's fragment program 30fc73a642a0053b: the handle is Select(VoteAny(true), a, b), a and b read from
    // the same table with indices made of constant buffer words. The select of two handles of one array makes the record
    // index Select(VoteAny(true), index_a, index_b), which is index_a in every running lane: one record per draw, not the
    // 180,225-element table. 0: VoteAny(true). 1: VoteAll of a uniform condition. 2: VoteAny of a predicate (per lane):
    // not uniform, the use stays a table.
    const u32 mode = GENERATE(0U, 1U, 2U);
    INFO("mode " << mode);
    HandleBuilder h;
    const IR::U32 first_index = h.UniformIndex();
    const IR::U32 second_index = h.ir.IAdd(h.ir.BitwiseAnd(h.ir.GetCbuf(h.ir.Imm32(4U), h.ir.Imm32(132U)), h.ir.Imm32(0xfffffU)),
                                           h.ir.GetCbuf(h.ir.Imm32(5U), h.ir.Imm32(748U)));
    const auto handle_at = [&](IR::U32 index) {
        return IR::U32{h.ir.CompositeExtract(h.Load(h.ir.IAdd(h.ir.ShiftLeftLogical(index, h.ir.Imm32(5U)), h.ir.Imm32(16U))), 0)};
    };
    const IR::U32 first = handle_at(first_index), second = handle_at(second_index);
    const IR::U1 vote = mode == 0 ? h.ir.VoteAny(h.ir.Imm1(true))
                      : mode == 1 ? h.ir.VoteAll(h.UniformCondition())
                                  : h.ir.VoteAny(h.ir.GetPred(IR::Pred::P0));
    const IR::U32 handle{h.ir.Select(vote, first, second)};
    auto tracker = h.MakeTracker();
    const auto source = tracker.Find(handle);
    REQUIRE(source.has_value());
    REQUIRE(source->stride == 32);
    REQUIRE(source->offset == 16);
    u32 budget = 4096;
    const bool uniform = BT::UniformExpression(source->index, budget);
    REQUIRE(uniform == (mode != 2));
    if (!uniform) return;
    std::vector<u32> code;
    u32 nodes = 0;
    REQUIRE(BT::BuildIndexProgram(source->index, code, nodes));
    // Words of the draw: 136 holds a material in its low 20 bits under the tag 0x40000000 (the condition holds), 132
    // another one, 748 the base. The program gives the first index for VoteAny(true) and for VoteAll of the true condition.
    const auto words = [](u32 bank, u32 offset) -> u32 {
        if (bank == 4 && offset == 136) return 0x40000000U | 0x123U;
        if (bank == 4 && offset == 132) return 0x40000000U | 0x456U;
        if (bank == 5 && offset == 748) return 1000U;
        FAIL("unexpected constant buffer word " << bank << ":" << offset);
        return 0;
    };
    REQUIRE(Shader::EvaluateIndexProgram(code, words) == std::optional<u32>{0x123U + 1000U});
}

TEST_CASE("A Phi of two handles keeps the forms of every input", "[native-shader][buffer-texture-forms]") {
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block root{pool}, left{pool}, right{pool}, merge{pool}, sample{pool}, exit{pool};
    root.AddBranch(&left);
    root.AddBranch(&right);
    left.AddBranch(&merge);
    right.AddBranch(&merge);
    merge.AddBranch(&sample);
    merge.AddBranch(&exit);
    sample.AddBranch(&exit);
    IR::IREmitter ir{root};
    const auto index = ir.GetReg(IR::Reg::R1);
    const auto pointer = ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x510U));
    const auto load_handle = [&](IR::Value relative) {
        const auto offset = ir.ISub(ir.IAdd(pointer, IR::U32{relative}), ir.BitwiseAnd(pointer, ir.Imm32(0xfffffff0U)));
        const auto load = root.PrependNewInst(root.end(), IR::Opcode::LoadStorage64, {ir.Imm32(0U), offset});
        return IR::U32{ir.CompositeExtract(IR::Value{&*load}, 0)};
    };
    // The first input is the plain product, the second one the same record written with a shift.
    const auto first = load_handle(ir.IAdd(ir.IMul(index, ir.Imm32(32U)), ir.Imm32(16U)));
    const auto second = load_handle(ir.IAdd(ir.ShiftLeftLogical(index, ir.Imm32(5U)), ir.Imm32(16U)));
    const auto first_condition = ir.ConditionRef(ir.GetPred(IR::Pred::P0));
    const auto phi = merge.PrependNewInst(merge.begin(), IR::Opcode::Phi);
    phi->SetFlags(IR::Type::U32);
    phi->AddPhiOperand(&left, first);
    phi->AddPhiOperand(&right, second);
    IR::IREmitter merge_ir{merge};
    const auto second_condition = merge_ir.ConditionRef(merge_ir.INotEqual(IR::U32{IR::Value{&*phi}}, merge_ir.Imm32(0U)));
    IR::Program program;
    program.blocks = {&root, &left, &right, &merge, &sample, &exit};
    program.info.storage_buffers_descriptors.push_back({0, 0x510, 1, false});
    IR::AbstractSyntaxNode first_node, second_node;
    first_node.type = second_node.type = IR::AbstractSyntaxNode::Type::If;
    first_node.data.if_node = {first_condition, &left, &right};
    second_node.data.if_node = {second_condition, &sample, &exit};
    program.syntax_list = {first_node, second_node};
    Shader::Optimization::BufferTexture::Tracker tracker{program};
    const auto source = tracker.FindForUse(IR::Value{&*phi}, &sample);
    REQUIRE(source);
    REQUIRE(source->index.Resolve() == index.Resolve());
    REQUIRE((source->forms & Shader::Optimization::FormShiftProduct) != 0);
    REQUIRE(tracker.Forms().shift_product == 1);
}

TEST_CASE("The record bias of a Phi of handles never lands among the Phi of its block", "[native-shader][buffer-texture-forms]") {
    // S13-B1. Field 48 at stride 32 is field 16 of the next record, so the index the consumer reads is index + 1. The
    // handle is a Phi still used by a comparison after the pass, and the block has another live Phi in front of it.
    // 0: both inputs read the same record index. 1: different indices, so the tracker adds a Phi of indices as well.
    const bool different_index = GENERATE(false, true);
    class RootEnvironment final : public EmptyEnvironment {
    public:
        u32 ReadCbufValue(u32 bank, u32 offset) override {
            REQUIRE(bank == 0);
            if (offset == 0x518) return 320; // ten records of 32 bytes
            REQUIRE(offset == 0x51c);
            return 0;
        }
    } env;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block root{pool}, left{pool}, right{pool}, merge{pool}, exit{pool};
    root.AddBranch(&left);
    root.AddBranch(&right);
    left.AddBranch(&merge);
    right.AddBranch(&merge);
    merge.AddBranch(&exit);
    IR::IREmitter ir{root};
    const auto first_index = ir.GetReg(IR::Reg::R1);
    const auto second_index = different_index ? ir.GetReg(IR::Reg::R2) : first_index;
    const auto other_value = ir.GetReg(IR::Reg::R3);
    const auto pointer = ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x510U));
    const auto load_handle = [&](IR::U32 index) {
        const auto relative = ir.IAdd(ir.IMul(index, ir.Imm32(32U)), ir.Imm32(48U));
        const auto offset = ir.ISub(ir.IAdd(pointer, relative), ir.BitwiseAnd(pointer, ir.Imm32(0xfffffff0U)));
        const auto load = root.PrependNewInst(root.end(), IR::Opcode::LoadStorage64, {ir.Imm32(0U), offset});
        return IR::U32{ir.CompositeExtract(IR::Value{&*load}, 0)};
    };
    const auto first = load_handle(first_index);
    const auto second = load_handle(second_index);
    const auto branch = ir.ConditionRef(ir.GetPred(IR::Pred::P0));
    const auto handle_phi = merge.PrependNewInst(merge.begin(), IR::Opcode::Phi);
    handle_phi->SetFlags(IR::Type::U32);
    handle_phi->AddPhiOperand(&left, first);
    handle_phi->AddPhiOperand(&right, second);
    const auto other_phi = merge.PrependNewInst(merge.begin(), IR::Opcode::Phi);
    other_phi->SetFlags(IR::Type::U32);
    other_phi->AddPhiOperand(&left, other_value);
    other_phi->AddPhiOperand(&right, ir.Imm32(7U));
    IR::IREmitter merge_ir{merge};
    IR::TextureInstInfo flags{};
    flags.type.Assign(Shader::TextureType::Color2D);
    merge_ir.Reference(merge_ir.ImageSampleExplicitLod(IR::U32{IR::Value{&*handle_phi}},
        merge_ir.CompositeConstruct(merge_ir.Imm32(0.0f), merge_ir.Imm32(1.0f)), merge_ir.Imm32(0.0f), {}, flags));
    (void)merge_ir.ConditionRef(merge_ir.INotEqual(IR::U32{IR::Value{&*handle_phi}}, merge_ir.Imm32(0U)));
    merge_ir.Reference(IR::Value{&*other_phi});
    IR::Program program;
    program.stage = Shader::Stage::Fragment;
    program.blocks = {&root, &left, &right, &merge, &exit};
    program.post_order_blocks = {&exit, &merge, &right, &left, &root};
    program.info.storage_buffers_descriptors.push_back({0, 0x510, 1, false});
    IR::AbstractSyntaxNode node;
    node.type = IR::AbstractSyntaxNode::Type::If;
    node.data.if_node = {branch, &left, &right};
    program.syntax_list = {node};
    Shader::HostTranslateInfo host;
    host.ApplyDescriptorLimitPolicy();
    host.support_buffer_texture_handles = true;
    REQUIRE_NOTHROW(Shader::Optimization::TexturePass(env, program, host));
    Shader::Optimization::DeadCodeEliminationPass(program);
    // Both Phi of the merge block are still live, so a sum among them would stay.
    REQUIRE(handle_phi->HasUses());
    REQUIRE(other_phi->HasUses());
    for (const IR::Block* block : program.blocks) {
        bool past_phi = false;
        for (const IR::Inst& inst : block->Instructions()) {
            if (!IR::IsPhi(inst)) past_phi = true;
            else REQUIRE_FALSE(past_phi);
        }
    }
    REQUIRE_NOTHROW(Shader::Optimization::VerificationPass(program));
    u32 samples{};
    for (const IR::Inst& inst : merge.Instructions()) {
        if (inst.GetOpcode() != IR::Opcode::ImageSampleExplicitLod) continue;
        ++samples;
        const auto* sum = TableIndex(inst, program.info).TryInstRecursive();
        REQUIRE(sum);
        REQUIRE(sum->GetOpcode() == IR::Opcode::IAdd32);
        REQUIRE(Shader::Optimization::BufferTexture::Constant(sum->Arg(1)) == 1U);
        const auto* record = sum->Arg(0).Resolve().TryInstRecursive();
        if (!different_index) {
            REQUIRE(sum->Arg(0).Resolve() == first_index.Resolve());
            continue;
        }
        // The Phi of indices the tracker made (its own position is not this case's subject).
        REQUIRE(record);
        REQUIRE(IR::IsPhi(*record));
        REQUIRE(record->Arg(0).Resolve() == first_index.Resolve());
        REQUIRE(record->Arg(1).Resolve() == second_index.Resolve());
    }
    REQUIRE(samples == 1);
    REQUIRE(program.info.texture_descriptors.size() == 1);
    REQUIRE(program.info.texture_descriptors.front().buffer_source.offset == 16);
}

TEST_CASE("Either half of the uniform wrapper alone is counted and keeps its own proof", "[native-shader][buffer-texture-forms]") {
    // 0: the first-lane broadcast alone, which needs the uniformity proof. 1: Select(VoteAny(true), x, _) alone, exact
    // whatever the index is.
    const bool vote_only = GENERATE(false, true);
    const bool uniform = GENERATE(false, true);
    HandleBuilder h;
    const IR::U32 index = uniform ? h.UniformIndex() : IR::U32{h.ir.GetReg(IR::Reg::R1)};
    const IR::U32 loaded{h.ir.CompositeExtract(
        h.Load(h.ir.IAdd(h.ir.ShiftLeftLogical(index, h.ir.Imm32(5U)), h.ir.Imm32(16U))), 0)};
    const IR::U32 handle = vote_only ? h.Wrapped(loaded, h.ir.VoteAny(h.ir.Imm1(true))) : h.Broadcast(loaded, h.FirstLane());
    auto tracker = h.MakeTracker();
    const auto source = tracker.Find(handle);
    const bool expected = vote_only || uniform;
    REQUIRE(source.has_value() == expected);
    REQUIRE(tracker.Forms().refused_non_uniform == ((!vote_only && !uniform) ? 1U : 0U));
    if (!expected) return;
    REQUIRE((source->forms & Shader::Optimization::FormUniformWrapper) != 0);
    REQUIRE(tracker.Forms().uniform_wrapper == 1);
    REQUIRE(source->index.Resolve() == index.Resolve());
}

TEST_CASE("A select between two addresses of one array and field selects the record index", "[native-shader][buffer-texture-forms]") {
    namespace BT = Shader::Optimization::BufferTexture;
    // 0: constant arm first. 1: constant arm second. 2: two products of different strides. 3: other field in the second arm.
    // 4: the constant lands on another field. 5: both arms constant (no stride to read). 6: misaligned constant.
    // 7: both arms are products of the same record, the second one a record later (arms with different biases).
    // 8: the constant arm is a later record (48 = record 1, field 16). 9: the constant arm is past the record limit.
    const u32 mode = GENERATE(0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U);
    INFO("mode " << mode);
    HandleBuilder h;
    const IR::U32 index = h.ir.GetReg(IR::Reg::R1);
    const auto shifted = [&](u32 field) { return h.ir.IAdd(h.ir.ShiftLeftLogical(index, h.ir.Imm32(5U)), h.ir.Imm32(field)); };
    IR::Value first = h.ir.Imm32(16U), second = shifted(16U);
    if (mode == 1) std::swap(first, second);
    if (mode == 2) { first = shifted(16U); second = h.ir.IAdd(h.ir.IMul(index, h.ir.Imm32(48U)), h.ir.Imm32(16U)); }
    if (mode == 3) second = shifted(24U);
    if (mode == 4) first = h.ir.Imm32(20U);
    if (mode == 5) second = h.ir.Imm32(48U);
    if (mode == 6) { first = h.ir.Imm32(18U); second = shifted(18U); } // the same misaligned field on both arms
    if (mode == 7) { first = shifted(16U); second = shifted(32U + 16U); }
    if (mode == 8) first = h.ir.Imm32(48U);
    if (mode == 9) first = h.ir.Imm32(32U * 0x10000U + 16U);
    const IR::U1 condition = h.UniformCondition();
    const IR::U32 handle{h.ir.CompositeExtract(h.Load(h.ir.Select(condition, first, second)), 0)};
    auto tracker = h.MakeTracker();
    const auto source = tracker.Find(handle);
    const bool expected = mode == 0 || mode == 1 || mode == 7 || mode == 8;
    REQUIRE(source.has_value() == expected);
    if (!expected) {
        REQUIRE(tracker.Forms().address_select == 0);
        return;
    }
    REQUIRE(source->stride == 32);
    REQUIRE(source->offset == 16);
    REQUIRE((source->forms & Shader::Optimization::FormAddressSelect) != 0);
    REQUIRE(tracker.Forms().address_select == 1);
    const auto* chosen = source->index.Resolve().TryInstRecursive();
    REQUIRE(chosen);
    REQUIRE(chosen->GetOpcode() == IR::Opcode::SelectU32);
    REQUIRE(chosen->Arg(0).Resolve() == condition.Resolve());
    if (mode == 7) {
        // The second arm names record index + 1: its index is emitted, the first stays the bare index.
        REQUIRE(chosen->Arg(1).Resolve() == index.Resolve());
        const auto* next = chosen->Arg(2).Resolve().TryInstRecursive();
        REQUIRE(next);
        REQUIRE(next->GetOpcode() == IR::Opcode::IAdd32);
    } else {
        // The constant arm is record 0 at this stride and field.
        const auto constant_side = mode == 1 ? 2U : 1U;
        const auto other_side = mode == 1 ? 1U : 2U;
        REQUIRE(BT::Constant(chosen->Arg(constant_side)) == (mode == 8 ? 1U : 0U));
        REQUIRE(chosen->Arg(other_side).Resolve() == index.Resolve());
    }
}

TEST_CASE("The pass samples the next record when the handle field lies past the stride", "[native-shader][buffer-texture-forms]") {
    class RootEnvironment final : public EmptyEnvironment {
    public:
        u32 ReadCbufValue(u32 bank, u32 offset) override {
            REQUIRE(bank == 0);
            if (offset == 0x518) return 960; // ten records of 96 bytes
            REQUIRE(offset == 0x51c);
            return 0;
        }
    } env;
    HandleBuilder h;
    const IR::U32 index = h.ir.GetReg(IR::Reg::R1);
    // Stride 96, field 96 + 8: the field at byte 8 of the next record.
    const IR::U32 handle{h.ir.CompositeExtract(
        h.Load(h.ir.IAdd(h.ir.IMul(index, h.ir.Imm32(96U)), h.ir.Imm32(104U)), IR::Opcode::LoadStorage128), 2)};
    IR::TextureInstInfo flags{};
    flags.type.Assign(Shader::TextureType::Color2D);
    (void)h.ir.ImageSampleExplicitLod(handle, h.ir.CompositeConstruct(h.ir.Imm32(0.0f), h.ir.Imm32(1.0f)),
                                      h.ir.Imm32(0.0f), {}, flags);
    h.program.stage = Shader::Stage::Fragment;
    h.program.blocks.push_back(&h.block);
    h.program.post_order_blocks.push_back(&h.block);
    Shader::HostTranslateInfo host;
    host.ApplyDescriptorLimitPolicy();
    host.support_buffer_texture_handles = true;
    REQUIRE_NOTHROW(Shader::Optimization::TexturePass(env, h.program, host));
    REQUIRE(h.program.info.texture_descriptors.size() == 1);
    const auto& desc = h.program.info.texture_descriptors.front();
    REQUIRE(desc.count == 10);
    REQUIRE(desc.buffer_source.stride == 96);
    // Component 2 of the vector is byte 8 (component * 4), so the field inside the record is 8 + 104 - 96.
    REQUIRE(desc.buffer_source.offset == 16);
    for (const auto& inst : h.block.Instructions()) {
        if (inst.GetOpcode() != IR::Opcode::ImageSampleExplicitLod) continue;
        const auto* sum = TableIndex(inst, h.program.info).TryInstRecursive();
        REQUIRE(sum);
        REQUIRE(sum->GetOpcode() == IR::Opcode::IAdd32);
        REQUIRE(sum->Arg(0).Resolve() == index.Resolve());
        REQUIRE(Shader::Optimization::BufferTexture::Constant(sum->Arg(1)) == 1U);
    }
}

namespace {
// S13.11: one buffer-backed sampling form, run through TexturePass with or without the null descriptor. Returns the
// message of the refusal, or "" with the descriptors in `program`.
enum class S13bForm {
    SampleImplicit, SampleExplicit, DrefImplicit, DrefExplicit, Gather, GatherDref, Fetch, Gradient, QueryHeight,
};
struct S13bRun {
    std::string refusal;
    std::vector<Shader::TextureDescriptor> descriptors;
};
S13bRun RunS13bForms(std::span<const std::tuple<S13bForm, Shader::TextureType, bool>> forms, bool null_descriptor) {
    class RootEnvironment final : public EmptyEnvironment {
    public:
        u32 ReadCbufValue(u32 bank, u32 offset) override {
            REQUIRE(bank == 0);
            if (offset == 0x518) return 960; // ten records of 96 bytes
            REQUIRE(offset == 0x51c);
            return 0;
        }
    } env;
    HandleBuilder h;
    auto& ir = h.ir;
    const IR::U32 index = ir.GetReg(IR::Reg::R1);
    const IR::U32 handle{ir.CompositeExtract(h.Load(ir.IAdd(ir.IMul(index, ir.Imm32(96U)), ir.Imm32(8U))), 0)};
    for (const auto& [form, type, depth] : forms) {
        IR::TextureInstInfo flags{};
        flags.type.Assign(type);
        flags.is_depth.Assign(depth ? 1 : 0);
        const auto f = ir.Imm32(0.5f);
        const IR::Value coords = type == Shader::TextureType::ColorArray2D || type == Shader::TextureType::Color3D ||
                                         type == Shader::TextureType::ColorCube
                                     ? IR::Value{ir.CompositeConstruct(f, f, f)}
                                     : type == Shader::TextureType::ColorArrayCube
                                     ? IR::Value{ir.CompositeConstruct(f, f, f, f)}
                                     : IR::Value{ir.CompositeConstruct(f, f)};
        switch (form) {
        case S13bForm::SampleImplicit: ir.Reference(ir.ImageSampleImplicitLod(handle, coords, {}, {}, {}, flags)); break;
        case S13bForm::SampleExplicit: ir.Reference(ir.ImageSampleExplicitLod(handle, coords, f, {}, flags)); break;
        case S13bForm::DrefImplicit: ir.Reference(ir.ImageSampleDrefImplicitLod(handle, coords, f, {}, {}, {}, flags)); break;
        case S13bForm::DrefExplicit: ir.Reference(ir.ImageSampleDrefExplicitLod(handle, coords, f, f, {}, flags)); break;
        case S13bForm::Gather: ir.Reference(ir.ImageGather(handle, coords, {}, {}, flags)); break;
        case S13bForm::GatherDref: ir.Reference(ir.ImageGatherDref(handle, coords, {}, {}, f, flags)); break;
        case S13bForm::Fetch:
            ir.Reference(ir.ImageFetch(handle, ir.CompositeConstruct(ir.Imm32(0U), ir.Imm32(0U)), {}, ir.Imm32(0U), {}, flags));
            break;
        case S13bForm::Gradient:
            ir.Reference(ir.ImageGradient(handle, coords, ir.CompositeConstruct(f, f, f, f), {}, {}, flags));
            break;
        case S13bForm::QueryHeight:
            ir.SetReg(IR::Reg::R5, IR::U32{ir.CompositeExtract(
                ir.ImageQueryDimension(handle, ir.Imm32(0U), ir.Imm1(true)), 1)});
            break;
        }
    }
    h.program.stage = Shader::Stage::Fragment;
    h.program.blocks.push_back(&h.block);
    h.program.post_order_blocks.push_back(&h.block);
    Shader::HostTranslateInfo host;
    host.ApplyDescriptorLimitPolicy();
    host.support_buffer_texture_handles = true;
    host.support_null_descriptor = null_descriptor;
    S13bRun run;
    try {
        Shader::Optimization::TexturePass(env, h.program, host);
    } catch (const Shader::NotImplementedException& error) {
        run.refusal = error.what();
        REQUIRE(!run.refusal.empty());
        return run;
    }
    run.descriptors.assign(h.program.info.texture_descriptors.begin(), h.program.info.texture_descriptors.end());
    return run;
}
} // Anonymous namespace

TEST_CASE("Buffer-backed array and depth-compare sampling need the null descriptor", "[native-shader][buffer-texture-forms]") {
    using Shader::TextureType;
    const bool null_descriptor = GENERATE(false, true);
    // The pairs S13b adds: each alone samples with the null descriptor and is refused by its own message without it.
    const auto [form, type, depth] = GENERATE(table<S13bForm, TextureType, bool>({
        {S13bForm::SampleImplicit, TextureType::ColorArray2D, false},
        {S13bForm::SampleExplicit, TextureType::ColorArray2D, false},
        {S13bForm::DrefImplicit, TextureType::Color2D, true},
        {S13bForm::DrefExplicit, TextureType::Color2D, true},
    }));
    const std::array forms{std::tuple{form, type, depth}};
    const auto run = RunS13bForms(forms, null_descriptor);
    if (!null_descriptor) {
        REQUIRE(run.refusal.find("needs the null descriptor") != std::string::npos);
        REQUIRE(run.descriptors.empty());
        return;
    }
    REQUIRE(run.refusal.empty());
    REQUIRE(run.descriptors.size() == 1);
    REQUIRE(run.descriptors.front().type == type);
    REQUIRE(run.descriptors.front().is_depth == depth);
    REQUIRE(run.descriptors.front().buffer_source.enabled);
    REQUIRE(run.descriptors.front().count == 10);
}

TEST_CASE("Buffer-backed sampling makes one descriptor per type and depth pair", "[native-shader][buffer-texture-forms]") {
    using Shader::TextureType;
    const std::array forms{
        std::tuple{S13bForm::SampleImplicit, TextureType::Color2D, false},
        std::tuple{S13bForm::SampleImplicit, TextureType::ColorArray2D, false},
        std::tuple{S13bForm::SampleExplicit, TextureType::ColorArray2D, false},
        std::tuple{S13bForm::DrefImplicit, TextureType::Color2D, true},
        std::tuple{S13bForm::DrefExplicit, TextureType::Color2D, true},
    };
    const auto run = RunS13bForms(forms, true);
    REQUIRE(run.refusal.empty());
    REQUIRE(run.descriptors.size() == 3);
    const auto has = [&](TextureType type, bool depth) {
        return std::ranges::count_if(run.descriptors, [&](const auto& desc) {
            return desc.type == type && desc.is_depth == depth && desc.buffer_source.enabled;
        }) == 1;
    };
    REQUIRE(has(TextureType::Color2D, false));
    REQUIRE(has(TextureType::ColorArray2D, false));
    REQUIRE(has(TextureType::Color2D, true));
    // Without the capability the forms before S13b still sample, and the first S13b form refuses the program.
    const std::array before{std::tuple{S13bForm::SampleImplicit, TextureType::Color2D, false},
                            std::tuple{S13bForm::SampleExplicit, TextureType::ColorCube, false}};
    const auto old = RunS13bForms(before, false);
    REQUIRE(old.refusal.empty());
    REQUIRE(old.descriptors.size() == 2);
    REQUIRE(RunS13bForms(forms, false).refusal.find("needs the null descriptor") != std::string::npos);
}

TEST_CASE("Buffer-backed forms off the S13b table stay refused with the null descriptor", "[native-shader][buffer-texture-forms]") {
    using Shader::TextureType;
    const bool null_descriptor = GENERATE(false, true);
    const auto [form, type, depth, message] = GENERATE(table<S13bForm, TextureType, bool, const char*>({
        {S13bForm::DrefImplicit, TextureType::ColorArray2D, true, "operation or type"},
        {S13bForm::DrefExplicit, TextureType::ColorArray2D, true, "operation or type"},
        {S13bForm::DrefImplicit, TextureType::Color2D, false, "operation or type"},
        {S13bForm::SampleImplicit, TextureType::Color2D, true, "operation or type"},
        {S13bForm::SampleImplicit, TextureType::ColorArray2D, true, "operation or type"},
        {S13bForm::SampleImplicit, TextureType::Color3D, false, "operation or type"},
        {S13bForm::SampleImplicit, TextureType::ColorArrayCube, false, "operation or type"},
        {S13bForm::DrefImplicit, TextureType::ColorCube, true, "operation or type"},
        {S13bForm::Gather, TextureType::Color2D, false, "operation or type"},
        {S13bForm::GatherDref, TextureType::Color2D, true, "operation or type"},
        {S13bForm::Fetch, TextureType::Color2D, false, "operation or type"},
        {S13bForm::Gradient, TextureType::Color2D, false, "operation or type"},
        {S13bForm::QueryHeight, TextureType::Color2D, false, "queries beyond width"},
    }));
    const std::array forms{std::tuple{form, type, depth}};
    const auto run = RunS13bForms(forms, null_descriptor);
    INFO("form " << static_cast<int>(form) << " type " << static_cast<int>(type) << " depth " << depth << " refusal: " << run.refusal);
    REQUIRE(run.refusal.find(message) != std::string::npos);
    REQUIRE(run.refusal.find("needs the null descriptor") == std::string::npos);
}

TEST_CASE("The view of a buffer-backed record follows the descriptor's depth and the view's aspect", "[native-shader][buffer-texture-view]") {
    using VideoCommon::BufferTextureView;
    using VideoCommon::ViewAspect;
    // Named cases of S13.11 and S13.15 first, then the whole matrix against the rule written out.
    const auto select = [](bool depth, bool handle, bool integer, ViewAspect aspect, bool compare, bool empty = false,
                           bool bind = false) {
        return VideoCommon::SelectBufferTextureView({depth, empty, handle, integer, aspect, compare, bind});
    };
    // An empty record binds the null view without counting as a refusal.
    REQUIRE(select(false, false, false, ViewAspect::None, false, true) == BufferTextureView::NullEmpty);
    REQUIRE(select(true, true, false, ViewAspect::Depth, true, true) == BufferTextureView::NullEmpty);
    // A cube view in an array descriptor has no ColorArray2D handle.
    REQUIRE(select(false, false, false, ViewAspect::Color, false) == BufferTextureView::NullNoHandle);
    // Depth with comparison support: the view. Without it: null.
    REQUIRE(select(true, true, false, ViewAspect::Depth, true) == BufferTextureView::Use);
    REQUIRE(select(true, true, false, ViewAspect::Depth, false) == BufferTextureView::NullNoDepthCompare);
    // Color in a depth descriptor, and the stencil view of a combined format (S13b-D3), even if the format compares.
    REQUIRE(select(true, true, false, ViewAspect::Color, true) == BufferTextureView::NullNotDepth);
    REQUIRE(select(true, true, false, ViewAspect::Stencil, true) == BufferTextureView::NullNotDepth);
    REQUIRE(select(true, true, false, ViewAspect::DepthStencil, true) == BufferTextureView::NullNotDepth);
    // No aspect (the null view, a buffer view).
    REQUIRE(select(true, true, false, ViewAspect::None, true) == BufferTextureView::NullNotDepth);
    // Color descriptors keep what they had before S13b: any aspect, comparison support irrelevant.
    REQUIRE(select(false, true, false, ViewAspect::Color, false) == BufferTextureView::Use);
    REQUIRE(select(false, true, false, ViewAspect::Depth, false) == BufferTextureView::Use);
    REQUIRE(select(false, true, true, ViewAspect::Color, false) == BufferTextureView::NullInteger);
    // S13.47, policy buffer_table_depth_on_color: with bind, a colour view in a depth descriptor is bound as it is;
    // stencil, combined, aspect-less and integer views stay null, and without bind the colour view does too.
    REQUIRE(select(true, true, false, ViewAspect::Color, false, false, true) == BufferTextureView::UseColorUnderDepth);
    REQUIRE(select(true, true, false, ViewAspect::Stencil, true, false, true) == BufferTextureView::NullNotDepth);
    REQUIRE(select(true, true, false, ViewAspect::DepthStencil, true, false, true) == BufferTextureView::NullNotDepth);
    REQUIRE(select(true, true, false, ViewAspect::None, true, false, true) == BufferTextureView::NullNotDepth);
    REQUIRE(select(true, true, true, ViewAspect::Color, false, false, true) == BufferTextureView::NullInteger);
    REQUIRE(select(true, false, false, ViewAspect::Color, false, false, true) == BufferTextureView::NullNoHandle);
    REQUIRE(select(true, true, false, ViewAspect::Color, false, false, false) == BufferTextureView::NullNotDepth);
    // A colour descriptor is the same in both modes.
    REQUIRE(select(false, true, false, ViewAspect::Color, false, false, true) == BufferTextureView::Use);

    constexpr std::array aspects{ViewAspect::None, ViewAspect::Color, ViewAspect::Depth, ViewAspect::Stencil,
                                 ViewAspect::DepthStencil};
    u32 cases{};
    for (const bool empty : {false, true}) for (const bool depth : {false, true}) for (const bool handle : {false, true})
    for (const bool integer : {false, true}) for (const ViewAspect aspect : aspects) for (const bool compare : {false, true})
    for (const bool bind : {false, true}) {
        const bool use = !empty && handle && !integer && (!depth || (aspect == ViewAspect::Depth && compare));
        const bool colour_under_depth = !empty && handle && !integer && depth && aspect == ViewAspect::Color && bind;
        const auto chosen = select(depth, handle, integer, aspect, compare, empty, bind);
        INFO("empty " << empty << " depth " << depth << " handle " << handle << " integer " << integer << " aspect "
             << static_cast<int>(aspect) << " compare " << compare << " bind " << bind);
        REQUIRE((chosen == BufferTextureView::Use) == use);
        REQUIRE((chosen == BufferTextureView::UseColorUnderDepth) == colour_under_depth);
        REQUIRE((chosen == BufferTextureView::NullEmpty) == empty);
        REQUIRE(std::string_view{VideoCommon::BufferTextureViewName(chosen)} != "unknown");
        ++cases;
    }
    REQUIRE(cases == 320);
}

TEST_CASE("With buffer_table_depth_compare=null a depth descriptor binds no record of a buffer-backed table",
          "[native-shader][buffer-texture-view]") {
    // docs/native-shader-gaps.md S16.37: the policy turns into the null view what a depth descriptor would have bound,
    // and only that; colour descriptors and records null for their own reason are as in the bind mode.
    using VideoCommon::BufferTextureView;
    using VideoCommon::ViewAspect;
    const auto select = [](bool depth, bool handle, bool integer, ViewAspect aspect, bool compare, bool empty,
                           bool bind, bool null) {
        return VideoCommon::SelectBufferTextureView({depth, empty, handle, integer, aspect, compare, bind, null});
    };
    REQUIRE(select(true, true, false, ViewAspect::Depth, true, false, false, false) == BufferTextureView::Use);
    REQUIRE(select(true, true, false, ViewAspect::Depth, true, false, false, true) ==
            BufferTextureView::NullDepthComparePolicy);
    REQUIRE(select(true, true, false, ViewAspect::Color, false, false, true, true) ==
            BufferTextureView::NullDepthComparePolicy);
    REQUIRE(select(true, true, false, ViewAspect::Depth, false, false, false, true) ==
            BufferTextureView::NullNoDepthCompare);
    REQUIRE(select(true, true, false, ViewAspect::Depth, true, true, false, true) == BufferTextureView::NullEmpty);
    REQUIRE(select(false, true, false, ViewAspect::Depth, true, false, false, true) == BufferTextureView::Use);
    REQUIRE(std::string_view{VideoCommon::BufferTextureViewName(BufferTextureView::NullDepthComparePolicy)} ==
            "depth compare off by policy");
    constexpr std::array aspects{ViewAspect::None, ViewAspect::Color, ViewAspect::Depth, ViewAspect::Stencil,
                                 ViewAspect::DepthStencil};
    u32 cases{};
    for (const bool empty : {false, true}) for (const bool depth : {false, true}) for (const bool handle : {false, true})
    for (const bool integer : {false, true}) for (const ViewAspect aspect : aspects) for (const bool compare : {false, true})
    for (const bool bind : {false, true}) {
        const auto off = select(depth, handle, integer, aspect, compare, empty, bind, false);
        const auto on = select(depth, handle, integer, aspect, compare, empty, bind, true);
        const bool bound = off == BufferTextureView::Use || off == BufferTextureView::UseColorUnderDepth;
        INFO("empty " << empty << " depth " << depth << " handle " << handle << " integer " << integer << " aspect "
             << static_cast<int>(aspect) << " compare " << compare << " bind " << bind);
        REQUIRE(on == (depth && bound ? BufferTextureView::NullDepthComparePolicy : off));
        REQUIRE(off != BufferTextureView::NullDepthComparePolicy);
        ++cases;
    }
    REQUIRE(cases == 320);
}

// S13.47: one warning per distinct combination of (choice, format, descriptor type, depth), up to 32, then one line for
// the limit and silence; a combination said once is not said again.
TEST_CASE("The null views of buffer-backed records warn once per combination, up to a limit", "[native-shader][buffer-texture-view]") {
    using VideoCommon::BufferTextureView;
    using Warnings = VideoCommon::BufferTextureViewWarnings;
    using Action = Warnings::Action;
    Warnings warnings;
    REQUIRE(Warnings::LIMIT == 32);
    // The fields each make a combination of their own.
    CHECK(warnings.Take({BufferTextureView::NullNotDepth, 40, 1, true}) == Action::Log);
    CHECK(warnings.Take({BufferTextureView::NullNotDepth, 40, 1, true}) == Action::Repeat);
    CHECK(warnings.Take({BufferTextureView::NullInteger, 40, 1, true}) == Action::Log);
    CHECK(warnings.Take({BufferTextureView::NullNotDepth, 41, 1, true}) == Action::Log);
    CHECK(warnings.Take({BufferTextureView::NullNotDepth, 40, 2, true}) == Action::Log);
    CHECK(warnings.Take({BufferTextureView::NullNotDepth, 40, 1, false}) == Action::Log);
    // 33 combinations: 32 said, the 33rd says the limit, the next new one is silent, the old ones still repeat.
    // A fixed count (not "until the list is full"), so a rule that stops telling combinations apart fails, not loops.
    for (u32 format = 100; format < 100 + Warnings::LIMIT - 5; ++format) {
        CHECK(warnings.Take({BufferTextureView::NullNoHandle, format, 0, false}) == Action::Log);
    }
    REQUIRE(warnings.seen.size() == Warnings::LIMIT);
    CHECK(warnings.Take({BufferTextureView::NullNoDepthCompare, 7, 0, true}) == Action::LogLimit);
    CHECK(warnings.Take({BufferTextureView::NullNoDepthCompare, 8, 0, true}) == Action::Silent);
    CHECK(warnings.Take({BufferTextureView::NullNotDepth, 40, 1, true}) == Action::Repeat);
    CHECK(warnings.seen.size() == Warnings::LIMIT);
}

// ---- S13c (docs/native-shader-gaps.md S13.28): the program of a record index, in three ways.

namespace {
using IndexWords = std::array<u32, 3>;
// One expression over three constant buffer words, built once with constant buffer reads and once with immediates (for the
// translator's constant folder), and its value in plain C++ (the oracle). `undefined` is nullopt.
struct IndexExpression {
    const char* name;
    std::function<IR::U32(IR::IREmitter&, const std::function<IR::U32(u32)>&)> build;
    std::function<std::optional<u32>(const IndexWords&)> oracle;
    bool folds; ///< The folder evaluates it when every operand is an immediate (shifts and min/max it does not)
    /// The operands for which the folder's own arithmetic is defined: its unsigned bit field shifts by the count, which
    /// is undefined in C++ for a field of 32 bits and for one that starts at bit 32 (the program defines them).
    std::function<bool(const IndexWords&)> folder_defined{[](const IndexWords&) { return true; }};
};
constexpr u32 kIndexBank = 3, kIndexBase = 0x40;

std::vector<IndexExpression> IndexExpressions() {
    using Leaf = const std::function<IR::U32(u32)>&;
    std::vector<IndexExpression> list;
    list.push_back({"mask then add", [](IR::IREmitter& ir, Leaf w) {
        return ir.IAdd(ir.BitwiseAnd(w(0), ir.Imm32(0xfffffU)), w(1));
    }, [](const IndexWords& w) -> std::optional<u32> { return (w[0] & 0xfffffU) + w[1]; }, true});
    list.push_back({"select between a product and a sum", [](IR::IREmitter& ir, Leaf w) {
        return IR::U32{ir.Select(ir.INotEqual(ir.BitwiseAnd(w(0), ir.Imm32(0xc0000000U)), ir.Imm32(0x80000000U)),
                                 ir.IMul(w(1), ir.Imm32(3U)), ir.IAdd(w(2), ir.Imm32(7U)))};
    }, [](const IndexWords& w) -> std::optional<u32> { return (w[0] & 0xc0000000U) != 0x80000000U ? w[1] * 3U : w[2] + 7U; }, true});
    list.push_back({"unsigned bit field", [](IR::IREmitter& ir, Leaf w) {
        return ir.BitFieldExtract(w(0), w(1), w(2), false);
    }, [](const IndexWords& w) -> std::optional<u32> {
        if (u64{w[1]} + u64{w[2]} > 32) return std::nullopt;
        // Written with 64-bit arithmetic so that a field of 32 bits, or one that starts at bit 32, is defined.
        return static_cast<u32>(((u64{w[0]} >> w[1]) & ((u64{1} << w[2]) - 1U)));
    }, true, [](const IndexWords& w) { return w[1] != 32 && w[2] != 32; }});
    list.push_back({"signed bit field", [](IR::IREmitter& ir, Leaf w) {
        return ir.BitFieldExtract(w(0), w(1), w(2), true);
    }, [](const IndexWords& w) -> std::optional<u32> {
        const u64 back = u64{w[1]} + u64{w[2]};
        if (back > 32 || back == 0 || w[2] == 0) return std::nullopt;
        return static_cast<u32>((static_cast<s32>(w[0] << (32 - back))) >> (32 - w[2]));
    }, true});
    list.push_back({"left shift then or", [](IR::IREmitter& ir, Leaf w) {
        return ir.BitwiseOr(ir.ShiftLeftLogical(w(0), w(1)), w(2));
    }, [](const IndexWords& w) -> std::optional<u32> { if (w[1] >= 32) return std::nullopt; return (w[0] << w[1]) | w[2]; }, false});
    list.push_back({"right shift", [](IR::IREmitter& ir, Leaf w) {
        return ir.ShiftRightLogical(w(0), w(1));
    }, [](const IndexWords& w) -> std::optional<u32> { if (w[1] >= 32) return std::nullopt; return w[0] >> w[1]; }, false});
    list.push_back({"arithmetic shift", [](IR::IREmitter& ir, Leaf w) {
        return ir.ShiftRightArithmetic(w(0), w(1));
    }, [](const IndexWords& w) -> std::optional<u32> { if (w[1] >= 32) return std::nullopt; return static_cast<u32>(static_cast<s32>(w[0]) >> w[1]); }, false});
    list.push_back({"signed comparison picks a word", [](IR::IREmitter& ir, Leaf w) {
        return IR::U32{ir.Select(ir.ILessThan(w(0), w(1), true), w(2), ir.Imm32(0U))};
    }, [](const IndexWords& w) -> std::optional<u32> { return static_cast<s32>(w[0]) < static_cast<s32>(w[1]) ? w[2] : 0U; }, true});
    list.push_back({"unsigned minimum and negation", [](IR::IREmitter& ir, Leaf w) {
        return ir.IAdd(ir.UMin(w(0), w(1)), ir.BitwiseNot(ir.INeg(w(2))));
    }, [](const IndexWords& w) -> std::optional<u32> { return (std::min)(w[0], w[1]) + ~(0U - w[2]); }, false});
    list.push_back({"difference by the order of two words", [](IR::IREmitter& ir, Leaf w) {
        return IR::U32{ir.Select(ir.ILessThan(w(0), w(1), false), ir.ISub(w(1), w(0)), ir.ISub(w(0), w(1)))};
    }, [](const IndexWords& w) -> std::optional<u32> { return w[0] < w[1] ? w[1] - w[0] : w[0] - w[1]; }, true});
    list.push_back({"logic over comparisons", [](IR::IREmitter& ir, Leaf w) {
        const auto c = ir.LogicalOr(ir.LogicalNot(ir.ILessThanEqual(w(0), w(1), true)), ir.LogicalXor(ir.IEqual(w(1), w(2)), ir.LogicalAnd(ir.ILessThan(w(2), w(0), false), ir.IGreaterThanEqual(w(0), w(1), true))));
        return IR::U32{ir.Select(c, ir.SMax(w(0), w(1)), ir.UMax(w(1), w(2)))};
    }, [](const IndexWords& w) -> std::optional<u32> {
        const bool c = !(static_cast<s32>(w[0]) <= static_cast<s32>(w[1])) ||
                       ((w[1] == w[2]) != (w[2] < w[0] && static_cast<s32>(w[0]) >= static_cast<s32>(w[1])));
        return c ? static_cast<u32>((std::max)(static_cast<s32>(w[0]), static_cast<s32>(w[1]))) : (std::max)(w[1], w[2]);
    }, true});
    list.push_back({"the second word of a 64-bit constant buffer read", [](IR::IREmitter& ir, Leaf) {
        return IR::U32{ir.CompositeExtract(ir.GetCbuf(ir.Imm32(kIndexBank), ir.Imm32(kIndexBase), 64, false), 1)};
    }, [](const IndexWords& w) -> std::optional<u32> { return w[1]; }, false});
    list.push_back({"a word read at a computed offset", [](IR::IREmitter& ir, Leaf w) {
        return ir.GetCbuf(ir.Imm32(kIndexBank), ir.IAdd(ir.BitwiseAnd(w(0), ir.Imm32(8U)), ir.Imm32(kIndexBase)));
    }, [](const IndexWords& w) -> std::optional<u32> { return w[(w[0] & 8U) / 4U]; }, false});
    // S15.70: the vote of a uniform condition is the condition (the Ocarina's 30fc73a6 selects its record under one).
    list.push_back({"votes of uniform conditions pick a word", [](IR::IREmitter& ir, Leaf w) {
        const IR::U32 inner{ir.Select(ir.VoteAll(ir.IEqual(w(0), w(2))), w(1), w(0))};
        return IR::U32{ir.Select(ir.VoteAny(ir.ILessThan(w(0), w(1), false)), w(2), inner)};
    }, [](const IndexWords& w) -> std::optional<u32> { return w[0] < w[1] ? w[2] : (w[0] == w[2] ? w[1] : w[0]); }, false});
    return list;
}

// The folder's value of the expression with every word an immediate: the value, nothing when it is not folded, and
// `threw` when the folder rejects the operands as undefined.
struct Folded { std::optional<u32> value; bool threw{}; };
Folded FoldIndexExpression(const IndexExpression& expression, const IndexWords& words) {
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    const auto result = expression.build(ir, [&](u32 i) { return ir.Imm32(words[i]); });
    ir.SetReg(IR::Reg::R9, result);
    IR::Program program;
    program.blocks = {&block};
    program.post_order_blocks = {&block};
    EmptyEnvironment env;
    try {
        Shader::Optimization::ConstantPropagationPass(env, program);
    } catch (const Shader::LogicError&) {
        return {{}, true};
    }
    const auto resolved = result.Resolve();
    if (!resolved.IsImmediate()) return {};
    return {resolved.U32(), false};
}
} // namespace

TEST_CASE("An index program gives what the expression gives, three ways", "[native-shader][buffer-texture-index][buffer-texture-forms]") {
    const std::array<u32, 8> edge{0U, 1U, 7U, 31U, 32U, 33U, 0x80000000U, 0xffffffffU};
    u32 compared = 0, undefined = 0, folded = 0;
    for (const auto& expression : IndexExpressions()) {
        // The program, built from the IR over constant buffer reads.
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        const auto value = expression.build(ir, [&](u32 i) { return ir.GetCbuf(ir.Imm32(kIndexBank), ir.Imm32(kIndexBase + 4 * i)); });
        u32 budget = 64;
        INFO(expression.name);
        REQUIRE(Shader::Optimization::BufferTexture::UniformExpression(value, budget));
        std::vector<u32> code;
        u32 nodes = 0;
        REQUIRE(Shader::Optimization::BufferTexture::BuildIndexProgram(value, code, nodes));
        REQUIRE(nodes <= Shader::MAX_INDEX_PROGRAM_NODES);
        for (const u32 a : edge) for (const u32 b : edge) for (const u32 c : {0U, 5U, 31U, 32U, 0xffffU}) {
            const IndexWords words{a, b, c};
            const auto expected = expression.oracle(words);
            const auto actual = Shader::EvaluateIndexProgram(code, [&](u32 bank, u32 offset) -> u32 {
                REQUIRE(bank == kIndexBank);
                REQUIRE(offset >= kIndexBase);
                REQUIRE(offset - kIndexBase < 12);
                return words[(offset - kIndexBase) / 4];
            });
            CHECK(actual == expected);
            ++compared;
            undefined += !expected;
            if (!expression.folds || !expression.folder_defined(words)) continue;
            const auto fold = FoldIndexExpression(expression, words);
            // The folder's own rejection is the undefined case; where it gives a value it is the same value.
            if (fold.threw) {
                CHECK_FALSE(expected.has_value());
            } else if (fold.value) {
                CHECK(fold.value == expected);
                ++folded;
            }
        }
    }
    CHECK(compared > 1000);
    CHECK(undefined > 0);
    CHECK(folded > 500);
}

TEST_CASE("An index program refuses what is not made of constants and constant buffer words", "[native-shader][buffer-texture-index][buffer-texture-forms]") {
    namespace BT = Shader::Optimization::BufferTexture;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    const auto word = [&](u32 i) { return ir.GetCbuf(ir.Imm32(kIndexBank), ir.Imm32(kIndexBase + 4 * i)); };
    const auto build = [](IR::Value value) {
        std::vector<u32> code;
        u32 nodes = 0;
        return BT::BuildIndexProgram(value, code, nodes); // false past MAX_INDEX_PROGRAM_NODES: the builder itself refuses
    };
    REQUIRE(build(ir.IAdd(word(0), word(1))));
    // A register, a load from storage and a lane operation are not per-draw values.
    CHECK_FALSE(build(ir.IAdd(word(0), ir.GetReg(IR::Reg::R1))));
    const auto load = block.PrependNewInst(block.end(), IR::Opcode::LoadStorage32, {ir.Imm32(0U), ir.Imm32(16U)});
    CHECK_FALSE(build(ir.IAdd(word(0), IR::U32{IR::Value{&*load}})));
    CHECK_FALSE(build(ir.ShuffleIndex(word(0), ir.Imm32(0U), ir.Imm32(31U), ir.Imm32(0U))));
    // A constant buffer index that is itself computed.
    CHECK_FALSE(build(ir.GetCbuf(word(2), ir.Imm32(0U))));
    // 64 nodes fit and a chain that needs more is a table (S13.28): a sum of 22 words has 22 reads and 21 adds = 43 nodes,
    // of 33 words 65.
    const auto chain = [&](u32 words) {
        IR::U32 sum = word(0);
        for (u32 i = 1; i < words; ++i) sum = ir.IAdd(sum, ir.GetCbuf(ir.Imm32(kIndexBank), ir.Imm32(kIndexBase + 4 * (i % 3))));
        return sum;
    };
    CHECK(build(chain(22)));
    CHECK(build(chain(32)));  // 32 reads + 31 adds = 63
    CHECK_FALSE(build(chain(33))); // 65
}

// S13.33, S13c-B1: the program names the word the shader's read gives, not the bytes at the offset. The backend reads the
// aligned element (emit_spirv_context_get_set.cpp, GetCbuf), so over the bytes 00 01 ... 1f a 32-bit read at offset 6 is
// 0x07060504, the word at 4.
TEST_CASE("An index program reads the constant buffer word the shader reads", "[native-shader][buffer-texture-index][buffer-texture-forms]") {
    namespace BT = Shader::Optimization::BufferTexture;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    // The memory as the bind reads it: the four bytes at the offset it is given, whatever the offset.
    const auto bytes_at = [](u32 bank, u32 offset) -> u32 {
        const u32 other = bank == 1 ? 0x80U : 0U;
        u32 word = 0;
        for (u32 i = 0; i < 4; ++i) word |= ((offset + i + other) & 0xffU) << (8 * i);
        return word;
    };
    const auto build = [](IR::Value value) -> std::optional<std::vector<u32>> {
        std::vector<u32> code;
        u32 nodes = 0;
        if (!BT::BuildIndexProgram(value, code, nodes)) return std::nullopt;
        return code;
    };
    const auto bank = ir.Imm32(0U);
    // A 32-bit read at an immediate offset: aligned it is that word, unaligned it is not promoted (in the uniform
    // expression it still is: it stays a table).
    for (const u32 offset : {0U, 4U, 8U, 28U}) {
        const auto code = build(ir.GetCbuf(bank, ir.Imm32(offset)));
        REQUIRE(code);
        CHECK(Shader::EvaluateIndexProgram(*code, bytes_at) == bytes_at(0, offset));
    }
    CHECK(Shader::EvaluateIndexProgram(*build(ir.GetCbuf(bank, ir.Imm32(4U))), bytes_at) == 0x07060504U);
    for (const u32 offset : {1U, 2U, 3U, 5U, 6U, 7U, 30U}) {
        INFO("offset " << offset);
        const auto read = ir.GetCbuf(bank, ir.Imm32(offset));
        u32 budget = 64;
        CHECK(BT::UniformExpression(read, budget));
        CHECK_FALSE(build(read));
        CHECK_FALSE(build(ir.IAdd(ir.GetCbuf(bank, ir.Imm32(4U)), read))); // nor an expression that holds it
    }
    // A 32-bit read at a computed offset: the word that holds the offset, as the shader's shift gives.
    for (u32 offset = 0; offset < 28; ++offset) {
        INFO("computed offset " << offset);
        const auto code = build(ir.GetCbuf(bank, ir.IAdd(ir.BitwiseAnd(ir.GetCbuf(ir.Imm32(2U), ir.Imm32(0U)), ir.Imm32(0U)), ir.Imm32(offset))));
        REQUIRE(code);
        CHECK(Shader::EvaluateIndexProgram(*code, bytes_at) == bytes_at(0, offset & ~3U));
        // And the offset read from another constant buffer, as in the report (CB1 holds the offset).
        const auto indirect = build(ir.GetCbuf(bank, ir.GetCbuf(ir.Imm32(1U), ir.Imm32(0U))));
        REQUIRE(indirect);
        CHECK(Shader::EvaluateIndexProgram(*indirect, [&](u32 b, u32 o) -> u32 { return b == 1 ? offset : bytes_at(0, o); }) == bytes_at(0, offset & ~3U));
    }
    CHECK(Shader::EvaluateIndexProgram(*build(ir.GetCbuf(bank, ir.GetCbuf(ir.Imm32(1U), ir.Imm32(0U)))),
                                       [&](u32 b, u32 o) -> u32 { return b == 1 ? 6U : bytes_at(0, o); }) == 0x07060504U);
    // The words of a 64-bit read: only at an immediate offset aligned to its 8 bytes, where every profile of the backend
    // reads the same two words. At 4 the backend with descriptor aliasing reads the element at 0: not promoted.
    const auto half = [&](IR::U32 offset, u32 element) {
        return IR::U32{ir.CompositeExtract(ir.GetCbuf(bank, offset, 64, false), element)};
    };
    for (const u32 offset : {0U, 8U, 16U}) {
        for (const u32 element : {0U, 1U}) {
            const auto code = build(half(ir.Imm32(offset), element));
            REQUIRE(code);
            CHECK(Shader::EvaluateIndexProgram(*code, bytes_at) == bytes_at(0, offset + 4 * element));
        }
    }
    CHECK(Shader::EvaluateIndexProgram(*build(half(ir.Imm32(8U), 1)), bytes_at) == 0x0f0e0d0cU);
    for (const u32 offset : {4U, 12U, 2U, 6U, 9U}) {
        INFO("64-bit read at " << offset);
        for (const u32 element : {0U, 1U}) {
            const auto read = half(ir.Imm32(offset), element);
            u32 budget = 64;
            CHECK(BT::UniformExpression(read, budget));
            CHECK_FALSE(build(read));
        }
    }
    // A 64-bit read at a computed offset is not promoted either, aligned or not.
    const auto computed = ir.IAdd(ir.BitwiseAnd(ir.GetCbuf(ir.Imm32(2U), ir.Imm32(0U)), ir.Imm32(0U)), ir.Imm32(8U));
    CHECK_FALSE(build(half(computed, 0)));
    CHECK_FALSE(build(half(computed, 1)));
}

// S13.33, S13c-B2: the shader's select gives the arm it chooses (OpSelect); an undefined result in the other arm does not
// make the index undefined. Only an undefined final result is nothing.
TEST_CASE("An index program's select gives the chosen arm whatever the other arm is", "[native-shader][buffer-texture-index][buffer-texture-forms]") {
    namespace BT = Shader::Optimization::BufferTexture;
    using Words = std::array<u32, 3>;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    const auto w = [&](u32 i) { return ir.GetCbuf(ir.Imm32(kIndexBank), ir.Imm32(kIndexBase + 4 * i)); };
    u32 other_bank_reads = 0;
    // Called inside the checks below, so it reports by CHECK (an exception there would not be an assertion failure).
    const auto run = [&](IR::Value value, const Words& words) -> std::optional<u32> {
        std::vector<u32> code;
        u32 nodes = 0;
        const bool built = BT::BuildIndexProgram(value, code, nodes);
        CHECK(built);
        if (!built) return std::nullopt;
        bool read_outside = false;
        const auto result = Shader::EvaluateIndexProgram(code, [&](u32 bank, u32 offset) -> u32 {
            if (bank != kIndexBank) {
                ++other_bank_reads;
                return 0x1234U;
            }
            if (offset < kIndexBase || offset - kIndexBase >= 12) {
                read_outside = true;
                return 0U;
            }
            return words[(offset - kIndexBase) / 4];
        });
        CHECK_FALSE(read_outside);
        return result;
    };
    const auto is_zero = [&](u32 i) { return ir.IEqual(w(i), ir.Imm32(0U)); };
    // The case of the report: Select(CB[0] == 0, 7, 1 << CB[1]).
    const IR::U32 second_undefined{ir.Select(is_zero(0), ir.Imm32(7U), ir.ShiftLeftLogical(ir.Imm32(1U), w(1)))};
    CHECK(run(second_undefined, {0U, 32U, 0U}) == 7U);       // the undefined arm is not the chosen one
    CHECK_FALSE(run(second_undefined, {1U, 32U, 0U}));       // it is the chosen one
    CHECK(run(second_undefined, {1U, 3U, 0U}) == 8U);        // and here it is defined
    // The other direction.
    const IR::U32 first_undefined{ir.Select(is_zero(0), ir.ShiftLeftLogical(ir.Imm32(1U), w(1)), ir.Imm32(7U))};
    CHECK(run(first_undefined, {1U, 32U, 0U}) == 7U);
    CHECK_FALSE(run(first_undefined, {0U, 32U, 0U}));
    CHECK(run(first_undefined, {0U, 3U, 0U}) == 8U);
    // Every operation with an undefined result, in the arm that is not chosen and in the one that is.
    const std::vector<std::pair<const char*, IR::U32>> undefined_at_32{
        {"left shift", ir.ShiftLeftLogical(w(2), w(1))},
        {"right shift", ir.ShiftRightLogical(w(2), w(1))},
        {"arithmetic shift", ir.ShiftRightArithmetic(w(2), w(1))},
        {"unsigned bit field", ir.BitFieldExtract(w(2), w(1), w(1), false)},
        {"signed bit field", ir.BitFieldExtract(w(2), w(1), w(1), true)},
        // An undefined value stays undefined through the operations over it.
        {"sum over a shift", ir.IAdd(ir.ShiftLeftLogical(w(2), w(1)), ir.Imm32(1U))},
        {"negation of a shift", ir.INeg(ir.ShiftLeftLogical(w(2), w(1)))},
        {"complement of a shift", ir.BitwiseNot(ir.ShiftLeftLogical(w(2), w(1)))},
        {"bit field of a shift", ir.BitFieldExtract(ir.ShiftLeftLogical(w(2), w(1)), ir.Imm32(0U), ir.Imm32(4U), false)},
        {"signed bit field of a shift", ir.BitFieldExtract(ir.ShiftLeftLogical(w(2), w(1)), ir.Imm32(0U), ir.Imm32(4U), true)},
        {"shift by the low bits of a shift", ir.ShiftRightLogical(ir.Imm32(0x100U), ir.BitwiseAnd(ir.ShiftLeftLogical(w(2), w(1)), ir.Imm32(7U)))},
        {"a select whose condition is undefined", IR::U32{ir.Select(ir.INotEqual(ir.ShiftLeftLogical(w(2), w(1)), ir.Imm32(0U)), ir.Imm32(3U), ir.Imm32(3U))}},
        {"a select that chooses its undefined arm", IR::U32{ir.Select(ir.IEqual(w(1), ir.Imm32(32U)), ir.ShiftLeftLogical(w(2), w(1)), ir.Imm32(9U))}},
    };
    for (const auto& [name, undefined_value] : undefined_at_32) {
        INFO(name);
        CHECK_FALSE(run(undefined_value, {0U, 32U, 0x10U}));
        CHECK(run(undefined_value, {0U, 4U, 0x10U}).has_value());
        CHECK(run(IR::U32{ir.Select(is_zero(0), ir.Imm32(7U), undefined_value)}, {0U, 32U, 0x10U}) == 7U);
        CHECK(run(IR::U32{ir.Select(is_zero(0), undefined_value, ir.Imm32(7U))}, {5U, 32U, 0x10U}) == 7U);
        CHECK_FALSE(run(IR::U32{ir.Select(is_zero(0), ir.Imm32(7U), undefined_value)}, {5U, 32U, 0x10U}));
        CHECK_FALSE(run(IR::U32{ir.Select(is_zero(0), undefined_value, ir.Imm32(7U))}, {0U, 32U, 0x10U}));
        // A value built on the chosen arm is defined too.
        CHECK(run(ir.IAdd(IR::U32{ir.Select(is_zero(0), ir.Imm32(7U), undefined_value)}, ir.Imm32(1U)), {0U, 32U, 0x10U}) == 8U);
    }
    // A select of conditions (SelectU1) follows the same rule.
    const IR::U1 undefined_condition{ir.INotEqual(ir.ShiftLeftLogical(w(2), w(1)), ir.Imm32(0U))};
    const IR::U32 chosen_condition{ir.Select(IR::U1{ir.Select(is_zero(0), ir.Imm1(true), undefined_condition)}, ir.Imm32(11U), ir.Imm32(12U))};
    CHECK(run(chosen_condition, {0U, 32U, 0U}) == 11U);
    CHECK_FALSE(run(chosen_condition, {1U, 32U, 0U}));
    // A constant buffer word at an undefined offset is undefined, and the buffer is not read for it.
    const IR::U32 read_at_undefined = ir.GetCbuf(ir.Imm32(9U), ir.ShiftLeftLogical(ir.Imm32(4U), w(1)));
    other_bank_reads = 0;
    CHECK_FALSE(run(read_at_undefined, {0U, 32U, 0U}));
    CHECK(other_bank_reads == 0);
    CHECK(run(IR::U32{ir.Select(is_zero(0), ir.Imm32(7U), read_at_undefined)}, {0U, 32U, 0U}) == 7U);
    CHECK(other_bank_reads == 0);
    CHECK(run(read_at_undefined, {0U, 1U, 0U}) == 0x1234U);
    CHECK(other_bank_reads == 1);
    // A malformed program is still nothing, whatever its select would choose.
    using Shader::IndexOp;
    const auto op = [](IndexOp o) { return static_cast<u32>(o); };
    const auto zero = [](u32, u32) -> u32 { return 0; };
    const std::vector<u32> shift_by_32{op(IndexOp::Immediate), 1, op(IndexOp::Immediate), 32, op(IndexOp::Shl)};
    CHECK_FALSE(Shader::EvaluateIndexProgram(shift_by_32, zero));
    const auto select_of = [&](u32 condition) {
        std::vector<u32> code{op(IndexOp::Immediate), condition, op(IndexOp::Immediate), 7};
        code.insert(code.end(), shift_by_32.begin(), shift_by_32.end());
        code.push_back(op(IndexOp::Select));
        return code;
    };
    CHECK(Shader::EvaluateIndexProgram(select_of(1), zero) == 7U);
    CHECK_FALSE(Shader::EvaluateIndexProgram(select_of(0), zero));
    CHECK_FALSE(Shader::EvaluateIndexProgram(std::vector<u32>{op(IndexOp::Immediate), 1, op(IndexOp::Immediate), 7, op(IndexOp::Select)}, zero)); // an arm missing
    auto leftover = select_of(1);
    leftover.insert(leftover.begin(), {op(IndexOp::Immediate), 5U});
    CHECK_FALSE(Shader::EvaluateIndexProgram(leftover, zero)); // a value left under a defined result
    auto unknown = select_of(1);
    unknown.push_back(9999U);
    CHECK_FALSE(Shader::EvaluateIndexProgram(unknown, zero));
}

TEST_CASE("An index program that is malformed or leaves no value evaluates to nothing", "[native-shader][buffer-texture-index]") {
    using Shader::IndexOp;
    const auto zero = [](u32, u32) -> u32 { return 0; };
    const auto op = [](IndexOp o) { return static_cast<u32>(o); };
    CHECK_FALSE(Shader::EvaluateIndexProgram(std::vector<u32>{}, zero).has_value());                               // no value
    CHECK_FALSE(Shader::EvaluateIndexProgram(std::vector<u32>{op(IndexOp::Add)}, zero).has_value());               // underflow
    CHECK_FALSE(Shader::EvaluateIndexProgram(std::vector<u32>{op(IndexOp::Immediate), 1, op(IndexOp::Immediate), 2}, zero).has_value()); // two left
    CHECK_FALSE(Shader::EvaluateIndexProgram(std::vector<u32>{op(IndexOp::Immediate)}, zero).has_value());         // missing operand
    CHECK_FALSE(Shader::EvaluateIndexProgram(std::vector<u32>{op(IndexOp::Immediate), 5, 9999U}, zero).has_value()); // unknown operation, with a value on the stack
    std::vector<u32> overflow;
    for (u32 i = 0; i < Shader::MAX_INDEX_PROGRAM_NODES + 1; ++i) {
        overflow.push_back(op(IndexOp::Immediate));
        overflow.push_back(i);
    }
    CHECK_FALSE(Shader::EvaluateIndexProgram(overflow, zero).has_value());                                         // overflow
    CHECK(Shader::EvaluateIndexProgram(std::vector<u32>{op(IndexOp::Immediate), 41, op(IndexOp::Immediate), 1, op(IndexOp::Add)}, zero) == 42U);
    // Smell-D21: a constant buffer read whose operands are missing evaluates to nothing and reads nothing.
    u32 reads = 0;
    const auto counted = [&](u32, u32) -> u32 { ++reads; return 0; };
    CHECK_FALSE(Shader::EvaluateIndexProgram(std::vector<u32>{op(IndexOp::Cbuf), 1}, counted).has_value());
    CHECK_FALSE(Shader::EvaluateIndexProgram(std::vector<u32>{op(IndexOp::Cbuf)}, counted).has_value());
    CHECK_FALSE(Shader::EvaluateIndexProgram(std::vector<u32>{op(IndexOp::Immediate), 8, op(IndexOp::CbufDynamic)}, counted).has_value());
    CHECK(reads == 0);
}

// ---- S13c, the decision in TexturePass (docs/native-shader-gaps.md S13.28).

namespace {
struct OneRecordRun {
    std::string refusal;
    Shader::Info info;
    std::vector<u32> use_descriptors; ///< The descriptor number each sampling instruction was left with, in program order
    /// For each sampling instruction, in program order: the bound of the UMin its descriptor index went through when that
    /// UMin's other operand is the record index the expression gave (S13.43 item 1), nothing otherwise (one element: no
    /// index at all; or an index that is not clamped).
    std::vector<std::optional<u32>> index_clamps;
};
// A fragment program that samples, once for each entry of `indexes`, the record that the expression names: the handle of
// a table with 32-byte records and the field at byte 8, as the Ocarina programs read it. `table_size` is the size word
// of the root; `configure` adjusts the host.
OneRecordRun RunOneRecord(const std::vector<std::function<IR::U32(HandleBuilder&)>>& indexes, u32 table_size,
                          const std::function<void(Shader::HostTranslateInfo&)>& configure = {}) {
    class RootEnvironment final : public EmptyEnvironment {
    public:
        u32 size{};
        u32 ReadCbufValue(u32 bank, u32 offset) override {
            REQUIRE(bank == 0);
            if (offset == 0x518) return size;
            REQUIRE(offset == 0x51c);
            return 0;
        }
    } env;
    env.size = table_size;
    HandleBuilder h;
    std::vector<IR::Value> record_indexes;
    for (const auto& make_index : indexes) {
        const IR::U32 index = make_index(h);
        record_indexes.push_back(IR::Value{index});
        const IR::U32 handle{h.ir.CompositeExtract(
            h.Load(h.ir.IAdd(h.ir.ShiftLeftLogical(index, h.ir.Imm32(5U)), h.ir.Imm32(8U))), 0)};
        IR::TextureInstInfo flags{};
        flags.type.Assign(Shader::TextureType::Color2D);
        h.ir.Reference(h.ir.ImageSampleExplicitLod(handle, h.ir.CompositeConstruct(h.ir.Imm32(0.0f), h.ir.Imm32(1.0f)),
                                                    h.ir.Imm32(0.0f), {}, flags));
    }
    h.program.stage = Shader::Stage::Fragment;
    h.program.blocks.push_back(&h.block);
    h.program.post_order_blocks.push_back(&h.block);
    Shader::HostTranslateInfo host;
    host.ApplyDescriptorLimitPolicy();
    host.support_buffer_texture_handles = true;
    if (configure) configure(host);
    OneRecordRun run;
    try {
        Shader::Optimization::TexturePass(env, h.program, host);
    } catch (const Shader::NotImplementedException& error) {
        run.refusal = error.what();
        REQUIRE_FALSE(run.refusal.empty());
    }
    run.info = h.program.info;
    for (IR::Inst& inst : h.block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::ImageSampleExplicitLod) {
            const size_t use = run.use_descriptors.size();
            run.use_descriptors.push_back(inst.Flags<IR::TextureInstInfo>().descriptor_index);
            std::optional<u32> clamp;
            const IR::Value index = inst.Arg(0).Resolve();
            if (!index.IsImmediate() && !index.IsEmpty()) {
                const IR::Inst* const umin = index.InstRecursive();
                if (umin->GetOpcode() == IR::Opcode::UMin32 && umin->Arg(1).IsImmediate() &&
                    use < record_indexes.size() && umin->Arg(0).Resolve() == record_indexes[use].Resolve()) {
                    clamp = umin->Arg(1).U32();
                }
            }
            run.index_clamps.push_back(clamp);
        }
    }
    return run;
}
IR::U32 UniformRecord(HandleBuilder& h) { return h.UniformIndex(); }
IR::U32 OtherUniformRecord(HandleBuilder& h) {
    return h.ir.IAdd(h.ir.BitwiseAnd(h.ir.GetCbuf(h.ir.Imm32(4U), h.ir.Imm32(140U)), h.ir.Imm32(0xffU)), h.ir.Imm32(3U));
}
IR::U32 VaryingRecord(HandleBuilder& h) { return h.ir.GetReg(IR::Reg::R1); }
void BigHost(Shader::HostTranslateInfo& host) {
    host.max_per_stage_descriptor_sampled_images = host.max_descriptor_set_sampled_images =
        host.max_descriptor_set_samplers = host.max_per_stage_resources = 100000;
}
} // namespace

TEST_CASE("A record index of constants and constant buffer words is one record read for each draw", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    // 180.225 records of 32 bytes: the Ocarina table. The uniform use does not look at the size at all.
    const auto run = RunOneRecord({UniformRecord}, 180225U * 32U);
    REQUIRE(run.refusal.empty());
    REQUIRE(run.info.texture_descriptors.size() == 1);
    const auto& desc = run.info.texture_descriptors.front();
    CHECK(desc.count == 1);
    CHECK(desc.index_program == 0);
    REQUIRE(run.info.index_programs.size() == 1);
    CHECK_FALSE(run.info.index_programs.front().empty());
    CHECK(desc.buffer_source.enabled);
    CHECK(desc.buffer_source.size == 0);
    CHECK(desc.buffer_source.stride == 32);
    CHECK(desc.buffer_source.offset == 8);
    CHECK(desc.cbuf_index == 0);
    CHECK(desc.cbuf_offset == 0x510);
    // One element: the instruction keeps no index at all, so there is nothing to clamp (S13.43 item 1).
    REQUIRE(run.index_clamps.size() == 1);
    CHECK_FALSE(run.index_clamps.front().has_value());
}

TEST_CASE("A record index that changes inside the draw stays a table", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    const auto run = RunOneRecord({VaryingRecord}, 100U * 32U);
    REQUIRE(run.refusal.empty());
    REQUIRE(run.info.texture_descriptors.size() == 1);
    const auto& desc = run.info.texture_descriptors.front();
    CHECK(desc.count == 100);
    CHECK(desc.index_program == ~0U);
    CHECK(desc.buffer_source.size == 100U * 32U);
    CHECK(run.info.index_programs.empty());
    // The record index of the table is clamped to the last element, with no shift (S13.43 item 1).
    REQUIRE(run.index_clamps.size() == 1);
    REQUIRE(run.index_clamps.front().has_value());
    CHECK(*run.index_clamps.front() == 99U);
}

TEST_CASE("One record and a table in one program are two descriptors", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    const auto run = RunOneRecord({UniformRecord, VaryingRecord}, 100U * 32U);
    REQUIRE(run.refusal.empty());
    REQUIRE(run.info.texture_descriptors.size() == 2);
    u32 singles = 0, tables = 0;
    for (const auto& desc : run.info.texture_descriptors) {
        if (desc.index_program != ~0U) { ++singles; CHECK(desc.count == 1); }
        else { ++tables; CHECK(desc.count == 100); }
    }
    CHECK(singles == 1);
    CHECK(tables == 1);
    // In one program, the use of the table is clamped and the use of one record keeps no index (S13.43 item 1).
    REQUIRE(run.index_clamps.size() == 2);
    CHECK_FALSE(run.index_clamps[0].has_value());
    REQUIRE(run.index_clamps[1].has_value());
    CHECK(*run.index_clamps[1] == 99U);
}

TEST_CASE("Uses with the same record index share a descriptor and a program, other indexes do not", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    const auto run = RunOneRecord({UniformRecord, UniformRecord, OtherUniformRecord, UniformRecord}, 100U * 32U);
    REQUIRE(run.refusal.empty());
    CHECK(run.info.index_programs.size() == 2);
    REQUIRE(run.info.texture_descriptors.size() == 2);
    CHECK(run.info.texture_descriptors[0].index_program != run.info.texture_descriptors[1].index_program);
    for (const auto& desc : run.info.texture_descriptors) CHECK(desc.count == 1);
}

TEST_CASE("A table above the cap is refused with the numbers and a record read for each draw is not", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    // 20.000 records: above the cap of 16.384.
    auto run = RunOneRecord({VaryingRecord}, 20000U * 32U, BigHost);
    REQUIRE_FALSE(run.refusal.empty());
    INFO(run.refusal);
    CHECK(run.refusal.find("array bounds or descriptor limits") != std::string::npos);
    CHECK(run.refusal.find("20000 elements") != std::string::npos);
    CHECK(run.refusal.find("stride 32") != std::string::npos);
    CHECK(run.refusal.find("640000 bytes") != std::string::npos);
    CHECK(run.refusal.find("cap of table elements") != std::string::npos);
    CHECK(run.refusal.find("limit 16384") != std::string::npos);
    // Exactly at the cap it is a table; one above it is not.
    run = RunOneRecord({VaryingRecord}, 16384U * 32U, BigHost);
    REQUIRE(run.refusal.empty());
    CHECK(run.info.texture_descriptors.front().count == 16384);
    run = RunOneRecord({VaryingRecord}, 16385U * 32U, BigHost);
    CHECK_FALSE(run.refusal.empty());
    // The cap is the host's: a higher one takes the same table.
    run = RunOneRecord({VaryingRecord}, 20000U * 32U, [](Shader::HostTranslateInfo& host) {
        BigHost(host);
        host.max_buffer_texture_elements = 20000;
    });
    REQUIRE(run.refusal.empty());
    CHECK(run.info.texture_descriptors.front().count == 20000);
    // The same size with a uniform index is one record and passes.
    run = RunOneRecord({UniformRecord}, 20000U * 32U, BigHost);
    REQUIRE(run.refusal.empty());
    CHECK(run.info.texture_descriptors.front().count == 1);
}

TEST_CASE("A table refusal says which condition failed", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    const auto says = [](u32 size, const std::function<void(Shader::HostTranslateInfo&)>& configure, const char* text) {
        const auto run = RunOneRecord({VaryingRecord}, size, configure);
        INFO(run.refusal);
        CHECK(run.refusal.find(text) != std::string::npos);
    };
    says(0U, {}, "the size word is zero");
    // S13.43 item 3: the handle (byte 8 of a 32-byte record) ends at byte 12; a smaller size holds no record.
    says(11U, {}, "no whole record fits");
    says(32U * 2000U, [](Shader::HostTranslateInfo& host) { BigHost(host); host.max_per_stage_descriptor_sampled_images = 1000; }, "per-stage sampled image limit");
    says(32U * 2000U, [](Shader::HostTranslateInfo& host) { BigHost(host); host.max_descriptor_set_sampled_images = 1000; }, "descriptor set sampled image limit");
    says(32U * 2000U, [](Shader::HostTranslateInfo& host) { BigHost(host); host.max_descriptor_set_samplers = 1000; }, "descriptor set sampler limit");
}

TEST_CASE("A table counts the records whose handle fits in its size, not a multiple of the stride", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    // S13.43 item 3. The handle of a 32-byte record is at byte 8, so a record needs 12 bytes past its start.
    // Only non-throwing assertions here: the lambda is called inside CHECK, where a REQUIRE would surface as an exception.
    const auto count_of = [](u32 size) -> u32 {
        const auto run = RunOneRecord({VaryingRecord}, size);
        INFO(run.refusal);
        const bool one_table_use =
            run.refusal.empty() && run.info.texture_descriptors.size() == 1 && run.index_clamps.size() == 1;
        CHECK(one_table_use);
        if (!one_table_use) return 0;
        const auto& desc = run.info.texture_descriptors.front();
        CHECK(desc.index_program == ~0U);
        CHECK(desc.buffer_source.size == size); // the size the bind validates against, as it was
        const auto& clamp = run.index_clamps.front();
        if (desc.count == 1) {
            CHECK_FALSE(clamp.has_value()); // one element keeps no index
        } else {
            CHECK(clamp.has_value());
            CHECK(clamp.value_or(0U) == desc.count - 1);
        }
        return desc.count;
    };
    CHECK(count_of(32U * 10U + 4U) == 10U); // what was refused as "not a multiple of the stride"
    CHECK(count_of(12U) == 1U);              // the size is exactly the end of the first handle
    CHECK(count_of(32U * 9U + 12U) == 10U);  // the last handle ends at the last byte
    CHECK(count_of(32U * 9U + 11U) == 9U);   // one byte short of it
    CHECK(count_of(32U * 10U) == 10U);       // a multiple counts as before
    for (u32 rest = 0; rest < 32U; ++rest) {
        INFO("rest " << rest);
        CHECK(count_of(12U + 32U * 4U + rest) == 5U);
    }
}

TEST_CASE("The cap and the device limits judge the count of the records that fit", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    // 16.384 records: exactly at the cap, with a tail that does not hold another handle.
    auto run = RunOneRecord({VaryingRecord}, 16384U * 32U + 11U, BigHost);
    REQUIRE(run.refusal.empty());
    CHECK(run.info.texture_descriptors.front().count == 16384U);
    // A tail that holds one more handle is one more element, above the cap.
    run = RunOneRecord({VaryingRecord}, 16384U * 32U + 12U, BigHost);
    INFO(run.refusal);
    CHECK(run.refusal.find("16385 elements") != std::string::npos);
    CHECK(run.refusal.find("cap of table elements") != std::string::npos);
    // The same at a device limit.
    const auto per_stage = [](Shader::HostTranslateInfo& host) { BigHost(host); host.max_per_stage_descriptor_sampled_images = 1000; };
    run = RunOneRecord({VaryingRecord}, 1000U * 32U - 20U, per_stage); // 999 records and the handle of the 1000th
    REQUIRE(run.refusal.empty());
    CHECK(run.info.texture_descriptors.front().count == 1000U);
    run = RunOneRecord({VaryingRecord}, 1000U * 32U + 12U, per_stage);
    CHECK(run.refusal.find("per-stage sampled image limit") != std::string::npos);
    CHECK(run.refusal.find("1001 elements") != std::string::npos);
}

TEST_CASE("The count of a table's records takes the handle field, the exclusion fields and 64 bits", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    using Shader::Optimization::BufferTexture::CountTableRecords;
    using Exclusion = Shader::BufferTextureExclusion;
    const std::array<Exclusion, 4> none{};
    const auto count = [](u32 size, u32 offset, u32 stride, const std::array<Exclusion, 4>& exclusions) {
        const auto result = CountTableRecords(size, 0, offset, stride, exclusions);
        INFO((result.refusal ? result.refusal : "accepted"));
        CHECK(result.refusal == nullptr);
        return result.elements;
    };
    // The handle field decides alone with no exclusion: its end, then whole strides.
    CHECK(count(12U, 8U, 32U, none) == 1U);
    CHECK(count(32U * 10U + 4U, 8U, 32U, none) == 10U);
    CHECK(count(28U, 24U, 32U, none) == 1U);        // the field at byte 24 ends at 28
    CHECK(count(32U + 27U, 24U, 32U, none) == 1U);  // the second record's handle ends at 60
    CHECK(count(32U + 28U, 24U, 32U, none) == 2U);
    // An exclusion field after the handle ends the record later: a tail that holds the handle and not the field is not
    // an element.
    std::array<Exclusion, 4> tag{};
    tag[1] = Exclusion{20, 1U, 1U, false};
    CHECK(count(24U, 8U, 32U, tag) == 1U);
    CHECK(count(32U * 9U + 12U, 8U, 32U, tag) == 9U); // the tenth handle fits, its tag does not
    CHECK(count(32U * 9U + 24U, 8U, 32U, tag) == 10U);
    // An exclusion before the handle does not move the end; an inactive one (mask zero) is not a field.
    std::array<Exclusion, 4> early{};
    early[0] = Exclusion{0, 1U, 1U, false};
    early[2] = Exclusion{28, 0U, 0U, false};
    CHECK(count(32U * 9U + 12U, 8U, 32U, early) == 10U);
    // Near 2^32: the end of a field at the last word of a 2^32 - 4 stride is 2^32, which does not wrap to zero.
    const auto far = CountTableRecords(0xffffffffU, 0, 0xfffffffcU, 0xfffffffcU, none);
    CHECK(far.refusal != nullptr);
    CHECK(far.elements == 0U);
    CHECK(count(0xffffffffU, 0U, 4U, none) == 0x3fffffffU); // (2^32 - 1 - 4) / 4 + 1
    CHECK(count(0xffffffffU, 0xfffffff8U, 0xfffffffcU, none) == 1U);
    // The Ocarina form A (S13.39): a 98.368-byte buffer read with a stride of 96, the handle at byte 0 of the record and no
    // exclusion field (tools/native-texture-handle-probe on the S13 dump). 98.368 is not a multiple of 96; the 1.025th
    // handle ends at byte 1024 * 96 + 4 = 98.308, inside the buffer.
    CHECK(count(98368U, 0U, 96U, none) == 1025U);
    // The refusals, each its own.
    const auto refused = [](u32 size, u32 high, u32 offset, u32 stride, const std::array<Exclusion, 4>& exclusions) {
        const auto result = CountTableRecords(size, high, offset, stride, exclusions);
        CHECK(result.elements == 0U);
        return std::string{result.refusal ? result.refusal : ""};
    };
    CHECK(refused(0U, 0U, 8U, 32U, none) == "the size word is zero");
    CHECK(refused(64U, 1U, 8U, 32U, none) == "the size does not fit in 32 bits");
    CHECK(refused(64U, 0U, 8U, 0U, none) == "the stride is zero");
    CHECK(refused(11U, 0U, 8U, 32U, none) == "no whole record fits");
    CHECK(refused(23U, 0U, 8U, 32U, tag) == "no whole record fits");
    std::array<Exclusion, 4> outside{};
    outside[0] = Exclusion{30, 1U, 1U, false};
    CHECK(refused(1024U, 0U, 8U, 32U, outside) == "an exclusion field is outside the record");
    outside[0] = Exclusion{28, 1U, 1U, false}; // the last word of the record is inside
    CHECK(count(32U, 8U, 32U, outside) == 1U);
}

TEST_CASE("A table whose exclusion field ends past its handle counts the records that hold both", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    // S13.43 item 3, through TexturePass: 160-byte records, the handle at byte 8 and a tag at byte 144 that the sample is
    // guarded by (form A of S13.2). The tag ends at byte 148, so a tail that holds the next handle and not its tag is not
    // an element.
    const bool guarded = GENERATE(false, true);
    const u32 size = 160U * 4U + 12U;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block entry{pool}, root{pool}, sample{pool}, exit{pool};
    entry.AddBranch(&root);
    root.AddBranch(&sample);
    root.AddBranch(&exit);
    sample.AddBranch(&exit);
    IR::IREmitter ir{root};
    const auto index = ir.GetReg(IR::Reg::R1);
    const auto pointer = ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x510U));
    const auto load_field = [&](u32 field, IR::Opcode opcode) {
        const auto relative = ir.IAdd(ir.IMul(index, ir.Imm32(160U)), ir.Imm32(field));
        const auto offset = ir.ISub(ir.IAdd(pointer, relative), ir.BitwiseAnd(pointer, ir.Imm32(0xfffffff0U)));
        const auto load = root.PrependNewInst(root.end(), opcode, {ir.Imm32(0U), offset});
        return IR::Value{&*load};
    };
    const IR::U32 handle{ir.CompositeExtract(load_field(8U, IR::Opcode::LoadStorage64), 0)};
    const IR::U32 tag{load_field(144U, IR::Opcode::LoadStorage32)};
    const auto condition = guarded ? ir.IEqual(tag, ir.Imm32(1U)) : IR::U1{ir.Imm1(true)};
    const auto reference = ir.ConditionRef(condition);
    IR::IREmitter sample_ir{sample};
    IR::TextureInstInfo flags{};
    flags.type.Assign(Shader::TextureType::Color2D);
    sample_ir.Reference(sample_ir.ImageSampleExplicitLod(
        handle, sample_ir.CompositeConstruct(sample_ir.Imm32(0.0f), sample_ir.Imm32(1.0f)), sample_ir.Imm32(0.0f), {}, flags));
    IR::Program program;
    program.stage = Shader::Stage::Fragment;
    program.blocks = {&entry, &root, &sample, &exit};
    program.post_order_blocks = {&exit, &sample, &root, &entry};
    program.info.storage_buffers_descriptors.push_back({0, 0x510, 1, false});
    IR::AbstractSyntaxNode branch;
    branch.type = IR::AbstractSyntaxNode::Type::If;
    branch.data.if_node = {reference, &sample, &exit};
    program.syntax_list = {branch};
    class RootEnvironment final : public EmptyEnvironment {
    public:
        u32 size{};
        u32 ReadCbufValue(u32 bank, u32 offset) override {
            REQUIRE(bank == 0);
            return offset == 0x518 ? size : 0U;
        }
    } env;
    env.size = size;
    Shader::HostTranslateInfo host;
    host.ApplyDescriptorLimitPolicy();
    host.support_buffer_texture_handles = true;
    // A refusal is caught and asserted on, so a mutant that refuses fails an assertion instead of throwing.
    std::string refusal;
    try {
        Shader::Optimization::TexturePass(env, program, host);
    } catch (const Shader::NotImplementedException& error) {
        refusal = error.what();
    }
    INFO(refusal);
    REQUIRE(refusal.empty());
    REQUIRE(program.info.texture_descriptors.size() == 1);
    const auto& desc = program.info.texture_descriptors.front();
    CHECK(desc.index_program == ~0U);
    CHECK(desc.buffer_source.stride == 160U);
    CHECK(desc.buffer_source.offset == 8U);
    const auto active = std::ranges::count_if(desc.buffer_source.exclusions, [](const auto& field) { return field.mask != 0; });
    if (guarded) {
        REQUIRE(active == 1);
        CHECK(desc.buffer_source.exclusions[0].offset == 144U);
        CHECK(desc.count == 4U); // (652 - 148) / 160 + 1
    } else {
        REQUIRE(active == 0);
        CHECK(desc.count == 5U); // (652 - 12) / 160 + 1
    }
}

TEST_CASE("A record index with too many nodes falls to the table", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    const auto chain = [](u32 words) {
        return [words](HandleBuilder& h) {
            IR::U32 sum = h.ir.GetCbuf(h.ir.Imm32(4U), h.ir.Imm32(136U));
            for (u32 i = 1; i < words; ++i) sum = h.ir.IAdd(sum, h.ir.GetCbuf(h.ir.Imm32(4U), h.ir.Imm32(136U + 4 * (i % 3))));
            return sum;
        };
    };
    auto run = RunOneRecord({chain(32)}, 100U * 32U); // 32 reads and 31 sums: 63 nodes
    REQUIRE(run.refusal.empty());
    CHECK(run.info.texture_descriptors.front().count == 1);
    run = RunOneRecord({chain(33)}, 100U * 32U); // 65 nodes: a table, of the size of the root
    REQUIRE(run.refusal.empty());
    CHECK(run.info.texture_descriptors.front().count == 100);
    CHECK(run.info.index_programs.empty());
}

TEST_CASE("A record index read at an unaligned constant buffer offset stays a table", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    // S13.33, S13c-B1: the shader reads the aligned word and the program is not allowed to guess; the same read aligned
    // is one record.
    const auto word_at = [](u32 offset) {
        return [offset](HandleBuilder& h) { return h.ir.BitwiseAnd(h.ir.GetCbuf(h.ir.Imm32(4U), h.ir.Imm32(offset)), h.ir.Imm32(0xffU)); };
    };
    auto run = RunOneRecord({word_at(138U)}, 100U * 32U);
    REQUIRE(run.refusal.empty());
    REQUIRE(run.info.texture_descriptors.size() == 1);
    CHECK(run.info.texture_descriptors.front().count == 100);
    CHECK(run.info.texture_descriptors.front().index_program == ~0U);
    CHECK(run.info.index_programs.empty());
    run = RunOneRecord({word_at(136U)}, 100U * 32U);
    REQUIRE(run.refusal.empty());
    CHECK(run.info.texture_descriptors.front().count == 1);
    CHECK(run.info.index_programs.size() == 1);
}

TEST_CASE("Joining the texture info of two vertex programs renumbers the index programs", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    using Shader::IndexOp;
    const auto program = [](u32 value) { return std::vector<u32>{static_cast<u32>(IndexOp::Immediate), value}; };
    const auto descriptor = [](u32 index_program, u32 cbuf_offset) {
        Shader::TextureDescriptor desc{};
        desc.type = Shader::TextureType::Color2D;
        desc.cbuf_index = 0;
        desc.cbuf_offset = cbuf_offset;
        desc.count = 1;
        desc.buffer_source = {8, 32, 0, true, false};
        desc.index_program = index_program;
        return desc;
    };
    Shader::Info base, source;
    base.index_programs = {program(1), program(2)};
    base.texture_descriptors.push_back(descriptor(1, 0x510));            // names program(2)
    // The source's descriptors keep their numbers when joined (a one-record descriptor that would not is refused, see the
    // next case), and name their programs by other numbers than the base does.
    source.index_programs = {program(7), program(2), program(1)};
    source.texture_descriptors.push_back(descriptor(1, 0x510));          // program(2): the base's descriptor
    source.texture_descriptors.push_back(descriptor(0, 0x510));          // program(7): new
    source.texture_descriptors.push_back(descriptor(2, 0x520));          // program(1): another root, new descriptor
    bool joined = true;
    try {
        Shader::Optimization::JoinTextureInfo(base, source);
    } catch (const Shader::NotImplementedException&) {
        joined = false; // a refusal here is a failed check, not an exception out of the case
    }
    REQUIRE(joined);
    // The programs: the base's two, and only program(7) is new.
    REQUIRE(base.index_programs.size() == 3);
    CHECK(base.index_programs[2] == program(7));
    // Each descriptor names the program it was built with, by the base's numbering.
    REQUIRE(base.texture_descriptors.size() == 3);
    for (const auto& desc : base.texture_descriptors) {
        REQUIRE(desc.index_program < base.index_programs.size());
    }
    CHECK(base.index_programs[base.texture_descriptors[0].index_program] == program(2));
    CHECK(base.index_programs[base.texture_descriptors[1].index_program] == program(7));
    CHECK(base.index_programs[base.texture_descriptors[2].index_program] == program(1));
    // A descriptor that names no program of its source is refused, not guessed (into an empty base, where it would keep
    // its number: the refusal is for the program, not for the place).
    Shader::Info broken, empty;
    broken.texture_descriptors.push_back(descriptor(5, 0x540));
    CHECK_THROWS(Shader::Optimization::JoinTextureInfo(empty, broken));
}

// S13.33, S13c-B3: the instructions of the second vertex program keep their descriptor numbers when the two are merged
// (MergeDualVertexPrograms renumbers nothing), so a one-record descriptor that lands on another number would have its
// uses read the record of another descriptor. Seen from the consuming instruction.
TEST_CASE("Joining two vertex programs refuses a one-record descriptor that would change its number", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    const auto record = [](u32 value) {
        return [value](HandleBuilder& h) { return h.ir.IAdd(h.ir.BitwiseAnd(h.ir.GetCbuf(h.ir.Imm32(4U), h.ir.Imm32(136U)), h.ir.Imm32(0U)), h.ir.Imm32(value)); };
    };
    const auto translate = [&](std::vector<u32> records) {
        std::vector<std::function<IR::U32(HandleBuilder&)>> indexes;
        for (const u32 value : records) indexes.push_back(record(value));
        auto run = RunOneRecord(indexes, 100U * 32U);
        REQUIRE(run.refusal.empty());
        REQUIRE(run.use_descriptors.size() == records.size());
        return run;
    };
    // The record the descriptor `number` of `info` reads: what the instruction that names it samples.
    const auto record_of = [](const Shader::Info& info, u32 number) -> std::optional<u32> {
        if (number >= info.texture_descriptors.size()) return std::nullopt;
        const auto& desc = info.texture_descriptors[number];
        if (desc.index_program >= info.index_programs.size()) return std::nullopt;
        return Shader::EvaluateIndexProgram(info.index_programs[desc.index_program], [](u32, u32) -> u32 { return 0U; });
    };
    // The case of the report: A and B on the same root, records 2 and 7, each with its descriptor 0.
    auto a = translate({2U});
    auto b = translate({7U});
    REQUIRE(record_of(a.info, a.use_descriptors[0]) == 2U);
    REQUIRE(b.use_descriptors[0] == 0U);
    REQUIRE(record_of(b.info, b.use_descriptors[0]) == 7U);
    // The refusal of a join, empty when it passes (a string and not CHECK_NOTHROW, so that a wrong outcome fails a check).
    const auto join = [](Shader::Info& base, Shader::Info& source) -> std::string {
        try {
            Shader::Optimization::JoinTextureInfo(base, source);
        } catch (const Shader::NotImplementedException& error) {
            return error.what();
        }
        return {};
    };
    const std::string refusal = join(a.info, b.info);
    INFO(refusal);
    // Without the refusal the use of B, still descriptor 0, would sample record 2.
    CHECK_FALSE(refusal.empty());
    CHECK(refusal.find("one-record descriptor 0 of vertex B moves to 1") != std::string::npos);
    // The same records in both: B's descriptor is A's, at the same number, and its use samples what it did.
    a = translate({7U});
    b = translate({7U});
    CHECK(join(a.info, b.info) == "");
    CHECK(a.info.texture_descriptors.size() == 1);
    CHECK(record_of(a.info, b.use_descriptors[0]) == 7U);
    CHECK(record_of(a.info, a.use_descriptors[0]) == 7U);
    // B has the descriptors of A in the same places and one more after them: every use keeps its record.
    b = translate({2U, 7U});
    const u32 first = *record_of(b.info, 0);
    a = translate({first});
    CHECK(join(a.info, b.info) == "");
    CHECK(a.info.texture_descriptors.size() == 2);
    for (size_t use = 0; use < 2; ++use) {
        CHECK(record_of(a.info, b.use_descriptors[use]) == std::array<u32, 2>{2U, 7U}[use]);
    }
    CHECK(record_of(a.info, a.use_descriptors[0]) == first);
    // A has no texture: B's descriptors land where they were.
    Shader::Info empty;
    b = translate({7U});
    CHECK(join(empty, b.info) == "");
    CHECK(record_of(empty, b.use_descriptors[0]) == 7U);
    // B's descriptor is one of A's, but at another number there: found, not added, and still refused.
    a = translate({2U, 7U, 9U});
    REQUIRE(a.info.texture_descriptors.size() == 3);
    const u32 second = *record_of(a.info, 1); // neither the first nor the last of A
    b = translate({second});
    CHECK(join(a.info, b.info).find("one-record descriptor 0 of vertex B moves to 1") != std::string::npos);
}

// S13.35, the mirror of S13c-B3: a table of the second vertex program that moves leaves its number to a descriptor of the
// first, and its uses (an index that changes inside the draw) would index that one. Refused when it is a one-record descriptor.
TEST_CASE("Joining two vertex programs refuses a table whose number is left to a one-record descriptor", "[native-shader][buffer-texture-forms][buffer-texture-index]") {
    const auto join = [](Shader::Info& base, Shader::Info& source) -> std::string {
        try {
            Shader::Optimization::JoinTextureInfo(base, source);
        } catch (const Shader::NotImplementedException& error) {
            return error.what();
        }
        return {};
    };
    // The case of the report, from the programs: A reads one record of the table, B reads it with an index of the draw.
    auto a = RunOneRecord({UniformRecord}, 100U * 32U);
    auto b = RunOneRecord({VaryingRecord}, 100U * 32U);
    REQUIRE(a.refusal.empty());
    REQUIRE(b.refusal.empty());
    REQUIRE(a.info.texture_descriptors.front().count == 1);
    REQUIRE(b.info.texture_descriptors.front().count == 100);
    REQUIRE(b.use_descriptors == std::vector<u32>{0U});
    // Without the refusal the use of B, descriptor 0 with a varying index, would index A's descriptor of one element.
    CHECK(join(a.info, b.info).find("descriptor 0 of vertex B moves to 1 when joined with vertex A and a one-record descriptor has its number") != std::string::npos);
    // Both with the table (no one-record descriptor): one descriptor, the same number, and it passes.
    a = RunOneRecord({VaryingRecord}, 100U * 32U);
    b = RunOneRecord({VaryingRecord}, 100U * 32U);
    CHECK(join(a.info, b.info) == "");
    CHECK(a.info.texture_descriptors.size() == 1);
    // By hand, for the places: tables and one-record descriptors on different roots.
    const auto descriptor = [](u32 cbuf_offset, bool one_record, bool buffer = true) {
        Shader::TextureDescriptor desc{};
        desc.type = Shader::TextureType::Color2D;
        desc.cbuf_offset = cbuf_offset;
        desc.count = one_record || !buffer ? 1 : 100;
        if (buffer) desc.buffer_source = {8, 32, one_record ? 0U : 3200U, true, false};
        desc.index_program = one_record ? 0U : ~0U;
        return desc;
    };
    const auto info = [](std::initializer_list<Shader::TextureDescriptor> descriptors) {
        Shader::Info result;
        result.index_programs = {{static_cast<u32>(Shader::IndexOp::Immediate), 5U}};
        result.texture_descriptors.assign(descriptors.begin(), descriptors.end());
        return result;
    };
    // A table that moves and leaves its number to a one-record descriptor of another root: refused.
    Shader::Info base = info({descriptor(0x510, true)}), source = info({descriptor(0x520, false)});
    CHECK_FALSE(join(base, source).empty());
    // The one-record descriptor is second in the base and so is the table that moves in the source.
    base = info({descriptor(0x510, false), descriptor(0x530, true)});
    source = info({descriptor(0x510, false), descriptor(0x520, false)});
    CHECK_FALSE(join(base, source).empty());
    // A table that moves and leaves its number to another table is the older gap of the join (S13.29 item 7), not this
    // refusal: it still passes.
    base = info({descriptor(0x510, false)});
    source = info({descriptor(0x520, false)});
    CHECK(join(base, source) == "");
    CHECK(base.texture_descriptors.size() == 2);
    // A table that keeps its number next to a one-record descriptor passes.
    base = info({descriptor(0x510, false), descriptor(0x530, true)});
    source = info({descriptor(0x510, false)});
    CHECK(join(base, source) == "");
    // S13.35 names the buffer-backed descriptors of the source: a plain texture that moves is the older gap too.
    base = info({descriptor(0x510, true)});
    source = info({descriptor(0x40, false, false)});
    CHECK(join(base, source) == "");
}

// ---- S13c, the record read for each draw (video_core/texture_cache/buffer_texture_record.h, S13.28 item 5).

namespace {
// A model of the guest memory the bind reads: a table at kRecordBase of kRecordSize bytes with 32-byte records, the handle
// at byte 8 (TIC in the low 20 bits, TSC above), the words not written read as zero, and a log of what was prepared and read.
constexpr u64 kRecordBase = 0x100000;
struct RecordMemory {
    std::map<u64, u32> words;
    bool mapped{true};
    std::vector<std::pair<u64, u64>> prepared;
    std::vector<u64> reads;
    void Put(u64 index, u32 field, u32 value, u32 stride = 32) { words[kRecordBase + index * stride + field] = value; }
};
Shader::BufferTextureSource RecordSource(std::initializer_list<Shader::BufferTextureExclusion> exclusions = {}, u32 stride = 32) {
    Shader::BufferTextureSource source{8, stride, 0, true, false, {}};
    size_t i = 0;
    for (const auto& exclusion : exclusions) source.exclusions[i++] = exclusion;
    return source;
}
VideoCommon::SingleRecord ResolveRecord(RecordMemory& memory, std::optional<u32> index, const Shader::BufferTextureSource& source,
                                        u64 base, u64 size, u32 tic_limit = 0xfffff, u32 tsc_limit = 0xfff) {
    return VideoCommon::ResolveSingleRecord(
        index, source, base, size, tic_limit, tsc_limit,
        [&](u64 address, u64 bytes) { memory.prepared.emplace_back(address, bytes); return memory.mapped; },
        [&](u64 address) -> u32 {
            memory.reads.push_back(address);
            const auto it = memory.words.find(address);
            return it == memory.words.end() ? 0U : it->second;
        },
        [](u32 raw) { return std::pair<u32, u32>{raw & 0xfffffU, raw >> 20}; });
}
} // namespace

TEST_CASE("The record of a one-element descriptor is read against the table as it is now", "[native-shader][buffer-texture-record]") {
    using Outcome = VideoCommon::SingleRecordOutcome;
    RecordMemory memory;
    memory.Put(5, 8, 0x00300123U | (0x7U << 20)); // TIC 0x300123 & 0xfffff = 0x00123, TSC 7
    const auto source = RecordSource();
    const auto record = ResolveRecord(memory, 5U, source, kRecordBase, 0x10000);
    REQUIRE(record.outcome == Outcome::Resolved);
    CHECK(record.tic == 0x00123U);
    CHECK(record.tsc == (0x00300123U | (0x7U << 20)) >> 20);
    // Exactly the bytes of the handle word were made available, and only that word was read.
    REQUIRE(memory.prepared.size() == 1);
    CHECK(memory.prepared.front() == std::pair<u64, u64>{kRecordBase + 5 * 32 + 8, 4});
    REQUIRE(memory.reads.size() == 1);
    CHECK(memory.reads.front() == kRecordBase + 5 * 32 + 8);
}

TEST_CASE("The stride of the table puts the record", "[native-shader][buffer-texture-record]") {
    for (const u32 stride : {16U, 32U, 96U, 160U}) {
        INFO("stride " << stride);
        RecordMemory memory;
        memory.Put(7, 8, 0x42U, stride);
        const auto record = ResolveRecord(memory, 7U, RecordSource({}, stride), kRecordBase, 100U * stride);
        REQUIRE(record.outcome == VideoCommon::SingleRecordOutcome::Resolved);
        CHECK(record.tic == 0x42U);
        REQUIRE(memory.prepared.size() == 1);
        CHECK(memory.prepared.front().first == kRecordBase + 7 * stride + 8);
        // The last index the table holds, and the first one past it.
        RecordMemory edge;
        CHECK(ResolveRecord(edge, 99U, RecordSource({}, stride), kRecordBase, 100U * stride).outcome == VideoCommon::SingleRecordOutcome::Resolved);
        CHECK(ResolveRecord(edge, 100U, RecordSource({}, stride), kRecordBase, 100U * stride).outcome == VideoCommon::SingleRecordOutcome::IndexOutsideTable);
        // An index above 16 bits, in a table that holds it (the Ocarina table has 180 thousand records).
        RecordMemory large;
        large.Put(180000, 8, 0x77U, stride);
        const auto far = ResolveRecord(large, 180000U, RecordSource({}, stride), kRecordBase, u64{180225} * stride);
        REQUIRE(far.outcome == VideoCommon::SingleRecordOutcome::Resolved);
        CHECK(far.tic == 0x77U);
        REQUIRE(large.prepared.size() == 1);
        CHECK(large.prepared.front().first == kRecordBase + u64{180000} * stride + 8);
    }
}

TEST_CASE("An index with no defined value binds the null view without touching memory", "[native-shader][buffer-texture-record]") {
    RecordMemory memory;
    const auto record = ResolveRecord(memory, std::nullopt, RecordSource(), kRecordBase, 0x10000);
    CHECK(record.outcome == VideoCommon::SingleRecordOutcome::IndexUndefined);
    CHECK(memory.prepared.empty());
    CHECK(memory.reads.empty());
}

TEST_CASE("An index past the current size of the table is refused at the byte, not by the old size", "[native-shader][buffer-texture-record]") {
    using Outcome = VideoCommon::SingleRecordOutcome;
    const auto source = RecordSource();
    // The handle word of record 3 ends at 3 * 32 + 8 + 4 = 108 bytes into the table.
    for (const auto& [size, expected] : {std::pair<u64, Outcome>{108, Outcome::Resolved}, {107, Outcome::IndexOutsideTable},
                                         {0, Outcome::IndexOutsideTable}, {4096, Outcome::Resolved}}) {
        INFO("size " << size);
        RecordMemory memory;
        CHECK(ResolveRecord(memory, 3U, source, kRecordBase, size).outcome == expected);
        if (expected == Outcome::IndexOutsideTable) CHECK(memory.prepared.empty());
    }
    // The largest index of a 32-bit word and a stride of 32 bits do not wrap.
    RecordMemory memory;
    CHECK(ResolveRecord(memory, 0xffffffffU, source, kRecordBase, 0x10000).outcome == Outcome::IndexOutsideTable);
    // The table is the one of this draw: a larger one takes an index the smaller one refused.
    CHECK(ResolveRecord(memory, 3000U, source, kRecordBase, 3000U * 32 + 12).outcome == Outcome::Resolved);
}

TEST_CASE("A record in unmapped memory, or with no table, binds the null view", "[native-shader][buffer-texture-record]") {
    using Outcome = VideoCommon::SingleRecordOutcome;
    RecordMemory memory;
    CHECK(ResolveRecord(memory, 1U, RecordSource(), 0, 0x10000).outcome == Outcome::RecordUnmapped);          // no root
    CHECK(memory.prepared.empty());
    // A root that is not bound reads as base 0 and size 0: still "no table", not an index past it (S13.33, D7), for any index.
    CHECK(ResolveRecord(memory, 0U, RecordSource(), 0, 0).outcome == Outcome::RecordUnmapped);
    CHECK(ResolveRecord(memory, 1000U, RecordSource(), 0, 0).outcome == Outcome::RecordUnmapped);
    CHECK(ResolveRecord(memory, 1000U, RecordSource(), 0, 64).outcome == Outcome::RecordUnmapped);
    CHECK(memory.prepared.empty());
    // With a table, the same index past its size is past the table.
    CHECK(ResolveRecord(memory, 1000U, RecordSource(), kRecordBase, 64).outcome == Outcome::IndexOutsideTable);
    CHECK(ResolveRecord(memory, 1U, RecordSource(), ~u64{0} - 100, 0x10000).outcome == Outcome::RecordUnmapped); // wraps
    memory.mapped = false;
    CHECK(ResolveRecord(memory, 1U, RecordSource(), kRecordBase, 0x10000).outcome == Outcome::RecordUnmapped);
    CHECK(memory.reads.empty());
}

TEST_CASE("A record whose tag excludes it is the null view and its handle is not read", "[native-shader][buffer-texture-record]") {
    using Outcome = VideoCommon::SingleRecordOutcome;
    // Field 0 holds the tag: the record is excluded unless (word & 0xf) == 3.
    const Shader::BufferTextureExclusion exclusion{0, 0xf, 3, true};
    const auto source = RecordSource({exclusion});
    RecordMemory memory;
    memory.Put(2, 8, 0x55U);
    memory.Put(2, 0, 4U);
    CHECK(ResolveRecord(memory, 2U, source, kRecordBase, 0x10000).outcome == Outcome::Excluded);
    // The bytes asked for cover the tag and the handle: [0, 12).
    REQUIRE(memory.prepared.size() == 1);
    CHECK(memory.prepared.front() == std::pair<u64, u64>{kRecordBase + 2 * 32, 12});
    CHECK(std::ranges::find(memory.reads, kRecordBase + 2 * 32 + 8) == memory.reads.end());
    // With the tag it needs, the same record is resolved.
    memory.Put(2, 0, 3U);
    memory.reads.clear();
    const auto record = ResolveRecord(memory, 2U, source, kRecordBase, 0x10000);
    CHECK(record.outcome == Outcome::Resolved);
    CHECK(record.tic == 0x55U);
    // A tag word at the end of the record extends the bytes to it, and the size is checked against that end.
    const Shader::BufferTextureExclusion last{28, 0xff, 1, false};
    const auto wide = RecordSource({last});
    RecordMemory wide_memory;
    CHECK(ResolveRecord(wide_memory, 1U, wide, kRecordBase, 32U + 31U).outcome == Outcome::IndexOutsideTable);
    CHECK(ResolveRecord(wide_memory, 1U, wide, kRecordBase, 64U).outcome != Outcome::IndexOutsideTable);
    REQUIRE(wide_memory.prepared.size() == 1);
    CHECK(wide_memory.prepared.front() == std::pair<u64, u64>{kRecordBase + 32 + 8, 24});
}

TEST_CASE("A handle past the TIC or TSC table of the draw binds the null view, at the limit it does not", "[native-shader][buffer-texture-record]") {
    using Outcome = VideoCommon::SingleRecordOutcome;
    RecordMemory memory;
    memory.Put(0, 8, 100U | (5U << 20));
    const auto source = RecordSource();
    CHECK(ResolveRecord(memory, 0U, source, kRecordBase, 0x1000, 100, 5).outcome == Outcome::Resolved);
    CHECK(ResolveRecord(memory, 0U, source, kRecordBase, 0x1000, 99, 5).outcome == Outcome::HandleOutsideLimits);
    CHECK(ResolveRecord(memory, 0U, source, kRecordBase, 0x1000, 100, 4).outcome == Outcome::HandleOutsideLimits);
}

TEST_CASE("The one-element table is kept for the same pair and rebuilt for another", "[native-shader][buffer-texture-record]") {
    VideoCommon::SingleRecordKey key;
    CHECK_FALSE(key.Matches(0, 0, false)); // never built: nothing matches, not even the zero pair
    key.Set(5, 7, false);
    CHECK(key.Matches(5, 7, false));
    CHECK_FALSE(key.Matches(6, 7, false));
    CHECK_FALSE(key.Matches(5, 8, false));
    CHECK_FALSE(key.Matches(5, 7, true));
    // The null view of a record that is not a handle is the excluded zero pair, and it keeps its table too.
    key.Set(0, 0, true);
    CHECK(key.Matches(0, 0, true));
    CHECK_FALSE(key.Matches(0, 0, false));
}

// ---- S13d, the elements of a buffer-backed table (buffer_texture_record.h, S13.43 item 2).

namespace {
// The table of RecordMemory read from its start (offsets, not addresses), as the bind reads buffer_texture_bytes.
VideoCommon::TableElement ClassifyElement(RecordMemory& memory, u32 index, const Shader::BufferTextureSource& source, u64 size,
                                          u32 tic_limit = 0xfffff, u32 tsc_limit = 0xfff) {
    return VideoCommon::ClassifyTableElement(
        index, source, size, tic_limit, tsc_limit,
        [&](u64 offset) -> u32 {
            memory.reads.push_back(kRecordBase + offset);
            const auto it = memory.words.find(kRecordBase + offset);
            return it == memory.words.end() ? 0U : it->second;
        },
        [](u32 raw) { return std::pair<u32, u32>{raw & 0xfffffU, raw >> 20}; });
}
struct DecodedTable {
    VideoCommon::TableDecode decode;
    std::vector<std::pair<u32, u32>> handles{{9U, 9U}}; // stale contents the decode must replace
    std::vector<u8> excluded{7U};
    std::vector<std::pair<u32, VideoCommon::TableElementOutcome>> nulls;
};
DecodedTable DecodeTable(RecordMemory& memory, u32 count, const Shader::BufferTextureSource& source, u64 size,
                         u32 tic_limit = 0xfffff, u32 tsc_limit = 0xfff) {
    DecodedTable table;
    table.decode = VideoCommon::DecodeTableElements(
        count, source, size, tic_limit, tsc_limit,
        [&](u64 offset) -> u32 {
            const auto it = memory.words.find(kRecordBase + offset);
            return it == memory.words.end() ? 0U : it->second;
        },
        [](u32 raw) { return std::pair<u32, u32>{raw & 0xfffffU, raw >> 20}; }, table.handles, table.excluded,
        [&](u32 index, VideoCommon::TableElementOutcome outcome) { table.nulls.emplace_back(index, outcome); });
    return table;
}
} // namespace

TEST_CASE("A table element is its handle, or the null view for a handle past the TIC or TSC table, at the limit it is not", "[native-shader][buffer-texture-record]") {
    using Outcome = VideoCommon::TableElementOutcome;
    RecordMemory memory;
    memory.Put(3, 8, 100U | (5U << 20));
    const auto source = RecordSource();
    const auto element = ClassifyElement(memory, 3, source, 0x1000, 100, 5); // TIC and TSC exactly at their limits
    REQUIRE(element.outcome == Outcome::Handle);
    CHECK(element.tic == 100U);
    CHECK(element.tsc == 5U);
    REQUIRE(memory.reads.size() == 1);
    CHECK(memory.reads.front() == kRecordBase + 3 * 32 + 8);
    CHECK(ClassifyElement(memory, 3, source, 0x1000, 99, 5).outcome == Outcome::HandleOutsideLimits);  // TIC above
    CHECK(ClassifyElement(memory, 3, source, 0x1000, 100, 4).outcome == Outcome::HandleOutsideLimits); // TSC above
}

TEST_CASE("A table element whose tag excludes it is the null view and its handle is not looked at", "[native-shader][buffer-texture-record]") {
    using Outcome = VideoCommon::TableElementOutcome;
    RecordMemory memory;
    memory.Put(2, 8, 0xfffffU | (0xfffU << 20)); // past both limits below
    memory.Put(2, 20, 1U);                        // the tag
    const auto source = RecordSource({Shader::BufferTextureExclusion{20, 1U, 1U, false}});
    CHECK(ClassifyElement(memory, 2, source, 0x1000, 10, 10).outcome == Outcome::Excluded);
    REQUIRE(memory.reads.size() == 1);
    CHECK(memory.reads.front() == kRecordBase + 2 * 32 + 20);
    // Without the tag, the same handle is past the limits.
    memory.Put(2, 20, 0U);
    CHECK(ClassifyElement(memory, 2, source, 0x1000, 10, 10).outcome == Outcome::HandleOutsideLimits);
}

TEST_CASE("A table element whose words end past the table is the null view and nothing of it is read", "[native-shader][buffer-texture-record]") {
    using Outcome = VideoCommon::TableElementOutcome;
    RecordMemory memory;
    memory.Put(9, 8, 0x42U);
    memory.Put(9, 20, 0U);
    // The handle ends at byte 12 of the record and the exclusion field at byte 24: element 9 needs 9 * 32 + 24 bytes.
    const auto source = RecordSource({Shader::BufferTextureExclusion{20, 1U, 1U, false}});
    CHECK(ClassifyElement(memory, 9, source, 9 * 32 + 24).outcome == Outcome::Handle);
    memory.reads.clear();
    CHECK(ClassifyElement(memory, 9, source, 9 * 32 + 23).outcome == Outcome::OutsideBuffer);
    CHECK(memory.reads.empty());
    // With no exclusion, the handle word alone decides.
    CHECK(ClassifyElement(memory, 9, RecordSource(), 9 * 32 + 12).outcome == Outcome::Handle);
    memory.reads.clear();
    CHECK(ClassifyElement(memory, 9, RecordSource(), 9 * 32 + 11).outcome == Outcome::OutsideBuffer);
    CHECK(memory.reads.empty());
    // An exclusion field outside the record is a defect of the program, whatever the size.
    const auto malformed = RecordSource({Shader::BufferTextureExclusion{30, 1U, 1U, false}});
    CHECK(ClassifyElement(memory, 0, malformed, 0x1000).outcome == Outcome::InvalidExclusion);
}

TEST_CASE("A table decodes every element, the first included, and its null elements are the excluded zero pair", "[native-shader][buffer-texture-record]") {
    using Outcome = VideoCommon::TableElementOutcome;
    RecordMemory memory;
    const auto source = RecordSource({Shader::BufferTextureExclusion{20, 1U, 1U, false}});
    memory.Put(0, 8, 0xfffffU);            // element 0: TIC past the limit
    memory.Put(1, 8, 7U | (3U << 20));     // element 1: a handle
    memory.Put(2, 8, 0x55U | (0xfffU << 20));
    memory.Put(2, 20, 1U);                 // element 2: excluded, its handle past the TSC limit
    memory.Put(3, 8, 8U | (4U << 20));     // element 3: a handle
    // Element 4 ends at 4 * 32 + 24 bytes: one byte short.
    const auto table = DecodeTable(memory, 5, source, 4 * 32 + 23, 100, 10);
    REQUIRE_FALSE(table.decode.invalid_exclusion);
    REQUIRE(table.handles.size() == 5);
    REQUIRE(table.excluded.size() == 5);
    const std::vector<std::pair<u32, u32>> handles{{0, 0}, {7, 3}, {0, 0}, {8, 4}, {0, 0}};
    const std::vector<u8> excluded{1, 0, 1, 0, 1};
    CHECK(table.handles == handles);
    CHECK(table.excluded == excluded);
    const std::vector<std::pair<u32, Outcome>> nulls{
        {0, Outcome::HandleOutsideLimits}, {2, Outcome::Excluded}, {4, Outcome::OutsideBuffer}};
    CHECK(table.nulls == nulls);
    CHECK(table.decode.outcomes[static_cast<size_t>(Outcome::Handle)] == 2);
    CHECK(table.decode.outcomes[static_cast<size_t>(Outcome::HandleOutsideLimits)] == 1);
    CHECK(table.decode.outcomes[static_cast<size_t>(Outcome::Excluded)] == 1);
    CHECK(table.decode.outcomes[static_cast<size_t>(Outcome::OutsideBuffer)] == 1);
    // A malformed exclusion field stops the decode and says so; the caller throws.
    const auto malformed = DecodeTable(memory, 5, RecordSource({Shader::BufferTextureExclusion{30, 1U, 1U, false}}), 0x1000);
    CHECK(malformed.decode.invalid_exclusion);
}

TEST_CASE("The log lines of null table elements are limited for each outcome and say nothing of handles and tags", "[native-shader][buffer-texture-record]") {
    using Outcome = VideoCommon::TableElementOutcome;
    VideoCommon::TableElementWarnings warnings;
    CHECK_FALSE(warnings.Take(Outcome::Handle));
    CHECK_FALSE(warnings.Take(Outcome::Excluded));
    for (u32 i = 0; i < VideoCommon::TableElementWarnings::LIMIT; ++i) CHECK(warnings.Take(Outcome::OutsideBuffer));
    CHECK_FALSE(warnings.Take(Outcome::OutsideBuffer));
    CHECK(warnings.Take(Outcome::HandleOutsideLimits)); // its own count
}

// S13.33, S13c-B4: a constant buffer of the index that is not bound reads zero, and that zero may name a valid record:
// the bind says so for the first draws whatever the record resolves to.
TEST_CASE("An index that read a constant buffer that is not bound is reported even when the record resolves", "[native-shader][buffer-texture-record]") {
    using Outcome = VideoCommon::SingleRecordOutcome;
    VideoCommon::SingleRecordWarnings warnings;
    // A record that resolves is no case of its own, and neither is one excluded by its tag.
    CHECK_FALSE(warnings.TakeOutcome(Outcome::Resolved));
    CHECK_FALSE(warnings.TakeOutcome(Outcome::Excluded));
    // The unbound buffer is one, with the record resolved: the first LIMIT draws, and not the draws that read bound buffers.
    CHECK_FALSE(warnings.TakeCbufUnbound(false));
    u32 logged = 0;
    for (u32 draw = 0; draw < 3 * VideoCommon::SingleRecordWarnings::LIMIT; ++draw) {
        CHECK_FALSE(warnings.TakeOutcome(Outcome::Resolved));
        logged += warnings.TakeCbufUnbound(true) ? 1 : 0;
        CHECK_FALSE(warnings.TakeCbufUnbound(false));
    }
    CHECK(logged == VideoCommon::SingleRecordWarnings::LIMIT);
    CHECK(VideoCommon::SingleRecordWarnings::LIMIT == 8);
    // Each outcome that is not a handle has its own count, apart from the unbound buffer's and from the others'.
    for (const Outcome outcome : {Outcome::IndexUndefined, Outcome::IndexOutsideTable, Outcome::RecordUnmapped, Outcome::HandleOutsideLimits}) {
        u32 taken = 0;
        for (u32 draw = 0; draw < 20; ++draw) taken += warnings.TakeOutcome(outcome) ? 1 : 0;
        CHECK(taken == VideoCommon::SingleRecordWarnings::LIMIT);
    }
    // And the other way round: outcomes that used up their lines do not silence the unbound buffer.
    VideoCommon::SingleRecordWarnings other;
    for (u32 draw = 0; draw < 20; ++draw) (void)other.TakeOutcome(Outcome::RecordUnmapped);
    CHECK(other.TakeCbufUnbound(true));
}

// S13.33, S13c-D6: the null view of a record that is not a handle is the host's, bound with no lookup. The table of the
// block is the excluded pair (0, 0), and left to the lookups it reads the game's TIC 0 and resolves its TSC 0.
TEST_CASE("A record that is not a handle binds the host's null ids and looks nothing up", "[native-shader][buffer-texture-record]") {
    struct View {
        u32 index{};
        bool blacklist{};
        VideoCommon::ImageViewId id{};
    };
    VideoCommon::CompactTextureTable table;
    const std::pair<u32, u32> pair{0U, 0U};
    const u8 excluded = 1;
    table.Build(std::span(&pair, 1), std::span(&excluded, 1));
    REQUIRE(table.unique_tics.size() == 1);
    REQUIRE(table.unique_tscs.size() == 1);
    // A draw with an ordinary view, the block, and another ordinary view; the block's resolved ids sit after one slot of
    // another block's, holding what a stale draw could have left.
    std::vector<View> views{{5U}, {}, {6U}};
    std::vector<VideoCommon::SamplerId> samplers(3, VideoCommon::SamplerId{41});
    std::vector<VideoCommon::ImageViewId> view_ids{VideoCommon::ImageViewId{70}, VideoCommon::ImageViewId{71}};
    std::vector<VideoCommon::SamplerId> sampler_ids{VideoCommon::SamplerId{80}, VideoCommon::SamplerId{81}};
    VideoCommon::CompactTextureBlock block{.table = &table, .first_view = 1, .first_sampler = 1, .view_ids = 1, .sampler_ids = 1};
    // Without the binding, the block asks for the game's TIC 0 (what D6 removes).
    std::vector<View> fill;
    std::vector<size_t> positions, offsets;
    REQUIRE(VideoCommon::CompactViewLookups<View>(views, std::span(&block, 1), fill, positions, offsets));
    REQUIRE(fill.size() == 3);
    CHECK(fill[1].index == 0U);

    VideoCommon::BindNullRecord(block, view_ids, sampler_ids);
    CHECK(view_ids[1] == VideoCommon::NULL_IMAGE_VIEW_ID);
    CHECK(sampler_ids[1] == VideoCommon::NULL_SAMPLER_ID);
    CHECK(view_ids[0] == VideoCommon::ImageViewId{70}); // the other block's ids are not touched
    CHECK(sampler_ids[0] == VideoCommon::SamplerId{80});
    REQUIRE(VideoCommon::CompactViewLookups<View>(views, std::span(&block, 1), fill, positions, offsets));
    // Only the two ordinary views are looked up, in their order.
    REQUIRE(fill.size() == 2);
    CHECK(fill[0].index == 5U);
    CHECK(fill[1].index == 6U);
    CHECK(positions == std::vector<size_t>{0, 2});
    // The lookup gives its ids; the expansion gives each view its own and the block the null ones.
    fill[0].id = VideoCommon::ImageViewId{90};
    fill[1].id = VideoCommon::ImageViewId{91};
    VideoCommon::ExpandViewLookups<View>(views, samplers, std::span<const VideoCommon::CompactTextureBlock>(&block, 1), fill, positions, offsets, view_ids, sampler_ids);
    CHECK(views[0].id == VideoCommon::ImageViewId{90});
    CHECK(views[2].id == VideoCommon::ImageViewId{91});
    CHECK(views[1].id == VideoCommon::NULL_IMAGE_VIEW_ID);
    CHECK(samplers[1] == VideoCommon::NULL_SAMPLER_ID);
    CHECK(samplers[0] == VideoCommon::SamplerId{41});
    CHECK(view_ids[1] == VideoCommon::NULL_IMAGE_VIEW_ID);
    // The descriptor of the element is made from the null view and the null sampler.
    std::vector<int> scratch;
    u32 made = 0, added = 0;
    (void)VideoCommon::PushCompactTextureBlock<int>(block, view_ids, sampler_ids, scratch,
        [&](VideoCommon::ImageViewId view, VideoCommon::SamplerId sampler, u32) {
            ++made;
            CHECK(view == VideoCommon::NULL_IMAGE_VIEW_ID);
            CHECK(sampler == VideoCommon::NULL_SAMPLER_ID);
            return std::pair<int, bool>{1, false};
        },
        [&](const int&) { ++added; });
    CHECK(made == 1);
    CHECK(added == 1);
}

// S13.35: a word of the index past the size its constant buffer is bound with is not read from the game's memory (the
// shader gets what the host's robust access gives): it reads zero, as a buffer that is not bound does.
TEST_CASE("An index word past the bound size of its constant buffer is not read", "[native-shader][buffer-texture-record]") {
    using Source = VideoCommon::IndexWordSource;
    // A buffer bound with 0x100 bytes: the last word starts at 0xfc.
    CHECK(VideoCommon::ClassifyIndexWord(true, 0x100, 0) == Source::Bound);
    CHECK(VideoCommon::ClassifyIndexWord(true, 0x100, 0xfc) == Source::Bound);
    CHECK(VideoCommon::ClassifyIndexWord(true, 0x100, 0xfd) == Source::PastBoundSize); // its last byte is outside
    CHECK(VideoCommon::ClassifyIndexWord(true, 0x100, 0x100) == Source::PastBoundSize);
    CHECK(VideoCommon::ClassifyIndexWord(true, 0x100, 0x4000) == Source::PastBoundSize);
    CHECK(VideoCommon::ClassifyIndexWord(true, 0, 0) == Source::PastBoundSize);         // bound with no bytes
    CHECK(VideoCommon::ClassifyIndexWord(true, 3, 0) == Source::PastBoundSize);
    CHECK(VideoCommon::ClassifyIndexWord(true, 4, 0) == Source::Bound);
    // An offset near 2^32 does not wrap into the buffer.
    CHECK(VideoCommon::ClassifyIndexWord(true, 0x100, 0xfffffffeU) == Source::PastBoundSize);
    CHECK(VideoCommon::ClassifyIndexWord(true, 0xffffffffU, 0xfffffffbU) == Source::Bound);
    CHECK(VideoCommon::ClassifyIndexWord(true, 0xffffffffU, 0xfffffffcU) == Source::PastBoundSize);
    // A buffer that is not bound is that case, whatever its size register holds.
    CHECK(VideoCommon::ClassifyIndexWord(false, 0x100, 0) == Source::NotBound);
    CHECK(VideoCommon::ClassifyIndexWord(false, 0, 0x4000) == Source::NotBound);
    // The log line tells the two apart.
    CHECK(std::string_view{VideoCommon::IndexWordSourceName(Source::NotBound)} == "is not bound");
    CHECK(std::string_view{VideoCommon::IndexWordSourceName(Source::PastBoundSize)} == "is read past the bound size");
    // Both are the one case of the limited line (S13c-B4): together they take its LIMIT lines.
    VideoCommon::SingleRecordWarnings warnings;
    u32 logged = 0;
    for (u32 draw = 0; draw < 20; ++draw) {
        const Source source = VideoCommon::ClassifyIndexWord(draw % 2 == 0, 0x100, 0x200);
        logged += warnings.TakeCbufUnbound(source != Source::Bound) ? 1 : 0;
    }
    CHECK(logged == VideoCommon::SingleRecordWarnings::LIMIT);
    CHECK_FALSE(warnings.TakeCbufUnbound(VideoCommon::ClassifyIndexWord(true, 0x100, 0x10) != Source::Bound));
}

TEST_CASE("An exclusion field outside the record is a defect of the program, not of the draw", "[native-shader][buffer-texture-record]") {
    using Outcome = VideoCommon::SingleRecordOutcome;
    RecordMemory memory;
    CHECK(ResolveRecord(memory, 0U, RecordSource({{30, 0xff, 1, false}}), kRecordBase, 0x1000).outcome == Outcome::InvalidExclusion);
    CHECK(ResolveRecord(memory, 0U, RecordSource({{33, 0xff, 1, false}}), kRecordBase, 0x1000).outcome == Outcome::InvalidExclusion);
    CHECK(ResolveRecord(memory, 0U, RecordSource({{28, 0xff, 1, false}}), kRecordBase, 0x1000).outcome != Outcome::InvalidExclusion);
    CHECK(std::string_view{VideoCommon::SingleRecordOutcomeName(Outcome::HandleOutsideLimits)} != "unknown");
}

TEST_CASE("Buffer texture descriptors retain field and query identity", "[native-shader]") {
    const bool different_field = GENERATE(false, true);
    class RootEnvironment final : public EmptyEnvironment {
    public:
        u32 ReadCbufValue(u32 bank, u32 offset) override {
            REQUIRE(bank == 0);
            if (offset == 0x518) return 40960;
            REQUIRE(offset == 0x51c);
            return 0;
        }
    } env;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block root{pool}, sample{pool}, exit{pool};
    root.AddBranch(&sample);
    root.AddBranch(&exit);
    sample.AddBranch(&exit);
    IR::IREmitter ir{root};
    const auto index = ir.GetReg(IR::Reg::R1);
    const auto pointer = ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x510U));
    const auto make_handle = [&](u32 field) {
        const auto relative = ir.IAdd(ir.IMul(index, ir.Imm32(160U)), ir.Imm32(field));
        const auto offset = ir.ISub(ir.IAdd(pointer, relative), ir.BitwiseAnd(pointer, ir.Imm32(0xfffffff0U)));
        const auto load = root.PrependNewInst(root.end(), IR::Opcode::LoadStorage64, {ir.Imm32(0U), offset});
        return IR::U32{ir.CompositeExtract(IR::Value{&*load}, 0)};
    };
    const auto first = make_handle(152);
    const auto second = different_field ? make_handle(144) : first;
    IR::TextureInstInfo flags{};
    flags.type.Assign(Shader::TextureType::Color2D);
    (void)ir.ImageSampleExplicitLod(first,
        ir.CompositeConstruct(ir.Imm32(0.0f), ir.Imm32(1.0f)), ir.Imm32(0.0f), {}, flags);
    const auto dimensions = ir.ImageQueryDimension(first, ir.Imm32(0U), ir.Imm1(true));
    ir.SetReg(IR::Reg::R5, IR::U32{ir.CompositeExtract(dimensions, 0)});
    const auto condition = ir.ConditionRef(ir.INotEqual(second, ir.Imm32(0U)));
    IR::IREmitter sample_ir{sample};
    (void)sample_ir.ImageSampleExplicitLod(second,
        sample_ir.CompositeConstruct(sample_ir.Imm32(0.0f), sample_ir.Imm32(1.0f)), sample_ir.Imm32(0.0f), {}, flags);
    IR::Program program;
    program.stage = Shader::Stage::Fragment;
    program.blocks = {&root, &sample, &exit};
    program.post_order_blocks = {&exit, &sample, &root};
    program.info.storage_buffers_descriptors.push_back({0, 0x510, 1, false});
    IR::AbstractSyntaxNode branch;
    branch.type = IR::AbstractSyntaxNode::Type::If;
    branch.data.if_node = {condition, &sample, &exit};
    program.syntax_list = {branch};
    Shader::HostTranslateInfo host;
    host.ApplyDescriptorLimitPolicy();
    host.support_buffer_texture_handles = true;
    REQUIRE_NOTHROW(Shader::Optimization::TexturePass(env, program, host));
    REQUIRE(program.info.texture_descriptors.size() == (different_field ? 3U : 2U));
    u32 primary{}, secondary{}, queries{};
    for (const auto& descriptor : program.info.texture_descriptors) {
        const auto& source = descriptor.buffer_source;
        if (!different_field && !source.width_query)
            REQUIRE(std::ranges::none_of(source.exclusions, [](const auto& guard) { return guard.mask != 0; }));
        if (source.width_query) { ++queries; REQUIRE(source.offset == 152); }
        else if (source.offset == 144) ++secondary;
        else { ++primary; REQUIRE(source.offset == 152); }
    }
    REQUIRE(primary == 1);
    REQUIRE(secondary == (different_field ? 1U : 0U));
    REQUIRE(queries == 1);
}


TEST_CASE("Native immediate high-word shifts form wrapped bit masks", "[native-shader]") {
    const u32 value = GENERATE(1U, 0x87654321U, 0xffffffffU);
    const std::array<Native, 2> input{{
        {{0xff057419, value, 0x00010e03, 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 shift : {0U, 1U, 10U, 31U, 32U, 33U, 63U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[3] = shift;
        machine.Execute(block);
        REQUIRE(machine.regs[5] == (value << (shift & 31)));
        REQUIRE(machine.regs[3] == shift);
    }
}


TEST_CASE("Native uniform right shifts preserve signedness bounds and aliases", "[native-shader]") {
    const bool signed_shift = GENERATE(false, true);
    const u32 distance = GENERATE(0U, 2U, 31U, 32U);
    const u32 destination = GENERATE(4U, 5U);
    const std::array<Native, 2> input{{
        {{0x3f007899U | (destination << 16), distance, signed_shift ? 0x08011404U : 0x08011604U, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 value : {0U, 1U, 0x7fffffffU, 0x80000000U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[220] = value;
        machine.Execute(block);
        const u32 expected = signed_shift ? static_cast<u32>(static_cast<s32>(value) >> std::min(distance, 31U)) :
            distance == 32 ? 0U : value >> distance;
        REQUIRE(machine.regs[216 + destination] == expected);
    }
}


TEST_CASE("Native extended uniform registers preserve independent carry state", "[native-shader]") {
    const auto ur = [](u32 index) { return 216U - (index / 16) * 16 + index % 16; };
    const std::array<Native, 5> input{{
        {{(4U << 24) | (16U << 16) | 0x7290U, 6, 0x0ff1e03f, 0}},
        {{(5U << 24) | (18U << 16) | 0x7290U, 7, 0x087fe43f, 0}},
        {{0x00007c02, 16, 0x08000f00, 0}},
        {{0x00017c02, 18, 0x08000f00, 0}},
        VertexTransform.back(),
    }};
    const std::array<u64, 6> values{{0, 1, 0xffffffffULL, 0x100000001ULL, 0x7fffffffffffffffULL, ~u64{0}}};
    for (u64 a : values) for (u64 b : values) for (u32 pattern : {0U, 0x15U, 0x7fU}) {
        ScalarNativeMachine machine;
        machine.regs[ur(4)] = static_cast<u32>(a);
        machine.regs[ur(5)] = static_cast<u32>(a >> 32);
        machine.regs[ur(6)] = static_cast<u32>(b);
        machine.regs[ur(7)] = static_cast<u32>(b >> 32);
        machine.regs[239] = 0x12345600U | pattern;
        machine.predicates = {true, false, true, false, false, true, false};
        const auto predicates = machine.predicates;
        ExecutePredicatedScalarNative(input, machine);
        REQUIRE(machine.regs[0] == static_cast<u32>(a + b));
        REQUIRE(machine.regs[1] == static_cast<u32>((a + b) >> 32));
        REQUIRE(machine.regs[ur(16)] == machine.regs[0]);
        REQUIRE(machine.regs[ur(18)] == machine.regs[1]);
        const bool carry = u64{static_cast<u32>(a)} + static_cast<u32>(b) >= 0x100000000ULL;
        REQUIRE(machine.regs[239] == ((0x12345600U | pattern) & ~0x40U) + (carry ? 0x40U : 0U));
        REQUIRE(machine.predicates == predicates);
    }
}


TEST_CASE("Native uniform register mapping covers each reserved bank", "[native-shader]") {
    const u32 target = GENERATE(0U, 14U, 16U, 18U, 30U, 32U, 46U, 48U, 60U, 62U);
    const u32 mapped = 216U - (target / 16) * 16 + target % 16;
    const std::array<Native, 3> input{{
        {{(4U << 24) | (target << 16) | 0x78a4U, 5, 0x0f8e023f, 0}},
        {{0x000a7c02, target, 0x08000f00, 0}},
        VertexTransform.back(),
    }};
    ScalarNativeMachine machine;
    machine.regs[220] = 0x12345678U;
    machine.predicates = {true, false, true, false, true, false, true};
    const auto predicates = machine.predicates;
    ExecutePredicatedScalarNative(input, machine);
    REQUIRE(machine.regs[mapped] == 0x12345678U * 5U);
    REQUIRE(machine.regs[10] == machine.regs[mapped]);
    REQUIRE(machine.predicates == predicates);
}


TEST_CASE("Native uniform constant pairs remain contiguous at bank boundaries", "[native-shader]") {
    const u32 target = GENERATE(14U, 16U, 30U, 32U, 46U, 48U, 60U);
    const auto ur = [](u32 index) { return 216U - (index / 16) * 16 + index % 16; };
    const std::array<Native, 2> input{{
        {{(target << 16) | 0x7ab9U, 0x00c04000, 0xa00, 0}},
        VertexTransform.back(),
    }};
    ScalarNativeMachine machine;
    for (u32 index = 0; index < 63; ++index) machine.regs[ur(index)] = 0xc0000000U + index;
    machine.regs[239] = 0x15;
    machine.predicates = {true, false, true, true, false, false, true};
    const auto predicates = machine.predicates;
    machine.constants[(u64{3} << 32) | 0x100] = 0x12345678;
    machine.constants[(u64{3} << 32) | 0x104] = 0x87654321;
    ExecutePredicatedScalarNative(input, machine);
    for (u32 index = 0; index < 63; ++index)
        REQUIRE(machine.regs[ur(index)] == (index == target ? 0x12345678U : index == target + 1 ? 0x87654321U : 0xc0000000U + index));
    REQUIRE(machine.regs[239] == 0x15);
    REQUIRE(machine.predicates == predicates);
}


TEST_CASE("Native extended uniform bank rejects overlapping general registers", "[native-shader]") {
    const u32 uniform = GENERATE(4U, 16U);
    const std::array<Native, 3> input{{
        {{0x00c87802, 1, 0xf00, 0}},
        {{(4U << 24) | (uniform << 16) | 0x78a4U, 5, 0x0f8e023f, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(static_cast<bool>(lowered) == (uniform == 4));
}


TEST_CASE("Native shared vector zero stores preserve their address and predicates", "[native-shader]") {
    const u32 width = GENERATE(5U, 6U);
    const u32 stride = GENERATE(0U, 1U, 3U);
    const bool active = GENERATE(false, true);
    const std::array<Native, 2> input{{
        {{(4U << 24) | 0x0388U, 0x000020ff, (width << 9) | (stride << 14), 0}},
        VertexTransform.back(),
    }};
    ScalarNativeMachine machine;
    machine.regs[4] = 16;
    machine.predicates = {active, true, false, true, false, false, true};
    const auto predicates = machine.predicates;
    const u32 address = (stride ? 16U << (stride + 1) : 16U) + 32;
    const u32 count = width == 5 ? 2 : 4;
    for (u32 offset = 0; offset < count + 2; ++offset) machine.shared[address - 4 + offset * 4] = 0xdeadbeef;
    ExecutePredicatedScalarNative(input, machine);
    for (u32 offset = 0; offset < count + 2; ++offset)
        REQUIRE(machine.shared.at(address - 4 + offset * 4) == (active && offset > 0 && offset <= count ? 0U : 0xdeadbeefU));
    REQUIRE(machine.regs[4] == 16);
    REQUIRE(machine.predicates == predicates);
}


TEST_CASE("Native conditional half ReLU keeps unclamped results when disabled", "[native-shader]") {
    const u32 condition = GENERATE(0U, 1U, 6U, 7U, 8U, 9U, 14U, 15U);
    const u32 destination = GENERATE(4U, 8U, 11U);
    const std::array<Native, 2> input{{
        {{(8U << 24) | (destination << 16) | 0x7831U, 0x3c003c00, 0x800bU | (condition << 23), 0}},
        VertexTransform.back(),
    }};
    for (bool enabled : {false, true}) for (u32 value : {0xbc003c00U, 0x3c00bc00U, 0xc000c000U, 0x7c00fc00U}) {
        ScalarNativeMachine machine;
        machine.regs[8] = value;
        machine.regs[11] = 0x3c003c00;
        machine.predicates = {true, false, true, false, false, true, false};
        if ((condition & 7) != 7) machine.predicates[condition & 7] = enabled;
        const auto predicates = machine.predicates;
        const bool clamp = ((condition & 7) == 7 ? true : enabled) != bool(condition & 8);
        u32 expected = 0;
        for (u32 half = 0; half < 2; ++half) {
            double result = DecodeTestHalf(static_cast<u16>(value >> (half * 16))) + 1.0;
            if (clamp) result = std::max(result, 0.0);
            expected |= u32{EncodeTestHalf(result)} << (half * 16);
        }
        ExecutePredicatedScalarNative(input, machine);
        REQUIRE(machine.regs[destination] == expected);
        REQUIRE(machine.predicates == predicates);
    }
}


TEST_CASE("Native scaled signed address chains retain low carry and shifted high bits", "[native-shader]") {
    const u32 shift = GENERATE(1U, 4U, 16U, 31U);
    const u32 destination = GENERATE(2U, 4U);
    const bool constant_high = GENERATE(false, true);
    const std::array<Native, 3> input{{
        {{(destination << 16) | 0x7211U, 2, 0x078800ffU | (shift << 11), 0}},
        {{((destination + 1) << 16) | (constant_high ? 0x7a11U : 0x7211U), constant_high ? 0x00c04000U : 3U, 0x020f06ffU | (shift << 11), 0}},
        VertexTransform.back(),
    }};
    for (u32 offset : {0U, 1U, 0x7fffffffU, 0x80000000U, 0xffffffffU})
        for (u64 base : std::array<u64, 4>{0, 0xffffffff, 0x12345678ffffffff, ~u64{0}}) {
            ScalarNativeMachine machine;
            machine.regs[0] = offset;
            machine.regs[2] = static_cast<u32>(base);
            machine.regs[3] = static_cast<u32>(base >> 32);
            machine.constants[(u64{3} << 32) | 0x100] = static_cast<u32>(base >> 32);
            machine.predicates = {true, false, true, true, false, true, false};
            auto predicates = machine.predicates;
            predicates[4] = u64{static_cast<u32>(offset << shift)} + static_cast<u32>(base) >= 0x100000000ULL;
            ExecutePredicatedScalarNative(input, machine);
            const u64 expected = base + (static_cast<u64>(static_cast<s64>(static_cast<s32>(offset))) << shift);
            REQUIRE(machine.regs[destination] == static_cast<u32>(expected));
            REQUIRE(machine.regs[destination + 1] == static_cast<u32>(expected >> 32));
            REQUIRE(machine.predicates == predicates);
        }
}


TEST_CASE("Native immediate wide multiply preserves signed products addends and aliases", "[native-shader]") {
    const u32 multiplier = GENERATE(0U, 1U, 16U, 0x80000000U, 0xffffffffU);
    const u32 destination = GENERATE(0U, 4U, 8U);
    const bool signed_product = GENERATE(false, true);
    const u32 guard = GENERATE(3U, 11U, 7U);
    const std::array<Native, 2> input{{
        {{(destination << 16) | (guard << 12) | 0x825U, multiplier, 0x078e0004U | (signed_product ? 0x200U : 0U), 0}},
        VertexTransform.back(),
    }};
    for (bool enabled : {false, true}) for (u32 a : {0U, 1U, 0x7fffffffU, 0x80000000U, 0xffffffffU})
        for (u64 addend : {0ULL, 0xffffffffULL, 0x12345678ffffffffULL, ~0ULL}) {
            ScalarNativeMachine machine;
            machine.regs[0] = a;
            machine.regs[4] = static_cast<u32>(addend);
            machine.regs[5] = static_cast<u32>(addend >> 32);
            machine.predicates = {true, false, true, enabled, false, true, false};
            const auto predicates = machine.predicates;
            const u64 before = machine.regs[destination] | (u64{machine.regs[destination + 1]} << 32);
            const bool active = ((guard & 7) == 7 ? true : enabled) != bool(guard & 8);
            const u64 product = signed_product ? static_cast<u64>(s64{static_cast<s32>(a)} * static_cast<s32>(multiplier)) : u64{a} * multiplier;
            ExecutePredicatedScalarNative(input, machine);
            REQUIRE((machine.regs[destination] | (u64{machine.regs[destination + 1]} << 32)) == (active ? product + addend : before));
            REQUIRE(machine.predicates == predicates);
        }
}


TEST_CASE("Native general registers below the used uniform slots remain available", "[native-shader]") {
    const u32 destination = GENERATE(216U, 217U, 218U, 219U, 220U);
    const std::array<Native, 3> input{{
        {{(destination << 16) | 0x7802U, 0x12345678, 0xf00, 0}},
        {{(4U << 24) | (4U << 16) | 0x78a4U, 5, 0x0f8e023f, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(static_cast<bool>(lowered) == (destination < 220));
    if (!lowered) return;
    ScalarNativeMachine machine;
    machine.regs[220] = 7;
    ExecutePredicatedScalarNative(input, machine);
    REQUIRE(machine.regs[destination] == 0x12345678);
    REQUIRE(machine.regs[220] == 35);
}


TEST_CASE("Native shadowed high registers preserve borrowed values across guarded ReLU", "[native-shader]") {
    const u32 guard = GENERATE(0U, 6U, 8U, 14U, 7U);
    const std::array<Native, 5> input{{
        {{0x00047882, 3, 0, 0}},
        {{0x00f67802, 0xbc00c000, 0xf00, 0}},
        {{0x00f77802, 0x3c003c00, 0xf00, 0}},
        {{(246U << 24) | (246U << 16) | (guard << 12) | 0x831U, 0x3c003c00, 0x038080f7, 0}},
        VertexTransform.back(),
    }};
    for (bool enabled : {false, true}) {
        ScalarNativeMachine machine;
        for (u32 reg = 0; reg < 220; ++reg) machine.regs[reg] = reg * 0x10101;
        machine.predicates = {enabled, true, false, true, false, true, enabled};
        const auto predicates = machine.predicates;
        const auto original = machine.regs;
        ExecutePredicatedScalarNative(input, machine, true);
        const bool active = ((guard & 7) == 7 ? true : enabled) != bool(guard & 8);
        REQUIRE(machine.regs[502] == (active ? 0U : 0xbc00c000U));
        REQUIRE(machine.regs[503] == 0x3c003c00);
        REQUIRE(machine.regs[220] == 3);
        for (u32 reg = 0; reg < 220; ++reg) REQUIRE(machine.regs[reg] == original[reg]);
        REQUIRE(machine.predicates == predicates);
    }
}


TEST_CASE("Native bitwise LUTs preserve all input bits and aliases", "[native-shader]") {
    const u32 lut = GENERATE(0x3cU, 0x78U, 0x30U, 0xf4U);
    const u32 destination = GENERATE(0U, 1U, 2U, 3U);
    const std::array<Native, 2> input{{
        {{(destination << 16) | 0x7212U, 1, 0x078e0002U | (lut << 8), 0}}, VertexTransform.back(),
    }};
    for (u32 a : {0U, 0xffffffffU, 0xaaaa5555U}) for (u32 b : {0U, 0xffffffffU, 0x13579bdfU})
        for (u32 c : {0U, 0xffffffffU, 0x2468ace0U}) {
            ScalarNativeMachine machine;
            machine.regs[0] = a; machine.regs[1] = b; machine.regs[2] = c;
            ExecutePredicatedScalarNative(input, machine);
            u32 expected = 0;
            for (u32 bit = 0; bit < 32; ++bit) {
                const u32 index = (((a >> bit) & 1) << 2) | (((b >> bit) & 1) << 1) | ((c >> bit) & 1);
                expected |= ((lut >> index) & 1) << bit;
            }
            REQUIRE(machine.regs[destination] == expected);
        }
}


TEST_CASE("Native high address shifts retain both words and the carry predicate", "[native-shader]") {
    const u32 shift = GENERATE(1U, 4U, 16U, 31U);
    const u32 carry = GENERATE(1U, 7U, 9U, 15U);
    const u32 destination = GENERATE(0U, 2U, 3U, 4U);
    const bool constant = GENERATE(false, true);
    const std::array<Native, 2> input{{
        {{(destination << 16) | (constant ? 0x7a11U : 0x7211U), constant ? 0x00c04000U : 3U, 0x000f0402U | (shift << 11) | (carry << 23), 0}}, VertexTransform.back(),
    }};
    for (u64 value : {0ULL, 0x12345678abcdef01ULL, 0x80000000ffffffffULL, ~0ULL})
        for (u32 base : {0U, 1U, 0xffffffffU}) for (bool enabled : {false, true}) {
            ScalarNativeMachine machine;
            machine.regs[0] = static_cast<u32>(value);
            machine.regs[2] = static_cast<u32>(value >> 32);
            machine.regs[3] = base;
            machine.constants[(u64{3} << 32) | 0x100] = base;
            machine.predicates = {true, enabled, false, true, false, true, false};
            const auto predicates = machine.predicates;
            const bool increment = ((carry & 7) == 7 ? true : enabled) != bool(carry & 8);
            const u32 expected = static_cast<u32>((value << shift) >> 32) + base + static_cast<u32>(increment);
            ExecutePredicatedScalarNative(input, machine);
            REQUIRE(machine.regs[destination] == expected);
            REQUIRE(machine.predicates == predicates);
        }
}


TEST_CASE("Native unsigned halfword global loads preserve addresses and ignore descriptors", "[native-shader]") {
    const bool shadow = GENERATE(false, true);
    const u32 guard = GENERATE(0U, 8U, 7U);
    const u32 destination = shadow ? 246U : 4U, pointer = shadow ? 250U : 2U;
    const std::array<Native, 2> input{{
        {{(pointer << 24) | (destination << 16) | (guard << 12) | 0x981U, 6, 0x0c1e1500, 0}}, VertexTransform.back(),
    }};
    for (bool enabled : {false, true}) for (u64 address : {0x12345002ULL, 0x12345678abcdef02ULL}) {
        ScalarNativeMachine machine;
        const auto guest = [&](u32 reg) { return shadow ? reg + 256 : reg; };
        machine.regs[guest(pointer)] = static_cast<u32>(address);
        machine.regs[guest(pointer + 1)] = static_cast<u32>(address >> 32);
        machine.regs[guest(destination)] = 0xdeadbeef;
        machine.regs[222] = 0x11111111; machine.regs[223] = 0x22222222;
        machine.global[address] = 0xabcd8765;
        machine.predicates = {enabled, true, false, true, false, true, false};
        const auto predicates = machine.predicates;
        ExecutePredicatedScalarNative(input, machine, shadow);
        const bool active = ((guard & 7) == 7 ? true : enabled) != bool(guard & 8);
        REQUIRE(machine.regs[guest(destination)] == (active ? 0x8765U : 0xdeadbeefU));
        REQUIRE(machine.regs[guest(pointer)] == static_cast<u32>(address));
        REQUIRE(machine.regs[guest(pointer + 1)] == static_cast<u32>(address >> 32));
        REQUIRE(machine.regs[222] == 0x11111111);
        REQUIRE(machine.regs[223] == 0x22222222);
        REQUIRE(machine.predicates == predicates);
    }
}


TEST_CASE("Native immediate high address shifts preserve signed and unsigned extensions", "[native-shader]") {
    const u32 shift = GENERATE(1U, 4U, 31U);
    const bool sign = GENERATE(false, true);
    const u32 destination = GENERATE(0U, 4U);
    const u32 base = GENERATE(0U, 0x20U, 0xffffffffU);
    const std::array<Native, 2> input{{
        {{(destination << 16) | 0x7811U, base, 0x078f00ffU | (shift << 11) | (sign ? 0x200U : 0U), 0}}, VertexTransform.back(),
    }};
    for (u32 value : {0U, 1U, 0x7fffffffU, 0x80000000U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[0] = value;
        const u32 high = sign ? static_cast<u32>(static_cast<s32>(value) >> (32 - shift)) : value >> (32 - shift);
        ExecutePredicatedScalarNative(input, machine);
        REQUIRE(machine.regs[destination] == high + base);
    }
}


TEST_CASE("Native local spills retain dynamic byte addresses offsets and predication", "[native-shader]") {
    const u32 displacement = GENERATE(0U, 4U, 12U);
    const u32 guard = GENERATE(0U, 8U, 7U);
    const bool last_use = GENERATE(false, true);
    const std::array<Native, 3> input{{
        {{(1U << 24) | (guard << 12) | 0x387U, (displacement << 8) | 4U, 0x00100800, 0}},
        {{(1U << 24) | (5U << 16) | 0x7983U, displacement << 8, last_use ? 0x00300800U : 0x00100800U, 0}},
        VertexTransform.back(),
    }};
    for (bool active : {false, true}) for (u32 base : {0U, 16U, 32U}) {
        ScalarNativeMachine machine;
        machine.regs[1] = base;
        machine.regs[4] = 0x1234abcd;
        machine.predicates = {active, true, false, true, false, true, false};
        const auto predicates = machine.predicates;
        for (u32 word = 0; word < 16; ++word) machine.local[word] = 0xdeadbeef;
        const bool enabled = ((guard & 7) == 7 ? true : active) != bool(guard & 8);
        ExecutePredicatedScalarNative(input, machine, false, 64);
        REQUIRE(machine.regs[5] == (enabled ? 0x1234abcdU : 0xdeadbeefU));
        REQUIRE(machine.regs[1] == base);
        for (u32 word = 0; word < 16; ++word)
            REQUIRE(machine.local.at(word) == (enabled && word == (base + displacement) / 4 ? 0x1234abcdU : 0xdeadbeefU));
        REQUIRE(machine.predicates == predicates);
    }
}


TEST_CASE("Native uniform subtrahends preserve modular results and execution guards", "[native-shader]") {
    const u32 destination = GENERATE(0U, 4U);
    const u32 guard = GENERATE(0U, 8U, 7U);
    const std::array<Native, 2> input{{
        {{(destination << 16) | (guard << 12) | 0xc10U, 0x80000006, 0x0fffe0ff, 0}}, VertexTransform.back(),
    }};
    for (u32 a : {0U, 1U, 0x80000000U, 0xffffffffU}) for (u32 b : {0U, 1U, 0x80000000U, 0xffffffffU})
        for (bool enabled : {false, true}) {
            ScalarNativeMachine machine;
            machine.regs[0] = a; machine.regs[222] = b;
            machine.predicates = {enabled, true, false, true, false, true, false};
            const auto predicates = machine.predicates;
            const u32 before = machine.regs[destination];
            const bool active = ((guard & 7) == 7 ? true : enabled) != bool(guard & 8);
            ExecutePredicatedScalarNative(input, machine);
            REQUIRE(machine.regs[destination] == (active ? a - b : before));
            REQUIRE(machine.regs[222] == b);
            REQUIRE(machine.predicates == predicates);
        }
}


TEST_CASE("Native hyperbolic tangent retains its function modifiers and execution guard", "[native-shader]") {
    const u32 destination = GENERATE(0U, 4U);
    const u32 guard = GENERATE(0U, 8U, 7U);
    const bool negate = GENERATE(false, true), absolute = GENERATE(false, true);
    const std::array<Native, 2> input{{
        {{(destination << 16) | (guard << 12) | 0x308U, (negate ? 0x80000000U : 0U) | (absolute ? 0x40000000U : 0U), 0x2400, 0}}, VertexTransform.back(),
    }};
    for (bool enabled : {false, true}) for (u32 bits : {0U, 0x80000000U, 1U, 0x80000001U, 0x3dcccccdU, 0xbf000000U, 0x40000000U, 0x41200000U, 0x7f800000U, 0xff800000U, 0x7fc12345U}) {
        ScalarNativeMachine machine;
        machine.regs[0] = bits;
        machine.predicates = {enabled, true, false, true, false, true, false};
        const auto predicates = machine.predicates;
        const u32 before = machine.regs[destination];
        const bool active = ((guard & 7) == 7 ? true : enabled) != bool(guard & 8);
        float value = std::bit_cast<float>(bits);
        if (absolute) value = std::abs(value);
        if (negate) value = -value;
        ExecutePredicatedScalarNative(input, machine);
        if (!active) REQUIRE(machine.regs[destination] == before);
        else if (std::isnan(value)) REQUIRE(std::isnan(std::bit_cast<float>(machine.regs[destination])));
        else REQUIRE(machine.regs[destination] == std::bit_cast<u32>(std::tanh(value)));
        REQUIRE(machine.predicates == predicates);
    }
}


TEST_CASE("Native packed half comparisons detect infinity and NaN independently", "[native-shader]") {
    const u32 destination = GENERATE(0U, 4U);
    const bool immediate = GENERATE(false, true);
    const std::array<Native, 2> input{{
        {{(destination << 16) | (immediate ? 0x7433U : 0x7233U), immediate ? 0x7c007c00U : 1U, 0x0380a200, 0}}, VertexTransform.back(),
    }};
    const std::array<u32, 9> halves{{0, 1, 0x3c00, 0xbc00, 0x7bff, 0x7c00, 0xfc00, 0x7c01, 0xfe00}};
    for (u32 low : halves) for (u32 high : halves) {
        ScalarNativeMachine machine;
        machine.regs[0] = low | (high << 16);
        machine.regs[1] = 0x7c007c00;
        machine.predicates = {true, false, true, false, true, false, true};
        const auto predicates = machine.predicates;
        const u32 expected = ((low & 0x7fff) >= 0x7c00 ? 0xffffU : 0U) | ((high & 0x7fff) >= 0x7c00 ? 0xffff0000U : 0U);
        ExecutePredicatedScalarNative(input, machine);
        REQUIRE(machine.regs[destination] == expected);
        REQUIRE(machine.predicates == predicates);
    }
}


TEST_CASE("Native uniform reciprocal uses the uniform source and preserves both register banks", "[native-shader]") {
    const u32 guard = GENERATE(0U, 8U, 7U);
    const bool negate = GENERATE(false, true), absolute = GENERATE(false, true);
    const std::array<Native, 2> input{{
        {{(4U << 16) | (guard << 12) | 0xd08U, 4U | (negate ? 0x80000000U : 0U) | (absolute ? 0x40000000U : 0U), 0x08001000, 0}}, VertexTransform.back(),
    }};
    for (bool enabled : {false, true}) for (u32 bits : {0U, 0x80000000U, 0x3f800000U, 0xbf800000U, 0x40000000U, 0x7f800000U, 0xff800000U}) {
        ScalarNativeMachine machine;
        machine.regs[220] = bits;
        machine.regs[4] = 0x12345678;
        machine.predicates = {enabled, true, false, true, false, true, false};
        const auto predicates = machine.predicates;
        float value = std::bit_cast<float>(bits);
        if (absolute) value = std::abs(value);
        if (negate) value = -value;
        const bool active = ((guard & 7) == 7 ? true : enabled) != bool(guard & 8);
        ExecutePredicatedScalarNative(input, machine);
        REQUIRE(machine.regs[4] == (active ? std::bit_cast<u32>(1.0f / value) : 0x12345678U));
        REQUIRE(machine.regs[220] == bits);
        REQUIRE(machine.predicates == predicates);
    }
}


TEST_CASE("Native low-word logical right shifts preserve bounds aliases and guards", "[native-shader]") {
    const u32 shift = GENERATE(0U, 1U, 8U, 16U, 31U, 32U);
    const u32 destination = GENERATE(0U, 4U);
    const u32 guard = GENERATE(0U, 8U, 7U);
    const std::array<Native, 2> input{{
        {{(4U << 24) | (destination << 16) | (guard << 12) | 0x819U, shift, 0x16ff, 0}}, VertexTransform.back(),
    }};
    for (u32 value : {0U, 1U, 0x80000000U, 0xffffffffU, 0x12345678U}) for (bool enabled : {false, true}) {
        ScalarNativeMachine machine;
        machine.regs[4] = value;
        machine.predicates = {enabled, true, false, true, false, true, false};
        const auto predicates = machine.predicates;
        const u32 before = machine.regs[destination];
        const bool active = ((guard & 7) == 7 ? true : enabled) != bool(guard & 8);
        ExecutePredicatedScalarNative(input, machine);
        REQUIRE(machine.regs[destination] == (active ? shift == 32 ? 0U : value >> shift : before));
        REQUIRE(machine.predicates == predicates);
    }
}


TEST_CASE("Overlapping storage descriptors share their virtual bytes across physical gaps", "[native-gpu][storage-ranges]") {
    const bool reverse = GENERATE(false, true);
    std::array<VideoCommon::StorageAddressRange, 4> ranges{{
        {0x1000, 0x1800}, {0x2400, 0x1000}, {0x3300, 0x100}, {0x3400, 0x1000},
    }};
    if (reverse) std::reverse(ranges.begin(), ranges.end());
    const auto groups = VideoCommon::GroupStorageRanges(ranges);
    REQUIRE(groups.size() == 2);
    REQUIRE(groups[0].address == 0x1000);
    REQUIRE(groups[0].end == 0x3400);
    REQUIRE(groups[0].members.size() == 3);
    REQUIRE(groups[1].address == 0x3400);
    REQUIRE(groups[1].end == 0x4400);
    const auto physical = [](u64 address) { return address < 0x2200 ? 0x8000 + address - 0x1000 : 0x20000 + address - 0x2200; };
    std::vector<u8> actual(0x30000, 0xa5);
    for (u64 address = 0x1000; address < 0x4400; ++address) actual[physical(address)] = static_cast<u8>(address % 251);
    auto expected = actual;
    std::vector<std::vector<u8>> gathered;
    for (const auto& group : groups) {
        auto& data = gathered.emplace_back(static_cast<size_t>(group.end - group.address));
        for (u64 address = group.address; address < group.end; ++address) data[address - group.address] = actual[physical(address)];
    }
    const auto view = [&](u64 address) -> std::span<u8> {
        const auto index = static_cast<size_t>(std::find_if(ranges.begin(), ranges.end(), [&](const auto& range) { return range.address == address; }) - ranges.begin());
        for (size_t group = 0; group < groups.size(); ++group)
            if (std::find(groups[group].members.begin(), groups[group].members.end(), index) != groups[group].members.end())
                return std::span{gathered[group]}.subspan(address - groups[group].address, ranges[index].size);
        throw std::logic_error("missing storage view");
    };
    view(0x1000)[0x1500] = 0x42;
    expected[physical(0x2500)] = 0x42;
    REQUIRE(view(0x2400)[0x100] == 0x42);
    view(0x2400)[0x101] = 0x37;
    expected[physical(0x2501)] = 0x37;
    REQUIRE(view(0x1000)[0x1501] == 0x37);
    view(0x3400)[0x10] = 0xe3;
    expected[physical(0x3410)] = 0xe3;
    for (size_t i = 0; i < groups.size(); ++i)
        for (u64 address = groups[i].address; address < groups[i].end; ++address)
            actual[physical(address)] = gathered[i][address - groups[i].address];
    REQUIRE(actual == expected);
}


TEST_CASE("Storage range grouping handles nested views null bindings and address overflow", "[native-gpu][storage-ranges]") {
    const std::array<VideoCommon::StorageAddressRange, 5> ranges{{
        {0x1000, 0x4000}, {0x2000, 0x100}, {0x4f00, 0x200}, {0, 0x1000}, {0x9000, 0},
    }};
    const auto groups = VideoCommon::GroupStorageRanges(ranges);
    REQUIRE(groups.size() == 1);
    REQUIRE(groups[0].address == 0x1000);
    REQUIRE(groups[0].end == 0x5100);
    REQUIRE(groups[0].members.size() == 3);
    const std::array<VideoCommon::StorageAddressRange, 1> invalid{{{~u64{0} - 1, 4}}};
    REQUIRE_THROWS_AS(VideoCommon::GroupStorageRanges(invalid), std::overflow_error);
}


TEST_CASE("Native 2D gradients preserve selected RG channels and derivative order", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x1a1a1b6c, 0x21c00810, 0x001e03ff, 0x000f4600}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == 7);
    REQUIRE(Shader::Maxwell::Instruction{lowered.instructions.front()}.Pred().index == 1);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{};
    std::vector<u32> writes;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageGradient) {
            REQUIRE(inst.Arg(0).U32() == 32);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color2D);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().num_derivatives.Value() == 2);
            for (u32 component = 0; component < 2; ++component)
                REQUIRE(inst.Arg(1).Inst()->Arg(component).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{26 + component});
            for (u32 component = 0; component < 4; ++component)
                REQUIRE(inst.Arg(2).Inst()->Arg(component).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{16 + component});
            ++samples;
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    REQUIRE(writes == std::vector<u32>{26, 27});
}


TEST_CASE("Native gradient samples retain nonconsecutive channel pairs across descriptor banks", "[native-shader]") {
    const bool mixed = GENERATE(false, true);
    std::vector<Native> input;
    if (mixed) input.push_back(Native{{0x03027b6f, 0x00800800, 0x000003ff, 0}});
    input.push_back(Native{{0x02020b6c, 0x21c00010, 0x041e0f14, 0x000f4200}});
    input.push_back(VertexTransform.back());
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<u32> writes;
    u32 samples{}, handles{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::GetCbufU32) {
            REQUIRE(inst.Arg(0).U32() == 7);
            REQUIRE(inst.Arg(1).U32() == 0);
            ++handles;
        }
        if (inst.GetOpcode() == (mixed ? IR::Opcode::BindlessImageGradient : IR::Opcode::BoundImageGradient)) {
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color2D);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().num_derivatives.Value() == 2);
            ++samples;
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    REQUIRE(handles == (mixed ? 1U : 0U));
    REQUIRE(writes.size() >= 4);
    REQUIRE(std::vector<u32>(writes.end() - 4, writes.end()) == std::vector<u32>{2, 3, 20, 21});
}


TEST_CASE("Native predicated mixed-bank sampling defines its scratch descriptor on both paths", "[native-shader]") {
    const bool cube = GENERATE(false, true);
    const std::array<Native, 3> input{{
        {{0x03027b6f, 0x01c00800, 0x000003ff, 0}},
        {{0x04100b60, cube ? 0x70c00808U : 0x30c00808U, 0x049e03ff, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    u32 descriptors{}, samples{};
    for (const auto instruction : lowered.instructions) {
        if ((instruction >> 48) == 0x4c98) {
            REQUIRE(((instruction >> 16) & 15) == 7);
            ++descriptors;
        }
        if ((instruction >> 56) == 0xde) {
            REQUIRE(((instruction >> 16) & 15) == 0);
            ++samples;
        }
    }
    REQUIRE(descriptors == 1);
    REQUIRE(samples == 1);
}


TEST_CASE("Native biased samples preserve XY bias and selected output channels", "[native-shader]") {
    const bool mixed = GENERATE(false, true);
    const u32 mask = GENERATE(1U, 5U, 15U);
    std::vector<Native> input;
    if (mixed) input.push_back({{0x03027b6f, 0x00c00800, 0x000003ff, 0}});
    input.push_back({{0x00307b60, 0x31c00606, 0x011e0000U | (mask << 8) | (mask == 15 ? 52U : 255U), 0}});
    input.push_back(VertexTransform.back());
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() != (mixed ? IR::Opcode::BindlessImageSampleImplicitLod : IR::Opcode::BoundImageSampleImplicitLod)) continue;
        REQUIRE(inst.Flags<IR::TextureInstInfo>().has_bias.Value() == 1);
        REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color2D);
        const auto* coords = inst.Arg(1).Inst();
        REQUIRE(coords->Arg(0).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{0});
        REQUIRE(coords->Arg(1).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{1});
        REQUIRE(inst.Arg(2).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{mixed ? 249U : 6U});
        ++samples;
    }
    REQUIRE(samples == 1);
}


TEST_CASE("Native scalar texture samples read their descriptor from the uniform bank", "[native-shader]") {
    const u32 mask = GENERATE(1U, 3U, 5U, 6U, 7U, 15U);
    const u32 count = std::popcount(mask);
    const std::array<Native, 2> input{{{{mask == 1 ? 0x1e097f60U : 0x1e087f60U,
        0x30000409, 0x081e0000U | (mask << 8) | (count > 2 ? 12U : 255U), 0x000f4200}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{};
    std::vector<u32> components;
    std::vector<std::pair<u32, u32>> copies;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::CompositeExtractF32x4) components.push_back(inst.Arg(1).U32());
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister) {
            const u32 from = static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg());
            if (from >= 250 && from <= 253 && static_cast<u32>(inst.Arg(0).Reg()) < 216)
                copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), from);
        }
        if (inst.GetOpcode() != IR::Opcode::BindlessImageSampleImplicitLod) continue;
        REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{220});
        REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color2D);
        REQUIRE(inst.Arg(1).Inst()->Arg(0).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{250});
        REQUIRE(inst.Arg(1).Inst()->Arg(1).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{251});
        ++samples;
    }
    REQUIRE(samples == 1);
    std::vector<u32> expected_components;
    std::vector<std::pair<u32, u32>> expected_copies;
    for (u32 channel = 0; channel < 4; ++channel) if (mask & (1U << channel)) expected_components.push_back(channel);
    for (u32 i = 0; i < count; ++i) expected_copies.emplace_back(i < 2 ? (mask == 1 ? 9U : 8U) + i : 12U + i - 2, 250 + i);
    REQUIRE(components == expected_components);
    REQUIRE(copies == expected_copies);
}


TEST_CASE("Native fused multiply-add reads a uniform multiplier or addend", "[native-shader]") {
    const bool uniform_addend = GENERATE(false, true);
    const std::array<Native, 5> input{{
        VertexTransform.front(),
        {{0x00047882, 0x40400000, 0, 0}},
        {{uniform_addend ? 0x00007e23U : 0x00007c23U, 4, 0x08010001, 0}},
        {{0xff007322, 0x00007000, 0x000000ff, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    REQUIRE(EvaluateVertex(block, {8, 4}, {}) == std::array<float, 2>{uniform_addend ? 35.0f : 28.0f, 0});
    REQUIRE(EvaluateVertex(block, {-2, 5}, {}) == std::array<float, 2>{uniform_addend ? -7.0f : -1.0f, 0});
}


TEST_CASE("Native implicit cube samples preserve split RGB output and XYZ coordinates", "[native-shader]") {
    const bool mixed = GENERATE(false, true);
    std::vector<Native> input;
    if (mixed) input.push_back({{0x03027b6f, 0x01c00800, 0x000003ff, 0}});
    input.push_back({{0x06027b60, 0x70800c02, 0x041e0706, 0x000f4400}});
    input.push_back(VertexTransform.back());
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() != (mixed ? IR::Opcode::BindlessImageSampleImplicitLod : IR::Opcode::BoundImageSampleImplicitLod)) continue;
        REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorCube);
        for (u32 i = 0; i < 3; ++i)
            REQUIRE(inst.Arg(1).Inst()->Arg(i).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{(mixed ? 252U : 250U) + i});
        ++samples;
    }
    REQUIRE(samples == 1);
}


TEST_CASE("Native two-channel samples retain disjoint component masks and separate coordinates", "[native-shader]") {
    const bool mixed = GENERATE(false, true);
    const u32 mask = GENERATE(5U, 6U);
    const bool zero_lod = GENERATE(false, true);
    std::vector<Native> input;
    if (mixed) input.push_back({{0x03027b6f, 0x01c00800, 0x000003ff, 0}});
    input.push_back({{0x03047b60, 0x3140120f, 0x041e00ffU | (mask << 8) | (zero_lod ? 0x00800000U : 0), 0}});
    input.push_back(VertexTransform.back());
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{};
    std::vector<u32> components;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == (zero_lod ? (mixed ? IR::Opcode::BindlessImageSampleExplicitLod : IR::Opcode::BoundImageSampleExplicitLod) :
                                                  (mixed ? IR::Opcode::BindlessImageSampleImplicitLod : IR::Opcode::BoundImageSampleImplicitLod))) {
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color2D);
            ++samples;
        }
        if (inst.GetOpcode() == IR::Opcode::CompositeExtractF32x4) components.push_back(inst.Arg(1).U32());
    }
    REQUIRE(samples == 1);
    REQUIRE(components == std::vector<u32>{mask == 5 ? 0U : 1U, 2U});
}


TEST_CASE("Native unsigned 32-bit conversion preserves nearest and toward-zero rounding", "[native-shader]") {
    const bool truncate = GENERATE(false, true);
    const std::array<Native, 2> input{{{{0x00157245, 5, truncate ? 0x0020d000U : 0x00201000U, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<u32> values{0, 1, 0xffffffffU};
    for (u32 bit = 1; bit < 32; ++bit) {
        const u32 power = 1U << bit;
        values.insert(values.end(), {power - 1, power, power + 1});
        if (bit >= 24) {
            const u32 half = 1U << (bit - 24);
            values.insert(values.end(), {power + half - 1, power + half, power + half + 1});
        }
    }
    u32 random = 0x19eab374;
    for (u32 i = 0; i < 1024; ++i) {
        random ^= random << 13; random ^= random >> 17; random ^= random << 5;
        values.push_back(random);
    }
    for (const u32 value : values) {
        float expected = static_cast<float>(value);
        if (truncate && static_cast<double>(expected) > static_cast<double>(value))
            expected = std::nextafter(expected, -std::numeric_limits<float>::infinity());
        ScalarNativeMachine machine;
        machine.regs[5] = value;
        machine.Execute(block);
        REQUIRE(machine.regs[21] == std::bit_cast<u32>(expected));
    }
}


TEST_CASE("Native texture samples retain packed signed offsets and consecutive coordinates", "[native-shader]") {
    const bool mixed = GENERATE(false, true);
    const bool zero_lod = GENERATE(false, true);
    std::vector<Native> input;
    if (mixed) input.push_back({{0x03027b6f, 0x01c00800, 0x000003ff, 0}});
    input.push_back({{0x0c0e7b60, 0x33812005, 0x001e11ffU | (zero_lod ? 0x00800000U : 0), 0}});
    input.push_back(VertexTransform.back());
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() != (zero_lod ? (mixed ? IR::Opcode::BindlessImageSampleExplicitLod : IR::Opcode::BoundImageSampleExplicitLod) :
                                                   (mixed ? IR::Opcode::BindlessImageSampleImplicitLod : IR::Opcode::BoundImageSampleImplicitLod))) continue;
        for (u32 i = 0; i < 2; ++i) {
            REQUIRE(inst.Arg(1).Inst()->Arg(i).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{12 + i});
            const auto* offset = inst.Arg(3).Inst()->Arg(i).Inst();
            REQUIRE(offset->GetOpcode() == IR::Opcode::BitFieldSExtract);
            REQUIRE(offset->Arg(1).U32() == 4 * i);
            REQUIRE(offset->Arg(2).U32() == 4);
            REQUIRE(offset->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{mixed ? 249U : 5U});
        }
        ++samples;
    }
    REQUIRE(samples == 1);
}


TEST_CASE("Native uniform bitwise logic preserves separate predicate banks and discarded destinations", "[native-shader]") {
    const u32 output = GENERATE(0U, 1U, 2U, 3U, 4U, 5U, 6U);
    const u32 destination = GENERATE(5U, 63U);
    const std::array<Native, 2> input{{
        {{0x04007892U | (destination << 16), 1, 0x0f80c03fU | (output << 17), 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 bank : {0U, 0x2aU, 0x55U, 0x7fU}) for (u32 value : {0U, 1U, 2U, 3U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[220] = value;
        machine.regs[239] = bank;
        for (u32 p = 0; p < 7; ++p) machine.predicates[p] = (p & 1) != 0;
        const auto ordinary = machine.predicates;
        machine.Execute(block);
        const u32 bit = 1U << (6 - output);
        REQUIRE(machine.regs[239] == ((bank & ~bit) | ((value & 1) ? bit : 0U)));
        REQUIRE(machine.predicates == ordinary);
        REQUIRE(machine.regs[220] == value);
        if (destination != 63) REQUIRE(machine.regs[221] == (value & 1));
    }
}


TEST_CASE("Native scaled multiplication preserves captured power-of-two scales (main integration coverage)", "[native-shader]") {
    std::array<Native, 4> input{{
        VertexTransform.front(),
        {{0x00007220, 0x00000001, 0x00310000, 0}},
        {{0xff007322, 0x00007000, 0x000000ff, 0}},
        VertexTransform.back(),
    }};
    const u32 scale = GENERATE(2U, 3U, 4U, 5U, 6U);
    input[1].words[2] = (scale << 20) | 0x10000;
    const float factor = scale == 2 ? 0.25f : scale == 3 ? 0.5f : scale == 5 ? 2.0f : scale == 6 ? 4.0f : 1.0f;
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.ALD(lowered.instructions[0]);
    visitor.FMUL_reg(lowered.instructions[1]);
    visitor.AST(lowered.instructions[2]);
    REQUIRE(EvaluateVertex(block, {8, 4}, {}) == std::array<float, 2>{32 * factor, 0});
    REQUIRE(EvaluateVertex(block, {-2, 3}, {}) == std::array<float, 2>{-6 * factor, 0});
}


TEST_CASE("Native register-to-predicate writes only masked predicate bits (main integration coverage)", "[native-shader]") {
    const u32 byte = GENERATE(0U, 1U, 2U, 3U);
    const std::array<Native, 2> source{{{{0x05007804, 7, byte << 12, 0x000fe200}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(source);
    REQUIRE(lowered);
    REQUIRE(Shader::Maxwell::Decode(lowered.instructions[0]) == Shader::Maxwell::Opcode::R2P_imm);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.R2P_imm(lowered.instructions[0]);
    for (u32 value = 0; value < 128; ++value) {
        std::array<bool, 7> predicates{true, false, true, false, true, false, true};
        std::unordered_map<const IR::Inst*, u32> values;
        const auto get = [&](const IR::Value& v) -> u32 {
            if (!v.IsImmediate()) return values.at(v.Inst());
            return v.Type() == IR::Type::U1 ? static_cast<u32>(v.U1()) : v.U32();
        };
        for (const auto& inst : block.Instructions()) {
            const auto arg = [&](size_t i) { return get(inst.Arg(i)); };
            switch (inst.GetOpcode()) {
            case IR::Opcode::GetRegister:
                REQUIRE(static_cast<u32>(inst.Arg(0).Reg()) == 5);
                values[&inst] = value << (byte * 8); break;
            case IR::Opcode::GetPred: values[&inst] = predicates[static_cast<u32>(inst.Arg(0).Pred())]; break;
            case IR::Opcode::SetPred: predicates[static_cast<u32>(inst.Arg(0).Pred())] = arg(1) != 0; break;
            case IR::Opcode::BitFieldUExtract: values[&inst] = (arg(0) >> arg(1)) & ((1U << arg(2)) - 1); break;
            case IR::Opcode::GetZeroFromOp: values[&inst] = arg(0) == 0; break;
            case IR::Opcode::IEqual: values[&inst] = arg(0) == arg(1); break;
            case IR::Opcode::LogicalNot: values[&inst] = !arg(0); break;
            case IR::Opcode::SelectU1: values[&inst] = arg(0) ? arg(1) : arg(2); break;
            default: FAIL("Unexpected R2P IR " << IR::NameOf(inst.GetOpcode()));
            }
        }
        for (u32 bit = 0; bit < 7; ++bit)
            REQUIRE(predicates[bit] == (bit < 3 ? bool(value & (1U << bit)) : bool(bit % 2 == 0)));
    }
    auto invalid = source;
    // A destination register (16-23), which the R2P row names and the form does not take; bit 64, set here before, is
    // now refused earlier as a bit the row does not know (S16.9 M14).
    invalid[0].words[0] |= 1U << 16;
    REQUIRE(Shader::Ampere::LowerToMaxwell(invalid).error == "native register-to-predicate mode");
}


TEST_CASE("Captured native compute compiles with shared memory and atomics (main integration coverage)", "[.native-compute-captured]") {
    const char* directory = std::getenv("EDEN_NATIVE_SHADER_FIXTURES");
    REQUIRE(directory != nullptr);
    std::ifstream file(std::filesystem::path{directory} / "compute.source.bin", std::ios::binary | std::ios::ate);
    REQUIRE(file.good());
    const auto size = static_cast<size_t>(file.tellg());
    REQUIRE(size % 16 == 0);
    std::vector<Native> input(size / 16);
    file.seekg(0);
    file.read(reinterpret_cast<char*>(input.data()), size);
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    INFO("offset=" << lowered.error_offset << " error=" << lowered.error);
    REQUIRE(lowered);
    Shader::Ampere::ProgramCaptureState capture;
    u32 captured_size{};
    for (u32 i = 0; i < input.size(); ++i) {
        const auto status = capture.Observe(input[i], i);
        REQUIRE(status != Shader::Ampere::ProgramCaptureState::Result::InvalidTarget);
        if (status == Shader::Ampere::ProgramCaptureState::Result::Complete) {
            captured_size = (i + 1) * sizeof(Native);
            break;
        }
    }
    REQUIRE(captured_size == lowered.source_size);
    std::vector<u64> code(0x50 / 8);
    for (u64 word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    code.push_back(0);
    Shader::Ampere::AppendNativeAddressMap(code, lowered.source_instruction_offsets);
    std::array<u32, 64> qmd{};
    std::ifstream descriptor(std::filesystem::path{directory} / "compute.qmd.bin", std::ios::binary);
    REQUIRE(descriptor.good());
    descriptor.read(reinterpret_cast<char*>(qmd.data()), sizeof(qmd));
    const std::array<u32, 3> group{qmd[18] >> 16, qmd[19] & 0xffff, qmd[19] >> 16};
    const u32 shared_size = qmd[17] & 0x3ffff;
    class ComputeFixtureEnvironment final : public EmptyEnvironment {
    public:
        ComputeFixtureEnvironment(const std::vector<u64>& code_, u32 shared_, std::array<u32, 3> group_, Shader::TextureType texture_)
            : code{code_}, shared{shared_}, group{group_}, texture{texture_} {
            stage = Shader::Stage::Compute;
            start_address = 0x50;
            is_proprietary_driver = true;
        }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        u32 TranslateProgramAddress(u32 address) const override {
            const auto translated = Shader::Ampere::NativeProgramAddress(code, address);
            if (!translated) throw std::logic_error("invalid compute branch target");
            return *translated;
        }
        u32 ReadCbufValue(u32 slot, u32 offset) override {
            std::ifstream file(std::filesystem::path{std::getenv("EDEN_NATIVE_SHADER_FIXTURES")} /
                               ("compute.cbuf" + std::to_string(slot) + ".bin"), std::ios::binary);
            if (!file) return 0;
            file.seekg(offset);
            u32 value{};
            file.read(reinterpret_cast<char*>(&value), sizeof(value));
            if (!file) throw std::logic_error("captured compute constant outside buffer");
            return value;
        }
        u32 TextureBoundBuffer() const override { return 0; }
        u32 SharedMemorySize() const override { return shared; }
        std::array<u32, 3> WorkgroupSize() const override { return group; }
        Shader::TextureType ReadTextureType(u32) override { return texture; }
        const std::vector<u64>& code;
        u32 shared;
        std::array<u32, 3> group;
        Shader::TextureType texture;
    } env{code, shared_size, group,
        std::any_of(input.begin(), input.end(), [](const auto& instruction) {
            return instruction.Bits(0, 12) == 0xb66 && instruction.Bits(61, 3) == 2;
        }) ? Shader::TextureType::Color3D : std::any_of(input.begin(), input.end(), [](const auto& instruction) {
            return (instruction.Bits(0, 12) == 0xb66 && instruction.Bits(61, 3) == 1) ||
                   instruction.Bits(0, 12) == 0xb97 || instruction.Bits(0, 12) == 0xb9b;
        }) ? Shader::TextureType::Color2D : Shader::TextureType::Color1D};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::ObjectPool<IR::Inst> inst_pool;
    Shader::ObjectPool<IR::Block> block_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, env.StartAddress()};
    Shader::HostTranslateInfo host;
    host.support_int64 = true;
    host.support_float64 = true;
    host.support_float16 = true;
    host.support_conditional_barrier = true;
    const auto program = Shader::Maxwell::TranslateProgram(inst_pool, block_pool, env, cfg, host);
    std::ofstream(std::filesystem::path{directory} / "compute.ir.txt") << IR::DumpProgram(program);
    REQUIRE(program.stage == Shader::Stage::Compute);
    REQUIRE_FALSE(program.blocks.empty());
    u32 barriers{}, shared_atomics{}, global_atomics{}, stores{}, image_stores{}, image_loads{};
    for (const auto* block : program.blocks) for (const auto& inst : block->Instructions()) {
        image_loads += inst.GetOpcode() == IR::Opcode::ImageRead || inst.GetOpcode() == IR::Opcode::BoundImageRead;
        barriers += inst.GetOpcode() == IR::Opcode::Barrier;
        shared_atomics += inst.GetOpcode() == IR::Opcode::SharedAtomicIAdd32;
        global_atomics += inst.GetOpcode() == IR::Opcode::GlobalAtomicIAdd32 || inst.GetOpcode() == IR::Opcode::StorageAtomicIAdd32;
        stores += inst.GetOpcode() == IR::Opcode::WriteGlobal32 || inst.GetOpcode() == IR::Opcode::WriteStorage32;
        image_stores += inst.GetOpcode() == IR::Opcode::ImageWrite || inst.GetOpcode() == IR::Opcode::BoundImageWrite;
    }
    const bool surface = std::any_of(input.begin(), input.end(), [](const auto& instruction) { return instruction.Bits(0, 12) == 0xb9b; });
    if (surface) {
        const auto expected_barriers = std::count_if(input.begin(), input.end(), [](const auto& instruction) {
            return instruction.Bits(0, 12) == 0xb1d;
        });
        REQUIRE(barriers >= expected_barriers);
        REQUIRE(image_stores >= 1);
        const auto expected_loads = std::count_if(input.begin(), input.end(), [](const auto& instruction) {
            return instruction.Bits(0, 12) == 0xb97;
        });
        REQUIRE(image_loads >= expected_loads);
    } else if (std::any_of(input.begin(), input.end(), [](const auto& instruction) { return instruction.Bits(0, 12) == 0xf8c; })) {
        REQUIRE(barriers >= 2);
        REQUIRE(shared_atomics >= 4);
        REQUIRE(global_atomics >= 2);
    } else if (shared_size && std::any_of(input.begin(), input.end(), [](const auto& instruction) {
        return instruction.Bits(0, 12) == 0x38c;
    })) {
        REQUIRE(barriers >= 5);
        REQUIRE(shared_atomics >= 2);
        REQUIRE(global_atomics >= 1);
        REQUIRE(stores >= 8);
    } else {
        const auto expected_barriers = std::count_if(input.begin(), input.end(), [](const auto& instruction) {
            return instruction.Bits(0, 12) == 0xb1d;
        });
        if (expected_barriers) REQUIRE(barriers >= expected_barriers);
        else REQUIRE(barriers == 0);
        const auto expected_stores = std::count_if(input.begin(), input.end(), [](const auto& instruction) {
            return instruction.Bits(0, 12) == 0x986;
        });
        REQUIRE(expected_stores >= 1);
        REQUIRE(stores >= expected_stores);
    }
}

TEST_CASE("Native unsigned global maximum preserves full pointers and all registers", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x0600798e, 4, 0x0110e100, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 current : {0U, 1U, 0x7fffffffU, 0x80000000U, 0xffffffffU})
        for (u32 operand : {0U, 1U, 0x7fffffffU, 0x80000000U, 0xffffffffU}) {
            ScalarNativeMachine machine;
            for (u32 i = 0; i < 255; ++i) machine.regs[i] = i * 37 + 1;
            machine.regs[6] = 0xfffffff0;
            machine.regs[7] = 0x29;
            machine.regs[4] = operand;
            machine.predicates.fill(true);
            const auto registers = machine.regs;
            const auto predicates = machine.predicates;
            machine.global[0x29fffffff0ULL] = current;
            machine.global[0x29fffffff4ULL] = 0xcafebeef;
            machine.Execute(block);
            REQUIRE(machine.global[0x29fffffff0ULL] == std::max(current, operand));
            REQUIRE(machine.global[0x29fffffff4ULL] == 0xcafebeef);
            REQUIRE(machine.regs == registers);
            REQUIRE(machine.predicates == predicates);
        }
    for (const Native invalid : {Native{{0x0700798e, 4, 0x0110e100, 0}},
                                 Native{{0x0600798e, 4, 0x0110e101, 0}}}) {
        const std::array<Native, 2> rejected{{invalid, VertexTransform.back()}};
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(rejected));
    }
}


// Inventory 7.9.26: the proven write extent of a native storage buffer.
namespace {
using Shader::StorageWriteExtent;
using Shader::StorageWriteProof;
using Dims = std::array<u32, 3>;

constexpr u32 EXTENT_POINTER = 0x160;
constexpr u32 EXTENT_OTHER_POINTER = 0x170;
constexpr u32 EXTENT_GUEST_WORD = 0x200;

class StoreExtentEnvironment : public EmptyEnvironment {
public:
    bool HasNativeRegisterCopies() const override { return native; }
    bool IsCbufStorageBufferPointer(u32 bank, u32 offset) override {
        return bank == 0 && (offset == EXTENT_POINTER || offset == EXTENT_OTHER_POINTER);
    }
    bool native{true};
};

/// One block of IR around the real GlobalMemoryToStorageBufferPass.
struct StoreExtentProgram {
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    IR::Program program;
    StoreExtentEnvironment env;
    Shader::HostTranslateInfo host;

    IR::U32 Pointer(u32 offset = EXTENT_POINTER) { return ir.GetCbuf(ir.Imm32(0U), ir.Imm32(offset)); }
    IR::U32 Local(size_t i) { return IR::U32{ir.CompositeExtract(ir.LocalInvocationId(), i)}; }
    IR::U32 Group(size_t i) {
        const auto id = block.PrependNewInst(block.end(), IR::Opcode::WorkgroupId);
        return IR::U32{ir.CompositeExtract(IR::Value{&*id}, i)};
    }
    IR::U32 Scaled(const IR::U32& value, u32 factor) { return IR::U32{ir.IMul(value, ir.Imm32(factor))}; }
    IR::U32 Plus(const IR::U32& a, const IR::U32& b) { return IR::U32{ir.IAdd(a, b)}; }
    IR::U64 Address(const IR::U32& low, u32 pointer = EXTENT_POINTER) {
        return ir.PackUint2x32(ir.CompositeConstruct(low, ir.GetCbuf(ir.Imm32(0U), ir.Imm32(pointer + 4))));
    }
    void Store(const IR::U32& low, u32 pointer = EXTENT_POINTER) { ir.WriteGlobal32(Address(low, pointer), ir.Imm32(7U)); }

    void Run(Shader::Stage stage = Shader::Stage::Compute) {
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        program.stage = stage;
        host.min_ssbo_alignment = 16;
        Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
    }
    const Shader::StorageBufferDescriptor& Descriptor(u32 offset = EXTENT_POINTER) const {
        for (const auto& descriptor : program.info.storage_buffers_descriptors) {
            if (descriptor.cbuf_index == 0 && descriptor.cbuf_offset == offset) {
                return descriptor;
            }
        }
        throw std::logic_error("descriptor not found");
    }
    /// The descriptor is written and proven with exactly this extent.
    void RequireProven(u32 const_end, Dims local = {}, Dims group = {}, u32 offset = EXTENT_POINTER) const {
        const auto& descriptor = Descriptor(offset);
        REQUIRE(descriptor.is_written);
        REQUIRE(descriptor.write_proof == StorageWriteProof::Proven);
        REQUIRE(descriptor.write_proof_detail == 0);
        REQUIRE(descriptor.write_extent == StorageWriteExtent{true, const_end, local, group});
    }
    void RequireUnknown(StorageWriteProof reason, IR::Opcode detail = IR::Opcode::Void, u32 offset = EXTENT_POINTER) const {
        const auto& descriptor = Descriptor(offset);
        REQUIRE(descriptor.write_extent == StorageWriteExtent{});
        REQUIRE(descriptor.write_proof == reason);
        REQUIRE(descriptor.write_proof_detail == (reason == StorageWriteProof::NotAffine ? static_cast<u32>(detail) : 0U));
    }
};

/// The U32 value of an emitted expression for one invocation: the arithmetic the shader runs, modulo 2^32.
u32 EvaluateOffset(const IR::Value& unresolved, u32 pointer_word, const Dims& local, const Dims& group) {
    const IR::Value value{unresolved.Resolve()};
    if (value.IsImmediate()) {
        return value.U32();
    }
    const IR::Inst& inst{*value.InstRecursive()};
    const auto arg = [&](size_t index) { return EvaluateOffset(inst.Arg(index), pointer_word, local, group); };
    switch (inst.GetOpcode()) {
    case IR::Opcode::GetCbufU32:
        if (inst.Arg(1).U32() != EXTENT_POINTER) throw std::logic_error("unexpected constant buffer word");
        return pointer_word;
    case IR::Opcode::IAdd32:
        return arg(0) + arg(1);
    case IR::Opcode::ISub32:
        return arg(0) - arg(1);
    case IR::Opcode::IMul32:
        return arg(0) * arg(1);
    case IR::Opcode::ShiftLeftLogical32:
        return arg(0) << arg(1);
    case IR::Opcode::BitwiseAnd32:
        return arg(0) & arg(1);
    case IR::Opcode::CompositeExtractU32x3: {
        const auto source{inst.Arg(0).InstRecursive()->GetOpcode()};
        if (source == IR::Opcode::LocalInvocationId) return local[inst.Arg(1).U32()];
        if (source == IR::Opcode::WorkgroupId) return group[inst.Arg(1).U32()];
        throw std::logic_error("unexpected vector");
    }
    default:
        throw std::logic_error("unexpected opcode in the emitted offset");
    }
}
} // namespace

TEST_CASE("Storage write extent resolves with the block and the grid of a dispatch or is unknown", "[native-gpu][storage-write-extent]") {
    using Shader::ResolveStorageWriteExtent;
    const Dims one{1, 1, 1};
    // Unbounded is unknown whatever the dispatch.
    REQUIRE_FALSE(ResolveStorageWriteExtent({}, one, one));
    // A constant end alone.
    REQUIRE(ResolveStorageWriteExtent({true, 20, {}, {}}, one, one) == u64{20});
    // Each component multiplies its own last ID: (dimension - 1).
    const StorageWriteExtent local{true, 4, {4, 100, 10000}, {}};
    REQUIRE(ResolveStorageWriteExtent(local, {8, 3, 2}, one) == u64{4 + 4 * 7 + 100 * 2 + 10000 * 1});
    const StorageWriteExtent both{true, 8, {4, 0, 0}, {64, 4096, 1 << 20}};
    REQUIRE(ResolveStorageWriteExtent(both, {16, 1, 1}, Dims{3, 5, 2}) == u64{8 + 4 * 15 + 64 * 2 + 4096 * 4 + (1 << 20)});
    // A zero dimension of the block or of the grid: unknown, even where no stride uses it.
    for (size_t i = 0; i < 3; ++i) {
        Dims block{2, 2, 2}, grid{2, 2, 2};
        block[i] = 0;
        REQUIRE_FALSE(ResolveStorageWriteExtent({true, 20, {}, {}}, block, one));
        grid[i] = 0;
        REQUIRE_FALSE(ResolveStorageWriteExtent({true, 20, {}, {}}, one, grid));
    }
    // Indirect (no grid): a local-only extent resolves, a group stride makes it unknown, on any component.
    REQUIRE(ResolveStorageWriteExtent(local, {8, 3, 2}, std::nullopt) == u64{4 + 28 + 200 + 10000});
    for (size_t i = 0; i < 3; ++i) {
        StorageWriteExtent grouped{true, 4, {4, 0, 0}, {}};
        grouped.group_stride[i] = 1;
        REQUIRE_FALSE(ResolveStorageWriteExtent(grouped, {8, 1, 1}, std::nullopt));
        REQUIRE(ResolveStorageWriteExtent(grouped, {8, 1, 1}, Dims{1, 1, 1}) == u64{4 + 28});
    }
    // 32-bit inputs may pass 4 GiB: the result is 64 bits, not wrapped.
    const u32 top = 0xffffffffU;
    REQUIRE(ResolveStorageWriteExtent({true, top, {top, 0, 0}, {}}, {top, 1, 1}, one) == u64{top} + u64{top} * (u64{top} - 1));
    // A product that does not fit what is left of 64 bits: unknown, not a wrapped small number.
    REQUIRE_FALSE(ResolveStorageWriteExtent({true, top, {top, top, 0}, {}}, {top, top, 1}, one));
    REQUIRE_FALSE(ResolveStorageWriteExtent({true, 0, {top, 0, 0}, {top, 0, 0}}, {top, 1, 1}, Dims{top, 1, 1}));
    // The sum reaching exactly the top of 64 bits is still a number; one more byte is not.
    // top * (top - 1) + 3 * (top - 1) + 3 == 2^64 - 1.
    REQUIRE(ResolveStorageWriteExtent({true, 3, {top, 3, 0}, {}}, {top, top, 1}, one) == ~u64{0});
    REQUIRE_FALSE(ResolveStorageWriteExtent({true, 4, {top, 3, 0}, {}}, {top, top, 1}, one));
    REQUIRE(ResolveStorageWriteExtent({true, 3, {top, 0, 0}, {0, 3, 0}}, {top, 1, 1}, Dims{1, top, 1}) == ~u64{0});
    REQUIRE_FALSE(ResolveStorageWriteExtent({true, 4, {top, 0, 0}, {0, 3, 0}}, {top, 1, 1}, Dims{1, top, 1}));
}

TEST_CASE("Storage write extents merge to the maximum of each component and an unknown one wins", "[native-gpu][storage-write-extent]") {
    StorageWriteExtent base{true, 20, {4, 0, 9}, {0, 64, 2}};
    Shader::MergeStorageWriteExtent(base, {true, 12, {2, 8, 9}, {16, 32, 3}});
    REQUIRE(base == StorageWriteExtent{true, 20, {4, 8, 9}, {16, 64, 3}});
    Shader::MergeStorageWriteExtent(base, {true, 4096, {}, {}});
    REQUIRE(base == StorageWriteExtent{true, 4096, {4, 8, 9}, {16, 64, 3}});
    // Unknown on either side: unknown, with nothing left of the other.
    StorageWriteExtent left{true, 20, {4, 0, 0}, {}};
    Shader::MergeStorageWriteExtent(left, {});
    REQUIRE(left == StorageWriteExtent{});
    StorageWriteExtent right{};
    Shader::MergeStorageWriteExtent(right, {true, 20, {4, 0, 0}, {}});
    REQUIRE(right == StorageWriteExtent{});
    // Every reason has a name of its own for the log.
    const std::array reasons{StorageWriteProof::NotWritten, StorageWriteProof::Proven, StorageWriteProof::NotNativeCompute,
                             StorageWriteProof::GlobalWriteLeft, StorageWriteProof::NotAffine, StorageWriteProof::NegativeStart,
                             StorageWriteProof::OutOfRange, StorageWriteProof::TooDeep};
    for (size_t a = 0; a < reasons.size(); ++a) {
        REQUIRE(Shader::StorageWriteProofName(reasons[a]) != "invalid");
        for (size_t b = a + 1; b < reasons.size(); ++b) {
            REQUIRE(Shader::StorageWriteProofName(reasons[a]) != Shader::StorageWriteProofName(reasons[b]));
        }
    }
    REQUIRE(Shader::StorageWriteProofName(StorageWriteProof::GlobalWriteLeft) == "GlobalWriteLeft");
}

TEST_CASE("Store extent is proven for pointer plus constant plus strides of the invocation IDs", "[native-gpu][store-extent]") {
    SECTION("pointer plus immediate, and the immediate of a 64-bit add") {
        StoreExtentProgram p;
        p.Store(p.Plus(p.Pointer(), p.ir.Imm32(16U)));
        p.Run();
        p.RequireProven(20);
        StoreExtentProgram q;
        q.ir.WriteGlobal32(IR::U64{q.ir.IAdd(q.Address(q.Pointer()), q.ir.Imm64(u64{40}))}, q.ir.Imm32(7U));
        q.Run();
        q.RequireProven(44);
    }
    SECTION("the bare pointer") {
        StoreExtentProgram p;
        p.Store(p.Pointer());
        p.Run();
        p.RequireProven(4);
    }
    SECTION("local x times a stride, on each component") {
        for (size_t i = 0; i < 3; ++i) {
            StoreExtentProgram p;
            p.Store(p.Plus(p.Pointer(), p.Scaled(p.Local(i), 12)));
            p.Run();
            Dims local{};
            local[i] = 12;
            p.RequireProven(4, local);
        }
    }
    SECTION("workgroup ID, with the constant on the left of the multiplication") {
        for (size_t i = 0; i < 3; ++i) {
            StoreExtentProgram p;
            p.Store(p.Plus(p.Plus(IR::U32{p.ir.IMul(p.ir.Imm32(4096U), p.Group(i))}, p.Pointer()), p.Local(0)));
            p.Run();
            Dims group{};
            group[i] = 4096;
            p.RequireProven(4, {1, 0, 0}, group);
        }
    }
    SECTION("a product of a sum distributes over the constant and the strides") {
        StoreExtentProgram p;
        const auto index = p.Plus(p.Plus(p.Local(0), p.Scaled(p.Group(1), 8)), p.ir.Imm32(3U));
        p.Store(p.Plus(p.Pointer(), p.Scaled(index, 16)));
        p.Run();
        p.RequireProven(48 + 4, {16, 0, 0}, {0, 128, 0});
    }
    SECTION("left shifts by 0 and by 31") {
        StoreExtentProgram p;
        p.Store(p.Plus(p.Pointer(), IR::U32{p.ir.ShiftLeftLogical(p.Local(0), p.ir.Imm32(0U))}));
        p.Run();
        p.RequireProven(4, {1, 0, 0});
        StoreExtentProgram q;
        q.Store(q.Plus(q.Pointer(), IR::U32{q.ir.ShiftLeftLogical(q.Local(1), q.ir.Imm32(31U))}));
        q.Run();
        q.RequireProven(4, {0, 0x80000000U, 0});
    }
    SECTION("two stores: the maximum of each component") {
        StoreExtentProgram p;
        p.Store(p.Plus(p.Plus(p.Pointer(), p.Scaled(p.Local(0), 4)), p.ir.Imm32(64U)));
        p.Store(p.Plus(p.Pointer(), p.Scaled(p.Local(0), 32)));
        p.Store(p.Plus(p.Pointer(), p.Scaled(p.Group(2), 5)));
        p.Run();
        p.RequireProven(68, {32, 0, 0}, {0, 0, 5});
    }
    SECTION("the width of the store is part of the end") {
        StoreExtentProgram p;
        (void)p.ir.GlobalAtomicIAdd(p.Address(p.Plus(p.Pointer(), p.ir.Imm32(24U))), IR::U64{p.ir.Imm64(u64{1})});
        p.Run();
        p.RequireProven(32);
        StoreExtentProgram q;
        q.ir.WriteGlobalU8(q.Address(q.Plus(q.Pointer(), q.ir.Imm32(24U))), q.ir.Imm32(1U));
        q.Run();
        q.RequireProven(25);
        StoreExtentProgram r;
        r.ir.WriteGlobalS16(r.Address(r.Plus(r.Pointer(), r.ir.Imm32(24U))), r.ir.Imm32(1U));
        r.Run();
        r.RequireProven(26);
        StoreExtentProgram s;
        (void)s.ir.GlobalAtomicUMax(s.Address(s.Plus(s.Pointer(), s.ir.Imm32(24U))), s.ir.Imm32(1U));
        s.Run();
        s.RequireProven(28);
    }
    SECTION("a subtraction with a negative intermediate and a valid end") {
        StoreExtentProgram p;
        // The pointer stays outside the subtraction: the native tracker does not look for it through one.
        const auto below = IR::U32{p.ir.ISub(p.Scaled(p.Local(0), 8), p.ir.Imm32(32U))};
        p.Store(p.Plus(p.Pointer(), p.Plus(below, p.ir.Imm32(48U))));
        p.Run();
        p.RequireProven(20, {8, 0, 0});
        // The same through a multiplication: (x - 2) * 8 + 24 = 8x + 8.
        StoreExtentProgram q;
        const auto index = IR::U32{q.ir.ISub(q.Local(0), q.ir.Imm32(2U))};
        q.Store(q.Plus(q.Plus(q.Pointer(), q.Scaled(index, 8)), q.ir.Imm32(24U)));
        q.Run();
        q.RequireProven(12, {8, 0, 0});
    }
    SECTION("the pointer read as a pair") {
        StoreExtentProgram p;
        const auto pair = p.block.PrependNewInst(p.block.end(), IR::Opcode::GetCbufU32x2,
                                                 {p.ir.Imm32(0U), p.ir.Imm32(EXTENT_POINTER)});
        const IR::U32 low{p.ir.CompositeExtract(IR::Value{&*pair}, 0)};
        p.Store(p.Plus(low, p.Scaled(p.Local(0), 4)));
        p.Run();
        p.RequireProven(4, {4, 0, 0});
        // The high word of the pair is not the pointer's low word.
        StoreExtentProgram q;
        const auto other = q.block.PrependNewInst(q.block.end(), IR::Opcode::GetCbufU32x2,
                                                  {q.ir.Imm32(0U), q.ir.Imm32(EXTENT_POINTER)});
        q.Store(q.Plus(q.Pointer(), IR::U32{q.ir.CompositeExtract(IR::Value{&*other}, 1)}));
        q.Run();
        q.RequireUnknown(StorageWriteProof::NotAffine, IR::Opcode::CompositeExtractU32x2);
    }
    SECTION("a read does not make the buffer written, and two buffers are proven apart") {
        StoreExtentProgram p;
        (void)p.ir.LoadGlobal32(p.Address(p.Plus(p.Pointer(EXTENT_OTHER_POINTER), p.Local(0)), EXTENT_OTHER_POINTER));
        p.Store(p.Plus(p.Pointer(), p.ir.Imm32(8U)));
        p.Run();
        p.RequireProven(12);
        REQUIRE_FALSE(p.Descriptor(EXTENT_OTHER_POINTER).is_written);
        p.RequireUnknown(StorageWriteProof::NotWritten, IR::Opcode::Void, EXTENT_OTHER_POINTER);
        StoreExtentProgram q;
        q.Store(q.Plus(q.Pointer(EXTENT_OTHER_POINTER), q.Scaled(q.Local(0), 4)), EXTENT_OTHER_POINTER);
        q.Store(q.Plus(q.Pointer(), q.ir.Imm32(8U)));
        q.Run();
        q.RequireProven(12);
        q.RequireProven(4, {4, 0, 0}, {}, EXTENT_OTHER_POINTER);
    }
    SECTION("the instructions are replaced as before") {
        StoreExtentProgram p;
        p.Store(p.Plus(p.Pointer(), p.Scaled(p.Local(0), 4)));
        p.Run();
        u32 stores = 0;
        for (const auto& inst : p.block.Instructions()) {
            REQUIRE(inst.GetOpcode() != IR::Opcode::WriteGlobal32);
            stores += inst.GetOpcode() == IR::Opcode::WriteStorage32;
        }
        REQUIRE(stores == 1);
    }
}

TEST_CASE("Store extent is unknown, with its reason, for every address the proof does not cover", "[native-gpu][store-extent]") {
    SECTION("a start before the pointer") {
        StoreExtentProgram p;
        p.Store(p.Plus(p.Pointer(), IR::U32{p.ir.ISub(p.Scaled(p.Local(0), 4), p.ir.Imm32(4U))}));
        p.Run();
        REQUIRE(p.Descriptor().is_written);
        p.RequireUnknown(StorageWriteProof::NegativeStart);
        // An immediate with the top bit set is the same subtraction.
        StoreExtentProgram r;
        r.Store(r.Plus(r.Plus(r.Pointer(), r.Scaled(r.Local(0), 4)), r.ir.Imm32(0xfffffff0U)));
        r.Run();
        r.RequireUnknown(StorageWriteProof::NegativeStart);
        // The immediate of the 64-bit add counts too.
        StoreExtentProgram q;
        q.ir.WriteGlobal32(IR::U64{q.ir.IAdd(q.Address(q.Plus(q.Pointer(), q.ir.Imm32(8U))), q.ir.Imm64(~u64{15}))}, q.ir.Imm32(7U));
        q.Run();
        q.RequireUnknown(StorageWriteProof::NegativeStart);
    }
    SECTION("twice the pointer") {
        StoreExtentProgram p;
        p.Store(p.Plus(p.Plus(p.Pointer(), p.Pointer()), p.ir.Imm32(8U)));
        p.Run();
        p.RequireUnknown(StorageWriteProof::NotAffine, IR::Opcode::GetCbufU32);
    }
    SECTION("a value loaded from memory") {
        StoreExtentProgram p;
        const auto loaded = p.ir.LoadGlobal32(p.Address(p.Plus(p.Pointer(), p.ir.Imm32(64U))));
        p.Store(p.Plus(p.Pointer(), loaded));
        p.Run();
        p.RequireUnknown(StorageWriteProof::NotAffine, IR::Opcode::LoadGlobal32);
    }
    SECTION("another constant buffer word") {
        StoreExtentProgram p;
        p.Store(p.Plus(p.Pointer(), p.Scaled(p.Pointer(EXTENT_GUEST_WORD), 4)));
        p.Run();
        p.RequireUnknown(StorageWriteProof::NotAffine, IR::Opcode::GetCbufU32);
        // Added bare, where the native tracker walks through it and does not take it for a pointer.
        StoreExtentProgram q;
        q.Store(q.Plus(q.Pointer(), q.Pointer(EXTENT_GUEST_WORD)));
        q.Run();
        q.RequireUnknown(StorageWriteProof::NotAffine, IR::Opcode::GetCbufU32);
    }
    SECTION("a loop phi") {
        StoreExtentProgram p;
        const auto phi = p.block.PrependNewInst(p.block.begin(), IR::Opcode::Phi);
        phi->SetFlags(IR::Type::U32);
        const IR::U32 counter{IR::Value{&*phi}};
        const auto next = p.Plus(counter, p.ir.Imm32(4U));
        phi->AddPhiOperand(&p.block, p.ir.Imm32(0U));
        phi->AddPhiOperand(&p.block, next);
        p.Store(p.Plus(p.Pointer(), counter));
        p.Run();
        p.RequireUnknown(StorageWriteProof::NotAffine, IR::Opcode::Phi);
    }
    SECTION("a shift by 32, a shift by a value, a right shift") {
        StoreExtentProgram p;
        p.Store(p.Plus(p.Pointer(), IR::U32{p.ir.ShiftLeftLogical(p.Local(0), p.ir.Imm32(32U))}));
        p.Run();
        p.RequireUnknown(StorageWriteProof::NotAffine, IR::Opcode::ShiftLeftLogical32);
        StoreExtentProgram q;
        q.Store(q.Plus(q.Pointer(), IR::U32{q.ir.ShiftLeftLogical(q.Local(0), q.Local(1))}));
        q.Run();
        q.RequireUnknown(StorageWriteProof::NotAffine, IR::Opcode::ShiftLeftLogical32);
        StoreExtentProgram r;
        r.Store(r.Plus(r.Pointer(), IR::U32{r.ir.ShiftRightLogical(r.Local(0), r.ir.Imm32(1U))}));
        r.Run();
        r.RequireUnknown(StorageWriteProof::NotAffine, IR::Opcode::ShiftRightLogical32);
    }
    SECTION("products the proof leaves out: two values, a negative factor, a difference of IDs") {
        StoreExtentProgram p;
        p.Store(p.Plus(p.Pointer(), IR::U32{p.ir.IMul(p.Local(0), p.Local(1))}));
        p.Run();
        p.RequireUnknown(StorageWriteProof::NotAffine, IR::Opcode::IMul32);
        StoreExtentProgram q;
        q.Store(q.Plus(q.Plus(q.Pointer(), q.ir.Imm32(64U)), q.Scaled(q.Local(0), 0xfffffffcU)));
        q.Run();
        q.RequireUnknown(StorageWriteProof::NotAffine, IR::Opcode::IMul32);
        StoreExtentProgram r;
        r.Store(r.Plus(r.Pointer(), IR::U32{r.ir.ISub(r.ir.Imm32(64U), r.Local(0))}));
        r.Run();
        r.RequireUnknown(StorageWriteProof::NotAffine, IR::Opcode::ISub32);
    }
    SECTION("a stride past 32 bits") {
        StoreExtentProgram p;
        p.Store(p.Plus(p.Pointer(), p.Scaled(p.Scaled(p.Local(0), 0x10000), 0x10000)));
        p.Run();
        p.RequireUnknown(StorageWriteProof::OutOfRange);
        StoreExtentProgram q;
        const auto big = q.Scaled(q.Local(0), 0x7fffffffU);
        q.Store(q.Plus(q.Pointer(), q.Plus(q.Plus(big, big), q.Plus(big, big))));
        q.Run();
        q.RequireUnknown(StorageWriteProof::OutOfRange);
    }
    SECTION("an expression deeper than the walk") {
        StoreExtentProgram p;
        IR::U32 low = p.Pointer();
        for (u32 i = 0; i < 80; ++i) low = p.Plus(low, p.ir.Imm32(1U));
        p.Store(low);
        p.Run();
        p.RequireUnknown(StorageWriteProof::TooDeep);
        // Sixty additions are still walked.
        StoreExtentProgram q;
        IR::U32 shallow = q.Pointer();
        for (u32 i = 0; i < 60; ++i) shallow = q.Plus(shallow, q.ir.Imm32(1U));
        q.Store(shallow);
        q.Run();
        q.RequireProven(64);
    }
    SECTION("one store without a proof makes the buffer unknown, before or after a proven one") {
        for (const bool unknown_first : {false, true}) {
            StoreExtentProgram p;
            if (unknown_first) p.Store(p.Plus(p.Pointer(), IR::U32{p.ir.IMul(p.Local(0), p.Local(1))}));
            p.Store(p.Plus(p.Pointer(), p.ir.Imm32(8U)));
            if (!unknown_first) p.Store(p.Plus(p.Pointer(), IR::U32{p.ir.IMul(p.Local(0), p.Local(1))}));
            p.Store(p.Plus(p.Pointer(), p.ir.Imm32(16U)));
            p.Store(p.Plus(p.Pointer(EXTENT_OTHER_POINTER), p.ir.Imm32(4U)), EXTENT_OTHER_POINTER);
            p.Run();
            p.RequireUnknown(StorageWriteProof::NotAffine, IR::Opcode::IMul32);
            // The other buffer of the program keeps its own proof.
            p.RequireProven(8, {}, {}, EXTENT_OTHER_POINTER);
        }
    }
    SECTION("an NVN program and a graphics stage are not analysed") {
        StoreExtentProgram p;
        p.env.native = false;
        p.Store(p.Plus(p.Pointer(), p.ir.Imm32(16U)));
        p.Run();
        REQUIRE(p.Descriptor().is_written);
        p.RequireUnknown(StorageWriteProof::NotNativeCompute);
        for (const auto stage : {Shader::Stage::VertexB, Shader::Stage::Fragment, Shader::Stage::Geometry}) {
            StoreExtentProgram q;
            q.Store(q.Plus(q.Pointer(), q.ir.Imm32(16U)));
            (void)q.ir.LoadGlobal32(q.Address(q.Pointer(EXTENT_OTHER_POINTER), EXTENT_OTHER_POINTER));
            q.Run(stage);
            REQUIRE(q.Descriptor().is_written);
            q.RequireUnknown(StorageWriteProof::NotNativeCompute);
            q.RequireUnknown(StorageWriteProof::NotWritten, IR::Opcode::Void, EXTENT_OTHER_POINTER);
        }
    }
}

TEST_CASE("A write that stays global makes every storage descriptor of the program unknown", "[native-gpu][store-extent]") {
    // Each program has a provable store to one buffer, a read of another, and one write that the pass cannot give to
    // a descriptor through one of its three exits. At run time that write lands wherever its address points.
    const auto build = [](StoreExtentProgram& p) {
        p.Store(p.Plus(p.Pointer(), p.ir.Imm32(16U)));
        (void)p.ir.LoadGlobal32(p.Address(p.Pointer(EXTENT_OTHER_POINTER), EXTENT_OTHER_POINTER));
    };
    const auto require_all_unknown = [](const StoreExtentProgram& p) {
        REQUIRE(p.program.info.storage_buffers_descriptors.size() == 2);
        p.RequireUnknown(StorageWriteProof::GlobalWriteLeft);
        p.RequireUnknown(StorageWriteProof::GlobalWriteLeft, IR::Opcode::Void, EXTENT_OTHER_POINTER);
    };
    SECTION("control: without the stray write the store is proven") {
        StoreExtentProgram p;
        build(p);
        p.Run();
        p.RequireProven(20);
        p.RequireUnknown(StorageWriteProof::NotWritten, IR::Opcode::Void, EXTENT_OTHER_POINTER);
    }
    SECTION("no low address") {
        StoreExtentProgram p;
        build(p);
        p.ir.WriteGlobal32(IR::U64{p.ir.UConvert(64, p.Pointer())}, p.ir.Imm32(7U));
        p.Run();
        require_all_unknown(p);
    }
    SECTION("no pointer behind the address") {
        StoreExtentProgram p;
        build(p);
        p.Store(p.Plus(p.Local(0), p.ir.Imm32(64U)));
        p.Run();
        require_all_unknown(p);
    }
    SECTION("several candidate pointers") {
        StoreExtentProgram p;
        build(p);
        const auto either = IR::U32{p.ir.Select(p.ir.GetPred(IR::Pred::P0), p.Pointer(), p.Pointer(EXTENT_OTHER_POINTER))};
        p.Store(p.Plus(either, p.ir.Imm32(8U)));
        p.Run();
        REQUIRE(p.program.info.native_global_bounds);
        require_all_unknown(p);
    }
    SECTION("a read that stays global changes nothing") {
        StoreExtentProgram p;
        build(p);
        (void)p.ir.LoadGlobal32(p.Address(p.Plus(p.Local(0), p.ir.Imm32(64U))));
        (void)p.ir.LoadGlobal32(IR::U64{p.ir.UConvert(64, p.Pointer())});
        p.Run();
        p.RequireProven(20);
    }
}

TEST_CASE("The store extent prover answers on its own, without the pass", "[native-gpu][store-extent]") {
    // The prover unit (ir_opt/global_memory/store_extent_prover.h, docs/architecture-plan.md 12.6.7) called directly,
    // with the storage info the pass would have collected for one buffer: nothing is replaced and the stores stay.
    namespace GlobalMemory = Shader::Optimization::GlobalMemory;
    const GlobalMemory::StorageBufferAddr buffer{.index = 0, .offset = EXTENT_POINTER};
    const auto prove = [&buffer](StoreExtentProgram& p) {
        p.program.blocks = {&p.block};
        p.program.post_order_blocks = {&p.block};
        p.program.stage = Shader::Stage::Compute;
        GlobalMemory::StorageInfo info;
        info.set.insert(buffer);
        info.writes.insert(buffer);
        for (IR::Inst& inst : p.block.Instructions()) {
            if (GlobalMemory::IsGlobalMemoryWrite(inst)) {
                info.to_replace.push_back({.storage_buffer = buffer, .inst = &inst, .block = &p.block});
            }
        }
        REQUIRE(info.to_replace.size() == 1);
        const auto proofs{GlobalMemory::ProveWriteExtents(info, p.env, p.program)};
        REQUIRE(proofs.size() == 1);
        REQUIRE(info.to_replace.front().inst->GetOpcode() == IR::Opcode::WriteGlobal32);
        return proofs.front();
    };
    SECTION("accepted: pointer plus a stride of local x plus a constant") {
        StoreExtentProgram p;
        p.Store(p.Plus(p.Plus(p.Pointer(), p.Scaled(p.Local(0), 8)), p.ir.Imm32(16U)));
        const GlobalMemory::BufferWriteProof proof{prove(p)};
        REQUIRE(proof.reason == StorageWriteProof::Proven);
        REQUIRE(proof.detail == 0);
        REQUIRE(proof.extent == StorageWriteExtent{true, 20, {8, 0, 0}, {}});
    }
    SECTION("refused: a product of two values is not a stride") {
        StoreExtentProgram p;
        p.Store(p.Plus(p.Pointer(), IR::U32{p.ir.IMul(p.Local(0), p.Local(1))}));
        const GlobalMemory::BufferWriteProof proof{prove(p)};
        REQUIRE(proof.reason == StorageWriteProof::NotAffine);
        REQUIRE(proof.detail == static_cast<u32>(IR::Opcode::IMul32));
        REQUIRE(proof.extent == StorageWriteExtent{});
    }
}

TEST_CASE("Joining storage info keeps what each writer proves", "[native-gpu][store-extent]") {
    using Descriptor = Shader::StorageBufferDescriptor;
    const StorageWriteExtent small{true, 20, {4, 0, 0}, {}};
    const StorageWriteExtent wide{true, 8, {0, 16, 0}, {64, 0, 0}};
    const auto written = [](const StorageWriteExtent& extent) {
        return Descriptor{0, 0x160, 1, true, extent, StorageWriteProof::Proven, 0};
    };
    const Descriptor read{0, 0x160, 1, false, {}, StorageWriteProof::NotWritten, 0};
    const Descriptor unknown{0, 0x160, 1, true, {}, StorageWriteProof::NotAffine, 77};
    const auto join = [](const Descriptor& base, const Descriptor& source) {
        Shader::Info a, b;
        a.storage_buffers_descriptors.push_back(base);
        b.storage_buffers_descriptors.push_back(source);
        Shader::Optimization::JoinStorageInfo(a, b);
        REQUIRE(a.storage_buffers_descriptors.size() == 1);
        return a.storage_buffers_descriptors[0];
    };
    // Written with written: both bounds hold, so the maximum.
    auto result = join(written(small), written(wide));
    REQUIRE(result == Descriptor{0, 0x160, 1, true, {true, 20, {4, 16, 0}, {64, 0, 0}}, StorageWriteProof::Proven, 0});
    // Written with read only, both ways: the reader knows nothing about the writes and erases nothing.
    REQUIRE(join(written(small), read) == written(small));
    REQUIRE(join(read, written(small)) == written(small));
    // Read with read.
    REQUIRE(join(read, read) == read);
    // An unknown writer makes it unknown and its reason is the one kept, on either side.
    REQUIRE(join(written(small), unknown) == unknown);
    REQUIRE(join(unknown, written(small)) == unknown);
    REQUIRE(join(read, unknown) == unknown);
    REQUIRE(join(unknown, read) == unknown);
    // Another descriptor is appended untouched.
    Shader::Info a, b;
    a.storage_buffers_descriptors.push_back(written(small));
    b.storage_buffers_descriptors.push_back(Descriptor{0, 0x170, 1, true, wide, StorageWriteProof::Proven, 0});
    Shader::Optimization::JoinStorageInfo(a, b);
    REQUIRE(a.storage_buffers_descriptors.size() == 2);
    REQUIRE(a.storage_buffers_descriptors[0] == written(small));
    REQUIRE(a.storage_buffers_descriptors[1].write_extent == wide);
}

TEST_CASE("Every store of every invocation ends inside the mark of its proven extent", "[native-gpu][store-extent]") {
    // Brute force over the offset the pass really emits (low address - aligned pointer word, in U32), for pointer
    // words up to the top of 32 bits and several alignment prefixes: no store that fits the binding ends past the mark
    // that PlanNativeStorageMark gives for the dispatch, and where nothing wraps the furthest end is the mark exactly.
    struct Form {
        const char* name;
        IR::U32 (*low)(StoreExtentProgram&);
        bool wraps;
    };
    const std::array forms{
        Form{"pointer + 16", [](StoreExtentProgram& p) { return p.Plus(p.Pointer(), p.ir.Imm32(16U)); }, false},
        Form{"pointer + x*4", [](StoreExtentProgram& p) { return p.Plus(p.Pointer(), p.Scaled(p.Local(0), 4)); }, false},
        Form{"x*12 + pointer + gy*64 + 8",
             [](StoreExtentProgram& p) {
                 return p.Plus(p.Plus(p.Scaled(p.Local(0), 12), p.Pointer()), p.Plus(p.Scaled(p.Group(1), 64), p.ir.Imm32(8U)));
             },
             false},
        Form{"pointer + (x<<3) + (y<<5) + (z<<7)",
             [](StoreExtentProgram& p) {
                 const auto x = IR::U32{p.ir.ShiftLeftLogical(p.Local(0), p.ir.Imm32(3U))};
                 const auto y = IR::U32{p.ir.ShiftLeftLogical(p.Local(1), p.ir.Imm32(5U))};
                 const auto z = IR::U32{p.ir.ShiftLeftLogical(p.Local(2), p.ir.Imm32(7U))};
                 return p.Plus(p.Plus(p.Pointer(), x), p.Plus(y, z));
             },
             false},
        Form{"pointer + ((x*8 - 32) + 48)",
             [](StoreExtentProgram& p) {
                 return p.Plus(p.Pointer(), p.Plus(IR::U32{p.ir.ISub(p.Scaled(p.Local(0), 8), p.ir.Imm32(32U))}, p.ir.Imm32(48U)));
             },
             false},
        Form{"pointer + (x + gx*8 + gz*2 + 3)*4",
             [](StoreExtentProgram& p) {
                 const auto index = p.Plus(p.Plus(p.Local(0), p.Scaled(p.Group(0), 8)), p.Plus(p.Scaled(p.Group(2), 2), p.ir.Imm32(3U)));
                 return p.Plus(p.Pointer(), p.Scaled(index, 4));
             },
             false},
        // Wraps modulo 2^32 from x = 4 on: the bound holds, and is not tight.
        Form{"pointer + x*0x40000000 + y*4", [](StoreExtentProgram& p) {
                 return p.Plus(p.Plus(p.Pointer(), p.Scaled(p.Local(0), 0x40000000U)), p.Scaled(p.Local(1), 4));
             },
             true},
        Form{"pointer + (gx<<31) + x*4", [](StoreExtentProgram& p) {
                 return p.Plus(p.Plus(p.Pointer(), IR::U32{p.ir.ShiftLeftLogical(p.Group(0), p.ir.Imm32(31U))}), p.Scaled(p.Local(0), 4));
             },
             true},
    };
    const std::array<u32, 7> pointer_words{0x1000U, 0x1234U, 0x12ffU, 0x7ffffffcU, 0xfffffff0U, 0xffffff04U, 0xffffffffU};
    const std::array<Dims, 4> blocks{Dims{1, 1, 1}, Dims{4, 2, 1}, Dims{8, 1, 3}, Dims{5, 3, 2}};
    const std::array<Dims, 3> grids{Dims{1, 1, 1}, Dims{2, 3, 1}, Dims{3, 1, 4}};
    const std::array<u64, 3> binding_sizes{u64{1} << 20, 300, 40};
    const VideoCommon::NativeStorageCaps caps;
    u64 checked = 0, tight = 0, clipped = 0;
    for (const Form& form : forms) {
        for (const u32 alignment : {16U, 256U}) {
            StoreExtentProgram p;
            p.Store(form.low(p));
            p.program.blocks = {&p.block};
            p.program.post_order_blocks = {&p.block};
            p.program.stage = Shader::Stage::Compute;
            p.host.min_ssbo_alignment = alignment;
            Shader::Optimization::GlobalMemoryToStorageBufferPass(p.env, p.program, p.host);
            const auto& descriptor = p.Descriptor();
            INFO(form.name << " alignment " << alignment);
            REQUIRE(descriptor.write_proof == StorageWriteProof::Proven);
            const IR::Inst* store = nullptr;
            for (const auto& inst : p.block.Instructions()) {
                if (inst.GetOpcode() == IR::Opcode::WriteStorage32) store = &inst;
            }
            REQUIRE(store != nullptr);
            for (const u32 pointer_word : pointer_words) {
                const u64 prefix = pointer_word & (alignment - 1);
                for (const Dims& block : blocks) {
                    for (const Dims& grid : grids) {
                        const auto reach = Shader::ResolveStorageWriteExtent(descriptor.write_extent, block, grid);
                        REQUIRE(reach);
                        for (const u64 binding_size : binding_sizes) {
                            const auto mark = VideoCommon::PlanNativeStorageMark(
                                binding_size, prefix, caps, {VideoCommon::NativeWriteReach::State::Resolved, *reach});
                            REQUIRE(mark.by_extent);
                            REQUIRE(mark.size <= binding_size);
                            u64 furthest = 0, furthest_inside = 0;
                            Dims local, group;
                            for (group[2] = 0; group[2] < grid[2]; ++group[2])
                            for (group[1] = 0; group[1] < grid[1]; ++group[1])
                            for (group[0] = 0; group[0] < grid[0]; ++group[0])
                            for (local[2] = 0; local[2] < block[2]; ++local[2])
                            for (local[1] = 0; local[1] < block[1]; ++local[1])
                            for (local[0] = 0; local[0] < block[0]; ++local[0]) {
                                const u64 end = u64{EvaluateOffset(store->Arg(1), pointer_word, local, group)} + 4;
                                furthest = (std::max)(furthest, end);
                                ++checked;
                                if (end <= binding_size) furthest_inside = (std::max)(furthest_inside, end);
                            }
                            INFO("pointer " << pointer_word << " binding " << binding_size << " block " << block[0] << ","
                                            << block[1] << "," << block[2] << " grid " << grid[0] << "," << grid[1] << ","
                                            << grid[2]);
                            // No store that fits the binding ends past the mark.
                            REQUIRE(furthest_inside <= mark.size);
                            if (!form.wraps) {
                                // Nothing wraps: the furthest store ends exactly at prefix + reach.
                                REQUIRE(furthest == prefix + *reach);
                                if (furthest <= binding_size) {
                                    REQUIRE(mark.size == furthest);
                                    ++tight;
                                } else {
                                    REQUIRE(mark.size == binding_size);
                                    ++clipped;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    // The loops ran, on both sides of the binding size.
    REQUIRE(checked > 100000);
    REQUIRE(tight > 100);
    REQUIRE(clipped > 100);
}

TEST_CASE("A written native binding marks its resolved write reach instead of the window", "[native-gpu][storage-ranges]") {
    using VideoCommon::NativeStorageCaps;
    using VideoCommon::NativeWriteReach;
    using VideoCommon::PlanNativeStorageMark;
    using State = NativeWriteReach::State;
    constexpr u64 MiB = u64{1} << 20;
    const NativeStorageCaps caps;
    const u64 bound = 32 * MiB + 0x40;
    // Below the window: the prefix plus the reach, far less than the 8 MiB the window would mark.
    auto mark = PlanNativeStorageMark(bound, 0x40, caps, {State::Resolved, 4096});
    REQUIRE(mark.size == 0x40 + 4096);
    REQUIRE(mark.by_extent);
    // Between the window and what is bound: more than the window (the Ocarina video program writes 15.8 MiB).
    mark = PlanNativeStorageMark(bound, 0x40, caps, {State::Resolved, 1920ULL * 1080 * 8});
    REQUIRE(mark.size == 0x40 + 1920ULL * 1080 * 8);
    REQUIRE(mark.size > 0x40 + 8 * MiB);
    REQUIRE(mark.by_extent);
    // Past what is bound: what is bound, at the edge and beyond, without wrapping on a huge reach.
    REQUIRE(PlanNativeStorageMark(bound, 0x40, caps, {State::Resolved, 32 * MiB - 1}).size == bound - 1);
    REQUIRE(PlanNativeStorageMark(bound, 0x40, caps, {State::Resolved, 32 * MiB}).size == bound);
    REQUIRE(PlanNativeStorageMark(bound, 0x40, caps, {State::Resolved, 32 * MiB + 1}).size == bound);
    REQUIRE(PlanNativeStorageMark(bound, 0x40, caps, {State::Resolved, ~u64{0}}).size == bound);
    REQUIRE(PlanNativeStorageMark(bound, 0x40, caps, {State::Resolved, ~u64{0}}).by_extent);
    REQUIRE(PlanNativeStorageMark(0x20, 0x40, caps, {State::Resolved, 8}).size == 0x20);
    // An unaligned pointer: the prefix counts, for each prefix.
    for (const u64 prefix : {u64{0}, u64{1}, u64{0xff}}) {
        REQUIRE(PlanNativeStorageMark(bound, prefix, caps, {State::Resolved, 100}).size == prefix + 100);
    }
    // No proof, no resolution, not a written compute binding: the window as before, whatever `bytes` holds.
    for (const State state : {State::NotApplicable, State::Unproven, State::Unresolved}) {
        mark = PlanNativeStorageMark(bound, 0x40, caps, {state, 4096});
        REQUIRE(mark.size == 0x40 + 8 * MiB);
        REQUIRE_FALSE(mark.by_extent);
    }
    REQUIRE(PlanNativeStorageMark(MiB, 0x40, caps, {State::Unproven, 0}).size == MiB);
    // The mark window key still applies there, and not to a resolved reach.
    NativeStorageCaps no_window;
    no_window.mark_window_bytes = 0;
    REQUIRE(PlanNativeStorageMark(bound, 0x40, no_window, {State::Unproven, 0}).size == bound);
    REQUIRE(PlanNativeStorageMark(bound, 0x40, no_window, {State::Resolved, 4096}).size == 0x40 + 4096);
}

TEST_CASE("Unproven written descriptors of a native program are counted and logged within a budget", "[native-gpu][storage-ranges]") {
    using Descriptor = Shader::StorageBufferDescriptor;
    // The first 512, then one in 1024.
    for (u64 total = 1; total <= 512; ++total) REQUIRE(VideoCommon::ShouldLogNativeStorageUnproven(total));
    REQUIRE_FALSE(VideoCommon::ShouldLogNativeStorageUnproven(513));
    REQUIRE_FALSE(VideoCommon::ShouldLogNativeStorageUnproven(1023));
    REQUIRE(VideoCommon::ShouldLogNativeStorageUnproven(1024));
    REQUIRE_FALSE(VideoCommon::ShouldLogNativeStorageUnproven(1025));
    REQUIRE(VideoCommon::ShouldLogNativeStorageUnproven(2048));

    VideoCommon::native_storage_extent_proven = 0;
    VideoCommon::native_storage_extent_unproven = 0;
    const std::vector<Descriptor> descriptors{
        {0, 0x160, 1, false, {}, StorageWriteProof::NotWritten, 0},
        {0, 0x168, 1, true, {true, 20, {}, {}}, StorageWriteProof::Proven, 0},
        {0, 0x170, 1, true, {}, StorageWriteProof::NotAffine, 77},
        {0, 0x178, 1, true, {true, 8, {4, 0, 0}, {}}, StorageWriteProof::Proven, 0},
        {0, 0x180, 1, true, {}, StorageWriteProof::GlobalWriteLeft, 0},
    };
    struct Line {
        u32 offset;
        StorageWriteProof reason;
        u32 detail;
        u64 unproven, proven;
        bool operator==(const Line&) const = default;
    };
    std::vector<Line> lines;
    const auto log = [&lines](const Descriptor& d, u64 unproven, u64 proven) {
        lines.push_back({d.cbuf_offset, d.write_proof, d.write_proof_detail, unproven, proven});
    };
    VideoCommon::NoteNativeStorageWriteProofs(descriptors, log);
    // One line per written descriptor without a proof, each with the totals as they stand; reads are not counted.
    REQUIRE(lines == std::vector<Line>{{0x170, StorageWriteProof::NotAffine, 77, 1, 1},
                                       {0x180, StorageWriteProof::GlobalWriteLeft, 0, 2, 2}});
    REQUIRE(VideoCommon::native_storage_extent_proven == 2);
    REQUIRE(VideoCommon::native_storage_extent_unproven == 2);
    // Past the budget the totals keep counting and the lines stop, until the next multiple of 1024.
    lines.clear();
    VideoCommon::native_storage_extent_unproven = 511;
    VideoCommon::NoteNativeStorageWriteProofs(descriptors, log);
    REQUIRE(lines == std::vector<Line>{{0x170, StorageWriteProof::NotAffine, 77, 512, 3}});
    REQUIRE(VideoCommon::native_storage_extent_unproven == 513);
    REQUIRE(VideoCommon::native_storage_extent_proven == 4);
    lines.clear();
    VideoCommon::native_storage_extent_unproven = 1022;
    VideoCommon::NoteNativeStorageWriteProofs(descriptors, log);
    REQUIRE(lines == std::vector<Line>{{0x180, StorageWriteProof::GlobalWriteLeft, 0, 1024, 6}});
    VideoCommon::native_storage_extent_proven = 0;
    VideoCommon::native_storage_extent_unproven = 0;
}

// BEGIN pure-lowering: only LowerToMaxwell output words (tools/native-shader-harness extracts this region).
// RED type field: Ampere bits 73-75 and Maxwell bits 20-22 share the numbering 0 U32, 1 S32, 3 F32 (S1 in
// docs/history/native-shader-gaps-record.md; Mesa NAK sm70_encode.rs set_atom_type, kuterd nv_isa_solver SM89 RED).
namespace {
constexpr u64 kMaxwellRed = 0xebf;
std::vector<u64> LowerReduction(const Native& red) {
    const std::array<Native, 2> input{{red, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    INFO("offset=" << lowered.error_offset << " error=" << lowered.error);
    REQUIRE(lowered);
    std::vector<u64> words;
    for (const u64 word : lowered.instructions)
        if ((word >> 52) == kMaxwellRed) words.push_back(word);
    return words;
}
} // namespace

TEST_CASE("Native global reduction translates the F32 type from the logged uniform-pointer word", "[native-shader][red-type]") {
    // FE log: ff00798e 00000001 0c10e704 000fe200 = RED.E.ADD.F32.FTZ.RN.STRONG.GPU [UR4], R1.
    const auto words = LowerReduction(Native{{0xff00798e, 0x00000001, 0x0c10e704, 0x000fe200}});
    REQUIRE(words.size() == 1);
    const u64 word = words[0];
    REQUIRE(((word >> 16) & 0xf) == 7);    // @PT
    REQUIRE((word & 0xff) == 1);           // value register R1
    REQUIRE(((word >> 8) & 0xff) == 250);  // the pointer pair copied from UR4/UR5 into scratch R250/R251
    REQUIRE(((word >> 20) & 7) == 3);      // Maxwell size F32
    REQUIRE(((word >> 23) & 7) == 0);      // ADD
    REQUIRE(((word >> 48) & 1) == 1);      // .E
}

TEST_CASE("Native global reduction keeps U32 and carries S32 through the register-pointer path", "[native-shader][red-type]") {
    const u32 types[] = {0, 1, 3};
    for (const u32 type : types) {
        const auto words = LowerReduction(Native{{0x0000798e, 3, 0x0010e100 | (type << 9), 0}});
        REQUIRE(words.size() == 1);
        REQUIRE(((words[0] >> 20) & 7) == type);
        REQUIRE((words[0] & 0xff) == 3);
        REQUIRE(((words[0] >> 8) & 0xff) == 0);
        REQUIRE(((words[0] >> 23) & 7) == 0);
    }
    // U32 keeps the exact word the lowering produced before the type was read (type bits zero).
    const auto u32_word = LowerReduction(Native{{0x0000798e, 3, 0x0110e100, 0}});
    REQUIRE(u32_word.size() == 1);
    REQUIRE(u32_word[0] == (0xebf8000000070000ULL | 3 | (u64{2} << 23) | (u64{1} << 48)));
    const auto s32_max = LowerReduction(Native{{0x0000798e, 3, 0x0110e300, 0}});
    REQUIRE(s32_max.size() == 1);
    REQUIRE(((s32_max[0] >> 20) & 7) == 1);
    REQUIRE(((s32_max[0] >> 23) & 7) == 2);
}

TEST_CASE("Native global reduction still rejects types and combinations Maxwell cannot express", "[native-shader][red-type]") {
    const auto rejected = [](u32 word0, u32 word2) {
        const std::array<Native, 2> input{{Native{{word0, 3, word2, 0}}, VertexTransform.back()}};
        return !Shader::Ampere::LowerToMaxwell(input);
    };
    constexpr u32 kRegister = 0x0000798e, kUniform = 0xff00798e; // register pointer / UR pointer
    for (const u32 type : {2U, 4U, 5U, 6U, 7U}) { // U64, F16x2, S64, F64, invalid
        REQUIRE(rejected(kRegister, 0x0010e100U | (type << 9)));
        REQUIRE(rejected(kUniform, 0x0c10e100U | (type << 9)));
    }
    for (const u32 operation : {1U, 2U, 3U, 4U, 5U, 6U, 7U}) { // F32 has only ADD on Maxwell
        REQUIRE(rejected(kRegister, 0x0010e700U | (operation << 23)));
        REQUIRE(rejected(kUniform, 0x0c10e700U | (operation << 23)));
    }
    for (const u32 operation : {3U, 4U}) { // S32 INC/DEC: the Maxwell recompiler would drop the atomic (S1.3)
        REQUIRE(rejected(kRegister, 0x0010e300U | (operation << 23)));
    }
    REQUIRE(rejected(kRegister, 0x0010e700U | (8U << 23))); // EXCH (bit 90 is part of the uniform-form flags)
    // Bit 80, which the Atom row names, is not accepted by the form; bit 76 (next to the type), which this case set
    // before, is now refused earlier as a bit the row does not know (S16.9 M14).
    const std::array<Native, 2> input{{Native{{kRegister, 3, 0x0011e100, 0}}, VertexTransform.back()}};
    REQUIRE(Shader::Ampere::LowerToMaxwell(input).error == "native global reduction mode");
}
// S15.7 T2: FSWZADD 0xeb is lowered as the 0x50f8 FSWZADD with the Maxwell byte 0xd7 and, on the same predicate, the
// sign flip of the destination in place (LOP32I.XOR 0x80000000); it is counted as a declared mitigation. 0x66 and 0x5a emit
// what they did and count nothing; any other byte is refused with the same message.
TEST_CASE("Native swizzled add with move lanes lowers to a negated table entry under the same guard", "[native-shader][red-type]") {
    const auto lower = [](u32 word0, u32 swizzle) {
        const std::array<Native, 2> input{{Native{{word0, swizzle, 5, 0}}, VertexTransform.back()}};
        return Shader::Ampere::LowerToMaxwell(input);
    };
    for (const u32 word0 : {0x100c7822U, 0x100c0822U, 0x10100822U}) { // @PT R12; @P0 R12; @P0 R16 = the a source
        const auto lowered = lower(word0, 0xeb);
        REQUIRE(lowered);
        REQUIRE(lowered.relaxed_swizzled_moves == 1);
        const u32 dest = (word0 >> 16) & 0xff, a = word0 >> 24, guard = (word0 >> 12) & 0xf;
        bool found = false;
        for (size_t i = 0; i + 1 < lowered.instructions.size(); ++i) {
            const u64 add = lowered.instructions[i], flip = lowered.instructions[i + 1];
            if ((add >> 48) != (0x50f8000000000000ULL >> 48)) continue;
            found = true;
            REQUIRE((add & 0xff) == dest);
            REQUIRE(((add >> 8) & 0xff) == a);
            REQUIRE(((add >> 20) & 0xff) == 5);
            REQUIRE(((add >> 28) & 0xff) == 0xd7);
            REQUIRE(((add >> 16) & 0xf) == guard);
            REQUIRE(flip == (0x0400000000000000ULL | (u64{guard} << 16) | dest | (u64{dest} << 8) |
                             (u64{0x80000000} << 20) | (u64{2} << 53)));
        }
        REQUIRE(found);
    }
    for (const auto& [swizzle, maxwell] : {std::pair<u32, u32>{0x66, 0x99}, std::pair<u32, u32>{0x5a, 0xa5}}) {
        const auto lowered = lower(0x100c7822U, swizzle);
        REQUIRE(lowered);
        REQUIRE(lowered.relaxed_swizzled_moves == 0);
        size_t adds = 0, flips = 0;
        for (const u64 word : lowered.instructions) {
            if ((word >> 48) == (0x50f8000000000000ULL >> 48)) {
                ++adds;
                REQUIRE(((word >> 28) & 0xff) == maxwell);
            }
            flips += (word >> 58) == (0x0400000000000000ULL >> 58) && ((word >> 20) & 0xffffffffULL) == 0x80000000ULL;
        }
        REQUIRE(adds == 1);
        REQUIRE(flips == 0);
    }
    for (const u32 swizzle : {0x00U, 0x14U, 0xd7U}) {
        const auto refused = lower(0x100c7822U, swizzle);
        REQUIRE_FALSE(refused);
        REQUIRE(refused.error == "native swizzled add mode");
    }
}

// END pure-lowering

// [merge-red-ops]: bits 87-89 pick the reduction operation. The unsigned minimum (0x0090e100) used to be a rejection in
// the case above; it is accepted on purpose and must reduce like the maximum does, with the full pointer and every
// register preserved.
TEST_CASE("Native unsigned global minimum preserves full pointers and all registers", "[native-shader]") {
    const std::array<Native, 2> input{{{{0x0600798e, 4, 0x0090e100, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 reductions = 0;
    for (const auto& inst : block.Instructions()) reductions += inst.GetOpcode() == IR::Opcode::GlobalAtomicUMin32;
    REQUIRE(reductions == 1);
    for (u32 current : {0U, 1U, 0x7fffffffU, 0x80000000U, 0xffffffffU})
        for (u32 operand : {0U, 1U, 0x7fffffffU, 0x80000000U, 0xffffffffU}) {
            ScalarNativeMachine machine;
            for (u32 i = 0; i < 255; ++i) machine.regs[i] = i * 37 + 1;
            machine.regs[6] = 0xfffffff0;
            machine.regs[7] = 0x29;
            machine.regs[4] = operand;
            machine.predicates.fill(true);
            const auto registers = machine.regs;
            const auto predicates = machine.predicates;
            machine.global[0x29fffffff0ULL] = current;
            machine.global[0x29fffffff4ULL] = 0xcafebeef;
            machine.Execute(block);
            REQUIRE(machine.global[0x29fffffff0ULL] == std::min(current, operand));
            REQUIRE(machine.global[0x29fffffff4ULL] == 0xcafebeef);
            REQUIRE(machine.regs == registers);
            REQUIRE(machine.predicates == predicates);
        }
}

TEST_CASE("Merged uniform forms reserve high banks before preserving guest aliases", "[native-shader]") {
    const Native operation = GENERATE(
        Native{{0x001172be, 4, 0x08000000, 0}},
        Native{{0x000472be, 17, 0x08000000, 0}},
        Native{{0x04117896, 0x9910, 0x0800003f, 0}},
        Native{{0x11047896, 0x9910, 0x0800003f, 0}},
        Native{{0x3f117883, 1, 0x08000000, 0}},
        Native{{0x05117291, 8, 0x0f8e003f, 0}},
        Native{{0x11047291, 8, 0x0f8e003f, 0}},
        Native{{0x05047291, 17, 0x0f8e003f, 0}},
        Native{{0xff1c7984, 0x13011, 0x08000800, 0}},
        Native{{0xff007988, 0x13020, 0x08000811, 0}},
        Native{{0xff00798e, 0, 0x0c10e110, 0}},
        Native{{0x11307526, 0xff, 0x080e0021, 0x000e6200}});
    const std::array<Native, 3> input{{
        {{0x00c97802, 0x13579bdf, 0xf00, 0}}, operation, VertexTransform.back(),
    }};
    const auto unsafe = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE_FALSE(unsafe);
    REQUIRE(unsafe.error == "native program uses lowering scratch registers");
    const auto shadowed = Shader::Ampere::LowerToMaxwell(input, {}, true);
    INFO(shadowed.error << " offset=" << shadowed.error_offset);
    REQUIRE(shadowed);
}

TEST_CASE("Merged high uniform bit reversal preserves the actual guest register alias", "[native-shader]") {
    const bool high_source = GENERATE(false, true);
    const u32 source = high_source ? 17U : 4U, destination = high_source ? 4U : 17U;
    const auto ur = [](u32 index) { return 216U - (index / 16) * 16 + index % 16; };
    const std::array<Native, 3> input{{
        {{0x00c97802, 0x13579bdf, 0xf00, 0}},
        {{0x72beU | (destination << 16), source, 0x08000000, 0}}, VertexTransform.back(),
    }};
    for (u32 value : {0U, 1U, 0x01234567U, 0x80000000U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs[ur(source)] = value;
        for (u32 index = 160; index < 168; ++index) machine.regs[index] = 0xabc00000U + index;
        const auto before = machine.regs;
        machine.predicates = {true, false, true, false, true, false, true};
        const auto predicates = machine.predicates;
        ExecutePredicatedScalarNative(input, machine, true);
        u32 expected{};
        for (u32 bit = 0; bit < 32; ++bit) expected |= ((value >> bit) & 1U) << (31 - bit);
        REQUIRE(machine.regs[ur(destination)] == expected);
        REQUIRE(machine.regs[256 + 201] == 0x13579bdfU);
        for (u32 index = 160; index < 168; ++index) REQUIRE(machine.regs[index] == before[index]);
        REQUIRE(machine.predicates == predicates);
    }
}

TEST_CASE("Native partial gathers pack selected texels without overwriting aliased coordinates", "[native-shader]") {
    const u32 mask = GENERATE(1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U, 11U, 12U, 13U, 14U);
    const bool alias = GENERATE(false, true);
    const u32 count = static_cast<u32>(std::popcount(mask));
    const u32 destination = alias ? (count == 1 ? 5U : 4U) : 16U;
    const u32 second = count > 2 ? 9U : 255U;
    const std::array<Native, 2> input{{
        {{0x04007b63U | (destination << 16), 0x30800805, 0x001e0000U | (mask << 8) | second, 0}},
        VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == 2);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<std::pair<u32, u32>> copies;
    u32 gathers{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageGather) {
            ++gathers;
            REQUIRE(inst.Arg(0).U32() == 32);
            const auto* coordinates = inst.Arg(1).Inst();
            for (u32 i = 0; i < 2; ++i)
                REQUIRE(coordinates->Arg(i).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{4 + i});
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister && static_cast<u32>(inst.Arg(0).Reg()) < 250) {
            REQUIRE(inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister);
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()),
                static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
        }
    }
    REQUIRE(gathers == 1);
    std::vector<std::pair<u32, u32>> expected;
    u32 packed{};
    for (u32 channel = 0; channel < 4; ++channel) if (mask & (1U << channel)) {
        expected.emplace_back(packed < 2 ? destination + packed : second + packed - 2, 250 + channel);
        ++packed;
    }
    REQUIRE(copies == expected);
    auto invalid = input;
    invalid[0].words[2] &= ~0xf00U;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
    invalid = input;
    invalid[0].words[1] = (invalid[0].words[1] & ~0xffU) | 250U;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
}

TEST_CASE("Native split cancellation discards only the inner frame at a parent join", "[native-shader]") {
    std::array<Native, 16> input{{
        {{0x7945, 224, 0x03800000, 0}},
        {{0x17945, 160, 0x03800000, 0}},
        {{0x27945, 80, 0x03800000, 0}},
        {{0x20942, 0, 0x03800000, 0}},
        {{0x8947, 32, 0x03800000, 0}},
        {{0x7947, 80, 0x03800000, 0}},
        {{0x27802, 99, 0xf00, 0}},
        {{0x27941, 0, 0x03800000, 0}},
        {{0x27802, 2, 0xf00, 0}},
        {{0x7947, 16, 0x03800000, 0}},
        {{0x27802, 99, 0xf00, 0}},
        {{0x17941, 0, 0x03800000, 0}},
        {{0x37802, 3, 0xf00, 0}},
        {{0x7918, 0, 0, 0}},
        {{0x7941, 0, 0x03800000, 0}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    auto broken = input;
    broken[4].words[0] ^= 0x8000;
    RequireTokenRefusal(broken);
    broken = input;
    broken[4].words[1] = 48; // The complementary path must reach the inner sync.
    RequireTokenRefusal(broken);
    broken = input;
    broken[5].words[1] = 128; // The canceled path cannot bypass its parent join.
    RequireTokenRefusal(broken);
    std::vector<u64> code(0x50 / 8);
    for (const auto word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class BarrierEnvironment final : public EmptyEnvironment {
    public:
        explicit BarrierEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    INFO(cfg.Dot());
    const auto location = [&](u32 native) {
        const u32 offset = lowered.source_instruction_offsets[native];
        return Shader::Maxwell::Location{0x50 + offset * 8 + ((offset + 1) / 3) * 8};
    };
    for (const bool predicate : {false, true}) {
        const auto* block = &*cfg.Functions().front().blocks.begin();
        bool inner_continuation{}, parent_continuation{}, exited{};
        for (u32 step = 0; step < 64 && block; ++step) {
            if (!block->begin.IsVirtual()) {
                inner_continuation |= block->Contains(location(8));
                parent_continuation |= block->Contains(location(12));
            }
            if (block->end_class == Shader::Maxwell::Flow::EndClass::Exit) { exited = true; break; }
            const auto [pred, inverted] = block->cond.GetPred();
            REQUIRE(block->cond.GetFlowTest() == IR::FlowTest::T);
            REQUIRE((pred == IR::Pred::P0 || pred == IR::Pred::PT));
            block = ((pred == IR::Pred::PT || predicate) != inverted) ? block->branch_true : block->branch_false;
        }
        REQUIRE(exited);
        REQUIRE(inner_continuation == !predicate);
        REQUIRE(parent_continuation);
    }
}

TEST_CASE("Native uniform loads retain the full five-bit constant buffer bank", "[native-shader]") {
    const u32 bank = GENERATE(0U, 17U, 24U, 31U);
    const std::array<Native, 2> input{{
        {{0x00067ab9, (bank << 22) | 0x1600U, 0x00000a00, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.constants[(u64{bank} << 32) | 0x58] = 0xfffffff0;
    machine.constants[(u64{bank} << 32) | 0x5c] = 0x29;
    machine.regs[224] = 0xcafebeef;
    machine.Execute(block);
    REQUIRE(machine.regs[222] == 0xfffffff0);
    REQUIRE(machine.regs[223] == 0x29);
    REQUIRE(machine.regs[224] == 0xcafebeef);
}

TEST_CASE("Native partial gathers respect the extended uniform shadow boundary", "[native-shader]") {
    // The only extended uniform is UR62 (ULDC UR62), which lives in R182: the reserve starts there since S5 (it used to
    // start at R168 whenever any of UR16..UR62 was named), so R182 is the first register the gather may not touch and
    // R168, which was refused before, is an ordinary native register.
    const Native uniform{{0x003e7ab9, 0, 0x800, 0}};
    const Native gather{{0x04047b63, 0x30800805, 0x001e03ff, 0}};
    const std::array<Native, 3> valid{uniform, gather, VertexTransform.back()};
    REQUIRE(Shader::Ampere::LowerToMaxwell(valid));
    {
        auto below = valid;
        below[1].words[0] = (below[1].words[0] & 0x00ffffffU) | (168U << 24);
        REQUIRE(Shader::Ampere::LowerToMaxwell(below));
    }
    for (u32 mode = 0; mode < 5; ++mode) {
        auto invalid = valid;
        switch (mode) {
        case 0: invalid[1].words[0] = (invalid[1].words[0] & 0x00ffffffU) | (182U << 24); break;
        case 1: invalid[1].words[1] = (invalid[1].words[1] & ~0xffU) | 182U; break;
        case 2: invalid[1].words[0] = (invalid[1].words[0] & ~0x00ff0000U) | (182U << 16); break;
        case 3: invalid[1].words[2] = 0x001e07b6; break;
        // A dimension the gather does not take (bit 62 in the field 61-63); bit 80, set here before, is now refused
        // earlier as a bit the Tld4 row does not know (S16.9 M14; the depth form, bit 78, is lowered since S10.2).
        case 4: invalid[1].words[1] |= 1U << 30; break;
        }
        const auto refused = Shader::Ampere::LowerToMaxwell(invalid);
        REQUIRE_FALSE(refused);
        if (mode == 4) REQUIRE(refused.error == "native texture gather mode");
    }
}

TEST_CASE("Native register matrix transpose preserves every b16 tag and source alias", "[native-shader]") {
    const u32 destination = GENERATE(4U, 5U, 40U);
    const std::array<Native, 2> input{{{{0x0400723aU | (destination << 16), 0, 0, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
    std::array<std::array<bool, 7>, 32> predicates{};
    for (u32 lane = 0; lane < 32; ++lane) {
        registers[lane].fill(0xabcdef01);
        const u32 row = lane / 4, col = (lane % 4) * 2;
        registers[lane][4] = (row * 100 + col) | ((row * 100 + col + 1) << 16);
        predicates[lane] = {true, false, true, false, true, false, true};
    }
    const auto original = registers;
    const auto original_predicates = predicates;
    ExecuteNativeWarp(block, ~0U, registers, predicates);
    for (u32 lane = 0; lane < 32; ++lane) {
        const u32 row = lane / 4, col = (lane % 4) * 2;
        REQUIRE(registers[lane][destination] == ((col * 100 + row) | (((col + 1) * 100 + row) << 16)));
        for (u32 reg = 0; reg < 240; ++reg)
            if (reg != destination) REQUIRE(registers[lane][reg] == original[lane][reg]);
    }
    REQUIRE(predicates == original_predicates);
    auto invalid = input;
    // A bit of word 2 the Movm row names (78) and the transpose form does not take; bit 64, set here before, is now
    // refused earlier as a bit the row does not know (S16.9 M14).
    invalid[0].words[2] = 1U << 14;
    REQUIRE(Shader::Ampere::LowerToMaxwell(invalid).error == "native register matrix transpose mode");
    invalid = input;
    invalid[0].words[0] &= ~0xf000U;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
}

TEST_CASE("Native packed half predicates retain unordered thresholds and independent outputs", "[native-shader]") {
    const bool broadcast = GENERATE(false, true);
    const std::array<Native, 2> input{{{{0x13007434, 0x292d292d, broadcast ? 0x03c6e800U : 0x03c6e000U, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const std::array<u16, 9> halves{0, 0x8000, 0x292c, 0x292d, 0x292e, 0x7c00, 0xfc00, 0x7e01, 0xfe01};
    for (u16 low : halves) for (u16 high : halves) {
        ScalarNativeMachine machine;
        machine.regs.fill(0x12345678);
        machine.regs[19] = low | (u32{high} << 16);
        machine.predicates = {true, false, true, false, true, false, true};
        const auto original = machine.regs;
        auto expected = machine.predicates;
        const auto compare = [](u16 value) {
            const float number = DecodeTestHalf(value);
            return std::isnan(number) || number >= DecodeTestHalf(0x292d);
        };
        expected[3] = compare(low);
        expected[4] = compare(broadcast ? low : high);
        machine.Execute(block);
        REQUIRE(machine.predicates == expected);
        for (u32 reg = 0; reg < 240; ++reg) REQUIRE(machine.regs[reg] == original[reg]);
    }
    auto invalid = input;
    invalid[0].words[2] |= 0x10000;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(invalid));
}

TEST_CASE("Native integer multiply preserves negated uniform operands and wrapping addends", "[native-shader]") {
    const bool uniform_addend = GENERATE(false, true);
    const u32 destination = GENERATE(0U, 1U, 5U);
    const std::array<Native, 2> input{{
        {{(destination << 16) | (0U << 24) | (uniform_addend ? 0x7e24U : 0x7c24U),
          0x80000004, 0x0f8e0201, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const std::array<u32, 7> values{0,1,2,0x7fffffffU,0x80000000U,0xfffffffeU,0xffffffffU};
    for (u32 uniform : values) for (u32 left : values) for (u32 right : values) {
        ScalarNativeMachine machine;
        machine.regs.fill(0x12345678);
        machine.regs[0] = left; machine.regs[1] = right; machine.regs[220] = uniform;
        machine.predicates = {true,false,true,false,true,false,true};
        auto expected = machine.regs;
        const auto original_predicates = machine.predicates;
        expected[destination] = uniform_addend ? left * right - uniform : left * (0U - uniform) + right;
        machine.Execute(block);
        for (u32 reg = 0; reg < 240; ++reg) REQUIRE(machine.regs[reg] == expected[reg]);
        REQUIRE(machine.predicates == original_predicates);
    }
}

TEST_CASE("Native VPRS index exports retain their identity separately from viewport masks", "[native-shader]") {
    const std::array<Native, 2> input{{{{0xff007322, 0x00005c04, 0xff, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 exports{};
    for (const auto& inst : block.Instructions()) if (inst.GetOpcode() == IR::Opcode::SetAttribute) {
        REQUIRE(inst.Arg(0).Attribute() == IR::Attribute::VprsTableIndex);
        REQUIRE(inst.Arg(1).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{4});
        ++exports;
    }
    REQUIRE(exports == 1);
    REQUIRE(IR::Attribute::VprsTableIndex != IR::Attribute::ViewportMask);
}

TEST_CASE("Captured native cursor vertex retains the four exact UV corners", "[.native-cursor-captured]") {
    const char* directory = std::getenv("EDEN_NATIVE_SHADER_FIXTURES");
    REQUIRE(directory != nullptr);
    const auto root = std::filesystem::path{directory};
    std::ifstream shader(root / "native-graphics-shader-1.bin", std::ios::binary | std::ios::ate);
    REQUIRE(shader.good());
    const size_t bytes = static_cast<size_t>(shader.tellg());
    REQUIRE(bytes > 128);
    std::vector<Native> source((bytes - 128) / sizeof(Native));
    shader.seekg(128);
    shader.read(reinterpret_cast<char*>(source.data()), source.size() * sizeof(Native));
    std::array<std::array<float,2>,4> inputs{};
    std::ifstream vertices(root / "vertex-input.bin", std::ios::binary);
    REQUIRE(vertices.good());
    vertices.read(reinterpret_cast<char*>(inputs.data()), sizeof(inputs));
    REQUIRE(vertices.gcount() == sizeof(inputs));
    REQUIRE(inputs == std::array<std::array<float,2>,4>{{{0,0},{1,0},{0,1},{1,1}}});
    for (const auto& input : inputs) {
        ScalarNativeMachine machine;
        machine.attributes[static_cast<u32>(IR::Attribute::Generic0X)] = std::bit_cast<u32>(input[0]);
        machine.attributes[static_cast<u32>(IR::Attribute::Generic0Y)] = std::bit_cast<u32>(input[1]);
        for (u32 bank = 0; bank < Shader::Info::MAX_CBUFS; ++bank) {
            std::ifstream constants(root / ("cbuf" + std::to_string(bank) + "-1.bin"), std::ios::binary);
            u32 value{}, offset{};
            while (constants.read(reinterpret_cast<char*>(&value), sizeof(value))) {
                machine.constants[(u64{bank} << 32) | offset] = value;
                offset += 4;
            }
        }
        ExecutePredicatedScalarNative(source, machine);
        REQUIRE(std::bit_cast<float>(machine.attributes.at(static_cast<u32>(IR::Attribute::Generic1X))) == input[0]);
        REQUIRE(std::bit_cast<float>(machine.attributes.at(static_cast<u32>(IR::Attribute::Generic1Y))) == input[1]);
        // Captured camera projection uses w=-view_z, with a planar UI transform.
        REQUIRE(std::bit_cast<float>(machine.constants.at((u64{3} << 32) | 0x38)) == -1.0f);
        const float camera_depth = -std::bit_cast<float>(machine.constants.at((u64{3} << 32) | 0x6c));
        REQUIRE(std::bit_cast<float>(machine.attributes.at(static_cast<u32>(IR::Attribute::PositionW))) == camera_depth);
    }
}

TEST_CASE("Captured native intro vertex preserves visible clip positions", "[.native-intro-position]") {
    const char* directory = std::getenv("EDEN_NATIVE_SHADER_FIXTURES");
    REQUIRE(directory != nullptr);
    const auto root = std::filesystem::path{directory};
    std::ifstream shader(root / "native-graphics-shader-1.bin", std::ios::binary | std::ios::ate);
    REQUIRE(shader.good());
    const size_t bytes = static_cast<size_t>(shader.tellg());
    REQUIRE(bytes > 128);
    std::vector<Native> source((bytes - 128) / sizeof(Native));
    shader.seekg(128);
    shader.read(reinterpret_cast<char*>(source.data()), source.size() * sizeof(Native));
    std::array<std::array<float, 3>, 3> inputs{};
    std::ifstream vertices(root / "vertex-input.bin", std::ios::binary);
    vertices.read(reinterpret_cast<char*>(inputs.data()), sizeof(inputs));
    REQUIRE(vertices.gcount() == sizeof(inputs));
    for (const auto& input : inputs) {
        ScalarNativeMachine machine;
        for (u32 component = 0; component < 3; ++component)
            machine.attributes[static_cast<u32>(IR::Attribute::Generic0X) + component] = std::bit_cast<u32>(input[component]);
        for (u32 bank : {3U, 4U}) {
            std::ifstream constants(root / ("cbuf" + std::to_string(bank) + "-1.bin"), std::ios::binary);
            REQUIRE(constants.good());
            u32 value{}, offset{};
            while (constants.read(reinterpret_cast<char*>(&value), sizeof(value))) {
                machine.constants[(u64{bank} << 32) | offset] = value;
                offset += 4;
            }
        }
        const auto matrix = [&](u32 bank, u32 offset, const std::array<double, 4>& value) {
            std::array<double, 4> result{};
            for (u32 row = 0; row < (bank == 4 || offset == 0 ? 3U : 4U); ++row)
                for (u32 column = 0; column < 4; ++column)
                    result[row] += value[column] * std::bit_cast<float>(machine.constants.at((u64{bank} << 32) | (offset + row * 16 + column * 4)));
            if (bank == 4 || offset == 0) result[3] = 1.0;
            return result;
        };
        const auto expected = matrix(3, 0x70, matrix(3, 0, matrix(4, 0, {input[0], input[1], input[2], 1.0})));
        ExecutePredicatedScalarNative(source, machine);
        for (u32 component = 0; component < 4; ++component) {
            const float actual = std::bit_cast<float>(machine.attributes.at(static_cast<u32>(IR::Attribute::PositionX) + component));
            REQUIRE(std::abs(actual - expected[component]) < 0.0001 * std::max(1.0, std::abs(expected[component])));
        }
        REQUIRE(expected[3] > 0.0);
        REQUIRE(std::abs(expected[0]) < expected[3]);
        REQUIRE(std::abs(expected[1]) < expected[3]);
        REQUIRE(expected[2] > 0.0);
        REQUIRE(expected[2] < expected[3]);
    }
}

TEST_CASE("Native 2D mipmap query preserves selected channel coordinates and descriptor", "[native-shader]") {
    const u32 mask = GENERATE(1U, 2U);
    const u32 destination = GENERATE(0U, 4U, 20U);
    const std::array<Native, 2> input{{{{0x04007b69U | (destination << 16),
        0x208008ff, 0x000000ffU | (mask << 8), 0x100f4200}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == 2);
    REQUIRE(lowered.instructions.front() == (0xdf58008020070400ULL | destination | (u64{mask} << 31)));
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 queries{}, writes{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageQueryLod) {
            REQUIRE(inst.Arg(0).U32() == 32);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color2D);
            for (u32 i = 0; i < 2; ++i)
                REQUIRE(inst.Arg(1).Inst()->Arg(i).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{4 + i});
            ++queries;
        }
        if (inst.GetOpcode() == IR::Opcode::CompositeExtractF32x4) {
            REQUIRE(inst.Arg(1).U32() == ((mask - 1) ^ 1U));
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) {
            REQUIRE(inst.Arg(0).Reg() == IR::Reg{destination});
            ++writes;
        }
    }
    REQUIRE(queries == 1);
    REQUIRE(writes == 1);
}

TEST_CASE("Native mipmap queries reject unsupported modes and descriptor bank conflicts", "[native-shader]") {
    const Native query{{0x04007b69, 0x208008ff, 0x000002ff, 0x100f4200}};
    // Bits the Tmml row names and the form refuses: 53, 58 and 77 and 90 stand for 59, 60, 76 and 91, which this case
    // flipped before and which are now refused earlier as bits the row does not know (S16.9 M14).
    for (const auto [word, bit] : std::array<std::pair<u32,u32>, 7>{{{1,0}, {1,21}, {1,26}, {1,30}, {2,0}, {2,13}, {2,26}}}) {
        auto bad = query; bad.words[word] ^= 1U << bit;
        const auto refused = Shader::Ampere::LowerToMaxwell(std::array{bad, VertexTransform.back()});
        REQUIRE_FALSE(refused);
        if (word != 2 || bit != 0) REQUIRE(refused.error == "native texture mipmap level query mode");
    }
    for (u32 mask : {0U, 3U, 4U, 8U, 15U}) {
        auto bad = query; bad.words[2] = 255 | (mask << 8);
        REQUIRE(Shader::Ampere::LowerToMaxwell(std::array{bad, VertexTransform.back()}).error ==
                "native texture mipmap level query mode");
    }
    auto different_bank = query; different_bank.words[1] ^= 1U << 22;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(std::array{query, different_bank, VertexTransform.back()}));
    auto predicated = query; predicated.words[0] = (predicated.words[0] & ~0xf000U) | 0x9000;
    const auto lowered = Shader::Ampere::LowerToMaxwell(std::array{predicated, VertexTransform.back()});
    REQUIRE(lowered);
    const auto predicate = Shader::Maxwell::Instruction{lowered.instructions.front()}.Pred();
    REQUIRE(predicate.index == 1);
    REQUIRE(predicate.negated);
}

TEST_CASE("Native mipmap query encodes signed relative and unsigned absolute fractional LOD", "[native-shader]") {
    const u32 mask = GENERATE(1U, 2U);
    const std::array<Native, 2> input{{{{0x04007b69, 0x208008ff, 255U | (mask << 8), 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (const auto [absolute, relative] : std::array<std::pair<float,float>, 5>{{
        {2.75f, -1.5f}, {0.0f, -0.00390625f}, {0.00390625f, 0.5f},
        {15.99609375f, 8.25f}, {3.25f, 2.75f}}}) {
        const auto evaluate = [&](auto&& self, const IR::Value& value) -> u32 {
            if (value.IsImmediate()) return value.Type() == IR::Type::F32 ? std::bit_cast<u32>(value.F32()) : value.U32();
            const auto& inst = *value.Inst();
            const auto arg = [&](size_t i) { return self(self, inst.Arg(i)); };
            switch (inst.GetOpcode()) {
            case IR::Opcode::CompositeExtractF32x4:
                REQUIRE(inst.Arg(0).Inst()->GetOpcode() == IR::Opcode::BoundImageQueryLod);
                return std::bit_cast<u32>(inst.Arg(1).U32() == 0 ? absolute : relative);
            case IR::Opcode::FPMul32:
                return std::bit_cast<u32>(std::bit_cast<float>(arg(0)) * std::bit_cast<float>(arg(1)));
            case IR::Opcode::ConvertU32F32: return static_cast<u32>(std::bit_cast<float>(arg(0)));
            case IR::Opcode::ConvertS32F32: return static_cast<u32>(static_cast<s32>(std::bit_cast<float>(arg(0))));
            case IR::Opcode::BitwiseAnd32: return arg(0) & arg(1);
            default: throw std::logic_error("unexpected LOD encoding operation");
            }
        };
        u32 writes{};
        for (const auto& inst : block.Instructions()) {
            if (inst.GetOpcode() != IR::Opcode::SetRegister) continue;
            const u32 bits = evaluate(evaluate, inst.Arg(1));
            const float decoded = mask == 1 ? static_cast<float>(static_cast<s16>(bits)) / 256.0f
                                            : static_cast<float>(bits) / 256.0f;
            REQUIRE(decoded == (mask == 1 ? relative : absolute));
            ++writes;
        }
        REQUIRE(writes == 1);
    }
}


// The loop-back branch of the predicated-loop-exits program may target the SSY itself instead of the instruction after
// it. Flow keys blocks by address and keeps the stack of the first visit (control_flow.cpp AddLabel), so every
// iteration re-establishes the same reconvergence target instead of stacking one more: exactly what re-executing a
// native BSSY does to its barrier register. The CFG must stay finite, loop, and still close the scope once.
TEST_CASE("Native predicated loop may re-enter its reconvergence opener", "[native-shader]") {
    std::array<Native, 11> input{{
        {{0x27945, 144, 0x03800000, 0}},
        {{0x00007202, 1, 0xf00, 0}},
        {{0x8944, 16, 0x03c00000, 0}},
        {{0x7947, 0xffffffc0, 0x0383ffff, 0}}, // back to instruction 0 (the SSY)
        {{0x00057202, 0, 0xf00, 0}},
        {{0x7947, 48, 0x03800000, 0}},
        {{0x00057202, 1, 0xf00, 0}},
        {{0x00057202, 1, 0xf00, 0}},
        {{0x00057202, 1, 0xf00, 0}},
        {{0x27941, 0, 0x03800000, 0}}, VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    std::vector<u64> code(0x50 / 8);
    for (const u64 word : lowered.instructions) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    class LoopEnvironment final : public EmptyEnvironment {
    public:
        explicit LoopEnvironment(const std::vector<u64>& code_) : code{code_} { stage = Shader::Stage::VertexB; }
        u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
        const std::vector<u64>& code;
    } env{code};
    Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
    Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
    INFO(cfg.Dot());
    size_t block_count = 0;
    for (const auto& block : cfg.Functions().front().blocks) { (void)block; ++block_count; }
    REQUIRE(cfg.Functions().size() == 1);
    REQUIRE(block_count == 5); // finite: the back edge reuses the opener's block
    const auto location = [&](u32 index) {
        const u32 offset = lowered.source_instruction_offsets[index];
        return Shader::Maxwell::Location{0x50 + offset * 8 + ((offset + 1) / 3) * 8};
    };
    for (const u32 loops : {0U, 1U, 3U}) {
        u32 remaining = loops, opener_visits = 0;
        bool cleaned{}, joined{}, exited{};
        const auto* block = &*cfg.Functions().front().blocks.begin();
        for (u32 step = 0; step < 64 && block; ++step) {
            if (block->begin == location(0)) ++opener_visits;
            cleaned |= block->Contains(location(4));
            if (block->begin == location(9)) {
                joined = true;
                REQUIRE(block->stack.Peek(Shader::Maxwell::Flow::Token::SSY).has_value());
                REQUIRE(block->branch_true != nullptr);
                REQUIRE(block->branch_true->begin == location(10));
                REQUIRE_FALSE(block->branch_true->stack.Peek(Shader::Maxwell::Flow::Token::SSY).has_value());
            }
            if (block->end_class == Shader::Maxwell::Flow::EndClass::Exit) { exited = true; break; }
            const auto [pred, inverted] = block->cond.GetPred();
            REQUIRE(block->cond.GetFlowTest() == IR::FlowTest::T);
            REQUIRE((pred == IR::Pred::P0 || pred == IR::Pred::PT));
            // P0 is true while loops remain; the back edge decrements them.
            const bool taken = pred == IR::Pred::PT ? true : (remaining > 0) != inverted;
            if (block->begin == location(3) && remaining > 0) --remaining;
            block = taken ? block->branch_true : block->branch_false;
        }
        REQUIRE(exited);
        REQUIRE(cleaned);
        REQUIRE(joined);
        REQUIRE(opener_visits == 1 + loops);
    }
}

TEST_CASE("Native mip count queries preserve aliased input and scalar output", "[native-shader]") {
    const u32 dest = GENERATE(0U, 3U, 249U);
    const std::array<Native, 2> source{{
        {{0x00007b6fU | (dest << 16) | (dest << 24), 0x00800800, 0x000008ff, 0x100f4200}},
        VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(source);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == 2);
    REQUIRE(Shader::Maxwell::Decode(lowered.instructions[0]) == Shader::Maxwell::Opcode::TXQ);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    visitor.TXQ(lowered.instructions[0]);
    u32 queries = 0, writes = 0;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageQueryDimensions) {
            ++queries;
            REQUIRE(inst.Arg(0).U32() == 32);
            REQUIRE(inst.Arg(1).Inst()->Arg(0).Reg() == IR::Reg{dest});
            REQUIRE_FALSE(inst.Arg(2).U1());
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) {
            ++writes;
            REQUIRE(inst.Arg(0).Reg() == IR::Reg{dest});
            const auto* extract = inst.Arg(1).Inst();
            REQUIRE(extract->GetOpcode() == IR::Opcode::CompositeExtractU32x4);
            REQUIRE(extract->Arg(1).U32() == 3);
        }
    }
    REQUIRE(queries == 1);
    REQUIRE(writes == 1);
    // With a real second destination (bits 64-71 = R0 instead of RZ) the query goes through scratch R250 and is copied
    // out. The mask still selects one component, so only the first destination receives it: the second destination is
    // never written (it only holds the 3rd and 4th components). Same query, same value, one extra copy. A destination
    // at R248 or above has no room for the scratch pair and is still rejected.
    auto indirect = source;
    indirect[0].words[2] = 0x00000800;
    const auto indirect_lowered = Shader::Ampere::LowerToMaxwell(indirect);
    if (dest >= 248) {
        REQUIRE_FALSE(indirect_lowered);
        return;
    }
    REQUIRE(indirect_lowered);
    REQUIRE(indirect_lowered.instructions.size() == 3);
    Shader::ObjectPool<IR::Inst> indirect_pool;
    IR::Block indirect_block{indirect_pool};
    EmptyEnvironment indirect_env;
    Shader::Degradations indirect_visitor_degradations;
    Shader::Maxwell::TranslatorVisitor indirect_visitor{indirect_env, indirect_block, indirect_visitor_degradations};
    indirect_visitor.TXQ(indirect_lowered.instructions[0]);
    indirect_visitor.MOV_reg(indirect_lowered.instructions[1]);
    u32 indirect_queries = 0;
    std::vector<IR::Reg> written;
    const IR::Inst* scratch_value = nullptr;
    const IR::Inst* copied_value = nullptr;
    for (const auto& inst : indirect_block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageQueryDimensions) {
            ++indirect_queries;
            REQUIRE(inst.Arg(0).U32() == 32);
            REQUIRE(inst.Arg(1).Inst()->Arg(0).Reg() == IR::Reg{dest});
            REQUIRE_FALSE(inst.Arg(2).U1());
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) {
            written.push_back(inst.Arg(0).Reg());
            if (inst.Arg(0).Reg() == IR::Reg::R250) {
                scratch_value = inst.Arg(1).Inst();
            } else {
                copied_value = inst.Arg(1).Inst();
            }
        }
    }
    REQUIRE(indirect_queries == 1);
    REQUIRE(written == std::vector<IR::Reg>{IR::Reg::R250, IR::Reg{dest}});
    REQUIRE(scratch_value != nullptr);
    REQUIRE(scratch_value->GetOpcode() == IR::Opcode::CompositeExtractU32x4);
    REQUIRE(scratch_value->Arg(1).U32() == 3);               // the mip count, like the direct form
    REQUIRE(copied_value != nullptr);
    REQUIRE(copied_value->GetOpcode() == IR::Opcode::GetRegister);
    REQUIRE(copied_value->Arg(0).Reg() == IR::Reg::R250);    // the copy takes the scratch result unchanged
    // A bit the Txq row names and the form does not take (62) stays rejected; bit 76, beyond the component mask, which
    // this case set before, is now refused earlier as a bit the row does not know (S16.9 M14).
    auto invalid = source;
    invalid[0].words[1] |= 1U << 30;
    REQUIRE(Shader::Ampere::LowerToMaxwell(invalid).error == "native texture dimension query mode");
}

TEST_CASE("Heterogeneous buffer texture records require a proven matching tag branch", "[native-shader][buffer-texture-forms]") {
    // Mode 10 (Smell-D20): mode 0 behind 40 other compares of the same tag, past the ceiling of 32 candidates.
    const u32 mode = GENERATE(0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U);
    // S13.2 form A: the handle and the tag sit one record past the stride; a tag one record apart is another record.
    const u32 records = GENERATE(0U, 1U);
    const bool tag_other_record = GENERATE(false, true);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block entry{pool}, root{pool}, sample{pool}, exit{pool};
    entry.AddBranch(&root);
    if (mode == 4) entry.AddBranch(&sample);
    root.AddBranch(&sample);
    root.AddBranch(&exit);
    sample.AddBranch(&exit);
    if (mode == 6) sample.AddBranch(&sample);
    IR::IREmitter ir{root};
    const auto index = ir.GetReg(IR::Reg::R1);
    const auto pointer = ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x510U));
    const auto load_field = [&](IR::U32 record, u32 field, IR::Opcode opcode) {
        const auto relative = ir.IAdd(ir.IMul(record, ir.Imm32(160U)), ir.Imm32(field));
        const auto offset = ir.ISub(ir.IAdd(pointer, relative), ir.BitwiseAnd(pointer, ir.Imm32(0xfffffff0U)));
        const auto load = root.PrependNewInst(root.end(), opcode, {ir.Imm32(0U), offset});
        return IR::Value{&*load};
    };
    const IR::U32 handle{ir.CompositeExtract(load_field(index, 152U + 160U * records, IR::Opcode::LoadStorage64), 0)};
    IR::U32 tag{load_field(mode == 3 ? ir.GetReg(IR::Reg::R2) : index, 144U + 160U * (tag_other_record ? 1U - records : records), IR::Opcode::LoadStorage32)};
    if (mode == 2) tag = ir.BitwiseAnd(tag, ir.Imm32(7U));
    if (mode == 10) {
        for (u32 other = 0; other < 40; ++other) static_cast<void>(ir.IEqual(tag, ir.Imm32(100U + other)));
    }
    auto condition = mode == 1 ? ir.INotEqual(tag, ir.Imm32(1U)) : ir.IEqual(tag, ir.Imm32(1U));
    if (mode == 7) condition = ir.GetPred(IR::Pred::P0);
    if (mode >= 8) {
        const auto slot = ir.ShiftLeftLogical(ir.UMin(ir.ISub(tag, ir.Imm32(1U)), ir.Imm32(4U)), ir.Imm32(2U));
        const auto target = ir.GetCbuf(ir.Imm32(1U), ir.IAdd(slot, ir.Imm32(0xf0U)));
        condition = ir.IEqual(target, ir.Imm32(0x100U));
    }
    const auto reference = ir.ConditionRef(condition);
    IR::Program program;
    program.blocks = {&entry, &root, &sample, &exit};
    program.info.storage_buffers_descriptors.push_back({0, 0x510, 1, false});
    IR::AbstractSyntaxNode branch;
    branch.type = IR::AbstractSyntaxNode::Type::If;
    branch.data.if_node = {reference, &sample, &exit};
    program.syntax_list = {branch};
    Shader::Optimization::BufferTexture::Tracker tracker{program};
    const auto source = tracker.Find(handle);
    REQUIRE(source);
    const auto exclusions = tracker.Exclusions(*source, mode == 5 ? &root : &sample,
        [&](u32 bank, u32 offset) -> std::optional<u32> {
            if (mode != 8 || bank != 1 || offset < 0xf0 || offset > 0x100 || (offset & 3)) return {};
            return offset == 0xf0 ? 0x100U : offset == 0xf4 ? 0x200U : 0x300U;
        });
    const auto count = std::ranges::count_if(exclusions, [](const auto& guard) { return guard.mask != 0; });
    // Smell-D20: a search stopped at a ceiling is counted, never silent; one that ended on its own is not.
    const auto& forms = tracker.Forms();
    REQUIRE(forms.exclusion_list_full == (count == 4 ? 1U : 0U));
    // Compares of another record's tag are not candidates, so they never reach the ceiling.
    REQUIRE(forms.exclusion_candidates_capped == (mode == 10 && !tag_other_record ? 1U : 0U));
    REQUIRE(forms.exclusion_walk_capped == 0);
    REQUIRE(forms.exclusion_evaluation_capped == 0);
    if (count == 4 || (mode == 10 && !tag_other_record)) REQUIRE(forms.Any()); // so the [BufferTexture] line is written
    if (tag_other_record) {
        REQUIRE(count == 0); // the tag of another record says nothing about this one
        return;
    }
    if (mode == 10) {
        REQUIRE(count == 0); // the real compare came after the ceiling: the exclusion is lost, and counted above
        return;
    }
    if (mode <= 2) {
        REQUIRE(count == 1);
        const auto& guard = exclusions[0];
        REQUIRE(guard.offset == 144);
        REQUIRE(guard.mask == (mode == 2 ? 7U : ~0U));
        REQUIRE(guard.not_equal == (mode != 1));
        REQUIRE(guard.Matches(2U) == (mode != 1));
        REQUIRE(guard.Matches(1U) == (mode == 1));
        if (mode == 2) REQUIRE_FALSE(guard.Matches(0x80000001U));
    } else if (mode == 8) {
        REQUIRE(count == 4); // tags 0, 2, 3 and 4 fill the list; 5 to 7 are left out (counted as a full list)
        const auto excluded = [&](u32 tag_value) {
            return std::ranges::any_of(exclusions, [&](const auto& guard) { return guard.Matches(tag_value); });
        };
        REQUIRE(excluded(2U));
        REQUIRE_FALSE(excluded(1U));
        REQUIRE_FALSE(excluded(0x100U)); // Unproved tags retain strict binding validation.
    } else {
        REQUIRE(count == 0);
    }
}

TEST_CASE("Native global pointers do not infer buffer length from adjacent constants", "[native-gpu][storage-ranges]") {
    constexpr u64 mapped = 0x708000;
    // Captured DLSS feature output pointer at CB0+0x2d8 is followed by TIC266.
    // The last workgroup accesses megabytes of features, not a 266-byte descriptor.
    for (u64 following : {u64{0}, u64{1}, u64{266}, u64{1280}, u64{0x8110000000}}) {
        REQUIRE(VideoCommon::StorageBufferSize(mapped, following, true) == mapped);
    }
    REQUIRE(VideoCommon::StorageBufferSize(0, 266, true) == 0);
    REQUIRE(VideoCommon::StorageBufferSize(128, 266, true) == 128);
    // 7.9.2: a native pointer wants its whole mapped allocation (no 8 MiB ceiling); only the host limit narrows it.
    REQUIRE(VideoCommon::StorageBufferSize(u64{1} << 32, 266, true) == u64{1} << 32);
    REQUIRE(VideoCommon::StorageBufferSize(1920 * 1080 * 8, 0, true) == 1920u * 1080u * 8u); // 15.8 MiB, Ocarina bd700
    // The NVN branch and its fallback are unchanged.
    REQUIRE(VideoCommon::StorageBufferSize(u64{1} << 32, 0, false) == 8 * 1024 * 1024);
    REQUIRE(VideoCommon::StorageBufferSize(u64{1} << 32, u64{1} << 32, false) == 8 * 1024 * 1024);
    REQUIRE(VideoCommon::StorageBufferSize(mapped, 266, false) == 266);
    REQUIRE(VideoCommon::StorageBufferSize(mapped, 0, false) == mapped);
    REQUIRE(VideoCommon::StorageBufferSize(mapped, mapped + 1, false) == mapped);
    REQUIRE(VideoCommon::StorageBufferSize(mapped, 0x8110000000, false) == mapped);
}

TEST_CASE("Native storage window keys parse strictly in MiB", "[native-gpu][storage-ranges]") {
    using VideoCommon::ParseNativeStorageCapMiB;
    constexpr u64 MiB = u64{1} << 20;
    REQUIRE(ParseNativeStorageCapMiB("K", "1") == MiB);
    REQUIRE(ParseNativeStorageCapMiB("K", "8") == 8 * MiB);
    REQUIRE(ParseNativeStorageCapMiB("K", "4095") == 4095 * MiB);
    REQUIRE(ParseNativeStorageCapMiB("K", "0008") == 8 * MiB);
    for (const char* invalid : {"", "0", "0000", "4096", "9999", "10000", "-1", "+8", " 8", "8 ", "8M", "0x8", "1.5", "eight",
                                "18446744073709551624" /* 2^64 + 8: a sum that wraps must not read as 8 */}) {
        INFO("text '" << invalid << "'");
        REQUIRE_THROWS_AS(ParseNativeStorageCapMiB("K", invalid), std::invalid_argument);
    }
}

// Inventory 7.9.19: a native binding keeps its whole reach; what it marks as written and what it synchronizes on every
// use is a window behind the pointer. The window is on without any key.
TEST_CASE("Native storage windows cover the prefix and 8 MiB by default and never more than the binding", "[native-gpu][storage-ranges]") {
    using VideoCommon::NativeStorageCaps;
    using VideoCommon::NativeStorageWindow;
    using VideoCommon::ParseNativeStorageWindowMiB;
    using VideoCommon::ReadNativeStorageCaps;
    constexpr u64 MiB = u64{1} << 20;
    // Default: both windows are 8 MiB.
    const NativeStorageCaps none = ReadNativeStorageCaps();
    REQUIRE(none.mark_window_bytes == 8 * MiB);
    REQUIRE(none.sync_window_bytes == 8 * MiB);
    // Each key sets its own window; zero turns that window off.
    // Zero is a value here, unlike in `ParseNativeStorageCapMiB`. Checked through a flag so that a refusal fails this assertion
    // instead of escaping as an exception.
    const bool accepts_zero = [] {
        try {
            return ParseNativeStorageWindowMiB("K", "0") == 0;
        } catch (const std::invalid_argument&) {
            return false;
        }
    }();
    REQUIRE(accepts_zero);
    const NativeStorageCaps mark_off = ReadNativeStorageCaps("0", nullptr);
    REQUIRE(mark_off.mark_window_bytes == 0);
    REQUIRE(mark_off.sync_window_bytes == 8 * MiB);
    const NativeStorageCaps sync_32 = ReadNativeStorageCaps(nullptr, "32");
    REQUIRE(sync_32.mark_window_bytes == 8 * MiB);
    REQUIRE(sync_32.sync_window_bytes == 32 * MiB);
    REQUIRE(ParseNativeStorageWindowMiB("K", "0") == 0);
    REQUIRE(ParseNativeStorageWindowMiB("K", "16") == 16 * MiB);
    for (const char* invalid : {"", "00", "4096", "-1", "8M", "x"}) {
        INFO("text '" << invalid << "'");
        REQUIRE_THROWS_AS(ParseNativeStorageWindowMiB("K", invalid), std::invalid_argument);
    }
    try {
        (void)ReadNativeStorageCaps("8", "x");
        FAIL("an invalid synchronization window was accepted");
    } catch (const std::invalid_argument& error) {
        REQUIRE(std::string_view{error.what()}.find("EDEN_NATIVE_SSBO_SYNC_WINDOW_MIB") != std::string_view::npos);
    }
    try {
        (void)ReadNativeStorageCaps("x", "8");
        FAIL("an invalid mark window was accepted");
    } catch (const std::invalid_argument& error) {
        REQUIRE(std::string_view{error.what()}.find("EDEN_NATIVE_SSBO_MARK_WINDOW_MIB") != std::string_view::npos);
    }
    // The Ocarina video program: 15.8 MiB bound from an aligned pointer; the window is the first 8 MiB.
    constexpr u64 ocarina = u64{1080} * 15360;
    REQUIRE(NativeStorageWindow(ocarina, 0, 8 * MiB) == 8 * MiB);
    // An unaligned pointer: the prefix is part of the binding and of the window.
    REQUIRE(NativeStorageWindow(34 * MiB + 48, 48, 8 * MiB) == 8 * MiB + 48);
    // A reach shorter than the window: the window is the whole binding, never more.
    REQUIRE(NativeStorageWindow(64 * 1024 + 48, 48, 8 * MiB) == 64 * 1024 + 48);
    REQUIRE(NativeStorageWindow(8 * MiB, 0, 8 * MiB) == 8 * MiB);
    REQUIRE(NativeStorageWindow(8 * MiB + 1, 0, 8 * MiB) == 8 * MiB);
    // No window: the whole bound size, as in 7.9.2. An empty binding stays empty.
    REQUIRE(NativeStorageWindow(270 * MiB, 48, 0) == 270 * MiB);
    REQUIRE(NativeStorageWindow(0, 0, 8 * MiB) == 0);
}

TEST_CASE("Far synchronization record skips only bytes already synchronized whole in the same frame", "[native-gpu][storage-ranges]") {
    VideoCommon::FarSyncRecord record;
    // The first use of a frame synchronizes; the same range again in that frame does not.
    REQUIRE(record.Claim(0, 100, 200));
    REQUIRE_FALSE(record.Claim(0, 100, 200));
    REQUIRE_FALSE(record.Claim(0, 120, 180));
    // A range that sticks out is synchronized, and the union is then covered.
    REQUIRE(record.Claim(0, 150, 300));
    REQUIRE_FALSE(record.Claim(0, 100, 300));
    REQUIRE(record.Claim(0, 50, 100)); // touches the covered range on the left
    REQUIRE_FALSE(record.Claim(0, 50, 300));
    // A disjoint range must never make the gap between the two count as covered.
    REQUIRE(record.Claim(0, 1000, 1100));
    REQUIRE(record.Claim(0, 400, 900));
    // A new frame synchronizes again, whatever was covered before.
    VideoCommon::FarSyncRecord frames;
    REQUIRE(frames.Claim(7, 100, 200));
    REQUIRE(frames.Claim(8, 100, 200));
    REQUIRE_FALSE(frames.Claim(8, 100, 200));
    REQUIRE(frames.Claim(7, 100, 200)); // any other tick is another frame
    // Frame zero is a frame like the others, and an empty range has nothing to synchronize.
    VideoCommon::FarSyncRecord first;
    REQUIRE(first.Claim(0, 0, 4096));
    REQUIRE_FALSE(first.Claim(0, 0, 4096));
    REQUIRE_FALSE(first.Claim(1, 10, 10));
    REQUIRE_FALSE(first.Claim(1, 20, 10));
}

// docs/gpu-produced-data-plan.md 15.25 item 2 (CL-B6): a written binding synchronizes at least its mark on every use.
TEST_CASE("Native storage use of a written binding synchronizes at least what it marks", "[native-gpu][storage-ranges]") {
    using VideoCommon::FarSyncRecord;
    using VideoCommon::NativeStorageUse;
    using VideoCommon::PlanNativeStorageUse;
    constexpr u32 MiB = 1U << 20;
    FarSyncRecord record;
    // A proven extent (or the mark key) larger than the synchronization window: the mark is synchronized now.
    NativeStorageUse use = PlanNativeStorageUse(16 * MiB, 12 * MiB, 8 * MiB, 0, 1, record, true);
    REQUIRE(use.mark == 12 * MiB);
    REQUIRE(use.sync_now == 12 * MiB);
    REQUIRE(use.sync_for_mark == 4 * MiB); // what the rule added, for the statistics
    REQUIRE(use.sync_rest_size == 4 * MiB); // the rest past the mark, once per frame
    // Same frame, rest already claimed: the mark is still synchronized on this use.
    use = PlanNativeStorageUse(16 * MiB, 12 * MiB, 8 * MiB, 0, 1, record, true);
    REQUIRE(use.sync_now == 12 * MiB);
    REQUIRE(use.sync_rest_size == 0);
    // The same binding read only: the windows as before.
    FarSyncRecord read_record;
    use = PlanNativeStorageUse(16 * MiB, 12 * MiB, 8 * MiB, 0, 1, read_record, false);
    REQUIRE(use.sync_now == 8 * MiB);
    REQUIRE(use.sync_for_mark == 0);
    // A mark inside the synchronization window changes nothing.
    FarSyncRecord small_record;
    use = PlanNativeStorageUse(16 * MiB, 2 * MiB, 8 * MiB, 0, 1, small_record, true);
    REQUIRE(use.sync_now == 8 * MiB);
    REQUIRE(use.sync_for_mark == 0);
    REQUIRE(use.sync_rest_size == 8 * MiB);
    // 15.25 item 4: the mark key at 0 (the exact path) makes the mark the whole binding, and the synchronization too.
    FarSyncRecord exact_record;
    use = PlanNativeStorageUse(16 * MiB, 0, 8 * MiB, 0, 1, exact_record, true);
    REQUIRE(use.mark == 16 * MiB);
    REQUIRE(use.sync_now == 16 * MiB);
    REQUIRE(use.sync_rest_size == 0);
}

// Inventory 7.9.25 (7.9-B4): the decision the two BindHost*StorageBuffers share, as one pure function.
TEST_CASE("Native storage use plans the window now and the rest once per frame, and marks only the mark window",
          "[native-gpu][storage-ranges]") {
    using VideoCommon::FarSyncRecord;
    using VideoCommon::NativeStorageUse;
    using VideoCommon::PlanNativeStorageUse;
    constexpr u32 MiB = 1U << 20;
    constexpr u32 size = 16 * MiB;
    // Window now, the rest on the first use; the mark is the mark window and MarkUsage keeps the whole binding.
    FarSyncRecord record;
    NativeStorageUse use = PlanNativeStorageUse(size, 8 * MiB, 8 * MiB, 0, 5, record, false);
    REQUIRE(use.mark == 8 * MiB);
    REQUIRE(use.used == size);
    REQUIRE(use.sync_now == 8 * MiB);
    REQUIRE(use.sync_rest_size == 8 * MiB);
    // The mark and the synchronization windows are independent.
    use = PlanNativeStorageUse(size, 2 * MiB, 8 * MiB, 0, 6, record, false);
    REQUIRE(use.mark == 2 * MiB);
    REQUIRE(use.sync_now == 8 * MiB);
    use = PlanNativeStorageUse(size, 8 * MiB, 4 * MiB, 0, 7, record, false);
    REQUIRE(use.mark == 8 * MiB);
    REQUIRE(use.sync_now == 4 * MiB);
    REQUIRE(use.sync_rest_size == 12 * MiB);
    // The rest is not repeated in the same frame and is repeated in the next one; the window is every time.
    record = FarSyncRecord{};
    REQUIRE(PlanNativeStorageUse(size, 8 * MiB, 8 * MiB, 0, 1, record, false).sync_rest_size == 8 * MiB);
    use = PlanNativeStorageUse(size, 8 * MiB, 8 * MiB, 0, 1, record, false);
    REQUIRE(use.sync_rest_size == 0);
    REQUIRE(use.sync_now == 8 * MiB);
    REQUIRE(use.used == size);
    REQUIRE(PlanNativeStorageUse(size, 8 * MiB, 8 * MiB, 0, 2, record, false).sync_rest_size == 8 * MiB);
    REQUIRE(PlanNativeStorageUse(size, 8 * MiB, 8 * MiB, 0, 2, record, false).sync_rest_size == 0);
    // Two bindings in one buffer share its record. Rests that cross become their union: the second one only pays for
    // what the first did not cover. Offsets are the binding's offset in the buffer.
    record = FarSyncRecord{};
    REQUIRE(PlanNativeStorageUse(16 * MiB, 8 * MiB, 8 * MiB, 0, 3, record, false).sync_rest_size == 8 * MiB); // rest [8, 16)
    use = PlanNativeStorageUse(16 * MiB, 8 * MiB, 8 * MiB, 4 * MiB, 3, record, false);                        // rest [12, 20)
    REQUIRE(use.sync_rest_size == 8 * MiB); // reaches 20 MiB, past the recorded 16: synchronized
    REQUIRE(PlanNativeStorageUse(16 * MiB, 8 * MiB, 8 * MiB, 0, 3, record, false).sync_rest_size == 0); // [8, 16) inside [8, 20)
    REQUIRE(PlanNativeStorageUse(8 * MiB, 4 * MiB, 4 * MiB, 8 * MiB, 3, record, false).sync_rest_size == 0); // [12, 16) inside
    // The record covers what was synchronized as a rest, not the window: a second binding whose rest lies inside the
    // first one's window is not covered by it and is synchronized.
    record = FarSyncRecord{};
    REQUIRE(PlanNativeStorageUse(16 * MiB, 8 * MiB, 8 * MiB, 0, 3, record, false).sync_rest_size == 8 * MiB);  // rest [8, 16)
    REQUIRE(PlanNativeStorageUse(12 * MiB, 4 * MiB, 4 * MiB, 0, 3, record, false).sync_rest_size == 8 * MiB);  // rest [4, 12)
    // A disjoint rest replaces the record, so the first one is synchronized again (correct, never skipped).
    record = FarSyncRecord{};
    REQUIRE(PlanNativeStorageUse(16 * MiB, 8 * MiB, 8 * MiB, 0, 4, record, false).sync_rest_size == 8 * MiB);      // [8, 16)
    REQUIRE(PlanNativeStorageUse(16 * MiB, 8 * MiB, 8 * MiB, 32 * MiB, 4, record, false).sync_rest_size == 8 * MiB); // [40, 48)
    REQUIRE(PlanNativeStorageUse(16 * MiB, 8 * MiB, 8 * MiB, 0, 4, record, false).sync_rest_size == 8 * MiB);      // again
    // A new Buffer starts with a new record: its first use synchronizes the rest again in the same frame.
    FarSyncRecord fresh;
    REQUIRE(PlanNativeStorageUse(size, 8 * MiB, 8 * MiB, 0, 4, fresh, false).sync_rest_size == 8 * MiB);
    // No window is the whole size on both sides, and nothing is left for the once-per-frame pass.
    record = FarSyncRecord{};
    use = PlanNativeStorageUse(size, 0, 0, 0, 9, record, false);
    REQUIRE(use.mark == size);
    REQUIRE(use.used == size);
    REQUIRE(use.sync_now == size);
    REQUIRE(use.sync_rest_size == 0);
    REQUIRE(record.tick == ~u64{0}); // not even a claim was made
    use = PlanNativeStorageUse(size, 0, 8 * MiB, 0, 9, record, false);
    REQUIRE(use.mark == size);
    REQUIRE(use.sync_now == 8 * MiB);
    // A window larger than the binding is the binding.
    use = PlanNativeStorageUse(64 * 1024, 8 * MiB, 8 * MiB, 0, 9, record, false);
    REQUIRE(use.mark == 64 * 1024);
    REQUIRE(use.sync_now == 64 * 1024);
    REQUIRE(use.sync_rest_size == 0);
    // An empty binding plans nothing.
    use = PlanNativeStorageUse(0, 8 * MiB, 8 * MiB, 0, 9, record, false);
    REQUIRE(use.mark == 0);
    REQUIRE(use.used == 0);
    REQUIRE(use.sync_now == 0);
    REQUIRE(use.sync_rest_size == 0);
}

TEST_CASE("Native storage ranges fit the host limit with prefix and page rounding in 64 bits", "[native-gpu][storage-ranges]") {
    using VideoCommon::FitNativeStorageRange;
    constexpr u64 limit = 0xffffffffULL, page = 0x1000;
    REQUIRE(VideoCommon::EffectiveStorageRangeLimit(u64{1} << 40) == limit);
    REQUIRE(VideoCommon::EffectiveStorageRangeLimit(u64{1} << 27) == u64{1} << 27);
    for (const bool written : {false, true}) {
        INFO("written=" << written);
        // The Ocarina case: 1920 x 1080 x 8 B, aligned pointer, no clip.
        constexpr u64 image = 1920ULL * 1080 * 8;
        auto r = FitNativeStorageRange(image, false, 0, 0, 0x10000000, page, written, limit);
        REQUIRE(r.size == image);
        REQUIRE(r.binding_size == image);
        REQUIRE_FALSE(r.clipped);
        // Zero stays zero and is not a clip.
        r = FitNativeStorageRange(0, false, 0x40, 0x40, 0x10000040, page, written, limit);
        REQUIRE(r.size == 0);
        REQUIRE(r.binding_size == 0);
        REQUIRE_FALSE(r.clipped);
        // Contiguous beyond 4 GiB: bound to the host limit, flagged.
        r = FitNativeStorageRange(u64{6} << 30, true, 0, 0, 0x100000000ULL, page, written, limit);
        REQUIRE(r.binding_size <= limit);
        REQUIRE(r.clipped);
        REQUIRE(r.size == (written ? limit : 0xfffff000ULL));
        // Unaligned pointer with a size at the limit: the prefix counts, the FINAL size fits, and one more byte would not.
        r = FitNativeStorageRange(limit, false, 0x40, 0x40, 0x10000040, page, written, limit);
        REQUIRE(r.clipped);
        REQUIRE(r.binding_size <= limit);
        // Maximal: one more page of reach, unfitted (no limit), would pass the host limit.
        REQUIRE(FitNativeStorageRange(r.size + page, false, 0x40, 0x40, 0x10000040, page, written, ~u64{0}).binding_size > limit);
        REQUIRE(r.size <= limit - 0x40);
        // The prefix alone past the limit leaves nothing.
        r = FitNativeStorageRange(100, false, limit + 1, limit + 1, 0x1000, page, written, limit);
        REQUIRE(r.size == 0);
        REQUIRE(r.binding_size == 0);
        REQUIRE(r.clipped);
        // A reach cut at the request is reported even when what was bound fits.
        r = FitNativeStorageRange(0x1000, true, 0, 0, 0x2000, page, written, limit);
        REQUIRE(r.clipped);
        REQUIRE(r.size == 0x1000);
    }
    // End of a mapping: a read rounds the end to the page, a write keeps the exact size.
    auto r = FitNativeStorageRange(100, false, 0x20, 0x20, 0x1f80, page, false, limit);
    REQUIRE(r.binding_size == 0x20 + 0x80);
    r = FitNativeStorageRange(100, false, 0x20, 0x20, 0x1f80, page, true, limit);
    REQUIRE(r.binding_size == 0x20 + 100);
    // A read whose page rounding alone would pass the limit shrinks until the rounded end fits.
    r = FitNativeStorageRange(limit - 0x100, false, 0, 0x100, 0x10000100, page, false, limit);
    REQUIRE(r.clipped);
    REQUIRE(r.binding_size <= limit);
    REQUIRE((0x10000100 + r.size) % page == 0);
    // A small device limit (e.g. a host with 128 MiB) clips the 15.8 MiB image only when it must.
    r = FitNativeStorageRange(1920ULL * 1080 * 8, false, 0, 0, 0x10000000, page, true, u64{8} << 20);
    REQUIRE(r.clipped);
    REQUIRE(r.size == u64{8} << 20);
    // Log gate: the first 16 clips, then one in 4096.
    for (u64 total = 1; total <= 16; ++total) REQUIRE(VideoCommon::ShouldLogNativeStorageClip(total));
    REQUIRE_FALSE(VideoCommon::ShouldLogNativeStorageClip(17));
    REQUIRE(VideoCommon::ShouldLogNativeStorageClip(4096));
    REQUIRE_FALSE(VideoCommon::ShouldLogNativeStorageClip(4097));
    REQUIRE(VideoCommon::ShouldLogNativeStorageClip(8192));
    // Smell-D2: null native bindings are counted by reason, and logged the first 16 times, then at powers of two.
    using VideoCommon::NativeStorageNull;
    std::array<std::atomic<u64>, static_cast<size_t>(NativeStorageNull::Count)> nulls{};
    for (u64 total = 1; total <= 16; ++total) {
        const auto note = VideoCommon::NoteNativeStorageNull(nulls, NativeStorageNull::EmptyRange);
        REQUIRE(note.total == total);
        REQUIRE(note.log);
    }
    REQUIRE_FALSE(VideoCommon::NoteNativeStorageNull(nulls, NativeStorageNull::EmptyRange).log); // 17
    for (u64 total = 18; total < 32; ++total) {
        REQUIRE_FALSE(VideoCommon::NoteNativeStorageNull(nulls, NativeStorageNull::EmptyRange).log);
    }
    REQUIRE(VideoCommon::NoteNativeStorageNull(nulls, NativeStorageNull::EmptyRange).log); // 32
    // Each reason has its own total and its own first 16.
    REQUIRE(VideoCommon::NoteNativeStorageNull(nulls, NativeStorageNull::Unmapped).total == 1);
    REQUIRE(VideoCommon::NoteNativeStorageNull(nulls, NativeStorageNull::Unmapped).log);
    REQUIRE(nulls[static_cast<size_t>(NativeStorageNull::NoContiguousRun)] == 0);
    REQUIRE(VideoCommon::Name(NativeStorageNull::NoContiguousRun) == "no contiguous run");
}


TEST_CASE("Native raw storage pointers do not inherit NVN descriptor spacing", "[native-shader]") {
    const u32 pointer_offset = GENERATE(0x168U, 0x178U, 0x198U, 0x208U, 0x258U, 0x2d8U);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    const auto pointer = ir.GetCbuf(ir.Imm32(0U), ir.Imm32(pointer_offset));
    const auto high = ir.GetCbuf(ir.Imm32(0U), ir.Imm32(pointer_offset + 4));
    const auto stride = ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x300U));
    const auto relative = ir.IMul(ir.GetReg(IR::Reg::R1), stride);
    const auto address = ir.PackUint2x32(ir.CompositeConstruct(ir.IAdd(pointer, relative), high));
    (void)ir.LoadGlobal32(address);
    IR::Program program;
    program.blocks = {&block};
    program.post_order_blocks = {&block};
    EmptyEnvironment env;
    Shader::HostTranslateInfo host;
    Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
    REQUIRE(program.info.storage_buffers_descriptors.size() == 1);
    REQUIRE(program.info.storage_buffers_descriptors[0].cbuf_index == 0);
    REQUIRE(program.info.storage_buffers_descriptors[0].cbuf_offset == pointer_offset);
}

TEST_CASE("Global accesses with no tracked storage buffer are counted for the program", "[native-shader][storage-untracked]") {
    // S15-D40: the pass no longer logs per access; it counts in Info, and the pipeline cache names the program.
    for (const u32 accesses : {0U, 1U, 3U}) {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        const auto tracked = ir.PackUint2x32(ir.CompositeConstruct(ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x168U)),
                                                                   ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x16cU))));
        (void)ir.LoadGlobal32(tracked);
        for (u32 access = 0; access < accesses; ++access) {
            // An address made from registers only: no constant buffer to track it to.
            const auto untracked = ir.PackUint2x32(ir.CompositeConstruct(ir.GetReg(IR::Reg::R1), ir.GetReg(IR::Reg::R2)));
            (void)ir.LoadGlobal32(untracked);
        }
        // S16.16 H2a: an access whose low address cannot be found (an IAdd64 with an offset that is not immediate, as
        // base + index * stride) is counted too, apart from the others; the second one a write.
        const u32 no_low_address{accesses == 3 ? 2U : accesses};
        for (u32 access = 0; access < no_low_address; ++access) {
            const auto base = ir.PackUint2x32(ir.CompositeConstruct(ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x170U)),
                                                                    ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x174U))));
            const auto offset = ir.PackUint2x32(ir.CompositeConstruct(ir.GetReg(IR::Reg::R3), ir.Imm32(0U)));
            const IR::U64 address{ir.IAdd(IR::U64{base}, IR::U64{offset})};
            if (access == 1) {
                ir.WriteGlobal32(address, ir.Imm32(1U));
            } else {
                (void)ir.LoadGlobal32(address);
            }
        }
        IR::Program program;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        EmptyEnvironment env;
        Shader::HostTranslateInfo host;
        Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
        INFO("accesses=" << accesses << " no_low_address=" << no_low_address);
        REQUIRE(program.info.untracked_global_accesses == accesses);
        REQUIRE(program.info.untracked_global_no_low_address == no_low_address);
    }
}

// Inventory 7.9.42 (M17 phase 1): a native program that loads a buffer pointer from a table a constant buffer pointer
// points to, then accesses memory through it.
namespace {
constexpr u32 TABLE_HOLDER = 0x120;

class TablePointerEnvironment final : public EmptyEnvironment {
public:
    bool HasNativeRegisterCopies() const override { return true; }
    bool IsCbufStorageBufferPointer(u32 bank, u32 offset) override {
        return holder_mapped || bank != 0 || offset != TABLE_HOLDER;
    }
    bool holder_mapped{true};
};

/// The address of a global access: low word + R1 (an index), high word as loaded.
IR::U64 TableAccessAddress(IR::IREmitter& ir, const IR::Value& pointer) {
    const IR::U32 low{ir.CompositeExtract(pointer, 0)};
    const IR::U32 high{ir.CompositeExtract(pointer, 1)};
    return IR::U64{ir.PackUint2x32(ir.CompositeConstruct(ir.IAdd(low, ir.GetReg(IR::Reg::R1)), high))};
}

/// The pointer at `entry` bytes past where the holder (cb0[TABLE_HOLDER], low word `holder_low`) points.
IR::Value LoadTableEntry(IR::IREmitter& ir, const IR::U32& holder_low, u32 entry) {
    const IR::U64 holder{ir.PackUint2x32(
        ir.CompositeConstruct(holder_low, ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER + 4))))};
    return ir.LoadGlobal64(entry == 0 ? holder : IR::U64{ir.IAdd(holder, ir.Imm64(u64{entry}))});
}

size_t CountOpcode(const IR::Program& program, IR::Opcode opcode) {
    size_t count{};
    for (const IR::Block* const block : program.blocks) {
        for (const IR::Inst& inst : block->Instructions()) {
            count += inst.GetOpcode() == opcode ? 1 : 0;
        }
    }
    return count;
}
} // Anonymous namespace

TEST_CASE("A pointer loaded from a constant buffer pointer's table binds the entry and its holder", "[native-shader][storage-table]") {
    for (const bool write : {false, true}) {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        const IR::Value entry{LoadTableEntry(ir, ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER)), 8)};
        const IR::U64 address{TableAccessAddress(ir, entry)};
        if (write) {
            ir.WriteGlobal32(address, ir.Imm32(5U));
        } else {
            (void)ir.LoadGlobal32(address);
        }
        IR::Program program;
        program.stage = Shader::Stage::VertexB;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        TablePointerEnvironment env;
        Shader::HostTranslateInfo host;
        host.native_table_pointers = Shader::NativeTablePointers::Bind;
        Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
        INFO("write=" << write);
        const auto& descriptors = program.info.storage_buffers_descriptors;
        REQUIRE(descriptors.size() == 2);
        // The entry (indirect 8) sorts before its holder (~0U), both at the same constant buffer word.
        REQUIRE(descriptors[0].cbuf_index == 0);
        REQUIRE(descriptors[0].cbuf_offset == TABLE_HOLDER);
        REQUIRE(descriptors[0].indirect_offset == 8);
        REQUIRE(descriptors[0].is_written == write);
        REQUIRE(descriptors[1].cbuf_offset == TABLE_HOLDER);
        REQUIRE(descriptors[1].indirect_offset == ~0U);
        REQUIRE_FALSE(descriptors[1].is_written);
        if (write) {
            REQUIRE(descriptors[0].write_proof == Shader::StorageWriteProof::NotNativeCompute);
        }
        REQUIRE(program.info.untracked_global_accesses == 0);
        REQUIRE(program.info.native_global_bounds);
        // The access stays global (the backend picks the buffer at run time); the table read goes to the holder.
        REQUIRE(CountOpcode(program, write ? IR::Opcode::WriteGlobal32 : IR::Opcode::LoadGlobal32) == 1);
        REQUIRE(CountOpcode(program, IR::Opcode::LoadGlobal64) == 0);
        REQUIRE(CountOpcode(program, IR::Opcode::LoadStorage64) == 1);
    }
}

namespace {
/// Like LoadTableEntry, for the holder in constant buffer `bank` (the holder is cb[bank][TABLE_HOLDER]).
IR::Value LoadTableEntryIn(IR::IREmitter& ir, u32 bank, u32 entry) {
    const IR::U64 holder{ir.PackUint2x32(ir.CompositeConstruct(ir.GetCbuf(ir.Imm32(bank), ir.Imm32(TABLE_HOLDER)),
                                                               ir.GetCbuf(ir.Imm32(bank), ir.Imm32(TABLE_HOLDER + 4))))};
    return ir.LoadGlobal64(IR::U64{ir.IAdd(holder, ir.Imm64(u64{entry}))});
}
} // Anonymous namespace

// Inventory 7.9.54 (7.9-B9): a candidate is told apart by its whole address, the constant buffer index included. Two
// holders at the same offset of two banks are two holders; losing one left the shader without that buffer.
TEST_CASE("Candidates of two constant buffers at the same offset are two candidates, table entries", "[native-shader][storage-table]") {
    for (const bool write : {false, true}) {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        const IR::Value first{LoadTableEntryIn(ir, 0, 8)};
        const IR::Value second{LoadTableEntryIn(ir, 1, 8)};
        const IR::U32 low{ir.Select(ir.GetPred(IR::Pred::P0), IR::U32{ir.CompositeExtract(first, 0)},
                                    IR::U32{ir.CompositeExtract(second, 0)})};
        const IR::U32 high{ir.CompositeExtract(first, 1)};
        const IR::U64 address{ir.PackUint2x32(ir.CompositeConstruct(ir.IAdd(low, ir.GetReg(IR::Reg::R1)), high))};
        if (write) {
            ir.WriteGlobal32(address, ir.Imm32(5U));
        } else {
            (void)ir.LoadGlobal32(address);
        }
        IR::Program program;
        program.stage = Shader::Stage::VertexB;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        TablePointerEnvironment env;
        Shader::HostTranslateInfo host;
        host.native_table_pointers = Shader::NativeTablePointers::Bind;
        Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
        INFO("write=" << write);
        const auto& descriptors = program.info.storage_buffers_descriptors;
        // Sorted by (bank, offset, indirect): each entry, then its holder, in bank 0 and then in bank 1.
        REQUIRE(descriptors.size() == 4);
        const u32 banks[4]{0, 0, 1, 1};
        for (u32 i = 0; i < 4; ++i) {
            INFO("descriptor=" << i);
            REQUIRE(descriptors[i].cbuf_index == banks[i]);
            REQUIRE(descriptors[i].cbuf_offset == TABLE_HOLDER);
            REQUIRE(descriptors[i].indirect_offset == ((i & 1) == 0 ? 8U : ~0U));
            // Only the entries are written by the access; the holders are read.
            REQUIRE(descriptors[i].is_written == (write && (i & 1) == 0));
        }
        REQUIRE(program.info.untracked_global_accesses == 0);
        REQUIRE(program.info.native_global_bounds);
        // The access stays global; both table reads go to a holder.
        REQUIRE(CountOpcode(program, write ? IR::Opcode::WriteGlobal32 : IR::Opcode::LoadGlobal32) == 1);
        REQUIRE(CountOpcode(program, IR::Opcode::LoadGlobal64) == 0);
        REQUIRE(CountOpcode(program, IR::Opcode::LoadStorage64) == 2);
    }
}

TEST_CASE("Candidates of two constant buffers at the same offset are two candidates, direct pointers", "[native-shader][storage-table]") {
    for (const bool write : {false, true}) {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        const IR::U32 low{ir.Select(ir.GetPred(IR::Pred::P0), ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER)),
                                    ir.GetCbuf(ir.Imm32(1U), ir.Imm32(TABLE_HOLDER)))};
        const IR::U32 high{ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER + 4))};
        const IR::U64 address{ir.PackUint2x32(ir.CompositeConstruct(ir.IAdd(low, ir.GetReg(IR::Reg::R1)), high))};
        if (write) {
            ir.WriteGlobal32(address, ir.Imm32(5U));
        } else {
            (void)ir.LoadGlobal32(address);
        }
        IR::Program program;
        program.stage = Shader::Stage::VertexB;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        TablePointerEnvironment env;
        Shader::HostTranslateInfo host;
        host.native_table_pointers = Shader::NativeTablePointers::Bind;
        Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
        INFO("write=" << write);
        const auto& descriptors = program.info.storage_buffers_descriptors;
        REQUIRE(descriptors.size() == 2);
        for (u32 bank = 0; bank < 2; ++bank) {
            INFO("bank=" << bank);
            REQUIRE(descriptors[bank].cbuf_index == bank);
            REQUIRE(descriptors[bank].cbuf_offset == TABLE_HOLDER);
            REQUIRE(descriptors[bank].indirect_offset == ~0U);
            REQUIRE(descriptors[bank].is_written == write);
        }
        REQUIRE(program.info.untracked_global_accesses == 0);
        // Two candidates: the access stays global and the backend picks the buffer at run time.
        REQUIRE(program.info.native_global_bounds);
        REQUIRE(CountOpcode(program, write ? IR::Opcode::WriteGlobal32 : IR::Opcode::LoadGlobal32) == 1);
        REQUIRE(CountOpcode(program, write ? IR::Opcode::WriteStorage32 : IR::Opcode::LoadStorage32) == 0);
    }
}

TEST_CASE("Without the policy, a pointer behind a table stays untracked as before", "[native-shader][storage-table]") {
    // Policy native_table_pointers=off: the program of the case above keeps one descriptor and one untracked access.
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    (void)ir.LoadGlobal32(TableAccessAddress(ir, LoadTableEntry(ir, ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER)), 8)));
    IR::Program program;
    program.blocks = {&block};
    program.post_order_blocks = {&block};
    TablePointerEnvironment env;
    Shader::HostTranslateInfo host;
    Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
    REQUIRE(program.info.storage_buffers_descriptors.size() == 1);
    REQUIRE(program.info.storage_buffers_descriptors[0].indirect_offset == ~0U);
    REQUIRE(program.info.untracked_global_accesses == 1);
    REQUIRE_FALSE(program.info.native_global_bounds);
}

TEST_CASE("Entries of one table are separate descriptors, and a holder behind a phi stays untracked", "[native-shader][storage-table]") {
    SECTION("five entries") {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        for (const u32 entry : {0U, 8U, 16U, 24U, 32U}) {
            (void)ir.LoadGlobal32(TableAccessAddress(ir, LoadTableEntry(ir, ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER)), entry)));
        }
        IR::Program program;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        TablePointerEnvironment env;
        Shader::HostTranslateInfo host;
        host.native_table_pointers = Shader::NativeTablePointers::Bind;
        Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
        const auto& descriptors = program.info.storage_buffers_descriptors;
        REQUIRE(descriptors.size() == 6);
        for (u32 i = 0; i < 5; ++i) REQUIRE(descriptors[i].indirect_offset == i * 8);
        REQUIRE(descriptors[5].indirect_offset == ~0U);
        REQUIRE(program.info.untracked_global_accesses == 0);
    }
    SECTION("an address from either of two entries declares both") {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        const IR::Value first{LoadTableEntry(ir, ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER)), 8)};
        const IR::Value second{LoadTableEntry(ir, ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER)), 16)};
        const IR::U32 low{ir.Select(ir.GetPred(IR::Pred::P0), IR::U32{ir.CompositeExtract(first, 0)},
                                    IR::U32{ir.CompositeExtract(second, 0)})};
        const IR::U32 high{ir.CompositeExtract(first, 1)};
        (void)ir.LoadGlobal32(IR::U64{ir.PackUint2x32(ir.CompositeConstruct(low, high))});
        IR::Program program;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        TablePointerEnvironment env;
        Shader::HostTranslateInfo host;
        host.native_table_pointers = Shader::NativeTablePointers::Bind;
        Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
        const auto& descriptors = program.info.storage_buffers_descriptors;
        REQUIRE(descriptors.size() == 3);
        REQUIRE(descriptors[0].indirect_offset == 8);
        REQUIRE(descriptors[1].indirect_offset == 16);
        REQUIRE(descriptors[2].indirect_offset == ~0U);
        REQUIRE(program.info.untracked_global_accesses == 0);
    }
    SECTION("the holder is declared with its entry, without asking whether it is mapped") {
        // Ours (7.9.42): the declaration is structural. The table read itself stays untracked when the environment says
        // the holder is not a mapped pointer now, but the entry and its holder are bound; a null holder at a draw is a
        // counted null binding.
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        (void)ir.LoadGlobal32(TableAccessAddress(ir, LoadTableEntry(ir, ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER)), 8)));
        IR::Program program;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        TablePointerEnvironment env;
        env.holder_mapped = false;
        Shader::HostTranslateInfo host;
        host.native_table_pointers = Shader::NativeTablePointers::Bind;
        Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
        const auto& descriptors = program.info.storage_buffers_descriptors;
        REQUIRE(descriptors.size() == 2);
        REQUIRE(descriptors[0].indirect_offset == 8);
        REQUIRE(descriptors[1].indirect_offset == ~0U);
        REQUIRE(program.info.untracked_global_accesses == 1);
    }
    SECTION("an entry at a negative or unaligned offset is not one") {
        for (const s64 entry : {-8, 4}) {
            Shader::ObjectPool<IR::Inst> pool;
            IR::Block block{pool};
            IR::IREmitter ir{block};
            const IR::U64 holder{ir.PackUint2x32(ir.CompositeConstruct(ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER)),
                                                                       ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER + 4))))};
            (void)ir.LoadGlobal32(TableAccessAddress(ir, ir.LoadGlobal64(IR::U64{ir.IAdd(holder, ir.Imm64(entry))})));
            IR::Program program;
            program.blocks = {&block};
            program.post_order_blocks = {&block};
            TablePointerEnvironment env;
            Shader::HostTranslateInfo host;
            host.native_table_pointers = Shader::NativeTablePointers::Bind;
            Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
            INFO("entry=" << entry);
            REQUIRE(program.info.storage_buffers_descriptors.size() == 1);
            REQUIRE(program.info.untracked_global_accesses == 1);
        }
    }
    SECTION("holder behind a phi (phase 2)") {
        // Inventory 7.9.46 point 3: phase 2 binds the entries of both holders in compute only.
        for (const auto stage : {Shader::Stage::VertexB, Shader::Stage::Compute}) {
            Shader::ObjectPool<IR::Inst> pool;
            IR::Block left{pool}, right{pool}, merge{pool};
            IR::IREmitter left_ir{left}, right_ir{right}, ir{merge};
            const IR::U32 first{left_ir.GetCbuf(left_ir.Imm32(0U), left_ir.Imm32(TABLE_HOLDER))};
            const IR::U32 second{right_ir.GetCbuf(right_ir.Imm32(0U), right_ir.Imm32(TABLE_HOLDER + 0x10))};
            const auto phi = merge.PrependNewInst(merge.begin(), IR::Opcode::Phi);
            phi->SetFlags(IR::Type::U32);
            phi->AddPhiOperand(&left, first);
            phi->AddPhiOperand(&right, second);
            (void)ir.LoadGlobal32(TableAccessAddress(ir, LoadTableEntry(ir, IR::U32{IR::Value{&*phi}}, 8)));
            IR::Program program;
            program.stage = stage;
            program.blocks = {&left, &right, &merge};
            program.post_order_blocks = {&merge, &right, &left};
            TablePointerEnvironment env;
            Shader::HostTranslateInfo host;
            host.native_table_pointers = Shader::NativeTablePointers::Bind;
            host.max_compute_storage_buffers = 128;
            Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
            const auto& descriptors = program.info.storage_buffers_descriptors;
            INFO("stage=" << static_cast<u32>(stage));
            if (stage != Shader::Stage::Compute) {
                // The table read itself has two candidate holders and binds both; the access through it is untracked.
                for (const auto& desc : descriptors) REQUIRE(desc.indirect_offset == ~0U);
                REQUIRE(descriptors.size() == 2);
                REQUIRE(program.info.untracked_global_accesses == 1);
                REQUIRE(program.info.undeclared_dynamic_pointer_leaves == 1);
                continue;
            }
            REQUIRE(descriptors.size() == 4);
            for (const u32 holder : {TABLE_HOLDER, TABLE_HOLDER + 0x10}) {
                for (const u32 indirect : {8U, ~0U}) {
                    REQUIRE(std::ranges::any_of(descriptors, [&](const auto& desc) {
                        return desc.cbuf_index == 0 && desc.cbuf_offset == holder && desc.indirect_offset == indirect;
                    }));
                }
            }
            REQUIRE(program.info.untracked_global_accesses == 0);
            REQUIRE(program.info.undeclared_dynamic_pointer_leaves == 0);
            REQUIRE(program.info.native_global_bounds);
        }
    }
}

TEST_CASE("More storage buffers than a program can have is refused with its reason", "[native-shader][storage-table]") {
    // Inventory 7.9.42: 32 descriptors fit (31 entries of one table and the holder), 33 are refused, not overflowed.
    for (const u32 entries : {31U, 32U}) {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        for (u32 entry = 0; entry < entries; ++entry) {
            (void)ir.LoadGlobal32(TableAccessAddress(ir, LoadTableEntry(ir, ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER)), entry * 8)));
        }
        IR::Program program;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        TablePointerEnvironment env;
        Shader::HostTranslateInfo host;
        host.native_table_pointers = Shader::NativeTablePointers::Bind;
        INFO("entries=" << entries);
        // A program of the default stage (not compute): the graphics limit (inventory 7.9.46 point 1).
        if (entries + 1 <= Shader::Info::MAX_GRAPHICS_SSBOS) {
            Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
            REQUIRE(program.info.storage_buffers_descriptors.size() == entries + 1);
        } else {
            try {
                Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
                FAIL("not refused");
            } catch (const Shader::RuntimeError& error) {
                REQUIRE(std::string_view{error.what()}.starts_with("Storage buffer limit: 33 storage buffers, at most 32"));
            }
        }
    }
    SECTION("the joined vertex stages") {
        Shader::Info base, source;
        for (u32 i = 0; i < Shader::Info::MAX_GRAPHICS_SSBOS; ++i) {
            base.storage_buffers_descriptors.push_back({.cbuf_index = 0, .cbuf_offset = i * 8, .count = 1, .is_written = false});
        }
        source.storage_buffers_descriptors.push_back(base.storage_buffers_descriptors[0]); // joined, not added
        Shader::Optimization::JoinStorageInfo(base, source);
        REQUIRE(base.storage_buffers_descriptors.size() == Shader::Info::MAX_GRAPHICS_SSBOS);
        source.storage_buffers_descriptors[0].indirect_offset = 8; // another buffer at the same word
        REQUIRE_THROWS_AS(Shader::Optimization::JoinStorageInfo(base, source), Shader::RuntimeError);
    }
}

// Inventory 7.9.46 (M17 phase 2): pointer arrays read at a computed constant buffer offset, and tables whose holder is
// behind a phi, a select or such an array slot, in native compute programs.
namespace {
constexpr u32 ARRAY_BANK = 4;

/// A one-block native program with the global accesses `build` emits, through the pass, at `stage` and `level`.
struct PhaseTwoProgram {
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::Program program;

    template <typename Build>
    PhaseTwoProgram(Build&& build, Shader::Stage stage = Shader::Stage::Compute,
                    Shader::NativeTablePointers level = Shader::NativeTablePointers::Bind, u32 compute_limit = 128) {
        IR::IREmitter ir{block};
        build(ir);
        program.stage = stage;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        TablePointerEnvironment env;
        Shader::HostTranslateInfo host;
        host.native_table_pointers = level;
        host.max_compute_storage_buffers = compute_limit;
        Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
    }

    const auto& Descriptors() const { return program.info.storage_buffers_descriptors; }

    /// The (bank, offset, indirect) of every descriptor, in order.
    std::vector<std::array<u32, 3>> Words() const {
        std::vector<std::array<u32, 3>> words;
        for (const auto& desc : Descriptors()) words.push_back({desc.cbuf_index, desc.cbuf_offset, desc.indirect_offset});
        return words;
    }
};

/// The pointer at a computed offset of ARRAY_BANK (a GetCbufU32x2), as the culling computes read it.
IR::Value ArrayPointer(IR::IREmitter& ir, const IR::U32& offset) {
    return ir.GetCbuf(ir.Imm32(ARRAY_BANK), offset, 64, false);
}

/// (R2 << 4) + base: an array of stride 16.
IR::U32 ShiftedIndex(IR::IREmitter& ir, const IR::U32& base) {
    return ir.IAdd(IR::U32{ir.ShiftLeftLogical(ir.GetReg(IR::Reg::R2), ir.Imm32(4U))}, base);
}

/// The table entry `entry` bytes past where `pointer` (a U32x2) points.
IR::Value LoadEntryThrough(IR::IREmitter& ir, const IR::Value& pointer, u32 entry) {
    const IR::U64 holder{ir.PackUint2x32(ir.CompositeConstruct(IR::U32{ir.CompositeExtract(pointer, 0)},
                                                               IR::U32{ir.CompositeExtract(pointer, 1)}))};
    return ir.LoadGlobal64(entry == 0 ? holder : IR::U64{ir.IAdd(holder, ir.Imm64(u64{entry}))});
}

/// Every slot of a 16-slot array of stride `stride` from `base` in ARRAY_BANK, without indirect.
std::vector<std::array<u32, 3>> ArraySlots(u32 base, u32 stride) {
    std::vector<std::array<u32, 3>> slots;
    for (u32 k = 0; k < 16; ++k) slots.push_back({ARRAY_BANK, base + k * stride, ~0U});
    return slots;
}

size_t CountGlobalAccesses(const IR::Program& program) {
    return CountOpcode(program, IR::Opcode::LoadGlobal32) + CountOpcode(program, IR::Opcode::WriteGlobal32);
}
} // Anonymous namespace

TEST_CASE("A pointer array read at a computed offset declares its sixteen slots, in compute", "[native-shader][storage-array]") {
    SECTION("(index << 4) + base") {
        const PhaseTwoProgram p{[](IR::IREmitter& ir) {
            (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, ShiftedIndex(ir, ir.Imm32(64U)))));
        }};
        REQUIRE(p.Words() == ArraySlots(64, 16));
        REQUIRE(p.program.info.untracked_global_accesses == 0);
        REQUIRE(p.program.info.undeclared_dynamic_pointer_leaves == 0);
        REQUIRE(p.program.info.storage_candidates_dropped == 0);
        REQUIRE(p.program.info.native_global_bounds);
        REQUIRE(CountGlobalAccesses(p.program) == 1);
    }
    SECTION("index * stride + base, and a write marks every slot") {
        const PhaseTwoProgram p{[](IR::IREmitter& ir) {
            const IR::U32 offset{ir.IAdd(ir.IMul(ir.GetReg(IR::Reg::R2), ir.Imm32(24U)), ir.Imm32(1616U))};
            ir.WriteGlobal32(TableAccessAddress(ir, ArrayPointer(ir, offset)), ir.Imm32(1U));
        }};
        REQUIRE(p.Words() == ArraySlots(1616, 24));
        for (const auto& desc : p.Descriptors()) {
            REQUIRE(desc.is_written);
            REQUIRE(desc.write_proof == Shader::StorageWriteProof::GlobalWriteLeft);
        }
        REQUIRE(p.program.info.untracked_global_accesses == 0);
    }
    SECTION("a stride below 8 or not a multiple of 8 is no array") {
        for (const u32 shift : {2U, 3U}) {
            const PhaseTwoProgram p{[shift](IR::IREmitter& ir) {
                const IR::U32 offset{ir.IAdd(IR::U32{ir.ShiftLeftLogical(ir.GetReg(IR::Reg::R2), ir.Imm32(shift))},
                                             ir.Imm32(64U))};
                (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, offset)));
            }};
            INFO("shift=" << shift);
            REQUIRE(p.Descriptors().size() == (shift == 3 ? 16U : 0U));
            REQUIRE(p.program.info.untracked_global_accesses == (shift == 3 ? 0U : 1U));
            REQUIRE(p.program.info.undeclared_dynamic_pointer_leaves == (shift == 3 ? 0U : 1U));
        }
    }
}

TEST_CASE("A computed offset is followed through phis and selects, and its immediate leaves are slots that can be pointer words", "[native-shader][storage-array]") {
    SECTION("select of an array and an immediate slot") {
        const PhaseTwoProgram p{[](IR::IREmitter& ir) {
            const IR::U32 offset{ir.Select(ir.GetPred(IR::Pred::P0), ShiftedIndex(ir, ir.Imm32(224U)), ir.Imm32(8U))};
            (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, offset)));
        }};
        auto expected = ArraySlots(224, 16);
        expected.insert(expected.begin(), {ARRAY_BANK, 8, ~0U});
        REQUIRE(p.Words() == expected);
        REQUIRE(p.program.info.untracked_global_accesses == 0);
    }
    SECTION("phi of an array, a misaligned leaf and leaves past a constant buffer") {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block left{pool}, middle{pool}, right{pool}, far{pool}, merge{pool};
        IR::IREmitter left_ir{left}, ir{merge};
        const IR::U32 array_offset{ShiftedIndex(left_ir, left_ir.Imm32(128U))};
        const auto phi = merge.PrependNewInst(merge.begin(), IR::Opcode::Phi);
        phi->SetFlags(IR::Type::U32);
        phi->AddPhiOperand(&left, array_offset);
        phi->AddPhiOperand(&middle, IR::Value{u32{12}});         // not 8-byte aligned
        phi->AddPhiOperand(&right, IR::Value{u32{0x10000}});     // past a constant buffer
        phi->AddPhiOperand(&far, IR::Value{u32{1120403456}});    // the bits of 100.0f, the reference's phantom slot
        (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, IR::U32{IR::Value{&*phi}})));
        IR::Program program;
        program.stage = Shader::Stage::Compute;
        program.blocks = {&left, &middle, &right, &far, &merge};
        program.post_order_blocks = {&merge, &far, &right, &middle, &left};
        TablePointerEnvironment env;
        Shader::HostTranslateInfo host;
        host.native_table_pointers = Shader::NativeTablePointers::Bind;
        host.max_compute_storage_buffers = 128;
        Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
        std::vector<std::array<u32, 3>> words;
        for (const auto& desc : program.info.storage_buffers_descriptors) {
            words.push_back({desc.cbuf_index, desc.cbuf_offset, desc.indirect_offset});
        }
        REQUIRE(words == ArraySlots(128, 16));
        REQUIRE(program.info.untracked_global_accesses == 0);
    }
    SECTION("a base that is a phi or select of immediates declares no array of its own (7.9.48)") {
        // The form the reference does not recognize, ((i - 4) << 4) + Phi(#3, #128), alone: #3 cannot hold a pointer
        // and is ignored; #128 is on no array the program declares, so it is counted and nothing is bound.
        const PhaseTwoProgram p{[](IR::IREmitter& ir) {
            const IR::U32 base{ir.Select(ir.GetPred(IR::Pred::P1), ir.Imm32(3U), ir.Imm32(128U))};
            (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, ShiftedIndex(ir, base))));
        }};
        REQUIRE(p.Descriptors().empty());
        REQUIRE(p.program.info.untracked_global_accesses == 1);
        REQUIRE(p.program.info.undeclared_dynamic_pointer_leaves == 1);
        REQUIRE(p.program.info.storage_candidates_dropped == 0);
        // Behind a select of the offset with an array of immediate base, the read is tracked by the array, and the
        // uncovered phi base leaf (#2048) is still counted.
        const PhaseTwoProgram q{[](IR::IREmitter& ir) {
            const IR::U32 base{ir.Select(ir.GetPred(IR::Pred::P1), ir.Imm32(3U), ir.Imm32(2048U))};
            const IR::U32 offset{ir.Select(ir.GetPred(IR::Pred::P0), ShiftedIndex(ir, ir.Imm32(128U)), ShiftedIndex(ir, base))};
            (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, offset)));
        }};
        REQUIRE(q.Words() == ArraySlots(128, 16));
        REQUIRE(q.program.info.untracked_global_accesses == 0);
        REQUIRE(q.program.info.undeclared_dynamic_pointer_leaves == 1);
    }
    SECTION("a phi base leaf on an array an immediate base declares elsewhere is covered by it (7.9.48)") {
        // The read at ((i << 4) + Select(#3, #144)) reaches the slots 144, 160, ... of the array of base 128 that
        // another read declares; no descriptor is added and both accesses are tracked. #3 is ignored, not counted.
        const PhaseTwoProgram p{[](IR::IREmitter& ir) {
            (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, ShiftedIndex(ir, ir.Imm32(128U)))));
            const IR::U32 base{ir.Select(ir.GetPred(IR::Pred::P1), ir.Imm32(3U), ir.Imm32(144U))};
            (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, ShiftedIndex(ir, base))));
        }};
        REQUIRE(p.Words() == ArraySlots(128, 16));
        REQUIRE(p.program.info.untracked_global_accesses == 0);
        REQUIRE(p.program.info.undeclared_dynamic_pointer_leaves == 0);
        REQUIRE(CountGlobalAccesses(p.program) == 2);
    }
    SECTION("a phi base leaf past the array's sixteen slots, between two slots or with another stride is not covered (7.9.48)") {
        for (const auto& [leaf, shift] : {std::pair{128U + 16U * 16U, 4U}, std::pair{136U, 4U}, std::pair{160U, 5U}}) {
            const PhaseTwoProgram p{[leaf, shift](IR::IREmitter& ir) {
                (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, ShiftedIndex(ir, ir.Imm32(128U)))));
                const IR::U32 base{ir.Select(ir.GetPred(IR::Pred::P1), ir.Imm32(12U), ir.Imm32(leaf))};
                const IR::U32 offset{ir.IAdd(IR::U32{ir.ShiftLeftLogical(ir.GetReg(IR::Reg::R2), ir.Imm32(shift))}, base)};
                (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, offset)));
            }};
            INFO("leaf=" << leaf << " shift=" << shift);
            REQUIRE(p.Words() == ArraySlots(128, 16));
            REQUIRE(p.program.info.untracked_global_accesses == 1);
            REQUIRE(p.program.info.undeclared_dynamic_pointer_leaves == 1);
        }
    }
    SECTION("a phi base leaf that cannot hold a pointer is ignored and not counted (7.9.48)") {
        const PhaseTwoProgram p{[](IR::IREmitter& ir) {
            (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, ShiftedIndex(ir, ir.Imm32(128U)))));
            const IR::U32 base{ir.Select(ir.GetPred(IR::Pred::P1), ir.Imm32(12U), ir.Imm32(0x10000U))};
            const IR::U32 inner{ir.Select(ir.GetPred(IR::Pred::P2), base, ir.Imm32(160U))};
            (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, ShiftedIndex(ir, inner))));
        }};
        REQUIRE(p.Words() == ArraySlots(128, 16));
        REQUIRE(p.program.info.untracked_global_accesses == 0);
        REQUIRE(p.program.info.undeclared_dynamic_pointer_leaves == 0);
    }
    SECTION("a base leaf that is not immediate refuses the form") {
        const PhaseTwoProgram p{[](IR::IREmitter& ir) {
            const IR::U32 base{ir.Select(ir.GetPred(IR::Pred::P1), ir.GetReg(IR::Reg::R7), ir.Imm32(128U))};
            (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, ShiftedIndex(ir, base))));
        }};
        REQUIRE(p.Descriptors().empty());
        REQUIRE(p.program.info.untracked_global_accesses == 1);
        REQUIRE(p.program.info.undeclared_dynamic_pointer_leaves == 1);
    }
}

TEST_CASE("A phi base leaf is resolved against the arrays of the whole program, whatever the block order", "[native-shader][storage-array]") {
    // Inventory 7.9.48 point 2: the read with the phi base is collected before the read that declares the array.
    for (const bool phi_first : {true, false}) {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block phi_block{pool}, array_block{pool};
        IR::IREmitter phi_ir{phi_block}, array_ir{array_block};
        const IR::U32 base{phi_ir.Select(phi_ir.GetPred(IR::Pred::P1), phi_ir.Imm32(3U), phi_ir.Imm32(144U))};
        (void)phi_ir.LoadGlobal32(TableAccessAddress(phi_ir, ArrayPointer(phi_ir, ShiftedIndex(phi_ir, base))));
        (void)array_ir.LoadGlobal32(
            TableAccessAddress(array_ir, ArrayPointer(array_ir, ShiftedIndex(array_ir, array_ir.Imm32(128U)))));
        IR::Program program;
        program.stage = Shader::Stage::Compute;
        program.blocks = {&array_block, &phi_block};
        program.post_order_blocks = phi_first ? IR::BlockList{&phi_block, &array_block}
                                              : IR::BlockList{&array_block, &phi_block};
        TablePointerEnvironment env;
        Shader::HostTranslateInfo host;
        host.native_table_pointers = Shader::NativeTablePointers::Bind;
        host.max_compute_storage_buffers = 128;
        Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
        INFO("phi_first=" << phi_first);
        std::vector<std::array<u32, 3>> words;
        for (const auto& desc : program.info.storage_buffers_descriptors) {
            words.push_back({desc.cbuf_index, desc.cbuf_offset, desc.indirect_offset});
        }
        REQUIRE(words == ArraySlots(128, 16));
        REQUIRE(program.info.untracked_global_accesses == 0);
        REQUIRE(program.info.undeclared_dynamic_pointer_leaves == 0);
    }
}

TEST_CASE("A table whose holder is behind a phi, a select or an array slot binds its entries with their holders, in compute", "[native-shader][storage-array]") {
    SECTION("holder behind a select of two constant buffer pointers") {
        const PhaseTwoProgram p{[](IR::IREmitter& ir) {
            const IR::U32 holder_low{ir.Select(ir.GetPred(IR::Pred::P0), ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER)),
                                               ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER + 0x10)))};
            (void)ir.LoadGlobal32(TableAccessAddress(ir, LoadTableEntry(ir, holder_low, 8)));
        }};
        const std::vector<std::array<u32, 3>> expected{
            {0, TABLE_HOLDER, 8}, {0, TABLE_HOLDER, ~0U}, {0, TABLE_HOLDER + 0x10, 8}, {0, TABLE_HOLDER + 0x10, ~0U}};
        REQUIRE(p.Words() == expected);
        REQUIRE(p.program.info.untracked_global_accesses == 0);
        REQUIRE(p.program.info.undeclared_dynamic_pointer_leaves == 0);
    }
    SECTION("holder in a slot of a pointer array, made uniform by ShuffleIndex") {
        const PhaseTwoProgram p{[](IR::IREmitter& ir) {
            const IR::Value slot{ArrayPointer(ir, ShiftedIndex(ir, ir.Imm32(0U)))};
            const IR::U32 low{ir.ShuffleIndex(IR::U32{ir.CompositeExtract(slot, 0)}, ir.Imm32(0U), ir.Imm32(31U),
                                              ir.Imm32(0U))};
            const IR::U64 holder{ir.PackUint2x32(ir.CompositeConstruct(low, IR::U32{ir.CompositeExtract(slot, 1)}))};
            const IR::Value entry{ir.LoadGlobal64(IR::U64{ir.IAdd(holder, ir.Imm64(u64{16}))})};
            (void)ir.LoadGlobal32(TableAccessAddress(ir, entry));
        }};
        std::vector<std::array<u32, 3>> expected;
        for (u32 k = 0; k < 16; ++k) {
            expected.push_back({ARRAY_BANK, k * 16, 16});
            expected.push_back({ARRAY_BANK, k * 16, ~0U});
        }
        REQUIRE(p.Words() == expected);
        REQUIRE(p.program.info.untracked_global_accesses == 0);
        REQUIRE(p.program.info.native_global_bounds);
    }
    SECTION("a pointer loaded from a holder of another form is an undeclared leaf") {
        const PhaseTwoProgram p{[](IR::IREmitter& ir) {
            const IR::U32 holder_low{ir.IAdd(ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER)), ir.GetReg(IR::Reg::R4))};
            (void)ir.LoadGlobal32(TableAccessAddress(ir, LoadTableEntry(ir, holder_low, 8)));
        }};
        REQUIRE(p.program.info.untracked_global_accesses == 1);
        REQUIRE(p.program.info.undeclared_dynamic_pointer_leaves == 1);
    }
}

TEST_CASE("A loaded pointer that competes with a constant buffer pointer binds both and keeps the access global", "[native-shader][storage-array]") {
    // Before 7.9.46 the constant buffer pointer was the one candidate: the access was rebased on it, and the path
    // through the table entry read the wrong buffer. The leaf that was left out is now declared.
    const PhaseTwoProgram p{[](IR::IREmitter& ir) {
        const IR::Value slot{ArrayPointer(ir, ShiftedIndex(ir, ir.Imm32(0U)))};
        const IR::Value loaded{LoadEntryThrough(ir, slot, 8)};
        const IR::U32 low{ir.Select(ir.GetPred(IR::Pred::P0), IR::U32{ir.CompositeExtract(loaded, 0)},
                                    ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x200U)))};
        const IR::U32 high{ir.Select(ir.GetPred(IR::Pred::P0), IR::U32{ir.CompositeExtract(loaded, 1)},
                                     ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x204U)))};
        (void)ir.LoadGlobal32(IR::U64{ir.PackUint2x32(ir.CompositeConstruct(low, high))});
    }};
    REQUIRE(p.Descriptors().size() == 1 + 32);
    REQUIRE(p.Words().front() == std::array<u32, 3>{0, 0x200, ~0U});
    REQUIRE(p.program.info.untracked_global_accesses == 0);
    REQUIRE(p.program.info.undeclared_dynamic_pointer_leaves == 0);
    REQUIRE(CountGlobalAccesses(p.program) == 1);
    REQUIRE(CountOpcode(p.program, IR::Opcode::LoadStorage32) == 0);
}

TEST_CASE("The phase 2 forms declare nothing outside compute nor with the policy at direct", "[native-shader][storage-array]") {
    const auto build = [](IR::IREmitter& ir) {
        (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, ShiftedIndex(ir, ir.Imm32(1024U)))));
        const IR::Value slot{ArrayPointer(ir, ShiftedIndex(ir, ir.Imm32(0U)))};
        (void)ir.LoadGlobal32(TableAccessAddress(ir, LoadEntryThrough(ir, slot, 8)));
        // A phase 1 entry, bound at every level but off.
        (void)ir.LoadGlobal32(TableAccessAddress(ir, LoadTableEntry(ir, ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER)), 8)));
    };
    for (const auto stage : {Shader::Stage::VertexB, Shader::Stage::Fragment, Shader::Stage::Compute}) {
        for (const auto level : {Shader::NativeTablePointers::Direct, Shader::NativeTablePointers::Bind}) {
            if (stage == Shader::Stage::Compute && level == Shader::NativeTablePointers::Bind) continue;
            const PhaseTwoProgram p{build, stage, level};
            INFO("stage=" << static_cast<u32>(stage) << " level=" << static_cast<u32>(level));
            const std::vector<std::array<u32, 3>> phase_one{{0, TABLE_HOLDER, 8}, {0, TABLE_HOLDER, ~0U}};
            REQUIRE(p.Words() == phase_one);
            // The array read, the table read through the other array's slot (a global access too) and the access
            // through the pointer it loads.
            REQUIRE(p.program.info.untracked_global_accesses == 3);
            // Counted at every level: the two array reads and the pointer loaded from a slot.
            REQUIRE(p.program.info.undeclared_dynamic_pointer_leaves == 3);
            REQUIRE(p.program.info.storage_candidates_dropped == 0);
        }
    }
    const PhaseTwoProgram bind{build};
    REQUIRE(bind.Descriptors().size() == 2 + 16 + 16 + 16);
    REQUIRE(bind.program.info.untracked_global_accesses == 0);
}

TEST_CASE("Phase 2 candidates past the stage's storage buffer limit are left out in a fixed order and counted", "[native-shader][storage-array]") {
    // Inventory 7.9.46 point 5: a direct pointer and 40 slots (0 to 184 and 512 to 632, stride 8) under a limit of 32:
    // the direct pointer, then the slots by offset; the 9 highest are dropped, then every table entry.
    const auto build = [](IR::IREmitter& ir) {
        (void)ir.LoadGlobal32(TableAccessAddress(ir, ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x300U), 64, false)));
        for (const u32 base : {0U, 64U, 512U}) {
            const IR::U32 offset{ir.IAdd(IR::U32{ir.ShiftLeftLogical(ir.GetReg(IR::Reg::R2), ir.Imm32(3U))}, ir.Imm32(base))};
            (void)ir.LoadGlobal32(TableAccessAddress(ir, ArrayPointer(ir, offset)));
        }
        // A table behind a slot of a fourth array: the table read is a global access through that array (16 more
        // slots, past the others by offset), and the entries it loads come last; none of them fits.
        const IR::Value slot{ArrayPointer(ir, ShiftedIndex(ir, ir.Imm32(2048U)))};
        (void)ir.LoadGlobal32(TableAccessAddress(ir, LoadEntryThrough(ir, slot, 8)));
    };
    const PhaseTwoProgram p{build, Shader::Stage::Compute, Shader::NativeTablePointers::Bind, 32};
    std::vector<std::array<u32, 3>> expected{{0, 0x300, ~0U}};
    for (u32 offset = 0; offset <= 184; offset += 8) expected.push_back({ARRAY_BANK, offset, ~0U});
    for (u32 offset = 512; offset < 512 + 7 * 8; offset += 8) expected.push_back({ARRAY_BANK, offset, ~0U});
    std::ranges::sort(expected);
    REQUIRE(p.Words() == expected);
    // 9 slots of the third array, the 16 of the fourth and the 16 table entries.
    REQUIRE(p.program.info.storage_candidates_dropped == 9 + 16 + 16);
    // The fourth array's read and the pointer loaded through it have nothing bound: the table read and the access
    // through what it loads stay untracked.
    REQUIRE(p.program.info.undeclared_dynamic_pointer_leaves == 2);
    REQUIRE(p.program.info.untracked_global_accesses == 2);
    // With the limit of stage B everything fits: the entries with their 16 holders.
    const PhaseTwoProgram wide{build};
    REQUIRE(wide.Descriptors().size() == 1 + 40 + 16 + 16);
    REQUIRE(wide.program.info.storage_candidates_dropped == 0);
}

TEST_CASE("The storage buffer limit is 32 in graphics and the host's in compute", "[native-shader][storage-array]") {
    // Inventory 7.9.46 point 1: 32 entries of one table and its holder are 33 direct descriptors (phase 1, not budgeted).
    const auto build = [](IR::IREmitter& ir) {
        for (u32 entry = 0; entry < 32; ++entry) {
            (void)ir.LoadGlobal32(TableAccessAddress(ir, LoadTableEntry(ir, ir.GetCbuf(ir.Imm32(0U), ir.Imm32(TABLE_HOLDER)), entry * 8)));
        }
    };
    REQUIRE_THROWS_AS(PhaseTwoProgram(build, Shader::Stage::Fragment), Shader::RuntimeError);
    REQUIRE_THROWS_AS(PhaseTwoProgram(build, Shader::Stage::Compute, Shader::NativeTablePointers::Bind, 0), Shader::RuntimeError);
    REQUIRE_THROWS_AS(PhaseTwoProgram(build, Shader::Stage::Compute, Shader::NativeTablePointers::Bind, 32), Shader::RuntimeError);
    const PhaseTwoProgram compute{build};
    REQUIRE(compute.Descriptors().size() == 33);
}

TEST_CASE("Values read before any write that reach the backend are counted for the program", "[native-shader][undefined-values]") {
    // S16.16 H3: a register or predicate read before any write becomes OpUndef in the SPIR-V backend. The count is of
    // what survives dead code elimination, split U32 (registers) and U1 (predicates and flags).
    for (const u32 used : {0U, 1U, 2U}) {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        for (u32 read = 0; read < used; ++read) {
            const IR::U32 value{ir.GetReg(static_cast<IR::Reg>(static_cast<u32>(IR::Reg::R5) + read))};
            // One predicate read only, so a swap of the two counts is seen.
            const IR::U1 condition{read == 0 ? ir.GetPred(IR::Pred::P2) : ir.Imm1(true)};
            ir.WriteShared(32, ir.Imm32(read * 4), ir.Select(condition, value, ir.Imm32(7U)));
        }
        // A written register read back is defined, and a read nothing uses is dead code: neither is counted.
        ir.SetReg(IR::Reg::R9, ir.Imm32(3U));
        ir.WriteShared(32, ir.Imm32(64U), ir.GetReg(IR::Reg::R9));
        (void)ir.GetReg(IR::Reg::R10);
        (void)ir.GetPred(IR::Pred::P4);
        IR::Program program;
        program.stage = Shader::Stage::Compute;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        Shader::Optimization::SsaRewritePass(program);
        Shader::Optimization::DeadCodeEliminationPass(program);
        EmptyEnvironment env;
        // Twice, as the merged VertexA+B program does (it starts from a copy of an info already counted).
        for (u32 pass = 0; pass < 2; ++pass) {
            Shader::Optimization::CollectShaderInfoPass(env, program);
            INFO("used=" << used << " pass=" << pass);
            REQUIRE(program.info.undefined_u32_values == used);
            REQUIRE(program.info.undefined_u1_values == (used == 0 ? 0U : 1U));
        }
    }
}

TEST_CASE("Native pointer tracing rejects a nearer additive stride", "[native-shader]") {
    class PointerEnvironment final : public EmptyEnvironment {
    public:
        bool IsCbufStorageBufferPointer(u32 bank, u32 offset) override {
            return bank == 0 && offset == 0x168;
        }
    } env;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    const auto pointer = ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x168U));
    const auto stride = ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x200U));
    const auto high = ir.GetCbuf(ir.Imm32(0U), ir.Imm32(0x16cU));
    const auto low = ir.IAdd(ir.IAdd(pointer, ir.GetReg(IR::Reg::R1)), stride);
    (void)ir.LoadGlobal32(ir.PackUint2x32(ir.CompositeConstruct(low, high)));
    IR::Program program;
    program.blocks = {&block};
    program.post_order_blocks = {&block};
    Shader::HostTranslateInfo host;
    Shader::Optimization::GlobalMemoryToStorageBufferPass(env, program, host);
    REQUIRE(program.info.storage_buffers_descriptors.size() == 1);
    REQUIRE(program.info.storage_buffers_descriptors[0].cbuf_offset == 0x168);
    for (const auto& inst : block.Instructions()) REQUIRE(inst.GetOpcode() != IR::Opcode::LoadGlobal32);
}

TEST_CASE("Native storage pointer classifications survive shader cache serialization", "[native-shader]") {
    class CacheEnvironment final : public VideoCommon::GenericEnvironment {
    public:
        CacheEnvironment() {
            stage = Shader::Stage::Compute;
            code = {0};
            cached_lowest = cached_highest = 0;
            storage_pointer_types.emplace(0x168, 1);
            storage_pointer_types.emplace(0x200, 0);
            cbuf_values.emplace(0x168, 0x12340000);
            workgroup_size = {32, 2, 1};
            shared_memory_size = 4096;
        }
        u32 ReadCbufValue(u32, u32) override { return 0; }
        Shader::TextureType ReadTextureType(u32) override { return {}; }
        Shader::TexturePixelFormat ReadTexturePixelFormat(u32) override { return {}; }
        bool IsTexturePixelFormatInteger(u32) override { return false; }
        u32 ReadViewportTransformState() override { return 1; }
        std::optional<Shader::ReplaceConstant> GetReplaceConstBuffer(u32, u32) override { return {}; }
    } env;
    const auto path = std::filesystem::temp_directory_path() / "eden-native-storage-pointer-cache-test.bin";
    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        REQUIRE(output.good());
        env.Serialize(output);
        REQUIRE(output.good());
    }
    VideoCommon::FileEnvironment restored;
    {
        std::ifstream input(path, std::ios::binary);
        restored.Deserialize(input);
        REQUIRE(input.good());
    }
    std::filesystem::remove(path);
    REQUIRE(restored.IsCbufStorageBufferPointer(0, 0x168));
    REQUIRE_FALSE(restored.IsCbufStorageBufferPointer(0, 0x200));
    REQUIRE_THROWS_AS(restored.IsCbufStorageBufferPointer(0, 0x208), Shader::LogicError);
    REQUIRE(restored.ReadCbufValue(0, 0x168) == 0x12340000);
    REQUIRE(restored.WorkgroupSize() == std::array<u32, 3>{32, 2, 1});
    REQUIRE(restored.SharedMemorySize() == 4096);
}

// docs/speed-round.md V7.2 item 3: the disk pipeline cache file through the real SerializePipeline, LoadPipelines and
// RewritePipelineFile, with the plan of video_core/pipeline_cache_compaction.h, as PipelineCache::LoadDiskResources
// chains them. Needs shader_environment.cpp linked: NATIVE_IR_TEST=native_shader.cpp NATIVE_IR_VIDEO_ENV=1
// sh tools/native-shader-harness/ir_suite.sh '[pipeline-cache-file]'.
TEST_CASE("A disk pipeline cache file is read with its record ranges, rewritten without the dropped records and read "
          "again",
          "[pipeline-cache-file]") {
    using namespace VideoCommon::PipelineCacheCompaction;
    class CacheEnvironment final : public VideoCommon::GenericEnvironment {
    public:
        explicit CacheEnvironment(u32 id) {
            stage = Shader::Stage::Compute;
            code = {0x1234'0000'0000'0000ULL | id};
            cached_lowest = cached_highest = 0;
            cbuf_values.emplace(0x168, id * 7);
            workgroup_size = {id, 1, 1};
            shared_memory_size = 1024 * id; // records of different sizes
        }
        u32 ReadCbufValue(u32, u32) override { return 0; }
        Shader::TextureType ReadTextureType(u32) override { return {}; }
        Shader::TexturePixelFormat ReadTexturePixelFormat(u32) override { return {}; }
        bool IsTexturePixelFormatInteger(u32) override { return false; }
        u32 ReadViewportTransformState() override { return 1; }
        std::optional<Shader::ReplaceConstant> GetReplaceConstBuffer(u32, u32) override { return {}; }
    };
    struct Key {
        u64 id;
    };
    constexpr u32 Version = 77;
    const auto path = std::filesystem::temp_directory_path() / "vibeden-pipeline-cache-compaction-test.bin";
    auto temporary = path;
    temporary += ".compact";
    std::filesystem::remove(path);
    std::filesystem::remove(temporary);
    // Keys 10, 20, 10 (a newer write of 10) and 30, by environments 1 to 4.
    const std::array<std::pair<u64, u32>, 4> written{{{10, 1}, {20, 2}, {10, 3}, {30, 4}}};
    for (const auto& [id, env_id] : written) {
        const CacheEnvironment env{env_id};
        VideoCommon::SerializePipeline(Key{id}, std::array<const VideoCommon::GenericEnvironment*, 1>{&env}, path,
                                       Version);
    }
    // Each record: its key and the environment it restores (the workgroup's x is the environment's id).
    std::vector<std::pair<u64, u32>> seen;
    const auto read = [&](std::stop_token stop) {
        seen.clear();
        return VideoCommon::LoadPipelines(
            stop, path, Version,
            [&](std::ifstream& file, VideoCommon::FileEnvironment env) {
                Key key{};
                file.read(reinterpret_cast<char*>(&key), sizeof(key));
                REQUIRE(env.ReadCbufValue(0, 0x168) == env.WorkgroupSize()[0] * 7);
                seen.emplace_back(key.id, env.WorkgroupSize()[0]);
            },
            [&](std::ifstream&, std::vector<VideoCommon::FileEnvironment>) { FAIL("no graphics record was written"); });
    };
    const VideoCommon::PipelineFileRead first = read({});
    REQUIRE(first.read);
    REQUIRE(first.read_to_end);
    REQUIRE(first.header_size == 12);
    REQUIRE(first.file_size == std::filesystem::file_size(path));
    REQUIRE(seen == std::vector<std::pair<u64, u32>>{{10, 1}, {20, 2}, {10, 3}, {30, 4}});
    REQUIRE(first.records.size() == 4);
    REQUIRE(first.records.front().begin == first.header_size);
    REQUIRE(first.records.back().end == first.file_size);
    for (size_t index = 1; index < first.records.size(); ++index) {
        REQUIRE(first.records[index].begin == first.records[index - 1].end);
    }
    // The record of key 20 failed to build; key 10 has two records that built.
    std::vector<Record> records;
    const std::array<std::pair<u32, Outcome>, 4> outcomes{
        {{0, Outcome::Built}, {1, Outcome::Failed}, {0, Outcome::Built}, {2, Outcome::Built}}};
    for (size_t index = 0; index < 4; ++index) {
        records.push_back({first.records[index].begin, first.records[index].end, outcomes[index].first,
                           outcomes[index].second});
    }
    const Plan plan = MakePlan(records, first.header_size, first.file_size, false, first.read_to_end);
    REQUIRE(plan.rewrite);
    REQUIRE(plan.removed == 2);
    REQUIRE(VideoCommon::RewritePipelineFile(path, plan.keep, plan.bytes_before, plan.bytes_after));
    REQUIRE(std::filesystem::file_size(path) == plan.bytes_after);
    REQUIRE_FALSE(std::filesystem::exists(temporary));
    // Read again: the newer write of key 10 and key 30, whole.
    const VideoCommon::PipelineFileRead second = read({});
    REQUIRE(second.read_to_end);
    REQUIRE(seen == std::vector<std::pair<u64, u32>>{{10, 3}, {30, 4}});
    REQUIRE(second.records.size() == 2);
    // A file that grew since it was read (another writer) is not rewritten: it stays byte for byte, and no temporary
    // file is left.
    {
        std::ofstream append(path, std::ios::binary | std::ios::app);
        append.put('x');
    }
    const auto grown = std::filesystem::file_size(path);
    REQUIRE_FALSE(VideoCommon::RewritePipelineFile(path, std::vector<Range>{{0, 12}}, second.file_size, 12));
    REQUIRE(std::filesystem::file_size(path) == grown);
    REQUIRE_FALSE(std::filesystem::exists(temporary));
    // A stopped load reads the header and no record, and says it did not read to the end.
    std::filesystem::resize_file(path, second.file_size);
    std::stop_source stop;
    stop.request_stop();
    const VideoCommon::PipelineFileRead stopped = read(stop.get_token());
    REQUIRE(stopped.read);
    REQUIRE_FALSE(stopped.read_to_end);
    REQUIRE(stopped.records.empty());
    REQUIRE(seen.empty());
    std::filesystem::remove(path);
}

TEST_CASE("Native half matrix rounding matches measured hardware fragments", "[native-shader]") {
    const u32 depth = GENERATE(8U, 16U);
    // RTX 4090 driver-API MMA samples, seed zero with a nonzero C fragment.
    static constexpr std::array<std::array<u32, 64>, 2> hardware{{
        {{
            0x42af42edU, 0xc05ec08fU, 0x42334271U, 0xbff4c02cU, 0x41b641f5U, 0xbf2dbf90U, 0x413a4178U, 0xbe66bec9U,
            0x414e417eU, 0xc1bfc1ffU, 0x40ed411dU, 0xc140c17fU, 0x408d40bdU, 0xc0c0c100U, 0x402c405cU, 0xc040c080U,
            0x3fd8400eU, 0xc01dc042U, 0x3f4f3f94U, 0xbfa7bff0U, 0x3ec63f0bU, 0xbf13bf5dU, 0x3e3e3e82U, 0xbe80bec9U,
            0x3d153d3dU, 0x32de338dU, 0x3cc43cecU, 0x318d3234U, 0x3c733c9cU, 0x303630dfU, 0x3c223c4aU, 0x2dbf2f14U,
            0x38a438bcU, 0x42a742e1U, 0x3872388bU, 0x4233426dU, 0x38403859U, 0x41be41f9U, 0x380e3827U, 0x414a4184U,
            0xaf15b008U, 0x41454171U, 0xad24ae1cU, 0x40ed4119U, 0xaa63ac2bU, 0x409540c1U, 0xa4fea870U, 0x403d4069U,
            0xba69bac0U, 0x3fc84002U, 0xb9bbba12U, 0x3f4f3f8bU, 0xb90cb964U, 0x3ed73f13U, 0xb85eb8b5U, 0x3e5e3e9aU,
            0xbdf8be3fU, 0x3d043d24U, 0xbd69bdb0U, 0x3cc43ce4U, 0xbcd9bd21U, 0x3c833ca4U, 0xbc4abc92U, 0x3c433c63U,
        }},
        {{
            0x43d6441bU, 0xc207c249U, 0x43164376U, 0xc183c1c5U, 0x425542b6U, 0xc0fec140U, 0x419441f5U, 0xc07ac0bcU,
            0x42114255U, 0xc1cdc1edU, 0x418841ccU, 0xc18cc1acU, 0x40ff4144U, 0xc14ac16bU, 0x407640baU, 0xc108c129U,
            0x404b4073U, 0xbc95bc6aU, 0x3ff44023U, 0xbceabcbfU, 0x3f523fa3U, 0xbd3ebd14U, 0x3eb13f02U, 0xbd94bd69U,
            0x3d0a3d22U, 0x3b713c26U, 0x3cd83cf0U, 0x39bb3a96U, 0x3ca63cc0U, 0x380538e0U, 0x3c753c8dU, 0x349f3654U,
            0x35f83579U, 0x43b14405U, 0x36f13675U, 0x43014359U, 0x37eb376eU, 0x425042a9U, 0x38723834U, 0x41a041f8U,
            0xb81cb8cbU, 0x41eb4227U, 0xb57eb6dbU, 0x417241aeU, 0xb189b422U, 0x40fa4136U, 0x995cad9eU, 0x408240beU,
            0xbd9abe29U, 0x40254045U, 0xbc7bbd0bU, 0x3fc94005U, 0xbab9bbd9U, 0x3f493f89U, 0xb87db99bU, 0x3ec83f08U,
            0xc093c0f7U, 0x3cbe3cc6U, 0xbf98c02fU, 0x3cad3cb6U, 0xbe08bed0U, 0x3c9c3ca5U, 0xbc7abd42U, 0x3c8c3c94U,
        }}
    }};
    const std::array<Native, 2> input{{
        {{(8U << 24) | (32U << 16) | 0x723cU, 16, (depth == 16 ? 0x800U : 0U) | 24U, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const auto a = [](u32 row, u32 k) { return (static_cast<int>((row * 17 + k * 5) % 199) - 99) * 0.00731; };
    const auto b = [](u32 k, u32 col) { return (static_cast<int>((k * 7 + col * 3) % 211) - 105) * 0.00917; };
    const auto c = [](u32 row, u32 col) { return (static_cast<int>((row * 5 + col * 3) % 97) - 48) * 0.00319; };
    const auto pack = [](double low, double high) { return u32{EncodeTestHalf(low)} | (u32{EncodeTestHalf(high)} << 16); };
    std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
    std::array<std::array<bool, 7>, 32> predicates{};
    for (u32 lane = 0; lane < 32; ++lane) {
        const u32 group = lane / 4, thread = lane % 4;
        for (u32 fragment = 0; fragment < depth / 4; ++fragment) {
            const u32 row = group + (fragment % 2) * 8, k = thread * 2 + (fragment / 2) * 8;
            registers[lane][8 + fragment] = pack(a(row, k), a(row, k + 1));
        }
        for (u32 fragment = 0; fragment < 2; ++fragment) {
            const u32 k = thread * 2 + fragment * 8;
            if (fragment < depth / 8) registers[lane][16 + fragment] = pack(b(k, group), b(k + 1, group));
            registers[lane][24 + fragment] = pack(c(group + fragment * 8, thread * 2), c(group + fragment * 8, thread * 2 + 1));
        }
    }
    ExecuteNativeWarp(block, 0xffffffffU, registers, predicates);
    for (u32 lane = 0; lane < 32; ++lane) for (u32 fragment = 0; fragment < 2; ++fragment) {
        INFO("depth=" << depth << " lane=" << lane << " fragment=" << fragment);
        REQUIRE(registers[lane][32 + fragment] == hardware[depth == 16][lane * 2 + fragment]);
    }
}

TEST_CASE("Compute ballot reduction retains dynamic predicates and requires a 32-lane subgroup", "[native-shader]") {
    for (u32 mode = 0; mode < 5; ++mode) {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        IR::IREmitter ir{block};
        const auto odd = ir.INotEqual(ir.BitwiseAnd(ir.LocalInvocationIdX(), ir.Imm32(1u)),
                                     ir.Imm32(0u));
        ir.WriteShared(32, ir.Imm32(0u), ir.SubgroupBallot(odd));
        Shader::IR::Program program;
        program.stage = Shader::Stage::Compute;
        program.workgroup_size = {32, 1, 1};
        program.shared_memory_size = 4;
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        program.syntax_list.push_back({{.block = &block}, IR::AbstractSyntaxNode::Type::Block});
        program.syntax_list.push_back({{}, IR::AbstractSyntaxNode::Type::Return});
        EmptyEnvironment env;
        Shader::Optimization::CollectShaderInfoPass(env, program);
        REQUIRE(program.info.uses_subgroup_vote);
        REQUIRE_FALSE(program.info.uses_subgroup_invocation_id);

        Shader::Profile profile;
        profile.supported_spirv = 0x00010300;
        profile.support_vote = true;
        profile.prefer_subgroup_ballot_reduction = mode != 1;
        profile.max_subgroup_size = mode == 2 ? 64 : 32;
        profile.warp_size_potentially_larger_than_guest = mode == 3;
        if (mode == 4) {
            // S16.16 M-2: a compute program without subgroups in its stage is refused, not emitted with one lane
            // (before, every invocation was lane 0 and its ballot its own predicate).
            profile.supported_subgroup_stages = 0;
            std::string message;
            try {
                (void)Shader::Backend::SPIRV::EmitSPIRV(profile, program);
            } catch (const Shader::NotImplementedException& exception) {
                message = exception.what();
            }
            INFO("message=" << message);
            REQUIRE(message.find("compute program without subgroup operations") != std::string::npos);
            continue;
        }
        const auto spirv = Shader::Backend::SPIRV::EmitSPIRV(profile, program);
        std::unordered_map<u32, std::vector<u32>> definitions;
        std::unordered_map<u32, u32> constants;
        u32 ballots{}, reductions{}, lane_variable{};
        bool arithmetic_capability{};
        for (size_t offset = 5; offset < spirv.size();) {
            const u32 count = spirv[offset] >> 16;
            REQUIRE(count != 0);
            REQUIRE(offset + count <= spirv.size());
            const auto op = static_cast<spv::Op>(spirv[offset] & 0xffff);
            if (op == spv::Op::OpConstant && count == 4)
                constants[spirv[offset + 2]] = spirv[offset + 3];
            if (op == spv::Op::OpCapability &&
                spirv[offset + 1] == static_cast<u32>(spv::Capability::GroupNonUniformArithmetic))
                arithmetic_capability = true;
            if (op == spv::Op::OpDecorate && count == 4 &&
                spirv[offset + 2] == static_cast<u32>(spv::Decoration::BuiltIn) &&
                spirv[offset + 3] == static_cast<u32>(spv::BuiltIn::SubgroupLocalInvocationId))
                lane_variable = spirv[offset + 1];
            if (op == spv::Op::OpGroupNonUniformBallot) ++ballots;
            if (op == spv::Op::OpLoad || op == spv::Op::OpShiftLeftLogical ||
                op == spv::Op::OpSelect || op == spv::Op::OpGroupNonUniformBitwiseOr)
                definitions[spirv[offset + 2]] = {spirv.begin() + offset, spirv.begin() + offset + count};
            if (op == spv::Op::OpGroupNonUniformBitwiseOr) {
                REQUIRE(count == 6);
                REQUIRE(constants.at(spirv[offset + 3]) == static_cast<u32>(spv::Scope::Subgroup));
                REQUIRE(spirv[offset + 4] == static_cast<u32>(spv::GroupOperation::Reduce));
                const auto& select = definitions.at(spirv[offset + 5]);
                REQUIRE(static_cast<spv::Op>(select[0] & 0xffff) == spv::Op::OpSelect);
                REQUIRE_FALSE(constants.contains(select[3]));
                REQUIRE(constants.at(select[5]) == 0);
                const auto& shift = definitions.at(select[4]);
                REQUIRE(static_cast<spv::Op>(shift[0] & 0xffff) == spv::Op::OpShiftLeftLogical);
                REQUIRE(constants.at(shift[3]) == 1);
                const auto& load = definitions.at(shift[4]);
                REQUIRE(static_cast<spv::Op>(load[0] & 0xffff) == spv::Op::OpLoad);
                REQUIRE(load[3] == lane_variable);
                REQUIRE(lane_variable != 0);
                ++reductions;
            }
            offset += count;
        }
        REQUIRE(reductions == (mode == 0 ? 1u : 0u));
        REQUIRE(ballots == (mode != 0 ? 1u : 0u));
        REQUIRE(arithmetic_capability == (mode == 0));
    }
}

TEST_CASE("Native register low-word right shifts preserve bounds aliases and guards", "[native-shader]") {
    const u32 shift = GENERATE(0U, 1U, 8U, 16U, 31U, 32U, 33U, 63U, 0xffffffffU);
    const u32 destination = GENERATE(0U, 4U, 14U);
    const u32 guard = GENERATE(0U, 8U, 7U);
    const bool wrap = GENERATE(false, true);
    const std::array<Native, 2> input{{
        {{(4U << 24) | (destination << 16) | (guard << 12) | 0x219U,
          14U, wrap ? 0x1effU : 0x16ffU, 0}}, VertexTransform.back(),
    }};
    for (u32 value : {0U, 1U, 0x80000000U, 0xffffffffU, 0x12345678U}) for (bool enabled : {false, true}) {
        ScalarNativeMachine machine;
        machine.regs[4] = value;
        machine.regs[14] = shift;
        machine.predicates = {enabled, true, false, true, false, true, false};
        const auto predicates = machine.predicates;
        const u32 before = machine.regs[destination];
        const bool active = ((guard & 7) == 7 ? true : enabled) != bool(guard & 8);
        const u32 count = wrap ? shift & 31U : shift;
        ExecutePredicatedScalarNative(input, machine);
        REQUIRE(machine.regs[destination] == (active ? count >= 32 ? 0U : value >> count : before));
        REQUIRE(machine.predicates == predicates);
    }
}

TEST_CASE("Native uniform cube samples preserve coordinates LOD and split results", "[native-shader]") {
    const u32 lod = GENERATE(0U, 1U);
    const u32 mask = GENERATE(1U, 3U, 7U, 15U);
    const u32 second = mask > 3 ? 16U : 255U;
    const std::array<Native, 2> input{{
        {{0x16027f60, 0x70000402, 0x0c1e0000U | (lod << 23) | (mask << 8) | second, 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<std::pair<u32, u32>> copies;
    std::vector<u32> channels;
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BindlessImageSampleImplicitLod ||
            inst.GetOpcode() == IR::Opcode::BindlessImageSampleExplicitLod) {
            ++samples;
            REQUIRE(inst.GetOpcode() == (lod ? IR::Opcode::BindlessImageSampleExplicitLod : IR::Opcode::BindlessImageSampleImplicitLod));
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorCube);
            if (lod) REQUIRE(inst.Arg(2).F32() == 0.0f);
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
        if (inst.GetOpcode() == IR::Opcode::CompositeExtractF32x4) channels.push_back(inst.Arg(1).U32());
    }
    REQUIRE(samples == 1);
    REQUIRE(copies[0] == std::pair<u32, u32>{250, 22});
    REQUIRE(copies[1] == std::pair<u32, u32>{251, 23});
    REQUIRE(copies[2] == std::pair<u32, u32>{252, 2});
    std::vector<u32> expected;
    for (u32 i = 0; i < 4; ++i) if (mask & (1U << i)) expected.push_back(i);
    REQUIRE(channels == expected);
    for (u32 i = 0; i < expected.size(); ++i)
        REQUIRE(copies[copies.size() - expected.size() + i] ==
                std::pair<u32, u32>{i < 2 ? 2U + i : second + i - 2, 250U + i});
}

TEST_CASE("Native uniform float comparison retains unordered GE and float output", "[native-shader]") {
    const std::array<Native, 2> input{{
        {{0x0b117c0a, 0x00000008, 0x0b81e000, 0x000fe200}}, VertexTransform.back(),
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    EmptyEnvironment env;
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    u32 comparisons{};
    for (auto word : lowered.instructions) {
        if (Shader::Maxwell::Decode(word) != Shader::Maxwell::Opcode::FSET_reg) continue;
        ++comparisons;
        visitor.FSET_reg(word);
        REQUIRE((word & 255) == 17);
        REQUIRE(((word >> 8) & 255) == 11);
        REQUIRE(((word >> 20) & 255) == 224); // UR8's GPR shadow.
        REQUIRE(((word >> 48) & 15) == 14); // GEU, including NaNs.
        REQUIRE(((word >> 52) & 1) == 1); // Floating 0.0/1.0 result.
        REQUIRE(((word >> 55) & 1) == 1); // Flush denormals.
    }
    REQUIRE(comparisons == 1);
}

TEST_CASE("Native calls accept a callee containing only return setup and return", "[native-shader]") {
    const std::array<Native, 7> input{{
        {{0x000c7802, 0x20, 0xf00, 0}},
        {{0x00007944, 0x30, 0x03c00000, 0}},
        {{0x000c7802, 0x40, 0xf00, 0}},
        {{0x00007944, 0x10, 0x03c00000, 0}},
        VertexTransform.back(),
        {{0x000d7802, 0, 0xf00, 0}},
        {{0x0c007950, 0xffffff90, 0x03c3ffff, 0}},
    }};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.source_size == input.size() * 16);
    u32 calls{}, returns{};
    for (auto word : lowered.instructions) {
        calls += Shader::Maxwell::Decode(word) == Shader::Maxwell::Opcode::CAL;
        returns += Shader::Maxwell::Decode(word) == Shader::Maxwell::Opcode::RET;
    }
    REQUIRE(calls == 2);
    REQUIRE(returns == 1);
    auto bypass = input;
    bypass[3] = Native{{0x7947, 0x10, 0x03800000, 0}};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(bypass));
    bypass = input;
    bypass[3].words[1] = 0x20;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(bypass));
}

TEST_CASE("Native floating selects preserve all eight procedural cube corners", "[native-shader]") {
    std::array<Native, 4> input{};
    for (u32 axis = 0; axis < 3; ++axis) {
        input[axis] = Native{{(2U << 24) | ((4U + axis) << 16) | 0x7808U,
                              std::bit_cast<u32>(1.0f), (axis << 23) | (1U << 8), 0}};
    }
    input.back() = VertexTransform.back();
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 corner = 0; corner < 8; ++corner) {
        ScalarNativeMachine machine;
        machine.regs[2] = std::bit_cast<u32>(1.0f);
        for (u32 axis = 0; axis < 3; ++axis) machine.predicates[axis] = (corner >> axis) & 1U;
        machine.Execute(block);
        for (u32 axis = 0; axis < 3; ++axis) {
            const float expected = (corner & (1U << axis)) ? -1.0f : 1.0f;
            REQUIRE(machine.regs[4 + axis] == std::bit_cast<u32>(expected));
        }
    }
}

TEST_CASE("Native floating selects preserve modifiers across source forms and aliases", "[native-shader]") {
    const u32 form = GENERATE(1U, 4U, 5U);
    const u32 destination = GENERATE(2U, 3U, 4U);
    const u32 modifiers_a = GENERATE(0U, 1U, 2U, 3U);
    const u32 modifiers_b = form == 4 ? 0U : GENERATE(0U, 1U, 2U, 3U);
    const u32 source_b = form == 1 ? 3U : form == 4 ? 0xc0200000U : (3U << 22);
    const std::array<Native, 2> input{{
        {{(2U << 24) | (destination << 16) | 0x7008U | (form << 9),
          source_b | ((modifiers_b & 1U) << 31) | ((modifiers_b >> 1) << 30),
          modifiers_a << 8, 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const auto modified = [](u32 value, u32 modifiers) {
        if (modifiers & 2U) value &= 0x7fffffffU;
        if (modifiers & 1U) value ^= 0x80000000U;
        return value;
    };
    for (bool selected : {false, true}) {
        for (u32 a : {0x3f800000U, 0xbf800000U, 0x80000000U, 0x7fc01234U}) {
            ScalarNativeMachine machine;
            machine.regs[2] = a;
            machine.regs[3] = 0xc0200000U;
            machine.constants[u64{3} << 32] = 0xc0200000U;
            machine.predicates[0] = selected;
            machine.Execute(block);
            const u32 expected = selected ? modified(a, modifiers_a)
                                          : modified(0xc0200000U, modifiers_b);
            REQUIRE(machine.regs[destination] == expected);
        }
    }
}

TEST_CASE("Native uniform low-word register shifts wrap and preserve aliases", "[native-shader]") {
    const u32 shift = GENERATE(0U, 1U, 31U, 32U, 33U, 63U, 0xffffffffU);
    const u32 destination = GENERATE(4U, 7U, 8U);
    const std::array<Native, 2> input{{
        {{0x04007299U | (destination << 16), 7, 0x08000e3f, 0}}, VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 value : {0U, 1U, 0x80000000U, 0xffffffffU, 0x12345678U}) {
        ScalarNativeMachine machine;
        machine.regs[220] = value;
        machine.regs[223] = shift;
        machine.Execute(block);
        REQUIRE(machine.regs[216 + destination] == (value << (shift & 31)));
    }
}


// S9 family 1 (Fritchii c9ebb5c3 shape, own test): ISETP.EX with accumulation. The word 0x08f05100 is the one the Ocarina
// dump carries 23 times (ISETP.NE.U32.EX P0, PT, RZ, UR7, P0, P1, opcode 0xc0c); the other forms come from the same
// field layout. The values distinguish the two operands, the low predicate, the accumulator and the second destination.
TEST_CASE("Native extended integer comparison accumulates into its destinations", "[native-shader]") {
    const u32 compare = GENERATE(1U, 2U, 3U, 4U, 5U, 6U);
    const u32 combine = GENERATE(0U, 1U, 2U);
    const bool is_signed = GENERATE(false, true);
    const u32 accumulate = GENERATE(1U, 9U, 7U, 15U); // P1, !P1, PT, !PT
    const bool second = GENERATE(false, true);
    const u32 low = GENERATE(0U, 8U); // P0, !P0
    if (combine == 0 && accumulate == 7 && !second) return; // the older plain path, covered by its own cases
    const bool real = compare == 5 && combine == 0 && !is_signed && accumulate == 1 && !second && low == 0;
    // Register form (0x20c): Ra = R1, Rb = R2; the real word's uniform form (0xc0c): Ra = RZ, Rb = UR7 (R223).
    Native word{{0xff007c0c, 7, 0x08f05100, 0}};
    if (!real) {
        word = Native{{0x0100720cU, 2,
                       0x100U | (low << 4) | (compare << 12) | (combine << 10) | (is_signed ? 0x200U : 0U) |
                           ((second ? 2U : 7U) << 20) | (accumulate << 23), 0}};
    }
    const std::array<Native, 2> input{{word, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const u32 destination = 0; // Pd is P0 in both forms
    const u32 destination_b = second ? 2U : 7U;
    const u32 b_register = real ? 223U : 2U;
    const auto values = std::to_array<u32>({0U, 1U, 5U, 0x7fffffffU, 0x80000000U, 0xffffffffU});
    for (u32 hi_a : values)
        for (u32 hi_b : values)
            for (u32 mask = 0; mask < 128; ++mask) {
                ScalarNativeMachine machine;
                machine.regs[1] = real ? 0 : hi_a;
                machine.regs[b_register] = hi_b;
                for (u32 p = 0; p < 7; ++p) machine.predicates[p] = (mask >> p) & 1;
                const auto before = machine.predicates;
                const auto before_regs = machine.regs;
                const bool lo = low & 8 ? !before[0] : before[0];
                const u32 a = real ? 0 : hi_a;
                const bool less = is_signed ? static_cast<s32>(a) < static_cast<s32>(hi_b) : a < hi_b;
                const bool greater = is_signed ? static_cast<s32>(a) > static_cast<s32>(hi_b) : a > hi_b;
                const bool equal = a == hi_b;
                bool extended{};
                switch (compare) {
                case 1: case 3: extended = less || (equal && lo); break;
                case 2: extended = equal && lo; break;
                case 4: case 6: extended = greater || (equal && lo); break;
                default: extended = !equal || lo; break;
                }
                const bool pc = (accumulate & 8) ? !(accumulate == 15 ? true : before[accumulate & 7]) :
                                (accumulate == 7 ? true : before[accumulate & 7]);
                const auto fold = [&](bool x) { return combine == 0 ? (x && pc) : combine == 1 ? (x || pc) : (x != pc); };
                auto expected = before;
                {
                    expected[destination] = fold(extended);
                    if (destination_b != 7) expected[destination_b] = fold(!extended);
                }
                machine.Execute(block);
                INFO("compare=" << compare << " combine=" << combine << " signed=" << is_signed << " acc=" << accumulate
                     << " second=" << second << " low=" << low << " a=" << a << " b=" << hi_b << " preds=" << mask);
                REQUIRE(machine.predicates == expected);
                for (u32 reg : {0U, 1U, 2U, 3U, 223U, 249U}) REQUIRE(machine.regs[reg] == before_regs[reg]);
            }
}


// S9 family 2 (Fritchii c9ebb5c3 shape, own test): F2I with a negated source. The word 00037305 80000013 0021f100 is the
// one the Ocarina dump rejects (F2I.S32 R3 = -R19); with bit 62 as well it is -|R19|. Integral inputs keep the
// rounding mode out of the check, and the sign cases tell -x, -|x| and |x| apart.
TEST_CASE("Native float to integer conversion applies a negated source", "[native-shader]") {
    const bool absolute = GENERATE(false, true);
    const std::array<Native, 2> input{{{{0x00037305, 0x80000013U | (absolute ? 0x40000000U : 0U), 0x0021f100, 0}},
                                       VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (const float value : {-7.0f, -3.0f, 0.0f, 2.0f, 5.0f}) {
        ScalarNativeMachine machine;
        machine.regs[19] = std::bit_cast<u32>(value);
        machine.regs[3] = 0xdeadbeef;
        machine.Execute(block);
        const float source = absolute ? -std::fabs(value) : -value;
        INFO("value=" << value << " absolute=" << absolute);
        REQUIRE(machine.regs[3] == static_cast<u32>(static_cast<s32>(source)));
        REQUIRE(machine.regs[19] == std::bit_cast<u32>(value));
    }
    auto unsupported = input;
    // A bit the F2I row names and this form does not take (60); bit 61, which no form uses and which this case set
    // before, is now refused earlier as a bit the row does not know (S16.9 M14).
    unsupported[0].words[1] |= 0x10000000U;
    REQUIRE(Shader::Ampere::LowerToMaxwell(unsupported).error == "native float-to-integer conversion mode");
}


// S9 family 3 (Fritchii c9ebb5c3 shape, own test): FADD/FMUL/FFMA/ALD naming registers above the reserve. The first five
// words are the ones the Ocarina dump rejects with "register shadowing mode" (destinations R246, R244:R245, R233, R243,
// R237); a UIMAD naming UR16 beforehand lowers the reserve to R200, so every one of those destinations is shadowed.
// The distinct sources tell the operands apart; the registers below the reserve must come back unchanged.
TEST_CASE("Native float arithmetic and attribute loads shadow registers above the reserve", "[native-shader]") {
    const u32 which = GENERATE(0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U);
    struct Form { Native word; u32 destination; };
    const std::array<Form, 8> forms{{
        {{{0x22f67a23, 0x01400000, 0x00010021, 0}}, 246},  // FFMA R246 = R34 * c[5][0] + R33
        {{{0xfff47321, 0x000100ff, 0x00000400, 0}}, 244},  // ALD R244:R245 = a[0x100]
        {{{0x1de97a20, 0x00c00900, 0x00410000, 0}}, 233},  // FMUL R233 = R29 * c[3][0x24]
        {{{0x14f37621, 0x01001000, 0x00010000, 0}}, 243},  // FADD R243 = R20 + c[4][0x40]
        {{{0x16ed7421, 0x3f800000, 0x00010100, 0}}, 237},  // FADD R237 = -R22 + 1.0 (bit 72 negates Ra)
        {{{0x22f67223, 0x00000023, 0x00000221, 0}}, 246},  // FFMA R246 = R34 * R35 + R33 (register form)
        {{{0x1de97220, 0x0000001e, 0x00400000, 0}}, 233},  // FMUL R233 = R29 * R30
        {{{0x14f37221, 0x00000015, 0x00010000, 0}}, 243},  // FADD R243 = R20 + R21
    }};
    const auto [word, destination] = forms[which];
    const std::array<Native, 3> input{{
        {{(4U << 24) | (16U << 16) | 0x78a4U, 5, 0x0f8e023f, 0}}, // UR16 = UR4 * 5: the reserve drops to R200
        word, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block, true);
    const auto f = [](u32 bits) { return std::bit_cast<float>(bits); };
    const auto bits = [](float value) { return std::bit_cast<u32>(value); };
    ScalarNativeMachine machine;
    for (u32 reg = 0; reg < 200; ++reg) machine.regs[reg] = bits(1.0f + static_cast<float>(reg) * 0.25f);
    machine.regs[216 + 4] = 1; // UR4
    for (u32 slot = 0; slot < 8; ++slot)
        for (u32 offset = 0; offset < 0x100; offset += 4)
            machine.constants[(u64{slot} << 32) | offset] = bits(0.5f + static_cast<float>(slot * 64 + offset / 4) * 0.125f);
    for (u32 attribute = 0; attribute < 256; ++attribute) machine.attributes[attribute] = 0xa000U + attribute;
    const auto before = machine.regs;
    const auto cb = [&](u32 slot, u32 offset) { return f(machine.constants.at((u64{slot} << 32) | offset)); };
    machine.Execute(block);
    const auto shadow = [&](u32 reg) { return machine.regs[256 + reg]; };
    switch (which) {
    case 0: REQUIRE(shadow(246) == bits(std::fma(f(before[34]), cb(5, 0), f(before[33])))); break;
    case 1:
        REQUIRE(shadow(244) == 0xa000U + 0x100 / 4);
        REQUIRE(shadow(245) == 0xa000U + 0x100 / 4 + 1);
        break;
    case 2: REQUIRE(shadow(233) == bits(f(before[29]) * cb(3, 0x24))); break;
    case 3: REQUIRE(shadow(243) == bits(f(before[20]) + cb(4, 0x40))); break;
    case 4: REQUIRE(shadow(237) == bits(1.0f - f(before[22]))); break;
    case 5: REQUIRE(shadow(246) == bits(std::fma(f(before[34]), f(before[35]), f(before[33])))); break;
    case 6: REQUIRE(shadow(233) == bits(f(before[29]) * f(before[30]))); break;
    default: REQUIRE(shadow(243) == bits(f(before[20]) + f(before[21]))); break;
    }
    (void)destination;
    for (u32 reg = 0; reg < 200; ++reg) REQUIRE(machine.regs[reg] == before[reg]);
}


// S15 A2: AST (the store side of ALD) naming source registers above the reserve. The words are the four forms the
// 2026-11-12 Ocarina dump refuses with "native register shadowing mode": a[0x70] from R232 and from R244 with 4 components,
// a[0x100] and a[0xf0] from R232 with 2, vertex RZ. The stored values must be the guest's (shadow bank) registers, and the
// registers below the reserve come back unchanged. A source that straddles a quartet boundary above the reserve is refused
// (S9-B1), as for ALD.
TEST_CASE("Native attribute stores shadow source registers above the reserve", "[native-shader]") {
    struct Form { Native word; u32 source, address, components; };
    const auto [word, source, address, components] = GENERATE(
        Form{{{0xff007322, 0x000070e8, 0x00000cff, 0}}, 232, 0x70, 4},
        Form{{{0xff007322, 0x000070f4, 0x00000cff, 0}}, 244, 0x70, 4},
        Form{{{0xff007322, 0x000100e8, 0x000004ff, 0}}, 232, 0x100, 2},
        Form{{{0xff007322, 0x0000f0e8, 0x000004ff, 0}}, 232, 0xf0, 2});
    // A UIMAD naming UR16 drops the reserve to R200, as in the Ocarina programs, so the sources are shadowed.
    const std::array<Native, 3> input{{
        {{(4U << 24) | (16U << 16) | 0x78a4U, 5, 0x0f8e023f, 0}}, word, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input, {}, true);
    INFO("source=R" << source << " error=" << lowered.error);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block, true);
    ScalarNativeMachine machine;
    for (u32 reg = 0; reg < 256; ++reg) {
        machine.regs[reg] = 0x1000U + reg;
        machine.regs[256 + reg] = 0xdead0000U + reg;
    }
    machine.regs[216 + 4] = 1; // UR4
    const auto before = machine.regs;
    machine.Execute(block);
    for (u32 component = 0; component < components; ++component) {
        INFO("component " << component);
        REQUIRE(machine.attributes.at(address / 4 + component) == 0xdead0000U + source + component);
    }
    // Only the components are stored, and the low registers the rewrite borrowed are restored.
    u32 stored{};
    for (const auto& [attribute, value] : machine.attributes) stored += attribute >= address / 4 && attribute < address / 4 + 4;
    REQUIRE(stored == components);
    for (u32 reg = 0; reg < 200; ++reg) REQUIRE(machine.regs[reg] == before[reg]);
    // R230..R233 crosses the quartet boundary at R232 above the reserve: refused, as ALD is.
    const std::array<Native, 3> crossing{{
        {{(4U << 24) | (16U << 16) | 0x78a4U, 5, 0x0f8e023f, 0}}, {{0xff007322, 0x000070e6, 0x00000cff, 0}}, VertexTransform.back()}};
    const auto refused = Shader::Ampere::LowerToMaxwell(crossing, {}, true);
    REQUIRE_FALSE(refused);
    REQUIRE(refused.error == "native register shadowing mode");
}

// M15 (docs/native-shader-gaps.md S16.20 and S16.21; Frizti/Fritchii b328477840): store data operands in bits 32-39 that
// the register forms do not cover. The ISBEWR of the Ocarina mesh programs stored R233..R252, inside the reserve, and
// the store read the lowering's own registers (scratch, saved predicates, uniform mirror) instead of the native value.
// With a UIMAD naming UR16 the reserve starts at R200: each reserved register must reach the emitted instruction as a
// borrowed low register, filled from the shadow bank (bank 1) before it, and the low-register form must stay exactly
// as it was (no copy). ISBERD's destination, refused before, is shadowed the same way.
TEST_CASE("Native store data registers above the reserve are shadowed", "[native-shader]") {
    struct Form {
        const char* name;
        Native high, low;
        u64 mask, match; // identifies the emitted instruction
        u32 shift;       // where it carries the operand
        u32 reg, low_reg;
    };
    const auto [name, high, low, mask, match, shift, reg, low_reg] = GENERATE(
        // ISBEWR.32.ATTR.O [R2 + 0x10], R240 (the S15.37 word with the Ocarina's reserved data register).
        Form{"ISBEWR", {{0x02007927, 0x000010f0, 0x0000b800, 0}}, {{0x02007927, 0x00001001, 0x0000b800, 0}},
             0xfff0000000000000ULL, 0xefc0000000000000ULL, 0, 240, 1},
        // The same store with its address in R244 too: Ra was refused before.
        Form{"ISBEWR address", {{0xf4007927, 0x000010f0, 0x0000b800, 0}}, {{0x02007927, 0x00001001, 0x0000b800, 0}},
             0xfff0000000000000ULL, 0xefc0000000000000ULL, 8, 244, 2},
        // ISBERD.32.ATTR.SKEW R240, [RZ]: the destination was refused before.
        Form{"ISBERD", {{0xfff07923, 0, 0x00007800, 0}}, {{0xff017923, 0, 0x00007800, 0}},
             0xfff0000000000000ULL, 0xefc0000000000000ULL, 0, 240, 1},
        // ATOMG.E.ADD [UR4], R240 into R1.
        Form{"ATOMG", {{0xff0179a8, 0x000000f0, 0x081ee144, 0}}, {{0xff0179a8, 0x00000003, 0x081ee144, 0}},
             0xfff0000000000000ULL, 0xed00000000000000ULL, 20, 240, 3},
        // RED.E.ADD.F32 [UR4], R240.
        Form{"RED", {{0xff00798e, 0x000000f0, 0x0c10e704, 0}}, {{0xff00798e, 0x00000001, 0x0c10e704, 0}},
             0xfff8000000000000ULL, 0xebf8000000000000ULL, 0, 240, 1},
        // STS [UR9 + 0x130], R240 (the store was refused before: "native shared register vector overlaps uniform state").
        Form{"STS", {{0xff007988, 0x000130f0, 0x08000809, 0}}, {{0xff007988, 0x00013020, 0x08000809, 0}},
             0xfff8000000000000ULL, 0xef58000000000000ULL, 0, 240, 32},
        // TXD.ARRAY_2D R4.., R4.., gradients R232..R235.
        Form{"TXD", {{0x04047b6c, 0xa08008e8, 0x001e0f06, 0}}, {{0x04047b6c, 0xa080080c, 0x001e0f06, 0}},
             0xff00000000000000ULL, 0xde00000000000000ULL, 20, 232, 12});
    INFO(name);
    const Native marker{{(4U << 24) | (16U << 16) | 0x78a4U, 5, 0x0f8e023f, 0}};
    const auto lower = [&](const Native& word) {
        const std::array<Native, 3> input{{marker, word, VertexTransform.back()}};
        auto lowered = Shader::Ampere::LowerToMaxwell(input, {}, true);
        INFO(lowered.error);
        REQUIRE(lowered);
        return std::vector<u64>(lowered.instructions.begin() + lowered.source_instruction_offsets[1],
                                lowered.instructions.begin() + lowered.source_instruction_offsets[2]);
    };
    const auto is_copy = [](u64 word) { return (word >> 44) == ((0x5c98000000000000ULL >> 44) | 10); };
    const auto shadowed = lower(high);
    const auto emitted = std::ranges::find_if(shadowed, [&](u64 word) { return (word & mask) == match; });
    REQUIRE(emitted != shadowed.end());
    const u32 borrowed = static_cast<u32>(*emitted >> shift) & 0xff;
    INFO("borrowed R" << borrowed);
    REQUIRE(borrowed < 200);
    REQUIRE(borrowed % 4 == reg % 4);
    // The native value is copied in before the instruction and the borrowed register is restored after it.
    REQUIRE(std::find(shadowed.begin(), emitted, Shader::Ampere::NativeRegisterCopy(0, borrowed, 1, reg)) != emitted);
    REQUIRE(std::find(emitted, shadowed.end(), Shader::Ampere::NativeRegisterCopy(0, borrowed, 2, borrowed)) !=
            shadowed.end());
    // The low-register form is not touched.
    const auto plain = lower(low);
    REQUIRE(std::ranges::none_of(plain, is_copy));
    const auto plain_emitted = std::ranges::find_if(plain, [&](u64 word) { return (word & mask) == match; });
    REQUIRE(plain_emitted != plain.end());
    REQUIRE((static_cast<u32>(*plain_emitted >> shift) & 0xff) == low_reg);
}

// S6: IADD3 naming registers above the reserve. 0x810 is the Ocarina word 98ce7810 (R206 = R152 + 0x20) that was refused with
// "register shadowing mode"; 0x210 is the register-source twin. A UIMAD naming UR16 drops the reserve to R200, so R206 and
// R210..R213 live in the shadow bank; distinct sources tell Ra, Rb and Rc apart and the registers below the reserve must
// come back unchanged.
TEST_CASE("Native IADD3 shadows registers above the reserve", "[native-shader]") {
    struct Form { u32 opcode, destination, a, b_or_immediate, c; };
    const std::array<Form, 5> forms{{
        {0x810, 206, 152, 0x20, 255},   // the log word
        {0x810, 206, 210, 0x20, 212},   // sources above the reserve, with a third addend
        {0x810, 152, 153, 0x7fffffff, 154}, // below the reserve, wraps: nothing to shadow
        {0x210, 206, 152, 153, 154},
        {0x210, 210, 211, 212, 213},
    }};
    const auto form = forms[GENERATE(0U, 1U, 2U, 3U, 4U)];
    const std::array<Native, 3> input{{
        {{(4U << 24) | (16U << 16) | 0x78a4U, 5, 0x0f8e023f, 0}}, // UR16 = UR4 * 5: the reserve drops to R200
        {{(form.a << 24) | (form.destination << 16) | form.opcode | 0x7000U, form.b_or_immediate,
          0x07ffe000U | form.c, 0x044fe200}},
        VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block, true);
    ScalarNativeMachine machine;
    for (u32 reg = 0; reg < 200; ++reg) machine.regs[reg] = 0x1000U * (reg + 1) + 0x111;
    for (u32 reg = 200; reg < 255; ++reg) machine.regs[256 + reg] = 0x01000000U * (reg % 7 + 1) + reg * 0x10001U;
    machine.regs[216 + 4] = 1; // UR4
    const auto before = machine.regs;
    const auto read = [&](u32 reg) { return reg == 255 ? 0U : reg >= 200 ? before[256 + reg] : before[reg]; };
    const u32 b = form.opcode == 0x810 ? form.b_or_immediate : read(form.b_or_immediate);
    const u32 expected = read(form.a) + b + read(form.c);
    machine.Execute(block);
    REQUIRE((form.destination >= 200 ? machine.regs[256 + form.destination] : machine.regs[form.destination]) == expected);
    for (u32 reg = 0; reg < 200; ++reg)
        if (reg != form.destination) REQUIRE(machine.regs[reg] == before[reg]);
    for (u32 reg = 200; reg < 255; ++reg)
        if (reg != form.destination) REQUIRE(machine.regs[256 + reg] == before[256 + reg]);
}

// S9 family 1: the compare sequence keeps the instruction's execution guard (the save/restore around it is unconditional by
// design, the compares and the PSETP are not). A false guard leaves every predicate as it was.
TEST_CASE("Native extended integer comparison accumulation retains its execution guard", "[native-shader]") {
    const u32 guard = GENERATE(3U, 11U, 7U); // P3, !P3, PT
    const u32 combine = GENERATE(0U, 2U);
    const bool second = GENERATE(false, true);
    const std::array<Native, 2> input{{
        {{0x0100020cU | (guard << 12), 2,
          0x100U | (5U << 12) | (combine << 10) | ((second ? 2U : 7U) << 20) | (1U << 23), 0}}, VertexTransform.back()}};
    for (u32 mask = 0; mask < 128; ++mask)
        for (const u32 hi_a : {0U, 7U})
            for (const u32 hi_b : {0U, 7U}) {
                ScalarNativeMachine machine;
                machine.regs[1] = hi_a;
                machine.regs[2] = hi_b;
                for (u32 p = 0; p < 7; ++p) machine.predicates[p] = (mask >> p) & 1;
                const auto before = machine.predicates;
                const bool value = guard == 7 ? true : (guard & 8) ? !before[guard & 7] : before[guard & 7];
                const bool extended = hi_a != hi_b || before[0]; // NE.EX with the low predicate P0 (bits 68-71 = 0)
                const bool pc = before[1];
                const auto fold = [&](bool x) { return combine == 0 ? (x && pc) : (x != pc); };
                auto expected = before;
                if (value) {
                    expected[0] = fold(extended);
                    if (second) expected[2] = fold(!extended);
                }
                ExecutePredicatedScalarNative(input, machine);
                INFO("guard=" << guard << " combine=" << combine << " second=" << second << " preds=" << mask);
                REQUIRE(machine.predicates == expected);
            }
}


// S9-B1 (review of S9 family 3): a multi-register operand that straddles a quartet boundary with a component above the
// reserve is refused ("native register shadowing mode"), because the shadow rewrite moves quartets independently and
// rebases only the first register. The probe is the reviewer's: UIMAD UR16 lowers the reserve to R200, vertex R196 keeps the
// first borrow away from R192, and an ALD at R207:R208 used to be accepted and emit ALD R195:R196 (clobbering the vertex
// register and leaving R208 stale). Accepted forms are checked by value.
TEST_CASE("Native attribute loads refuse shadow ranges that cross a quartet boundary", "[native-shader]") {
    struct Range { u32 first, components; bool accepted; u32 vertex = 196; };
    const auto [first, components, accepted, vertex] = GENERATE(
        Range{207, 2, false}, Range{206, 3, false}, Range{206, 4, false}, Range{205, 4, false}, Range{207, 3, false},
        Range{244, 2, true},  // control: R244:R245, one quartet
        Range{204, 2, true},  // inside quartet R204..R207
        Range{204, 4, true},  // exactly one quartet
        Range{205, 3, true},  // R205..R207
        Range{248, 4, true},  // another quartet
        Range{195, 2, true, 246}); // crosses R192..R195 / R196.. but entirely below the reserve; only the vertex is shadowed
    const std::array<Native, 3> input{{
        {{(4U << 24) | (16U << 16) | 0x78a4U, 5, 0x0f8e023f, 0}}, // UR16 = UR4 * 5: reserve drops to R200
        {{0xff007321U | (first << 16), (0x100U << 8) | vertex, (components - 1) << 10, 0}},
        VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input, {}, true);
    INFO("first=R" << first << " components=" << components << " error=" << lowered.error);
    REQUIRE(static_cast<bool>(lowered) == accepted);
    if (!accepted) {
        REQUIRE(lowered.error == "native register shadowing mode");
        return;
    }
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block, true);
    ScalarNativeMachine machine;
    for (u32 reg = 0; reg < 200; ++reg) machine.regs[reg] = 0x1000U + reg;
    machine.regs[vertex >= 200 ? 256 + vertex : vertex] = 0xc4;
    machine.regs[216 + 4] = 1; // UR4
    for (u32 attribute = 0; attribute < 256; ++attribute) machine.attributes[attribute] = 0xa000U + attribute;
    const auto before = machine.regs;
    machine.Execute(block);
    for (u32 component = 0; component < components; ++component) {
        const u32 reg = first + component;
        REQUIRE(machine.regs[reg >= 200 ? 256 + reg : reg] == 0xa000U + 0x100 / 4 + component);
    }
    for (u32 reg = 0; reg < 200; ++reg)
        if (reg < first || reg >= first + components) REQUIRE(machine.regs[reg] == before[reg]);
}


TEST_CASE("Native uniform-handle array sampling keeps layer x y operands and the uniform handle", "[native-shader]") {
    // Real word 18172f60 b0000821 089e01ff (Ocarina 1155bba200@2e0): dest R23, layer/x R24/R25, y R33, handle UR8, LZ.
    const u32 lod = GENERATE(0U, 1U);
    const u32 handle_ur = GENERATE(8U, 12U);
    const u32 mask = GENERATE(1U, 3U);
    const u32 dest = mask == 3 ? 22U : 23U;
    const std::array<Native, 2> input{{
        {{0x18002f60U | (dest << 16), 0xb0000021U | (handle_ur << 8),
          (0x081e01ffU & ~0xf00U) | (lod << 23) | (mask << 8), 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<std::pair<u32, u32>> copies;
    std::vector<u32> channels;
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BindlessImageSampleImplicitLod ||
            inst.GetOpcode() == IR::Opcode::BindlessImageSampleExplicitLod) {
            ++samples;
            REQUIRE(inst.GetOpcode() == (lod ? IR::Opcode::BindlessImageSampleExplicitLod
                                             : IR::Opcode::BindlessImageSampleImplicitLod));
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::ColorArray2D);
            REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{216 + handle_ur});
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(coords->GetOpcode() == IR::Opcode::CompositeConstructF32x3);
            // Maxwell ARRAY_2D keeps the layer in the first register as an integer; x and y follow it.
            for (u32 i = 0; i < 2; ++i)
                REQUIRE(coords->Arg(i).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{251 + i});
            const auto* layer = coords->Arg(2).Inst();
            REQUIRE(layer->GetOpcode() == IR::Opcode::ConvertF32U16);
            REQUIRE(layer->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{250});
            if (lod) REQUIRE(inst.Arg(2).F32() == 0.0f);
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
        if (inst.GetOpcode() == IR::Opcode::CompositeExtractF32x4) channels.push_back(inst.Arg(1).U32());
    }
    REQUIRE(samples == 1);
    // Layer first, then x, then y: three distinct sources land in R250..R252 in that order.
    REQUIRE(copies[0] == std::pair<u32, u32>{250, 24});
    REQUIRE(copies[1] == std::pair<u32, u32>{251, 25});
    REQUIRE(copies[2] == std::pair<u32, u32>{252, 33});
    REQUIRE(channels.size() == (mask == 3 ? 2U : 1U));
    REQUIRE(copies.back() == std::pair<u32, u32>{23U, mask == 3 ? 251U : 250U});
}

TEST_CASE("Native uniform-handle 3D sampling keeps x y z operands and the uniform handle", "[native-shader]") {
    // Real word 12067f60 50000417 0c9e0703 (PRAGMATA compute 1ae1c05100@7c0): dimension 2 (3D), x/y R18/R19, z R23,
    // handle UR4, LZ, RGB into R6, R7 and R3.
    const std::array<Native, 2> input{{{{0x12067f60, 0x50000417, 0x0c9e0703, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<std::pair<u32, u32>> copies;
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BindlessImageSampleExplicitLod) {
            ++samples;
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color3D);
            REQUIRE(inst.Arg(0).Inst()->Arg(0).Reg() == IR::Reg{216 + 4});
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(coords->GetOpcode() == IR::Opcode::CompositeConstructF32x3);
            for (u32 i = 0; i < 3; ++i)
                REQUIRE(coords->Arg(i).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{250 + i});
            REQUIRE(inst.Arg(2).F32() == 0.0f);
        }
        REQUIRE(inst.GetOpcode() != IR::Opcode::BindlessImageSampleImplicitLod);
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    // x and y from the aligned pair, z from Rb, then the three results to Rd, Rd + 1 and the second destination.
    const std::vector<std::pair<u32, u32>> expected{{250, 18}, {251, 19}, {252, 23}, {6, 250}, {7, 251}, {3, 252}};
    REQUIRE(copies == expected);
    // The (x, y) pair must be aligned, as for the cube form.
    auto odd = input;
    odd[0].words[0] = (odd[0].words[0] & 0x00ffffffU) | (19U << 24);
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(odd));
}

TEST_CASE("Native uniform-handle sampling refuses array operands beyond the reserve", "[native-shader]") {
    const u32 layer = GENERATE(223U, 255U);
    const std::array<Native, 2> input{{{{0x18172f60U | (layer << 24), 0xb0000821U, 0x089e01ff, 0}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE_FALSE(lowered);
}


TEST_CASE("Native FRND through a constant buffer keeps its bank offset rounding mode and operand modifiers", "[native-shader]") {
    // Real word 00077b07 01403000 00205000 (Ocarina 114fc8de00@100): R7 = FRND.FLOOR(c[5][0xc0]).
    const u32 mode = GENERATE(0U, 1U, 2U, 3U);
    const u32 bank = GENERATE(5U, 17U);
    const u32 offset = GENERATE(0xc0U, 0x4U);
    const u32 modifier = GENERATE(0U, 1U, 2U); // none, |abs| (bit 62), -neg (bit 63)
    const std::array<Native, 2> input{{
        {{0x00077b07, 0x00000000U | (offset << 6) | (bank << 22) | (modifier == 1 ? 1U << 30 : 0U) | (modifier == 2 ? 1U << 31 : 0U),
          0x00201000U | (mode << 14), 0}},
        VertexTransform.back(),
    }};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const std::array<IR::Opcode, 4> expected{IR::Opcode::FPRoundEven32, IR::Opcode::FPFloor32, IR::Opcode::FPCeil32,
                                             IR::Opcode::FPTrunc32};
    u32 rounds{}, loads{};
    std::vector<u32> writes;
    bool absolute{}, negate{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == expected[mode]) ++rounds;
        if (inst.GetOpcode() == IR::Opcode::GetCbufF32) {
            ++loads;
            REQUIRE(inst.Arg(0).U32() == bank);
            REQUIRE(inst.Arg(1).U32() == offset);
        }
        absolute |= inst.GetOpcode() == IR::Opcode::FPAbs32;
        negate |= inst.GetOpcode() == IR::Opcode::FPNeg32;
        if (inst.GetOpcode() == IR::Opcode::SetRegister) writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
    }
    REQUIRE(rounds == 1);
    REQUIRE(loads == 1);
    REQUIRE(absolute == (modifier == 1));
    REQUIRE(negate == (modifier == 2));
    REQUIRE(writes == std::vector<u32>{7});
}

TEST_CASE("Native FRND through a constant buffer refuses an unaligned address and an unknown format", "[native-shader]") {
    const u32 bad = GENERATE(0U, 1U, 2U);
    // 0: word offset not a multiple of 4; 1: not the F32 -> F32 format; 2: a high bit the FRnd row names and the form
    // does not take (84). Bit 86, which case 2 set before, is now refused earlier as a bit the row does not know
    // (S16.9 M14).
    const std::array<Native, 2> input{{
        {{0x00077b07, bad == 0 ? (0xc2U << 6) : (0xc0U << 6),
          bad == 1 ? 0x00005000U : bad == 2 ? 0x00305000U : 0x00205000U, 0}},
        VertexTransform.back(),
    }};
    REQUIRE(Shader::Ampere::LowerToMaxwell(input).error ==
            (bad == 0 ? "native constant buffer address" : "native floating round format"));
}


TEST_CASE("Native uniform register shifts keep direction wrap and the shifted word", "[native-shader]") {
    // Real words: 3f047299 00000005 08010604 (Ocarina 11495d9500@50: UR4 = high word of (UR4:0) << UR5) and
    // 05047899 0000000c 0800163f (11767bb700@240: UR4 = UR5 >> 12, high word RZ).
    const bool right = GENERATE(false, true);
    const bool wrap = GENERATE(false, true);
    const bool high_result = GENERATE(false, true);
    const u32 shift = GENERATE(0U, 1U, 5U, 31U, 32U, 40U);
    // Source UR6, shift amount UR5, destination UR4 (all distinct), the other word RZ.
    const u32 w0 = 0x00007299U | (4U << 16) | ((high_result ? 63U : 6U) << 24);
    const u32 w2 = 0x08000600U | (wrap ? 0x800U : 0U) | (right ? 0x1000U : 0U) | (high_result ? 0x10000U : 0U) |
                   (high_result ? 6U : 63U);
    const std::array<Native, 2> input{{{{w0, 5, w2, 0}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    if (right && wrap) {
        REQUIRE_FALSE(lowered); // a wrapped right shift has no Maxwell form
        return;
    }
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 value : {0U, 1U, 0x80000000U, 0xffffffffU, 0x12345678U}) {
        ScalarNativeMachine machine;
        machine.regs[222] = value;
        machine.regs[221] = shift;
        machine.regs[220] = 0xdeadbeefU;
        machine.Execute(block);
        const u32 amount = wrap ? shift & 31 : shift;
        const u32 expected = amount >= 32 ? 0U : right ? value >> amount : value << amount;
        REQUIRE(machine.regs[220] == expected);
        REQUIRE(machine.regs[222] == value);
    }
}

TEST_CASE("Native uniform immediate right shift of the low register leaves the zero high word out", "[native-shader]") {
    const u32 shift = GENERATE(0U, 1U, 12U, 31U, 32U);
    const std::array<Native, 2> input{{{{0x05047899, shift, 0x0800163f, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 value : {0U, 1U, 0x80000000U, 0xffffffffU, 0x12345678U}) {
        ScalarNativeMachine machine;
        machine.regs[221] = value;
        machine.Execute(block);
        REQUIRE(machine.regs[220] == (shift < 32 ? value >> shift : 0U)); // logical, not arithmetic
        REQUIRE(machine.regs[221] == value);
    }
}

TEST_CASE("Native uniform immediate right shift of the low register refuses amounts above 32 and RZ destinations", "[native-shader]") {
    const u32 bad = GENERATE(0U, 1U);
    const std::array<Native, 2> input{{{{bad == 1 ? 0x053f7899U : 0x05047899U, bad == 0 ? 33U : 12U, 0x0800163f, 0}}, VertexTransform.back()}};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}


TEST_CASE("Native global reduction adds its signed 24-bit byte offset to the pointer", "[native-shader]") {
    // Real words: ff00798e 00000409 0c10e704 and ff00798e 00000404 0c10e704 (Ocarina 11495dc900, 11495e1200):
    // RED.E.ADD.F32 [UR4+0x4], R9 / R4. Here the U32 type (0x0c10e104) makes the effect observable by value.
    const bool uniform = GENERATE(false, true);
    const s32 offset = GENERATE(0, 4, -4, 0x7ffff, -0x80000);
    const u32 w0 = uniform ? 0xff00798eU : 0x0200798eU; // register form: pointer R2:R3
    const u32 w1 = 0U | ((static_cast<u32>(offset) & 0xffffffU) << 8);
    const u32 w2 = uniform ? 0x0c10e104U : 0x0010e100U;
    const std::array<Native, 2> input{{{{w0, w1, w2, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const u64 pointer = 0x2100001000ULL;
    ScalarNativeMachine machine;
    if (uniform) { machine.regs[220] = static_cast<u32>(pointer); machine.regs[221] = static_cast<u32>(pointer >> 32); }
    else { machine.regs[2] = static_cast<u32>(pointer); machine.regs[3] = static_cast<u32>(pointer >> 32); }
    machine.regs[0] = 17;
    const u64 target = pointer + static_cast<s64>(offset);
    // Decoy cells where a wrong offset (dropped, unsigned, truncated) would land: they must stay untouched, and an
    // atomic on an unseeded address would throw instead of failing the comparison.
    std::unordered_map<u64, u32> expected;
    for (const u64 decoy : {pointer, pointer + (static_cast<u32>(offset) & 0x7ffffU), pointer + (static_cast<u32>(offset) & 0xfffffU),
                            pointer + (static_cast<u32>(offset) & 0xffffffU)}) {
        machine.global[decoy] = 5;
        expected[decoy] = 5;
    }
    machine.global[target] = 5;
    expected[target] = 22;
    machine.Execute(block);
    REQUIRE(machine.global == expected);
}

TEST_CASE("Native global reduction refuses an offset outside the 20 signed bits Maxwell keeps", "[native-shader]") {
    const s32 offset = GENERATE(0x80000, -0x80001, 0x7fffff);
    const std::array<Native, 2> input{{{{0xff00798eU, (static_cast<u32>(offset) & 0xffffffU) << 8, 0x0c10e104U, 0}}, VertexTransform.back()}};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}

TEST_CASE("Native global F32 reduction with an offset lowers to one atomic add on the offset pointer", "[native-shader]") {
    const u32 data = GENERATE(9U, 4U); // the two real words differ only in the data register
    const std::array<Native, 2> input{{{{0xff00798eU, 0x00000400U | data, 0x0c10e704U, 0}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 atomics{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::GlobalAtomicAddF32) ++atomics;
    }
    REQUIRE(atomics == 1);
}


TEST_CASE("Native texel fetch with texel offsets keeps the coordinate pair and the offset register", "[native-shader]") {
    // Real word 04047b66 30000c02 049e18ff (Ocarina 114946e800@1f0): R4 = TLD.LZ.AOFFI (R4, R5), offsets in R2.
    const u32 coordinates = GENERATE(4U, 8U);
    const u32 offset_register = GENERATE(2U, 11U);
    const std::array<Native, 2> input{{{{0x00047b66U | (coordinates << 24), 0x30000c00U | offset_register, 0x049e18ffU, 0}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 fetches{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() != IR::Opcode::BoundImageFetch) continue;
        ++fetches;
        REQUIRE(inst.Flags<IR::TextureInstInfo>().type == Shader::TextureType::Color2D);
        const auto* coords = inst.Arg(1).Inst();
        REQUIRE(coords->GetOpcode() == IR::Opcode::CompositeConstructU32x2);
        REQUIRE(coords->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{coordinates});
        REQUIRE(coords->Arg(1).Inst()->Arg(0).Reg() == IR::Reg{coordinates + 1});
        const auto* offsets = inst.Arg(2).Inst();
        REQUIRE(offsets->GetOpcode() == IR::Opcode::CompositeConstructU32x2);
        for (u32 i = 0; i < 2; ++i) {
            const auto* field = offsets->Arg(i).Inst();
            REQUIRE(field->GetOpcode() == IR::Opcode::BitFieldSExtract);
            REQUIRE(field->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{offset_register});
            REQUIRE(field->Arg(1).U32() == i * 4);
            REQUIRE(field->Arg(2).U32() == 4);
        }
    }
    REQUIRE(fetches == 1);
}

TEST_CASE("Native texel fetch with texel offsets refuses what TLDS cannot encode", "[native-shader]") {
    const u32 bad = GENERATE(0U, 1U, 2U);
    // 0: odd coordinate register; 1: no offset register (RZ is not an offset source); 2: 1D texture with offsets.
    const std::array<Native, 2> input{{{{bad == 0 ? 0x05047b66U : 0x04047b66U, bad == 1 ? 0x300000ffU : bad == 2 ? 0x10000c02U : 0x30000c02U, 0x049e18ffU, 0}}, VertexTransform.back()}};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}


// Follows the first argument of a single-input IR chain (bit casts, conversions) down to the register read, if any.
static const IR::Inst* RegisterRead(IR::Value value) {
    for (u32 depth = 0; depth < 6 && !value.IsImmediate(); ++depth) {
        const IR::Inst* inst = value.InstRecursive();
        if (inst->GetOpcode() == IR::Opcode::GetRegister) return inst;
        if (inst->NumArgs() == 0) return nullptr;
        value = inst->Arg(0);
    }
    return nullptr;
}


TEST_CASE("Native gather with a depth reference keeps coordinates reference component and split results", "[native-shader]") {
    // Real word 180c7b63 30800e1c 001e4f0e (Ocarina 11496d8200@1650): coordinates R24/R25, reference R28, split R12/R13 + R14/R15.
    const u32 component = GENERATE(0U, 3U);
    const u32 reference = GENERATE(28U, 40U);
    const std::array<Native, 2> input{{{{0x180c7b63, 0x30800e00U | reference, 0x001e4f0eU | (component << 23), 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<std::pair<u32, u32>> copies;
    u32 gathers{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageGatherDref) {
            ++gathers;
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color2D);
            REQUIRE(inst.Flags<IR::TextureInstInfo>().gather_component.Value() == component);
            const IR::Inst* value = RegisterRead(inst.Arg(4));
            REQUIRE(value != nullptr);
            REQUIRE(value->Arg(0).Reg() == IR::Reg{246});
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    }
    REQUIRE(gathers == 1);
    REQUIRE(copies == std::vector<std::pair<u32, u32>>{{250, 24}, {251, 25}, {246, reference}, {12, 250}, {13, 251}, {14, 252}, {15, 253}});
}

TEST_CASE("Native gather with per-pixel offsets and half results packs pairs in the destinations", "[native-shader]") {
    // Real word 0a0c7b63 30003000 001eaf0d (Ocarina 1148dd5300@340): offsets R0/R1, results packed into R12 and R13.
    const u32 offsets = GENERATE(0U, 6U);
    const std::array<Native, 2> input{{{{0x0a0c7b63, 0x30003000U | offsets, 0x001eaf0dU, 0}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    // Each pair is two F2F (first value to R246, second to R247) and one ISCADD with the second value in the high half.
    std::vector<std::pair<u32, u32>> narrowing;
    std::vector<std::array<u32, 4>> packs;
    for (const u64 word : lowered.instructions) {
        if ((word >> 48) == 0x5ca8) narrowing.emplace_back(word & 0xff, (word >> 20) & 0xff);
        if ((word >> 48) == 0x5c18 && (word & 0xff) != 250) packs.push_back({static_cast<u32>(word & 0xff), static_cast<u32>((word >> 8) & 0xff), static_cast<u32>((word >> 20) & 0xff), static_cast<u32>((word >> 39) & 0x1f)});
    }
    REQUIRE(narrowing == std::vector<std::pair<u32, u32>>{{246, 250}, {247, 251}, {246, 252}, {247, 253}});
    REQUIRE(packs == std::vector<std::array<u32, 4>>{{12, 247, 246, 16}, {13, 247, 246, 16}});
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<std::pair<u32, u32>> copies;
    std::vector<u32> writes;
    u32 gathers{};
    std::set<u32> narrowed;
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageGather) {
            ++gathers;
            REQUIRE(inst.Arg(2).Inst() != nullptr); // first per-pixel offset
            REQUIRE(inst.Arg(3).Inst() != nullptr); // second per-pixel offset
        }
        if (inst.GetOpcode() == IR::Opcode::ConvertF16F32) {
            const IR::Inst* value = RegisterRead(inst.Arg(0));
            if (value) narrowed.insert(static_cast<u32>(value->Arg(0).Reg()));
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister) writes.push_back(static_cast<u32>(inst.Arg(0).Reg()));
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    }
    REQUIRE(gathers == 1);
    REQUIRE(narrowed == std::set<u32>{250, 251, 252, 253}); // each component narrowed from the scratch results
    REQUIRE(copies.size() >= 4);
    REQUIRE(copies[0] == std::pair<u32, u32>{250, 10});
    REQUIRE(copies[1] == std::pair<u32, u32>{251, 11});
    REQUIRE(copies[2] == std::pair<u32, u32>{246, offsets});
    REQUIRE(copies[3] == std::pair<u32, u32>{247, offsets + 1});
    REQUIRE(std::count(writes.begin(), writes.end(), 12U) == 1);
    REQUIRE(std::count(writes.begin(), writes.end(), 13U) == 1);
}

TEST_CASE("Native gather with offsets or half results refuses what TLD4 cannot encode", "[native-shader]") {
    const u32 bad = GENERATE(0U, 1U, 2U, 3U);
    // 0: offset mode 3; 1: offsets without a source register; 2: half results into one register but four components;
    // 3: half results of a 2D array.
    std::array<Native, 2> input{{{{0x0a0c7b63, 0x30003000, 0x001eaf0dU, 0}}, VertexTransform.back()}};
    if (bad == 0) input[0].words[2] = 0x001e3f0dU;
    if (bad == 1) input[0].words[1] = 0x300030ffU;
    if (bad == 2) input[0].words[2] = 0x001e8fffU;
    if (bad == 3) input[0].words[1] = 0xb0003000U;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}


TEST_CASE("Native warp signed minimum and maximum order lanes as signed values", "[native-shader]") {
    // Real word 000573c4 00000000 00010200 (Ocarina 114946e800@260): REDUX.MIN.S32 UR5 = min over the active lanes of R5... of R0.
    const bool maximum = GENERATE(false, true);
    const std::array<Native, 2> input{{{{0x030573c4, 0, maximum ? 0x00014200U : 0x00010200U, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 active : {1U, 0x80000000U, 0x80000001U, 0x55555555U, 0xaaaaaaaaU, 0xffffffffU}) {
        std::array<std::array<u32, IR::NUM_REGS>, 32> registers{};
        std::array<std::array<bool, 7>, 32> predicates{};
        s32 reduced = maximum ? std::numeric_limits<s32>::min() : std::numeric_limits<s32>::max();
        for (u32 lane = 0; lane < 32; ++lane) {
            // Both signs and magnitudes, so a signed and an unsigned ordering disagree on most pairs.
            registers[lane][3] = (lane * 0x9e3779b9U) ^ ((lane & 1) ? 0x80000000U : 0U);
            registers[lane][221] = 0xcafebeef;
            if (active & (1U << lane)) {
                const s32 value = static_cast<s32>(registers[lane][3]);
                reduced = maximum ? std::max(reduced, value) : std::min(reduced, value);
            }
            for (u32 p = 0; p < 7; ++p) predicates[lane][p] = ((lane + p) & 1) != 0;
        }
        const auto original = predicates;
        ExecuteNativeWarp(block, active, registers, predicates);
        REQUIRE(predicates == original);
        for (u32 lane = 0; lane < 32; ++lane)
            REQUIRE(registers[lane][221] == ((active & (1U << lane)) ? static_cast<u32>(reduced) : 0xcafebeefU));
    }
}

TEST_CASE("Native warp signed ordering stays refused for sum and OR", "[native-shader]") {
    const u32 mode = GENERATE(0xc000U, 0x4000U);
    const std::array<Native, 2> input{{{{0x030573c4, 0, mode | 0x200U, 0}}, VertexTransform.back()}};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}


TEST_CASE("Native packed half predicates apply the compare operation encoded in the word", "[native-shader]") {
    // Real word 0f007434 2e662e66 03904000 (Ocarina 1148db9400@a20): HSETP2.GT.AND P0, P1 = R15.H0 > 0.1, R15.H1 > 0.1.
    // Compare numbering as Maxwell's: 1 LT, 2 EQ, 3 LE, 4 GT, 5 NE, 6 GE, 9 LTU, 10 EQU, 11 LEU, 12 GTU, 13 NEU, 14 GEU.
    const u32 compare = GENERATE(1U, 2U, 3U, 4U, 5U, 6U, 9U, 10U, 11U, 12U, 13U, 14U);
    const std::array<Native, 2> input{{{{0x0f007434, 0x2e662e66, 0x03800000U | (compare << 12) | (0U << 17) | (1U << 20), 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const std::array<u16, 9> halves{0, 0x8000, 0x2e65, 0x2e66, 0x2e67, 0x7c00, 0xfc00, 0x7e01, 0xfe01};
    const float threshold = DecodeTestHalf(0x2e66);
    const auto test = [&](u16 value) {
        const float x = DecodeTestHalf(value);
        const bool unordered = std::isnan(x);
        switch (compare) {
        case 1: return !unordered && x < threshold;
        case 2: return !unordered && x == threshold;
        case 3: return !unordered && x <= threshold;
        case 4: return !unordered && x > threshold;
        case 5: return !unordered && x != threshold;
        case 6: return !unordered && x >= threshold;
        case 9: return unordered || x < threshold;
        case 10: return unordered || x == threshold;
        case 11: return unordered || x <= threshold;
        case 12: return unordered || x > threshold;
        case 13: return unordered || x != threshold;
        default: return unordered || x >= threshold;
        }
    };
    for (u16 low : halves) for (u16 high : halves) {
        ScalarNativeMachine machine;
        machine.regs.fill(0x12345678);
        machine.regs[15] = low | (u32{high} << 16);
        machine.predicates = {true, true, true, false, true, false, true};
        const auto original = machine.regs;
        auto expected = machine.predicates;
        expected[0] = test(low);
        expected[1] = test(high);
        machine.Execute(block);
        REQUIRE(machine.predicates == expected);
        for (u32 reg = 0; reg < 240; ++reg) REQUIRE(machine.regs[reg] == original[reg]);
    }
}


TEST_CASE("Native wide global stores of RZ write zero words and nothing else", "[native-shader]") {
    // Real word 00007386 000000ff 0010ad00 (Ocarina 11493a4b00@160): STG.E.128 [R0.64], RZ.
    const u32 width = GENERATE(4U, 5U, 6U);
    const s32 displacement = GENERATE(0, 16, -32);
    const std::array<Native, 2> input{{{{0x00007386, 0xffU | ((static_cast<u32>(displacement) & 0xffffffU) << 8),
                                          0x0010a100U | (width << 9), 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const u32 words = 1U << (width - 4);
    ScalarNativeMachine machine;
    machine.regs.fill(0x12345678);
    machine.regs[0] = 0x00001000; machine.regs[1] = 0x21;
    const auto before = machine.regs;
    machine.Execute(block);
    const u64 base = 0x2100001000ULL + static_cast<s64>(displacement);
    REQUIRE(machine.global.size() == words);
    for (u32 i = 0; i < words; ++i) REQUIRE(machine.global.at(base + i * 4) == 0U);
    for (u32 reg = 0; reg < 240; ++reg) REQUIRE(machine.regs[reg] == before[reg]); // no scratch zero-fill leaks into guest registers
}

TEST_CASE("Native wide global stores keep refusing misaligned data registers", "[native-shader]") {
    const u32 width = GENERATE(5U, 6U);
    const std::array<Native, 2> input{{{{0x00007386, 3, 0x0010a100U | (width << 9), 0}}, VertexTransform.back()}};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}


TEST_CASE("Native register shadowing covers FSEL immediate, high multiply immediate and register-pair LDG", "[native-shader]") {
    // Real words (each rejected with "register shadowing mode" before): 92eb7808 3f800000 05800000 (FSEL R235 = !P3 ? R146 : 1.0f),
    // d0017827 38e38e39 078e00ff (R1 = high(R208 * 0x38e38e39)), e4e47381 00000000 001ead00 (LDG.128 R228..R231, [R228.64]).
    // UR16 lowers the program's reserve to R200, so R208 and R228 live in the shadow bank (slot register + 256).
    const auto slot = [](u32 r) { return r >= 200 && r < 255 ? r + 256 : r; };
    // Guest registers are raw R0..R199 and the shadow slots (R200..R254 + 256); the uniform mirrors (UR16 is written by the
    // leading word) and the lowering's scratch registers sit in between and are not guest state.
    const auto untouched = [](u32 r) { return r < 200 || (r >= 456 && r < 511); };
    const auto program = [](Native word) {
        return std::array<Native, 3>{{{{0x041078a4, 5, 0x0f8e023f, 0}}, word, VertexTransform.back()}};
    };
    SECTION("FSEL with an immediate") {
        const bool predicate = GENERATE(false, true);
        const u32 value = GENERATE(0x40490fdbU, 0x80000000U);
        const auto input = program({{0x92eb7808, 0x3f800000, 0x05800000, 0}});
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block, true);
        ScalarNativeMachine machine;
        for (u32 r = 0; r < IR::NUM_REGS; ++r) machine.regs[r] = r * 0x10101U + 0x1234U;
        machine.regs[slot(146)] = value;
        machine.predicates[3] = predicate;
        const auto before = machine.regs;
        machine.Execute(block);
        REQUIRE(machine.regs[slot(235)] == (predicate ? 0x3f800000U : value)); // bit 90 negates P3
        for (u32 r = 0; r < IR::NUM_REGS; ++r) if (r != slot(235) && untouched(r)) REQUIRE(machine.regs[r] == before[r]);
    }
    SECTION("high multiply with an immediate") {
        const u32 value = GENERATE(0U, 1U, 0x38e38e39U, 0x80000000U, 0xffffffffU);
        const auto input = program({{0xd0017827, 0x38e38e39, 0x078e00ff, 0}});
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block, true);
        ScalarNativeMachine machine;
        for (u32 r = 0; r < IR::NUM_REGS; ++r) machine.regs[r] = r * 0x10101U + 0x1234U;
        machine.regs[slot(208)] = value;
        const auto before = machine.regs;
        machine.Execute(block);
        REQUIRE(machine.regs[1] == static_cast<u32>((u64{value} * 0x38e38e39U) >> 32));
        for (u32 r = 0; r < IR::NUM_REGS; ++r) if (r != 1 && untouched(r)) REQUIRE(machine.regs[r] == before[r]);
    }
    SECTION("LDG through a register address pair above the reserve") {
        const u32 width = GENERATE(4U, 5U);
        const auto input = program({{0xe4e47381, 0, 0x001e8100U | (width << 9), 0}});
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block, true);
        ScalarNativeMachine machine;
        for (u32 r = 0; r < IR::NUM_REGS; ++r) machine.regs[r] = r * 0x10101U + 0x1234U;
        machine.regs[slot(228)] = 0x00002000; machine.regs[slot(229)] = 0x21;
        machine.global[0x2100002000ULL] = 0xaaaa0001U;
        machine.global[0x2100002004ULL] = 0xbbbb0002U;
        const auto before = machine.regs;
        machine.Execute(block);
        REQUIRE(machine.regs[slot(228)] == 0xaaaa0001U);
        REQUIRE(machine.regs[slot(229)] == (width == 5 ? 0xbbbb0002U : before[slot(229)]));
        for (u32 r = 0; r < IR::NUM_REGS; ++r) if (r != slot(228) && r != slot(229) && untouched(r)) REQUIRE(machine.regs[r] == before[r]);
    }
    SECTION("the 128-bit LDG word itself") {
        const auto input = program({{0xe4e47381, 0, 0x001ead00, 0}});
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block, true);
        u32 loads{};
        for (const auto& inst : block.Instructions()) loads += inst.GetOpcode() == IR::Opcode::LoadGlobal128;
        REQUIRE(loads == 1);
    }
    SECTION("no spills: the same words stay refused, as for the other shadowed forms") {
        for (const Native word : {Native{{0x92eb7808, 0x3f800000, 0x05800000, 0}}, Native{{0xd0017827, 0x38e38e39, 0x078e00ff, 0}},
                                  Native{{0xe4e47381, 0, 0x001ead00, 0}}}) {
            const auto input = program(word);
            REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input, {}, false));
        }
    }
}


TEST_CASE("Native packed half predicates combine with an input predicate, a combine operation and H_AND", "[native-shader]") {
    // Real word 0f007434 2e662e66 00f44820 (Ocarina 1148db9400@a30): HSETP2.GT.OR P2, PT = R15.H0_H0 > imm, P1.
    const u32 combine = GENERATE(0U, 1U, 2U);        // AND, OR, XOR
    const bool h_and = GENERATE(false, true);
    const bool negate_input = GENERATE(false, true);
    const std::array<Native, 2> input{{{{0x0f007434, 0x30002e66U,
        0x00004800U | (combine << 5) | (u32{h_and} << 7) | (2U << 17) | (3U << 20) | (1U << 23) | (u32{negate_input} << 26), 0}},
        VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    const float low_threshold = DecodeTestHalf(0x2e66), high_threshold = DecodeTestHalf(0x3000);
    const auto greater = [](u16 value, float threshold) {
        const float x = DecodeTestHalf(value);
        return !std::isnan(x) && x > threshold;
    };
    for (u16 low : {u16{0}, u16{0x2e67}, u16{0x3001}, u16{0x7e01}}) for (bool input_predicate : {false, true}) {
        ScalarNativeMachine machine;
        machine.regs.fill(0x12345678);
        machine.regs[15] = low | (u32{0x0001} << 16); // swizzle H0_H0: the high half is not read
        machine.predicates = {true, input_predicate, true, true, true, false, true};
        auto expected = machine.predicates;
        const bool pred = input_predicate != negate_input;
        const auto outputs = HalfPredicateOracle(greater(low, low_threshold),greater(low, high_threshold),pred,h_and,combine);
        expected[2] = outputs.first;
        expected[3] = outputs.second;
        machine.Execute(block);
        REQUIRE(machine.predicates == expected);
    }
}


TEST_CASE("Native packed half predicates still refuse operand modifiers and reserved fields", "[native-shader]") {
    const u32 bad = GENERATE(0U, 1U, 2U, 3U, 4U);
    // 0: bits 64-68 (a dead field); 1: A negate (72); 2: A abs (73); 3: an A swizzle the form does not take (74); 4: FTZ
    // (80). Case 3 set a destination (16) before, which is now refused earlier as a bit the HSetP2 row does not know
    // (S16.9 M14).
    std::array<Native, 2> input{{{{0x0f007434, 0x2e662e66, 0x00f44820, 0}}, VertexTransform.back()}};
    REQUIRE(Shader::Ampere::LowerToMaxwell(input));
    if (bad == 0) input[0].words[2] |= 1U;
    if (bad == 1) input[0].words[2] |= 1U << 8;
    if (bad == 2) input[0].words[2] |= 1U << 9;
    if (bad == 3) input[0].words[2] |= 1U << 10;
    if (bad == 4) input[0].words[2] |= 1U << 16;
    REQUIRE(Shader::Ampere::LowerToMaxwell(input).error == "native packed half predicate mode");
}


TEST_CASE("Native uniform global reduction keeps its operation field", "[native-shader]") {
    // Real word ff00098e 00000001 0c90e304 (Ocarina 114946e800@290) is RED.E.MIN.S32 [UR4], R1: operation 1 in bits 87-89.
    const u32 operation = GENERATE(0U, 1U, 2U);
    const std::array<Native, 2> input{{{{0xff00798eU, 0, 0x0c10e104U | (operation << 23), 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[220] = 0x1000; machine.regs[221] = 0x21; machine.regs[0] = 17;
    machine.global[0x2100001000ULL] = 20;
    machine.Execute(block);
    REQUIRE(machine.global.at(0x2100001000ULL) == (operation == 0 ? 37U : operation == 1 ? 17U : 20U));
}

TEST_CASE("Native uniform signed reduction lowers to an S32 atomic minimum", "[native-shader]") {
    const std::array<Native, 2> input{{{{0xff00098eU, 0x00000001, 0x0c90e304U, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 atomics{};
    for (const auto& inst : block.Instructions()) atomics += inst.GetOpcode() == IR::Opcode::GlobalAtomicSMin32;
    REQUIRE(atomics == 1);
}


TEST_CASE("Native register shadowing covers IABS, S2R, SEL immediate and register IMAD", "[native-shader]") {
    // Real words: 001a7213 000000ce 00000000 (R26 = |R206|), 00c87919 00000000 00000000 (R200 = SR_LANEID),
    // ffd27807 00000001 07000000 (R210 = !P6 ? RZ : 1), d2ac7224 000000ac 078e02ff (R172 = R210 * R172 + RZ).
    const auto slot = [](u32 r) { return r >= 200 && r < 255 ? r + 256 : r; };
    const auto untouched = [](u32 r) { return r < 200 || (r >= 456 && r < 511); };
    const auto program = [](Native word) {
        return std::array<Native, 3>{{{{0x041078a4, 5, 0x0f8e023f, 0}}, word, VertexTransform.back()}};
    };
    const auto machine_for = [&]() {
        ScalarNativeMachine machine;
        for (u32 r = 0; r < IR::NUM_REGS; ++r) machine.regs[r] = r * 0x10101U + 0x1234U;
        return machine;
    };
    SECTION("IABS") {
        const u32 value = GENERATE(0U, 5U, 0xfffffffbU, 0x80000000U, 0x7fffffffU);
        const auto input = program({{0x001a7213, 0x000000ce, 0, 0}});
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block, true);
        auto machine = machine_for();
        machine.regs[slot(206)] = value;
        const auto before = machine.regs;
        machine.Execute(block);
        REQUIRE(machine.regs[26] == (static_cast<s32>(value) < 0 && value != 0x80000000U ? 0U - value : value));
        for (u32 r = 0; r < IR::NUM_REGS; ++r) if (r != 26 && untouched(r)) REQUIRE(machine.regs[r] == before[r]);
    }
    SECTION("S2R into the shadow bank") {
        const auto input = program({{0x00c87919, 0, 0, 0}});
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block, true);
        u32 reads{};
        for (const auto& inst : block.Instructions()) reads += inst.GetOpcode() == IR::Opcode::LaneId;
        REQUIRE(reads == 1);
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input, {}, false)); // no shadow bank without spills
    }
    SECTION("SEL with an immediate") {
        const bool p6 = GENERATE(false, true);
        const auto input = program({{0xffd27807, 1, 0x07000000, 0}});
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block, true);
        auto machine = machine_for();
        machine.predicates[6] = p6;
        const auto before = machine.regs;
        machine.Execute(block);
        REQUIRE(machine.regs[slot(210)] == (p6 ? 1U : 0U)); // bit 90 negates P6: !P6 selects RZ, P6 the immediate
        for (u32 r = 0; r < IR::NUM_REGS; ++r) if (r != slot(210) && untouched(r)) REQUIRE(machine.regs[r] == before[r]);
    }
    SECTION("register IMAD") {
        const u32 a = GENERATE(0U, 3U, 0xffffffffU, 0x10001U);
        const auto input = program({{0xd2ac7224, 0xac, 0x078e02ff, 0}});
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block, true);
        auto machine = machine_for();
        machine.regs[slot(210)] = a;
        const u32 b = machine.regs[172];
        const auto before = machine.regs;
        machine.Execute(block);
        REQUIRE(machine.regs[172] == a * b);
        REQUIRE(machine.regs[slot(210)] == a);
        for (u32 r = 0; r < IR::NUM_REGS; ++r) if (r != 172 && untouched(r)) REQUIRE(machine.regs[r] == before[r]);
    }
}


TEST_CASE("Native LOP3 with a predicate output keeps the table, the three sources and P = (result != 0)", "[native-shader]") {
    // Real word 06087212 000000ff 0780fa07 (Ocarina 1148db9400@1750): R8 = LUT 0xfa(R6, RZ, R7), P0 = (R8 != 0).
    const u32 lut = GENERATE(0xfaU, 0x96U, 0x1eU);
    const u32 predicate_out = GENERATE(0U, 3U, 7U); // 7 is PT: no output
    const std::array<Native, 2> input{{{{0x06087212, 0x00000002, 0x07800007U | (lut << 8) | (predicate_out << 17), 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (const u32 a : {0U, 0x0f0f0f0fU, 0xffffffffU}) for (const u32 b : {0U, 0x33333333U, 0xffffffffU}) for (const u32 c : {0U, 0x55555555U, 0xffffffffU}) {
        ScalarNativeMachine machine;
        machine.regs.fill(0x12345678);
        machine.regs[6] = a; machine.regs[2] = b; machine.regs[7] = c;
        machine.predicates = {true, true, true, false, true, true, true};
        auto expected = machine.predicates;
        u32 result = 0;
        for (u32 bit = 0; bit < 32; ++bit) {
            const u32 index = (((a >> bit) & 1) << 2) | (((b >> bit) & 1) << 1) | ((c >> bit) & 1);
            result |= ((lut >> index) & 1) << bit; // table bit order: A=0xf0, B=0xcc, C=0xaa
        }
        if (predicate_out != 7) expected[predicate_out] = result != 0;
        machine.Execute(block);
        REQUIRE(machine.regs[8] == result);
        REQUIRE(machine.predicates == expected);
    }
}


TEST_CASE("Native 3D explicit-LOD sample with texel offsets gathers coordinates LOD and offsets", "[native-shader]") {
    // ISA reference: Mesa NAK 06751eb48c6e9cd361721663f79886b4a5825a00, non-scalar src0=coordinates/src1=metadata.
    // Real word 10047b60 40800814 019e11ff (Ocarina 11486f9600@190): Ra=R16, Rb=R20, scalar bit 60 clear.
    // LOD is R20 and offsets R21. Ra+3 (R19) is not part of this instruction's source vectors.
    const u32 a = GENERATE(16U, 40U);
    const u32 b = a + 4;
    const std::array<Native, 2> input{{{{0x00047b60U | (a << 24), 0x40800800U | b, 0x019e11ffU, 0}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(input);
    REQUIRE(lowered);
    REQUIRE(lowered.required_texture_buffer == 2);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<std::pair<u32, u32>> copies;
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageSampleExplicitLod) {
            ++samples;
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color3D);
            const auto* coords = inst.Arg(1).Inst();
            REQUIRE(coords->GetOpcode() == IR::Opcode::CompositeConstructF32x3);
            for (u32 i = 0; i < 3; ++i)
                REQUIRE(RegisterRead(coords->Arg(i))->Arg(0).Reg() == IR::Reg{250 + i});
            REQUIRE(RegisterRead(inst.Arg(2))->Arg(0).Reg() == IR::Reg{246}); // the LOD
            const auto* offsets = inst.Arg(3).Inst();
            REQUIRE(offsets->GetOpcode() == IR::Opcode::CompositeConstructU32x3);
            for (u32 i = 0; i < 3; ++i) {
                const auto* field = offsets->Arg(i).Inst();
                REQUIRE(field->GetOpcode() == IR::Opcode::BitFieldSExtract);
                REQUIRE(field->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{247});
                REQUIRE(field->Arg(1).U32() == i * 4);
            }
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    REQUIRE(copies.size() >= 6);
    REQUIRE(copies[0] == std::pair<u32, u32>{250, a});
    REQUIRE(copies[1] == std::pair<u32, u32>{251, a + 1});
    REQUIRE(copies[2] == std::pair<u32, u32>{252, a + 2});
    REQUIRE(copies[3] == std::pair<u32, u32>{246, b});
    REQUIRE(copies[4] == std::pair<u32, u32>{247, b + 1});
    REQUIRE(copies[5] == std::pair<u32, u32>{4, 250});
}

TEST_CASE("Native general texture sample refuses unproven layouts and registers in the scratch area", "[native-shader]") {
    const u32 bad = GENERATE(0U, 1U, 2U, 3U);
    // 0: bit 60 clear with four values only; 1: Ra range reaching the scratch registers; 2: half results; 3: dimension 6.
    std::array<Native, 2> input{{{{0x10047b60, 0x40800814, 0x019e11ffU, 0}}, VertexTransform.back()}};
    if (bad == 0) input[0].words[2] = 0x019e01ffU;   // no offsets: five values become four, still unpacked
    if (bad == 1) input[0].words[0] = 0x10047b60U | (244U << 24);
    if (bad == 2) input[0].words[2] |= 1U << 15;
    if (bad == 3) input[0].words[1] = (input[0].words[1] & 0x1fffffffU) | (6U << 29);
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}

TEST_CASE("Native 3D explicit-LOD sample without offsets keeps the packed x y | z LOD layout", "[native-shader]") {
    // Real word 080b7b60 5080080a 019e01ff (Ocarina 11486f9600@3e0): R11 = TEX.3D.LL (R8, R9 | R10, R11).
    const u32 a = GENERATE(8U, 40U);
    const std::array<Native, 2> input{{{{0x000b7b60U | (a << 24), 0x50800800U | (a + 2), 0x019e01ffU, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    std::vector<std::pair<u32, u32>> copies;
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::BoundImageSampleExplicitLod) {
            ++samples;
            REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color3D);
            REQUIRE(inst.Arg(3).IsEmpty()); // no texel offsets
        }
        if (inst.GetOpcode() == IR::Opcode::SetRegister && inst.Arg(1).Inst()->GetOpcode() == IR::Opcode::GetRegister)
            copies.emplace_back(static_cast<u32>(inst.Arg(0).Reg()), static_cast<u32>(inst.Arg(1).Inst()->Arg(0).Reg()));
    }
    REQUIRE(samples == 1);
    REQUIRE(copies.size() >= 5);
    REQUIRE(copies[0] == std::pair<u32, u32>{250, a});
    REQUIRE(copies[1] == std::pair<u32, u32>{251, a + 1});
    REQUIRE(copies[2] == std::pair<u32, u32>{252, a + 2});  // z is the first register of Rb
    REQUIRE(copies[3] == std::pair<u32, u32>{246, a + 3});  // then the LOD
    REQUIRE(copies[4] == std::pair<u32, u32>{11, 250});
}


TEST_CASE("Resolution scaling keeps the sampling location of fragment position reads", "[native-shader]") {
    // S10-B1: RescalingPass rebuilt PositionX/Y reads with the default location and, on the shuffle path, overwrote the flags
    // with a marker. Run the real pass over a fragment program.
    const bool centroid_x = GENERATE(false, true);
    const bool centroid_y = GENERATE(false, true);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    const auto sample = [](bool centroid) { return centroid ? IR::AttributeSample::Centroid : IR::AttributeSample::Default; };
    const IR::F32 x = ir.GetAttribute(IR::Attribute::PositionX, ir.Imm32(0), sample(centroid_x));
    const IR::F32 y = ir.GetAttribute(IR::Attribute::PositionY, ir.Imm32(0), sample(centroid_y));
    ir.SetReg(IR::Reg::R0, ir.BitCast<IR::U32>(x));
    ir.SetReg(IR::Reg::R1, ir.BitCast<IR::U32>(y));
    IR::Program program;
    program.stage = Shader::Stage::Fragment;
    program.post_order_blocks.push_back(&block);
    Shader::Optimization::RescalingPass(program);
    std::vector<std::pair<IR::Attribute, IR::AttributeSample>> reads;
    u32 down_factors{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() == IR::Opcode::GetAttribute)
            reads.emplace_back(inst.Arg(0).Attribute(), inst.Flags<IR::AttributeSample>());
        down_factors += inst.GetOpcode() == IR::Opcode::ResolutionDownFactor;
    }
    // Each original read is replaced by a downscaled copy that keeps its own location.
    REQUIRE(down_factors == 2);
    REQUIRE(reads.size() == 2);
    for (const auto& [attribute, location] : reads) {
        if (attribute == IR::Attribute::PositionX) REQUIRE(location == sample(centroid_x));
        if (attribute == IR::Attribute::PositionY) REQUIRE(location == sample(centroid_y));
    }
}

TEST_CASE("Resolution scaling refuses a centroid fragment position read through a shuffle", "[native-shader]") {
    const bool centroid = GENERATE(false, true);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    const IR::F32 x = ir.GetAttribute(IR::Attribute::PositionX, ir.Imm32(0),
                                      centroid ? IR::AttributeSample::Centroid : IR::AttributeSample::Default);
    const IR::U32 shuffled = ir.ShuffleButterfly(ir.BitCast<IR::U32>(x), ir.Imm32(1), ir.Imm32(0x1f), ir.Imm32(0x1f));
    ir.SetReg(IR::Reg::R0, shuffled);
    IR::Program program;
    program.stage = Shader::Stage::Fragment;
    program.post_order_blocks.push_back(&block);
    if (centroid) {
        REQUIRE_THROWS_AS(Shader::Optimization::RescalingPass(program), Shader::NotImplementedException);
    } else {
        REQUIRE_NOTHROW(Shader::Optimization::RescalingPass(program)); // the default location keeps working
    }
}

TEST_CASE("Resolution scaling preserves repeated shuffles of shared and independent Default Maxwell reads", "[native-shader]") {
    const bool shared = GENERATE(false, true);
    class LegacyEnvironment : public EmptyEnvironment {
    public:
        bool HasNativeRegisterCopies() const override { return false; }
    } env;
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    Shader::Degradations degradations;
    Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
    // Real legacy Maxwell IPA, bypassing native lowering. The active scaling path calls RescalingPass below.
    visitor.IPA(0xe000000000000000ULL | (u64{static_cast<u32>(IR::Attribute::PositionX)} << 30) | (u64{255} << 20));
    visitor.IPA(0xe000000000000000ULL | 1 | (u64{static_cast<u32>(IR::Attribute::PositionY)} << 30) | (u64{255} << 20));
    std::vector<IR::Inst*> attributes;
    for (auto& inst : block.Instructions()) if (inst.GetOpcode() == IR::Opcode::GetAttribute) attributes.push_back(&inst);
    REQUIRE(attributes.size() == 2);
    IR::IREmitter ir{block};
    for (u32 i = 0; i < 2; ++i) {
        const IR::U32 input = ir.BitCast<IR::U32>(IR::F32{IR::Value{attributes[shared ? 0 : i]}});
        const IR::U32 result = ir.ShuffleButterfly(input, ir.Imm32(i + 1), ir.Imm32(0x1f), ir.Imm32(0));
        ir.SetReg(static_cast<IR::Reg>(i + 2), result);
    }
    IR::Program program;
    program.stage = Shader::Stage::Fragment;
    program.post_order_blocks.push_back(&block);
    bool accepted = true;
    try { Shader::Optimization::RescalingPass(program); }
    catch (const Shader::NotImplementedException&) { accepted = false; }
    REQUIRE(accepted);
    u32 shuffles = 0, up_scales = 0, marked = 0;
    for (const auto& inst : block.Instructions()) {
        shuffles += inst.GetOpcode() == IR::Opcode::ShuffleButterfly;
        up_scales += inst.GetOpcode() == IR::Opcode::FPRecip32;
        if (inst.GetOpcode() == IR::Opcode::GetAttribute) {
            const u32 flags = inst.Flags<u32>();
            REQUIRE((flags == 0 || flags == 0xDEADBEEF));
            marked += flags == 0xDEADBEEF;
        }
    }
    REQUIRE(shuffles == 2);
    REQUIRE(up_scales == 2);
    REQUIRE(marked == (shared ? 1 : 2));
}

TEST_CASE("Native compact HMMA is bit equal to inline expansion for both depths and accumulators", "[native-shader]") {
    const u32 depth = GENERATE(8U, 16U);
    const u32 pattern = GENERATE(0U,1U,2U,3U,4U,5U);
    const bool zero_c = GENERATE(false, true);
    const u32 destination = GENERATE(8U, 16U, 24U, 32U); // include aliases with all three inputs
    const std::array<Native, 2> compact{{{{0x0800723cU | (destination << 16),16,(depth == 16 ? 0x800U : 0U) | (zero_c ? 255U : 24U),0}}, VertexTransform.back()}};
    auto expanded = compact;
    expanded[0].words[0] &= ~0x7000U; // P0 true in every lane: select the retained guarded inline lowering
    const auto lower_compact = Shader::Ampere::LowerToMaxwell(compact);
    const auto lower_expanded = Shader::Ampere::LowerToMaxwell(expanded);
    REQUIRE(lower_compact);
    REQUIRE(lower_expanded);
    REQUIRE(Shader::Maxwell::Decode(lower_compact.instructions.front()) == Shader::Maxwell::Opcode::TENSOR_MUL_ADD);
    for (u64 word : lower_expanded.instructions) REQUIRE(Shader::Maxwell::Decode(word) != Shader::Maxwell::Opcode::TENSOR_MUL_ADD);
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block compact_block{pool}, inline_block{pool};
    TranslateScalarNative(compact,compact_block);
    TranslateScalarNative(expanded,inline_block);
    std::array<std::array<u32, IR::NUM_REGS>,32> input{};
    for (u32 lane=0;lane<32;++lane) for (u32 reg=8;reg<26;++reg) {
        const double low = (int((lane*29+reg*13)%137)-68)*0.00917;
        const double high = (int((lane*17+reg*19)%149)-74)*0.00731;
        input[lane][reg] = EncodeTestHalf(low) | (u32{EncodeTestHalf(high)}<<16);
    }
    if(pattern) for(u32 lane=0;lane<32;++lane) {
        const auto pack=[](float x,float y){return u32{EncodeTestHalf(x)}|(u32{EncodeTestHalf(y)}<<16);};
        const auto a=[&](u32 k)->float {return pattern==1?static_cast<float>(DecodeTestHalf(u16(1+(lane+k)%7))):
            pattern==2?INFINITY:pattern==3?static_cast<float>(DecodeTestHalf(0x7e01)):pattern==4?65504.f:
            k==0?65504.f:k==1?1.f:k==2?-65504.f:k==3?1.f:0.f;};
        const auto b=[&](u32 k)->float {return pattern==5?((k==0||k==2)?65504.f:(k==1||k==3)?1.f:0.f):pattern==4?2.f:1.f;};
        for(u32 f=0;f<4;++f) {const u32 k=(lane%4)*2+(f/2)*8;input[lane][8+f]=pack(a(k),a(k+1));}
        for(u32 f=0;f<2;++f) {const u32 k=(lane%4)*2+f*8;input[lane][16+f]=pack(b(k),b(k+1));input[lane][24+f]=0;}
    }
    auto c=input,e=input;
    std::array<std::array<bool,7>,32> cp{},ep{};
    for (auto& lane:cp) lane[0]=true;
    ep=cp;
    ExecuteNativeWarp(compact_block,0xffffffff,c,cp);
    ExecuteNativeWarp(inline_block,0xffffffff,e,ep);
    for (u32 lane=0;lane<32;++lane) for (u32 reg=0;reg<240;++reg) {
        REQUIRE(c[lane][reg]==e[lane][reg]);
        if (reg!=destination && reg!=destination+1) REQUIRE(c[lane][reg]==input[lane][reg]);
    }
    REQUIRE(cp==ep);
}

TEST_CASE("Native TEX ISA operands keep R20 LOD and R21 offsets distinct from R19", "[native-shader]") {
    const bool scalar = GENERATE(false, true);
    // Literal encodings and input assignments from the ISA layouts, independent of the lowering's value-list helper.
    const Native word = scalar ? Native{{0x080b7b60,0x5080080a,0x019e01ff,0}} :
                                 Native{{0x10047b60,0x40800814,0x019e11ff,0}};
    const std::array<Native,2> input{{word,VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;IR::Block block{pool};TranslateScalarNative(input,block);
    std::array<u32,IR::NUM_REGS> regs{};
    auto f=[](float x){return std::bit_cast<u32>(x);};
    if(scalar) {regs[8]=f(0.25f);regs[9]=f(1.5f);regs[10]=f(2.75f);regs[11]=f(3.25f);}
    else {regs[16]=f(0.25f);regs[17]=f(1.5f);regs[18]=f(2.75f);regs[19]=f(-99.5f);regs[20]=f(3.25f);regs[21]=0x5e9;}
    std::unordered_map<const IR::Inst*,std::vector<u32>> values;
    auto get=[&](const IR::Value& v)->std::vector<u32>{
        if(!v.IsImmediate()) return values.at(v.Inst());
        return {v.Type()==IR::Type::F32?f(v.F32()):v.U32()};
    };
    bool sampled=false;
    for(const auto& inst:block.Instructions()) {
        const auto op=inst.GetOpcode();
        auto arg=[&](u32 i){return get(inst.Arg(i)).at(0);};
        std::vector<u32> value;
        if(op==IR::Opcode::BoundImageSampleExplicitLod) {
            sampled=true;
            REQUIRE(get(inst.Arg(1))==std::vector<u32>{f(0.25f),f(1.5f),f(2.75f)});
            REQUIRE(arg(2)==f(3.25f));
            if(scalar) REQUIRE(inst.Arg(3).IsEmpty());
            else REQUIRE(get(inst.Arg(3))==std::vector<u32>{u32(-7),u32(-2),5U});
            break; // Test the actual IR sample inputs, no synthetic texture implementation.
        }
        switch(op) {
        case IR::Opcode::GetRegister:value={inst.Arg(0).Reg()==IR::Reg::RZ?0:regs[static_cast<u32>(inst.Arg(0).Reg())]};break;
        case IR::Opcode::SetRegister:regs[static_cast<u32>(inst.Arg(0).Reg())]=arg(1);break;
        case IR::Opcode::BitCastF32U32:case IR::Opcode::BitCastU32F32:value={arg(0)};break;
        case IR::Opcode::CompositeConstructF32x3:case IR::Opcode::CompositeConstructU32x3:value={arg(0),arg(1),arg(2)};break;
        case IR::Opcode::BitFieldSExtract:value={static_cast<u32>(static_cast<s32>(arg(0)<<(32-arg(1)-arg(2)))>>(32-arg(2)))};break;
        default:FAIL("Unexpected sample-input IR "<<IR::NameOf(op));
        }
        values.emplace(&inst,std::move(value));
    }
    REQUIRE(sampled);
}

TEST_CASE("Native TEX general fallback refuses other scalar metadata and dimensions explicitly", "[native-shader]") {
    // The earlier specialized TEX paths are not part of this restriction.
    for(u32 dim:{0U,1U,4U,6U,7U}) {
        auto word=Native{{0x10047b60,0x00800814U|(dim<<29),0x019e11ff,0}};
        const std::array<Native,2> p{{word,VertexTransform.back()}};
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(p));
    }
    const std::array<Native,2> scalar_with_offsets{{{{0x10047b60,0x50800814,0x019e11ff,0}},VertexTransform.back()}};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(scalar_with_offsets));
}

TEST_CASE("Half predicate H_AND matches independent truth tables on legacy and native forms including aliases", "[native-shader]") {
    SECTION("the reviewer's literal word: both compares true, accumulator false, AND gives false false") {
        const std::array<Native,2> p{{{{0x0f007434,0x30002e66,0x00b44880,0}},VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;IR::Block block{pool};TranslateScalarNative(p,block);
        ScalarNativeMachine m;m.regs[15]=0x3c003c00;m.predicates={true,false,true,true,true,true,true};
        m.Execute(block);
        REQUIRE_FALSE(m.predicates[2]);
        REQUIRE_FALSE(m.predicates[3]);
        REQUIRE_FALSE(m.predicates[1]);
        REQUIRE(HalfPredicateOracle(true,true,false,true,0)==std::pair<bool,bool>{false,false});
    }
    SECTION("24 horizontal truth combinations plus per-half controls, polarities and output aliases") {
        class LegacyEnvironment:public EmptyEnvironment {public:bool HasNativeRegisterCopies()const override{return false;}} env;
        for(u32 form=0;form<3;++form) for(u32 combine=0;combine<3;++combine) for(bool horizontal:{false,true})
        for(bool negate:{false,true}) for(u32 accumulator:{0U,1U,4U}) {
            Shader::ObjectPool<IR::Inst> pool;IR::Block block{pool};
            if(form==0) {
                // Direct Maxwell register instruction, no native lowering or native environment.
                Shader::Degradations degradations;
                Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
                visitor.HSETP2_reg(0x5d20000000000000ULL | 1 | (u64{15}<<8) | (u64{20}<<20) |
                    (u64{4}<<35) | (u64{accumulator}<<39) | (u64{negate}<<42) | (u64{combine}<<45) | (u64{horizontal}<<49));
            } else {
                const u32 flags=(combine<<5)|(u32{horizontal}<<7)|(4U<<12)|(1U<<20)|(accumulator<<23)|(u32{negate}<<26);
                const Native word{{form==1?0x0f007234U:0x0f007434U,form==1?20U:0x38003800U,flags,0}};
                const std::array<Native,2> p{{word,VertexTransform.back()}};TranslateScalarNative(p,block);
            }
            for(u32 comparisons=0;comparisons<4;++comparisons) for(bool initial:{false,true}) {
                const bool low=(comparisons&2)!=0, high=(comparisons&1)!=0;
                ScalarNativeMachine m;m.regs.fill(0x12345678);
                m.regs[15]=(low?0x3c00U:0U)|((high?0x3c00U:0U)<<16);
                m.regs[20]=0x38003800;m.predicates={true,false,true,false,true,false,true};m.predicates[accumulator]=initial;
                auto expected=m.predicates;const auto original=m.regs;
                const auto outputs=HalfPredicateOracle(low,high,initial!=negate,horizontal,combine);
                expected[0]=outputs.first;expected[1]=outputs.second;
                m.Execute(block);
                INFO("form="<<form<<" combine="<<combine<<" H_AND="<<horizontal<<" comparisons="<<comparisons<<" acc="<<initial<<" negate="<<negate<<" alias="<<accumulator);
                REQUIRE(m.predicates==expected);
                for(u32 r=0;r<240;++r) REQUIRE(m.regs[r]==original[r]);
            }
        }
    }
}


TEST_CASE("Native indexed constant load .IS takes the buffer from the high half of Ra plus the offset", "[native-shader]") {
    // Real word 00067b82 00000200 00008a00 (Kirby Air Riders 11cc243400@40): R6:R7 = LDC.IS.64 c[0][R0 + 8].
    // Oracle (not the lowering): Maxwell's IS mode, load_constant.cpp Slot(): address = Ra + offset, buffer = bank + (address >> 16),
    // byte offset = address & 0xffff. The encoding bits (78-79, numbering 0/.il/.is/.isl) were checked against Mesa NAK sm70_encode.rs.
    const u32 bank = GENERATE(0U, 3U);
    const u32 ra = GENERATE(0U, 4U, 0x00010008U, 0x0002fff8U);
    const u32 width = GENERATE(4U, 5U);
    const std::array<Native, 2> input{{{{0x00067b82, 0x00000200U | (bank << 22), 0x00008000U | (width << 9), 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.regs[0] = ra;
    const u32 address = ra + 8;
    const u64 segmented = (u64{bank + (address >> 16)} << 32) | (address & 0xffff);
    const u64 linear = (u64{bank} << 32) | address; // where the plain mode would read
    machine.constants[segmented] = 0xa1b2c3d4U; machine.constants[segmented + 4] = 0x0badf00dU;
    if (linear != segmented) { machine.constants[linear] = 0x11111111U; machine.constants[linear + 4] = 0x22222222U; }
    machine.Execute(block);
    REQUIRE(machine.regs[6] == 0xa1b2c3d4U);
    if (width == 5) REQUIRE(machine.regs[7] == 0x0badf00dU);
    REQUIRE(machine.regs[0] == ra);
}

TEST_CASE("Native indexed constant load keeps refusing the linear modes", "[native-shader]") {
    const u32 mode = GENERATE(1U, 3U);
    const std::array<Native, 2> input{{{{0x00067b82, 0x00000200, 0x00000a00U | (mode << 14), 0}}, VertexTransform.back()}};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(input));
}


TEST_CASE("Native CSMTEST writes false to its live outputs and nothing to PT", "[native-shader]") {
    // Real words: 0000780d 80000000 03f06000 (P0 live, followed by @P0 EXIT in Kirby Air Riders 11cc243400@100) and
    // 0000780d c4321111 03fe0000 (PT, PT, 11cc243400@f0). DECLARED CONCESSION: the test is taken as false (see the lowering).
    const u32 first = GENERATE(0U, 3U, 7U), second = GENERATE(1U, 6U, 7U);
    const u32 selector = (first == 7 && second == 7) ? 0U : 0x6000U;
    const std::array<Native, 2> input{{{{0x0000780d, 0x80000000, 0x03800000U | (first << 17) | (second << 20) | selector, 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    ScalarNativeMachine machine;
    machine.predicates = {true, true, true, true, true, true, true};
    machine.regs.fill(0x12345678);
    const auto before_regs = machine.regs;
    auto expected = machine.predicates;
    if (first != 7) expected[first] = false;
    if (second != 7) expected[second] = false;
    machine.Execute(block);
    REQUIRE(machine.predicates == expected);
    for (u32 r = 0; r < 240; ++r) REQUIRE(machine.regs[r] == before_regs[r]);
}

TEST_CASE("Native CSMTEST writes both outputs even when one of them is its own guard", "[native-shader]") {
    // S12-B1: every PSETP runs under the instruction guard, so the write to the guard predicate must come last.
    // Runs the lowered Maxwell instructions with their guards (ExecutePredicatedScalarNative), not the IR translation alone.
    const u32 guard = GENERATE(0U, 1U, 3U);       // P0, P1, P3 (never PT: nothing to alias)
    const bool negated = GENERATE(false, true);
    const bool guard_value = GENERATE(false, true);
    // Which output fields hold the guard: none, the first, the second, both.
    const u32 shape = GENERATE(0U, 1U, 2U, 3U);
    const u32 other_a = guard == 0 ? 1U : 0U, other_b = guard == 3 ? 4U : 3U;
    const u32 first = (shape & 1) ? guard : other_a;
    const u32 second = (shape & 2) ? guard : other_b;
    const u32 selector = 0x6000U;
    const std::array<Native, 2> input{{{{0x0000080dU | (guard << 12) | (negated ? 0x8000U : 0U), 0x80000000,
        0x03800000U | (first << 17) | (second << 20) | selector, 0}}, VertexTransform.back()}};
    ScalarNativeMachine machine;
    machine.predicates = {true, true, true, true, true, true, true};
    machine.predicates[guard] = guard_value;
    auto expected = machine.predicates;
    const bool passes = guard_value != negated;
    if (passes) {
        expected[first] = false;
        expected[second] = false;
    }
    ExecutePredicatedScalarNative(input, machine);
    REQUIRE(machine.predicates == expected);
}

TEST_CASE("Native CSMTEST refuses selectors, operand fields and input predicates the captures do not show", "[native-shader]") {
    const u32 bad = GENERATE(0U, 1U, 2U);
    std::array<Native, 2> input{{{{0x0000780d, 0x80000000, 0x03f06000, 0}}, VertexTransform.back()}};
    REQUIRE(Shader::Ampere::LowerToMaxwell(input));
    // CSMTEST has no ISA row: its own mask holds the selector bits the form reads (77-78) and the input predicate, so
    // another selector is a selector bit cleared (bit 76, set here before, is now refused earlier as unknown), and a
    // destination register, outside the mask by design, is refused as an unknown bit (S16.9 M14).
    if (bad == 0) input[0].words[2] &= ~(1U << 13);       // another test selector
    if (bad == 1) input[0].words[0] |= 1U << 16;          // a destination register field
    if (bad == 2) input[0].words[2] &= ~(1U << 23);       // a different input predicate
    REQUIRE(Shader::Ampere::LowerToMaxwell(input).error ==
            (bad == 1 ? "native bit 16 not known for CSMTEST (no ISA row)" : "native CSM test mode"));
}


TEST_CASE("Native scalar bindless 2D depth-compare sampling keeps XY, the handle and the reference apart", "[native-shader]") {
    // Real word 225d7361 38000014 041e41ff (Ocarina): R93 = TEX.B.2D.DC (R34, R35 | handle R20, reference R21).
    // Register order oracle: Mesa NAK nak_nir_lower_tex.c builds src0 = coordinates and src1 = handle, lod, offset, z_cmpr.
    const bool offset = GENERATE(false, true);
    const u32 a = GENERATE(34U, 60U), b = GENERATE(20U, 77U);
    const std::array<Native, 2> input{{{{0x005d7361U | (a << 24), 0x38000000U | b,
        0x041e41ffU | (offset ? 0x1000U : 0U), 0}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    u32 samples{};
    for (const auto& inst : block.Instructions()) {
        if (inst.GetOpcode() != IR::Opcode::BindlessImageSampleDrefImplicitLod) continue;
        ++samples;
        REQUIRE(inst.Flags<IR::TextureInstInfo>().type.Value() == Shader::TextureType::Color2D);
        REQUIRE(inst.Flags<IR::TextureInstInfo>().is_depth.Value() == 1);
        REQUIRE(RegisterRead(inst.Arg(0))->Arg(0).Reg() == IR::Reg{b});
        const auto* coords = inst.Arg(1).Inst();
        for (u32 i = 0; i < 2; ++i) REQUIRE(RegisterRead(coords->Arg(i))->Arg(0).Reg() == IR::Reg{a + i});
        REQUIRE(RegisterRead(inst.Arg(2))->Arg(0).Reg() == IR::Reg{b + (offset ? 2U : 1U)}); // the reference
        if (offset) REQUIRE(inst.Arg(4).Inst()->Arg(0).Inst()->Arg(0).Inst()->Arg(0).Reg() == IR::Reg{b + 1}); // the packed offsets
    }
    REQUIRE(samples == 1);
}

TEST_CASE("Backends without the task and mesh stages refuse them at their entry", "[native-shader]") {
    // B4 (S15.37, answer (b) of S15.36): GLSL and GLASM call this first, so a task or mesh program never reaches a
    // switch over the stage that would treat it as an older stage.
    for (const Shader::Stage stage : {Shader::Stage::Task, Shader::Stage::Mesh}) {
        REQUIRE_THROWS_AS(Shader::Backend::RefuseTaskAndMesh(stage, "GLSL"), Shader::NotImplementedException);
    }
    for (const Shader::Stage stage : {Shader::Stage::VertexA, Shader::Stage::VertexB, Shader::Stage::TessellationControl,
                                      Shader::Stage::TessellationEval, Shader::Stage::Geometry, Shader::Stage::Fragment,
                                      Shader::Stage::Compute}) {
        REQUIRE_NOTHROW(Shader::Backend::RefuseTaskAndMesh(stage, "GLSL"));
    }
}

namespace {
// B4 (S15.37): one native instruction followed by the EXIT of the vertex transform, lowered outside the geometry stage.
Shader::Ampere::LoweredProgram LowerStageBufferAccess(Native access) {
    return Shader::Ampere::LowerToMaxwell(std::vector<Native>{access, VertexTransform.back()});
}

class StageEnvironment : public EmptyEnvironment {
public:
    explicit StageEnvironment(Shader::Stage stage_) { stage = stage_; }
};
} // namespace

TEST_CASE("Native task and mesh stage buffer accesses lower to the pseudo instruction", "[native-shader]") {
    // Words from the Ocarina's mesh programs (dump 2026-11-10-ocarina-cena3d, the seven ISBERD refusals of S15.34).
    constexpr u64 Pseudo = 0xefc0000000000000ULL | (u64{7} << 16);
    const struct {
        Native native;
        u64 expected;
    } cases[]{
        // ISBERD.32.ATTR.SKEW R1, [RZ]: read of the input attribute region.
        {{{0xff017923, 0x00000000, 0x00007800, 0x000ea200}},
         Pseudo | 1 | (u64{255} << 8) | (u64{1} << 44) | (u64{1} << 45) | (u64{1} << 46)},
        // ISBEWR.32.ATTR.O [R2 + 0x10], R1: write of the output attribute region.
        {{{0x02007927, 0x00001001, 0x0000b800, 0x0001e600}},
         Pseudo | 1 | (u64{2} << 8) | (u64{0x10} << 20) | (u64{1} << 44) | (u64{1} << 45) | (u64{1} << 47) |
             (u64{1} << 48)},
        // ISBEWR.U8.O [R12 + 4], R13: byte write of the map region.
        {{{0x0c007927, 0x0000040d, 0x00008000, 0x000fe800}},
         Pseudo | 13 | (u64{12} << 8) | (u64{4} << 20) | (u64{1} << 47) | (u64{1} << 48)},
    };
    for (const auto& [native, expected] : cases) {
        const auto lowered = LowerStageBufferAccess(native);
        INFO(lowered.error << " offset=" << lowered.error_offset);
        REQUIRE(lowered);
        REQUIRE(lowered.instructions.front() == expected);
        REQUIRE(Shader::Maxwell::Decode(expected) == Shader::Maxwell::Opcode::ISBE_nx2);
    }
    // Forms the reference refuses, each by one rule only: a write to region 1, a read outside region 3, a write without
    // .O, a read with .O, a bit outside the known ones, a read into RZ.
    for (const Native refused : {Native{{0x02007927, 0x00001001, 0x00009800, 0}}, Native{{0xff017923, 0, 0x00000800, 0}},
                                 Native{{0x02007927, 0x00001001, 0x00003800, 0}},
                                 Native{{0xff017923, 0, 0x0000f800, 0}}, Native{{0xff017923, 0, 0x00007c00, 0}},
                                 Native{{0xffff7923, 0, 0x00007800, 0}}}) {
        const auto lowered = LowerStageBufferAccess(refused);
        INFO(std::hex << refused.words[0] << ' ' << refused.words[2]);
        REQUIRE_FALSE(lowered);
        REQUIRE(lowered.error == "native stage buffer access mode");
    }
    // The geometry stage keeps its own form, and has no ISBEWR.
    const auto geometry_write = Shader::Ampere::LowerToMaxwell(
        std::vector<Native>{Native{{0x02007927, 0x00001001, 0x0000b800, 0}}, VertexTransform.back()}, {}, false, true);
    REQUIRE_FALSE(geometry_write);
    REQUIRE(geometry_write.error == "native geometry ISBERD mode");
}

TEST_CASE("The stage buffer pseudo instruction translates only in task and mesh programs", "[native-shader]") {
    const auto translate = [](Shader::Stage stage, u64 word) {
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        StageEnvironment env{stage};
        Shader::Degradations degradations;
        Shader::Maxwell::TranslatorVisitor visitor{env, block, degradations};
        visitor.ISBE_nx2(word);
        std::vector<IR::Opcode> opcodes;
        for (const IR::Inst& inst : block) opcodes.push_back(inst.GetOpcode());
        return opcodes;
    };
    constexpr u64 Read = 0xefc0000000000000ULL | (u64{7} << 16) | 1 | (u64{255} << 8) | (u64{1} << 44) | (u64{1} << 45);
    constexpr u64 Write = 0xefc0000000000000ULL | (u64{7} << 16) | 1 | (u64{2} << 8) | (u64{0x10} << 20) | (u64{1} << 47) |
                          (u64{1} << 48);
    const auto has = [](const std::vector<IR::Opcode>& opcodes, IR::Opcode opcode) {
        return std::ranges::find(opcodes, opcode) != opcodes.end();
    };
    for (const Shader::Stage stage : {Shader::Stage::Task, Shader::Stage::Mesh}) {
        REQUIRE(has(translate(stage, Read), IR::Opcode::IsbeRead));
        REQUIRE(has(translate(stage, Write), IR::Opcode::IsbeWriteMapU8));
        REQUIRE(has(translate(stage, Write | (u64{1} << 44)), IR::Opcode::IsbeWriteMapU32));
        REQUIRE(has(translate(stage, Write | (u64{1} << 44) | (u64{1} << 45)), IR::Opcode::IsbeWriteAttribute));
        REQUIRE_THROWS_AS(translate(stage, Write | (u64{1} << 45)), Shader::NotImplementedException);
    }
    for (const Shader::Stage stage : {Shader::Stage::VertexB, Shader::Stage::Geometry, Shader::Stage::Fragment}) {
        REQUIRE_THROWS_AS(translate(stage, Read), Shader::NotImplementedException);
    }
}

TEST_CASE("Native uniform register shift amount of a zero-high right shift", "[native-shader]") {
    // S15.38: SHF.R.U32 R0, R0, UR4, RZ from the Ocarina's mesh programs (0xc19, uniform shift amount).
    const std::array<Native, 2> input{{{{0x00007c19, 0x00000004, 0x080016ff, 0x000fc800}}, VertexTransform.back()}};
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    TranslateScalarNative(input, block);
    for (u32 shift : {0U, 1U, 10U, 31U, 32U, 33U, 63U}) {
        for (u32 value : {0U, 1U, 0x7fffffffU, 0x80000000U, 0xdeadbeefU}) {
            ScalarNativeMachine machine;
            machine.regs[0] = value;
            machine.regs[220] = shift; // UR4
            machine.regs[4] = 5;       // R4, which the shift must not read
            machine.Execute(block);
            INFO("shift=" << shift << " value=" << value);
            REQUIRE(machine.regs[0] == (shift < 32 ? value >> shift : 0U));
        }
    }
}

TEST_CASE("Native unsigned 64-bit funnel right shift keeps the low word", "[native-shader]") {
    // S15.38: SHF.R.U64 R14, R14, imm, R17 from the Ocarina's mesh programs (imm 21 there); the low word of R17:R14 >> imm.
    for (u32 shift : {0U, 1U, 21U, 31U, 32U}) {
        const std::array<Native, 2> input{{{{0x0e0e7819, shift, 0x00001211, 0x020fe200}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (const auto [low, high] : {std::pair{0x89abcdefU, 0x01234567U}, std::pair{0xffffffffU, 0U},
                                       std::pair{0U, 0xffffffffU}, std::pair{0x80000001U, 0x80000001U}}) {
            ScalarNativeMachine machine;
            machine.regs[14] = low;
            machine.regs[17] = high;
            machine.Execute(block);
            INFO("shift=" << shift << " low=" << low << " high=" << high);
            REQUIRE(machine.regs[14] == static_cast<u32>(((u64{high} << 32) | low) >> shift));
            REQUIRE(machine.regs[17] == high);
        }
    }
}

namespace {
// Smell-D9 step 2 (S15.60), test only: whether a lowered sequence reads one of `operands` after the sequence itself
// wrote that register, i.e. a scratch (or the target) clobbered a native operand before its last read. The decoding of
// the Maxwell words is the scratch collision checker's (native_lowering/scratch_collision.h, S16.2); a word it does not
// know fails the check.
bool ClobbersOperand(std::span<const u64> lowered, std::span<const u32> operands) {
    return Shader::Ampere::LoweringCheck::ReadsOperandAfterWrite(lowered, operands);
}

// S15.58 item 2: the low word of the 64-bit funnel (high:low) >> shift, as SHF.R.U64 gives it for shifts 0 to 63.
u32 FunnelLow(u32 low, u32 high, u32 shift) {
    return static_cast<u32>(((u64{high} << 32) | low) >> shift);
}

constexpr std::array FunnelValues{std::pair{0x89abcdefU, 0x01234567U}, std::pair{0xffffffffU, 0U},
                                  std::pair{0U, 0xffffffffU}, std::pair{0x80000001U, 0x80000001U}};
} // Anonymous namespace

TEST_CASE("Native 64-bit funnel right shift by a register keeps the low word", "[native-shader][native-funnel]") {
    // S15.58 item 2: the two words of the c5ab548 round (SHF.R.U64 R43, R3, R44, R45 and R20, R9, R43, R24; 57 refusals),
    // lowered as Fritchii 4f5c531 does (right_shift_u64_low), and the same form with the target on each operand.
    struct Form { Native word; u32 dest, low, shift, high; };
    std::vector<Form> forms{
        {{{0x032b7219, 0x0000002c, 0x0000122d, 0x000fe200}}, 43, 3, 44, 45},
        {{{0x09147219, 0x0000002b, 0x00001218, 0x004fc400}}, 20, 9, 43, 24},
    };
    const auto with_dest = [](Native word, u32 dest) { word.words[0] = (word.words[0] & ~0x00ff0000U) | (dest << 16); return word; };
    forms.push_back({with_dest(forms[0].word, 3), 3, 3, 44, 45});   // target on the low word
    forms.push_back({with_dest(forms[0].word, 45), 45, 3, 44, 45}); // on the high word
    forms.push_back({with_dest(forms[0].word, 44), 44, 3, 44, 45}); // on the shift
    for (const Form& form : forms) {
        const std::array<Native, 2> input{{form.word, VertexTransform.back()}};
        const auto lowered = Shader::Ampere::LowerToMaxwell(input);
        INFO("dest=" << form.dest << " error=" << lowered.error);
        REQUIRE(lowered);
        const std::array operands{form.low, form.shift, form.high};
        REQUIRE_FALSE(ClobbersOperand(std::span{lowered.instructions}.first(lowered.instructions.size() - 1), operands));
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 shift = 0; shift < 64; ++shift) {
            for (const auto [low, high] : FunnelValues) {
                for (const bool gpu : {false, true}) {
                ScalarNativeMachine machine;
                machine.gpu_shift_mask = gpu;
                machine.regs[form.low] = low;
                machine.regs[form.high] = high;
                machine.regs[form.shift] = shift;
                machine.Execute(block);
                const u32 expected_low = form.low == form.shift ? shift : low;
                const u32 expected_high = form.high == form.shift ? shift : high;
                INFO("shift=" << shift << " low=" << low << " high=" << high << " gpu shift masking=" << gpu);
                REQUIRE(machine.regs[form.dest] == FunnelLow(expected_low, expected_high, shift));
                }
            }
        }
    }
    // A native operand in the scratch registers is refused, with and without spills (the shadowing does not take this
    // form), so the sequence never runs over a native value it clobbers.
    const Native scratch_operands = [&] {
        Native word = forms[0].word;
        word.words[0] = (word.words[0] & 0x00ffffffU) | (250U << 24); // Ra = R250 (ScratchA)
        word.words[2] = (word.words[2] & ~0xffU) | 251U;              // Rc = R251 (ScratchB)
        return word;
    }();
    const std::array<Native, 2> scratch_input{{scratch_operands, VertexTransform.back()}};
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(scratch_input));
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(scratch_input, {}, true));
}

TEST_CASE("Native uniform 64-bit funnel right shift by an immediate keeps the low word", "[native-shader][native-funnel]") {
    // S15.58 item 2: USHF.R.U64 URd, URa, imm, URc of the round (UR8, UR6, 24, UR7 and UR19, UR10, 16, UR12; 43 refusals);
    // URn below 16 is R(216 + n), UR19 is R203.
    struct Form { Native word; u32 dest, low, high; };
    const std::array forms{
        Form{{{0x06087899, 0x00000018, 0x08001207, 0x004fe400}}, 216 + 8, 216 + 6, 216 + 7},
        Form{{{0x0a137899, 0x00000010, 0x0800120c, 0x004fe200}}, 203, 216 + 10, 216 + 12},
    };
    for (const Form& form : forms) {
        for (u32 shift = 0; shift < 64; ++shift) {
            Native word = form.word;
            word.words[1] = shift;
            const std::array<Native, 2> input{{word, VertexTransform.back()}};
            const auto lowered = Shader::Ampere::LowerToMaxwell(input);
            INFO("shift=" << shift << " error=" << lowered.error);
            REQUIRE(lowered);
            const std::array operands{form.low, form.high};
            REQUIRE_FALSE(ClobbersOperand(std::span{lowered.instructions}.first(lowered.instructions.size() - 1), operands));
            Shader::ObjectPool<IR::Inst> pool;
            IR::Block block{pool};
            TranslateScalarNative(input, block);
            for (const auto [low, high] : FunnelValues) {
                for (const bool gpu : {false, true}) {
                    ScalarNativeMachine machine;
                    machine.gpu_shift_mask = gpu;
                    machine.regs[form.low] = low;
                    machine.regs[form.high] = high;
                    machine.Execute(block);
                    INFO("low=" << low << " high=" << high << " gpu shift masking=" << gpu);
                    REQUIRE(machine.regs[form.dest] == FunnelLow(low, high, shift));
                }
            }
        }
    }
}

TEST_CASE("Native uniform shift of an immediate high word and uniform population count", "[native-shader][native-uniform-shift-popc]") {
    // S15.63 item 2 (Fritchii 4f5c531): the words where the nine USHF programs of the zip stopped after S15.61.
    // USHF.L.U32.HI URd, URZ, URs, imm is imm << URs; without .W a shift of 32 or more gives 0, with .W it takes
    // URs & 31. URn below 16 is R(216 + n), UR16 is R200.
    struct Shift { Native word; u32 dest, shift, value; bool wrap; };
    const std::array shifts{
        Shift{{{0x3f107499, 0xffffffff, 0x0801060a, 0x000fe400}}, 200, 216 + 10, 0xffffffffU, false},
        Shift{{{0x3f057499, 0x00000001, 0x08010e04, 0x000fe400}}, 216 + 5, 216 + 4, 1U, true},
    };
    for (const Shift& form : shifts) {
        const std::array<Native, 2> input{{form.word, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (u32 amount = 0; amount < 70; ++amount) {
            ScalarNativeMachine machine;
            machine.regs[form.shift] = amount;
            machine.Execute(block);
            const u32 expected = form.wrap ? form.value << (amount & 31) : amount >= 32 ? 0U : form.value << amount;
            INFO("wrap=" << form.wrap << " amount=" << amount);
            REQUIRE(machine.regs[form.dest] == expected);
        }
    }
    // UPOPC UR7, UR4 of the round, and the same with the source inverted (bit 63).
    for (const bool invert : {false, true}) {
        Native word{{0x000772bf, 0x00000004, 0x08000000, 0x000fc400}};
        if (invert) word.words[1] |= 0x80000000U;
        const std::array<Native, 2> input{{word, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (const u32 value : {0U, 1U, 0xffffffffU, 0x80000001U, 0x0f0f00f0U}) {
            ScalarNativeMachine machine;
            machine.regs[216 + 4] = value;
            machine.Execute(block);
            INFO("invert=" << invert << " value=" << value);
            REQUIRE(machine.regs[216 + 7] == static_cast<u32>(std::popcount(invert ? ~value : value)));
        }
    }
    // A destination of URZ, or a low word other than URZ, is refused (not lowered as something else).
    Native urz = shifts[0].word;
    urz.words[0] = (urz.words[0] & ~0x00ff0000U) | (63U << 16);
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(std::array<Native, 2>{{urz, VertexTransform.back()}}));
    Native low = shifts[0].word;
    low.words[0] = (low.words[0] & 0x00ffffffU) | (4U << 24);
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(std::array<Native, 2>{{low, VertexTransform.back()}}));
}

// S16 (Fritchii fritchii-v5.8.4 4f5c531, register_pressure.h): MOV, I2FP.F32.S32 and ISETP naming registers above the
// reserve, the words where the Ocarina programs of the zip stopped with "native register shadowing mode". A UIMAD naming
// UR16 drops the reserve to R200, so R201, R224, R229 and R230 live in the shadow bank (regs[256 + n]); the registers
// below the reserve come back unchanged.
TEST_CASE("Native MOV I2FP and ISETP shadow registers above the reserve", "[native-shader][native-shadow-mov-i2fp-isetp]") {
    const Native uimad{{(4U << 24) | (16U << 16) | 0x78a4U, 5, 0x0f8e023f, 0}}; // UR16 = UR4 * 5
    const auto run = [&](Native word, ScalarNativeMachine& machine) {
        const std::array<Native, 3> input{{uimad, word, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block, true);
        for (u32 reg = 0; reg < 200; ++reg) machine.regs[reg] = 0x1000U * (reg + 1) + 0x111;
        for (u32 reg = 200; reg < 255; ++reg) machine.regs[256 + reg] = 0x01000000U * (reg % 7 + 1) + reg * 0x10001U;
        machine.regs[216 + 4] = 1; // UR4
        const auto before = machine.regs;
        machine.Execute(block);
        return before;
    };
    const auto unchanged_below = [](const auto& machine, const auto& before, u32 except) {
        for (u32 reg = 0; reg < 200; ++reg)
            if (reg != except) REQUIRE(machine.regs[reg] == before[reg]);
    };
    { // MOV R201, R192
        ScalarNativeMachine machine;
        const auto before = run({{0x00c97202, 0x000000c0, 0x00000f00, 0x000fe200}}, machine);
        REQUIRE(machine.regs[256 + 201] == before[192]);
        unchanged_below(machine, before, 255);
    }
    { // MOV R125, R229
        ScalarNativeMachine machine;
        const auto before = run({{0x007d7202, 0x000000e5, 0x00000f00, 0x000fc400}}, machine);
        REQUIRE(machine.regs[125] == before[256 + 229]);
        unchanged_below(machine, before, 125);
    }
    { // I2FP.F32.S32 R224, R195
        ScalarNativeMachine machine;
        const auto before = run({{0x00e07245, 0x000000c3, 0x00201400, 0x000fe200}}, machine);
        REQUIRE(machine.regs[256 + 224] == std::bit_cast<u32>(static_cast<float>(static_cast<s32>(before[195]))));
        unchanged_below(machine, before, 255);
    }
    // ISETP.NE.U32.AND P2, PT, R230, RZ, PT: P2 = (R230 != 0); a zero in R230's shadow gives false.
    for (const u32 value : {0U, 1U, 0x80000000U}) {
        const std::array<Native, 3> input{{uimad, {{0xe600720c, 0x000000ff, 0x03f45070, 0x000fe400}}, VertexTransform.back()}};
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block, true);
        ScalarNativeMachine machine;
        for (u32 reg = 0; reg < 200; ++reg) machine.regs[reg] = 0x1000U * (reg + 1);
        machine.regs[256 + 230] = value;
        machine.regs[216 + 4] = 1;
        machine.predicates.fill(value == 0);
        const auto before = machine.regs;
        machine.Execute(block);
        INFO("value=" << value);
        REQUIRE(machine.predicates[2] == (value != 0));
        unchanged_below(machine, before, 255);
    }
}

namespace {
/// URn as the lowering maps it: UR0..UR15 at R216.., UR16..UR62 just below (UR16..31 at R200..215).
u32 MappedUniform(u32 ur) {
    return ur < 16 ? 216 + ur : 216 - (ur / 16) * 16 + ur % 16;
}
} // namespace

TEST_CASE("Native uniform select and uniform comparison take a uniform guard", "[native-shader][native-uniform-guard]") {
    // S16 (Fritchii fritchii-v5.8.4 4f5c531, guard_slot): the USEL and UISETP words where the Ocarina programs of the zip
    // stopped. The guard UPm (bits 12-15) is R239 bit 6-m; a false guard keeps the target, and the guest's P0..P6 never
    // change, also when the guest's P(m) disagrees with UPm (the immediate must not hang on the guest predicate).
    struct Select { Native word; u32 dest, a, condition, guard; };
    const std::array selects{
        Select{{{0x04040887, 0x00000020, 0x08800000, 0x000fe200}}, 4, 4, 1, 0},   // @UP0 UR4 = UP1 ? UR4 : 0x20
        Select{{{0x10104887, 0x00000020, 0x08000000, 0x000fe200}}, 16, 16, 0, 4}, // @UP4 UR16 = UP0 ? UR16 : 0x20
        Select{{{0x15154887, 0x00000020, 0x08000000, 0x000fc800}}, 21, 21, 0, 4},
    };
    for (const Select& form : selects) {
        const std::array<Native, 2> input{{form.word, VertexTransform.back()}};
        for (u32 bank = 0; bank < 128; ++bank) {
            for (const u32 guest : {0U, 0x7fU}) {
                ScalarNativeMachine machine;
                for (u32 p = 0; p < 7; ++p) machine.predicates[p] = (guest >> p) & 1;
                machine.regs[239] = bank;
                machine.regs[MappedUniform(form.a)] = 0x1234;
                const auto before = machine.predicates;
                ExecutePredicatedScalarNative(input, machine);
                const bool run = (bank >> (6 - form.guard)) & 1;
                const bool condition = (bank >> (6 - form.condition)) & 1;
                INFO("word=" << std::hex << form.word.words[0] << " bank=" << bank << " guest=" << guest);
                REQUIRE(machine.regs[MappedUniform(form.dest)] == (run && !condition ? 0x20U : 0x1234U));
                REQUIRE(machine.regs[239] == bank);
                REQUIRE(machine.predicates == before);
            }
        }
    }
    // UISETP.GT.U32.AND UPn, PT, URa, 0x1f, PT under a uniform guard UPm.
    struct Compare { Native word; u32 a, output, guard; };
    const std::array compares{
        Compare{{{0x1000488c, 0x0000001f, 0x0bf44070, 0x000fe400}}, 16, 2, 4},
        Compare{{{0x1500488c, 0x0000001f, 0x0bf04070, 0x000fe200}}, 21, 0, 4},
        Compare{{{0x0d00188c, 0x0000001f, 0x0bf84070, 0x000fe400}}, 13, 4, 1},
        Compare{{{0x1900488c, 0x0000001f, 0x0bf24070, 0x000fc400}}, 25, 1, 4},
    };
    for (const Compare& form : compares) {
        const std::array<Native, 2> input{{form.word, VertexTransform.back()}};
        for (u32 bank = 0; bank < 128; ++bank) {
            for (const u32 guest : {0U, 0x7fU}) {
                for (const u32 value : {0U, 0x1fU, 0x20U, 0xffffffffU}) {
                    ScalarNativeMachine machine;
                    for (u32 p = 0; p < 7; ++p) machine.predicates[p] = (guest >> p) & 1;
                    machine.regs[239] = bank;
                    machine.regs[MappedUniform(form.a)] = value;
                    const auto before = machine.predicates;
                    ExecutePredicatedScalarNative(input, machine);
                    const bool run = (bank >> (6 - form.guard)) & 1;
                    const u32 mask = 1U << (6 - form.output);
                    INFO("word=" << std::hex << form.word.words[0] << " bank=" << bank << " guest=" << guest << " value=" << value);
                    REQUIRE(machine.regs[239] == (run ? (bank & ~mask) | (value > 0x1f ? mask : 0U) : bank));
                    REQUIRE(machine.predicates == before);
                }
            }
        }
    }
    // The guard !UPT never runs: refused, not lowered as an unguarded instruction.
    for (Native never : {selects[0].word, compares[0].word}) {
        never.words[0] |= 0xfU << 12;
        REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(std::array<Native, 2>{{never, VertexTransform.back()}}));
    }
}

TEST_CASE("Native SEL with a uniform second source", "[native-shader][native-uniform-select-source]") {
    // S16 (Fritchii fritchii-v5.8.4 4f5c531): 0xc07 is SEL Rd, Ra, URb, Pc, the word where two Ocarina programs of the zip
    // stopped (R23 = P0 ? R4 : UR4). A native write to R220 before it shows that UR4 lives in the reserve (the uniform
    // bank scan): without it the IADD3 would land on UR4's register.
    const std::array<Native, 3> input{{
        {{0x01dc7810, 0x00000020, 0x07ffe0ff, 0x000fe200}}, // IADD3 R220 = R1 + 0x20
        {{0x04177c07, 0x00000004, 0x08000000, 0x000fe400}},
        VertexTransform.back()}};
    for (const bool p0 : {false, true}) {
        for (const bool invert : {false, true}) {
            auto program = input;
            if (invert) program[1].words[2] |= 1U << 26; // !P0
            ScalarNativeMachine machine;
            machine.predicates[0] = p0;
            machine.regs[1] = 5;
            machine.regs[4] = 0x4444;
            machine.regs[216 + 4] = 0x7777; // UR4
            ExecutePredicatedScalarNative(program, machine, true);
            INFO("p0=" << p0 << " invert=" << invert);
            REQUIRE(machine.regs[23] == (p0 != invert ? 0x4444U : 0x7777U));
        }
    }
}

TEST_CASE("Native uniform logic writes a uniform predicate and takes a uniform guard", "[native-shader][native-uniform-logic]") {
    // S16 (Fritchii fritchii-v5.8.4 4f5c531, uniform_output and uniform_guard): the ULOP3 words where the Ocarina programs
    // of the zip stopped. ULOP3.LUT UPn, URd, URa, URb, URc, lut writes (result != 0) to UPn (bits 81-83), kept in R239
    // bit 6-n; a uniform guard UPm (bits 12-15) is R239 bit 6-m. The guest's P0..P6 never change.
    struct Form { Native word; u32 dest, a, b, c, lut, output, guard; };
    const std::array forms{
        Form{{{0x11147292, 0x0000003f, 0x0f80a005, 0x000fcc00}}, 20, 17, 63, 5, 0xa0, 0, 7}, // UP0, UR20 = UR17 & UR5
        Form{{{0x10147292, 0x0000003f, 0x0f80a005, 0x000fcc00}}, 20, 16, 63, 5, 0xa0, 0, 7},
        Form{{{0x14157292, 0x0000003f, 0x0f80a005, 0x000fcc00}}, 21, 20, 63, 5, 0xa0, 0, 7},
        Form{{{0x3f114292, 0x00000011, 0x0f8e333f, 0x000fe200}}, 17, 63, 17, 63, 0x33, 7, 4}, // @UP4 UR17 = ~UR17
        Form{{{0x3f131292, 0x00000013, 0x0f8e333f, 0x000fe400}}, 19, 63, 19, 63, 0x33, 7, 1}, // @UP1 UR19 = ~UR19
    };
    for (const Form& form : forms) {
        const std::array<Native, 2> input{{form.word, VertexTransform.back()}};
        for (u32 bank = 0; bank < 128; bank += 5) {
            for (const u32 guest : {0U, 0x7fU, 0x2aU}) {
                for (const auto& [x, y] : {std::pair{0U, 0U}, std::pair{0xf0f0f0f0U, 0x0ff00ff0U},
                                           std::pair{0x0f0f0f0fU, 0xf0f0f0f0U}, std::pair{0xffffffffU, 1U}}) {
                    ScalarNativeMachine machine;
                    for (u32 p = 0; p < 7; ++p) machine.predicates[p] = (guest >> p) & 1;
                    machine.regs[239] = bank;
                    const auto value = [&](u32 ur) { return ur == 63 ? 0U : ur == form.c ? y : x; };
                    for (const u32 ur : {form.a, form.b, form.c})
                        if (ur != 63) machine.regs[MappedUniform(ur)] = value(ur);
                    const auto before_regs = machine.regs;
                    const auto before_predicates = machine.predicates;
                    ExecutePredicatedScalarNative(input, machine);
                    const u32 a = value(form.a), b = value(form.b), c = value(form.c);
                    u32 lut_result{};
                    for (u32 bit = 0; bit < 32; ++bit) {
                        const u32 index = (((a >> bit) & 1) << 2) | (((b >> bit) & 1) << 1) | ((c >> bit) & 1);
                        lut_result |= ((form.lut >> index) & 1) << bit;
                    }
                    const bool run = form.guard == 7 || ((bank >> (6 - form.guard)) & 1);
                    u32 expected_bank = bank;
                    if (run && form.output != 7) {
                        const u32 mask = 1U << (6 - form.output);
                        expected_bank = (bank & ~mask) | (lut_result != 0 ? mask : 0U);
                    }
                    INFO("word=" << std::hex << form.word.words[0] << " bank=" << bank << " guest=" << guest << " x=" << x);
                    REQUIRE(machine.regs[MappedUniform(form.dest)] ==
                            (run ? lut_result : before_regs[MappedUniform(form.dest)]));
                    REQUIRE(machine.regs[239] == expected_bank);
                    REQUIRE(machine.predicates == before_predicates);
                }
            }
        }
    }
    // The second, combined output (bit 80) stays refused, and so does the guard !UPT.
    Native combined = forms[0].word;
    combined.words[2] |= 1U << 16;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(std::array<Native, 2>{{combined, VertexTransform.back()}}));
    Native never = forms[3].word;
    never.words[0] |= 0xfU << 12;
    REQUIRE_FALSE(Shader::Ampere::LowerToMaxwell(std::array<Native, 2>{{never, VertexTransform.back()}}));
}

TEST_CASE("Native IMAD by a power of two lowers to one shift, the form the jump table tracker reads",
          "[native-shader][native-jump-table]") {
    // S15.58 item 3 (S15.61): IMAD Rd, Ra, 2^k, RZ as SHL Rd, Ra, k (Frizti/Fritchii fritchii-v5.8.4 4f5c531). The
    // value is the same for every multiplier; the other multipliers keep the XMAD sequence.
    for (const u32 multiplier : {2U, 3U, 4U, 8U, 16U, 0x80000000U}) {
        const std::array<Native, 2> input{{{{0x13137824, multiplier, 0x078e00ff, 0x000fe200}}, VertexTransform.back()}};
        const auto lowered = Shader::Ampere::LowerToMaxwell(input);
        REQUIRE(lowered);
        const bool shift = std::has_single_bit(multiplier);
        INFO("multiplier=" << multiplier);
        REQUIRE((Shader::Maxwell::Decode(lowered.instructions.front()) == Shader::Maxwell::Opcode::SHL_imm) == shift);
        Shader::ObjectPool<IR::Inst> pool;
        IR::Block block{pool};
        TranslateScalarNative(input, block);
        for (const u32 value : {0U, 1U, 7U, 0x40000001U, 0xdeadbeefU}) {
            ScalarNativeMachine machine;
            machine.regs[19] = value;
            machine.Execute(block);
            REQUIRE(machine.regs[19] == value * multiplier);
        }
    }
    // The words of compute 5161ff6650a3e7dd (c5ab548 round), around its BRX: the clamp, the table load and the branch
    // the CFG tracks, with the scaling of the index between them lowered from IMAD R19, R19, 4, RZ. The XMAD sequence
    // there made the CFG throw "Failed to track indirect branch" at every dispatch; the shift is tracked.
    class Code final : public EmptyEnvironment {
    public:
        u64 ReadInstruction(u32 address) override { return words.at(address / 8); }
        std::vector<u64> words;
    };
    const std::array<Native, 2> scale{{{{0x13137824, 4, 0x078e00ff, 0x000fe200}}, VertexTransform.back()}};
    const auto lowered = Shader::Ampere::LowerToMaxwell(scale);
    REQUIRE(lowered);
    Code env;
    env.words.resize(0x50 / 8);
    const auto push = [&](u64 word) {
        if ((env.words.size() * 8) % 32 == 0) env.words.push_back(0);
        env.words.push_back(word);
    };
    push(0x3820038000472913ULL); // IMNMX R19, R41, 4 (the clamp: five entries)
    for (size_t i = 0; i + 1 < lowered.instructions.size(); ++i) push(lowered.instructions[i]); // without the EXIT
    push(0xef9400100007131aULL); // LDC R26, c[0x1][R19]
    const u32 brx_offset = static_cast<u32>(env.words.size() * 8);
    push(0xe2500ffe78871a0fULL); // BRX R26
    const auto table = Shader::Maxwell::TrackIndirectBranchTable(env, Shader::Maxwell::Location{brx_offset},
                                                                 Shader::Maxwell::Location{0x50});
    REQUIRE(table.has_value());
    REQUIRE(table->num_entries == 5);
    REQUIRE(table->cbuf_index == 1);
}

namespace {
// B4 step 5 (S15.44 5a, S15-B5 in S15.48): an environment with the mesh state a mesh or task program is built with.
class MeshEnvironment final : public EmptyEnvironment {
public:
    explicit MeshEnvironment(Shader::Stage stage_) { stage = stage_; }
    u8* Header() { return reinterpret_cast<u8*>(&sph); }
    u8* PrimitiveHeader() { return reinterpret_cast<u8*>(&mesh_primitive_header); }
    std::array<u32, 3>& Registers() { return mesh_registers; }
};

// Byte offsets in the SPH of the output maps (common header 0x14 bytes, then the input maps).
constexpr size_t OmapSystemA = 0x32, OmapSystemB = 0x35, OmapGeneric = 0x36, OmapColor = 0x46, OmapSystemC = 0x48,
                 OmapFixed = 0x4a, OmapReserved = 0x4f;

void SetOutputGeneric(u8* header, u32 generic, u32 components) {
    header[OmapGeneric + generic / 2] |= static_cast<u8>(components << ((generic % 2) * 4));
}

// SET_MESH_SHADER_A topology 4, 64 vertices, 126 primitives; SET_MESH_SHADER_B 32 mesh threads;
// SET_MESH_INIT_SHADER 8 task threads, 2 local lines, 1 line to the mesh stage.
constexpr std::array<u32, 3> MeshRegisters{4U | (64U << 4) | (126U << 13), 32U << 20, 8U | (2U << 12) | (1U << 22)};

IR::Program MeshProgram(MeshEnvironment& env) {
    IR::Program program;
    program.stage = env.ShaderStage();
    Shader::Maxwell::SetMeshInfo(program, env);
    return program;
}

MeshEnvironment ValidMeshEnvironment() {
    MeshEnvironment env{Shader::Stage::Mesh};
    env.Registers() = MeshRegisters;
    env.Header()[OmapSystemB] = 0xf0; // position x, y, z, w
    SetOutputGeneric(env.Header(), 0, 0xf);
    SetOutputGeneric(env.Header(), 2, 0x1);
    env.PrimitiveHeader()[OmapSystemB] = 0x03; // PrimitiveId, layer
    SetOutputGeneric(env.PrimitiveHeader(), 5, 0x1);
    return env;
}
} // Anonymous namespace

TEST_CASE("Mesh info comes from the mesh registers and the lines from the two headers", "[native-shader][native-mesh]") {
    MeshEnvironment mesh_env{ValidMeshEnvironment()};
    const IR::Program mesh{MeshProgram(mesh_env)};
    REQUIRE(mesh.mesh.payload_words == 64);
    REQUIRE(mesh.mesh.topology == 4);
    REQUIRE(mesh.mesh.max_vertices == 64);
    REQUIRE(mesh.mesh.max_primitives == 126);
    REQUIRE(mesh.workgroup_size == std::array<u32, 3>{32, 1, 1});
    const auto generic = [](u32 index, u32 element) { return static_cast<u32>(IR::Attribute::Generic0X) + index * 4 + element; };
    const std::vector<u32> vertex_lines(mesh.mesh.vertex_lines.begin(), mesh.mesh.vertex_lines.end());
    REQUIRE(vertex_lines == std::vector<u32>{28, 29, 30, 31, generic(0, 0), generic(0, 1), generic(0, 2), generic(0, 3),
                                             generic(2, 0)});
    const std::vector<u32> primitive_lines(mesh.mesh.primitive_lines.begin(), mesh.mesh.primitive_lines.end());
    REQUIRE(primitive_lines == std::vector<u32>{static_cast<u32>(IR::Attribute::PrimitiveId),
                                                static_cast<u32>(IR::Attribute::Layer), generic(5, 0)});
    // A task program takes its threads from SET_MESH_INIT_SHADER and has no lines.
    MeshEnvironment task_env{Shader::Stage::Task};
    task_env.Registers() = MeshRegisters;
    const IR::Program task{MeshProgram(task_env)};
    REQUIRE(task.workgroup_size == std::array<u32, 3>{8, 1, 1});
    REQUIRE(task.mesh.payload_words == 64);
    REQUIRE(task.mesh.vertex_lines.empty());
}

TEST_CASE("Mesh outputs without an emission target are refused, never dropped", "[native-shader][native-mesh]") {
    // S15-B5: each case below sets one thing on a valid environment, and only that thing refuses (or, S15-D23, is
    // kept and counted).
    const auto refuses = [](const std::function<void(MeshEnvironment&)>& change) {
        MeshEnvironment env{ValidMeshEnvironment()};
        change(env);
        try {
            (void)MeshProgram(env);
        } catch (const Shader::NotImplementedException&) {
            return true;
        }
        return false;
    };
    REQUIRE_FALSE(refuses([](MeshEnvironment&) {}));
    {
        MeshEnvironment env{ValidMeshEnvironment()};
        const IR::Program program{MeshProgram(env)};
        REQUIRE(program.info.degradations.Count(Shader::Degradation::MeshHeaderLineWithoutOutput) == 0);
    }
    REQUIRE(refuses([](MeshEnvironment& env) { env.Header()[OmapSystemC] = 0x01; }));          // clip distance 0
    REQUIRE(refuses([](MeshEnvironment& env) { env.PrimitiveHeader()[OmapSystemC] = 0x80; })); // clip distance 7
    REQUIRE(refuses([](MeshEnvironment& env) { env.Header()[OmapSystemC + 1] = 0x01; }));      // point sprite S
    REQUIRE(refuses([](MeshEnvironment& env) { env.Header()[OmapSystemA] = 0x01; }));          // system values A
    REQUIRE(refuses([](MeshEnvironment& env) { env.PrimitiveHeader()[OmapSystemA + 2] = 0x80; }));
    REQUIRE(refuses([](MeshEnvironment& env) { env.Header()[OmapColor] = 0x01; }));
    REQUIRE(refuses([](MeshEnvironment& env) { env.Header()[OmapFixed] = 0x01; }));
    REQUIRE(refuses([](MeshEnvironment& env) { env.Header()[OmapReserved] = 0x01; }));
    // S15-D23: PrimitiveId, layer and viewport per vertex, and point size and position per primitive, are kept in the
    // layout without an output and counted, not refused.
    for (u8 bit = 0; bit < 3; ++bit) {
        MeshEnvironment env{ValidMeshEnvironment()};
        env.Header()[OmapSystemB] |= static_cast<u8>(1U << bit);
        const IR::Program program{MeshProgram(env)};
        REQUIRE(program.mesh.dropped_lines == 1);
        // R4: the line kept without an output is a degradation of the program (informational).
        REQUIRE(program.info.degradations.Count(Shader::Degradation::MeshHeaderLineWithoutOutput) == 1);
        REQUIRE(program.mesh.vertex_lines.size() == 10);
        REQUIRE(program.mesh.vertex_lines.front() == static_cast<u32>(IR::Attribute::PrimitiveId) + bit);
    }
    for (u8 bit = 3; bit < 8; ++bit) {
        MeshEnvironment env{ValidMeshEnvironment()};
        env.PrimitiveHeader()[OmapSystemB] |= static_cast<u8>(1U << bit);
        const IR::Program program{MeshProgram(env)};
        REQUIRE(program.mesh.dropped_lines == 1);
        REQUIRE(program.info.degradations.Count(Shader::Degradation::MeshHeaderLineWithoutOutput) == 1);
        REQUIRE(program.mesh.primitive_lines.size() == 4);
    }
    REQUIRE(refuses([](MeshEnvironment& env) { SetOutputGeneric(env.PrimitiveHeader(), 0, 0x2); })); // generic 0 twice
    REQUIRE(refuses([](MeshEnvironment& env) { env.Registers()[0] = (env.Registers()[0] & ~0xfU) | 2U; })); // topology
    REQUIRE(refuses([](MeshEnvironment& env) { env.Registers()[0] &= ~(0x1ffU << 4); }));   // no vertices
    REQUIRE(refuses([](MeshEnvironment& env) { env.Registers()[0] &= ~(0x3ffU << 13); }));  // no primitives
    // Viewport per primitive and point size per vertex are carried.
    REQUIRE_FALSE(refuses([](MeshEnvironment& env) { env.PrimitiveHeader()[OmapSystemB] |= 0x04; }));
    REQUIRE_FALSE(refuses([](MeshEnvironment& env) { env.Header()[OmapSystemB] |= 0x08; }));
}

TEST_CASE("Task and mesh programs converge every exit on one return", "[native-shader]") {
    // B4 (S15.37, S15-B3; ASL oracle of S15-D17): @P0 EXIT, then EXIT. Task and mesh programs get one Return that both
    // exits reach (their epilogue lives there); every other stage keeps one Return per exit.
    constexpr u64 Exit = 0xe30000000000000fULL;
    std::vector<u64> code(0x50 / 8);
    for (const u64 word : {Exit | (u64{0} << 16), Exit | (u64{7} << 16)}) {
        if ((code.size() * 8) % 32 == 0) code.push_back(0);
        code.push_back(word);
    }
    const auto returns = [&](Shader::Stage stage) {
        class ExitEnvironment final : public EmptyEnvironment {
        public:
            ExitEnvironment(const std::vector<u64>& code_, Shader::Stage stage_) : code{code_} { stage = stage_; }
            u64 ReadInstruction(u32 address) override { return code.at(address / 8); }
            const std::vector<u64>& code;
        } env{code, stage};
        Shader::ObjectPool<Shader::Maxwell::Flow::Block> flow_pool;
        Shader::ObjectPool<IR::Inst> inst_pool;
        Shader::ObjectPool<IR::Block> block_pool;
        Shader::Maxwell::Flow::CFG cfg{env, flow_pool, 0x50};
        Shader::HostTranslateInfo host;
        Shader::Degradations degradations;
        const auto list = Shader::Maxwell::BuildASL(inst_pool, block_pool, env, cfg, host, degradations);
        u32 count = 0;
        for (const auto& node : list) count += node.type == IR::AbstractSyntaxNode::Type::Return;
        return count;
    };
    REQUIRE(returns(Shader::Stage::Mesh) == 1);
    REQUIRE(returns(Shader::Stage::Task) == 1);
    REQUIRE(returns(Shader::Stage::VertexB) == 2);
    REQUIRE(returns(Shader::Stage::Fragment) == 2);
}

// native-shader-gaps.md M16 (own port of Frizti/Fritchii 691c3a066f): constant propagation folds products by an
// immediate 0 or 1 and the halves an XMAD multiplication by 1 leaves, so a pointer * 1 + offset address shows its
// pointer to storage buffer tracking.
namespace {
/// One block of IR around the real ConstantPropagationPass.
struct FoldProgram {
    Shader::ObjectPool<IR::Inst> pool;
    IR::Block block{pool};
    IR::IREmitter ir{block};
    IR::Program program;
    EmptyEnvironment env;

    IR::U32 Word(u32 offset) { return ir.GetCbuf(ir.Imm32(0U), ir.Imm32(offset)); }
    IR::U32 Half(const IR::U32& value, u32 offset) { return ir.BitFieldExtract(value, ir.Imm32(offset), ir.Imm32(16U), false); }
    /// Keeps a value used, as a register write does in a translated program.
    void Keep(const IR::U32& value, IR::Reg reg = IR::Reg::R9) { ir.SetReg(reg, value); }
    void Run() {
        program.blocks = {&block};
        program.post_order_blocks = {&block};
        Shader::Optimization::ConstantPropagationPass(env, program);
    }
};

/// What the XMAD lowering of value * 1 leaves: lo16 * 1 + ((hi16 * 1 + lo16 * 0) << 16).
IR::U32 XmadTimesOne(IR::IREmitter& ir, const IR::U32& value) {
    const auto half = [&](u32 offset) { return ir.BitFieldExtract(value, ir.Imm32(offset), ir.Imm32(16U), false); };
    const IR::U32 low{ir.IMul(half(0), ir.Imm32(1U))};
    const IR::U32 middle{ir.IAdd(ir.IMul(half(16), ir.Imm32(1U)), ir.IMul(half(0), ir.Imm32(0U)))};
    return ir.IAdd(low, ir.ShiftLeftLogical(middle, ir.Imm32(16U)));
}

bool IsOpcode(const IR::Value& value, IR::Opcode opcode) {
    const IR::Value resolved{value.Resolve()};
    return !resolved.IsImmediate() && resolved.InstRecursive()->GetOpcode() == opcode;
}
} // namespace

TEST_CASE("Constant propagation folds a product by an immediate 0 or 1 in either operand", "[native-shader][fold-multiply]") {
    FoldProgram p;
    const IR::U32 x{p.Word(0x10)};
    const IR::U32 by_one{p.ir.IMul(x, p.ir.Imm32(1U))};
    const IR::U32 one_by{p.ir.IMul(p.ir.Imm32(1U), x)};
    const IR::U32 by_zero{p.ir.IMul(x, p.ir.Imm32(0U))};
    const IR::U32 zero_by{p.ir.IMul(p.ir.Imm32(0U), x)};
    const IR::U32 by_two{p.ir.IMul(x, p.ir.Imm32(2U))};
    const IR::U32 two_by{p.ir.IMul(p.ir.Imm32(2U), x)};
    const IR::U32 both{p.ir.IMul(p.ir.Imm32(6U), p.ir.Imm32(7U))};
    p.Keep(by_one, IR::Reg::R1);
    p.Keep(one_by, IR::Reg::R2);
    p.Keep(by_zero, IR::Reg::R3);
    p.Keep(zero_by, IR::Reg::R4);
    p.Keep(by_two, IR::Reg::R5);
    p.Keep(two_by, IR::Reg::R6);
    p.Keep(both, IR::Reg::R7);
    p.Run();
    REQUIRE(by_one.Resolve() == IR::Value{x});
    REQUIRE(one_by.Resolve() == IR::Value{x});
    REQUIRE(by_zero.Resolve() == IR::Value{0U});
    REQUIRE(zero_by.Resolve() == IR::Value{0U});
    // A product by any other immediate is kept, and two immediates still fold to their product.
    REQUIRE(IsOpcode(by_two, IR::Opcode::IMul32));
    REQUIRE(IsOpcode(two_by, IR::Opcode::IMul32));
    REQUIRE(both.Resolve() == IR::Value{42U});
}

TEST_CASE("Constant propagation recombines the two halves of one value and nothing else", "[native-shader][fold-multiply]") {
    FoldProgram p;
    const IR::U32 a{p.Word(0x10)};
    const IR::U32 b{p.Word(0x14)};
    const auto shifted = [&](const IR::U32& value, u32 shift) { return p.ir.ShiftLeftLogical(p.Half(value, 16), p.ir.Imm32(shift)); };
    const IR::U32 high_first{p.ir.IAdd(shifted(a, 16), p.Half(a, 0))};
    const IR::U32 low_first{p.ir.IAdd(p.Half(a, 0), shifted(a, 16))};
    const IR::U32 two_values{p.ir.IAdd(shifted(a, 16), p.Half(b, 0))};
    const IR::U32 other_shift{p.ir.IAdd(shifted(a, 8), p.Half(a, 0))};
    const IR::U32 high_twice{p.ir.IAdd(shifted(a, 16), p.Half(a, 16))};
    const IR::U32 narrow_low{p.ir.IAdd(shifted(a, 16), p.ir.BitFieldExtract(a, p.ir.Imm32(0U), p.ir.Imm32(15U), false))};
    const IR::U32 signed_high{p.ir.IAdd(p.ir.ShiftLeftLogical(p.ir.BitFieldExtract(a, p.ir.Imm32(16U), p.ir.Imm32(16U), true), p.ir.Imm32(16U)), p.Half(a, 0))};
    p.Keep(high_first, IR::Reg::R1);
    p.Keep(low_first, IR::Reg::R2);
    p.Keep(two_values, IR::Reg::R3);
    p.Keep(other_shift, IR::Reg::R4);
    p.Keep(high_twice, IR::Reg::R5);
    p.Keep(narrow_low, IR::Reg::R6);
    p.Keep(signed_high, IR::Reg::R7);
    p.Run();
    REQUIRE(high_first.Resolve() == IR::Value{a});
    REQUIRE(low_first.Resolve() == IR::Value{a});
    for (const IR::U32& kept : {two_values, other_shift, high_twice, narrow_low, signed_high}) {
        REQUIRE(IsOpcode(kept, IR::Opcode::IAdd32));
    }
}

TEST_CASE("Constant propagation folds what an XMAD multiplication by 1 leaves back to the value", "[native-shader][fold-multiply]") {
    FoldProgram p;
    const IR::U32 a{p.Word(0x10)};
    const IR::U32 product{XmadTimesOne(p.ir, a)};
    p.Keep(product);
    p.Run();
    REQUIRE(product.Resolve() == IR::Value{a});
}

TEST_CASE("A pointer times 1 plus an offset word binds the pointer's buffer", "[native-shader][fold-multiply]") {
    // The Ocarina's sky ambient compute in the reference: IMAD.WIDE pointer * 1 + offset, the offset from another
    // constant buffer. The offset word is not a pointer (bank 1 is not one for this environment), so without the folds
    // the access is not tracked at all; with them it is rebased on the pointer.
    StoreExtentProgram p;
    const IR::U32 pointer{p.Pointer()};
    const IR::U32 offset{p.ir.GetCbuf(p.ir.Imm32(1U), p.ir.Imm32(0U))};
    const IR::U32 low{p.ir.IAdd(XmadTimesOne(p.ir, pointer), offset)};
    const IR::U64 address{p.ir.PackUint2x32(p.ir.CompositeConstruct(low, p.ir.GetCbuf(p.ir.Imm32(0U), p.ir.Imm32(EXTENT_POINTER + 4))))};
    p.ir.SetReg(IR::Reg::R9, IR::U32{p.ir.GlobalAtomicIAdd(address, p.ir.Imm32(3U))});
    p.program.blocks = {&p.block};
    p.program.post_order_blocks = {&p.block};
    Shader::Optimization::ConstantPropagationPass(p.env, p.program);
    p.Run();
    REQUIRE(p.program.info.untracked_global_accesses == 0);
    REQUIRE(p.program.info.storage_buffers_descriptors.size() == 1);
    REQUIRE(p.Descriptor().is_written);
    const bool rebased = std::ranges::any_of(p.block.Instructions(), [](const IR::Inst& inst) {
        return inst.GetOpcode() == IR::Opcode::StorageAtomicIAdd32;
    });
    REQUIRE(rebased);
}

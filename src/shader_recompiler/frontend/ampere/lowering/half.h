// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The half-precision family of the native lowering (native-shader-gaps.md S16.2, S16.10, run C): HADD2 (0x230, 0x430,
// 0x630), HMUL2 (0x232, 0x832, 0xa32), HFMA2 (0x231, 0x431, 0x631, 0x831, 0xa31), HSETP2 (0x234, 0x434), HSET2 (0x233,
// 0x433, 0x633), HMNMX2 (0x240, 0x840) and the F2FP pack (0x23e, 0xa3e). One function per form of the switch of
// LowerToMaxwellPass, the body moved as it was; reached through lowering/dispatch.h. The half sources are read by
// Context::HalfSourceOf and ExtractHalf (lowering/context.h). The driver's epilogue still knows HFMA2 by its original
// opcode: it redirects a branch that targets the next instruction past the register-pressure suffix.
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <optional>
#include <span>
#include <string_view>
#include <vector>
#include "common/common_types.h"
#include "shader_recompiler/frontend/ampere/lowering/context.h"
#include "shader_recompiler/frontend/ampere/lowering/encodings.h"
#include "shader_recompiler/frontend/ampere/lowering/registers.h"

namespace Shader::Ampere::Lowering {

/// 0x230, 0x430, 0x630: HADD2
inline Outcome LowerHalfAdd(Context& ctx) {
    if (ctx.insn.Bits(76, 1) || ctx.insn.Bits(79, 1) || ctx.insn.Bits(81, 10) ||
        (ctx.opcode != 0x630 && ctx.insn.Bits(91, 1)))
        return ctx.Fail("native half add mode");
    const auto a = ctx.HalfSourceOf(0);
    const auto b = ctx.HalfSourceOf(ctx.opcode == 0x230 ? 1 : 2);
    if (ctx.insn.Bits(78, 1)) {
        if (a.reg != 255 || !a.negate || a.absolute || a.swizzle != 0 ||
            b.swizzle < 2 || ctx.insn.Bits(77, 1) || ctx.insn.Bits(80, 1))
            return ctx.Fail("native float-output half add mode");
        ctx.ExtractHalf(b, 0, static_cast<u32>(ctx.dest));
    } else {
        ctx.Emit(ctx.Base(MaxwellOp::HAdd2Register) | (u64{a.reg} << 8) | (u64{b.reg} << 20) |
             (u64{b.swizzle} << 28) | (u64{b.absolute} << 30) | (u64{b.negate} << 31) |
             (u64{ctx.insn.Bits(77, 1)} << 32) | (u64{ctx.insn.Bits(80, 1)} << 39) |
             (u64{a.negate} << 43) | (u64{a.absolute} << 44) | (u64{a.swizzle} << 47));
    }
    return Outcome::Lowered;
}

/// 0x232, 0x832, 0xa32: HMUL2
inline Outcome LowerHalfMultiply(Context& ctx) {
    if (ctx.insn.Bits(78, 2) || ctx.insn.Bits(81, 10) || (ctx.opcode != 0xa32 && ctx.insn.Bits(91, 1)))
        return ctx.Fail("native half multiply mode");
    const auto a = ctx.HalfSourceOf(0), b = ctx.HalfSourceOf(1);
    const u32 precision = ctx.insn.Bits(76, 1) ? 2 : ctx.insn.Bits(80, 1);
    ctx.Emit(ctx.Base(MaxwellOp::HMul2Register) | (u64{a.reg} << 8) | (u64{b.reg} << 20) |
         (u64{b.swizzle} << 28) | (u64{b.absolute} << 30) | (u64{a.negate != b.negate} << 31) |
         (u64{ctx.insn.Bits(77, 1)} << 32) | (u64{precision} << 39) |
         (u64{a.absolute} << 44) | (u64{a.swizzle} << 47));
    return Outcome::Lowered;
}

/// 0x231, 0x431, 0x631, 0x831, 0xa31: HFMA2
inline Outcome LowerHalfFusedMultiplyAdd(Context& ctx) {
    const bool relu = ctx.insn.Bits(79, 1) != 0;
    if (ctx.insn.Bits(78, 1) || ctx.insn.Bits(85, 1) ||
        (ctx.opcode != 0x631 && ctx.opcode != 0xa31 && ctx.insn.Bits(91, 1)) ||
        (relu ? ctx.insn.Bits(77, 1) != 0 : ctx.insn.Bits(87, 4) != 0))
        return ctx.Fail("native half fused multiply-add mode");
    if (relu && ctx.native_predicate != 7) {
        // Guard the whole expansion before its temporary P6 updates.
        ctx.program.relocations.push_back({static_cast<u32>(ctx.program.result.instructions.size()), ctx.index + 1});
        ctx.Emit(MaxwellOp::Bra | (u64{ctx.native_predicate ^ 8U} << 16));
        ctx.predicate = u64{7} << 16;
    }
    auto a = ctx.HalfSourceOf(0);
    auto b = ctx.HalfSourceOf(1);
    const auto c = ctx.HalfSourceOf(2);
    if (ctx.insn.Bits(86, 1)) {
        if (b.swizzle != 0 || b.absolute || b.reg >= 250)
            return ctx.Fail("native half mixed-sign source mode");
        // H0_NH1 swaps the FP16 halves and negates the new low half (ported from Eglantine 77952c8d
        // / zortos293/lichii lower_to_maxwell.h:692).
        ctx.Emit(MaxwellOp::ShfLeftImmediate | ctx.predicate | ScratchB | (u64{b.reg} << 8) |
                 (u64{16} << 20) | (u64{b.reg} << 39));
        ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchB | (u64{ScratchB} << 8) |
                 (u64{0x8000} << 20) | (u64{2} << 53));
        b.reg = ScratchB;
    }
    if (b.absolute || c.absolute || (a.absolute && a.reg >= 248))
        return ctx.Fail("native half fused multiply-add absolute source");
    if (a.absolute) {
        ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchA | (u64{a.reg} << 8) |
             (u64{a.swizzle == 1 ? 0x7fffffffU : 0x7fff7fffU} << 20));
        a.reg = ScratchA;
        a.absolute = false;
    }
    const u32 precision = ctx.insn.Bits(76, 1) ? 2 : ctx.insn.Bits(80, 1);
    ctx.Emit(MaxwellOp::HFma2Register | ctx.predicate | (relu ? ScratchE : ctx.dest) | (u64{a.reg} << 8) | (u64{b.reg} << 20) |
         (u64{b.swizzle} << 28) | (u64{c.negate} << 30) | (u64{a.negate != b.negate} << 31) |
         (u64{ctx.insn.Bits(77, 1)} << 32) | (u64{c.swizzle} << 35) |
         (u64{precision} << 37) | (u64{c.reg} << 39) | (u64{a.swizzle} << 47));
    if (relu) {
        // Ampere's trailing predicate enables ReLU; it is not a predicate output.
        // Keep the ordinary FMA result when it is false, including negative zero (ported from
        // zortos293/lichii lower_to_maxwell.h:715).
        const u32 relu_predicate = ctx.insn.Bits(87, 4);
        if (relu_predicate != 7) {
            ctx.Emit(ctx.Base(MaxwellOp::MovRegister) | (u64{ScratchE} << 20) | (u64{15} << 39));
            ctx.program.relocations.push_back(
                {static_cast<u32>(ctx.program.result.instructions.size()), ctx.index + 1});
            ctx.Emit(MaxwellOp::Bra | (u64{relu_predicate ^ 8U} << 16));
        }
        // Clamp the rounded binary16 lanes, preserving positive infinity
        // and canonicalizing either sign of NaN without saturating to one.
        ctx.SavePredicate();
        for (u32 lane = 0; lane < 2; ++lane) {
            ctx.Emit(MaxwellOp::ShrImmediatePt | ScratchB | (u64{ScratchE} << 8) | (u64{lane * 16} << 20));
            ctx.Emit(MaxwellOp::Lop32ImmediatePt | ScratchB | (u64{ScratchB} << 8) | (u64{0xffff} << 20));
            ctx.Emit(MaxwellOp::Lop32ImmediatePt | ScratchC | (u64{ScratchB} << 8) | (u64{0x7fff} << 20));
            ctx.MovImm(ScratchA, 0x7c00);
            ctx.Emit(MaxwellOp::ISetpRegisterPt | 7 | (u64{6} << 3) | (u64{ScratchA} << 8) |
                 (u64{ScratchC} << 20) | (u64{7} << 39) | (u64{1} << 49));
            ctx.Emit(MaxwellOp::ShrImmediatePt | ScratchC | (u64{ScratchB} << 8) | (u64{15} << 20));
            ctx.MovImm(ScratchA, 1);
            ctx.Emit(MaxwellOp::IAddRegisterPt | ScratchC | (u64{ScratchC} << 8) | (u64{ScratchA} << 20) | (u64{1} << 48));
            ctx.Emit(MaxwellOp::LopRegisterPt | ScratchB | (u64{ScratchB} << 8) | (u64{ScratchC} << 20) | (u64{7} << 48));
            ctx.MovImm(ScratchA, 0x7fff);
            ctx.Emit(MaxwellOp::SelRegisterPt | ScratchB | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) | (u64{6} << 39));
            if (lane == 0) {
                ctx.Emit(ctx.Base(MaxwellOp::MovRegister) | (u64{ScratchB} << 20) | (u64{15} << 39));
            } else {
                ctx.Emit(MaxwellOp::ShlImmediatePt | ScratchB | (u64{ScratchB} << 8) | (u64{16} << 20));
                ctx.Emit(ctx.Base(MaxwellOp::LopRegister) | (ctx.dest << 8) | (u64{ScratchB} << 20) |
                     (u64{1} << 41) | (u64{7} << 48));
            }
        }
        ctx.RestorePredicate();
    }
    return Outcome::Lowered;
}

/// 0x234: HSETP2, register B (from Eglantine): B swizzle 60-61, abs 62, neg 63;
/// A swizzle 74-75 (neg 72, abs 73), combine 69-70, H_AND 71,
/// compare 76-79, FTZ 80, P/Q 81-86, input predicate 87-90.
inline Outcome LowerHalfSetPredicateRegister(Context& ctx) {
    if ((ctx.insn.words[1] & 0x0fffff00U) || ctx.insn.Bits(64, 5))
        return ctx.Fail("native half comparison mode");
    ctx.Emit(MaxwellOp::HSetp2Register | ctx.predicate | ctx.insn.Bits(84, 3) | (u64{ctx.insn.Bits(81, 3)} << 3) |
         (u64{ctx.insn.Bits(80, 1)} << 6) | (u64{ctx.Reg(24)} << 8) |
         (u64{ctx.Reg(32)} << 20) | (u64{ctx.insn.Bits(60, 2)} << 28) |
         (u64{ctx.insn.Bits(62, 1)} << 30) | (u64{ctx.insn.Bits(63, 1)} << 31) |
         (u64{ctx.insn.Bits(76, 4)} << 35) | (u64{ctx.insn.Bits(87, 3)} << 39) |
         (u64{ctx.insn.Bits(90, 1)} << 42) | (u64{ctx.insn.Bits(72, 1)} << 43) |
         (u64{ctx.insn.Bits(73, 1)} << 44) | (u64{ctx.insn.Bits(69, 2)} << 45) |
         (u64{ctx.insn.Bits(74, 2)} << 47) | (u64{ctx.insn.Bits(71, 1)} << 49));
    return Outcome::Lowered;
}

/// 0x434: HSETP2.<compare>.AND, packed immediate and independent half predicates.
inline Outcome LowerHalfSetPredicateImmediate(Context& ctx) {
    // The compare (76-79), the combining predicate (87-90, negated by 90), the combine operation (69-70), H_AND (71),
    // and A's negate/abs (72-73) use Maxwell's numbering, as in the register form above; bits 64-68, FTZ (80)
    // and everything above bit 90 stay zero.
    if (ctx.insn.Bits(16, 8) || (ctx.insn.words[2] & ~0x07feffe0U) ||
        (ctx.insn.Bits(74, 2) != 0 && ctx.insn.Bits(74, 2) != 2))
        return ctx.Fail("native packed half predicate mode");
    const auto a = ctx.HalfSourceOf(0), b = ctx.HalfSourceOf(2);
    ctx.Emit(MaxwellOp::HSetp2Register | ctx.predicate | (u64{ctx.insn.Bits(81, 3)} << 3) |
         ctx.insn.Bits(84, 3) | (u64{a.reg} << 8) | (u64{b.reg} << 20) |
         (u64{ctx.insn.Bits(76, 4)} << 35) | (u64{ctx.insn.Bits(87, 3)} << 39) | (u64{ctx.insn.Bits(90, 1)} << 42) |
         (u64{a.negate} << 43) | (u64{a.absolute} << 44) |
         (u64{ctx.insn.Bits(69, 2)} << 45) | (u64{a.swizzle} << 47) | (u64{ctx.insn.Bits(71, 1)} << 49));
    return Outcome::Lowered;
}

/// 0x233, 0x433, 0x633: HSET2, packed half comparisons and predicate combination.
inline Outcome LowerHalfSet(Context& ctx) {
    const u32 combine = ctx.insn.Bits(69, 2);
    if (ctx.insn.Bits(64, 5) || combine > 2 || ctx.insn.Bits(81, 6) ||
        (ctx.opcode != 0x633 && ctx.insn.Bits(91, 1)) ||
        (ctx.opcode == 0x233 && (ctx.insn.words[1] & 0x0fffff00U)))
        return ctx.Fail("native packed half comparison mode");
    const auto a = ctx.HalfSourceOf(0), b = ctx.HalfSourceOf(ctx.opcode == 0x233 ? 1 : 2);
    ctx.Emit(ctx.Base(MaxwellOp::HSet2Register) | (u64{a.reg} << 8) | (u64{b.reg} << 20) |
         (u64{b.swizzle} << 28) | (u64{b.absolute} << 30) | (u64{b.negate} << 31) |
         (u64{ctx.insn.Bits(76, 4)} << 35) | (u64{ctx.insn.Bits(87, 4)} << 39) |
         (u64{a.negate} << 43) | (u64{a.absolute} << 44) | (u64{combine} << 45) |
         (u64{a.swizzle} << 47) | (u64{ctx.insn.Bits(71, 1)} << 49) | (u64{ctx.insn.Bits(80, 1)} << 50));
    return Outcome::Lowered;
}

/// 0x240, 0x840: HMNMX2, exact half promotion for min/max
inline Outcome LowerHalfMinMax(Context& ctx) {
    if (ctx.insn.Bits(76, 11) || ctx.insn.Bits(91, 1))
        return ctx.Fail("native half min/max mode");
    const auto a = ctx.HalfSourceOf(0);
    const auto b = ctx.opcode == 0x840 ? HalfSource{255, 0, false, false} : ctx.HalfSourceOf(1);
    if (a.swizzle == 1 || b.swizzle == 1 || b.reg >= 250 && b.reg != 255)
        return ctx.Fail("native half min/max source mode");
    for (u32 lane = 0; lane < 2; ++lane) {
        ctx.ExtractHalf(a, lane, ScratchA);
        if (ctx.opcode == 0x840) {
            const u32 half = (ctx.insn.words[1] >> (lane * 16)) & 0xffff;
            ctx.MovImm(ScratchB, half);
            ctx.ExtractHalf(HalfSource{ScratchB, 2, false, false}, 0, ScratchB);
        } else {
            ctx.ExtractHalf(b, lane, ScratchB);
        }
        const u32 target = lane == 0 ? ScratchC : ScratchA;
        ctx.Emit(MaxwellOp::FMnmxRegister | ctx.predicate | target | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) |
             (u64{ctx.insn.Bits(87, 3)} << 39) | (u64{ctx.insn.Bits(90, 1)} << 42));
        ctx.Emit(MaxwellOp::F2FRegister | ctx.predicate | target | (u64{1} << 8) |
             (u64{2} << 10) | (u64{target} << 20));
    }
    ctx.Emit(ctx.Base(MaxwellOp::IScaddRegister) | (u64{ScratchA} << 8) | (u64{ScratchC} << 20) | (u64{16} << 39));
    return Outcome::Lowered;
}

/// 0xc3e: F2FP.PACK_AB with a uniform second source (ported from lichii lower_to_maxwell.h:607).
inline Outcome LowerPackHalfUniform(Context& ctx) {
    const u32 source = ctx.UniformRegister(ctx.insn.Bits(32, 8));
    if (ctx.Reg(24) == 255 && !(ctx.insn.words[1] & ~0xffU) &&
        ctx.insn.words[2] == 0x080000ff && source != ~0U) {
        ctx.Emit(ctx.Base(MaxwellOp::F2FRegister) | (u64{1} << 8) | (u64{2} << 10) |
             (u64{source} << 20));
        ctx.Emit(MaxwellOp::FSetRegister | ctx.predicate | ScratchA | (u64{source} << 8) |
             (u64{source} << 20) | (u64{7} << 39) | (u64{8} << 48));
        ctx.MovImm(ScratchB, 0x7e00);
        ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
             (u64{ScratchB} << 20) | (u64{7} << 48));
        ctx.Emit(ctx.Base(MaxwellOp::LopRegister) | (ctx.dest << 8) | (u64{ScratchA} << 20) |
             (u64{1} << 41) | (u64{7} << 48));
        return Outcome::Lowered;
    }
    if (ctx.insn.Bits(62, 2) || ctx.insn.Bits(73, 5) || ctx.insn.Bits(79, 2) ||
        ctx.insn.Bits(81, 10) || !ctx.insn.Bits(91, 1) || ctx.insn.Bits(72, 1) ||
        (ctx.insn.words[1] & ~0xffU) || source == ~0U) {
        return ctx.Fail("native uniform float packing mode");
    }
    const bool merge = ctx.insn.Bits(78, 1);
    const u32 a = merge ? ctx.Reg(64) : ctx.Reg(24);
    if (merge) {
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | ScratchA | (u64{a} << 20) | (u64{15} << 39));
    } else {
        ctx.Emit(MaxwellOp::F2FRegister | ctx.predicate | ScratchA | (u64{1} << 8) |
             (u64{2} << 10) | (u64{a} << 20));
    }
    ctx.Emit(MaxwellOp::F2FRegister | ctx.predicate | ScratchB | (u64{1} << 8) |
         (u64{2} << 10) | (u64{source} << 20));
    ctx.Emit(ctx.Base(MaxwellOp::IScaddRegister) | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) | (u64{16} << 39));
    return Outcome::Lowered;
}

/// 0x23e, 0xa3e: F2FP.PACK_AB / MERGE_C, round-to-nearest
inline Outcome LowerPackHalf(Context& ctx) {
    if (ctx.insn.Bits(62, 2) || ctx.insn.Bits(73, 5) || ctx.insn.Bits(79, 2) ||
        ctx.insn.Bits(81, 10) || (ctx.opcode != 0xa3e && ctx.insn.Bits(91, 1))) {
        return ctx.Fail("native float packing modifiers");
    }
    const bool merge = ctx.insn.Bits(78, 1);
    if (ctx.insn.Bits(72, 1)) return ctx.Fail("native float packing selector");
    const u32 a = merge ? ctx.Operand(2, false) : ctx.Operand(0, false);
    const u32 b = ctx.Operand(1, false);
    // Canonical F2F writes the converted half in its low 16 bits.
    if (merge) {
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | ScratchA | (u64{a} << 20) | (u64{15} << 39));
    } else {
        ctx.Emit(MaxwellOp::F2FRegister | ctx.predicate | ScratchA | (u64{1} << 8) |
             (u64{2} << 10) | (u64{a} << 20));
    }
    ctx.Emit(MaxwellOp::F2FRegister | ctx.predicate | ScratchB | (u64{1} << 8) |
         (u64{2} << 10) | (u64{b} << 20));
    ctx.Emit(ctx.Base(MaxwellOp::IScaddRegister) | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) | (u64{16} << 39));
    return Outcome::Lowered;
}

// Register operands (lowering/operands.h), as the register shadowing had them: Rd, Ra at 24, Rb at 32 in the register
// form, Rc at 64.
inline constexpr RegisterOperand HalfImmediateRegisters[]{Dst(16), Src(24)};
inline constexpr RegisterOperand HalfRegisterRegisters[]{Dst(16), Src(24), Src(32)};
inline constexpr RegisterOperand HalfFusedImmediateRegisters[]{Dst(16), Src(24), Src(64)};
inline constexpr RegisterOperand HalfFusedRegisters[]{Dst(16), Src(24), Src(32), Src(64)};

// The other half-precision forms: Rd, A at 24, B at 32 in the register form or at 64 in the immediate-C and
// constant-C forms, C at 64 where the form has one; HSETP2 writes predicates; F2FP reads A, B and the merged C.
inline constexpr RegisterOperand HalfTwoRegisters[]{Dst(16), Src(24), Src(32)};
inline constexpr RegisterOperand HalfOneRegisters[]{Dst(16), Src(24)};
inline constexpr RegisterOperand HalfFusedOtherRegisters[]{Dst(16), Src(24), Src(64)};
inline constexpr RegisterOperand HalfSetPredicateRegisters[]{Src(24), Src(32)};
inline constexpr RegisterOperand HalfSetPredicateImmediateRegisters[]{Src(24)};
inline constexpr RegisterOperand HalfPackRegisters[]{Dst(16), Src(24), Src(32), Src(64)};

inline constexpr std::array HalfHandlers{
    HandlerEntry{.opcode = 0x230, .handler = &LowerHalfAdd, .registers = Declare(HalfFusedRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x430, .handler = &LowerHalfAdd, .registers = Declare(HalfOneRegisters)},
    HandlerEntry{.opcode = 0x630, .handler = &LowerHalfAdd, .registers = Declare(HalfOneRegisters)},
    HandlerEntry{.opcode = 0x232, .handler = &LowerHalfMultiply, .registers = Declare(HalfTwoRegisters)},
    HandlerEntry{.opcode = 0x832, .handler = &LowerHalfMultiply, .registers = Declare(HalfOneRegisters)},
    HandlerEntry{.opcode = 0xa32, .handler = &LowerHalfMultiply, .registers = Declare(HalfOneRegisters)},
    // Bit 90 (the negation of the .RELU condition predicate, 87-90) is unknown to every HFma2 row; the form decodes the
    // four bits as one predicate (since 0b1ba0db, the Fire Emblem work; the suite's conditional half ReLU case).
    HandlerEntry{.opcode = 0x231, .handler = &LowerHalfFusedMultiplyAdd, .extra_known = {0, 0, 0x04000000U, 0}, .registers = Declare(HalfFusedRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x431, .handler = &LowerHalfFusedMultiplyAdd, .extra_known = {0, 0, 0x04000000U, 0}, .registers = Declare(HalfFusedOtherRegisters)},
    HandlerEntry{.opcode = 0x631, .handler = &LowerHalfFusedMultiplyAdd, .extra_known = {0, 0, 0x04000000U, 0}, .registers = Declare(HalfFusedOtherRegisters)},
    HandlerEntry{.opcode = 0x831, .handler = &LowerHalfFusedMultiplyAdd, .extra_known = {0, 0, 0x04000000U, 0}, .registers = Declare(HalfFusedImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa31, .handler = &LowerHalfFusedMultiplyAdd, .extra_known = {0, 0, 0x04000000U, 0}, .registers = Declare(HalfFusedOtherRegisters)},
    HandlerEntry{.opcode = 0x234, .handler = &LowerHalfSetPredicateRegister, .registers = Declare(HalfSetPredicateRegisters)},
    HandlerEntry{.opcode = 0x434, .handler = &LowerHalfSetPredicateImmediate, .registers = Declare(HalfSetPredicateImmediateRegisters)},
    HandlerEntry{.opcode = 0x233, .handler = &LowerHalfSet, .registers = Declare(HalfRegisterRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x433, .handler = &LowerHalfSet, .registers = Declare(HalfImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x633, .handler = &LowerHalfSet, .registers = Declare(HalfImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x240, .handler = &LowerHalfMinMax, .registers = Declare(HalfTwoRegisters)},
    HandlerEntry{.opcode = 0x840, .handler = &LowerHalfMinMax, .registers = Declare(HalfOneRegisters)},
    HandlerEntry{.opcode = 0x23e, .handler = &LowerPackHalf, .registers = Declare(HalfPackRegisters)},
    HandlerEntry{.opcode = 0xa3e, .handler = &LowerPackHalf, .registers = Declare(HalfFusedOtherRegisters)},
    HandlerEntry{.opcode = 0xc3e, .handler = &LowerPackHalfUniform, .registers = Declare(HalfFusedOtherRegisters, Shadow::Borrow)},
};

} // namespace Shader::Ampere::Lowering

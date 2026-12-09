// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The vector integer add, address and logic family of the native lowering (native-shader-gaps.md S16.2, S16.10, run C):
// IADD3 (0x210, 0x810, 0xa10, 0xc10), LEA (0xa11; 0x211, 0x811, 0xc11), LOP3 (0x212, 0x812, 0xa12, 0xc12), IMNMX
// (0x217, 0x817, 0xa17, 0xc17), IABS (0x213, 0xa13, 0xc13) and SEL/FSEL (0x207, 0x807, 0xa07, 0xc07, 0x208, 0x808,
// 0xa08). One function per form of the switch of LowerToMaxwellPass, the body moved as it was; reached through
// lowering/dispatch.h on the opcode after the uniform remapping. That remapping runs in the driver before the table:
// the uniform UIADD3 0x290/0x890, ULEA 0x291/0x891 and ULOP3 0x292/0x892 arrive here as 0x210/0x810, 0x211/0x811 and
// 0x212/0x812 with their registers mapped (the bodies test ctx.original_opcode), and 0x290, 0x890, 0x892 and 0x292
// with a predicate output run in the uniform predicate bank the driver swaps in and out (ctx.uniform_predicate_bank).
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

/// 0x210, 0x810, 0xa10, 0xc10: IADD3, including a uniform second source.
inline Outcome LowerIntegerAdd3(Context& ctx) {
    if (ctx.opcode == 0xc10 && ((ctx.insn.words[1] & ~0x800000ffU) || !ctx.insn.Bits(91, 1)))
        return ctx.Fail("native uniform add source mode");
    if ((ctx.insn.words[2] & ~(0x000e0000U | ((ctx.opcode == 0xc10 || ctx.opcode == 0xa10) ? 0x08000000U : 0U))) == 0x07f1e0ffU && ctx.insn.Bits(81, 3) != 7 &&
        (ctx.opcode == 0x810 || !ctx.insn.Bits(63, 1))) {
        const u32 a = ctx.Reg(24);
        if ((a >= 250 && a != 255) || (ctx.dest >= 250 && ctx.dest != 255) ||
            (ctx.opcode != 0x810 && ctx.insn.Bits(63, 1)) ||
            (ctx.opcode == 0x210 && (ctx.insn.words[1] & ~0xffU)))
            return ctx.Fail("native add carry source mode");
        const u32 b = ctx.Operand(1, false);
        if (ctx.opcode == 0x210 && b >= 250 && b != 255)
            return ctx.Fail("native add carry reserved register");
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | ScratchC | (u64{15} << 39) | (u64{b} << 20));
        const u32 target = ctx.dest == 255 ? ScratchA : static_cast<u32>(ctx.dest);
        ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | target | (u64{a} << 8) | (u64{ScratchC} << 20));
        ctx.Emit(MaxwellOp::ISetpRegister | ctx.predicate | 7 | (u64{ctx.insn.Bits(81, 3)} << 3) |
             (u64{target} << 8) | (u64{ScratchC} << 20) | (u64{7} << 39) | (u64{1} << 49));
        return Outcome::Lowered;
    }
    if (ctx.opcode == 0xa10 && ctx.insn.Bits(74, 1) && !ctx.insn.Bits(62, 2) &&
        (ctx.insn.words[2] & ~0x0f800000U) == 0x007fe4ffU) {
        const u32 b = ctx.Operand(1, false);
        ctx.MovImm(ScratchA, 1);
        ctx.Emit(MaxwellOp::SelRegister | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{255} << 20) |
            (u64{ctx.insn.Bits(87, 3)} << 39) | (u64{ctx.insn.Bits(90, 1)} << 42));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{ctx.Reg(24)} << 8) | (u64{b} << 20));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (ctx.dest << 8) | (u64{ScratchA} << 20));
        return Outcome::Lowered;
    }
    const bool extended_add = ctx.insn.Bits(74, 1);
    const bool negate_a = ctx.insn.Bits(72, 1), negate_b = ctx.opcode != 0x810 && ctx.insn.Bits(63, 1);
    const bool negate_c = ctx.insn.Bits(75, 1);
    const bool outputs_carry = ctx.insn.Bits(81, 3) != 7 || ctx.insn.Bits(84, 3) != 7;
    if (extended_add || negate_c || ctx.insn.Bits(84, 3) != 7 ||
        (outputs_carry && (ctx.Reg(64) != 255 || negate_a || negate_b))) {
        const u32 a = ctx.Reg(24), c = ctx.Reg(64);
        const u32 first_output = ctx.insn.Bits(81, 3), second_output = ctx.insn.Bits(84, 3);
        if (ctx.guarded_uniform || (first_output != 7 && first_output == second_output) ||
            (ctx.opcode == 0xa10 && (ctx.insn.Bits(62, 1) || (!ctx.IsBindlessCbuf() && ctx.insn.Bits(54, 5) >= 18))) || ctx.insn.Bits(73, 1) || ctx.insn.Bits(76, 1) ||
            (a >= 250 && a != 255) || (c >= 250 && c != 255) ||
            (ctx.dest >= 250 && ctx.dest != 255) ||
            (ctx.opcode == 0x210 && ((ctx.insn.words[1] & ~0x800000ffU) ||
                (ctx.Reg(32) >= 250 && ctx.Reg(32) != 255))) ||
            (!extended_add && (ctx.insn.Bits(77, 4) != 15 || ctx.insn.Bits(87, 4) != 15)))
            return ctx.Fail("native three-input carry mode");
        const auto move = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
        };
        const auto invert = [&](u32 target) {
            ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | target | (u64{255} << 8) |
                 (u64{target} << 20) | (u64{1} << 40) | (u64{3} << 41) | (u64{7} << 48));
        };
        const auto accumulate = [&](u32 source) {
            ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchD | (u64{ScratchD} << 8) |
                 (u64{source} << 20) | (u64{1} << 47));
            ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchE | (u64{ScratchE} << 8) |
                 (u64{255} << 20) | (u64{1} << 43));
        };
        move(ScratchA, a);
        const u32 b = ctx.Operand(1, false);
        move(ScratchB, b);
        move(ScratchC, c);
        if (negate_a) invert(ScratchA);
        if (negate_b) invert(ScratchB);
        if (negate_c) invert(ScratchC);
        ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchD | (u64{ScratchA} << 8) |
             (u64{ScratchB} << 20) | (u64{1} << 47));
        ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchE | (u64{255} << 8) |
             (u64{255} << 20) | (u64{1} << 43));
        accumulate(ScratchC);
        if (extended_add) {
            for (u32 carry : {ctx.insn.Bits(87, 4), ctx.insn.Bits(77, 4)}) {
                if (carry == 15) continue;
                ctx.MovImm(ScratchA, 1);
                if (carry != 7)
                    ctx.Emit(MaxwellOp::SelRegister | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
                         (u64{255} << 20) | (u64{carry & 7} << 39) | (u64{carry >> 3} << 42));
                accumulate(ScratchA);
            }
        } else {
            const u32 additions = static_cast<u32>(negate_a) + static_cast<u32>(negate_b) + static_cast<u32>(negate_c);
            if (additions) { ctx.MovImm(ScratchA, additions); accumulate(ScratchA); }
        }
        if (ctx.dest != 255) move(static_cast<u32>(ctx.dest), ScratchD);
        std::array<u32, 2> outputs{0, 1};
        if ((ctx.native_predicate & 7) != 7 && first_output == (ctx.native_predicate & 7))
            std::swap(outputs[0], outputs[1]);
        for (u32 output : outputs) {
            const u32 target = ctx.insn.Bits(81 + output * 3, 3);
            if (target == 7) continue;
            ctx.MovImm(ScratchA, output + 1);
            ctx.Emit(MaxwellOp::ISetpRegister | ctx.predicate | 7 | (u64{target} << 3) |
                 (u64{ScratchE} << 8) | (u64{ScratchA} << 20) | (u64{7} << 39) | (u64{6} << 49));
        }
        return Outcome::Lowered;
    }
    if (ctx.Reg(64) != 255 && !(ctx.insn.Bits(73, 4) & ~4U) && ctx.insn.Bits(77, 7) == 0x7f && ctx.insn.Bits(84, 7) == 0x7f) {
        const u32 b = ctx.Operand(1, false);
        ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchA | (u64{ctx.Reg(24)} << 8) |
            (u64{b} << 20) | (u64{negate_b} << 48) | (u64{ctx.insn.Bits(72, 1)} << 49));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) | (u64{ctx.Reg(64)} << 20) |
             (u64{ctx.insn.Bits(75, 1)} << 48));
        return Outcome::Lowered;
    }
    if (ctx.Reg(64) != 255 || ctx.insn.Bits(73, 4) || ctx.insn.Bits(77, 7) != 0x7f || ctx.insn.Bits(84, 7) != 0x7f) return ctx.Fail("native integer carry/third source");
    if (ctx.opcode == 0xa10 || ctx.opcode == 0xc10) {
        const u32 b = ctx.Operand(1, false);
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{ctx.Reg(24)} << 8) | (u64{b} << 20) |
            (u64{ctx.insn.Bits(63, 1)} << 48) | (u64{ctx.insn.Bits(72, 1)} << 49));
    } else if (ctx.opcode == 0x210) {
        if (ctx.insn.words[1] & ~0x800000ffU) return ctx.Fail("native integer add register modifiers");
        const u32 b = ctx.Reg(32);
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{ctx.Reg(24)} << 8) |
             (u64{b} << 20) | (u64{ctx.insn.Bits(63, 1)} << 48) | (u64{ctx.insn.Bits(72, 1)} << 49));
    } else {
        ctx.Emit(ctx.Base(MaxwellOp::IAdd32Immediate) | (u64{ctx.Reg(24)} << 8) | (u64{ctx.insn.words[1]} << 20) | (u64{ctx.insn.Bits(72, 1)} << 56));
    }
    return Outcome::Lowered;
}

/// 0xa11: LEA with constant base and carry predicate.
inline Outcome LowerLeaConstantBase(Context& ctx) {
    if ((ctx.insn.words[2] & ~(0x0f80f800U | 0xffU)) == 0x000f0400U && !ctx.insn.Bits(62, 2)) {
        const u32 base_high = ctx.Operand(1, false);
        ctx.Emit(MaxwellOp::ShfLeftImmediate | ctx.predicate | ScratchA | (u64{ctx.Reg(24)} << 8) |
             (u64{ctx.Reg(64)} << 39) | (u64{ctx.insn.Bits(75, 5)} << 20));
        ctx.MovImm(ScratchC, 1);
        ctx.Emit(MaxwellOp::SelRegister | ctx.predicate | ScratchC | (u64{ScratchC} << 8) | (u64{255} << 20) |
             (u64{ctx.insn.Bits(87, 4)} << 39));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) | (u64{base_high} << 20));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (ctx.dest << 8) | (u64{ScratchC} << 20));
        return Outcome::Lowered;
    }
    if ((ctx.insn.words[2] & ~(0x0f800000U | 0x0000f800U)) == 0x000f06ff && !ctx.insn.Bits(62, 2)) {
        const u32 source = ctx.Reg(24), base_high = ctx.Operand(1, false);
        ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ScratchA | (u64{source} << 8) |
             (u64{32 - ctx.insn.Bits(75, 5)} << 20) | (u64{1} << 48));
        ctx.MovImm(ScratchC, 1);
        ctx.Emit(MaxwellOp::SelRegister | ctx.predicate | ScratchC | (u64{ScratchC} << 8) | (u64{255} << 20) |
             (u64{ctx.insn.Bits(87, 3)} << 39) | (u64{ctx.insn.Bits(90, 1)} << 42));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) | (u64{base_high} << 20));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (ctx.dest << 8) | (u64{ScratchC} << 20));
        return Outcome::Lowered;
    }
    if (ctx.insn.Bits(80, 1)) {
        if (ctx.insn.Bits(72, 1) || ctx.insn.Bits(74, 1) || ctx.insn.Bits(81, 3) != 7 ||
            ctx.Reg(64) != 255 || ctx.insn.Bits(62, 2))
            return ctx.Fail("native constant high effective address mode");
        const u32 b = ctx.Operand(1, false);
        ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ScratchA | (u64{ctx.Reg(24)} << 8) |
             (u64{32 - ctx.insn.Bits(75, 5)} << 20));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) | (u64{b} << 20));
        return Outcome::Lowered;
    }
    const u32 carry_out = ctx.insn.Bits(81, 3);
    if (ctx.insn.Bits(72, 1) || ctx.insn.Bits(74, 1) || ctx.insn.Bits(80, 1) ||
        ctx.insn.Bits(62, 1) || (carry_out != 7 && ctx.insn.Bits(63, 1)))
        return ctx.Fail("native constant LEA carry mode");
    const u32 b = ctx.Operand(1, false);
    ctx.Emit(ctx.Base(MaxwellOp::IScaddRegister) | (u64{ctx.Reg(24)} << 8) |
        (u64{b} << 20) | (u64{ctx.insn.Bits(75, 5)} << 39) | (u64{ctx.insn.Bits(63, 1)} << 48));
    if (carry_out != 7) ctx.Emit(MaxwellOp::ISetpRegister | ctx.predicate | 7 | (u64{carry_out} << 3) |
        (ctx.dest << 8) | (u64{b} << 20) | (u64{7} << 39) | (u64{1} << 49));
    return Outcome::Lowered;
}

/// 0x211, 0x811, 0xc11: LEA with a register, immediate, or uniform base.
inline Outcome LowerLea(Context& ctx) {
    if (ctx.opcode == 0xc11 && ((ctx.insn.words[1] & ~0xffU) || !ctx.insn.Bits(91, 1)))
        return ctx.Fail("native uniform effective address mode");
    const u32 uniform_bit = ctx.opcode == 0xc11 ? 0x08000000U : 0U;
    if ((ctx.opcode == 0x211 || ctx.opcode == 0xc11) && !(ctx.insn.words[1] & ~0xffU) &&
        (ctx.insn.words[2] & ~(0x0780f800U | 0xffU | uniform_bit)) == 0x000f0400U && !ctx.insn.Bits(62, 2)) {
        const u32 base_high = ctx.opcode == 0xc11 ? ctx.Operand(1, false) : ctx.Reg(32);
        ctx.Emit(MaxwellOp::ShfLeftImmediate | ctx.predicate | ScratchA | (u64{ctx.Reg(24)} << 8) |
             (u64{ctx.Reg(64)} << 39) | (u64{ctx.insn.Bits(75, 5)} << 20));
        ctx.MovImm(ScratchC, 1);
        ctx.Emit(MaxwellOp::SelRegister | ctx.predicate | ScratchC | (u64{ScratchC} << 8) | (u64{255} << 20) |
             (u64{ctx.insn.Bits(87, 4)} << 39));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) | (u64{base_high} << 20));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (ctx.dest << 8) | (u64{ScratchC} << 20));
        return Outcome::Lowered;
    }
    if ((ctx.opcode == 0x211 || ctx.opcode == 0xc11) &&
        (ctx.insn.words[2] & ~(0x07800000U | 0x0000f800U | uniform_bit)) == 0x000f06ffU &&
        !(ctx.insn.words[1] & ~0xffU)) {
        const u32 a = ctx.Reg(24), b = ctx.opcode == 0xc11 ? ctx.Operand(1, false) : ctx.Reg(32);
        ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ScratchA | (u64{a} << 8) |
             (u64{32 - ctx.insn.Bits(75, 5)} << 20) | (u64{1} << 48));
        ctx.MovImm(ScratchC, 1);
        ctx.Emit(MaxwellOp::SelRegister | ctx.predicate | ScratchC | (u64{ScratchC} << 8) | (u64{255} << 20) |
             (u64{ctx.insn.Bits(87, 3)} << 39) | (u64{ctx.insn.Bits(90, 1)} << 42));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) | (u64{b} << 20));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (ctx.dest << 8) | (u64{ScratchC} << 20));
        return Outcome::Lowered;
    }
    if (ctx.insn.Bits(80, 1)) {
        // 0x211's bit 63 negates Rb (LEA.HI Rd, Ra, -Rb: an Ocarina compute with cut), Maxwell IADD's neg_b at 48, as
        // Frizti/Fritchii fritchii-v5.8.4 4f5c531 does; bit 62 and the other opcodes' 62-63 stay refused.
        if (ctx.insn.Bits(72, 1) || ctx.insn.Bits(74, 1) || ctx.insn.Bits(81, 3) != 7 ||
            ctx.Reg(64) != 255 || (ctx.opcode != 0x811 && ctx.insn.Bits(62, ctx.opcode == 0x211 ? 1 : 2)))
            return ctx.Fail("native high effective address mode");
        const u32 b = ctx.opcode == 0xc11 || ctx.opcode == 0x811 ? ctx.Operand(1, false) : ctx.Reg(32);
        ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ScratchA | (u64{ctx.Reg(24)} << 8) |
            (u64{32 - ctx.insn.Bits(75, 5)} << 20) | (u64{ctx.insn.Bits(73, 1)} << 48));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) |
            (u64{b} << 20) | (u64{ctx.opcode == 0x211 ? ctx.insn.Bits(63, 1) : 0U} << 48));
        return Outcome::Lowered;
    }
    if ((ctx.opcode == 0x211 || ctx.opcode == 0xc11) &&
        (ctx.insn.words[2] & ~(0x000ef800U | (ctx.opcode == 0xc11 ? 0x08000000U : 0U))) == 0x078000ffU &&
        !(ctx.insn.words[1] & ~0xffU) && ctx.insn.Bits(81, 3) != 7) {
        const u32 base_b = ctx.opcode == 0xc11 ? ctx.Operand(1, false) : ctx.Reg(32);
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | ScratchC | (u64{base_b} << 20) | (u64{15} << 39));
        const u32 target = ctx.dest == 255 ? ScratchA : static_cast<u32>(ctx.dest);
        ctx.Emit(MaxwellOp::IScaddRegister | ctx.predicate | target | (u64{ctx.Reg(24)} << 8) |
             (u64{ScratchC} << 20) | (u64{ctx.insn.Bits(75, 5)} << 39));
        ctx.Emit(MaxwellOp::ISetpRegister | ctx.predicate | 7 | (u64{ctx.insn.Bits(81, 3)} << 3) |
             (u64{target} << 8) | (u64{ScratchC} << 20) | (u64{7} << 39) | (u64{1} << 49));
        return Outcome::Lowered;
    }
    // 0x211's bit 63 negates Rb (LEA Rd, Ra, -Rb, s: Kirby Air Riders 6a027211 8000006a 078e18ff, R2 = R106 * 8 -
    // R106), Maxwell ISCADD's neg_b at bit 48; ported from zortos293/lichii nx2 e30c43dc (case 0x211). Bit 62 (|Rb|)
    // stays refused.
    if (ctx.insn.Bits(72, 1) || ctx.insn.Bits(74, 1) || ctx.insn.Bits(80, 1) || ctx.insn.Bits(81, 3) != 7 ||
        (ctx.opcode == 0x211 && ctx.insn.Bits(62, 1))) return ctx.Fail("native LEA carry/high mode");
    // Only the register form names a register at 32 (0x811 has its immediate there).
    u32 b = ScratchB;
    if (ctx.opcode == 0xc11) b = ctx.Operand(1, false);
    else if (ctx.opcode == 0x811) ctx.MovImm(ScratchB, ctx.insn.words[1]);
    else b = ctx.Reg(32);
    ctx.Emit(ctx.Base(MaxwellOp::IScaddRegister) | (u64{ctx.Reg(24)} << 8) |
         (u64{b} << 20) | (u64{ctx.insn.Bits(75, 5)} << 39) |
         (u64{ctx.opcode == 0x211 ? ctx.insn.Bits(63, 1) : 0U} << 48));
    return Outcome::Lowered;
}

/// 0x212, 0x812, 0xa12, 0xc12: Bounded LOP3 bitwise forms, no predicate output
inline Outcome LowerLogic3(Context& ctx) {
    const u32 lut = ctx.insn.Bits(72, 8);
    const bool bounded_lut = lut == 0xc0 || lut == 0xfc || lut == 0xf8 || lut == 0x48 || lut == 0xe2 || lut == 0xfe ||
        lut == 0xc8 || lut == 0x78 || lut == 0x3c || lut == 0x30 || lut == 0xf4 || lut == 4 || lut == 0x0c;
    if (!bounded_lut && !ctx.insn.Bits(80, 1) && ctx.insn.Bits(87, 4) == 15 &&
        !(ctx.opcode == 0x212 && ctx.insn.Bits(40, 24))) {
        // [merge-lop3-generic] Any other truth table maps one-to-one onto the Maxwell three-input
        // LOP3.LUT, which uses the same operand-to-table-bit order (A=0xf0, B=0xcc, C=0xaa).
        // Only the register form names a register at 32 (0x812 and 0xa12 replace B below).
        u32 b = ctx.opcode == 0xc12 ? ctx.UniformRegister(ctx.insn.Bits(32, 8)) : ctx.opcode == 0x212 ? ctx.Reg(32) : 255U;
        if (b == ~0U) return ctx.Fail("native uniform logic source");
        if (ctx.opcode == 0x812) {
            ctx.MovImm(ScratchB, ctx.insn.words[1]);
            b = ScratchB;
        }
        if (ctx.opcode == 0xa12) {
            if (!ctx.ValidCbuf() || ctx.insn.Bits(62, 2))
                return ctx.Fail("native constant logic operand");
            b = ctx.Materialize(2, 0, ScratchB, false, false);
        }
        // Bits 81-83 name the predicate that receives (result != 0); PT (7) discards it.
        const u32 pred_target = ctx.insn.Bits(81, 3);
        ctx.Emit(MaxwellOp::Lop3Register | ctx.predicate | ctx.dest | (u64{ctx.Reg(24)} << 8) |
             (u64{b} << 20) | (u64{lut} << 28) | (u64{pred_target == 7 ? 0U : 3U} << 36) |
             (u64{ctx.Reg(64)} << 39) | (u64{pred_target} << 48));
        return Outcome::Lowered;
    }
    if (!bounded_lut || ctx.insn.Bits(80, 1) ||
        ctx.insn.Bits(87, 4) != 15 ||
        (ctx.opcode == 0x212 && ctx.insn.Bits(40, 24))) return ctx.Fail("native LUT/predicate mode");
    // Only the register form names a register at 32 (0x812 and 0xa12 replace B below).
    u32 b = ctx.opcode == 0xc12 ? ctx.UniformRegister(ctx.insn.Bits(32, 8)) : ctx.opcode == 0x212 ? ctx.Reg(32) : 255U;
    if (b == ~0U) return ctx.Fail("native uniform logic source");
    if (ctx.opcode == 0x812) {
        ctx.MovImm(ScratchB, ctx.insn.words[1]);
        b = ScratchB;
    }
    if (ctx.opcode == 0xa12) {
        if (!ctx.ValidCbuf() || ctx.insn.Bits(62, 2))
            return ctx.Fail("native constant logic operand");
        b = ctx.Materialize(2, 0, ScratchB, false, false);
    }
    const u32 a = ctx.Reg(24), c = ctx.Reg(64);
    const auto logical = [&](u32 target, u32 lhs, u32 rhs, u32 operation, u32 pred_target = 7) {
        ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | target | (u64{lhs} << 8) |
             (u64{rhs} << 20) | (u64{operation} << 41) |
             (u64{pred_target == 7 ? 0U : 3U} << 44) | (u64{pred_target} << 48));
    };
    const u32 pred_target = ctx.insn.Bits(81, 3);
    if (lut == 0x3c) {
        logical(static_cast<u32>(ctx.dest), a, b, 2, pred_target);
    } else if (lut == 4) {
        logical(ScratchA, b, a, 0);
        ctx.program.result.instructions.back() |= u64{1} << 40;
        logical(static_cast<u32>(ctx.dest), ScratchA, c, 0, pred_target);
        ctx.program.result.instructions.back() |= u64{1} << 40;
    } else if (lut == 0x30 || lut == 0x0c) {
        logical(static_cast<u32>(ctx.dest), lut == 0x0c ? b : a,
                lut == 0x0c ? a : b, 0, pred_target);
        ctx.program.result.instructions.back() |= u64{1} << 40;
    } else if (lut == 0xe2) {
        logical(ScratchA, a, b, 0);
        logical(ScratchC, c, b, 0);
        ctx.program.result.instructions.back() |= u64{1} << 40;
        logical(static_cast<u32>(ctx.dest), ScratchA, ScratchC, 1, pred_target);
    } else if (lut == 0xf4) {
        logical(ScratchA, b, c, 0);
        ctx.program.result.instructions.back() |= u64{1} << 40;
        logical(static_cast<u32>(ctx.dest), a, ScratchA, 1, pred_target);
    } else if (lut == 0x78) {
        logical(ScratchA, b, c, 0);
        logical(static_cast<u32>(ctx.dest), a, ScratchA, 2, pred_target);
    } else if (lut == 0xc8) {
        logical(ScratchA, a, c, 1);
        logical(static_cast<u32>(ctx.dest), ScratchA, b, 0, pred_target);
    } else if (lut == 0xfe) {
        logical(ScratchA, a, b, 1);
        logical(static_cast<u32>(ctx.dest), ScratchA, c, 1, pred_target);
    } else if (lut == 0xf8) {
        logical(ScratchA, b, c, false);
        logical(static_cast<u32>(ctx.dest), a, ScratchA, 1, pred_target);
    } else if (lut == 0x48) {
        logical(ScratchA, a, c, 2);
        logical(static_cast<u32>(ctx.dest), ScratchA, b, 0, pred_target);
    } else {
        logical(static_cast<u32>(ctx.dest), a, b, lut == 0xfc ? 1U : 0U, pred_target);
    }
    return Outcome::Lowered;
}

/// 0x217, 0x817, 0xa17, 0xc17: IMNMX register, immediate, constant, or uniform operand.
inline Outcome LowerIntegerMinMax(Context& ctx) {
    if ((ctx.insn.words[2] & ~(0x04000200U | ((ctx.opcode == 0xc17 || ctx.opcode == 0xa17) ? 0x08000000U : 0U))) != 0x03800000 ||
        (ctx.opcode != 0x817 && ctx.opcode != 0xa17 && ctx.insn.words[1] > 255U))
        return ctx.Fail("native integer min/max mode");
    if (ctx.opcode == 0xa17 && (!ctx.ValidCbuf() || ctx.insn.Bits(62, 2)))
        return ctx.Fail("native constant min/max operand");
    // The register form reads Rb at 32; the immediate form's word is replaced below when it does not fit.
    u32 source = ctx.opcode == 0xa17 ? ctx.Operand(1, false) : ctx.opcode == 0xc17 ? ctx.UniformRegister(ctx.insn.words[1]) :
                 ctx.opcode == 0x217 ? ctx.Reg(32) : ctx.insn.words[1];
    const bool small_immediate = ctx.opcode == 0x817 && ctx.insn.words[1] <= 0x7ffffU;
    if (ctx.opcode == 0x817 && !small_immediate) { ctx.MovImm(ScratchB, ctx.insn.words[1]); source = ScratchB; }
    if (source == ~0U) return ctx.Fail("native uniform min/max operand");
    ctx.Emit(ctx.Base(small_immediate ? MaxwellOp::IMnmxImmediate : MaxwellOp::IMnmxRegister) |
         (u64{ctx.Reg(24)} << 8) | (u64{source} << 20) |
         (u64{ctx.insn.Bits(87, 4)} << 39) | (u64{ctx.insn.Bits(73, 1)} << 48));
    return Outcome::Lowered;
}

/// 0x213, 0xa13, 0xc13: IABS.S32 preserves the two's-complement minimum value.
inline Outcome LowerIntegerAbsolute(Context& ctx) {
    // 0xc13 reads a uniform register (bit 91 marks the uniform source).
    if (ctx.insn.Bits(24, 8) ||
        (ctx.insn.words[2] & ~(ctx.opcode == 0xa13 ? 0x08000000U : 0U)) != (ctx.opcode == 0xc13 ? 0x08000000U : 0U) ||
        (ctx.opcode == 0x213 ? ctx.insn.words[1] > 255 :
         ctx.opcode == 0xc13 ? (ctx.insn.words[1] & ~0xffU) != 0 :
         (!ctx.ValidCbuf() || ctx.insn.Bits(62, 2))))
        return ctx.Fail("native integer absolute mode");
    const u32 source = ctx.Operand(1, false);
    ctx.Emit(ctx.Base(MaxwellOp::I2IRegister) | 0x3a00 | (u64{source} << 20) |
         (u64{1} << 49));
    return Outcome::Lowered;
}

/// 0x207, 0x807, 0xa07, 0xc07, 0x208, 0x808, 0xa08: 0xc07: B is a uniform register (S16, Fritchii 4f5c531) Bitwise SEL / FSEL
inline Outcome LowerSelect(Context& ctx) {
    // FSEL applies floating operand modifiers before selecting the result. Dropping the
    // negation collapses procedurally generated cube vertices to the same positive corner.
    const bool floating = (ctx.opcode & 0x1ff) == 0x8;
    const u32 a = ctx.Operand(0, floating), b = ctx.Operand(1, floating);
    ctx.Emit(ctx.Base(MaxwellOp::SelRegister) | (u64{a} << 8) | (u64{b} << 20) |
        (u64{ctx.insn.Bits(87, 3)} << 39) | (u64{ctx.insn.Bits(90, 1)} << 42));
    return Outcome::Lowered;
}

// Declared forms (native-shader-gaps.md S16.12, S16.13), from run D's probe and isa_bits, checked against the form
// functions. SEL (integer) reads no abs/neg of its sources (72-73 for A, 62-63 for a register or constant B) and the
// constant forms of SEL and FSEL do not read 32-37 (below the bank offset): never set in the zip, refused.
inline constexpr std::array SelectRegisterForms{FormBits{"SEL", {}, {}, RowBitsWithout(0x207, {{62, 2}, {72, 2}})}};
inline constexpr std::array SelectImmediateForms{FormBits{"SEL", {}, {}, RowBitsWithout(0x807, {{72, 2}})}};
inline constexpr auto SelectConstantForms =
    ConstantSourceForms("SEL", RowBitsWithout(0xa07, {{62, 2}, {72, 2}}));
inline constexpr auto FloatSelectConstantForms = ConstantSourceForms("FSEL", RowBitsWithout(0xa08, {}));
// SEL with a uniform B (0xc07, S16.9 M12): like the other SEL forms it reads no abs/neg (62-63, 72-73), refused; the
// uniform-source flag (91) is set in the two Ocarina words of the zip that use it (Fritchii fritchii-v5.8.4 4f5c531)
// and LowerSelect let either value through: canonical (1).
inline constexpr std::array SelectUniformForms{
    FormBits{"SEL (uniform)", {}, {}, RowBitsWithout(0xc07, {{62, 2}, {72, 2}, {91, 1}}), {}, {{{91, 1, 1}}}}};
// IMNMX (S16.9 M12): the uniform form 0xc17 carries the uniform-source flag (91) set in all 4602 of the zip and
// LowerIntegerMinMax let either value through: canonical (1). The constant form 0xa17 does not read 32-37 (below the
// bank offset; ignored by the probe, never set in the zip): refused. 0x217 and 0x817 read every bit their rows name.
inline constexpr auto IntegerMinMaxConstantForms = ConstantSourceForms("IMNMX", RowBitsWithout(0xa17, {}));
inline constexpr std::array IntegerMinMaxUniformForms{
    FormBits{"IMNMX (uniform)", {}, {}, RowBitsWithout(0xc17, {{91, 1}}), {}, {{{91, 1, 1}}}}};
// LEA (register 0x211, immediate 0x811), by its two mode bits as LowerLea reads them. With .X (74) the .HI.X paths read
// everything the row names (or refuse). .HI (80) without .X reads the shift, the sign (73) and Rc, which it requires
// as RZ, but not the carry-in predicate (87-90): the zip carries !PT there (all four bits set in every LEA it has, as
// in IADD3) and that is canonical. The plain LEA (ISCADD, or the carry-out form) does not read Rc (64-71), the sign
// (73) or the carry-in (87-90): Rc is RZ and the carry-in !PT in every one of the zip, canonical both (the carry-out
// path already required them), and 73 is never set, refused.
constexpr std::array<FormBits, 3> LeaForms(u32 opcode) {
    const auto mode = BitMask({{74, 1}, {80, 1}});
    return {{
        {"LEA.X", BitMask({{74, 1}}), BitMask({{74, 1}}), RowBitsWithout(opcode, {})},
        {"LEA.HI", mode, BitMask({{80, 1}}), RowBitsWithout(opcode, {{87, 4}}), {}, {{{87, 4, 15}}}},
        {"LEA", mode, {}, RowBitsWithout(opcode, {{64, 8}, {73, 1}, {87, 4}}), {}, {{{64, 8, 255}, {87, 4, 15}}}},
    }};
}
inline constexpr auto LeaRegisterForms = LeaForms(0x211);
inline constexpr auto LeaImmediateForms = LeaForms(0x811);
// LOP3 with a uniform B (0xc12): 62-63 (abs/neg of an ALU source, which a logic op has not) are never read nor set,
// refused; the uniform-source flag (91) is set in every one of the zip (60 of 60) and was not checked: canonical. The
// constant form 0xa12 does not read 32-37 (refused). Rc (64-71) stays decoded in every LOP3: the probe saw 70-71
// ignored only where the table does not use C.
inline constexpr std::array Logic3UniformForms{
    FormBits{"LOP3 (uniform)", {}, {}, RowBitsWithout(0xc12, {{62, 2}, {91, 1}}), {}, {{{91, 1, 1}}}}};
inline constexpr auto Logic3ConstantForms = ConstantSourceForms("LOP3", RowBitsWithout(0xa12, {}));

// Register operands (lowering/operands.h), as the register shadowing had them: Rd, Ra at 24, Rb at 32 in the register
// form, Rc at 64. S6: IADD3 with an immediate (Ocarina word 98ce7810: R206 = R152 + 0x20) and with a register.
inline constexpr RegisterOperand IntegerImmediateRegisters[]{Dst(16), Src(24), Src(64)};
inline constexpr RegisterOperand IntegerRegisterRegisters[]{Dst(16), Src(24), Src(32), Src(64)};
inline constexpr RegisterOperand LeaConstantBaseRegisters[]{Dst(16), Src(24), Src(64)};
// SEL and FSEL with an immediate (ffd27807: R210; Ocarina 92eb7808: R235 = sel(R146, 1.0)).
inline constexpr RegisterOperand SelectImmediateRegisters[]{Dst(16), Src(24)};
// IABS with a register source (001a7213 000000ce: R26 = 
inline constexpr RegisterOperand AbsoluteRegisterRegisters[]{Dst(16), Src(32)};

// IADD3, LEA and LOP3 with an immediate, constant or uniform B, and IMNMX, IABS and SEL: Rd, Ra at 24, Rb at 32 in the
// register form, Rc at 64 where the form has a third source (IABS requires Ra = R0, a form check).
inline constexpr RegisterOperand IntegerThreeRegisters[]{Dst(16), Src(24), Src(32), Src(64)};
inline constexpr RegisterOperand IntegerTwoAndThirdRegisters[]{Dst(16), Src(24), Src(64)};
inline constexpr RegisterOperand IntegerTwoRegisters[]{Dst(16), Src(24), Src(32)};
inline constexpr RegisterOperand IntegerOneRegisters[]{Dst(16), Src(24)};
inline constexpr RegisterOperand IntegerDestinationRegisters[]{Dst(16)};

inline constexpr std::array IntegerHandlers{
    HandlerEntry{.opcode = 0x210, .handler = &LowerIntegerAdd3, .registers = Declare(IntegerRegisterRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x810, .handler = &LowerIntegerAdd3, .registers = Declare(IntegerImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa10, .handler = &LowerIntegerAdd3, .registers = Declare(IntegerTwoAndThirdRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xc10, .handler = &LowerIntegerAdd3, .registers = Declare(IntegerTwoAndThirdRegisters)},
    HandlerEntry{.opcode = 0xa11, .handler = &LowerLeaConstantBase, .registers = Declare(LeaConstantBaseRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x211, .handler = &LowerLea, .forms = LeaRegisterForms, .registers = Declare(IntegerRegisterRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x811, .handler = &LowerLea, .forms = LeaImmediateForms, .registers = Declare(IntegerTwoAndThirdRegisters)},
    HandlerEntry{.opcode = 0xc11, .handler = &LowerLea, .registers = Declare(IntegerTwoAndThirdRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x212, .handler = &LowerLogic3, .registers = Declare(IntegerThreeRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x812, .handler = &LowerLogic3, .registers = Declare(IntegerImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa12, .handler = &LowerLogic3, .forms = Logic3ConstantForms, .registers = Declare(IntegerTwoAndThirdRegisters)},
    HandlerEntry{.opcode = 0xc12, .handler = &LowerLogic3, .forms = Logic3UniformForms, .registers = Declare(IntegerTwoAndThirdRegisters)},
    HandlerEntry{.opcode = 0x217, .handler = &LowerIntegerMinMax, .registers = Declare(IntegerTwoRegisters)},
    HandlerEntry{.opcode = 0x817, .handler = &LowerIntegerMinMax, .registers = Declare(IntegerOneRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa17, .handler = &LowerIntegerMinMax, .forms = IntegerMinMaxConstantForms, .registers = Declare(IntegerOneRegisters)},
    HandlerEntry{.opcode = 0xc17, .handler = &LowerIntegerMinMax, .forms = IntegerMinMaxUniformForms, .registers = Declare(IntegerOneRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x213, .handler = &LowerIntegerAbsolute, .registers = Declare(AbsoluteRegisterRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa13, .handler = &LowerIntegerAbsolute, .registers = Declare(IntegerDestinationRegisters)},
    HandlerEntry{.opcode = 0xc13, .handler = &LowerIntegerAbsolute, .registers = Declare(IntegerDestinationRegisters)},
    HandlerEntry{.opcode = 0x207, .handler = &LowerSelect, .forms = SelectRegisterForms, .registers = Declare(IntegerTwoRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x807, .handler = &LowerSelect, .forms = SelectImmediateForms, .registers = Declare(SelectImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa07, .handler = &LowerSelect, .forms = SelectConstantForms, .registers = Declare(IntegerOneRegisters)},
    HandlerEntry{.opcode = 0xc07, .handler = &LowerSelect, .forms = SelectUniformForms, .registers = Declare(IntegerOneRegisters)},
    HandlerEntry{.opcode = 0x208, .handler = &LowerSelect, .registers = Declare(IntegerTwoRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x808, .handler = &LowerSelect, .registers = Declare(SelectImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa08, .handler = &LowerSelect, .forms = FloatSelectConstantForms, .registers = Declare(IntegerOneRegisters)},
    HandlerEntry{.opcode = 0xc08, .handler = &LowerSelect,
                 .own = {{0xffffffffU, 0xc000003fU, 0x0f800300U, 0xfffffe00U}, "FSEL.UR (no ISA row)"},
                 .registers = Declare(IntegerOneRegisters, Shadow::Borrow)},
};

} // namespace Shader::Ampere::Lowering

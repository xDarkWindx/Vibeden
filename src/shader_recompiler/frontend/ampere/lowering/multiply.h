// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The integer multiply family of the native lowering (native-shader-gaps.md S16.2, S16.10, run C): IMAD in its
// register (0x224), immediate (0x424, 0x824), constant-buffer (0xa24, 0x624) and uniform (0xc24, 0xe24) forms, the
// wide and high multiplies (0x225, 0x227, 0x625, 0x825, 0xa27, 0x827, and the uniform UIMAD.WIDE 0x2a5) and IDP
// (0x226). One function per form of the switch of LowerToMaxwellPass, the body moved as it was; reached through
// lowering/dispatch.h on the opcode after the uniform remapping, which turns the uniform 0x2a4, 0x4a4, 0x8a4 and 0x8a5
// into 0x224, 0x424, 0x824 and 0x825 with their registers mapped (the bodies test ctx.original_opcode). The products
// are built from XMAD by Context::Xmad, MultiplyLow and MultiplyHigh (lowering/context.h).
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

/// 0x224: IMAD register / zero-product move
inline Outcome LowerIntegerMultiplyAdd(Context& ctx) {
    if (ctx.Reg(24) == 255 && ctx.insn.words[1] == 255 &&
        (ctx.insn.words[2] & ~0x078008ffU) == 0x000e0600) {
        const u32 addend = ctx.Reg(64);
        if (addend >= 250 && addend != 255)
            return ctx.Fail("native zero-product carry add source");
        ctx.MovImm(ScratchA, 1);
        ctx.Emit(MaxwellOp::SelRegister | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{255} << 20) |
             (u64{ctx.insn.Bits(87, 3)} << 39) | (u64{ctx.insn.Bits(90, 1)} << 42));
        u32 source = addend;
        if (ctx.insn.Bits(75, 1)) {
            ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ScratchB | (u64{255} << 8) |
                 (u64{addend} << 20) | (u64{1} << 40) | (u64{3} << 41) | (u64{7} << 48));
            source = ScratchB;
        }
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{source} << 8) | (u64{ScratchA} << 20));
        return Outcome::Lowered;
    }
    if (ctx.Reg(24) == 255 && ctx.insn.words[1] == 255 && ctx.insn.Bits(75, 1) &&
        (ctx.insn.words[2] & ~0xaffU) == 0x078e0000) {
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{255} << 8) |
            (u64{ctx.Reg(64)} << 20) | (u64{1} << 48));
        return Outcome::Lowered;
    }
    if (ctx.Reg(24) == 255 && ctx.insn.words[1] == 255 &&
        (ctx.insn.words[2] & ~0xffU) == 0x078e0000) {
        ctx.Emit(ctx.Base(MaxwellOp::MovRegister) | (u64{15} << 39) | (u64{ctx.Reg(64)} << 20));
        return Outcome::Lowered;
    }
    if (ctx.Reg(24) == 255 && ctx.insn.words[1] == 255 && ctx.insn.Bits(74, 1) &&
        (ctx.insn.words[2] & ~0x038004ffU) == 0x000e0000 && ctx.Reg(64) < 250) {
        // IMAD.X RZ * RZ + c + carry: the high half of a 64-bit add with a zero addend.
        const u32 carry_in = ctx.insn.Bits(87, 3);
        ctx.MovImm(ScratchA, 1);
        ctx.Emit(MaxwellOp::SelRegister | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{255} << 20) |
             (u64{carry_in} << 39) | (u64{ctx.insn.Bits(90, 1)} << 42));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{ctx.Reg(64)} << 8) | (u64{ScratchA} << 20));
        return Outcome::Lowered;
    }
    if ((ctx.insn.words[2] & ~0x2ffU) != 0x078e0000 || (ctx.insn.words[1] & ~0xffU))
        return ctx.Fail("native integer register multiply mode");
    ctx.MultiplyLow(ctx.Reg(24), ctx.Reg(32), ctx.Reg(64), false);
    return Outcome::Lowered;
}

/// 0x424, 0x624: IMAD.MOV.U32: zero product plus immediate/cbuf
inline Outcome LowerIntegerMultiplyAddImmediateAddend(Context& ctx) {
    if (ctx.opcode == 0x624 && ctx.Reg(24) == 255 &&
        (ctx.insn.words[2] & ~0x07800000U) == 0x000e06ffU) {
        const u32 source = ctx.Operand(2, false);
        ctx.MovImm(ScratchA, 1);
        ctx.Emit(MaxwellOp::SelRegister | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{255} << 20) |
            (u64{ctx.insn.Bits(87, 3)} << 39) | (u64{ctx.insn.Bits(90, 1)} << 42));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{source} << 8) | (u64{ScratchA} << 20));
        return Outcome::Lowered;
    }
    const u32 cbuf_mode_mask = ctx.opcode == 0x624 ? 0x08000000U : 0U;
    if (ctx.Reg(24) != 255 || ctx.Reg(64) != 255 || (ctx.insn.words[2] & ~cbuf_mode_mask) != 0x078e00ff) {
        if ((ctx.insn.words[2] & ~(0x2ffU | cbuf_mode_mask)) != 0x078e0000 || (ctx.opcode == 0x624 && ctx.insn.Bits(62, 2)))
            return ctx.Fail("native multiply wide addend mode");
        const u32 a = ctx.Operand(0, false), b = ctx.Operand(1, false), c = ctx.Operand(2, false);
        ctx.MultiplyLow(a, b, c, false);
        return Outcome::Lowered;
    }
    if (ctx.opcode == 0x624) {
        if (!ctx.ValidCbuf() || ctx.insn.Bits(62, 2))
            return ctx.Fail("native integer move constant buffer");
        if (!ctx.EmitCbufLoad(static_cast<u32>(ctx.dest))) return ctx.Fail(ctx.operand_error);
    } else {
        ctx.Emit(ctx.Base(MaxwellOp::Mov32Immediate) | (u64{15} << 12) |
             (u64{ctx.insn.words[1]} << 20));
    }
    return Outcome::Lowered;
}

/// 0x824: Captured low-word IMAD forms
inline Outcome LowerIntegerMultiplyAddImmediate(Context& ctx) {
    if (ctx.insn.words[1] == 1 && (ctx.insn.words[2] & ~0x078008ffU) == 0x000e0600) {
        const u32 a = ctx.Reg(24), c = ctx.Reg(64);
        if ((a >= 250 && a != 255) || (c >= 250 && c != 255) || ctx.dest >= 250)
            return ctx.Fail("native unit-multiplier carry add mode");
        ctx.MovImm(ScratchA, 1);
        ctx.Emit(MaxwellOp::SelRegister | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{255} << 20) |
             (u64{ctx.insn.Bits(87, 3)} << 39) | (u64{ctx.insn.Bits(90, 1)} << 42));
        u32 addend = c;
        if (ctx.insn.Bits(75, 1)) {
            ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ScratchB | (u64{255} << 8) |
                 (u64{c} << 20) | (u64{1} << 40) | (u64{3} << 41) | (u64{7} << 48));
            addend = ScratchB;
        }
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{a} << 8) | (u64{addend} << 20));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (ctx.dest << 8) | (u64{ScratchA} << 20));
        return Outcome::Lowered;
    }
    if (ctx.insn.words[1] == 1 && (ctx.insn.words[2] & 0xffffff00U) == 0x078e0a00) {
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{ctx.Reg(24)} << 8) |
             (u64{ctx.Reg(64)} << 20) | (u64{1} << 48));
        return Outcome::Lowered;
    }
    if (ctx.insn.words[1] == 1 && (ctx.insn.words[2] & 0xffffff00U) == 0x078e0200) {
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{ctx.Reg(24)} << 8) |
             (u64{ctx.Reg(64)} << 20));
        return Outcome::Lowered;
    }
    const u32 multiplier = ctx.insn.words[1];
    if (ctx.Reg(64) == 255 && multiplier > 1 && std::has_single_bit(multiplier) &&
        (ctx.insn.words[2] & ~0x2ffU) == 0x078e0000) {
        ctx.Emit(ctx.Base(MaxwellOp::ShlImmediate) | (u64{ctx.Reg(24)} << 8) |
             (u64{static_cast<u32>(std::countr_zero(multiplier))} << 20));
        return Outcome::Lowered;
    }
    if (ctx.insn.words[1] != 48 || ctx.insn.words[2] != 0x078e02ff) {
        if ((ctx.insn.words[2] & ~0x2ffU) != 0x078e0000)
            return ctx.Fail("native integer multiply mode");
        ctx.MultiplyLow(ctx.Reg(24), ctx.insn.words[1], ctx.Reg(64), true);
        return Outcome::Lowered;
    }
    const u64 source = ctx.Reg(24);
    ctx.Emit(MaxwellOp::IScaddRegister | ctx.predicate | ScratchA | (source << 8) | (source << 20) | (u64{1} << 39));
    ctx.Emit(ctx.Base(MaxwellOp::ShlImmediate) | (u64{ScratchA} << 8) | (u64{4} << 20));
    return Outcome::Lowered;
}

/// 0xa24: IMAD, constant-buffer multiplier
inline Outcome LowerIntegerMultiplyAddConstant(Context& ctx) {
    if ((ctx.insn.words[2] & ~0x080002ffU) != 0x078e0000 || !ctx.ValidCbuf() || ctx.insn.Bits(62, 2))
        return ctx.Fail("native integer constant-buffer multiply mode");
    if (!ctx.EmitCbufLoad(ScratchC)) return ctx.Fail(ctx.operand_error);
    ctx.MultiplyLow(ctx.Reg(24), ScratchC, ctx.Reg(64), false);
    return Outcome::Lowered;
}

/// 0xc24, 0xe24: IMAD low word with a uniform multiplier or addend.
inline Outcome LowerIntegerMultiplyAddUniform(Context& ctx) {
    if ((ctx.insn.words[2] & ~0x080002ffU) != 0x078e0000 || (ctx.insn.words[1] & ~0x800000ffU))
        return ctx.Fail("native uniform-addend multiply mode");
    const u32 a = ctx.Operand(0, false);
    u32 b = ctx.Operand(1, false), c = ctx.Operand(2, false);
    if (ctx.insn.Bits(63, 1)) {
        const u32 source = ctx.opcode == 0xc24 ? b : c;
        ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchC | (u64{255} << 8) |
             (u64{source} << 20) | (u64{1} << 48));
        (ctx.opcode == 0xc24 ? b : c) = ScratchC;
    }
    ctx.MultiplyLow(a, b, c, false);
    return Outcome::Lowered;
}

/// 0x225, 0x227, 0x625, 0x825: Unsigned wide/high multiply-add with optional carry output.
inline Outcome LowerWideMultiplyAdd(Context& ctx) {
    const bool immediate = ctx.opcode == 0x825;
    const bool constant_addend = ctx.opcode == 0x625;
    const bool wide = ctx.opcode != 0x227;
    const u32 a = ctx.Reg(24), b = immediate ? ctx.insn.words[1] : ctx.Reg(constant_addend ? 64 : 32);
    const u32 c = constant_addend ? 255U : ctx.Reg(64);
    const u32 carry_output = ctx.insn.Bits(81, 3);
    const bool signed_product = ctx.insn.Bits(73, 1);
    if ((signed_product && carry_output != 7) ||
        (ctx.insn.words[2] & ~(0x000e02ffU | (constant_addend ? 0x08000000U : 0U))) != 0x07800000 ||
        (!constant_addend && !immediate && (ctx.insn.words[1] & ~0xffU)) ||
        (constant_addend && (!ctx.ValidCbuf() || ctx.insn.Bits(38, 16) % 8 ||
            ctx.insn.Bits(38, 16) > 0xfff8 || (!ctx.IsBindlessCbuf() && ctx.insn.Bits(54, 5) >= 18))) ||
        (a >= 250 && a != 255) || (!immediate && b >= 250 && b != 255) || (c >= 250 && c != 255) ||
        (c != 255 && ((c & 1) || c >= 249)) ||
        (wide && ((ctx.dest & 1) || ctx.dest >= 250)) ||
        (!wide && ctx.dest >= 250 && ctx.dest != 255))
        return ctx.Fail("native wide/high unsigned multiply-add mode");
    const auto move = [&](u32 target, u32 source) {
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
    };
    const auto add = [&](u32 target, u32 lhs, u32 rhs) {
        ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | target | (u64{lhs} << 8) | (u64{rhs} << 20));
    };
    const auto carry_mask = [&](u32 target, u32 sum, u32 addend) {
        ctx.Emit(MaxwellOp::ISetRegister | ctx.predicate | target | (u64{sum} << 8) |
             (u64{addend} << 20) | (u64{7} << 39) | (u64{1} << 49));
    };
    if (constant_addend) {
        if (!ctx.EmitCbufLoad(ScratchD, 0) || !ctx.EmitCbufLoad(ScratchE, 1))
            return ctx.Fail(ctx.operand_error);
    } else {
        move(ScratchD, c);
        // UR62 maps to R182 but UR63 maps to RZ, not R183. Map both halves
        // from the original uniform pair instead of assuming vector consecutiveness.
        const u32 c_high = c == 255 ? 255 : ctx.original_opcode == 0x8a5 ?
            ctx.UniformRegister(ctx.program.code[ctx.index].Bits(64, 8) + 1) : c + 1;
        move(ScratchE, c_high);
    }
    ctx.MultiplyHigh(a, b, immediate, ScratchC);
    const u32 signed_b = immediate ? ExtendedScratch2 : b;
    if (signed_product) {
        if (immediate) ctx.MovImm(signed_b, b);
        ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ExtendedScratch0 | (u64{a} << 8) | (u64{31} << 20) | (u64{1} << 48));
        ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ExtendedScratch0 | (u64{ExtendedScratch0} << 8) | (u64{signed_b} << 20) | (u64{7} << 48));
        ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ExtendedScratch1 | (u64{signed_b} << 8) | (u64{31} << 20) | (u64{1} << 48));
        ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ExtendedScratch1 | (u64{ExtendedScratch1} << 8) | (u64{a} << 20) | (u64{7} << 48));
        add(ExtendedScratch0, ExtendedScratch0, ExtendedScratch1);
        ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchC | (u64{ScratchC} << 8) | (u64{ExtendedScratch0} << 20) | (u64{1} << 48));
    }
    const u32 target = ctx.dest == 255 ? ScratchA : static_cast<u32>(ctx.dest);
    ctx.MultiplyLow(a, b, 255, immediate, ScratchA);
    const u32 low_target = wide ? target : ScratchA;
    const u32 mapped_high = ctx.original_opcode == 0x8a5 ?
        ctx.UniformRegister(ctx.program.code[ctx.index].Bits(16, 8) + 1) : target + 1;
    // Compute a discarded UR63 result in scratch so carry output still sees the sum.
    const u32 high_target = wide ? (mapped_high == 255 ? ExtendedScratch0 : mapped_high) : target;
    add(low_target, ScratchA, ScratchD);
    carry_mask(ScratchB, low_target, ScratchD);
    ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ScratchB | (u64{ScratchB} << 8) | (u64{31} << 20));
    add(ScratchC, ScratchC, ScratchE);
    if (carry_output != 7) carry_mask(ScratchE, ScratchC, ScratchE);
    add(high_target, ScratchC, ScratchB);
    if (carry_output != 7) {
        carry_mask(ScratchD, high_target, ScratchC);
        ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ScratchE | (u64{ScratchE} << 8) |
             (u64{ScratchD} << 20) | (u64{1} << 41) | (u64{7} << 48));
        ctx.Emit(MaxwellOp::ISetpRegister | ctx.predicate | 7 | (u64{carry_output} << 3) |
             (u64{ScratchE} << 8) | (u64{255} << 20) | (u64{7} << 39) | (u64{5} << 49));
    }
    return Outcome::Lowered;
}

/// 0xa27: Unsigned high product with a constant-buffer multiplier.
inline Outcome LowerHighMultiplyConstant(Context& ctx) {
    if ((ctx.insn.words[2] & ~0x08000000U) != 0x078e00ff || !ctx.ValidCbuf() || ctx.insn.Bits(59, 5) ||
        (!ctx.IsBindlessCbuf() && ctx.insn.Bits(54, 5) >= 18))
        return ctx.Fail("native constant high multiply mode");
    if (!ctx.EmitCbufLoad(ScratchD)) return ctx.Fail(ctx.operand_error);
    ctx.MultiplyHigh(ctx.Reg(24), ScratchD, false, static_cast<u32>(ctx.dest));
    return Outcome::Lowered;
}

/// 0x827: High product with an immediate multiplier and zero addend.
inline Outcome LowerHighMultiplyImmediate(Context& ctx) {
    if ((ctx.insn.words[2] & ~0x200U) != 0x078e00ff) return ctx.Fail("native high multiply mode");
    const u32 a = ctx.Reg(24), b = ctx.insn.words[1];
    const bool signed_product = ctx.insn.Bits(73, 1);
    if (signed_product) {
        ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ScratchD | (u64{a} << 8) |
             (u64{31} << 20) | (u64{1} << 48));
        ctx.MovImm(ScratchE, b);
        ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ScratchD | (u64{ScratchD} << 8) |
             (u64{ScratchE} << 20) | (u64{7} << 48));
        if (b & 0x80000000U)
            ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchD | (u64{ScratchD} << 8) | (u64{a} << 20));
    }
    ctx.MultiplyHigh(a, b, true, static_cast<u32>(ctx.dest));
    if (signed_product)
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (ctx.dest << 8) | (u64{ScratchD} << 20) | (u64{1} << 48));
    return Outcome::Lowered;
}

/// 0x2a5: UIMAD.WIDE.U32 UR(d):UR(d+1) = URa * URb + URc:UR(c+1) (from Eglantine)
inline Outcome LowerUniformWideMultiplyAdd(Context& ctx) {
    const u32 a = ctx.UniformRegister(ctx.insn.Bits(24, 8)), b = ctx.UniformRegister(ctx.insn.Bits(32, 8));
    const u32 c = ctx.insn.Bits(64, 8);
    const u32 c_low = ctx.UniformRegister(c), c_high = c == 63 ? 255U : ctx.UniformRegister(c + 1);
    const u32 d_low = ctx.UniformRegister(ctx.insn.Bits(16, 8)), d_high = ctx.UniformRegister(ctx.insn.Bits(16, 8) + 1);
    if (ctx.native_predicate != 7 || (ctx.insn.words[1] & ~0xffU) || (ctx.insn.words[2] & ~0xffU) != 0x0f8e0000 ||
        (ctx.insn.Bits(16, 8) & 1) || (c != 63 && (c & 1)) || a == ~0U || b == ~0U || c_low == ~0U ||
        c_high == ~0U || d_low == ~0U || d_high == ~0U || d_low == 255)
        return ctx.Fail("native uniform wide multiply mode");
    // High word in R253 (base-2^16 long multiplication, as IMAD.HI), low word in R250.
    ctx.Xmad(ScratchA, a, b, 255, false, false, 0, false);
    ctx.Xmad(ScratchB, a, b, ScratchA, true, false, 2, false);
    ctx.Xmad(ScratchA, a, b, ScratchB, false, true, 1, false);
    ctx.Xmad(ScratchC, a, b, ScratchB, true, true, 2, false);
    ctx.Emit(MaxwellOp::ShrImmediatePt | ScratchA | (u64{ScratchA} << 8) | (u64{16} << 20));
    ctx.Emit(MaxwellOp::IAddRegisterPt | ScratchD | (u64{ScratchA} << 8) | (u64{ScratchC} << 20));
    ctx.Xmad(ScratchA, a, b, 255, false, false, 0, false);
    ctx.Xmad(ScratchB, a, b, 255, true, false, 0, false);
    ctx.Xmad(ScratchB, a, b, ScratchB, false, true, 0, false);
    ctx.Emit(MaxwellOp::IScaddRegisterPt | ScratchA | (u64{ScratchB} << 8) | (u64{ScratchA} << 20) | (u64{16} << 39));
    // Add the 64-bit addend: low with carry out (CC), high with carry in (X).
    ctx.Emit(MaxwellOp::IAddRegisterPt | ScratchA | (u64{ScratchA} << 8) | (u64{c_low} << 20) | (u64{1} << 47));
    ctx.Emit(MaxwellOp::IAddRegisterPt | d_high | (u64{ScratchD} << 8) | (u64{c_high} << 20) | (u64{1} << 43));
    ctx.Emit(MaxwellOp::IAddRegisterPt | d_low | (u64{ScratchA} << 8) | (u64{255} << 20));
    return Outcome::Lowered;
}

/// 0x226: IDP.2A.LO.U16.U8, two packed products plus a 32-bit accumulator.
inline Outcome LowerDotProduct2(Context& ctx) {
    if ((ctx.insn.words[2] & ~0xffU) != 0x1000 || (ctx.insn.words[1] & ~0xffU))
        return ctx.Fail("native packed dot-product mode");
    const u32 a = ctx.Reg(24), b = ctx.Reg(32), c = ctx.Reg(64);
    for (u32 component = 0; component < 2; ++component) {
        ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | (ScratchA + component) |
             (u64{b} << 8) | (u64{component * 8} << 20));
        ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | (ScratchA + component) |
             (u64{ScratchA + component} << 8) | (u64{0xff} << 20));
    }
    ctx.Xmad(ScratchC, a, ScratchA, c, false, false, 0, false);
    ctx.Xmad(static_cast<u32>(ctx.dest), a, ScratchB, ScratchC, true, false, 0, false);
    return Outcome::Lowered;
}

// Declared forms (native-shader-gaps.md S16.12, S16.13). The 32-bit IMAD forms (register 0x224, immediate addend
// 0x424, constant addend 0x624, immediate multiplier 0x824, constant multiplier 0xa24) do not read bit 73, the
// signedness of the product: set in most IMADs of the zip (e.g. 1534 of 1584 0x624), it cannot change the low 32 bits
// these forms write, so it is a don't-care field (the paths that compare word 2 exactly still refuse it themselves).
// The constant forms do not read 32-37 (below the bank offset), and 0x624 does not read 62-63 (the abs/neg of the
// constant operand, which its IMAD.MOV path ignored; S16.9 M4): never set in the zip, refused.
constexpr std::array<FormBits, 1> IntegerMultiplyAddForms(std::array<u32, 4> decoded) {
    return {{{"IMAD", {}, {}, decoded, BitMask({{73, 1}})}}};
}
inline constexpr auto IntegerMultiplyAddRegisterForms = IntegerMultiplyAddForms(RowBitsWithout(0x224, {{73, 1}}));
inline constexpr auto IntegerMultiplyAddImmediateAddendForms =
    IntegerMultiplyAddForms(RowBitsWithout(0x424, {{73, 1}}));
inline constexpr auto IntegerMultiplyAddConstantAddendForms =
    ConstantSourceForms("IMAD", RowBitsWithout(0x624, {{62, 2}, {73, 1}}), BitMask({{73, 1}}));
inline constexpr auto IntegerMultiplyAddImmediateForms = IntegerMultiplyAddForms(RowBitsWithout(0x824, {{73, 1}}));
inline constexpr auto IntegerMultiplyAddConstantForms =
    ConstantSourceForms("IMAD", RowBitsWithout(0xa24, {{73, 1}}), BitMask({{73, 1}}));

// Register operands (lowering/operands.h), as the register shadowing had them: Rd, Ra at 24, Rb at 32 in the register
// form, Rc at 64; the wide forms write a pair and read Rc as a pair where it is 64 bits.
inline constexpr RegisterOperand MultiplyImmediateRegisters[]{Dst(16), Src(24), Src(64)};
// IMAD, all-register form (d2ac7224: R172 = R210 * R172 + RZ).
inline constexpr RegisterOperand MultiplyRegisterRegisters[]{Dst(16), Src(24), Src(32), Src(64)};
// The high product with an immediate multiplier (296cac7500: R1 = hi(R208 * imm)).
inline constexpr RegisterOperand MultiplyHighImmediateRegisters[]{Dst(16), Src(24)};
inline constexpr RegisterOperand WideMultiplyRegisters[]{Dst(16, 2), Src(24), Src(32), Src(64, 2)};
inline constexpr RegisterOperand WideMultiplyConstantRegisters[]{Dst(16, 2), Src(24), Src(64)};
inline constexpr RegisterOperand WideMultiplyImmediateRegisters[]{Dst(16, 2), Src(24), Src(64, 2)};

// IMAD with a constant or uniform operand, the high products with a constant or immediate multiplier, IDP: Rd, Ra at
// 24, Rb at 32 in the register form, Rc at 64 where the form has an addend. The uniform UIMAD.WIDE names only uniform
// registers, which it maps itself.
inline constexpr RegisterOperand MultiplyConstantRegisters[]{Dst(16), Src(24), Src(64)};
inline constexpr RegisterOperand MultiplyHighRegisters[]{Dst(16), Src(24), Src(32), Src(64)};
inline constexpr RegisterOperand MultiplyHighConstantRegisters[]{Dst(16), Src(24)};

inline constexpr std::array MultiplyHandlers{
    HandlerEntry{.opcode = 0x224, .handler = &LowerIntegerMultiplyAdd, .forms = IntegerMultiplyAddRegisterForms, .registers = Declare(MultiplyRegisterRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x424, .handler = &LowerIntegerMultiplyAddImmediateAddend, .forms = IntegerMultiplyAddImmediateAddendForms, .registers = Declare(MultiplyImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x624, .handler = &LowerIntegerMultiplyAddImmediateAddend, .forms = IntegerMultiplyAddConstantAddendForms, .registers = Declare(MultiplyImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x824, .handler = &LowerIntegerMultiplyAddImmediate, .forms = IntegerMultiplyAddImmediateForms, .registers = Declare(MultiplyImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa24, .handler = &LowerIntegerMultiplyAddConstant, .forms = IntegerMultiplyAddConstantForms, .registers = Declare(MultiplyConstantRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xc24, .handler = &LowerIntegerMultiplyAddUniform, .registers = Declare(MultiplyConstantRegisters)},
    HandlerEntry{.opcode = 0xe24, .handler = &LowerIntegerMultiplyAddUniform, .registers = Declare(MultiplyConstantRegisters)},
    HandlerEntry{.opcode = 0x225, .handler = &LowerWideMultiplyAdd, .registers = Declare(WideMultiplyRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x227, .handler = &LowerWideMultiplyAdd, .registers = Declare(MultiplyHighRegisters)},
    HandlerEntry{.opcode = 0x625, .handler = &LowerWideMultiplyAdd, .registers = Declare(WideMultiplyConstantRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x825, .handler = &LowerWideMultiplyAdd, .registers = Declare(WideMultiplyImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa27, .handler = &LowerHighMultiplyConstant, .registers = Declare(MultiplyHighConstantRegisters)},
    HandlerEntry{.opcode = 0x827, .handler = &LowerHighMultiplyImmediate, .registers = Declare(MultiplyHighImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x2a5, .handler = &LowerUniformWideMultiplyAdd, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x226, .handler = &LowerDotProduct2, .registers = Declare(MultiplyHighRegisters)},
};

} // namespace Shader::Ampere::Lowering

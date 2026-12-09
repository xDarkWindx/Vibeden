// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The single-precision float and conversion family of the native lowering (native-shader-gaps.md S16.2, S16.10, run
// C): FADD (0x221, 0x421, 0x621, 0x821, 0xa21, 0xe21), FMUL (0x220, 0x820, 0xa20, 0xc20), FFMA (0x223, 0x423, 0x623,
// 0x823, 0xa23, 0xc23, 0xe23), FMNMX (0x209, 0x809, 0xa09, 0xc09), FSET (0x20a, 0x80a, 0xa0a, 0xc0a), MUFU (0x308,
// 0xb08, 0xd08), FRND (0x307, 0xb07), FSWZADD (0x822), and the conversions F2F (0x304), F2I (0x305, 0xb05, 0xd05,
// 0x311), I2F (0x306, 0x312, 0x906), I2FP (0x245, 0xa45, 0xc45, 0x845). One function per form of the switch of
// LowerToMaxwellPass, the body moved as it was; reached through lowering/dispatch.h. FSETP shares its case with ISETP
// (lowering/predicate.h) and FSEL with SEL (lowering/integer.h).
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

/// 0x221, 0x421, 0x621, 0x821, 0xa21, 0xe21: FADD
inline Outcome LowerFloatAdd(Context& ctx) {
    if (ctx.insn.Bits(81, 10) ||
        (ctx.opcode != 0x621 && ctx.opcode != 0xa21 && (ctx.insn.Bits(91, 1) != 0) != (ctx.opcode == 0xe21)))
        return ctx.Fail("native FADD mode");
    const u32 a = ctx.Operand(0), b = ctx.Operand(ctx.insn.Bits(9, 3) == 2 || ctx.insn.Bits(9, 3) == 3 || ctx.insn.Bits(9, 3) == 7 ? 2 : 1);
    ctx.Emit(ctx.Base(MaxwellOp::FAddRegister) | (u64{a} << 8) | (u64{b} << 20) |
        (u64{ctx.insn.Bits(78, 2)} << 39) | (u64{ctx.insn.Bits(80, 1)} << 44) | (u64{ctx.insn.Bits(77, 1)} << 50));
    return Outcome::Lowered;
}

/// 0x220, 0x820, 0xa20, 0xc20: FMUL
inline Outcome LowerFloatMultiply(Context& ctx) {
    const u32 scale = ctx.insn.Bits(84, 3);
    if (ctx.insn.Bits(76, 1) || !scale || ctx.insn.Bits(81, 3) ||
        ctx.insn.Bits(87, 4) ||
        (ctx.opcode != 0xa20 && (ctx.insn.Bits(91, 1) != 0) != (ctx.opcode == 0xc20)) ||
        (scale != 4 && (!ctx.insn.Bits(80, 1) || ctx.insn.Bits(78, 2))))
        return ctx.Fail("native FMUL scale/mode");
    const u32 a = ctx.Operand(0), b = ctx.Operand(1);
    ctx.Emit(ctx.Base(MaxwellOp::FMulRegister) | (u64{a} << 8) | (u64{b} << 20) |
        (u64{ctx.insn.Bits(78, 2)} << 39) | (u64{scale < 4 ? 4U - scale : scale > 4 ? 11U - scale : 0U} << 41) | (u64{ctx.insn.Bits(80, 1)} << 44) | (u64{ctx.insn.Bits(77, 1)} << 50));
    return Outcome::Lowered;
}

/// 0x223, 0x423, 0x623, 0x823, 0xa23, 0xc23, 0xe23: FFMA
inline Outcome LowerFloatFusedMultiplyAdd(Context& ctx) {
    if (ctx.insn.Bits(76, 1) ||
        (ctx.insn.Bits(81, 11) & ~((ctx.opcode == 0x623 || ctx.opcode == 0xa23 || ctx.opcode == 0xc23 || ctx.opcode == 0xe23) ? 0x400U : 0U)))
        return ctx.Fail("native FFMA denormal/source mode");
    const u32 a = ctx.Operand(0), b = ctx.Operand(1), c = ctx.Operand(2);
    ctx.Emit(ctx.Base(MaxwellOp::FFmaRegister) | (u64{a} << 8) | (u64{b} << 20) | (u64{c} << 39) |
        (u64{ctx.insn.Bits(77, 1)} << 50) | (u64{ctx.insn.Bits(78, 2)} << 51) | (u64{ctx.insn.Bits(80, 1)} << 53));
    return Outcome::Lowered;
}

/// 0x209, 0x809, 0xa09, 0xc09: FMNMX, including a uniform source
inline Outcome LowerFloatMinMax(Context& ctx) {
    // Bit 91 is part of the uniform-register form's encoding.
    if (ctx.insn.Bits(74, 6) || ctx.insn.Bits(82, 5) ||
        (ctx.opcode != 0xc09 && ctx.opcode != 0xa09 && ctx.insn.Bits(91, 1)))
        return ctx.Fail("native floating min/max mode");
    const u32 a = ctx.Operand(0), b = ctx.Operand(1);
    const bool propagate_nan = ctx.insn.Bits(81, 1);
    if (propagate_nan)
        ctx.Emit(MaxwellOp::FSetRegister | ctx.predicate | ScratchD | (u64{a} << 8) |
             (u64{b} << 20) | (u64{7} << 39) | (u64{7} << 48));
    ctx.Emit(ctx.Base(MaxwellOp::FMnmxRegister) | (u64{a} << 8) | (u64{b} << 20) |
         (u64{ctx.insn.Bits(87, 3)} << 39) | (u64{ctx.insn.Bits(90, 1)} << 42) |
         (u64{ctx.insn.Bits(80, 1)} << 44));
    if (propagate_nan) {
        ctx.Emit(ctx.Base(MaxwellOp::LopRegister) | (ctx.dest << 8) | (u64{ScratchD} << 20) | (u64{7} << 48));
        ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchD | (u64{ScratchD} << 8) |
             (u64{0xffffffffU} << 20) | (u64{2} << 53));
        ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchD | (u64{ScratchD} << 8) | (u64{0x7fffffffU} << 20));
        ctx.Emit(ctx.Base(MaxwellOp::LopRegister) | (ctx.dest << 8) | (u64{ScratchD} << 20) |
             (u64{1} << 41) | (u64{7} << 48));
    }
    return Outcome::Lowered;
}

/// 0x20a, 0x80a, 0xa0a, 0xc0a: FSET.BF combined with Pc (87-90) by 74-75
inline Outcome LowerFloatSet(Context& ctx) {
    // The combining predicate and operation map onto Maxwell FSET's (39-42 and 45-46), as
    // Eglantine does. This also covers the PT-OR form [merge-fset-or] once special-cased
    // here (P1, OR), and the P0-AND form in Donkey Kong Bananza's graphics.
    if (ctx.insn.Bits(64, 8) || ctx.insn.Bits(74, 2) == 3 || ctx.insn.Bits(81, 6) ||
        (ctx.opcode != 0xa0a && ctx.insn.Bits(91, 1) != (ctx.opcode == 0xc0a ? 1U : 0U)))
        return ctx.Fail("native floating comparison output mode");
    const u32 a = ctx.Operand(0), b = ctx.Operand(1);
    ctx.Emit(ctx.Base(MaxwellOp::FSetRegister) | (u64{a} << 8) | (u64{b} << 20) |
         (u64{ctx.insn.Bits(87, 4)} << 39) | (u64{ctx.insn.Bits(74, 2)} << 45) |
         (u64{ctx.insn.Bits(76, 4)} << 48) | (u64{1} << 52) |
         (u64{ctx.insn.Bits(80, 1)} << 55));
    return Outcome::Lowered;
}

/// 0x308, 0xb08, 0xd08: MUFU
inline Outcome LowerMultiFunction(Context& ctx) {
    const u32 operation = ctx.insn.Bits(74, 6);
    if (operation > 9 || (operation == 9 && ctx.insn.Bits(73, 1)) || operation == 6 || operation == 7 || ctx.insn.Bits(80, 11) ||
        (ctx.opcode == 0xd08 ? !ctx.insn.Bits(91, 1) || (ctx.insn.words[1] & ~0xc00000ffU) != 0
                             : (ctx.opcode != 0xb08 && ctx.insn.Bits(91, 1) != 0))) return ctx.Fail("native MUFU mode");
    if (ctx.insn.Bits(73, 1)) {
        if (ctx.opcode != 0x308 || ctx.insn.Bits(60, 2) > 1)
            return ctx.Fail("native half special-function source");
        ctx.Emit(MaxwellOp::F2FRegister | ctx.predicate | ScratchA | (u64{2} << 8) | (u64{1} << 10) |
             (u64{ctx.Reg(32)} << 20) | (u64{ctx.insn.Bits(60, 1)} << 41) |
             (u64{ctx.insn.Bits(63, 1)} << 45) | (u64{ctx.insn.Bits(62, 1)} << 49));
        // MUFU.SIN/COS take turns on SM70+; Eden's Maxwell MUFU expects radians.
        if (operation == 0 || operation == 1)
            ctx.Emit(MaxwellOp::FMul32Immediate | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{0x40c90fdbU} << 20));
        ctx.Emit(MaxwellOp::Mufu | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{operation} << 20));
        ctx.Emit(ctx.Base(MaxwellOp::F2FRegister) | (u64{1} << 8) | (u64{2} << 10) | (u64{ScratchA} << 20));
    } else {
        u32 src = ctx.Operand(1);
        if (operation == 0 || operation == 1) {
            ctx.Emit(MaxwellOp::FMul32Immediate | ctx.predicate | ScratchA | (u64{src} << 8) | (u64{0x40c90fdbU} << 20));
            src = ScratchA;
        }
        ctx.Emit(ctx.Base(MaxwellOp::Mufu) | (u64{src} << 8) | (u64{operation} << 20));
    }
    return Outcome::Lowered;
}

/// 0x307, 0xb07: FRND.F32 / FRND.F16, round to an integral floating-point value (0xb07: constant buffer)
inline Outcome LowerFloatRound(Context& ctx) {
    if (ctx.opcode == 0x307 &&
        (ctx.insn.words[2] == 0x00100800 || ctx.insn.words[2] == 0x0010c800)) {
        // FRND.F16.RN / FRND.F16.TRUNC (ported from lichii lower_to_maxwell.h:3115).
        if (ctx.insn.Bits(24, 8) || (ctx.insn.words[1] & ~0x100000ffU))
            return ctx.Fail("native half round mode");
        ctx.Emit(ctx.Base(MaxwellOp::F2FRegister) | (u64{1} << 8) | (u64{1} << 10) |
             (u64{ctx.Reg(32)} << 20) | (u64{8 + ctx.insn.Bits(78, 2)} << 39) |
             (u64{ctx.insn.Bits(60, 1)} << 41));
        return Outcome::Lowered;
    }
    if (ctx.insn.Bits(75, 2) != 2 || ctx.insn.Bits(84, 2) != 2 || ctx.insn.Bits(81, 3) ||
        ctx.insn.Bits(86, 5) || (ctx.opcode != 0xb07 && ctx.insn.Bits(91, 1))) return ctx.Fail("native floating round format");
    if (ctx.opcode == 0xb07 && !ctx.ValidCbuf()) return ctx.Fail("native constant buffer address");
    const bool bindless = ctx.opcode == 0xb07 && ctx.IsBindlessCbuf();
    if (bindless && !ctx.EmitCbufLoad(ScratchA)) return ctx.Fail(ctx.operand_error);
    ctx.Emit(ctx.Base(ctx.opcode == 0xb07 && !bindless ? MaxwellOp::F2FCbuf : MaxwellOp::F2FRegister) | (u64{2} << 8) | (u64{2} << 10) |
         (ctx.opcode == 0xb07 && !bindless ? ctx.Cbuf() : u64{bindless ? ScratchA : ctx.Reg(32)} << 20) | (u64{8 + ctx.insn.Bits(78, 2)} << 39) |
         (u64{ctx.insn.Bits(80, 1)} << 44) | (u64{ctx.insn.Bits(63, 1)} << 45) |
         (u64{ctx.insn.Bits(62, 1)} << 49));
    return Outcome::Lowered;
}

/// 0x822: FSWZADD, bounded quad derivative sign patterns.
inline Outcome LowerSwizzledAdd(Context& ctx) {
    // The native byte has the codes of the Maxwell one (0 add, 1 and 2 the subtractions, 3 the move) with the
    // lane order reversed, so 0x66 and 0x5a become 0x99 and 0xa5. The backend's table has no +b, so the 0xeb form
    // (lanes 0 and 3 b, lanes 1 and 2 b - a) is lowered as the negation of 0xd7 (-b, a - b, a - b, -b): a declared
    // mitigation, exact for finite operands up to the sign of zero (native-shader-gaps.md S15.4 item 3, S15.7).
    const u32 swizzle = ctx.insn.words[1];
    if ((swizzle != 0x66 && swizzle != 0x5a && swizzle != 0xeb) || ctx.insn.words[2] > 255)
        return ctx.Fail("native swizzled add mode");
    // Maxwell encodes operand signs rather than the native operation enum.
    const u32 maxwell = swizzle == 0x66 ? 0x99U : swizzle == 0x5a ? 0xa5U : 0xd7U;
    ctx.Emit(ctx.Base(MaxwellOp::FSwzAdd) | (u64{ctx.Reg(24)} << 8) |
         (u64{ctx.Reg(64)} << 20) | (u64{maxwell} << 28));
    if (swizzle == 0xeb) {
        // The destination's sign flipped in place (LOP32I.XOR 0x80000000), the negation this file already uses.
        ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ctx.dest | (u64{ctx.dest} << 8) | (u64{0x80000000} << 20) | (u64{2} << 53));
        ++ctx.program.result.relaxed_swizzled_moves;
    }
    return Outcome::Lowered;
}

/// 0x304: F2F.F16.F32, scalar round-to-nearest conversion.
inline Outcome LowerFloatToHalf(Context& ctx) {
    if (ctx.insn.words[2] != 0x00200800 || ctx.insn.Bits(24, 8) ||
        (ctx.insn.words[1] & ~0xc00000ffU))
        return ctx.Fail("native scalar float conversion mode");
    ctx.Emit(ctx.Base(MaxwellOp::F2FRegister) | (u64{1} << 8) | (u64{2} << 10) |
         (u64{ctx.Reg(32)} << 20) | (u64{ctx.insn.Bits(62, 1)} << 49) |
         (u64{ctx.insn.Bits(63, 1)} << 45));
    return Outcome::Lowered;
}

/// 0x305, 0xb05, 0xd05: F2I NTZ, register/constant-buffer/uniform source
inline Outcome LowerFloatToInteger(Context& ctx) {
    // Bit 91 is part of the uniform-register form's encoding.
    const u32 mode = ctx.insn.words[2] & ~((ctx.opcode == 0xd05 || ctx.opcode == 0xb05) ? 0x08000000U : 0U);
    // F16 source: bit 72 signs the result as in the other forms, bit 60 picks H0/H1.
    // signed_half handles F2I.F16.NTZ / F2I.F16.FLOOR to S32 (ported from lichii lower_to_maxwell.h:2289).
    const bool signed_half = ctx.opcode == 0x305 && (mode == 0x00103100 || mode == 0x00107100);
    const bool half = signed_half || (ctx.opcode == 0x305 && (mode & ~0x100U) == 0x0010f000);
    const bool small = mode == 0x00212800;
    const bool floor = (mode & ~0x10100U) == 0x00207000;
    const bool nearest = (mode & ~0x10100U) == 0x00203000;
    const bool round_up = (mode & ~0x10100U) == 0x0020b000;
    // F2I.S8 (Donkey Kong Bananza) and F2I.U16/S16.TRUNC, from Eglantine.
    const bool signed_byte = ctx.opcode == 0x305 && mode == 0x0021e100;
    const bool short_trunc = ctx.opcode == 0x305 && (mode & ~0x100U) == 0x0021e800;
    // Any 16-bit result (bits 75-77 = 0b101) with any rounding (78-79, Maxwell F2I's numbering at 39), FTZ (80) and
    // sign (72), from a register or a constant buffer (S19: PRAGMATA's F2I.U16.CEIL R1, R1 and F2I.FTZ.U16.TRUNC from
    // c[0x3][0x170]); `small` and `short_trunc` are two of its cases and keep their encoding.
    const bool sixteen = (ctx.opcode == 0x305 || ctx.opcode == 0xb05) && (mode & ~0x1c100U) == 0x00202800;
    // Bit 62: |Rs| on the register form (F2I.FTZ.U16.NTZ R26, |R42|).
    const bool absolute = ctx.opcode == 0x305 && !half && ctx.insn.Bits(62, 1);
    // Bit 63: -Rs (S9 family 2, Fritchii c9ebb5c3 shape: Ocarina F2I.S32 R3 = -R19, word 00037305 80000013).
    const bool negate = ctx.opcode == 0x305 && !half && ctx.insn.Bits(63, 1);
    if ((!half && !small && !floor && !nearest && !round_up && !signed_byte && !short_trunc && !sixteen &&
         (mode & ~0x10100U) != 0x0020f000) ||
        (ctx.opcode != 0xb05 && (ctx.insn.words[1] & (half ? 0xefffff00U : 0xffffff00U & ~((absolute ? 0x40000000U : 0U) | (negate ? 0x80000000U : 0U))))) ||
        (ctx.opcode == 0xd05 && ctx.UniformRegister(ctx.insn.Bits(32, 8)) == ~0U)) {
        return ctx.Fail("native float-to-integer conversion mode");
    }
    const bool is_signed = ctx.insn.Bits(72, 1);
    u32 source = ctx.opcode == 0xb05 ? ctx.Materialize(2, 0, ScratchC, ctx.insn.Bits(62, 1) != 0, ctx.insn.Bits(63, 1) != 0) // [merge-audit-f2i]
               : ctx.opcode == 0xd05 ? ctx.UniformRegister(ctx.insn.Bits(32, 8)) : ctx.Reg(32);
    if (half) {
        ctx.ExtractHalf({source, ctx.insn.Bits(60, 1) ? 3U : 2U, false, false}, 0, ScratchC);
        source = ScratchC;
    }
    // R252 rather than Eglantine's R249: programs here may use registers up to R249.
    // The unsigned path below reads it into R250 before reusing R252.
    if (absolute || negate) source = ctx.Materialize(0, source, ScratchC, absolute, negate);
    if (signed_half) {
        // Finite FP16 values fit in (-65536, 65536): map NaN -> 0, +Inf -> INT32_MAX, -Inf -> INT32_MIN.
        ctx.MovImm(ScratchD, 0x47800000);
        ctx.Emit(MaxwellOp::FSetRegister | ctx.predicate | ScratchA | (u64{ScratchC} << 8) |
             (u64{ScratchD} << 20) | (u64{7} << 39) | (u64{1} << 48) | (u64{1} << 54));
        ctx.Emit(MaxwellOp::FSetRegister | ctx.predicate | ScratchB | (u64{ScratchC} << 8) |
             (u64{ScratchD} << 20) | (u64{7} << 39) | (u64{4} << 48));
        ctx.MovImm(ScratchD, 0xc7800000);
        ctx.Emit(MaxwellOp::FSetRegister | ctx.predicate | ScratchD | (u64{ScratchC} << 8) |
             (u64{ScratchD} << 20) | (u64{7} << 39) | (u64{1} << 48));
        ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ScratchC | (u64{ScratchC} << 8) |
             (u64{ScratchA} << 20) | (u64{7} << 48));
        ctx.Emit(ctx.Base(MaxwellOp::F2IRegister) | (u64{2} << 8) | (u64{2} << 10) |
             (u64{1} << 12) | (u64{ScratchC} << 20) | (u64{ctx.insn.Bits(78, 2)} << 39));
        ctx.MovImm(ScratchA, 0x7fffffff);
        ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ScratchB | (u64{ScratchB} << 8) |
             (u64{ScratchA} << 20) | (u64{7} << 48));
        ctx.MovImm(ScratchA, 0x80000000);
        ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ScratchD | (u64{ScratchD} << 8) |
             (u64{ScratchA} << 20) | (u64{7} << 48));
        ctx.Emit(ctx.Base(MaxwellOp::LopRegister) | (ctx.dest << 8) | (u64{ScratchB} << 20) |
             (u64{1} << 41) | (u64{7} << 48));
        ctx.Emit(ctx.Base(MaxwellOp::LopRegister) | (ctx.dest << 8) | (u64{ScratchD} << 20) |
             (u64{1} << 41) | (u64{7} << 48));
        return Outcome::Lowered;
    }
    if (!is_signed) {
        // Clear NaNs without consuming a guest predicate. Clamp the
        // conversion below 2^32, retaining an overflow mask for saturation.
        ctx.Emit(MaxwellOp::FSetRegister | ctx.predicate | ScratchA | (u64{source} << 8) |
             (u64{source} << 20) | (u64{7} << 39) | (u64{7} << 48));
        ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ScratchA | (u64{source} << 8) |
             (u64{ScratchA} << 20) | (u64{7} << 48));
        if (!small && !short_trunc && !sixteen) {
        ctx.MovImm(ScratchC, 0x4f800000);
        ctx.Emit(MaxwellOp::FSetRegister | ctx.predicate | ScratchB | (u64{ScratchA} << 8) |
             (u64{ScratchC} << 20) | (u64{7} << 39) | (u64{6} << 48));
        ctx.MovImm(ScratchC, 0x4f7fffff);
        ctx.Emit(MaxwellOp::FMnmxRegister | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
             (u64{ScratchC} << 20) | (u64{7} << 39));
        }
        source = ScratchA;
    }
    ctx.Emit(ctx.Base(MaxwellOp::F2IRegister) | (u64{small || signed_byte || short_trunc || sixteen ? 1U : 2U} << 8) | (u64{2} << 10) |
         (u64{is_signed} << 12) | (u64{source} << 20) |
         (u64{sixteen ? ctx.insn.Bits(78, 2) : small || nearest ? 0U : floor ? 1U : round_up ? 2U : 3U} << 39) |
         (u64{ctx.insn.Bits(80, 1)} << 44));
    if (signed_byte) {
        // Convert to signed 16 bits, then saturate to the signed 8-bit range.
        ctx.Emit(ctx.Base(MaxwellOp::I2IRegister) | (u64{1} << 10) | (u64{1} << 12) |
             (u64{1} << 13) | (ctx.dest << 20) | (u64{1} << 50));
    }
    if (!is_signed && !small && !short_trunc && !sixteen) {
        ctx.Emit(ctx.Base(MaxwellOp::LopRegister) | (ctx.dest << 8) | (u64{ScratchB} << 20) |
             (u64{1} << 41) | (u64{7} << 48));
    }
    return Outcome::Lowered;
}

/// 0x311: F2I.FTZ.U64.TRUNC, scalar register input and paired output
inline Outcome LowerFloatToInteger64(Context& ctx) {
    if (ctx.insn.words[2] != 0x0021d800 || (ctx.insn.words[1] & ~0xffU) ||
        ctx.insn.Bits(24, 8) || (ctx.dest & 1) || ctx.dest >= 254)
        return ctx.Fail("native unsigned 64-bit float conversion mode");
    ctx.Emit(ctx.Base(MaxwellOp::F2IRegister) | (u64{3} << 8) | (u64{2} << 10) |
         (u64{ctx.Reg(32)} << 20) | (u64{3} << 39) | (u64{1} << 44));
    return Outcome::Lowered;
}

/// 0x306: I2F.F32 from the low 8/16/32 bits of a register, sign at bit 74 [merge-i2f306]
/// 0x243: F2IP.U8.F32 Rd, Ra, Rb, RZ: Rb's byte in bits 0-7, Ra's in bits 8-15 (RZ: none). Each float is made 0 when
/// NaN (FSET ordered, then AND), clamped to [0, 255] and converted with the instruction's rounding (78-79). Ported from
/// Frizti/Fritchii fritchii-v5.8.4 4f5c531 (case 0x243, the branch that packs bytes; Ocarina computes with cut).
inline Outcome LowerPackedFloatToByte(Context& ctx) {
    const u32 a = ctx.Reg(24), b = ctx.Reg(32);
    if ((ctx.insn.words[1] & ~0xffU) || (ctx.insn.words[2] != 0x0000c4ffU && ctx.insn.words[2] != 0x000004ffU))
        return ctx.Fail("native packed float-to-byte mode");
    // With Ra = RZ and the 0xc4ff form (rounding 3, an Ocarina program with cut, 2026-11-15) the result is Rb's byte
    // alone, as below: the Fritchii rewrites it to its F2I.U8 form, which converts, saturates and rounds the same way.
    const auto to_byte = [&](u32 source, u32 target) {
        ctx.Emit(MaxwellOp::FSetRegister | ctx.predicate | target | (u64{source} << 8) | (u64{source} << 20) |
             (u64{7} << 39) | (u64{7} << 48));
        ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | target | (u64{source} << 8) | (u64{target} << 20) |
             (u64{7} << 48));
        ctx.MovImm(ScratchC, 0);
        ctx.Emit(MaxwellOp::FMnmxRegister | ctx.predicate | target | (u64{target} << 8) | (u64{ScratchC} << 20) |
             (u64{15} << 39));
        ctx.MovImm(ScratchC, 0x437f0000U); // 255.0f
        ctx.Emit(MaxwellOp::FMnmxRegister | ctx.predicate | target | (u64{target} << 8) | (u64{ScratchC} << 20) |
             (u64{7} << 39));
        ctx.Emit(MaxwellOp::F2IRegister | ctx.predicate | target | (u64{2} << 8) | (u64{2} << 10) |
             (u64{target} << 20) | (u64{ctx.insn.Bits(78, 2)} << 39));
    };
    to_byte(b, ScratchA);
    if (a == 255) {
        ctx.Emit(ctx.Base(MaxwellOp::MovRegister) | (u64{15} << 39) | (u64{ScratchA} << 20));
        return Outcome::Lowered;
    }
    to_byte(a, ScratchB);
    ctx.Emit(ctx.Base(MaxwellOp::IScaddRegister) | (u64{ScratchB} << 8) | (u64{ScratchA} << 20) | (u64{8} << 39));
    return Outcome::Lowered;
}

inline Outcome LowerIntegerToFloat(Context& ctx) {
    // Source size (bits 84-85), signedness (74) and rounding (78-79) use the same value
    // order as the Maxwell I2F fields; the F32 and F16 destinations (75-76 == 2 or 1) are accepted.
    // Bits 60-61 select the source byte, or for 16 bits the half (0 or 1); Maxwell's I2F field (41-42) is a byte
    // index for both, so the high half is its byte 2 (as Eglantine origin/nx2 6be10b5c1 does; Maxwell's I2F throws
    // on a 16-bit selector of 1, native-shader-gaps.md S15.16 and S15.22).
    // 0xd06 is the same conversion from a uniform register (bit 91): Ocarina computes with cut (2026-11-15), as
    // Frizti/Fritchii fritchii-v5.8.4 4f5c531 lowers it (case 0x306/0xd06).
    const bool uniform = ctx.opcode == 0xd06;
    const u32 size = ctx.insn.Bits(84, 2), selector = ctx.insn.Bits(60, 2);
    const u32 source = uniform ? ctx.UniformRegister(ctx.insn.Bits(32, 8)) : ctx.Reg(32);
    // The destination (75-76) is F32 (2) or F16 (1, S19: PRAGMATA's I2F.F16.U16), Maxwell I2F's numbering at 8; the F16
    // result goes to the low half with the high half zero (integer_floating_point_conversion.cpp), as natively.
    const u32 destination = ctx.insn.Bits(75, 2);
    const u32 fixed = (uniform ? 0x08000000U : 0U) | (destination == 1 ? 0x800U : 0x1000U);
    if ((ctx.insn.words[2] & ~0x0030c400U) != fixed || (ctx.insn.words[1] & ~0x300000ffU) ||
        size == 3 || (size == 1 && selector > 1) || (size == 2 && selector != 0) || source == ~0U ||
        (uniform && ctx.insn.Bits(24, 8)))
        return ctx.Fail("native byte-to-float conversion mode");
    ctx.Emit(ctx.Base(MaxwellOp::I2FRegister) | (u64{destination} << 8) | (u64{size} << 10) |
         (u64{ctx.insn.Bits(74, 1)} << 13) | (u64{ctx.insn.Bits(78, 2)} << 39) |
         (u64{size == 1 ? selector * 2 : selector} << 41) | (u64{source} << 20));
    return Outcome::Lowered;
}

/// 0x312: I2F.F32.U64, paired register input, RN or RP.
inline Outcome LowerInteger64ToFloat(Context& ctx) {
    const u32 source = ctx.Reg(32);
    if ((ctx.insn.words[2] != 0x00301000 && ctx.insn.words[2] != 0x00309000) ||
        (ctx.insn.words[1] & ~0xffU) || ctx.insn.Bits(24, 8) || source >= 254 || (source & 1))
        return ctx.Fail("native unsigned 64-bit integer-to-float mode");
    ctx.Emit(ctx.Base(MaxwellOp::I2FRegister) | (u64{2} << 8) | (u64{3} << 10) |
         (u64{source} << 20) | (u64{ctx.insn.words[2] == 0x00309000 ? 2U : 0U} << 39));
    return Outcome::Lowered;
}

/// 0x245, 0xa45, 0xc45: I2FP.F32.U32
inline Outcome LowerUnsignedToFloat(Context& ctx) {
    const u32 rounding = ctx.insn.Bits(78, 2);
    if ((ctx.insn.words[2] & ~(0xc400U | ((ctx.opcode == 0xa45 || ctx.opcode == 0xc45) ? 0x08000000U : 0U))) != 0x00201000 ||
        (rounding != 0 && (rounding != 3 || ctx.insn.Bits(74, 1))))
        return ctx.Fail("native packed integer-to-float format");
    const u32 src = ctx.Operand(1, false);
    ctx.Emit(ctx.Base(MaxwellOp::I2FRegister) | (u64{2} << 8) | (u64{2} << 10) |
         (u64{ctx.insn.Bits(74, 1)} << 13) | (u64{src} << 20) | (u64{rounding} << 39));
    return Outcome::Lowered;
}

/// 0x845, 0x906: I2FP.F32 / I2F.F32 of a 32-bit immediate, folded to the exact float.
inline Outcome LowerImmediateToFloat(Context& ctx) {
    const bool is_signed = ctx.insn.Bits(74, 1);
    if ((ctx.insn.words[2] & ~(0xc000U | 0x400U)) != 0x00201000 || ctx.dest == 255)
        return ctx.Fail("native integer immediate conversion mode");
    const s64 value = is_signed ? s64{static_cast<s32>(ctx.insn.words[1])} : s64{ctx.insn.words[1]};
    if (value > (1 << 24) || value < -(1 << 24))
        return ctx.Fail("native integer immediate conversion range");
    ctx.MovImm(static_cast<u32>(ctx.dest), std::bit_cast<u32>(static_cast<float>(value)));
    return Outcome::Lowered;
}

// Declared forms (native-shader-gaps.md S16.12, S16.13). FADD and FMUL have two sources, the second in the B slot
// (32-39 or the immediate, constant or uniform there) or, for the FADD forms 0x421/0x621, in the C slot read as an
// immediate or constant: neither function reads the C register field (64-71) nor its abs/neg (74-75), which their rows
// name. Never set in the zip (the probe found them ignored in every sample of 0x221, 0x421, 0x621, 0xe21, 0x220,
// 0x820, 0xa20, 0xc20; 0x821 and 0xa21 read the same way and the zip has none), now refused. The constant forms do
// not read 32-37 either (below the bank offset; never set). FADD's bit 76 was refused by the known-bit check already.
constexpr std::array<FormBits, 1> FloatTwoSourceForms(const char* name, u32 opcode) {
    const auto decoded = RowBitsWithout(opcode, {{64, 8}, {74, 2}});
    return {{{name, {}, {}, decoded}}};
}
constexpr std::array<FormBits, 2> FloatTwoSourceConstantForms(const char* name, u32 opcode) {
    return ConstantSourceForms(name, RowBitsWithout(opcode, {{64, 8}, {74, 2}}));
}
inline constexpr auto FloatAddRegisterForms = FloatTwoSourceForms("FADD", 0x221);
inline constexpr auto FloatAddImmediateCForms = FloatTwoSourceForms("FADD", 0x421);
inline constexpr auto FloatAddConstantCForms = FloatTwoSourceConstantForms("FADD", 0x621);
inline constexpr auto FloatAddImmediateForms = FloatTwoSourceForms("FADD", 0x821);
inline constexpr auto FloatAddConstantForms = FloatTwoSourceConstantForms("FADD", 0xa21);
inline constexpr auto FloatAddUniformForms = FloatTwoSourceForms("FADD", 0xe21);
inline constexpr auto FloatMultiplyRegisterForms = FloatTwoSourceForms("FMUL", 0x220);
inline constexpr auto FloatMultiplyImmediateForms = FloatTwoSourceForms("FMUL", 0x820);
inline constexpr auto FloatMultiplyConstantForms = FloatTwoSourceConstantForms("FMUL", 0xa20);
inline constexpr auto FloatMultiplyUniformForms = FloatTwoSourceForms("FMUL", 0xc20);
// FFMA (S16.9 M12): the uniform forms 0xc23 and 0xe23 carry the uniform-source flag (91) set in every one of the zip
// (199 and 112 of them) and LowerFloatFusedMultiplyAdd let either value through: canonical (1). The constant forms
// 0x623 and 0xa23 do not read 32-37 for direct c[bank][offset] (bit 91 clear) and read URn there for cx[URn][offset]
// (bit 91 set). The other forms read every bit their rows name (the probe found none ignored).
inline constexpr auto FloatFmaConstantCForms = ConstantSourceForms("FFMA", RowBitsWithout(0x623, {}));
inline constexpr auto FloatFmaConstantForms = ConstantSourceForms("FFMA", RowBitsWithout(0xa23, {}));
inline constexpr std::array FloatFmaUniformForms{
    FormBits{"FFMA (uniform)", {}, {}, RowBitsWithout(0xc23, {{91, 1}}), {}, {{{91, 1, 1}}}}};
inline constexpr std::array FloatFmaUniformCForms{
    FormBits{"FFMA (uniform)", {}, {}, RowBitsWithout(0xe23, {{91, 1}}), {}, {{{91, 1, 1}}}}};
// I2FP.F32.U32 (S16.9 M12): LowerUnsignedToFloat reads no abs/neg of its integer source (62-63, which the rows name;
// ignored by the probe, never set in the zip): refused; the constant form 0xa45 uses ConstantSourceForms;
// the uniform form 0xc45 carries the uniform-source flag (91) set in all 10 of the zip and let either value through:
// canonical (1).
inline constexpr std::array UnsignedToFloatRegisterForms{
    FormBits{"I2FP", {}, {}, RowBitsWithout(0x245, {{62, 2}})}};
inline constexpr auto UnsignedToFloatConstantForms = ConstantSourceForms("I2FP", RowBitsWithout(0xa45, {{62, 2}}));
inline constexpr std::array UnsignedToFloatUniformForms{
    FormBits{"I2FP (uniform)", {}, {}, RowBitsWithout(0xc45, {{62, 2}, {91, 1}}), {}, {{{91, 1, 1}}}}};

// Register operands (lowering/operands.h), as the register shadowing had them (S9 family 3, Fritchii c9ebb5c3 shape; S16, Fritchii
// fritchii-v5.8.4 4f5c531): Rd, Ra at 24, Rb at 32 in the register form, Rc at 64. 0xb08 and 0xd08 name only Rd.
inline constexpr RegisterOperand FloatDestinationRegisters[]{Dst(16)};
// 0x308 and I2FP.F32.U32 with a register source (00e07245 000000c3: R224 = float(R195)): Rd and Rb.
inline constexpr RegisterOperand FloatSourceBRegisters[]{Dst(16), Src(32)};
inline constexpr RegisterOperand FloatRegisterRegisters[]{Dst(16), Src(24), Src(32)};
inline constexpr RegisterOperand FloatImmediateRegisters[]{Dst(16), Src(24)};
inline constexpr RegisterOperand FloatFusedRegisters[]{Dst(16), Src(24), Src(32), Src(64)};
inline constexpr RegisterOperand FloatFusedImmediateRegisters[]{Dst(16), Src(24), Src(64)};

// FMNMX and FSET: Rd, Ra at 24 and Rb at 32 in the register form; FRND, F2F, F2I and I2F: Rd and the source at 32 (F2F
// and the 64-bit conversions require 24-31 to be 0, a form check); the immediate, constant and uniform forms read Ra
// and, for FFMA, Rc at 64. F2I.U64 writes a pair, I2F.U64 reads one. FSWZADD reads Ra and Rb at 64; the
// immediate-to-float forms write Rd only.
inline constexpr RegisterOperand FloatTwoRegisters[]{Dst(16), Src(24), Src(32)};
inline constexpr RegisterOperand FloatConvertRegisters[]{Dst(16), Src(32)};
inline constexpr RegisterOperand FloatOneRegisters[]{Dst(16), Src(24)};
inline constexpr RegisterOperand FloatFusedOtherRegisters[]{Dst(16), Src(24), Src(64)};
inline constexpr RegisterOperand FloatDestinationOnlyRegisters[]{Dst(16)};
inline constexpr RegisterOperand FloatToInteger64Registers[]{Dst(16, 2), Src(32)};
inline constexpr RegisterOperand Integer64ToFloatRegisters[]{Dst(16), Src(32, 2)};

inline constexpr std::array FloatHandlers{
    HandlerEntry{.opcode = 0x221, .handler = &LowerFloatAdd, .forms = FloatAddRegisterForms, .registers = Declare(FloatRegisterRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x421, .handler = &LowerFloatAdd, .forms = FloatAddImmediateCForms, .registers = Declare(FloatImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x621, .handler = &LowerFloatAdd, .forms = FloatAddConstantCForms, .registers = Declare(FloatImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x821, .handler = &LowerFloatAdd, .forms = FloatAddImmediateForms, .registers = Declare(FloatOneRegisters)},
    HandlerEntry{.opcode = 0xa21, .handler = &LowerFloatAdd, .forms = FloatAddConstantForms, .registers = Declare(FloatOneRegisters)},
    HandlerEntry{.opcode = 0xe21, .handler = &LowerFloatAdd, .forms = FloatAddUniformForms, .registers = Declare(FloatOneRegisters)},
    HandlerEntry{.opcode = 0x220, .handler = &LowerFloatMultiply, .forms = FloatMultiplyRegisterForms, .registers = Declare(FloatRegisterRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x820, .handler = &LowerFloatMultiply, .forms = FloatMultiplyImmediateForms, .registers = Declare(FloatOneRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa20, .handler = &LowerFloatMultiply, .forms = FloatMultiplyConstantForms, .registers = Declare(FloatImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xc20, .handler = &LowerFloatMultiply, .forms = FloatMultiplyUniformForms, .registers = Declare(FloatOneRegisters)},
    HandlerEntry{.opcode = 0x223, .handler = &LowerFloatFusedMultiplyAdd, .registers = Declare(FloatFusedRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x423, .handler = &LowerFloatFusedMultiplyAdd, .registers = Declare(FloatFusedOtherRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x623, .handler = &LowerFloatFusedMultiplyAdd, .forms = FloatFmaConstantCForms, .registers = Declare(FloatFusedOtherRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x823, .handler = &LowerFloatFusedMultiplyAdd, .registers = Declare(FloatFusedOtherRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa23, .handler = &LowerFloatFusedMultiplyAdd, .forms = FloatFmaConstantForms, .registers = Declare(FloatFusedImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xc23, .handler = &LowerFloatFusedMultiplyAdd, .forms = FloatFmaUniformForms, .registers = Declare(FloatFusedOtherRegisters)},
    HandlerEntry{.opcode = 0xe23, .handler = &LowerFloatFusedMultiplyAdd, .forms = FloatFmaUniformCForms, .registers = Declare(FloatFusedOtherRegisters)},
    HandlerEntry{.opcode = 0x209, .handler = &LowerFloatMinMax, .registers = Declare(FloatTwoRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x809, .handler = &LowerFloatMinMax, .registers = Declare(FloatOneRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa09, .handler = &LowerFloatMinMax, .registers = Declare(FloatOneRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xc09, .handler = &LowerFloatMinMax, .registers = Declare(FloatOneRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x20a, .handler = &LowerFloatSet, .registers = Declare(FloatTwoRegisters)},
    HandlerEntry{.opcode = 0x80a, .handler = &LowerFloatSet, .registers = Declare(FloatOneRegisters)},
    HandlerEntry{.opcode = 0xa0a, .handler = &LowerFloatSet, .registers = Declare(FloatOneRegisters)},
    HandlerEntry{.opcode = 0xc0a, .handler = &LowerFloatSet, .registers = Declare(FloatOneRegisters)},
    HandlerEntry{.opcode = 0x308, .handler = &LowerMultiFunction, .registers = Declare(FloatSourceBRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xb08, .handler = &LowerMultiFunction, .registers = Declare(FloatDestinationRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xd08, .handler = &LowerMultiFunction, .registers = Declare(FloatDestinationRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x307, .handler = &LowerFloatRound, .registers = Declare(FloatConvertRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xb07, .handler = &LowerFloatRound, .registers = Declare(FloatDestinationOnlyRegisters)},
    HandlerEntry{.opcode = 0x822, .handler = &LowerSwizzledAdd, .registers = Declare(FloatFusedOtherRegisters)},
    HandlerEntry{.opcode = 0x304, .handler = &LowerFloatToHalf, .registers = Declare(FloatConvertRegisters)},
    HandlerEntry{.opcode = 0x305, .handler = &LowerFloatToInteger, .registers = Declare(FloatConvertRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xb05, .handler = &LowerFloatToInteger, .registers = Declare(FloatDestinationOnlyRegisters)},
    HandlerEntry{.opcode = 0xd05, .handler = &LowerFloatToInteger, .registers = Declare(FloatDestinationOnlyRegisters)},
    HandlerEntry{.opcode = 0x311, .handler = &LowerFloatToInteger64, .registers = Declare(FloatToInteger64Registers)},
    HandlerEntry{.opcode = 0x306, .handler = &LowerIntegerToFloat, .registers = Declare(FloatConvertRegisters)},
    HandlerEntry{.opcode = 0xd06, .handler = &LowerIntegerToFloat, .registers = Declare(FloatDestinationOnlyRegisters)},
    // No ISA row: LowerPackedFloatToByte compares words 1 and 2 whole.
    HandlerEntry{.opcode = 0x243, .handler = &LowerPackedFloatToByte,
                 .own = {{0xffffffffU, 0xffffffffU, 0xffffffffU, 0xfffffe00U}, "F2IP (no ISA row)"},
                 .registers = Declare(FloatTwoRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x312, .handler = &LowerInteger64ToFloat, .registers = Declare(Integer64ToFloatRegisters)},
    HandlerEntry{.opcode = 0x245, .handler = &LowerUnsignedToFloat, .forms = UnsignedToFloatRegisterForms, .registers = Declare(FloatSourceBRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa45, .handler = &LowerUnsignedToFloat, .forms = UnsignedToFloatConstantForms, .registers = Declare(FloatDestinationOnlyRegisters)},
    HandlerEntry{.opcode = 0xc45, .handler = &LowerUnsignedToFloat, .forms = UnsignedToFloatUniformForms, .registers = Declare(FloatDestinationOnlyRegisters)},
    HandlerEntry{.opcode = 0x845, .handler = &LowerImmediateToFloat, .registers = Declare(FloatDestinationOnlyRegisters)},
    HandlerEntry{.opcode = 0x906, .handler = &LowerImmediateToFloat, .registers = Declare(FloatDestinationOnlyRegisters)},
};

} // namespace Shader::Ampere::Lowering

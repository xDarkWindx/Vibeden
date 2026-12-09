// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The shift family of the native lowering (native-shader-gaps.md S16.2, the pilot of S16.8.1): SHF in its register
// (0x219, 0xa19, 0xc19), immediate-word (0x419) and immediate (0x819) forms, and the uniform USHF (0x299, 0x899, 0x499).
// One function per form of the switch of LowerToMaxwellPass, the body moved as it was; LowerToMaxwellPass reaches them
// through the table of lowering/dispatch.h, on the opcode after the uniform remapping. The scan before the loop (the
// uniform bank lists) and the uniform guard of 0x899 (uniform_predication) stay in the driver.
#pragma once

#include <array>
#include "common/common_types.h"
#include "shader_recompiler/frontend/ampere/lowering/context.h"
#include "shader_recompiler/frontend/ampere/lowering/encodings.h"
#include "shader_recompiler/frontend/ampere/lowering/registers.h"

namespace Shader::Ampere::Lowering {

/// 0x219, 0xa19, 0xc19: U32 shifts with a zero word outside the selected result.
inline Outcome LowerShiftRegister(Context& ctx) {
    // 0xc19 takes the shift from a uniform register (S15.38: the Ocarina's mesh programs, behind their ISBERD;
    // the form as Frizti/Fritchii fritchii-v5.8.4 4f5c531 accepts it, with the uniform bank bit in words[2]).
    const u32 low = ctx.Reg(24), high = ctx.Reg(64);
    const u32 shift = ctx.opcode == 0xa19   ? ctx.Materialize(2, 0, ScratchB, false, false)
                      : ctx.opcode == 0xc19 ? ctx.UniformRegister(ctx.insn.Bits(32, 8))
                                            : ctx.Reg(32);
    const bool right = ctx.insn.Bits(76, 1) != 0, high_result = ctx.insn.Bits(80, 1) != 0;
    // SHF.R.U64 Rd, Ra, Rb, Rc: the low word of the funnel, shift in a register (S15.58 item 2; Fritchii 4f5c531).
    // A shift of 64 or more gives 0 here. That is an assumption (S15-D38): the immediate form's note says the
    // hardware clamps a U64 shift to 63, which would give high >> 31; the reference does the same as here.
    if (ctx.opcode == 0x219 && ctx.insn.words[1] <= 255 && (ctx.insn.words[2] & ~0xffU) == 0x00001200U) {
        ctx.RightShiftU64Low(static_cast<u32>(ctx.dest), low, high, shift);
        return Outcome::Lowered;
    }
    // SHF.R.S32.HI Rd, RZ, Rb, Rc: Rc shifted right arithmetically by Rb (StarFox, S19). Without the wrap bit (75) the
    // amount clamps, so it is limited to 31 first (a shift of 32 or more fills with the sign); with it, SHR.W takes the
    // amount modulo 32. Ported from zortos293/lichii e30c43d (case 0x219).
    if (ctx.opcode == 0x219 && low == 255 && ctx.insn.words[1] <= 255 && (ctx.insn.words[2] & ~0x8ffU) == 0x00011400U) {
        const bool wrap = ctx.insn.Bits(75, 1) != 0;
        if (!wrap)
            ctx.Emit(MaxwellOp::IMnmxImmediate | ctx.predicate | ScratchA | (u64{shift} << 8) | (u64{31} << 20) |
                     (u64{7} << 39));
        ctx.Emit(ctx.Base(MaxwellOp::ShrRegister) | (u64{high} << 8) | (u64{wrap ? shift : ScratchA} << 20) |
                 (u64{1} << 39) | (u64{1} << 48));
        return Outcome::Lowered;
    }
    const u32 known_bits = 0x000118ffU | ((ctx.opcode == 0xc19 || ctx.opcode == 0xa19) ? 0x08000000U : 0U);
    if ((ctx.opcode != 0xa19 && ctx.insn.words[1] > 255) || shift == ~0U ||
        (ctx.opcode == 0xa19 && ctx.insn.Bits(62, 2)) || ctx.insn.Bits(73, 2) != 3 ||
        (ctx.insn.words[2] & ~known_bits) != 0x00000600U ||
        (right ? (high_result ? low != 255 : high != 255) : (high_result || high != 255)))
        return ctx.Fail("native register shift mode");
    ctx.Emit(ctx.Base(right ? MaxwellOp::ShfRightRegister : MaxwellOp::ShfLeftRegister) |
        (u64{right ? (high_result ? high : low) : 255U} << 8) | (u64{shift} << 20) |
        (u64{right ? 255U : low} << 39) | (u64{ctx.insn.Bits(75, 1)} << 50));
    return Outcome::Lowered;
}

/// 0x21b: BMSK Rd, Ra, Rb, the mask of Rb bits starting at bit Ra: ((1 << width) - 1) << position. Without .W
/// (bit 75) both clamp at 32 (a width of 32 or more is all ones, a position of 32 or more gives 0); with it both wrap
/// modulo 32. No reference lowers it (S19: PRAGMATA); the semantics are PTX bmsk's and the operand order (position
/// in Ra, width in B) Mesa NAK's OpBMsk, a hypothesis declared in S19. Maxwell has no BMSK: SHL gives 0 for a shift
/// of 32 or more and takes it modulo 32 with .W (integer_shift_left.cpp), so ~(~0 << width) << position is exact.
inline Outcome LowerBitMask(Context& ctx) {
    if (ctx.insn.words[1] > 255 || ctx.insn.Bits(72, 2) || ctx.insn.words[2] & ~0x800U)
        return ctx.Fail("native bit mask mode");
    const u64 wrap = u64{ctx.insn.Bits(75, 1)} << 39;
    ctx.MovImm(ScratchA, 0xffffffffU);
    ctx.Emit(MaxwellOp::ShlRegister | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{ctx.Reg(32)} << 20) | wrap);
    ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{0xffffffffU} << 20) |
             (u64{2} << 53));
    ctx.Emit(ctx.Base(MaxwellOp::ShlRegister) | (u64{ScratchA} << 8) | (u64{ctx.Reg(24)} << 20) | wrap);
    return Outcome::Lowered;
}

/// 0x419: SHF.L.U32.HI with zero low word and immediate high word.
inline Outcome LowerShiftLeftImmediateWord(Context& ctx) {
    if (ctx.insn.Bits(24, 8) != 255 || (ctx.insn.words[2] & ~0x8ffU) != 0x00010600)
        return ctx.Fail("native immediate-word left shift mode");
    ctx.MovImm(ScratchB, ctx.insn.words[1]);
    ctx.Emit(ctx.Base(MaxwellOp::ShlRegister) | (u64{ScratchB} << 8) |
         (u64{ctx.Reg(64)} << 20) | (u64{ctx.insn.Bits(75, 1)} << 39));
    return Outcome::Lowered;
}

/// 0x619: SHF.L/R.U32.HI (and SHF.R.S32.HI) with zero low word, constant-buffer high word
/// (words[1]), and register shift at bits 64-71.
inline Outcome LowerShiftConstantWord(Context& ctx) {
    const u32 low = ctx.Reg(24), shift = ctx.Reg(64);
    const bool right = ctx.insn.Bits(76, 1) != 0;
    const bool high_result = ctx.insn.Bits(80, 1) != 0;
    const bool is_signed = ctx.insn.Bits(73, 2) == 2;
    if (low != 255 || !high_result || ctx.insn.Bits(62, 2) ||
        (ctx.insn.Bits(73, 2) != 3 && !(right && is_signed)) ||
        (ctx.insn.words[2] & ~0x08011effU) != 0U) {
        return ctx.Fail("native constant-word shift mode");
    }
    const u32 word = ctx.Materialize(2, 0, ScratchB, false, false);
    if (word == ~0U) return ctx.Fail("native constant-word shift operand");
    if (!right) {
        ctx.Emit(ctx.Base(MaxwellOp::ShlRegister) | (u64{word} << 8) | (u64{shift} << 20) |
                 (u64{ctx.insn.Bits(75, 1)} << 39));
    } else if (is_signed) {
        const bool wrap = ctx.insn.Bits(75, 1) != 0;
        if (!wrap)
            ctx.Emit(MaxwellOp::IMnmxImmediate | ctx.predicate | ScratchA | (u64{shift} << 8) |
                     (u64{31} << 20) | (u64{7} << 39));
        ctx.Emit(ctx.Base(MaxwellOp::ShrRegister) | (u64{word} << 8) |
                 (u64{wrap ? shift : ScratchA} << 20) | (u64{1} << 39) | (u64{1} << 48));
    } else {
        ctx.Emit(ctx.Base(MaxwellOp::ShfRightRegister) | (u64{word} << 8) | (u64{shift} << 20) |
                 (u64{255U} << 39) | (u64{ctx.insn.Bits(75, 1)} << 50));
    }
    return Outcome::Lowered;
}

/// 0x819: SHF.HI, immediate shift
inline Outcome LowerShiftImmediate(Context& ctx) {
    const bool is_signed = ctx.insn.Bits(73, 2) == 2;
    if (!ctx.insn.Bits(80, 1) && ctx.insn.Bits(76, 1) && ctx.insn.Bits(73, 2) == 1 && !ctx.insn.Bits(75, 1) &&
        ctx.insn.words[1] <= 32) {
        // SHF.R.U64 low word of the funnel (Rc:Ra) >> imm (S15.38: the Ocarina's mesh programs; ported from
        // Frizti/Fritchii fritchii-v5.8.4 4f5c531). The translator reads bits 20-38 as the immediate, so the
        // U64 clamp (bit 38) would turn every shift into 63; shifts up to 32 need no clamp.
        ctx.Emit(ctx.Base(MaxwellOp::ShfRightImmediate) | (u64{ctx.Reg(24)} << 8) | (u64{ctx.insn.words[1]} << 20) |
             (u64{ctx.Reg(64)} << 39));
        return Outcome::Lowered;
    }
    if (!ctx.insn.Bits(80, 1) && ctx.insn.Bits(76, 1) && ctx.Reg(64) == 255 &&
        ctx.insn.Bits(73, 2) == 3 && !ctx.insn.Bits(75, 1) && ctx.insn.words[1] <= 32) {
        ctx.Emit(ctx.Base(MaxwellOp::ShrImmediate) | (u64{ctx.Reg(24)} << 8) | (u64{ctx.insn.words[1]} << 20));
        return Outcome::Lowered;
    }
    if (!ctx.insn.Bits(80, 1) && !ctx.insn.Bits(76, 1) && ctx.Reg(64) == 255 &&
        ctx.insn.Bits(73, 2) == 3 && !ctx.insn.Bits(75, 1) && ctx.insn.words[1] <= 32) {
        if (ctx.insn.words[1] == 32) {
            ctx.MovImm(static_cast<u32>(ctx.dest), 0);
        } else {
            const u64 operation = ctx.insn.Bits(76, 1)
                ? MaxwellOp::ShrImmediate : MaxwellOp::ShlImmediate;
            ctx.Emit(ctx.Base(operation) | (u64{ctx.Reg(24)} << 8) |
                 (u64{ctx.insn.words[1]} << 20));
        }
        return Outcome::Lowered;
    }
    // U64 left shifts through 32 have the same high word as a 32-bit funnel shift (Kirby Air Riders geometry:
    // SHF.L.U64.HI R16 = R16:R5 << 16); as Frizti/Fritchii fritchii-v5.8.4 4f5c531 accepts (case 0x819).
    // Wrapped (.W, bit 75) immediate right shifts mask the amount to 5 bits (PRAGMATA SHF.R.W.U32.HI).
    const bool u64_left = ctx.insn.Bits(73, 2) == 1 && !ctx.insn.Bits(76, 1);
    const bool wrap = ctx.insn.Bits(75, 1) != 0;
    const bool right_wrap = wrap && ctx.insn.Bits(76, 1) && ctx.insn.Bits(73, 2) == 3;
    if ((ctx.insn.Bits(73, 2) != 3 && !is_signed && !u64_left) || (wrap && !right_wrap) ||
        !ctx.insn.Bits(80, 1) || (!right_wrap && ctx.insn.words[1] > 32))
        return ctx.Fail("native funnel-shift mode");
    const u32 low = ctx.Reg(24), high = ctx.Reg(64);
    const u32 shift = right_wrap ? (ctx.insn.words[1] & 31U) : ctx.insn.words[1];
    if (ctx.insn.Bits(76, 1)) {
        if (low != 255) return ctx.Fail("native nonzero low right-shift word");
        ctx.Emit(ctx.Base(MaxwellOp::ShrImmediate) | (u64{high} << 8) | (u64{shift} << 20) |
             (u64{is_signed} << 48));
    } else {
        if (is_signed) return ctx.Fail("native signed left funnel shift");
        ctx.Emit(ctx.Base(MaxwellOp::ShfLeftImmediate) | (u64{low} << 8) | (u64{high} << 39) | (u64{shift} << 20));
    }
    return Outcome::Lowered;
}

/// 0x299: USHF by a uniform register amount, one register shifted (SHL/SHR; bit 75 wraps),
/// or USHF.R.U64 low word. Ported from zortos293/lichii nx2 (lower_to_maxwell.h:case 0x299).
inline Outcome LowerUniformShiftRegister(Context& ctx) {
    const u32 dst = ctx.UniformRegister(ctx.insn.Bits(16, 8));
    const u32 low = ctx.UniformRegister(ctx.insn.Bits(24, 8));
    const u32 source = ctx.UniformRegister(ctx.insn.Bits(32, 8));
    const u32 high = ctx.UniformRegister(ctx.insn.Bits(64, 8));
    const bool right = ctx.insn.Bits(76, 1) != 0, high_result = ctx.insn.Bits(80, 1) != 0;
    const bool wrap = ctx.insn.Bits(75, 1) != 0;
    if ((ctx.insn.words[2] & ~0xffU) == 0x08001200U && !(ctx.insn.words[1] & ~0xffU) &&
        dst != ~0U && dst != 255 && low != ~0U && source != ~0U && high != ~0U) {
        ctx.RightShiftU64Low(dst, low, high, source);
        return Outcome::Lowered;
    }
    // U32 in bits 73-74; only the wrap, right and high-word flags may differ from the base pattern.
    if ((ctx.insn.words[2] & ~0x000118ffU) != 0x08000600U || (ctx.insn.words[1] & ~0xffU) ||
        dst == ~0U || dst == 255 || low == ~0U || source == ~0U || high == ~0U) {
        return ctx.Fail("native uniform shift mode");
    }
    // (high:0) shifted, high word, or (0:low) shifted, low word; both words live would need a funnel shift.
    u32 carrier = ~0U;
    if (high_result && low == 255) carrier = high;
    else if (!high_result && high == 255) carrier = low;
    if (carrier == ~0U) return ctx.Fail("native uniform shift mode");
    ctx.Emit((right ? MaxwellOp::ShrRegister : MaxwellOp::ShlRegister) | ctx.predicate | dst |
         (u64{carrier} << 8) | (u64{source} << 20) | (u64{wrap} << 39));
    return Outcome::Lowered;
}

/// 0x899: USHF; accept a zero word outside the selected half.
inline Outcome LowerUniformShift(Context& ctx) {
    const u32 dst = ctx.insn.Bits(16, 8), low = ctx.insn.Bits(24, 8), high = ctx.insn.Bits(64, 8);
    // USHF.R.U64 URd, URa, imm, URc: the low word of the funnel (S15.58 item 2; Fritchii 4f5c531).
    if (ctx.insn.words[2] == (0x08001200U | high) && dst != 63) {
        const u32 dst_reg = ctx.UniformRegister(dst), low_reg = ctx.UniformRegister(low);
        const u32 high_reg = ctx.UniformRegister(high);
        if (dst_reg == ~0U || low_reg == ~0U || high_reg == ~0U)
            return ctx.Fail("native uniform shift mode");
        ctx.MovImm(ScratchC, ctx.insn.words[1]);
        ctx.RightShiftU64Low(dst_reg, low_reg, high_reg, ScratchC);
        return Outcome::Lowered;
    }
    const bool signed_right = ctx.insn.words[2] == (0x08011400U | high);
    const bool unsigned_right = ctx.insn.words[2] == (0x08011600U | high);
    if ((signed_right || unsigned_right) && low == 63 && high < 63 &&
        dst < 63 && ctx.insn.words[1] <= 32) {
        ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ctx.UniformRegister(static_cast<u32>(dst)) |
             (u64{ctx.UniformRegister(high)} << 8) | (u64{ctx.insn.words[1]} << 20) | (u64{signed_right} << 48));
        return Outcome::Lowered;
    }
    // USHF.R.U32 URd, URa, n, URZ: a logical right shift of the low register (the zero high word adds nothing).
    if (ctx.insn.words[2] == 0x0800163f && low < 63 && dst < 63 && ctx.insn.words[1] <= 32) {
        ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ctx.UniformRegister(static_cast<u32>(dst)) |
             (u64{ctx.UniformRegister(low)} << 8) | (u64{ctx.insn.words[1]} << 20));
        return Outcome::Lowered;
    }
    const bool high_result = ctx.insn.words[2] == (0x08010600U | high) && low == 63 && high < 63;
    const bool low_result = ctx.insn.words[2] == 0x0800063f && low < 63;
    if (dst >= 63 || ctx.insn.words[1] > 32 || (!high_result && !low_result))
        return ctx.Fail("native uniform shift mode");
    ctx.Emit(MaxwellOp::ShlImmediate | ctx.predicate | ctx.UniformRegister(static_cast<u32>(dst)) |
         (u64{ctx.UniformRegister(high_result ? high : low)} << 8) | (u64{ctx.insn.words[1]} << 20));
    return Outcome::Lowered;
}

/// 0x499: USHF.L.U32.HI URd, URZ, URb, imm: imm << URb (S15.63 item 2; Fritchii 4f5c531), as 0x419.
inline Outcome LowerUniformShiftLeftImmediateWord(Context& ctx) {
    const u32 target = ctx.UniformRegister(static_cast<u32>(ctx.dest));
    const u32 shift = ctx.UniformRegister(ctx.insn.Bits(64, 8));
    if (ctx.insn.Bits(24, 8) != 63 || (ctx.insn.words[2] & ~0x8ffU) != 0x08010600 || (ctx.insn.words[3] & 0xc00001ffU) ||
        target == ~0U || target == 255 || shift == ~0U)
        return ctx.Fail("native uniform immediate high-word shift mode");
    ctx.MovImm(ScratchA, ctx.insn.words[1]);
    ctx.Emit(MaxwellOp::ShlRegister | ctx.predicate | target | (u64{ScratchA} << 8) | (u64{shift} << 20) |
         (u64{ctx.insn.Bits(75, 1)} << 39));
    return Outcome::Lowered;
}

// Register operands (lowering/operands.h), as the register shadowing had them: Rd, Ra at 24, Rc at 64.
inline constexpr RegisterOperand ShiftImmediateRegisters[]{Dst(16), Src(24), Src(64)};

// SHF: Rd, the low word Ra at 24, the high word Rc at 64, and the shift Rb at 32 in the register form (0xa19 reads it
// from a constant buffer, 0xc19 from a uniform register); 0x419 reads Rc at 64 and requires Ra = RZ (a form check,
// not a read). The uniform USHF forms name only uniform registers, which they map themselves.
inline constexpr RegisterOperand ShiftRegisterRegisters[]{Dst(16), Src(24), Src(32), Src(64)};
inline constexpr RegisterOperand BitMaskRegisters[]{Dst(16), Src(24), Src(32)};
inline constexpr RegisterOperand ShiftConstantRegisters[]{Dst(16), Src(24), Src(64)};
inline constexpr RegisterOperand ShiftImmediateWordRegisters[]{Dst(16), Src(64)};

inline constexpr std::array ShiftHandlers{
    HandlerEntry{.opcode = 0x219, .handler = &LowerShiftRegister, .registers = Declare(ShiftRegisterRegisters)},
    HandlerEntry{.opcode = 0x21b, .handler = &LowerBitMask, .registers = Declare(BitMaskRegisters)},
    HandlerEntry{.opcode = 0xa19, .handler = &LowerShiftRegister, .registers = Declare(ShiftConstantRegisters)},
    HandlerEntry{.opcode = 0xc19, .handler = &LowerShiftRegister, .registers = Declare(ShiftConstantRegisters)},
    HandlerEntry{.opcode = 0x419, .handler = &LowerShiftLeftImmediateWord, .registers = Declare(ShiftImmediateWordRegisters)},
    HandlerEntry{.opcode = 0x619, .handler = &LowerShiftConstantWord, .registers = Declare(ShiftConstantRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x819, .handler = &LowerShiftImmediate, .registers = Declare(ShiftImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x299, .handler = &LowerUniformShiftRegister, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x899, .handler = &LowerUniformShift, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x499, .handler = &LowerUniformShiftLeftImmediateWord, .registers = NoRegisters},
};

} // namespace Shader::Ampere::Lowering

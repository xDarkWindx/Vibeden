// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The bit manipulation and move family of the native lowering (native-shader-gaps.md S16.2, S16.10, run C): BREV
// (0x301) and the uniform UBREV (0x2be), FLO (0x300, 0xd00) and UFLO (0x2bd), POPC (0x309, 0xd09) and UPOPC (0x2bf),
// SGXT (0x81a), PRMT (0x816) and UPRMT (0x896), MOV (0x202, 0x802, 0xa02, 0xc02) and UMOV (0x882, 0xc82). One
// function per form of the switch of LowerToMaxwellPass, the body moved as it was; reached through
// lowering/dispatch.h. The uniform guard of 0x882 and 0xc82 (uniform_predication) is applied by the driver.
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

/// 0x301: BREV register.
inline Outcome LowerBitReverse(Context& ctx) {
    if (ctx.insn.words[2] || ctx.insn.words[1] > 255) return ctx.Fail("native bit reverse mode");
    ctx.Emit(ctx.Base(MaxwellOp::ShrImmediate) | (u64{ctx.Reg(32)} << 8) |
        (u64{1} << 39) | (u64{1} << 40));
    return Outcome::Lowered;
}

/// 0x2be: UBREV, full-width bit reversal in the uniform register bank.
inline Outcome LowerUniformBitReverse(Context& ctx) {
    const u32 source = ctx.UniformRegister(ctx.insn.words[1]);
    if (ctx.dest >= 63 || source == ~0U || ctx.native_predicate != 7 ||
        ctx.insn.Bits(24, 8) || ctx.insn.words[2] != 0x08000000)
        return ctx.Fail("native uniform bit reverse mode");
    ctx.Emit(MaxwellOp::ShrImmediatePt | ctx.UniformRegister(static_cast<u32>(ctx.dest)) | (u64{source} << 8) |
         (u64{1} << 39) | (u64{1} << 40));
    return Outcome::Lowered;
}

/// 0x300, 0xd00: FLO, including a uniform source.
inline Outcome LowerFindLeadingOne(Context& ctx) {
    if ((ctx.insn.words[2] & ~(0x600U | (ctx.opcode == 0xd00 ? 0x08000000U : 0U))) != 0x000e0000U)
        return ctx.Fail("native leading bit mode");
    const u32 source = ctx.Operand(1, false);
    ctx.Emit(ctx.Base(MaxwellOp::FloRegister) | (u64{source} << 20) |
        (u64{ctx.insn.Bits(63, 1)} << 40) | (u64{ctx.insn.Bits(74, 1)} << 41) |
        (u64{ctx.insn.Bits(73, 1)} << 48));
    return Outcome::Lowered;
}

/// 0x2bd: UFLO.U32, optionally returning the normalization shift.
inline Outcome LowerUniformFindLeadingOne(Context& ctx) {
    if (ctx.dest >= 63 || ctx.insn.words[1] >= 64 || (ctx.insn.words[2] & ~0x400U) != 0x080e0000 || ctx.native_predicate != 7)
        return ctx.Fail("native uniform leading bit mode");
    ctx.Emit(MaxwellOp::FloRegister | ctx.predicate | (ctx.UniformRegister(static_cast<u32>(ctx.dest))) | (u64{ctx.UniformRegister(ctx.insn.words[1])} << 20) | (u64{ctx.insn.Bits(74, 1)} << 41));
    return Outcome::Lowered;
}

/// 0x309, 0xd09: POPC, including a uniform source.
inline Outcome LowerPopulationCount(Context& ctx) {
    if (ctx.insn.words[2] != (ctx.opcode == 0xd09 ? 0x08000000U : 0U))
        return ctx.Fail("native population count mode");
    const u32 source = ctx.Operand(1, false);
    ctx.Emit(ctx.Base(MaxwellOp::PopcRegister) | (u64{source} << 20) | (u64{ctx.insn.Bits(63, 1)} << 40));
    return Outcome::Lowered;
}

/// 0x2bf: UPOPC URd, URb: POPC of the uniform's register (S15.63 item 2; Fritchii 4f5c531).
inline Outcome LowerUniformPopulationCount(Context& ctx) {
    const u32 target = ctx.UniformRegister(static_cast<u32>(ctx.dest));
    const u32 source = ctx.UniformRegister(ctx.insn.Bits(32, 8));
    if (ctx.dest == 63 || target == ~0U || source == ~0U || (ctx.insn.words[1] & ~0x800000ffU) ||
        ctx.insn.words[2] != 0x08000000 || ctx.native_predicate != 7)
        return ctx.Fail("native uniform population count mode");
    ctx.Emit(MaxwellOp::PopcRegister | ctx.predicate | target | (u64{source} << 20) | (u64{ctx.insn.Bits(63, 1)} << 40));
    return Outcome::Lowered;
}

/// 0x81a: SGXT[.U32], Eglantine 78743f3: BFE at bit zero, n low bits.
inline Outcome LowerSignExtend(Context& ctx) {
    if ((ctx.insn.words[2] & ~0x200U) || ctx.insn.words[1] > 32 || ctx.dest >= 255)
        return ctx.Fail("native sign extend mode");
    ctx.Emit(ctx.Base(MaxwellOp::BfeImmediate) | (u64{ctx.Reg(24)} << 8) |
         (u64{ctx.insn.words[1] << 8} << 20) | (u64{ctx.insn.Bits(73, 1)} << 48));
    return Outcome::Lowered;
}

/// 0x816: Captured PRMT half-word concatenation
inline Outcome LowerPermute(Context& ctx) {
    if (ctx.insn.words[1] == 0x7054 && !(ctx.insn.words[2] & ~0xffU)) {
        ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchA | (u64{ctx.Reg(24)} << 8) |
             (u64{0xff} << 20));
        ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchB | (u64{ctx.Reg(64)} << 8) |
             (u64{0xff00ffff} << 20));
        ctx.Emit(MaxwellOp::ShlImmediate | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{16} << 20));
        ctx.Emit(ctx.Base(MaxwellOp::LopRegister) | (u64{ScratchB} << 8) | (u64{ScratchA} << 20) |
             (u64{1} << 41) | (u64{7} << 48));
        return Outcome::Lowered;
    }
    if (ctx.insn.words[1] == 0x9910 && !(ctx.insn.words[2] & ~0xffU)) {
        ctx.Emit(MaxwellOp::ShlImmediate | ctx.predicate | ScratchA | (u64{ctx.Reg(24)} << 8) |
             (u64{16} << 20));
        ctx.Emit(ctx.Base(MaxwellOp::ShrImmediate) | (u64{ScratchA} << 8) | (u64{16} << 20) | (u64{1} << 48));
        return Outcome::Lowered;
    }
    if (ctx.insn.words[1] != 0x5410 && ctx.insn.words[1] != 0x5432 &&
        ctx.insn.words[1] != 0x7610 && ctx.insn.words[1] != 0x7632) {
        // A selector with bit 3 repeats the sign bit of its byte (Ocarina computes with cut: 0x8880, a sign extension
        // of byte 0); BFE.S32 of that one bit gives 0 or ~0, as Frizti/Fritchii fritchii-v5.8.4 4f5c531 does (case 0x816).
        if ((ctx.insn.words[1] & ~0xffffU) || (ctx.insn.words[2] & ~0xffU))
            return ctx.Fail("native byte permutation mode");
        const u32 a = ctx.Reg(24), b = ctx.Reg(64);
        for (u32 byte = 0; byte < 4; ++byte) {
            const u32 selector = (ctx.insn.words[1] >> (byte * 4)) & 0xf;
            if (selector & 8)
                ctx.Emit(MaxwellOp::BfeImmediate | ctx.predicate | ScratchA | (u64{selector & 4 ? b : a} << 8) |
                     (u64{((selector & 3) * 8 + 7) | (1U << 8)} << 20) | (u64{1} << 48));
            else
                ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ScratchA |
                     (u64{selector & 4 ? b : a} << 8) | (u64{(selector & 3) * 8} << 20));
            ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{0xff} << 20));
            if (byte == 0)
                ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | ScratchB | (u64{ScratchA} << 20) | (u64{15} << 39));
            else
                ctx.Emit(MaxwellOp::IScaddRegister | ctx.predicate | ScratchB | (u64{ScratchA} << 8) |
                     (u64{ScratchB} << 20) | (u64{byte * 8} << 39));
        }
        ctx.Emit(ctx.Base(MaxwellOp::MovRegister) | (u64{ScratchB} << 20) | (u64{15} << 39));
        return Outcome::Lowered;
    }
    if (ctx.insn.words[2] & ~0xffU) return ctx.Fail("native permutation mode");
    const u32 a = ctx.Reg(24), b = ctx.Reg(64);
    if (ctx.insn.words[1] != 0x5432 && ctx.insn.words[1] != 0x7632) {
        ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchA | (u64{a} << 8) | (u64{0xffff} << 20));
    } else {
        ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ScratchA | (u64{a} << 8) | (u64{16} << 20));
    }
    if (ctx.insn.words[1] == 0x7610 || ctx.insn.words[1] == 0x7632) {
        ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchB | (u64{b} << 8) | (u64{0xffff0000} << 20));
        ctx.Emit(ctx.Base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) | (u64{ScratchB} << 20));
    } else {
        ctx.Emit(ctx.Base(MaxwellOp::IScaddRegister) | (u64{b} << 8) | (u64{ScratchA} << 20) | (u64{16} << 39));
    }
    return Outcome::Lowered;
}

/// 0x896: UPRMT sign extension of the low half-word.
inline Outcome LowerUniformPermute(Context& ctx) {
    const u32 source = ctx.UniformRegister(ctx.insn.Bits(24, 8));
    if (ctx.dest >= 63 || source == ~0U || ctx.native_predicate != 7 ||
        (ctx.insn.words[1] & ~0xffffU) || ctx.insn.words[2] != 0x0800003f)
        return ctx.Fail("native uniform permutation mode");
    if (ctx.insn.words[1] != 0x9910) {
        // Any selector with URZ as the second source (Ocarina computes with cut: 0x8880, a sign extension of byte 0),
        // byte by byte as the vector PRMT: a byte of the source, a zero byte of URZ, or a byte's repeated sign bit.
        const u32 target = ctx.UniformRegister(static_cast<u32>(ctx.dest));
        for (u32 byte = 0; byte < 4; ++byte) {
            const u32 selector = (ctx.insn.words[1] >> (byte * 4)) & 0xf;
            const u32 from = selector & 4 ? 255U : source;
            if (selector & 8)
                ctx.Emit(MaxwellOp::BfeImmediate | ctx.predicate | ScratchA | (u64{from} << 8) |
                     (u64{((selector & 3) * 8 + 7) | (1U << 8)} << 20) | (u64{1} << 48));
            else
                ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ScratchA | (u64{from} << 8) |
                     (u64{(selector & 3) * 8} << 20));
            ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{0xff} << 20));
            if (byte == 0)
                ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | ScratchB | (u64{ScratchA} << 20) | (u64{15} << 39));
            else
                ctx.Emit(MaxwellOp::IScaddRegister | ctx.predicate | ScratchB | (u64{ScratchA} << 8) |
                     (u64{ScratchB} << 20) | (u64{byte * 8} << 39));
        }
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{ScratchB} << 20) | (u64{15} << 39));
        return Outcome::Lowered;
    }
    ctx.Emit(MaxwellOp::ShlImmediate | ctx.predicate | ScratchA | (u64{source} << 8) |
         (u64{16} << 20));
    ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ctx.UniformRegister(static_cast<u32>(ctx.dest)) | (u64{ScratchA} << 8) |
         (u64{16} << 20) | (u64{1} << 48));
    return Outcome::Lowered;
}

/// 0xc02, 0x202, 0x802, 0xa02: MOV uniform register MOV register MOV immediate MOV constant buffer
inline Outcome LowerMove(Context& ctx) {
    if (ctx.insn.Bits(72, 4) != 15 || (ctx.insn.Bits(76, 16) & ~(ctx.opcode == 0xc02 ? 0x8000U : 0U))) return ctx.Fail("native MOV modifiers");
    if (ctx.opcode == 0x802) {
        ctx.program.result.instructions.push_back(ctx.Base(MaxwellOp::Mov32Immediate) | (u64{15} << 12) |
            (u64{ctx.insn.words[1]} << 20));
    } else if (ctx.opcode == 0xc02) {
        if (ctx.insn.words[1] >= 64 || ctx.insn.words[2] != 0x08000f00) return ctx.Fail("native uniform move source");
        ctx.Emit(ctx.Base(MaxwellOp::MovRegister) | (u64{15} << 39) | (u64{ctx.UniformRegister(ctx.insn.words[1])} << 20));
    } else if (ctx.opcode == 0x202) {
        if (ctx.insn.Bits(40, 24)) return ctx.Fail("native MOV register modifiers");
        ctx.program.result.instructions.push_back(ctx.Base(MaxwellOp::MovRegister) | (u64{15} << 39) |
            (u64{ctx.Reg(32)} << 20));
    } else {
        if (!ctx.ValidCbuf() || ctx.insn.Bits(62, 2)) return ctx.Fail("native MOV constant buffer");
        ctx.program.result.instructions.push_back(ctx.Base(MaxwellOp::MovCbuf) | (u64{15} << 39) | ctx.Cbuf());
    }
    return Outcome::Lowered;
}

/// 0x882: UMOV immediate.
inline Outcome LowerUniformMoveImmediate(Context& ctx) {
    if (ctx.dest >= 63 || ctx.insn.words[2]) return ctx.Fail("native uniform immediate move mode");
    ctx.MovImm(ctx.UniformRegister(static_cast<u32>(ctx.dest)), ctx.insn.words[1]);
    return Outcome::Lowered;
}

/// 0xc82: UMOV UR, UR, including uniform execution predicates.
inline Outcome LowerUniformMove(Context& ctx) {
    if (ctx.dest >= 63 || ctx.insn.words[1] >= 64 || ctx.insn.words[2] != 0x08000000)
        return ctx.Fail("native uniform move mode");
    ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | (ctx.UniformRegister(static_cast<u32>(ctx.dest))) |
         (u64{ctx.UniformRegister(ctx.insn.words[1])} << 20) | (u64{15} << 39));
    return Outcome::Lowered;
}

// Declared forms (native-shader-gaps.md S16.12, S16.13). FLO and POPC read their source (Operand) and its inversion
// (63) but not bit 62, the abs of an ALU source, which an integer source has not: never set in the zip, refused. The
// uniform FLO 0xd00 carries the uniform-source flag (91) set in every one of the zip and its form let either value
// through: canonical (1), as POPC 0xd09 already required. MOV through a constant buffer does not read 32-37 (below
// the bank offset; never set in the zip).
inline constexpr std::array FindLeadingOneForms{FormBits{"FLO", {}, {}, RowBitsWithout(0x300, {{62, 1}})}};
inline constexpr std::array FindLeadingOneUniformForms{
    FormBits{"FLO (uniform)", {}, {}, RowBitsWithout(0xd00, {{62, 1}, {91, 1}}), {}, {{{91, 1, 1}}}}};
inline constexpr std::array PopulationCountForms{FormBits{"POPC", {}, {}, RowBitsWithout(0x309, {{62, 1}})}};
inline constexpr std::array PopulationCountUniformForms{
    FormBits{"POPC (uniform)", {}, {}, RowBitsWithout(0xd09, {{62, 1}})}};
inline constexpr std::array MoveConstantForms{FormBits{"MOV (constant)", {}, {}, RowBitsWithout(0xa02, {{32, 6}})}};

// Register operands (lowering/operands.h). MOV with an immediate writes Rd; MOV with a register source (00c97202
// 000000c0: R201 = R192) reads Rb at 32 (Fritchii fritchii-v5.8.4 4f5c531 lists both with 0x308).
inline constexpr RegisterOperand MoveImmediateRegisters[]{Dst(16)};
inline constexpr RegisterOperand MoveRegisterRegisters[]{Dst(16), Src(32)};
// SGXT has one scalar source, no third register.
inline constexpr RegisterOperand SignExtendRegisters[]{Dst(16), Src(24)};

// BREV, FLO and POPC write Rd and read their source at 32 in the register form (the uniform 0xd00 and 0xd09 read a
// uniform register there); PRMT reads Ra at 24 and Rc at 64; MOV with a uniform or constant source writes Rd only. The
// uniform UBREV, UFLO, UPOPC, UPRMT and UMOV name only uniform registers, which they map themselves.
inline constexpr RegisterOperand BitReverseRegisters[]{Dst(16), Src(32)};
inline constexpr RegisterOperand DestinationRegisters[]{Dst(16)};
inline constexpr RegisterOperand PermuteRegisters[]{Dst(16), Src(24), Src(64)};

inline constexpr std::array BitHandlers{
    HandlerEntry{.opcode = 0x301, .handler = &LowerBitReverse, .registers = Declare(BitReverseRegisters)},
    HandlerEntry{.opcode = 0x2be, .handler = &LowerUniformBitReverse, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x300, .handler = &LowerFindLeadingOne, .forms = FindLeadingOneForms, .registers = Declare(BitReverseRegisters)},
    HandlerEntry{.opcode = 0xd00, .handler = &LowerFindLeadingOne, .forms = FindLeadingOneUniformForms, .registers = Declare(DestinationRegisters)},
    HandlerEntry{.opcode = 0x2bd, .handler = &LowerUniformFindLeadingOne, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x309, .handler = &LowerPopulationCount, .forms = PopulationCountForms, .registers = Declare(BitReverseRegisters)},
    HandlerEntry{.opcode = 0xd09, .handler = &LowerPopulationCount, .forms = PopulationCountUniformForms, .registers = Declare(DestinationRegisters)},
    HandlerEntry{.opcode = 0x2bf, .handler = &LowerUniformPopulationCount, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x81a, .handler = &LowerSignExtend, .registers = Declare(SignExtendRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x816, .handler = &LowerPermute, .registers = Declare(PermuteRegisters)},
    HandlerEntry{.opcode = 0x896, .handler = &LowerUniformPermute, .registers = NoRegisters},
    HandlerEntry{.opcode = 0xc02, .handler = &LowerMove, .registers = Declare(DestinationRegisters)},
    HandlerEntry{.opcode = 0x202, .handler = &LowerMove, .registers = Declare(MoveRegisterRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x802, .handler = &LowerMove, .registers = Declare(MoveImmediateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa02, .handler = &LowerMove, .forms = MoveConstantForms, .registers = Declare(DestinationRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x882, .handler = &LowerUniformMoveImmediate, .registers = NoRegisters},
    HandlerEntry{.opcode = 0xc82, .handler = &LowerUniformMove, .registers = NoRegisters},
};

} // namespace Shader::Ampere::Lowering

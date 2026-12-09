// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The warp family of the native lowering (native-shader-gaps.md S16.2, S16.10, run C): VOTE (0x806) and VOTEU
// (0x886), R2UR (0x3c2), SHFL (0xf89, 0x989, 0x589), MATCH (0x3a1) and REDUX (0x3c4). One function per form of the
// switch of LowerToMaxwellPass, the body moved as it was; reached through lowering/dispatch.h. The warp-wide flow forms
// (WARPSYNC, BRA.DIV) stay with the control family.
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

/// 0x806: VOTE ballot in an ordinary register and independent predicate result.
inline Outcome LowerVote(Context& ctx) {
    if (ctx.insn.Bits(24, 8) || ctx.insn.words[1] || ctx.insn.Bits(72, 2) > 2 ||
        (ctx.insn.words[2] & ~(0x300U | 0xe0000U | 0x7800000U)))
        return ctx.Fail("native register vote mode");
    ctx.Emit(ctx.Base(MaxwellOp::Vote) | (u64{ctx.insn.Bits(87, 4)} << 39) |
         (u64{ctx.insn.Bits(81, 3)} << 45) | (u64{ctx.insn.Bits(72, 2)} << 48));
    return Outcome::Lowered;
}

/// 0x886: VOTEU ballot and independent uniform predicate output.
inline Outcome LowerUniformVote(Context& ctx) {
    const u32 output = ctx.insn.Bits(81, 3), target = ctx.insn.Bits(16, 8);
    if (target > 63 || ctx.insn.words[1] ||
        // Any UPn output: the temporary vector predicate is P(6 - n), saved and restored around it (UP4 in an Ocarina
        // compute with cut, 2026-11-15).
        ctx.insn.Bits(72, 2) > 2 || ctx.native_predicate != 7)
        return ctx.Fail("native uniform vote mode");
    const u32 temporary = output == 7 ? 7 : 6 - output;
    const u32 mask = 1U << temporary;
    if (output != 7) ctx.Emit(MaxwellOp::P2RImmediatePt | ScratchD | (u64{255} << 8) | (u64{mask} << 20));
    ctx.Emit(MaxwellOp::VotePt | ctx.UniformRegister(target) |
        (u64{ctx.insn.Bits(87, 4)} << 39) | (u64{temporary} << 45) | (u64{ctx.insn.Bits(72, 2)} << 48));
    if (output != 7) {
        ctx.Emit(MaxwellOp::P2RImmediatePt | UniformPredicates | (u64{UniformPredicates} << 8) | (u64{mask} << 20));
        ctx.Emit(MaxwellOp::R2PImmediatePt | (u64{ScratchD} << 8) | (u64{mask} << 20));
    }
    return Outcome::Lowered;
}

/// 0x3c2: R2UR: broadcast the first lane satisfying the execution predicate.
inline Outcome LowerRegisterToUniform(Context& ctx) {
    if (ctx.dest >= 63 || ctx.insn.words[1] || ctx.insn.words[2] != 0x000e0000)
        return ctx.Fail("native register-to-uniform mode");
    ctx.SavePredicate();
    ctx.Emit(MaxwellOp::VotePt | ScratchA | (u64{ctx.native_predicate} << 39) |
         (u64{6} << 45) | (u64{1} << 48));
    ctx.Emit(MaxwellOp::IAddRegisterPt | ScratchB | (u64{ScratchA} << 8) | (u64{255} << 20) | (u64{1} << 49));
    ctx.Emit(MaxwellOp::LopRegisterPt | ScratchA | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) | (u64{7} << 48));
    ctx.Emit(MaxwellOp::FloRegisterPt | ScratchA | (u64{ScratchA} << 20));
    ctx.Emit(MaxwellOp::ShflPt | ScratchB | (u64{ctx.Reg(24)} << 8) |
         (u64{ScratchA} << 20) | (u64{1} << 29) | (u64{31} << 34) | (u64{7} << 48));
    ctx.Emit(MaxwellOp::SelRegisterPt | (ctx.UniformRegister(static_cast<u32>(ctx.dest))) | (u64{ScratchB} << 8) |
         (u64{ctx.UniformRegister(static_cast<u32>(ctx.dest))} << 20) | (u64{6} << 39));
    ctx.RestorePredicate();
    return Outcome::Lowered;
}

/// 0xf89: SHFL.IDX/BFLY with immediate lane and segmentation mask.
inline Outcome LowerShuffleImmediate(Context& ctx) {
    const u32 lane = ctx.insn.Bits(53, 5), mask = ctx.insn.Bits(40, 13);
    const u32 mode = ctx.insn.Bits(58, 6);
    if ((ctx.insn.words[2] & ~0x000e0000U) || ctx.insn.Bits(32, 8) ||
        (mode != 0 && mode != 2 && mode != 3) || (mask & 0xe0))
        return ctx.Fail("native butterfly shuffle mode");
    ctx.Emit(ctx.Base(MaxwellOp::Shfl) | (u64{ctx.Reg(24)} << 8) |
         (u64{lane} << 20) | (u64{1} << 28) | (u64{1} << 29) |
         (u64{mode} << 30) | (u64{mask} << 34) | (u64{ctx.insn.Bits(81, 3)} << 48));
    return Outcome::Lowered;
}

/// 0x989: SHFL.UP, immediate lane distance and register segmentation mask.
inline Outcome LowerShuffleUp(Context& ctx) {
    if ((ctx.insn.words[2] & ~0x000e00ffU) || ctx.insn.Bits(32, 21) ||
        ctx.insn.Bits(58, 6) != 1)
        return ctx.Fail("native upward shuffle mode");
    ctx.Emit(ctx.Base(MaxwellOp::Shfl) | (u64{ctx.Reg(24)} << 8) |
         (u64{ctx.insn.Bits(53, 5)} << 20) | (u64{1} << 28) | (u64{1} << 30) |
         (u64{ctx.Reg(64)} << 39) | (u64{ctx.insn.Bits(81, 3)} << 48));
    return Outcome::Lowered;
}

/// 0x589: SHFL.IDX/.DOWN, register lane and immediate segmentation mask.
inline Outcome LowerShuffleRegisterLane(Context& ctx) {
    // [merge-shfl-down] Bits 58-59 select the mode with the same numbering as Maxwell (0 IDX, 2 DOWN).
    const u32 shuffle_mode = ctx.insn.Bits(58, 2);
    if ((ctx.insn.words[2] & ~0x000e0000U) || ctx.insn.Bits(53, 5) || ctx.insn.Bits(60, 4) ||
        (shuffle_mode != 0 && shuffle_mode != 2) || (ctx.insn.Bits(40, 13) & 0xe0))
        return ctx.Fail("native shuffle mode");
    ctx.Emit(MaxwellOp::Shfl | ctx.predicate | ctx.dest |
        (u64{ctx.Reg(24)} << 8) | (u64{ctx.Reg(32)} << 20) |
        (u64{1} << 29) | (u64{shuffle_mode} << 30) | (u64{ctx.insn.Bits(40, 13)} << 34) | (u64{ctx.insn.Bits(81, 3)} << 48));
    return Outcome::Lowered;
}

/// 0x3a1: MATCH.ALL.U32/U64 (all-equal predicate) and MATCH.ANY.U32/U64 (matching-lane bitmask).
inline Outcome LowerMatchAll(Context& ctx) {
    const u32 source = ctx.Reg(24), target = ctx.insn.Bits(81, 3);
    const bool wide = ctx.insn.Bits(73, 1);
    const bool any = ctx.insn.Bits(79, 1);
    if (any) {
        if (target != 7 || ctx.native_predicate == 15 || ctx.insn.words[1] ||
            (ctx.insn.words[2] & ~0xe8200U) ||
            (source != 255 && (source >= 254 || (wide && (source & 1)))))
            return ctx.Fail("native warp match mode");
        if (ctx.dest == 255) {
            ctx.Emit(MaxwellOp::Nop | ctx.predicate);
            return Outcome::Lowered;
        }
        if (source == 255) {
            ctx.Emit(MaxwellOp::Vote | ctx.predicate | ctx.dest |
                (u64{ctx.native_predicate} << 39) | (u64{7} << 45) | (u64{1} << 48));
            return Outcome::Lowered;
        }
        ctx.SavePredicate();
        // ScratchA = active participating lanes; ScratchD = accumulated match bitmask (distinct from ctx.dest).
        ctx.Emit(MaxwellOp::VotePt | ScratchA | (u64{ctx.native_predicate} << 39) | (u64{7} << 45) | (u64{1} << 48));
        ctx.Emit(MaxwellOp::Mov32ImmediatePtFullMask | ScratchD);
        for (u32 lane = 0; lane < 32; ++lane) {
            ctx.Emit(MaxwellOp::ShflPt | ScratchB | (u64{source} << 8) | (u64{lane} << 20) |
                (u64{1} << 28) | (u64{1} << 29) | (u64{31} << 34) | (u64{7} << 48));
            ctx.Emit(MaxwellOp::ISetpRegisterPt | 7 | (u64{6} << 3) | (u64{source} << 8) |
                (u64{ScratchB} << 20) | (u64{7} << 39) | (u64{2} << 49));
            if (wide) {
                ctx.Emit(MaxwellOp::ShflPt | ScratchC | (u64{source + 1} << 8) | (u64{lane} << 20) |
                    (u64{1} << 28) | (u64{1} << 29) | (u64{31} << 34) | (u64{7} << 48));
                ctx.Emit(MaxwellOp::ISetpRegisterPt | 7 | (u64{6} << 3) | (u64{source + 1} << 8) |
                    (u64{ScratchC} << 20) | (u64{6} << 39) | (u64{2} << 49));
            }
            // @P6 LOP32I.OR ScratchD, ScratchD, (1 << lane)
            ctx.Emit(MaxwellOp::Lop32Immediate | (u64{6} << 16) | ScratchD | (u64{ScratchD} << 8) |
                (u64{1U << lane} << 20) | (u64{1} << 53));
        }
        ctx.RestorePredicate();
        // Mask out inactive lanes and write Rd under the instruction's original predicate.
        ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ctx.dest | (u64{ScratchD} << 8) |
            (u64{ScratchA} << 20) | (u64{7} << 48));
        return Outcome::Lowered;
    }
    if (ctx.dest != 255 || source >= 254 || (wide && (source & 1)) || target >= 7 ||
        ctx.native_predicate != 7 || ctx.insn.words[1] || (ctx.insn.words[2] & ~0xe0200U))
        return ctx.Fail("native warp match mode");
    // P6 is the scratch predicate of the expansion, saved and restored around it. A P6 target (Kirby Air Riders) is
    // overwritten by the result anyway and nothing reads its old value, so it is not saved: the restore would undo
    // the result.
    const bool keep_p6 = target != 6;
    if (keep_p6) ctx.SavePredicate();
    ctx.Emit(MaxwellOp::VotePt | ScratchA | (u64{7} << 39) | (u64{7} << 45) | (u64{1} << 48));
    ctx.Emit(MaxwellOp::IAddRegisterPt | ScratchB | (u64{ScratchA} << 8) | (u64{255} << 20) | (u64{1} << 49));
    ctx.Emit(MaxwellOp::LopRegisterPt | ScratchA | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) | (u64{7} << 48));
    ctx.Emit(MaxwellOp::FloRegisterPt | ScratchA | (u64{ScratchA} << 20));
    for (u32 word = 0; word < (wide ? 2U : 1U); ++word)
        ctx.Emit(MaxwellOp::ShflPt | (ScratchB + word) | (u64{source + word} << 8) |
            (u64{ScratchA} << 20) | (u64{1} << 29) | (u64{31} << 34) | (u64{7} << 48));
    ctx.Emit(MaxwellOp::ISetpRegisterPt | 7 | (u64{6} << 3) | (u64{source} << 8) |
        (u64{ScratchB} << 20) | (u64{7} << 39) | (u64{2} << 49));
    if (wide) ctx.Emit(MaxwellOp::ISetpRegisterPt | 7 | (u64{6} << 3) | (u64{source + 1} << 8) |
        (u64{ScratchC} << 20) | (u64{6} << 39) | (u64{2} << 49));
    ctx.Emit(MaxwellOp::VotePt | 255 | (u64{6} << 39) | (u64{target} << 45));
    if (keep_p6) ctx.RestorePredicate();
    return Outcome::Lowered;
}

/// 0x3c4: REDUX.SUM/OR/MIN/MAX over the actual active lanes; bit 73 orders MIN/MAX as signed. A vector predicate guard
/// (PRAGMATA's @!P0 REDUX.MIN, S19.1; no reference lowers it) narrows the lanes to those it holds for: the ballot of the
/// guard is the lane mask, the reduction runs unguarded into a scratch register, and the uniform result replaces the
/// destination in every lane only when some lane took part (no lane, no write, as the guarded instruction).
inline Outcome LowerWarpReduce(Context& ctx) {
    const u32 source = ctx.Reg(24);
    const u32 mode = ctx.insn.words[2] & ~0x200U;
    const bool minimum = mode == 0x10000, maximum = mode == 0x14000;
    const bool signed_order = ctx.insn.Bits(73, 1) != 0;
    const bool guarded = ctx.native_predicate != 7;
    if (ctx.dest >= 63 || ctx.insn.words[1] || (mode != 0xc000 && mode != 0x4000 && !minimum && !maximum) ||
        (signed_order && !minimum && !maximum) || ctx.native_predicate == 15)
        return ctx.Fail("native warp sum mode");
    const u32 target = ctx.UniformRegister(static_cast<u32>(ctx.dest));
    const u32 accumulator = guarded ? ScratchE : target;
    ctx.Emit(MaxwellOp::VotePt | ScratchA | (u64{ctx.native_predicate} << 39) | (u64{7} << 45) | (u64{1} << 48));
    ctx.Emit(MaxwellOp::Mov32ImmediatePtFullMask | accumulator | (u64{minimum ? 0xffffffffU : 0U} << 20));
    // A signed order is the unsigned one over values with the sign bit flipped: flip each lane's value on the way
    // in (so the inactive lanes' neutral element below stays 0 / ~0) and the result on the way out.
    const auto flip = [&](u32 reg) {
        ctx.Emit(MaxwellOp::Lop32ImmediatePt | reg | (u64{reg} << 8) | (u64{0x80000000U} << 20) | (u64{2} << 53));
    };
    for (u32 lane = 0; lane < 32; ++lane) {
        ctx.Emit(MaxwellOp::ShflPt | ScratchB | (u64{source} << 8) | (u64{lane} << 20) |
            (u64{1} << 28) | (u64{1} << 29) | (u64{31} << 34) | (u64{7} << 48));
        if (signed_order) flip(ScratchB);
        ctx.Emit(MaxwellOp::ShrImmediatePt | ScratchC | (u64{ScratchA} << 8) | (u64{lane} << 20));
        ctx.Emit(MaxwellOp::Lop32ImmediatePt | ScratchC | (u64{ScratchC} << 8) | (u64{1} << 20));
        ctx.Emit(MaxwellOp::IAddRegisterPt | ScratchC | (u64{255} << 8) | (u64{ScratchC} << 20) | (u64{1} << 48));
        ctx.Emit(MaxwellOp::LopRegisterPt | ScratchB | (u64{ScratchB} << 8) | (u64{ScratchC} << 20) |
             (minimum ? (u64{1} << 40) | (u64{1} << 41) : 0) | (u64{7} << 48));
        if (mode == 0x4000) {
            ctx.Emit(MaxwellOp::LopRegisterPt | accumulator | (u64{accumulator} << 8) |
                 (u64{ScratchB} << 20) | (u64{1} << 41) | (u64{7} << 48));
        } else if (minimum || maximum) {
            ctx.Emit(MaxwellOp::IMnmxRegisterPt | accumulator | (u64{accumulator} << 8) |
                 (u64{ScratchB} << 20) | (u64{7} << 39) | (u64{maximum} << 42));
        } else {
            ctx.Emit(MaxwellOp::IAddRegisterPt | accumulator | (u64{accumulator} << 8) | (u64{ScratchB} << 20));
        }
    }
    if (signed_order) flip(accumulator);
    // ICMP.NE: the destination takes the result when the ballot is not zero, else keeps its value.
    if (guarded)
        ctx.Emit(MaxwellOp::IcmpRegisterPt | target | (u64{accumulator} << 8) | (u64{target} << 20) |
                 (u64{ScratchA} << 39) | (u64{5} << 49));
    return Outcome::Lowered;
}

/// MATCH.ALL.U64 (bit 73) compares a register pair.
inline u32 MatchSourceCount(const Instruction& insn) {
    return insn.Bits(73, 1) ? 2 : 1;
}

// VOTE writes Rd (24-31 must be 0, a form check); R2UR and REDUX read Ra (their destination is uniform); the shuffles
// write Rd and read Ra, SHFL.UP its segmentation mask Rc at 64, and SHFL.IDX/.DOWN (0x589) its lane Rb at 32: not a
// register-form opcode, so that field is inspected by the shadow decision only through this declaration (a reserved lane
// register is refused: the form is not proven on borrowed registers). MATCH reads Ra, a pair for .U64.
inline constexpr RegisterOperand VoteRegisters[]{Dst(16)};
inline constexpr RegisterOperand SourceARegisters[]{Src(24)};
inline constexpr RegisterOperand ShuffleImmediateRegisters[]{Dst(16), Src(24)};
inline constexpr RegisterOperand ShuffleUpRegisters[]{Dst(16), Src(24), Src(64)};
inline constexpr RegisterOperand ShuffleRegisterLaneRegisters[]{Dst(16), Src(24), Src(32)};
inline constexpr RegisterOperand MatchRegisters[]{Dst(16), Src(24, &MatchSourceCount)};

inline constexpr std::array WarpHandlers{
    HandlerEntry{.opcode = 0x806, .handler = &LowerVote, .registers = Declare(VoteRegisters)},
    HandlerEntry{.opcode = 0x886, .handler = &LowerUniformVote, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x3c2, .handler = &LowerRegisterToUniform, .registers = Declare(SourceARegisters)},
    HandlerEntry{.opcode = 0xf89, .handler = &LowerShuffleImmediate, .registers = Declare(ShuffleImmediateRegisters)},
    HandlerEntry{.opcode = 0x989, .handler = &LowerShuffleUp, .registers = Declare(ShuffleUpRegisters)},
    HandlerEntry{.opcode = 0x589, .handler = &LowerShuffleRegisterLane, .registers = Declare(ShuffleRegisterLaneRegisters)},
    HandlerEntry{.opcode = 0x3a1, .handler = &LowerMatchAll, .registers = Declare(MatchRegisters)},
    HandlerEntry{.opcode = 0x3c4, .handler = &LowerWarpReduce, .registers = Declare(SourceARegisters)},
};

} // namespace Shader::Ampere::Lowering

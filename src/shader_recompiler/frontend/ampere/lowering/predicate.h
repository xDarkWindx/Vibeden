// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The compare and predicate family of the native lowering (native-shader-gaps.md S16.2, S16.10, run C): ISETP and
// FSETP (0x20c, 0x80c, 0xa0c, 0xc0c; 0x20b, 0x80b, 0xa0b, 0xc0b; one case in the switch, so one function), PLOP3 with
// its observed LUT constants (0x81c) and the uniform UPLOP3 AND (0x89c), P2R (0x803), R2P (0x804) and UP2UR (0x883).
// One function per form of the switch of LowerToMaxwellPass, the body moved as it was; reached through
// lowering/dispatch.h. The uniform predicates UPn live in UniformPredicates (R239) as P(6-n) (lowering/registers.h);
// the uniform compare and select forms that swap that bank themselves are in lowering/uniform.h.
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

/// 0x20b, 0x80b, 0xa0b, 0xc0b, 0x20c, 0x80c, 0xa0c, 0xc0c: FSETP ISETP
inline Outcome LowerSetPredicate(Context& ctx) {
    const bool floating = (ctx.opcode & 0x1ff) == 0xb;
    if (!floating && ctx.insn.Bits(72, 1) &&
        (ctx.insn.Bits(74, 2) || ctx.insn.Bits(84, 3) != 7 || ctx.insn.Bits(87, 4) != 7)) {
        // S9 family 1 (from Fritchii c9ebb5c3, adapted): ISETP.EX with a second destination, a combine
        // operation or an accumulate predicate (Ocarina: ISETP.NE.U32.EX P0, PT, Ra, Rb, P0, P1). The
        // extended compare goes to a temporary predicate, saved and restored around the sequence, and a
        // PSETP then folds it into Pd/Pd2 as ISETP does: Pd = ext <op> Pc, Pd2 = !ext <op> Pc.
        const u32 compare = ctx.insn.Bits(76, 3), destination = ctx.insn.Bits(81, 3), destination_b = ctx.insn.Bits(84, 3);
        const u32 low = ctx.insn.Bits(68, 4), accumulate = ctx.insn.Bits(87, 4), combine = ctx.insn.Bits(74, 2);
        if (compare == 0 || compare == 7 || combine == 3)
            return ctx.Fail("native extended integer comparison mode");
        const u32 a = ctx.Operand(0, false), b = ctx.Operand(1, false);
        u32 temporary = 0;
        while (temporary == destination || temporary == destination_b || temporary == (low & 7) ||
               temporary == (accumulate & 7) || temporary == ctx.insn.Bits(12, 3))
            ++temporary;
        const u32 mask = 1U << temporary;
        ctx.Emit(MaxwellOp::P2RImmediatePt | ScratchD | (u64{255} << 8) | (u64{mask} << 20));
        const auto isetp = [&](u32 op, u32 input, u32 operation) {
            return MaxwellOp::ISetpRegister | ctx.predicate | 7 | (u64{temporary} << 3) | (u64{a} << 8) |
                   (u64{b} << 20) | (u64{input & 7} << 39) | (u64{input >> 3} << 42) |
                   (u64{operation} << 45) | (u64{ctx.insn.Bits(73, 1)} << 48) | (u64{op} << 49);
        };
        constexpr u32 And = 0, Or = 1, Lt = 1, Eq = 2, Gt = 4, Ne = 5;
        if (compare == Eq) {
            ctx.Emit(isetp(Eq, low, And));
        } else if (compare == Ne) {
            ctx.Emit(isetp(Ne, low, Or));
        } else {
            ctx.Emit(isetp(Eq, low, And));
            ctx.Emit(isetp(compare <= 3 ? Lt : Gt, temporary, Or));
        }
        ctx.Emit(MaxwellOp::PSetp | ctx.predicate | destination_b | (u64{destination} << 3) |
             (u64{temporary} << 12) | (u64{7} << 29) | (u64{accumulate & 7} << 39) |
             (u64{accumulate >> 3} << 42) | (u64{combine} << 45));
        ctx.Emit(MaxwellOp::R2PImmediatePt | (u64{ScratchD} << 8) | (u64{mask} << 20));
        return Outcome::Lowered;
    }
    if (!floating && ctx.insn.Bits(72, 1)) {
        const u32 comparison = ctx.insn.Bits(76, 3);
        if (ctx.insn.Bits(74, 2) || ctx.insn.Bits(84, 3) != 7 || ctx.insn.Bits(87, 4) != 7)
            return ctx.Fail("native extended integer comparison");
        const u32 low_comparison = ctx.insn.Bits(68, 4);
        if (comparison == 1 || comparison == 3 || comparison == 4 || comparison == 6) {
            // Only the register form (checked just below) has Rb at 32.
            const u32 a = ctx.Reg(24), b = ctx.opcode == 0x20c ? ctx.Reg(32) : 255U;
            if (ctx.opcode != 0x20c || ctx.insn.Bits(73, 1) || ctx.insn.Bits(64, 4) ||
                ctx.insn.Bits(80, 1) || (ctx.insn.words[1] & ~0xffU) ||
                (a >= 250 && a != 255) || (b >= 250 && b != 255))
                return ctx.Fail("native extended ordered comparison mode");
            const auto set_mask = [&](u32 target, u32 operation, u32 lhs, u32 rhs) {
                ctx.Emit(MaxwellOp::ISetRegister | ctx.predicate | target | (u64{lhs} << 8) |
                     (u64{rhs} << 20) | (u64{7} << 39) | (u64{operation} << 49));
            };
            if ((low_comparison & 7) == 7) ctx.MovImm(ScratchC, (low_comparison & 8) ? 0U : ~0U);
            else {
                ctx.Emit(MaxwellOp::P2RImmediate | ctx.predicate | ScratchC | (u64{255} << 8) |
                     (u64{1} << (20 + (low_comparison & 7))));
                set_mask(ScratchC, (low_comparison & 8) ? 2U : 5U, ScratchC, 255);
            }
            set_mask(ScratchA, comparison == 1 || comparison == 3 ? 1U : 4U, a, b);
            set_mask(ScratchB, 2, a, b);
            ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ScratchB | (u64{ScratchB} << 8) |
                 (u64{ScratchC} << 20) | (u64{7} << 48));
            ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
                 (u64{ScratchB} << 20) | (u64{1} << 41) | (u64{7} << 48));
            ctx.Emit(MaxwellOp::ISetpRegister | ctx.predicate | 7 | (u64{ctx.insn.Bits(81, 3)} << 3) |
                 (u64{ScratchA} << 8) | (u64{255} << 20) | (u64{7} << 39) | (u64{5} << 49));
            return Outcome::Lowered;
        }
        if (comparison != 2 && comparison != 5)
            return ctx.Fail("native extended integer comparison");
        ctx.insn.words[2] = (ctx.insn.words[2] & ~(0x100U | 0xc00U | 0x07800000U)) |
            (low_comparison << 23) | (comparison == 5 ? 0x400U : 0U);
    }
    const u32 a = ctx.Operand(0, floating), b = ctx.Operand(1, floating);
    const u32 combine = ctx.insn.Bits(74, 2);
    if (combine > 2) return ctx.Fail("native predicate combination");
    u64 out = (floating ? MaxwellOp::FSetpRegister : MaxwellOp::ISetpRegister) | ctx.predicate |
        ctx.insn.Bits(84, 3) | (u64{ctx.insn.Bits(81, 3)} << 3) | (u64{a} << 8) | (u64{b} << 20) |
        (u64{ctx.insn.Bits(87, 3)} << 39) | (u64{ctx.insn.Bits(90, 1)} << 42) | (u64{combine} << 45);
    if (floating) out |= (u64{ctx.insn.Bits(80, 1)} << 47) | (u64{ctx.insn.Bits(76, 4)} << 48);
    else out |= (u64{ctx.insn.Bits(73, 1)} << 48) | (u64{ctx.insn.Bits(76, 3)} << 49);
    ctx.Emit(out);
    return Outcome::Lowered;
}

/// The PSETP form (x1 op1 x2) op2 x3 whose truth table over A, B and C is `lut` (row = A << 2 | B << 1 | C), as a
/// candidate number: slot k's choice is (candidate >> 3k) & 7 for k < 3 (0..5 = A, !A, B, !B, C, !C; 6 = constant
/// false; 7 = constant true) and the operations are candidate / 512 (op1 = % 3, op2 = / 3; 0 AND, 1 OR, 2 XOR). Of the
/// forms, the first with the lowest cost, an operand's cost counted once when a slot reads it; ~0U when none.
inline u32 FindPsetpForm(u32 lut, std::array<u32, 3> operand_cost) {
    const auto slot_value = [](u32 choice, u32 row) -> u32 {
        if (choice >= 6) return choice == 7 ? 1U : 0U;
        return ((row >> (2 - choice / 2)) & 1) ^ (choice & 1);
    };
    const auto combine_bits = [](u32 op, u32 x, u32 y) -> u32 {
        return op == 0 ? (x & y) : op == 1 ? (x | y) : (x ^ y);
    };
    u32 best = ~0U, best_cost = ~0U;
    for (u32 candidate = 0; candidate < 8 * 8 * 8 * 9; ++candidate) {
        const u32 s1 = candidate % 8, s2 = (candidate / 8) % 8, s3 = (candidate / 64) % 8, ops = candidate / 512;
        const u32 op1 = ops % 3, op2 = ops / 3;
        bool match = true;
        for (u32 row = 0; row < 8 && match; ++row) {
            const u32 value = combine_bits(op2, combine_bits(op1, slot_value(s1, row), slot_value(s2, row)),
                                           slot_value(s3, row));
            match = value == ((lut >> row) & 1);
        }
        if (!match) continue;
        u32 used = 0;
        for (u32 choice : {s1, s2, s3}) if (choice < 6) used |= 1U << (choice / 2);
        u32 cost = 0;
        for (u32 k = 0; k < 3; ++k) if ((used >> k) & 1) cost += operand_cost[k];
        if (cost < best_cost) { best = candidate; best_cost = cost; }
    }
    return best;
}

/// 0x81c: Observed predicate LUT constants, UP0-to-predicate copy, and two destinations.
inline Outcome LowerPredicateLogic(Context& ctx) {
    const u32 target = ctx.insn.Bits(81, 3);
    const u32 lut = ctx.insn.Bits(64, 3) | (ctx.insn.Bits(72, 5) << 3);
    // Two destinations (StarFox, S19): Pu = lut(A, B, C) and Pv = lut2(A, B, C), the second table at bits 16-23. Both
    // read the inputs before either is written: each input becomes 0 or ~0 (SEL), LOP3 computes the two tables, each
    // is masked to its predicate's bit and R2P writes both at once. Ported from zortos293/lichii e30c43d
    // (predicate_lut with a second target); the scratch here is R250..R252 and R254, not R248/R249, which are in the
    // reserve only for some programs. A uniform third source (bit 67) stays refused.
    if (const u32 second_target = ctx.insn.Bits(84, 3); second_target != 7) {
        if (target == second_target || ctx.insn.Bits(24, 8) || ctx.insn.words[1] || ctx.insn.Bits(91, 5) ||
            ctx.insn.Bits(67, 1))
            return ctx.Fail("native dual predicate LUT mode");
        const u32 inputs[3]{ctx.insn.Bits(87, 4), ctx.insn.Bits(77, 4), ctx.insn.Bits(68, 4)};
        for (u32 i = 0; i < 3; ++i)
            ctx.Emit(MaxwellOp::SelImmediate | ctx.predicate | (ScratchA + i) | (u64{255} << 8) | (u64{0x7ffff} << 20) |
                     (u64{1} << 56) | (u64{inputs[i] ^ 8U} << 39));
        const auto table = [&](u32 to, u32 bits) {
            ctx.Emit(MaxwellOp::Lop3Register | ctx.predicate | to | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) |
                     (u64{bits} << 28) | (u64{ScratchC} << 39) | (u64{7} << 48));
        };
        const u32 first_mask = target == 7 ? 0U : 1U << target, second_mask = 1U << second_target;
        table(ScratchE, ctx.insn.Bits(16, 8));
        table(ScratchA, lut);
        ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{first_mask} << 20));
        ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchE | (u64{ScratchE} << 8) | (u64{second_mask} << 20));
        ctx.Emit(MaxwellOp::LopRegister | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{ScratchE} << 20) |
                 (u64{1} << 41) | (u64{7} << 48));
        ctx.Emit(MaxwellOp::R2PImmediate | ctx.predicate | (u64{ScratchA} << 8) | (u64{first_mask | second_mask} << 20));
        return Outcome::Lowered;
    }
    if ((ctx.native_predicate != 7 && ctx.insn.Bits(67, 1)) || target == 7 || ctx.insn.Bits(84, 3) != 7 ||
        ctx.insn.Bits(16, 8) || ctx.insn.words[1])
        return ctx.Fail("native predicate LUT mode");
    if (!ctx.insn.Bits(67, 1) && (lut == 0xfe || lut == 0xa8 || lut == 0xef)) {
        ctx.Emit(MaxwellOp::PSetp | ctx.predicate | (u64{target} << 3) | 7 |
             (u64{ctx.insn.Bits(87, 4) ^ (lut == 0xef ? 8U : 0U)} << 12) | (u64{1} << 24) |
             (u64{ctx.insn.Bits(77, 4)} << 29) | (u64{ctx.insn.Bits(68, 4)} << 39) |
             (u64{lut != 0xa8} << 45));
        return Outcome::Lowered;
    }
    if (!ctx.insn.Bits(67, 1) && (lut == 0x80 || lut == 8 || lut == 0x20 || lut == 2)) {
        ctx.Emit(MaxwellOp::PSetp | ctx.predicate | (u64{target} << 3) | 7 |
             (u64{ctx.insn.Bits(87, 4) ^ ((lut == 8 || lut == 2) ? 8U : 0U)} << 12) |
             (u64{ctx.insn.Bits(77, 4) ^ ((lut == 0x20 || lut == 2) ? 8U : 0U)} << 29) |
             (u64{ctx.insn.Bits(68, 4)} << 39));
        return Outcome::Lowered;
    }
    if (ctx.insn.Bits(67, 1) && ctx.insn.Bits(68, 4) < 7 && ctx.insn.Bits(77, 4) == 7 &&
        (lut == 0x80 || lut == 0x40) && ctx.native_predicate == 7 && target < 6 &&
        ctx.insn.Bits(87, 3) != 6) {
        ctx.SavePredicate();
        ctx.Emit(MaxwellOp::ShrImmediatePt | ScratchA | (u64{UniformPredicates} << 8) |
             (u64{6 - ctx.insn.Bits(68, 4)} << 20));
        ctx.Emit(MaxwellOp::ShlImmediatePt | ScratchA | (u64{ScratchA} << 8) | (u64{6} << 20));
        ctx.Emit(MaxwellOp::R2PImmediatePt | (u64{ScratchA} << 8) | (u64{0x40} << 20));
        ctx.Emit(MaxwellOp::PSetpPt | (u64{target} << 3) | 7 |
             (u64{ctx.insn.Bits(87, 4)} << 12) | (u64{7} << 29) |
             (u64{lut == 0x40 ? 14U : 6U} << 39));
        ctx.RestorePredicate();
        return Outcome::Lowered;
    }
    const bool bounded_plop3 = ctx.insn.Bits(77, 4) == 7 && ctx.insn.Bits(87, 4) == 7 &&
        ((ctx.insn.Bits(67, 1) && ctx.insn.Bits(68, 4) < 7 && (lut == 0x80 || lut == 0x40)) ||
         (!ctx.insn.Bits(67, 1) && ctx.insn.Bits(68, 4) == 7 && (lut == 0x80 || lut == 8)));
    if (!bounded_plop3) { // [merge-plop3-generic]
        // Any other three-input truth table over P0-P6/UP0-UP6: search PSETP's (x1 op1 x2) op2 x3.
        // Operand k is A (bits 87..90), B (77..80) or C (68..71); the uniform form reads UPs from
        // all three, PLOP3 reads a UP only from C (selected by bit 67).
        const u32 fields[3] = {ctx.insn.Bits(87, 4), ctx.insn.Bits(77, 4), ctx.insn.Bits(68, 4)};
        u32 reg[3], neg[3];
        bool is_uniform[3];
        for (u32 k = 0; k < 3; ++k) {
            is_uniform[k] = k == 2 && ctx.insn.Bits(67, 1) && (fields[k] & 7) != 7;
            neg[k] = fields[k] >> 3;
            reg[k] = is_uniform[k] ? 6 - (fields[k] & 7) : (fields[k] & 7);
        }
        const u32 best = FindPsetpForm(lut, {is_uniform[0] ? 4U : 1U, is_uniform[1] ? 4U : 1U, is_uniform[2] ? 4U : 1U});
        if (best == ~0U) return ctx.Fail("native predicate LUT truth table");
        const u32 chosen[3] = {best % 8, (best / 8) % 8, (best / 64) % 8};
        const u32 chosen_ops = best / 512;
        u64 slot_bits[3];
        u32 load_mask = 0, regular_mask = 0;
        for (u32 slot = 0; slot < 3; ++slot) {
            const u32 choice = chosen[slot];
            u32 register_index, negate;
            if (choice >= 6) {
                register_index = 7; negate = choice == 6 ? 1 : 0;
            } else {
                const u32 k = choice / 2;
                register_index = reg[k]; negate = neg[k] ^ (choice & 1);
                if (is_uniform[k]) load_mask |= 1U << register_index;
                else if (register_index != 7) regular_mask |= 1U << register_index;
            }
            slot_bits[slot] = register_index | (u64{negate} << 3);
        }
        // A loaded uniform predicate must not overwrite a real predicate that is still read.
        if (load_mask & regular_mask) return ctx.Fail("native predicate LUT truth table");
        const u32 dest_position = target;
        const u32 dest_mask = 1U << dest_position;
        // The PLOP3 destination is a live output, so it is not restored.
        const u32 save_mask = load_mask & ~dest_mask;
        if (save_mask) ctx.Emit(MaxwellOp::P2RImmediatePt | ScratchD | (u64{255} << 8) | (u64{save_mask} << 20));
        if (load_mask) ctx.Emit(MaxwellOp::R2PImmediatePt | (u64{UniformPredicates} << 8) | (u64{load_mask} << 20));
        ctx.Emit(MaxwellOp::PSetp | ctx.predicate |
             (u64{dest_position} << 3) | 7 | (slot_bits[0] << 12) | (u64{chosen_ops % 3} << 24) |
             (slot_bits[1] << 29) | (slot_bits[2] << 39) | (u64{chosen_ops / 3} << 45));
        if (save_mask) ctx.Emit(MaxwellOp::R2PImmediatePt | (u64{ScratchD} << 8) | (u64{save_mask} << 20));
        return Outcome::Lowered;
    }
    if (ctx.insn.Bits(67, 1) && ctx.insn.Bits(68, 4) < 7 && (lut == 0x80 || lut == 0x40)) {
        ctx.Emit(MaxwellOp::ShrImmediatePt | ScratchA | (u64{UniformPredicates} << 8) | (u64{6 - ctx.insn.Bits(68, 4)} << 20));
        if (lut == 0x40) ctx.Emit(MaxwellOp::LopImmediatePt | ScratchA | (u64{ScratchA} << 8) | (u64{1} << 20) |
             (u64{2} << 41) | (u64{7} << 48));
        ctx.Emit(MaxwellOp::ShlImmediatePt | ScratchA | (u64{ScratchA} << 8) | (u64{target} << 20));
    } else if (!ctx.insn.Bits(67, 1) && ctx.insn.Bits(68, 4) == 7 && (lut == 0x80 || lut == 8)) {
        ctx.Emit(MaxwellOp::Mov32ImmediatePtFullMask | ScratchA | ((lut == 0x80 ? u64{1} << target : 0ULL) << 20));
    } else return ctx.Fail("native predicate LUT truth table");
    ctx.Emit(MaxwellOp::R2PImmediatePt | (u64{ScratchA} << 8) | (u64{1} << (target + 20)));
    return Outcome::Lowered;
}

/// 0x89c: Uniform predicate AND with an optionally inverted third source.
inline Outcome LowerUniformPredicateAnd(Context& ctx) {
    const u32 target = ctx.insn.Bits(81, 3);
    const u32 lut = ctx.insn.Bits(64, 3) | (ctx.insn.Bits(72, 5) << 3);
    // Any other truth table (an Ocarina compute with cut: 0xea) takes the PSETP form the PLOP3 search finds, every
    // operand a uniform predicate loaded in P0-P6 (Frizti/Fritchii fritchii-v5.8.4 4f5c531 takes any table too).
    const u32 form = lut == 0x80 || lut == 0x40 ? ~0U : FindPsetpForm(lut, {1, 1, 1});
    if (target == 7 || ctx.insn.Bits(84, 3) != 7 ||
        ctx.insn.Bits(16, 8) || ctx.insn.words[1] || (lut != 0x80 && lut != 0x40 && form == ~0U))
        return ctx.Fail("native uniform predicate LUT mode");
    const auto mapped = [](u32 source) { return ((source & 7) == 7 ? 7 : 6 - (source & 7)) | (source & 8); };
    // A UPn guard (Ocarina computes with cut: @!UP0, @!UP1) is a uniform predicate too: once the uniform predicates are
    // in P0-P6 it is P(6 - n), and it guards the PSETP; the merge back then rewrites the old value where it is false.
    // As Frizti/Fritchii fritchii-v5.8.4 4f5c531 loads the guard (case 0x89c).
    const u64 guard = u64{mapped(ctx.native_predicate)} << 16;
    ctx.Emit(MaxwellOp::P2RImmediatePt | ScratchD | (u64{255} << 8) | (u64{0x7f} << 20));
    ctx.Emit(MaxwellOp::R2PImmediatePt | (u64{UniformPredicates} << 8) | (u64{0x7f} << 20));
    if (form != ~0U) {
        const u32 fields[3] = {ctx.insn.Bits(87, 4), ctx.insn.Bits(77, 4), ctx.insn.Bits(68, 4)};
        const auto slot = [&](u32 choice) -> u64 {
            return choice >= 6 ? (choice == 7 ? 7U : 15U) : mapped(fields[choice / 2]) ^ ((choice & 1) << 3);
        };
        ctx.Emit((MaxwellOp::PSetpPt & ~MaxwellOp::GuardPt) | guard | (u64{6 - target} << 3) | 7 |
             (slot(form % 8) << 12) | (u64{(form / 512) % 3} << 24) | (slot((form / 8) % 8) << 29) |
             (slot((form / 64) % 8) << 39) | (u64{(form / 512) / 3} << 45));
    } else
    ctx.Emit((MaxwellOp::PSetpPt & ~MaxwellOp::GuardPt) | guard | (u64{6 - target} << 3) | 7 |
         (u64{mapped(ctx.insn.Bits(87, 4))} << 12) | (u64{mapped(ctx.insn.Bits(77, 4))} << 29) |
         (u64{mapped(ctx.insn.Bits(68, 4)) ^ (lut == 0x40 ? 8U : 0U)} << 39));
    ctx.Emit(MaxwellOp::P2RImmediatePt | UniformPredicates | (u64{UniformPredicates} << 8) | (u64{1} << (26 - target)));
    ctx.Emit(MaxwellOp::R2PImmediatePt | (u64{ScratchD} << 8) | (u64{0x7f} << 20));
    return Outcome::Lowered;
}

/// 0x803: P2R PR, register merge source, immediate mask
inline Outcome LowerPredicatesToRegister(Context& ctx) {
    if (ctx.insn.words[1] > 0x7f || ctx.insn.words[2])
        return ctx.Fail("native predicate-to-register mode");
    ctx.Emit(ctx.Base(MaxwellOp::P2RImmediate) | (u64{ctx.Reg(24)} << 8) |
         (u64{ctx.insn.words[1]} << 20));
    return Outcome::Lowered;
}

/// 0x804: R2P PR, register, immediate mask
inline Outcome LowerRegisterToPredicates(Context& ctx) {
    if (ctx.insn.Bits(16, 8) || ctx.insn.words[1] > 0x7f || (ctx.insn.words[2] & ~0x3000U))
        return ctx.Fail("native register-to-predicate mode");
    ctx.Emit(MaxwellOp::R2PImmediate | ctx.predicate | (u64{ctx.Reg(24)} << 8) |
         (u64{ctx.insn.words[1]} << 20) | (u64{ctx.insn.Bits(76, 2)} << 41));
    return Outcome::Lowered;
}

/// 0x883: UP2UR with a zero merge source: bit k of the result is UPk, for the k of the mask (32-38). UP0 alone keeps
/// its two-instruction form; any other mask (Ocarina's task program 6bf44a32799776dc: 0x40, UP6) extracts each UPk
/// (bit 6 - k of R239) with BFE and inserts it at bit k with BFI, ported from Frizti/Fritchii fritchii-v5.8.4 4f5c531
/// (lower_to_maxwell.h, case 0x883).
inline Outcome LowerUniformPredicateToRegister(Context& ctx) {
    const u32 mask = ctx.insn.words[1];
    if (ctx.dest >= 63 || ctx.insn.Bits(24, 8) != 63 ||
        ctx.native_predicate != 7 || mask == 0 || mask > 0x7f || ctx.insn.words[2] != 0x08000000)
        return ctx.Fail("native uniform predicate-to-register mode");
    if (mask != 1) {
        const u32 target = ctx.UniformRegister(static_cast<u32>(ctx.dest));
        ctx.MovImm(target, 0);
        for (u32 k = 0; k < 7; ++k) {
            if (!((mask >> k) & 1)) continue;
            ctx.Emit(MaxwellOp::BfeImmediate | MaxwellOp::GuardPt | ScratchA | (u64{UniformPredicates} << 8) |
                 (u64{(6 - k) | (1U << 8)} << 20));
            ctx.Emit(MaxwellOp::BfiImmediate | MaxwellOp::GuardPt | target | (u64{ScratchA} << 8) | (u64{k | (1U << 8)} << 20) |
                 (u64{target} << 39));
        }
        return Outcome::Lowered;
    }
    ctx.Emit(MaxwellOp::ShrImmediatePt | ctx.UniformRegister(static_cast<u32>(ctx.dest)) | (u64{UniformPredicates} << 8) | (u64{6} << 20));
    ctx.Emit(MaxwellOp::Lop32ImmediatePt | ctx.UniformRegister(static_cast<u32>(ctx.dest)) | (ctx.UniformRegister(static_cast<u32>(ctx.dest)) << 8) | (u64{1} << 20));
    return Outcome::Lowered;
}

// Declared forms (native-shader-gaps.md S16.12, S16.13): what LowerSetPredicate reads of an ISETP, per operand form.
// The bit probe of run D found these ISETP bits named by the row and never read: 62-63 (the second source's abs/neg in
// the register and constant forms, which an integer compare has not; never set in the zip, so refused), 32-37 of the
// constant form (below the bank offset; never set) and, outside .EX (bit 72 clear), 68-71: the low-part predicate of
// .EX, which every plain ISETP of the zip carries as PT (68-70 set, 71 clear) and the direct frontend requires as PT,
// so it is a canonical field there. The uniform form carries the uniform-source flag (91) set, canonical too.
constexpr std::array<FormBits, 2> IntegerSetPredicateForms(std::array<u32, 4> decoded, bool uniform) {
    const CanonicalField uniform_source = uniform ? CanonicalField{91, 1, 1} : CanonicalField{};
    return {{
        {"ISETP", BitMask({{72, 1}}), {}, Without(decoded, {{68, 4}}), {}, {{{68, 4, 7}, uniform_source}}},
        {"ISETP.EX", BitMask({{72, 1}}), BitMask({{72, 1}}), decoded, {}, {{uniform_source, {}}}},
    }};
}
inline constexpr auto IntegerSetPredicateRegisterForms = IntegerSetPredicateForms(RowBitsWithout(0x20c, {{62, 2}}), false);
inline constexpr auto IntegerSetPredicateImmediateForms = IntegerSetPredicateForms(RowBitsWithout(0x80c, {}), false);
inline constexpr auto IntegerSetPredicateConstantForms = [] {
    const auto base = RowBitsWithout(0xa0c, {{62, 2}});
    const auto ex = BitMask({{72, 1}});
    const auto bindless = BitMask({{91, 1}});
    const auto match = With(ex, bindless);
    const auto direct_base = Without(base, {{32, 6}});
    const auto bindless_base = Without(base, {{54, 5}});
    return std::array<FormBits, 4>{{
        {"ISETP", match, {}, Without(direct_base, {{68, 4}}), {}, {{{68, 4, 7}, {}}}},
        {"ISETP.EX", match, ex, direct_base},
        {"ISETP", match, bindless, Without(bindless_base, {{68, 4}}), {}, {{{68, 4, 7}, {}}}},
        {"ISETP.EX", match, With(ex, bindless), bindless_base},
    }};
}();
inline constexpr auto IntegerSetPredicateUniformForms =
    IntegerSetPredicateForms(RowBitsWithout(0xc0c, {{62, 2}, {91, 1}}), true);
// FSETP with a uniform second source: everything its row names is read, but for the uniform-source flag (91), set in
// every one of the zip and required by the direct frontend.
inline constexpr std::array FloatSetPredicateUniformForms{
    FormBits{"FSETP (uniform)", {}, {}, RowBitsWithout(0xc0b, {{91, 1}}), {}, {{{91, 1, 1}}}},
};

// Register operands (lowering/operands.h): ISETP with a register second source (e600720c 000000ff: R230 against RZ) reads Ra and
// Rb; the outputs are predicates.
inline constexpr RegisterOperand CompareRegisterRegisters[]{Src(24), Src(32)};

// FSETP and ISETP read Ra at 24 and, in the register form, Rb at 32 (the outputs are predicates); P2R writes Rd and
// reads its merge source Ra, R2P reads Ra. PLOP3, the uniform predicate AND and UP2UR name no vector register (PLOP3 and
// the uniform AND require 16-23 to be 0, a form check).
inline constexpr RegisterOperand SetPredicateRegisters[]{Src(24), Src(32)};
inline constexpr RegisterOperand SetPredicateOneRegisters[]{Src(24)};
inline constexpr RegisterOperand PredicatesToRegisterRegisters[]{Dst(16), Src(24)};
inline constexpr RegisterOperand RegisterToPredicatesRegisters[]{Src(24)};

inline constexpr std::array PredicateHandlers{
    HandlerEntry{.opcode = 0x20b, .handler = &LowerSetPredicate, .registers = Declare(SetPredicateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x80b, .handler = &LowerSetPredicate, .registers = Declare(SetPredicateOneRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa0b, .handler = &LowerSetPredicate, .registers = Declare(SetPredicateOneRegisters)},
    HandlerEntry{.opcode = 0xc0b, .handler = &LowerSetPredicate, .forms = FloatSetPredicateUniformForms, .registers = Declare(SetPredicateOneRegisters)},
    HandlerEntry{.opcode = 0x20c, .handler = &LowerSetPredicate, .forms = IntegerSetPredicateRegisterForms, .registers = Declare(CompareRegisterRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x80c, .handler = &LowerSetPredicate, .forms = IntegerSetPredicateImmediateForms, .registers = Declare(SetPredicateOneRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xa0c, .handler = &LowerSetPredicate, .forms = IntegerSetPredicateConstantForms, .registers = Declare(SetPredicateOneRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xc0c, .handler = &LowerSetPredicate, .forms = IntegerSetPredicateUniformForms, .registers = Declare(SetPredicateOneRegisters)},
    HandlerEntry{.opcode = 0x81c, .handler = &LowerPredicateLogic, .registers = NoRegisterFields},
    HandlerEntry{.opcode = 0x89c, .handler = &LowerUniformPredicateAnd, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x803, .handler = &LowerPredicatesToRegister, .registers = Declare(PredicatesToRegisterRegisters)},
    HandlerEntry{.opcode = 0x804, .handler = &LowerRegisterToPredicates, .registers = Declare(RegisterToPredicatesRegisters, Shadow::Borrow)},
    // No ISA row (S16.13): the fields LowerUniformPredicateToRegister compares (Rd, Ra = 63, the mask at 32-38, 64-95 =
    // bit 91).
    HandlerEntry{.opcode = 0x883, .handler = &LowerUniformPredicateToRegister,
                 .own = {{0xffffffffU, 0x0000007fU, 0x08000000U, 0xfffffe00U}, "UP2UR (no ISA row)"}, .registers = NoRegisters},
};

} // namespace Shader::Ampere::Lowering

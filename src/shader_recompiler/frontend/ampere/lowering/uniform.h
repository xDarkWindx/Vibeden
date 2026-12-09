// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The uniform compare and select family of the native lowering (native-shader-gaps.md S16.2, S16.7 run B step 4):
// UISETP (0x28c, 0x88c) and USEL (0x287, 0x887), the uniform forms that swap the uniform predicate bank in and out
// themselves (P2R of the vector predicates to ScratchD, R2P of UniformPredicates). One function per form of the switch
// of LowerToMaxwellPass, the body moved as it was; reached through lowering/dispatch.h. Left out on purpose: the
// uniform IADD3/LOP3 forms 0x290, 0x292, 0x890 and 0x892, which the driver remaps to the vector 0x210, 0x212, 0x810
// and 0x812 and runs in the driver's uniform predicate bank (uniform_predicate_bank): they move with the vector
// integer family. The scan lists (uniform bank use) stay in lowering/scan.h.
#pragma once

#include <algorithm>
#include <array>
#include "common/common_types.h"
#include "shader_recompiler/frontend/ampere/lowering/context.h"
#include "shader_recompiler/frontend/ampere/lowering/encodings.h"
#include "shader_recompiler/frontend/ampere/lowering/registers.h"

namespace Shader::Ampere::Lowering {

/// 0x28c, 0x88c: UISETP with independent uniform predicate accumulation.
inline Outcome LowerUniformCompare(Context& ctx) {
    const u32 output = ctx.insn.Bits(81, 3), condition = ctx.insn.Bits(87, 3);
    const u32 combine = ctx.insn.Bits(74, 2);
    const u32 a = ctx.UniformRegister(ctx.insn.Bits(24, 8)), b = ctx.opcode == 0x88c ? ScratchC : ctx.UniformRegister(ctx.insn.Bits(32, 8));
    // A uniform guard UPn (bits 12-15) is P(6-n) of the bank loaded below; a false guard leaves UP(output) as
    // loaded, so the write-back keeps it (Fritchii fritchii-v5.8.4 4f5c531, guard_slot). !UPT is refused.
    if (output == 7 || ctx.insn.Bits(84, 3) != 7 || ctx.insn.Bits(72, 1) || combine > 2 ||
        ctx.native_predicate == 15 || a == ~0U || b == ~0U)
        return ctx.Fail("native uniform comparison mode");
    const u32 temporary = 6 - output, mask = 1U << temporary;
    const u32 guard = ctx.native_predicate == 7 ? 7U : (ctx.native_predicate & 8) | (6 - (ctx.native_predicate & 7));
    // Unconditional: `ctx.predicate` would read the guest's P(n) for the uniform guard UPn.
    if (ctx.opcode == 0x88c) ctx.Emit(MaxwellOp::Mov32Immediate | (u64{7} << 16) | ScratchC | (u64{15} << 12) | (u64{ctx.insn.words[1]} << 20));
    ctx.Emit(MaxwellOp::P2RImmediatePt | ScratchD | (u64{255} << 8) | (u64{0x7f} << 20));
    ctx.Emit(MaxwellOp::R2PImmediatePt | (u64{UniformPredicates} << 8) | (u64{0x7f} << 20));
    ctx.Emit(MaxwellOp::ISetpRegister | (u64{guard} << 16) | 7 | (u64{temporary} << 3) |
        (u64{a} << 8) | (u64{b} << 20) | (u64{condition == 7 ? 7 : 6 - condition} << 39) |
        (u64{ctx.insn.Bits(90, 1)} << 42) | (u64{combine} << 45) |
        (u64{ctx.insn.Bits(73, 1)} << 48) | (u64{ctx.insn.Bits(76, 3)} << 49));
    ctx.Emit(MaxwellOp::P2RImmediatePt | UniformPredicates | (u64{UniformPredicates} << 8) | (u64{mask} << 20));
    ctx.Emit(MaxwellOp::R2PImmediatePt | (u64{ScratchD} << 8) | (u64{0x7f} << 20));
    return Outcome::Lowered;
}

/// 0x287, 0x887: USEL; preserve ordinary predicates.
inline Outcome LowerUniformSelect(Context& ctx) {
    const u32 condition = ctx.insn.Bits(87, 3);
    const u32 target = ctx.UniformRegister(static_cast<u32>(ctx.dest));
    const u32 a = ctx.UniformRegister(ctx.insn.Bits(24, 8)), b = ctx.opcode == 0x887 ? ScratchC : ctx.UniformRegister(ctx.insn.Bits(32, 8));
    // The guard of a uniform instruction is a uniform predicate UPn (bits 12-15), swapped in from R239 bit 6-n
    // as P(6-n) like the condition (Fritchii fritchii-v5.8.4 4f5c531, guard_slot); a false guard keeps the
    // target. !UPT would never run and is refused, as the other uniform guards are.
    const u32 guard = ctx.insn.Bits(12, 4);
    if (condition > 6 || target == ~0U || a == ~0U || b == ~0U || guard == 15 ||
        (ctx.insn.words[2] & ~0x07800000U) != 0x08000000U)
        return ctx.Fail("native uniform select mode");
    // The clamp's UISETP may sit a few instructions back, with only instructions between that
    // write no uniform state and do not branch, and no branch seen so far landing between them
    // (ported from Djihads80/eglantine cefcf3a9 / bf70d95e).
    u32 compare = ctx.index;
    for (u32 back = 1; back <= 8 && back <= ctx.index; ++back) {
        const u32 earlier = ctx.program.code[ctx.index - back].Bits(0, 12);
        const u32 datapath = earlier & 0x1ff;
        if (earlier == 0x88c) {
            compare = ctx.index - back;
            break;
        }
        if ((datapath >= 0x080 && datapath <= 0x0bf) || (datapath >= 0x1c2 && datapath <= 0x1c4) ||
            (earlier >= 0x940 && earlier <= 0x95f)) {
            break;
        }
    }
    const bool target_between = std::ranges::any_of(ctx.program.relocations, [&](const Relocation& r) {
        return r.target > compare && r.target <= ctx.index;
    });
    if (ctx.opcode == 0x887 && guard == 7 && compare < ctx.index && !target_between &&
        ctx.insn.words[1] <= 0x7ffff &&
        ctx.program.code[compare].Bits(12, 4) == 7 &&
        ctx.program.code[compare].Bits(24, 8) == ctx.insn.Bits(24, 8) &&
        ctx.program.code[compare].words[1] == ctx.insn.words[1] &&
        ctx.program.code[compare].words[2] == (0x0bf01070U | (condition << 17)) &&
        ctx.insn.words[2] == (0x08000000U | (condition << 23))) {
        // Preserve the unsigned clamp idiom for indirect-table analysis.
        ctx.Emit(MaxwellOp::IMnmxImmediatePt | target | (u64{a} << 8) |
             (u64{ctx.insn.words[1]} << 20) | (u64{7} << 39));
        return Outcome::Lowered;
    }
    // Unconditional: `ctx.predicate` would read the guest's P(n) for the uniform guard UPn.
    if (ctx.opcode == 0x887) ctx.Emit(MaxwellOp::Mov32Immediate | (u64{7} << 16) | ScratchC | (u64{15} << 12) | (u64{ctx.insn.words[1]} << 20));
    const u32 temporary = 6 - condition, guard_slot = 6 - (guard & 7);
    const u32 mask = (1U << temporary) | (guard != 7 ? 1U << guard_slot : 0U);
    ctx.Emit(MaxwellOp::P2RImmediatePt | ScratchD | (u64{255} << 8) | (u64{mask} << 20));
    ctx.Emit(MaxwellOp::R2PImmediatePt | (u64{UniformPredicates} << 8) | (u64{mask} << 20));
    ctx.Emit(MaxwellOp::SelRegister | (u64{guard == 7 ? 7U : (guard & 8) | guard_slot} << 16) | target |
        (u64{a} << 8) | (u64{b} << 20) | (u64{temporary} << 39) | (u64{ctx.insn.Bits(90, 1)} << 42));
    ctx.Emit(MaxwellOp::R2PImmediatePt | (u64{ScratchD} << 8) | (u64{mask} << 20));
    return Outcome::Lowered;
}

inline constexpr std::array UniformHandlers{
    HandlerEntry{.opcode = 0x28c, .handler = &LowerUniformCompare, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x88c, .handler = &LowerUniformCompare, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x287, .handler = &LowerUniformSelect, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x887, .handler = &LowerUniformSelect, .registers = NoRegisters},
};

} // namespace Shader::Ampere::Lowering

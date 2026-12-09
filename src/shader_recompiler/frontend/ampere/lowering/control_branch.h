// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The branch and exit family of the native lowering (native-shader-gaps.md S16.2, S16.10, run C): BRA, BSSY B0 and
// BSYNC B0 (0x947, 0x945, 0x941, one case), the captured BRX/BRXU (0x949, 0x958), EXIT (0x94d), fragment discard
// (0x95b), the verified trap (0x95c), NOP (0x918), BAR.SYNC 0 (0xb1d) and WARPSYNC with a register mask (0x348). One
// function per form of the switch of LowerToMaxwellPass, the body moved as it was; reached through
// lowering/dispatch.h. Branch targets are patched by Program::Finish from Program::relocations; EXIT can end the pass
// (Outcome::Finished). The barrier cancellation, warp sync, CALL and RET forms are in lowering/control_scope.h.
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
#include "shader_recompiler/frontend/ampere/lowering/flow.h"
#include "shader_recompiler/frontend/ampere/lowering/registers.h"

namespace Shader::Ampere::Lowering {

/// 0x947, 0x945, 0x941: BRA / BSSY B0 / BSYNC B0
inline Outcome LowerBranchAndScope(Context& ctx) {
    if (ctx.program.barrier_noop && ctx.opcode != 0x947) {
        // NoOp mode: no Maxwell token, but the native pairing is checked with the token mode's messages: it is
        // a check of the decoding, not of the Maxwell flow stack. A branch to one of these lands on the next
        // emitted instruction (source_instruction_offsets).
        const u32 token = ctx.insn.Bits(16, 4);
        if (ctx.opcode == 0x945) {
            if (ctx.program.noop_scopes.size() >= 16U || std::ranges::find(ctx.program.noop_scopes, token) != ctx.program.noop_scopes.end() ||
                ctx.insn.Bits(12, 4) != 7) return ctx.Fail("native nested reconvergence token");
            ctx.program.noop_scopes.push_back(token);
        } else {
            if (ctx.program.noop_scopes.empty() || ctx.program.noop_scopes.back() != token || ctx.insn.Bits(12, 4) != 7)
                return ctx.Fail("native reconvergence token");
            ctx.program.noop_scopes.pop_back();
        }
        ++ctx.program.result.barrier_noops;
        return Outcome::Lowered;
    }
    if (ctx.opcode == 0x947 && (ctx.insn.words[2] & ~0x3ffffU) == 0x0b800000U) {
        // BRA.DIV Ur: the warp-uniformity shortcut around a library shuffle (VOTEU, BRA.DIV, inline
        // SHFL or call). Lanes are emulated together, so the shortcut is always taken; the
        // fall-through call computes the same value.
        if (ctx.insn.words[0] != ((ctx.insn.Bits(24, 8) << 24) | 0x7947U) || ctx.insn.Bits(24, 8) >= 63 ||
            (ctx.insn.words[1] & 3) != 3)
            return ctx.Fail("native divergence branch mode");
        ctx.insn.words[0] = 0x7947;
        ctx.insn.words[1] &= ~3U;
        ctx.insn.words[2] = 0x03800000 | (ctx.insn.words[2] & 0x3ffffU);
    }
    u64 branch_predicate = ctx.predicate;
    if (ctx.opcode == 0x947 && ctx.insn.Bits(87, 4) != 7) {
        if (ctx.insn.Bits(12, 4) != 7) {
            ctx.program.relocations.push_back({static_cast<u32>(ctx.program.result.instructions.size()), ctx.index + 1});
            ctx.Emit(MaxwellOp::Bra | (u64{ctx.insn.Bits(12, 4) ^ 8U} << 16));
        }
        branch_predicate = u64{ctx.insn.Bits(87, 4)} << 16;
    } else if (ctx.insn.Bits(87, 4) != 7) {
        return ctx.Fail("native extra branch condition");
    }
    if (ctx.opcode == 0x941) {
        if (ctx.program.barrier_tokens.empty() || ctx.program.barrier_tokens.back() != ctx.insn.Bits(16, 4) || ctx.insn.Bits(12, 4) != 7) return ctx.Fail("native reconvergence token");
        const bool inner = !ctx.program.barrier_sync_scopes.back();
        if (ctx.program.barrier_tokens.size() == 1) {
            ctx.program.last_outer_sync_target = ctx.program.barrier_targets.back();
            ctx.program.last_outer_sync_token = ctx.program.barrier_tokens.back();
        }
        ctx.program.barrier_targets.pop_back();
        ctx.program.barrier_tokens.pop_back();
        ctx.program.barrier_sync_scopes.pop_back();
        ctx.Emit(inner ? MaxwellOp::Brk : MaxwellOp::Sync);
        return Outcome::Lowered;
    }
    if (ctx.opcode == 0x945) {
        if (ctx.program.barrier_tokens.size() >= 16U ||
            std::find(ctx.program.barrier_tokens.begin(), ctx.program.barrier_tokens.end(), ctx.insn.Bits(16, 4)) != ctx.program.barrier_tokens.end() ||
            ctx.insn.Bits(12, 4) != 7) return ctx.Fail("native nested reconvergence token");
        ctx.program.barrier_sync_scopes.push_back(!ctx.program.has_barrier_break || ctx.program.barrier_tokens.empty() ||
            std::ranges::find(ctx.program.cancellation_parent_scopes, ctx.index) != ctx.program.cancellation_parent_scopes.end());
        ctx.program.barrier_tokens.push_back(ctx.insn.Bits(16, 4));
        ctx.program.barrier_targets.push_back(s64{ctx.index + 1} * 16 + static_cast<s32>(ctx.insn.words[1]));
    }
    s64 relative = static_cast<s32>(ctx.insn.words[1]);
    if (ctx.opcode == 0x947) {
        const u64 raw = ctx.insn.words[1] | (u64{ctx.insn.words[2] & 0x3ffff} << 32);
        relative = static_cast<s64>(raw << 14) >> 14;
    }
    const s64 target = s64{ctx.index} * 16 + 16 + relative;
    if (target < 0 || target % 16) return ctx.Fail("native branch destination alignment");
    if (ctx.opcode == 0x947 && ctx.native_predicate == 7 && ctx.insn.Bits(87, 4) == 7 &&
        target / 16 == static_cast<s64>(ctx.index) && ctx.program.barrier_tokens.empty() &&
        ctx.program.noop_scopes.empty() && ctx.program.call_targets.empty()) {
        const bool pending_branch = std::any_of(
            ctx.program.relocations.begin(), ctx.program.relocations.end(),
            [&](const Relocation& relocation) { return relocation.target > ctx.index; });
        if (!pending_branch &&
            !(ctx.index + 1 < ctx.program.code.size() && ctx.program.has_indirect_branch)) {
            ctx.Emit(MaxwellOp::Exit | ctx.predicate);
            return Outcome::Finished;
        }
    }
    ctx.program.relocations.push_back({static_cast<u32>(ctx.program.result.instructions.size()), target / 16});
    ctx.Emit(ctx.opcode == 0x947 ? MaxwellOp::Bra | branch_predicate :
         !ctx.program.barrier_sync_scopes.back() ? MaxwellOp::Pbk :
         MaxwellOp::Ssy);
    return Outcome::Lowered;
}

/// 0x949, 0x958: Captured BRX / BRXU with absolute native-PC table values
inline Outcome LowerIndirectBranch(Context& ctx) {
    if (ctx.insn.Bits(12, 4) != 7 || (ctx.insn.words[2] & ~0x3ffffU) != (ctx.opcode == 0x958 ? 0x0b800000U : 0x03800000U))
        return ctx.Fail("native computed branch mode");
    const u64 raw = ctx.insn.words[1] | (u64{ctx.insn.words[2] & 0x3ffff} << 32);
    const s64 relative = static_cast<s64>(raw << 14) >> 14;
    if (s64{ctx.index} * 16 + 16 + relative != 0)
        return ctx.Fail("native computed branch relative base");
    const s64 offset = -s64{Program::AddressOf(static_cast<u32>(ctx.program.result.instructions.size()))} - 8;
    if (offset < -0x800000) return ctx.Fail("native computed branch range");
    const u32 source = ctx.opcode == 0x958 ? ctx.UniformRegister(ctx.insn.Bits(24, 8)) : ctx.Reg(24);
    if (source == ~0U) return ctx.Fail("native uniform computed branch source");
    ctx.Emit(MaxwellOp::Brx | ctx.predicate | (u64{source} << 8) |
         ((static_cast<u64>(offset) & 0xffffff) << 20));
    return Outcome::Lowered;
}

/// 0x94d: EXIT
inline Outcome LowerExit(Context& ctx) {
    if (ctx.insn.Bits(84, 2)) return ctx.Fail("native special EXIT mode");
    const u32 exit_condition = ctx.insn.Bits(87, 4);
    if (exit_condition != 7 && ctx.native_predicate != 7) {
        ctx.program.relocations.push_back({static_cast<u32>(ctx.program.result.instructions.size()), ctx.index + 1});
        ctx.Emit(MaxwellOp::Bra | (u64{ctx.native_predicate ^ 8U} << 16));
    }
    ctx.Emit(MaxwellOp::Exit |
         (exit_condition == 7 ? ctx.predicate : u64{exit_condition} << 16));
    if (ctx.native_predicate != 7 || exit_condition != 7) return Outcome::Lowered;
    if (!ctx.program.barrier_tokens.empty()) return ctx.Fail("native unclosed reconvergence scope");
    if (ctx.program.call_targets.empty()) {
        const bool pending_branch = std::any_of(ctx.program.relocations.begin(), ctx.program.relocations.end(),
            [&](const Relocation& relocation) { return relocation.target > ctx.index; });
        if (!pending_branch) {
            // A captured BRX table can target blocks after this EXIT; the capture only extends past the
            // first EXIT for such programs, so lower the rest instead of finishing here.
            if (ctx.index + 1 < ctx.program.code.size() && ctx.program.has_indirect_branch) return Outcome::Lowered;
            return Outcome::Finished;
        }
        return Outcome::Lowered;
    }
    const bool pending_main_branch = std::any_of(ctx.program.relocations.begin(), ctx.program.relocations.end(),
        [&](const Relocation& relocation) { return !relocation.call && relocation.target > ctx.index; });
    if (pending_main_branch) return Outcome::Lowered;
    if (ctx.program.main_exited) return ctx.Fail("native library exits without returning");
    for (u32 target : ctx.program.call_targets) {
        if (target <= ctx.index) return ctx.Fail("native call target overlaps main program");
    }
    ctx.program.main_exited = true;
    return Outcome::Lowered;
}

/// 0x95b: Fragment discard; execution predicate is preserved.
inline Outcome LowerDiscard(Context& ctx) {
    if (ctx.insn.words[1] || ctx.insn.words[2] != 0x03800000)
        return ctx.Fail("native fragment discard mode");
    ctx.Emit(MaxwellOp::Kil | ctx.predicate);
    return Outcome::Lowered;
}

/// 0x95c
inline Outcome LowerVerifiedTrap(Context& ctx) {
    if (ctx.insn.words[0] != 0x795c || ctx.insn.words[1] != 4 || ctx.insn.words[2] != 0x00300000 ||
        std::find(ctx.program.verified_traps.begin(), ctx.program.verified_traps.end(), ctx.index * sizeof(Instruction)) == ctx.program.verified_traps.end())
        return ctx.Fail("native trap requires a verified uniform guard");
    ctx.Emit(MaxwellOp::Nop | ctx.predicate);
    return Outcome::Lowered;
}

/// 0x918
inline Outcome LowerNop(Context& ctx) {
    if (ctx.insn.words[1] || ctx.insn.words[2]) return ctx.Fail("native NOP mode");
    ctx.Emit(MaxwellOp::Nop | ctx.predicate);
    return Outcome::Lowered;
}

/// 0xb1d: BAR.SYNC 0, full workgroup.
inline Outcome LowerBarrierSync(Context& ctx) {
    if (ctx.insn.words[1] || (ctx.insn.words[2] & ~0x10000U) || ctx.native_predicate != 7)
        return ctx.Fail("native workgroup barrier mode");
    ctx.Emit(MaxwellOp::Bar | ctx.predicate | (u64{1} << 43) |
        (u64{1} << 44) | (u64{1} << 39) | (u64{7} << 39));
    return Outcome::Lowered;
}

/// 0x348: WARPSYNC with a register lane mask: lanes are emulated independently.
inline Outcome LowerWarpSyncRegister(Context& ctx) {
    if (ctx.insn.words[2] != 0x03800000 || ctx.insn.words[1] > 254)
        return ctx.Fail("native warp sync mode");
    ctx.Emit(MaxwellOp::Nop | ctx.predicate);
    return Outcome::Lowered;
}

// BRX reads its table index Ra; WARPSYNC with a register mask names Rb at 32 (it lowers to a NOP and does not read it).
// The branches (BRA.DIV's uniform register is a form check), EXIT, KIL, the verified trap, NOP, BAR and BRXU name no
// vector register.
inline constexpr RegisterOperand IndirectBranchRegisters[]{Src(24)};
inline constexpr RegisterOperand WarpSyncRegisterRegisters[]{Src(32)};

inline constexpr std::array ControlBranchHandlers{
    HandlerEntry{.opcode = 0x947, .handler = &LowerBranchAndScope, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x945, .handler = &LowerBranchAndScope, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x941, .handler = &LowerBranchAndScope, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x949, .handler = &LowerIndirectBranch, .registers = Declare(IndirectBranchRegisters)},
    HandlerEntry{.opcode = 0x958, .handler = &LowerIndirectBranch, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x94d, .handler = &LowerExit, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x95b, .handler = &LowerDiscard, .registers = NoRegisters},
    // No ISA row (S16.13): the one trap word LowerVerifiedTrap accepts (0x795c, 4, 0x00300000).
    HandlerEntry{.opcode = 0x95c, .handler = &LowerVerifiedTrap,
                 .own = {{0x0000ffffU, 0x00000004U, 0x00300000U, 0xfffffe00U}, "BPT.TRAP (no ISA row)"}, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x918, .handler = &LowerNop, .registers = NoRegisters},
    HandlerEntry{.opcode = 0xb1d, .handler = &LowerBarrierSync, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x348, .handler = &LowerWarpSyncRegister, .registers = Declare(WarpSyncRegisterRegisters)},
};

} // namespace Shader::Ampere::Lowering

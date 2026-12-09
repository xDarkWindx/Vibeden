// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The scope, warp sync, call and return family of the native lowering (native-shader-gaps.md S16.2, S15.16, S15.22,
// S16.10, run C): BREAK, the cancellation of the inner scopes before an exit that reaches the outer sync (0x942),
// the full-mask WARPSYNC at an outer reconvergence point (0x948), the verified CALL.REL.NOINC (0x944) and the
// RET.REL.NODEC epilogue (0x950). One function per form of the switch of LowerToMaxwellPass, the body moved as it was
// (the proof lambdas stay local); reached through lowering/dispatch.h. They read the barrier, call and flow state of
// Program and ask lowering/flow.h about the native code around them; in the NoOp barrier mode the scope forms lower
// to nothing and only check the native pairing.
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <optional>
#include <set>
#include <span>
#include <string_view>
#include <vector>
#include "common/common_types.h"
#include "shader_recompiler/frontend/ampere/lowering/context.h"
#include "shader_recompiler/frontend/ampere/lowering/encodings.h"
#include "shader_recompiler/frontend/ampere/lowering/flow.h"
#include "shader_recompiler/frontend/ampere/lowering/registers.h"

namespace Shader::Ampere::Lowering {

/// 0x942: Cancel every inner scope before an exit that reaches the outer sync.
inline Outcome LowerBreak(Context& ctx) {
    if (ctx.program.barrier_noop) {
        // NoOp mode: nothing to emit; the scope it leaves must be open, else the program is malformed.
        if (std::ranges::find(ctx.program.noop_scopes, ctx.insn.Bits(16, 4)) == ctx.program.noop_scopes.end())
            return ctx.Fail("native barrier cancellation scope");
        ++ctx.program.result.barrier_noops;
        return Outcome::Lowered;
    }
    if (std::ranges::find(ctx.program.validated_barrier_cancellations, ctx.index) != ctx.program.validated_barrier_cancellations.end()) return Outcome::Lowered;
    if (ctx.program.barrier_tokens.size() < 2) return ctx.Fail("native barrier cancellation mode");
    if (!ctx.program.barrier_sync_scopes.back() && ctx.program.barrier_sync_scopes[ctx.program.barrier_sync_scopes.size() - 2] &&
        ctx.index + 1 < ctx.program.code.size() && ctx.insn.words[0] ==
            ((ctx.program.barrier_tokens.back() << 16) | (ctx.native_predicate << 12) | 0x942) &&
        ctx.insn.words[1] == 0 && ctx.insn.words[2] == 0x03800000) {
        const s64 join = ctx.program.barrier_targets[ctx.program.barrier_targets.size() - 2] - 16;
        const s64 inner_join = ctx.program.barrier_targets.back() - 16;
        const bool split_exit = (ctx.native_predicate & 7) != 7 &&
            Lowering::BranchesTo(ctx.program.code, ctx.index + 1, ctx.native_predicate ^ 8U, inner_join) &&
            Lowering::BranchesTo(ctx.program.code, ctx.index + 2, 7, join);
        if ((Lowering::BranchesThroughExclusivePathTo(ctx.program.code, ctx.index + 1, ctx.native_predicate, join) || split_exit) &&
            join >= ctx.program.barrier_targets.back() && join % 16 == 0 &&
            static_cast<u64>(join / 16) < ctx.program.code.size() &&
            ctx.program.code[join / 16].words[0] == ((ctx.program.barrier_tokens[ctx.program.barrier_tokens.size() - 2] << 16) | 0x7941) &&
            ctx.program.code[join / 16].words[1] == 0 && ctx.program.code[join / 16].words[2] == 0x03800000) {
            // The parent SYNC discards this canceled inner PBK token.
            return Outcome::Lowered;
        }
    }
    const u32 count = static_cast<u32>(ctx.program.barrier_tokens.size() - 1);
    if (ctx.index + count >= ctx.program.code.size()) return ctx.Fail("native barrier cancellation bounds");
    // BREAK's second condition (87-90, PT when unused): the scope is left when the guard
    // and it both hold (@P0 BREAK P1, B1 in Donkey Kong Bananza). Accepted for a single
    // cancellation whose exit branch carries the same guard and condition, so the scope is
    // left exactly on the path that takes the branch.
    const u32 cancel_condition = ctx.insn.Bits(87, 4);
    if (cancel_condition != 7 && count != 1) return ctx.Fail("native barrier cancellation mode");
    const u32 cancel_mode = cancel_condition == 7 ? 0x03800000U : cancel_condition << 23;
    for (u32 i = 0; i < count; ++i) {
        const auto& cancel = ctx.program.code[ctx.index + i];
        if (cancel.words[0] != ((ctx.program.barrier_tokens[count - i] << 16) | (ctx.native_predicate << 12) | 0x942) ||
            cancel.words[1] || cancel.words[2] != cancel_mode || ctx.program.barrier_sync_scopes[count - i])
            return ctx.Fail("native barrier cancellation mode");
    }
    const auto prove_exit_path = [&]() {
        if (cancel_condition != 7) return false;
        const u32 first = ctx.index + count;
        const auto& entry = ctx.program.code[first];
        if (entry.Bits(0, 12) != 0x947 ||
            (entry.Bits(12, 4) != ctx.native_predicate &&
             entry.Bits(12, 4) != (ctx.native_predicate ^ 8U))) return false;
        const s64 outer_join = ctx.program.barrier_targets.front() / 16 - 1;
        if (outer_join < 0 || static_cast<u64>(outer_join) >= ctx.program.code.size()) return false;
        struct State { u32 pc, known, values; std::vector<u32> frames; };
        State initial{first, 0, 0, {}};
        if ((ctx.native_predicate & 7) != 7) {
            initial.known = 1U << (ctx.native_predicate & 7);
            initial.values = (ctx.native_predicate & 8) ? 0 : initial.known;
        }
        for (u32 scope = 1; scope < ctx.program.barrier_tokens.size(); ++scope)
            initial.frames.push_back(0x80000000U |
                ((static_cast<u32>(ctx.program.barrier_targets[scope] / 16) - 1) << 4) | ctx.program.barrier_tokens[scope]);
        std::vector<State> pending{initial};
        std::set<std::vector<u32>> seen;
        bool reached_join = false;
        const auto constrain = [](State& state, u32 pred, bool taken) {
            const u32 reg = pred & 7;
            const bool value = taken != ((pred & 8) != 0);
            if (reg == 7) return value;
            const u32 bit = 1U << reg;
            if ((state.known & bit) && ((state.values & bit) != 0) != value) return false;
            state.known |= bit;
            state.values = (state.values & ~bit) | (value ? bit : 0U);
            return true;
        };
        while (!pending.empty()) {
            State state = std::move(pending.back()); pending.pop_back();
            std::vector<u32> key{state.pc, state.known, state.values};
            key.insert(key.end(), state.frames.begin(), state.frames.end());
            if (!seen.insert(std::move(key)).second) continue;
            if (seen.size() > 65536 || state.pc > outer_join || state.pc <= ctx.index) return false;
            if (state.pc == outer_join) {
                if (std::any_of(state.frames.begin(), state.frames.end(), [](u32 frame) { return !(frame & 0x80000000U); }))
                    return false;
                reached_join = true;
                continue;
            }
            const auto& op = ctx.program.code[state.pc];
            const u32 kind = op.Bits(0, 12), pred = op.Bits(12, 4);
            if (kind == 0x947 || kind == 0x942) {
                State skipped = state;
                if (constrain(skipped, pred, false)) { ++skipped.pc; pending.push_back(std::move(skipped)); }
                if (!constrain(state, pred, true)) continue;
                if (kind == 0x947) {
                    if (op.words[2] != 0x03800000) return false;
                    const s64 target = s64{state.pc + 1} + static_cast<s32>(op.words[1]) / 16;
                    if (op.words[1] % 16 || target <= state.pc || target > outer_join) return false;
                    state.pc = static_cast<u32>(target);
                } else {
                    if (op.words[1] || op.words[2] != 0x03800000 || state.frames.empty() ||
                        (state.frames.back() & 15) != op.Bits(16, 4)) return false;
                    state.frames.back() |= 0x80000000U;
                    ++state.pc;
                }
            } else if (kind == 0x945) {
                if (pred != 7 || state.frames.size() >= 15 ||
                    std::ranges::find(ctx.program.cancellation_parent_scopes, state.pc) != ctx.program.cancellation_parent_scopes.end()) return false;
                const s64 join = s64{state.pc} + static_cast<s32>(op.words[1]) / 16;
                if (op.words[1] % 16 || join <= state.pc || join >= outer_join) return false;
                state.frames.push_back((static_cast<u32>(join) << 4) | op.Bits(16, 4));
                ++state.pc;
            } else if (kind == 0x941) {
                if (pred != 7 || state.frames.empty() || (state.frames.back() & 0x80000000U) ||
                    (state.frames.back() & 15) != op.Bits(16, 4) ||
                    ((state.frames.back() & 0x7fffffffU) >> 4) != state.pc) return false;
                state.frames.pop_back(); ++state.pc;
            } else {
                if (kind == 0x944 || kind == 0x949 || kind == 0x958 || kind == 0x950 ||
                    kind == 0x94d || kind == 0x948) return false;
                const u32 family = kind & 0x1ff;
                if (family == 0x0b || family == 0x0c || kind == 0x81c || family == 0x12 ||
                    family == 0x10 || family == 0x11 || family == 0x24 || kind == 0x806 ||
                    kind == 0xf89 || kind == 0x589 || kind == 0x3a1) {
                    for (u32 bit : {81U, 84U}) {
                        const u32 target = op.Bits(bit, 3);
                        if (target < 7) { state.known &= ~(1U << target); state.values &= state.known; }
                    }
                }
                ++state.pc;
            }
            pending.push_back(std::move(state));
        }
        return reached_join;
    };
    const auto prove_linear_exit = [&]() {
    u32 branch_index = ctx.index + count;
    // A run of moves with the BREAK's own guard may sit between it and the exit branch (S15.5, S15.8): none
    // branches, exits or writes a predicate, so the branch is still taken by exactly the lanes that took the
    // BREAK. Only these four forms, up to 64 of them; one with another guard ends the run, and what follows
    // must then be the exit branch. The size is checked before every read.
    const auto guarded_move = [](const Instruction& move) {
        const u32 op = move.Bits(0, 12);
        return ((op == 0x202 || op == 0x802) && move.words[2] == 0xf00) ||
               (op == 0x224 && move.Bits(24, 8) == 255 && move.words[1] == 255 && move.words[2] == 0x078e00ff) ||
               (op == 0x424 && move.Bits(24, 8) == 255 && move.words[2] == 0x078e00ff);
    };
    constexpr u32 max_moves = 64;
    for (u32 moves = 0;; ++moves) {
        if (branch_index >= ctx.program.code.size()) return false;
        const auto& move = ctx.program.code[branch_index];
        if (!guarded_move(move) || move.Bits(12, 4) != ctx.native_predicate) break;
        if (moves == max_moves) return false;
        ++branch_index;
    }
    bool split_exit = false;
    if (count == 1 && ctx.native_predicate != 7 && cancel_condition == 7 && branch_index + 1 < ctx.program.code.size()) {
        const auto& resume = ctx.program.code[branch_index];
        if (resume.words[0] == (((ctx.native_predicate ^ 8U) << 12) | 0x947) &&
            resume.words[2] == 0x03800000 &&
            s64{branch_index + 1} * 16 + static_cast<s32>(resume.words[1]) == ctx.program.barrier_targets.back() - 16 &&
            ctx.program.code[branch_index + 1].words[0] == 0x7947) {
            split_exit = true;
            ++branch_index;
        }
    }
    const auto& branch = ctx.program.code[branch_index];
    // The exit branch's own second condition must match the BREAK's (PT for both when unused).
    if (branch.Bits(0, 12) != 0x947 || branch.Bits(12, 4) != (split_exit ? 7U : ctx.native_predicate) ||
        (branch.words[2] & ~(0xfU << 23)) != 0 || branch.Bits(87, 4) != cancel_condition)
        return false;
    const s64 target = s64{branch_index + 1} * 16 + static_cast<s32>(branch.words[1]);
    const s64 join = ctx.program.barrier_targets.front() - 16;
    const s64 inner_end = *std::max_element(ctx.program.barrier_targets.begin() + 1, ctx.program.barrier_targets.end());
    if (target < inner_end || target > join || target % 16 || join < 0 || join % 16 ||
        static_cast<u64>(join / 16) >= ctx.program.code.size() ||
        ctx.program.code[join / 16].words[0] != ((ctx.program.barrier_tokens.front() << 16) | 0x7941) ||
        ctx.program.code[join / 16].words[1] || ctx.program.code[join / 16].words[2] != 0x03800000)
        return false;
    // With two scopes the branch may also land on straight-line cleanup that runs into the
    // outer join (Donkey Kong Bananza: two moves, then BSYNC B0). The outer SYNC removes the
    // canceled inner token along with its own, so the join sees the same stack either way.
    // The cleanup must belong to this exit alone: entered from no other branch, and not by
    // falling through, as the unconditional branch before it ensures.
    const auto branch_destination = [&](size_t at) {
        const u64 raw = ctx.program.code[at].words[1] | (u64{ctx.program.code[at].words[2] & 0x3ffff} << 32);
        return s64(at + 1) * 16 + (static_cast<s64>(raw << 14) >> 14);
    };
    const auto exclusive_cleanup = [&] {
        const auto& before = ctx.program.code[target / 16 - 1];
        if (before.Bits(0, 12) != 0x947 || before.Bits(12, 4) != 7 || before.Bits(87, 4) != 7)
            return false;
        for (size_t at = 0; at < ctx.program.code.size(); ++at) {
            if (at == branch_index || ctx.program.code[at].Bits(0, 12) != 0x947) continue;
            const s64 destination = branch_destination(at);
            if (destination >= target && destination < join) return false;
        }
        return std::all_of(ctx.program.code.begin() + target / 16, ctx.program.code.begin() + join / 16, [](const auto& cleanup) {
            const u32 op = cleanup.Bits(0, 12);
            return op != 0x947 && op != 0x945 && op != 0x941 && op != 0x942 && op != 0x944 &&
                   op != 0x948 && op != 0x949 && op != 0x94d && op != 0x950 && op != 0x958 &&
                   op != 0x95b;
        });
    };
    const bool cleanup_block =
        ctx.program.barrier_tokens.size() == 2 && target != join && !split_exit && exclusive_cleanup();
    if (ctx.program.barrier_tokens.size() == 2 && target != join && !split_exit && !cleanup_block)
        return false;
    for (s64 at = (split_exit ? target : inner_end) / 16; !cleanup_block && target != join && at < join / 16; ++at) {
        const auto& exit = ctx.program.code[at];
        const u32 op = exit.Bits(0, 12);
        if (op == 0x947) {
            const u64 raw = exit.words[1] | (u64{exit.words[2] & 0x3ffff} << 32);
            const s64 destination = (at + 1) * 16 + (static_cast<s64>(raw << 14) >> 14);
            if (destination < inner_end || destination > join ||
                (split_exit && (exit.Bits(12, 4) != 7 || destination <= at * 16)))
                return false;
            if (split_exit) at = destination / 16 - 1;
        } else if (op == 0x945 || op == 0x941 || op == 0x942 || op == 0x944 ||
                   op == 0x949 || op == 0x958 || op == 0x950 || op == 0x94d) {
            return false;
        }
    }
        return true;
    };
    if (!prove_linear_exit() && !prove_exit_path())
        return ctx.Fail("native barrier cancellation exit path");
    for (u32 i = 0; i < count; ++i) ctx.program.validated_barrier_cancellations.push_back(ctx.index + i);
    // The outer SSY pop discards the canceled inner PBK tokens on this path.
    return Outcome::Lowered;
}

/// 0x948: Full-mask warp sync at an existing outer reconvergence point.
inline Outcome LowerWarpSync(Context& ctx) {
    const bool full_mask_sync = ctx.insn.words[0] == 0x7948 && ctx.insn.words[1] == 0xffffffff &&
        ctx.insn.words[2] == 0x03800000;
    // NoOp mode: without tokens there is no outer join to check against. A full-mask WARPSYNC gets the memory
    // barrier the token mode emits at an outer join: memory ordering only, not a wait for the lanes (S15-D9).
    if (ctx.program.barrier_noop && full_mask_sync) {
        ++ctx.program.result.barrier_noops;
        ctx.Emit(MaxwellOp::Membar | ctx.predicate | (u64{1} << 8));
        return Outcome::Lowered;
    }
    if (!full_mask_sync || ctx.index == 0 ||
        ctx.program.code[ctx.index - 1].words[0] != ((ctx.program.last_outer_sync_token << 16) | 0x7941) || !ctx.program.barrier_tokens.empty() ||
        ctx.program.last_outer_sync_target != s64{ctx.index} * 16) {
        // [merge-warpsync-bare] A full-mask WARPSYNC outside every reconvergence scope that no
        // branch or call reaches has nothing to join; lanes are emulated together.
        bool reached = full_mask_sync ? !ctx.program.barrier_tokens.empty() : true;
        for (u32 previous = 0; !reached && previous < ctx.program.code.size(); ++previous) {
            const auto& branch = ctx.program.code[previous];
            const u32 op = branch.Bits(0, 12);
            if (op == 0x949 || op == 0x958) { reached = true; break; }
            if (op != 0x945 && op != 0x947 && op != 0x944) continue;
            const u64 raw = branch.words[1] | (u64{branch.words[2] & 0x3ffff} << 32);
            const s64 relative = op == 0x945 ? static_cast<s32>(branch.words[1]) :
                                 static_cast<s64>(raw << 14) >> 14;
            if (s64{previous + 1} * 16 + relative == s64{ctx.index} * 16) reached = true;
        }
        if (reached) {
            if (!full_mask_sync) return ctx.Fail("native warp synchronization mode");
            // Full-mask WARPSYNC (0xffffffff): warp reconvergence is implicit in lowered Maxwell
            // IR; retain CTA memory ordering (consistent with lichii lower_to_maxwell.h:4105).
            ctx.Emit(MaxwellOp::Membar | ctx.predicate | (u64{1} << 8));
            return Outcome::Lowered;
        }
        ctx.Emit(MaxwellOp::Nop | ctx.predicate);
        return Outcome::Lowered;
    }
    for (u32 previous = 0; previous < ctx.program.code.size(); ++previous) {
        const auto& branch = ctx.program.code[previous];
        const u32 op = branch.Bits(0, 12);
        // Computed targets are checked when resolving the native address map.
        if (op != 0x945 && op != 0x947 && op != 0x944) continue;
        const u64 raw = branch.words[1] | (u64{branch.words[2] & 0x3ffff} << 32);
        const s64 relative = op == 0x945 ? static_cast<s32>(branch.words[1]) :
                             static_cast<s64>(raw << 14) >> 14;
        const s64 target = s64{previous + 1} * 16 + relative;
        if (target != s64{ctx.index} * 16) continue;
        if (op != 0x945 || branch.Bits(16, 4) != ctx.program.last_outer_sync_token)
            return ctx.Fail("native warp synchronization bypass");
    }
    // SSY/SYNC already joins the lanes; retain memory ordering as well.
    ctx.Emit(MaxwellOp::Membar | ctx.predicate | (u64{1} << 8));
    return Outcome::Lowered;
}

/// 0x944: Verified CALL.REL.NOINC with R55 holding the return PC
inline Outcome LowerCall(Context& ctx) {
    if (!ctx.program.main_exited && ctx.program.call_targets.empty() && ctx.program.barrier_tokens.empty() && ctx.native_predicate != 7 &&
        ctx.insn.words[0] == ((ctx.native_predicate << 12) | 0x944U) && ctx.insn.words[1] == 16 &&
        ctx.insn.words[2] == 0x03c00000 && ctx.index + 2 < ctx.program.code.size()) {
        const auto& back = ctx.program.code[ctx.index + 1];
        const u64 raw = back.words[1] | (u64{back.words[2] & 0x3ffffU} << 32);
        const s64 target = s64{ctx.index + 2} * 16 + (static_cast<s64>(raw << 14) >> 14);
        if (back.words[0] == 0x7947 && (back.words[2] & ~0x3ffffU) == 0x03800000 &&
            target >= 0 && target <= s64{ctx.index} * 16 && target % 16 == 0) {
            ctx.program.relocations.push_back({static_cast<u32>(ctx.program.result.instructions.size()), ctx.index + 2});
            ctx.Emit(MaxwellOp::Bra | ctx.predicate);
            return Outcome::Lowered;
        }
    }
    // A predicated NOINC forward transfer can terminate a loop at its
    // reconvergence point without a return-link setup or matching RET.
    // [merge-call-noinc-skip] The same transfer also skips an unconditional backward branch that closes a loop.
    bool skips_loop_branch = false;
    if (ctx.index + 2 < ctx.program.code.size() && ctx.program.code[ctx.index + 1].words[0] == 0x00007947 &&
        ctx.program.code[ctx.index + 1].words[2] == 0x0383ffff) {
        const auto& closing = ctx.program.code[ctx.index + 1];
        const u64 closing_raw = closing.words[1] | (u64{closing.words[2] & 0x3ffffU} << 32);
        const s64 closing_target = s64{ctx.index + 1} * 16 + 16 + (static_cast<s64>(closing_raw << 14) >> 14);
        skips_loop_branch = closing_target <= s64{ctx.index} * 16;
    }
    if (ctx.native_predicate != 7 && ctx.insn.words[1] == 16 && ctx.insn.words[2] == 0x03c00000 &&
        ctx.index + 2 < ctx.program.code.size() && ctx.program.code[ctx.index + 1].Bits(0, 12) == 0x947 &&
        (ctx.program.code[ctx.index + 2].Bits(0, 12) == 0x941 || skips_loop_branch)) {
        ctx.program.relocations.push_back({static_cast<u32>(ctx.program.result.instructions.size()), ctx.index + 2});
        ctx.Emit(MaxwellOp::Bra | ctx.predicate);
        return Outcome::Lowered;
    }
    if (!ctx.program.main_exited && ctx.native_predicate != 7 &&
        ctx.insn.words[0] == ((ctx.native_predicate << 12) | 0x944U) &&
        ctx.insn.words[1] == 16 && ctx.insn.words[2] == 0x03c00000 &&
        ctx.index + 2 < ctx.program.code.size() && !ctx.program.barrier_targets.empty()) {
        const auto& back = ctx.program.code[ctx.index + 1];
        const u64 raw_back = back.words[1] | (u64{back.words[2] & 0x3ffffU} << 32);
        const s64 relative_back = static_cast<s64>(raw_back << 14) >> 14;
        const s64 back_target = s64{ctx.index + 2} * 16 + relative_back;
        const s64 join = ctx.program.barrier_targets.back() / 16 - 1;
        s64 scope_start = -1;
        for (u32 previous = ctx.index; previous > 0; --previous) {
            const auto& setup = ctx.program.code[previous - 1];
            if (setup.words[0] == ((ctx.program.barrier_tokens.back() << 16) | 0x7945U) &&
                s64{previous} * 16 + static_cast<s32>(setup.words[1]) == ctx.program.barrier_targets.back()) {
                scope_start = s64{previous} * 16;
                break;
            }
        }
        bool cleanup = back.words[0] == 0x7947 &&
            (back.words[2] & ~0x3ffffU) == 0x03800000 &&
            scope_start >= 0 && back_target >= scope_start && back_target % 16 == 0 && back_target < s64{ctx.index} * 16 &&
            join >= ctx.index + 2 && join < static_cast<s64>(ctx.program.code.size()) &&
            ctx.program.code[join].words[0] == ((ctx.program.barrier_tokens.back() << 16) | 0x7941U) &&
            ctx.program.code[join].words[1] == 0 && ctx.program.code[join].words[2] == 0x03800000;
        for (s64 cursor = ctx.index + 2; cleanup && cursor < join;) {
            const auto& move = ctx.program.code[cursor];
            if ((move.words[0] & ~0x00ff0000U) == 0x7202 &&
                move.words[1] <= 255 && move.words[2] == 0xf00) {
                ++cursor;
            } else if (const u32 op = move.Bits(0, 12);
                       op == 0x308 || op == 0xb08 ||
                       op == 0x220 || op == 0x820 || op == 0xa20 || op == 0xc20 ||
                       op == 0x223 || op == 0x423 || op == 0x623 || op == 0x823 ||
                       op == 0xa23 || op == 0xc23 || op == 0xe23 ||
                       op == 0x221 || op == 0x421 || op == 0x621 || op == 0x821 ||
                       op == 0xa21 || op == 0xe21) {
                ++cursor;
            } else if (move.words[0] == 0x7947 && move.words[2] == 0x03800000) {
                const s64 target = cursor + 1 + s64{move.words[1]} / 16;
                if (move.words[1] % 16 || target <= cursor || target > join) cleanup = false;
                else cursor = target;
            } else cleanup = false;
        }
        if (cleanup) {
            ctx.program.relocations.push_back({static_cast<u32>(ctx.program.result.instructions.size()), ctx.index + 2});
            ctx.Emit(MaxwellOp::Bra | ctx.predicate);
            return Outcome::Lowered;
        }
    }
    const bool adjacent_link = !(ctx.program.main_exited || ctx.index == 0 || ctx.insn.words[0] != 0x7944 ||
        (ctx.insn.words[2] & ~0x3ffffU) != 0x03c00000 ||
        (ctx.program.code[ctx.index - 1].words[0] & ~0x00ff0000U) != 0x00007802 ||
        ctx.program.code[ctx.index - 1].Bits(16, 8) >= 250 ||
        ctx.program.code[ctx.index - 1].words[1] != (ctx.index + 1) * 16 ||
        ctx.program.code[ctx.index - 1].words[2] != 0xf00);
    u32 link = adjacent_link ? ctx.program.code[ctx.index - 1].Bits(16, 8) : 0;
    if (!adjacent_link) {
        // The return address may be set earlier, provided it is the same immediate, the link
        // register is not written afterwards, and nothing can enter between setup and call.
        if (ctx.program.main_exited || ctx.insn.words[0] != 0x7944 || (ctx.insn.words[2] & ~0x3ffffU) != 0x03c00000)
            return ctx.Fail("native call linkage mode");
        u32 setup = ~0U;
        for (u32 cursor = ctx.index; cursor > 0; --cursor) {
            const auto& move = ctx.program.code[cursor - 1];
            if ((move.words[0] & ~0x00ff0000U) == 0x00007802 && move.Bits(16, 8) < 250 &&
                move.words[1] == (ctx.index + 1) * 16 && move.words[2] == 0xf00) {
                setup = cursor - 1;
                break;
            }
        }
        if (setup == ~0U) return ctx.Fail("native call linkage mode");
        link = ctx.program.code[setup].Bits(16, 8);
        for (u32 cursor = setup + 1; cursor < ctx.index; ++cursor) {
            if (Lowering::WritesLink(ctx.program.code[cursor], link)) return ctx.Fail("native call linkage mode");
        }
        if (Lowering::EnteredFromOutside(ctx.program.code, setup, ctx.index)) return ctx.Fail("native call linkage mode");
    }
    const u64 raw = ctx.insn.words[1] | (u64{ctx.insn.words[2] & 0x3ffff} << 32);
    const s64 relative = static_cast<s64>(raw << 14) >> 14;
    const s64 target = s64{ctx.index} * 16 + 16 + relative;
    if (target < 0 || target % 16) return ctx.Fail("native call destination alignment");
    for (size_t call = 0; call < ctx.program.call_targets.size(); ++call) {
        if (ctx.program.call_targets[call] == target / 16 && ctx.program.call_links[call] != link)
            return ctx.Fail("native inconsistent call linkage");
    }
    ctx.program.call_targets.push_back(static_cast<u32>(target / 16));
    ctx.program.call_links.push_back(link);
    ctx.program.relocations.push_back({static_cast<u32>(ctx.program.result.instructions.size()), target / 16, true});
    ctx.Emit(MaxwellOp::Cal);
    return Outcome::Lowered;
}

/// 0x950: Verified RET.REL.NODEC epilogue restoring the call link
inline Outcome LowerReturn(Context& ctx) {
    const u32 return_reg = ctx.Reg(24);
    bool inplace_link = ctx.active_link && return_reg == *ctx.active_link;
    if (inplace_link) {
        for (u32 previous = ctx.active_entry; previous + 1 < ctx.index; ++previous) {
            const auto& body = ctx.program.code[previous];
            const u32 op = body.Bits(0, 12);
            if (op == 0x20b || op == 0x80b || op == 0xa0b || op == 0x918) continue;
            if (op == 0x947) {
                const u64 raw = body.words[1] | (u64{body.words[2] & 0x3ffffU} << 32);
                const s64 target = s64{previous + 1} * 16 + (static_cast<s64>(raw << 14) >> 14);
                if (target >= s64{ctx.active_entry} * 16 && target <= s64{ctx.index - 1} * 16) continue;
                inplace_link = false;
                break;
            }
            if ((op != 0x202 && op != 0x802 && op != 0x221 && op != 0x421 &&
                 op != 0x820 && op != 0x223 && op != 0x308 && op != 0x220 && op != 0x423 &&
                 op != 0x224 && op != 0x424 && op != 0x824 && op != 0x225 && op != 0x227 &&
                 op != 0x210 && op != 0x810 && op != 0x311 && op != 0x312 &&
                 op != 0x20c && op != 0x207 && op != 0x807 &&
                 op != 0xe24 && op != 0x348 && op != 0x589 &&
                 // S2R, FLO and LOP3 with a uniform B write one vector register at 16, which WritesLink reads; S2UR
                 // writes a uniform register, never the link (Ocarina callees with cut, 2026-11-15).
                 op != 0x919 && op != 0x300 && op != 0xc12 && op != 0x886) ||
                Lowering::WritesLink(body, return_reg)) {
                inplace_link = false;
                break;
            }
        }
    }
    // The link copy into the return register is MOV Rret, Rlink or its IMAD.MOV.U32 Rret, RZ, RZ, Rlink spelling (Kirby
    // Air Riders), and the zero upper half is MOV32I or IMAD.MOV.U32 with a zero immediate; the two spellings compute
    // the same value.
    const auto copies_link = [&](const Instruction& body) {
        const u32 link = *ctx.active_link;
        return (body.words[0] == (0x00007202U | (return_reg << 16)) && body.words[1] == link && body.words[2] == 0xf00) ||
               (body.words[0] == (0xff007224U | (return_reg << 16)) && body.words[1] == 0xff &&
                body.words[2] == (0x078e0000U | link));
    };
    const auto zeroes_upper = [&](const Instruction& body) {
        return body.words[1] == 0 &&
               ((body.words[0] == (0x7802U | ((return_reg + 1) << 16)) && body.words[2] == 0xf00) ||
                (body.words[0] == (0xff007424U | ((return_reg + 1) << 16)) && body.words[2] == 0x078e00ff));
    };
    u32 upper_link_setup = ctx.index - 1;
    bool upper_link_ready = ctx.index > 0 && zeroes_upper(ctx.program.code[ctx.index - 1]);
    if (inplace_link) {
        upper_link_ready = false;
        for (u32 cursor = ctx.index; cursor > ctx.active_entry; --cursor) {
            const auto& body = ctx.program.code[cursor - 1];
            if (!Lowering::WritesLink(body, return_reg + 1)) continue;
            upper_link_setup = cursor - 1;
            upper_link_ready = zeroes_upper(body);
            break;
        }
    }
    // The callee may copy the link into the return register earlier than the instruction before
    // the RET, as long as nothing writes it again and nothing can enter after the copy.
    bool moved_link = false;
    if (ctx.program.main_exited && ctx.index >= 2 && ctx.active_link && !inplace_link && return_reg < 249 &&
        !(copies_link(ctx.program.code[ctx.index - 2]) && upper_link_ready)) {
        u32 copy = ~0U, upper = ~0U;
        for (u32 cursor = ctx.index; cursor > ctx.active_entry; --cursor) {
            if (copy == ~0U && Lowering::WritesLink(ctx.program.code[cursor - 1], return_reg)) copy = cursor - 1;
            if (upper == ~0U && Lowering::WritesLink(ctx.program.code[cursor - 1], return_reg + 1)) upper = cursor - 1;
        }
        if (copy != ~0U && upper != ~0U && copies_link(ctx.program.code[copy]) && zeroes_upper(ctx.program.code[upper]) &&
            !Lowering::EnteredFromOutside(ctx.program.code, std::min(copy, upper), ctx.index)) {
            moved_link = true;
            upper_link_ready = true;
        }
    }
    if (!ctx.program.main_exited || ctx.index < 2 || !ctx.active_link ||
        (ctx.insn.words[0] & 0x00ffffffU) != 0x00007950 || return_reg >= 249 ||
        (ctx.insn.words[2] & ~0x3ffffU) != 0x03c00000 ||
        (!inplace_link && !moved_link && !copies_link(ctx.program.code[ctx.index - 2])) ||
        !upper_link_ready || !ctx.program.barrier_tokens.empty())
        return ctx.Fail("native return linkage mode");
    const u64 raw = ctx.insn.words[1] | (u64{ctx.insn.words[2] & 0x3ffff} << 32);
    const s64 relative = static_cast<s64>(raw << 14) >> 14;
    if (s64{ctx.index} * 16 + 16 + relative != 0)
        return ctx.Fail("native return relative base");
    for (const auto& relocation : ctx.program.relocations) {
        if (relocation.call && relocation.target == ctx.active_entry) continue;
        if ((inplace_link && relocation.target > upper_link_setup && relocation.target < ctx.index &&
             relocation.output_index < ctx.program.result.source_instruction_offsets[upper_link_setup]) ||
            (inplace_link && relocation.target > ctx.active_entry && relocation.target < ctx.index &&
             relocation.output_index < ctx.program.result.source_instruction_offsets[ctx.active_entry]) ||
            relocation.target == ctx.index ||
            (relocation.target == ctx.index - 1 && (!inplace_link ||
             relocation.output_index < ctx.program.result.source_instruction_offsets[ctx.active_entry])))
            return ctx.Fail("native branch bypasses return linkage");
    }
    ctx.Emit(MaxwellOp::Ret);
    bool complete = true;
    for (u32 target : ctx.program.call_targets) complete &= target <= ctx.index;
    if (complete) return Outcome::Finished;
    return Outcome::Lowered;
}

// RET reads its return register Ra (checked against the call's link, not emitted); BREAK, WARPSYNC and CALL name no
// vector register (CALL's link is found in the instructions before it).
inline constexpr RegisterOperand ReturnRegisters[]{Src(24)};

inline constexpr std::array ControlScopeHandlers{
    HandlerEntry{.opcode = 0x942, .handler = &LowerBreak, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x948, .handler = &LowerWarpSync, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x944, .handler = &LowerCall, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x950, .handler = &LowerReturn, .registers = Declare(ReturnRegisters)},
};

} // namespace Shader::Ampere::Lowering

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The flow helpers of the native lowering (native-shader-gaps.md S16.2, S16.10): the questions the barrier, call and
// return forms of lower_to_maxwell.h ask about the native program around them (does the instruction at `at` branch to a
// target, does a branch reach a join through a path nothing else enters, does an instruction write a call link, can
// control enter a range from outside), and the scan before the loop that finds the scopes a BREAK cancels into
// (Program::cancellation_parent_scopes). Moved as they were from lambdas of LowerToMaxwellPass; they read only the
// native code, never the lowered result.
#pragma once

#include <span>
#include <vector>
#include "common/common_types.h"
#include "shader_recompiler/frontend/ampere/instruction.h"
#include "shader_recompiler/frontend/ampere/lowering/context.h"

namespace Shader::Ampere::Lowering {

/// True when the instruction at `at` is BRA with guard `pred`, no second condition, to `destination` (a byte offset).
inline bool BranchesTo(std::span<const Instruction> code, u32 at, u32 pred, s64 destination) {
    if (at >= code.size()) return false;
    const auto& branch = code[at];
    return branch.words[0] == ((pred << 12) | 0x947) && branch.words[2] == 0x03800000 &&
           s64{at + 1} * 16 + static_cast<s32>(branch.words[1]) == destination;
}

// A branch at `at` (guard `pred`, no second condition) to straight-line code that reaches
// `join` by falling into it or through one unconditional branch to it, and that nothing else
// enters: the instruction before the code is an unconditional branch, and no other branch
// lands in it. For a cancellation, the canceled tokens then meet the join's SYNC exactly as
// when the branch goes to the join itself (a loop break in Donkey Kong Bananza's compute,
// @P0 BREAK B3; @P0 BRA to moves and a BRA to BSYNC B2).
inline bool BranchesThroughExclusivePathTo(std::span<const Instruction> code, u32 at, u32 pred, s64 join) {
    if (at >= code.size() || join < 0 || join % 16 || static_cast<u64>(join / 16) >= code.size()) return false;
    const auto& branch = code[at];
    if (branch.words[0] != ((pred << 12) | 0x947) || branch.words[2] != 0x03800000) return false;
    const s64 target = s64{at + 1} * 16 + static_cast<s32>(branch.words[1]);
    if (target == join) return true;
    if (target <= 0 || target % 16 || target > join) return false;
    const auto unconditional = [](const Instruction& op) {
        return op.Bits(0, 12) == 0x947 && op.Bits(12, 4) == 7 && op.words[2] == 0x03800000;
    };
    const auto destination = [&](u32 where) {
        return s64{where + 1} * 16 + static_cast<s32>(code[where].words[1]);
    };
    if (!unconditional(code[target / 16 - 1])) return false;
    s64 end = join / 16; // the last instruction of the path (exclusive of the join itself)
    for (s64 k = target / 16; k < join / 16; ++k) {
        const u32 op = code[k].Bits(0, 12);
        const bool control = op == 0x947 || op == 0x945 || op == 0x941 || op == 0x942 || op == 0x944 ||
                             op == 0x948 || op == 0x949 || op == 0x94d || op == 0x950 || op == 0x958 ||
                             op == 0x95b;
        if (!control) continue;
        if (!unconditional(code[k]) || destination(static_cast<u32>(k)) != join) return false;
        end = k;
        break;
    }
    for (u32 other = 0; other < code.size(); ++other) {
        if (other == at || code[other].Bits(0, 12) != 0x947) continue;
        const u64 raw = code[other].words[1] | (u64{code[other].words[2] & 0x3ffff} << 32);
        const s64 landing = s64{other + 1} * 16 + (static_cast<s64>(raw << 14) >> 14);
        if (landing >= target && landing <= end * 16) return false;
    }
    return true;
}

/// True when `instruction` writes the register `link` (destination register range by opcode; compares, predicate
/// writes, branches and RET write none).
inline bool WritesLink(const Instruction& instruction, u32 link) {
    const u32 op = instruction.Bits(0, 12);
    if (op == 0x20c || op == 0x80c || op == 0xa0c || op == 0xc0c ||
        op == 0x20b || op == 0x80b || op == 0xa0b || op == 0x918 || op == 0x947 || op == 0x950) return false;
    const u32 destination = instruction.Bits(16, 8);
    const u32 count = op == 0x83b ? 4U : op == 0x23c || op == 0x225 || op == 0x625 || op == 0x311 ? 2U : 1U;
    return destination != 255 && link >= destination && link - destination < count;
}

// True when control can enter (first, last] from outside it: a branch, call or reconvergence
// target there, or a computed branch anywhere.
inline bool EnteredFromOutside(std::span<const Instruction> code, u32 first, u32 last) {
    for (u32 at = 0; at < code.size(); ++at) {
        const u32 op = code[at].Bits(0, 12);
        if (op == 0x949 || op == 0x958) return true;
        if (op != 0x947 && op != 0x945 && op != 0x944) continue;
        if (at > first && at <= last) continue;
        const auto& branch = code[at];
        const u64 raw = branch.words[1] | (u64{branch.words[2] & 0x3ffffU} << 32);
        s64 relative = op == 0x945 ? s64{static_cast<s32>(branch.words[1])} : (static_cast<s64>(raw << 14) >> 14);
        if (op == 0x947 && (branch.words[2] & ~0x3ffffU) == 0x0b800000U) relative &= ~s64{3};
        const s64 target = s64{at} * 16 + 16 + relative;
        if (target > s64{first} * 16 && target <= s64{last} * 16) return true;
    }
    return false;
}

/// With a BREAK in the program (has_barrier_break), the BSSY scopes a BREAK cancels into, by the parent's index.
inline void ScanCancellationParentScopes(Program& program) {
    if (!program.has_barrier_break) return;
    const std::span<const Instruction> code = program.code;
    std::vector<u32> scopes;
    for (u32 at = 0; at < code.size(); ++at) {
        const auto& op = code[at];
        if (op.Bits(0, 12) == 0x945) scopes.push_back(at);
        else if (op.Bits(0, 12) == 0x941 && !scopes.empty()) scopes.pop_back();
        else if (op.Bits(0, 12) == 0x942 && scopes.size() >= 2 && at + 1 < code.size()) {
            const auto& inner = code[scopes.back()];
            const u32 parent_index = scopes[scopes.size() - 2];
            const auto& parent = code[parent_index];
            const s64 join = s64{parent_index} * 16 + static_cast<s32>(parent.words[1]);
            const s64 inner_join = s64{scopes.back()} * 16 + static_cast<s32>(inner.words[1]);
            const u32 pred = op.Bits(12, 4);
            const bool split_exit = (pred & 7) != 7 &&
                BranchesTo(code, at + 1, pred ^ 8U, inner_join) && BranchesTo(code, at + 2, 7, join);
            if (op.Bits(16, 4) == inner.Bits(16, 4) &&
                (BranchesThroughExclusivePathTo(code, at + 1, pred, join) || split_exit))
                program.cancellation_parent_scopes.push_back(parent_index);
        }
    }
}

} // namespace Shader::Ampere::Lowering

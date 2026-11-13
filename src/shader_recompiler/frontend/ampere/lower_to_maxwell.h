// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// Encoding reference: Mesa NAK sm70_encode.rs (MIT), Copyright 2022 Collabora, Ltd.
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdlib>
#include <string>
#include <span>
#include <set>
#include <optional>
#include <string_view>
#include <vector>
#include "common/common_types.h"
#include "shader_recompiler/frontend/ampere/instruction.h"
#include "shader_recompiler/frontend/ampere/lowering/encodings.h"
#include "shader_recompiler/frontend/ampere/lowering/registers.h"
#include "shader_recompiler/frontend/ampere/register_pressure.h"

namespace Shader::Ampere {

/// How BSSY, BSYNC and BREAK are lowered (native-shader-gaps.md S15.16 and S15.22). Tokens: as Maxwell SSY/PBK/SYNC/BRK,
/// with the proofs that keep the Maxwell flow stack consistent. NoOp: as nothing, the native pairing still checked; only
/// for a program the token mode refused at a barrier, under the policy barrier_noop_fallback (a declared mitigation:
/// the lanes' reconvergence there is not proven).
enum class BarrierMode : u8 { Tokens, NoOp };

struct LoweredProgram {
    std::vector<u64> instructions;
    std::vector<u32> source_instruction_offsets;
    u32 source_size{};
    u32 required_texture_buffer = ~0U;
    /// The lowest register of the extended uniform bank (UR16..UR62) that the lowering touched below its reserve, ~0 when
    /// none. LowerToMaxwell retries with it as the reserve (S5); a result that still carries it was not retried.
    u32 uniform_floor_needed = ~0U;
    u32 error_offset{};
    std::string_view error;
    /// FSWZADD 0xeb forms lowered as a negated table entry (native-shader-gaps.md S15.7, a declared mitigation).
    u32 relaxed_swizzled_moves{};
    /// The mode the result comes from; with NoOp, the BSSY/BSYNC/BREAK dropped and full-mask WARPSYNC lowered as a
    /// memory barrier (barrier_noops), and the token mode's refusal that opened it.
    BarrierMode barrier_mode = BarrierMode::Tokens;
    u32 barrier_noops{};
    std::string_view token_refusal;
    u32 token_refusal_offset{};

    explicit operator bool() const { return error.empty(); }
};

// Lower only operations whose semantics are representable by the existing
// Maxwell frontend. These are new instructions, not reinterpretations of the
// native bytes. Scheduling/control words are added by the environment adapter.
// geometry: the program is a geometry shader (OUT, LEPC, the exit stub and ISBERD are accepted);
// native_code_address is the GPU address of its first instruction, for LEPC.
// uniform_floor: the lowest register of the extended uniform bank the reserve must cover (216: none known).
inline LoweredProgram LowerToMaxwellPass(std::span<const Instruction> code, std::span<const u32> verified_traps,
                                         bool allow_register_spills, bool geometry, u64 native_code_address,
                                         u32 uniform_floor, BarrierMode barrier_mode = BarrierMode::Tokens) {
    LoweredProgram result;
    result.barrier_mode = barrier_mode;
    const bool barrier_noop = barrier_mode == BarrierMode::NoOp;
    struct Relocation { u32 output_index; s64 target; bool call = false; u32 output_target = ~0U; };
    std::vector<Relocation> relocations;
    std::vector<u32> barrier_tokens;
    std::vector<bool> barrier_sync_scopes;
    std::vector<u32> cancellation_parent_scopes;
    std::vector<s64> barrier_targets;
    std::vector<u32> validated_barrier_cancellations;
    std::vector<u32> noop_scopes; // NoOp mode: the native BSSY tokens open, for the pairing checks
    s64 last_outer_sync_target = -1;
    u32 last_outer_sync_token = ~0U;
    const bool has_barrier_break = !barrier_noop && std::any_of(code.begin(), code.end(), [](const auto& instruction) {
        return instruction.Bits(0, 12) == 0x942;
    });
    const bool has_indirect_branch = std::any_of(code.begin(), code.end(), [](const auto& instruction) {
        const u32 op = instruction.Bits(0, 12);
        return op == 0x949 || op == 0x958;
    });
    std::vector<u32> call_targets;
    std::vector<u32> call_links;
    bool main_exited = false;
    bool uses_uniform_bank = false;
    bool uses_extended_uniform_bank = false;
    u32 lowest_extended_register = uniform_floor; // lowest R that a named UR16..UR62 maps to (see uniform_register)
    std::array<bool, 16> used_low_uniform{};
    const auto extended_uniform = [&](u32 reg) {
        if (reg < used_low_uniform.size()) used_low_uniform[reg] = true;
        const bool extended = reg >= 16 && reg < 63;
        if (extended) lowest_extended_register = std::min(lowest_extended_register, UniformBankBase - (reg / 16) * 16 + reg % 16);
        return extended;
    };
    for (const auto& instruction : code) {
        const u32 op = instruction.Bits(0, 12);
        const bool uniform_destination = op == 0x291 || op == 0x2be || op == 0x896 || op == 0x883 || op == 0x2a4 || op == 0x4a4 || op == 0x8a4 || op == 0x290 || op == 0x890 ||
            op == 0x891 || op == 0x892 || op == 0x899 || op == 0x882 || op == 0xc82 || op == 0x2bd || op == 0x3c4 ||
            op == 0x3c2 || op == 0x886 || op == 0xab9 || op == 0xabb || op == 0x9c3 || op == 0x287 || op == 0x887 ||
            op == 0x292 || op == 0x299 || op == 0x2a5 || op == 0x8a5 || op == 0x499 || op == 0x2bf;
        if (uniform_destination) uses_extended_uniform_bank |= extended_uniform(instruction.Bits(16, 8));
        switch (op) {
        case 0x291: case 0x2a4: case 0x290: case 0x292: case 0x299: // [merge-ulop3]
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(32, 8));
            [[fallthrough]];
        case 0x8a4: case 0x4a4: case 0x890: case 0x891: case 0x892: case 0x899: case 0x499:
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(24, 8)) || extended_uniform(instruction.Bits(64, 8));
            break;
        case 0x2be: case 0x2bf:
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(32, 8));
            break;
        case 0x2a5: // UIMAD.WIDE.U32: pairs at d and c, single sources at a and b.
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(16, 8) + 1);
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(24, 8));
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(32, 8));
            if (instruction.Bits(64, 8) != 63) {
                uses_extended_uniform_bank |= extended_uniform(instruction.Bits(64, 8));
                uses_extended_uniform_bank |= extended_uniform(instruction.Bits(64, 8) + 1);
            }
            break;
        case 0x8a5: // UIMAD.WIDE.U32 with an immediate: pairs at d and c, single source at a (the multiplier is the immediate).
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(16, 8) + 1);
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(24, 8));
            if (instruction.Bits(64, 8) != 63) {
                uses_extended_uniform_bank |= extended_uniform(instruction.Bits(64, 8));
                uses_extended_uniform_bank |= extended_uniform(instruction.Bits(64, 8) + 1);
            }
            break;
        case 0x896: case 0x526:
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(24, 8));
            break;
        case 0x984:
            if (instruction.Bits(91, 1)) uses_extended_uniform_bank |= extended_uniform(instruction.Bits(32, 8));
            break;
        case 0x988:
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(64, 8));
            break;
        case 0x98e:
            if (instruction.Bits(91, 1)) {
                uses_extended_uniform_bank |= extended_uniform(instruction.Bits(64, 8));
                uses_extended_uniform_bank |= extended_uniform(instruction.Bits(64, 8) + 1);
            }
            break;
        case 0x28c: case 0x287:
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(32, 8));
            [[fallthrough]];
        case 0x88c: case 0x887: case 0x958: case 0xabb:
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(24, 8));
            break;
        case 0xc07: case 0xc09: case 0xd05: case 0xc0a: case 0xc0b: case 0xc0c: case 0xc10: case 0xc11: case 0xc12: case 0xc13: case 0xc17: case 0xc20: case 0xc24:
        case 0xc45: case 0xd08: case 0xc82: case 0xc02: case 0xd00: case 0xd09: case 0xe21: case 0xe23:
        case 0xe24: case 0xc23: case 0x2bd:
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(32, 8));
            break;
        case 0xf60: case 0xf63: case 0xf66: // [merge-uniform-tex]
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(40, 6));
            break;
        case 0x981:
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(32, 6));
            break;
        case 0x986: case 0x9a8: case 0xfae:
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(64, 6));
            break;
        case 0x83b:
            if (instruction.Bits(91, 1)) uses_extended_uniform_bank |= extended_uniform(instruction.Bits(32, 8));
            break;
        default: break;
        }
        uses_uniform_bank |= op == 0x499 || op == 0x2bf; // S15.63 item 2 (Fritchii 4f5c531)
        uses_uniform_bank |= op == 0xc07; // S16: SEL with a uniform second source (Fritchii 4f5c531)
        uses_uniform_bank |= op == 0xf60 || op == 0xf63 || op == 0xf66 || op == 0xd08 || (op == 0x83b && instruction.Bits(91, 1)) || op == 0x2be || op == 0x526 || op == 0x988 || (op == 0x984 && instruction.Bits(91, 1)) || op == 0xc11 || op == 0x883 || (op == 0x98e && instruction.Bits(91, 1)) || op == 0x291 || op == 0x896 || op == 0x892 || op == 0x89c || op == 0x3c4 || op == 0x2bd || op == 0xc10 || op == 0xc0a || op == 0xc0b || op == 0xc0c || op == 0x986 || op == 0x981 || op == 0x9a8 || op == 0xc12 || op == 0xc13 || op == 0xc17 || op == 0xe24 || op == 0xc24 || op == 0xd00 || op == 0xd09 || op == 0x9c3 || op == 0xc45 || op == 0x2a4 || op == 0x4a4 || op == 0x8a4 || op == 0x891 || op == 0x890 || op == 0x290 || op == 0x28c || op == 0x88c || op == 0x287 || op == 0x887 || op == 0x958 || op == 0xab9 || op == 0xabb || op == 0x899 || op == 0xc20 || op == 0xe21 || op == 0xc23 || op == 0xe23 || op == 0xc02 || op == 0x292 || op == 0x299 ||
                             op == 0xc09 || op == 0xd05 || op == 0x2a5 || op == 0x8a5 || op == 0x886 || op == 0x3c2 || op == 0xc82 || op == 0x882 || (op == 0x81c && instruction.Bits(67, 1));
    }
    const bool uses_async_copy = std::any_of(code.begin(), code.end(), [](const auto& instruction) {
        return instruction.Bits(0, 12) == 0xfae;
    });
    const bool uses_matrix = std::any_of(code.begin(), code.end(), [](const auto& instruction) {
        return instruction.Bits(0, 12) == 0x83b || instruction.Bits(0, 12) == 0x23c || instruction.Bits(0, 12) == 0x23a;
    });
    const bool uses_signed_wide = std::any_of(code.begin(), code.end(), [](const auto& instruction) {
        const u32 op = instruction.Bits(0, 12);
        return (op == 0x225 || op == 0x227 || op == 0x625 || op == 0x825) && instruction.Bits(73, 1);
    });
    const u32 first_uniform = static_cast<u32>(std::find(used_low_uniform.begin(), used_low_uniform.end(), true) - used_low_uniform.begin());
    // UR16..UR62 sit just below UR0 (R216): UR16..31 in R200..215, UR32..47 in R184..199, UR48..62 in R168..183. A program
    // reserves down to the lowest register that one of its extended uniforms maps to (R168 only when it names UR48 or
    // above), not the whole R168..215 range as before (S5): a native register below that needs no shadow copy.
    const u32 register_limit = uses_uniform_bank ? (uses_extended_uniform_bank || lowest_extended_register < UniformBankBase ? lowest_extended_register : std::min(SavedVectorPredicates, UniformBankBase + first_uniform)) :
        uses_async_copy || uses_matrix || uses_signed_wide ? ExtendedScratch0 : ScratchA;
    const u32 reserved_register = allow_register_spills ? register_limit & ~3U : register_limit;
    const auto address_of = [](u32 index) { return 0x50U + index * 8 + ((index + 1) / 3) * 8; };
    const auto fail = [&](u32 index, std::string_view reason) {
        result.instructions.clear();
        result.source_instruction_offsets.clear();
        result.error_offset = index * sizeof(Instruction);
        result.error = reason;
        return result;
    };
    const auto finish = [&](u32 index) {
        for (const auto& relocation : relocations) {
            if (relocation.target > index) return fail(index, "native branch or call leaves captured program");
            const u32 target = relocation.output_target != ~0U ? relocation.output_target :
                result.source_instruction_offsets[static_cast<size_t>(relocation.target)];
            const s64 relative = s64{address_of(target)} - address_of(relocation.output_index) - 8;
            if (relative < -0x800000 || relative > 0x7fffff) return fail(index, "lowered branch distance");
            result.instructions[relocation.output_index] |= (static_cast<u64>(relative) & 0xffffff) << 20;
        }
        result.source_size = (index + 1) * sizeof(Instruction);
        return result;
    };
    if (code.empty() || code.size() > 65536) return fail(0, "invalid native program size");
    const auto branches_to = [&](u32 at, u32 pred, s64 destination) {
        if (at >= code.size()) return false;
        const auto& branch = code[at];
        return branch.words[0] == ((pred << 12) | 0x947) && branch.words[2] == 0x03800000 &&
               s64{at + 1} * 16 + static_cast<s32>(branch.words[1]) == destination;
    };
    // A branch at `at` (guard `pred`, no second condition) to straight-line code that reaches
    // `join` by falling into it or through one unconditional branch to it, and that nothing else
    // enters: the instruction before the code is an unconditional branch, and no other branch
    // lands in it. For a cancellation, the canceled tokens then meet the join's SYNC exactly as
    // when the branch goes to the join itself (a loop break in Donkey Kong Bananza's compute,
    // @P0 BREAK B3; @P0 BRA to moves and a BRA to BSYNC B2).
    const auto branches_through_exclusive_path_to = [&](u32 at, u32 pred, s64 join) {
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
    };
    if (has_barrier_break) {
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
                    branches_to(at + 1, pred ^ 8U, inner_join) && branches_to(at + 2, 7, join);
                if (op.Bits(16, 4) == inner.Bits(16, 4) &&
                    (branches_through_exclusive_path_to(at + 1, pred, join) || split_exit))
                    cancellation_parent_scopes.push_back(parent_index);
            }
        }
    }
    const auto writes_link = [](const Instruction& instruction, u32 link) {
        const u32 op = instruction.Bits(0, 12);
        if (op == 0x20c || op == 0x80c || op == 0xa0c || op == 0xc0c ||
            op == 0x20b || op == 0x80b || op == 0xa0b || op == 0x918 || op == 0x947 || op == 0x950) return false;
        const u32 destination = instruction.Bits(16, 8);
        const u32 count = op == 0x83b ? 4U : op == 0x23c || op == 0x225 || op == 0x625 || op == 0x311 ? 2U : 1U;
        return destination != 255 && link >= destination && link - destination < count;
    };
    // True when control can enter (first, last] from outside it: a branch, call or reconvergence
    // target there, or a computed branch anywhere.
    const auto entered_from_outside = [&](u32 first, u32 last) {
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
    };
    for (u32 index = 0; index < code.size(); ++index) {
        auto insn = code[index];
        result.source_instruction_offsets.push_back(static_cast<u32>(result.instructions.size()));
        u32 opcode = insn.Bits(0, 12);
        const u32 original_opcode = opcode;
        std::optional<u32> active_link;
        u32 active_entry = 0;
        if (main_exited) {
            for (size_t call = 0; call < call_targets.size(); ++call) {
                if (call_targets[call] <= index && call_targets[call] >= active_entry) {
                    active_entry = call_targets[call];
                    active_link = call_links[call];
                }
            }
            if (active_link && writes_link(insn, *active_link))
                return fail(index, "native callee overwrites link register");
        }
        // Scratch values and emulated uniform state occupy reserved high GPRs.
        // Reject native accesses that could alias that state.
        RegisterPressure pressure{insn};
        bool requires_shadow = false;
        for (u32 bit : {16U, 24U, 32U, 64U}) {
            // Bits 32-39 name a register in the register forms and in these: TEX (0xb60, 0xb66), TXD's gradients
            // (0xb6c), and the data operand of the stores, STG (0x986), STS through a uniform address (0x988),
            // ISBEWR (0x927), ATOMG (0x9a8) and RED (0x98e). Each has its operand 32 in PrepareRegisterPressure, so a
            // reserved register there is shadowed. Without this, the ISBEWR of an Ocarina mesh program stored the
            // lowering's own scratch, saved predicates or uniform mirror as an attribute (NaN at the cabin door).
            // Origin: Frizti/Fritchii b328477840 ("shader: shadow ISBEWR data registers (Ocarina door NaN)"), list as
            // in fritchii-v5.8.4 4f5c531 minus the opcodes this lowering does not accept (0xf6c, 0x987, 0x59f) and
            // 0xf66, which refuses a reserved source itself (docs/native-shader-gaps.md S16.21).
            if (bit == 32 && insn.Bits(9, 3) != 1 && opcode != 0xb60 && opcode != 0xb66 && opcode != 0xb6c &&
                opcode != 0x986 && opcode != 0x988 && opcode != 0x927 && opcode != 0x9a8 && opcode != 0x98e) continue;
            const u32 reg = insn.Bits(bit, 8);
            if (reg >= reserved_register && reg < 255) requires_shadow = true;
        }
        if (requires_shadow) {
            if (!allow_register_spills) return fail(index, "native program uses lowering scratch registers");
            pressure = PrepareRegisterPressure(insn, reserved_register);
            if (!pressure.valid) return fail(index, "native register shadowing mode");
            insn = pressure.instruction;
            result.instructions.insert(result.instructions.end(), pressure.prefix.begin(), pressure.prefix.end());
        }
        // A uniform register the scan did not see is mapped below the reserved range, where it could alias a native
        // register. The pass notes it in result.uniform_floor_needed and refuses (uniform_outside_reserve); LowerToMaxwell
        // then runs again with that register inside the reserve, so a program the scan under-counted is lowered with the
        // right boundary instead of aliasing silently or being rejected.
        bool uniform_outside_reserve = false;
        const auto uniform_register = [&](u32 reg) -> u32 {
            if (reg < 16) return UniformBankBase + reg;
            if (reg < 63) {
                const u32 mapped = UniformBankBase - (reg / 16) * 16 + reg % 16;
                if (mapped < register_limit) {
                    uniform_outside_reserve = true;
                    result.uniform_floor_needed = std::min(result.uniform_floor_needed, mapped);
                }
                return mapped;
            }
            if (reg == 63) return 255;
            return ~0U;
        };
        // ULOP3 may write its (result != 0) to a uniform predicate UPn in bits 81-83 (Fritchii fritchii-v5.8.4 4f5c531,
        // uniform_output): the op then runs in the uniform predicate bank below, where UPn is P(6-n). Bit 80 (the
        // second, PAND-combined output) stays refused, as there. A uniform guard (bits 12-15) is swapped in as the
        // other uniform guards are (uniform_predication), or mapped with the bank when there is an output.
        if (opcode == 0x292 && (insn.Bits(40, 24) || insn.Bits(80, 1) ||
                                insn.Bits(87, 4) != 15 || !insn.Bits(91, 1)))
            return fail(index, "native uniform logic mode"); // [merge-ulop3]
        if (opcode == 0x291 || opcode == 0x2a4 || opcode == 0x4a4 || opcode == 0x8a4 || opcode == 0x891 || opcode == 0x892 || opcode == 0x890 || opcode == 0x290 || opcode == 0x292 || opcode == 0x8a5) {
            const u32 dst = uniform_register(insn.Bits(16, 8));
            const u32 a = uniform_register(insn.Bits(24, 8));
            const u32 c = uniform_register(insn.Bits(64, 8));
            if (dst == ~0U || a == ~0U || c == ~0U) return fail(index, "native uniform arithmetic register");
            // A uniform guard (UPn) would be read as a vector predicate by the wide multiply, as 0x2a5 refuses too.
            if (opcode == 0x8a5 && insn.Bits(12, 4) != 7) return fail(index, "native uniform wide multiply mode");
            insn.words[0] = (insn.words[0] & 0xffff) | (dst << 16) | (a << 24);
            insn.words[2] = (insn.words[2] & ~0x080000ffU) | c;
            if (opcode == 0x291 || opcode == 0x2a4 || opcode == 0x290 || opcode == 0x292) {
                const u32 b = uniform_register(insn.Bits(32, 8));
                if (b == ~0U) return fail(index, "native uniform arithmetic second register");
                insn.words[1] = (insn.words[1] & ~0xffU) | b;
            }
            opcode = opcode == 0x291 ? 0x211 : opcode == 0x2a4 ? 0x224 : opcode == 0x4a4 ? 0x424 /* IMAD Rd = Ra * R@64 + imm: the 0x4 form puts the immediate in the addend, the 0x8 form in the multiplier */ : opcode == 0x8a4 ? 0x824 : opcode == 0x891 ? 0x811 : opcode == 0x892 ? 0x812 : opcode == 0x890 ? 0x810 : opcode == 0x292 ? 0x212 : opcode == 0x8a5 ? 0x825 : 0x210;
        }
        const bool uniform_predicate_bank = original_opcode == 0x290 || original_opcode == 0x890 || original_opcode == 0x892 ||
            (original_opcode == 0x292 && insn.Bits(81, 3) != 7);
        if (uniform_predicate_bank) {
            const auto map = [](u32 code) { return ((code & 7) == 7 ? 7U : 6U - (code & 7)) | (code & 8); };
            const u32 execution = map(insn.Bits(12, 4));
            insn.words[0] = (insn.words[0] & ~0xf000U) | (execution << 12);
            const u32 first = map(insn.Bits(81, 3));
            const u32 carry_a = map(insn.Bits(87, 4));
            if (original_opcode == 0x892 || original_opcode == 0x292) {
                insn.words[2] = (insn.words[2] & ~((7U << 17) | (15U << 23))) |
                    (first << 17) | (carry_a << 23);
            } else {
                const u32 second = map(insn.Bits(84, 3)), carry_b = map(insn.Bits(77, 4));
                insn.words[2] = (insn.words[2] & ~((7U << 17) | (7U << 20) | (15U << 23) | (15U << 13))) |
                    (first << 17) | (second << 20) | (carry_a << 23) | (carry_b << 13);
            }
        }
        const bool uniform_predication = !uniform_predicate_bank && (opcode == 0x899 || opcode == 0xabb || opcode == 0xab9 || opcode == 0xc82 || opcode == 0x882 ||
            original_opcode == 0x291 || original_opcode == 0x2a4 || original_opcode == 0x4a4 || original_opcode == 0x8a4 || original_opcode == 0x891 || original_opcode == 0x890 || original_opcode == 0x290 ||
            original_opcode == 0x292);
        const u32 native_predicate = insn.Bits(12, 4);
        const bool guarded_uniform = uniform_predication && native_predicate != 7;
        if (guarded_uniform && (native_predicate & 7) == 7)
            return fail(index, "native inverted uniform true predicate");
        u64 predicate = u64{guarded_uniform ? ((native_predicate & 8) | 6) : native_predicate} << 16;
        const u64 dest = insn.Bits(16, 8);
        const auto base = [&](u64 opcode_bits) { return opcode_bits | predicate | dest; };
        const auto cbuf = [&]() -> u64 {
            return (u64{insn.Bits(38, 16) / 4} << 20) | (u64{insn.Bits(54, 5)} << 34);
        };
        const auto valid_cbuf = [&] {
            return !insn.Bits(91, 1) &&
                   (insn.Bits(38, 16) % 4) == 0;
        };
        std::string_view operand_error;
        const auto emit = [&](u64 word) { result.instructions.push_back(word); };
        const auto save_predicate = [&] {
            emit(MaxwellOp::P2RImmediatePt | SavedGuardPredicate | (u64{255} << 8) | (u64{0x40} << 20));
        };
        const auto restore_predicate = [&] {
            emit(MaxwellOp::R2PImmediatePt | (u64{SavedGuardPredicate} << 8) | (u64{0x40} << 20));
        };
        if (uniform_predicate_bank) {
            emit(MaxwellOp::P2RImmediatePt | SavedVectorPredicates | (u64{255} << 8) | (u64{0x7f} << 20));
            emit(MaxwellOp::R2PImmediatePt | (u64{UniformPredicates} << 8) | (u64{0x7f} << 20));
        }
        if (guarded_uniform) {
            save_predicate();
            emit(MaxwellOp::ShrImmediatePt | ScratchA | (u64{UniformPredicates} << 8) |
                 (u64{6 - (native_predicate & 7)} << 20));
            emit(MaxwellOp::ShlImmediatePt | ScratchA | (u64{ScratchA} << 8) | (u64{6} << 20));
            emit(MaxwellOp::R2PImmediatePt | (u64{ScratchA} << 8) | (u64{0x40} << 20));
        }
        const auto mov_imm = [&](u32 reg, u32 value) {
            emit(MaxwellOp::Mov32Immediate | predicate | reg | (u64{15} << 12) | (u64{value} << 20));
        };
        // SHF.R.U64 with the low word of the funnel as the result: (high:low) >> shift, for any shift amount, in seven
        // Maxwell instructions: (low >> shift) | (high << (32 - shift)) | (high >> (shift - 32)), where a Maxwell SHR
        // or SHL by 32 or more (unsigned, so a negative amount too) gives 0. Ported from Frizti/Fritchii
        // fritchii-v5.8.4 4f5c531 (right_shift_u64_low; S15.58 item 2). It writes ScratchA and ScratchB before its
        // last read of `low`, `high` and `shift`, so none of them may be a scratch register (the reserve keeps native
        // operands out; the uniform form passes its immediate in ScratchC); `target` is written last and may be any.
        const auto right_shift_u64_low = [&](u32 target, u32 low, u32 high, u32 shift) {
            mov_imm(ScratchA, 32);
            emit(MaxwellOp::IAddRegister | predicate | ScratchB | (u64{ScratchA} << 8) | (u64{shift} << 20) |
                 (u64{1} << 48)); // 32 - shift
            emit(MaxwellOp::ShrRegister | predicate | ScratchA | (u64{low} << 8) | (u64{shift} << 20));
            emit(MaxwellOp::ShlRegister | predicate | ScratchB | (u64{high} << 8) | (u64{ScratchB} << 20));
            emit(MaxwellOp::LopRegister | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) |
                 (u64{1} << 41) | (u64{7} << 48)); // OR
            emit(MaxwellOp::IAdd32Immediate | predicate | ScratchB | (u64{shift} << 8) |
                 (u64{0xffffffe0U} << 20)); // shift - 32
            emit(MaxwellOp::ShrRegister | predicate | ScratchB | (u64{high} << 8) | (u64{ScratchB} << 20));
            emit(MaxwellOp::LopRegister | predicate | target | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) |
                 (u64{1} << 41) | (u64{7} << 48)); // OR
        };
        const auto transpose_matrix = [&](u32 target, u32 source) {
            // Each lane owns two adjacent b16 elements of an 8x8 row-major matrix.
            emit(MaxwellOp::S2R | predicate | ExtendedScratch4);
            emit(MaxwellOp::Lop32Immediate | predicate | ExtendedScratch5 | (u64{ExtendedScratch4} << 8) | (u64{3} << 20));
            emit(MaxwellOp::ShlImmediate | predicate | ExtendedScratch5 | (u64{ExtendedScratch5} << 8) | (u64{3} << 20));
            emit(MaxwellOp::ShrImmediate | predicate | ExtendedScratch6 | (u64{ExtendedScratch4} << 8) | (u64{3} << 20));
            emit(MaxwellOp::IAddRegister | predicate | ExtendedScratch5 | (u64{ExtendedScratch5} << 8) | (u64{ExtendedScratch6} << 20));
            emit(MaxwellOp::Lop32Immediate | predicate | ExtendedScratch6 | (u64{ExtendedScratch4} << 8) | (u64{4} << 20));
            emit(MaxwellOp::ShlImmediate | predicate | ExtendedScratch6 | (u64{ExtendedScratch6} << 8) | (u64{2} << 20));
            for (u32 half = 0; half < 2; ++half) {
                emit(MaxwellOp::Shfl | predicate | (ScratchA + half) | (u64{source} << 8) |
                     (u64{ExtendedScratch5} << 20) | (u64{1} << 29) | (u64{0x1f} << 34) | (u64{7} << 48));
                emit(MaxwellOp::ShrRegister | predicate | (ScratchA + half) |
                     (u64{ScratchA + half} << 8) | (u64{ExtendedScratch6} << 20));
                emit(MaxwellOp::Lop32Immediate | predicate | (ScratchA + half) |
                     (u64{ScratchA + half} << 8) | (u64{0xffff} << 20));
                if (!half) {
                    mov_imm(ExtendedScratch7, 4);
                    emit(MaxwellOp::IAddRegister | predicate | ExtendedScratch5 | (u64{ExtendedScratch5} << 8) | (u64{ExtendedScratch7} << 20));
                }
            }
            emit(MaxwellOp::ShlImmediate | predicate | ScratchB | (u64{ScratchB} << 8) | (u64{16} << 20));
            emit(MaxwellOp::LopRegister | predicate | target | (u64{ScratchA} << 8) |
                 (u64{ScratchB} << 20) | (u64{1} << 41) | (u64{7} << 48));
        };
        const auto materialize = [&](u32 kind, u32 reg, u32 scratch, bool absolute, bool negate) -> u32 {
            if (kind == 3) {
                reg = uniform_register(reg);
                if (reg == ~0U) { operand_error = "native uniform source register"; return 255; }
            } else if (kind == 1) {
                mov_imm(scratch, insn.words[1]);
                reg = scratch;
            } else if (kind == 2) {
                if (!valid_cbuf()) { operand_error = "native constant buffer address"; return 255; }
                emit(MaxwellOp::MovCbuf | predicate | scratch | (u64{15} << 39) | cbuf());
                reg = scratch;
            }
            if (absolute || negate) {
                if (reg != scratch) emit(MaxwellOp::MovRegister | predicate | scratch | (u64{reg} << 20) | (u64{15} << 39));
                if (absolute) emit(MaxwellOp::Lop32Immediate | predicate | scratch | (u64{scratch} << 8) | (u64{0x7fffffff} << 20));
                if (negate) emit(MaxwellOp::Lop32Immediate | predicate | scratch | (u64{scratch} << 8) | (u64{0x80000000} << 20) | (u64{2} << 53));
                reg = scratch;
            }
            return reg;
        };
        const auto operand = [&](u32 which, bool floating = true) -> u32 {
            const u32 form = insn.Bits(9, 3);
            u32 reg{}, kind{}, abs{}, neg{};
            if (which == 0) {
                reg = insn.Bits(24, 8); abs = insn.Bits(73, 1); neg = insn.Bits(72, 1);
            } else {
                if (form != 1 && form != 2 && form != 3 && form != 4 && form != 5 && form != 6 && form != 7) {
                    operand_error = "native ALU source form"; return 255;
                }
                const bool wide = which == 1 ? (form == 4 || form == 5 || form == 6) : (form == 2 || form == 3 || form == 7);
                if (wide) {
                    kind = form == 6 || form == 7 ? 3 : (form == 4 || form == 2) ? 1 : 2;
                    if (kind == 3) reg = insn.Bits(32, 8);
                    if (kind == 2 || kind == 3) { abs = insn.Bits(62, 1); neg = insn.Bits(63, 1); }
                } else {
                    const bool upper = which == 1 ? (form == 2 || form == 3 || form == 7) : true;
                    reg = insn.Bits(upper ? 64 : 32, 8);
                    abs = insn.Bits(upper ? 74 : 62, 1); neg = insn.Bits(upper ? 75 : 63, 1);
                }
            }
            return materialize(kind, reg, ScratchA + which, floating && abs, floating && neg);
        };
        struct HalfSource { u32 reg, swizzle; bool absolute, negate; };
        const auto half_source = [&](u32 which) -> HalfSource {
            if (which == 0) return {insn.Bits(24, 8), insn.Bits(74, 2),
                                    insn.Bits(73, 1) != 0, insn.Bits(72, 1) != 0};
            const u32 form = insn.Bits(9, 3);
            const bool wide = which == 1 ? (form == 4 || form == 5) : (form == 2 || form == 3);
            if (wide) {
                const bool immediate = form == 2 || form == 4;
                const u32 reg = materialize(immediate ? 1 : 2, 255, ScratchA + which, false, false);
                return {reg, immediate ? 0U : insn.Bits(60, 2),
                        !immediate && insn.Bits(62, 1), !immediate && insn.Bits(63, 1)};
            }
            const bool upper = which == 2 || form == 2 || form == 3;
            return {insn.Bits(upper ? 64 : 32, 8), insn.Bits(upper ? 81 : 60, 2),
                    insn.Bits(upper ? 83 : 62, 1) != 0, insn.Bits(upper ? 84 : 63, 1) != 0};
        };
        const auto extract_half = [&](HalfSource source, u32 lane, u32 target) {
            const bool high = source.swizzle == 3 || (source.swizzle == 0 && lane == 1);
            emit(MaxwellOp::F2FRegister | predicate | target | (u64{2} << 8) |
                 (u64{source.swizzle == 1 ? 2U : 1U} << 10) | (u64{source.reg} << 20) |
                 (u64{high} << 41) | (u64{source.negate} << 45) | (u64{source.absolute} << 49));
        };
        const auto xmad = [&](u32 target, u32 a, u32 b, u32 c, bool a_high,
                              bool b_high, u32 mode, bool immediate) {
            emit((immediate ? MaxwellOp::XmadImmediate : MaxwellOp::XmadRegister) |
                 predicate | target | (u64{a} << 8) |
                 (u64{immediate ? ((b >> (b_high ? 16 : 0)) & 0xffff) : b} << 20) |
                 (u64{!immediate && b_high} << 35) | (u64{c} << 39) |
                 (u64{mode} << 50) | (u64{a_high} << 53));
        };
        const auto multiply_low = [&](u32 a, u32 b, u32 c, bool immediate, u32 target = ~0U) {
            xmad(ScratchA, a, b, c, false, false, 0, immediate);
            xmad(ScratchB, a, b, 255, true, false, 0, immediate);
            xmad(ScratchB, a, b, ScratchB, false, true, 0, immediate);
            emit(MaxwellOp::IScaddRegister | predicate | (target == ~0U ? dest : u64{target}) | (u64{ScratchB} << 8) |
                 (u64{ScratchA} << 20) | (u64{16} << 39));
        };
        const auto multiply_high = [&](u32 a, u32 b, bool immediate, u32 target) {
            xmad(ScratchA, a, b, 255, false, false, 0, immediate);
            xmad(ScratchB, a, b, ScratchA, true, false, 2, immediate);
            xmad(ScratchA, a, b, ScratchB, false, true, 1, immediate);
            xmad(ScratchC, a, b, ScratchB, true, true, 2, immediate);
            emit(MaxwellOp::ShrImmediate | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{16} << 20));
            emit(MaxwellOp::IAddRegister | predicate | target | (u64{ScratchA} << 8) | (u64{ScratchC} << 20));
        };
        switch (opcode) {
        case 0x304: { // F2F.F16.F32, scalar round-to-nearest conversion.
            if (insn.words[2] != 0x00200800 || insn.Bits(24, 8) ||
                (insn.words[1] & ~0xc00000ffU))
                return fail(index, "native scalar float conversion mode");
            emit(base(MaxwellOp::F2FRegister) | (u64{1} << 8) | (u64{2} << 10) |
                 (u64{insn.Bits(32, 8)} << 20) | (u64{insn.Bits(62, 1)} << 49) |
                 (u64{insn.Bits(63, 1)} << 45));
            break;
        }
        case 0x23e: case 0xa3e: { // F2FP.PACK_AB / MERGE_C, round-to-nearest
            if (insn.Bits(62, 2) || insn.Bits(73, 5) || insn.Bits(79, 2) ||
                insn.Bits(81, 10) || insn.Bits(91, 1)) {
                return fail(index, "native float packing modifiers");
            }
            const bool merge = insn.Bits(78, 1);
            if (insn.Bits(72, 1)) return fail(index, "native float packing selector");
            const u32 a = merge ? operand(2, false) : operand(0, false);
            const u32 b = operand(1, false);
            // Canonical F2F writes the converted half in its low 16 bits.
            if (merge) {
                emit(MaxwellOp::MovRegister | predicate | ScratchA | (u64{a} << 20) | (u64{15} << 39));
            } else {
                emit(MaxwellOp::F2FRegister | predicate | ScratchA | (u64{1} << 8) |
                     (u64{2} << 10) | (u64{a} << 20));
            }
            emit(MaxwellOp::F2FRegister | predicate | ScratchB | (u64{1} << 8) |
                 (u64{2} << 10) | (u64{b} << 20));
            emit(base(MaxwellOp::IScaddRegister) | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) | (u64{16} << 39));
            break;
        }
        case 0x232: case 0x832: case 0xa32: { // HMUL2
            if (insn.Bits(78, 2) || insn.Bits(81, 10) || insn.Bits(91, 1))
                return fail(index, "native half multiply mode");
            const auto a = half_source(0), b = half_source(1);
            const u32 precision = insn.Bits(76, 1) ? 2 : insn.Bits(80, 1);
            emit(base(MaxwellOp::HMul2Register) | (u64{a.reg} << 8) | (u64{b.reg} << 20) |
                 (u64{b.swizzle} << 28) | (u64{b.absolute} << 30) | (u64{a.negate != b.negate} << 31) |
                 (u64{insn.Bits(77, 1)} << 32) | (u64{precision} << 39) |
                 (u64{a.absolute} << 44) | (u64{a.swizzle} << 47));
            break;
        }
        case 0x230: case 0x430: case 0x630: { // HADD2
            if (insn.Bits(76, 1) || insn.Bits(79, 1) || insn.Bits(81, 10) || insn.Bits(91, 1))
                return fail(index, "native half add mode");
            const auto a = half_source(0);
            const auto b = half_source(opcode == 0x230 ? 1 : 2);
            if (insn.Bits(78, 1)) {
                if (a.reg != 255 || !a.negate || a.absolute || a.swizzle != 0 ||
                    b.swizzle < 2 || insn.Bits(77, 1) || insn.Bits(80, 1))
                    return fail(index, "native float-output half add mode");
                extract_half(b, 0, static_cast<u32>(dest));
            } else {
                emit(base(MaxwellOp::HAdd2Register) | (u64{a.reg} << 8) | (u64{b.reg} << 20) |
                     (u64{b.swizzle} << 28) | (u64{b.absolute} << 30) | (u64{b.negate} << 31) |
                     (u64{insn.Bits(77, 1)} << 32) | (u64{insn.Bits(80, 1)} << 39) |
                     (u64{a.negate} << 43) | (u64{a.absolute} << 44) | (u64{a.swizzle} << 47));
            }
            break;
        }
        case 0x231: case 0x431: case 0x631: case 0x831: case 0xa31: { // HFMA2
            const bool relu = insn.Bits(79, 1) != 0;
            if (insn.Bits(78, 1) || insn.Bits(85, 1) || insn.Bits(91, 1) ||
                (relu ? insn.Bits(77, 1) != 0 : insn.Bits(87, 4) != 0))
                return fail(index, "native half fused multiply-add mode");
            if (relu && native_predicate != 7) {
                // Guard the whole expansion before its temporary P6 updates.
                relocations.push_back({static_cast<u32>(result.instructions.size()), index + 1});
                emit(MaxwellOp::Bra | (u64{native_predicate ^ 8U} << 16));
                predicate = u64{7} << 16;
            }
            auto a = half_source(0);
            auto b = half_source(1);
            const auto c = half_source(2);
            if (insn.Bits(86, 1)) { // H0_NH1: negate only the upper packed component.
                if (b.swizzle != 0 || b.absolute || b.reg >= 250)
                    return fail(index, "native half mixed-sign source mode");
                emit(MaxwellOp::Lop32Immediate | predicate | ScratchB | (u64{b.reg} << 8) |
                     (u64{0x80000000} << 20) | (u64{2} << 53));
                b.reg = ScratchB;
            }
            if (b.absolute || c.absolute || (a.absolute && a.reg >= 248))
                return fail(index, "native half fused multiply-add absolute source");
            if (a.absolute) {
                emit(MaxwellOp::Lop32Immediate | predicate | ScratchA | (u64{a.reg} << 8) |
                     (u64{a.swizzle == 1 ? 0x7fffffffU : 0x7fff7fffU} << 20));
                a.reg = ScratchA;
                a.absolute = false;
            }
            const u32 precision = insn.Bits(76, 1) ? 2 : insn.Bits(80, 1);
            emit(MaxwellOp::HFma2Register | predicate | (relu ? ScratchE : dest) | (u64{a.reg} << 8) | (u64{b.reg} << 20) |
                 (u64{b.swizzle} << 28) | (u64{c.negate} << 30) | (u64{a.negate != b.negate} << 31) |
                 (u64{insn.Bits(77, 1)} << 32) | (u64{c.swizzle} << 35) |
                 (u64{precision} << 37) | (u64{c.reg} << 39) | (u64{a.swizzle} << 47));
            if (relu) {
                // Clamp the rounded binary16 lanes, preserving positive infinity
                // and canonicalizing either sign of NaN without saturating to one.
                save_predicate();
                for (u32 lane = 0; lane < 2; ++lane) {
                    emit(MaxwellOp::ShrImmediatePt | ScratchB | (u64{ScratchE} << 8) | (u64{lane * 16} << 20));
                    emit(MaxwellOp::Lop32ImmediatePt | ScratchB | (u64{ScratchB} << 8) | (u64{0xffff} << 20));
                    emit(MaxwellOp::Lop32ImmediatePt | ScratchC | (u64{ScratchB} << 8) | (u64{0x7fff} << 20));
                    mov_imm(ScratchA, 0x7c00);
                    emit(MaxwellOp::ISetpRegisterPt | 7 | (u64{6} << 3) | (u64{ScratchA} << 8) |
                         (u64{ScratchC} << 20) | (u64{7} << 39) | (u64{1} << 49));
                    emit(MaxwellOp::ShrImmediatePt | ScratchC | (u64{ScratchB} << 8) | (u64{15} << 20));
                    mov_imm(ScratchA, 1);
                    emit(MaxwellOp::IAddRegisterPt | ScratchC | (u64{ScratchC} << 8) | (u64{ScratchA} << 20) | (u64{1} << 48));
                    emit(MaxwellOp::LopRegisterPt | ScratchB | (u64{ScratchB} << 8) | (u64{ScratchC} << 20) | (u64{7} << 48));
                    mov_imm(ScratchA, 0x7fff);
                    emit(MaxwellOp::SelRegisterPt | ScratchB | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) | (u64{6} << 39));
                    if (lane == 0) {
                        emit(base(MaxwellOp::MovRegister) | (u64{ScratchB} << 20) | (u64{15} << 39));
                    } else {
                        emit(MaxwellOp::ShlImmediatePt | ScratchB | (u64{ScratchB} << 8) | (u64{16} << 20));
                        emit(base(MaxwellOp::LopRegister) | (dest << 8) | (u64{ScratchB} << 20) |
                             (u64{1} << 41) | (u64{7} << 48));
                    }
                }
                restore_predicate();
                if (insn.Bits(87, 4) != 7)
                    emit(base(MaxwellOp::SelRegister) | (dest << 8) | (u64{ScratchE} << 20) |
                         (u64{insn.Bits(87, 4)} << 39));
            }
            break;
        }
        case 0x234: { // HSETP2, register B (from Eglantine): B swizzle 60-61, abs 62, neg 63;
                      // A swizzle 74-75 (neg 72, abs 73), combine 69-70, H_AND 71,
                      // compare 76-79, FTZ 80, P/Q 81-86, input predicate 87-90.
            if ((insn.words[1] & 0x0fffff00U) || insn.Bits(64, 5))
                return fail(index, "native half comparison mode");
            emit(MaxwellOp::HSetp2Register | predicate | insn.Bits(84, 3) | (u64{insn.Bits(81, 3)} << 3) |
                 (u64{insn.Bits(80, 1)} << 6) | (u64{insn.Bits(24, 8)} << 8) |
                 (u64{insn.Bits(32, 8)} << 20) | (u64{insn.Bits(60, 2)} << 28) |
                 (u64{insn.Bits(62, 1)} << 30) | (u64{insn.Bits(63, 1)} << 31) |
                 (u64{insn.Bits(76, 4)} << 35) | (u64{insn.Bits(87, 3)} << 39) |
                 (u64{insn.Bits(90, 1)} << 42) | (u64{insn.Bits(72, 1)} << 43) |
                 (u64{insn.Bits(73, 1)} << 44) | (u64{insn.Bits(69, 2)} << 45) |
                 (u64{insn.Bits(74, 2)} << 47) | (u64{insn.Bits(71, 1)} << 49));
            break;
        }
        case 0x434: { // HSETP2.<compare>.AND, packed immediate and independent half predicates.
            // The compare (76-79), the combining predicate (87-90, negated by 90), the combine operation (69-70), H_AND (71)
            // use Maxwell's numbering, as in the register form above; bits 64-68, A's negate/abs (72-73), FTZ (80)
            // and everything above bit 90 stay zero.
            if (insn.Bits(16, 8) || (insn.words[2] & ~0x07fefce0U) ||
                (insn.Bits(74, 2) != 0 && insn.Bits(74, 2) != 2))
                return fail(index, "native packed half predicate mode");
            const auto a = half_source(0), b = half_source(2);
            emit(MaxwellOp::HSetp2Register | predicate | (u64{insn.Bits(81, 3)} << 3) |
                 insn.Bits(84, 3) | (u64{a.reg} << 8) | (u64{b.reg} << 20) |
                 (u64{insn.Bits(76, 4)} << 35) | (u64{insn.Bits(87, 3)} << 39) | (u64{insn.Bits(90, 1)} << 42) |
                 (u64{insn.Bits(69, 2)} << 45) | (u64{a.swizzle} << 47) | (u64{insn.Bits(71, 1)} << 49));
            break;
        }
        case 0x233: case 0x433: case 0x633: { // HSET2, packed half comparisons and predicate combination.
            const u32 combine = insn.Bits(69, 2);
            if (insn.Bits(64, 5) || combine > 2 || insn.Bits(81, 6) || insn.Bits(91, 1) ||
                (opcode == 0x233 && (insn.words[1] & 0x0fffff00U)))
                return fail(index, "native packed half comparison mode");
            const auto a = half_source(0), b = half_source(opcode == 0x233 ? 1 : 2);
            emit(base(MaxwellOp::HSet2Register) | (u64{a.reg} << 8) | (u64{b.reg} << 20) |
                 (u64{b.swizzle} << 28) | (u64{b.absolute} << 30) | (u64{b.negate} << 31) |
                 (u64{insn.Bits(76, 4)} << 35) | (u64{insn.Bits(87, 4)} << 39) |
                 (u64{a.negate} << 43) | (u64{a.absolute} << 44) | (u64{combine} << 45) |
                 (u64{a.swizzle} << 47) | (u64{insn.Bits(71, 1)} << 49) | (u64{insn.Bits(80, 1)} << 50));
            break;
        }
        case 0x240: case 0x840: { // HMNMX2, exact half promotion for min/max
            if (insn.Bits(76, 11) || insn.Bits(91, 1))
                return fail(index, "native half min/max mode");
            const auto a = half_source(0);
            const auto b = opcode == 0x840 ? HalfSource{255, 0, false, false} : half_source(1);
            if (a.swizzle == 1 || b.swizzle == 1 || b.reg >= 250 && b.reg != 255)
                return fail(index, "native half min/max source mode");
            for (u32 lane = 0; lane < 2; ++lane) {
                extract_half(a, lane, ScratchA);
                if (opcode == 0x840) {
                    const u32 half = (insn.words[1] >> (lane * 16)) & 0xffff;
                    mov_imm(ScratchB, half);
                    extract_half(HalfSource{ScratchB, 2, false, false}, 0, ScratchB);
                } else {
                    extract_half(b, lane, ScratchB);
                }
                const u32 target = lane == 0 ? ScratchC : ScratchA;
                emit(MaxwellOp::FMnmxRegister | predicate | target | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) |
                     (u64{insn.Bits(87, 3)} << 39) | (u64{insn.Bits(90, 1)} << 42));
                emit(MaxwellOp::F2FRegister | predicate | target | (u64{1} << 8) |
                     (u64{2} << 10) | (u64{target} << 20));
            }
            emit(base(MaxwellOp::IScaddRegister) | (u64{ScratchA} << 8) | (u64{ScratchC} << 20) | (u64{16} << 39));
            break;
        }
        case 0xc24: case 0xe24: { // IMAD low word with a uniform multiplier or addend.
            if ((insn.words[2] & ~0x080002ffU) != 0x078e0000 || (insn.words[1] & ~0x800000ffU))
                return fail(index, "native uniform-addend multiply mode");
            const u32 a = operand(0, false);
            u32 b = operand(1, false), c = operand(2, false);
            if (insn.Bits(63, 1)) {
                const u32 source = opcode == 0xc24 ? b : c;
                emit(MaxwellOp::IAddRegister | predicate | ScratchC | (u64{255} << 8) |
                     (u64{source} << 20) | (u64{1} << 48));
                (opcode == 0xc24 ? b : c) = ScratchC;
            }
            multiply_low(a, b, c, false);
            break;
        }
        case 0x224: { // IMAD register / zero-product move
            if (insn.Bits(24, 8) == 255 && insn.words[1] == 255 &&
                (insn.words[2] & ~0x078008ffU) == 0x000e0600) {
                const u32 addend = insn.Bits(64, 8);
                if (addend >= 250 && addend != 255)
                    return fail(index, "native zero-product carry add source");
                mov_imm(ScratchA, 1);
                emit(MaxwellOp::SelRegister | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{255} << 20) |
                     (u64{insn.Bits(87, 3)} << 39) | (u64{insn.Bits(90, 1)} << 42));
                u32 source = addend;
                if (insn.Bits(75, 1)) {
                    emit(MaxwellOp::LopRegister | predicate | ScratchB | (u64{255} << 8) |
                         (u64{addend} << 20) | (u64{1} << 40) | (u64{3} << 41) | (u64{7} << 48));
                    source = ScratchB;
                }
                emit(base(MaxwellOp::IAddRegister) | (u64{source} << 8) | (u64{ScratchA} << 20));
                break;
            }
            if (insn.Bits(24, 8) == 255 && insn.words[1] == 255 && insn.Bits(75, 1) &&
                (insn.words[2] & ~0xaffU) == 0x078e0000) {
                emit(base(MaxwellOp::IAddRegister) | (u64{255} << 8) |
                    (u64{insn.Bits(64, 8)} << 20) | (u64{1} << 48));
                break;
            }
            if (insn.Bits(24, 8) == 255 && insn.words[1] == 255 &&
                (insn.words[2] & ~0xffU) == 0x078e0000) {
                emit(base(MaxwellOp::MovRegister) | (u64{15} << 39) | (u64{insn.Bits(64, 8)} << 20));
                break;
            }
            if (insn.Bits(24, 8) == 255 && insn.words[1] == 255 && insn.Bits(74, 1) &&
                (insn.words[2] & ~0x038004ffU) == 0x000e0000 && insn.Bits(64, 8) < 250) {
                // IMAD.X RZ * RZ + c + carry: the high half of a 64-bit add with a zero addend.
                const u32 carry_in = insn.Bits(87, 3);
                mov_imm(ScratchA, 1);
                emit(MaxwellOp::SelRegister | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{255} << 20) |
                     (u64{carry_in} << 39) | (u64{insn.Bits(90, 1)} << 42));
                emit(base(MaxwellOp::IAddRegister) | (u64{insn.Bits(64, 8)} << 8) | (u64{ScratchA} << 20));
                break;
            }
            if ((insn.words[2] & ~0x2ffU) != 0x078e0000 || (insn.words[1] & ~0xffU))
                return fail(index, "native integer register multiply mode");
            multiply_low(insn.Bits(24, 8), insn.Bits(32, 8), insn.Bits(64, 8), false);
            break;
        }
        case 0x23a: { // MOVM.16.MT88: transpose an 8x8 b16 register matrix across the warp.
            const u32 source = insn.Bits(24, 8);
            if (native_predicate != 7 || insn.words[1] || insn.words[2] ||
                dest >= reserved_register || source >= reserved_register)
                return fail(index, "native register matrix transpose mode");
            transpose_matrix(static_cast<u32>(dest), source);
            break;
        }
        case 0x83b: { // LDSM.16.M88.2/.4: distribute 8x8 matrices across the warp.
            u32 address = insn.Bits(24, 8);
            const bool transpose = insn.Bits(78, 1);
            const u32 mode = insn.words[2] & ~0x08004000U;
            const u32 matrices = mode == 0x100 ? 2U : 4U;
            const bool uniform_offset = insn.Bits(91, 1);
            if (native_predicate != 7 || (mode != 0x100 && mode != 0x200) ||
                (!uniform_offset && insn.Bits(32, 8)) ||
                (dest & (matrices - 1)) || dest + matrices > reserved_register)
                return fail(index, "native shared matrix load mode");
            if (uniform_offset) {
                const u32 offset = uniform_register(insn.Bits(32, 8));
                if (offset == ~0U) return fail(index, "native shared matrix uniform offset");
                emit(MaxwellOp::IAddRegister | predicate | ScratchD | (u64{address} << 8) | (u64{offset} << 20));
                address = ScratchD;
            }
            emit(MaxwellOp::S2R | predicate | ExtendedScratch4);
            emit(MaxwellOp::ShrImmediate | predicate | ExtendedScratch5 | (u64{ExtendedScratch4} << 8) | (u64{2} << 20));
            emit(MaxwellOp::Lop32Immediate | predicate | ExtendedScratch6 | (u64{ExtendedScratch4} << 8) | (u64{3} << 20));
            emit(MaxwellOp::ShlImmediate | predicate | ExtendedScratch6 | (u64{ExtendedScratch6} << 8) | (u64{2} << 20));
            for (u32 matrix = 0; matrix < matrices; ++matrix) {
                mov_imm(ScratchE, matrix * 8);
                emit(MaxwellOp::IAddRegister | predicate | ExtendedScratch7 | (u64{ExtendedScratch5} << 8) | (u64{ScratchE} << 20));
                emit(MaxwellOp::Shfl | predicate | ExtendedScratch8 | (u64{address} << 8) |
                     (u64{ExtendedScratch7} << 20) | (u64{1} << 29) | (u64{0x1f} << 34) | (u64{7} << 48));
                emit(MaxwellOp::IAddRegister | predicate | ExtendedScratch8 | (u64{ExtendedScratch8} << 8) | (u64{ExtendedScratch6} << 20));
                emit(MaxwellOp::Lds | predicate | (ExtendedScratch0 + matrix) | (u64{ExtendedScratch8} << 8) |
                     (u64{insn.Bits(40, 24)} << 20) | (u64{4} << 48));
            }
            if (transpose)
                for (u32 matrix = 0; matrix < matrices; ++matrix)
                    transpose_matrix(ExtendedScratch0 + matrix, ExtendedScratch0 + matrix);
            for (u32 matrix = 0; matrix < matrices; ++matrix)
                emit(MaxwellOp::MovRegister | predicate | (dest + matrix) |
                     (u64{ExtendedScratch0 + matrix} << 20) | (u64{15} << 39));
            break;
        }
        case 0x23c: { // HMMA.1688/.16816.F16, rounding after each eight-product step.
            const u32 a = insn.Bits(24, 8), b = insn.Bits(32, 8), c = insn.Bits(64, 8);
            const u32 mode = insn.words[2] & ~0xffU;
            const u32 depth = mode == 0 ? 8U : 16U;
            const u32 a_count = depth / 4, b_count = depth / 8;
            if ((mode != 0 && mode != 0x800) || (insn.words[1] & ~0xffU) ||
                (dest & 1) || dest + 2 > reserved_register || (a & (a_count - 1)) || a + a_count > reserved_register ||
                (b & (b_count - 1)) || b + b_count > reserved_register || (c != 255 && ((c & 1) || c + 2 > reserved_register)))
                return fail(index, "native half matrix multiply mode");
            if (native_predicate == 7) {
                // Adapted from Eglantine 78743f3: internal pseudo-op, not a Maxwell ISA instruction. One shared
                // software loop per program avoids expanding every HMMA into hundreds of instructions. A guarded
                // HMMA retains the inline path: the shared shuffle function requires converged participating lanes.
                emit(MaxwellOp::TensorMulAdd | predicate | dest | (u64{a} << 8) | (u64{b} << 20) |
                     (u64{c} << 39) | (u64{1} << 48) | (u64{depth == 8} << 49));
                break;
            }
            const auto add = [&](u32 target, u32 lhs, u32 rhs) {
                emit(MaxwellOp::IAddRegister | predicate | target | (u64{lhs} << 8) | (u64{rhs} << 20));
            };
            const auto shuffle = [&](u32 target, u32 source, u32 lane) {
                emit(MaxwellOp::Shfl | predicate | target | (u64{source} << 8) |
                     (u64{lane} << 20) | (u64{1} << 29) | (u64{0x1f} << 34) | (u64{7} << 48));
            };
            const auto round_half = [&](u32 reg) {
                emit(MaxwellOp::F2FRegister | predicate | reg | (u64{1} << 8) |
                     (u64{2} << 10) | (u64{reg} << 20));
            };
            const auto fma = [&](u32 target, u32 lhs, u32 rhs) {
                emit(MaxwellOp::FFmaRegister | predicate | target | (u64{lhs} << 8) |
                     (u64{rhs} << 20) | (u64{target} << 39));
            };
            for (u32 row = 0; row < 2; ++row) {
                for (u32 col = 0; col < 2; ++col) {
                    extract_half({c == 255 ? 255 : c + row, 0, false, false}, col, ExtendedScratch0 + row * 2 + col);
                }
            }
            emit(MaxwellOp::S2R | predicate | ScratchA);
            emit(MaxwellOp::Lop32Immediate | predicate | ScratchB | (u64{ScratchA} << 8) | (u64{0x1c} << 20));
            emit(MaxwellOp::Lop32Immediate | predicate | ScratchC | (u64{ScratchA} << 8) | (u64{3} << 20));
            emit(MaxwellOp::ShlImmediate | predicate | ScratchC | (u64{ScratchC} << 8) | (u64{3} << 20));
            for (u32 pair = 0; pair < depth / 2; ++pair) {
                mov_imm(ScratchD, pair & 3);
                add(ScratchE, ScratchC, ScratchD);
                add(ScratchD, ScratchB, ScratchD);
                shuffle(ExtendedScratch4, a + (pair >= 4 ? 2 : 0), ScratchD);
                shuffle(ExtendedScratch5, a + (pair >= 4 ? 3 : 1), ScratchD);
                shuffle(ExtendedScratch6, b + pair / 4, ScratchE);
                mov_imm(ScratchD, 4);
                add(ScratchE, ScratchE, ScratchD);
                shuffle(ExtendedScratch7, b + pair / 4, ScratchE);
                for (u32 half = 0; half < 2; ++half) {
                    extract_half({ExtendedScratch6, 0, false, false}, half, ScratchD);
                    extract_half({ExtendedScratch7, 0, false, false}, half, ScratchE);
                    for (u32 row = 0; row < 2; ++row) {
                        extract_half({ExtendedScratch4 + row, 0, false, false}, half, ScratchA);
                        fma(ExtendedScratch0 + row * 2, ScratchA, ScratchD);
                        fma(ExtendedScratch1 + row * 2, ScratchA, ScratchE);
                    }
                }
                if ((pair & 3) == 3) {
                    for (u32 reg = ExtendedScratch0; reg < ExtendedScratch4; ++reg) {
                        round_half(reg);
                        if (pair + 1 < depth / 2) extract_half({reg, 2, false, false}, 0, reg);
                    }
                }
            }
            for (u32 row = 0; row < 2; ++row) {
                emit(MaxwellOp::IScaddRegister | predicate | (dest + row) |
                     (u64{ExtendedScratch1 + row * 2} << 8) | (u64{ExtendedScratch0 + row * 2} << 20) | (u64{16} << 39));
            }
            break;
        }
        case 0x226: { // IDP.2A.LO.U16.U8, two packed products plus a 32-bit accumulator.
            if ((insn.words[2] & ~0xffU) != 0x1000 || (insn.words[1] & ~0xffU))
                return fail(index, "native packed dot-product mode");
            const u32 a = insn.Bits(24, 8), b = insn.Bits(32, 8), c = insn.Bits(64, 8);
            for (u32 component = 0; component < 2; ++component) {
                emit(MaxwellOp::ShrImmediate | predicate | (ScratchA + component) |
                     (u64{b} << 8) | (u64{component * 8} << 20));
                emit(MaxwellOp::Lop32Immediate | predicate | (ScratchA + component) |
                     (u64{ScratchA + component} << 8) | (u64{0xff} << 20));
            }
            xmad(ScratchC, a, ScratchA, c, false, false, 0, false);
            xmad(static_cast<u32>(dest), a, ScratchB, ScratchC, true, false, 0, false);
            break;
        }
        case 0x2a5: { // UIMAD.WIDE.U32 UR(d):UR(d+1) = URa * URb + URc:UR(c+1) (from Eglantine)
            const u32 a = uniform_register(insn.Bits(24, 8)), b = uniform_register(insn.Bits(32, 8));
            const u32 c = insn.Bits(64, 8);
            const u32 c_low = uniform_register(c), c_high = c == 63 ? 255U : uniform_register(c + 1);
            const u32 d_low = uniform_register(insn.Bits(16, 8)), d_high = uniform_register(insn.Bits(16, 8) + 1);
            if (native_predicate != 7 || (insn.words[1] & ~0xffU) || (insn.words[2] & ~0xffU) != 0x0f8e0000 ||
                (insn.Bits(16, 8) & 1) || (c != 63 && (c & 1)) || a == ~0U || b == ~0U || c_low == ~0U ||
                c_high == ~0U || d_low == ~0U || d_high == ~0U || d_low == 255)
                return fail(index, "native uniform wide multiply mode");
            // High word in R253 (base-2^16 long multiplication, as IMAD.HI), low word in R250.
            xmad(ScratchA, a, b, 255, false, false, 0, false);
            xmad(ScratchB, a, b, ScratchA, true, false, 2, false);
            xmad(ScratchA, a, b, ScratchB, false, true, 1, false);
            xmad(ScratchC, a, b, ScratchB, true, true, 2, false);
            emit(MaxwellOp::ShrImmediatePt | ScratchA | (u64{ScratchA} << 8) | (u64{16} << 20));
            emit(MaxwellOp::IAddRegisterPt | ScratchD | (u64{ScratchA} << 8) | (u64{ScratchC} << 20));
            xmad(ScratchA, a, b, 255, false, false, 0, false);
            xmad(ScratchB, a, b, 255, true, false, 0, false);
            xmad(ScratchB, a, b, ScratchB, false, true, 0, false);
            emit(MaxwellOp::IScaddRegisterPt | ScratchA | (u64{ScratchB} << 8) | (u64{ScratchA} << 20) | (u64{16} << 39));
            // Add the 64-bit addend: low with carry out (CC), high with carry in (X).
            emit(MaxwellOp::IAddRegisterPt | ScratchA | (u64{ScratchA} << 8) | (u64{c_low} << 20) | (u64{1} << 47));
            emit(MaxwellOp::IAddRegisterPt | d_high | (u64{ScratchD} << 8) | (u64{c_high} << 20) | (u64{1} << 43));
            emit(MaxwellOp::IAddRegisterPt | d_low | (u64{ScratchA} << 8) | (u64{255} << 20));
            break;
        }
        case 0x225: case 0x227: case 0x625: case 0x825: { // Unsigned wide/high multiply-add with optional carry output.
            const bool immediate = opcode == 0x825;
            const bool constant_addend = opcode == 0x625;
            const bool wide = opcode != 0x227;
            const u32 a = insn.Bits(24, 8), b = immediate ? insn.words[1] : insn.Bits(constant_addend ? 64 : 32, 8);
            const u32 c = constant_addend ? 255U : insn.Bits(64, 8);
            const u32 carry_output = insn.Bits(81, 3);
            const bool signed_product = insn.Bits(73, 1);
            if ((signed_product && carry_output != 7) || (insn.words[2] & ~0x000e02ffU) != 0x07800000 || (!constant_addend && !immediate && (insn.words[1] & ~0xffU)) ||
                (constant_addend && (!valid_cbuf() || insn.Bits(38, 16) % 8 ||
                    insn.Bits(38, 16) > 0xfff8 || insn.Bits(54, 5) >= 18)) ||
                (a >= 250 && a != 255) || (!immediate && b >= 250 && b != 255) || (c >= 250 && c != 255) ||
                (c != 255 && ((c & 1) || c >= 249)) ||
                (wide && ((dest & 1) || dest >= 250)) ||
                (!wide && dest >= 250 && dest != 255))
                return fail(index, "native wide/high unsigned multiply-add mode");
            const auto move = [&](u32 target, u32 source) {
                emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) | (u64{source} << 20));
            };
            const auto add = [&](u32 target, u32 lhs, u32 rhs) {
                emit(MaxwellOp::IAddRegister | predicate | target | (u64{lhs} << 8) | (u64{rhs} << 20));
            };
            const auto carry_mask = [&](u32 target, u32 sum, u32 addend) {
                emit(MaxwellOp::ISetRegister | predicate | target | (u64{sum} << 8) |
                     (u64{addend} << 20) | (u64{7} << 39) | (u64{1} << 49));
            };
            if (constant_addend) {
                emit(MaxwellOp::MovCbuf | predicate | ScratchD | (u64{15} << 39) | cbuf());
                emit(MaxwellOp::MovCbuf | predicate | ScratchE | (u64{15} << 39) | (cbuf() + (u64{1} << 20)));
            } else {
                move(ScratchD, c);
                // UR62 maps to R182 but UR63 maps to RZ, not R183. Map both halves
                // from the original uniform pair instead of assuming vector consecutiveness.
                const u32 c_high = c == 255 ? 255 : original_opcode == 0x8a5 ?
                    uniform_register(code[index].Bits(64, 8) + 1) : c + 1;
                move(ScratchE, c_high);
            }
            multiply_high(a, b, immediate, ScratchC);
            const u32 signed_b = immediate ? ExtendedScratch2 : b;
            if (signed_product) {
                if (immediate) mov_imm(signed_b, b);
                emit(MaxwellOp::ShrImmediate | predicate | ExtendedScratch0 | (u64{a} << 8) | (u64{31} << 20) | (u64{1} << 48));
                emit(MaxwellOp::LopRegister | predicate | ExtendedScratch0 | (u64{ExtendedScratch0} << 8) | (u64{signed_b} << 20) | (u64{7} << 48));
                emit(MaxwellOp::ShrImmediate | predicate | ExtendedScratch1 | (u64{signed_b} << 8) | (u64{31} << 20) | (u64{1} << 48));
                emit(MaxwellOp::LopRegister | predicate | ExtendedScratch1 | (u64{ExtendedScratch1} << 8) | (u64{a} << 20) | (u64{7} << 48));
                add(ExtendedScratch0, ExtendedScratch0, ExtendedScratch1);
                emit(MaxwellOp::IAddRegister | predicate | ScratchC | (u64{ScratchC} << 8) | (u64{ExtendedScratch0} << 20) | (u64{1} << 48));
            }
            const u32 target = dest == 255 ? ScratchA : static_cast<u32>(dest);
            multiply_low(a, b, 255, immediate, ScratchA);
            const u32 low_target = wide ? target : ScratchA;
            const u32 mapped_high = original_opcode == 0x8a5 ?
                uniform_register(code[index].Bits(16, 8) + 1) : target + 1;
            // Compute a discarded UR63 result in scratch so carry output still sees the sum.
            const u32 high_target = wide ? (mapped_high == 255 ? ExtendedScratch0 : mapped_high) : target;
            add(low_target, ScratchA, ScratchD);
            carry_mask(ScratchB, low_target, ScratchD);
            emit(MaxwellOp::ShrImmediate | predicate | ScratchB | (u64{ScratchB} << 8) | (u64{31} << 20));
            add(ScratchC, ScratchC, ScratchE);
            if (carry_output != 7) carry_mask(ScratchE, ScratchC, ScratchE);
            add(high_target, ScratchC, ScratchB);
            if (carry_output != 7) {
                carry_mask(ScratchD, high_target, ScratchC);
                emit(MaxwellOp::LopRegister | predicate | ScratchE | (u64{ScratchE} << 8) |
                     (u64{ScratchD} << 20) | (u64{1} << 41) | (u64{7} << 48));
                emit(MaxwellOp::ISetpRegister | predicate | 7 | (u64{carry_output} << 3) |
                     (u64{ScratchE} << 8) | (u64{255} << 20) | (u64{7} << 39) | (u64{5} << 49));
            }
            break;
        }
        case 0xa27: { // Unsigned high product with a constant-buffer multiplier.
            if (insn.words[2] != 0x078e00ff || !valid_cbuf() || insn.Bits(59, 5) || insn.Bits(54, 5) >= 18)
                return fail(index, "native constant high multiply mode");
            emit(MaxwellOp::MovCbuf | predicate | ScratchD | (u64{15} << 39) | cbuf());
            multiply_high(insn.Bits(24, 8), ScratchD, false, static_cast<u32>(dest));
            break;
        }
        case 0x827: { // High product with an immediate multiplier and zero addend.
            if ((insn.words[2] & ~0x200U) != 0x078e00ff) return fail(index, "native high multiply mode");
            const u32 a = insn.Bits(24, 8), b = insn.words[1];
            const bool signed_product = insn.Bits(73, 1);
            if (signed_product) {
                emit(MaxwellOp::ShrImmediate | predicate | ScratchD | (u64{a} << 8) |
                     (u64{31} << 20) | (u64{1} << 48));
                mov_imm(ScratchE, b);
                emit(MaxwellOp::LopRegister | predicate | ScratchD | (u64{ScratchD} << 8) |
                     (u64{ScratchE} << 20) | (u64{7} << 48));
                if (b & 0x80000000U)
                    emit(MaxwellOp::IAddRegister | predicate | ScratchD | (u64{ScratchD} << 8) | (u64{a} << 20));
            }
            multiply_high(a, b, true, static_cast<u32>(dest));
            if (signed_product)
                emit(base(MaxwellOp::IAddRegister) | (dest << 8) | (u64{ScratchD} << 20) | (u64{1} << 48));
            break;
        }
        case 0xa24: { // IMAD, constant-buffer multiplier
            if ((insn.words[2] & ~0x2ffU) != 0x078e0000 || !valid_cbuf() || insn.Bits(62, 2))
                return fail(index, "native integer constant-buffer multiply mode");
            emit(MaxwellOp::MovCbuf | predicate | ScratchC | (u64{15} << 39) | cbuf());
            multiply_low(insn.Bits(24, 8), ScratchC, insn.Bits(64, 8), false);
            break;
        }
        case 0x424: case 0x624: { // IMAD.MOV.U32: zero product plus immediate/cbuf
            if (opcode == 0x624 && insn.Bits(24, 8) == 255 &&
                (insn.words[2] & ~0x07800000U) == 0x000e06ffU) {
                const u32 source = operand(2, false);
                mov_imm(ScratchA, 1);
                emit(MaxwellOp::SelRegister | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{255} << 20) |
                    (u64{insn.Bits(87, 3)} << 39) | (u64{insn.Bits(90, 1)} << 42));
                emit(base(MaxwellOp::IAddRegister) | (u64{source} << 8) | (u64{ScratchA} << 20));
                break;
            }
            if (insn.Bits(24, 8) != 255 || insn.Bits(64, 8) != 255 || insn.words[2] != 0x078e00ff) {
                if ((insn.words[2] & ~0x2ffU) != 0x078e0000 || (opcode == 0x624 && insn.Bits(62, 2)))
                    return fail(index, "native multiply wide addend mode");
                const u32 a = operand(0, false), b = operand(1, false), c = operand(2, false);
                multiply_low(a, b, c, false);
                break;
            }
            if (insn.Bits(24, 8) != 255 || insn.Bits(64, 8) != 255 ||
                insn.words[2] != 0x078e00ff)
                return fail(index, "native integer move mode");
            if (opcode == 0x624) {
                if (!valid_cbuf() || insn.Bits(62, 2))
                    return fail(index, "native integer move constant buffer");
                emit(base(MaxwellOp::MovCbuf) | (u64{15} << 39) | cbuf());
            } else {
                emit(base(MaxwellOp::Mov32Immediate) | (u64{15} << 12) |
                     (u64{insn.words[1]} << 20));
            }
            break;
        }
        case 0x824: { // Captured low-word IMAD forms
            if (insn.words[1] == 1 && (insn.words[2] & ~0x078008ffU) == 0x000e0600) {
                const u32 a = insn.Bits(24, 8), c = insn.Bits(64, 8);
                if ((a >= 250 && a != 255) || (c >= 250 && c != 255) || dest >= 250)
                    return fail(index, "native unit-multiplier carry add mode");
                mov_imm(ScratchA, 1);
                emit(MaxwellOp::SelRegister | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{255} << 20) |
                     (u64{insn.Bits(87, 3)} << 39) | (u64{insn.Bits(90, 1)} << 42));
                u32 addend = c;
                if (insn.Bits(75, 1)) {
                    emit(MaxwellOp::LopRegister | predicate | ScratchB | (u64{255} << 8) |
                         (u64{c} << 20) | (u64{1} << 40) | (u64{3} << 41) | (u64{7} << 48));
                    addend = ScratchB;
                }
                emit(base(MaxwellOp::IAddRegister) | (u64{a} << 8) | (u64{addend} << 20));
                emit(base(MaxwellOp::IAddRegister) | (dest << 8) | (u64{ScratchA} << 20));
                break;
            }
            if (insn.words[1] == 1 && (insn.words[2] & 0xffffff00U) == 0x078e0a00) {
                emit(base(MaxwellOp::IAddRegister) | (u64{insn.Bits(24, 8)} << 8) |
                     (u64{insn.Bits(64, 8)} << 20) | (u64{1} << 48));
                break;
            }
            if (insn.words[1] == 1 && (insn.words[2] & 0xffffff00U) == 0x078e0200) {
                emit(base(MaxwellOp::IAddRegister) | (u64{insn.Bits(24, 8)} << 8) |
                     (u64{insn.Bits(64, 8)} << 20));
                break;
            }
            const u32 multiplier = insn.words[1];
            if (insn.Bits(64, 8) == 255 && multiplier > 1 && std::has_single_bit(multiplier) &&
                (insn.words[2] & ~0x2ffU) == 0x078e0000) {
                emit(base(MaxwellOp::ShlImmediate) | (u64{insn.Bits(24, 8)} << 8) |
                     (u64{static_cast<u32>(std::countr_zero(multiplier))} << 20));
                break;
            }
            if (insn.words[1] != 48 || insn.words[2] != 0x078e02ff) {
                if ((insn.words[2] & ~0x2ffU) != 0x078e0000)
                    return fail(index, "native integer multiply mode");
                multiply_low(insn.Bits(24, 8), insn.words[1], insn.Bits(64, 8), true);
                break;
            }
            const u64 source = insn.Bits(24, 8);
            emit(MaxwellOp::IScaddRegister | predicate | ScratchA | (source << 8) | (source << 20) | (u64{1} << 39));
            emit(base(MaxwellOp::ShlImmediate) | (u64{ScratchA} << 8) | (u64{4} << 20));
            break;
        }
        case 0x806: { // VOTE ballot in an ordinary register and independent predicate result.
            if (insn.Bits(24, 8) || insn.words[1] || insn.Bits(72, 2) > 2 ||
                (insn.words[2] & ~(0x300U | 0xe0000U | 0x7800000U)))
                return fail(index, "native register vote mode");
            emit(base(MaxwellOp::Vote) | (u64{insn.Bits(87, 4)} << 39) |
                 (u64{insn.Bits(81, 3)} << 45) | (u64{insn.Bits(72, 2)} << 48));
            break;
        }
        case 0x886: { // VOTEU ballot and independent uniform predicate output.
            const u32 output = insn.Bits(81, 3), target = insn.Bits(16, 8);
            if (target > 63 || insn.words[1] ||
                (output > 1 && output != 7) || insn.Bits(72, 2) > 2 || native_predicate != 7)
                return fail(index, "native uniform vote mode");
            const u32 temporary = output == 7 ? 7 : 6 - output;
            const u32 mask = 1U << temporary;
            if (output != 7) emit(MaxwellOp::P2RImmediatePt | ScratchD | (u64{255} << 8) | (u64{mask} << 20));
            emit(MaxwellOp::VotePt | uniform_register(target) |
                (u64{insn.Bits(87, 4)} << 39) | (u64{temporary} << 45) | (u64{insn.Bits(72, 2)} << 48));
            if (output != 7) {
                emit(MaxwellOp::P2RImmediatePt | UniformPredicates | (u64{UniformPredicates} << 8) | (u64{mask} << 20));
                emit(MaxwellOp::R2PImmediatePt | (u64{ScratchD} << 8) | (u64{mask} << 20));
            }
            break;
        }
        case 0x3c2: { // R2UR: broadcast the first lane satisfying the execution predicate.
            if (dest >= 63 || insn.words[1] || insn.words[2] != 0x000e0000)
                return fail(index, "native register-to-uniform mode");
            save_predicate();
            emit(MaxwellOp::VotePt | ScratchA | (u64{native_predicate} << 39) |
                 (u64{6} << 45) | (u64{1} << 48));
            emit(MaxwellOp::IAddRegisterPt | ScratchB | (u64{ScratchA} << 8) | (u64{255} << 20) | (u64{1} << 49));
            emit(MaxwellOp::LopRegisterPt | ScratchA | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) | (u64{7} << 48));
            emit(MaxwellOp::FloRegisterPt | ScratchA | (u64{ScratchA} << 20));
            emit(MaxwellOp::ShflPt | ScratchB | (u64{insn.Bits(24, 8)} << 8) |
                 (u64{ScratchA} << 20) | (u64{1} << 29) | (u64{31} << 34) | (u64{7} << 48));
            emit(MaxwellOp::SelRegisterPt | (uniform_register(static_cast<u32>(dest))) | (u64{ScratchB} << 8) |
                 (u64{uniform_register(static_cast<u32>(dest))} << 20) | (u64{6} << 39));
            restore_predicate();
            break;
        }
        case 0x89c: { // Uniform predicate AND with an optionally inverted third source.
            const u32 target = insn.Bits(81, 3);
            const u32 lut = insn.Bits(64, 3) | (insn.Bits(72, 5) << 3);
            if (native_predicate != 7 || target == 7 || insn.Bits(84, 3) != 7 ||
                insn.Bits(16, 8) || insn.words[1] || (lut != 0x80 && lut != 0x40))
                return fail(index, "native uniform predicate LUT mode");
            const auto mapped = [](u32 source) { return ((source & 7) == 7 ? 7 : 6 - (source & 7)) | (source & 8); };
            emit(MaxwellOp::P2RImmediatePt | ScratchD | (u64{255} << 8) | (u64{0x7f} << 20));
            emit(MaxwellOp::R2PImmediatePt | (u64{UniformPredicates} << 8) | (u64{0x7f} << 20));
            emit(MaxwellOp::PSetpPt | (u64{6 - target} << 3) | 7 |
                 (u64{mapped(insn.Bits(87, 4))} << 12) | (u64{mapped(insn.Bits(77, 4))} << 29) |
                 (u64{mapped(insn.Bits(68, 4)) ^ (lut == 0x40 ? 8U : 0U)} << 39));
            emit(MaxwellOp::P2RImmediatePt | UniformPredicates | (u64{UniformPredicates} << 8) | (u64{1} << (26 - target)));
            emit(MaxwellOp::R2PImmediatePt | (u64{ScratchD} << 8) | (u64{0x7f} << 20));
            break;
        }
        case 0x81c: { // Observed predicate LUT constants and UP0-to-predicate copy.
            const u32 target = insn.Bits(81, 3);
            const u32 lut = insn.Bits(64, 3) | (insn.Bits(72, 5) << 3);
            if ((native_predicate != 7 && insn.Bits(67, 1)) || target == 7 || insn.Bits(84, 3) != 7 ||
                insn.Bits(16, 8) || insn.words[1])
                return fail(index, "native predicate LUT mode");
            if (!insn.Bits(67, 1) && (lut == 0xfe || lut == 0xa8 || lut == 0xef)) {
                emit(MaxwellOp::PSetp | predicate | (u64{target} << 3) | 7 |
                     (u64{insn.Bits(87, 4) ^ (lut == 0xef ? 8U : 0U)} << 12) | (u64{1} << 24) |
                     (u64{insn.Bits(77, 4)} << 29) | (u64{insn.Bits(68, 4)} << 39) |
                     (u64{lut != 0xa8} << 45));
                break;
            }
            if (!insn.Bits(67, 1) && (lut == 0x80 || lut == 8 || lut == 0x20 || lut == 2)) {
                emit(MaxwellOp::PSetp | predicate | (u64{target} << 3) | 7 |
                     (u64{insn.Bits(87, 4) ^ ((lut == 8 || lut == 2) ? 8U : 0U)} << 12) |
                     (u64{insn.Bits(77, 4) ^ ((lut == 0x20 || lut == 2) ? 8U : 0U)} << 29) |
                     (u64{insn.Bits(68, 4)} << 39));
                break;
            }
            if (insn.Bits(67, 1) && insn.Bits(68, 4) < 7 && insn.Bits(77, 4) == 7 &&
                (lut == 0x80 || lut == 0x40) && native_predicate == 7 && target < 6 &&
                insn.Bits(87, 3) != 6) {
                save_predicate();
                emit(MaxwellOp::ShrImmediatePt | ScratchA | (u64{UniformPredicates} << 8) |
                     (u64{6 - insn.Bits(68, 4)} << 20));
                emit(MaxwellOp::ShlImmediatePt | ScratchA | (u64{ScratchA} << 8) | (u64{6} << 20));
                emit(MaxwellOp::R2PImmediatePt | (u64{ScratchA} << 8) | (u64{0x40} << 20));
                emit(MaxwellOp::PSetpPt | (u64{target} << 3) | 7 |
                     (u64{insn.Bits(87, 4)} << 12) | (u64{7} << 29) |
                     (u64{lut == 0x40 ? 14U : 6U} << 39));
                restore_predicate();
                break;
            }
            const bool bounded_plop3 = insn.Bits(77, 4) == 7 && insn.Bits(87, 4) == 7 &&
                ((insn.Bits(67, 1) && insn.Bits(68, 4) < 7 && (lut == 0x80 || lut == 0x40)) ||
                 (!insn.Bits(67, 1) && insn.Bits(68, 4) == 7 && (lut == 0x80 || lut == 8)));
            if (!bounded_plop3) { // [merge-plop3-generic]
                // Any other three-input truth table over P0-P6/UP0-UP6: search PSETP's (x1 op1 x2) op2 x3.
                // Operand k is A (bits 87..90), B (77..80) or C (68..71); the uniform form reads UPs from
                // all three, PLOP3 reads a UP only from C (selected by bit 67).
                const u32 fields[3] = {insn.Bits(87, 4), insn.Bits(77, 4), insn.Bits(68, 4)};
                u32 reg[3], neg[3];
                bool is_uniform[3];
                for (u32 k = 0; k < 3; ++k) {
                    is_uniform[k] = (false || (k == 2 && insn.Bits(67, 1))) && (fields[k] & 7) != 7;
                    neg[k] = fields[k] >> 3;
                    reg[k] = is_uniform[k] ? 6 - (fields[k] & 7) : (fields[k] & 7);
                }
                // Search PSETP's (x1 op1 x2) op2 x3 for a form with exactly the requested truth table.
                // Slot choices: 0..5 = A, !A, B, !B, C, !C; 6 = constant false; 7 = constant true.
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
                    for (u32 k = 0; k < 3; ++k) if ((used >> k) & 1) cost += is_uniform[k] ? 4 : 1;
                    if (cost < best_cost) { best = candidate; best_cost = cost; }
                }
                if (best == ~0U) return fail(index, "native predicate LUT truth table");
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
                if (load_mask & regular_mask) return fail(index, "native predicate LUT truth table");
                const u32 dest_position = false ? 6 - target : target;
                const u32 dest_mask = 1U << dest_position;
                // The PLOP3 destination is a live output; the UPLOP3 destination is only a staging slot.
                const u32 save_mask = false ? (load_mask | dest_mask) : (load_mask & ~dest_mask);
                if (save_mask) emit(MaxwellOp::P2RImmediatePt | ScratchD | (u64{255} << 8) | (u64{save_mask} << 20));
                if (load_mask) emit(MaxwellOp::R2PImmediatePt | (u64{UniformPredicates} << 8) | (u64{load_mask} << 20));
                emit(MaxwellOp::PSetp | (false ? (u64{7} << 16) : predicate) |
                     (u64{dest_position} << 3) | 7 | (slot_bits[0] << 12) | (u64{chosen_ops % 3} << 24) |
                     (slot_bits[1] << 29) | (slot_bits[2] << 39) | (u64{chosen_ops / 3} << 45));
                if (false)
                    emit(MaxwellOp::P2RImmediatePt | UniformPredicates | (u64{UniformPredicates} << 8) | (u64{dest_mask} << 20));
                if (save_mask) emit(MaxwellOp::R2PImmediatePt | (u64{ScratchD} << 8) | (u64{save_mask} << 20));
                break;
            }
            if (insn.Bits(67, 1) && insn.Bits(68, 4) < 7 && (lut == 0x80 || lut == 0x40)) {
                emit(MaxwellOp::ShrImmediatePt | ScratchA | (u64{UniformPredicates} << 8) | (u64{6 - insn.Bits(68, 4)} << 20));
                if (lut == 0x40) emit(MaxwellOp::LopImmediatePt | ScratchA | (u64{ScratchA} << 8) | (u64{1} << 20) |
                     (u64{2} << 41) | (u64{7} << 48));
                emit(MaxwellOp::ShlImmediatePt | ScratchA | (u64{ScratchA} << 8) | (u64{target} << 20));
            } else if (!insn.Bits(67, 1) && insn.Bits(68, 4) == 7 && (lut == 0x80 || lut == 8)) {
                emit(MaxwellOp::Mov32ImmediatePtFullMask | ScratchA | ((lut == 0x80 ? u64{1} << target : 0ULL) << 20));
            } else return fail(index, "native predicate LUT truth table");
            emit(MaxwellOp::R2PImmediatePt | (u64{ScratchA} << 8) | (u64{1} << (target + 20)));
            break;
        }
        case 0x299: { // USHF by a uniform register amount, one register shifted (SHL/SHR; bit 75 wraps a left shift).
            const u32 low = insn.Bits(24, 8), high = insn.Bits(64, 8);
            const bool right = insn.Bits(76, 1) != 0, high_result = insn.Bits(80, 1) != 0, wrap = insn.Bits(75, 1) != 0;
            // U32 in bits 73-74; only the wrap, right and high-word flags may differ from the base pattern.
            if ((insn.words[2] & ~0x000118ffU) != 0x08000600U || (right && wrap)) {
                return fail(index, "native uniform shift mode");
            }
            const u32 source = uniform_register(insn.words[1]);
            // (high:0) shifted, high word, or (0:low) shifted, low word; both words live would need a funnel shift.
            u32 carrier = ~0U;
            if (high_result && low == 63) carrier = uniform_register(high);
            else if (!high_result && high == 63) carrier = uniform_register(low);
            if (dest >= 63 || insn.words[1] >= 64 || source == ~0U || carrier == ~0U || native_predicate != 7)
                return fail(index, "native uniform shift mode");
            emit((right ? MaxwellOp::ShrRegisterPt : MaxwellOp::ShlRegisterPt) | uniform_register(static_cast<u32>(dest)) |
                 (u64{carrier} << 8) | (u64{source} << 20) | (u64{wrap} << 39));
            break;
        }
        case 0x882: { // UMOV immediate.
            if (dest >= 63 || insn.words[2]) return fail(index, "native uniform immediate move mode");
            mov_imm(uniform_register(static_cast<u32>(dest)), insn.words[1]);
            break;
        }
        case 0xc82: { // UMOV UR, UR, including uniform execution predicates.
            if (dest >= 63 || insn.words[1] >= 64 || insn.words[2] != 0x08000000)
                return fail(index, "native uniform move mode");
            emit(MaxwellOp::MovRegister | predicate | (uniform_register(static_cast<u32>(dest))) |
                 (u64{uniform_register(insn.words[1])} << 20) | (u64{15} << 39));
            break;
        }
        case 0xab9: case 0xabb: { // ULDC U32/U64, direct or indexed.
            const u32 uniform_dest = insn.Bits(16, 8), index_reg = insn.Bits(24, 8);
            const u32 width = insn.Bits(73, 3);
            if (uniform_dest >= 63 || (width != 4 && width != 5) ||
                (width == 5 && ((uniform_dest & 1) || uniform_dest >= 62)) ||
                insn.Bits(38, 16) % 4 || insn.Bits(62, 2) ||
                (insn.words[2] & ~0xe00U) != (opcode == 0xab9 ? 0U : 0x08000000U) ||
                (opcode == 0xabb && index_reg >= 63))
                return fail(index, "native uniform constant load mode");
            if (opcode == 0xab9 && width == 4) {
                emit(MaxwellOp::MovCbuf | predicate | (uniform_register(uniform_dest)) | (u64{15} << 39) | cbuf());
            } else {
                emit(MaxwellOp::Ldc | predicate | (uniform_register(uniform_dest)) |
                     (u64{opcode == 0xab9 ? 255U : uniform_register(index_reg)} << 8) | (u64{insn.Bits(38, 16)} << 20) |
                     (u64{insn.Bits(54, 5)} << 36) | (u64{width} << 48));
            }
            break;
        }
        case 0x899: { // USHF; accept a zero word outside the selected half.
            const u32 dst = insn.Bits(16, 8), low = insn.Bits(24, 8), high = insn.Bits(64, 8);
            // USHF.R.U64 URd, URa, imm, URc: the low word of the funnel (S15.58 item 2; Fritchii 4f5c531).
            if (insn.words[2] == (0x08001200U | high) && dst != 63) {
                const u32 dst_reg = uniform_register(dst), low_reg = uniform_register(low);
                const u32 high_reg = uniform_register(high);
                if (dst_reg == ~0U || low_reg == ~0U || high_reg == ~0U)
                    return fail(index, "native uniform shift mode");
                mov_imm(ScratchC, insn.words[1]);
                right_shift_u64_low(dst_reg, low_reg, high_reg, ScratchC);
                break;
            }
            const bool signed_right = insn.words[2] == (0x08011400U | high);
            const bool unsigned_right = insn.words[2] == (0x08011600U | high);
            if ((signed_right || unsigned_right) && low == 63 && high < 63 &&
                dst < 63 && insn.words[1] <= 32) {
                emit(MaxwellOp::ShrImmediate | predicate | uniform_register(static_cast<u32>(dst)) |
                     (u64{uniform_register(high)} << 8) | (u64{insn.words[1]} << 20) | (u64{signed_right} << 48));
                break;
            }
            // USHF.R.U32 URd, URa, n, URZ: a logical right shift of the low register (the zero high word adds nothing).
            if (insn.words[2] == 0x0800163f && low < 63 && dst < 63 && insn.words[1] <= 32) {
                emit(MaxwellOp::ShrImmediate | predicate | uniform_register(static_cast<u32>(dst)) |
                     (u64{uniform_register(low)} << 8) | (u64{insn.words[1]} << 20));
                break;
            }
            const bool high_result = insn.words[2] == (0x08010600U | high) && low == 63 && high < 63;
            const bool low_result = insn.words[2] == 0x0800063f && low < 63;
            if (dst >= 63 || insn.words[1] > 32 || (!high_result && !low_result))
                return fail(index, "native uniform shift mode");
            emit(MaxwellOp::ShlImmediate | predicate | uniform_register(static_cast<u32>(dst)) |
                 (u64{uniform_register(high_result ? high : low)} << 8) | (u64{insn.words[1]} << 20));
            break;
        }
        case 0xb82: { // LDC indexed byte offset; bits 78-79 are the mode with Maxwell's numbering
            // Mode 0 is plain; mode 2 (.IS) takes the buffer from the high half of Ra + offset (Kirby Air Riders' vertex
            // shaders). The numbering is the SM70 encoding's (NAK sm70_encode.rs OpLdc: 78-79, 0 / .il 1 / .is 2 / .isl 3)
            // and the Maxwell LDC field at bit 44; Eden's Maxwell LDC lowers only 0 and 2 (.IL/.ISL throw), so only those pass.
            // The width (73-75) has the Maxwell LDC size numbering (U8, S8, U16, S16, B32, B64), as Eglantine origin/nx2
            // 6be10b5c1 forwards it. U16 is the width the Ocarina's computes use (native-shader-gaps.md S15.22); the signed
            // widths 1 and 3 stay refused until a program shows them.
            const u32 width = insn.Bits(73, 3), mode = insn.Bits(78, 2);
            if ((width != 0 && width != 2 && width != 4 && width != 5) || (mode != 0 && mode != 2) || insn.Bits(91, 1) ||
                insn.Bits(54, 5) >= 18 ||
                (width == 5 && ((dest & 1) || dest >= 254))) return fail(index, "native indexed constant load mode");
            emit(base(MaxwellOp::Ldc) | (u64{insn.Bits(24, 8)} << 8) |
                 (u64{insn.Bits(38, 16)} << 20) | (u64{insn.Bits(54, 5)} << 36) | (u64{mode} << 44) | (u64{width} << 48));
            break;
        }
        case 0xf89: { // SHFL.IDX/BFLY with immediate lane and segmentation mask.
            const u32 lane = insn.Bits(53, 5), mask = insn.Bits(40, 13);
            const u32 mode = insn.Bits(58, 6);
            if ((insn.words[2] & ~0x000e0000U) || insn.Bits(32, 8) ||
                (mode != 0 && mode != 2 && mode != 3) || (mask & 0xe0))
                return fail(index, "native butterfly shuffle mode");
            emit(base(MaxwellOp::Shfl) | (u64{insn.Bits(24, 8)} << 8) |
                 (u64{lane} << 20) | (u64{1} << 28) | (u64{1} << 29) |
                 (u64{mode} << 30) | (u64{mask} << 34) | (u64{insn.Bits(81, 3)} << 48));
            break;
        }
        case 0x822: { // FSWZADD, bounded quad derivative sign patterns.
            // The native byte has the codes of the Maxwell one (0 add, 1 and 2 the subtractions, 3 the move) with the
            // lane order reversed, so 0x66 and 0x5a become 0x99 and 0xa5. The backend's table has no +b, so the 0xeb form
            // (lanes 0 and 3 b, lanes 1 and 2 b - a) is lowered as the negation of 0xd7 (-b, a - b, a - b, -b): a declared
            // mitigation, exact for finite operands up to the sign of zero (native-shader-gaps.md S15.4 item 3, S15.7).
            const u32 swizzle = insn.words[1];
            if ((swizzle != 0x66 && swizzle != 0x5a && swizzle != 0xeb) || insn.words[2] > 255)
                return fail(index, "native swizzled add mode");
            // Maxwell encodes operand signs rather than the native operation enum.
            const u32 maxwell = swizzle == 0x66 ? 0x99U : swizzle == 0x5a ? 0xa5U : 0xd7U;
            emit(base(MaxwellOp::FSwzAdd) | (u64{insn.Bits(24, 8)} << 8) |
                 (u64{insn.Bits(64, 8)} << 20) | (u64{maxwell} << 28));
            if (swizzle == 0xeb) {
                // The destination's sign flipped in place (LOP32I.XOR 0x80000000), the negation this file already uses.
                emit(MaxwellOp::Lop32Immediate | predicate | dest | (u64{dest} << 8) | (u64{0x80000000} << 20) | (u64{2} << 53));
                ++result.relaxed_swizzled_moves;
            }
            break;
        }
        case 0xb6c: { // TXD, 2D and array-2D explicit gradients.
            const u32 binding = insn.Bits(54, 5), offset = insn.Bits(40, 14);
            const u32 coordinates = insn.Bits(24, 8), derivatives = insn.Bits(32, 8);
            const u32 dimension = insn.Bits(61, 3), mask = insn.Bits(72, 4);
            const u32 channels = std::popcount(mask), second_dest = insn.Bits(64, 8);
            if ((insn.words[2] & ~(0xfffU | (1U << 26))) != 0x001e0000 || insn.Bits(59, 2) ||
                (dimension != 1 && dimension != 5) || binding >= 18 || offset > 0x1fff ||
                !mask || dest >= 248 || (channels > 1 && (dest & 1)) ||
                (channels > 2 ? second_dest >= 248 || (channels == 4 && (second_dest & 1)) : second_dest != 255) ||
                coordinates >= 248 || derivatives >= 247)
                return fail(index, "native gradient texture mode");
            const bool bindless = result.required_texture_buffer != ~0U && result.required_texture_buffer != binding;
            if (!bindless) result.required_texture_buffer = binding;
            if (bindless) {
                emit(MaxwellOp::MovCbuf | predicate | ScratchA | (u64{15} << 39) |
                     (u64{offset} << 20) | (u64{binding} << 34));
                for (u32 component = 0; component < (dimension == 5 ? 3U : 2U); ++component)
                    emit(MaxwellOp::MovRegister | predicate | (ScratchB + component) | (u64{15} << 39) |
                         (u64{coordinates + component} << 20));
            }
            const bool split_output = channels > 2 && second_dest != dest + 2;
            const u32 output = split_output ? ScratchA : static_cast<u32>(dest);
            emit((bindless ? MaxwellOp::TxdBindless : MaxwellOp::Txd) | predicate | output |
                 (u64{bindless ? ScratchA : coordinates} << 8) | (u64{derivatives} << 20) |
                 (u64{dimension == 5 ? 3U : 2U} << 28) | (u64{mask} << 31) |
                 (bindless ? 0 : u64{offset} << 36) | (u64{insn.Bits(90, 1)} << 49) | (u64{7} << 51));
            if (split_output) {
                for (u32 component = 0; component < channels; ++component) {
                    const u32 target = component < 2 ? static_cast<u32>(dest) + component : second_dest + component - 2;
                    emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) |
                         (u64{ScratchA + component} << 20));
                }
            }
            break;
        }
        case 0x989: { // SHFL.UP, immediate lane distance and register segmentation mask.
            if ((insn.words[2] & ~0x000e00ffU) || insn.Bits(32, 21) ||
                insn.Bits(58, 6) != 1)
                return fail(index, "native upward shuffle mode");
            emit(base(MaxwellOp::Shfl) | (u64{insn.Bits(24, 8)} << 8) |
                 (u64{insn.Bits(53, 5)} << 20) | (u64{1} << 28) | (u64{1} << 30) |
                 (u64{insn.Bits(64, 8)} << 39) | (u64{insn.Bits(81, 3)} << 48));
            break;
        }
        case 0x589: { // SHFL.IDX/.DOWN, register lane and immediate segmentation mask.
            // [merge-shfl-down] Bits 58-59 select the mode with the same numbering as Maxwell (0 IDX, 2 DOWN).
            const u32 shuffle_mode = insn.Bits(58, 2);
            if ((insn.words[2] & ~0x000e0000U) || insn.Bits(53, 5) || insn.Bits(60, 4) ||
                (shuffle_mode != 0 && shuffle_mode != 2) || (insn.Bits(40, 13) & 0xe0))
                return fail(index, "native shuffle mode");
            emit(MaxwellOp::Shfl | predicate | dest |
                (u64{insn.Bits(24, 8)} << 8) | (u64{insn.Bits(32, 8)} << 20) |
                (u64{1} << 29) | (u64{shuffle_mode} << 30) | (u64{insn.Bits(40, 13)} << 34) | (u64{insn.Bits(81, 3)} << 48));
            break;
        }
        case 0x98e: { // RED.E.<op>.<type>.STRONG.GPU; uniform pointers support ADD.
            // Bits 73-75 are the atomic type, numbered like the Maxwell RED size field (bits 20-22): 0 U32,
            // 1 S32, 2 U64, 3 F32.FTZ.RN, 4 F16x2, 5 S64, 6 F64 (Mesa NAK sm70_encode.rs set_atom_type, SM70-SM89
            // path; kuterd nv_isa_solver SM89 RED "Modifier Group 1"). Only U32, S32 and F32 (ADD, the only
            // operation Maxwell has for it) are translated; the rest keeps the explicit rejection.
            const u32 red_type = insn.Bits(73, 3);
            const u32 red_operation = insn.Bits(87, 3);
            // S32 INC/DEC stay rejected: the Maxwell recompiler turns them into a plain load, without the atomic
            // update (AtomOpNotApplicable; S1.3 in docs/history/native-shader-gaps-record.md, S2 in
            // docs/native-shader-gaps.md). U32 INC/DEC predate this check.
            const bool red_supported = red_type == 0 ||
                                       (red_type == 1 && red_operation != 3 && red_operation != 4) ||
                                       (red_type == 3 && red_operation == 0);
            if (!red_supported)
                return fail(index, "native global reduction mode");
            const u32 red_flags = insn.words[2] & ~0x0e00U; // everything but the type
            u32 address = insn.Bits(24, 8);
            // Bits 40-63 are a signed byte offset added to the address; Maxwell RED keeps 20 signed bits of it.
            const s32 red_offset = static_cast<s32>(insn.Bits(40, 24) << 8) >> 8;
            if (red_offset < -0x80000 || red_offset > 0x7ffff)
                return fail(index, "native global reduction mode");
            if ((red_flags & ~(0xffU | 0x03800000U)) == 0x0c10e100 && address == 255 &&
                insn.Bits(64, 8) < 63 - 1 && !(insn.Bits(64, 8) & 1)) {
                const u32 uniform = uniform_register(insn.Bits(64, 8));
                for (u32 word = 0; word < 2; ++word)
                    emit(MaxwellOp::MovRegister | predicate | (ScratchA + word) |
                         (u64{uniform + word} << 20) | (u64{15} << 39));
                address = ScratchA;
            } else if ((red_flags & ~0x03800000U) != 0x0010e100 || // [merge-red-ops] bits 87-89 pick ADD/MIN/MAX/INC/DEC/AND/OR/XOR
                       (address & 1)) {
                return fail(index, "native global reduction mode");
            }
            emit(MaxwellOp::Red | predicate | insn.Bits(32, 8) |
                (u64{address} << 8) | (u64{red_type} << 20) | (u64{red_operation} << 23) |
                (u64{static_cast<u32>(red_offset) & 0xfffffU} << 28) | (u64{1} << 48));
            break;
        }
        case 0x2bd: // UFLO.U32, optionally returning the normalization shift.
            if (dest >= 63 || insn.words[1] >= 64 || (insn.words[2] & ~0x400U) != 0x080e0000 || native_predicate != 7)
                return fail(index, "native uniform leading bit mode");
            emit(MaxwellOp::FloRegister | predicate | (uniform_register(static_cast<u32>(dest))) | (u64{uniform_register(insn.words[1])} << 20) | (u64{insn.Bits(74, 1)} << 41));
            break;
        case 0x3a1: { // MATCH.ALL.U32/U64 with only the all-equal predicate retained.
            const u32 source = insn.Bits(24, 8), target = insn.Bits(81, 3);
            const bool wide = insn.Bits(73, 1);
            if (dest != 255 || source >= 254 || (wide && (source & 1)) || target >= 6 ||
                native_predicate != 7 || insn.words[1] || (insn.words[2] & ~0xe0200U))
                return fail(index, "native warp match mode");
            save_predicate();
            emit(MaxwellOp::VotePt | ScratchA | (u64{7} << 39) | (u64{7} << 45) | (u64{1} << 48));
            emit(MaxwellOp::IAddRegisterPt | ScratchB | (u64{ScratchA} << 8) | (u64{255} << 20) | (u64{1} << 49));
            emit(MaxwellOp::LopRegisterPt | ScratchA | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) | (u64{7} << 48));
            emit(MaxwellOp::FloRegisterPt | ScratchA | (u64{ScratchA} << 20));
            for (u32 word = 0; word < (wide ? 2U : 1U); ++word)
                emit(MaxwellOp::ShflPt | (ScratchB + word) | (u64{source + word} << 8) |
                    (u64{ScratchA} << 20) | (u64{1} << 29) | (u64{31} << 34) | (u64{7} << 48));
            emit(MaxwellOp::ISetpRegisterPt | 7 | (u64{6} << 3) | (u64{source} << 8) |
                (u64{ScratchB} << 20) | (u64{7} << 39) | (u64{2} << 49));
            if (wide) emit(MaxwellOp::ISetpRegisterPt | 7 | (u64{6} << 3) | (u64{source + 1} << 8) |
                (u64{ScratchC} << 20) | (u64{6} << 39) | (u64{2} << 49));
            emit(MaxwellOp::VotePt | 255 | (u64{6} << 39) | (u64{target} << 45));
            restore_predicate();
            break;
        }
        case 0x3c4: { // REDUX.SUM/OR/MIN/MAX over the actual active lanes; bit 73 orders MIN/MAX as signed.
            const u32 source = insn.Bits(24, 8);
            const u32 mode = insn.words[2] & ~0x200U;
            const bool minimum = mode == 0x10000, maximum = mode == 0x14000;
            const bool signed_order = insn.Bits(73, 1) != 0;
            if (dest >= 63 || insn.words[1] || (mode != 0xc000 && mode != 0x4000 && !minimum && !maximum) ||
                (signed_order && !minimum && !maximum) || native_predicate != 7)
                return fail(index, "native warp sum mode");
            const u32 target = uniform_register(static_cast<u32>(dest));
            emit(MaxwellOp::VotePt | ScratchA | (u64{7} << 39) | (u64{7} << 45) | (u64{1} << 48));
            mov_imm(target, minimum ? 0xffffffffU : 0U);
            // A signed order is the unsigned one over values with the sign bit flipped: flip each lane's value on the way
            // in (so the inactive lanes' neutral element below stays 0 / ~0) and the result on the way out.
            const auto flip = [&](u32 reg) {
                emit(MaxwellOp::Lop32ImmediatePt | reg | (u64{reg} << 8) | (u64{0x80000000U} << 20) | (u64{2} << 53));
            };
            for (u32 lane = 0; lane < 32; ++lane) {
                emit(MaxwellOp::ShflPt | ScratchB | (u64{source} << 8) | (u64{lane} << 20) |
                    (u64{1} << 28) | (u64{1} << 29) | (u64{31} << 34) | (u64{7} << 48));
                if (signed_order) flip(ScratchB);
                emit(MaxwellOp::ShrImmediatePt | ScratchC | (u64{ScratchA} << 8) | (u64{lane} << 20));
                emit(MaxwellOp::Lop32ImmediatePt | ScratchC | (u64{ScratchC} << 8) | (u64{1} << 20));
                emit(MaxwellOp::IAddRegisterPt | ScratchC | (u64{255} << 8) | (u64{ScratchC} << 20) | (u64{1} << 48));
                emit(MaxwellOp::LopRegisterPt | ScratchB | (u64{ScratchB} << 8) | (u64{ScratchC} << 20) |
                     (minimum ? (u64{1} << 40) | (u64{1} << 41) : 0) | (u64{7} << 48));
                if (mode == 0x4000) {
                    emit(MaxwellOp::LopRegisterPt | target | (u64{target} << 8) |
                         (u64{ScratchB} << 20) | (u64{1} << 41) | (u64{7} << 48));
                } else if (minimum || maximum) {
                    emit(MaxwellOp::IMnmxRegisterPt | target | (u64{target} << 8) |
                         (u64{ScratchB} << 20) | (u64{7} << 39) | (u64{maximum} << 42));
                } else {
                    emit(MaxwellOp::IAddRegisterPt | target | (u64{target} << 8) | (u64{ScratchB} << 20));
                }
            }
            if (signed_order) flip(target);
            break;
        }
        case 0xf8c: { // ATOMS.POPC.INC.32 with no returned value: one increment per active lane.
            // The immediate byte offset (40..63) goes to the Maxwell ATOMS offset as offset >> 2, as the 0x38c case
            // does (native-shader-gaps.md S15 A1). Only with no address scaling, as there: an offset with a stride, or
            // one that is not word aligned, stays refused.
            const u32 stride = insn.Bits(78, 2);
            const u32 offset = insn.Bits(40, 24);
            if (dest != 255 || (insn.words[1] & 0xffU) || (insn.words[2] & ~0xc000U) != 0x0d00003f ||
                (offset & 3) || (offset && stride))
                return fail(index, "native shared increment mode");
            u32 address = insn.Bits(24, 8);
            if (stride && address != 255) {
                emit(MaxwellOp::ShlImmediate | predicate | ScratchB | (u64{address} << 8) |
                    (u64{stride + 1} << 20));
                address = ScratchB;
            }
            mov_imm(ScratchA, 1);
            emit(MaxwellOp::Atoms | predicate | 255 | (u64{address} << 8) | (u64{ScratchA} << 20) |
                (u64{offset >> 2} << 30));
            break;
        }
        case 0x38c: { // ATOMS.ADD/MIN/MAX/OR.U32, naturally aligned shared byte offset.
            const u32 offset = insn.Bits(40, 24);
            const u32 operation = insn.Bits(87, 4);
            if ((operation != 0 && operation != 1 && operation != 2 && operation != 6) ||
                insn.words[2] != (operation << 23) || (offset & 3))
                return fail(index, "native shared atomic mode");
            emit(MaxwellOp::Atoms | predicate | dest |
                (u64{insn.Bits(24, 8)} << 8) | (u64{insn.Bits(32, 8)} << 20) |
                (u64{offset >> 2} << 30) | (u64{operation} << 52));
            break;
        }
        case 0x3a8: { // [merge-atomg-reg] ATOMG.E.ADD.STRONG.GPU U32 through a register address pair, returning the old value.
            // SM70 encoding: address 24..31 with the .E bit at 72, data 32..39, immediate offset 40..63,
            // type 73..75, ordering 76..79, no predicate output (81..83 = PT), operation 87..90 and no
            // uniform-register addressing (bit 91). Only a zero offset and the captured ADD U32 form pass.
            const u32 address = insn.Bits(24, 8), data = insn.Bits(32, 8);
            if (address >= 254 || (address & 1) || data == 255 || insn.Bits(40, 24) ||
                insn.words[2] != 0x001ee100)
                return fail(index, "native global register atomic mode");
            emit(MaxwellOp::Atom | predicate | dest | (u64{address} << 8) |
                (u64{data} << 20) | (u64{1} << 48));
            break;
        }
        case 0x9a8: { // ATOMG.E.ADD.STRONG.GPU U32 through a uniform pointer.
            const u32 address = uniform_register(insn.Bits(64, 6));
            if (insn.Bits(24, 8) != 255 || insn.Bits(40, 24) ||
                (insn.words[2] & ~0x3fU) != 0x081ee140 || address == ~0U || (address & 1))
                return fail(index, "native global atomic mode");
            emit(MaxwellOp::Atom | predicate | dest | (u64{address} << 8) |
                (u64{insn.Bits(32, 8)} << 20) | (u64{1} << 48));
            break;
        }
        case 0xb97: { // SULD.P.2D.IGN, direct descriptor and R, RG, or RGBA channels.
            const u32 binding = insn.Bits(54, 5), offset = insn.Bits(40, 14);
            const u32 coordinate = insn.Bits(24, 8);
            const u32 mask = insn.Bits(72, 4);
            if ((insn.words[2] & ~0xf00U) != 0x001e0000 || (mask != 1 && mask != 3 && mask != 15) ||
                insn.Bits(61, 3) != 3 || binding >= 18 || offset > 0x1fff ||
                insn.Bits(59, 2) || dest == 255 || coordinate > 253 ||
                (mask == 3 && ((dest & 1) || dest > 254)) ||
                (mask == 15 && ((dest & 3) || dest > 252)))
                return fail(index, "native formatted surface load mode");
            if (result.required_texture_buffer != ~0U && result.required_texture_buffer != binding)
                return fail(index, "native surface descriptor buffer conflict");
            result.required_texture_buffer = binding;
            emit(base(MaxwellOp::Suld) | (u64{coordinate} << 8) |
                (u64{mask} << 20) | (u64{3} << 33) | (u64{offset} << 36) | (u64{1} << 51));
            break;
        }
        case 0xb9b: { // SUST.P.2D/array/3D.IGN, all four channels or R alone.
            const u32 binding = insn.Bits(54, 5), offset = insn.Bits(40, 14);
            const u32 data = insn.Bits(32, 8), coordinate = insn.Bits(24, 8);
            const u32 dimension = insn.Bits(61, 3);
            const bool strong = (insn.words[2] & ~0xf00U) == 0x0010a000;
            const u32 store_mask = (insn.words[2] >> 8) & 15;
            if ((!strong && (insn.words[2] & ~0xf00U) != 0x00100000) || (store_mask != 15 && store_mask != 1) ||
                (dimension != 3 && dimension != 4 && dimension != 5) ||
                binding >= 18 || offset > 0x1fff || insn.Bits(59, 2) || data > 252 || coordinate > (dimension == 3 ? 253U : 252U))
                return fail(index, "native formatted surface store mode");
            const bool bindless = result.required_texture_buffer != ~0U && result.required_texture_buffer != binding;
            if (bindless) {
                emit(MaxwellOp::MovCbuf | predicate | ScratchA | (u64{15} << 39) |
                     (u64{offset} << 20) | (u64{binding} << 34));
            } else {
                result.required_texture_buffer = binding;
            }
            if (strong) emit(MaxwellOp::Membar | predicate | (u64{1} << 8));
            emit(MaxwellOp::Sust | predicate | data | (u64{coordinate} << 8) |
                (u64{store_mask} << 20) | (u64{dimension} << 33) |
                (bindless ? (u64{ScratchA} << 39) : (u64{offset} << 36) | (u64{1} << 51)));
            if (strong) emit(MaxwellOp::Membar | predicate | (u64{1} << 8));
            break;
        }
        case 0x213: case 0xa13: case 0xc13: { // IABS.S32 preserves the two's-complement minimum value.
            // 0xc13 reads a uniform register (bit 91 marks the uniform source).
            if (insn.Bits(24, 8) || insn.words[2] != (opcode == 0xc13 ? 0x08000000U : 0U) ||
                (opcode == 0x213 ? insn.words[1] > 255 :
                 opcode == 0xc13 ? (insn.words[1] & ~0xffU) != 0 :
                 (!valid_cbuf() || insn.Bits(62, 2))))
                return fail(index, "native integer absolute mode");
            const u32 source = operand(1, false);
            emit(base(MaxwellOp::I2IRegister) | 0x3a00 | (u64{source} << 20) |
                 (u64{1} << 49));
            break;
        }
        case 0x2be: { // UBREV, full-width bit reversal in the uniform register bank.
            const u32 source = uniform_register(insn.words[1]);
            if (dest >= 63 || source == ~0U || native_predicate != 7 ||
                insn.Bits(24, 8) || insn.words[2] != 0x08000000)
                return fail(index, "native uniform bit reverse mode");
            emit(MaxwellOp::ShrImmediatePt | uniform_register(static_cast<u32>(dest)) | (u64{source} << 8) |
                 (u64{1} << 39) | (u64{1} << 40));
            break;
        }
        case 0x301: // BREV register.
            if (insn.words[2] || insn.words[1] > 255) return fail(index, "native bit reverse mode");
            emit(base(MaxwellOp::ShrImmediate) | (u64{insn.words[1]} << 8) |
                (u64{1} << 39) | (u64{1} << 40));
            break;
        case 0x219: case 0xa19: case 0xc19: { // U32 shifts with a zero word outside the selected result.
            // 0xc19 takes the shift from a uniform register (S15.38: the Ocarina's mesh programs, behind their ISBERD;
            // the form as Frizti/Fritchii fritchii-v5.8.4 4f5c531 accepts it, with the uniform bank bit in words[2]).
            const u32 low = insn.Bits(24, 8), high = insn.Bits(64, 8);
            const u32 shift = opcode == 0xa19   ? materialize(2, 0, ScratchB, false, false)
                              : opcode == 0xc19 ? uniform_register(insn.Bits(32, 8))
                                                : insn.Bits(32, 8);
            const bool right = insn.Bits(76, 1) != 0, high_result = insn.Bits(80, 1) != 0;
            // SHF.R.U64 Rd, Ra, Rb, Rc: the low word of the funnel, shift in a register (S15.58 item 2; Fritchii 4f5c531).
            // A shift of 64 or more gives 0 here. That is an assumption (S15-D38): the immediate form's note says the
            // hardware clamps a U64 shift to 63, which would give high >> 31; the reference does the same as here.
            if (opcode == 0x219 && insn.words[1] <= 255 && (insn.words[2] & ~0xffU) == 0x00001200U) {
                right_shift_u64_low(static_cast<u32>(dest), low, high, shift);
                break;
            }
            const u32 known_bits = 0x000118ffU | (opcode == 0xc19 ? 0x08000000U : 0U);
            if ((opcode != 0xa19 && insn.words[1] > 255) || shift == ~0U ||
                (opcode == 0xa19 && insn.Bits(62, 2)) || insn.Bits(73, 2) != 3 ||
                (insn.words[2] & ~known_bits) != 0x00000600U ||
                (right ? (high_result ? low != 255 : high != 255) : (high_result || high != 255)))
                return fail(index, "native register shift mode");
            emit(base(right ? MaxwellOp::ShfRightRegister : MaxwellOp::ShfLeftRegister) |
                (u64{right ? (high_result ? high : low) : 255U} << 8) | (u64{shift} << 20) |
                (u64{right ? 255U : low} << 39) | (u64{insn.Bits(75, 1)} << 50));
            break;
        }
        case 0x300: case 0xd00: { // FLO, including a uniform source.
            if ((insn.words[2] & ~(0x600U | (opcode == 0xd00 ? 0x08000000U : 0U))) != 0x000e0000U)
                return fail(index, "native leading bit mode");
            const u32 source = operand(1, false);
            emit(base(MaxwellOp::FloRegister) | (u64{source} << 20) |
                (u64{insn.Bits(63, 1)} << 40) | (u64{insn.Bits(74, 1)} << 41) |
                (u64{insn.Bits(73, 1)} << 48));
            break;
        }
        case 0x2bf: { // UPOPC URd, URb: POPC of the uniform's register (S15.63 item 2; Fritchii 4f5c531).
            const u32 target = uniform_register(static_cast<u32>(dest));
            const u32 source = uniform_register(insn.Bits(32, 8));
            if (dest == 63 || target == ~0U || source == ~0U || (insn.words[1] & ~0x800000ffU) ||
                insn.words[2] != 0x08000000 || native_predicate != 7)
                return fail(index, "native uniform population count mode");
            emit(MaxwellOp::PopcRegister | predicate | target | (u64{source} << 20) | (u64{insn.Bits(63, 1)} << 40));
            break;
        }
        case 0x309: case 0xd09: { // POPC, including a uniform source.
            if (insn.words[2] != (opcode == 0xd09 ? 0x08000000U : 0U))
                return fail(index, "native population count mode");
            const u32 source = operand(1, false);
            emit(base(MaxwellOp::PopcRegister) | (u64{source} << 20) | (u64{insn.Bits(63, 1)} << 40));
            break;
        }
        case 0x95c:
            if (insn.words[0] != 0x795c || insn.words[1] != 4 || insn.words[2] != 0x00300000 ||
                std::find(verified_traps.begin(), verified_traps.end(), index * sizeof(Instruction)) == verified_traps.end())
                return fail(index, "native trap requires a verified uniform guard");
            emit(MaxwellOp::Nop | predicate);
            break;
        case 0x918:
            if (insn.words[1] || insn.words[2]) return fail(index, "native NOP mode");
            emit(MaxwellOp::Nop | predicate);
            break;
        case 0x992: { // MEMBAR.SC: preserve workgroup/device visibility.
            const u32 scope = insn.Bits(76, 3);
            if (insn.words[1] || insn.words[2] != (scope << 12) ||
                (scope != 0 && scope != 2 && scope != 3 && scope != 5))
                return fail(index, "native memory barrier scope");
            const u32 legacy_scope = scope == 0 ? 0 : scope == 2 ? 1 : scope == 3 ? 2 : 3;
            emit(MaxwellOp::Membar | predicate | (u64{legacy_scope} << 8));
            break;
        }
        case 0x9ab: // ERRBAR: wait for prior memory operations on the host backend.
            if (insn.words[1] || insn.words[2]) return fail(index, "native error barrier mode");
            emit(MaxwellOp::Membar | predicate | (u64{1} << 8));
            break;
        case 0xb1d: // BAR.SYNC 0, full workgroup.
            if (insn.words[1] || (insn.words[2] & ~0x10000U) || native_predicate != 7)
                return fail(index, "native workgroup barrier mode");
            emit(MaxwellOp::Bar | predicate | (u64{1} << 43) |
                (u64{1} << 44) | (u64{1} << 39) | (u64{7} << 39));
            break;
        case 0x388: case 0x984: case 0x988: { // Shared memory load/store with scaled register offsets.
            const u32 width = insn.Bits(73, 3), stride = insn.Bits(78, 2);
            const u32 uniform_source = opcode == 0x988 ? insn.Bits(64, 8) : insn.Bits(32, 8);
            const bool uniform_address = ((opcode == 0x984 && insn.words[2] == 0x08000800) ||
                (opcode == 0x988 && (insn.words[2] & ~0xffU) == 0x08000800)) &&
                insn.Bits(24, 8) == 255 && uniform_register(uniform_source) != ~0U;
            if (!uniform_address && (opcode == 0x988 || width > 6 || insn.words[2] != ((width << 9) | (stride << 14)) ||
                (opcode == 0x984 && insn.Bits(32, 8))))
                return fail(index, "native shared memory addressing mode");
            u32 address = uniform_address ? uniform_register(uniform_source) : insn.Bits(24, 8);
            if (stride && address != 255) {
                emit(MaxwellOp::ShlImmediate | predicate | ScratchA |
                    (u64{address} << 8) | (u64{stride + 1} << 20));
                address = ScratchA;
            }
            u32 data = (opcode == 0x388 || opcode == 0x988) ? insn.Bits(32, 8) : static_cast<u32>(dest);
            const u32 count = width == 5 ? 2U : width == 6 ? 4U : 1U;
            if ((opcode == 0x388 || opcode == 0x988) && data == 255 && count > 1) {
                if (address == ScratchA) {
                    emit(MaxwellOp::MovRegister | predicate | ScratchE | (u64{ScratchA} << 20) | (u64{15} << 39));
                    address = ScratchE;
                }
                for (u32 component = 0; component < count; ++component) mov_imm(ScratchA + component, 0);
                data = ScratchA;
            } else if ((data != 255 && data + count > reserved_register) || (data == 255 && count != 1)) {
                return fail(index, "native shared register vector overlaps uniform state");
            }
            emit(((opcode == 0x388 || opcode == 0x988) ? MaxwellOp::Sts : MaxwellOp::Lds) |
                predicate | data | (u64{address} << 8) | (u64{insn.Bits(40, 24)} << 20) |
                (u64{width} << 48));
            break;
        }
        case 0x919: case 0x9c3: { // S2R / S2UR: special registers the Maxwell S2R handles.
            // Same numbering as Maxwell (list from Eglantine): lane id (0), invocation id/info,
            // Y direction, thread kill (17-19, 29; Donkey Kong Bananza's geometry programs read
            // invocation info), W scale factors (30-31), thread and workgroup ids, lane masks.
            const u32 special = insn.Bits(72, 8);
            if (special == 132 && !insn.words[1] && insn.words[2] == (special << 8)) {
                // SR_VARIABLE_RATE: without variable-rate shading every fragment is 1x1, its width
                // and height in bytes 1 and 2.
                const u32 target = opcode == 0x9c3 ? uniform_register(static_cast<u32>(dest)) : static_cast<u32>(dest);
                if (target == ~0U) return fail(index, "native uniform special destination");
                mov_imm(target, 0x00010100);
                break;
            }
            if (insn.words[1] || insn.words[2] != (special << 8) ||
                (special != 0 && (special < 17 || special > 19) && (special < 29 || special > 35) &&
                 special != 37 && special != 38 && special != 39 &&
                 special != 56 && special != 57 && special != 58 && special != 59 && special != 60))
                return fail(index, "native special register");
            const u32 target = opcode == 0x9c3 ? uniform_register(static_cast<u32>(dest)) : static_cast<u32>(dest);
            if (target == ~0U) return fail(index, "native uniform special destination");
            emit(MaxwellOp::S2R | predicate | target | (u64{special} << 20));
            break;
        }
        case 0x28c: case 0x88c: { // UISETP with independent uniform predicate accumulation.
            const u32 output = insn.Bits(81, 3), condition = insn.Bits(87, 3);
            const u32 combine = insn.Bits(74, 2);
            const u32 a = uniform_register(insn.Bits(24, 8)), b = opcode == 0x88c ? ScratchC : uniform_register(insn.Bits(32, 8));
            // A uniform guard UPn (bits 12-15) is P(6-n) of the bank loaded below; a false guard leaves UP(output) as
            // loaded, so the write-back keeps it (Fritchii fritchii-v5.8.4 4f5c531, guard_slot). !UPT is refused.
            if (output == 7 || insn.Bits(84, 3) != 7 || insn.Bits(72, 1) || combine > 2 ||
                native_predicate == 15 || a == ~0U || b == ~0U)
                return fail(index, "native uniform comparison mode");
            const u32 temporary = 6 - output, mask = 1U << temporary;
            const u32 guard = native_predicate == 7 ? 7U : (native_predicate & 8) | (6 - (native_predicate & 7));
            // Unconditional: `predicate` would read the guest's P(n) for the uniform guard UPn.
            if (opcode == 0x88c) emit(MaxwellOp::Mov32Immediate | (u64{7} << 16) | ScratchC | (u64{15} << 12) | (u64{insn.words[1]} << 20));
            emit(MaxwellOp::P2RImmediatePt | ScratchD | (u64{255} << 8) | (u64{0x7f} << 20));
            emit(MaxwellOp::R2PImmediatePt | (u64{UniformPredicates} << 8) | (u64{0x7f} << 20));
            emit(MaxwellOp::ISetpRegister | (u64{guard} << 16) | 7 | (u64{temporary} << 3) |
                (u64{a} << 8) | (u64{b} << 20) | (u64{condition == 7 ? 7 : 6 - condition} << 39) |
                (u64{insn.Bits(90, 1)} << 42) | (u64{combine} << 45) |
                (u64{insn.Bits(73, 1)} << 48) | (u64{insn.Bits(76, 3)} << 49));
            emit(MaxwellOp::P2RImmediatePt | UniformPredicates | (u64{UniformPredicates} << 8) | (u64{mask} << 20));
            emit(MaxwellOp::R2PImmediatePt | (u64{ScratchD} << 8) | (u64{0x7f} << 20));
            break;
        }
        case 0x287: case 0x887: { // USEL; preserve ordinary predicates.
            const u32 condition = insn.Bits(87, 3);
            const u32 target = uniform_register(static_cast<u32>(dest));
            const u32 a = uniform_register(insn.Bits(24, 8)), b = opcode == 0x887 ? ScratchC : uniform_register(insn.Bits(32, 8));
            // The guard of a uniform instruction is a uniform predicate UPn (bits 12-15), swapped in from R239 bit 6-n
            // as P(6-n) like the condition (Fritchii fritchii-v5.8.4 4f5c531, guard_slot); a false guard keeps the
            // target. !UPT would never run and is refused, as the other uniform guards are.
            const u32 guard = insn.Bits(12, 4);
            if (condition > 6 || target == ~0U || a == ~0U || b == ~0U || guard == 15 ||
                (insn.words[2] & ~0x07800000U) != 0x08000000U)
                return fail(index, "native uniform select mode");
            if (opcode == 0x887 && guard == 7 && index > 0 && insn.words[1] <= 0x7ffff &&
                code[index - 1].Bits(0, 12) == 0x88c &&
                code[index - 1].Bits(24, 8) == insn.Bits(24, 8) &&
                code[index - 1].words[1] == insn.words[1] &&
                code[index - 1].words[2] == (0x0bf01070U | (condition << 17)) &&
                insn.words[2] == (0x08000000U | (condition << 23))) {
                // Preserve the unsigned clamp idiom for indirect-table analysis.
                emit(MaxwellOp::IMnmxImmediatePt | target | (u64{a} << 8) |
                     (u64{insn.words[1]} << 20) | (u64{7} << 39));
                break;
            }
            // Unconditional: `predicate` would read the guest's P(n) for the uniform guard UPn.
            if (opcode == 0x887) emit(MaxwellOp::Mov32Immediate | (u64{7} << 16) | ScratchC | (u64{15} << 12) | (u64{insn.words[1]} << 20));
            const u32 temporary = 6 - condition, guard_slot = 6 - (guard & 7);
            const u32 mask = (1U << temporary) | (guard != 7 ? 1U << guard_slot : 0U);
            emit(MaxwellOp::P2RImmediatePt | ScratchD | (u64{255} << 8) | (u64{mask} << 20));
            emit(MaxwellOp::R2PImmediatePt | (u64{UniformPredicates} << 8) | (u64{mask} << 20));
            emit(MaxwellOp::SelRegister | (u64{guard == 7 ? 7U : (guard & 8) | guard_slot} << 16) | target |
                (u64{a} << 8) | (u64{b} << 20) | (u64{temporary} << 39) | (u64{insn.Bits(90, 1)} << 42));
            emit(MaxwellOp::R2PImmediatePt | (u64{ScratchD} << 8) | (u64{mask} << 20));
            break;
        }
        case 0x381: case 0x981: { // LDG.E of 8 to 128 bits with scalar or uniform address words.
            u32 address = insn.Bits(24, 8);
            // Sizes as Maxwell's: U8, S8, U16, S16, 32, 64, 128.
            const u32 size = insn.Bits(73, 3);
            u32 load_predicate = 0;
            if (size > 6 || dest > 247 ||
                (size == 6 && ((dest & 3) || dest > 244)) ||
                (size == 5 && ((dest & 1) || dest > 246)))
                return fail(index, "native global vector load mode");
            if (opcode == 0x381) {
                if ((insn.words[2] & ~(0xe00U | 0x2000U)) != 0x001e8100 || insn.Bits(32, 8) ||
                    (address & 1) || address > 246)
                    return fail(index, "native global vector load mode");
            } else {
                const u32 uniform_address = uniform_register(insn.Bits(32, 6));
                const bool descriptor_address = (insn.words[2] & ~0xe00U) == 0x0c1e1100;
                // [merge-ldg-pred] Bits 64-67 are a reversed predicate operand (index 7 - bits 64-66,
                // negate in bit 67): when it is false the load returns zero. The default (0) is PT.
                load_predicate = descriptor_address ? 0U : insn.Bits(64, 4);
                if ((!descriptor_address && (insn.words[2] & ~(0xe00U | 0x04000000U | 0x2000U | 0xfU)) != 0x081e8100) ||
                    (load_predicate && (native_predicate != 7 || (load_predicate & 7) == 0)) ||
                    insn.Bits(38, 2) || uniform_address == ~0U || (uniform_address & 1))
                    return fail(index, "native global load uniform addressing mode");
                if (descriptor_address) {
                    if ((address & 1) || address + 2 > reserved_register)
                        return fail(index, "native descriptor load address pair");
                } else if (address == 255) address = uniform_address;
                else {
                    if (insn.Bits(90, 1) && ((address & 1) || address > 246))
                        return fail(index, "native global load register address pair");
                    emit(MaxwellOp::IAddRegister | predicate | ScratchA | (u64{uniform_address} << 8) |
                         (u64{address} << 20) | (u64{1} << 47));
                    emit(MaxwellOp::IAddRegister | predicate | ScratchB | (u64{uniform_address + 1} << 8) |
                         (u64{insn.Bits(90, 1) ? address + 1 : 255} << 20) | (u64{1} << 43));
                    address = ScratchA;
                }
            }
            if (load_predicate) {
                // Zero the destination, then load under the load's own predicate.
                for (u32 i = 0; i < (size == 6 ? 4U : size == 5 ? 2U : 1U); ++i)
                    emit(MaxwellOp::MovRegister | predicate | (dest + i) | (u64{255} << 20) | (u64{15} << 39));
                predicate = u64{(7 - (load_predicate & 7)) | ((load_predicate >> 3) << 3)} << 16;
            }
            const bool strong = insn.Bits(77, 4) == 5;
            // Conservatively order CTA-strong loads at device scope on every stage.
            if (strong) emit(MaxwellOp::Membar | predicate | (u64{1} << 8));
            emit(base(MaxwellOp::Ldg) | (u64{address} << 8) |
                 (u64{insn.Bits(40, 24)} << 20) | (u64{1} << 45) | (u64{size} << 48));
            if (strong) emit(MaxwellOp::Membar | predicate | (u64{1} << 8));
            break;
        }
        case 0x386: case 0x986: { // Global stores retain consecutive words and their 64-bit address.
            const u32 data = insn.Bits(32, 8);
            u32 address = insn.Bits(24, 8);
            bool extended = insn.Bits(72, 1) != 0;
            const u32 width = insn.Bits(73, 3);
            const bool sized_store = opcode == 0x986 &&
                (insn.words[2] & ~(0x3fU | 0xe00U)) == 0x0c101100 &&
                (width == 0 || width == 2 || width == 4 || width == 5);
            // U8, S8, U16 and S16 stores take one register and need no splitting.
            const bool narrow = !sized_store && width < 4;
            if (narrow && data != 255 && data >= reserved_register)
                return fail(index, "native global store width/register range");
            // RZ as data stores zeros of any width: each word reads RZ (the loop below), nothing to align or range-check.
            if (!sized_store && !narrow && (width > 6 || (data != 255 &&
                ((data & ((1U << (width - 4)) - 1)) || data + (1U << (width - 4)) > reserved_register))))
                return fail(index, "native global store width/register range");
            if (sized_store && width == 5 && ((data & 1) || data + 2 > reserved_register))
                return fail(index, "native global store data pair");
            if (opcode == 0x986) {
                const u32 uniform_address = uniform_register(insn.Bits(64, 6));
                if ((!sized_store && (insn.words[2] & ~(0x04000000U | 0x3fU)) != (0x0810a100U | (width << 9))) ||
                    uniform_address == ~0U || (uniform_address & 1) || !extended)
                    return fail(index, "native global store uniform addressing mode");
                if (sized_store) {
                    if ((address & 1) || address + 2 > reserved_register)
                        return fail(index, "native descriptor store address pair");
                } else if (address == 255) address = uniform_address;
                else {
                    if (insn.Bits(90, 1) && ((address & 1) || address >= 254))
                        return fail(index, "native global store register address pair");
                    emit(MaxwellOp::IAddRegister | predicate | ScratchA | (u64{uniform_address} << 8) |
                        (u64{address} << 20) | (u64{1} << 47));
                    emit(MaxwellOp::IAddRegister | predicate | ScratchB | (u64{uniform_address + 1} << 8) |
                        (u64{insn.Bits(90, 1) ? address + 1 : 255} << 20) | (u64{1} << 43));
                    address = ScratchA;
                }
            } else if (insn.words[2] != (0x0010a100U | (width << 9))) {
                return fail(index, "native global store register addressing mode");
            }
            if (sized_store || narrow) {
            emit(MaxwellOp::Stg | predicate | data |
                (u64{address} << 8) | (u64{insn.Bits(40, 24)} << 20) |
                (u64{extended} << 45) | (u64{width} << 48));
            } else {
            const s32 displacement = static_cast<s32>(insn.Bits(40, 24) << 8) >> 8;
            const u32 words = 1U << (width - 4);
            if (displacement > 0x7fffff - static_cast<s32>((words - 1) * 4))
                return fail(index, "native global store displacement range");
            for (u32 word = 0; word < words; ++word)
                emit(MaxwellOp::Stg | predicate | (data == 255 ? 255U : data + word) |
                     (u64{address} << 8) | (u64{static_cast<u32>(displacement + word * 4) & 0xffffffU} << 20) |
                     (u64{extended} << 45) | (u64{4} << 48));
            }
            break;
        }
        // Geometry shader instructions, from Eglantine (c31a22ebe6, 45bd8157e4).
        case 0x324: case 0x924: { // OUT: geometry output (register or immediate stream).
            if (!geometry) return fail(index, "unsupported native opcode");
            // Ampere: Rd 16-23 (the new output handle), Ra 24-31 (the old one), the stream in Rb
            // 32-39 or the immediate 32-63; 78-79 emit (1), cut (2) or both, 0 is OUTFINAL.
            // Maxwell OUT: Rd 0-7, Ra 8-15, stream Rb 20-27 or imm20 20-38, emit 39, cut 40. The
            // host keeps no output handle, so OUTFINAL only passes the handle through.
            const u32 type = insn.Bits(78, 2);
            if (insn.Bits(80, 12) || insn.Bits(64, 14)) return fail(index, "native OUT mode");
            const u32 a = insn.Bits(24, 8);
            if (type == 0) {
                if (dest != 255) emit(base(MaxwellOp::MovRegister) | (u64{15} << 39) | (u64{a} << 20));
                break;
            }
            if (opcode == 0x324) {
                emit(base(MaxwellOp::OutRegister) | (u64{a} << 8) | (u64{insn.Bits(32, 8)} << 20) |
                     (u64{type} << 39));
            } else {
                if (insn.words[1] >= (1U << 19)) return fail(index, "native OUT stream immediate");
                emit(base(MaxwellOp::OutImmediate) | (u64{a} << 8) | (u64{insn.words[1]} << 20) |
                     (u64{type} << 39));
            }
            break;
        }
        case 0x34e: { // LEPC: load this native instruction's address as a register pair.
            if (!geometry) return fail(index, "unsupported native opcode");
            if (insn.Bits(24, 8) || insn.words[1] || insn.words[2] || dest == 254 ||
                native_predicate != 7)
                return fail(index, "native program counter load mode");
            if (dest == 255) break;
            const u64 address = native_code_address + u64{index} * sizeof(Instruction);
            mov_imm(static_cast<u32>(dest), static_cast<u32>(address));
            mov_imm(static_cast<u32>(dest) + 1, static_cast<u32>(address >> 32));
            break;
        }
        case 0x357: // Set the native geometry exit stub; host geometry invocations need no stub.
            if (!geometry) return fail(index, "unsupported native opcode");
            if (insn.Bits(16, 8) || insn.words[1] || insn.words[2] || native_predicate != 7)
                return fail(index, "native geometry exit setup mode");
            break;
        case 0x80d: { // CSMTEST (a test of shading-mode state): outputs are taken as false.
            // DECLARED CONCESSION (AGENTS 4), grade hypothesis, shared with the reference forks (Eglantine, Lichii): Kirby Air
            // Riders runs "CSMTEST P0" followed by "@P0 EXIT" (11cc243400@100, 11cc5fc300@430), and Eden models no coarse or
            // variable shading state, so the test is taken as false and the shader never leaves there. Neither NAK nor the
            // ISA table documents the instruction, so nothing here proves it. With PT in both output fields the instruction
            // writes nothing and a NOP is exact. Any other field (input predicate, operand bits in 16-31) stays refused.
            const u32 first = insn.Bits(81, 3), second = insn.Bits(84, 3);
            // Bits 64-80 select the test; only the two selector values the captures show (0x0000 with both outputs PT,
            // 0x6000 with P0) are accepted, the operand word (32-63) does not matter once the result is a constant.
            const u32 selector = insn.words[2] & 0x1ffffU;
            if (insn.Bits(16, 16) || insn.Bits(87, 4) != 7 || (selector != 0 && selector != 0x6000))
                return fail(index, "native CSM test mode");
            bool live = false;
            // Every PSETP runs under the instruction's own guard. A write to the guard's predicate must therefore come last,
            // or the next write would no longer run (S12-B1): both outputs are false whenever the guard passed. The guard
            // seen by Maxwell is bits 16-18 of `predicate` (a uniform guard is carried by P6).
            const u32 guard = static_cast<u32>((predicate >> 16) & 7);
            const std::array<u32, 2> ordered = (first == guard) ? std::array<u32, 2>{second, first}
                                                                : std::array<u32, 2>{first, second};
            for (size_t i = 0; i < ordered.size(); ++i) {
                const u32 target = ordered[i];
                if (target == 7 || (i == 1 && target == ordered[0])) continue; // PT is not written; a repeat adds nothing
                live = true;
                emit(MaxwellOp::PSetp | predicate | (u64{target} << 3) | 7 | (u64{7} << 12) |
                     (u64{1} << 15) | (u64{7} << 29) | (u64{7} << 39)); // PSETP: P(target) = false
            }
            if (!live) emit(MaxwellOp::Nop | predicate); // NOP
            break;
        }
        case 0x957: // Finish the geometry exit stub; the shader's own EXIT follows.
            if (!geometry) return fail(index, "unsupported native opcode");
            emit(MaxwellOp::Nop | predicate); // NOP
            break;
        case 0x923: // ISBERD
        case 0x927: { // ISBEWR
            if (geometry) {
                // A vertex's stage buffer entry, which only ALD reads. Ra passes through, as Maxwell's ISBERD does.
                if (opcode != 0x923 || insn.Bits(75, 5) || insn.Bits(40, 24))
                    return fail(index, "native geometry ISBERD mode");
                if (dest != 255) {
                    emit(base(MaxwellOp::MovRegister) | (u64{15} << 39) | (u64{insn.Bits(24, 8)} << 20));
                }
                break;
            }
            // B4 (docs/native-shader-gaps.md S15.37; encoding as Frizti/Fritchii fritchii-v5.8.4 4f5c531 reads it):
            // the stage buffer of task and mesh programs. Ampere: Ra 24-31, offset 40-63, ISBERD dest 16-23, ISBEWR
            // data 32-39; 75 = .32 (else U8), 76-77 = 3 .ATTR (0 the map region), 78 = .SKEW, 79 = .O (output buffer).
            // Kept as a pseudo instruction (Maxwell 0xefc0, free there) that the frontend reads for the task and mesh
            // stages only and refuses in any other: data/dest 0-7, Ra 8-15, offset 20-43, .32 44, .ATTR 45, .SKEW 46,
            // .O 47, write 48.
            const bool write = opcode == 0x927;
            const u32 region = insn.Bits(76, 2);
            const bool output = insn.Bits(79, 1) != 0;
            if ((insn.words[2] & ~0xf800U) != 0 || (region != 0 && region != 3) || write != output ||
                (!write && region != 3) || (!write && dest == 255))
                return fail(index, "native stage buffer access mode");
            emit(MaxwellOp::IsbeNx2 | predicate | (write ? u64{insn.Bits(32, 8)} : u64{dest}) |
                 (u64{insn.Bits(24, 8)} << 8) | (u64{insn.Bits(40, 24)} << 20) |
                 (u64{insn.Bits(75, 1)} << 44) | (u64{region == 3} << 45) |
                 (u64{insn.Bits(78, 1)} << 46) | (u64{output} << 47) | (u64{write} << 48));
            break;
        }
        case 0x95b: // Fragment discard; execution predicate is preserved.
            if (insn.words[1] || insn.words[2] != 0x03800000)
                return fail(index, "native fragment discard mode");
            emit(MaxwellOp::Kil | predicate);
            break;
        case 0x311: { // F2I.FTZ.U64.TRUNC, scalar register input and paired output
            if (insn.words[2] != 0x0021d800 || (insn.words[1] & ~0xffU) ||
                insn.Bits(24, 8) || (dest & 1) || dest >= 254)
                return fail(index, "native unsigned 64-bit float conversion mode");
            emit(base(MaxwellOp::F2IRegister) | (u64{3} << 8) | (u64{2} << 10) |
                 (u64{insn.Bits(32, 8)} << 20) | (u64{3} << 39) | (u64{1} << 44));
            break;
        }
        case 0x305: case 0xb05: case 0xd05: { // F2I NTZ, register/constant-buffer/uniform source
            // Bit 91 is part of the uniform-register form's encoding.
            const u32 mode = insn.words[2] & ~(opcode == 0xd05 ? 0x08000000U : 0U);
            // F16 source: bit 72 signs the result as in the other forms, bit 60 picks H0/H1.
            const bool half = opcode == 0x305 && (mode & ~0x100U) == 0x0010f000;
            const bool small = mode == 0x00212800;
            const bool floor = (mode & ~0x10100U) == 0x00207000;
            const bool nearest = (mode & ~0x10100U) == 0x00203000;
            const bool round_up = (mode & ~0x10100U) == 0x0020b000;
            // F2I.S8 (Donkey Kong Bananza) and F2I.U16/S16.TRUNC, from Eglantine.
            const bool signed_byte = opcode == 0x305 && mode == 0x0021e100;
            const bool short_trunc = opcode == 0x305 && (mode & ~0x100U) == 0x0021e800;
            // Bit 62: |Rs| on the register form (F2I.FTZ.U16.NTZ R26, |R42|).
            const bool absolute = opcode == 0x305 && !half && insn.Bits(62, 1);
            // Bit 63: -Rs (S9 family 2, Fritchii c9ebb5c3 shape: Ocarina F2I.S32 R3 = -R19, word 00037305 80000013).
            const bool negate = opcode == 0x305 && !half && insn.Bits(63, 1);
            if ((!half && !small && !floor && !nearest && !round_up && !signed_byte && !short_trunc &&
                 (mode & ~0x10100U) != 0x0020f000) ||
                (opcode != 0xb05 && (insn.words[1] & (half ? 0xefffff00U : 0xffffff00U & ~((absolute ? 0x40000000U : 0U) | (negate ? 0x80000000U : 0U))))) ||
                (opcode == 0xd05 && uniform_register(insn.Bits(32, 8)) == ~0U)) {
                return fail(index, "native float-to-integer conversion mode");
            }
            const bool is_signed = insn.Bits(72, 1);
            u32 source = opcode == 0xb05 ? materialize(2, 0, ScratchC, insn.Bits(62, 1) != 0, insn.Bits(63, 1) != 0) // [merge-audit-f2i]
                       : opcode == 0xd05 ? uniform_register(insn.Bits(32, 8)) : insn.Bits(32, 8);
            if (half) {
                extract_half({source, insn.Bits(60, 1) ? 3U : 2U, false, false}, 0, ScratchC);
                source = ScratchC;
            }
            // R252 rather than Eglantine's R249: programs here may use registers up to R249.
            // The unsigned path below reads it into R250 before reusing R252.
            if (absolute || negate) source = materialize(0, source, ScratchC, absolute, negate);
            if (!is_signed) {
                // Clear NaNs without consuming a guest predicate. Clamp the
                // conversion below 2^32, retaining an overflow mask for saturation.
                emit(MaxwellOp::FSetRegister | predicate | ScratchA | (u64{source} << 8) |
                     (u64{source} << 20) | (u64{7} << 39) | (u64{7} << 48));
                emit(MaxwellOp::LopRegister | predicate | ScratchA | (u64{source} << 8) |
                     (u64{ScratchA} << 20) | (u64{7} << 48));
                if (!small && !short_trunc) {
                mov_imm(ScratchC, 0x4f800000);
                emit(MaxwellOp::FSetRegister | predicate | ScratchB | (u64{ScratchA} << 8) |
                     (u64{ScratchC} << 20) | (u64{7} << 39) | (u64{6} << 48));
                mov_imm(ScratchC, 0x4f7fffff);
                emit(MaxwellOp::FMnmxRegister | predicate | ScratchA | (u64{ScratchA} << 8) |
                     (u64{ScratchC} << 20) | (u64{7} << 39));
                }
                source = ScratchA;
            }
            emit(base(MaxwellOp::F2IRegister) | (u64{small || signed_byte || short_trunc ? 1U : 2U} << 8) | (u64{2} << 10) |
                 (u64{is_signed} << 12) | (u64{source} << 20) |
                 (u64{small || nearest ? 0U : floor ? 1U : round_up ? 2U : 3U} << 39) |
                 (u64{insn.Bits(80, 1)} << 44));
            if (signed_byte) {
                // Convert to signed 16 bits, then saturate to the signed 8-bit range.
                emit(base(MaxwellOp::I2IRegister) | (u64{1} << 10) | (u64{1} << 12) |
                     (u64{1} << 13) | (dest << 20) | (u64{1} << 50));
            }
            if (!is_signed && !small && !short_trunc) {
                emit(base(MaxwellOp::LopRegister) | (dest << 8) | (u64{ScratchB} << 20) |
                     (u64{1} << 41) | (u64{7} << 48));
            }
            break;
        }
        case 0x370: { // Bindless TXQ dimensions from a handle/mip register pair.
            const u32 mask = insn.Bits(72, 4), source = insn.Bits(24, 8);
            if (insn.words[1] != 0x08000000 || insn.Bits(64, 8) != 255 ||
                (mask != 1 && mask != 3 && mask != 8) ||
                (insn.words[2] & ~0xf00U) != 255 || source > 253 || dest >= 254)
                return fail(index, "native bindless texture dimension query mode");
            emit(MaxwellOp::TxqBindless | predicate | dest | (u64{source} << 8) |
                 (u64{1} << 22) | (u64{mask} << 31) | (u64{insn.Bits(90, 1)} << 49));
            break;
        }
        case 0xb6f: { // TXQ dimensions or mip count, any component mask (from Eglantine).
            // Up to two results go to Rd, Rd+1 directly (Donkey Kong Bananza queries the width
            // alone); more, with a second destination (bits 64-71) for the third and fourth, come
            // out packed in scratch and are copied as for TEX.
            const u32 mask = insn.Bits(72, 4), components = static_cast<u32>(std::popcount(mask));
            const u32 second_dest = insn.Bits(64, 8);
            const bool direct = second_dest == 255;
            if (insn.Bits(59, 5) || mask == 0 || (direct && components > 2) ||
                insn.Bits(76, 14) || insn.Bits(91, 1) || insn.Bits(54, 5) >= 18 ||
                insn.Bits(40, 14) > 0x1fff ||
                (direct ? (components == 2 && (dest & 1)) || dest >= 254
                        : dest >= 248 || second_dest >= 248))
                return fail(index, "native texture dimension query mode");
            const u32 binding = insn.Bits(54, 5);
            if (result.required_texture_buffer != ~0U && result.required_texture_buffer != binding)
                return fail(index, "native texture descriptor buffer conflict");
            result.required_texture_buffer = binding;
            emit(MaxwellOp::Txq | predicate | (direct ? dest : ScratchA) | (u64{insn.Bits(24, 8)} << 8) |
                 (u64{1} << 22) | (u64{mask} << 31) | (u64{insn.Bits(40, 14)} << 36) |
                 (u64{insn.Bits(90, 1)} << 49));
            for (u32 i = 0; !direct && i < components; ++i) {
                const u32 target = i < 2 ? (dest == 255 ? 255U : static_cast<u32>(dest) + i) : second_dest + (i - 2);
                if (target != 255)
                    emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) | (u64{ScratchA + i} << 20));
            }
            break;
        }
        case 0xb69: { // TMML.LOD 2D, one selected fixed-point LOD result.
            const u32 binding = insn.Bits(54, 5), offset = insn.Bits(40, 14);
            const u32 coordinates = insn.Bits(24, 8), mask = insn.Bits(72, 4);
            if (insn.Bits(32, 8) != 255 || insn.Bits(59, 2) ||
                insn.Bits(61, 3) != 1 || insn.Bits(64, 8) != 255 ||
                (mask != 1 && mask != 2) || insn.Bits(76, 16) ||
                binding >= 18 || offset > 0x1fff || dest >= reserved_register ||
                coordinates + 1 >= reserved_register)
                return fail(index, "native texture mipmap level query mode");
            if (result.required_texture_buffer != ~0U && result.required_texture_buffer != binding)
                return fail(index, "native texture descriptor buffer conflict");
            result.required_texture_buffer = binding;
            emit(base(MaxwellOp::Tmml) | (u64{coordinates} << 8) |
                 (u64{2} << 28) | (u64{mask} << 31) | (u64{offset} << 36));
            break;
        }
        case 0xb63: { // TLD4.SCR.2D, selected gathered values packed across two outputs.
            const u32 binding = insn.Bits(54, 5), offset = insn.Bits(40, 14);
            const u32 second = insn.Bits(64, 8), mask = insn.Bits(72, 4);
            const u32 count = static_cast<u32>(std::popcount(mask));
            if (insn.Bits(61, 3) == 5 && !insn.Bits(59, 1) && insn.Bits(60, 1) && mask && !insn.Bits(76, 5) && // [merge-tld4-array]
                insn.Bits(81, 3) == 7 && !insn.Bits(89, 1) && !insn.Bits(91, 1) &&
                binding < 18 && offset <= 0x1fff &&
                (second != 255 ? count >= 3 : count <= 2) && dest + 1 < reserved_register &&
                (count == 1 || !(dest & 1)) &&
                (second == 255 || ((count < 4 || !(second & 1)) && second + 1 < reserved_register)) &&
                insn.Bits(24, 8) + 1 < reserved_register && insn.Bits(32, 8) < reserved_register) {
                // Array gather: coordinates are packed from R250 as {array, x, y}; the components
                // come back packed from R250 in mask order.
                if (result.required_texture_buffer != ~0U && result.required_texture_buffer != binding)
                    return fail(index, "native texture descriptor buffer conflict");
                result.required_texture_buffer = binding;
                const auto copy = [&](u32 target, u32 source) {
                    emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) | (u64{source} << 20));
                };
                copy(ScratchA, insn.Bits(24, 8));
                copy(ScratchB, insn.Bits(24, 8) + 1);
                copy(ScratchC, insn.Bits(32, 8));
                emit(MaxwellOp::Tld4 | (u64{insn.Bits(87, 2)} << 56) | predicate | ScratchA |
                     (u64{ScratchA} << 8) | (u64{3} << 28) | (u64{mask} << 31) | (u64{offset} << 36) |
                     (u64{insn.Bits(90, 1)} << 49) | (u64{7} << 51));
                for (u32 component = 0; component < count; ++component)
                    copy(component < 2 ? static_cast<u32>(dest) + component : second + component - 2,
                         ScratchA + component);
                break;
            }
            if (insn.Bits(76, 4) && !insn.Bits(80, 1)) {
                // Gather with texel offsets (bits 76-77: 1 one packed offset word, 2 per-pixel offsets in two words),
                // a depth reference (bit 78) or half results (bit 79), 2D or 2D array. Ra holds the coordinates
                // (the array index first); with offsets or a reference Rb holds those after them, otherwise the
                // coordinate list splits evenly across Ra and Rb. Maxwell TLD4 takes the same lists.
                const bool array_gather = insn.Bits(61, 3) == 5;
                const u32 offset_mode = insn.Bits(76, 2);
                const bool depth = insn.Bits(78, 1) != 0, half_results = insn.Bits(79, 1) != 0;
                const u32 coordinates = array_gather ? 3U : 2U;
                const u32 meta = (offset_mode == 1 ? 1U : offset_mode == 2 ? 2U : 0U) + (depth ? 1U : 0U);
                const u32 in_a = meta ? coordinates : (coordinates + 1) / 2;
                const u32 in_b = meta ? meta : coordinates - in_a;
                const u32 source_a = insn.Bits(24, 8), source_b = insn.Bits(32, 8);
                // R246..R253 are lowering scratch: every register this form names has to sit below them.
                const u32 scratch = ExtendedScratch6;
                if ((insn.Bits(61, 3) != 1 && !array_gather) || offset_mode == 3 || (half_results && array_gather) ||
                    insn.Bits(59, 1) || !insn.Bits(60, 1) || insn.Bits(81, 3) != 7 || insn.Bits(89, 1) ||
                    insn.Bits(91, 1) || !mask || binding >= 18 || offset > 0x1fff ||
                    (offset_mode && source_b == 255) ||
                    (source_a != 255 && source_a + in_a > std::min(scratch, reserved_register)) ||
                    (source_b != 255 && source_b + in_b > std::min(scratch, reserved_register)) ||
                    (dest != 255 && dest + count > scratch) || (second != 255 && second + (count > 2 ? count - 2 : 0) > scratch) ||
                    (half_results && (dest == 255 || (second == 255 && count > 2))))
                    return fail(index, "native texture gather mode");
                if (result.required_texture_buffer != ~0U && result.required_texture_buffer != binding)
                    return fail(index, "native texture descriptor buffer conflict");
                result.required_texture_buffer = binding;
                const auto element = [](u32 base, u32 delta) { return base == 255 ? 255U : base + delta; };
                const auto copy = [&](u32 target, u32 source) {
                    emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) | (u64{source} << 20));
                };
                for (u32 i = 0; i < coordinates; ++i)
                    copy(ScratchA + i, i < in_a ? element(source_a, i) : element(source_b, i - in_a));
                for (u32 i = 0; i < meta; ++i) copy(ExtendedScratch6 + i, element(source_b, i));
                emit(MaxwellOp::Tld4 | predicate | ScratchA | (u64{ScratchA} << 8) |
                     (u64{meta ? ExtendedScratch6 : 255U} << 20) | (u64{array_gather ? 3U : 2U} << 28) | (u64{mask} << 31) |
                     (u64{offset} << 36) | (u64{insn.Bits(90, 1)} << 49) | (u64{depth} << 50) | (u64{7} << 51) |
                     (u64{offset_mode} << 54) | (u64{insn.Bits(87, 2)} << 56));
                if (half_results) {
                    // Pairs of components as halves, the second value in the high half (F2F twice, then ISCADD).
                    const auto pack = [&](u32 target, u32 low, u32 high) {
                        emit(MaxwellOp::F2FRegister | predicate | ExtendedScratch6 | (u64{1} << 8) | (u64{2} << 10) | (u64{low} << 20));
                        emit(MaxwellOp::F2FRegister | predicate | ExtendedScratch7 | (u64{1} << 8) | (u64{2} << 10) | (u64{high} << 20));
                        emit(MaxwellOp::IScaddRegister | predicate | target | (u64{ExtendedScratch7} << 8) | (u64{ExtendedScratch6} << 20) | (u64{16} << 39));
                    };
                    pack(static_cast<u32>(dest), ScratchA, count > 1 ? ScratchB : 255U);
                    if (count > 2) pack(second, ScratchC, count > 3 ? ScratchD : 255U);
                    break;
                }
                for (u32 component = 0; component < count; ++component) {
                    const u32 target = (second == 255 || component < 2) ? element(static_cast<u32>(dest), component) : second + component - 2;
                    if (target != 255) copy(target, ScratchA + component);
                }
                break;
            }
            if (insn.Bits(59, 1) || !insn.Bits(60, 1) || insn.Bits(61, 3) != 1 ||
                !mask || insn.Bits(76, 5) || insn.Bits(81, 3) != 7 ||
                insn.Bits(89, 1) || insn.Bits(91, 1) || binding >= 18 || offset > 0x1fff ||
                (insn.Bits(24, 8) >= reserved_register && insn.Bits(24, 8) != 255) ||
                (insn.Bits(32, 8) >= reserved_register && insn.Bits(32, 8) != 255) ||
                dest >= reserved_register || (count > 1 && ((dest & 1) || dest + 1 >= reserved_register)) ||
                (count > 2 && second >= reserved_register) ||
                (count == 4 && ((second & 1) || second + 1 >= reserved_register)))
                return fail(index, "native texture gather mode");
            if (result.required_texture_buffer != ~0U && result.required_texture_buffer != binding)
                return fail(index, "native texture descriptor buffer conflict");
            result.required_texture_buffer = binding;
            emit(MaxwellOp::Tld4S | predicate | (mask == 15 ? dest : ScratchA) |
                 (u64{insn.Bits(24, 8)} << 8) | (u64{insn.Bits(32, 8)} << 20) |
                 (u64{mask == 15 ? second : ScratchC} << 28) | (u64{offset} << 36) |
                 (u64{insn.Bits(90, 1)} << 49) | (u64{insn.Bits(87, 2)} << 52));
            if (mask != 15) {
                u32 packed{};
                for (u32 component = 0; component < 4; ++component) {
                    if (!(mask & (1U << component))) continue;
                    const u32 target = packed < 2 ? static_cast<u32>(dest) + packed : second + packed - 2;
                    emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) |
                         (u64{ScratchA + component} << 20));
                    ++packed;
                }
            }
            break;
        }
        case 0xb66: { // TLD.SCR.LZ, direct texel fetch
            const u32 mask = insn.Bits(72, 4);
            const u32 dimension = insn.Bits(61, 3);
            const bool array = dimension == 5;
            const bool volume = dimension == 2;
            u32 source_a = insn.Bits(24, 8), source_b = insn.Bits(32, 8);
            const u32 second_dest = insn.Bits(64, 8);
            const bool split = second_dest != 255;
            constexpr std::array<u32, 8> rg_masks{1, 2, 4, 8, 3, 9, 10, 12};
            constexpr std::array<u32, 5> rgba_masks{7, 11, 13, 14, 15};
            u32 swizzle = ~0U;
            // Bit 76: a texel offset in Rb after the (x, y) pair, 2D only; Maxwell TLDS 2D.LZ.AOFFI (encoding 4).
            const bool offsets = insn.Bits(76, 1) != 0;
            if (split) {
                for (u32 i = 0; i < rgba_masks.size(); ++i) if (rgba_masks[i] == mask) swizzle = i;
            } else {
                for (u32 i = 0; i < rg_masks.size(); ++i) if (rg_masks[i] == mask) swizzle = i;
            }
            if (!insn.Bits(60, 1) || (dimension != 0 && dimension != 1 && !array && !volume) ||
                swizzle == ~0U || insn.Bits(77, 2) || insn.Bits(80, 1) ||
                (offsets && (dimension != 1 || (source_a & 1) || source_a >= 254 || source_b == 255)) ||
                insn.Bits(81, 3) != 7 || insn.Bits(87, 3) != 1 ||
                insn.Bits(59, 1) ||
                insn.Bits(40, 14) > 0x1fff || insn.Bits(54, 5) >= 18 ||
                dest == 255 || (mask & (mask - 1) && ((dest & 1) || dest >= 254)) ||
                (split && mask == 15 && ((second_dest & 1) || second_dest >= 254)) ||
                (array && ((source_a & 1) || source_a >= 249)) ||
                (volume && ((source_a & 1) || source_a >= 254))) {
                return fail(index, "native texel fetch mode or descriptor binding");
            }
            const u32 binding = insn.Bits(54, 5);
            if (result.required_texture_buffer != ~0U && result.required_texture_buffer != binding) {
                if (offsets) return fail(index, "native texture descriptor buffer conflict");
                const auto copy = [&](u32 target, u32 source) {
                    emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) | (u64{source} << 20));
                };
                copy(ScratchA, source_a);
                if (array || volume) copy(ScratchB, source_a + 1);
                if (dimension != 0) copy(array || volume ? ScratchC : ScratchB, source_b);
                emit(MaxwellOp::MovCbuf | predicate | ScratchD | (u64{15} << 39) |
                     (u64{insn.Bits(40, 14)} << 20) | (u64{binding} << 34));
                emit(MaxwellOp::TldBindless | predicate | ScratchA | (u64{ScratchA} << 8) |
                     (u64{ScratchD} << 20) | (u64{array ? 3U : volume ? 4U : dimension == 0 ? 0U : 2U} << 28) |
                     (u64{mask} << 31) | (u64{7} << 51) | (u64{insn.Bits(90, 1)} << 49));
                const u32 count = std::popcount(mask);
                for (u32 component = 0; component < count; ++component)
                    copy(component < 2 ? static_cast<u32>(dest) + component : second_dest + component - 2,
                         ScratchA + component);
                break;
            }
            result.required_texture_buffer = binding;
            if (array) {
                emit(MaxwellOp::MovRegister | predicate | ScratchA | (u64{15} << 39) | (u64{source_a + 1} << 20));
                emit(MaxwellOp::MovRegister | predicate | ScratchB | (u64{15} << 39) | (u64{source_b} << 20));
                source_b = ScratchA;
            }
            // Native bit 79 (.F16) packs results as half2 pairs; TLDS encodes F32 as bit 59 = 1.
            emit((MaxwellOp::TldsF32 ^ (u64{insn.Bits(79, 1)} << 59)) | predicate | dest | (u64{source_a} << 8) |
                 (u64{source_b} << 20) | (u64{insn.Bits(64, 8)} << 28) |
                 (u64{insn.Bits(40, 14)} << 36) | (u64{insn.Bits(90, 1)} << 49) |
                 (u64{swizzle} << 50) | (u64{offsets ? 4U : array ? 8U : volume ? 7U : dimension == 0 ? 0U : 2U} << 53));
            break;
        }
        case 0xfae: { // LDGSTS.E.BYPASS.128, completed synchronously with zero fill.
            const u32 global_address = insn.Bits(24, 8), shared_address = insn.Bits(16, 8);
            const u32 descriptor = insn.Bits(64, 6);
            if (native_predicate != 7 || (global_address & 1) || global_address + 2 > reserved_register ||
                descriptor >= 63 || (descriptor & 1) || (insn.words[1] & 0xf000U) ||
                (insn.words[2] & ~(0x03800000U | 0x7fU)) != 0x0c101c00)
                return fail(index, "native global-to-shared copy mode");
            const u32 enable = insn.Bits(87, 3) | (insn.Bits(70, 1) << 3);
            const u32 global_immediate = insn.words[1] & 0xfff;
            const s32 global_offset = static_cast<s32>(global_immediate) - (global_immediate & 0x800 ? 0x1000 : 0);
            const s32 shared_offset = static_cast<s32>(static_cast<s16>(insn.words[1] >> 16)) * 16;
            for (u32 component = 0; component < 4; ++component) mov_imm(ExtendedScratch0 + component, 0);
            // The uniform selector names the memory descriptor; the .64 register pair is the address.
            if (enable != 15) for (u32 component = 0; component < 4; ++component) {
                emit(MaxwellOp::Ldg | (u64{enable} << 16) | (ExtendedScratch0 + component) |
                     (u64{global_address} << 8) |
                     (u64{static_cast<u32>(global_offset + component * 4) & 0xffffffU} << 20) |
                     (u64{1} << 45) | (u64{4} << 48));
            }
            for (u32 component = 0; component < 4; ++component) {
                emit(MaxwellOp::Sts | predicate | (ExtendedScratch0 + component) |
                     (u64{shared_address} << 8) |
                     (u64{static_cast<u32>(shared_offset + component * 4) & 0xffffffU} << 20) |
                     (u64{4} << 48));
            }
            emit(MaxwellOp::Membar | predicate);
            break;
        }
        case 0x9af: // Commit an already completed global-to-shared copy group.
            if (insn.words[0] != 0x79af || insn.words[1] || insn.words[2])
                return fail(index, "native copy-group commit mode");
            emit(MaxwellOp::Membar | predicate);
            break;
        case 0x91a: { // Native scoreboard waits; synchronous copies have no outstanding groups.
            const u32 scoreboard = insn.words[1] & ~0xfc0U;
            if (insn.words[0] != 0x791a ||
                (scoreboard != 0xd000 && insn.words[1] != 0x800e && !(uses_async_copy && scoreboard == 0x8000)) || insn.words[2]) {
                return fail(index, "native dependency barrier mode");
            }
            if (scoreboard == 0x8000) emit(MaxwellOp::Membar | predicate);
            break;
        }
        case 0x361: { // Scalar bindless cube sample: XY, then Z and descriptor handle.
            const u32 a = insn.Bits(24, 8), b = insn.Bits(32, 8);
            if ((insn.words[1] & ~0xffU) == 0x38000000) {
                // Rb holds the descriptor handle, then the texel offset (bit 76) and then the depth reference (bit 78), the same
                // order as Maxwell's TEX.B meta registers (handle, LOD, offsets, reference) and as the source list Mesa NAK builds
                // (nak_nir_lower_tex.c: src1 = handle, lod, offset, z_cmpr), so Rb is passed through as is.
                const bool offset = insn.Bits(76, 1), depth = insn.Bits(78, 1);
                if ((insn.words[2] & ~(0x04000000U | 0x1000U | 0x4000U)) != 0x001e01ff ||
                    (a & 1) || a > 248 || b > 253U - (offset ? 1U : 0U) - (depth ? 1U : 0U) || dest > 247)
                    return fail(index, "native bindless 2D sample mode");
                emit(MaxwellOp::TexBindless | predicate | dest | (u64{a} << 8) |
                     (u64{b} << 20) | (u64{2} << 28) | (u64{1} << 31) |
                     (u64{offset} << 36) | (u64{depth} << 50) | (u64{7} << 51) | (u64{insn.Bits(90, 1)} << 49));
                break;
            }
            const bool scalar = insn.Bits(60, 1);
            const u32 mask = insn.Bits(72, 4), lod = insn.Bits(87, 3);
            const u32 second = insn.Bits(64, 8), count = std::popcount(mask);
            const u32 limit = reserved_register;
            if ((insn.words[1] & ~0xffU) != (scalar ? 0x78000000U : 0x68000000U) ||
                (insn.words[2] & ~(0x07800fffU)) != 0x001e0000 ||
                (mask != 1 && mask != 3 && mask != 7 && mask != 15) ||
                (lod != 0 && lod != 1 && lod != 3) || (scalar && lod == 3) ||
                a + (scalar ? 1 : 2) >= limit || b + (scalar || lod == 3 ? 1 : 0) >= limit ||
                (scalar && (a & 1)) || dest >= limit ||
                (count > 1 && ((dest & 1) || dest + 1 >= limit)) ||
                (count <= 2 ? second != 255 : second >= limit) ||
                (count == 4 && ((second & 1) || second + 1 >= limit)))
                return fail(index, "native bindless cube sample mode");
            const auto copy = [&](u32 target, u32 source) {
                emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) | (u64{source} << 20));
            };
            copy(ScratchC, a); copy(ScratchD, a + 1); copy(ScratchE, scalar ? b : a + 2);
            copy(ScratchA, scalar ? b + 1 : b);
            if (lod == 3) copy(ScratchB, b + 1);
            emit(MaxwellOp::TexBindless | predicate | ScratchA | (u64{ScratchC} << 8) |
                 (u64{ScratchA} << 20) | (u64{6} << 28) | (u64{mask} << 31) | (u64{lod} << 37) |
                 (u64{7} << 51) | (u64{insn.Bits(90, 1)} << 49));
            for (u32 component = 0; component < count; ++component)
                copy(component < 2 ? static_cast<u32>(dest) + component : second + component - 2,
                     ScratchA + component);
            break;
        }
        case 0xf60: { // Scalar 2D, array-2D or cube sample with a uniform bindless descriptor handle.
            const u32 a = insn.Bits(24, 8), b = insn.Bits(32, 8);
            const u32 handle = uniform_register(insn.Bits(40, 6));
            const u32 mask = insn.Bits(72, 4), count = std::popcount(mask), second = insn.Bits(64, 8);
            const u32 sample_lod = insn.Bits(87, 3);
            // Dimension 1 packs (x | y), 3 packs (x, y | z), 5 packs (layer, x | y); the Maxwell TEX.B texture
            // type for each is 2, 6 and 3. The operand pair is (Ra, Ra + 1) for the two wider forms.
            const u32 dimension = insn.Bits(61, 3);
            const bool cube = dimension == 3, array = dimension == 5;
            const u32 form_bits = cube ? 0x70000000U : array ? 0xb0000000U : 0x30000000U;
            if ((insn.words[1] & ~0x3fffU) != form_bits || (dimension != 1 && !cube && !array) || sample_lod > 1 ||
                ((cube || array) && ((cube && (a & 1)) || a + 1 >= reserved_register)) ||
                (insn.words[2] & ~(0x04000000U | 0x00800000U | 0xfffU)) != 0x081e0000 || !mask ||
                handle == ~0U || a >= reserved_register || b >= reserved_register || dest >= reserved_register ||
                (count > 1 && ((dest & 1) || dest + 1 >= reserved_register)) ||
                (count <= 2 ? second != 255 : second >= reserved_register) ||
                (count == 4 && ((second & 1) || second + 1 >= reserved_register)))
                return fail(index, "native uniform-handle texture sample mode");
            const auto copy = [&](u32 target, u32 source) {
                emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) | (u64{source} << 20));
            };
            copy(ScratchA, a); copy(ScratchB, cube || array ? a + 1 : b);
            if (cube || array) copy(ScratchC, b);
            const u32 texture_type = cube ? 6U : array ? 3U : 2U;
            emit(MaxwellOp::TexBindless | predicate | ScratchA | (u64{ScratchA} << 8) |
                 (u64{handle} << 20) | (u64{texture_type} << 28) | (u64{mask} << 31) | (u64{sample_lod} << 37) |
                 (u64{7} << 51) | (u64{insn.Bits(90, 1)} << 49));
            for (u32 component = 0; component < count; ++component)
                copy(component < 2 ? static_cast<u32>(dest) + component : second + component - 2,
                     ScratchA + component);
            break;
        }
        case 0xf63: { // [merge-uniform-tex] TLD4.SCR with a packed texture handle in a uniform register.
            const u32 source_a = insn.Bits(24, 8), source_b = insn.Bits(32, 8);
            const u32 uniform_handle = insn.Bits(40, 6), second_dest = insn.Bits(64, 8);
            const u32 mask = insn.Bits(72, 4), count = std::popcount(mask);
            const bool split = second_dest != 255;
            if (!insn.Bits(91, 1) || insn.Bits(46, 14) != 0 || !insn.Bits(60, 1) ||
                insn.Bits(61, 3) != 1 || mask == 0 || insn.Bits(76, 5) != 0 || insn.Bits(81, 3) != 7 ||
                insn.Bits(84, 3) != 1 || insn.Bits(89, 2) != 0 || insn.Bits(87, 2) > 3 ||
                (split ? count < 3 : count > 2) || dest + 1 >= reserved_register ||
                (count > 1 && (dest & 1)) ||
                (split && ((count == 4 && (second_dest & 1)) || second_dest + 1 >= reserved_register)) ||
                source_a >= reserved_register || source_b >= reserved_register ||
                (uniform_handle & 1) || uniform_handle >= 15) {
                return fail(index, "native uniform gather mode");
            }
            const u32 handle = uniform_register(uniform_handle);
            u32 coordinates = source_a;
            if (source_b != source_a + 1) {
                emit(MaxwellOp::MovRegister | predicate | ScratchA | (u64{source_a} << 20) | (u64{15} << 39));
                emit(MaxwellOp::MovRegister | predicate | ScratchB | (u64{source_b} << 20) | (u64{15} << 39));
                coordinates = ScratchA;
            }
            // TLD4 (b): handle in the meta register, component in bits 38-39.
            emit(MaxwellOp::Tld4Bindless | predicate | ScratchA | (u64{coordinates} << 8) |
                 (u64{handle} << 20) | (u64{2} << 28) | (u64{mask} << 31) |
                 (u64{insn.Bits(87, 2)} << 38) | (u64{insn.Bits(90, 1)} << 49) | (u64{7} << 51));
            for (u32 component = 0; component < count; ++component)
                emit(MaxwellOp::MovRegister | predicate |
                     (component < 2 ? static_cast<u32>(dest) + component : second_dest + component - 2) |
                     (u64{ScratchA + component} << 20) | (u64{15} << 39));
            break;
        }
        case 0xf66: { // [merge-uniform-tex] TLD.SCR.LZ with a packed texture handle in a uniform-register pair.
            const u32 source_a = insn.Bits(24, 8);
            const u32 source_b = insn.Bits(32, 8);
            const u32 uniform_handle = insn.Bits(40, 6);
            const u32 second_dest = insn.Bits(64, 8);
            const u32 fetch_mask = insn.Bits(72, 4);
            const bool split_fetch = second_dest != 255;
            const bool compact_fetch = !(fetch_mask == 7 && source_b == source_a + 1 && (dest & 1) == 0 &&
                                         dest + 1 < reserved_register && second_dest < reserved_register &&
                                         source_a + 1 < reserved_register);
            if (!insn.Bits(91, 1) || insn.Bits(46, 14) != 0 ||
                !insn.Bits(60, 1) || insn.Bits(61, 3) != 1 || insn.Bits(76, 5) != 0 ||
                insn.Bits(81, 3) != 7 || insn.Bits(84, 3) != 1 ||
                insn.Bits(87, 3) != 1 || insn.Bits(90, 1) != 0 ||
                (uniform_handle & 1) || uniform_handle >= 15) {
                return fail(index, "native uniform texel fetch mode");
            }
            const u32 handle = uniform_register(uniform_handle);
            if (compact_fetch) {
                // Scalar coordinates in independent registers, results packed from a scratch base.
                if (!(split_fetch ? (fetch_mask == 7 || fetch_mask == 15) : (fetch_mask == 1 || fetch_mask == 3)) ||
                    dest == 255 || dest + 1 >= reserved_register || (split_fetch && second_dest + 1 >= reserved_register) ||
                    source_a >= reserved_register || source_b >= reserved_register)
                    return fail(index, "native uniform texel fetch mode");
                const auto move = [&](u32 target, u32 source) {
                    emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) | (u64{source} << 20));
                };
                move(ScratchA, source_a);
                move(ScratchB, source_b);
                emit(MaxwellOp::TldBindless | predicate | ScratchA | (u64{ScratchA} << 8) |
                     (u64{handle} << 20) | (u64{2} << 28) | (u64{fetch_mask} << 31) | (u64{7} << 51));
                move(static_cast<u32>(dest), ScratchA);
                if (fetch_mask != 1) move(static_cast<u32>(dest) + 1, ScratchB);
                if (split_fetch) {
                    move(second_dest, ScratchC);
                    if (fetch_mask == 15) move(second_dest + 1, ScratchD);
                }
                break;
            }
            if ((dest & 1) || dest + 1 >= reserved_register || second_dest >= reserved_register ||
                source_a + 1 >= reserved_register)
                return fail(index, "native uniform texel fetch mode");
            emit(MaxwellOp::TldBindless | predicate | ScratchA | (u64{source_a} << 8) |
                 (u64{handle} << 20) | (u64{2} << 28) | (u64{7} << 31) |
                 (u64{7} << 51));
            emit(MaxwellOp::MovRegister | predicate | static_cast<u32>(dest) | (u64{ScratchA} << 20) |
                 (u64{15} << 39));
            emit(MaxwellOp::MovRegister | predicate | (static_cast<u32>(dest) + 1) | (u64{ScratchB} << 20) |
                 (u64{15} << 39));
            emit(MaxwellOp::MovRegister | predicate | second_dest | (u64{ScratchC} << 20) |
                 (u64{15} << 39));
            break;
        }
        case 0xb60: { // TEX, scalar 2D implicit-LOD sample
            const bool half = insn.Bits(79, 1);
            const u32 mask = insn.Bits(72, 4);
            const u32 second_dest = insn.Bits(64, 8);
            constexpr std::array<u32, 8> rg_masks{1, 2, 4, 8, 3, 9, 10, 12};
            constexpr std::array<u32, 5> rgba_masks{7, 11, 13, 14, 15};
            u32 swizzle = ~0U;
            const bool split = second_dest != 255;
            const bool depth_compare = insn.Bits(78, 1);
            const u32 dimension = insn.Bits(61, 3), lod = insn.Bits(87, 3);
            const u32 source_a = insn.Bits(24, 8), source_b = insn.Bits(32, 8);
            if (half && ((dimension != 1 && dimension != 5) || depth_compare || insn.Bits(76, 2)))
                return fail(index, "native half texture sample mode");
            if (dimension == 1 && lod == 3 && insn.Bits(76, 2) == 1) {
                const u32 count = static_cast<u32>(std::popcount(mask));
                if (!insn.Bits(60, 1) || depth_compare || !count ||
                    insn.Bits(81, 3) != 7 || insn.Bits(59, 1) ||
                    insn.Bits(40, 14) > 0x1fff || insn.Bits(54, 5) >= 18 ||
                    (source_a & 1) || source_a > 248 || (source_b & 1) || source_b > 248 ||
                    dest >= 250 || (count > 1 && (dest & 1)) || (count <= 2 && split) ||
                    (count > 2 && (second_dest >= 250 || (count == 4 && (second_dest & 1)))))
                    return fail(index, "native explicit-LOD offset sample mode");
                const u32 binding = insn.Bits(54, 5);
                if (result.required_texture_buffer != ~0U && result.required_texture_buffer != binding)
                    return fail(index, "native texture descriptor buffer conflict");
                result.required_texture_buffer = binding;
                const auto copy = [&](u32 target, u32 source) {
                    emit(MaxwellOp::MovRegister | predicate | target |
                         (u64{15} << 39) | (u64{source} << 20));
                };
                // Coordinates and metadata are vector pairs. Snapshot them
                // before packing the selected result channels over any aliases.
                copy(ScratchA, source_a); copy(ScratchB, source_a + 1);
                copy(ScratchC, source_b); copy(ScratchD, source_b + 1);
                emit(MaxwellOp::Tex | predicate | ScratchA | (u64{ScratchA} << 8) |
                     (u64{ScratchC} << 20) | (u64{2} << 28) | (u64{mask} << 31) |
                     (u64{insn.Bits(40, 14)} << 36) | (u64{insn.Bits(90, 1)} << 49) |
                     (u64{7} << 51) | (u64{1} << 54) | (u64{3} << 55));
                for (u32 component = 0; component < count; ++component)
                    copy(component < 2 ? static_cast<u32>(dest) + component : second_dest + component - 2,
                         ScratchA + component);
                break;
            }
            if (dimension == 7 && !depth_compare &&
                ((insn.Bits(60, 1) && lod == 0) || (!insn.Bits(60, 1) && lod == 3))) {
                const bool scalar = insn.Bits(60, 1);
                if (!mask || insn.Bits(76, 2) || insn.Bits(81, 3) != 7 ||
                    insn.Bits(59, 1) || insn.Bits(40, 14) > 0x1fff || insn.Bits(54, 5) >= 18 ||
                    (source_a & (scalar ? 1 : 3)) || (scalar && (source_b & 1)) ||
                    source_a >= (scalar ? 248U : 245U) || source_b >= 248 ||
                    dest >= 248 || (std::popcount(mask) > 1 && (dest & 1)) ||
                    (std::popcount(mask) > 2 && (!split || second_dest >= 248)) ||
                    (std::popcount(mask) > 3 && (second_dest & 1)))
                    return fail(index, "native scalar cube array sample mode");
                const u32 binding = insn.Bits(54, 5);
                if (result.required_texture_buffer != ~0U && result.required_texture_buffer != binding)
                    return fail(index, "native texture descriptor buffer conflict");
                result.required_texture_buffer = binding;
                const auto copy = [&](u32 target, u32 source) {
                    emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) | (u64{source} << 20));
                };
                copy(ScratchA, source_a);
                copy(ScratchB, source_a + 1);
                copy(ScratchC, scalar ? source_b : source_a + 2);
                copy(ScratchD, scalar ? source_b + 1 : source_a + 3);
                emit(MaxwellOp::Tex | predicate | ScratchA | (u64{ScratchA} << 8) |
                     (u64{scalar ? 255U : source_b} << 20) | (u64{7} << 28) | (u64{mask} << 31) |
                     (u64{insn.Bits(40, 14)} << 36) | (u64{insn.Bits(90, 1)} << 49) |
                     (u64{7} << 51) | (u64{lod} << 55));
                for (u32 component = 0; component < static_cast<u32>(std::popcount(mask)); ++component)
                    copy(component < 2 ? static_cast<u32>(dest) + component : second_dest + component - 2,
                         ScratchA + component);
                break;
            }
            if (dimension == 7 && depth_compare && lod == 0 && !split && mask == 1) {
                if (insn.Bits(60, 1) || insn.Bits(76, 2) || insn.Bits(81, 3) != 7 ||
                    insn.Bits(59, 1) || insn.Bits(40, 14) > 0x1fff || insn.Bits(54, 5) >= 18 ||
                    (source_a & 3) || source_a > 244 || source_b >= 248 || dest >= 248)
                    return fail(index, "native cube array depth comparison sample mode");
                const u32 binding = insn.Bits(54, 5);
                if (result.required_texture_buffer != ~0U && result.required_texture_buffer != binding)
                    return fail(index, "native texture descriptor buffer conflict");
                result.required_texture_buffer = binding;
                emit(MaxwellOp::Tex | predicate | dest | (u64{source_a} << 8) |
                     (u64{source_b} << 20) | (u64{7} << 28) | (u64{1} << 31) |
                     (u64{insn.Bits(40, 14)} << 36) | (u64{insn.Bits(90, 1)} << 49) |
                     (u64{1} << 50) | (u64{7} << 51));
                break;
            }
            const bool aoffi = insn.Bits(76, 1);
            if (dimension == 1 && (lod == 2 || (lod <= 1 && (mask == 5 || mask == 6 || aoffi)))) {
                const u32 count = std::popcount(mask), binding = insn.Bits(54, 5);
                if (half || depth_compare || !mask || !insn.Bits(60, 1) || insn.Bits(77, 1) || (aoffi && lod > 1) ||
                    insn.Bits(81, 3) != 7 || insn.Bits(59, 1) || insn.Bits(40, 14) > 0x1fff ||
                    binding >= 18 || ((lod == 2 || aoffi) && (source_a & 1)) || source_a >= 248 || source_b >= 248 ||
                    dest >= 248 || (count > 1 && ((dest & 1) || dest + 1 >= 248)) ||
                    (count <= 2 ? split : !split || second_dest >= 248) ||
                    (count == 4 && ((second_dest & 1) || second_dest + 1 >= 248)))
                    return fail(index, "native biased texture sample mode");
                const bool bindless = result.required_texture_buffer != ~0U && result.required_texture_buffer != binding;
                if (!bindless) result.required_texture_buffer = binding;
                const auto copy = [&](u32 target, u32 source) {
                    emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) | (u64{source} << 20));
                };
                if (bindless) {
                    emit(MaxwellOp::MovCbufPt | ExtendedScratch8 | (u64{15} << 39) |
                         (u64{insn.Bits(40, 14)} << 20) | (u64{binding} << 34));
                    if (lod == 2 || aoffi) copy(ExtendedScratch9, source_b);
                }
                if (lod != 2 && !aoffi) { copy(ScratchA, source_a); copy(ScratchB, source_b); }
                emit((bindless ? MaxwellOp::TexBindless : MaxwellOp::Tex) | predicate | ScratchA |
                     (u64{lod == 2 || aoffi ? source_a : ScratchA} << 8) | (u64{bindless ? ExtendedScratch8 : lod == 2 || aoffi ? source_b : 255U} << 20) |
                     (u64{2} << 28) | (u64{mask} << 31) | (u64{7} << 51) |
                     (u64{insn.Bits(90, 1)} << 49) | (u64{lod} << (bindless ? 37 : 55)) |
                     (u64{aoffi} << (bindless ? 36 : 54)) |
                     (bindless ? 0 : u64{insn.Bits(40, 14)} << 36));
                for (u32 component = 0; component < count; ++component)
                    copy(component < 2 ? static_cast<u32>(dest) + component : second_dest + component - 2,
                         ScratchA + component);
                break;
            }
            if (dimension == 5 && depth_compare && lod <= 1 && !split && mask == 1) {
                if (!insn.Bits(60, 1) || insn.Bits(76, 2) || insn.Bits(81, 3) != 7 ||
                    insn.Bits(59, 1) || insn.Bits(40, 14) > 0x1fff || insn.Bits(54, 5) >= 18 ||
                    (source_a & 1) || (source_b & 1) || source_a + 1 >= reserved_register || source_b + 1 >= reserved_register || dest >= reserved_register)
                    return fail(index, "native array depth comparison sample mode");
                const u32 binding = insn.Bits(54, 5);
            if (result.required_texture_buffer != ~0U && result.required_texture_buffer != binding)
                return fail(index, "native texture descriptor buffer conflict");
            result.required_texture_buffer = binding;
                for (u32 i = 0; i < 3; ++i) {
                    const u32 source = i < 2 ? source_a + i : source_b;
                    emit(MaxwellOp::MovRegister | predicate | (ScratchA + i) |
                         (u64{15} << 39) | (u64{source} << 20));
                }
                emit(MaxwellOp::Tex | predicate | dest | (u64{ScratchA} << 8) |
                     (u64{source_b + 1} << 20) | (u64{3} << 28) | (u64{1} << 31) |
                     (u64{insn.Bits(40, 14)} << 36) | (u64{insn.Bits(90, 1)} << 49) |
                     (u64{1} << 50) | (u64{7} << 51) | (u64{lod} << 55));
                break;
            }
            if (dimension == 5 && (lod == 2 || lod == 3)) { // [merge-tex-array2d-bias]
                // Array2D bias (LB) and explicit-LOD (LL) samples split {array, x} and
                // {y, bias or LOD} across the two sources.
                const u32 count = static_cast<u32>(std::popcount(mask));
                if (half || !insn.Bits(60, 1) || depth_compare || !mask ||
                    (count <= 2 ? split : !split) ||
                    insn.Bits(76, 2) || insn.Bits(81, 3) != 7 || insn.Bits(59, 1) ||
                    insn.Bits(40, 14) > 0x1fff || insn.Bits(54, 5) != 2 ||
                    (source_a & 1) || (source_b & 1) || source_a >= 249 || source_b >= 249 ||
                    dest >= 254 || (count > 1 && (dest & 1)) ||
                    (split && (second_dest >= 254 || (count == 4 && (second_dest & 1)))))
                    return fail(index, "native Array2D bias/LOD texture mode");
                if (result.required_texture_buffer != ~0U && result.required_texture_buffer != 2)
                    return fail(index, "native texture descriptor buffer conflict");
                result.required_texture_buffer = 2;
                const auto copy = [&](u32 target, u32 source) {
                    emit(MaxwellOp::MovRegister | predicate | target |
                         (u64{15} << 39) | (u64{source} << 20));
                };
                // Snapshot the sources first: the results may overwrite them (dest == source_b).
                copy(ScratchA, source_a);
                copy(ScratchB, source_a + 1);
                copy(ScratchC, source_b);
                copy(ScratchD, source_b + 1);
                emit(MaxwellOp::Tex | predicate | ScratchA | (u64{ScratchA} << 8) |
                     (u64{ScratchD} << 20) | (u64{3} << 28) | (u64{mask} << 31) |
                     (u64{insn.Bits(40, 14)} << 36) | (u64{insn.Bits(90, 1)} << 49) |
                     (u64{7} << 51) | (u64{lod} << 55));
                for (u32 component = 0; component < count; ++component)
                    copy(component < 2 ? static_cast<u32>(dest) + component : second_dest + component - 2,
                         ScratchA + component);
                break;
            }
            if ((dimension == 3 && lod <= 3) || (dimension == 2 && lod <= 2)) {
                // [merge-tex-3d-bias] 3D bias (lod 2) takes the bias value from the register after Z, like cube explicit LOD.
                // Cube bias (lod 2, Donkey Kong Bananza) does the same.
                const bool lod_register = (dimension == 3 && lod >= 2) || (dimension == 2 && lod == 2);
                const u32 components = static_cast<u32>(std::popcount(mask));
                if (!insn.Bits(60, 1) || depth_compare || components == 0 ||
                    insn.Bits(76, 2) || insn.Bits(81, 3) != 7 ||
                    insn.Bits(59, 1) || insn.Bits(40, 14) > 0x1fff || insn.Bits(54, 5) >= 18 ||
                    (source_a & 1) || (lod_register && (source_b & 1)) || source_a >= 249 || source_b >= 249 ||
                    dest == 255 || (components > 1 && ((dest & 1) || dest >= 254)) ||
                    (components > 2 && (!split || second_dest >= 248)) ||
                    (components == 4 && (second_dest & 1)))
                    return fail(index, "native cube explicit-LOD sample mode");
                const u32 binding = insn.Bits(54, 5);
                const bool bindless = result.required_texture_buffer != ~0U && result.required_texture_buffer != binding;
                if (!bindless) result.required_texture_buffer = binding;
                const auto copy = [&](u32 target, u32 source) {
                    emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) | (u64{source} << 20));
                };
                copy(bindless ? ScratchC : ScratchA, source_a);
                copy(bindless ? ScratchD : ScratchB, source_a + 1);
                copy(bindless ? ScratchE : ScratchC, source_b);
                if (bindless) {
                    // Scratch descriptors must not merge with an unrelated value on the
                    // skipped path; only the texture operation needs predication.
                    emit(MaxwellOp::MovCbufPt | ScratchA | (u64{15} << 39) |
                         (u64{insn.Bits(40, 14)} << 20) | (u64{binding} << 34));
                    if (lod_register) copy(ScratchB, source_b + 1);
                }
                emit((bindless ? MaxwellOp::TexBindless : MaxwellOp::Tex) | predicate | ScratchA | (u64{bindless ? ScratchC : ScratchA} << 8) |
                     (u64{bindless ? ScratchA : lod_register ? source_b + 1 : 255U} << 20) | (u64{dimension == 3 ? 6U : 4U} << 28) | (u64{mask} << 31) |
                     (bindless ? 0 : u64{insn.Bits(40, 14)} << 36) | (u64{insn.Bits(90, 1)} << 49) |
                     (u64{7} << 51) | (u64{lod} << (bindless ? 37 : 55)));
                for (u32 component = 0; component < components; ++component)
                    copy(component < 2 ? static_cast<u32>(dest) + component : second_dest + component - 2,
                         ScratchA + component);
                break;
            }
            if (split) {
                for (u32 i = 0; i < rgba_masks.size(); ++i) if (rgba_masks[i] == mask) swizzle = i;
            } else {
                for (u32 i = 0; i < rg_masks.size(); ++i) if (rg_masks[i] == mask) swizzle = i;
            }
            // SM70 scalar coordinates and split RG/BA destinations match TEXS.
            // Descriptor offsets are words in both encodings, but only native
            // explicitly encodes the constant-buffer binding.
            if (!insn.Bits(60, 1) || (dimension != 1 && dimension != 5) ||
                swizzle == ~0U || insn.Bits(76, 2) ||
                insn.Bits(81, 3) != 7 || (lod > 1 && (lod != 3 || dimension != 1 || depth_compare)) ||
                (lod == 3 && ((source_a & 1) || source_a >= 249)) ||
                insn.Bits(59, 1) ||
                insn.Bits(40, 14) > 0x1fff || insn.Bits(54, 5) >= 18 ||
                dest == 255 || (!half && mask & (mask - 1) && ((dest & 1) || dest >= 254)) ||
                (!half && split && mask == 15 && ((second_dest & 1) || second_dest >= 254)) ||
                (depth_compare && (dimension != 1 || split || mask != 1 || (source_a & 1) || source_a >= 249)) ||
                (dimension == 5 && ((source_a & 1) || source_a >= 249))) {
                // The two captured 3D LL forms have different ISA layouts (Mesa NAK 06751eb48c6e9cd361721663f79886b4a5825a00,
                // nak_nir_lower_tex.c src0/src1 and sm70_encode.rs bit 60). Non-scalar: coordinates in Ra, metadata in Rb;
                // scalar 2+2: x/y in Ra, z/LOD in Rb. Never infer a non-scalar split from the total number of values.
                constexpr std::array<u32, 8> coordinate_count{1, 2, 3, 3, 2, 3, 0, 4};
                constexpr std::array<u32, 8> maxwell_type{0, 2, 4, 6, 1, 3, 0, 7};
                const u32 binding = insn.Bits(54, 5);
                const bool offsets = insn.Bits(76, 1) != 0;
                const bool has_lod = lod == 2 || lod == 3;
                const u32 coordinates = coordinate_count[dimension];
                const u32 values = coordinates + (has_lod ? 1U : 0U) + (offsets ? 1U : 0U) + (depth_compare ? 1U : 0U);
                const bool scalar = insn.Bits(60, 1) != 0;
                const u32 in_a = scalar ? 2U : coordinates;
                const u32 limit = std::min(246U, reserved_register);
                const u32 components = static_cast<u32>(std::popcount(mask));
                // Preserve the scalar 3D LL control, and the non-scalar 3D LL with offsets. Other fallback shapes
                // remain explicitly unsupported until their layout/representability is proved; earlier specialized paths stay intact.
                if (half || dimension != 2 || lod != 3 || depth_compare || scalar == offsets || insn.Bits(77, 1) || insn.Bits(81, 3) != 7 || insn.Bits(59, 1) ||
                    insn.Bits(40, 14) > 0x1fff || binding >= 18 || lod > 3 || !mask || (depth_compare && mask != 1) ||
                    (!insn.Bits(60, 1) && values <= 4) ||
                    (result.required_texture_buffer != ~0U && result.required_texture_buffer != binding) ||
                    source_a == 255 || (values > in_a && source_b == 255) ||
                    source_a + in_a > limit || (values > in_a && source_b + (values - in_a) > limit) ||
                    dest == 255 || dest + (split ? std::min(components, 2U) : components) > limit ||
                    (split && components > 2 && second_dest + (components - 2) > limit))
                    return fail(index, "native texture mode or descriptor binding");
                result.required_texture_buffer = binding;
                const auto value = [&](u32 i) { return i < in_a ? source_a + i : source_b + (i - in_a); };
                const auto copy = [&](u32 target, u32 source) {
                    emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) | (u64{source} << 20));
                };
                for (u32 i = 0; i < coordinates; ++i) copy(ScratchA + i, value(i));
                u32 meta = ExtendedScratch6, next = coordinates;
                if (has_lod) copy(meta++, value(next++));
                if (offsets) copy(meta++, value(next++));
                if (depth_compare) copy(meta++, value(next++));
                emit(MaxwellOp::Tex | predicate | ScratchA | (u64{ScratchA} << 8) |
                     (u64{meta == ExtendedScratch6 ? 255U : ExtendedScratch6} << 20) | (u64{maxwell_type[dimension]} << 28) | (u64{mask} << 31) |
                     (u64{insn.Bits(40, 14)} << 36) | (u64{insn.Bits(90, 1)} << 49) | (u64{depth_compare} << 50) |
                     (u64{7} << 51) | (u64{offsets} << 54) | (u64{lod} << 55));
                for (u32 component = 0; component < components; ++component)
                    copy(!split || component < 2 ? static_cast<u32>(dest) + component : second_dest + component - 2,
                         ScratchA + component);
                break;
            }
            const u32 binding = insn.Bits(54, 5);
            if (result.required_texture_buffer != ~0U && result.required_texture_buffer != binding) {
                if (half || dimension != 1 || depth_compare || lod > 1)
                    return fail(index, "native mixed-bank texture sample mode");
                const auto copy = [&](u32 target, u32 source) {
                    emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) | (u64{source} << 20));
                };
                copy(ScratchA, source_a);
                copy(ScratchB, source_b);
                emit(MaxwellOp::MovCbufPt | ScratchD | (u64{15} << 39) |
                     (u64{insn.Bits(40, 14)} << 20) | (u64{binding} << 34));
                emit(MaxwellOp::TexBindless | predicate | ScratchA | (u64{ScratchA} << 8) |
                     (u64{ScratchD} << 20) | (u64{2} << 28) | (u64{mask} << 31) |
                     (u64{lod} << 37) | (u64{7} << 51) | (u64{insn.Bits(90, 1)} << 49));
                const u32 count = std::popcount(mask);
                for (u32 component = 0; component < count; ++component)
                    copy(component < 2 ? static_cast<u32>(dest) + component : second_dest + component - 2,
                         ScratchA + component);
                break;
            }
            result.required_texture_buffer = binding;
            emit((half ? MaxwellOp::TexsF16 : MaxwellOp::TexsF32) | predicate | dest | (u64{insn.Bits(24, 8)} << 8) |
                 (u64{insn.Bits(32, 8)} << 20) | (u64{insn.Bits(64, 8)} << 28) |
                 (u64{insn.Bits(40, 14)} << 36) | (u64{insn.Bits(90, 1)} << 49) |
                 (u64{swizzle} << 50) | (u64{dimension == 5 ? (lod ? 8U : 7U) : depth_compare ? (lod ? 6U : 4U) : (lod == 3 ? 3U : lod ? 2U : 1U)} << 53));
            break;
        }
        case 0x290: { // Captured uniform carry chain, with a zero third addend.
            const u32 a = uniform_register(insn.Bits(24, 8));
            const u32 b = uniform_register(insn.words[1]);
            if (dest >= 63 || a == ~0U || b == ~0U || native_predicate != 7)
                return fail(index, "native uniform carry registers");
            const u32 output = insn.Bits(81, 3), condition = insn.Bits(87, 4);
            if (output < 7 && (insn.words[2] & ~0x000e0000U) == 0x0ff1e03f) {
                const u32 temporary = 6 - output, mask = 1U << temporary;
                emit(MaxwellOp::IAddRegisterPt | ScratchA | (u64{a} << 8) | (u64{b} << 20));
                emit(MaxwellOp::P2RImmediatePt | ScratchD | (u64{255} << 8) | (u64{mask} << 20));
                emit(MaxwellOp::ISetpRegisterPt | 7 | (u64{temporary} << 3) | (u64{ScratchA} << 8) |
                     (u64{b} << 20) | (u64{7} << 39) | (u64{1} << 49));
                emit(MaxwellOp::P2RImmediatePt | UniformPredicates | (u64{UniformPredicates} << 8) | (u64{mask} << 20));
                emit(MaxwellOp::R2PImmediatePt | (u64{ScratchD} << 8) | (u64{mask} << 20));
                emit(MaxwellOp::MovRegisterPt | uniform_register(static_cast<u32>(dest)) | (u64{ScratchA} << 20) | (u64{15} << 39));
            } else if (a == 255 && condition < 7 &&
                       insn.words[2] == (0x087fe43fU | (condition << 23))) {
                emit(MaxwellOp::ShrImmediatePt | ScratchA | (u64{UniformPredicates} << 8) | (u64{6 - condition} << 20));
                emit(MaxwellOp::Lop32ImmediatePt | ScratchA | (u64{ScratchA} << 8) | (u64{1} << 20));
                emit(MaxwellOp::IAddRegisterPt | uniform_register(static_cast<u32>(dest)) | (u64{b} << 8) | (u64{ScratchA} << 20));
            } else return fail(index, "native uniform carry mode");
            break;
        }
        case 0x892: { // Captured uniform bit test, with only its predicate retained.
            const u32 output = insn.Bits(81, 3), source = uniform_register(insn.Bits(24, 8));
            if (dest != 63 || output == 7 || source == ~0U || native_predicate != 7 ||
                (insn.words[2] & ~0x000e0000U) != 0x0f80c03f)
                return fail(index, "native uniform LUT predicate mode");
            const u32 temporary = 6 - output, mask = 1U << temporary;
            emit(MaxwellOp::P2RImmediatePt | ScratchD | (u64{255} << 8) | (u64{mask} << 20));
            mov_imm(ScratchC, insn.words[1]);
            emit(MaxwellOp::LopRegisterPt | 255 | (u64{source} << 8) | (u64{ScratchC} << 20) |
                 (u64{3} << 44) | (u64{temporary} << 48));
            emit(MaxwellOp::P2RImmediatePt | UniformPredicates | (u64{UniformPredicates} << 8) | (u64{mask} << 20));
            emit(MaxwellOp::R2PImmediatePt | (u64{ScratchD} << 8) | (u64{mask} << 20));
            break;
        }
        case 0x896: { // UPRMT sign extension of the low half-word.
            const u32 source = uniform_register(insn.Bits(24, 8));
            if (dest >= 63 || source == ~0U || native_predicate != 7 ||
                insn.words[1] != 0x9910 || insn.words[2] != 0x0800003f)
                return fail(index, "native uniform permutation mode");
            emit(MaxwellOp::ShlImmediate | predicate | ScratchA | (u64{source} << 8) |
                 (u64{16} << 20));
            emit(MaxwellOp::ShrImmediate | predicate | uniform_register(static_cast<u32>(dest)) | (u64{ScratchA} << 8) |
                 (u64{16} << 20) | (u64{1} << 48));
            break;
        }
        case 0x816: { // Captured PRMT half-word concatenation
            if (insn.words[1] == 0x7054 && !(insn.words[2] & ~0xffU)) {
                emit(MaxwellOp::Lop32Immediate | predicate | ScratchA | (u64{insn.Bits(24, 8)} << 8) |
                     (u64{0xff} << 20));
                emit(MaxwellOp::Lop32Immediate | predicate | ScratchB | (u64{insn.Bits(64, 8)} << 8) |
                     (u64{0xff00ffff} << 20));
                emit(MaxwellOp::ShlImmediate | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{16} << 20));
                emit(base(MaxwellOp::LopRegister) | (u64{ScratchB} << 8) | (u64{ScratchA} << 20) |
                     (u64{1} << 41) | (u64{7} << 48));
                break;
            }
            if (insn.words[1] == 0x9910 && !(insn.words[2] & ~0xffU)) {
                emit(MaxwellOp::ShlImmediate | predicate | ScratchA | (u64{insn.Bits(24, 8)} << 8) |
                     (u64{16} << 20));
                emit(base(MaxwellOp::ShrImmediate) | (u64{ScratchA} << 8) | (u64{16} << 20) | (u64{1} << 48));
                break;
            }
            if (insn.words[1] != 0x5410 && insn.words[1] != 0x5432 &&
                insn.words[1] != 0x7610 && insn.words[1] != 0x7632) {
                if ((insn.words[1] & ~0x7777U) || (insn.words[2] & ~0xffU))
                    return fail(index, "native byte permutation mode");
                const u32 a = insn.Bits(24, 8), b = insn.Bits(64, 8);
                for (u32 byte = 0; byte < 4; ++byte) {
                    const u32 selector = (insn.words[1] >> (byte * 4)) & 7;
                    emit(MaxwellOp::ShrImmediate | predicate | ScratchA |
                         (u64{selector < 4 ? a : b} << 8) | (u64{(selector & 3) * 8} << 20));
                    emit(MaxwellOp::Lop32Immediate | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{0xff} << 20));
                    if (byte == 0)
                        emit(MaxwellOp::MovRegister | predicate | ScratchB | (u64{ScratchA} << 20) | (u64{15} << 39));
                    else
                        emit(MaxwellOp::IScaddRegister | predicate | ScratchB | (u64{ScratchA} << 8) |
                             (u64{ScratchB} << 20) | (u64{byte * 8} << 39));
                }
                emit(base(MaxwellOp::MovRegister) | (u64{ScratchB} << 20) | (u64{15} << 39));
                break;
            }
            if ((insn.words[1] != 0x5410 && insn.words[1] != 0x5432 && insn.words[1] != 0x7610 && insn.words[1] != 0x7632) ||
                (insn.words[2] & ~0xffU)) return fail(index, "native permutation mode");
            const u32 a = insn.Bits(24, 8), b = insn.Bits(64, 8);
            if (insn.words[1] != 0x5432 && insn.words[1] != 0x7632) {
                emit(MaxwellOp::Lop32Immediate | predicate | ScratchA | (u64{a} << 8) | (u64{0xffff} << 20));
            } else {
                emit(MaxwellOp::ShrImmediate | predicate | ScratchA | (u64{a} << 8) | (u64{16} << 20));
            }
            if (insn.words[1] == 0x7610 || insn.words[1] == 0x7632) {
                emit(MaxwellOp::Lop32Immediate | predicate | ScratchB | (u64{b} << 8) | (u64{0xffff0000} << 20));
                emit(base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) | (u64{ScratchB} << 20));
            } else {
                emit(base(MaxwellOp::IScaddRegister) | (u64{b} << 8) | (u64{ScratchA} << 20) | (u64{16} << 39));
            }
            break;
        }
        case 0x307: case 0xb07: { // FRND.F32, round to an integral floating-point value (0xb07: constant buffer)
            if (insn.Bits(75, 2) != 2 || insn.Bits(84, 2) != 2 || insn.Bits(81, 3) ||
                insn.Bits(86, 6)) return fail(index, "native floating round format");
            if (opcode == 0xb07 && !valid_cbuf()) return fail(index, "native constant buffer address");
            emit(base(opcode == 0xb07 ? MaxwellOp::F2FCbuf : MaxwellOp::F2FRegister) | (u64{2} << 8) | (u64{2} << 10) |
                 (opcode == 0xb07 ? cbuf() : u64{insn.Bits(32, 8)} << 20) | (u64{8 + insn.Bits(78, 2)} << 39) |
                 (u64{insn.Bits(80, 1)} << 44) | (u64{insn.Bits(63, 1)} << 45) |
                 (u64{insn.Bits(62, 1)} << 49));
            break;
        }
        case 0x321: // ALD
        case 0x322: { // AST
            if (insn.Bits(76, 2) || insn.Bits(79, 1)) return fail(index, "native indexed/patch attribute access");
            const u32 address = insn.Bits(40, 10);
            const u32 components = insn.Bits(74, 2) + 1;
            if (address % 4 || address + components * 4 > 0x400 || insn.Bits(24, 8) != 255) {
                return fail(index, "native attribute address or indexing");
            }
            const u32 value_reg = opcode == 0x321 ? static_cast<u32>(dest) : insn.Bits(32, 8);
            if (value_reg + components > reserved_register && !(opcode == 0x322 && value_reg == 255))
                return fail(index, "native attribute register range");
            const u32 vertex = opcode == 0x321 ? insn.Bits(32, 8) : insn.Bits(64, 8);
            if (opcode == 0x322 && value_reg == 255 && components > 1) { // [merge-ast-rz]
                // Maxwell increments a vector store's source register, which would wrap RZ.
                // Preserve the native all-zero vector by emitting scalar RZ stores instead.
                for (u32 component = 0; component < components; ++component) {
                    emit(MaxwellOp::Ast | predicate | 255 | (u64{255} << 8) |
                         (u64{address + component * 4} << 20) | (u64{vertex} << 39));
                }
                break;
            }
            const u64 translated = (opcode == 0x321 ? MaxwellOp::Ald : MaxwellOp::Ast) |
                predicate | value_reg | (u64{255} << 8) | (u64{address} << 20) |
                (u64{vertex} << 39) | (u64{components - 1} << 47);
            result.instructions.push_back(translated);
            break;
        }
        case 0x387: case 0x983: { // Scalar local spills with register-relative byte offsets.
            const bool store = opcode == 0x387;
            const u32 data = store ? insn.Bits(32, 8) : static_cast<u32>(dest);
            if ((store && insn.Bits(16, 8)) || (!store && insn.Bits(32, 8)) ||
                (data >= reserved_register && data != 255) ||
                (insn.Bits(40, 24) & 3) ||
                (insn.words[2] != 0x00100800U && (store || insn.words[2] != 0x00300800U)))
                return fail(index, "native local scalar spill mode");
            emit((store ? MaxwellOp::Stl : MaxwellOp::Ldl) | predicate |
                 data | (u64{insn.Bits(24, 8)} << 8) | (u64{insn.Bits(40, 24)} << 20) | (u64{4} << 48));
            break;
        }
        case 0x883: { // UP2UR with UP0 selected and a zero merge source.
            if (dest >= 63 || insn.Bits(24, 8) != 63 ||
                native_predicate != 7 || insn.words[1] != 1 || insn.words[2] != 0x08000000)
                return fail(index, "native uniform predicate-to-register mode");
            emit(MaxwellOp::ShrImmediatePt | uniform_register(static_cast<u32>(dest)) | (u64{UniformPredicates} << 8) | (u64{6} << 20));
            emit(MaxwellOp::Lop32ImmediatePt | uniform_register(static_cast<u32>(dest)) | (uniform_register(static_cast<u32>(dest)) << 8) | (u64{1} << 20));
            break;
        }
        case 0x803: { // P2R PR, register merge source, immediate mask
            if (insn.words[1] > 0x7f || insn.words[2])
                return fail(index, "native predicate-to-register mode");
            emit(base(MaxwellOp::P2RImmediate) | (u64{insn.Bits(24, 8)} << 8) |
                 (u64{insn.words[1]} << 20));
            break;
        }
        case 0x804: { // R2P PR, register, immediate mask
            if (insn.Bits(16, 8) || insn.words[1] > 0x7f || (insn.words[2] & ~0x3000U))
                return fail(index, "native register-to-predicate mode");
            emit(MaxwellOp::R2PImmediate | predicate | (u64{insn.Bits(24, 8)} << 8) |
                 (u64{insn.words[1]} << 20) | (u64{insn.Bits(76, 2)} << 41));
            break;
        }
        case 0xc02: // MOV uniform register
        case 0x202: // MOV register
        case 0x802: // MOV immediate
        case 0xa02: { // MOV constant buffer
            if (insn.Bits(72, 4) != 15 || (insn.Bits(76, 16) & ~(opcode == 0xc02 ? 0x8000U : 0U))) return fail(index, "native MOV modifiers");
            if (opcode == 0x802) {
                result.instructions.push_back(base(MaxwellOp::Mov32Immediate) | (u64{15} << 12) |
                    (u64{insn.words[1]} << 20));
            } else if (opcode == 0xc02) {
                if (insn.words[1] >= 64 || insn.words[2] != 0x08000f00) return fail(index, "native uniform move source");
                emit(base(MaxwellOp::MovRegister) | (u64{15} << 39) | (u64{uniform_register(insn.words[1])} << 20));
            } else if (opcode == 0x202) {
                if (insn.Bits(40, 24)) return fail(index, "native MOV register modifiers");
                result.instructions.push_back(base(MaxwellOp::MovRegister) | (u64{15} << 39) |
                    (u64{insn.Bits(32, 8)} << 20));
            } else {
                if (!valid_cbuf() || insn.Bits(62, 2)) return fail(index, "native MOV constant buffer");
                result.instructions.push_back(base(MaxwellOp::MovCbuf) | (u64{15} << 39) | cbuf());
            }
            break;
        }
        case 0x223: case 0x423: case 0x623: case 0x823: case 0xa23: case 0xc23: case 0xe23: { // FFMA
            if (insn.Bits(76, 1) || (insn.Bits(81, 11) & ~((opcode == 0xc23 || opcode == 0xe23) ? 0x400U : 0U))) return fail(index, "native FFMA denormal/source mode");
            const u32 a = operand(0), b = operand(1), c = operand(2);
            emit(base(MaxwellOp::FFmaRegister) | (u64{a} << 8) | (u64{b} << 20) | (u64{c} << 39) |
                (u64{insn.Bits(77, 1)} << 50) | (u64{insn.Bits(78, 2)} << 51) | (u64{insn.Bits(80, 1)} << 53));
            break;
        }
        case 0x220: case 0x820: case 0xa20: case 0xc20: { // FMUL
            const u32 scale = insn.Bits(84, 3);
            if (insn.Bits(76, 1) || !scale || insn.Bits(81, 3) ||
                insn.Bits(87, 4) || (insn.Bits(91, 1) != 0) != (opcode == 0xc20) ||
                (scale != 4 && (!insn.Bits(80, 1) || insn.Bits(78, 2))))
                return fail(index, "native FMUL scale/mode");
            const u32 a = operand(0), b = operand(1);
            emit(base(MaxwellOp::FMulRegister) | (u64{a} << 8) | (u64{b} << 20) |
                (u64{insn.Bits(78, 2)} << 39) | (u64{scale < 4 ? 4U - scale : scale > 4 ? 11U - scale : 0U} << 41) | (u64{insn.Bits(80, 1)} << 44) | (u64{insn.Bits(77, 1)} << 50));
            break;
        }
        case 0x221: case 0x421: case 0x621: case 0x821: case 0xa21: case 0xe21: { // FADD
            if (insn.Bits(81, 10) || (insn.Bits(91, 1) != 0) != (opcode == 0xe21)) return fail(index, "native FADD mode");
            const u32 a = operand(0), b = operand(insn.Bits(9, 3) == 2 || insn.Bits(9, 3) == 3 || insn.Bits(9, 3) == 7 ? 2 : 1);
            emit(base(MaxwellOp::FAddRegister) | (u64{a} << 8) | (u64{b} << 20) |
                (u64{insn.Bits(78, 2)} << 39) | (u64{insn.Bits(80, 1)} << 44) | (u64{insn.Bits(77, 1)} << 50));
            break;
        }
        case 0x209: case 0x809: case 0xa09: case 0xc09: { // FMNMX, including a uniform source
            // Bit 91 is part of the uniform-register form's encoding.
            if (insn.Bits(74, 6) || insn.Bits(82, 5) || (opcode != 0xc09 && insn.Bits(91, 1)))
                return fail(index, "native floating min/max mode");
            const u32 a = operand(0), b = operand(1);
            const bool propagate_nan = insn.Bits(81, 1);
            if (propagate_nan)
                emit(MaxwellOp::FSetRegister | predicate | ScratchD | (u64{a} << 8) |
                     (u64{b} << 20) | (u64{7} << 39) | (u64{7} << 48));
            emit(base(MaxwellOp::FMnmxRegister) | (u64{a} << 8) | (u64{b} << 20) |
                 (u64{insn.Bits(87, 3)} << 39) | (u64{insn.Bits(90, 1)} << 42) |
                 (u64{insn.Bits(80, 1)} << 44));
            if (propagate_nan) {
                emit(base(MaxwellOp::LopRegister) | (dest << 8) | (u64{ScratchD} << 20) | (u64{7} << 48));
                emit(MaxwellOp::Lop32Immediate | predicate | ScratchD | (u64{ScratchD} << 8) |
                     (u64{0xffffffffU} << 20) | (u64{2} << 53));
                emit(MaxwellOp::Lop32Immediate | predicate | ScratchD | (u64{ScratchD} << 8) | (u64{0x7fffffffU} << 20));
                emit(base(MaxwellOp::LopRegister) | (dest << 8) | (u64{ScratchD} << 20) |
                     (u64{1} << 41) | (u64{7} << 48));
            }
            break;
        }
        case 0x308: case 0xb08: case 0xd08: { // MUFU
            const u32 operation = insn.Bits(74, 6);
            if (operation > 9 || (operation == 9 && insn.Bits(73, 1)) || operation == 6 || operation == 7 || insn.Bits(80, 11) ||
                (opcode == 0xd08 ? !insn.Bits(91, 1) || (insn.words[1] & ~0xc00000ffU) != 0 : insn.Bits(91, 1) != 0)) return fail(index, "native MUFU mode");
            if (insn.Bits(73, 1)) {
                if (opcode != 0x308 || insn.Bits(60, 2) > 1)
                    return fail(index, "native half special-function source");
                emit(MaxwellOp::F2FRegister | predicate | ScratchA | (u64{2} << 8) | (u64{1} << 10) |
                     (u64{insn.Bits(32, 8)} << 20) | (u64{insn.Bits(60, 1)} << 41) |
                     (u64{insn.Bits(63, 1)} << 45) | (u64{insn.Bits(62, 1)} << 49));
                // MUFU.SIN/COS take turns on SM70+; Eden's Maxwell MUFU expects radians.
                if (operation == 0 || operation == 1)
                    emit(MaxwellOp::FMul32Immediate | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{0x40c90fdbU} << 20));
                emit(MaxwellOp::Mufu | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{operation} << 20));
                emit(base(MaxwellOp::F2FRegister) | (u64{1} << 8) | (u64{2} << 10) | (u64{ScratchA} << 20));
            } else {
                u32 src = operand(1);
                if (operation == 0 || operation == 1) {
                    emit(MaxwellOp::FMul32Immediate | predicate | ScratchA | (u64{src} << 8) | (u64{0x40c90fdbU} << 20));
                    src = ScratchA;
                }
                emit(base(MaxwellOp::Mufu) | (u64{src} << 8) | (u64{operation} << 20));
            }
            break;
        }
        case 0x526: { // IPA with a uniform byte offset into the attribute array.
            const u32 index_reg = uniform_register(insn.Bits(24, 8));
            if (index_reg == ~0U || insn.words[1] != 255 ||
                (insn.words[2] & ~0x40ffU) != 0x080e0000)
                return fail(index, "native uniform indexed interpolation mode");
            mov_imm(ScratchC, insn.Bits(64, 8) * 4);
            emit(MaxwellOp::IAddRegister | predicate | ScratchA | (u64{index_reg} << 8) | (u64{ScratchC} << 20));
            emit(base(MaxwellOp::Ipa) | (u64{ScratchA} << 8) | (u64{255} << 20) |
                 (u64{insn.Bits(64, 8)} << 30) | (u64{1} << 38) | (u64{insn.Bits(78, 1)} << 55));
            break;
        }
        case 0x81a: { // SGXT[.U32], Eglantine 78743f3: BFE at bit zero, n low bits.
            if ((insn.words[2] & ~0x200U) || insn.words[1] > 32 || dest >= 255)
                return fail(index, "native sign extend mode");
            emit(base(MaxwellOp::BfeImmediate) | (u64{insn.Bits(24, 8)} << 8) |
                 (u64{insn.words[1] << 8} << 20) | (u64{insn.Bits(73, 1)} << 48));
            break;
        }
        case 0x326: { // IPA.PASS / CONSTANT; Eglantine 78743f3 field layout, with centroid retained through IR.
            // Sample offset/sample-index forms need operands we do not lower; keep them refused.
            if (insn.Bits(32, 8) != 255 || insn.Bits(76, 2) > 1 || insn.Bits(79, 1) ||
                insn.Bits(81, 3) != 7) return fail(index, "native IPA interpolation mode");
            emit(base(MaxwellOp::Ipa) | (u64{255} << 8) | (u64{255} << 20) |
                 (u64{insn.Bits(64, 8)} << 30) | (u64{insn.Bits(76, 2)} << 52) | (u64{insn.Bits(78, 1)} << 55));
            break;
        }
        case 0x805: { // CS2R SRZ
            if (insn.Bits(72, 8) != 255 || !insn.Bits(80, 1) || dest + 2 > reserved_register) return fail(index, "native special-register read");
            mov_imm(static_cast<u32>(dest), 0);
            mov_imm(static_cast<u32>(dest) + 1, 0);
            break;
        }
        case 0x312: { // I2F.F32.U64, paired register input, RN or RP.
            const u32 source = insn.Bits(32, 8);
            if ((insn.words[2] != 0x00301000 && insn.words[2] != 0x00309000) ||
                (insn.words[1] & ~0xffU) || insn.Bits(24, 8) || source >= 254 || (source & 1))
                return fail(index, "native unsigned 64-bit integer-to-float mode");
            emit(base(MaxwellOp::I2FRegister) | (u64{2} << 8) | (u64{3} << 10) |
                 (u64{source} << 20) | (u64{insn.words[2] == 0x00309000 ? 2U : 0U} << 39));
            break;
        }
        case 0x306: { // I2F.F32 from the low 8/16/32 bits of a register, sign at bit 74 [merge-i2f306]
            // Source size (bits 84-85), signedness (74) and rounding (78-79) use the same value
            // order as the Maxwell I2F fields; only the F32 destination (75-76 == 2) is accepted.
            // Bits 60-61 select the source byte, or for 16 bits the half (0 or 1); Maxwell's I2F field (41-42) is a byte
            // index for both, so the high half is its byte 2 (as Eglantine origin/nx2 6be10b5c1 does; Maxwell's I2F throws
            // on a 16-bit selector of 1, native-shader-gaps.md S15.16 and S15.22).
            const u32 size = insn.Bits(84, 2), selector = insn.Bits(60, 2);
            if ((insn.words[2] & ~0x0030c400U) != 0x1000 || (insn.words[1] & ~0x300000ffU) ||
                size == 3 || (size == 1 && selector > 1) || (size == 2 && selector != 0))
                return fail(index, "native byte-to-float conversion mode");
            emit(base(MaxwellOp::I2FRegister) | (u64{2} << 8) | (u64{size} << 10) |
                 (u64{insn.Bits(74, 1)} << 13) | (u64{insn.Bits(78, 2)} << 39) |
                 (u64{size == 1 ? selector * 2 : selector} << 41) | (u64{insn.Bits(32, 8)} << 20));
            break;
        }
        case 0x245: case 0xa45: case 0xc45: { // I2FP.F32.U32
            const u32 rounding = insn.Bits(78, 2);
            if ((insn.words[2] & ~(0xc400U | (opcode == 0xc45 ? 0x08000000U : 0U))) != 0x00201000 ||
                (rounding != 0 && (rounding != 3 || insn.Bits(74, 1))))
                return fail(index, "native packed integer-to-float format");
            const u32 src = operand(1, false);
            emit(base(MaxwellOp::I2FRegister) | (u64{2} << 8) | (u64{2} << 10) |
                 (u64{insn.Bits(74, 1)} << 13) | (u64{src} << 20) | (u64{rounding} << 39));
            break;
        }
        case 0x207: case 0x807: case 0xa07: case 0xc07: // 0xc07: B is a uniform register (S16, Fritchii 4f5c531)
        case 0x208: case 0x808: case 0xa08: { // Bitwise SEL / FSEL
            // FSEL applies floating operand modifiers before selecting the result. Dropping the
            // negation collapses procedurally generated cube vertices to the same positive corner.
            const bool floating = (opcode & 0x1ff) == 0x8;
            const u32 a = operand(0, floating), b = operand(1, floating);
            emit(base(MaxwellOp::SelRegister) | (u64{a} << 8) | (u64{b} << 20) |
                (u64{insn.Bits(87, 3)} << 39) | (u64{insn.Bits(90, 1)} << 42));
            break;
        }
        case 0x20a: case 0x80a: case 0xa0a: case 0xc0a: { // FSET.BF combined with Pc (87-90) by 74-75
            // The combining predicate and operation map onto Maxwell FSET's (39-42 and 45-46), as
            // Eglantine does. This also covers the PT-OR form [merge-fset-or] once special-cased
            // here (P1, OR), and the P0-AND form in Donkey Kong Bananza's graphics.
            if (insn.Bits(64, 8) || insn.Bits(74, 2) == 3 || insn.Bits(81, 6) ||
                insn.Bits(91, 1) != (opcode == 0xc0a ? 1U : 0U))
                return fail(index, "native floating comparison output mode");
            const u32 a = operand(0), b = operand(1);
            emit(base(MaxwellOp::FSetRegister) | (u64{a} << 8) | (u64{b} << 20) |
                 (u64{insn.Bits(87, 4)} << 39) | (u64{insn.Bits(74, 2)} << 45) |
                 (u64{insn.Bits(76, 4)} << 48) | (u64{1} << 52) |
                 (u64{insn.Bits(80, 1)} << 55));
            break;
        }
        case 0x20b: case 0x80b: case 0xa0b: case 0xc0b: // FSETP
        case 0x20c: case 0x80c: case 0xa0c: case 0xc0c: { // ISETP
            const bool floating = (opcode & 0x1ff) == 0xb;
            if (!floating && insn.Bits(72, 1) &&
                (insn.Bits(74, 2) || insn.Bits(84, 3) != 7 || insn.Bits(87, 4) != 7)) {
                // S9 family 1 (from Fritchii c9ebb5c3, adapted): ISETP.EX with a second destination, a combine
                // operation or an accumulate predicate (Ocarina: ISETP.NE.U32.EX P0, PT, Ra, Rb, P0, P1). The
                // extended compare goes to a temporary predicate, saved and restored around the sequence, and a
                // PSETP then folds it into Pd/Pd2 as ISETP does: Pd = ext <op> Pc, Pd2 = !ext <op> Pc.
                const u32 compare = insn.Bits(76, 3), destination = insn.Bits(81, 3), destination_b = insn.Bits(84, 3);
                const u32 low = insn.Bits(68, 4), accumulate = insn.Bits(87, 4), combine = insn.Bits(74, 2);
                if (compare == 0 || compare == 7 || combine == 3)
                    return fail(index, "native extended integer comparison mode");
                const u32 a = operand(0, false), b = operand(1, false);
                u32 temporary = 0;
                while (temporary == destination || temporary == destination_b || temporary == (low & 7) ||
                       temporary == (accumulate & 7) || temporary == insn.Bits(12, 3))
                    ++temporary;
                const u32 mask = 1U << temporary;
                emit(MaxwellOp::P2RImmediatePt | ScratchD | (u64{255} << 8) | (u64{mask} << 20));
                const auto isetp = [&](u32 op, u32 input, u32 operation) {
                    return MaxwellOp::ISetpRegister | predicate | 7 | (u64{temporary} << 3) | (u64{a} << 8) |
                           (u64{b} << 20) | (u64{input & 7} << 39) | (u64{input >> 3} << 42) |
                           (u64{operation} << 45) | (u64{insn.Bits(73, 1)} << 48) | (u64{op} << 49);
                };
                constexpr u32 And = 0, Or = 1, Lt = 1, Eq = 2, Gt = 4, Ne = 5;
                if (compare == Eq) {
                    emit(isetp(Eq, low, And));
                } else if (compare == Ne) {
                    emit(isetp(Ne, low, Or));
                } else {
                    emit(isetp(Eq, low, And));
                    emit(isetp(compare <= 3 ? Lt : Gt, temporary, Or));
                }
                emit(MaxwellOp::PSetp | predicate | destination_b | (u64{destination} << 3) |
                     (u64{temporary} << 12) | (u64{7} << 29) | (u64{accumulate & 7} << 39) |
                     (u64{accumulate >> 3} << 42) | (u64{combine} << 45));
                emit(MaxwellOp::R2PImmediatePt | (u64{ScratchD} << 8) | (u64{mask} << 20));
                break;
            }
            if (!floating && insn.Bits(72, 1)) {
                const u32 comparison = insn.Bits(76, 3);
                if (insn.Bits(74, 2) || insn.Bits(84, 3) != 7 || insn.Bits(87, 4) != 7)
                    return fail(index, "native extended integer comparison");
                const u32 low_comparison = insn.Bits(68, 4);
                if (comparison == 1 || comparison == 3 || comparison == 4 || comparison == 6) {
                    const u32 a = insn.Bits(24, 8), b = insn.Bits(32, 8);
                    if (opcode != 0x20c || insn.Bits(73, 1) || insn.Bits(64, 4) ||
                        insn.Bits(80, 1) || (insn.words[1] & ~0xffU) ||
                        (a >= 250 && a != 255) || (b >= 250 && b != 255))
                        return fail(index, "native extended ordered comparison mode");
                    const auto set_mask = [&](u32 target, u32 operation, u32 lhs, u32 rhs) {
                        emit(MaxwellOp::ISetRegister | predicate | target | (u64{lhs} << 8) |
                             (u64{rhs} << 20) | (u64{7} << 39) | (u64{operation} << 49));
                    };
                    if ((low_comparison & 7) == 7) mov_imm(ScratchC, (low_comparison & 8) ? 0U : ~0U);
                    else {
                        emit(MaxwellOp::P2RImmediate | predicate | ScratchC | (u64{255} << 8) |
                             (u64{1} << (20 + (low_comparison & 7))));
                        set_mask(ScratchC, (low_comparison & 8) ? 2U : 5U, ScratchC, 255);
                    }
                    set_mask(ScratchA, comparison == 1 || comparison == 3 ? 1U : 4U, a, b);
                    set_mask(ScratchB, 2, a, b);
                    emit(MaxwellOp::LopRegister | predicate | ScratchB | (u64{ScratchB} << 8) |
                         (u64{ScratchC} << 20) | (u64{7} << 48));
                    emit(MaxwellOp::LopRegister | predicate | ScratchA | (u64{ScratchA} << 8) |
                         (u64{ScratchB} << 20) | (u64{1} << 41) | (u64{7} << 48));
                    emit(MaxwellOp::ISetpRegister | predicate | 7 | (u64{insn.Bits(81, 3)} << 3) |
                         (u64{ScratchA} << 8) | (u64{255} << 20) | (u64{7} << 39) | (u64{5} << 49));
                    break;
                }
                if (comparison != 2 && comparison != 5)
                    return fail(index, "native extended integer comparison");
                insn.words[2] = (insn.words[2] & ~(0x100U | 0xc00U | 0x07800000U)) |
                    (low_comparison << 23) | (comparison == 5 ? 0x400U : 0U);
            }
            const u32 a = operand(0, floating), b = operand(1, floating);
            const u32 combine = insn.Bits(74, 2);
            if (combine > 2) return fail(index, "native predicate combination");
            u64 out = (floating ? MaxwellOp::FSetpRegister : MaxwellOp::ISetpRegister) | predicate |
                insn.Bits(84, 3) | (u64{insn.Bits(81, 3)} << 3) | (u64{a} << 8) | (u64{b} << 20) |
                (u64{insn.Bits(87, 3)} << 39) | (u64{insn.Bits(90, 1)} << 42) | (u64{combine} << 45);
            if (floating) out |= (u64{insn.Bits(80, 1)} << 47) | (u64{insn.Bits(76, 4)} << 48);
            else out |= (u64{insn.Bits(73, 1)} << 48) | (u64{insn.Bits(76, 3)} << 49);
            emit(out);
            break;
        }
        case 0x212: case 0x812: case 0xa12: case 0xc12: { // Bounded LOP3 bitwise forms, no predicate output
            const u32 lut = insn.Bits(72, 8);
            const bool bounded_lut = lut == 0xc0 || lut == 0xfc || lut == 0xf8 || lut == 0x48 || lut == 0xe2 || lut == 0xfe ||
                lut == 0xc8 || lut == 0x78 || lut == 0x3c || lut == 0x30 || lut == 0xf4 || lut == 4 || lut == 0x0c;
            if (!bounded_lut && !insn.Bits(80, 1) && insn.Bits(87, 4) == 15 &&
                !(opcode == 0x212 && insn.Bits(40, 24))) {
                // [merge-lop3-generic] Any other truth table maps one-to-one onto the Maxwell three-input
                // LOP3.LUT, which uses the same operand-to-table-bit order (A=0xf0, B=0xcc, C=0xaa).
                u32 b = opcode == 0xc12 ? uniform_register(insn.Bits(32, 8)) : insn.Bits(32, 8);
                if (b == ~0U) return fail(index, "native uniform logic source");
                if (opcode == 0x812) {
                    mov_imm(ScratchB, insn.words[1]);
                    b = ScratchB;
                }
                if (opcode == 0xa12) {
                    if (!valid_cbuf() || insn.Bits(62, 2))
                        return fail(index, "native constant logic operand");
                    b = materialize(2, 0, ScratchB, false, false);
                }
                // Bits 81-83 name the predicate that receives (result != 0); PT (7) discards it.
                const u32 pred_target = insn.Bits(81, 3);
                emit(MaxwellOp::Lop3Register | predicate | dest | (u64{insn.Bits(24, 8)} << 8) |
                     (u64{b} << 20) | (u64{lut} << 28) | (u64{pred_target == 7 ? 0U : 3U} << 36) |
                     (u64{insn.Bits(64, 8)} << 39) | (u64{pred_target} << 48));
                break;
            }
            if (!bounded_lut || insn.Bits(80, 1) ||
                insn.Bits(87, 4) != 15 ||
                (opcode == 0x212 && insn.Bits(40, 24))) return fail(index, "native LUT/predicate mode");
            u32 b = opcode == 0xc12 ? uniform_register(insn.Bits(32, 8)) : insn.Bits(32, 8);
            if (b == ~0U) return fail(index, "native uniform logic source");
            if (opcode == 0x812) {
                mov_imm(ScratchB, insn.words[1]);
                b = ScratchB;
            }
            if (opcode == 0xa12) {
                if (!valid_cbuf() || insn.Bits(62, 2))
                    return fail(index, "native constant logic operand");
                b = materialize(2, 0, ScratchB, false, false);
            }
            const u32 a = insn.Bits(24, 8), c = insn.Bits(64, 8);
            const auto logical = [&](u32 target, u32 lhs, u32 rhs, u32 operation, u32 pred_target = 7) {
                emit(MaxwellOp::LopRegister | predicate | target | (u64{lhs} << 8) |
                     (u64{rhs} << 20) | (u64{operation} << 41) |
                     (u64{pred_target == 7 ? 0U : 3U} << 44) | (u64{pred_target} << 48));
            };
            const u32 pred_target = insn.Bits(81, 3);
            if (lut == 0x3c) {
                logical(static_cast<u32>(dest), a, b, 2, pred_target);
            } else if (lut == 4) {
                logical(ScratchA, b, a, 0);
                result.instructions.back() |= u64{1} << 40;
                logical(static_cast<u32>(dest), ScratchA, c, 0, pred_target);
                result.instructions.back() |= u64{1} << 40;
            } else if (lut == 0x30 || lut == 0x0c) {
                logical(static_cast<u32>(dest), lut == 0x0c ? b : a,
                        lut == 0x0c ? a : b, 0, pred_target);
                result.instructions.back() |= u64{1} << 40;
            } else if (lut == 0xe2) {
                logical(ScratchA, a, b, 0);
                logical(ScratchC, c, b, 0);
                result.instructions.back() |= u64{1} << 40;
                logical(static_cast<u32>(dest), ScratchA, ScratchC, 1, pred_target);
            } else if (lut == 0x30) {
                logical(static_cast<u32>(dest), a, b, 0, pred_target);
                result.instructions.back() |= u64{1} << 40;
            } else if (lut == 0xf4) {
                logical(ScratchA, b, c, 0);
                result.instructions.back() |= u64{1} << 40;
                logical(static_cast<u32>(dest), a, ScratchA, 1, pred_target);
            } else if (lut == 0x3c) {
                logical(static_cast<u32>(dest), a, b, 2, pred_target);
            } else if (lut == 0x78) {
                logical(ScratchA, b, c, 0);
                logical(static_cast<u32>(dest), a, ScratchA, 2, pred_target);
            } else if (lut == 0xc8) {
                logical(ScratchA, a, c, 1);
                logical(static_cast<u32>(dest), ScratchA, b, 0, pred_target);
            } else if (lut == 0xfe) {
                logical(ScratchA, a, b, 1);
                logical(static_cast<u32>(dest), ScratchA, c, 1, pred_target);
            } else if (lut == 0xf8) {
                logical(ScratchA, b, c, false);
                logical(static_cast<u32>(dest), a, ScratchA, 1, pred_target);
            } else if (lut == 0x48) {
                logical(ScratchA, a, c, 2);
                logical(static_cast<u32>(dest), ScratchA, b, 0, pred_target);
            } else {
                logical(static_cast<u32>(dest), a, b, lut == 0xfc ? 1U : 0U, pred_target);
            }
            break;
        }
        case 0x217: case 0x817: case 0xa17: case 0xc17: { // IMNMX register, immediate, constant, or uniform operand.
            if ((insn.words[2] & ~(0x04000200U | (opcode == 0xc17 ? 0x08000000U : 0U))) != 0x03800000 ||
                (opcode != 0x817 && opcode != 0xa17 && insn.words[1] > 255U))
                return fail(index, "native integer min/max mode");
            if (opcode == 0xa17 && (!valid_cbuf() || insn.Bits(62, 2)))
                return fail(index, "native constant min/max operand");
            u32 source = opcode == 0xa17 ? operand(1, false) : opcode == 0xc17 ? uniform_register(insn.words[1]) : insn.words[1];
            const bool small_immediate = opcode == 0x817 && insn.words[1] <= 0x7ffffU;
            if (opcode == 0x817 && !small_immediate) { mov_imm(ScratchB, insn.words[1]); source = ScratchB; }
            if (source == ~0U) return fail(index, "native uniform min/max operand");
            emit(base(small_immediate ? MaxwellOp::IMnmxImmediate : MaxwellOp::IMnmxRegister) |
                 (u64{insn.Bits(24, 8)} << 8) | (u64{source} << 20) |
                 (u64{insn.Bits(87, 4)} << 39) | (u64{insn.Bits(73, 1)} << 48));
            break;
        }
        case 0x499: { // USHF.L.U32.HI URd, URZ, URb, imm: imm << URb (S15.63 item 2; Fritchii 4f5c531), as 0x419.
            const u32 target = uniform_register(static_cast<u32>(dest));
            const u32 shift = uniform_register(insn.Bits(64, 8));
            if (insn.Bits(24, 8) != 63 || (insn.words[2] & ~0x8ffU) != 0x08010600 || (insn.words[3] & 0xc00001ffU) ||
                target == ~0U || target == 255 || shift == ~0U)
                return fail(index, "native uniform immediate high-word shift mode");
            mov_imm(ScratchA, insn.words[1]);
            emit(MaxwellOp::ShlRegister | predicate | target | (u64{ScratchA} << 8) | (u64{shift} << 20) |
                 (u64{insn.Bits(75, 1)} << 39));
            break;
        }
        case 0x419: { // SHF.L.U32.HI with zero low word and immediate high word.
            if (insn.Bits(24, 8) != 255 || (insn.words[2] & ~0x8ffU) != 0x00010600)
                return fail(index, "native immediate-word left shift mode");
            mov_imm(ScratchB, insn.words[1]);
            emit(base(MaxwellOp::ShlRegister) | (u64{ScratchB} << 8) |
                 (u64{insn.Bits(64, 8)} << 20) | (u64{insn.Bits(75, 1)} << 39));
            break;
        }
        case 0x819: { // SHF.HI, immediate shift
            const bool is_signed = insn.Bits(73, 2) == 2;
            if (!insn.Bits(80, 1) && insn.Bits(76, 1) && insn.Bits(73, 2) == 1 && !insn.Bits(75, 1) &&
                insn.words[1] <= 32) {
                // SHF.R.U64 low word of the funnel (Rc:Ra) >> imm (S15.38: the Ocarina's mesh programs; ported from
                // Frizti/Fritchii fritchii-v5.8.4 4f5c531). The translator reads bits 20-38 as the immediate, so the
                // U64 clamp (bit 38) would turn every shift into 63; shifts up to 32 need no clamp.
                emit(base(MaxwellOp::ShfRightImmediate) | (u64{insn.Bits(24, 8)} << 8) | (u64{insn.words[1]} << 20) |
                     (u64{insn.Bits(64, 8)} << 39));
                break;
            }
            if (!insn.Bits(80, 1) && insn.Bits(76, 1) && insn.Bits(64, 8) == 255 &&
                insn.Bits(73, 2) == 3 && !insn.Bits(75, 1) && insn.words[1] <= 32) {
                emit(base(MaxwellOp::ShrImmediate) | (u64{insn.Bits(24, 8)} << 8) | (u64{insn.words[1]} << 20));
                break;
            }
            if (!insn.Bits(80, 1) && !insn.Bits(76, 1) && insn.Bits(64, 8) == 255 &&
                insn.Bits(73, 2) == 3 && !insn.Bits(75, 1) && insn.words[1] <= 32) {
                if (insn.words[1] == 32) {
                    mov_imm(static_cast<u32>(dest), 0);
                } else {
                    const u64 operation = insn.Bits(76, 1)
                        ? MaxwellOp::ShrImmediate : MaxwellOp::ShlImmediate;
                    emit(base(operation) | (u64{insn.Bits(24, 8)} << 8) |
                         (u64{insn.words[1]} << 20));
                }
                break;
            }
            if ((insn.Bits(73, 2) != 3 && !is_signed) || insn.Bits(75, 1) || !insn.Bits(80, 1) || insn.words[1] > 32) return fail(index, "native funnel-shift mode");
            const u32 low = insn.Bits(24, 8), high = insn.Bits(64, 8), shift = insn.words[1];
            if (insn.Bits(76, 1)) {
                if (low != 255) return fail(index, "native nonzero low right-shift word");
                emit(base(MaxwellOp::ShrImmediate) | (u64{high} << 8) | (u64{shift} << 20) |
                     (u64{is_signed} << 48));
            } else {
                if (is_signed) return fail(index, "native signed left funnel shift");
                emit(base(MaxwellOp::ShfLeftImmediate) | (u64{low} << 8) | (u64{high} << 39) | (u64{shift} << 20));
            }
            break;
        }
        case 0xa11: { // LEA with constant base and carry predicate.
            if ((insn.words[2] & ~(0x0780f800U | 0xffU)) == 0x000f0400U && !insn.Bits(62, 2)) {
                const u32 base_high = operand(1, false);
                emit(MaxwellOp::ShfLeftImmediate | predicate | ScratchA | (u64{insn.Bits(24, 8)} << 8) |
                     (u64{insn.Bits(64, 8)} << 39) | (u64{insn.Bits(75, 5)} << 20));
                mov_imm(ScratchC, 1);
                emit(MaxwellOp::SelRegister | predicate | ScratchC | (u64{ScratchC} << 8) | (u64{255} << 20) |
                     (u64{insn.Bits(87, 4)} << 39));
                emit(base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) | (u64{base_high} << 20));
                emit(base(MaxwellOp::IAddRegister) | (dest << 8) | (u64{ScratchC} << 20));
                break;
            }
            if ((insn.words[2] & ~(0x07800000U | 0x0000f800U)) == 0x000f06ff && !insn.Bits(62, 2)) {
                const u32 source = insn.Bits(24, 8), base_high = operand(1, false);
                emit(MaxwellOp::ShrImmediate | predicate | ScratchA | (u64{source} << 8) |
                     (u64{32 - insn.Bits(75, 5)} << 20) | (u64{1} << 48));
                mov_imm(ScratchC, 1);
                emit(MaxwellOp::SelRegister | predicate | ScratchC | (u64{ScratchC} << 8) | (u64{255} << 20) |
                     (u64{insn.Bits(87, 3)} << 39) | (u64{insn.Bits(90, 1)} << 42));
                emit(base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) | (u64{base_high} << 20));
                emit(base(MaxwellOp::IAddRegister) | (dest << 8) | (u64{ScratchC} << 20));
                break;
            }
            if (insn.Bits(80, 1)) {
                if (insn.Bits(72, 1) || insn.Bits(74, 1) || insn.Bits(81, 3) != 7 ||
                    insn.Bits(64, 8) != 255 || insn.Bits(62, 2))
                    return fail(index, "native constant high effective address mode");
                const u32 b = operand(1, false);
                emit(MaxwellOp::ShrImmediate | predicate | ScratchA | (u64{insn.Bits(24, 8)} << 8) |
                     (u64{32 - insn.Bits(75, 5)} << 20));
                emit(base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) | (u64{b} << 20));
                break;
            }
            if (insn.Bits(72, 1) || insn.Bits(74, 1) || insn.Bits(80, 1) ||
                insn.Bits(62, 2))
                return fail(index, "native constant LEA carry mode");
            const u32 b = operand(1, false);
            emit(base(MaxwellOp::IScaddRegister) | (u64{insn.Bits(24, 8)} << 8) |
                (u64{b} << 20) | (u64{insn.Bits(75, 5)} << 39));
            if (insn.Bits(81, 3) != 7) emit(MaxwellOp::ISetpRegister | predicate | 7 | (u64{insn.Bits(81, 3)} << 3) |
                (dest << 8) | (u64{b} << 20) | (u64{7} << 39) | (u64{1} << 49));
            break;
        }
        case 0x211: case 0x811: case 0xc11: { // LEA with a register, immediate, or uniform base.
            if (opcode == 0xc11 && ((insn.words[1] & ~0xffU) || !insn.Bits(91, 1)))
                return fail(index, "native uniform effective address mode");
            if (opcode == 0x211 && !(insn.words[1] & ~0xffU) && (insn.words[2] & ~(0x0780f800U | 0xffU)) == 0x000f0400U && !insn.Bits(62, 2)) {
                const u32 base_high = insn.Bits(32, 8);
                emit(MaxwellOp::ShfLeftImmediate | predicate | ScratchA | (u64{insn.Bits(24, 8)} << 8) |
                     (u64{insn.Bits(64, 8)} << 39) | (u64{insn.Bits(75, 5)} << 20));
                mov_imm(ScratchC, 1);
                emit(MaxwellOp::SelRegister | predicate | ScratchC | (u64{ScratchC} << 8) | (u64{255} << 20) |
                     (u64{insn.Bits(87, 4)} << 39));
                emit(base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) | (u64{base_high} << 20));
                emit(base(MaxwellOp::IAddRegister) | (dest << 8) | (u64{ScratchC} << 20));
                break;
            }
            if (opcode == 0x211 && (insn.words[2] & ~(0x07800000U | 0x0000f800U)) == 0x000f06ff &&
                !(insn.words[1] & ~0xffU)) {
                const u32 a = insn.Bits(24, 8), b = insn.Bits(32, 8);
                emit(MaxwellOp::ShrImmediate | predicate | ScratchA | (u64{a} << 8) |
                     (u64{32 - insn.Bits(75, 5)} << 20) | (u64{1} << 48));
                mov_imm(ScratchC, 1);
                emit(MaxwellOp::SelRegister | predicate | ScratchC | (u64{ScratchC} << 8) | (u64{255} << 20) |
                     (u64{insn.Bits(87, 3)} << 39) | (u64{insn.Bits(90, 1)} << 42));
                emit(base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) | (u64{b} << 20));
                emit(base(MaxwellOp::IAddRegister) | (dest << 8) | (u64{ScratchC} << 20));
                break;
            }
            if (insn.Bits(80, 1)) {
                if (insn.Bits(72, 1) || insn.Bits(74, 1) || insn.Bits(81, 3) != 7 ||
                    insn.Bits(64, 8) != 255 || (opcode != 0x811 && insn.Bits(62, 2)))
                    return fail(index, "native high effective address mode");
                const u32 b = opcode == 0xc11 || opcode == 0x811 ? operand(1, false) : insn.Bits(32, 8);
                emit(MaxwellOp::ShrImmediate | predicate | ScratchA | (u64{insn.Bits(24, 8)} << 8) |
                    (u64{32 - insn.Bits(75, 5)} << 20) | (u64{insn.Bits(73, 1)} << 48));
                emit(base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) |
                    (u64{b} << 20));
                break;
            }
            if (opcode == 0x211 && (insn.words[2] & ~0x000ef800U) == 0x078000ffU &&
                !(insn.words[1] & ~0xffU) && insn.Bits(81, 3) != 7) {
                emit(MaxwellOp::MovRegister | predicate | ScratchC | (u64{insn.Bits(32, 8)} << 20) | (u64{15} << 39));
                const u32 target = dest == 255 ? ScratchA : static_cast<u32>(dest);
                emit(MaxwellOp::IScaddRegister | predicate | target | (u64{insn.Bits(24, 8)} << 8) |
                     (u64{ScratchC} << 20) | (u64{insn.Bits(75, 5)} << 39));
                emit(MaxwellOp::ISetpRegister | predicate | 7 | (u64{insn.Bits(81, 3)} << 3) |
                     (u64{target} << 8) | (u64{ScratchC} << 20) | (u64{7} << 39) | (u64{1} << 49));
                break;
            }
            if (insn.Bits(72, 1) || insn.Bits(74, 1) || insn.Bits(80, 1) || insn.Bits(81, 3) != 7 ||
                (opcode == 0x211 && insn.Bits(62, 2))) return fail(index, "native LEA carry/high mode");
            u32 b = opcode == 0xc11 ? operand(1, false) : insn.Bits(32, 8);
            if (opcode == 0x811) { mov_imm(ScratchB, insn.words[1]); b = ScratchB; }
            emit(base(MaxwellOp::IScaddRegister) | (u64{insn.Bits(24, 8)} << 8) |
                 (u64{b} << 20) | (u64{insn.Bits(75, 5)} << 39));
            break;
        }
        case 0x210: case 0x810: case 0xa10: case 0xc10: { // IADD3, including a uniform second source.
            if (opcode == 0xc10 && ((insn.words[1] & ~0x800000ffU) || !insn.Bits(91, 1)))
                return fail(index, "native uniform add source mode");
            if ((insn.words[2] & ~(0x000e0000U | (opcode == 0xc10 ? 0x08000000U : 0U))) == 0x07f1e0ffU && insn.Bits(81, 3) != 7 &&
                (opcode == 0x810 || !insn.Bits(63, 1))) {
                const u32 a = insn.Bits(24, 8);
                if ((a >= 250 && a != 255) || (dest >= 250 && dest != 255) ||
                    (opcode != 0x810 && insn.Bits(63, 1)) ||
                    (opcode == 0x210 && (insn.words[1] & ~0xffU)))
                    return fail(index, "native add carry source mode");
                const u32 b = operand(1, false);
                if (opcode == 0x210 && b >= 250 && b != 255)
                    return fail(index, "native add carry reserved register");
                emit(MaxwellOp::MovRegister | predicate | ScratchC | (u64{15} << 39) | (u64{b} << 20));
                const u32 target = dest == 255 ? ScratchA : static_cast<u32>(dest);
                emit(MaxwellOp::IAddRegister | predicate | target | (u64{a} << 8) | (u64{ScratchC} << 20));
                emit(MaxwellOp::ISetpRegister | predicate | 7 | (u64{insn.Bits(81, 3)} << 3) |
                     (u64{target} << 8) | (u64{ScratchC} << 20) | (u64{7} << 39) | (u64{1} << 49));
                break;
            }
            if (opcode == 0xa10 && insn.Bits(74, 1) && !insn.Bits(62, 2) &&
                (insn.words[2] & ~0x07800000U) == 0x007fe4ffU) {
                const u32 b = operand(1, false);
                mov_imm(ScratchA, 1);
                emit(MaxwellOp::SelRegister | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{255} << 20) |
                    (u64{insn.Bits(87, 3)} << 39) | (u64{insn.Bits(90, 1)} << 42));
                emit(base(MaxwellOp::IAddRegister) | (u64{insn.Bits(24, 8)} << 8) | (u64{b} << 20));
                emit(base(MaxwellOp::IAddRegister) | (dest << 8) | (u64{ScratchA} << 20));
                break;
            }
            const bool extended_add = insn.Bits(74, 1);
            const bool negate_a = insn.Bits(72, 1), negate_b = opcode != 0x810 && insn.Bits(63, 1);
            const bool negate_c = insn.Bits(75, 1);
            const bool outputs_carry = insn.Bits(81, 3) != 7 || insn.Bits(84, 3) != 7;
            if (extended_add || negate_c || insn.Bits(84, 3) != 7 ||
                (outputs_carry && (insn.Bits(64, 8) != 255 || negate_a || negate_b))) {
                const u32 a = insn.Bits(24, 8), c = insn.Bits(64, 8);
                const u32 first_output = insn.Bits(81, 3), second_output = insn.Bits(84, 3);
                if (guarded_uniform || (first_output != 7 && first_output == second_output) ||
                    (opcode == 0xa10 && (insn.Bits(62, 1) || insn.Bits(54, 5) >= 18)) || insn.Bits(73, 1) || insn.Bits(76, 1) ||
                    (a >= 250 && a != 255) || (c >= 250 && c != 255) ||
                    (dest >= 250 && dest != 255) ||
                    (opcode == 0x210 && ((insn.words[1] & ~0x800000ffU) ||
                        (insn.Bits(32, 8) >= 250 && insn.Bits(32, 8) != 255))) ||
                    (!extended_add && (insn.Bits(77, 4) != 15 || insn.Bits(87, 4) != 15)))
                    return fail(index, "native three-input carry mode");
                const auto move = [&](u32 target, u32 source) {
                    emit(MaxwellOp::MovRegister | predicate | target | (u64{15} << 39) | (u64{source} << 20));
                };
                const auto invert = [&](u32 target) {
                    emit(MaxwellOp::LopRegister | predicate | target | (u64{255} << 8) |
                         (u64{target} << 20) | (u64{1} << 40) | (u64{3} << 41) | (u64{7} << 48));
                };
                const auto accumulate = [&](u32 source) {
                    emit(MaxwellOp::IAddRegister | predicate | ScratchD | (u64{ScratchD} << 8) |
                         (u64{source} << 20) | (u64{1} << 47));
                    emit(MaxwellOp::IAddRegister | predicate | ScratchE | (u64{ScratchE} << 8) |
                         (u64{255} << 20) | (u64{1} << 43));
                };
                move(ScratchA, a);
                const u32 b = operand(1, false);
                move(ScratchB, b);
                move(ScratchC, c);
                if (negate_a) invert(ScratchA);
                if (negate_b) invert(ScratchB);
                if (negate_c) invert(ScratchC);
                emit(MaxwellOp::IAddRegister | predicate | ScratchD | (u64{ScratchA} << 8) |
                     (u64{ScratchB} << 20) | (u64{1} << 47));
                emit(MaxwellOp::IAddRegister | predicate | ScratchE | (u64{255} << 8) |
                     (u64{255} << 20) | (u64{1} << 43));
                accumulate(ScratchC);
                if (extended_add) {
                    for (u32 carry : {insn.Bits(87, 4), insn.Bits(77, 4)}) {
                        if (carry == 15) continue;
                        mov_imm(ScratchA, 1);
                        if (carry != 7)
                            emit(MaxwellOp::SelRegister | predicate | ScratchA | (u64{ScratchA} << 8) |
                                 (u64{255} << 20) | (u64{carry & 7} << 39) | (u64{carry >> 3} << 42));
                        accumulate(ScratchA);
                    }
                } else {
                    const u32 additions = static_cast<u32>(negate_a) + static_cast<u32>(negate_b) + static_cast<u32>(negate_c);
                    if (additions) { mov_imm(ScratchA, additions); accumulate(ScratchA); }
                }
                if (dest != 255) move(static_cast<u32>(dest), ScratchD);
                std::array<u32, 2> outputs{0, 1};
                if ((native_predicate & 7) != 7 && first_output == (native_predicate & 7))
                    std::swap(outputs[0], outputs[1]);
                for (u32 output : outputs) {
                    const u32 target = insn.Bits(81 + output * 3, 3);
                    if (target == 7) continue;
                    mov_imm(ScratchA, output + 1);
                    emit(MaxwellOp::ISetpRegister | predicate | 7 | (u64{target} << 3) |
                         (u64{ScratchE} << 8) | (u64{ScratchA} << 20) | (u64{7} << 39) | (u64{6} << 49));
                }
                break;
            }
            if (insn.Bits(64, 8) != 255 && !(insn.Bits(73, 4) & ~4U) && insn.Bits(77, 7) == 0x7f && insn.Bits(84, 7) == 0x7f) {
                const u32 b = operand(1, false);
                emit(MaxwellOp::IAddRegister | predicate | ScratchA | (u64{insn.Bits(24, 8)} << 8) |
                    (u64{b} << 20) | (u64{negate_b} << 48) | (u64{insn.Bits(72, 1)} << 49));
                emit(base(MaxwellOp::IAddRegister) | (u64{ScratchA} << 8) | (u64{insn.Bits(64, 8)} << 20) |
                     (u64{insn.Bits(75, 1)} << 48));
                break;
            }
            if (insn.Bits(64, 8) != 255 || insn.Bits(73, 4) || insn.Bits(77, 7) != 0x7f || insn.Bits(84, 7) != 0x7f) return fail(index, "native integer carry/third source");
            if (opcode == 0xa10 || opcode == 0xc10) {
                const u32 b = operand(1, false);
                emit(base(MaxwellOp::IAddRegister) | (u64{insn.Bits(24, 8)} << 8) | (u64{b} << 20) |
                    (u64{insn.Bits(63, 1)} << 48) | (u64{insn.Bits(72, 1)} << 49));
            } else if (opcode == 0x210 || opcode == 0xc10) {
                if (insn.words[1] & ~0x800000ffU) return fail(index, "native integer add register modifiers");
                const u32 b = opcode == 0xc10 ? operand(1, false) : insn.Bits(32, 8);
                emit(base(MaxwellOp::IAddRegister) | (u64{insn.Bits(24, 8)} << 8) |
                     (u64{b} << 20) | (u64{insn.Bits(63, 1)} << 48) | (u64{insn.Bits(72, 1)} << 49));
            } else {
                emit(base(MaxwellOp::IAdd32Immediate) | (u64{insn.Bits(24, 8)} << 8) | (u64{insn.words[1]} << 20) | (u64{insn.Bits(72, 1)} << 56));
            }
            break;
        }
        case 0x949: case 0x958: { // Captured BRX / BRXU with absolute native-PC table values
            if (insn.Bits(12, 4) != 7 || (insn.words[2] & ~0x3ffffU) != (opcode == 0x958 ? 0x0b800000U : 0x03800000U))
                return fail(index, "native computed branch mode");
            const u64 raw = insn.words[1] | (u64{insn.words[2] & 0x3ffff} << 32);
            const s64 relative = static_cast<s64>(raw << 14) >> 14;
            if (s64{index} * 16 + 16 + relative != 0)
                return fail(index, "native computed branch relative base");
            const s64 offset = -s64{address_of(static_cast<u32>(result.instructions.size()))} - 8;
            if (offset < -0x800000) return fail(index, "native computed branch range");
            const u32 source = opcode == 0x958 ? uniform_register(insn.Bits(24, 8)) : insn.Bits(24, 8);
            if (source == ~0U) return fail(index, "native uniform computed branch source");
            emit(MaxwellOp::Brx | predicate | (u64{source} << 8) |
                 ((static_cast<u64>(offset) & 0xffffff) << 20));
            break;
        }
        case 0x944: { // Verified CALL.REL.NOINC with R55 holding the return PC
            if (!main_exited && call_targets.empty() && barrier_tokens.empty() && native_predicate != 7 &&
                insn.words[0] == ((native_predicate << 12) | 0x944U) && insn.words[1] == 16 &&
                insn.words[2] == 0x03c00000 && index + 2 < code.size()) {
                const auto& back = code[index + 1];
                const u64 raw = back.words[1] | (u64{back.words[2] & 0x3ffffU} << 32);
                const s64 target = s64{index + 2} * 16 + (static_cast<s64>(raw << 14) >> 14);
                if (back.words[0] == 0x7947 && (back.words[2] & ~0x3ffffU) == 0x03800000 &&
                    target >= 0 && target <= s64{index} * 16 && target % 16 == 0) {
                    relocations.push_back({static_cast<u32>(result.instructions.size()), index + 2});
                    emit(MaxwellOp::Bra | predicate);
                    break;
                }
            }
            // A predicated NOINC forward transfer can terminate a loop at its
            // reconvergence point without a return-link setup or matching RET.
            // [merge-call-noinc-skip] The same transfer also skips an unconditional backward branch that closes a loop.
            bool skips_loop_branch = false;
            if (index + 2 < code.size() && code[index + 1].words[0] == 0x00007947 &&
                code[index + 1].words[2] == 0x0383ffff) {
                const auto& closing = code[index + 1];
                const u64 closing_raw = closing.words[1] | (u64{closing.words[2] & 0x3ffffU} << 32);
                const s64 closing_target = s64{index + 1} * 16 + 16 + (static_cast<s64>(closing_raw << 14) >> 14);
                skips_loop_branch = closing_target <= s64{index} * 16;
            }
            if (native_predicate != 7 && insn.words[1] == 16 && insn.words[2] == 0x03c00000 &&
                index + 2 < code.size() && code[index + 1].Bits(0, 12) == 0x947 &&
                (code[index + 2].Bits(0, 12) == 0x941 || skips_loop_branch)) {
                relocations.push_back({static_cast<u32>(result.instructions.size()), index + 2});
                emit(MaxwellOp::Bra | predicate);
                break;
            }
            if (!main_exited && native_predicate != 7 &&
                insn.words[0] == ((native_predicate << 12) | 0x944U) &&
                insn.words[1] == 16 && insn.words[2] == 0x03c00000 &&
                index + 2 < code.size() && !barrier_targets.empty()) {
                const auto& back = code[index + 1];
                const u64 raw_back = back.words[1] | (u64{back.words[2] & 0x3ffffU} << 32);
                const s64 relative_back = static_cast<s64>(raw_back << 14) >> 14;
                const s64 back_target = s64{index + 2} * 16 + relative_back;
                const s64 join = barrier_targets.back() / 16 - 1;
                s64 scope_start = -1;
                for (u32 previous = index; previous > 0; --previous) {
                    const auto& setup = code[previous - 1];
                    if (setup.words[0] == ((barrier_tokens.back() << 16) | 0x7945U) &&
                        s64{previous} * 16 + static_cast<s32>(setup.words[1]) == barrier_targets.back()) {
                        scope_start = s64{previous} * 16;
                        break;
                    }
                }
                bool cleanup = back.words[0] == 0x7947 &&
                    (back.words[2] & ~0x3ffffU) == 0x03800000 &&
                    scope_start >= 0 && back_target >= scope_start && back_target % 16 == 0 && back_target < s64{index} * 16 &&
                    join >= index + 2 && join < static_cast<s64>(code.size()) &&
                    code[join].words[0] == ((barrier_tokens.back() << 16) | 0x7941U) &&
                    code[join].words[1] == 0 && code[join].words[2] == 0x03800000;
                for (s64 cursor = index + 2; cleanup && cursor < join;) {
                    const auto& move = code[cursor];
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
                    relocations.push_back({static_cast<u32>(result.instructions.size()), index + 2});
                    emit(MaxwellOp::Bra | predicate);
                    break;
                }
            }
            const bool adjacent_link = !(main_exited || index == 0 || insn.words[0] != 0x7944 ||
                (insn.words[2] & ~0x3ffffU) != 0x03c00000 ||
                (code[index - 1].words[0] & ~0x00ff0000U) != 0x00007802 ||
                code[index - 1].Bits(16, 8) >= 250 ||
                code[index - 1].words[1] != (index + 1) * 16 ||
                code[index - 1].words[2] != 0xf00);
            u32 link = adjacent_link ? code[index - 1].Bits(16, 8) : 0;
            if (!adjacent_link) {
                // The return address may be set earlier, provided it is the same immediate, the link
                // register is not written afterwards, and nothing can enter between setup and call.
                if (main_exited || insn.words[0] != 0x7944 || (insn.words[2] & ~0x3ffffU) != 0x03c00000)
                    return fail(index, "native call linkage mode");
                u32 setup = ~0U;
                for (u32 cursor = index; cursor > 0; --cursor) {
                    const auto& move = code[cursor - 1];
                    if ((move.words[0] & ~0x00ff0000U) == 0x00007802 && move.Bits(16, 8) < 250 &&
                        move.words[1] == (index + 1) * 16 && move.words[2] == 0xf00) {
                        setup = cursor - 1;
                        break;
                    }
                }
                if (setup == ~0U) return fail(index, "native call linkage mode");
                link = code[setup].Bits(16, 8);
                for (u32 cursor = setup + 1; cursor < index; ++cursor) {
                    if (writes_link(code[cursor], link)) return fail(index, "native call linkage mode");
                }
                if (entered_from_outside(setup, index)) return fail(index, "native call linkage mode");
            }
            const u64 raw = insn.words[1] | (u64{insn.words[2] & 0x3ffff} << 32);
            const s64 relative = static_cast<s64>(raw << 14) >> 14;
            const s64 target = s64{index} * 16 + 16 + relative;
            if (target < 0 || target % 16) return fail(index, "native call destination alignment");
            for (size_t call = 0; call < call_targets.size(); ++call) {
                if (call_targets[call] == target / 16 && call_links[call] != link)
                    return fail(index, "native inconsistent call linkage");
            }
            call_targets.push_back(static_cast<u32>(target / 16));
            call_links.push_back(link);
            relocations.push_back({static_cast<u32>(result.instructions.size()), target / 16, true});
            emit(MaxwellOp::Cal);
            break;
        }
        case 0x950: { // Verified RET.REL.NODEC epilogue restoring the call link
            const u32 return_reg = insn.Bits(24, 8);
            bool inplace_link = active_link && return_reg == *active_link;
            if (inplace_link) {
                for (u32 previous = active_entry; previous + 1 < index; ++previous) {
                    const auto& body = code[previous];
                    const u32 op = body.Bits(0, 12);
                    if (op == 0x20b || op == 0x80b || op == 0xa0b || op == 0x918) continue;
                    if (op == 0x947) {
                        const u64 raw = body.words[1] | (u64{body.words[2] & 0x3ffffU} << 32);
                        const s64 target = s64{previous + 1} * 16 + (static_cast<s64>(raw << 14) >> 14);
                        if (target >= s64{active_entry} * 16 && target <= s64{index - 1} * 16) continue;
                        inplace_link = false;
                        break;
                    }
                    if ((op != 0x202 && op != 0x802 && op != 0x221 && op != 0x421 &&
                         op != 0x820 && op != 0x223 && op != 0x308 && op != 0x220 && op != 0x423 &&
                         op != 0x224 && op != 0x424 && op != 0x824 && op != 0x225 && op != 0x227 &&
                         op != 0x210 && op != 0x810 && op != 0x311 && op != 0x312 &&
                         op != 0x20c && op != 0x207 && op != 0x807 &&
                         op != 0xe24 && op != 0x348 && op != 0x589) ||
                        writes_link(body, return_reg)) {
                        inplace_link = false;
                        break;
                    }
                }
            }
            u32 upper_link_setup = index - 1;
            bool upper_link_ready = index > 0 &&
                code[index - 1].words[0] == (0x00007802U | ((return_reg + 1) << 16)) &&
                code[index - 1].words[1] == 0 && code[index - 1].words[2] == 0xf00;
            if (inplace_link) {
                upper_link_ready = false;
                for (u32 cursor = index; cursor > active_entry; --cursor) {
                    const auto& body = code[cursor - 1];
                    if (!writes_link(body, return_reg + 1)) continue;
                    upper_link_setup = cursor - 1;
                    upper_link_ready = body.words[1] == 0 &&
                        ((body.words[0] == (0x7802U | ((return_reg + 1) << 16)) && body.words[2] == 0xf00) ||
                         (body.words[0] == (0xff007424U | ((return_reg + 1) << 16)) && body.words[2] == 0x078e00ff));
                    break;
                }
            }
            // The callee may copy the link into the return register earlier than the instruction before
            // the RET, as long as nothing writes it again and nothing can enter after the copy.
            bool moved_link = false;
            if (main_exited && index >= 2 && active_link && !inplace_link && return_reg < 249 &&
                !(code[index - 2].words[0] == (0x00007202U | (return_reg << 16)) &&
                  code[index - 2].words[1] == *active_link && code[index - 2].words[2] == 0xf00 && upper_link_ready)) {
                u32 copy = ~0U, upper = ~0U;
                for (u32 cursor = index; cursor > active_entry; --cursor) {
                    if (copy == ~0U && writes_link(code[cursor - 1], return_reg)) copy = cursor - 1;
                    if (upper == ~0U && writes_link(code[cursor - 1], return_reg + 1)) upper = cursor - 1;
                }
                if (copy != ~0U && upper != ~0U && code[copy].words[0] == (0x00007202U | (return_reg << 16)) &&
                    code[copy].words[1] == *active_link && code[copy].words[2] == 0xf00 && code[upper].words[1] == 0 &&
                    ((code[upper].words[0] == (0x7802U | ((return_reg + 1) << 16)) && code[upper].words[2] == 0xf00) ||
                     (code[upper].words[0] == (0xff007424U | ((return_reg + 1) << 16)) &&
                      code[upper].words[2] == 0x078e00ff)) &&
                    !entered_from_outside(std::min(copy, upper), index)) {
                    moved_link = true;
                    upper_link_ready = true;
                }
            }
            if (!main_exited || index < 2 || !active_link ||
                (insn.words[0] & 0x00ffffffU) != 0x00007950 || return_reg >= 249 ||
                (insn.words[2] & ~0x3ffffU) != 0x03c00000 ||
                (!inplace_link && !moved_link && (code[index - 2].words[0] != (0x00007202U | (return_reg << 16)) ||
                 code[index - 2].words[1] != *active_link || code[index - 2].words[2] != 0xf00)) ||
                !upper_link_ready || !barrier_tokens.empty())
                return fail(index, "native return linkage mode");
            const u64 raw = insn.words[1] | (u64{insn.words[2] & 0x3ffff} << 32);
            const s64 relative = static_cast<s64>(raw << 14) >> 14;
            if (s64{index} * 16 + 16 + relative != 0)
                return fail(index, "native return relative base");
            for (const auto& relocation : relocations) {
                if (relocation.call && relocation.target == active_entry) continue;
                if ((inplace_link && relocation.target > upper_link_setup && relocation.target < index &&
                     relocation.output_index < result.source_instruction_offsets[upper_link_setup]) ||
                    (inplace_link && relocation.target > active_entry && relocation.target < index &&
                     relocation.output_index < result.source_instruction_offsets[active_entry]) ||
                    relocation.target == index ||
                    (relocation.target == index - 1 && (!inplace_link ||
                     relocation.output_index < result.source_instruction_offsets[active_entry])))
                    return fail(index, "native branch bypasses return linkage");
            }
            emit(MaxwellOp::Ret);
            bool complete = true;
            for (u32 target : call_targets) complete &= target <= index;
            if (complete) return finish(index);
            break;
        }
        case 0x348: // WARPSYNC with a register lane mask: lanes are emulated independently.
            if (insn.words[2] != 0x03800000 || insn.words[1] > 254)
                return fail(index, "native warp sync mode");
            emit(MaxwellOp::Nop | predicate);
            break;
        case 0x845: case 0x906: { // I2FP.F32 / I2F.F32 of a 32-bit immediate, folded to the exact float.
            const bool is_signed = insn.Bits(74, 1);
            if ((insn.words[2] & ~(0xc000U | 0x400U)) != 0x00201000 || dest == 255)
                return fail(index, "native integer immediate conversion mode");
            const s64 value = is_signed ? s64{static_cast<s32>(insn.words[1])} : s64{insn.words[1]};
            if (value > (1 << 24) || value < -(1 << 24))
                return fail(index, "native integer immediate conversion range");
            mov_imm(static_cast<u32>(dest), std::bit_cast<u32>(static_cast<float>(value)));
            break;
        }
        case 0x948: { // Full-mask warp sync at an existing outer reconvergence point.
            const bool full_mask_sync = insn.words[0] == 0x7948 && insn.words[1] == 0xffffffff &&
                insn.words[2] == 0x03800000;
            // NoOp mode: without tokens there is no outer join to check against. A full-mask WARPSYNC gets the memory
            // barrier the token mode emits at an outer join: memory ordering only, not a wait for the lanes (S15-D9).
            if (barrier_noop && full_mask_sync) {
                ++result.barrier_noops;
                emit(MaxwellOp::Membar | predicate | (u64{1} << 8));
                break;
            }
            if (!full_mask_sync || index == 0 ||
                code[index - 1].words[0] != ((last_outer_sync_token << 16) | 0x7941) || !barrier_tokens.empty() ||
                last_outer_sync_target != s64{index} * 16) {
                // [merge-warpsync-bare] A full-mask WARPSYNC outside every reconvergence scope that no
                // branch or call reaches has nothing to join; lanes are emulated together.
                bool reached = full_mask_sync ? !barrier_tokens.empty() : true;
                for (u32 previous = 0; !reached && previous < code.size(); ++previous) {
                    const auto& branch = code[previous];
                    const u32 op = branch.Bits(0, 12);
                    if (op == 0x949 || op == 0x958) { reached = true; break; }
                    if (op != 0x945 && op != 0x947 && op != 0x944) continue;
                    const u64 raw = branch.words[1] | (u64{branch.words[2] & 0x3ffff} << 32);
                    const s64 relative = op == 0x945 ? static_cast<s32>(branch.words[1]) :
                                         static_cast<s64>(raw << 14) >> 14;
                    if (s64{previous + 1} * 16 + relative == s64{index} * 16) reached = true;
                }
                if (reached) return fail(index, "native warp synchronization mode");
                emit(MaxwellOp::Nop | predicate);
                break;
            }
            for (u32 previous = 0; previous < code.size(); ++previous) {
                const auto& branch = code[previous];
                const u32 op = branch.Bits(0, 12);
                // Computed targets are checked when resolving the native address map.
                if (op != 0x945 && op != 0x947 && op != 0x944) continue;
                const u64 raw = branch.words[1] | (u64{branch.words[2] & 0x3ffff} << 32);
                const s64 relative = op == 0x945 ? static_cast<s32>(branch.words[1]) :
                                     static_cast<s64>(raw << 14) >> 14;
                const s64 target = s64{previous + 1} * 16 + relative;
                if (target != s64{index} * 16) continue;
                if (op != 0x945 || branch.Bits(16, 4) != last_outer_sync_token)
                    return fail(index, "native warp synchronization bypass");
            }
            // SSY/SYNC already joins the lanes; retain memory ordering as well.
            emit(MaxwellOp::Membar | predicate | (u64{1} << 8));
            break;
        }
        case 0x942: { // Cancel every inner scope before an exit that reaches the outer sync.
            if (barrier_noop) {
                // NoOp mode: nothing to emit; the scope it leaves must be open, else the program is malformed.
                if (std::ranges::find(noop_scopes, insn.Bits(16, 4)) == noop_scopes.end())
                    return fail(index, "native barrier cancellation scope");
                ++result.barrier_noops;
                break;
            }
            if (std::ranges::find(validated_barrier_cancellations, index) != validated_barrier_cancellations.end()) break;
            if (barrier_tokens.size() < 2) return fail(index, "native barrier cancellation mode");
            if (!barrier_sync_scopes.back() && barrier_sync_scopes[barrier_sync_scopes.size() - 2] &&
                index + 1 < code.size() && insn.words[0] ==
                    ((barrier_tokens.back() << 16) | (native_predicate << 12) | 0x942) &&
                insn.words[1] == 0 && insn.words[2] == 0x03800000) {
                const s64 join = barrier_targets[barrier_targets.size() - 2] - 16;
                const s64 inner_join = barrier_targets.back() - 16;
                const bool split_exit = (native_predicate & 7) != 7 &&
                    branches_to(index + 1, native_predicate ^ 8U, inner_join) &&
                    branches_to(index + 2, 7, join);
                if ((branches_through_exclusive_path_to(index + 1, native_predicate, join) || split_exit) &&
                    join >= barrier_targets.back() && join % 16 == 0 &&
                    static_cast<u64>(join / 16) < code.size() &&
                    code[join / 16].words[0] == ((barrier_tokens[barrier_tokens.size() - 2] << 16) | 0x7941) &&
                    code[join / 16].words[1] == 0 && code[join / 16].words[2] == 0x03800000) {
                    // The parent SYNC discards this canceled inner PBK token.
                    break;
                }
            }
            const u32 count = static_cast<u32>(barrier_tokens.size() - 1);
            if (index + count >= code.size()) return fail(index, "native barrier cancellation bounds");
            // BREAK's second condition (87-90, PT when unused): the scope is left when the guard
            // and it both hold (@P0 BREAK P1, B1 in Donkey Kong Bananza). Accepted for a single
            // cancellation whose exit branch carries the same guard and condition, so the scope is
            // left exactly on the path that takes the branch.
            const u32 cancel_condition = insn.Bits(87, 4);
            if (cancel_condition != 7 && count != 1) return fail(index, "native barrier cancellation mode");
            const u32 cancel_mode = cancel_condition == 7 ? 0x03800000U : cancel_condition << 23;
            for (u32 i = 0; i < count; ++i) {
                const auto& cancel = code[index + i];
                if (cancel.words[0] != ((barrier_tokens[count - i] << 16) | (native_predicate << 12) | 0x942) ||
                    cancel.words[1] || cancel.words[2] != cancel_mode || barrier_sync_scopes[count - i])
                    return fail(index, "native barrier cancellation mode");
            }
            const auto prove_exit_path = [&]() {
                if (cancel_condition != 7) return false;
                const u32 first = index + count;
                const auto& entry = code[first];
                if (entry.Bits(0, 12) != 0x947 ||
                    (entry.Bits(12, 4) != native_predicate &&
                     entry.Bits(12, 4) != (native_predicate ^ 8U))) return false;
                const s64 outer_join = barrier_targets.front() / 16 - 1;
                if (outer_join < 0 || static_cast<u64>(outer_join) >= code.size()) return false;
                struct State { u32 pc, known, values; std::vector<u32> frames; };
                State initial{first, 0, 0, {}};
                if ((native_predicate & 7) != 7) {
                    initial.known = 1U << (native_predicate & 7);
                    initial.values = (native_predicate & 8) ? 0 : initial.known;
                }
                for (u32 scope = 1; scope < barrier_tokens.size(); ++scope)
                    initial.frames.push_back(0x80000000U |
                        ((static_cast<u32>(barrier_targets[scope] / 16) - 1) << 4) | barrier_tokens[scope]);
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
                    if (seen.size() > 65536 || state.pc > outer_join || state.pc <= index) return false;
                    if (state.pc == outer_join) {
                        if (std::any_of(state.frames.begin(), state.frames.end(), [](u32 frame) { return !(frame & 0x80000000U); }))
                            return false;
                        reached_join = true;
                        continue;
                    }
                    const auto& op = code[state.pc];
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
                            std::ranges::find(cancellation_parent_scopes, state.pc) != cancellation_parent_scopes.end()) return false;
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
            u32 branch_index = index + count;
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
                if (branch_index >= code.size()) return false;
                const auto& move = code[branch_index];
                if (!guarded_move(move) || move.Bits(12, 4) != native_predicate) break;
                if (moves == max_moves) return false;
                ++branch_index;
            }
            bool split_exit = false;
            if (count == 1 && native_predicate != 7 && cancel_condition == 7 && branch_index + 1 < code.size()) {
                const auto& resume = code[branch_index];
                if (resume.words[0] == (((native_predicate ^ 8U) << 12) | 0x947) &&
                    resume.words[2] == 0x03800000 &&
                    s64{branch_index + 1} * 16 + static_cast<s32>(resume.words[1]) == barrier_targets.back() - 16 &&
                    code[branch_index + 1].words[0] == 0x7947) {
                    split_exit = true;
                    ++branch_index;
                }
            }
            const auto& branch = code[branch_index];
            // The exit branch's own second condition must match the BREAK's (PT for both when unused).
            if (branch.Bits(0, 12) != 0x947 || branch.Bits(12, 4) != (split_exit ? 7U : native_predicate) ||
                (branch.words[2] & ~(0xfU << 23)) != 0 || branch.Bits(87, 4) != cancel_condition)
                return false;
            const s64 target = s64{branch_index + 1} * 16 + static_cast<s32>(branch.words[1]);
            const s64 join = barrier_targets.front() - 16;
            const s64 inner_end = *std::max_element(barrier_targets.begin() + 1, barrier_targets.end());
            if (target < inner_end || target > join || target % 16 || join < 0 || join % 16 ||
                static_cast<u64>(join / 16) >= code.size() ||
                code[join / 16].words[0] != ((barrier_tokens.front() << 16) | 0x7941) ||
                code[join / 16].words[1] || code[join / 16].words[2] != 0x03800000)
                return false;
            // With two scopes the branch may also land on straight-line cleanup that runs into the
            // outer join (Donkey Kong Bananza: two moves, then BSYNC B0). The outer SYNC removes the
            // canceled inner token along with its own, so the join sees the same stack either way.
            // The cleanup must belong to this exit alone: entered from no other branch, and not by
            // falling through, as the unconditional branch before it ensures.
            const auto branch_destination = [&](size_t at) {
                const u64 raw = code[at].words[1] | (u64{code[at].words[2] & 0x3ffff} << 32);
                return s64(at + 1) * 16 + (static_cast<s64>(raw << 14) >> 14);
            };
            const auto exclusive_cleanup = [&] {
                const auto& before = code[target / 16 - 1];
                if (before.Bits(0, 12) != 0x947 || before.Bits(12, 4) != 7 || before.Bits(87, 4) != 7)
                    return false;
                for (size_t at = 0; at < code.size(); ++at) {
                    if (at == branch_index || code[at].Bits(0, 12) != 0x947) continue;
                    const s64 destination = branch_destination(at);
                    if (destination >= target && destination < join) return false;
                }
                return std::all_of(code.begin() + target / 16, code.begin() + join / 16, [](const auto& cleanup) {
                    const u32 op = cleanup.Bits(0, 12);
                    return op != 0x947 && op != 0x945 && op != 0x941 && op != 0x942 && op != 0x944 &&
                           op != 0x948 && op != 0x949 && op != 0x94d && op != 0x950 && op != 0x958 &&
                           op != 0x95b;
                });
            };
            const bool cleanup_block =
                barrier_tokens.size() == 2 && target != join && !split_exit && exclusive_cleanup();
            if (barrier_tokens.size() == 2 && target != join && !split_exit && !cleanup_block)
                return false;
            for (s64 at = (split_exit ? target : inner_end) / 16; !cleanup_block && target != join && at < join / 16; ++at) {
                const auto& exit = code[at];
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
                return fail(index, "native barrier cancellation exit path");
            for (u32 i = 0; i < count; ++i) validated_barrier_cancellations.push_back(index + i);
            // The outer SSY pop discards the canceled inner PBK tokens on this path.
            break;
        }
        case 0x947: case 0x945: case 0x941: { // BRA / BSSY B0 / BSYNC B0
            if (barrier_noop && opcode != 0x947) {
                // NoOp mode: no Maxwell token, but the native pairing is checked with the token mode's messages: it is
                // a check of the decoding, not of the Maxwell flow stack. A branch to one of these lands on the next
                // emitted instruction (source_instruction_offsets).
                const u32 token = insn.Bits(16, 4);
                if (opcode == 0x945) {
                    if (noop_scopes.size() >= 16U || std::ranges::find(noop_scopes, token) != noop_scopes.end() ||
                        insn.Bits(12, 4) != 7) return fail(index, "native nested reconvergence token");
                    noop_scopes.push_back(token);
                } else {
                    if (noop_scopes.empty() || noop_scopes.back() != token || insn.Bits(12, 4) != 7)
                        return fail(index, "native reconvergence token");
                    noop_scopes.pop_back();
                }
                ++result.barrier_noops;
                break;
            }
            if (opcode == 0x947 && (insn.words[2] & ~0x3ffffU) == 0x0b800000U) {
                // BRA.DIV Ur: the warp-uniformity shortcut around a library shuffle (VOTEU, BRA.DIV, inline
                // SHFL or call). Lanes are emulated together, so the shortcut is always taken; the
                // fall-through call computes the same value.
                if (insn.words[0] != ((insn.Bits(24, 8) << 24) | 0x7947U) || insn.Bits(24, 8) >= 63 ||
                    (insn.words[1] & 3) != 3)
                    return fail(index, "native divergence branch mode");
                insn.words[0] = 0x7947;
                insn.words[1] &= ~3U;
                insn.words[2] = 0x03800000 | (insn.words[2] & 0x3ffffU);
            }
            u64 branch_predicate = predicate;
            if (opcode == 0x947 && insn.Bits(87, 4) != 7) {
                if (insn.Bits(12, 4) != 7) {
                    relocations.push_back({static_cast<u32>(result.instructions.size()), index + 1});
                    emit(MaxwellOp::Bra | (u64{insn.Bits(12, 4) ^ 8U} << 16));
                }
                branch_predicate = u64{insn.Bits(87, 4)} << 16;
            } else if (insn.Bits(87, 4) != 7) {
                return fail(index, "native extra branch condition");
            }
            if (opcode == 0x941) {
                if (barrier_tokens.empty() || barrier_tokens.back() != insn.Bits(16, 4) || insn.Bits(12, 4) != 7) return fail(index, "native reconvergence token");
                const bool inner = !barrier_sync_scopes.back();
                if (barrier_tokens.size() == 1) {
                    last_outer_sync_target = barrier_targets.back();
                    last_outer_sync_token = barrier_tokens.back();
                }
                barrier_targets.pop_back();
                barrier_tokens.pop_back();
                barrier_sync_scopes.pop_back();
                emit(inner ? MaxwellOp::Brk : MaxwellOp::Sync);
                break;
            }
            if (opcode == 0x945) {
                if (barrier_tokens.size() >= 16U ||
                    std::find(barrier_tokens.begin(), barrier_tokens.end(), insn.Bits(16, 4)) != barrier_tokens.end() ||
                    insn.Bits(12, 4) != 7) return fail(index, "native nested reconvergence token");
                barrier_sync_scopes.push_back(!has_barrier_break || barrier_tokens.empty() ||
                    std::ranges::find(cancellation_parent_scopes, index) != cancellation_parent_scopes.end());
                barrier_tokens.push_back(insn.Bits(16, 4));
                barrier_targets.push_back(s64{index + 1} * 16 + static_cast<s32>(insn.words[1]));
            }
            s64 relative = static_cast<s32>(insn.words[1]);
            if (opcode == 0x947) {
                const u64 raw = insn.words[1] | (u64{insn.words[2] & 0x3ffff} << 32);
                relative = static_cast<s64>(raw << 14) >> 14;
            }
            const s64 target = s64{index} * 16 + 16 + relative;
            if (target < 0 || target % 16) return fail(index, "native branch destination alignment");
            relocations.push_back({static_cast<u32>(result.instructions.size()), target / 16});
            emit(opcode == 0x947 ? MaxwellOp::Bra | branch_predicate :
                 !barrier_sync_scopes.back() ? MaxwellOp::Pbk :
                 MaxwellOp::Ssy);
            break;
        }
        case 0x94d: { // EXIT
            if (insn.Bits(84, 2)) return fail(index, "native special EXIT mode");
            const u32 exit_condition = insn.Bits(87, 4);
            if (exit_condition != 7 && native_predicate != 7) {
                relocations.push_back({static_cast<u32>(result.instructions.size()), index + 1});
                emit(MaxwellOp::Bra | (u64{native_predicate ^ 8U} << 16));
            }
            emit(MaxwellOp::Exit |
                 (exit_condition == 7 ? predicate : u64{exit_condition} << 16));
            if (native_predicate != 7 || exit_condition != 7) break;
            if (!barrier_tokens.empty()) return fail(index, "native unclosed reconvergence scope");
            if (call_targets.empty()) {
                const bool pending_branch = std::any_of(relocations.begin(), relocations.end(),
                    [&](const Relocation& relocation) { return relocation.target > index; });
                if (!pending_branch) {
                    // A captured BRX table can target blocks after this EXIT; the capture only extends past the
                    // first EXIT for such programs, so lower the rest instead of finishing here.
                    if (index + 1 < code.size() && has_indirect_branch) break;
                    return finish(index);
                }
                break;
            }
            const bool pending_main_branch = std::any_of(relocations.begin(), relocations.end(),
                [&](const Relocation& relocation) { return !relocation.call && relocation.target > index; });
            if (pending_main_branch) break;
            if (main_exited) return fail(index, "native library exits without returning");
            for (u32 target : call_targets) {
                if (target <= index) return fail(index, "native call target overlaps main program");
            }
            main_exited = true;
            break;
        }
        default:
            return fail(index, "unsupported native opcode");
        }
        if (!pressure.prefix.empty() && (original_opcode == 0x231 || original_opcode == 0x431 ||
            original_opcode == 0x631 || original_opcode == 0x831 || original_opcode == 0xa31)) {
            const u32 first = result.source_instruction_offsets[index] + static_cast<u32>(pressure.prefix.size());
            for (auto& relocation : relocations)
                if (!relocation.call && relocation.output_index >= first && relocation.target == index + 1)
                    relocation.output_target = static_cast<u32>(result.instructions.size());
        }
        result.instructions.insert(result.instructions.end(), pressure.suffix.begin(), pressure.suffix.end());
        if (!operand_error.empty()) return fail(index, operand_error);
        if (uniform_outside_reserve) return fail(index, "native uniform bank register");
        if (guarded_uniform) restore_predicate();
        if (uniform_predicate_bank) {
            emit(MaxwellOp::P2RImmediatePt | UniformPredicates | (u64{UniformPredicates} << 8) | (u64{0x7f} << 20));
            emit(MaxwellOp::R2PImmediatePt | (u64{SavedVectorPredicates} << 8) | (u64{0x7f} << 20));
        }
    }
    return fail(static_cast<u32>(code.size()), main_exited ? "native program lacks captured library return" : "native program has no unconditional EXIT");
}

/// `barrier_noop_fallback` (policy barrier_noop_fallback; off unless the caller passes it): a program the token mode
/// refuses with one of the three refusals below is lowered again in the NoOp mode, whose result (accepted or
/// not) is returned with the token mode's refusal kept. A program the token mode accepts never reaches the NoOp mode.
inline LoweredProgram LowerToMaxwell(std::span<const Instruction> code,
                                     std::span<const u32> verified_traps = {}, bool allow_register_spills = false,
                                     bool geometry = false, u64 native_code_address = 0,
                                     bool barrier_noop_fallback = false) {
    const auto lower = [&](BarrierMode mode) {
        // Each retry lowers the floor strictly (it stays above R168), so this ends after at most 48 passes.
        u32 floor = UniformBankBase;
        for (;;) {
            LoweredProgram result = LowerToMaxwellPass(code, verified_traps, allow_register_spills, geometry,
                                                       native_code_address, floor, mode);
            if (result.uniform_floor_needed >= floor) return result;
            floor = result.uniform_floor_needed;
        }
    };
    LoweredProgram result = lower(BarrierMode::Tokens);
    // An unconditional EXIT inside an open scope (S15.33, B5: the Bananza's 0x29173bc200) is a token-model refusal too;
    // in the NoOp mode the exit is per thread and the scope's join needs no token.
    if (!barrier_noop_fallback || result ||
        (result.error != "native barrier cancellation exit path" && result.error != "native barrier cancellation mode" &&
         result.error != "native unclosed reconvergence scope"))
        return result;
    LoweredProgram noop = lower(BarrierMode::NoOp);
    noop.token_refusal = result.error;
    noop.token_refusal_offset = result.error_offset;
    return noop;
}

} // namespace Shader::Ampere

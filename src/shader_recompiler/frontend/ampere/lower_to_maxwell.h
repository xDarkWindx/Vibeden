// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
// Encoding reference: Mesa NAK sm70_encode.rs (MIT), Copyright 2022 Collabora, Ltd.
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <span>
#include <set>
#include <optional>
#include <string_view>
#include <vector>
#include "common/common_types.h"
#include "shader_recompiler/frontend/ampere/instruction.h"
#include "shader_recompiler/frontend/ampere/lowering/context.h"
#include "shader_recompiler/frontend/ampere/lowering/dispatch.h"
#include "shader_recompiler/frontend/ampere/lowering/flow.h"
#include "shader_recompiler/frontend/ampere/lowering/scan.h"
#include "shader_recompiler/frontend/ampere/lowering/encodings.h"
#include "shader_recompiler/frontend/ampere/lowering/registers.h"
#include "shader_recompiler/frontend/ampere/register_pressure.h"

namespace Shader::Ampere {

// Lower only operations whose semantics are representable by the existing
// Maxwell frontend. These are new instructions, not reinterpretations of the
// native bytes. Scheduling/control words are added by the environment adapter.
// geometry: the program is a geometry shader (OUT, LEPC, the exit stub and ISBERD are accepted);
// native_code_address is the GPU address of its first instruction, for LEPC.
// uniform_floor: the lowest register of the extended uniform bank the reserve must cover (216: none known).
inline LoweredProgram LowerToMaxwellPass(std::span<const Instruction> code, std::span<const u32> verified_traps,
                                         bool allow_register_spills, bool geometry, u64 native_code_address,
                                         u32 uniform_floor, BarrierMode barrier_mode = BarrierMode::Tokens,
                                         FormBitsMode form_bits = FormBitsMode::Refuse) {
    // The pass state lives in Lowering::Program (lowering/context.h); the names below refer to its members.
    using Lowering::Relocation;
    Lowering::Program program{code, verified_traps, allow_register_spills, geometry, native_code_address, uniform_floor,
                              barrier_mode, form_bits};
    LoweredProgram& result = program.result;
    const bool barrier_noop = program.barrier_noop;
    std::vector<Relocation>& relocations = program.relocations;
    program.has_barrier_break = !barrier_noop && std::any_of(code.begin(), code.end(), [](const auto& instruction) {
        return instruction.Bits(0, 12) == 0x942;
    });
    program.has_indirect_branch = std::any_of(code.begin(), code.end(), [](const auto& instruction) {
        const u32 op = instruction.Bits(0, 12);
        return op == 0x949 || op == 0x958;
    });
    std::vector<u32>& call_targets = program.call_targets;
    std::vector<u32>& call_links = program.call_links;
    bool& main_exited = program.main_exited;
    Lowering::ScanRegisterReserve(program);
    const u32 reserved_register = program.reserved_register;
    const auto fail = [&](u32 index, std::string_view reason) { return program.Fail(index, reason); };
    const auto finish = [&](u32 index) { return program.Finish(index); };
    if (code.empty() || code.size() > 65536) return fail(0, "invalid native program size");
    Lowering::ScanCancellationParentScopes(program);
    for (u32 index = 0; index < code.size(); ++index) {
        // The instruction's state lives in Lowering::Context (lowering/context.h), built anew for every instruction;
        // the names below refer to its members, so the helpers read the values the forms leave there.
        Lowering::Context ctx{program, index, code[index]};
        Instruction& insn = ctx.insn;
        result.source_instruction_offsets.push_back(static_cast<u32>(result.instructions.size()));
        u32& opcode = ctx.opcode;
        const u32 original_opcode = ctx.original_opcode;
        std::optional<u32>& active_link = ctx.active_link;
        u32& active_entry = ctx.active_entry;
        if (main_exited) {
            for (size_t call = 0; call < call_targets.size(); ++call) {
                if (call_targets[call] <= index && call_targets[call] >= active_entry) {
                    active_entry = call_targets[call];
                    active_link = call_links[call];
                }
            }
            if (active_link && Lowering::WritesLink(insn, *active_link))
                return fail(index, "native callee overwrites link register");
        }
        // Scratch values and emulated uniform state occupy reserved high GPRs.
        // Reject native accesses that could alias that state.
        RegisterPressure& pressure = ctx.pressure;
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
        bool& uniform_outside_reserve = ctx.uniform_outside_reserve;
        const auto uniform_register = [&](u32 reg) -> u32 { return ctx.UniformRegister(reg); };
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
        const bool uniform_predicate_bank = ctx.uniform_predicate_bank = original_opcode == 0x290 || original_opcode == 0x890 || original_opcode == 0x892 ||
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
        const bool uniform_predication = ctx.uniform_predication = !uniform_predicate_bank && (opcode == 0x899 || opcode == 0xabb || opcode == 0xab9 || opcode == 0xc82 || opcode == 0x882 ||
            original_opcode == 0x291 || original_opcode == 0x2a4 || original_opcode == 0x4a4 || original_opcode == 0x8a4 || original_opcode == 0x891 || original_opcode == 0x890 || original_opcode == 0x290 ||
            original_opcode == 0x292);
        const u32 native_predicate = ctx.native_predicate = insn.Bits(12, 4);
        const bool guarded_uniform = ctx.guarded_uniform = uniform_predication && native_predicate != 7;
        if (guarded_uniform && (native_predicate & 7) == 7)
            return fail(index, "native inverted uniform true predicate");
        ctx.predicate = u64{guarded_uniform ? ((native_predicate & 8) | 6) : native_predicate} << 16;
        ctx.dest = insn.Bits(16, 8);
        // The shared helpers are Lowering::Context methods; these forward to them for the forms still in the switch.
        std::string_view& operand_error = ctx.operand_error;
        const auto emit = [&](u64 word) { ctx.Emit(word); };
        const auto save_predicate = [&] { ctx.SavePredicate(); };
        const auto restore_predicate = [&] { ctx.RestorePredicate(); };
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
        // Every form is a family function of lowering/<family>.h, found through the table of lowering/dispatch.h; its
        // Outcome is what the switch's break, return fail and return finish were. An opcode without one is refused.
        const Lowering::Handler handler = Lowering::Handlers[opcode];
        if (!handler) return fail(index, "unsupported native opcode");
        // The form check (native-shader-gaps.md S16.12, S16.13): a bit of the native instruction as captured that its
        // opcode does not explain is refused with its position, in both barrier modes, before the form reads anything.
        // A form would otherwise lower an instruction it does not model as the one it does, without saying so.
        // FormBitsMode::Warn (policy native_form_bits, a declared mitigation, S16.14): the instruction is lowered as if
        // the check had passed, as before it existed, and the first reason is noted for the caller to log; nothing the
        // check adds reaches the lowered words in that mode.
        if (const std::string_view anomaly = Lowering::FormCheck(code[index], original_opcode); !anomaly.empty()) {
            if (program.form_bits == FormBitsMode::Refuse) return fail(index, anomaly);
            if (result.form_bit_notes.size() < MaxFormBitNotes)
                result.form_bit_notes.push_back({index * static_cast<u32>(sizeof(Instruction)), original_opcode,
                                                 code[index].words, anomaly});
            ++result.form_bit_anomalies;
        }
        const Lowering::Outcome outcome = handler(ctx);
        if (outcome == Lowering::Outcome::Refused) return fail(index, ctx.refusal);
        if (outcome == Lowering::Outcome::Finished) return finish(index);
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
/// `form_bits` (policy native_form_bits; Refuse unless the caller passes Warn): what every pass does with an instruction
/// the form check flags (FormBitsMode). The result's form_bit_notes come from the pass that gave it.
inline LoweredProgram LowerToMaxwell(std::span<const Instruction> code,
                                     std::span<const u32> verified_traps = {}, bool allow_register_spills = false,
                                     bool geometry = false, u64 native_code_address = 0,
                                     bool barrier_noop_fallback = false,
                                     FormBitsMode form_bits = FormBitsMode::Refuse) {
    const auto lower = [&](BarrierMode mode) {
        // Each retry lowers the floor strictly (it stays above R168), so this ends after at most 48 passes.
        u32 floor = UniformBankBase;
        for (;;) {
            LoweredProgram result = LowerToMaxwellPass(code, verified_traps, allow_register_spills, geometry,
                                                       native_code_address, floor, mode, form_bits);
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

/// The form-bit notes of `program` as one text for the log (policy native_form_bits=warn): per note the instruction's
/// byte offset, raw opcode and native words, and the reason the Refuse mode would give; then how many more flagged
/// instructions the notes leave out. Empty when nothing was flagged.
inline std::string DescribeFormBitNotes(const LoweredProgram& program) {
    std::string text;
    for (const FormBitNote& note : program.form_bit_notes) {
        char head[96];
        std::snprintf(head, sizeof(head), "%sinstruction %#x opcode %#05x [%08x %08x %08x %08x]: ",
                      text.empty() ? "" : "; ", note.offset, note.opcode, note.words[0], note.words[1], note.words[2],
                      note.words[3]);
        text += head;
        text += note.reason;
    }
    if (program.form_bit_anomalies > program.form_bit_notes.size())
        text += "; and " + std::to_string(program.form_bit_anomalies - program.form_bit_notes.size()) + " more";
    return text;
}

} // namespace Shader::Ampere

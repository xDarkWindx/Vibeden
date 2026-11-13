// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Test only (native-shader-gaps.md S16.2, S16-D2, S16.8): the scratch collision checker of the native lowering. Never
// built into the emulator; the tests (native_lowering/scratch_collision.cpp, native_shader.cpp's ClobbersOperand) and
// tools/native-lowering-diff/scratch_check.cpp include it. It decodes the Maxwell words the lowering writes (the
// registers each one reads and writes, for the encodings of lowering/encodings.h; matched as Maxwell::Decode does,
// from maxwell.inc) and, for each native instruction of a lowered program, reports:
// - OperandClobbered: a lowered word wrote a register of the lowering's scratch set (lowering/registers.h: R238..R254)
//   that lies below the program's reserve and is a register operand of the native instruction, and a later word of the
//   same native instruction reads it: the instruction reads its own scratch instead of the native value;
// - UnreservedScratchWritten: a lowered word wrote a register of the scratch set below the program's reserve that is
//   not a declared native destination (lowering/operands.h) and not restored by the register shadowing suffix: the native value
//   there is lost if the program reads it later (next_native_use says what the following native code does first);
// - SavedPredicateOverwritten: between a P2R that saves predicates into a register and the R2P that restores them from
//   it, a word writes that register (SavedGuardPredicate is ScratchD).
// Limits (declared): the native operands are the ones the lowering's forms declare (lowering/operands.h, read through
// Lowering::RegistersOf: the read and the written vector operands with their spans), so a form that declares a field
// wrongly misleads this checker as it would the lowering (the leak verifier, tools/native-lowering-diff/leak_check.cpp,
// does not depend on the declaration); the counts of multi-register reads and writes of texture, surface and attribute
// words are approximations (up to 4); a word whose encoding the table does not know is counted in unknown_words and
// checked for nothing. The native liveness of
// UnreservedScratchWritten is a straight scan of the following instructions (no branches), a hint, not a proof.
#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string_view>
#include <vector>
#include "common/common_types.h"
#include "shader_recompiler/frontend/ampere/lower_to_maxwell.h"
#include "shader_recompiler/frontend/ampere/lowering/scan.h"

namespace Shader::Ampere::LoweringCheck {

enum class MaxwellOpcode {
#define INST(name, cute, encode) name,
#include "shader_recompiler/frontend/maxwell/maxwell.inc"
#undef INST
    Unknown,
};

namespace Detail {
struct Pattern {
    u64 mask, value;
    MaxwellOpcode opcode;
    std::string_view name;
};
constexpr Pattern MakePattern(const char* encode, MaxwellOpcode opcode, std::string_view name) {
    u64 mask = 0, value = 0, bit = u64{1} << 63;
    for (int i = 0; encode[i] != '\0'; ++i) {
        if (encode[i] == '0' || encode[i] == '1') {
            mask |= bit;
            if (encode[i] == '1') value |= bit;
            bit >>= 1;
        } else if (encode[i] == '-') {
            bit >>= 1;
        }
    }
    return {mask, value, opcode, name};
}
// The size is spelled out: deducing it from 281 initializers exceeds the compilers' fold expression limits.
inline constexpr std::array<Pattern, static_cast<size_t>(MaxwellOpcode::Unknown)> Patterns{{
#define INST(name, cute, encode) MakePattern(encode, MaxwellOpcode::name, #name),
#include "shader_recompiler/frontend/maxwell/maxwell.inc"
#undef INST
}};
} // namespace Detail

/// The Maxwell opcode of `word`: the first maxwell.inc pattern that matches, as Maxwell::Decode.
inline MaxwellOpcode DecodeMaxwell(u64 word) {
    for (const auto& pattern : Detail::Patterns)
        if ((word & pattern.mask) == pattern.value) return pattern.opcode;
    return MaxwellOpcode::Unknown;
}
inline std::string_view NameOf(MaxwellOpcode opcode) {
    for (const auto& pattern : Detail::Patterns)
        if (pattern.opcode == opcode) return pattern.name;
    return "unknown";
}

/// The general purpose registers a Maxwell word reads and writes (RZ left out).
struct Effect {
    bool known = true;
    std::vector<u32> reads, writes;
};

inline Effect EffectOf(u64 word) {
    using enum MaxwellOpcode;
    const auto field = [&](u32 bit) { return static_cast<u32>((word >> bit) & 0xff); };
    Effect effect;
    const auto read = [&](u32 bit, u32 count = 1) {
        const u32 reg = field(bit);
        for (u32 i = 0; i < count && reg + i < 255; ++i) effect.reads.push_back(reg + i);
    };
    const auto write = [&](u32 bit, u32 count = 1) {
        const u32 reg = field(bit);
        for (u32 i = 0; i < count && reg + i < 255; ++i) effect.writes.push_back(reg + i);
    };
    // Memory widths: 0-3 below 32 bits, 4 32, 5 64, 6 128 (LDG/STG/LDS/STS/LDL/STL/LDC bits 48-50).
    const auto width = [&](u32 bit) {
        const u32 size = static_cast<u32>((word >> bit) & 7);
        return size == 5 ? 2U : size >= 6 ? 4U : 1U;
    };
    const MaxwellOpcode opcode = DecodeMaxwell(word);
    switch (opcode) {
    case IADD_reg: case ISCADD_reg: case IMNMX_reg: case LOP_reg: case SHR_reg: case SHL_reg: case SEL_reg:
    case ISET_reg: case FADD_reg: case FMUL_reg: case FMNMX_reg: case FSET_reg: case HMUL2_reg: case HADD2_reg:
    case HSET2_reg: case FSWZADD:
        read(8); read(20); write(0); break;
    case POPC_reg: case FLO_reg: case I2I_reg: case F2F_reg: case F2I_reg: case I2F_reg:
        read(20); write(0); break;
    case MOV_reg:
        // The register shadowing copies (NativeRegisterCopy) name banks at bits 8-9 (destination) and 10-11 (source);
        // only bank 0 is a general purpose register.
        if (((word >> 10) & 3) == 0) read(20);
        if (((word >> 8) & 3) == 0) write(0);
        break;
    case XMAD_reg: case FFMA_reg: case HFMA2_reg: case LOP3_reg: case SHF_l_reg: case SHF_r_reg:
        read(8); read(20); read(39); write(0); break;
    case XMAD_imm: case SHF_l_imm: case SHF_r_imm:
        read(8); read(39); write(0); break;
    case IADD32I: case LOP32I: case FMUL32I: case SHR_imm: case SHL_imm: case IMNMX_imm: case BFE_imm: case LOP_imm:
    case MUFU: case P2R_imm:
        read(8); write(0); break;
    case MOV32I: case MOV_cbuf: case F2F_cbuf: case S2R: case VOTE:
        write(0); break;
    case ISETP_reg: case FSETP_reg: case HSETP2_reg:
        read(8); read(20); break;
    case R2P_imm: case BRX:
        read(8); break;
    case PSETP: case BRA: case CAL: case RET: case EXIT: case KIL: case SSY: case PBK: case BRK: case SYNC: case BAR:
    case MEMBAR: case NOP:
        break;
    case SHFL:
        read(8);
        if (!((word >> 28) & 1)) read(20);
        if (!((word >> 29) & 1)) read(39);
        write(0); break;
    case LDC:
        read(8); write(0, width(48)); break;
    case LDG: case LDS: case LDL:
        read(8, opcode == LDG && ((word >> 45) & 1) ? 2 : 1); write(0, width(48)); break;
    case STG: case STS: case STL:
        read(8, opcode == STG && ((word >> 45) & 1) ? 2 : 1); read(0, width(48)); break;
    case ATOM: case ATOMS:
        read(8); read(20); write(0); break;
    case RED:
        read(8); read(0); break;
    case ALD:
        read(8); read(39); write(0, static_cast<u32>((word >> 47) & 3) + 1); break;
    case AST:
        read(8); read(39); read(0, static_cast<u32>((word >> 47) & 3) + 1); break;
    case IPA:
        read(8); read(20); read(39); write(0); break;
    case OUT_reg:
        read(8); read(20); write(0); break;
    case OUT_imm:
        read(8); write(0); break;
    case ISBE_nx2:
        // The stage buffer pseudo instruction of task and mesh programs (lowering/attribute.h, 0xefc0): the address at
        // 8; the register at 0 is the data a write (bit 48) stores, or the destination of a read.
        read(8);
        if ((word >> 48) & 1) read(0);
        else write(0);
        break;
    case SULD: case TEX: case TEX_b: case TLD4: case TLD4_b: case TXD: case TXD_b: case TLD: case TLD_b: case TXQ:
    case TXQ_b: case TMML: case TMML_b:
        read(8, 4); read(20, 4); write(0, 4); break;
    case SUST:
        read(8, 4); read(0, 4); read(39); break;
    case TEXS: case TLDS: case TLD4S:
        read(8); read(20); write(0, 2); write(28, 2); break;
    default:
        effect.known = false; break;
    }
    return effect;
}

/// The seed check of the funnel tests (native_shader.cpp, ClobbersOperand): whether a word of `lowered` reads one of
/// `operands` after an earlier word of `lowered` wrote it. A word the table does not know counts as a clobber.
inline bool ReadsOperandAfterWrite(std::span<const u64> lowered, std::span<const u32> operands) {
    std::vector<u32> written;
    for (const u64 word : lowered) {
        const Effect effect = EffectOf(word);
        if (!effect.known) return true;
        for (const u32 reg : effect.reads)
            if (std::ranges::find(written, reg) != written.end() && std::ranges::find(operands, reg) != operands.end())
                return true;
        written.insert(written.end(), effect.writes.begin(), effect.writes.end());
    }
    return false;
}

enum class CollisionKind : u8 { OperandClobbered, UnreservedScratchWritten, SavedPredicateOverwritten };

inline std::string_view NameOf(CollisionKind kind) {
    switch (kind) {
    case CollisionKind::OperandClobbered: return "operand-clobbered";
    case CollisionKind::UnreservedScratchWritten: return "unreserved-scratch-written";
    case CollisionKind::SavedPredicateOverwritten: return "saved-predicate-overwritten";
    }
    return "?";
}

/// What the native code after the instruction does first with a register, by a straight scan (no branches).
enum class NativeUse : u8 { None, Read, Written };

struct Collision {
    CollisionKind kind;
    u32 native_index;
    u32 native_opcode;
    u32 reg;
    u32 lowered_index; ///< the word (absolute, in LoweredProgram::instructions) that writes `reg`
    MaxwellOpcode writer;
    NativeUse next_native_use = NativeUse::None;
};

struct CheckResult {
    std::vector<Collision> collisions;
    u32 reserved_register = 0;
    u32 unknown_words = 0;
    std::vector<MaxwellOpcode> unknown_opcodes;
};

/// The registers of lowering/registers.h: the uniform predicate bank saves (R238, R239) and the scratch (R240..R254).
constexpr bool IsScratch(u32 reg) {
    return reg >= SavedVectorPredicates && reg <= ScratchE;
}

/// The registers a native instruction's form declares it reads (`write` false) or writes (`write` true): every register
/// of each declared vector operand's span, RZ left out (lowering/operands.h; the remapped uniform mirrors are not native
/// registers and are left out too).
inline std::vector<u32> NativeRegisters(const Instruction& insn, bool write) {
    std::vector<u32> registers;
    for (const Lowering::RegisterOperand& operand : Lowering::RegistersOf(insn.Bits(0, 12)).operands) {
        if (operand.bank != Lowering::RegisterBank::Vector ||
            (operand.access == Lowering::RegisterAccess::Write) != write)
            continue;
        const u32 reg = insn.Bits(operand.bit, 8), count = operand.Count(insn);
        for (u32 component = 0; component < count && reg + component < 255; ++component)
            registers.push_back(reg + component);
    }
    return registers;
}

/// The register operands a native instruction reads.
inline std::vector<u32> NativeOperands(const Instruction& insn) {
    return NativeRegisters(insn, false);
}

inline NativeUse NextNativeUse(std::span<const Instruction> code, u32 after, u32 reg) {
    for (u32 at = after + 1; at < code.size(); ++at) {
        const auto operands = NativeOperands(code[at]);
        if (std::ranges::find(operands, reg) != operands.end()) return NativeUse::Read;
        const auto written = NativeRegisters(code[at], true);
        if (std::ranges::find(written, reg) != written.end()) return NativeUse::Written;
    }
    return NativeUse::None;
}

/// Checks `lowered`, the result of lowering `code` with `reserved_register` as the program's reserve.
inline CheckResult CheckLowered(std::span<const Instruction> code, const LoweredProgram& lowered, u32 reserved_register) {
    CheckResult check;
    check.reserved_register = reserved_register;
    if (!lowered) return check;
    const auto& offsets = lowered.source_instruction_offsets;
    for (u32 index = 0; index < offsets.size() && index < code.size(); ++index) {
        const size_t first = offsets[index];
        const size_t last = index + 1 < offsets.size() ? offsets[index + 1] : lowered.instructions.size();
        const Instruction& insn = code[index];
        const u32 native_opcode = insn.Bits(0, 12);
        const auto operands = NativeOperands(insn);
        const auto dests = NativeRegisters(insn, true);
        const auto is_dest = [&](u32 reg) { return std::ranges::find(dests, reg) != dests.end(); };
        // The shadowing suffix restores the borrowed low registers from bank 2 (NativeRegisterCopy(0, low, 2, low)).
        std::vector<u32> restored;
        for (size_t at = first; at < last; ++at) {
            const u64 word = lowered.instructions[at];
            if (DecodeMaxwell(word) == MaxwellOpcode::MOV_reg && ((word >> 8) & 3) == 0 && ((word >> 10) & 3) == 2)
                restored.push_back(static_cast<u32>(word & 0xff));
        }
        struct Write { u32 reg; size_t at; MaxwellOpcode by; };
        std::vector<Write> scratch_writes; // scratch below the reserve, written so far in this instruction
        std::vector<std::pair<u32, size_t>> saves; // open P2R saves: register, word
        const auto report = [&](CollisionKind kind, u32 reg, size_t at, MaxwellOpcode by) {
            for (const auto& c : check.collisions)
                if (c.kind == kind && c.native_index == index && c.reg == reg) return;
            check.collisions.push_back({kind, index, native_opcode, reg, static_cast<u32>(at), by,
                                        NextNativeUse(code, index, reg)});
        };
        for (size_t at = first; at < last; ++at) {
            const u64 word = lowered.instructions[at];
            const MaxwellOpcode op = DecodeMaxwell(word);
            const Effect effect = EffectOf(word);
            if (!effect.known) {
                ++check.unknown_words;
                if (std::ranges::find(check.unknown_opcodes, op) == check.unknown_opcodes.end())
                    check.unknown_opcodes.push_back(op);
                continue;
            }
            for (const u32 reg : effect.reads) {
                for (const auto& w : scratch_writes)
                    if (w.reg == reg && std::ranges::find(operands, reg) != operands.end())
                        report(CollisionKind::OperandClobbered, reg, w.at, w.by);
                if (op == MaxwellOpcode::R2P_imm)
                    std::erase_if(saves, [&](const auto& save) { return save.first == reg; });
            }
            for (const u32 reg : effect.writes) {
                for (const auto& save : saves)
                    if (save.first == reg) report(CollisionKind::SavedPredicateOverwritten, reg, at, op);
                if (IsScratch(reg) && reg < reserved_register) {
                    scratch_writes.push_back({reg, at, op});
                    if (!is_dest(reg) && std::ranges::find(restored, reg) == restored.end())
                        report(CollisionKind::UnreservedScratchWritten, reg, at, op);
                }
            }
            if (op == MaxwellOpcode::P2R_imm && (word & 0xff) != 255) saves.emplace_back(static_cast<u32>(word & 0xff), at);
        }
    }
    return check;
}

/// Lowers `code` as LowerToMaxwell does (the uniform floor retries; with `barrier_noop_fallback`, the NoOp mode after
/// the token mode's barrier refusals), keeps the floor of the pass that gave the result, and checks it.
inline CheckResult LowerAndCheck(std::span<const Instruction> code, std::span<const u32> verified_traps,
                                 bool allow_register_spills, bool geometry, u64 native_code_address,
                                 bool barrier_noop_fallback, LoweredProgram* out = nullptr) {
    u32 floor = UniformBankBase;
    const auto lower = [&](BarrierMode mode) {
        floor = UniformBankBase;
        for (;;) {
            LoweredProgram result = LowerToMaxwellPass(code, verified_traps, allow_register_spills, geometry,
                                                       native_code_address, floor, mode);
            if (result.uniform_floor_needed >= floor) return result;
            floor = result.uniform_floor_needed;
        }
    };
    LoweredProgram result = lower(BarrierMode::Tokens);
    if (barrier_noop_fallback && !result &&
        (result.error == "native barrier cancellation exit path" || result.error == "native barrier cancellation mode" ||
         result.error == "native unclosed reconvergence scope"))
        result = lower(BarrierMode::NoOp);
    Lowering::Program program{code, verified_traps, allow_register_spills, geometry, native_code_address, floor,
                              result.barrier_mode};
    Lowering::ScanRegisterReserve(program);
    CheckResult check = CheckLowered(code, result, program.reserved_register);
    if (out) *out = std::move(result);
    return check;
}

} // namespace Shader::Ampere::LoweringCheck

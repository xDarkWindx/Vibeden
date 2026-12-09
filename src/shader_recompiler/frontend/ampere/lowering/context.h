// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The state of the native lowering (frontend/ampere/lower_to_maxwell.h) and the helpers its instruction forms share
// (native-shader-gaps.md S16.2, S16.8.1). Lowering::Program is one pass of LowerToMaxwellPass: its inputs, what the scan
// before the loop finds, the result being built, the relocations and the flow state; every pass and every uniform floor
// retry builds a new one. Lowering::Context is one native instruction of that pass: the instruction as the driver rewrote
// it (register shadowing, uniform mapping), the remapped opcode, the guard and the deferred refusals. Its members change
// while a form runs (predicate and insn are rewritten by some forms) and the helpers read their current value, as the
// lambdas they came from did; a form must not copy one of them to a local before calling a helper. Header only: the
// tools build the lowering as one header translation unit.
#pragma once

#include <algorithm>
#include <array>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "common/common_types.h"
#include "shader_recompiler/frontend/ampere/instruction.h"
#include "shader_recompiler/frontend/ampere/isa.h"
#include "shader_recompiler/frontend/ampere/lowering/encodings.h"
#include "shader_recompiler/frontend/ampere/lowering/operands.h"
#include "shader_recompiler/frontend/ampere/lowering/registers.h"
#include "shader_recompiler/frontend/ampere/register_pressure.h"

namespace Shader::Ampere {

/// How BSSY, BSYNC and BREAK are lowered (native-shader-gaps.md S15.16 and S15.22). Tokens: as Maxwell SSY/PBK/SYNC/BRK,
/// with the proofs that keep the Maxwell flow stack consistent. NoOp: as nothing, the native pairing still checked; only
/// for a program the token mode refused at a barrier, under the policy barrier_noop_fallback (a declared mitigation:
/// the lanes' reconvergence there is not proven).
enum class BarrierMode : u8 { Tokens, NoOp };

/// What LowerToMaxwellPass does with a native instruction its form check flags (native-shader-gaps.md S16.13, S16.14): a
/// bit its opcode does not explain, a bit or field outside its declared form. Refuse: the instruction is refused with
/// the reason (the exact behaviour). Warn (policy native_form_bits=warn, a declared mitigation): the form runs as if
/// the check had passed, as before the check existed, and the anomaly is reported in LoweredProgram::form_bit_notes
/// for the caller to log. The pure lowering never reads the policy: the caller passes the mode.
enum class FormBitsMode : u8 { Refuse, Warn };

/// One instruction the form check flagged in the Warn mode: its byte offset, raw opcode (bits 0-11), the native words
/// as captured and the reason the Refuse mode would give (it names the bit or field and the form).
struct FormBitNote {
    u32 offset{};
    u32 opcode{};
    std::array<u32, 4> words{};
    std::string_view reason;

    bool operator==(const FormBitNote&) const = default;
};

/// How many flagged instructions LoweredProgram::form_bit_notes keeps (the count goes on).
inline constexpr size_t MaxFormBitNotes = 4;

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
    /// FormBitsMode::Warn: the instructions the form check flagged and lowered anyway (always 0 in the Refuse mode),
    /// and the first MaxFormBitNotes of them.
    u32 form_bit_anomalies{};
    std::vector<FormBitNote> form_bit_notes;

    explicit operator bool() const { return error.empty(); }
};

namespace Lowering {

/// A branch or call written at output_index, patched by Program::Finish once the target's output position is known.
struct Relocation { u32 output_index; s64 target; bool call = false; u32 output_target = ~0U; };

/// A half-precision source operand: register (or the scratch it was materialized in), swizzle and modifiers.
struct HalfSource { u32 reg, swizzle; bool absolute, negate; };

/// How a form ends: lowered (the next instruction follows), refused (Context::refusal) or the pass finished here.
enum class Outcome : u8 { Lowered, Refused, Finished };

/// A refusal text built at run time (it names a bit), kept for the life of the process so the string_view of
/// LoweredProgram::error stays valid. Bounded: one text per distinct reason (bit and form).
inline std::string_view InternRefusal(std::string text) {
    static std::mutex mutex;
    static std::set<std::string, std::less<>> texts;
    std::scoped_lock lock{mutex};
    return *texts.insert(std::move(text)).first;
}

/// One pass of LowerToMaxwellPass.
struct Program {
    Program(std::span<const Instruction> code_, std::span<const u32> verified_traps_, bool allow_register_spills_,
            bool geometry_, u64 native_code_address_, u32 uniform_floor_, BarrierMode barrier_mode_,
            FormBitsMode form_bits_ = FormBitsMode::Refuse)
        : code{code_}, verified_traps{verified_traps_}, allow_register_spills{allow_register_spills_},
          geometry{geometry_}, native_code_address{native_code_address_}, uniform_floor{uniform_floor_},
          barrier_mode{barrier_mode_}, barrier_noop{barrier_mode_ == BarrierMode::NoOp}, form_bits{form_bits_} {
        result.barrier_mode = barrier_mode_;
    }

    // Inputs.
    std::span<const Instruction> code;
    std::span<const u32> verified_traps;
    bool allow_register_spills;
    bool geometry;
    u64 native_code_address;
    u32 uniform_floor;
    BarrierMode barrier_mode;
    bool barrier_noop;
    FormBitsMode form_bits;

    // What the scan before the loop finds; constant while the loop runs.
    bool has_barrier_break = false;
    bool has_indirect_branch = false;
    bool uses_uniform_bank = false;
    bool uses_extended_uniform_bank = false;
    u32 lowest_extended_register = 0; // lowest R that a named UR16..UR62 maps to (see Context::UniformRegister)
    std::array<bool, 16> used_low_uniform{};
    bool uses_async_copy = false;
    bool uses_matrix = false;
    bool uses_signed_wide = false;
    u32 register_limit = 0;
    u32 reserved_register = 0;
    std::vector<u32> cancellation_parent_scopes;

    // What the forms write.
    LoweredProgram result;
    std::vector<Relocation> relocations;
    std::vector<u32> barrier_tokens;
    std::vector<bool> barrier_sync_scopes;
    std::vector<s64> barrier_targets;
    std::vector<u32> validated_barrier_cancellations;
    std::vector<u32> noop_scopes; // NoOp mode: the native BSSY tokens open, for the pairing checks
    s64 last_outer_sync_target = -1;
    u32 last_outer_sync_token = ~0U;
    std::vector<u32> call_targets;
    std::vector<u32> call_links;
    bool main_exited = false;

    /// The Maxwell address of output instruction `index`: one scheduling word before every three instructions.
    static u32 AddressOf(u32 index) { return 0x50U + index * 8 + ((index + 1) / 3) * 8; }

    /// The refused result: no instructions, the native offset and the reason.
    LoweredProgram Fail(u32 index, std::string_view reason) {
        result.instructions.clear();
        result.source_instruction_offsets.clear();
        result.error_offset = index * sizeof(Instruction);
        result.error = reason;
        return result;
    }

    /// The accepted result, ending at native instruction `index`: the relocations patched.
    LoweredProgram Finish(u32 index) {
        for (const auto& relocation : relocations) {
            if (relocation.target > index) return Fail(index, "native branch or call leaves captured program");
            const u32 target = relocation.output_target != ~0U ? relocation.output_target :
                result.source_instruction_offsets[static_cast<size_t>(relocation.target)];
            const s64 relative = s64{AddressOf(target)} - AddressOf(relocation.output_index) - 8;
            if (relative < -0x800000 || relative > 0x7fffff) return Fail(index, "lowered branch distance");
            result.instructions[relocation.output_index] |= (static_cast<u64>(relative) & 0xffffff) << 20;
        }
        result.source_size = (index + 1) * sizeof(Instruction);
        return result;
    }
};

/// One native instruction of a pass. The driver fills the members in the order LowerToMaxwellPass computes them.
struct Context {
    Context(Program& program_, u32 index_, const Instruction& instruction)
        : program{program_}, index{index_}, insn{instruction}, opcode{instruction.Bits(0, 12)},
          original_opcode{opcode}, pressure{instruction} {}

    Program& program;
    u32 index;
    /// The instruction as rewritten by register shadowing and the uniform mapping; some forms rewrite it further.
    Instruction insn;
    /// The opcode, remapped to the vector form for the uniform forms the driver maps (the bodies test both).
    u32 opcode;
    u32 original_opcode;
    std::optional<u32> active_link;
    u32 active_entry = 0;
    RegisterPressure pressure;
    /// A uniform register the scan did not see, mapped below the reserve (refused in the epilogue; see UniformRegister).
    bool uniform_outside_reserve = false;
    bool uniform_predicate_bank = false;
    bool uniform_predication = false;
    u32 native_predicate = 7;
    bool guarded_uniform = false;
    /// The guard of the emitted instructions, at bits 16-19; some forms change it, and the helpers read the current one.
    u64 predicate = 0;
    u64 dest = 0;
    /// A refusal found inside a helper, checked in the epilogue after the pressure suffix.
    std::string_view operand_error;
    /// The reason of an Outcome::Refused.
    std::string_view refusal;
    /// The register operands the instruction's raw opcode declares (lowering/operands.h), read by Reg.
    const Registers* registers = nullptr;

    Outcome Fail(std::string_view reason) {
        refusal = reason;
        return Outcome::Refused;
    }

    /// The native register named by the 8-bit field at `bit` of the instruction as the driver left it (shadowed or
    /// mapped), for a form to read or write: the one way a form reads a register field (native-shader-gaps.md S16.20.2
    /// guard 1). A field its raw opcode does not declare, or a declared vector operand still reaching into the reserve
    /// (any register of its span, as the shadow decision inspects it), is a refusal with the reason (deferred like the other
    /// operand errors: the form runs on with RZ, and the epilogue refuses the instruction), never a register of the
    /// lowering's own state.
    u32 Reg(u32 bit) {
        const RegisterOperand* operand = registers ? registers->Find(bit) : nullptr;
        const u32 count = operand ? operand->Count(insn) : 0;
        if (count == 0) {
            DeferRefusal(InternRefusal("native register field at " + std::to_string(bit) + " not declared for opcode " +
                                       HexOpcode(original_opcode)));
            return 255;
        }
        const u32 reg = insn.Bits(bit, 8);
        // Every register of the operand's span, as the shadow decision inspects it (S16.9 M18).
        if (operand->bank == RegisterBank::Vector && reg != 255) {
            for (u32 component = 0; component < count; ++component) {
                if (InReserve(reg + component, program.reserved_register)) {
                    DeferRefusal(InternRefusal("native register field at " + std::to_string(bit) +
                                               " inside the lowering's reserve for opcode " +
                                               HexOpcode(original_opcode)));
                    return 255;
                }
            }
        }
        return reg;
    }
    /// The first deferred refusal wins.
    void DeferRefusal(std::string_view reason) {
        if (operand_error.empty()) operand_error = reason;
    }
    static std::string HexOpcode(u32 opcode) {
        static constexpr char Digits[] = "0123456789abcdef";
        return std::string{"0x"} + Digits[(opcode >> 8) & 15] + Digits[(opcode >> 4) & 15] + Digits[opcode & 15];
    }
    u32 UniformRegister(u32 reg) {
        if (reg < 16) return UniformBankBase + reg;
        if (reg < 63) {
            const u32 mapped = UniformBankBase - (reg / 16) * 16 + reg % 16;
            if (mapped < program.register_limit) {
                uniform_outside_reserve = true;
                program.result.uniform_floor_needed = std::min(program.result.uniform_floor_needed, mapped);
            }
            return mapped;
        }
        if (reg == 63) return 255;
        return ~0U;
    }
    u64 Base(u64 opcode_bits) const { return opcode_bits | predicate | dest; }
    u64 Cbuf() const {
        return (u64{insn.Bits(38, 16) / 4} << 20) | (u64{insn.Bits(54, 5)} << 34);
    }
    bool IsBindlessCbuf() const {
        return insn.Bits(91, 1) != 0;
    }
    bool ValidCbuf() const {
        if ((insn.Bits(38, 16) % 4) != 0) {
            return false;
        }
        if (!IsBindlessCbuf()) {
            return true;
        }
        const u32 ur = insn.Bits(32, 6);
        return insn.Bits(54, 5) == 0 && (ur == 63 || (ur < 62 && (ur & 1) == 0));
    }
    /// Emits a load of `width` (Maxwell LDG size: 0=U8, 1=S8, 2=U16, 3=S16, 4=B32, 5=B64) from
    /// bindless constant buffer cx[URn][index_reg + byte_offset] into `dst`.
    /// Bits [44:0] of URn:UR(n+1) hold (gpu_va >> 4) and bits [63:45] hold (size >> 4).
    /// Uses ExtendedScratch8:ExtendedScratch9 (R248:R249), safely inside the uniform reserve.
    bool EmitBindlessCbufLoad(u32 dst, u32 ur, u32 byte_offset, u32 width, u32 index_reg = 255) {
        if (byte_offset >= 0x10000 || width > 5) {
            DeferRefusal("native constant buffer address");
            return false;
        }
        if (dst == 255) {
            return true;
        }
        if (ur == 63) {
            Emit(MaxwellOp::MovRegister | predicate | dst | (u64{255} << 20) | (u64{15} << 39));
            if (width == 5) {
                Emit(MaxwellOp::MovRegister | predicate | (dst + 1) | (u64{255} << 20) | (u64{15} << 39));
            }
            return true;
        }
        const u32 lo = UniformRegister(ur);
        const u32 hi = UniformRegister(ur + 1);
        if (lo == ~0U || hi == ~0U) {
            DeferRefusal("native uniform source register");
            return false;
        }
        Emit(MaxwellOp::Lop32Immediate | predicate | ExtendedScratch9 | (u64{hi} << 8) | (u64{0x1fff} << 20));
        Emit(MaxwellOp::ShlImmediate | predicate | ExtendedScratch9 | (u64{ExtendedScratch9} << 8) | (u64{4} << 20));
        Emit(MaxwellOp::ShrImmediate | predicate | ExtendedScratch8 | (u64{lo} << 8) | (u64{28} << 20));
        Emit(MaxwellOp::LopRegister | predicate | ExtendedScratch9 | (u64{ExtendedScratch9} << 8) |
             (u64{ExtendedScratch8} << 20) | (u64{1} << 41) | (u64{7} << 48));
        Emit(MaxwellOp::ShlImmediate | predicate | ExtendedScratch8 | (u64{lo} << 8) | (u64{4} << 20));
        if (index_reg != 255) {
            Emit(MaxwellOp::IAddRegister | predicate | ExtendedScratch8 | (u64{ExtendedScratch8} << 8) |
                 (u64{index_reg} << 20) | (u64{1} << 47));
            Emit(MaxwellOp::IAddRegister | predicate | ExtendedScratch9 | (u64{ExtendedScratch9} << 8) |
                 (u64{255} << 20) | (u64{1} << 43));
        }
        Emit(MaxwellOp::Ldg | predicate | dst | (u64{ExtendedScratch8} << 8) |
             (u64{byte_offset} << 20) | (u64{1} << 45) | (u64{width} << 48));
        return true;
    }
    /// Emits a 32-bit load from c[bank][offset + word_delta*4] or bindless cx[URn][offset + word_delta*4]
    /// into `dst`.
    bool EmitCbufLoad(u32 dst, u32 word_delta = 0) {
        if (!ValidCbuf()) {
            DeferRefusal("native constant buffer address");
            return false;
        }
        if (!IsBindlessCbuf()) {
            Emit(MaxwellOp::MovCbuf | predicate | dst | (u64{15} << 39) | (Cbuf() + (u64{word_delta} << 20)));
            return true;
        }
        return EmitBindlessCbufLoad(dst, insn.Bits(32, 6), insn.Bits(38, 16) + word_delta * 4, 4);
    }
    void Emit(u64 word) { program.result.instructions.push_back(word); }
    void SavePredicate() {
        Emit(MaxwellOp::P2RImmediatePt | SavedGuardPredicate | (u64{255} << 8) | (u64{0x40} << 20));
    }
    void RestorePredicate() {
        Emit(MaxwellOp::R2PImmediatePt | (u64{SavedGuardPredicate} << 8) | (u64{0x40} << 20));
    }
    void MovImm(u32 reg, u32 value) {
        Emit(MaxwellOp::Mov32Immediate | predicate | reg | (u64{15} << 12) | (u64{value} << 20));
    }
    // SHF.R.U64 with the low word of the funnel as the result: (high:low) >> shift, for any shift amount, in seven
    // Maxwell instructions: (low >> shift) | (high << (32 - shift)) | (high >> (shift - 32)), where a Maxwell SHR
    // or SHL by 32 or more (unsigned, so a negative amount too) gives 0. Ported from Frizti/Fritchii
    // fritchii-v5.8.4 4f5c531 (right_shift_u64_low; S15.58 item 2). It writes ScratchA and ScratchB before its
    // last read of `low`, `high` and `shift`, so none of them may be a scratch register (the reserve keeps native
    // operands out; the uniform form passes its immediate in ScratchC); `target` is written last and may be any.
    void RightShiftU64Low(u32 target, u32 low, u32 high, u32 shift) {
        MovImm(ScratchA, 32);
        Emit(MaxwellOp::IAddRegister | predicate | ScratchB | (u64{ScratchA} << 8) | (u64{shift} << 20) |
             (u64{1} << 48)); // 32 - shift
        Emit(MaxwellOp::ShrRegister | predicate | ScratchA | (u64{low} << 8) | (u64{shift} << 20));
        Emit(MaxwellOp::ShlRegister | predicate | ScratchB | (u64{high} << 8) | (u64{ScratchB} << 20));
        Emit(MaxwellOp::LopRegister | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) |
             (u64{1} << 41) | (u64{7} << 48)); // OR
        Emit(MaxwellOp::IAdd32Immediate | predicate | ScratchB | (u64{shift} << 8) |
             (u64{0xffffffe0U} << 20)); // shift - 32
        Emit(MaxwellOp::ShrRegister | predicate | ScratchB | (u64{high} << 8) | (u64{ScratchB} << 20));
        Emit(MaxwellOp::LopRegister | predicate | target | (u64{ScratchA} << 8) | (u64{ScratchB} << 20) |
             (u64{1} << 41) | (u64{7} << 48)); // OR
    }
    void TransposeMatrix(u32 target, u32 source) {
        // Each lane owns two adjacent b16 elements of an 8x8 row-major matrix.
        Emit(MaxwellOp::S2R | predicate | ExtendedScratch4);
        Emit(MaxwellOp::Lop32Immediate | predicate | ExtendedScratch5 | (u64{ExtendedScratch4} << 8) | (u64{3} << 20));
        Emit(MaxwellOp::ShlImmediate | predicate | ExtendedScratch5 | (u64{ExtendedScratch5} << 8) | (u64{3} << 20));
        Emit(MaxwellOp::ShrImmediate | predicate | ExtendedScratch6 | (u64{ExtendedScratch4} << 8) | (u64{3} << 20));
        Emit(MaxwellOp::IAddRegister | predicate | ExtendedScratch5 | (u64{ExtendedScratch5} << 8) | (u64{ExtendedScratch6} << 20));
        Emit(MaxwellOp::Lop32Immediate | predicate | ExtendedScratch6 | (u64{ExtendedScratch4} << 8) | (u64{4} << 20));
        Emit(MaxwellOp::ShlImmediate | predicate | ExtendedScratch6 | (u64{ExtendedScratch6} << 8) | (u64{2} << 20));
        for (u32 half = 0; half < 2; ++half) {
            Emit(MaxwellOp::Shfl | predicate | (ScratchA + half) | (u64{source} << 8) |
                 (u64{ExtendedScratch5} << 20) | (u64{1} << 29) | (u64{0x1f} << 34) | (u64{7} << 48));
            Emit(MaxwellOp::ShrRegister | predicate | (ScratchA + half) |
                 (u64{ScratchA + half} << 8) | (u64{ExtendedScratch6} << 20));
            Emit(MaxwellOp::Lop32Immediate | predicate | (ScratchA + half) |
                 (u64{ScratchA + half} << 8) | (u64{0xffff} << 20));
            if (!half) {
                MovImm(ExtendedScratch7, 4);
                Emit(MaxwellOp::IAddRegister | predicate | ExtendedScratch5 | (u64{ExtendedScratch5} << 8) | (u64{ExtendedScratch7} << 20));
            }
        }
        Emit(MaxwellOp::ShlImmediate | predicate | ScratchB | (u64{ScratchB} << 8) | (u64{16} << 20));
        Emit(MaxwellOp::LopRegister | predicate | target | (u64{ScratchA} << 8) |
             (u64{ScratchB} << 20) | (u64{1} << 41) | (u64{7} << 48));
    }
    u32 Materialize(u32 kind, u32 reg, u32 scratch, bool absolute, bool negate) {
        if (kind == 3) {
            reg = UniformRegister(reg);
            if (reg == ~0U) { operand_error = "native uniform source register"; return 255; }
        } else if (kind == 1) {
            MovImm(scratch, insn.words[1]);
            reg = scratch;
        } else if (kind == 2) {
            if (!EmitCbufLoad(scratch)) { return 255; }
            reg = scratch;
        }
        if (absolute || negate) {
            if (reg != scratch) Emit(MaxwellOp::MovRegister | predicate | scratch | (u64{reg} << 20) | (u64{15} << 39));
            if (absolute) Emit(MaxwellOp::Lop32Immediate | predicate | scratch | (u64{scratch} << 8) | (u64{0x7fffffff} << 20));
            if (negate) Emit(MaxwellOp::Lop32Immediate | predicate | scratch | (u64{scratch} << 8) | (u64{0x80000000} << 20) | (u64{2} << 53));
            reg = scratch;
        }
        return reg;
    }
    u32 Operand(u32 which, bool floating = true) {
        const u32 form = insn.Bits(9, 3);
        u32 reg{}, kind{}, abs{}, neg{};
        if (which == 0) {
            reg = Reg(24); abs = insn.Bits(73, 1); neg = insn.Bits(72, 1);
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
                reg = Reg(upper ? 64 : 32);
                abs = insn.Bits(upper ? 74 : 62, 1); neg = insn.Bits(upper ? 75 : 63, 1);
            }
        }
        return Materialize(kind, reg, ScratchA + which, floating && abs, floating && neg);
    }
    HalfSource HalfSourceOf(u32 which) {
        if (which == 0) return {Reg(24), insn.Bits(74, 2),
                                insn.Bits(73, 1) != 0, insn.Bits(72, 1) != 0};
        const u32 form = insn.Bits(9, 3);
        const bool wide = which == 1 ? (form == 4 || form == 5) : (form == 2 || form == 3);
        if (wide) {
            const bool immediate = form == 2 || form == 4;
            const u32 reg = Materialize(immediate ? 1 : 2, 255, ScratchA + which, false, false);
            return {reg, immediate ? 0U : insn.Bits(60, 2),
                    !immediate && insn.Bits(62, 1), !immediate && insn.Bits(63, 1)};
        }
        const bool upper = which == 2 || form == 2 || form == 3;
        return {Reg(upper ? 64 : 32), insn.Bits(upper ? 81 : 60, 2),
                insn.Bits(upper ? 83 : 62, 1) != 0, insn.Bits(upper ? 84 : 63, 1) != 0};
    }
    void ExtractHalf(HalfSource source, u32 lane, u32 target) {
        const bool high = source.swizzle == 3 || (source.swizzle == 0 && lane == 1);
        Emit(MaxwellOp::F2FRegister | predicate | target | (u64{2} << 8) |
             (u64{source.swizzle == 1 ? 2U : 1U} << 10) | (u64{source.reg} << 20) |
             (u64{high} << 41) | (u64{source.negate} << 45) | (u64{source.absolute} << 49));
    }
    void Xmad(u32 target, u32 a, u32 b, u32 c, bool a_high,
              bool b_high, u32 mode, bool immediate) {
        Emit((immediate ? MaxwellOp::XmadImmediate : MaxwellOp::XmadRegister) |
             predicate | target | (u64{a} << 8) |
             (u64{immediate ? ((b >> (b_high ? 16 : 0)) & 0xffff) : b} << 20) |
             (u64{!immediate && b_high} << 35) | (u64{c} << 39) |
             (u64{mode} << 50) | (u64{a_high} << 53));
    }
    void MultiplyLow(u32 a, u32 b, u32 c, bool immediate, u32 target = ~0U) {
        Xmad(ScratchA, a, b, c, false, false, 0, immediate);
        Xmad(ScratchB, a, b, 255, true, false, 0, immediate);
        Xmad(ScratchB, a, b, ScratchB, false, true, 0, immediate);
        Emit(MaxwellOp::IScaddRegister | predicate | (target == ~0U ? dest : u64{target}) | (u64{ScratchB} << 8) |
             (u64{ScratchA} << 20) | (u64{16} << 39));
    }
    void MultiplyHigh(u32 a, u32 b, bool immediate, u32 target) {
        Xmad(ScratchA, a, b, 255, false, false, 0, immediate);
        Xmad(ScratchB, a, b, ScratchA, true, false, 2, immediate);
        Xmad(ScratchA, a, b, ScratchB, false, true, 1, immediate);
        Xmad(ScratchC, a, b, ScratchB, true, true, 2, immediate);
        Emit(MaxwellOp::ShrImmediate | predicate | ScratchA | (u64{ScratchA} << 8) | (u64{16} << 20));
        Emit(MaxwellOp::IAddRegister | predicate | target | (u64{ScratchA} << 8) | (u64{ScratchC} << 20));
    }
};

/// A form of the lowering: one function per form, in lowering/<family>.h, found through lowering/dispatch.h.
using Handler = Outcome (*)(Context&);
/// The bits of a native instruction an opcode without a row in ampere_isa_table.h explains, and the name its unknown-bit
/// refusal uses (native-shader-gaps.md S16.12). The opcode, guard and scheduling bits (0-15, 105-127) must be in it.
struct OwnKnownBits {
    std::array<u32, 4> mask{};
    const char* name = nullptr;
};

/// Bits [offset, offset + count) of a native instruction, for the form declarations below.
struct BitRange {
    u32 offset;
    u32 count;
};

/// The four instruction words with `ranges` set.
constexpr std::array<u32, 4> BitMask(std::initializer_list<BitRange> ranges) {
    std::array<u32, 4> mask{};
    for (const BitRange& range : ranges)
        for (u32 bit = range.offset; bit < range.offset + range.count; ++bit) mask[bit / 32] |= 1U << (bit % 32);
    return mask;
}

/// `bits` with `ranges` cleared.
constexpr std::array<u32, 4> Without(std::array<u32, 4> bits, std::initializer_list<BitRange> ranges) {
    const std::array<u32, 4> cleared = BitMask(ranges);
    for (size_t word = 0; word < 4; ++word) bits[word] &= ~cleared[word];
    return bits;
}

/// The bits of `opcode`'s ISA row (ampere_isa_table.h) outside `ranges`: a form's decoded bits written as what the row
/// names minus what the form does not read (no bits for an opcode without a row).
constexpr std::array<u32, 4> RowBitsWithout(u32 opcode, std::initializer_list<BitRange> ranges) {
    const IsaRow* row = ISA_TABLE.rows[opcode & 0xfff];
    return row ? Without(row->known, ranges) : std::array<u32, 4>{};
}

/// `a` with the bits of `b` added.
constexpr std::array<u32, 4> With(std::array<u32, 4> a, const std::array<u32, 4>& b) {
    for (size_t word = 0; word < 4; ++word) a[word] |= b[word];
    return a;
}

/// A field a form requires to hold one value (count 0: unused).
struct CanonicalField {
    u32 offset = 0;
    u32 count = 0;
    u32 value = 0;
};

/// A declared form (native-shader-gaps.md S16.12, S16.13): the instructions of one opcode with
/// (word & match_mask) == match_value, the bits the form function reads (`decoded`), the bits set in real programs
/// whose value cannot change the result (`dont_care`, the reason at the declaration) and the fields that must hold
/// one value (`canonical`, the value the direct frontend requires too). Every other set bit is refused by
/// LowerToMaxwellPass ("not modelled"), as is a canonical field with another value; the opcode, guard and scheduling
/// bits are always allowed. The first matching form of an entry applies; an instruction that matches none is refused.
struct FormBits {
    const char* name;
    std::array<u32, 4> match_mask{};
    std::array<u32, 4> match_value{};
    std::array<u32, 4> decoded{};
    std::array<u32, 4> dont_care{};
    std::array<CanonicalField, 2> canonical{};
};

/// Constant-buffer source forms: bit 91 clear reads c[bank][offset] (32-37 unused); bit 91 set reads
/// cx[URn][offset] through uniform descriptor pair URn:UR(n+1) (54-58 unused).
constexpr std::array<FormBits, 2> ConstantSourceForms(const char* name, std::array<u32, 4> base_decoded,
                                                      std::array<u32, 4> dont_care = {}) {
    const auto bindless = BitMask({{91, 1}});
    return {{
        {name, bindless, {}, Without(base_decoded, {{32, 6}}), dont_care},
        {name, bindless, bindless, Without(base_decoded, {{54, 5}}), dont_care},
    }};
}

/// A family lists its forms as {opcode after the uniform remapping, function}; lowering/dispatch.h joins the lists.
/// LowerToMaxwellPass refuses a native instruction with a bit set outside what its raw opcode explains: the ISA row of
/// the opcode plus `extra_known` (bits a form decodes that the row does not know, each with its evidence at the
/// entry), or `own` for an opcode without a row (never left empty: the table refuses to build); then, when the entry
/// declares `forms`, a bit or field its matching form does not model.
struct HandlerEntry {
    u32 opcode;
    Handler handler;
    std::array<u32, 4> extra_known{};
    OwnKnownBits own{};
    /// The declared forms of the raw opcode (empty: only the known-bit check applies).
    std::span<const FormBits> forms{};
    /// The register operands of the raw opcode's forms (lowering/operands.h): what the shadow decision, the register
    /// shadowing and Context::Reg read. Not declared: only the presumed fields of the shadow decision apply.
    Registers registers{};
};


} // namespace Lowering
} // namespace Shader::Ampere

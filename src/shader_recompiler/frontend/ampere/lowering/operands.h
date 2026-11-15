// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The register operands of the native lowering's forms, declared once (native-shader-gaps.md S16.20.2 guard 1, S16.28).
// Each form says which 8-bit fields of its native instruction name a register (the bit of the field, how many
// consecutive registers, read or written, and whether it is a vector register or a uniform one the driver has already
// mapped into the reserve), and whether the register shadowing of register_pressure.h may run it on borrowed low
// registers. From that one declaration come: the shadow decision of LowerToMaxwellPass (RequiresShadow below), the
// rewrite of PrepareRegisterPressure, the checked accessor of the forms (Context::Reg, lowering/context.h) and the
// native operands of the test-only collision checker. The declarations sit beside each form, in its HandlerEntry
// (lowering/context.h); lowering/dispatch.h joins them by raw opcode. Header only, no state.
#pragma once

#include <span>
#include "common/common_types.h"
#include "shader_recompiler/frontend/ampere/instruction.h"

namespace Shader::Ampere::Lowering {

enum class RegisterAccess : u8 { Read, Write };

/// Vector: a native general purpose register, which must stay outside the lowering's reserve (or be shadowed).
/// MappedUniform: a uniform register the driver's uniform remapping has already turned into its reserved mirror
/// (UniformBankBase and below); it lies inside the reserve by construction.
enum class RegisterBank : u8 { Vector, MappedUniform };

/// The number of consecutive registers of an operand when it depends on the instruction; 0 when the field names no
/// register in this instruction (another form of the same opcode).
using RegisterCountOf = u32 (*)(const Instruction&);

/// One register operand: the 8-bit field at `bit`, `count` registers from it (or count_of's), read or written.
struct RegisterOperand {
    u32 bit = 0;
    RegisterAccess access = RegisterAccess::Read;
    u32 count = 1;
    RegisterCountOf count_of = nullptr;
    RegisterBank bank = RegisterBank::Vector;

    u32 Count(const Instruction& insn) const {
        return count_of ? count_of(insn) : count;
    }
};

constexpr RegisterOperand Src(u32 bit, u32 count = 1) {
    return {bit, RegisterAccess::Read, count};
}
constexpr RegisterOperand Src(u32 bit, RegisterCountOf count_of) {
    return {bit, RegisterAccess::Read, 0, count_of};
}
constexpr RegisterOperand Dst(u32 bit, u32 count = 1) {
    return {bit, RegisterAccess::Write, count};
}
constexpr RegisterOperand Dst(u32 bit, RegisterCountOf count_of) {
    return {bit, RegisterAccess::Write, 0, count_of};
}

/// The registers of a memory access by its width field (bits 73-75): 4 for 128 bits, 2 for 64, else 1.
inline u32 MemoryWidthCount(const Instruction& insn) {
    const u32 width = insn.Bits(73, 3);
    return width == 6 ? 4 : width == 5 ? 2 : 1;
}
/// A 64-bit address pair (bit 72 set) or a single register.
inline u32 AddressPairCount(const Instruction& insn) {
    return insn.Bits(72, 1) ? 2 : 1;
}

/// A uniform register field the driver's uniform remapping has already mapped into the reserve (lowering/dispatch.h,
/// RemappedOpcodes): read or written as the mirror register it now names.
constexpr RegisterOperand MappedSrc(u32 bit) {
    return {bit, RegisterAccess::Read, 1, nullptr, RegisterBank::MappedUniform};
}
constexpr RegisterOperand MappedDst(u32 bit) {
    return {bit, RegisterAccess::Write, 1, nullptr, RegisterBank::MappedUniform};
}

/// What the register shadowing (PrepareRegisterPressure) may do with an instruction that names a register of the
/// reserve in a declared or presumed field: Borrow runs it on aligned low quartets with the copies around it; Refuse
/// refuses it ("native register shadowing mode"), for the forms not proven on borrowed registers.
enum class Shadow : u8 { Refuse, Borrow };

/// The register operands of a raw opcode. `declared` false: the opcode's forms have not declared their registers, and
/// Context::Reg refuses every field.
struct Registers {
    std::span<const RegisterOperand> operands{};
    Shadow shadow = Shadow::Refuse;
    bool declared = false;
    /// false: fields 16, 24, 32 and 64 are not presumed to be registers (S19: PLOP3, whose 16-23 is the second
    /// destination's table and 64-71 part of the first table and the third predicate; a high table such as 0xfe read
    /// as a reserved register refused the program).
    bool presumed = true;

    /// The operand at `bit`, or null.
    constexpr const RegisterOperand* Find(u32 bit) const {
        for (const RegisterOperand& operand : operands)
            if (operand.bit == bit) return &operand;
        return nullptr;
    }
};

constexpr Registers Declare(std::span<const RegisterOperand> operands, Shadow shadow = Shadow::Refuse) {
    return {operands, shadow, true};
}
/// A form that names no register (or only uniform registers it maps itself through Context::UniformRegister).
inline constexpr Registers NoRegisters{{}, Shadow::Refuse, true};
/// A form whose encoding has no general register at all, not even in the presumed fields (PLOP3, 0x81c).
inline constexpr Registers NoRegisterFields{{}, Shadow::Refuse, true, false};

/// The fields the shadow decision presumes to be registers whatever the declaration says: 16, 24 and 64 of every
/// instruction, and 32 in the register form (bits 9-11 == 1). A reserved register there needs the shadow, or is
/// refused when the form cannot borrow; this keeps a field a form forgot to declare from passing as "not a register".
inline bool PresumedRegisterField(const Instruction& insn, u32 bit) {
    return bit == 16 || bit == 24 || bit == 64 || (bit == 32 && insn.Bits(9, 3) == 1);
}

constexpr bool InReserve(u32 reg, u32 reserved) {
    return reg >= reserved && reg < 255;
}

/// Whether native instruction `insn` names a register of the reserve (at or above `reserved`, RZ excepted) in a
/// presumed field (its first register) or anywhere in the span of a declared vector operand: an operand of several
/// registers that starts below the reserve and runs into it needs the shadow too (S16.9 M18; with the reserve on a
/// quartet boundary, the shadowing then refuses it, as it refuses every operand that straddles a quartet).
inline bool RequiresShadow(const Instruction& insn, const Registers& registers, u32 reserved) {
    for (const u32 bit : {16U, 24U, 32U, 64U})
        if (registers.presumed && PresumedRegisterField(insn, bit) && InReserve(insn.Bits(bit, 8), reserved)) return true;
    for (const RegisterOperand& operand : registers.operands) {
        if (operand.bank != RegisterBank::Vector) continue;
        const u32 reg = insn.Bits(operand.bit, 8), count = operand.Count(insn);
        if (reg == 255) continue;
        for (u32 component = 0; component < count; ++component)
            if (InReserve(reg + component, reserved)) return true;
    }
    return false;
}

} // namespace Shader::Ampere::Lowering

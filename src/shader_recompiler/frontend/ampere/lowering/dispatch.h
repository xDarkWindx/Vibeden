// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The dispatch table of the native lowering (native-shader-gaps.md S16.2, S16.8.1): for each 12-bit opcode, after the
// uniform remapping of LowerToMaxwellPass, the function of the family that lowers it, or null for an opcode no family
// lowers (LowerToMaxwellPass refuses it as unsupported). The table holds no state: every pass and every
// uniform floor retry reads the same one. An opcode listed by two families fails the build.
// It also holds, per raw opcode, the bits a native instruction may have set (KnownBitsOf): the ISA row of
// ampere_isa_table.h with the entry's extra_known bits, or the entry's own mask for an opcode without a row;
// LowerToMaxwellPass refuses any other set bit (native-shader-gaps.md S16.12, S16.13).
#pragma once

#include <array>
#include <bit>
#include <span>
#include <string>
#include <string_view>
#include "common/common_types.h"
#include "shader_recompiler/frontend/ampere/isa.h"
#include "shader_recompiler/frontend/ampere/lowering/context.h"
#include "shader_recompiler/frontend/ampere/lowering/shift.h"
#include "shader_recompiler/frontend/ampere/lowering/uniform.h"
#include "shader_recompiler/frontend/ampere/lowering/control_scope.h"
#include "shader_recompiler/frontend/ampere/lowering/control_branch.h"
#include "shader_recompiler/frontend/ampere/lowering/texture_fetch.h"
#include "shader_recompiler/frontend/ampere/lowering/texture_sample.h"
#include "shader_recompiler/frontend/ampere/lowering/matrix.h"
#include "shader_recompiler/frontend/ampere/lowering/warp.h"
#include "shader_recompiler/frontend/ampere/lowering/attribute.h"
#include "shader_recompiler/frontend/ampere/lowering/memory.h"
#include "shader_recompiler/frontend/ampere/lowering/float.h"
#include "shader_recompiler/frontend/ampere/lowering/half.h"
#include "shader_recompiler/frontend/ampere/lowering/predicate.h"
#include "shader_recompiler/frontend/ampere/lowering/bits.h"
#include "shader_recompiler/frontend/ampere/lowering/multiply.h"
#include "shader_recompiler/frontend/ampere/lowering/integer.h"

namespace Shader::Ampere::Lowering {

inline constexpr size_t OpcodeCount = 0x1000;

namespace Detail {
constexpr bool AddHandlers(std::array<Handler, OpcodeCount>& table, std::span<const HandlerEntry> entries) {
    for (const HandlerEntry& entry : entries) {
        if (entry.opcode >= OpcodeCount || table[entry.opcode] != nullptr || entry.handler == nullptr) return false;
        table[entry.opcode] = entry.handler;
    }
    return true;
}

/// The bits a raw opcode explains and the name its refusal uses; name null for an opcode without a row or entry.
struct KnownBits {
    std::array<u32, 4> mask{};
    const char* name = nullptr;
};

struct HandlerTable {
    std::array<Handler, OpcodeCount> handlers{};
    std::array<KnownBits, OpcodeCount> known{};
    std::array<std::span<const FormBits>, OpcodeCount> forms{};
    std::array<Registers, OpcodeCount> registers{};
    bool valid = true;
};

/// Opcode (0-11), guard (12-15) and scheduling (105-127) bits: every row and every own mask holds them.
inline constexpr std::array<u32, 4> BaseBits{0x0000ffffU, 0, 0, 0xfffffe00U};

constexpr bool Covers(const std::array<u32, 4>& mask, const std::array<u32, 4>& bits) {
    for (size_t word = 0; word < 4; ++word)
        if ((mask[word] & bits[word]) != bits[word]) return false;
    return true;
}

constexpr bool AddKnownBits(std::array<KnownBits, OpcodeCount>& known, std::span<const HandlerEntry> entries) {
    for (const HandlerEntry& entry : entries) {
        const IsaRow* row = ISA_TABLE.rows[entry.opcode];
        KnownBits& bits = known[entry.opcode];
        if (row) {
            // A row and an own mask would be two answers; extra bits must be ones the row does not already know.
            if (entry.own.name) return false;
            for (size_t word = 0; word < 4; ++word) {
                if (entry.extra_known[word] & row->known[word]) return false;
                bits.mask[word] = row->known[word] | entry.extra_known[word];
            }
            bits.name = row->name;
        } else {
            if (!entry.own.name || !Covers(entry.own.mask, BaseBits)) return false;
            for (size_t word = 0; word < 4; ++word)
                if (entry.extra_known[word]) return false;
            bits.mask = entry.own.mask;
            bits.name = entry.own.name;
        }
        if (!Covers(bits.mask, BaseBits)) return false;
    }
    return true;
}

constexpr bool Within(const std::array<u32, 4>& bits, const std::array<u32, 4>& mask) {
    for (size_t word = 0; word < 4; ++word)
        if (bits[word] & ~mask[word]) return false;
    return true;
}

constexpr bool Disjoint(const std::array<u32, 4>& a, const std::array<u32, 4>& b) {
    for (size_t word = 0; word < 4; ++word)
        if (a[word] & b[word]) return false;
    return true;
}

/// A form's declared bits stay inside what the opcode explains, the match bits are decoded ones, and decoded,
/// don't-care and canonical bits do not overlap (a bit has one role).
constexpr bool ValidForm(const FormBits& form, const std::array<u32, 4>& known) {
    std::array<u32, 4> canonical{};
    for (const CanonicalField& field : form.canonical) {
        if (field.count == 0) continue;
        if (field.count > 32 || field.offset + field.count > 128 ||
            (field.count < 32 && (field.value >> field.count) != 0))
            return false;
        const std::array<u32, 4> mask = BitMask({{field.offset, field.count}});
        if (!Disjoint(mask, canonical)) return false;
        for (size_t word = 0; word < 4; ++word) canonical[word] |= mask[word];
    }
    bool any_decoded = false;
    for (size_t word = 0; word < 4; ++word) {
        any_decoded = any_decoded || form.decoded[word] != 0;
        if ((form.match_value[word] & ~form.match_mask[word]) != 0) return false;
    }
    return form.name && any_decoded && Within(form.decoded, known) && Within(form.dont_care, known) &&
           Within(canonical, known) && Within(form.match_mask, form.decoded) &&
           Disjoint(form.decoded, form.dont_care) && Disjoint(form.decoded, canonical) &&
           Disjoint(form.dont_care, canonical);
}

constexpr bool AddForms(HandlerTable& table, std::span<const HandlerEntry> entries) {
    for (const HandlerEntry& entry : entries) {
        if (entry.forms.empty()) continue;
        if (!table.forms[entry.opcode].empty()) return false;
        for (const FormBits& form : entry.forms)
            if (!ValidForm(form, table.known[entry.opcode].mask)) return false;
        table.forms[entry.opcode] = entry.forms;
    }
    return true;
}

/// A declaration's operands are whole 8-bit fields above the guard, at most one per field, and only a declared form
/// may borrow registers.
constexpr bool ValidRegisters(const Registers& registers) {
    if (!registers.declared) return registers.operands.empty() && registers.shadow == Shadow::Refuse;
    for (size_t i = 0; i < registers.operands.size(); ++i) {
        const RegisterOperand& operand = registers.operands[i];
        if (operand.bit < 16 || operand.bit + 8 > 105 || (operand.count_of == nullptr && operand.count == 0) ||
            operand.count > 4)
            return false;
        for (size_t j = 0; j < i; ++j)
            if (registers.operands[j].bit == operand.bit) return false;
    }
    return true;
}

/// Every form declares its registers (NoRegisters when it names none): a form that does not cannot build, so Context::Reg
/// never meets an opcode without a declaration.
constexpr bool AddRegisters(HandlerTable& table, std::span<const HandlerEntry> entries) {
    for (const HandlerEntry& entry : entries) {
        if (!entry.registers.declared || !ValidRegisters(entry.registers)) return false;
        table.registers[entry.opcode] = entry.registers;
    }
    return true;
}

/// The raw opcodes the uniform remapping of LowerToMaxwellPass turns into a family's opcode: they are checked against
/// their own row (all have one; the table refuses to build otherwise).
inline constexpr std::array<u32, 10> RemappedOpcodes{0x290, 0x291, 0x292, 0x2a4, 0x4a4, 0x8a4, 0x890, 0x891, 0x892, 0x8a5};

/// Their register fields, as LowerToMaxwellPass remaps them before the family runs: URd at 16, URa at 24, URc at 64,
/// and URb at 32 for ULEA, UIMAD, UIADD3 and ULOP3 with a register B (0x291, 0x2a4, 0x290, 0x292); each now names the
/// reserved mirror of its uniform register.
inline constexpr RegisterOperand RemappedThreeRegisters[]{MappedDst(16), MappedSrc(24), MappedSrc(64)};
inline constexpr RegisterOperand RemappedFourRegisters[]{MappedDst(16), MappedSrc(24), MappedSrc(32), MappedSrc(64)};

constexpr bool AddRemappedKnownBits(HandlerTable& table) {
    for (const u32 opcode : RemappedOpcodes) {
        const IsaRow* row = ISA_TABLE.rows[opcode];
        if (!row || table.known[opcode].name || !Covers(row->known, BaseBits) || table.registers[opcode].declared)
            return false;
        table.known[opcode] = KnownBits{row->known, row->name};
        const bool four = opcode == 0x291 || opcode == 0x2a4 || opcode == 0x290 || opcode == 0x292;
        table.registers[opcode] = Declare(four ? std::span<const RegisterOperand>{RemappedFourRegisters}
                                               : std::span<const RegisterOperand>{RemappedThreeRegisters});
    }
    return true;
}

constexpr HandlerTable MakeHandlerTable() {
    HandlerTable table;
    table.valid = table.valid && AddHandlers(table.handlers, ShiftHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, UniformHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, IntegerHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, MultiplyHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, BitHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, PredicateHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, HalfHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, FloatHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, MemoryHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, AttributeHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, WarpHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, MatrixHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, TextureSampleHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, TextureFetchHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, ControlBranchHandlers);
    table.valid = table.valid && AddHandlers(table.handlers, ControlScopeHandlers);
    for (const auto entries : {std::span<const HandlerEntry>{ShiftHandlers}, std::span<const HandlerEntry>{UniformHandlers},
                               std::span<const HandlerEntry>{IntegerHandlers}, std::span<const HandlerEntry>{MultiplyHandlers},
                               std::span<const HandlerEntry>{BitHandlers}, std::span<const HandlerEntry>{PredicateHandlers},
                               std::span<const HandlerEntry>{HalfHandlers}, std::span<const HandlerEntry>{FloatHandlers},
                               std::span<const HandlerEntry>{MemoryHandlers}, std::span<const HandlerEntry>{AttributeHandlers},
                               std::span<const HandlerEntry>{WarpHandlers}, std::span<const HandlerEntry>{MatrixHandlers},
                               std::span<const HandlerEntry>{TextureSampleHandlers},
                               std::span<const HandlerEntry>{TextureFetchHandlers},
                               std::span<const HandlerEntry>{ControlBranchHandlers},
                               std::span<const HandlerEntry>{ControlScopeHandlers}})
        table.valid = table.valid && AddKnownBits(table.known, entries) && AddForms(table, entries) &&
                      AddRegisters(table, entries);
    table.valid = table.valid && AddRemappedKnownBits(table);
    return table;
}

inline constexpr HandlerTable Table = MakeHandlerTable();
static_assert(Table.valid, "an opcode is listed twice, out of range or without a function, or its known bits, "
                            "declared forms or register operands are missing or inconsistent");
} // namespace Detail

/// The family function for `opcode` (remapped, below 0x1000), or null when no family lowers it.
inline constexpr const std::array<Handler, OpcodeCount>& Handlers = Detail::Table.handlers;

/// Whether raw `opcode` is one LowerToMaxwellPass remaps to a family's opcode (the uniform remapping); the same list
/// gives those opcodes their known bits.
constexpr bool IsRemappedOpcode(u32 opcode) {
    for (const u32 remapped : Detail::RemappedOpcodes)
        if (remapped == opcode) return true;
    return false;
}

/// The register operands of raw `opcode` (below 0x1000), as its form declares them (lowering/operands.h).
inline constexpr const Registers& RegistersOf(u32 opcode) {
    return Detail::Table.registers[opcode];
}

/// What raw `opcode` (below 0x1000) explains: its ISA row with the form's extra bits, or the form's own mask; name null
/// for an opcode the lowering neither lowers nor remaps.
inline constexpr const Detail::KnownBits& KnownBitsOf(u32 opcode) {
    return Detail::Table.known[opcode];
}

/// The first bit of `raw` (the native instruction as captured, before any rewriting) that its opcode does not explain,
/// or -1. An opcode the lowering does not take has nothing to explain: the dispatch refuses it.
inline int FirstUnexplainedBit(const Instruction& raw) {
    const Detail::KnownBits& known = KnownBitsOf(raw.Bits(0, 12));
    if (!known.name) return -1;
    for (u32 word = 0; word < 4; ++word) {
        const u32 stray = raw.words[word] & ~known.mask[word];
        if (stray) return static_cast<int>(word * 32 + std::countr_zero(stray));
    }
    return -1;
}

/// The declared-form check of raw instruction `raw` (native-shader-gaps.md S16.12): empty when its opcode declares no
/// forms or its matching form models every set bit and holds every canonical field, else the refusal.
inline std::string_view CheckDeclaredForm(const Instruction& raw) {
    const std::span<const FormBits> forms = Detail::Table.forms[raw.Bits(0, 12)];
    if (forms.empty()) return {};
    for (const FormBits& form : forms) {
        bool matches = true;
        for (size_t word = 0; word < 4; ++word)
            matches = matches && (raw.words[word] & form.match_mask[word]) == form.match_value[word];
        if (!matches) continue;
        for (size_t word = 0; word < 4; ++word) {
            u32 allowed = form.decoded[word] | form.dont_care[word] | Detail::BaseBits[word];
            for (const CanonicalField& field : form.canonical)
                if (field.count) allowed |= BitMask({{field.offset, field.count}})[word];
            if (const u32 stray = raw.words[word] & ~allowed)
                return InternRefusal("native bit " + std::to_string(word * 32 + std::countr_zero(stray)) +
                                     " not modelled by " + form.name);
        }
        for (const CanonicalField& field : form.canonical)
            if (field.count && raw.Bits(field.offset, field.count) != field.value)
                return InternRefusal("native field at " + std::to_string(field.offset) + " not canonical for " +
                                     form.name);
        return {};
    }
    return InternRefusal(std::string("native instruction matches no declared form of ") +
                         Detail::Table.known[raw.Bits(0, 12)].name);
}

/// The form check of raw instruction `raw` whose captured opcode is `original_opcode` (native-shader-gaps.md S16.13,
/// S16.14), in the order LowerToMaxwellPass applies it: an opcode without known bits, the first bit its opcode does
/// not explain, then its declared form. Empty when it passes, else the reason (it names the bit or field and the form).
inline std::string_view FormCheck(const Instruction& raw, u32 original_opcode) {
    const Detail::KnownBits& known_bits = KnownBitsOf(original_opcode);
    if (!known_bits.name) return "native opcode without known bits";
    if (const int bit = FirstUnexplainedBit(raw); bit >= 0)
        return InternRefusal("native bit " + std::to_string(bit) + " not known for " + known_bits.name);
    return CheckDeclaredForm(raw);
}

} // namespace Shader::Ampere::Lowering

namespace Shader::Ampere {
/// The register shadowing of native instruction `input` with its form's declared operands: invalid (refused) when the
/// form does not declare Shadow::Borrow (native-shader-gaps.md S16.20.2).
inline RegisterPressure PrepareRegisterPressure(const Instruction& input, u32 reserved) {
    const Lowering::Registers& registers = Lowering::RegistersOf(input.Bits(0, 12));
    if (registers.shadow != Lowering::Shadow::Borrow) {
        RegisterPressure result{input};
        result.valid = false;
        return result;
    }
    return PrepareRegisterPressure(input, reserved, registers.operands);
}
} // namespace Shader::Ampere

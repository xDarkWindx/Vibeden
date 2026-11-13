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

/// The raw opcodes the uniform remapping of LowerToMaxwellPass turns into a family's opcode: they are checked against
/// their own row (all have one; the table refuses to build otherwise).
inline constexpr std::array<u32, 10> RemappedOpcodes{0x290, 0x291, 0x292, 0x2a4, 0x4a4, 0x8a4, 0x890, 0x891, 0x892, 0x8a5};

constexpr bool AddRemappedKnownBits(std::array<KnownBits, OpcodeCount>& known) {
    for (const u32 opcode : RemappedOpcodes) {
        const IsaRow* row = ISA_TABLE.rows[opcode];
        if (!row || known[opcode].name || !Covers(row->known, BaseBits)) return false;
        known[opcode] = KnownBits{row->known, row->name};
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
        table.valid = table.valid && AddKnownBits(table.known, entries);
    table.valid = table.valid && AddRemappedKnownBits(table.known);
    return table;
}

inline constexpr HandlerTable Table = MakeHandlerTable();
static_assert(Table.valid, "an opcode is listed twice, out of range or without a function");
} // namespace Detail

/// The family function for `opcode` (remapped, below 0x1000), or null when no family lowers it.
inline constexpr const std::array<Handler, OpcodeCount>& Handlers = Detail::Table.handlers;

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

} // namespace Shader::Ampere::Lowering

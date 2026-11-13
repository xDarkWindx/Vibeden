// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The dispatch table of the native lowering (native-shader-gaps.md S16.2, S16.8.1): for each 12-bit opcode, after the
// uniform remapping of LowerToMaxwellPass, the function of the family that lowers it, or null for the forms still in
// the switch. LowerToMaxwellPass consults it before the switch. The table holds no state: every pass and every
// uniform floor retry reads the same one. An opcode listed by two families fails the build.
#pragma once

#include <array>
#include <span>
#include "common/common_types.h"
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

struct HandlerTable {
    std::array<Handler, OpcodeCount> handlers{};
    bool valid = true;
};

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
    return table;
}

inline constexpr HandlerTable Table = MakeHandlerTable();
static_assert(Table.valid, "an opcode is listed twice, out of range or without a function");
} // namespace Detail

/// The family function for `opcode` (remapped, below 0x1000), or null when the form is still in the switch.
inline constexpr const std::array<Handler, OpcodeCount>& Handlers = Detail::Table.handlers;

} // namespace Shader::Ampere::Lowering

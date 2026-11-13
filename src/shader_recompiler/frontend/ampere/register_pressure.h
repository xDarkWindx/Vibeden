// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <span>
#include <vector>
#include "shader_recompiler/frontend/ampere/instruction.h"
#include "shader_recompiler/frontend/ampere/lowering/operands.h"

namespace Shader::Ampere {
struct RegisterPressure {
    Instruction instruction;
    std::vector<u64> prefix, suffix;
    bool valid = true;
};
inline u64 NativeRegisterCopy(u32 destination_bank, u32 destination, u32 source_bank, u32 source) {
    return 0x5c98000000070000ULL | (u64{10} << 44) | destination |
        (u64{destination_bank} << 8) | (u64{source_bank} << 10) | (u64{source} << 20);
}
// Preserve high guest registers in SSA while borrowing aligned low quartets
// for one native instruction. The expanded instruction owns its temporary bank.
// `declared` are the instruction's declared register operands (lowering/operands.h, from its form's HandlerEntry);
// only the vector ones are rewritten. The two-argument overload (lowering/dispatch.h) looks them up and refuses an
// opcode whose form does not declare Shadow::Borrow.
inline RegisterPressure PrepareRegisterPressure(const Instruction& input, u32 reserved,
                                                std::span<const Lowering::RegisterOperand> declared) {
    RegisterPressure result{input};
    struct Operand { u32 bit, count; };
    std::vector<Operand> operands;
    for (const Lowering::RegisterOperand& operand : declared) {
        const u32 count = operand.Count(input);
        if (operand.bank == Lowering::RegisterBank::Vector && count > 0) operands.push_back({operand.bit, count});
    }
    std::array<bool, 256> used{};
    std::array<bool, 64> groups{};
    for (const auto [bit, count] : operands) {
        const u32 reg = input.Bits(bit, 8);
        if (reg == 255) continue;
        if (reg + count > 255) { result.valid = false; return result; }
        // S9-B1: the rewrite below moves each quartet independently and rebases only the first register, so a
        // multi-register operand that straddles a quartet boundary with any component above the reserve would end
        // up on two unrelated quartets while the consumer emits one consecutive range (it clobbered the vertex
        // register of an ALD R207:R208). Refuse it; contiguous allocation across quartets is not implemented.
        if (count > 1 && reg + count > reserved && reg / 4 != (reg + count - 1) / 4) {
            result.valid = false; return result;
        }
        for (u32 component = 0; component < count; ++component) {
            used[reg + component] = true;
            if (reg + component >= reserved) groups[(reg + component) / 4] = true;
        }
    }
    std::array<u32, 64> mapped{};
    for (u32 group = 0; group < groups.size(); ++group) {
        if (!groups[group]) continue;
        u32 borrow = reserved;
        while (borrow >= 4) {
            borrow -= 4;
            if (!used[borrow] && !used[borrow + 1] && !used[borrow + 2] && !used[borrow + 3]) break;
        }
        if (used[borrow] || used[borrow + 1] || used[borrow + 2] || used[borrow + 3]) {
            result.valid = false; return result;
        }
        mapped[group] = borrow;
        for (u32 component = 0; component < 4; ++component) {
            const u32 low = borrow + component, high = group * 4 + component;
            used[low] = true;
            result.prefix.push_back(NativeRegisterCopy(2, low, 0, low));
            result.prefix.push_back(NativeRegisterCopy(0, low, 1, high));
            result.suffix.push_back(NativeRegisterCopy(1, high, 0, low));
            result.suffix.push_back(NativeRegisterCopy(0, low, 2, low));
        }
    }
    for (const auto [bit, count] : operands) {
        const u32 reg = input.Bits(bit, 8);
        if (reg == 255 || !groups[reg / 4]) continue;
        const u32 replacement = mapped[reg / 4] + reg % 4;
        const u32 word = bit / 32, shift = bit % 32;
        result.instruction.words[word] = (result.instruction.words[word] & ~(255U << shift)) | (replacement << shift);
    }
    return result;
}
} // namespace Shader::Ampere

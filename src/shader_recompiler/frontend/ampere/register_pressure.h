// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <vector>
#include "shader_recompiler/frontend/ampere/instruction.h"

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
inline RegisterPressure PrepareRegisterPressure(const Instruction& input, u32 reserved) {
    RegisterPressure result{input};
    struct Operand { u32 bit, count; };
    std::vector<Operand> operands;
    const auto operand = [&](u32 bit, u32 count = 1) { operands.push_back({bit, count}); };
    const u32 opcode = input.Bits(0, 12);
    switch (opcode) {
    case 0x802: case 0xb08: case 0xd08: operand(16); break;
    // S16 (Fritchii fritchii-v5.8.4 4f5c531 lists these with 0x308): MOV with a register source (00c97202 000000c0:
    // R201 = R192) and I2FP.F32.U32 with a register source (00e07245 000000c3: R224 = float(R195)), Rd and Rb.
    case 0x308: case 0x202: case 0x245: operand(16); operand(32); break;
    // ISETP with a register second source (e600720c 000000ff: R230 against RZ): Ra and Rb; the outputs are predicates.
    case 0x20c: operand(24); operand(32); break;
    case 0x433: case 0x633: operand(16); operand(24); break;
    case 0x233: operand(16); operand(24); operand(32); break;
    case 0x812: case 0x824: case 0x831: case 0x424: case 0x624:
        operand(16); operand(24); operand(64); break;
    case 0x230: case 0x231:
        operand(16); operand(24); operand(32); operand(64); break;
    // S6: IADD3 with an immediate (0x810, Ocarina word 98ce7810: R206 = R152 + 0x20) and with a register (0x210), same
    // field layout as 0x812/0x824 and 0x211.
    case 0x819: case 0x810:
        operand(16); operand(24); operand(64); break;
    case 0x211: case 0x210:
        operand(16); operand(24); operand(32); operand(64); break;
    case 0x224: // IMAD, all-register form (d2ac7224: R172 = R210 * R172 + RZ)
        operand(16); operand(24); operand(32); operand(64); break;
    case 0x81a: operand(16); operand(24); break; // SGXT has one scalar source, no third register.
    // S10.2: FSEL with an immediate (0x808, Ocarina 92eb7808: R235 = sel(R146, 1.0)), the high product with an immediate
    // multiplier (0x827, 296cac7500: R1 = hi(R208 * imm)) and LDG with a register address pair (0x381, 114ecc8400: R228
    // loaded through R228:R229). Dest/Ra fields as the other single-source forms; the LDG data width follows bits 73-75.
    case 0x807: case 0x808: case 0x827: operand(16); operand(24); break; // 0x807: SEL with an immediate (ffd27807: R210)
    case 0x919: operand(16); break; // S2R (00c87919: R200 = SR 0); the destination is its only register
    case 0x213: operand(16); operand(32); break; // IABS with a register source (001a7213 000000ce: R26 = |R206|)
    case 0x381: {
        const u32 width = input.Bits(73, 3), count = width == 6 ? 4 : width == 5 ? 2 : 1;
        operand(16, count); operand(24, 2); break;
    }
    case 0xa11:
        operand(16); operand(24); operand(64); break;
    case 0x225: case 0x625: case 0x825:
        operand(16, 2); operand(24);
        if (opcode == 0x225) { operand(32); operand(64, 2); }
        if (opcode == 0x625) operand(64);
        if (opcode == 0x825) operand(64, 2);
        break;
    // S9 family 3 (Fritchii c9ebb5c3 shape): FADD/FMUL/FFMA and ALD naming registers above the reserve (Ocarina graphics:
    // FFMA R246, FMUL R243, FADD R233, ALD R244:R245). Same field layout as the integer forms above.
    case 0x220: case 0x221:
        operand(16); operand(24); operand(32); break;
    case 0xa20: case 0x621: case 0x421:
        operand(16); operand(24); break;
    case 0x223:
        operand(16); operand(24); operand(32); operand(64); break;
    case 0xa23:
        operand(16); operand(24); operand(64); break;
    case 0x321: // ALD: Rd.. (1 to 4 components), Ra (must stay RZ), Rb vertex
        operand(16, input.Bits(74, 2) + 1); operand(24); operand(32); break;
    // S15 A2: AST, the store side of ALD (Ocarina graphics: AST from R232 with 4 and 2 components, from R244 with 4).
    // Rb data (1 to 4 components) at 32, Ra (must stay RZ) at 24, the vertex at 64, as the lowering reads them.
    case 0x322:
        operand(32, input.Bits(74, 2) + 1); operand(24); operand(64); break;
    case 0x83b:
        operand(16, input.Bits(72, 2) == 1 ? 2 : 4); operand(24); break;
    case 0x23c:
        operand(16, 2); operand(24, input.Bits(75, 1) ? 4 : 2);
        operand(32, input.Bits(75, 1) ? 2 : 1); operand(64, 2); break;
    // 0x988: STS through a uniform address, data at 32 like 0x388 (Ra is RZ there; the address is a uniform register).
    case 0x388: case 0x984: case 0x988: {
        const u32 width = input.Bits(73, 3), count = width == 6 ? 4 : width == 5 ? 2 : 1;
        operand(opcode == 0x984 ? 16 : 32, count); operand(24); break;
    }
    case 0x387: case 0x983:
        operand(opcode == 0x387 ? 32 : 16); operand(24); break;
    case 0x981: case 0x986: {
        const u32 width = input.Bits(73, 3), count = width == 6 ? 4 : width == 5 ? 2 : 1;
        operand(opcode == 0x981 ? 16 : 32, count);
        operand(24, input.Bits(72, 1) ? 2 : 1); break;
    }
    // M15 (docs/native-shader-gaps.md S16.20; Frizti/Fritchii b328477840 and fritchii-v5.8.4 4f5c531): the stage buffer
    // of task and mesh programs. ISBERD reads into Rd from [Ra + offset]; ISBEWR stores its data register (32) to
    // [Ra + offset]. The lowering passes these fields to the 0xefc0 pseudo instruction, so the rewritten registers are
    // the ones it reads.
    case 0x923: operand(16); operand(24); break;
    case 0x927: operand(24); operand(32); break;
    case 0x9a8: operand(16); operand(32); break; // ATOMG: result in Rd, data at 32; the address is a uniform pair.
    // RED: address pair in Ra (Ra is RZ with a uniform address), data at 32 (a pair for the 64-bit types, which the
    // lowering refuses).
    case 0x98e:
        operand(24, input.Bits(72, 1) ? 2 : 1);
        operand(32, input.Bits(73, 3) == 2 || input.Bits(73, 3) == 5 ? 2 : 1); break;
    // TXD: results in Rd/Rd+1 and the second pair at 64, coordinates in Ra (Ra+2 is the layer of ARRAY_2D), gradients
    // in Rb..Rb+3.
    case 0xb6c:
        operand(16, 2); operand(24, input.Bits(61, 3) == 5 ? 3 : 2); operand(32, 4); operand(64, 2); break;
    default:
        result.valid = false; return result;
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

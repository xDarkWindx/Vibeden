// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The scan of the native lowering before its loop that sets the register reserve (native-shader-gaps.md S16.2,
// S16.8.1): which uniform registers the program names (the uniform bank, extended or not, and its lowest mapped
// register), whether it uses asynchronous copies, matrices or signed wide multiplies, and from those register_limit
// and reserved_register of Lowering::Program. Moved as it was from LowerToMaxwellPass, which calls it at the same
// point; the test-only scratch collision checker calls it too, to know a program's reserve.
#pragma once

#include <algorithm>
#include <array>
#include "common/common_types.h"
#include "shader_recompiler/frontend/ampere/lowering/context.h"
#include "shader_recompiler/frontend/ampere/lowering/registers.h"

namespace Shader::Ampere::Lowering {

/// Sets the scan members of `program` (uses_uniform_bank .. reserved_register) from program.code, program.uniform_floor
/// and program.allow_register_spills.
inline void ScanRegisterReserve(Program& program) {
    bool& uses_uniform_bank = program.uses_uniform_bank;
    bool& uses_extended_uniform_bank = program.uses_extended_uniform_bank;
    u32& lowest_extended_register = program.lowest_extended_register = program.uniform_floor; // lowest R that a named UR16..UR62 maps to (see uniform_register)
    std::array<bool, 16>& used_low_uniform = program.used_low_uniform;
    const auto extended_uniform = [&](u32 reg) {
        if (reg < used_low_uniform.size()) used_low_uniform[reg] = true;
        const bool extended = reg >= 16 && reg < 63;
        if (extended) lowest_extended_register = std::min(lowest_extended_register, UniformBankBase - (reg / 16) * 16 + reg % 16);
        return extended;
    };
    for (const auto& instruction : program.code) {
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
        case 0x988: case 0x987:
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(64, 8));
            break;
        case 0x983:
            if (instruction.Bits(91, 1)) uses_extended_uniform_bank |= extended_uniform(instruction.Bits(32, 8));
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
        case 0xab9:
            if (instruction.Bits(73, 3) == 5) {
                uses_extended_uniform_bank |= extended_uniform(instruction.Bits(16, 8) + 1);
            }
            if (instruction.Bits(91, 1)) {
                const u32 ur = instruction.Bits(24, 6);
                if (ur < 62 && (ur & 1) == 0) {
                    uses_extended_uniform_bank |= extended_uniform(ur) || extended_uniform(ur + 1);
                }
            }
            break;
        case 0x582:
            if (instruction.Bits(91, 1)) {
                const u32 ur = instruction.Bits(24, 6);
                if (ur < 62 && (ur & 1) == 0) {
                    uses_extended_uniform_bank |= extended_uniform(ur) || extended_uniform(ur + 1);
                }
            }
            break;
        case 0xc07: case 0xc08: case 0xc09: case 0xd05: case 0xd06: case 0xc0a: case 0xc0b: case 0xc0c: case 0xc10: case 0xc11: case 0xc12: case 0xc13: case 0xc17: case 0xc20: case 0xc24:
        case 0xc3e: case 0xc45: case 0xd08: case 0xc82: case 0xc02: case 0xd00: case 0xd09: case 0xe21: case 0xe23:
        case 0xe24: case 0xc23: case 0x2bd:
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(32, 8));
            break;
        case 0xf60: case 0xf63: case 0xf66: case 0xf69: case 0xf6c: // [merge-uniform-tex]
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(40, 6));
            break;
        case 0x981:
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(32, 6));
            break;
        case 0x986: case 0x9a8:
            uses_extended_uniform_bank |= extended_uniform(instruction.Bits(64, 6));
            break;
        case 0xfae:
            if ((instruction.words[2] & ~0x0380007fU) == 0x0c101c00U) {
                uses_extended_uniform_bank |= extended_uniform(instruction.Bits(64, 6));
            }
            break;
        case 0x83b:
            if (instruction.Bits(91, 1)) uses_extended_uniform_bank |= extended_uniform(instruction.Bits(32, 8));
            break;
        default: break;
        }
        // Ampere bindless constant-buffer operands cx[URn][offset] (bit 91 set on cbuf ALU forms)
        // read uniform register pair URn:UR(n+1) from bits 32-37 and decode via ExtendedScratch8:9.
        const bool bindless_cbuf = instruction.Bits(91, 1) && (
            op == 0xa02 || op == 0x621 || op == 0xa21 || op == 0xa20 || op == 0x623 || op == 0xa23 ||
            op == 0xa09 || op == 0xa0a || op == 0xb08 || op == 0xb07 || op == 0xb05 || op == 0xa45 ||
            op == 0x630 || op == 0xa32 || op == 0x631 || op == 0xa31 || op == 0x633 || op == 0xa3e ||
            op == 0xa10 || op == 0xa11 || op == 0xa12 || op == 0xa17 || op == 0xa13 || op == 0xa07 || op == 0xa08 ||
            op == 0x624 || op == 0xa24 || op == 0x625 || op == 0xa27 || op == 0xa0b || op == 0xa0c || op == 0x619 || op == 0xa19);
        if (bindless_cbuf) {
            uses_uniform_bank = true;
            const u32 ur = instruction.Bits(32, 6);
            if (ur < 62 && (ur & 1) == 0) {
                uses_extended_uniform_bank |= extended_uniform(ur) || extended_uniform(ur + 1);
            }
        }
        uses_uniform_bank |= op == 0x499 || op == 0x2bf || op == 0x582; // S15.63 item 2 (Fritchii 4f5c531), LDC cx[URn]
        uses_uniform_bank |= op == 0xc07 || op == 0xc08 || op == 0xc3e; // S16: SEL/FSEL/F2FP with a uniform second source
        uses_uniform_bank |= op == 0xf60 || op == 0xf63 || op == 0xf66 || op == 0xf69 || op == 0xf6c || op == 0xd08 || (op == 0x83b && instruction.Bits(91, 1)) || op == 0x2be || op == 0x526 || op == 0x988 || op == 0x987 || (op == 0x983 && instruction.Bits(91, 1)) || (op == 0x984 && instruction.Bits(91, 1)) || op == 0xc11 || op == 0x883 || (op == 0x98e && instruction.Bits(91, 1)) || op == 0x291 || op == 0x896 || op == 0x892 || op == 0x89c || op == 0x3c4 || op == 0x2bd || op == 0xc10 || op == 0xc0a || op == 0xc0b || op == 0xc0c || op == 0x986 || op == 0x981 || op == 0x9a8 || op == 0xc12 || op == 0xc13 || op == 0xc17 || op == 0xe24 || op == 0xc24 || op == 0xd00 || op == 0xd09 || op == 0x9c3 || op == 0xc45 || op == 0x2a4 || op == 0x4a4 || op == 0x8a4 || op == 0x891 || op == 0x890 || op == 0x290 || op == 0x28c || op == 0x88c || op == 0x287 || op == 0x887 || op == 0x958 || op == 0xab9 || op == 0xabb || op == 0x899 || op == 0xc20 || op == 0xe21 || op == 0xc23 || op == 0xe23 || op == 0xc02 || op == 0x292 || op == 0x299 ||
                             op == 0xc09 || op == 0xd05 || op == 0xd06 || op == 0x2a5 || op == 0x8a5 || op == 0x886 || op == 0x3c2 || op == 0xc82 || op == 0x882 || (op == 0x81c && instruction.Bits(67, 1));
    }
    const bool uses_async_copy = program.uses_async_copy = std::any_of(program.code.begin(), program.code.end(), [](const auto& instruction) {
        return instruction.Bits(0, 12) == 0xfae;
    });
    const bool uses_matrix = program.uses_matrix = std::any_of(program.code.begin(), program.code.end(), [](const auto& instruction) {
        return instruction.Bits(0, 12) == 0x83b || instruction.Bits(0, 12) == 0x23c || instruction.Bits(0, 12) == 0x23a;
    });
    const bool uses_signed_wide = program.uses_signed_wide = std::any_of(program.code.begin(), program.code.end(), [](const auto& instruction) {
        const u32 op = instruction.Bits(0, 12);
        return (op == 0x225 || op == 0x227 || op == 0x625 || op == 0x825) && instruction.Bits(73, 1);
    });
    const bool uses_extended_tex_scratch = std::any_of(program.code.begin(), program.code.end(), [](const auto& instruction) {
        const u32 op = instruction.Bits(0, 12);
        return op == 0xb60 || op == 0xf60 || op == 0x361;
    });
    const u32 first_uniform = static_cast<u32>(std::find(used_low_uniform.begin(), used_low_uniform.end(), true) - used_low_uniform.begin());
    // UR16..UR62 sit just below UR0 (R216): UR16..31 in R200..215, UR32..47 in R184..199, UR48..62 in R168..183. A program
    // reserves down to the lowest register that one of its extended uniforms maps to (R168 only when it names UR48 or
    // above), not the whole R168..215 range as before (S5): a native register below that needs no shadow copy.
    const u32 register_limit = program.register_limit = uses_uniform_bank ? (uses_extended_uniform_bank || lowest_extended_register < UniformBankBase ? lowest_extended_register : std::min(SavedVectorPredicates, UniformBankBase + first_uniform)) :
        uses_async_copy || uses_matrix || uses_signed_wide ? ExtendedScratch0 :
        uses_extended_tex_scratch ? ExtendedScratch6 : ScratchA;
    program.reserved_register = program.allow_register_spills ? register_limit & ~3U : register_limit;
}

} // namespace Shader::Ampere::Lowering

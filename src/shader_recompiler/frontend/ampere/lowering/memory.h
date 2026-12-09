// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The memory family of the native lowering (native-shader-gaps.md S16.2, S16.10, run C): constant loads LDC (0xb82)
// and ULDC (0xab9, 0xabb); shared loads and stores (0x388, 0x984, 0x988); global loads LDG (0x381, 0x981) and stores
// STG (0x386, 0x986); local spills (0x387, 0x983); the global-to-shared copy LDGSTS (0xfae) with its commit (0x9af) and
// scoreboard wait (0x91a); the atomics and reductions RED (0x98e), ATOMS (0xf8c, 0x38c) and ATOMG (0x3a8, 0x9a8); and
// the memory barriers MEMBAR (0x992) and ERRBAR (0x9ab). One function per form of the switch of LowerToMaxwellPass,
// the body moved as it was; reached through lowering/dispatch.h. The uniform guard of ULDC (uniform_predication) is
// applied by the driver; the async copy reserve (Program::uses_async_copy) is set by lowering/scan.h.
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <optional>
#include <span>
#include <string_view>
#include <vector>
#include "common/common_types.h"
#include "shader_recompiler/frontend/ampere/lowering/context.h"
#include "shader_recompiler/frontend/ampere/lowering/encodings.h"
#include "shader_recompiler/frontend/ampere/lowering/registers.h"

namespace Shader::Ampere::Lowering {

/// 0xb82: LDC indexed byte offset; bits 78-79 are the mode with Maxwell's numbering
inline Outcome LowerLoadConstantIndexed(Context& ctx) {
    // Mode 0 is plain; mode 2 (.IS) takes the buffer from the high half of Ra + offset (Kirby Air Riders' vertex
    // shaders). The numbering is the SM70 encoding's (NAK sm70_encode.rs OpLdc: 78-79, 0 / .il 1 / .is 2 / .isl 3)
    // and the Maxwell LDC field at bit 44; Eden's Maxwell LDC lowers only 0 and 2 (.IL/.ISL throw), so only those pass.
    // The width (73-75) has the Maxwell LDC size numbering (U8, S8, U16, S16, B32, B64), as Eglantine origin/nx2
    // 6be10b5c1 forwards it. U16 is the width the Ocarina's computes use (native-shader-gaps.md S15.22); the signed
    // width 1 (S8) is what an Ocarina compute with cut loads (2026-11-15; the Maxwell LDC translation sign-extends it);
    // S16 (3) stays refused until a program shows it.
    const u32 width = ctx.insn.Bits(73, 3), mode = ctx.insn.Bits(78, 2);
    if ((width != 0 && width != 1 && width != 2 && width != 4 && width != 5) || (mode != 0 && mode != 2) || ctx.insn.Bits(91, 1) ||
        ctx.insn.Bits(54, 5) >= 18 ||
        (width == 5 && ((ctx.dest & 1) || ctx.dest >= 254))) return ctx.Fail("native indexed constant load mode");
    ctx.Emit(ctx.Base(MaxwellOp::Ldc) | (u64{ctx.Reg(24)} << 8) |
         (u64{ctx.insn.Bits(38, 16)} << 20) | (u64{ctx.insn.Bits(54, 5)} << 36) | (u64{mode} << 44) | (u64{width} << 48));
    return Outcome::Lowered;
}

/// 0x582: LDC cx[URn][Ra + offset], bindless constant buffer load into vector register (pair for B64).
inline Outcome LowerLoadConstantBindless(Context& ctx) {
    const u32 ur = ctx.insn.Bits(24, 6), offset = ctx.insn.Bits(38, 16), width = ctx.insn.Bits(73, 3);
    const u32 index_reg = ctx.Reg(64);
    if (width > 5 || (width == 5 && ctx.dest != 255 && ((ctx.dest & 1) || ctx.dest + 1 >= ctx.program.reserved_register)) ||
        ctx.insn.Bits(30, 2) || ctx.insn.Bits(32, 6) || ctx.insn.Bits(54, 10) ||
        (ctx.insn.words[2] & ~(0xffU | 0xe00U)) != 0x08000000U ||
        (ur != 63 && (ur >= 62 || (ur & 1))))
        return ctx.Fail("native bindless constant load mode");
    if (!ctx.EmitBindlessCbufLoad(static_cast<u32>(ctx.dest), ur, offset, width, index_reg))
        return ctx.Fail("native bindless constant load mode");
    return Outcome::Lowered;
}

/// 0xab9, 0xabb: ULDC U8/U16/U32/U64, direct, indexed, or bindless cx[URn][offset].
inline Outcome LowerUniformLoadConstant(Context& ctx) {
    const u32 uniform_dest = ctx.insn.Bits(16, 8), index_reg = ctx.insn.Bits(24, 8);
    const u32 width = ctx.insn.Bits(73, 3);
    const u32 offset = ctx.insn.Bits(38, 16);
    if (ctx.opcode == 0xab9 && ctx.insn.Bits(91, 1)) {
        // Bindless ULDC URd, cx[URn][offset]: URn in bits 24..29, offset in bits 38..53, bit 91 set.
        const u32 ur = index_reg & 0x3fU;
        if (uniform_dest >= 63 || width > 5 ||
            (width == 5 && ((uniform_dest & 1) || uniform_dest >= 62)) ||
            (index_reg & ~0x3fU) || (ur != 63 && (ur >= 62 || (ur & 1))) ||
            ctx.insn.Bits(32, 6) || ctx.insn.Bits(54, 10) ||
            (ctx.insn.words[2] & ~0xe00U) != 0x08000000U)
            return ctx.Fail("native uniform constant load mode");
        const u32 dst = ctx.UniformRegister(uniform_dest);
        if (width == 5) {
            (void)ctx.UniformRegister(uniform_dest + 1);
        }
        if (dst == ~0U || !ctx.EmitBindlessCbufLoad(dst, ur, offset, width))
            return ctx.Fail("native uniform constant load mode");
        return Outcome::Lowered;
    }
    // U8 and U16 (widths 0 and 2, the Maxwell LDC sizes too) and an offset an index register aligns: Ocarina programs
    // that only run with cut (2026-11-15); ported from Frizti/Fritchii fritchii-v5.8.4 4f5c531 (case 0xab9/0xabb).
    // A direct load keeps the offset aligned to its width, and a direct subword load stays below 0x8000.
    const bool subword = width == 0 || width == 2;
    const u32 alignment = width == 0 ? 1U : width == 2 ? 2U : 4U;
    if (uniform_dest >= 63 || (!subword && width != 4 && width != 5) ||
        (width == 5 && ((uniform_dest & 1) || uniform_dest >= 62)) ||
        (ctx.opcode == 0xab9 && (offset % alignment || (subword && offset >= 0x8000))) || ctx.insn.Bits(62, 2) ||
        (ctx.insn.words[2] & ~0xe00U) != (ctx.opcode == 0xab9 ? 0U : 0x08000000U) ||
        (ctx.opcode == 0xabb && index_reg >= 63))
        return ctx.Fail("native uniform constant load mode");
    if (ctx.opcode == 0xab9 && width == 4) {
        ctx.Emit(MaxwellOp::MovCbuf | ctx.predicate | (ctx.UniformRegister(uniform_dest)) | (u64{15} << 39) | ctx.Cbuf());
    } else {
        ctx.Emit(MaxwellOp::Ldc | ctx.predicate | (ctx.UniformRegister(uniform_dest)) |
             (u64{ctx.opcode == 0xab9 ? 255U : ctx.UniformRegister(index_reg)} << 8) | (u64{ctx.insn.Bits(38, 16)} << 20) |
             (u64{ctx.insn.Bits(54, 5)} << 36) | (u64{width} << 48));
    }
    return Outcome::Lowered;
}

/// 0x388, 0x984, 0x988: Shared memory load/store with scaled register offsets and optional uniform base.
inline Outcome LowerSharedMemory(Context& ctx) {
    const u32 width = ctx.insn.Bits(73, 3), stride = ctx.insn.Bits(78, 2);
    // LDS [Ra.Xn + URb + offset]: bit 91 adds a uniform register (bits 32-39); STS with one (0x988)
    // puts the uniform register in bits 64-71 and the data in bits 32-39 (ported from lichii lower_to_maxwell.h).
    const bool uniform_base = (ctx.opcode == 0x984 || ctx.opcode == 0x988) && ctx.insn.Bits(91, 1);
    const u32 base_register = uniform_base ? ctx.UniformRegister(ctx.insn.Bits(ctx.opcode == 0x988 ? 64 : 32, 8)) : 255U;
    const u32 ignored = uniform_base ? (ctx.opcode == 0x988 ? 0x080000ffU : 0x08000000U) : 0U;
    if (width > 6 || (ctx.insn.words[2] & ~ignored) != ((width << 9) | (stride << 14)) ||
        (ctx.opcode == 0x984 && !uniform_base && ctx.insn.Bits(32, 8)) ||
        (ctx.opcode == 0x988 && !uniform_base) || base_register == ~0U)
        return ctx.Fail("native shared memory addressing mode");
    u32 address = ctx.Reg(24);
    if (stride && address != 255) {
        ctx.Emit(MaxwellOp::ShlImmediate | ctx.predicate | ScratchA |
            (u64{address} << 8) | (u64{stride + 1} << 20));
        address = ScratchA;
    }
    if (base_register != 255) {
        if (address == 255) {
            address = base_register;
        } else {
            ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchA |
                (u64{address} << 8) | (u64{base_register} << 20));
            address = ScratchA;
        }
    }
    u32 data = (ctx.opcode == 0x388 || ctx.opcode == 0x988) ? ctx.Reg(32) : static_cast<u32>(ctx.dest);
    const u32 count = width == 5 ? 2U : width == 6 ? 4U : 1U;
    if ((ctx.opcode == 0x388 || ctx.opcode == 0x988) && data == 255 && count > 1) {
        if (address == ScratchA) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | ScratchE | (u64{ScratchA} << 20) | (u64{15} << 39));
            address = ScratchE;
        }
        for (u32 component = 0; component < count; ++component) ctx.MovImm(ScratchA + component, 0);
        data = ScratchA;
    } else if ((data != 255 && data + count > ctx.program.reserved_register) || (data == 255 && count != 1)) {
        return ctx.Fail("native shared register vector overlaps uniform state");
    }
    ctx.Emit(((ctx.opcode == 0x388 || ctx.opcode == 0x988) ? MaxwellOp::Sts : MaxwellOp::Lds) |
        ctx.predicate | data | (u64{address} << 8) | (u64{ctx.insn.Bits(40, 24)} << 20) |
        (u64{width} << 48));
    return Outcome::Lowered;
}

/// 0x381, 0x981: LDG.E of 8 to 128 bits with scalar or uniform address words.
inline Outcome LowerGlobalLoad(Context& ctx) {
    u32 address = ctx.Reg(24);
    // Sizes as Maxwell's: U8, S8, U16, S16, 32, 64, 128.
    const u32 size = ctx.insn.Bits(73, 3);
    u32 load_predicate = 0;
    if (size > 6 || ctx.dest > 247 ||
        (size == 6 && ((ctx.dest & 3) || ctx.dest > 244)) ||
        (size == 5 && ((ctx.dest & 1) || ctx.dest > 246)))
        return ctx.Fail("native global vector load mode");
    if (ctx.opcode == 0x381) {
        if ((ctx.insn.words[2] & ~(0xe00U | 0x2000U)) != 0x001e8100 || ctx.insn.Bits(32, 8) ||
            (address & 1) || address > 246)
            return ctx.Fail("native global vector load mode");
    } else {
        const u32 uniform_address = ctx.UniformRegister(ctx.insn.Bits(32, 6));
        // desc[URn][Ra.64] (including .STRONG.SM 0x0c1ebd00, ported from lichii lower_to_maxwell.h:2119).
        const bool scoped_descriptor = (ctx.insn.words[2] & ~0xe00U) == 0x0c1eb100;
        const bool descriptor_address = scoped_descriptor || (ctx.insn.words[2] & ~0xe00U) == 0x0c1e1100;
        // Memory order 7 in bits 77-80 is .STRONG.GPU (coherent load, Maxwell LDG.CG).
        const bool strong_gpu = ctx.insn.Bits(77, 4) == 7;
        // [merge-ldg-pred] Bits 64-67 are a reversed predicate operand (index 7 - bits 64-66,
        // negate in bit 67): when it is false the load returns zero. The default (0) is PT.
        load_predicate = descriptor_address ? 0U : ctx.insn.Bits(64, 4);
        if ((!descriptor_address && (ctx.insn.words[2] & ~(0xe00U | 0x04000000U | 0x2000U | (strong_gpu ? 0x4000U : 0U) | 0xfU)) != 0x081e8100) ||
            (load_predicate && (ctx.native_predicate != 7 || (load_predicate & 7) == 0)) ||
            ctx.insn.Bits(38, 2) || uniform_address == ~0U || (uniform_address & 1))
            return ctx.Fail("native global load uniform addressing mode");
        if (descriptor_address) {
            if ((address & 1) || address + 2 > ctx.program.reserved_register)
                return ctx.Fail("native descriptor load address pair");
        } else if (address == 255) address = uniform_address;
        else {
            if (ctx.insn.Bits(90, 1) && ((address & 1) || address > 246))
                return ctx.Fail("native global load register address pair");
            ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchA | (u64{uniform_address} << 8) |
                 (u64{address} << 20) | (u64{1} << 47));
            ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchB | (u64{uniform_address + 1} << 8) |
                 (u64{ctx.insn.Bits(90, 1) ? address + 1 : 255} << 20) | (u64{1} << 43));
            address = ScratchA;
        }
    }
    if (load_predicate) {
        // Zero the destination, then load under the load's own predicate.
        for (u32 i = 0; i < (size == 6 ? 4U : size == 5 ? 2U : 1U); ++i)
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | (ctx.dest + i) | (u64{255} << 20) | (u64{15} << 39));
        ctx.predicate = u64{(7 - (load_predicate & 7)) | ((load_predicate >> 3) << 3)} << 16;
    }
    const bool strong = ctx.insn.Bits(77, 4) == 5;
    // Conservatively order CTA-strong loads at device scope on every stage.
    if (strong) ctx.Emit(MaxwellOp::Membar | ctx.predicate | (u64{1} << 8));
    ctx.Emit(ctx.Base(MaxwellOp::Ldg) | (u64{address} << 8) |
         (u64{ctx.insn.Bits(40, 24)} << 20) | (u64{1} << 45) | (u64{size} << 48));
    if (strong) ctx.Emit(MaxwellOp::Membar | ctx.predicate | (u64{1} << 8));
    return Outcome::Lowered;
}

/// 0x386, 0x986: Global stores retain consecutive words and their 64-bit address.
inline Outcome LowerGlobalStore(Context& ctx) {
    u32 data = ctx.Reg(32);
    u32 address = ctx.Reg(24);
    bool extended = ctx.insn.Bits(72, 1) != 0;
    const u32 width = ctx.insn.Bits(73, 3);
    const bool sized_store = ctx.opcode == 0x986 &&
        (ctx.insn.words[2] & ~(0x3fU | 0xe00U)) == 0x0c101100 &&
        (width == 0 || width == 2 || width == 4 || width == 5 || width == 6);
    // U8, S8, U16 and S16 stores take one register and need no splitting.
    const bool narrow = !sized_store && width < 4;
    if (narrow && data != 255 && data >= ctx.program.reserved_register)
        return ctx.Fail("native global store width/register range");
    // RZ as data stores zeros of any width: each word reads RZ (the loop below), nothing to align or range-check.
    if (!sized_store && !narrow && (width > 6 || (data != 255 &&
        ((data & ((1U << (width - 4)) - 1)) || data + (1U << (width - 4)) > ctx.program.reserved_register))))
        return ctx.Fail("native global store width/register range");
    if (sized_store && data != 255 &&
        ((width == 5 && ((data & 1) || data + 2 > ctx.program.reserved_register)) ||
         (width == 6 && ((data & 3) || data + 4 > ctx.program.reserved_register))))
        return ctx.Fail("native global store data pair");
    if (sized_store && data == 255 && width > 4) {
        data = width == 6 ? ExtendedScratch8 : ScratchA;
        for (u32 i = 0; i < (1U << (width - 4)); ++i) ctx.MovImm(data + i, 0);
    }
    if (ctx.opcode == 0x986) {
        const u32 uniform_address = ctx.UniformRegister(ctx.insn.Bits(64, 6));
        if ((!sized_store && (ctx.insn.words[2] & ~(0x04000000U | 0x3fU)) != (0x0810a100U | (width << 9))) ||
            uniform_address == ~0U || (uniform_address & 1) || !extended)
            return ctx.Fail("native global store uniform addressing mode");
        if (sized_store) {
            if ((address & 1) || address + 2 > ctx.program.reserved_register)
                return ctx.Fail("native descriptor store address pair");
        } else if (address == 255) address = uniform_address;
        else {
            if (ctx.insn.Bits(90, 1) && ((address & 1) || address >= 254))
                return ctx.Fail("native global store register address pair");
            ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchA | (u64{uniform_address} << 8) |
                (u64{address} << 20) | (u64{1} << 47));
            ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchB | (u64{uniform_address + 1} << 8) |
                (u64{ctx.insn.Bits(90, 1) ? address + 1 : 255} << 20) | (u64{1} << 43));
            address = ScratchA;
        }
    } else if (ctx.insn.words[2] != (0x0010a100U | (width << 9))) {
        return ctx.Fail("native global store register addressing mode");
    }
    if (sized_store || narrow) {
    ctx.Emit(MaxwellOp::Stg | ctx.predicate | data |
        (u64{address} << 8) | (u64{ctx.insn.Bits(40, 24)} << 20) |
        (u64{extended} << 45) | (u64{width} << 48));
    } else {
    const s32 displacement = static_cast<s32>(ctx.insn.Bits(40, 24) << 8) >> 8;
    const u32 words = 1U << (width - 4);
    if (displacement > 0x7fffff - static_cast<s32>((words - 1) * 4))
        return ctx.Fail("native global store displacement range");
    for (u32 word = 0; word < words; ++word)
        ctx.Emit(MaxwellOp::Stg | ctx.predicate | (data == 255 ? 255U : data + word) |
             (u64{address} << 8) | (u64{static_cast<u32>(displacement + word * 4) & 0xffffffU} << 20) |
             (u64{extended} << 45) | (u64{4} << 48));
    }
    return Outcome::Lowered;
}

/// STL's and LDL's data registers: bits 73-75 are the memory size (4 B32, 5 B64, 6 B128, as LDG/STG); a pair or a
/// quad for the wide accesses, one register otherwise.
inline u32 LocalMemoryCount(const Instruction& insn) {
    return insn.Bits(73, 3) == 5 ? 2 : insn.Bits(73, 3) == 6 ? 4 : 1;
}

/// 0x387, 0x983: Scalar local spills with register-relative byte offsets, of 32, 64 or 128 bits.
inline Outcome LowerLocalMemory(Context& ctx) {
    const bool store = ctx.opcode == 0x387 || ctx.opcode == 0x987;
    const u32 data = store ? ctx.Reg(32) : static_cast<u32>(ctx.dest);
    // 0x987: STL with a uniform register (64-69, bit 91) added to Ra (Kirby Air Riders geometry: STL.128 [UR8 + 0x40]);
    // the rest is 0x387's. Ported from Frizti/Fritchii fritchii-v5.8.4 4f5c531 (case 0x387/0x983/0x987).
    // LDL takes its uniform register at 32-39 with bit 91 (the same Kirby program: R47 = LDL [UR8 + 0x6c]).
    u32 uniform_address = 255;
    if (ctx.opcode == 0x987 || (!store && ctx.insn.Bits(91, 1))) {
        uniform_address = ctx.UniformRegister(store ? ctx.insn.Bits(64, 6) : ctx.insn.Bits(32, 8));
        if (uniform_address == ~0U || (!store && ctx.insn.Bits(32, 8) >= 63))
            return ctx.Fail("native local spill uniform address");
        ctx.insn.words[2] &= ~(store ? 0x0800003fU : 0x08000000U);
        if (!store) ctx.insn.words[1] &= ~0xffU;
    }
    // The 64- and 128-bit forms (Kirby Air Riders: word 2 0x00100a00 and 0x00100c00, and LDL's 0x00300a00 with the
    // eviction hint its 32-bit form already has) go out as one 32-bit access per register: local memory is the lane's
    // own, so the split is not observable, and the 32-bit access is the proven one.
    const u32 size_bits = ctx.insn.words[2] & ~(store ? 0U : 0x00200000U);
    const u32 words = size_bits == 0x00100a00U ? 2U : size_bits == 0x00100c00U ? 4U : 1U;
    // U8, S8, U16 and S16 (sizes 0-3, the Maxwell LDL/STL size field too) move one register, naturally aligned (Kirby
    // Air Riders geometry: STL.U16 [UR8 + 0x94]; Frizti/Fritchii fritchii-v5.8.4 4f5c531 accepts them).
    const u32 size = ctx.insn.Bits(73, 3);
    const bool subword = size < 4 && (size_bits & ~0xe00U) == 0x00100000U;
    const u32 alignment = subword ? (size < 2 ? 1U : 2U) : 4U;
    const s32 displacement = static_cast<s32>(ctx.insn.Bits(40, 24) << 8) >> 8;
    if ((store && ctx.insn.Bits(16, 8)) || (!store && ctx.insn.Bits(32, 8)) ||
        (data != 255 && (data + words - 1 >= ctx.program.reserved_register || (data & (words - 1)))) ||
        (ctx.insn.Bits(40, 24) & (alignment - 1)) ||
        (words > 1 && displacement > 0x7fffff - static_cast<s32>((words - 1) * 4)) ||
        (words == 1 && !subword && ctx.insn.words[2] != 0x00100800U && (store || ctx.insn.words[2] != 0x00300800U)))
        return ctx.Fail("native local scalar spill mode");
    u32 address = ctx.Reg(24);
    if (uniform_address != 255) {
        if (address == 255) {
            address = uniform_address;
        } else {
            ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchC | (u64{uniform_address} << 8) | (u64{address} << 20));
            address = ScratchC;
        }
    }
    if (words == 1) {
        ctx.Emit((store ? MaxwellOp::Stl : MaxwellOp::Ldl) | ctx.predicate |
             data | (u64{address} << 8) | (u64{ctx.insn.Bits(40, 24)} << 20) | (u64{subword ? size : 4U} << 48));
        return Outcome::Lowered;
    }
    // A load whose address register is one of its own destinations (Kirby Air Riders: R94 = LDL.64 [R94 + 0x90])
    // writes that word last, so every word reads the original address.
    const u32 last = !store && data != 255 && address >= data && address < data + words ? address - data : words - 1;
    for (u32 index = 0; index < words; ++index) {
        const u32 word = index == words - 1 ? last : index >= last ? index + 1 : index;
        ctx.Emit((store ? MaxwellOp::Stl : MaxwellOp::Ldl) | ctx.predicate | (data == 255 ? 255U : data + word) |
             (u64{address} << 8) |
             (u64{static_cast<u32>(displacement + static_cast<s32>(word * 4)) & 0xffffffU} << 20) | (u64{4} << 48));
    }
    return Outcome::Lowered;
}

/// 0xfae: LDGSTS.E.BYPASS.128, completed synchronously with zero fill (descriptor and promoted forms).
inline Outcome LowerGlobalToSharedCopy(Context& ctx) {
    const u32 global_address = ctx.Reg(24), shared_address = ctx.Reg(16);
    const bool promoted_copy = (ctx.insn.words[2] & ~0x0780003fU) == 0x08101d40U;
    const u32 descriptor = ctx.insn.Bits(64, 6);
    const bool descriptor_copy = (ctx.insn.words[2] & ~0x0380007fU) == 0x0c101c00U &&
                                 descriptor < 63 && !(descriptor & 1);
    if ((global_address & 1) || global_address + 2 > ctx.program.reserved_register ||
        (shared_address != 255 && shared_address >= ctx.program.reserved_register) ||
        (ctx.insn.words[1] & 0xf000U) || (!promoted_copy && !descriptor_copy))
        return ctx.Fail("native global-to-shared copy mode");
    const u32 enable = ctx.insn.Bits(87, 3) | (ctx.insn.Bits(promoted_copy ? 90 : 70, 1) << 3);
    const u32 global_immediate = ctx.insn.words[1] & 0xfff;
    const s32 global_offset = static_cast<s32>(global_immediate) - (global_immediate & 0x800 ? 0x1000 : 0);
    const s32 shared_offset = static_cast<s32>(static_cast<s16>(ctx.insn.words[1] >> 16)) * 16;
    for (u32 component = 0; component < 4; ++component) ctx.MovImm(ExtendedScratch0 + component, 0);
    // Disabled sources zero-fill without touching global memory (ported from lichii lower_to_maxwell.h:1807).
    if (enable != 15) {
        if (ctx.native_predicate == 7) {
            for (u32 component = 0; component < 4; ++component) {
                ctx.Emit(MaxwellOp::Ldg | (u64{enable} << 16) | (ExtendedScratch0 + component) |
                     (u64{global_address} << 8) |
                     (u64{static_cast<u32>(global_offset + component * 4) & 0xffffffU} << 20) |
                     (u64{1} << 45) | (u64{4} << 48));
            }
        } else {
            const u32 skip = static_cast<u32>(ctx.program.result.instructions.size());
            ctx.Emit(0);
            ctx.Emit(MaxwellOp::Ldg | ctx.predicate | ExtendedScratch0 |
                 (u64{global_address} << 8) |
                 (u64{static_cast<u32>(global_offset) & 0xffffffU} << 20) |
                 (u64{1} << 45) | (u64{6} << 48));
            const u32 target = static_cast<u32>(ctx.program.result.instructions.size());
            const u32 distance = Program::AddressOf(target) - Program::AddressOf(skip) - 8;
            ctx.program.result.instructions[skip] =
                MaxwellOp::Bra | (u64{enable ^ 8U} << 16) | (u64{distance} << 20);
        }
    }
    for (u32 component = 0; component < 4; ++component) {
        ctx.Emit(MaxwellOp::Sts | ctx.predicate | (ExtendedScratch0 + component) |
             (u64{shared_address} << 8) |
             (u64{static_cast<u32>(shared_offset + component * 4) & 0xffffffU} << 20) |
             (u64{4} << 48));
    }
    ctx.Emit(MaxwellOp::Membar | ctx.predicate);
    return Outcome::Lowered;
}

/// 0x9af: Commit an already completed global-to-shared copy group.
inline Outcome LowerCopyCommit(Context& ctx) {
    if (ctx.insn.words[0] != 0x79af || ctx.insn.words[1] || ctx.insn.words[2])
        return ctx.Fail("native copy-group commit mode");
    ctx.Emit(MaxwellOp::Membar | ctx.predicate);
    return Outcome::Lowered;
}

/// 0x91a: Native scoreboard waits; IR data dependencies replace hardware scoreboards (SB0..SB5).
inline Outcome LowerScoreboardWait(Context& ctx) {
    const u32 sb = ctx.insn.Bits(44, 4);
    if (ctx.insn.words[0] != 0x791a || ctx.insn.Bits(48, 16) || sb < 8 || sb > 13 || ctx.insn.words[2]) {
        return ctx.Fail("native dependency barrier mode");
    }
    if (sb == 8 && ctx.program.uses_async_copy && (ctx.insn.words[1] & 0x3fU) == 0) {
        ctx.Emit(MaxwellOp::Membar | ctx.predicate);
    }
    return Outcome::Lowered;
}

/// 0x98e: RED.E.<op>.<type>.STRONG.GPU; uniform pointers support ADD.
inline Outcome LowerGlobalReduction(Context& ctx) {
    // Bits 73-75 are the atomic type, numbered like the Maxwell RED size field (bits 20-22): 0 U32,
    // 1 S32, 2 U64, 3 F32.FTZ.RN, 4 F16x2, 5 S64, 6 F64 (Mesa NAK sm70_encode.rs set_atom_type, SM70-SM89
    // path; kuterd nv_isa_solver SM89 RED "Modifier Group 1"). Only U32, S32 and F32 (ADD, the only
    // operation Maxwell has for it) are translated; the rest keeps the explicit rejection.
    const u32 red_type = ctx.insn.Bits(73, 3);
    const u32 red_operation = ctx.insn.Bits(87, 3);
    // S32 INC/DEC stay rejected: the Maxwell recompiler turns them into a plain load, without the atomic
    // update (AtomOpNotApplicable; S1.3 in docs/history/native-shader-gaps-record.md, S2 in
    // docs/native-shader-gaps.md). U32 INC/DEC predate this check.
    const bool red_supported = red_type == 0 ||
                               (red_type == 1 && red_operation != 3 && red_operation != 4) ||
                               (red_type == 3 && red_operation == 0);
    if (!red_supported)
        return ctx.Fail("native global reduction mode");
    const u32 red_flags = ctx.insn.words[2] & ~0x0e00U; // everything but the type
    u32 address = ctx.Reg(24);
    // Bits 40-63 are a signed byte offset added to the address; Maxwell RED keeps 20 signed bits of it.
    const s32 red_offset = static_cast<s32>(ctx.insn.Bits(40, 24) << 8) >> 8;
    if (red_offset < -0x80000 || red_offset > 0x7ffff)
        return ctx.Fail("native global reduction mode");
    if ((red_flags & ~(0xffU | 0x03800000U)) == 0x0c10e100 && address == 255 &&
        ctx.insn.Bits(64, 8) < 63 - 1 && !(ctx.insn.Bits(64, 8) & 1)) {
        const u32 uniform = ctx.UniformRegister(ctx.insn.Bits(64, 8));
        for (u32 word = 0; word < 2; ++word)
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | (ScratchA + word) |
                 (u64{uniform + word} << 20) | (u64{15} << 39));
        address = ScratchA;
    } else if ((red_flags & ~0x03800000U) != 0x0010e100 || // [merge-red-ops] bits 87-89 pick ADD/MIN/MAX/INC/DEC/AND/OR/XOR
               (address & 1)) {
        return ctx.Fail("native global reduction mode");
    }
    ctx.Emit(MaxwellOp::Red | ctx.predicate | ctx.Reg(32) |
        (u64{address} << 8) | (u64{red_type} << 20) | (u64{red_operation} << 23) |
        (u64{static_cast<u32>(red_offset) & 0xfffffU} << 28) | (u64{1} << 48));
    return Outcome::Lowered;
}

/// 0xf8c: ATOMS.POPC.INC.32 with no returned value: one increment per active lane.
inline Outcome LowerSharedAtomicIncrement(Context& ctx) {
    // The immediate byte offset (40..63) goes to the Maxwell ATOMS offset as offset >> 2, as the 0x38c case
    // does (native-shader-gaps.md S15 A1). Only with no address scaling, as there: an offset with a stride, or
    // one that is not word aligned, stays refused.
    const u32 stride = ctx.insn.Bits(78, 2);
    const u32 offset = ctx.insn.Bits(40, 24);
    if (ctx.dest != 255 || (ctx.insn.words[1] & 0xffU) || (ctx.insn.words[2] & ~0xc000U) != 0x0d00003f ||
        (offset & 3) || (offset && stride))
        return ctx.Fail("native shared increment mode");
    u32 address = ctx.Reg(24);
    if (stride && address != 255) {
        ctx.Emit(MaxwellOp::ShlImmediate | ctx.predicate | ScratchB | (u64{address} << 8) |
            (u64{stride + 1} << 20));
        address = ScratchB;
    }
    ctx.MovImm(ScratchA, 1);
    ctx.Emit(MaxwellOp::Atoms | ctx.predicate | 255 | (u64{address} << 8) | (u64{ScratchA} << 20) |
        (u64{offset >> 2} << 30));
    return Outcome::Lowered;
}

/// 0x38c: ATOMS.ADD/MIN/MAX/OR.U32, naturally aligned shared byte offset.
inline Outcome LowerSharedAtomic(Context& ctx) {
    const u32 offset = ctx.insn.Bits(40, 24);
    const u32 operation = ctx.insn.Bits(87, 4);
    if ((operation != 0 && operation != 1 && operation != 2 && operation != 6) ||
        ctx.insn.words[2] != (operation << 23) || (offset & 3))
        return ctx.Fail("native shared atomic mode");
    ctx.Emit(MaxwellOp::Atoms | ctx.predicate | ctx.dest |
        (u64{ctx.Reg(24)} << 8) | (u64{ctx.Reg(32)} << 20) |
        (u64{offset >> 2} << 30) | (u64{operation} << 52));
    return Outcome::Lowered;
}

/// ATOMG's immediate byte offset (bits 40..63, signed) as Maxwell ATOM's 20 signed bits at 28..47, which the
/// translation adds to the address (atomic_operations_global_memory.cpp, addr_offset); ~0U when it does not fit.
inline u32 GlobalAtomicOffset(const Instruction& insn) {
    const s32 offset = static_cast<s32>(insn.Bits(40, 24) << 8) >> 8;
    return offset < -0x80000 || offset > 0x7ffff ? ~0U : static_cast<u32>(offset) & 0xfffffU;
}

/// 0x3a8: [merge-atomg-reg] ATOMG.E.<op>.STRONG.GPU U32/S32 through a register address pair, returning the old value.
inline Outcome LowerGlobalAtomicAddRegister(Context& ctx) {
    const u32 address = ctx.Reg(24), data = ctx.Reg(32), offset = GlobalAtomicOffset(ctx.insn);
    const u32 type = ctx.insn.Bits(73, 3), op = ctx.insn.Bits(87, 4);
    const bool op_ok = op <= 2 || (op >= 5 && op <= 8);
    if (address >= 254 || (address & 1) || offset == ~0U || type > 1 || !op_ok ||
        (ctx.insn.words[2] & ~(0x0e00U | 0x07800000U)) != 0x001ee100)
        return ctx.Fail("native global register atomic mode");
    ctx.Emit(MaxwellOp::Atom | ctx.predicate | ctx.dest | (u64{address} << 8) |
        (u64{data} << 20) | (u64{offset} << 28) | (u64{1} << 48) |
        (u64{type} << 49) | (u64{op} << 52));
    return Outcome::Lowered;
}

/// 0x3a9: ATOMG.E.CAS.STRONG.GPU U32/S32 through a register address pair: compare Rb, swap Rc, returning the old value.
inline Outcome LowerGlobalAtomicCasRegister(Context& ctx) {
    const u32 address = ctx.Reg(24), compare = ctx.Reg(32), swap = ctx.Reg(64);
    const u32 offset = GlobalAtomicOffset(ctx.insn), type = ctx.insn.Bits(73, 3);
    if (address >= 254 || (address & 1) || offset == ~0U || type > 1 ||
        (ctx.insn.words[2] & ~0x0effU) != 0x001ee100U)
        return ctx.Fail("native global register atomic cas mode");
    // Maxwell ATOM.CAS reads {compare, swap} from an aligned register pair [ScratchA, ScratchB].
    ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | ScratchA | (u64{15} << 39) | (u64{compare} << 20));
    ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | ScratchB | (u64{15} << 39) | (u64{swap} << 20));
    ctx.Emit(MaxwellOp::AtomCas | ctx.predicate | ctx.dest | (u64{address} << 8) |
        (u64{ScratchA} << 20) | (u64{offset} << 28) | (u64{1} << 48) | (u64{type} << 49));
    return Outcome::Lowered;
}

/// 0x9a8: ATOMG.E.<op>.STRONG.GPU U32/S32 through a uniform pointer, with its immediate byte offset.
inline Outcome LowerGlobalAtomicAddUniform(Context& ctx) {
    const u32 address = ctx.UniformRegister(ctx.insn.Bits(64, 6)), offset = GlobalAtomicOffset(ctx.insn);
    const u32 type = ctx.insn.Bits(73, 3), op = ctx.insn.Bits(87, 4);
    const bool op_ok = op <= 2 || (op >= 5 && op <= 8);
    if (ctx.insn.Bits(24, 8) != 255 || offset == ~0U || type > 1 || !op_ok ||
        (ctx.insn.words[2] & ~(0x3fU | 0x0e00U | 0x07800000U)) != 0x081ee140 || address == ~0U || (address & 1))
        return ctx.Fail("native global atomic mode");
    ctx.Emit(MaxwellOp::Atom | ctx.predicate | ctx.dest | (u64{address} << 8) |
        (u64{ctx.Reg(32)} << 20) | (u64{offset} << 28) | (u64{1} << 48) |
        (u64{type} << 49) | (u64{op} << 52));
    return Outcome::Lowered;
}

/// 0x992: MEMBAR.SC: preserve workgroup/device visibility.
inline Outcome LowerMemoryBarrier(Context& ctx) {
    const u32 scope = ctx.insn.Bits(76, 3);
    if (ctx.insn.words[1] || ctx.insn.words[2] != (scope << 12) ||
        (scope != 0 && scope != 2 && scope != 3 && scope != 5))
        return ctx.Fail("native memory barrier scope");
    const u32 legacy_scope = scope == 0 ? 0 : scope == 2 ? 1 : scope == 3 ? 2 : 3;
    ctx.Emit(MaxwellOp::Membar | ctx.predicate | (u64{legacy_scope} << 8));
    return Outcome::Lowered;
}

/// 0x9ab: ERRBAR: wait for prior memory operations on the host backend.
inline Outcome LowerErrorBarrier(Context& ctx) {
    if (ctx.insn.words[1] || ctx.insn.words[2]) return ctx.Fail("native error barrier mode");
    ctx.Emit(MaxwellOp::Membar | ctx.predicate | (u64{1} << 8));
    return Outcome::Lowered;
}

// Declared forms (native-shader-gaps.md S16.12, S16.13). DEPBAR's count (38-43, "wait until at most N are pending"):
// LowerScoreboardWait drops the wait, or makes it a full MEMBAR for the async-copy scoreboard, whatever the count, so
// the count cannot change the result; set in every DEPBAR of the zip, a don't-care field. LDL's 84-86, the cache
// eviction priority, is a hint (the zip sets 84 and 85); the form still accepts only its two exact word-2 values.
inline constexpr std::array ScoreboardWaitForms{
    FormBits{"DEPBAR", {}, {}, With(RowBitsWithout(0x91a, {{38, 6}}), BitMask({{32, 6}})), BitMask({{38, 6}})}};
inline constexpr std::array LocalLoadForms{
    FormBits{"LDL", {}, {}, RowBitsWithout(0x983, {{84, 3}}), BitMask({{84, 3}})}};

/// LDC's destination: a pair for B64 (bits 73-75 == 5).
inline u32 ConstantLoadCount(const Instruction& insn) {
    return insn.Bits(73, 3) == 5 ? 2 : 1;
}
/// RED's data: a pair for the 64-bit types (bits 73-75 == 2 or 5).
inline u32 ReductionDataCount(const Instruction& insn) {
    return insn.Bits(73, 3) == 2 || insn.Bits(73, 3) == 5 ? 2 : 1;
}
// Register operands (lowering/operands.h), as the register shadowing had them. LDG with a register address pair (0x381,
// 114ecc8400: R228 loaded through R228:R229); the data width follows bits 73-75.
inline constexpr RegisterOperand GlobalLoadPairRegisters[]{Dst(16, &MemoryWidthCount), Src(24, 2)};
// STS: data at 32 (0x988 through a uniform address: Ra is RZ there), LDS: Rd; the address in Ra.
inline constexpr RegisterOperand SharedStoreRegisters[]{Src(32, &MemoryWidthCount), Src(24)};
inline constexpr RegisterOperand SharedLoadRegisters[]{Dst(16, &MemoryWidthCount), Src(24)};
// STL and LDL: data at 32 (a pair or a quad for the wide STL) or Rd, the address in Ra.
inline constexpr RegisterOperand LocalStoreRegisters[]{Src(32, &LocalMemoryCount), Src(24)};
inline constexpr RegisterOperand LocalLoadRegisters[]{Dst(16, &LocalMemoryCount), Src(24)};
/// LDG and STG with a uniform base (0x981, 0x986): Ra is a pair only with bit 90 (the descriptor form sets it too), as
/// LowerGlobalLoad and LowerGlobalStore read it; bit 72 (.E) does not make it one. Counting it by bit 72 refused
/// Kirby Air Riders' LDG [UR + R235] as a pair crossing a quartet (the Lichii, nx2 e30c43dc register_pressure.h, counts
/// it by bit 90 too).
inline u32 UniformBaseAddressCount(const Instruction& insn) {
    return insn.Bits(90, 1) ? 2 : 1;
}
inline constexpr RegisterOperand GlobalLoadRegisters[]{Dst(16, &MemoryWidthCount), Src(24, &UniformBaseAddressCount)};
inline constexpr RegisterOperand GlobalStoreRegisters[]{Src(32, &MemoryWidthCount), Src(24, &UniformBaseAddressCount)};
// ATOMG: result in Rd, data at 32; the address is a uniform pair.
inline constexpr RegisterOperand GlobalAtomicRegisters[]{Dst(16), Src(32)};
// RED: address pair in Ra (Ra is RZ with a uniform address), data at 32 (a pair for the 64-bit types, which the
// lowering refuses).
inline constexpr RegisterOperand ReductionRegisters[]{Src(24, &AddressPairCount), Src(32, &ReductionDataCount)};

// The other memory forms: LDC writes Rd (a pair for B64) and reads its index Ra; STG through a register address writes
// nothing and reads its data at 32 and its address at 24, a pair with .E (bit 72); LDGSTS reads its shared address at 16
// (not a destination) and its global address pair at 24; ATOMS writes Rd and reads Ra and Rb (the increment form, Ra
// only); ATOMG through a register pair writes Rd and reads the pair and its data. The uniform loads, the copy commit, the
// scoreboard wait and the barriers name no vector register.
inline constexpr RegisterOperand ConstantLoadRegisters[]{Dst(16, &ConstantLoadCount), Src(24)};
inline constexpr RegisterOperand BindlessConstantLoadRegisters[]{Dst(16, &ConstantLoadCount), Src(64)};
inline constexpr RegisterOperand GlobalStoreRegisterAddressRegisters[]{Src(32, &MemoryWidthCount), Src(24, &AddressPairCount)};
inline constexpr RegisterOperand GlobalToSharedCopyRegisters[]{Src(16), Src(24, 2)};
inline constexpr RegisterOperand SharedIncrementRegisters[]{Src(24)};
inline constexpr RegisterOperand SharedAtomicRegisters[]{Dst(16), Src(24), Src(32)};
inline constexpr RegisterOperand GlobalAtomicRegisterRegisters[]{Dst(16), Src(24, 2), Src(32)};
inline constexpr RegisterOperand GlobalAtomicCasRegisterRegisters[]{Dst(16), Src(24, 2), Src(32), Src(64)};

inline constexpr std::array MemoryHandlers{
    HandlerEntry{.opcode = 0x582, .handler = &LowerLoadConstantBindless, .registers = Declare(BindlessConstantLoadRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xb82, .handler = &LowerLoadConstantIndexed, .registers = Declare(ConstantLoadRegisters)},
    HandlerEntry{.opcode = 0xab9, .handler = &LowerUniformLoadConstant, .registers = NoRegisters},
    HandlerEntry{.opcode = 0xabb, .handler = &LowerUniformLoadConstant, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x388, .handler = &LowerSharedMemory, .registers = Declare(SharedStoreRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x984, .handler = &LowerSharedMemory, .registers = Declare(SharedLoadRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x988, .handler = &LowerSharedMemory, .registers = Declare(SharedStoreRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x381, .handler = &LowerGlobalLoad, .registers = Declare(GlobalLoadPairRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x981, .handler = &LowerGlobalLoad, .registers = Declare(GlobalLoadRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x386, .handler = &LowerGlobalStore, .registers = Declare(GlobalStoreRegisterAddressRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x986, .handler = &LowerGlobalStore, .registers = Declare(GlobalStoreRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x387, .handler = &LowerLocalMemory, .registers = Declare(LocalStoreRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x987, .handler = &LowerLocalMemory, .registers = Declare(LocalStoreRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x983, .handler = &LowerLocalMemory, .forms = LocalLoadForms, .registers = Declare(LocalLoadRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xfae, .handler = &LowerGlobalToSharedCopy, .registers = Declare(GlobalToSharedCopyRegisters)},
    HandlerEntry{.opcode = 0x9af, .handler = &LowerCopyCommit, .registers = NoRegisters},
    // Bits 32-37 (the list of further scoreboards, DEPBAR.LE SB0, 0x0, {1,2,3}) are unknown to the DEPBAR row; the
    // form accepts the one word 0x800e there (since 0b1ba0db, the Fire Emblem work; the suite's multi-scoreboard case).
    HandlerEntry{.opcode = 0x91a, .handler = &LowerScoreboardWait, .extra_known = {0, 0x0000003fU, 0, 0},
                 .forms = ScoreboardWaitForms, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x98e, .handler = &LowerGlobalReduction, .registers = Declare(ReductionRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xf8c, .handler = &LowerSharedAtomicIncrement, .registers = Declare(SharedIncrementRegisters)},
    HandlerEntry{.opcode = 0x38c, .handler = &LowerSharedAtomic, .registers = Declare(SharedAtomicRegisters)},
    HandlerEntry{.opcode = 0x3a8, .handler = &LowerGlobalAtomicAddRegister, .registers = Declare(GlobalAtomicRegisterRegisters)},
    HandlerEntry{.opcode = 0x3a9, .handler = &LowerGlobalAtomicCasRegister, .registers = Declare(GlobalAtomicCasRegisterRegisters)},
    HandlerEntry{.opcode = 0x9a8, .handler = &LowerGlobalAtomicAddUniform, .registers = Declare(GlobalAtomicRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x992, .handler = &LowerMemoryBarrier, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x9ab, .handler = &LowerErrorBarrier, .registers = NoRegisters},
};

} // namespace Shader::Ampere::Lowering

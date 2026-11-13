// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The matrix family of the native lowering (native-shader-gaps.md S16.2, S16.10, run C): MOVM (0x23a), LDSM (0x83b)
// and HMMA.F16 (0x23c), built from warp shuffles (Context::TransposeMatrix, lowering/context.h). One function per form
// of the switch of LowerToMaxwellPass, the body moved as it was; reached through lowering/dispatch.h. The matrix
// reserve (Program::uses_matrix, ExtendedScratch4..7) is set by lowering/scan.h; HMMA's design is docs/hmma-design.md.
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

/// 0x23a: MOVM.16.MT88: transpose an 8x8 b16 register matrix across the warp.
inline Outcome LowerMatrixTranspose(Context& ctx) {
    const u32 source = ctx.Reg(24);
    if (ctx.native_predicate != 7 || ctx.insn.words[1] || ctx.insn.words[2] ||
        ctx.dest >= ctx.program.reserved_register || source >= ctx.program.reserved_register)
        return ctx.Fail("native register matrix transpose mode");
    ctx.TransposeMatrix(static_cast<u32>(ctx.dest), source);
    return Outcome::Lowered;
}

/// 0x83b: LDSM.16.M88.2/.4: distribute 8x8 matrices across the warp.
inline Outcome LowerMatrixLoadShared(Context& ctx) {
    u32 address = ctx.Reg(24);
    const bool transpose = ctx.insn.Bits(78, 1);
    const u32 mode = ctx.insn.words[2] & ~0x08004000U;
    const u32 matrices = mode == 0x100 ? 2U : 4U;
    const bool uniform_offset = ctx.insn.Bits(91, 1);
    if (ctx.native_predicate != 7 || (mode != 0x100 && mode != 0x200) ||
        (!uniform_offset && ctx.insn.Bits(32, 8)) ||
        (ctx.dest & (matrices - 1)) || ctx.dest + matrices > ctx.program.reserved_register)
        return ctx.Fail("native shared matrix load mode");
    if (uniform_offset) {
        const u32 offset = ctx.UniformRegister(ctx.insn.Bits(32, 8));
        if (offset == ~0U) return ctx.Fail("native shared matrix uniform offset");
        ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchD | (u64{address} << 8) | (u64{offset} << 20));
        address = ScratchD;
    }
    ctx.Emit(MaxwellOp::S2R | ctx.predicate | ExtendedScratch4);
    ctx.Emit(MaxwellOp::ShrImmediate | ctx.predicate | ExtendedScratch5 | (u64{ExtendedScratch4} << 8) | (u64{2} << 20));
    ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ExtendedScratch6 | (u64{ExtendedScratch4} << 8) | (u64{3} << 20));
    ctx.Emit(MaxwellOp::ShlImmediate | ctx.predicate | ExtendedScratch6 | (u64{ExtendedScratch6} << 8) | (u64{2} << 20));
    for (u32 matrix = 0; matrix < matrices; ++matrix) {
        ctx.MovImm(ScratchE, matrix * 8);
        ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ExtendedScratch7 | (u64{ExtendedScratch5} << 8) | (u64{ScratchE} << 20));
        ctx.Emit(MaxwellOp::Shfl | ctx.predicate | ExtendedScratch8 | (u64{address} << 8) |
             (u64{ExtendedScratch7} << 20) | (u64{1} << 29) | (u64{0x1f} << 34) | (u64{7} << 48));
        ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ExtendedScratch8 | (u64{ExtendedScratch8} << 8) | (u64{ExtendedScratch6} << 20));
        ctx.Emit(MaxwellOp::Lds | ctx.predicate | (ExtendedScratch0 + matrix) | (u64{ExtendedScratch8} << 8) |
             (u64{ctx.insn.Bits(40, 24)} << 20) | (u64{4} << 48));
    }
    if (transpose)
        for (u32 matrix = 0; matrix < matrices; ++matrix)
            ctx.TransposeMatrix(ExtendedScratch0 + matrix, ExtendedScratch0 + matrix);
    for (u32 matrix = 0; matrix < matrices; ++matrix)
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | (ctx.dest + matrix) |
             (u64{ExtendedScratch0 + matrix} << 20) | (u64{15} << 39));
    return Outcome::Lowered;
}

/// 0x23c: HMMA.1688/.16816.F16, rounding after each eight-product step.
inline Outcome LowerHalfMatrixMultiplyAdd(Context& ctx) {
    const u32 a = ctx.Reg(24), b = ctx.Reg(32), c = ctx.Reg(64);
    const u32 mode = ctx.insn.words[2] & ~0xffU;
    const u32 depth = mode == 0 ? 8U : 16U;
    const u32 a_count = depth / 4, b_count = depth / 8;
    if ((mode != 0 && mode != 0x800) || (ctx.insn.words[1] & ~0xffU) ||
        (ctx.dest & 1) || ctx.dest + 2 > ctx.program.reserved_register || (a & (a_count - 1)) || a + a_count > ctx.program.reserved_register ||
        (b & (b_count - 1)) || b + b_count > ctx.program.reserved_register || (c != 255 && ((c & 1) || c + 2 > ctx.program.reserved_register)))
        return ctx.Fail("native half matrix multiply mode");
    if (ctx.native_predicate == 7) {
        // Adapted from Eglantine 78743f3: internal pseudo-op, not a Maxwell ISA instruction. One shared
        // software loop per program avoids expanding every HMMA into hundreds of instructions. A guarded
        // HMMA retains the inline path: the shared shuffle function requires converged participating lanes.
        ctx.Emit(MaxwellOp::TensorMulAdd | ctx.predicate | ctx.dest | (u64{a} << 8) | (u64{b} << 20) |
             (u64{c} << 39) | (u64{1} << 48) | (u64{depth == 8} << 49));
        return Outcome::Lowered;
    }
    const auto add = [&](u32 target, u32 lhs, u32 rhs) {
        ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | target | (u64{lhs} << 8) | (u64{rhs} << 20));
    };
    const auto shuffle = [&](u32 target, u32 source, u32 lane) {
        ctx.Emit(MaxwellOp::Shfl | ctx.predicate | target | (u64{source} << 8) |
             (u64{lane} << 20) | (u64{1} << 29) | (u64{0x1f} << 34) | (u64{7} << 48));
    };
    const auto round_half = [&](u32 reg) {
        ctx.Emit(MaxwellOp::F2FRegister | ctx.predicate | reg | (u64{1} << 8) |
             (u64{2} << 10) | (u64{reg} << 20));
    };
    const auto fma = [&](u32 target, u32 lhs, u32 rhs) {
        ctx.Emit(MaxwellOp::FFmaRegister | ctx.predicate | target | (u64{lhs} << 8) |
             (u64{rhs} << 20) | (u64{target} << 39));
    };
    for (u32 row = 0; row < 2; ++row) {
        for (u32 col = 0; col < 2; ++col) {
            ctx.ExtractHalf({c == 255 ? 255 : c + row, 0, false, false}, col, ExtendedScratch0 + row * 2 + col);
        }
    }
    ctx.Emit(MaxwellOp::S2R | ctx.predicate | ScratchA);
    ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchB | (u64{ScratchA} << 8) | (u64{0x1c} << 20));
    ctx.Emit(MaxwellOp::Lop32Immediate | ctx.predicate | ScratchC | (u64{ScratchA} << 8) | (u64{3} << 20));
    ctx.Emit(MaxwellOp::ShlImmediate | ctx.predicate | ScratchC | (u64{ScratchC} << 8) | (u64{3} << 20));
    for (u32 pair = 0; pair < depth / 2; ++pair) {
        ctx.MovImm(ScratchD, pair & 3);
        add(ScratchE, ScratchC, ScratchD);
        add(ScratchD, ScratchB, ScratchD);
        shuffle(ExtendedScratch4, a + (pair >= 4 ? 2 : 0), ScratchD);
        shuffle(ExtendedScratch5, a + (pair >= 4 ? 3 : 1), ScratchD);
        shuffle(ExtendedScratch6, b + pair / 4, ScratchE);
        ctx.MovImm(ScratchD, 4);
        add(ScratchE, ScratchE, ScratchD);
        shuffle(ExtendedScratch7, b + pair / 4, ScratchE);
        for (u32 half = 0; half < 2; ++half) {
            ctx.ExtractHalf({ExtendedScratch6, 0, false, false}, half, ScratchD);
            ctx.ExtractHalf({ExtendedScratch7, 0, false, false}, half, ScratchE);
            for (u32 row = 0; row < 2; ++row) {
                ctx.ExtractHalf({ExtendedScratch4 + row, 0, false, false}, half, ScratchA);
                fma(ExtendedScratch0 + row * 2, ScratchA, ScratchD);
                fma(ExtendedScratch1 + row * 2, ScratchA, ScratchE);
            }
        }
        if ((pair & 3) == 3) {
            for (u32 reg = ExtendedScratch0; reg < ExtendedScratch4; ++reg) {
                round_half(reg);
                if (pair + 1 < depth / 2) ctx.ExtractHalf({reg, 2, false, false}, 0, reg);
            }
        }
    }
    for (u32 row = 0; row < 2; ++row) {
        ctx.Emit(MaxwellOp::IScaddRegister | ctx.predicate | (ctx.dest + row) |
             (u64{ExtendedScratch1 + row * 2} << 8) | (u64{ExtendedScratch0 + row * 2} << 20) | (u64{16} << 39));
    }
    return Outcome::Lowered;
}

/// LDSM loads 2 registers with bits 72-73 == 1, else 4; HMMA reads A as 4 registers with bit 75, else 2, and B as 2
/// with bit 75, else 1.
inline u32 MatrixLoadCount(const Instruction& insn) {
    return insn.Bits(72, 2) == 1 ? 2 : 4;
}
inline u32 MatrixACount(const Instruction& insn) {
    return insn.Bits(75, 1) ? 4 : 2;
}
inline u32 MatrixBCount(const Instruction& insn) {
    return insn.Bits(75, 1) ? 2 : 1;
}
// Register operands (lowering/operands.h), as the register shadowing had them.
inline constexpr RegisterOperand MatrixLoadRegisters[]{Dst(16, &MatrixLoadCount), Src(24)};
inline constexpr RegisterOperand MatrixMultiplyRegisters[]{Dst(16, 2), Src(24, &MatrixACount), Src(32, &MatrixBCount), Src(64, 2)};

// MOVM writes Rd and reads Ra.
inline constexpr RegisterOperand MatrixTransposeRegisters[]{Dst(16), Src(24)};

inline constexpr std::array MatrixHandlers{
    HandlerEntry{.opcode = 0x23a, .handler = &LowerMatrixTranspose, .registers = Declare(MatrixTransposeRegisters)},
    HandlerEntry{.opcode = 0x83b, .handler = &LowerMatrixLoadShared, .registers = Declare(MatrixLoadRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x23c, .handler = &LowerHalfMatrixMultiplyAdd, .registers = Declare(MatrixMultiplyRegisters, Shadow::Borrow)},
};

} // namespace Shader::Ampere::Lowering

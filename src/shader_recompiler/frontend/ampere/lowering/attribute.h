// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The attribute, geometry and system value family of the native lowering (native-shader-gaps.md S16.2, S16.10, run
// C): ALD (0x321) and AST (0x322), IPA (0x326, 0x526), the geometry forms from Eglantine (c31a22ebe6, 45bd8157e4):
// OUT (0x324, 0x924), LEPC (0x34e), the exit stub (0x357, 0x957) and ISBERD/ISBEWR (0x923, 0x927); CSMTEST (0x80d),
// S2R and S2UR (0x919, 0x9c3) and CS2R (0x805). One function per form of the switch of LowerToMaxwellPass, the body
// moved as it was; reached through lowering/dispatch.h. The geometry forms are refused unless Program::geometry.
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

/// 0x321, 0x322: ALD AST
inline Outcome LowerAttributeLoadStore(Context& ctx) {
    if (ctx.insn.Bits(76, 2) || ctx.insn.Bits(79, 1)) return ctx.Fail("native indexed/patch attribute access");
    const u32 address = ctx.insn.Bits(40, 10);
    const u32 components = ctx.insn.Bits(74, 2) + 1;
    if (address % 4 || address + components * 4 > 0x400 || ctx.insn.Bits(24, 8) != 255) {
        return ctx.Fail("native attribute address or indexing");
    }
    const u32 value_reg = ctx.opcode == 0x321 ? static_cast<u32>(ctx.dest) : ctx.Reg(32);
    if (value_reg + components > ctx.program.reserved_register && !(ctx.opcode == 0x322 && value_reg == 255))
        return ctx.Fail("native attribute register range");
    const u32 vertex = ctx.opcode == 0x321 ? ctx.Reg(32) : ctx.Reg(64);
    if (ctx.opcode == 0x322 && value_reg == 255 && components > 1) { // [merge-ast-rz]
        // Maxwell increments a vector store's source register, which would wrap RZ.
        // Preserve the native all-zero vector by emitting scalar RZ stores instead.
        for (u32 component = 0; component < components; ++component) {
            ctx.Emit(MaxwellOp::Ast | ctx.predicate | 255 | (u64{255} << 8) |
                 (u64{address + component * 4} << 20) | (u64{vertex} << 39));
        }
        return Outcome::Lowered;
    }
    const u64 translated = (ctx.opcode == 0x321 ? MaxwellOp::Ald : MaxwellOp::Ast) |
        ctx.predicate | value_reg | (u64{255} << 8) | (u64{address} << 20) |
        (u64{vertex} << 39) | (u64{components - 1} << 47);
    ctx.program.result.instructions.push_back(translated);
    return Outcome::Lowered;
}

/// 0x326: IPA.PASS / CONSTANT; Eglantine 78743f3 field layout, with centroid retained through IR.
inline Outcome LowerInterpolate(Context& ctx) {
    // Sample offset/sample-index forms need operands we do not lower; keep them refused.
    if (ctx.insn.Bits(32, 8) != 255 || ctx.insn.Bits(76, 2) > 1 || ctx.insn.Bits(79, 1) ||
        ctx.insn.Bits(81, 3) != 7) return ctx.Fail("native IPA interpolation mode");
    ctx.Emit(ctx.Base(MaxwellOp::Ipa) | (u64{255} << 8) | (u64{255} << 20) |
         (u64{ctx.insn.Bits(64, 8)} << 30) | (u64{ctx.insn.Bits(76, 2)} << 52) | (u64{ctx.insn.Bits(78, 1)} << 55));
    return Outcome::Lowered;
}

/// 0x526: IPA with a uniform byte offset into the attribute array.
inline Outcome LowerInterpolateUniformOffset(Context& ctx) {
    const u32 index_reg = ctx.UniformRegister(ctx.insn.Bits(24, 8));
    if (index_reg == ~0U || ctx.insn.words[1] != 255 ||
        (ctx.insn.words[2] & ~0x40ffU) != 0x080e0000)
        return ctx.Fail("native uniform indexed interpolation mode");
    ctx.MovImm(ScratchC, ctx.insn.Bits(64, 8) * 4);
    ctx.Emit(MaxwellOp::IAddRegister | ctx.predicate | ScratchA | (u64{index_reg} << 8) | (u64{ScratchC} << 20));
    ctx.Emit(ctx.Base(MaxwellOp::Ipa) | (u64{ScratchA} << 8) | (u64{255} << 20) |
         (u64{ctx.insn.Bits(64, 8)} << 30) | (u64{1} << 38) | (u64{ctx.insn.Bits(78, 1)} << 55));
    return Outcome::Lowered;
}

/// 0x324, 0x924: OUT: geometry output (register or immediate stream).
inline Outcome LowerGeometryOutput(Context& ctx) {
    if (!ctx.program.geometry) return ctx.Fail("unsupported native opcode");
    // Ampere: Rd 16-23 (the new output handle), Ra 24-31 (the old one), the stream in Rb
    // 32-39 or the immediate 32-63; 78-79 emit (1), cut (2) or both, 0 is OUTFINAL.
    // Maxwell OUT: Rd 0-7, Ra 8-15, stream Rb 20-27 or imm20 20-38, emit 39, cut 40. The
    // host keeps no output handle, so OUTFINAL only passes the handle through.
    const u32 type = ctx.insn.Bits(78, 2);
    if (ctx.insn.Bits(80, 12) || ctx.insn.Bits(64, 14)) return ctx.Fail("native OUT mode");
    const u32 a = ctx.Reg(24);
    if (type == 0) {
        if (ctx.dest != 255) ctx.Emit(ctx.Base(MaxwellOp::MovRegister) | (u64{15} << 39) | (u64{a} << 20));
        return Outcome::Lowered;
    }
    if (ctx.opcode == 0x324) {
        ctx.Emit(ctx.Base(MaxwellOp::OutRegister) | (u64{a} << 8) | (u64{ctx.Reg(32)} << 20) |
             (u64{type} << 39));
    } else {
        if (ctx.insn.words[1] >= (1U << 19)) return ctx.Fail("native OUT stream immediate");
        ctx.Emit(ctx.Base(MaxwellOp::OutImmediate) | (u64{a} << 8) | (u64{ctx.insn.words[1]} << 20) |
             (u64{type} << 39));
    }
    return Outcome::Lowered;
}

/// 0x34e: LEPC: load this native instruction's address as a register pair.
inline Outcome LowerLoadProgramCounter(Context& ctx) {
    if (!ctx.program.geometry) return ctx.Fail("unsupported native opcode");
    if (ctx.insn.Bits(24, 8) || ctx.insn.words[1] || ctx.insn.words[2] || ctx.dest == 254 ||
        ctx.native_predicate != 7)
        return ctx.Fail("native program counter load mode");
    if (ctx.dest == 255) return Outcome::Lowered;
    const u64 address = ctx.program.native_code_address + u64{ctx.index} * sizeof(Instruction);
    ctx.MovImm(static_cast<u32>(ctx.dest), static_cast<u32>(address));
    ctx.MovImm(static_cast<u32>(ctx.dest) + 1, static_cast<u32>(address >> 32));
    return Outcome::Lowered;
}

/// 0x357: Set the native geometry exit stub; host geometry invocations need no stub.
inline Outcome LowerGeometryExitStubSet(Context& ctx) {
    if (!ctx.program.geometry) return ctx.Fail("unsupported native opcode");
    if (ctx.insn.Bits(16, 8) || ctx.insn.words[1] || ctx.insn.words[2] || ctx.native_predicate != 7)
        return ctx.Fail("native geometry exit setup mode");
    return Outcome::Lowered;
}

/// 0x957: Finish the geometry exit stub; the shader's own EXIT follows.
inline Outcome LowerGeometryExitStubFinish(Context& ctx) {
    if (!ctx.program.geometry) return ctx.Fail("unsupported native opcode");
    ctx.Emit(MaxwellOp::Nop | ctx.predicate); // NOP
    return Outcome::Lowered;
}

/// 0x923, 0x927: ISBERD ISBEWR
inline Outcome LowerInternalStageBuffer(Context& ctx) {
    if (ctx.program.geometry) {
        // A vertex's stage buffer entry, which only ALD reads. Ra passes through, as Maxwell's ISBERD does.
        if (ctx.opcode != 0x923 || ctx.insn.Bits(75, 5) || ctx.insn.Bits(40, 24))
            return ctx.Fail("native geometry ISBERD mode");
        if (ctx.dest != 255) {
            ctx.Emit(ctx.Base(MaxwellOp::MovRegister) | (u64{15} << 39) | (u64{ctx.Reg(24)} << 20));
        }
        return Outcome::Lowered;
    }
    // B4 (docs/native-shader-gaps.md S15.37; encoding as Frizti/Fritchii fritchii-v5.8.4 4f5c531 reads it):
    // the stage buffer of task and mesh programs. Ampere: Ra 24-31, offset 40-63, ISBERD dest 16-23, ISBEWR
    // data 32-39; 75 = .32 (else U8), 76-77 = 3 .ATTR (0 the map region), 78 = .SKEW, 79 = .O (output buffer).
    // Kept as a pseudo instruction (Maxwell 0xefc0, free there) that the frontend reads for the task and mesh
    // stages only and refuses in any other: data/dest 0-7, Ra 8-15, offset 20-43, .32 44, .ATTR 45, .SKEW 46,
    // .O 47, write 48.
    const bool write = ctx.opcode == 0x927;
    const u32 region = ctx.insn.Bits(76, 2);
    const bool output = ctx.insn.Bits(79, 1) != 0;
    if ((ctx.insn.words[2] & ~0xf800U) != 0 || (region != 0 && region != 3) || (write && !output) ||
        (!write && region != 3) || (!write && ctx.dest == 255))
        return ctx.Fail("native stage buffer access mode");
    ctx.Emit(MaxwellOp::IsbeNx2 | ctx.predicate | (write ? u64{ctx.Reg(32)} : u64{ctx.dest}) |
         (u64{ctx.Reg(24)} << 8) | (u64{ctx.insn.Bits(40, 24)} << 20) |
         (u64{ctx.insn.Bits(75, 1)} << 44) | (u64{region == 3} << 45) |
         (u64{ctx.insn.Bits(78, 1)} << 46) | (u64{output} << 47) | (u64{write} << 48));
    return Outcome::Lowered;
}

/// 0x925: PIXLD.MY_INDEX Rd -> Maxwell PIXLD.MY_INDEX (SampleId).
inline Outcome LowerPixelLoad(Context& ctx) {
    if (ctx.insn.Bits(24, 8) || ctx.insn.words[1] || ctx.insn.words[2] != 0x000ec000U)
        return ctx.Fail("native pixel load mode");
    ctx.Emit(MaxwellOp::Pixld | ctx.predicate | ctx.dest | (u64{255} << 8) | (u64{5} << 31) |
         (u64{7} << 45));
    return Outcome::Lowered;
}

/// 0x80d: CSMTEST (a test of shading-mode state): outputs are taken as false.
inline Outcome LowerShadingModeTest(Context& ctx) {
    // DECLARED CONCESSION (AGENTS 4), grade hypothesis, shared with the reference forks (Eglantine, Lichii): Kirby Air
    // Riders runs "CSMTEST P0" followed by "@P0 EXIT" (11cc243400@100, 11cc5fc300@430), and Eden models no coarse or
    // variable shading state, so the test is taken as false and the shader never leaves there. Neither NAK nor the
    // ISA table documents the instruction, so nothing here proves it. With PT in both output fields the instruction
    // writes nothing and a NOP is exact. Any other field (input predicate, operand bits in 16-31) stays refused.
    const u32 first = ctx.insn.Bits(81, 3), second = ctx.insn.Bits(84, 3);
    // Bits 64-80 select the test; only the two selector values the captures show (0x0000 with both outputs PT,
    // 0x6000 with P0) are accepted, the operand word (32-63) does not matter once the result is a constant.
    const u32 selector = ctx.insn.words[2] & 0x1ffffU;
    if (ctx.insn.Bits(16, 16) || ctx.insn.Bits(87, 4) != 7 || (selector != 0 && selector != 0x6000))
        return ctx.Fail("native CSM test mode");
    bool live = false;
    // Every PSETP runs under the instruction's own guard. A write to the guard's predicate must therefore come last,
    // or the next write would no longer run (S12-B1): both outputs are false whenever the guard passed. The guard
    // seen by Maxwell is bits 16-18 of `predicate` (a uniform guard is carried by P6).
    const u32 guard = static_cast<u32>((ctx.predicate >> 16) & 7);
    const std::array<u32, 2> ordered = (first == guard) ? std::array<u32, 2>{second, first}
                                                        : std::array<u32, 2>{first, second};
    for (size_t i = 0; i < ordered.size(); ++i) {
        const u32 target = ordered[i];
        if (target == 7 || (i == 1 && target == ordered[0])) continue; // PT is not written; a repeat adds nothing
        live = true;
        ctx.Emit(MaxwellOp::PSetp | ctx.predicate | (u64{target} << 3) | 7 | (u64{7} << 12) |
             (u64{1} << 15) | (u64{7} << 29) | (u64{7} << 39)); // PSETP: P(target) = false
    }
    if (!live) ctx.Emit(MaxwellOp::Nop | ctx.predicate); // NOP
    return Outcome::Lowered;
}

/// 0x919, 0x9c3: S2R / S2UR: special registers the Maxwell S2R handles.
inline Outcome LowerSpecialRegister(Context& ctx) {
    // Same numbering as Maxwell (list from Eglantine): lane id (0), invocation id/info,
    // Y direction, thread kill (17-19, 29; Donkey Kong Bananza's geometry programs read
    // invocation info), W scale factors (30-31), thread and workgroup ids, lane masks.
    const u32 special = ctx.insn.Bits(72, 8);
    if (special == 132 && !ctx.insn.words[1] && ctx.insn.words[2] == (special << 8)) {
        // SR_VARIABLE_RATE: without variable-rate shading every fragment is 1x1, its width
        // and height in bytes 1 and 2.
        const u32 target = ctx.opcode == 0x9c3 ? ctx.UniformRegister(static_cast<u32>(ctx.dest)) : static_cast<u32>(ctx.dest);
        if (target == ~0U) return ctx.Fail("native uniform special destination");
        ctx.MovImm(target, 0x00010100);
        return Outcome::Lowered;
    }
    if (ctx.insn.words[1] || ctx.insn.words[2] != (special << 8) ||
        (special != 0 && (special < 17 || special > 19) && (special < 29 || special > 35) &&
         special != 37 && special != 38 && special != 39 &&
         special != 56 && special != 57 && special != 58 && special != 59 && special != 60))
        return ctx.Fail("native special register");
    const u32 target = ctx.opcode == 0x9c3 ? ctx.UniformRegister(static_cast<u32>(ctx.dest)) : static_cast<u32>(ctx.dest);
    if (target == ~0U) return ctx.Fail("native uniform special destination");
    ctx.Emit(MaxwellOp::S2R | ctx.predicate | target | (u64{special} << 20));
    return Outcome::Lowered;
}

/// 0x805: CS2R SRZ
inline Outcome LowerSpecialRegisterPair(Context& ctx) {
    if (ctx.insn.Bits(72, 8) != 255 || !ctx.insn.Bits(80, 1) || ctx.dest + 2 > ctx.program.reserved_register) return ctx.Fail("native special-register read");
    ctx.MovImm(static_cast<u32>(ctx.dest), 0);
    ctx.MovImm(static_cast<u32>(ctx.dest) + 1, 0);
    return Outcome::Lowered;
}

/// ALD and AST move 1 to 4 consecutive components (bits 74-75).
inline u32 AttributeComponents(const Instruction& insn) {
    return insn.Bits(74, 2) + 1;
}
// Register operands (lowering/operands.h), as the register shadowing had them. S2R (00c87919: R200 = SR 0): the destination
// is its only register.
inline constexpr RegisterOperand SpecialRegisterRegisters[]{Dst(16)};
// ALD: Rd.. (1 to 4 components, bits 74-75), Ra (must stay RZ), Rb the vertex; AST (S15 A2): Rb data (1 to 4
// components) at 32, Ra (RZ) at 24, the vertex at 64, as the lowering reads them.
inline constexpr RegisterOperand AttributeLoadRegisters[]{Dst(16, &AttributeComponents), Src(24), Src(32)};
inline constexpr RegisterOperand AttributeStoreRegisters[]{Src(32, &AttributeComponents), Src(24), Src(64)};
// M15 (docs/native-shader-gaps.md S16.20; Frizti/Fritchii b328477840 and fritchii-v5.8.4 4f5c531): the stage buffer of
// task and mesh programs. ISBERD reads into Rd from [Ra + offset]; ISBEWR stores its data register (32) to [Ra + offset].
// The form passes these fields to the 0xefc0 pseudo instruction after the rewrite, so the borrowed registers are read.
inline constexpr RegisterOperand StageBufferReadRegisters[]{Dst(16), Src(24)};
inline constexpr RegisterOperand StageBufferWriteRegisters[]{Src(24), Src(32)};

// IPA writes Rd (its 64-71 is the attribute index; 0x326 requires Rb = RZ and 0x526 reads a uniform offset); OUT writes
// the new handle and reads the old one at 24 and the stream at 32 in the register form; LEPC writes a pair; CS2R writes
// a pair (a form check keeps it below the reserve). The geometry exit stub, CSMTEST and S2UR name no vector register.
inline constexpr RegisterOperand InterpolateRegisters[]{Dst(16)};
inline constexpr RegisterOperand GeometryOutputRegisters[]{Dst(16), Src(24), Src(32)};
inline constexpr RegisterOperand GeometryOutputImmediateRegisters[]{Dst(16), Src(24)};
inline constexpr RegisterOperand RegisterPairDestinationRegisters[]{Dst(16, 2)};

inline constexpr std::array AttributeHandlers{
    HandlerEntry{.opcode = 0x321, .handler = &LowerAttributeLoadStore, .registers = Declare(AttributeLoadRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x322, .handler = &LowerAttributeLoadStore, .registers = Declare(AttributeStoreRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x326, .handler = &LowerInterpolate, .registers = Declare(InterpolateRegisters)},
    // No ISA row (S16.13). Rd and the uniform index (0-31), the base register field (32-39, which the form requires to be
    // RZ) and the attribute, bit 78 and mode that LowerInterpolateUniformOffset copies or compares (64-71, 78, 81-83, 91).
    HandlerEntry{.opcode = 0x526, .handler = &LowerInterpolateUniformOffset,
                 .own = {{0xffffffffU, 0x000000ffU, 0x080e40ffU, 0xfffffe00U}, "IPA.UR (no ISA row)"}, .registers = Declare(InterpolateRegisters)},
    HandlerEntry{.opcode = 0x324, .handler = &LowerGeometryOutput, .registers = Declare(GeometryOutputRegisters)},
    HandlerEntry{.opcode = 0x924, .handler = &LowerGeometryOutput, .registers = Declare(GeometryOutputImmediateRegisters)},
    // No ISA row (S16.13): LEPC writes Rd (16-23) and nothing else may be set, as LowerLoadProgramCounter requires.
    HandlerEntry{.opcode = 0x34e, .handler = &LowerLoadProgramCounter,
                 .own = {{0x00ffffffU, 0, 0, 0xfffffe00U}, "LEPC (no ISA row)"}, .registers = Declare(RegisterPairDestinationRegisters)},
    // No ISA row (S16.13): the geometry exit stub pair. 0x357 names a register in 24-31 (the Eglantine words carry R3)
    // and requires 16-23 and 32-95 clear; 0x957, which its form never checked (S16.9 M4), takes the same mask.
    HandlerEntry{.opcode = 0x357, .handler = &LowerGeometryExitStubSet,
                 .own = {{0xff00ffffU, 0, 0, 0xfffffe00U}, "geometry exit setup (no ISA row)"}, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x957, .handler = &LowerGeometryExitStubFinish,
                 .own = {{0xff00ffffU, 0, 0, 0xfffffe00U}, "geometry exit finish (no ISA row)"}, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x923, .handler = &LowerInternalStageBuffer, .registers = Declare(StageBufferReadRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x925, .handler = &LowerPixelLoad, .registers = Declare(InterpolateRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x927, .handler = &LowerInternalStageBuffer, .registers = Declare(StageBufferWriteRegisters, Shadow::Borrow)},
    // No ISA row (S16.13; the only one the zip holds, 4 instances in Kirby Air Riders): the operand word (32-63), which
    // LowerShadingModeTest says does not matter, the two selector bits it accepts (77-78), the outputs (81-86) and the
    // input predicate (87-90). Rd/Ra (16-31) and every other selector bit stay refused, by the form or by this mask.
    HandlerEntry{.opcode = 0x80d, .handler = &LowerShadingModeTest,
                 .own = {{0x0000ffffU, 0xffffffffU, 0x07fe6000U, 0xfffffe00U}, "CSMTEST (no ISA row)"}, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x919, .handler = &LowerSpecialRegister, .registers = Declare(SpecialRegisterRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0x9c3, .handler = &LowerSpecialRegister, .registers = NoRegisters},
    HandlerEntry{.opcode = 0x805, .handler = &LowerSpecialRegisterPair, .registers = Declare(RegisterPairDestinationRegisters, Shadow::Borrow)},
};

} // namespace Shader::Ampere::Lowering

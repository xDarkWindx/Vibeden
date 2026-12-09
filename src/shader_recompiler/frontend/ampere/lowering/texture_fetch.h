// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The texture fetch, gather, query and surface family of the native lowering (native-shader-gaps.md S16.2, S16.10,
// run C): TLD4 (0xb63, and 0xf63 with a uniform handle), TLD (0xb66, and 0xf66 with a uniform handle), TXQ (0x370,
// 0xb6f), TMML (0xb69), SULD (0xb97) and SUST (0xb9b). One function per form of the switch of LowerToMaxwellPass, the
// body moved as it was (case-local lambdas stay local); reached through lowering/dispatch.h. The samples are in
// lowering/texture_sample.h.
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

/// 0xb63: TLD4.SCR.2D, selected gathered values packed across two outputs.
inline Outcome LowerTextureGather(Context& ctx) {
    const u32 binding = ctx.insn.Bits(54, 5), offset = ctx.insn.Bits(40, 14);
    const u32 second = ctx.Reg(64), mask = ctx.insn.Bits(72, 4);
    const u32 count = static_cast<u32>(std::popcount(mask));
    if (ctx.insn.Bits(61, 3) == 5 && !ctx.insn.Bits(59, 1) && ctx.insn.Bits(60, 1) && mask && !ctx.insn.Bits(76, 5) && // [merge-tld4-array]
        ctx.insn.Bits(81, 3) == 7 && !ctx.insn.Bits(89, 1) && !ctx.insn.Bits(91, 1) &&
        binding < 18 && offset <= 0x1fff &&
        (second != 255 ? count >= 3 : count <= 2) && ctx.dest + 1 < ctx.program.reserved_register &&
        (count == 1 || !(ctx.dest & 1)) &&
        (second == 255 || ((count < 4 || !(second & 1)) && second + 1 < ctx.program.reserved_register)) &&
        ctx.Reg(24) + 1 < ctx.program.reserved_register && ctx.Reg(32) < ctx.program.reserved_register) {
        // Array gather: coordinates are packed from R250 as {array, x, y}; the components
        // come back packed from R250 in mask order.
        if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding)
            return ctx.Fail("native texture descriptor buffer conflict");
        ctx.program.result.required_texture_buffer = binding;
        const auto copy = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
        };
        copy(ScratchA, ctx.Reg(24));
        copy(ScratchB, ctx.Reg(24) + 1);
        copy(ScratchC, ctx.Reg(32));
        ctx.Emit(MaxwellOp::Tld4 | (u64{ctx.insn.Bits(87, 2)} << 56) | ctx.predicate | ScratchA |
             (u64{ScratchA} << 8) | (u64{3} << 28) | (u64{mask} << 31) | (u64{offset} << 36) |
             (u64{ctx.insn.Bits(90, 1)} << 49) | (u64{7} << 51));
        for (u32 component = 0; component < count; ++component)
            copy(component < 2 ? static_cast<u32>(ctx.dest) + component : second + component - 2,
                 ScratchA + component);
        return Outcome::Lowered;
    }
    if (ctx.insn.Bits(76, 4) && !ctx.insn.Bits(80, 1)) {
        // Gather with texel offsets (bits 76-77: 1 one packed offset word, 2 per-pixel offsets in two words),
        // a depth reference (bit 78) or half results (bit 79), 2D or 2D array. Ra holds the coordinates
        // (the array index first); with offsets or a reference Rb holds those after them, otherwise the
        // coordinate list splits evenly across Ra and Rb. Maxwell TLD4 takes the same lists.
        const bool array_gather = ctx.insn.Bits(61, 3) == 5;
        const u32 offset_mode = ctx.insn.Bits(76, 2);
        const bool depth = ctx.insn.Bits(78, 1) != 0, half_results = ctx.insn.Bits(79, 1) != 0;
        const u32 coordinates = array_gather ? 3U : 2U;
        const u32 meta = (offset_mode == 1 ? 1U : offset_mode == 2 ? 2U : 0U) + (depth ? 1U : 0U);
        const u32 in_a = meta ? coordinates : (coordinates + 1) / 2;
        const u32 in_b = meta ? meta : coordinates - in_a;
        const u32 source_a = ctx.Reg(24), source_b = ctx.Reg(32);
        // R246..R253 are lowering scratch: every register this form names has to sit below them.
        const u32 scratch = ExtendedScratch6;
        if ((ctx.insn.Bits(61, 3) != 1 && !array_gather) || offset_mode == 3 || (half_results && array_gather) ||
            ctx.insn.Bits(59, 1) || !ctx.insn.Bits(60, 1) || ctx.insn.Bits(81, 3) != 7 || ctx.insn.Bits(89, 1) ||
            ctx.insn.Bits(91, 1) || !mask || binding >= 18 || offset > 0x1fff ||
            (offset_mode && source_b == 255) ||
            (source_a != 255 && source_a + in_a > std::min(scratch, ctx.program.reserved_register)) ||
            (source_b != 255 && source_b + in_b > std::min(scratch, ctx.program.reserved_register)) ||
            (ctx.dest != 255 && ctx.dest + count > scratch) || (second != 255 && second + (count > 2 ? count - 2 : 0) > scratch) ||
            (half_results && (ctx.dest == 255 || (second == 255 && count > 2))))
            return ctx.Fail("native texture gather mode");
        if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding)
            return ctx.Fail("native texture descriptor buffer conflict");
        ctx.program.result.required_texture_buffer = binding;
        const auto element = [](u32 base, u32 delta) { return base == 255 ? 255U : base + delta; };
        const auto copy = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
        };
        for (u32 i = 0; i < coordinates; ++i)
            copy(ScratchA + i, i < in_a ? element(source_a, i) : element(source_b, i - in_a));
        for (u32 i = 0; i < meta; ++i) copy(ExtendedScratch6 + i, element(source_b, i));
        ctx.Emit(MaxwellOp::Tld4 | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
             (u64{meta ? ExtendedScratch6 : 255U} << 20) | (u64{array_gather ? 3U : 2U} << 28) | (u64{mask} << 31) |
             (u64{offset} << 36) | (u64{ctx.insn.Bits(90, 1)} << 49) | (u64{depth} << 50) | (u64{7} << 51) |
             (u64{offset_mode} << 54) | (u64{ctx.insn.Bits(87, 2)} << 56));
        if (half_results) {
            // Pairs of components as halves, the second value in the high half (F2F twice, then ISCADD).
            const auto pack = [&](u32 target, u32 low, u32 high) {
                ctx.Emit(MaxwellOp::F2FRegister | ctx.predicate | ExtendedScratch6 | (u64{1} << 8) | (u64{2} << 10) | (u64{low} << 20));
                ctx.Emit(MaxwellOp::F2FRegister | ctx.predicate | ExtendedScratch7 | (u64{1} << 8) | (u64{2} << 10) | (u64{high} << 20));
                ctx.Emit(MaxwellOp::IScaddRegister | ctx.predicate | target | (u64{ExtendedScratch7} << 8) | (u64{ExtendedScratch6} << 20) | (u64{16} << 39));
            };
            pack(static_cast<u32>(ctx.dest), ScratchA, count > 1 ? ScratchB : 255U);
            if (count > 2) pack(second, ScratchC, count > 3 ? ScratchD : 255U);
            return Outcome::Lowered;
        }
        for (u32 component = 0; component < count; ++component) {
            const u32 target = (second == 255 || component < 2) ? element(static_cast<u32>(ctx.dest), component) : second + component - 2;
            if (target != 255) copy(target, ScratchA + component);
        }
        return Outcome::Lowered;
    }
    if (ctx.insn.Bits(59, 1) || !ctx.insn.Bits(60, 1) || ctx.insn.Bits(61, 3) != 1 ||
        !mask || ctx.insn.Bits(76, 5) || ctx.insn.Bits(81, 3) != 7 ||
        ctx.insn.Bits(89, 1) || ctx.insn.Bits(91, 1) || binding >= 18 || offset > 0x1fff ||
        (ctx.Reg(24) >= ctx.program.reserved_register && ctx.Reg(24) != 255) ||
        (ctx.Reg(32) >= ctx.program.reserved_register && ctx.Reg(32) != 255) ||
        ctx.dest >= ctx.program.reserved_register || (count > 1 && ((ctx.dest & 1) || ctx.dest + 1 >= ctx.program.reserved_register)) ||
        (count > 2 && second >= ctx.program.reserved_register) ||
        (count == 4 && ((second & 1) || second + 1 >= ctx.program.reserved_register)))
        return ctx.Fail("native texture gather mode");
    if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding)
        return ctx.Fail("native texture descriptor buffer conflict");
    ctx.program.result.required_texture_buffer = binding;
    ctx.Emit(MaxwellOp::Tld4S | ctx.predicate | (mask == 15 ? ctx.dest : ScratchA) |
         (u64{ctx.Reg(24)} << 8) | (u64{ctx.Reg(32)} << 20) |
         (u64{mask == 15 ? second : ScratchC} << 28) | (u64{offset} << 36) |
         (u64{ctx.insn.Bits(90, 1)} << 49) | (u64{ctx.insn.Bits(87, 2)} << 52));
    if (mask != 15) {
        u32 packed{};
        for (u32 component = 0; component < 4; ++component) {
            if (!(mask & (1U << component))) continue;
            const u32 target = packed < 2 ? static_cast<u32>(ctx.dest) + packed : second + packed - 2;
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) |
                 (u64{ScratchA + component} << 20));
            ++packed;
        }
    }
    return Outcome::Lowered;
}

/// 0xf63: [merge-uniform-tex] TLD4.SCR with a packed texture handle in a uniform register. Bit 90 is the same flag
/// the other texture forms pass to Maxwell's bit 49 (Kirby Air Riders sets it); the emission below always did.
inline Outcome LowerUniformHandleGather(Context& ctx) {
    const u32 source_a = ctx.Reg(24), source_b = ctx.Reg(32);
    const u32 uniform_handle = ctx.insn.Bits(40, 6), second_dest = ctx.Reg(64);
    const u32 mask = ctx.insn.Bits(72, 4), count = std::popcount(mask);
    const bool split = second_dest != 255;
    // A texel offset (bit 76 alone, AOFFI; PRAGMATA, S19): x and y in Ra, Ra + 1 and the offset in Rb (the values
    // (x, y | offset)); Maxwell TLD4.B takes the handle and then the offset as its meta registers, the type at 36.
    // Ported from zortos293/lichii e30c43d (case 0xb63/0xf63, the bindless AOFFI path), here in R250..R253.
    if (ctx.insn.Bits(76, 5) == 1) {
        const u32 limit = ctx.program.reserved_register;
        if (!ctx.insn.Bits(91, 1) || ctx.insn.Bits(46, 14) != 0 || !ctx.insn.Bits(60, 1) || ctx.insn.Bits(61, 3) != 1 ||
            mask == 0 || ctx.insn.Bits(81, 3) != 7 || ctx.insn.Bits(84, 3) != 1 || ctx.insn.Bits(89, 1) != 0 ||
            (split ? count < 3 : count > 2) || ctx.dest + std::min(count, 2U) > limit ||
            (count > 1 && (ctx.dest & 1)) ||
            (split && ((count == 4 && (second_dest & 1)) || second_dest + count - 2 > limit)) ||
            source_a + 2 > limit || source_b >= limit || uniform_handle >= 63)
            return ctx.Fail("native uniform gather offset mode");
        const u32 handle = ctx.UniformRegister(uniform_handle);
        if (handle == ~0U) return ctx.Fail("native uniform gather offset mode");
        const auto copy = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{source} << 20) | (u64{15} << 39));
        };
        copy(ScratchA, source_a); copy(ScratchB, source_a + 1); copy(ScratchC, handle); copy(ScratchD, source_b);
        ctx.Emit(MaxwellOp::Tld4Bindless | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{ScratchC} << 20) |
             (u64{2} << 28) | (u64{mask} << 31) | (u64{1} << 36) | (u64{ctx.insn.Bits(87, 2)} << 38) |
             (u64{ctx.insn.Bits(90, 1)} << 49) | (u64{7} << 51));
        for (u32 component = 0; component < count; ++component)
            copy(component < 2 ? static_cast<u32>(ctx.dest) + component : second_dest + component - 2, ScratchA + component);
        return Outcome::Lowered;
    }
    if (!ctx.insn.Bits(91, 1) || ctx.insn.Bits(46, 14) != 0 || !ctx.insn.Bits(60, 1) ||
        ctx.insn.Bits(61, 3) != 1 || mask == 0 || ctx.insn.Bits(76, 5) != 0 || ctx.insn.Bits(81, 3) != 7 ||
        ctx.insn.Bits(84, 3) != 1 || ctx.insn.Bits(89, 1) != 0 || ctx.insn.Bits(87, 2) > 3 ||
        (split ? count < 3 : count > 2) || ctx.dest + 1 >= ctx.program.reserved_register ||
        (count > 1 && (ctx.dest & 1)) ||
        (split && ((count == 4 && (second_dest & 1)) || second_dest + 1 >= ctx.program.reserved_register)) ||
        source_a >= ctx.program.reserved_register || source_b >= ctx.program.reserved_register ||
        (uniform_handle & 1) || uniform_handle >= 15) {
        return ctx.Fail("native uniform gather mode");
    }
    const u32 handle = ctx.UniformRegister(uniform_handle);
    u32 coordinates = source_a;
    if (source_b != source_a + 1) {
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | ScratchA | (u64{source_a} << 20) | (u64{15} << 39));
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | ScratchB | (u64{source_b} << 20) | (u64{15} << 39));
        coordinates = ScratchA;
    }
    // TLD4 (b): handle in the meta register, component in bits 38-39.
    ctx.Emit(MaxwellOp::Tld4Bindless | ctx.predicate | ScratchA | (u64{coordinates} << 8) |
         (u64{handle} << 20) | (u64{2} << 28) | (u64{mask} << 31) |
         (u64{ctx.insn.Bits(87, 2)} << 38) | (u64{ctx.insn.Bits(90, 1)} << 49) | (u64{7} << 51));
    for (u32 component = 0; component < count; ++component)
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate |
             (component < 2 ? static_cast<u32>(ctx.dest) + component : second_dest + component - 2) |
             (u64{ScratchA + component} << 20) | (u64{15} << 39));
    return Outcome::Lowered;
}

/// 0xb66: TLD.SCR.LZ, direct texel fetch (and .LL for the 2D array)
inline Outcome LowerTextureFetch(Context& ctx) {
    u32 mask = ctx.insn.Bits(72, 4);
    const u32 dimension = ctx.insn.Bits(61, 3);
    const bool array = dimension == 5;
    const bool volume = dimension == 2;
    u32 source_a = ctx.Reg(24), source_b = ctx.Reg(32);
    u32 second_dest = ctx.Reg(64);
    // TLDS has no single-register G+B or R+B swizzle: take alpha too as three-channel, dropping it to ScratchE.
    if (second_dest == 255 && (mask == 5 || mask == 6)) {
        mask |= 8;
        second_dest = ScratchE;
    }
    const bool split = second_dest != 255;
    constexpr std::array<u32, 8> rg_masks{1, 2, 4, 8, 3, 9, 10, 12};
    constexpr std::array<u32, 5> rgba_masks{7, 11, 13, 14, 15};
    u32 swizzle = ~0U;
    // Bit 76: a texel offset after the coordinates and level, 2D only (TLDS 2D.LZ.AOFFI / 2D.LL.AOFFI).
    const bool offsets = ctx.insn.Bits(76, 1) != 0;
    // Bit 79 (.F16): half2 results, as Maxwell TLDS.F16 (bit 59 clear) stores them.
    const bool half = ctx.insn.Bits(79, 1) != 0;
    // .LL (87-89 == 3): the level follows the coordinates (1D, 2D, 2D+offsets, Array2D; ported from lichii lower_to_maxwell.h:2423).
    const bool level = ctx.insn.Bits(87, 3) == 3;
    if (split) {
        for (u32 i = 0; i < rgba_masks.size(); ++i) if (rgba_masks[i] == mask) swizzle = i;
    } else {
        for (u32 i = 0; i < rg_masks.size(); ++i) if (rg_masks[i] == mask) swizzle = i;
    }
    if (!ctx.insn.Bits(60, 1) || (dimension != 0 && dimension != 1 && !array && !volume) ||
        swizzle == ~0U || (ctx.insn.Bits(76, 5) & ~0x9U) || (half && array && level) ||
        (offsets && (dimension != 1 || (source_a & 1) || source_a >= 254 || source_b == 255 ||
                     (level && ((source_b & 1) || source_b >= 254)))) ||
        ctx.insn.Bits(81, 3) != 7 || (ctx.insn.Bits(87, 3) != 1 && !level) || (level && volume) ||
        (level && dimension == 1 && ((source_a & 1) || source_a >= 254)) ||
        (level && array && ((source_b & 1) || source_b + 2 > ctx.program.reserved_register)) ||
        ctx.insn.Bits(59, 1) ||
        ctx.insn.Bits(40, 14) > 0x1fff || ctx.insn.Bits(54, 5) >= 18 ||
        ctx.dest == 255 || (!half && (mask & (mask - 1)) && ((ctx.dest & 1) || ctx.dest >= 254)) ||
        (!half && split && mask == 15 && ((second_dest & 1) || second_dest >= 254)) ||
        (array && ((source_a & 1) || source_a >= 249)) ||
        (volume && ((source_a & 1) || source_a >= 254))) {
        return ctx.Fail("native texel fetch mode or descriptor binding");
    }
    const u32 binding = ctx.insn.Bits(54, 5);
    if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding) {
        if (offsets || level || half) return ctx.Fail("native texture descriptor buffer conflict");
        const auto copy = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
        };
        copy(ScratchA, source_a);
        if (array || volume) copy(ScratchB, source_a + 1);
        if (dimension != 0) copy(array || volume ? ScratchC : ScratchB, source_b);
        ctx.Emit(MaxwellOp::MovCbuf | ctx.predicate | ScratchD | (u64{15} << 39) |
             (u64{ctx.insn.Bits(40, 14)} << 20) | (u64{binding} << 34));
        ctx.Emit(MaxwellOp::TldBindless | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
             (u64{ScratchD} << 20) | (u64{array ? 3U : volume ? 4U : dimension == 0 ? 0U : 2U} << 28) |
             (u64{mask} << 31) | (u64{7} << 51) | (u64{ctx.insn.Bits(90, 1)} << 49));
        const u32 count = std::popcount(mask);
        for (u32 component = 0; component < count; ++component)
            copy(component < 2 ? static_cast<u32>(ctx.dest) + component : second_dest + component - 2,
                 ScratchA + component);
        return Outcome::Lowered;
    }
    ctx.program.result.required_texture_buffer = binding;
    if (array && level) {
        // TLDS has no array form with a level: TLD takes (layer, x, y) from Ra and the level from its meta register
        // (bit 55); natively they are (layer, x | y, level). Ported from zortos293/lichii e30c43d (case 0xb66), here
        // in R250..R253, the results into R250.. and then to the Ampere destinations.
        const auto copy = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
        };
        copy(ScratchA, source_a); copy(ScratchB, source_a + 1); copy(ScratchC, source_b); copy(ScratchD, source_b + 1);
        ctx.Emit(MaxwellOp::Tld | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{ScratchD} << 20) |
             (u64{3} << 28) | (u64{mask} << 31) | (u64{ctx.insn.Bits(40, 14)} << 36) |
             (u64{ctx.insn.Bits(90, 1)} << 49) | (u64{7} << 51) | (u64{1} << 55));
        const u32 count = std::popcount(mask);
        for (u32 component = 0; component < count; ++component)
            copy(!split || component < 2 ? static_cast<u32>(ctx.dest) + component : second_dest + component - 2,
                 ScratchA + component);
        return Outcome::Lowered;
    }
    if (array) {
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | ScratchA | (u64{15} << 39) | (u64{source_a + 1} << 20));
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | ScratchB | (u64{15} << 39) | (u64{source_b} << 20));
        source_b = ScratchA;
    }
    // Native bit 79 (.F16) packs results as half2 pairs; TLDS encodes F32 as bit 59 = 1.
    ctx.Emit((MaxwellOp::TldsF32 ^ (u64{half} << 59)) | ctx.predicate | ctx.dest | (u64{source_a} << 8) |
         (u64{source_b} << 20) | (u64{second_dest} << 28) |
         (u64{ctx.insn.Bits(40, 14)} << 36) | (u64{ctx.insn.Bits(90, 1)} << 49) |
         (u64{swizzle} << 50) |
         (u64{offsets ? (level ? 12U : 4U)
              : array ? 8U : volume ? 7U : dimension == 0 ? (level ? 1U : 0U) : (level ? 5U : 2U)} << 53));
    return Outcome::Lowered;
}

/// 0xf66: [merge-uniform-tex] TLD.SCR.LZ with a packed texture handle in a uniform-register pair.
inline Outcome LowerUniformHandleFetch(Context& ctx) {
    const u32 source_a = ctx.Reg(24);
    const u32 source_b = ctx.Reg(32);
    const u32 uniform_handle = ctx.insn.Bits(40, 6);
    const u32 second_dest = ctx.Reg(64);
    const u32 fetch_mask = ctx.insn.Bits(72, 4);
    const bool split_fetch = second_dest != 255;
    const bool compact_fetch = !(fetch_mask == 7 && source_b == source_a + 1 && (ctx.dest & 1) == 0 &&
                                 ctx.dest + 1 < ctx.program.reserved_register && second_dest < ctx.program.reserved_register &&
                                 source_a + 1 < ctx.program.reserved_register);
    if (!ctx.insn.Bits(91, 1) || ctx.insn.Bits(46, 14) != 0 ||
        !ctx.insn.Bits(60, 1) || ctx.insn.Bits(61, 3) != 1 || ctx.insn.Bits(76, 5) != 0 ||
        ctx.insn.Bits(81, 3) != 7 || ctx.insn.Bits(84, 3) != 1 ||
        ctx.insn.Bits(87, 3) != 1 || ctx.insn.Bits(90, 1) != 0 ||
        (uniform_handle & 1) || uniform_handle >= 15) {
        return ctx.Fail("native uniform texel fetch mode");
    }
    const u32 handle = ctx.UniformRegister(uniform_handle);
    if (compact_fetch) {
        // Scalar coordinates in independent registers, results packed from a scratch base.
        if (!(split_fetch ? (fetch_mask == 7 || fetch_mask == 15) : (fetch_mask == 1 || fetch_mask == 3)) ||
            ctx.dest == 255 || ctx.dest + 1 >= ctx.program.reserved_register || (split_fetch && second_dest + 1 >= ctx.program.reserved_register) ||
            source_a >= ctx.program.reserved_register || source_b >= ctx.program.reserved_register)
            return ctx.Fail("native uniform texel fetch mode");
        const auto move = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
        };
        move(ScratchA, source_a);
        move(ScratchB, source_b);
        ctx.Emit(MaxwellOp::TldBindless | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
             (u64{handle} << 20) | (u64{2} << 28) | (u64{fetch_mask} << 31) | (u64{7} << 51));
        move(static_cast<u32>(ctx.dest), ScratchA);
        if (fetch_mask != 1) move(static_cast<u32>(ctx.dest) + 1, ScratchB);
        if (split_fetch) {
            move(second_dest, ScratchC);
            if (fetch_mask == 15) move(second_dest + 1, ScratchD);
        }
        return Outcome::Lowered;
    }
    if ((ctx.dest & 1) || ctx.dest + 1 >= ctx.program.reserved_register || second_dest >= ctx.program.reserved_register ||
        source_a + 1 >= ctx.program.reserved_register)
        return ctx.Fail("native uniform texel fetch mode");
    ctx.Emit(MaxwellOp::TldBindless | ctx.predicate | ScratchA | (u64{source_a} << 8) |
         (u64{handle} << 20) | (u64{2} << 28) | (u64{7} << 31) |
         (u64{7} << 51));
    ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | static_cast<u32>(ctx.dest) | (u64{ScratchA} << 20) |
         (u64{15} << 39));
    ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | (static_cast<u32>(ctx.dest) + 1) | (u64{ScratchB} << 20) |
         (u64{15} << 39));
    ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | second_dest | (u64{ScratchC} << 20) |
         (u64{15} << 39));
    return Outcome::Lowered;
}

/// 0x370: Bindless TXQ dimensions from a handle/mip register pair.
inline Outcome LowerBindlessTextureQuery(Context& ctx) {
    const u32 mask = ctx.insn.Bits(72, 4), source = ctx.Reg(24);
    if (ctx.insn.words[1] != 0x08000000 || ctx.insn.Bits(64, 8) != 255 ||
        (mask != 1 && mask != 3 && mask != 8) ||
        (ctx.insn.words[2] & ~0xf00U) != 255 || source > 253 || ctx.dest >= 254)
        return ctx.Fail("native bindless texture dimension query mode");
    ctx.Emit(MaxwellOp::TxqBindless | ctx.predicate | ctx.dest | (u64{source} << 8) |
         (u64{1} << 22) | (u64{mask} << 31) | (u64{ctx.insn.Bits(90, 1)} << 49));
    return Outcome::Lowered;
}

/// 0xb6f: TXQ dimensions or mip count, any component mask (from Eglantine).
inline Outcome LowerTextureQuery(Context& ctx) {
    // Up to two results go to Rd, Rd+1 directly (Donkey Kong Bananza queries the width
    // alone); more, with a second destination (bits 64-71) for the third and fourth, come
    // out packed in scratch and are copied as for TEX.
    const u32 mask = ctx.insn.Bits(72, 4), components = static_cast<u32>(std::popcount(mask));
    const u32 second_dest = ctx.Reg(64);
    const bool direct = second_dest == 255;
    if (ctx.insn.Bits(59, 5) || mask == 0 || (direct && components > 2) ||
        ctx.insn.Bits(76, 14) || ctx.insn.Bits(91, 1) || ctx.insn.Bits(54, 5) >= 18 ||
        ctx.insn.Bits(40, 14) > 0x1fff ||
        (direct ? (components == 2 && (ctx.dest & 1)) || ctx.dest >= 254
                : ctx.dest >= 248 || second_dest >= 248))
        return ctx.Fail("native texture dimension query mode");
    const u32 binding = ctx.insn.Bits(54, 5);
    if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding)
        return ctx.Fail("native texture descriptor buffer conflict");
    ctx.program.result.required_texture_buffer = binding;
    ctx.Emit(MaxwellOp::Txq | ctx.predicate | (direct ? ctx.dest : ScratchA) | (u64{ctx.Reg(24)} << 8) |
         (u64{1} << 22) | (u64{mask} << 31) | (u64{ctx.insn.Bits(40, 14)} << 36) |
         (u64{ctx.insn.Bits(90, 1)} << 49));
    for (u32 i = 0; !direct && i < components; ++i) {
        const u32 target = i < 2 ? (ctx.dest == 255 ? 255U : static_cast<u32>(ctx.dest) + i) : second_dest + (i - 2);
        if (target != 255)
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{ScratchA + i} << 20));
    }
    return Outcome::Lowered;
}

/// 0xb69: TMML.LOD 2D, one selected fixed-point LOD result.
inline Outcome LowerTextureLevelOfDetail(Context& ctx) {
    const u32 binding = ctx.insn.Bits(54, 5), offset = ctx.insn.Bits(40, 14);
    const u32 coordinates = ctx.Reg(24), mask = ctx.insn.Bits(72, 4);
    if (ctx.insn.Bits(32, 8) != 255 || ctx.insn.Bits(59, 2) ||
        ctx.insn.Bits(61, 3) != 1 || ctx.insn.Bits(64, 8) != 255 ||
        (mask != 1 && mask != 2) || ctx.insn.Bits(76, 16) ||
        binding >= 18 || offset > 0x1fff || ctx.dest >= ctx.program.reserved_register ||
        coordinates + 1 >= ctx.program.reserved_register)
        return ctx.Fail("native texture mipmap level query mode");
    if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding)
        return ctx.Fail("native texture descriptor buffer conflict");
    ctx.program.result.required_texture_buffer = binding;
    ctx.Emit(ctx.Base(MaxwellOp::Tmml) | (u64{coordinates} << 8) |
         (u64{2} << 28) | (u64{mask} << 31) | (u64{offset} << 36));
    return Outcome::Lowered;
}

/// 0x367: TLD.B at level zero (.LZ) with the handle in a register. Ported from zortos293/lichii nx2 e30c43dc
/// (lower_to_maxwell.h, case 0x367). The values are the coordinates and then the handle, split over Ra and Rb as for
/// TEX.B (ARRAY_2D: layer, x | y, handle; the first half, rounded up, in Ra); Maxwell TLD.B takes the coordinates
/// from consecutive registers and the handle first in its meta register, so both are copied: the coordinates to the
/// scratch registers, the handle to R246 (with the native operands kept below it, as the 0xb60 3D LL path does).
/// Kirby Air Riders: 02027367 b8000022 009e08ff, R2 = TLD.B.LZ ARRAY_2D (R2, R3 | R34), handle R35, A.
inline Outcome LowerBindlessTexelFetch(Context& ctx) {
    constexpr std::array<u32, 8> coordinate_count{1, 2, 3, 0, 0, 3, 0, 0};
    constexpr std::array<u32, 8> maxwell_type{0, 2, 4, 0, 0, 3, 0, 0};
    const u32 mask = ctx.insn.Bits(72, 4), second_dest = ctx.Reg(64);
    const u32 source_a = ctx.Reg(24), source_b = ctx.Reg(32);
    const u32 dimension = ctx.insn.Bits(61, 3), coordinates = coordinate_count[dimension];
    const u32 count = coordinates + 1, in_a = (count + 1) / 2;
    const u32 limit = std::min(246U, ctx.program.reserved_register);
    const u32 components = static_cast<u32>(std::popcount(mask));
    const bool split = second_dest != 255;
    if (coordinates == 0 || !ctx.insn.Bits(59, 1) || !ctx.insn.Bits(60, 1) || ctx.insn.Bits(40, 19) ||
        ctx.insn.Bits(76, 5) || ctx.insn.Bits(81, 3) != 7 || ctx.insn.Bits(87, 3) != 1 || ctx.insn.Bits(91, 1) ||
        mask == 0 || source_a == 255 || source_a + in_a > limit || source_b == 255 ||
        source_b + (count - in_a) > limit ||
        (ctx.dest != 255 && ctx.dest + (split ? std::min(components, 2U) : components) > limit) ||
        (split && components > 2 && second_dest + (components - 2) > limit))
        return ctx.Fail("native bindless texel fetch mode");
    const auto value = [&](u32 i) { return i < in_a ? source_a + i : source_b + (i - in_a); };
    const auto copy = [&](u32 target, u32 source) {
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
    };
    for (u32 i = 0; i < coordinates; ++i) copy(ScratchA + i, value(i));
    copy(ExtendedScratch6, value(coordinates));
    ctx.Emit(MaxwellOp::TldBindless | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{ExtendedScratch6} << 20) |
         (u64{maxwell_type[dimension]} << 28) | (u64{mask} << 31) | (u64{ctx.insn.Bits(90, 1)} << 49) | (u64{7} << 51));
    for (u32 i = 0; i < components; ++i) {
        const u32 target = !split || i < 2 ? (ctx.dest == 255 ? 255U : static_cast<u32>(ctx.dest) + i)
                                           : second_dest + (i - 2);
        if (target != 255) copy(target, ScratchA + i);
    }
    return Outcome::Lowered;
}

/// 0xf69: TMML with a uniform descriptor handle (no ISA row; the uniform-handle sibling of 0xb69, as 0xf60, 0xf63 and
/// 0xf66 are of 0xb60, 0xb63 and 0xb66). Kirby Air Riders: cube (dimension 3, the TEX numbering) with x, y and z in
/// Ra..Ra+2 (bit 60 clear: not the scalar packing), the handle in a uniform register at 40, one fixed-point result.
/// Maxwell TMML (b) reads the same coordinates and the handle as its meta register (texture_mipmap_level.cpp).
inline u32 UniformHandleLevelOfDetailCoordinates(const Instruction& insn) {
    return insn.Bits(61, 3) == 3 ? 3U : 2U;
}
/// 0x36a: TMML.B, the same query with the handle in Rb (bit 59 set, Kirby Air Riders 0c12736a 68000010 000002ff: R18 =
/// TMML.B cube (R12, R13, R14), handle R16, G). Ported from zortos293/lichii nx2 e30c43dc (case 0x36a, which shares
/// 0xf69's path there too): every coordinate in Ra, the handle in Rb.
inline Outcome LowerUniformHandleLevelOfDetail(Context& ctx) {
    const bool register_handle = ctx.opcode == 0x36a;
    const u32 coordinates = ctx.Reg(24), dimension = ctx.insn.Bits(61, 3), mask = ctx.insn.Bits(72, 4);
    const u32 uniform_handle = ctx.insn.Bits(40, 6), limit = ctx.program.reserved_register;
    const u32 count = UniformHandleLevelOfDetailCoordinates(ctx.insn);
    // Maxwell TMML has the two LOD results only (its BA bits are refused by the translation).
    if ((register_handle ? ctx.Reg(32) >= limit || ctx.insn.Bits(40, 19) || ctx.insn.Bits(59, 2) != 1 ||
                               (ctx.insn.words[2] & ~0xfffU) != 0
                         : ctx.insn.Bits(32, 8) != 255 || ctx.insn.Bits(46, 15) ||
                               (ctx.insn.words[2] & ~0xfffU) != 0x08000000U || (uniform_handle & 1) ||
                               uniform_handle >= 15) ||
        (dimension != 1 && dimension != 3) || ctx.insn.Bits(64, 8) != 255 ||
        (mask != 1 && mask != 2 && mask != 3) ||
        coordinates + count > limit || ctx.dest >= limit || (mask == 3 && ctx.dest + 1 >= limit))
        return ctx.Fail("native uniform-handle mipmap level query mode");
    const u32 handle = register_handle ? ctx.Reg(32) : ctx.UniformRegister(uniform_handle);
    if (handle == ~0U) return ctx.Fail("native uniform-handle mipmap level query mode");
    ctx.Emit(ctx.Base(MaxwellOp::TmmlBindless) | (u64{coordinates} << 8) | (u64{handle} << 20) |
         (u64{dimension == 3 ? 6U : 2U} << 28) | (u64{mask} << 31));
    return Outcome::Lowered;
}

/// 0xb97: SULD.P.2D/2D-array/3D.IGN, direct descriptor and R, RG, or RGBA channels.
inline Outcome LowerSurfaceLoad(Context& ctx) {
    const u32 binding = ctx.insn.Bits(54, 5), offset = ctx.insn.Bits(40, 14);
    const u32 coordinate = ctx.Reg(24);
    const u32 mask = ctx.insn.Bits(72, 4);
    // 2D (3), 2D array (4, PRAGMATA, S19) and 3D (5): Maxwell SULD's type at 33 has the same numbering (as SUST's),
    // the array reading x, y and the layer. Ported from zortos293/lichii e30c43d (case 0xb97).
    const u32 dimension = ctx.insn.Bits(61, 3);
    if ((ctx.insn.words[2] & ~0xf00U) != 0x001e0000 || (mask != 1 && mask != 3 && mask != 15) ||
        dimension < 3 || dimension > 5 || binding >= 18 || offset > 0x1fff ||
        ctx.insn.Bits(59, 2) || ctx.dest == 255 || coordinate > (dimension >= 4 ? 252U : 253U) ||
        (mask == 3 && ((ctx.dest & 1) || ctx.dest > 254)) ||
        (mask == 15 && ((ctx.dest & 3) || ctx.dest > 252)))
        return ctx.Fail("native formatted surface load mode");
    if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding)
        return ctx.Fail("native surface descriptor buffer conflict");
    ctx.program.result.required_texture_buffer = binding;
    ctx.Emit(ctx.Base(MaxwellOp::Suld) | (u64{coordinate} << 8) |
        (u64{mask} << 20) | (u64{dimension} << 33) | (u64{offset} << 36) | (u64{1} << 51));
    return Outcome::Lowered;
}

/// 0xb9d: SUST.D.BA.2D.STRONG.SM.IGN, byte-addressed unformatted 32-bit surface store (ported from lichii
/// lower_to_maxwell.h:1622).
inline Outcome LowerSurfaceStoreDirect(Context& ctx) {
    const u32 binding = ctx.insn.Bits(54, 5), offset = ctx.insn.Bits(40, 14);
    const u32 data = ctx.Reg(32), coordinate = ctx.Reg(24);
    const u32 limit = ctx.program.reserved_register;
    if (ctx.insn.words[2] != 0x0010a900 || ctx.insn.Bits(61, 3) != 3 ||
        ctx.insn.Bits(16, 8) != 0 || binding >= 18 || offset > 0x1fff ||
        ctx.insn.Bits(59, 2) || data >= limit || coordinate + 1 >= limit)
        return ctx.Fail("native byte-addressed surface store mode");
    if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding)
        return ctx.Fail("native byte-addressed surface descriptor buffer conflict");
    ctx.program.result.required_texture_buffer = binding;
    ctx.Emit(MaxwellOp::SustD | ctx.predicate | data | (u64{coordinate} << 8) |
        (u64{4} << 20) | (u64{1} << 23) | (u64{3} << 33) | (u64{offset} << 36));
    return Outcome::Lowered;
}

/// 0xb9b: SUST.P.1D-array/2D/array/3D.IGN, all four channels or R alone. The dimension field is the SM70 image one
/// (1D 0, buffer 1, 1D array 2, 2D 3, 2D array 4, 3D 5), the same values as Maxwell's SUST at bits 33-35; the 1D
/// array reads x and the layer from the coordinate pair, as Maxwell's ARRAY_1D does.
inline Outcome LowerSurfaceStore(Context& ctx) {
    const u32 binding = ctx.insn.Bits(54, 5), offset = ctx.insn.Bits(40, 14);
    const u32 data = ctx.Reg(32), coordinate = ctx.Reg(24);
    const u32 dimension = ctx.insn.Bits(61, 3);
    const bool strong = (ctx.insn.words[2] & ~0xf00U) == 0x0010a000;
    const u32 store_mask = (ctx.insn.words[2] >> 8) & 15;
    if ((!strong && (ctx.insn.words[2] & ~0xf00U) != 0x00100000) || (store_mask != 15 && store_mask != 1) ||
        (dimension != 2 && dimension != 3 && dimension != 4 && dimension != 5) ||
        binding >= 18 || offset > 0x1fff || ctx.insn.Bits(59, 2) || data > 252 ||
        coordinate > (dimension == 2 || dimension == 3 ? 253U : 252U))
        return ctx.Fail("native formatted surface store mode");
    const bool bindless = ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding;
    if (bindless) {
        ctx.Emit(MaxwellOp::MovCbuf | ctx.predicate | ScratchA | (u64{15} << 39) |
             (u64{offset} << 20) | (u64{binding} << 34));
    } else {
        ctx.program.result.required_texture_buffer = binding;
    }
    if (strong) ctx.Emit(MaxwellOp::Membar | ctx.predicate | (u64{1} << 8));
    ctx.Emit(MaxwellOp::Sust | ctx.predicate | data | (u64{coordinate} << 8) |
        (u64{store_mask} << 20) | (u64{dimension} << 33) |
        (bindless ? (u64{ScratchA} << 39) : (u64{offset} << 36) | (u64{1} << 51)));
    if (strong) ctx.Emit(MaxwellOp::Membar | ctx.predicate | (u64{1} << 8));
    return Outcome::Lowered;
}

/// 0x59f: SURED.D.STRONG.GPU.IGN U32/S32/U64/S64 with a direct descriptor, buffer, 2D, 2D array or 3D.
inline Outcome LowerSurfaceReduction(Context& ctx) {
    const u32 binding = ctx.insn.Bits(54, 5), offset = ctx.insn.Bits(40, 14);
    const u32 data = ctx.Reg(32), coordinate = ctx.Reg(24), dimension = ctx.insn.Bits(61, 3);
    const u32 type = ctx.insn.Bits(73, 3);
    // Ampere atomic type: 0=U32, 1=S32, 2=U64, 5=S64 -> Maxwell SURED Size enum (surface_atomic_operations.cpp: 3=S64).
    const u32 maxwell_size = type == 0 ? 0U : type == 1 ? 1U : type == 2 ? 2U : type == 5 ? 3U : ~0U;
    const bool is_64 = type == 2 || type == 5;
    if ((ctx.insn.words[2] & ~(0x03800000U | 0x0e00U)) != 0x0010e000 || maxwell_size == ~0U ||
        (is_64 && data != 255 && ((data & 1) || data + 1 >= ctx.program.reserved_register)) ||
        (dimension != 1 && dimension != 3 && dimension != 4 && dimension != 5) || binding >= 18 ||
        offset > 0x1fff || ctx.insn.Bits(59, 2) || coordinate > (dimension >= 4 ? 252U : 253U))
        return ctx.Fail("native surface reduction mode");
    if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding)
        return ctx.Fail("native surface descriptor buffer conflict");
    ctx.program.result.required_texture_buffer = binding;
    ctx.Emit(MaxwellOp::Sured | ctx.predicate | data | (u64{coordinate} << 8) | (u64{maxwell_size} << 20) |
         (u64{ctx.insn.Bits(87, 3)} << 24) | (u64{dimension} << 33) | (u64{offset} << 36) | (u64{1} << 51));
    return Outcome::Lowered;
}

/// 0x593: SUATOM.D with a direct descriptor and a U32 operand, any of the nine operations (87-90, Maxwell SUATOM's
/// numbering at 29), 1D, buffer, 2D, 2D array or 3D (the type at 33, the numbering of SULD/SUST/SURED); the old value to
/// Rd. StarFox (S19). Ported from zortos293/lichii e30c43d (case 0x593).
inline Outcome LowerSurfaceAtomic(Context& ctx) {
    const u32 binding = ctx.insn.Bits(54, 5), offset = ctx.insn.Bits(40, 14);
    const u32 data = ctx.Reg(32), coordinate = ctx.Reg(24);
    const u32 dimension = ctx.insn.Bits(61, 3), operation = ctx.insn.Bits(87, 4);
    if ((ctx.insn.words[2] & ~0x07800000U) != 0x001ee000 || operation > 8 || dimension == 2 || dimension > 5 ||
        binding >= 18 || offset > 0x1fff || ctx.insn.Bits(59, 2))
        return ctx.Fail("native formatted surface atomic mode");
    if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding)
        return ctx.Fail("native surface descriptor buffer conflict");
    ctx.program.result.required_texture_buffer = binding;
    ctx.Emit(ctx.Base(MaxwellOp::Suatom) | (u64{coordinate} << 8) | (u64{data} << 20) | (u64{operation} << 29) |
         (u64{dimension} << 33) | (u64{offset} << 36));
    return Outcome::Lowered;
}

// Declared forms (native-shader-gaps.md S16.12, S16.13): TLD4 and TLD do not read 84-86, the cache eviction priority,
// which cannot change a fetched value; the zip sets 84 in both, so the field is a don't-care one (run D's probe:
// ignored in every sample). TLD4's decoded bits include its bit 79 (half results), declared beside the entry.
inline constexpr std::array TextureGatherForms{
    FormBits{"TLD4", {}, {}, With(RowBitsWithout(0xb63, {{84, 3}}), BitMask({{79, 1}})), BitMask({{84, 3}})}};
inline constexpr std::array TextureFetchForms{
    FormBits{"TLD", {}, {}, RowBitsWithout(0xb66, {{84, 3}}), BitMask({{84, 3}})}};

/// SUST stores four registers with the RGBA mask (bits 72-75 == 15), else one; SULD loads one per channel of its mask
/// (R, RG or RGBA); TXQ's bindless form writes one or two.
inline u32 SurfaceStoreCount(const Instruction& insn) {
    return insn.Bits(72, 4) == 15 ? 4 : 1;
}
inline u32 SurfaceLoadCount(const Instruction& insn) {
    return insn.Bits(72, 4) == 15 ? 4 : insn.Bits(72, 4) == 3 ? 2 : 1;
}
// Register operands (lowering/operands.h). TLD4, TLD and their uniform-handle forms (0xb63, 0xb66, 0xf63, 0xf66): the
// first results in Rd, the second pair at 64, the coordinates from Ra and Rb at 32 (one register each: the forms keep
// their own range guards for the multi-register reads); the texture queries and TMML write Rd (TXQ its second pair at
// 64) and read Ra (a handle and mip pair for the bindless TXQ, the coordinate pair for TMML, which requires 32 and 64 to
// be RZ); SULD writes one register per channel and reads its coordinate; SUST reads its data at 32 (four registers or
// one) and its coordinate. None of these opcodes is a register-form one: their 32 is inspected by the shadow decision
// through this declaration, and a reserved register there is refused (the forms are not proven on borrowed registers).
// Before, only TLD's 32 was (the old exception list); TLD4's and the uniform-handle forms' own guards refused it with
// their own reasons, and SUST passed its data register through as it was (the leak verifier of S16.28 found it).
inline constexpr RegisterOperand TextureFetchRegisters[]{Dst(16), Src(24), Src(32), Dst(64)};
/// 0xf63 with a texel offset reads x and y from the pair Ra (S19).
inline u32 UniformGatherSourceA(const Instruction& insn) {
    return insn.Bits(76, 1) ? 2U : 1U;
}
inline constexpr RegisterOperand UniformGatherRegisters[]{Dst(16), Src(24, &UniformGatherSourceA), Src(32), Dst(64)};
/// TLD (0xb66) reads a pair from Ra for the 2D array (layer, x) and 3D (x, y), and a pair from Rb for the 2D array with
/// a level (y, level); it writes the enabled channels from Rd (two at most when the second destination is used) and
/// the rest from the second destination (S19: the 2D array .LL; the widths, as S17-B1 asks of every form).
inline u32 TexelFetchSourceA(const Instruction& insn) {
    const u32 dim = insn.Bits(61, 3);
    if (dim == 5 || dim == 2) return 2U;
    if (dim == 1 && (insn.Bits(87, 3) == 3 || insn.Bits(76, 1) != 0)) return 2U;
    return 1U;
}
inline u32 TexelFetchSourceB(const Instruction& insn) {
    const u32 dim = insn.Bits(61, 3);
    const bool level = insn.Bits(87, 3) == 3;
    if (dim == 5 && level) return 2U;
    if (dim == 1 && level && insn.Bits(76, 1) != 0) return 2U;
    return 1U;
}
inline u32 TexelFetchFirstCount(const Instruction& insn) {
    const u32 channels = std::popcount(insn.Bits(72, 4));
    return insn.Bits(64, 8) != 255 ? std::min(channels, 2U) : std::max(channels, 1U);
}
inline u32 TexelFetchSecondCount(const Instruction& insn) {
    const u32 channels = std::popcount(insn.Bits(72, 4));
    return channels > 2 ? channels - 2 : 1U;
}
inline constexpr RegisterOperand TexelFetchRegisters[]{Dst(16, &TexelFetchFirstCount), Src(24, &TexelFetchSourceA),
                                                       Src(32, &TexelFetchSourceB), Dst(64, &TexelFetchSecondCount)};
inline constexpr RegisterOperand BindlessTextureQueryRegisters[]{Dst(16, 2), Src(24, 2)};
inline constexpr RegisterOperand TextureQueryRegisters[]{Dst(16), Src(24), Dst(64)};
inline constexpr RegisterOperand TextureLevelOfDetailRegisters[]{Dst(16), Src(24, 2)};
/// TMML.UR's results: two with the RG mask, else one.
inline u32 LevelOfDetailResultCount(const Instruction& insn) {
    return insn.Bits(72, 4) == 3 ? 2U : 1U;
}
inline constexpr RegisterOperand UniformHandleLevelOfDetailRegisters[]{
    Dst(16, &LevelOfDetailResultCount), Src(24, &UniformHandleLevelOfDetailCoordinates)};
inline constexpr RegisterOperand BindlessLevelOfDetailRegisters[]{
    Dst(16, &LevelOfDetailResultCount), Src(24, &UniformHandleLevelOfDetailCoordinates), Src(32)};
/// The coordinate registers a surface access reads from Ra, by the SM70 image dimension at 61-63 (1D 0, buffer 1,
/// 1D array 2, 2D 3, 2D array 4, 3D 5): one, two, or three (S17-B1: a pair or triple counted as one register let its
/// last component reach the lowering's reserve unshadowed).
inline u32 SurfaceCoordinateCount(const Instruction& insn) {
    const u32 dimension = insn.Bits(61, 3);
    return dimension <= 1 ? 1U : dimension <= 3 ? 2U : 3U;
}
inline constexpr RegisterOperand SurfaceLoadRegisters[]{Dst(16, &SurfaceLoadCount), Src(24, &SurfaceCoordinateCount)};
inline constexpr RegisterOperand SurfaceStoreRegisters[]{Src(32, &SurfaceStoreCount), Src(24, &SurfaceCoordinateCount)};
inline constexpr RegisterOperand SurfaceStoreDirectRegisters[]{Src(32), Src(24, 2)};
inline u32 SurfaceReductionDataCount(const Instruction& insn) {
    const u32 type = insn.Bits(73, 3);
    return type == 2 || type == 5 ? 2U : 1U;
}
// SURED: the operand at 32 (pair for U64/S64) and the coordinates at 24 (2D reads a pair).
inline constexpr RegisterOperand SurfaceReductionRegisters[]{
    Src(32, &SurfaceReductionDataCount), Src(24, &SurfaceCoordinateCount)};
inline constexpr RegisterOperand SurfaceAtomicRegisters[]{Dst(16), Src(32), Src(24, &SurfaceCoordinateCount)};

inline constexpr std::array TextureFetchHandlers{
    // Bit 79 (half results, the Maxwell TLD4 .F16) is decoded by LowerTextureGather and unknown to the Tld4 row: the
    // cross-check of S16.13 (bitprobe, decoded-ISA-unknown) found it, never set in the zip.
    HandlerEntry{.opcode = 0xb63, .handler = &LowerTextureGather, .extra_known = {0, 0, 0x00008000U, 0},
                 .forms = TextureGatherForms, .registers = Declare(TextureFetchRegisters)},
    HandlerEntry{.opcode = 0xf63, .handler = &LowerUniformHandleGather, .registers = Declare(UniformGatherRegisters)},
    HandlerEntry{.opcode = 0xb66, .handler = &LowerTextureFetch, .forms = TextureFetchForms, .registers = Declare(TexelFetchRegisters)},
    HandlerEntry{.opcode = 0xf66, .handler = &LowerUniformHandleFetch, .registers = Declare(TextureFetchRegisters)},
    HandlerEntry{.opcode = 0x370, .handler = &LowerBindlessTextureQuery, .registers = Declare(BindlessTextureQueryRegisters)},
    HandlerEntry{.opcode = 0xb6f, .handler = &LowerTextureQuery, .registers = Declare(TextureQueryRegisters)},
    HandlerEntry{.opcode = 0xb69, .handler = &LowerTextureLevelOfDetail, .registers = Declare(TextureLevelOfDetailRegisters)},
    HandlerEntry{.opcode = 0x367, .handler = &LowerBindlessTexelFetch, .registers = Declare(TextureFetchRegisters)},
    HandlerEntry{.opcode = 0x36a, .handler = &LowerUniformHandleLevelOfDetail, .registers = Declare(BindlessLevelOfDetailRegisters)},
    HandlerEntry{.opcode = 0xf69, .handler = &LowerUniformHandleLevelOfDetail,
                 .own = {{0xffffffffU, 0xffffffffU, 0x0fffffffU, 0xfffffe00U}, "TMML.UR (no ISA row)"},
                 .registers = Declare(UniformHandleLevelOfDetailRegisters)},
    HandlerEntry{.opcode = 0xb97, .handler = &LowerSurfaceLoad, .registers = Declare(SurfaceLoadRegisters)},
    HandlerEntry{.opcode = 0xb9b, .handler = &LowerSurfaceStore, .registers = Declare(SurfaceStoreRegisters)},
    HandlerEntry{.opcode = 0xb9d, .handler = &LowerSurfaceStoreDirect,
                 .own = {{0xffffffffU, 0xffffffffU, 0xffffffffU, 0xfffffe00U}, "SUST.D (no ISA row)"},
                 .registers = Declare(SurfaceStoreDirectRegisters, Shadow::Borrow)},
    // No ISA row: LowerSurfaceReduction compares every field of words 0-2 (the operation at 87-89 included).
    HandlerEntry{.opcode = 0x593, .handler = &LowerSurfaceAtomic, .registers = Declare(SurfaceAtomicRegisters)},
    HandlerEntry{.opcode = 0x59f, .handler = &LowerSurfaceReduction,
                 .own = {{0xffffffffU, 0xffffffffU, 0xffffffffU, 0xfffffe00U}, "SURED (no ISA row)"},
                 .registers = Declare(SurfaceReductionRegisters)},
};

} // namespace Shader::Ampere::Lowering

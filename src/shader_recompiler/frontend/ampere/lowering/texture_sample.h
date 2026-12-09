// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// The texture sample family of the native lowering (native-shader-gaps.md S16.2, S16.10, run C): TEX (0xb60, the
// scalar 2D implicit-LOD sample and its array, cube, bias, gather-like and half forms), the bindless cube sample
// (0x361), the sample with a uniform bindless handle (0xf60) and TXD (0xb6c, and 0xf6c with a uniform handle). One function per form of the switch of
// LowerToMaxwellPass, the body moved as it was (case-local lambdas stay local); reached through lowering/dispatch.h.
// Fetches, gathers, queries and surfaces are in lowering/texture_fetch.h.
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

/// 0xb60: TEX, scalar 2D implicit-LOD sample
inline Outcome LowerTextureSample(Context& ctx) {
    const bool half = ctx.insn.Bits(79, 1);
    const u32 mask = ctx.insn.Bits(72, 4);
    const u32 second_dest = ctx.Reg(64);
    constexpr std::array<u32, 8> rg_masks{1, 2, 4, 8, 3, 9, 10, 12};
    constexpr std::array<u32, 5> rgba_masks{7, 11, 13, 14, 15};
    u32 swizzle = ~0U;
    const bool split = second_dest != 255;
    const bool depth_compare = ctx.insn.Bits(78, 1);
    const u32 dimension = ctx.insn.Bits(61, 3), lod = ctx.insn.Bits(87, 3);
    const u32 source_a = ctx.Reg(24), source_b = ctx.Reg(32);
    if (half && depth_compare)
        return ctx.Fail("native half texture sample mode");
    if (dimension == 1 && lod == 3 && ctx.insn.Bits(76, 2) == 1 && !depth_compare && ctx.insn.Bits(60, 1)) {
        const u32 count = static_cast<u32>(std::popcount(mask));
        if (!ctx.insn.Bits(60, 1) || depth_compare || !count ||
            ctx.insn.Bits(81, 3) != 7 || ctx.insn.Bits(59, 1) ||
            ctx.insn.Bits(40, 14) > 0x1fff || ctx.insn.Bits(54, 5) >= 18 ||
            (source_a & 1) || source_a > 248 || (source_b & 1) || source_b > 248 ||
            ctx.dest >= 250 || (count > 1 && (ctx.dest & 1)) || (count <= 2 && split) ||
            (count > 2 && (second_dest >= 250 || (count == 4 && (second_dest & 1)))))
            return ctx.Fail("native explicit-LOD offset sample mode");
        const u32 binding = ctx.insn.Bits(54, 5);
        if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding)
            return ctx.Fail("native texture descriptor buffer conflict");
        ctx.program.result.required_texture_buffer = binding;
        const auto copy = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target |
                 (u64{15} << 39) | (u64{source} << 20));
        };
        // Coordinates and metadata are vector pairs. Snapshot them
        // before packing the selected result channels over any aliases.
        copy(ScratchA, source_a); copy(ScratchB, source_a + 1);
        copy(ScratchC, source_b); copy(ScratchD, source_b + 1);
        ctx.Emit(MaxwellOp::Tex | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
             (u64{ScratchC} << 20) | (u64{2} << 28) | (u64{mask} << 31) |
             (u64{ctx.insn.Bits(40, 14)} << 36) | (u64{ctx.insn.Bits(90, 1)} << 49) |
             (u64{7} << 51) | (u64{1} << 54) | (u64{3} << 55));
        for (u32 component = 0; component < count; ++component)
            copy(component < 2 ? static_cast<u32>(ctx.dest) + component : second_dest + component - 2,
                 ScratchA + component);
        return Outcome::Lowered;
    }
    if (dimension == 7 && !depth_compare && !half && !ctx.insn.Bits(76, 2) &&
        ((ctx.insn.Bits(60, 1) && lod == 0) || (!ctx.insn.Bits(60, 1) && lod == 3))) {
        const bool scalar = ctx.insn.Bits(60, 1);
        if (!mask || ctx.insn.Bits(76, 2) || ctx.insn.Bits(81, 3) != 7 ||
            ctx.insn.Bits(59, 1) || ctx.insn.Bits(40, 14) > 0x1fff || ctx.insn.Bits(54, 5) >= 18 ||
            (source_a & (scalar ? 1 : 3)) || (scalar && (source_b & 1)) ||
            source_a >= (scalar ? 248U : 245U) || source_b >= 248 ||
            ctx.dest >= 248 || (std::popcount(mask) > 1 && (ctx.dest & 1)) ||
            (std::popcount(mask) > 2 && (!split || second_dest >= 248)) ||
            (std::popcount(mask) > 3 && (second_dest & 1)))
            return ctx.Fail("native scalar cube array sample mode");
        const u32 binding = ctx.insn.Bits(54, 5);
        if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding)
            return ctx.Fail("native texture descriptor buffer conflict");
        ctx.program.result.required_texture_buffer = binding;
        const auto copy = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
        };
        copy(ScratchA, source_a);
        copy(ScratchB, source_a + 1);
        copy(ScratchC, scalar ? source_b : source_a + 2);
        copy(ScratchD, scalar ? source_b + 1 : source_a + 3);
        ctx.Emit(MaxwellOp::Tex | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
             (u64{scalar ? 255U : source_b} << 20) | (u64{7} << 28) | (u64{mask} << 31) |
             (u64{ctx.insn.Bits(40, 14)} << 36) | (u64{ctx.insn.Bits(90, 1)} << 49) |
             (u64{7} << 51) | (u64{lod} << 55));
        for (u32 component = 0; component < static_cast<u32>(std::popcount(mask)); ++component)
            copy(component < 2 ? static_cast<u32>(ctx.dest) + component : second_dest + component - 2,
                 ScratchA + component);
        return Outcome::Lowered;
    }
    if (dimension == 7 && depth_compare && lod == 0 && !split && mask == 1 &&
        !ctx.insn.Bits(60, 1) && !ctx.insn.Bits(76, 2)) {
        if (ctx.insn.Bits(60, 1) || ctx.insn.Bits(76, 2) || ctx.insn.Bits(81, 3) != 7 ||
            ctx.insn.Bits(59, 1) || ctx.insn.Bits(40, 14) > 0x1fff || ctx.insn.Bits(54, 5) >= 18 ||
            (source_a & 3) || source_a > 244 || source_b >= 248 || ctx.dest >= 248)
            return ctx.Fail("native cube array depth comparison sample mode");
        const u32 binding = ctx.insn.Bits(54, 5);
        if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding)
            return ctx.Fail("native texture descriptor buffer conflict");
        ctx.program.result.required_texture_buffer = binding;
        ctx.Emit(MaxwellOp::Tex | ctx.predicate | ctx.dest | (u64{source_a} << 8) |
             (u64{source_b} << 20) | (u64{7} << 28) | (u64{1} << 31) |
             (u64{ctx.insn.Bits(40, 14)} << 36) | (u64{ctx.insn.Bits(90, 1)} << 49) |
             (u64{1} << 50) | (u64{7} << 51));
        return Outcome::Lowered;
    }
    const bool aoffi = ctx.insn.Bits(76, 1);
    if (dimension == 1 && !half && !depth_compare && ctx.insn.Bits(60, 1) && !ctx.insn.Bits(77, 1) &&
        (lod == 2 || (lod <= 1 && (mask == 5 || mask == 6 || aoffi)))) {
        const u32 count = std::popcount(mask), binding = ctx.insn.Bits(54, 5);
        if (half || depth_compare || !mask || !ctx.insn.Bits(60, 1) || ctx.insn.Bits(77, 1) || (aoffi && lod > 1) ||
            ctx.insn.Bits(81, 3) != 7 || ctx.insn.Bits(59, 1) || ctx.insn.Bits(40, 14) > 0x1fff ||
            binding >= 18 || ((lod == 2 || aoffi) && (source_a & 1)) || source_a >= 248 || source_b >= 248 ||
            ctx.dest >= 248 || (count > 1 && ((ctx.dest & 1) || ctx.dest + 1 >= 248)) ||
            (count <= 2 ? split : !split || second_dest >= 248) ||
            (count == 4 && ((second_dest & 1) || second_dest + 1 >= 248)))
            return ctx.Fail("native biased texture sample mode");
        const bool bindless = ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding;
        if (!bindless) ctx.program.result.required_texture_buffer = binding;
        const auto copy = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
        };
        if (bindless) {
            ctx.Emit(MaxwellOp::MovCbufPt | ExtendedScratch8 | (u64{15} << 39) |
                 (u64{ctx.insn.Bits(40, 14)} << 20) | (u64{binding} << 34));
            if (lod == 2 || aoffi) copy(ExtendedScratch9, source_b);
        }
        if (lod != 2 && !aoffi) { copy(ScratchA, source_a); copy(ScratchB, source_b); }
        ctx.Emit((bindless ? MaxwellOp::TexBindless : MaxwellOp::Tex) | ctx.predicate | ScratchA |
             (u64{lod == 2 || aoffi ? source_a : ScratchA} << 8) | (u64{bindless ? ExtendedScratch8 : lod == 2 || aoffi ? source_b : 255U} << 20) |
             (u64{2} << 28) | (u64{mask} << 31) | (u64{7} << 51) |
             (u64{ctx.insn.Bits(90, 1)} << 49) | (u64{lod} << (bindless ? 37 : 55)) |
             (u64{aoffi} << (bindless ? 36 : 54)) |
             (bindless ? 0 : u64{ctx.insn.Bits(40, 14)} << 36));
        for (u32 component = 0; component < count; ++component)
            copy(component < 2 ? static_cast<u32>(ctx.dest) + component : second_dest + component - 2,
                 ScratchA + component);
        return Outcome::Lowered;
    }
    if (dimension == 5 && depth_compare && lod <= 1 && !split && mask == 1 &&
        ctx.insn.Bits(60, 1) && !ctx.insn.Bits(76, 2)) {
        if (!ctx.insn.Bits(60, 1) || ctx.insn.Bits(76, 2) || ctx.insn.Bits(81, 3) != 7 ||
            ctx.insn.Bits(59, 1) || ctx.insn.Bits(40, 14) > 0x1fff || ctx.insn.Bits(54, 5) >= 18 ||
            (source_a & 1) || (source_b & 1) || source_a + 1 >= ctx.program.reserved_register || source_b + 1 >= ctx.program.reserved_register || ctx.dest >= ctx.program.reserved_register)
            return ctx.Fail("native array depth comparison sample mode");
        const u32 binding = ctx.insn.Bits(54, 5);
    if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding)
        return ctx.Fail("native texture descriptor buffer conflict");
    ctx.program.result.required_texture_buffer = binding;
        for (u32 i = 0; i < 3; ++i) {
            const u32 source = i < 2 ? source_a + i : source_b;
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | (ScratchA + i) |
                 (u64{15} << 39) | (u64{source} << 20));
        }
        ctx.Emit(MaxwellOp::Tex | ctx.predicate | ctx.dest | (u64{ScratchA} << 8) |
             (u64{source_b + 1} << 20) | (u64{3} << 28) | (u64{1} << 31) |
             (u64{ctx.insn.Bits(40, 14)} << 36) | (u64{ctx.insn.Bits(90, 1)} << 49) |
             (u64{1} << 50) | (u64{7} << 51) | (u64{lod} << 55));
        return Outcome::Lowered;
    }
    if (dimension == 5 && (lod == 2 || lod == 3) && !half && ctx.insn.Bits(60, 1) &&
        !depth_compare && !ctx.insn.Bits(76, 2)) { // [merge-tex-array2d-bias]
        // Array2D bias (LB) and explicit-LOD (LL) samples split {array, x} and
        // {y, bias or LOD} across the two sources.
        const u32 count = static_cast<u32>(std::popcount(mask));
        if (half || !ctx.insn.Bits(60, 1) || depth_compare || !mask ||
            (count <= 2 ? split : !split) ||
            ctx.insn.Bits(76, 2) || ctx.insn.Bits(81, 3) != 7 || ctx.insn.Bits(59, 1) ||
            ctx.insn.Bits(40, 14) > 0x1fff || ctx.insn.Bits(54, 5) >= 18 ||
            (source_a & 1) || (source_b & 1) || source_a >= 249 || source_b >= 249 ||
            ctx.dest >= 254 || (count > 1 && (ctx.dest & 1)) ||
            (split && (second_dest >= 254 || (count == 4 && (second_dest & 1)))))
            return ctx.Fail("native Array2D bias/LOD texture mode");
        // Any descriptor binding (StarFox uses 0, S19; the path was written for 2), one per program as elsewhere.
        const u32 binding = ctx.insn.Bits(54, 5);
        if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding)
            return ctx.Fail("native texture descriptor buffer conflict");
        ctx.program.result.required_texture_buffer = binding;
        const auto copy = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target |
                 (u64{15} << 39) | (u64{source} << 20));
        };
        // Snapshot the sources first: the results may overwrite them (dest == source_b).
        copy(ScratchA, source_a);
        copy(ScratchB, source_a + 1);
        copy(ScratchC, source_b);
        copy(ScratchD, source_b + 1);
        ctx.Emit(MaxwellOp::Tex | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
             (u64{ScratchD} << 20) | (u64{3} << 28) | (u64{mask} << 31) |
             (u64{ctx.insn.Bits(40, 14)} << 36) | (u64{ctx.insn.Bits(90, 1)} << 49) |
             (u64{7} << 51) | (u64{lod} << 55));
        for (u32 component = 0; component < count; ++component)
            copy(component < 2 ? static_cast<u32>(ctx.dest) + component : second_dest + component - 2,
                 ScratchA + component);
        return Outcome::Lowered;
    }
    if (!half && ctx.insn.Bits(60, 1) && !depth_compare && !ctx.insn.Bits(76, 2) &&
        ((dimension == 3 && lod <= 3) || (dimension == 2 && lod <= 2))) {
        // [merge-tex-3d-bias] 3D bias (lod 2) takes the bias value from the register after Z, like cube explicit LOD.
        // Cube bias (lod 2, Donkey Kong Bananza) does the same.
        const bool lod_register = (dimension == 3 && lod >= 2) || (dimension == 2 && lod == 2);
        const u32 components = static_cast<u32>(std::popcount(mask));
        if (!ctx.insn.Bits(60, 1) || depth_compare || components == 0 ||
            ctx.insn.Bits(76, 2) || ctx.insn.Bits(81, 3) != 7 ||
            ctx.insn.Bits(59, 1) || ctx.insn.Bits(40, 14) > 0x1fff || ctx.insn.Bits(54, 5) >= 18 ||
            (source_a & 1) || (lod_register && (source_b & 1)) || source_a >= 249 || source_b >= 249 ||
            ctx.dest == 255 || (components > 1 && ((ctx.dest & 1) || ctx.dest >= 254)) ||
            (components > 2 && (!split || second_dest >= 248)) ||
            (components == 4 && (second_dest & 1)))
            return ctx.Fail("native cube explicit-LOD sample mode");
        const u32 binding = ctx.insn.Bits(54, 5);
        const bool bindless = ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding;
        if (!bindless) ctx.program.result.required_texture_buffer = binding;
        const auto copy = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
        };
        copy(bindless ? ScratchC : ScratchA, source_a);
        copy(bindless ? ScratchD : ScratchB, source_a + 1);
        copy(bindless ? ScratchE : ScratchC, source_b);
        if (bindless) {
            // Scratch descriptors must not merge with an unrelated value on the
            // skipped path; only the texture operation needs predication.
            ctx.Emit(MaxwellOp::MovCbufPt | ScratchA | (u64{15} << 39) |
                 (u64{ctx.insn.Bits(40, 14)} << 20) | (u64{binding} << 34));
            if (lod_register) copy(ScratchB, source_b + 1);
        }
        ctx.Emit((bindless ? MaxwellOp::TexBindless : MaxwellOp::Tex) | ctx.predicate | ScratchA | (u64{bindless ? ScratchC : ScratchA} << 8) |
             (u64{bindless ? ScratchA : lod_register ? source_b + 1 : 255U} << 20) | (u64{dimension == 3 ? 6U : 4U} << 28) | (u64{mask} << 31) |
             (bindless ? 0 : u64{ctx.insn.Bits(40, 14)} << 36) | (u64{ctx.insn.Bits(90, 1)} << 49) |
             (u64{7} << 51) | (u64{lod} << (bindless ? 37 : 55)));
        for (u32 component = 0; component < components; ++component)
            copy(component < 2 ? static_cast<u32>(ctx.dest) + component : second_dest + component - 2,
                 ScratchA + component);
        return Outcome::Lowered;
    }
    if (split) {
        for (u32 i = 0; i < rgba_masks.size(); ++i) if (rgba_masks[i] == mask) swizzle = i;
    } else {
        for (u32 i = 0; i < rg_masks.size(); ++i) if (rg_masks[i] == mask) swizzle = i;
    }
    // SM70 scalar coordinates and split RG/BA destinations match TEXS.
    // Descriptor offsets are words in both encodings, but only native
    // explicitly encodes the constant-buffer binding.
    if (!ctx.insn.Bits(60, 1) || (dimension != 1 && dimension != 5) ||
        swizzle == ~0U || ctx.insn.Bits(76, 2) ||
        ctx.insn.Bits(81, 3) != 7 || (lod > 1 && (lod != 3 || dimension != 1 || depth_compare)) ||
        (lod == 3 && ((source_a & 1) || source_a >= 249)) ||
        ctx.insn.Bits(59, 1) ||
        ctx.insn.Bits(40, 14) > 0x1fff || ctx.insn.Bits(54, 5) >= 18 ||
        ctx.dest == 255 || (!half && mask & (mask - 1) && ((ctx.dest & 1) || ctx.dest >= 254)) ||
        (!half && split && mask == 15 && ((second_dest & 1) || second_dest >= 254)) ||
        (depth_compare && (dimension != 1 || split || mask != 1 || (source_a & 1) || source_a >= 249)) ||
        (dimension == 5 && ((source_a & 1) || source_a >= 249))) {
        // General 0xb60 TEX lowering (ported from zortos293/lichii nx2 lower_to_maxwell.h:general_tex):
        // handles ARRAY_2D/ARRAY_CUBE/3D/2D/1D, bias/explicit-LOD/LZ, depth_compare, offsets, NDV,
        // mixed descriptor banks via TEX.B, and packed FP16 outputs. Preserves Vibeden's non-scalar
        // 3D LL+offsets layout (coordinates in Ra, metadata in Rb); other non-scalar >=5 operand
        // forms (e.g. ARRAY_2D LB+DC) pack 4 values in Ra and the rest in Rb per SM86 encoding.
        constexpr std::array<u32, 8> coordinate_count{1, 2, 3, 3, 2, 3, 0, 4};
        constexpr std::array<u32, 8> maxwell_type{0, 2, 4, 6, 1, 3, 0, 7};
        const u32 binding = ctx.insn.Bits(54, 5);
        const bool offsets = ctx.insn.Bits(76, 1) != 0;
        const u32 ndv = ctx.insn.Bits(77, 1);
        const bool has_lod = lod == 2 || lod == 3 || lod == 6 || lod == 7;
        const u32 coordinates = coordinate_count[dimension];
        const u32 values = coordinates + (has_lod ? 1U : 0U) + (offsets ? 1U : 0U) + (depth_compare ? 1U : 0U);
        const bool scalar = ctx.insn.Bits(60, 1) != 0;
        const bool nonscalar_3d_ll_offset = !scalar && dimension == 2 && lod == 3 && offsets && !depth_compare;
        const u32 in_a = nonscalar_3d_ll_offset ? coordinates : (values <= 4 ? (values + 1) / 2 : 4U);
        const u32 limit = std::min(246U, ctx.program.reserved_register);
        const u32 components = static_cast<u32>(std::popcount(mask));
        if (dimension == 6 || ctx.insn.Bits(81, 3) != 7 || ctx.insn.Bits(59, 1) ||
            ctx.insn.Bits(40, 14) > 0x1fff || binding >= 18 ||
            (lod > 3 && lod != 6 && lod != 7) || (depth_compare && mask != 1) || !mask ||
            (source_a != 255 && source_a + in_a > limit) ||
            (values > in_a && source_b != 255 && source_b + (values - in_a) > limit) ||
            (ctx.dest != 255 && ctx.dest + (half ? (components > 2 && !split ? 2U : 1U)
                                                 : (split ? std::min(components, 2U) : components)) > limit) ||
            (split && components > 2 && second_dest + (half ? 1U : (components - 2)) > limit))
            return ctx.Fail("native texture mode or descriptor binding");
        const bool second_buffer =
            ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding;
        if (!second_buffer) ctx.program.result.required_texture_buffer = binding;
        const u32 meta_count = (second_buffer ? 1U : 0U) + (has_lod ? 1U : 0U) +
                               (offsets ? 1U : 0U) + (depth_compare ? 1U : 0U);
        // Maxwell TEX increments meta_reg++ after reading the last metadata word; R254++ overflows into RZ.
        const bool use_extended_meta = coordinates + meta_count > 4;
        if ((use_extended_meta || half) && ctx.program.reserved_register > ExtendedScratch6)
            return ctx.Fail("native texture scratch register reserve");
        const u32 meta_base = use_extended_meta ? ExtendedScratch6 : (ScratchA + coordinates);
        const auto value = [&](u32 i) -> u32 {
            if (i < in_a) return source_a == 255 ? 255U : source_a + i;
            return source_b == 255 ? 255U : source_b + (i - in_a);
        };
        const auto copy = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
        };
        for (u32 i = 0; i < coordinates; ++i) copy(ScratchA + i, value(i));
        u32 meta = meta_base, next = coordinates;
        if (second_buffer) {
            ctx.Emit(MaxwellOp::MovCbufPt | meta++ | (u64{15} << 39) |
                 (u64{ctx.insn.Bits(40, 14)} << 20) | (u64{binding} << 34));
        }
        if (has_lod) copy(meta++, value(next++));
        if (offsets) copy(meta++, value(next++));
        if (depth_compare) copy(meta++, value(next++));
        if (second_buffer) {
            ctx.Emit(MaxwellOp::TexBindless | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
                 (u64{meta_base} << 20) | (u64{maxwell_type[dimension]} << 28) | (u64{mask} << 31) |
                 (u64{ndv} << 35) | (u64{offsets} << 36) | (u64{lod} << 37) |
                 (u64{ctx.insn.Bits(90, 1)} << 49) | (u64{depth_compare} << 50) | (u64{7} << 51));
        } else {
            ctx.Emit(MaxwellOp::Tex | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
                 (u64{meta == meta_base ? 255U : meta_base} << 20) |
                 (u64{maxwell_type[dimension]} << 28) | (u64{mask} << 31) | (u64{ndv} << 35) |
                 (u64{ctx.insn.Bits(40, 14)} << 36) | (u64{ctx.insn.Bits(90, 1)} << 49) |
                 (u64{depth_compare} << 50) | (u64{7} << 51) | (u64{offsets} << 54) | (u64{lod} << 55));
        }
        if (half) {
            const auto pack = [&](u32 target, u32 low, u32 high) {
                if (target == 255) return;
                ctx.Emit(MaxwellOp::F2FRegister | ctx.predicate | ExtendedScratch6 | (u64{1} << 8) | (u64{2} << 10) |
                     (u64{low} << 20));
                ctx.Emit(MaxwellOp::F2FRegister | ctx.predicate | ExtendedScratch7 | (u64{1} << 8) | (u64{2} << 10) |
                     (u64{high} << 20));
                ctx.Emit(MaxwellOp::IScaddRegister | ctx.predicate | target | (u64{ExtendedScratch7} << 8) |
                     (u64{ExtendedScratch6} << 20) | (u64{16} << 39));
            };
            pack(static_cast<u32>(ctx.dest), ScratchA, components > 1 ? ScratchB : 255U);
            if (components > 2) {
                pack(split ? second_dest : (ctx.dest == 255 ? 255U : static_cast<u32>(ctx.dest) + 1),
                     ScratchC, components > 3 ? ScratchD : 255U);
            }
            return Outcome::Lowered;
        }
        for (u32 component = 0; component < components; ++component) {
            u32 target = 255;
            if (!split || component < 2) target = ctx.dest == 255 ? 255U : static_cast<u32>(ctx.dest) + component;
            else target = second_dest + (component - 2);
            if (target != 255) copy(target, ScratchA + component);
        }
        return Outcome::Lowered;
    }
    const u32 binding = ctx.insn.Bits(54, 5);
    if (ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding) {
        if (half || dimension != 1 || depth_compare || lod > 1)
            return ctx.Fail("native mixed-bank texture sample mode");
        const auto copy = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
        };
        copy(ScratchA, source_a);
        copy(ScratchB, source_b);
        ctx.Emit(MaxwellOp::MovCbufPt | ScratchD | (u64{15} << 39) |
             (u64{ctx.insn.Bits(40, 14)} << 20) | (u64{binding} << 34));
        ctx.Emit(MaxwellOp::TexBindless | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
             (u64{ScratchD} << 20) | (u64{2} << 28) | (u64{mask} << 31) |
             (u64{lod} << 37) | (u64{7} << 51) | (u64{ctx.insn.Bits(90, 1)} << 49));
        const u32 count = std::popcount(mask);
        for (u32 component = 0; component < count; ++component)
            copy(component < 2 ? static_cast<u32>(ctx.dest) + component : second_dest + component - 2,
                 ScratchA + component);
        return Outcome::Lowered;
    }
    ctx.program.result.required_texture_buffer = binding;
    ctx.Emit((half ? MaxwellOp::TexsF16 : MaxwellOp::TexsF32) | ctx.predicate | ctx.dest | (u64{ctx.Reg(24)} << 8) |
         (u64{ctx.Reg(32)} << 20) | (u64{ctx.Reg(64)} << 28) |
         (u64{ctx.insn.Bits(40, 14)} << 36) | (u64{ctx.insn.Bits(90, 1)} << 49) |
         (u64{swizzle} << 50) | (u64{dimension == 5 ? (lod ? 8U : 7U) : depth_compare ? (lod ? 6U : 4U) : (lod == 3 ? 3U : lod ? 2U : 1U)} << 53));
    return Outcome::Lowered;
}

/// The general bindless sample of 0x361 (TEX.B, the handle in the operand list) and 0xf60 (the handle in a uniform
/// register), ported from zortos293/lichii e30c43d (lower_to_maxwell.h, general_tex of case 0xb60/0xf60/0x361). The
/// native operand list is the coordinates (array index first), the handle (0x361 only), the LOD or bias, the offsets
/// and the depth reference; up to four values are packed as halves of Ra and Rb (1+1, 2+1, 2+2), five or more keep
/// the coordinates in Ra; an unpacked 0x361 (bit 60 clear) keeps the coordinates in Ra and the rest in Rb. Maxwell
/// TEX.B takes the coordinates in Ra and the handle, LOD, offsets and reference in Rb, in that order. The coordinates
/// go to R250..; the meta list to R246.. for 0xf60, as in the reference (a program with a uniform handle reserves the
/// uniform bank, so its reserve starts below R238 and R246..R249 are the lowering's), and right after the coordinates
/// for 0x361, whose program may hold live values in R246..R249 (registers.h). The Maxwell translator advances the
/// meta register after every read and refuses to reach R255, so R250..R253 hold four values at most there. TEX.B samples into R250.. and the packed channels are copied out; half results (bit 79) are packed two per
/// register as Maxwell TEXS.F16 does, in place. Used only for the forms the specific paths below do not take (S19).
inline Outcome LowerBindlessSampleGeneral(Context& ctx, u32 handle) {
    const bool uniform_handle = ctx.opcode == 0xf60;
    const u32 dimension = ctx.insn.Bits(61, 3), lod = ctx.insn.Bits(87, 3), mask = ctx.insn.Bits(72, 4);
    const u32 source_a = ctx.Reg(24), source_b = ctx.Reg(32), second = ctx.Reg(64);
    const bool offsets = ctx.insn.Bits(76, 1) != 0, depth = ctx.insn.Bits(78, 1) != 0, half = ctx.insn.Bits(79, 1) != 0;
    constexpr std::array<u32, 8> coordinate_count{1, 2, 3, 3, 2, 3, 0, 4};
    constexpr std::array<u32, 8> maxwell_type{0, 2, 4, 6, 1, 3, 0, 7};
    const bool has_lod = lod == 2 || lod == 3 || lod == 6 || lod == 7;
    const char* const refusal = uniform_handle ? "native uniform-handle texture sample mode" : "native bindless sample mode";
    if (dimension == 6 || ctx.insn.Bits(77, 1) || ctx.insn.Bits(81, 3) != 7 ||
        ctx.insn.Bits(59, 1) != (uniform_handle ? 0U : 1U) ||
        (uniform_handle ? handle == ~0U || handle >= ExtendedScratch6 || ctx.insn.Bits(46, 13)
                        : ctx.insn.Bits(40, 19) || lod > 3) ||
        (lod > 3 && lod != 6 && lod != 7) || (depth && mask != 1) || !mask)
        return ctx.Fail(refusal);
    const u32 coordinates = coordinate_count[dimension];
    const u32 handle_slot = uniform_handle ? 0U : 1U;
    const u32 meta_count = 1U + (has_lod ? 1U : 0U) + (offsets ? 1U : 0U) + (depth ? 1U : 0U);
    const u32 count = coordinates + handle_slot + meta_count - 1U;
    const u32 in_a = !uniform_handle && !ctx.insn.Bits(60, 1) ? coordinates
                   : count <= 4 ? (count + 1) / 2 : !uniform_handle ? coordinates : 4U;
    const auto value = [&](u32 i) -> u32 {
        if (i < in_a) return source_a == 255 ? 255U : source_a + i;
        return source_b == 255 ? 255U : source_b + (i - in_a);
    };
    const u32 limit = ctx.program.reserved_register;
    const u32 components = std::popcount(mask);
    const bool split = second != 255;
    // Half results pack two channels per register: (c0, c1) into Rd, (c2, c3) into the second destination, or into
    // Rd + 1 when that is RZ (S19-B1: the second register was not counted and Rd = 219 wrote R220 of the reserve).
    const u32 dest_count = half ? (components > 2 && !split ? 2U : 1U) : split ? std::min(components, 2U) : components;
    const u32 second_count = half ? 1U : components - 2;
    if ((uniform_handle ? coordinates > 4 || meta_count > 4 || ctx.program.register_limit > ExtendedScratch6
                        : coordinates + meta_count > 4) ||
        (source_a != 255 && source_a + in_a > limit) ||
        (count > in_a && source_b != 255 && source_b + (count - in_a) > limit) ||
        (ctx.dest != 255 && ctx.dest + dest_count > limit) ||
        (split && components > 2 && second + second_count > limit))
        return ctx.Fail(refusal);
    const u32 texture_handle = uniform_handle ? handle : value(coordinates);
    // A uniform handle lives in the uniform bank, above the native limit by design.
    if (!uniform_handle && texture_handle >= limit) return ctx.Fail(refusal);
    const auto copy = [&](u32 target, u32 source) {
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
    };
    for (u32 i = 0; i < coordinates; ++i) copy(ScratchA + i, value(i));
    const u32 meta_base = uniform_handle ? ExtendedScratch6 : ScratchA + coordinates;
    u32 meta = meta_base, next = coordinates + handle_slot;
    copy(meta++, texture_handle);
    if (has_lod) copy(meta++, value(next++));
    if (offsets) copy(meta++, value(next++));
    if (depth) copy(meta++, value(next++));
    ctx.Emit(MaxwellOp::TexBindless | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{meta_base} << 20) |
         (u64{maxwell_type[dimension]} << 28) | (u64{mask} << 31) | (u64{offsets} << 36) | (u64{lod} << 37) |
         (u64{ctx.insn.Bits(90, 1)} << 49) | (u64{depth} << 50) | (u64{7} << 51));
    if (half) {
        // (c0, c1) into the first destination, (c2, c3) into the second, the first of each pair in the low half: F2F
        // writes each half in the low 16 bits (in place: the floats are not read again), ISCADD Rd = (hi << 16) + lo.
        const auto pack = [&](u32 target, u32 low, u32 high) {
            if (target == 255) return;
            ctx.Emit(MaxwellOp::F2FRegister | ctx.predicate | low | (u64{1} << 8) | (u64{2} << 10) | (u64{low} << 20));
            if (high == 255) {
                copy(target, low);
                return;
            }
            ctx.Emit(MaxwellOp::F2FRegister | ctx.predicate | high | (u64{1} << 8) | (u64{2} << 10) | (u64{high} << 20));
            ctx.Emit(MaxwellOp::IScaddRegister | ctx.predicate | target | (u64{high} << 8) | (u64{low} << 20) |
                 (u64{16} << 39));
        };
        pack(static_cast<u32>(ctx.dest), ScratchA, components > 1 ? ScratchB : 255U);
        if (components > 2)
            pack(split ? second : (ctx.dest == 255 ? 255U : static_cast<u32>(ctx.dest) + 1), ScratchC,
                 components > 3 ? ScratchD : 255U);
        return Outcome::Lowered;
    }
    for (u32 i = 0; i < components; ++i) {
        const u32 target = !split || i < 2 ? (ctx.dest == 255 ? 255U : static_cast<u32>(ctx.dest) + i) : second + (i - 2);
        if (target != 255) copy(target, ScratchA + i);
    }
    return Outcome::Lowered;
}

/// 0x361: Scalar bindless cube sample: XY, then Z and descriptor handle.
inline Outcome LowerBindlessCubeSample(Context& ctx) {
    const u32 a = ctx.Reg(24), b = ctx.Reg(32);
    // S19 (StarFox, PRAGMATA, Kirby Air Riders): packed 1D, 3D and ARRAY_1D, and packed 2D with LZ/LB/LL, which the
    // specific paths below refuse.
    if (ctx.insn.Bits(60, 1) && (ctx.insn.Bits(61, 3) == 0 || ctx.insn.Bits(61, 3) == 2 ||
                                 ctx.insn.Bits(61, 3) == 4 ||
                                 (ctx.insn.Bits(61, 3) == 1 && ctx.insn.Bits(87, 3) != 0)))
        return LowerBindlessSampleGeneral(ctx, 255);
    if ((ctx.insn.words[1] & ~0xffU) == 0x38000000) {
        // Rb holds the descriptor handle, then the texel offset (bit 76) and then the depth reference (bit 78), the same
        // order as Maxwell's TEX.B meta registers (handle, LOD, offsets, reference) and as the source list Mesa NAK builds
        // (nak_nir_lower_tex.c: src1 = handle, lod, offset, z_cmpr), so Rb is passed through as is.
        const bool offset = ctx.insn.Bits(76, 1), depth = ctx.insn.Bits(78, 1);
        const u32 mask = ctx.insn.Bits(72, 4), count = std::popcount(mask), second = ctx.Reg(64);
        const u32 limit = ctx.program.reserved_register;
        if ((ctx.insn.words[2] & ~(0x04000000U | 0x1000U | 0x4000U)) != 0x001e01ff && count > 1) {
            // Two to four components (Kirby Air Riders: RGB and RGBA): Maxwell TEX.B packs the enabled components in
            // consecutive registers, which go to Rd, Rd + 1 and the second destination at 64, as for the cube form.
            if ((ctx.insn.words[2] & ~(0x04000000U | 0x1000U | 0x4000U | 0xfffU)) != 0x001e0000 ||
                (a & 1) || a + 1 >= limit || b + (offset ? 1U : 0U) + (depth ? 1U : 0U) >= limit ||
                (ctx.dest & 1) || ctx.dest + 1 >= limit ||
                (count <= 2 ? second != 255 : second >= limit) ||
                (count == 4 && ((second & 1) || second + 1 >= limit)))
                return ctx.Fail("native bindless 2D sample mode");
            ctx.Emit(MaxwellOp::TexBindless | ctx.predicate | ScratchA | (u64{a} << 8) |
                 (u64{b} << 20) | (u64{2} << 28) | (u64{mask} << 31) |
                 (u64{offset} << 36) | (u64{depth} << 50) | (u64{7} << 51) | (u64{ctx.insn.Bits(90, 1)} << 49));
            for (u32 component = 0; component < count; ++component)
                ctx.Emit(MaxwellOp::MovRegister | ctx.predicate |
                     (component < 2 ? static_cast<u32>(ctx.dest) + component : second + component - 2) |
                     (u64{15} << 39) | (u64{ScratchA + component} << 20));
            return Outcome::Lowered;
        }
        if ((ctx.insn.words[2] & ~(0x04000000U | 0x1000U | 0x4000U)) != 0x001e01ff ||
            (a & 1) || a > 248 || b > 253U - (offset ? 1U : 0U) - (depth ? 1U : 0U) || ctx.dest > 247)
            return ctx.Fail("native bindless 2D sample mode");
        ctx.Emit(MaxwellOp::TexBindless | ctx.predicate | ctx.dest | (u64{a} << 8) |
             (u64{b} << 20) | (u64{2} << 28) | (u64{1} << 31) |
             (u64{offset} << 36) | (u64{depth} << 50) | (u64{7} << 51) | (u64{ctx.insn.Bits(90, 1)} << 49));
        return Outcome::Lowered;
    }
    if ((ctx.insn.words[1] & ~0xffU) == 0xb8000000U) {
        // ARRAY_2D, implicit LOD or LZ: the values are (layer, x | y, handle), the first half in Ra (Kirby Air Riders:
        // 26247361 b8000028 009e03ff). Ported from zortos293/lichii nx2 e30c43dc (lower_to_maxwell.h, the general TEX
        // path for 0x361): the coordinates go to R250..R252, the handle to R246, TEX.B type ARRAY_2D samples into the
        // scratch registers and the packed components are copied out. Offsets, depth reference, explicit LOD and half
        // results stay refused here.
        const u32 mask = ctx.insn.Bits(72, 4), lod = ctx.insn.Bits(87, 3), second = ctx.Reg(64);
        const u32 count = std::popcount(mask), limit = std::min(246U, ctx.program.reserved_register);
        const bool split = second != 255;
        if ((ctx.insn.words[2] & ~(0x04000000U | 0x03800000U | 0xfffU)) != 0x001e0000 || lod > 1 || !mask ||
            a == 255 || a + 2 > limit || b == 255 || b + 2 > limit ||
            (ctx.dest != 255 && ctx.dest + (split ? std::min(count, 2U) : count) > limit) ||
            (split && count > 2 && second + (count - 2) > limit))
            return ctx.Fail("native bindless array sample mode");
        const auto copy = [&](u32 target, u32 source) {
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
        };
        copy(ScratchA, a); copy(ScratchB, a + 1); copy(ScratchC, b);
        copy(ExtendedScratch6, b + 1);
        ctx.Emit(MaxwellOp::TexBindless | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{ExtendedScratch6} << 20) |
             (u64{3} << 28) | (u64{mask} << 31) | (u64{lod} << 37) | (u64{ctx.insn.Bits(90, 1)} << 49) | (u64{7} << 51));
        for (u32 component = 0; component < count; ++component) {
            const u32 target = !split || component < 2 ? (ctx.dest == 255 ? 255U : static_cast<u32>(ctx.dest) + component)
                                                       : second + component - 2;
            if (target != 255) copy(target, ScratchA + component);
        }
        return Outcome::Lowered;
    }
    const bool scalar = ctx.insn.Bits(60, 1);
    const u32 mask = ctx.insn.Bits(72, 4), lod = ctx.insn.Bits(87, 3);
    const u32 second = ctx.Reg(64), count = std::popcount(mask);
    const u32 limit = ctx.program.reserved_register;
    if ((ctx.insn.words[1] & ~0xffU) != (scalar ? 0x78000000U : 0x68000000U) ||
        (ctx.insn.words[2] & ~(0x07800fffU)) != 0x001e0000 ||
        (mask != 1 && mask != 3 && mask != 7 && mask != 15) ||
        (lod != 0 && lod != 1 && lod != 3) || (scalar && lod == 3) ||
        a + (scalar ? 1 : 2) >= limit || b + (scalar || lod == 3 ? 1 : 0) >= limit ||
        (scalar && (a & 1)) || ctx.dest >= limit ||
        (count > 1 && ((ctx.dest & 1) || ctx.dest + 1 >= limit)) ||
        (count <= 2 ? second != 255 : second >= limit) ||
        (count == 4 && ((second & 1) || second + 1 >= limit)))
        return ctx.Fail("native bindless cube sample mode");
    const auto copy = [&](u32 target, u32 source) {
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
    };
    copy(ScratchC, a); copy(ScratchD, a + 1); copy(ScratchE, scalar ? b : a + 2);
    copy(ScratchA, scalar ? b + 1 : b);
    if (lod == 3) copy(ScratchB, b + 1);
    ctx.Emit(MaxwellOp::TexBindless | ctx.predicate | ScratchA | (u64{ScratchC} << 8) |
         (u64{ScratchA} << 20) | (u64{6} << 28) | (u64{mask} << 31) | (u64{lod} << 37) |
         (u64{7} << 51) | (u64{ctx.insn.Bits(90, 1)} << 49));
    for (u32 component = 0; component < count; ++component)
        copy(component < 2 ? static_cast<u32>(ctx.dest) + component : second + component - 2,
             ScratchA + component);
    return Outcome::Lowered;
}

/// 0xf60, 2D with a depth reference or an explicit LOD in Rb: the coordinates from the aligned pair Ra, then TEX.B
/// with the handle and the Rb value as its meta registers.
inline Outcome LowerUniformHandleSample2DMeta(Context& ctx, u32 a, u32 b, u32 handle, bool depth, u32 sample_lod) {
    const u32 mask = ctx.insn.Bits(72, 4), count = std::popcount(mask), second = ctx.Reg(64);
    const u32 limit = ctx.program.reserved_register;
    if ((ctx.insn.words[1] & ~0x3fffU) != 0x30000000U || (depth && sample_lod == 3) || sample_lod == 2 ||
        sample_lod > 3 || (depth && mask != 1) ||
        (ctx.insn.words[2] & ~(0x04000000U | 0x00800000U | 0x01000000U | 0x4000U | 0xfffU)) != 0x081e0000 || !mask ||
        handle == ~0U || (a & 1) || a + 1 >= limit || b >= limit || ctx.dest >= limit ||
        (count > 1 && ((ctx.dest & 1) || ctx.dest + 1 >= limit)) ||
        (count <= 2 ? second != 255 : second >= limit) ||
        (count == 4 && ((second & 1) || second + 1 >= limit)))
        return ctx.Fail("native uniform-handle texture sample mode");
    const auto copy = [&](u32 target, u32 source) {
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
    };
    copy(ScratchA, a); copy(ScratchB, a + 1);
    copy(ScratchC, handle); copy(ScratchD, b);
    ctx.Emit(MaxwellOp::TexBindless | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
         (u64{ScratchC} << 20) | (u64{2} << 28) | (u64{mask} << 31) | (u64{sample_lod} << 37) |
         (u64{ctx.insn.Bits(90, 1)} << 49) | (u64{depth} << 50) | (u64{7} << 51));
    for (u32 component = 0; component < count; ++component)
        copy(component < 2 ? static_cast<u32>(ctx.dest) + component : second + component - 2, ScratchA + component);
    return Outcome::Lowered;
}

/// 0xf60: Scalar 2D, 3D, array-2D or cube sample with a uniform bindless descriptor handle.
inline Outcome LowerUniformHandleSample(Context& ctx) {
    const u32 a = ctx.Reg(24), b = ctx.Reg(32);
    const u32 handle = ctx.UniformRegister(ctx.insn.Bits(40, 6));
    // S19 (PRAGMATA): 1D, ARRAY_1D, ARRAY_2D with an explicit LOD, AOFFI offsets, and half results.
    if (ctx.insn.Bits(61, 3) == 0 || ctx.insn.Bits(61, 3) == 4 ||
        (ctx.insn.Bits(61, 3) == 5 && ctx.insn.Bits(87, 3) == 3) ||
        ctx.insn.Bits(76, 1) || ctx.insn.Bits(79, 1))
        return LowerBindlessSampleGeneral(ctx, handle);
    const u32 mask = ctx.insn.Bits(72, 4), count = std::popcount(mask), second = ctx.Reg(64);
    const u32 sample_lod = ctx.insn.Bits(87, 3);
    // Dimension 1 packs (x | y), 2 (3D) and 3 (cube) pack (x, y | z), 5 packs (layer, x | y); the Maxwell TEX.B texture
    // type for each is 2, 4, 6 and 3 (the dimension values are the ones LowerTextureSample decodes for 0xb60). The
    // operand pair is (Ra, Ra + 1) for the wider forms, an aligned pair for the two (x, y | z) ones.
    const u32 dimension = ctx.insn.Bits(61, 3);
    const bool cube = dimension == 3, volume = dimension == 2, array = dimension == 5;
    const bool paired = cube || volume;
    // 2D with a depth reference (bit 78) or an explicit LOD (LL, 3) packs (x, y | reference or LOD), as Maxwell TEXS
    // 2D_DC and 2D_LL (and the 0xb60 TEXS path) do; TEX.B takes them after the handle, in its order (handle, LOD,
    // reference). Kirby Air Riders has both, never together.
    const bool depth = ctx.insn.Bits(78, 1) != 0;
    if (dimension == 1 && (depth || sample_lod == 3))
        return LowerUniformHandleSample2DMeta(ctx, a, b, handle, depth, sample_lod);
    const u32 form_bits = cube ? 0x70000000U : volume ? 0x50000000U : array ? 0xb0000000U : 0x30000000U;
    // Cube with an explicit LOD (LL, Kirby Air Riders) packs (x, y | z, LOD), as the 0xb60 cube path reads it; TEX.B
    // takes the LOD after the handle, so both go to R246 and R247 (the meta registers of the 0xb60 3D LL path: R253
    // and R254 would run the translation's meta register past RZ), with the native operands kept below them.
    const bool cube_lod = cube && sample_lod == 3;
    const u32 lod_limit = std::min(246U, ctx.program.reserved_register);
    if (cube_lod && ((b & 1) || a + 1 >= lod_limit || b + 1 >= lod_limit || ctx.dest + 1 >= lod_limit ||
                     (second != 255 && second + 1 >= lod_limit)))
        return ctx.Fail("native uniform-handle texture sample mode");
    if ((ctx.insn.words[1] & ~0x3fffU) != form_bits || (dimension != 1 && !paired && !array) ||
        (sample_lod > 1 && !cube_lod) ||
        ((paired || array) && ((paired && (a & 1)) || a + 1 >= ctx.program.reserved_register)) ||
        (ctx.insn.words[2] & ~(0x04000000U | 0x00800000U | (cube_lod ? 0x01000000U : 0U) | 0xfffU)) != 0x081e0000 ||
        !mask ||
        handle == ~0U || a >= ctx.program.reserved_register || b >= ctx.program.reserved_register || ctx.dest >= ctx.program.reserved_register ||
        (count > 1 && ((ctx.dest & 1) || ctx.dest + 1 >= ctx.program.reserved_register)) ||
        (count <= 2 ? second != 255 : second >= ctx.program.reserved_register) ||
        (count == 4 && ((second & 1) || second + 1 >= ctx.program.reserved_register)))
        return ctx.Fail("native uniform-handle texture sample mode");
    const auto copy = [&](u32 target, u32 source) {
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
    };
    copy(ScratchA, a); copy(ScratchB, paired || array ? a + 1 : b);
    if (paired || array) copy(ScratchC, b);
    if (cube_lod) {
        copy(ExtendedScratch6, handle);
        copy(ExtendedScratch7, b + 1);
    }
    const u32 texture_type = cube ? 6U : volume ? 4U : array ? 3U : 2U;
    ctx.Emit(MaxwellOp::TexBindless | ctx.predicate | ScratchA | (u64{ScratchA} << 8) |
         (u64{cube_lod ? ExtendedScratch6 : handle} << 20) | (u64{texture_type} << 28) | (u64{mask} << 31) | (u64{sample_lod} << 37) |
         (u64{7} << 51) | (u64{ctx.insn.Bits(90, 1)} << 49));
    for (u32 component = 0; component < count; ++component)
        copy(component < 2 ? static_cast<u32>(ctx.dest) + component : second + component - 2,
             ScratchA + component);
    return Outcome::Lowered;
}

/// 0xb6c: TXD, 2D and array-2D explicit gradients.
inline Outcome LowerTextureGradientSample(Context& ctx) {
    const u32 binding = ctx.insn.Bits(54, 5), offset = ctx.insn.Bits(40, 14);
    const u32 coordinates = ctx.Reg(24), derivatives = ctx.Reg(32);
    const u32 dimension = ctx.insn.Bits(61, 3), mask = ctx.insn.Bits(72, 4);
    const u32 channels = std::popcount(mask), second_dest = ctx.Reg(64);
    if ((ctx.insn.words[2] & ~(0xfffU | (1U << 26))) != 0x001e0000 || ctx.insn.Bits(59, 2) ||
        (dimension != 1 && dimension != 5) || binding >= 18 || offset > 0x1fff ||
        !mask || ctx.dest >= 248 || (channels > 1 && (ctx.dest & 1)) ||
        (channels > 2 ? second_dest >= 248 || (channels == 4 && (second_dest & 1)) : second_dest != 255) ||
        coordinates >= 248 || derivatives >= 247)
        return ctx.Fail("native gradient texture mode");
    const bool bindless = ctx.program.result.required_texture_buffer != ~0U && ctx.program.result.required_texture_buffer != binding;
    if (!bindless) ctx.program.result.required_texture_buffer = binding;
    if (bindless) {
        ctx.Emit(MaxwellOp::MovCbuf | ctx.predicate | ScratchA | (u64{15} << 39) |
             (u64{offset} << 20) | (u64{binding} << 34));
        for (u32 component = 0; component < (dimension == 5 ? 3U : 2U); ++component)
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | (ScratchB + component) | (u64{15} << 39) |
                 (u64{coordinates + component} << 20));
    }
    const bool split_output = channels > 2 && second_dest != ctx.dest + 2;
    const u32 output = split_output ? ScratchA : static_cast<u32>(ctx.dest);
    ctx.Emit((bindless ? MaxwellOp::TxdBindless : MaxwellOp::Txd) | ctx.predicate | output |
         (u64{bindless ? ScratchA : coordinates} << 8) | (u64{derivatives} << 20) |
         (u64{dimension == 5 ? 3U : 2U} << 28) | (u64{mask} << 31) |
         (bindless ? 0 : u64{offset} << 36) | (u64{ctx.insn.Bits(90, 1)} << 49) | (u64{7} << 51));
    if (split_output) {
        for (u32 component = 0; component < channels; ++component) {
            const u32 target = component < 2 ? static_cast<u32>(ctx.dest) + component : second_dest + component - 2;
            ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) |
                 (u64{ScratchA + component} << 20));
        }
    }
    return Outcome::Lowered;
}

/// 0x36d: TXD.B, 2D and array-2D explicit gradients with a register bindless handle in Ra+0,
/// coordinates in Ra+1..Ra+2 (and layer in Ra+3 for array-2D), and four gradients in Rb..Rb+3.
inline Outcome LowerBindlessGradientSample(Context& ctx) {
    const u32 coordinates = ctx.Reg(24), derivatives = ctx.Reg(32);
    const u32 dimension = ctx.insn.Bits(61, 3), mask = ctx.insn.Bits(72, 4);
    const u32 channels = std::popcount(mask);
    const u32 second_dest = channels > 2 ? ctx.Reg(64) : ctx.insn.Bits(64, 8);
    const u32 coord_count = dimension == 5 ? 4U : 3U, limit = ctx.program.reserved_register;
    if ((dimension != 1 && dimension != 5) || ctx.insn.Bits(40, 19) || !ctx.insn.Bits(59, 1) ||
        ctx.insn.Bits(60, 1) || (ctx.insn.words[2] & ~(0xfffU | (1U << 26))) != 0x001e0000U ||
        !mask || coordinates + coord_count > limit || derivatives + 4 > limit ||
        (ctx.dest != 255 && ctx.dest + std::min(channels, 2U) > limit) ||
        (channels <= 2 && second_dest != 255) ||
        (channels > 2 && second_dest != 255 && second_dest + (channels - 2) > limit))
        return ctx.Fail("native bindless gradient texture mode");
    const auto copy = [&](u32 target, u32 source) {
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
    };
    ctx.Emit(MaxwellOp::TxdBindless | ctx.predicate | ScratchA | (u64{coordinates} << 8) | (u64{derivatives} << 20) |
         (u64{dimension == 5 ? 3U : 2U} << 28) | (u64{mask} << 31) | (u64{ctx.insn.Bits(90, 1)} << 49) |
         (u64{7} << 51));
    for (u32 component = 0; component < channels; ++component) {
        if (component < 2) {
            if (ctx.dest != 255) copy(static_cast<u32>(ctx.dest) + component, ScratchA + component);
        } else if (second_dest != 255) {
            copy(second_dest + component - 2, ScratchA + component);
        }
    }
    return Outcome::Lowered;
}

/// 0xf6c: TXD with a uniform bindless descriptor handle (no ISA row; the uniform-handle sibling of 0xb6c, as 0xf60 is
/// of 0xb60). StarFox and PRAGMATA: 2D (dimension 1) and array-2D (5), the handle in UR at bits 40-45, the coordinates
/// in Ra (Ra + 2 is the layer of array-2D), the four gradients in Rb, the channels in Rd, Rd + 1 and the second
/// destination at 64. Lowered as the bindless 0xb6c path: the handle and the coordinates to the scratch registers
/// (Maxwell TXD.B reads the handle first), TXD.B into the scratch registers, each channel moved into place. Ported from
/// zortos293/lichii e30c43d (lower_to_maxwell.h, case 0xf6c).
inline Outcome LowerUniformHandleGradientSample(Context& ctx) {
    const u32 handle = ctx.UniformRegister(ctx.insn.Bits(40, 6));
    const u32 coordinates = ctx.Reg(24), derivatives = ctx.Reg(32);
    const u32 dimension = ctx.insn.Bits(61, 3), mask = ctx.insn.Bits(72, 4);
    const u32 channels = std::popcount(mask), second_dest = ctx.Reg(64);
    const u32 coordinate_count = dimension == 5 ? 3U : 2U, limit = ctx.program.reserved_register;
    if ((dimension != 1 && dimension != 5) || ctx.insn.Bits(46, 15) ||
        (ctx.insn.words[2] & ~0x04000fffU) != 0x081e0000U || !mask || handle == ~0U || handle == 255 ||
        coordinates + coordinate_count > limit || derivatives + 4 > limit ||
        ctx.dest + std::min(channels, 2U) > limit || (channels > 1 && (ctx.dest & 1)) ||
        (channels > 2 ? second_dest != 255 && (second_dest + channels - 2 > limit ||
                                               (channels == 4 && (second_dest & 1)) ||
                                               (second_dest < ctx.dest + 2 && ctx.dest < second_dest + channels - 2))
                      : second_dest != 255))
        return ctx.Fail("native uniform gradient texture mode");
    const auto copy = [&](u32 target, u32 source) {
        ctx.Emit(MaxwellOp::MovRegister | ctx.predicate | target | (u64{15} << 39) | (u64{source} << 20));
    };
    copy(ScratchA, handle);
    for (u32 component = 0; component < coordinate_count; ++component)
        copy(ScratchB + component, coordinates + component);
    ctx.Emit(MaxwellOp::TxdBindless | ctx.predicate | ScratchA | (u64{ScratchA} << 8) | (u64{derivatives} << 20) |
         (u64{coordinate_count} << 28) | (u64{mask} << 31) | (u64{ctx.insn.Bits(90, 1)} << 49) | (u64{7} << 51));
    for (u32 component = 0; component < channels; ++component) {
        // A second destination of RZ drops the third and fourth channels, as for 0xb6c.
        if (component >= 2 && second_dest == 255) break;
        copy(component < 2 ? static_cast<u32>(ctx.dest) + component : second_dest + component - 2, ScratchA + component);
    }
    return Outcome::Lowered;
}

// Declared form (native-shader-gaps.md S16.12, S16.13): TEX does not read 84-86, the cache eviction priority, which
// cannot change a sampled value; the zip sets 84 in TEX, so the field is a don't-care one (run D's probe: ignored in
// every sample, as in TLD and TLD4). Everything else the row names is read (Rd2 in 64-71 too, ignored only where no
// third component is written).
inline constexpr std::array TextureSampleForms{
    FormBits{"TEX", {}, {}, RowBitsWithout(0xb60, {{84, 3}}), BitMask({{84, 3}})}};

/// TXD's coordinates: 3 registers for ARRAY_2D (bits 61-63 == 5), else 2.
inline u32 GradientCoordinateCount(const Instruction& insn) {
    return insn.Bits(61, 3) == 5 ? 3 : 2;
}
/// TXD.B's coordinates: handle + 2D coords (3 registers), or handle + ARRAY_2D coords (4 registers).
inline u32 BindlessGradientCoordinateCount(const Instruction& insn) {
    return insn.Bits(61, 3) == 5 ? 4 : 3;
}
inline u32 BindlessGradientFirstDestCount(const Instruction& insn) {
    const u32 channels = std::popcount(insn.Bits(72, 4));
    return std::min(channels, 2U);
}
inline u32 BindlessGradientSecondDestCount(const Instruction& insn) {
    const u32 channels = std::popcount(insn.Bits(72, 4));
    return channels > 2 ? channels - 2 : 0;
}
// Register operands (lowering/operands.h). TXD: results in Rd/Rd+1 and the second pair at 64, coordinates in Ra (Ra+2
// is the layer of ARRAY_2D), gradients in Rb..Rb+3 (as the register shadowing had them).
inline constexpr RegisterOperand TextureGradientRegisters[]{Dst(16, 2), Src(24, &GradientCoordinateCount), Src(32, 4), Dst(64, 2)};
inline constexpr RegisterOperand BindlessGradientRegisters[]{
    Dst(16, &BindlessGradientFirstDestCount), Src(24, &BindlessGradientCoordinateCount), Src(32, 4),
    Dst(64, &BindlessGradientSecondDestCount)};
// TEX (0xb60), the bindless cube TEX (0x361) and the uniform-handle TEX (0xf60): the first results in Rd, the second
// pair at 64, the coordinates from Ra and Rb at 32 (counted as one register each: the forms keep their own range
// guards for the multi-register reads, R244 to R249, docs/native-shader-gaps.md S16.9 M1); a reserved one is refused
// (the forms are not proven on borrowed registers). 0xf60 is not a register-form opcode: its Rb at 32 is inspected by
// the shadow decision through this declaration, where its own guard used to refuse it.
inline constexpr RegisterOperand TextureSampleRegisters[]{Dst(16), Src(24), Src(32), Dst(64)};
/// The registers a bindless sample (0x361, 0xf60) writes: the enabled channels from Rd, two at most when the second
/// destination is used, the rest from it; half results (bit 79) pack two channels per register, (c2, c3) going to Rd + 1
/// when the second destination is RZ (S19-B1: the span the guards of the forms count, declared).
inline u32 BindlessSampleFirstCount(const Instruction& insn) {
    const u32 channels = std::popcount(insn.Bits(72, 4));
    const bool split = insn.Bits(64, 8) != 255;
    if (insn.Bits(79, 1)) return channels > 2 && !split ? 2U : 1U;
    return split ? std::min(channels, 2U) : std::max(channels, 1U);
}
inline u32 BindlessSampleSecondCount(const Instruction& insn) {
    const u32 channels = std::popcount(insn.Bits(72, 4));
    return insn.Bits(79, 1) || channels <= 2 ? 1U : channels - 2;
}
inline constexpr RegisterOperand BindlessSampleRegisters[]{Dst(16, &BindlessSampleFirstCount), Src(24), Src(32),
                                                           Dst(64, &BindlessSampleSecondCount)};

inline constexpr std::array TextureSampleHandlers{
    HandlerEntry{.opcode = 0xb60, .handler = &LowerTextureSample, .forms = TextureSampleForms, .registers = Declare(TextureSampleRegisters)},
    HandlerEntry{.opcode = 0x361, .handler = &LowerBindlessCubeSample, .registers = Declare(BindlessSampleRegisters)},
    HandlerEntry{.opcode = 0xf60, .handler = &LowerUniformHandleSample, .registers = Declare(BindlessSampleRegisters)},
    HandlerEntry{.opcode = 0x36d, .handler = &LowerBindlessGradientSample, .registers = Declare(BindlessGradientRegisters)},
    HandlerEntry{.opcode = 0xb6c, .handler = &LowerTextureGradientSample, .registers = Declare(TextureGradientRegisters, Shadow::Borrow)},
    HandlerEntry{.opcode = 0xf6c, .handler = &LowerUniformHandleGradientSample,
                 .own = {{0xffffffffU, 0xe0003fffU, 0x0c1e0fffU, 0xfffffe00U}, "TXD.UR (no ISA row)"},
                 .registers = Declare(TextureGradientRegisters, Shadow::Borrow)},
};

} // namespace Shader::Ampere::Lowering

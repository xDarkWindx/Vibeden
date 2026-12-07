// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <span>

#include "common/common_types.h"

namespace Tegra::NativeMacroHle {

/// General bytecode-hashed HLE replacements for standard NVN2 Turing MME macros
/// (run on the split GPU front thread in Maxwell3D::FrontRunMacro).
///
/// Every handler is matched strictly by the 64-bit FNV-1a hash of the MME bytecode
/// instructions from `start` through the end-bit instruction and its delay slot,
/// with zero title/game checks. Each handler reproduces the exact method writes and
/// data RAM mutations of the MME JIT, returning false (before any side effect) when
/// inputs fall outside its verified preconditions so the JIT executes the call instead.
///
/// Controlled by EDEN_NATIVE_MACRO_HLE (default 1):
///   0 = disabled (always run TuringMacroJit / interpreter)
///   1 = enabled (run verified bytecode-matched HLE handlers)
///   2 = verify (run JIT and compare emitted writes + data RAM against HLE handler)
enum class Id : u8 {
    None,
    BindConstBuffer,
    IndexedDraw,
    StageProgram,
    StateCache3,
    SelectCachedConstBuffer,
    BlendMaskBits,
    ScissorPairs,
    ViewportGuard,
    RenderEnableMode,
    ConditionalRender,
    SelectConstBufferOffset,
    StageDisable,
    RasterStateBits,
    InstancedIndexedDraw,
    DepthBoundsPack,
    DataRamWrite,
    NoOp1,
    TriggerFlag,
    VertexAttribFormats,
    VertexStreams,
    InstancedIndexedDrawCb,
    FlagLatch,
    BitMaskSelect,
};

struct Macro {
    u64 hash;
    const char* name;
    Id id;
};

/// 64-bit FNV-1a hash of the Turing MME bytecode starting at `start` (3 words per
/// instruction, through the end-bit instruction and its delay slot, max 1024).
[[nodiscard]] u64 HashMacro(std::span<const u32> code, u32 start);

/// Looks up a bytecode-verified HLE handler by hash, or nullptr if unmatched.
[[nodiscard]] const Macro* Find(u64 hash);

/// Human-readable name for a handler id.
[[nodiscard]] const char* Name(Id id);

/// Number of 96-bit instructions covered by HashMacro from `start`.
[[nodiscard]] u32 MacroLength(std::span<const u32> code, u32 start);

inline constexpr u32 DataRamWords = 0xc00;
inline constexpr u32 FirstMacroMethod = 0xe00;
/// Instance loops longer than this fall back to the JIT (its instruction limit is ~1,000,000).
inline constexpr u32 MaxInstances = 0x10000;

namespace Detail {

[[nodiscard]] constexpr s32 Signed(u32 value) {
    return static_cast<s32>(value);
}

[[nodiscard]] constexpr bool MethodsFit(u32 first, u64 writes, u32 stride) {
    return writes == 0 || first + (writes - 1) * stride < FirstMacroMethod;
}

// Binds a constant buffer to a stage, caching it per stage and slot.
template <typename C>
bool BindConstBuffer(C& c) {
    if (c.Count() < 4) {
        return false;
    }
    const u32 p0 = c.Param(0), p1 = c.Param(1), p2 = c.Param(2), p3 = c.Param(3);
    u32* const dram = c.Dram();
    u32 stage = p0;
    if (Signed(p0) >= 8) {
        const u32 index = 0x520 + p0;
        if (index >= DataRamWords) {
            return false;
        }
        const u32 cache = 0x480 | ((p0 & 3) << 5) | ((p1 & 15) << 1);
        stage = dram[index];
        dram[cache] = p2;
        dram[cache + 1] = p3;
    }
    if (Signed(stage) >= 15) {
        return true;
    }
    c.Emit(0x8e0, (p3 >> 12) & 0xfffff);
    c.Emit(0x8e1, p3 & 0xff);
    c.Emit(0x8e2, p2);
    c.Emit(0x904 | ((stage & 7) << 3), 1 | ((p1 + 3) << 4));
    return true;
}

// Single non-instanced indexed draw.
template <typename C>
bool IndexedDraw(C& c) {
    if (c.Count() < 5) {
        return false;
    }
    c.Emit(0x586, c.Param(0));
    c.Emit(0x5f2, c.Param(1));
    c.Emit(0x5f3, c.Param(2));
    c.Emit(0x5f6, c.Param(3));
    c.Emit(0x5f7, 0);
    c.Emit(0x5f8, c.Param(4));
    c.Emit(0x585, 0);
    return true;
}

// Stage program bind with data RAM cache at dram[0x500 + 4 * p0].
template <typename C>
bool StageProgram(C& c) {
    if (c.Count() < 2) {
        return false;
    }
    u32* const dram = c.Dram();
    const u32 p0 = c.Param(0), p1 = c.Param(1);
    const u32 base = 0x500 + p0 * 4;
    if (base >= DataRamWords) {
        return false;
    }
    if (p1 == dram[base]) {
        return true;
    }
    if (c.Count() < 5 || base + 3 >= DataRamWords) {
        return false;
    }
    const u32 p2 = c.Param(2), p3 = c.Param(3), p4 = c.Param(4);
    const u32 enabled = dram[0x52c] & (1U << (p0 & 31));
    dram[base] = p1;
    dram[base + 1] = p2;
    dram[base + 2] = p3;
    dram[base + 3] = p4;
    if (enabled == 0) {
        return true;
    }
    const u32 stage = ((p4 >> 24) & 7) << 4;
    c.Emit(0x805 | stage, p2 >> 24);
    c.Emit(0x806 | stage, (p2 & 0xffffff) << 8);
    c.Emit(0x807 | stage, (p4 >> 9) & 0x7f);
    c.Emit(0x8e0, 0x10000);
    c.Emit(0x8e1, p3 >> 24);
    c.Emit(0x8e2, (p3 & 0xffffff) << 8);
    c.Emit(0x904 | (((p4 >> 28) & 7) << 3), 0x11);
    c.Emit(0x803 | stage, p4 & 0x1ff);
    c.Emit(0x800 | stage, 1 | stage);
    return true;
}

template <typename C>
bool StateCache3(C& c) {
    if (c.Count() < 3) {
        return false;
    }
    u32* const dram = c.Dram();
    const u32 p0 = c.Param(0), p1 = c.Param(1), p2 = c.Param(2);
    if (((dram[0x548] ^ p0) | (dram[0x549] ^ p1) | (dram[0x54a] ^ p2)) == 0) {
        return true;
    }
    dram[0x548] = p0;
    dram[0x549] = p1;
    dram[0x54a] = p2;
    c.Emit(0x4b2, 0x19);
    return true;
}

template <typename C>
bool SelectCachedConstBuffer(C& c) {
    if (c.Count() < 1) {
        return false;
    }
    const u32 index = 0x53c + c.Param(0);
    if (index >= DataRamWords) {
        return false;
    }
    const u32* const dram = c.Dram();
    const u32 size = dram[0x543];
    const u32 address = dram[index];
    c.Emit(0x8e0, size);
    c.Emit(0x8e1, address >> 24);
    c.Emit(0x8e2, (address & 0xffffff) << 8);
    return true;
}

template <typename C>
bool BlendMaskBits(C& c) {
    if (c.Count() < 1) {
        return false;
    }
    const u32 p0 = c.Param(0);
    c.Emit(0x671, 0);
    for (u32 i = 0; i < 8; ++i) {
        c.Emit(0x4d8 + i, (p0 >> (8 + i)) & 1);
    }
    return true;
}

template <typename C>
bool ScissorPairs(C& c) {
    if (c.Count() < 4) {
        return false;
    }
    for (u32 i = 0; i < 4; ++i) {
        const u32 p = c.Param(i);
        c.Emit(0x680 + i * 2, p & 0x1fff);
        c.Emit(0x681 + i * 2, (p >> 16) & 0x1fff);
    }
    return true;
}

template <typename C>
bool ViewportGuard(C& c) {
    if (c.Count() < 1) {
        return false;
    }
    const u32 p0 = c.Param(0);
    const u32 flag = p0 & 1;
    if (flag != 0 && c.Count() < 9) {
        return false;
    }
    u32* const dram = c.Dram();
    const u32 skip = dram[0x52d];
    dram[0x52e] = p0;
    if (flag != 0) {
        for (u32 i = 0; i < 8; ++i) {
            dram[0x52f + i] = c.Param(1 + i);
        }
        if (skip == 0) {
            for (u32 i = 0; i < 8; ++i) {
                c.Emit(0x490 + i, c.Param(1 + i));
            }
        }
    }
    if (skip == 0) {
        c.Emit(0x82, flag);
    }
    return true;
}

template <typename C>
bool RenderEnableMode(C& c) {
    if (c.Count() < 1) {
        return false;
    }
    c.Emit(0x556, c.Param(0));
    return true;
}

// Conditional rendering comparing two 64-bit query results fetched via FIFO DMA (6 words).
// Vibeden's Turing MME engine consumes 0x154/0x155/0x158 internally and only emits 0x556.
template <typename C>
bool ConditionalRender(C& c) {
    if (c.Count() < 3) {
        return false;
    }
    const u32 p0 = c.Param(0);
    const u64 address = (u64{c.Param(1) & 0xffU} << 32) | c.Param(2);
    std::array<u32, 6> words{};
    if (!c.ReadMemory(address, words)) {
        c.Fail("FIFO DMA read failed");
        return true;
    }
    const u32 differ = (words[0] ^ words[4]) | (words[1] ^ words[5]);
    c.Emit(0x556, differ != 0 ? (p0 ^ 1) : p0);
    return true;
}

template <typename C>
bool SelectConstBufferOffset(C& c) {
    if (c.Count() < 1) {
        return false;
    }
    const u32 address = c.Dram()[0x537];
    c.Emit(0x8e0, 0x900);
    c.Emit(0x8e1, address >> 24);
    c.Emit(0x8e2, (address & 0xffffff) << 8);
    c.Emit(0x8e3, c.Param(0) << 2);
    return true;
}

template <typename C>
bool StageDisable(C& c) {
    if (c.Count() < 1) {
        return false;
    }
    u32* const dram = c.Dram();
    const u32 p0 = c.Param(0);
    const u32 stage = p0 & 15;
    const u32 enabled = dram[0x52c] & (1U << stage);
    dram[0x500 + stage * 4] = 0;
    if (enabled != 0) {
        const u32 bits = ((p0 >> 4) & 7) << 4;
        c.Emit(0x800 | bits, bits);
    }
    return true;
}

template <typename C>
bool RasterStateBits(C& c) {
    const u32* const dram = c.Dram();
    const u32 mode = dram[0x52d];
    u32 word;
    if (mode == 0) {
        word = dram[0x507];
        if (dram[0x508] != 0) {
            word = dram[0x50b];
        }
        if (dram[0x50c] != 0) {
            word = dram[0x50f];
        }
        if (dram[0x510] != 0) {
            word = dram[0x513];
        }
    } else {
        word = mode == 2 ? dram[0x523] : dram[0x51f];
    }
    const auto bit = [word](u32 from, u32 to) { return ((word >> from) & 1) << to; };
    u32 value = bit(16, 0) | bit(17, 4);
    if (((word >> 20) & 15) != 0) {
        value |= bit(20, 16) | bit(21, 20) | bit(22, 24) | bit(23, 28);
    }
    value |= bit(18, 8) | bit(19, 12);
    c.Emit(0x650, value);
    return true;
}

template <typename C>
void DrawLoop(C& c, u32 begin, u32 count, u32 instances) {
    c.Emit(0x586, begin);
    c.Emit(0x5f8, count);
    c.Emit(0x585, 0);
    if (instances > 1) {
        const u32 subsequent = (begin & ~(3U << 26)) | (1U << 26);
        for (u32 i = 1; i < instances; ++i) {
            c.Emit(0x586, subsequent);
            c.Emit(0x5f8, count);
            c.Emit(0x585, 0);
        }
    }
}

template <typename C>
bool InstancedIndexedDraw(C& c) {
    if (c.Count() < 6) {
        return false;
    }
    const u32 instances = c.Param(2);
    if (instances > MaxInstances) {
        return false;
    }
    c.Emit(0x5f7, c.Param(3));
    c.Emit(0x446, c.Param(4));
    c.Emit(0x50d, c.Param(4));
    c.Emit(0x50e, c.Param(5));
    if (instances != 0) {
        DrawLoop(c, c.Param(0), c.Param(1), instances);
    }
    c.Emit(0x446, 0);
    c.Emit(0x50d, 0);
    c.Emit(0x50e, 0);
    return true;
}

template <typename C>
bool DepthBoundsPack(C& c) {
    if (c.Count() < 2) {
        return false;
    }
    u32* const dram = c.Dram();
    const u32 p0 = c.Param(0), p1 = c.Param(1);
    const u32 limit = dram[0x53a];
    const u32 top = (p1 >> 8) & 0x1ff;
    dram[0x538] = p0;
    dram[0x539] = top;
    u32 value = p0;
    if (((limit >> 8) & 1) != 0) {
        const u32 high = Signed(limit) <= Signed(top) ? limit : top;
        value = (p0 & 0xffffff) | ((high & 0xff) << 24);
    }
    c.Emit(0xd8, value);
    c.Emit(0xd9, p1 & 0xff);
    return true;
}

template <typename C>
bool DataRamWrite(C& c) {
    if (c.Count() < 2 || c.Param(0) >= DataRamWords) {
        return false;
    }
    c.Dram()[c.Param(0)] = c.Param(1);
    return true;
}

template <typename C>
bool NoOp1(C& c) {
    return c.Count() >= 1;
}

template <typename C>
bool TriggerFlag(C& c) {
    if (c.Count() < 1) {
        return false;
    }
    u32* const dram = c.Dram();
    const u32 p0 = c.Param(0);
    const u32 any = dram[0x54b] | p0;
    dram[0x54b] = p0;
    if (any != 0) {
        c.Emit(0x47d, 0);
    }
    return true;
}

template <typename C>
bool VertexAttribFormats(C& c) {
    if (c.Count() < 1) {
        return false;
    }
    u32* const dram = c.Dram();
    const u32 pairs = c.Param(0);
    const u32 pad = dram[0x54c] - pairs;
    const u64 pad_pairs = Signed(pad) > 0 ? pad : 0;
    if (u64{pairs} * 2 + 1 > c.Count() || !MethodsFit(0x458, (u64{pairs} + pad_pairs) * 2, 1)) {
        return false;
    }
    u32 method = 0x458;
    for (u32 i = 0; i < pairs * 2; ++i) {
        c.Emit(method++, c.Param(1 + i));
    }
    dram[0x54c] = pairs;
    for (u64 i = 0; i < pad_pairs * 2; ++i) {
        c.Emit(method++, 0x3a400040);
    }
    return true;
}

template <typename C>
bool VertexStreams(C& c) {
    const u32 count = c.Count();
    if (count < 1) {
        return false;
    }
    u32* const dram = c.Dram();
    const u32 n0 = c.Param(0);
    if (u64{n0} * 2 + 3 > count) {
        return false;
    }
    const u32 n1 = c.Param(1 + n0 * 2);
    const u32 bits = c.Param(2 + n0 * 2);
    if (u64{n0} * 2 + 3 + u64{n1} * 2 > count) {
        return false;
    }
    const u32 pad0 = dram[0x54d] - n0;
    const u64 pad0_pairs = Signed(pad0) > 0 ? pad0 : 0;
    const u32 pad1 = dram[0x54e] - n1;
    const u64 pad1_pairs = Signed(pad1) > 0 ? pad1 : 0;
    if (!MethodsFit(0x700, (u64{n0} + pad0_pairs) * 2, 4) || !MethodsFit(0x703, u64{n1} * 2, 4) ||
        !MethodsFit(0x620, (u64{n1} + pad1_pairs) * 2, 1)) {
        return false;
    }
    u32 method = 0x700;
    for (u32 i = 0; i < n0 * 2; ++i, method += 4) {
        c.Emit(method, c.Param(1 + i));
    }
    dram[0x54d] = n0;
    for (u64 i = 0; i < pad0_pairs * 2; ++i, method += 4) {
        c.Emit(method, 0);
    }
    const u32 base = 3 + n0 * 2;
    method = 0x703;
    for (u32 i = 0; i < n1 * 2; ++i, method += 4) {
        c.Emit(method, c.Param(base + i));
    }
    method = 0x620;
    u32 rest = bits;
    for (u32 i = 0; i < n1; ++i, rest >>= 2) {
        c.Emit(method++, rest & 1);
        c.Emit(method++, (rest >> 1) & 1);
    }
    dram[0x54e] = n1;
    for (u64 i = 0; i < pad1_pairs * 2; ++i) {
        c.Emit(method++, 0);
    }
    return true;
}

template <typename C>
bool InstancedIndexedDrawCb(C& c) {
    if (c.Count() < 6) {
        return false;
    }
    const u32 instances = c.Param(2);
    if (instances > MaxInstances) {
        return false;
    }
    const u32 base_vertex = c.Param(4), base_instance = c.Param(5);
    c.Emit(0x5f7, c.Param(3));
    c.Emit(0x446, base_vertex);
    c.Emit(0x50d, base_vertex);
    c.Emit(0x50e, base_instance);
    c.Emit(0x8e3, 0x640);
    c.Emit(0x8e4, base_vertex);
    c.Emit(0x8e5, base_instance);
    if (instances != 0) {
        DrawLoop(c, c.Param(0), c.Param(1), instances);
    }
    c.Emit(0x446, 0);
    c.Emit(0x50d, 0);
    c.Emit(0x50e, 0);
    c.Emit(0x8e3, 0x640);
    c.Emit(0x8e4, 0);
    c.Emit(0x8e5, 0);
    return true;
}

template <typename C>
bool FlagLatch(C& c) {
    if (c.Count() < 1) {
        return false;
    }
    u32* const dram = c.Dram();
    const u32 p0 = c.Param(0);
    const u32 old = dram[0x54f];
    const u32 value = (old << 16) != 0 ? 1 : (p0 & 1);
    dram[0x54f] = (old & 0xffff) | (p0 << 16);
    c.Emit(0x54d, value);
    return true;
}

template <typename C>
bool BitMaskSelect(C& c) {
    if (c.Count() < 1) {
        return false;
    }
    u32* const dram = c.Dram();
    const u32 p0 = c.Param(0);
    const u32 mask = p0 >> 16;
    const u32 state = (dram[0x545] & ~mask) | (p0 & mask);
    u32 value;
    if (dram[0x52d] == 0) {
        value = state & 1;
        if (((state >> 5) & 1) != 0) {
            value = (state >> 4) & 1;
        }
        if (((state >> 7) & 1) != 0) {
            value = (state >> 6) & 1;
        }
    } else {
        value = (state >> 8) & 1;
    }
    dram[0x545] = state;
    c.Emit(0x47c, value);
    return true;
}

} // namespace Detail

/// Runs bytecode-matched HLE replacement `id` against context `c`.
/// Returns false before any side effect if the call must fall back to the JIT.
template <typename C>
bool Run(Id id, C& c) {
    switch (id) {
    case Id::BindConstBuffer:
        return Detail::BindConstBuffer(c);
    case Id::IndexedDraw:
        return Detail::IndexedDraw(c);
    case Id::StageProgram:
        return Detail::StageProgram(c);
    case Id::StateCache3:
        return Detail::StateCache3(c);
    case Id::SelectCachedConstBuffer:
        return Detail::SelectCachedConstBuffer(c);
    case Id::BlendMaskBits:
        return Detail::BlendMaskBits(c);
    case Id::ScissorPairs:
        return Detail::ScissorPairs(c);
    case Id::ViewportGuard:
        return Detail::ViewportGuard(c);
    case Id::RenderEnableMode:
        return Detail::RenderEnableMode(c);
    case Id::ConditionalRender:
        return Detail::ConditionalRender(c);
    case Id::SelectConstBufferOffset:
        return Detail::SelectConstBufferOffset(c);
    case Id::StageDisable:
        return Detail::StageDisable(c);
    case Id::RasterStateBits:
        return Detail::RasterStateBits(c);
    case Id::InstancedIndexedDraw:
        return Detail::InstancedIndexedDraw(c);
    case Id::DepthBoundsPack:
        return Detail::DepthBoundsPack(c);
    case Id::DataRamWrite:
        return Detail::DataRamWrite(c);
    case Id::NoOp1:
        return Detail::NoOp1(c);
    case Id::TriggerFlag:
        return Detail::TriggerFlag(c);
    case Id::VertexAttribFormats:
        return Detail::VertexAttribFormats(c);
    case Id::VertexStreams:
        return Detail::VertexStreams(c);
    case Id::InstancedIndexedDrawCb:
        return Detail::InstancedIndexedDrawCb(c);
    case Id::FlagLatch:
        return Detail::FlagLatch(c);
    case Id::BitMaskSelect:
        return Detail::BitMaskSelect(c);
    case Id::None:
        break;
    }
    return false;
}

} // namespace Tegra::NativeMacroHle

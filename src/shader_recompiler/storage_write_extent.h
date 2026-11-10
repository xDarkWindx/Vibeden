// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// Idea from zortos293/Lichii PR #816 (snapshot in docs/reference/lichii-nx2-d2eaae4, not checked by hash). Written
// for the requirements of docs/gpu-contract-inventory.md 7.9.26, which are what this has to hold; the fork is not the
// authority. Left out on purpose: the inexact operations and the 2^16 guard of the split multiplications.

#pragma once

#include <algorithm>
#include <array>
#include <compare>
#include <limits>
#include <optional>
#include <string_view>

#include "common/common_types.h"

namespace Shader {

/// How far the stores and atomics of one program reach behind the pointer of a storage buffer, in bytes from the
/// pointer word the program reads from its constant buffer. When `bounded`, every store of every invocation ends at or
/// below
///
///   const_end + sum(local_stride[i] * gl_LocalInvocationID[i]) + sum(group_stride[i] * gl_WorkGroupID[i])
///
/// A native (Switch 2) storage pointer carries no size, so the buffer cache binds all it can behind it; this is what a
/// dispatch can be said to have written there, instead of a fixed window.
struct StorageWriteExtent {
    /// False: the reach is not known. Nothing below means anything then.
    bool bounded{};
    u32 const_end{};
    std::array<u32, 3> local_stride{};
    std::array<u32, 3> group_stride{};

    auto operator<=>(const StorageWriteExtent&) const = default;
};

/// Why a storage descriptor has, or has not, a proven write extent. Travels with the descriptor so the place that knows
/// the program's hash can log it: an unproven descriptor is never silent.
enum class StorageWriteProof : u8 {
    NotWritten,       ///< The program does not write the buffer
    Proven,           ///< `write_extent` is bounded
    NotNativeCompute, ///< Only native compute programs are analysed (NVN programs and graphics stages keep the window)
    GlobalWriteLeft,  ///< A write of the program stayed global: at run time it may land in any descriptor
    NotAffine,        ///< A store's address is not pointer + constant + strides; the detail is the first opcode refused
    NegativeStart,    ///< A store starts before the pointer
    OutOfRange,       ///< A stride or an end does not fit 32 bits
    TooDeep,          ///< The address expression is deeper than the analysis walks
};

[[nodiscard]] constexpr std::string_view StorageWriteProofName(StorageWriteProof proof) {
    switch (proof) {
    case StorageWriteProof::NotWritten:
        return "NotWritten";
    case StorageWriteProof::Proven:
        return "Proven";
    case StorageWriteProof::NotNativeCompute:
        return "NotNativeCompute";
    case StorageWriteProof::GlobalWriteLeft:
        return "GlobalWriteLeft";
    case StorageWriteProof::NotAffine:
        return "NotAffine";
    case StorageWriteProof::NegativeStart:
        return "NegativeStart";
    case StorageWriteProof::OutOfRange:
        return "OutOfRange";
    case StorageWriteProof::TooDeep:
        return "TooDeep";
    }
    return "invalid";
}

/// Bytes from the pointer that one dispatch's stores can reach, or nullopt when that is not known. `block` is the
/// local size of the dispatch; `grid` its group counts, nullopt for an indirect dispatch (the GPU reads them, the
/// caller does not know them). Unknown: an unbounded extent, a zero dimension, a group stride without a grid, and any
/// sum or product that would not fit 64 bits. Every one is checked before it is computed.
[[nodiscard]] constexpr std::optional<u64> ResolveStorageWriteExtent(const StorageWriteExtent& extent,
                                                                     const std::array<u32, 3>& block,
                                                                     const std::optional<std::array<u32, 3>>& grid) {
    if (!extent.bounded) {
        return std::nullopt;
    }
    u64 total = extent.const_end;
    // total += stride * last, refused when it would pass 64 bits.
    const auto add_product = [&total](u64 stride, u64 last) {
        if (stride == 0 || last == 0) {
            return true;
        }
        if (last > ((std::numeric_limits<u64>::max)() - total) / stride) {
            return false;
        }
        total += stride * last;
        return true;
    };
    for (size_t i = 0; i < 3; ++i) {
        if (block[i] == 0 || (grid && (*grid)[i] == 0)) {
            return std::nullopt;
        }
        if (!add_product(extent.local_stride[i], u64{block[i]} - 1)) {
            return std::nullopt;
        }
        if (extent.group_stride[i] == 0) {
            continue;
        }
        if (!grid || !add_product(extent.group_stride[i], u64{(*grid)[i]} - 1)) {
            return std::nullopt;
        }
    }
    return total;
}

/// Widens `base` to also cover `other`: the maximum of each component bounds both. One unknown makes it unknown.
constexpr void MergeStorageWriteExtent(StorageWriteExtent& base, const StorageWriteExtent& other) {
    if (!base.bounded || !other.bounded) {
        base = StorageWriteExtent{};
        return;
    }
    base.const_end = (std::max)(base.const_end, other.const_end);
    for (size_t i = 0; i < 3; ++i) {
        base.local_stride[i] = (std::max)(base.local_stride[i], other.local_stride[i]);
        base.group_stride[i] = (std::max)(base.group_stride[i], other.group_stride[i]);
    }
}

} // namespace Shader

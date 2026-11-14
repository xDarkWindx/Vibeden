// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <bit>
#include "common/common_types.h"

namespace VideoCommon {

/// Inventory 7.9.50 (M17 phase 2, stage B): the enabled and written masks of the compute storage buffers. A native
/// compute program binds up to Shader::Info::MAX_SSBOS (128) storage buffers on Vulkan, more than the u32 masks of the
/// graphics stages hold; those stay u32 and keep their own ForEachEnabledBit. Two u64 words, bit `i` of the mask in
/// word `i / 64`. Every index must be below BITS: the callers check the position against the binding array first.
class ComputeStorageMask {
public:
    static constexpr u32 BITS = 128;

    constexpr void Set(u32 index) noexcept {
        words[index >> 6] |= u64{1} << (index & 63);
    }

    /// Sets the bit only when `value` is true (the written mask: `written |= is_written << index`).
    constexpr void SetIf(u32 index, bool value) noexcept {
        words[index >> 6] |= u64{value ? 1U : 0U} << (index & 63);
    }

    [[nodiscard]] constexpr bool Test(u32 index) const noexcept {
        return ((words[index >> 6] >> (index & 63)) & 1) != 0;
    }

    constexpr void Reset() noexcept {
        words = {};
    }

    [[nodiscard]] constexpr u32 Count() const noexcept {
        return static_cast<u32>(std::popcount(words[0]) + std::popcount(words[1]));
    }

    [[nodiscard]] constexpr bool None() const noexcept {
        return (words[0] | words[1]) == 0;
    }

    /// Calls func(index) for every set bit, in increasing order: the order of the host bindings, as with the u32 masks.
    template <typename Func>
    constexpr void ForEach(Func&& func) const {
        for (u32 word = 0; word < words.size(); ++word) {
            u64 bits = words[word];
            while (bits != 0) {
                const u32 bit = static_cast<u32>(std::countr_zero(bits));
                func(word * 64 + bit);
                bits &= bits - 1;
            }
        }
    }

    constexpr bool operator==(const ComputeStorageMask&) const = default;

private:
    std::array<u64, 2> words{};
};

/// Inventory 7.9.50 point 7: what one dispatch of a program with more compute storage buffers than a graphics stage
/// binds (`narrow_limit`, 32) adds to the statistics. `is_null(index)` says whether the binding at that position was
/// bound as null. A dispatch at or under the limit is not wide and counts nothing.
struct WideComputeStorageNote {
    bool wide{};
    u32 bindings{};
    u32 nulls{};
};

template <typename IsNull>
[[nodiscard]] constexpr WideComputeStorageNote NoteWideComputeStorage(const ComputeStorageMask& enabled,
                                                                      u32 narrow_limit, IsNull&& is_null) {
    WideComputeStorageNote note{};
    const u32 bindings = enabled.Count();
    if (bindings <= narrow_limit) {
        return note;
    }
    note.wide = true;
    note.bindings = bindings;
    enabled.ForEach([&](u32 index) {
        if (is_null(index)) {
            ++note.nulls;
        }
    });
    return note;
}

} // namespace VideoCommon

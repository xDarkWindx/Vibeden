// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// D3 (docs/ocarina-walk-design.md 9.3), statistics only: the 3D engine's register writes that repeat
// the value the register already holds, per method, at the point where a write is applied
// (Maxwell3D::ProcessDirtyRegisters). Repeating the value does not prove that a method has no
// effect: nothing here drops a write (that is P-4's obligation, section 5 of the doc).

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace VideoCommon::RegisterWrites {

/// Repeated writes per method in one report interval. Written and read by one thread: the one that
/// applies the writes, which is also the one that reports (the draw thread).
class Table {
public:
    static constexpr std::size_t Methods = 0x1000; ///< Above Maxwell3D's register count (0xE00)
    static constexpr std::size_t TopCount = 10;

    struct Entry {
        std::uint32_t method;
        std::uint64_t repeats;
    };
    using Top = std::array<Entry, TopCount>;

    void NoteRepeat(std::uint32_t method) {
        if (method >= Methods) {
            ++outside;
            return;
        }
        ++repeats[method];
    }

    /// The methods repeated most, most first, ties by the lower method; unused slots are zero.
    [[nodiscard]] Top MostRepeated() const {
        Top top{};
        for (std::uint32_t method = 0; method < Methods; ++method) {
            const std::uint64_t count = repeats[method];
            if (count == 0 || count <= top.back().repeats) {
                continue;
            }
            auto slot = top.end() - 1;
            *slot = {method, count};
            while (slot != top.begin() && (slot - 1)->repeats < slot->repeats) {
                std::iter_swap(slot - 1, slot);
                --slot;
            }
        }
        return top;
    }

    /// Repeats of methods outside the table (none expected).
    [[nodiscard]] std::uint64_t Outside() const {
        return outside;
    }

    void Reset() {
        repeats.fill(0);
        outside = 0;
    }

private:
    std::array<std::uint64_t, Methods> repeats{};
    std::uint64_t outside = 0;
};

} // namespace VideoCommon::RegisterWrites

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Reads the operand table of a PrepareRegisterPressure (ours or a reference fork's) by calling it, not by parsing it:
// which of the candidate register fields (bits 16, 24, 32, 64) the case of an instruction declares, and how many
// consecutive registers each spans. Used by shadow_parity.cpp for both tables (docs/native-shader-gaps.md S16.22).
//
// Method, with the other candidate fields set to RZ (255) and a probe boundary of R200 (a multiple of four, inside
// the range both implementations accept): a field set to R200 is declared when the result rewrites it (the quartet is
// borrowed); its span is the smallest c in 1..8 for which the field at R200-c is still valid, because a span that
// starts below the boundary and runs into it is refused by both implementations. The counts depend only on the
// instruction's other bits (widths, array flags), which are kept. An instruction without a case is refused even with
// every field on RZ. Limit: a case whose count is not a function of the non-register bits would be read wrongly;
// none of the two tables at fritchii-v5.8.4 4f5c531 and at this tree has one (all counts read bits 61, 72-75, 90).
#pragma once
#include <array>
#include <cstdint>
#include <optional>

namespace ShadowParity {
using Words = std::array<std::uint32_t, 4>;
struct Operand {
    std::uint32_t bit, count;
};
struct Table {
    bool has_case = false;
    int n = 0;
    std::array<Operand, 4> operands{};
};
inline constexpr std::array<std::uint32_t, 4> kFields{16, 24, 32, 64};
inline std::uint32_t Field(const Words& w, std::uint32_t bit) { return (w[bit / 32] >> (bit % 32)) & 0xff; }
inline Words SetField(Words w, std::uint32_t bit, std::uint32_t value) {
    w[bit / 32] = (w[bit / 32] & ~(0xffU << (bit % 32))) | (value << (bit % 32));
    return w;
}
/// The key the table is a function of: the instruction with its four candidate fields on RZ.
inline Words TableKey(Words w) {
    for (auto bit : kFields) w = SetField(w, bit, 255);
    return w;
}
/// prepare(words, reserved) returns the rewritten words, or nothing when the implementation refuses.
template <typename Prepare>
Table ProbeTable(const Words& words, Prepare&& prepare) {
    constexpr std::uint32_t boundary = 200;
    Table table;
    const Words base = TableKey(words);
    if (!prepare(base, boundary)) return table;
    table.has_case = true;
    for (auto bit : kFields) {
        const auto rewritten = prepare(SetField(base, bit, boundary), boundary);
        if (rewritten && Field(*rewritten, bit) == boundary) continue; // valid and untouched: not an operand
        std::uint32_t count = 0;
        for (std::uint32_t c = 1; c <= 8 && !count; ++c)
            if (prepare(SetField(base, bit, boundary - c), boundary)) count = c;
        // Refused at R200 itself and at every R200-c: no consistent span (reported as count 0, never silently dropped).
        table.operands[table.n++] = {bit, count};
    }
    return table;
}
} // namespace ShadowParity

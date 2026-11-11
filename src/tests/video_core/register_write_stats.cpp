// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// D3 (docs/ocarina-walk-design.md 9.3) against the real video_core/register_write_stats.h.

#include <catch2/catch_test_macros.hpp>
#include "video_core/register_write_stats.h"

namespace {
using VideoCommon::RegisterWrites::Table;

void Repeat(Table& table, std::uint32_t method, int times) {
    for (int i = 0; i < times; ++i) {
        table.NoteRepeat(method);
    }
}
} // namespace

TEST_CASE("register writes: the ten methods repeated most, most first", "[register-writes]") {
    Table table;
    // Twelve methods, 1 to 12 repeats, in an order that is neither sorted nor reversed.
    const std::uint32_t methods[] = {0x200, 0x10, 0xdff, 0x45, 0x300, 0x7, 0x150, 0x900, 0x22, 0x600, 0x1, 0x400};
    for (int i = 0; i < 12; ++i) {
        Repeat(table, methods[i], (i * 5) % 12 + 1);
    }
    const auto top = table.MostRepeated();
    for (std::size_t i = 0; i < top.size(); ++i) {
        INFO(i);
        CHECK(top[i].repeats == 12 - i);
    }
    // The method with 12 repeats is the one at i = 7 ((7 * 5) % 12 + 1 = 12): 0x900.
    CHECK(top[0].method == 0x900);
    // The two with the fewest (1 and 2) are left out.
    for (const auto& entry : top) {
        CHECK(entry.repeats >= 3);
    }
}

TEST_CASE("register writes: ties go to the lower method, unused slots are zero", "[register-writes]") {
    Table table;
    Repeat(table, 0x300, 2);
    Repeat(table, 0x100, 2);
    Repeat(table, 0x200, 5);
    const auto top = table.MostRepeated();
    CHECK(top[0].method == 0x200);
    CHECK(top[0].repeats == 5);
    CHECK(top[1].method == 0x100);
    CHECK(top[2].method == 0x300);
    CHECK(top[3].repeats == 0);
    CHECK(top[3].method == 0);
    // A full table: an eleventh method that ties with the tenth stays out.
    Table full;
    for (std::uint32_t method = 1; method <= 11; ++method) {
        Repeat(full, method, 3);
    }
    const auto full_top = full.MostRepeated();
    CHECK(full_top.back().method == 10);
}

TEST_CASE("register writes: reset and methods outside the table", "[register-writes]") {
    Table table;
    Repeat(table, 0x10, 4);
    Repeat(table, Table::Methods, 2);
    Repeat(table, Table::Methods - 1, 1);
    CHECK(table.Outside() == 2);
    CHECK(table.MostRepeated()[1].method == Table::Methods - 1);
    table.Reset();
    CHECK(table.MostRepeated()[0].repeats == 0);
    CHECK(table.Outside() == 0);
}

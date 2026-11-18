// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The region bookkeeping and page decision (StepFor) of the Windows fault handler of SparseLargeVector (game-notes.md G1) and the zeroing
// of ZeroRegion. The handler itself and the decommit it no longer does only exist on Windows; what runs here is the
// pure region logic it uses and the values ZeroRegion leaves.

#include <array>
#include <catch2/catch_test_macros.hpp>

#include "common/sparse_large_vector.h"

namespace {
using namespace Common::SparseVectorRegion;
constexpr u64 Bits = 12;
} // namespace

TEST_CASE("A sparse vector region ends before the first page past the vector", "[sparse-large-vector]") {
    constexpr u64 base = 0x1bf78be0000;
    const auto region = Of(base, 0x5000, Bits);
    REQUIRE(region == Pages{base >> Bits, (base >> Bits) + 5});
    REQUIRE(Contains(region, base >> Bits));
    REQUIRE(Contains(region, (base >> Bits) + 4));
    // The page right after belongs to whatever the host reserved there (before: <=, committed as zeros).
    REQUIRE_FALSE(Contains(region, (base >> Bits) + 5));
    REQUIRE_FALSE(Contains(region, (base >> Bits) - 1));
}

TEST_CASE("A freed sparse vector is found by its base page", "[sparse-large-vector]") {
    constexpr u64 base = 0x299741d0000;
    const auto region = Of(base, 0x10000, Bits);
    REQUIRE(StartsAt(region, base, Bits));
    // Before, the base in bytes was compared with the first page: a region never matched and stayed in the list.
    REQUIRE(region.first != base);
    REQUIRE_FALSE(StartsAt(region, base + 0x1000, Bits));
    REQUIRE_FALSE(StartsAt(Of(base + 0x10000, 0x1000, Bits), base, Bits));
}

TEST_CASE("ZeroRegion zeroes exactly its range, whole pages included", "[sparse-large-vector]") {
    const u64 per_page = Common::HostPageSize / sizeof(u64);
    Common::SparseLargeVector<u64> vector(per_page * 4);
    for (u64 i = 0; i < per_page * 4; ++i) {
        vector.Set(i, i + 1);
    }
    // Half of page 0, all of pages 1 and 2, a quarter of page 3.
    const u64 start = per_page / 2;
    const u64 end = per_page * 3 + per_page / 4;
    vector.ZeroRegion(start, end);
    for (u64 i = 0; i < per_page * 4; ++i) {
        INFO("index " << i);
        REQUIRE(vector[i] == (i >= start && i < end ? 0 : i + 1));
    }
    // The zeroed pages stay usable for the next mapping.
    vector.Set(per_page + 7, 99);
    REQUIRE(vector[per_page + 7] == 99);
}

TEST_CASE("A read request never downgrades a committed read-write page", "[sparse-large-vector]") {
    // committed, reserved, readable, writable, write
    REQUIRE(StepFor(true, false, true, true, false) == PageStep::Keep);
    REQUIRE(StepFor(true, false, true, true, true) == PageStep::Keep);
}

TEST_CASE("The page step table of the fault handler", "[sparse-large-vector]") {
    // A read-only committed page is upgraded by a write, kept by a read.
    REQUIRE(StepFor(true, false, true, false, true) == PageStep::Protect);
    REQUIRE(StepFor(true, false, true, false, false) == PageStep::Keep);
    // A committed page with no access is protected for either request.
    REQUIRE(StepFor(true, false, false, false, false) == PageStep::Protect);
    REQUIRE(StepFor(true, false, false, false, true) == PageStep::Protect);
    // Reserved pages commit, anything else is refused.
    REQUIRE(StepFor(false, true, false, false, false) == PageStep::Commit);
    REQUIRE(StepFor(false, true, false, false, true) == PageStep::Commit);
    REQUIRE(StepFor(false, false, false, false, false) == PageStep::Refuse);
    REQUIRE(StepFor(false, false, false, false, true) == PageStep::Refuse);
}

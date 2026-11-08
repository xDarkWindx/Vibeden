// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <vector>
#include "core/hle/kernel/address_arbiter_contract.h"
#include "core/virtual_address_range.h"

using namespace Kernel::AddressArbiterContract;
using Kernel::Svc::ArbitrationType;
TEST_CASE("K1 equality includes both halves and the sign bit", "[k1]") {
    REQUIRE(Equal64(0x1234567800000001LL, 0x1234567800000001LL));
    REQUIRE_FALSE(Equal64(1, 0x1234567800000001LL));
    REQUIRE_FALSE(Equal64(0x1234567800000001LL, 1));
    REQUIRE(Equal64(std::numeric_limits<s64>::min(), std::numeric_limits<s64>::min()));
    REQUIRE_FALSE(Equal64(std::numeric_limits<s64>::min(), 0));
}
TEST_CASE("K1 alignment is eight bytes only for type three", "[k1]") {
    for (u32 type = 0; type <= 3; ++type) {
        auto arb = static_cast<ArbitrationType>(type);
        REQUIRE(IsAligned(0x1000, arb));
        REQUIRE_FALSE(IsAligned(0x1002, arb));
        REQUIRE(IsAligned(0x1004, arb) == (type != 3));
    }
}
TEST_CASE("K1 legacy types compare signed low words", "[k1]") {
    REQUIRE(Equal32(-1, 0x12345678ffffffffLL));
    REQUIRE(Equal32(7, 0x1234567800000007LL));
    REQUIRE_FALSE(Equal32(8, 0x1234567800000007LL));
    REQUIRE(Less32(-2, 0x12345678ffffffffLL));
    REQUIRE_FALSE(Less32(0, 0x12345678ffffffffLL));
    REQUIRE_FALSE(Less32(-1, 0x12345678ffffffffLL));
    REQUIRE(Less32(-1, 0x1234567800000000LL));
}
TEST_CASE("K1 virtual range checks every page and rejects wrap", "[k1]") {
    using Core::Memory::IsValidAddressRange;
    std::vector<u64> pages;
    const auto valid = [&](u64 page) { pages.push_back(page); return page != 0x2000; };
    REQUIRE(IsValidAddressRange(0x1000, 8, 4096, valid));
    REQUIRE(pages == std::vector<u64>{0x1000});
    pages.clear();
    REQUIRE_FALSE(IsValidAddressRange(0x1ffc, 8, 4096, valid));
    REQUIRE(pages == std::vector<u64>{0x1000, 0x2000});
    pages.clear();
    REQUIRE_FALSE(IsValidAddressRange(~u64{0} - 3, 8, 4096, valid));
    REQUIRE(pages.empty());
    REQUIRE(IsValidAddressRange(~u64{0} - 8, 8, 4096, [](u64) { return true; }));
    REQUIRE(IsValidAddressRange(0x2000, 0, 4096, valid));
    REQUIRE(pages.empty());
    REQUIRE_FALSE(IsValidAddressRange(0x2001, 0, 4096, valid));
    REQUIRE(pages == std::vector<u64>{0x2000});
}

TEST_CASE("K1 invalid user range never reads memory", "[k1]") {
    s64 out = 99;
    unsigned reads = 0;
    auto read = [&](u64 address) -> u64 { REQUIRE(address == 0x1000); ++reads; return 0x1234567800000001ULL; };
    auto valid = [](u64 base, u64 size) { REQUIRE(base == 0x1000); REQUIRE(size == 8); return false; };
    REQUIRE_FALSE(Read64(0x1000, &out, valid, read));
    REQUIRE(out == 99);
    REQUIRE(reads == 0);
    REQUIRE(Read64(0x1000, &out, [](u64, u64) { return true; }, read));
    REQUIRE(out == 0x1234567800000001LL);
    REQUIRE(reads == 1);
}

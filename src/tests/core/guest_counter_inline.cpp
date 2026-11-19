// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 34 (JIT-CLOCK): core/guest_counter_inline.h, the arithmetic guest_counter_read=inline emits, against
// the plain read it replaces. Run by tools/policy-harness (-O2, ASan+UBSan) and its mutants.py.

#include <cstdint>
#include <initializer_list>
#include <random>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "common/uint128.h"
#include "core/guest_counter_inline.h"

namespace {
namespace I = Core::Timing::InlineCounter;

// The plain read with the scale at 1: GetGuestCounterTicks(high64(tsc * factor), native_abi) (core_timing.cpp,
// cpu_features.cpp GetGuestCNTPCT, arm_dynarmic_64.cpp GetCNTPCT).
std::uint64_t Plain(std::uint64_t tsc, std::uint64_t factor, bool native_abi) {
    return Core::Timing::GetGuestCounterTicks(Common::MultiplyHigh(tsc, factor), native_abi);
}

} // namespace

TEST_CASE("policy guest_counter_read inline: bit-identical to plain at every counter frequency and ABI", "[policy-pure]") {
    std::mt19937_64 random{20261119};
    // Host counter frequencies: the user's Ryzen 7 5700X (3.4 GHz), others, and a slow one.
    for (const std::uint64_t frequency : std::initializer_list<std::uint64_t>{3'400'000'000ULL, 3'792'000'000ULL, 2'112'000'000ULL, 1'000'000'000ULL,
                                          100'000'000ULL}) {
        const std::uint64_t factor = Common::GetFixedPoint64Factor(Core::Hardware::CNTFREQ, frequency);
        for (const bool native_abi : {false, true}) {
            INFO("frequency " << frequency << ", native ABI " << native_abi);
            const I::Params params = I::Make(factor, native_abi);
            CHECK(params.factor == factor);
            // Edges of the division (a multiple of CNTFREQ, one before, one after), then a day, a year and a century
            // of uptime, then random values below a century.
            const std::uint64_t day = frequency * 86'400ULL;
            for (const std::uint64_t tsc : std::initializer_list<std::uint64_t>{0, 1, frequency - 1, frequency, frequency + 1, day, day * 365,
                                            day * 36'500}) {
                INFO("tsc " << tsc);
                CHECK(I::Value(tsc, params) == Plain(tsc, factor, native_abi));
            }
            // Counted, the first divergence named: one assertion for the batch.
            int differing = 0;
            std::uint64_t first = 0;
            const auto compare = [&](std::uint64_t tsc) {
                if (I::Value(tsc, params) != Plain(tsc, factor, native_abi) && differing++ == 0) {
                    first = tsc;
                }
            };
            for (int i = 0; i < 20'000; ++i) {
                compare(random() % (day * 36'500));
            }
            // Every host count of a whole second, and the one before it (the edges of the division by CNTFREQ).
            for (std::uint64_t seconds = 1; seconds < 2'000; ++seconds) {
                compare(seconds * frequency - 1);
                compare(seconds * frequency);
            }
            INFO("first differing tsc " << first);
            CHECK(differing == 0);
        }
    }
    // The native ABI's frequency (31.25 MHz) over the counter's (19.2 MHz); the other ABI reads the counter as it is.
    CHECK(I::Make(7, false).multiplier == 0);
    CHECK(I::Make(7, true).multiplier == 31'250'000);
    CHECK(I::Make(7, true).divisor == Core::Hardware::CNTFREQ);
}

TEST_CASE("policy guest_counter_read inline: where it does not apply, the first reason in order", "[policy-pure]") {
    const auto text = [](const char* refusal) { return refusal != nullptr ? std::string{refusal} : std::string{"(applies)"}; };
    CHECK(text(I::Refusal(true, true, true, false)) == "(applies)");
    CHECK(text(I::Refusal(false, false, false, true)) == "the host is not x86-64");
    CHECK(text(I::Refusal(true, false, false, true)) == "the host counter is not invariant (the clock is not rdtsc)");
    CHECK(text(I::Refusal(true, true, false, true)) == "single core (the counter follows the cycle count)");
    CHECK(text(I::Refusal(true, true, true, true)) == "sync_core_speed scales the counter by the speed limit");
}

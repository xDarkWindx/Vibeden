// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 19.1 (guest_counter_read): the guest's counter read without the fences of the host counter keeps
// the scale and the epoch of the fenced one. Run by tools/wall-clock-harness (the real common/cpu_features.cpp, rdtsc.cpp
// and steady_clock.cpp). On a host without an invariant TSC both reads are the OS clock and the case still holds.

#include <chrono>
#include <cstdint>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "common/cpu_features.h"
#ifdef ARCHITECTURE_x86_64
#include "common/x64/rdtsc.h"
#endif

namespace {
// One CNTPCT tick is 1/19.2 MHz (52 ns, ~150 cycles of a 3 GHz TSC). An unfenced rdtsc may run a few tens of cycles early
// or late against its neighbours, so two ticks cover it; the bound is not a measure of the clock's resolution.
constexpr std::int64_t kSlack = 2;
} // namespace

TEST_CASE("wall clock: the guest counter read sits between two fenced reads of the same scale", "[wall-clock]") {
    const auto& clock = Common::g_wall_clock;
    for (int i = 0; i < 100'000; ++i) {
        const std::int64_t before = clock.GetCNTPCT();
        const std::int64_t guest = clock.GetGuestCNTPCT();
        const std::int64_t after = clock.GetCNTPCT();
        INFO("iteration " << i << ": before " << before << ", guest " << guest << ", after " << after);
        REQUIRE(guest >= before - kSlack);
        REQUIRE(guest <= after + kSlack);
    }
}

TEST_CASE("wall clock: the guest counter read does not go back on one thread and follows real time", "[wall-clock]") {
    const auto& clock = Common::g_wall_clock;
    std::int64_t last = clock.GetGuestCNTPCT();
    for (int i = 0; i < 1'000'000; ++i) {
        const std::int64_t now = clock.GetGuestCNTPCT();
        INFO("iteration " << i << ": " << last << " then " << now);
        REQUIRE(now >= last);
        last = now;
    }
    // 50 ms of real time are 960 000 ticks at 19.2 MHz; both reads must see the same advance (within the slack).
    const std::int64_t fenced_start = clock.GetCNTPCT();
    const std::int64_t guest_start = clock.GetGuestCNTPCT();
    std::this_thread::sleep_for(std::chrono::milliseconds{50});
    const std::int64_t fenced_end = clock.GetCNTPCT();
    const std::int64_t guest_end = clock.GetGuestCNTPCT();
    const std::int64_t fenced_delta = fenced_end - fenced_start;
    const std::int64_t guest_delta = guest_end - guest_start;
    INFO("fenced advanced " << fenced_delta << ", guest " << guest_delta);
    CHECK(fenced_delta >= 900'000);
    CHECK(guest_delta >= 900'000);
    CHECK(guest_delta >= fenced_delta - 2 * kSlack);
    CHECK(guest_delta <= fenced_delta + 2 * kSlack);
}

#ifdef ARCHITECTURE_x86_64
TEST_CASE("wall clock: the unfenced rdtsc stays between two fenced ones up to a few cycles", "[wall-clock]") {
    for (int i = 0; i < 100'000; ++i) {
        const std::uint64_t before = Common::X64::FencedRDTSC();
        const std::uint64_t plain = Common::X64::RDTSC();
        const std::uint64_t after = Common::X64::FencedRDTSC();
        INFO("iteration " << i);
        // The fences keep `before` ahead of the stamp up to the pipeline's reordering window (a few hundred cycles).
        REQUIRE(plain + 400 >= before);
        REQUIRE(plain <= after + 400);
    }
}
#endif

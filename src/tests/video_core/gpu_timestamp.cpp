// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/ocarina-walk-design.md 9.1 (P-1): the GPU timestamp of reports, against the real
// video_core/gpu_timestamp.h.

#include <chrono>
#include <cstdint>
#include <random>
#include <catch2/catch_test_macros.hpp>
#include "video_core/gpu_timestamp.h"

namespace {
using Settings::GpuClock;

struct Timing {
    u64 ns = 0;
    u64 gpu_ticks = 0;
    std::chrono::nanoseconds GetGlobalTimeNs() const {
        return std::chrono::nanoseconds{static_cast<std::int64_t>(ns)};
    }
    u64 GetGPUTicks() const {
        return gpu_ticks;
    }
};

u64 Read(u64 now, u64 ticks, bool native_ns, GpuClock clock, u64 present_ns) {
    return Tegra::ReadGpuTimestamp(Timing{now, ticks}, native_ns, clock, present_ns);
}
} // namespace

TEST_CASE("GPU timestamp legacy ticks are divided by 1, 256 and 512", "[gpu-timestamp]") {
    constexpr u64 ticks = 1'000'000'000ULL;
    // The nanosecond clock and the present must not leak into the legacy path.
    CHECK(Read(77, ticks, false, GpuClock::Normal, 5) == ticks);
    CHECK(Read(77, ticks, false, GpuClock::Boost, 5) == ticks / 256);
    CHECK(Read(77, ticks, false, GpuClock::Overclock, 5) == ticks / 512);
}

TEST_CASE("GPU timestamp native divides only the time since the present by 1, 4 and 16", "[gpu-timestamp]") {
    constexpr u64 present = 1'000'000;
    constexpr u64 now = present + 1'600'000;
    CHECK(Read(now, 999, true, GpuClock::Normal, present) == now);
    CHECK(Read(now, 999, true, GpuClock::Boost, present) == present + 400'000);
    CHECK(Read(now, 999, true, GpuClock::Overclock, present) == present + 100'000);
}

TEST_CASE("GPU timestamp native at or before the present is the clock itself", "[gpu-timestamp]") {
    for (const GpuClock clock : {GpuClock::Normal, GpuClock::Boost, GpuClock::Overclock}) {
        CHECK(Read(500, 0, true, clock, 500) == 500);
        // A present stamped after this read (another thread) never moves the timestamp ahead.
        CHECK(Read(400, 0, true, clock, 500) == 400);
    }
    // Truncation at the edges: one nanosecond since a present at 0, divisor 4, gives 0.
    CHECK(Read(1, 0, true, GpuClock::Boost, 0) == 0);
    CHECK(Read(0, 0, true, GpuClock::Overclock, 0) == 0);
    CHECK(Read(3, 0, true, GpuClock::Boost, 0) == 0);
    CHECK(Read(4, 0, true, GpuClock::Boost, 0) == 1);
}

TEST_CASE("GPU timestamp native trails the clock by at most the time since the present and never decreases",
          "[gpu-timestamp]") {
    // Walk-D1: with mode and divisor fixed, present <= now gives 0 <= now - result <= now - present, and a
    // sequence with now and present both increasing does not decrease.
    std::mt19937_64 rng(11);
    for (const GpuClock clock : {GpuClock::Normal, GpuClock::Boost, GpuClock::Overclock}) {
        u64 now = 0;
        u64 present = 0;
        u64 last = 0;
        u64 checked = 0;
        for (int i = 0; i < 20000; ++i) {
            now += rng() % 50'000;
            if (rng() % 8 == 0) {
                present = now - rng() % (now - present + 1); // a present between the last one and now
            }
            const u64 result = Read(now, 0, true, clock, present);
            REQUIRE(present <= now);
            CHECK(result <= now);
            CHECK(now - result <= now - present);
            CHECK(result >= last);
            last = result;
            ++checked;
        }
        CHECK(checked == 20000);
    }
}

TEST_CASE("GPU timestamp session gets nanoseconds only after a native channel and with the policy",
          "[gpu-timestamp]") {
    {
        Tegra::GpuTimestampSession session{true};
        CHECK_FALSE(session.Nanoseconds()); // no channel yet
        const auto legacy = session.NoteChannel(false);
        CHECK_FALSE(legacy.first_native);
        CHECK_FALSE(legacy.mixed_abis);
        CHECK_FALSE(session.Nanoseconds()); // a Switch 1 session stays on ticks
        const auto native = session.NoteChannel(true);
        CHECK(native.first_native);
        CHECK(native.mixed_abis); // both ABIs in one session, said once
        CHECK(session.Nanoseconds());
        // Session rule (Walk-D2): any later report of this GPU, a legacy channel's included.
        const auto again = session.NoteChannel(false);
        CHECK_FALSE(again.first_native);
        CHECK_FALSE(again.mixed_abis);
        CHECK(session.Nanoseconds());
        CHECK_FALSE(session.NoteChannel(true).first_native);
    }
    {
        // The policy at legacy-ticks: never nanoseconds, native channel or not.
        Tegra::GpuTimestampSession session{false};
        CHECK(session.NoteChannel(true).first_native);
        CHECK_FALSE(session.Nanoseconds());
        CHECK_FALSE(session.PolicyNanoseconds());
    }
    {
        // Native first, then legacy: the warning comes with the legacy channel.
        Tegra::GpuTimestampSession session{true};
        CHECK_FALSE(session.NoteChannel(true).mixed_abis);
        CHECK(session.NoteChannel(false).mixed_abis);
    }
}

TEST_CASE("GPU timestamp session keeps the last present", "[gpu-timestamp]") {
    Tegra::GpuTimestampSession session{true};
    CHECK(session.PresentNs() == 0);
    session.NotePresent(123);
    session.NotePresent(456);
    CHECK(session.PresentNs() == 456);
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "common/overlay_figures.h"

namespace F = Common::OverlayFigures;
using Catch::Approx;

namespace {
std::deque<F::Sample> Steady(double ms, double seconds, double step = 0.5) {
    std::deque<F::Sample> out;
    for (double t = 0; t < seconds; t += step) {
        out.push_back({ms, step});
    }
    return out;
}
} // namespace

TEST_CASE("Overlay tail: steady 20 ms has no long frames and a 50 FPS low", "[overlay]") {
    const auto tail = F::ComputeTail(Steady(20.0, 60.0));
    REQUIRE(tail.covered_seconds == Approx(60.0));
    REQUIRE(tail.frames == Approx(3000.0));
    REQUIRE(tail.long_frames_per_minute == Approx(0.0));
    REQUIRE(tail.low_1pct_fps == Approx(50.0));
}

TEST_CASE("Overlay tail: long frames are counted per minute by their share of time", "[overlay]") {
    // 30 s at 20 ms (1500 frames) and 30 s at 50 ms (600 frames above 40 ms) -> 600 per 60 s.
    auto samples = Steady(20.0, 30.0);
    for (const auto& s : Steady(50.0, 30.0)) {
        samples.push_back(s);
    }
    const auto tail = F::ComputeTail(samples);
    REQUIRE(tail.long_frames_per_minute == Approx(600.0));
    // 2100 frames, worst 1% = 21 frames, all at 50 ms.
    REQUIRE(tail.low_1pct_fps == Approx(20.0));
}

TEST_CASE("Overlay tail: the 1% low mixes the worst sample with the next when it has too few frames", "[overlay]") {
    // 1000 frames at 10 ms (10 s) plus 2 frames at 500 ms (1 s): 1002 frames, 1% = 10.02 frames:
    // 2 at 500 ms and 8.02 at 10 ms -> mean (1000 + 80.2) / 10.02 ms.
    std::deque<F::Sample> samples{{10.0, 10.0}, {500.0, 1.0}};
    const auto tail = F::ComputeTail(samples);
    REQUIRE(tail.low_1pct_fps == Approx(1000.0 * 10.02 / (1000.0 + 80.2)).epsilon(1e-6));
}

TEST_CASE("Overlay tail: empty and invalid samples give zeros", "[overlay]") {
    std::deque<F::Sample> samples{{0.0, 0.5}, {20.0, 0.0}};
    const auto tail = F::ComputeTail(samples);
    REQUIRE(tail.frames == 0.0);
    REQUIRE(tail.low_1pct_fps == 0.0);
    REQUIRE(F::ComputeTail({}).covered_seconds == 0.0);
}

TEST_CASE("Overlay trim keeps about the window and never empties", "[overlay]") {
    auto samples = Steady(20.0, 120.0);
    F::Trim(samples);
    double total = 0;
    for (const auto& s : samples) {
        total += s.seconds;
    }
    REQUIRE(total >= 60.0);
    REQUIRE(total < 60.5);
    std::deque<F::Sample> one{{20.0, 100.0}};
    F::Trim(one);
    REQUIRE(one.size() == 1);
}

TEST_CASE("Overlay settle: short window is settling", "[overlay]") {
    const auto r = F::ComputeSettle(Steady(20.0, 30.0));
    REQUIRE(r.state == F::SettleState::TooShort);
    REQUIRE(r.covered_seconds == Approx(30.0));
}

TEST_CASE("Overlay settle: flat 60 s settles; a 10% step does not; 4% does", "[overlay]") {
    REQUIRE(F::ComputeSettle(Steady(20.0, 60.0)).state == F::SettleState::Settled);
    auto step = Steady(20.0, 30.0);
    for (const auto& s : Steady(22.0, 30.0)) {
        step.push_back(s);
    }
    const auto drifting = F::ComputeSettle(step);
    REQUIRE(drifting.state == F::SettleState::Drifting);
    REQUIRE(drifting.drift == Approx(0.1));
    auto small = Steady(20.0, 30.0);
    for (const auto& s : Steady(20.8, 30.0)) {
        small.push_back(s);
    }
    REQUIRE(F::ComputeSettle(small).state == F::SettleState::Settled);
}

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

TEST_CASE("Overlay tail: one long frame among short ones is counted and sets the 1% low (Overlay-B1)", "[overlay]") {
    // The reviewer's case: 99 frames of 19 ms and one of 119 ms. As one 2 s interval of mean 20 ms this showed no
    // long frame and a 1% low of 50 FPS; per frame it is one long frame in 2 s and a 1% low of 1000 / 119.
    std::deque<F::Sample> frames;
    for (int i = 0; i < 99; ++i) {
        frames.push_back(F::FrameSample(19.0));
    }
    frames.push_back(F::FrameSample(119.0));
    const auto tail = F::ComputeTail(frames);
    REQUIRE(tail.frames == Approx(100.0));
    REQUIRE(tail.covered_seconds == Approx(2.0));
    REQUIRE(tail.long_frames_per_minute == Approx(30.0));
    REQUIRE(tail.low_1pct_fps == Approx(1000.0 / 119.0));
}

TEST_CASE("Overlay frame capture: nothing is kept while off, frames are intervals between presents", "[overlay]") {
    F::FrameCapture capture;
    capture.Present(0.0);
    capture.Present(16.0);
    REQUIRE(capture.Take().empty());

    capture.Enable(true);
    capture.Present(100.0); // the first present only starts the count
    capture.Present(119.0);
    capture.Present(238.0);
    const std::vector<double> frames = capture.Take();
    REQUIRE(frames.size() == 2);
    REQUIRE(frames[0] == Approx(19.0));
    REQUIRE(frames[1] == Approx(119.0));
    REQUIRE(capture.Take().empty());
    // The count goes on across a Take: the next frame is measured from the last present.
    capture.Present(258.0);
    REQUIRE(capture.Take() == std::vector<double>{20.0});

    // Off forgets everything, the last present too: a later capture does not measure across the gap.
    capture.Present(300.0);
    capture.Enable(false);
    capture.Enable(true);
    capture.Present(5000.0);
    REQUIRE(capture.Take().empty());
    capture.Present(5010.0);
    REQUIRE(capture.Take() == std::vector<double>{10.0});
}

TEST_CASE("Overlay frame capture: frames nobody takes are bounded and the loss is counted", "[overlay]") {
    F::FrameCapture capture;
    capture.Enable(true);
    for (std::size_t i = 0; i <= F::FrameCapture::MaxFrames + 5; ++i) {
        capture.Present(static_cast<double>(i));
    }
    std::size_t dropped = 0;
    REQUIRE(capture.Take(&dropped).size() == F::FrameCapture::MaxFrames);
    REQUIRE(dropped == 5);
    REQUIRE(capture.Take(&dropped).empty());
    REQUIRE(dropped == 0);
}

TEST_CASE("Overlay policies: the drain routes fold into one entry and a long list is cut and counted", "[overlay]") {
    namespace F = Common::OverlayFigures;
    REQUIRE(F::CompactPolicies("") == "");
    REQUIRE(F::CompactPolicies("render_thread=on, front_wake=event") == "render_thread=on, front_wake=event");
    // The family folds where its first entry was, by mode, with the count.
    REQUIRE(F::CompactPolicies("a=1, route_drain_acquire=e, route_drain_list_cut=e, b=2, route_drain_bind=e-r, "
                               "route_carried_draw=post") ==
            "a=1, route_drain_*=e (2), route_drain_*=e-r (1), b=2, route_carried_draw=post");
    // Past the limit the rest is counted, after folding.
    REQUIRE(F::CompactPolicies("a=1, b=2, c=3, d=4", 2) == "a=1, b=2, +2 more");
    REQUIRE(F::CompactPolicies("a=1, b=2", 2) == "a=1, b=2");
    REQUIRE(F::CompactPolicies("route_drain_x=e, route_drain_y=e, a=1", 1) == "route_drain_*=e (2), +1 more");
}


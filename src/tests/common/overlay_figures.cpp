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

TEST_CASE("Overlay policies: the list splits one entry per line and the summary counts it", "[overlay]") {
    namespace F = Common::OverlayFigures;
    const F::PolicyList none = F::SplitPolicies("");
    REQUIRE(none.entries.empty());
    REQUIRE(none.non_default == 0);
    REQUIRE(F::PolicySummary(none) == "default");

    const F::PolicyList two = F::SplitPolicies("render_thread=on, front_wake=event");
    REQUIRE(two.entries == std::vector<std::string>{"render_thread=on", "front_wake=event"});
    REQUIRE(two.non_default == 2);
    REQUIRE(F::PolicySummary(two) == "2 non-default");

    // Every entry is kept, in order, whatever the length: the panel shows the whole profile.
    std::string text;
    for (int i = 0; i < 20; ++i) {
        text += (i == 0 ? "" : ", ") + std::string{"p"} + std::to_string(i) + "=x";
    }
    const F::PolicyList twenty = F::SplitPolicies(text);
    REQUIRE(twenty.entries.size() == 20);
    REQUIRE(twenty.entries.front() == "p0=x");
    REQUIRE(twenty.entries.back() == "p19=x");
    REQUIRE(F::PolicySummary(twenty) == "20 non-default");

    // A registry error is not a "name=mode" entry: shown verbatim, never counted as a policy.
    const F::PolicyList broken = F::SplitPolicies("invalid registry");
    REQUIRE(broken.entries == std::vector<std::string>{"invalid registry"});
    REQUIRE(broken.non_default == 0);
    REQUIRE(F::PolicySummary(broken) == "invalid registry");
}

TEST_CASE("Overlay environment switches: every EDEN_ key but EDEN_POLICY, sorted", "[overlay]") {
    namespace F = Common::OverlayFigures;
    REQUIRE(F::EnvironmentSwitches({}).empty());
    const std::vector<std::string> env{"PATH=C:\\bin", "EDEN_MACRO_COND_POST=1", "EDEN_POLICY=render_thread=off",
                                       "EDEN_BACK_THREAD_STATS=medio", "EDENX=1", "eden_lower=1", "EDEN_NOVALUE"};
    REQUIRE(F::EnvironmentSwitches(env) ==
            std::vector<std::string>{"EDEN_BACK_THREAD_STATS=medio", "EDEN_MACRO_COND_POST=1"});
}

TEST_CASE("Overlay policies: the panel adds columns instead of cutting, balanced", "[overlay]") {
    namespace F = Common::OverlayFigures;
    REQUIRE(F::PolicyColumns({}, 10).empty());
    // Fits: one column, one entry per line.
    REQUIRE(F::PolicyColumns({"a=1", "b=2", "c=3"}, 3) == std::vector<std::string>{"a=1\nb=2\nc=3"});
    // One row short: two columns of 2 and 2, not 3 and 1.
    REQUIRE(F::PolicyColumns({"a=1", "b=2", "c=3", "d=4"}, 3) == std::vector<std::string>{"a=1\nb=2", "c=3\nd=4"});
    // Odd count: the last column is the shorter one.
    REQUIRE(F::PolicyColumns({"a", "b", "c", "d", "e"}, 4) == std::vector<std::string>{"a\nb\nc", "d\ne"});
    // A very short window still keeps every entry; 0 rows counts as 1.
    REQUIRE(F::PolicyColumns({"a", "b", "c"}, 0) == std::vector<std::string>{"a", "b", "c"});
    // 20 entries in 12 rows: two columns of 10, all 20 present.
    std::vector<std::string> twenty;
    for (int i = 0; i < 20; ++i) {
        twenty.push_back("p" + std::to_string(i));
    }
    const auto columns = F::PolicyColumns(twenty, 12);
    REQUIRE(columns.size() == 2);
    REQUIRE(columns[0].starts_with("p0\n"));
    REQUIRE(columns[0].ends_with("\np9"));
    REQUIRE(columns[1].starts_with("p10\n"));
    REQUIRE(columns[1].ends_with("\np19"));
}


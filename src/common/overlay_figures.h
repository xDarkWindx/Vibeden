// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <deque>
#include <vector>

// Pure figures of the performance overlay's capture context (docs/performance-roadmap.md 0): the tail of the last 60 s
// and whether the run has settled. No Qt, no clock, no state: the overlay keeps the samples and calls these at its own
// update rate, only while it is visible. A sample is the mean frametime of one update interval, so a single long frame
// inside an interval is averaged into it; the figures are therefore a floor of the real tail, never above it.
namespace Common::OverlayFigures {

inline constexpr double WINDOW_SECONDS = 60.0;
inline constexpr double LONG_FRAME_MS = 40.0;
inline constexpr double SETTLE_DRIFT = 0.05;
/// Below this many frames the 1% low is the single worst update, not a percentile; the overlay says the count.
inline constexpr double FULL_PERCENTILE_FRAMES = 1000.0;

struct Sample {
    double frametime_ms; ///< mean frametime over the interval
    double seconds;      ///< length of the interval
};

/// Drops the oldest samples while the rest still cover the window; bounded by the window, not by a count.
inline void Trim(std::deque<Sample>& samples, double window = WINDOW_SECONDS) {
    double total = 0.0;
    for (const Sample& s : samples) {
        total += s.seconds;
    }
    while (samples.size() > 1 && total - samples.front().seconds >= window) {
        total -= samples.front().seconds;
        samples.pop_front();
    }
}

struct Tail {
    double covered_seconds{};
    double frames{};
    double long_frames_per_minute{}; ///< frames above LONG_FRAME_MS, scaled to a minute
    double low_1pct_fps{};           ///< FPS of the mean frametime of the worst 1% of frames; 0 with no frames
};

inline Tail ComputeTail(const std::deque<Sample>& samples) {
    Tail tail;
    std::vector<Sample> valid;
    for (const Sample& s : samples) {
        if (s.frametime_ms > 0.0 && s.seconds > 0.0) {
            valid.push_back(s);
            tail.covered_seconds += s.seconds;
            tail.frames += s.seconds * 1000.0 / s.frametime_ms;
        }
    }
    if (valid.empty()) {
        return tail;
    }
    double long_frames = 0.0;
    for (const Sample& s : valid) {
        if (s.frametime_ms > LONG_FRAME_MS) {
            long_frames += s.seconds * 1000.0 / s.frametime_ms;
        }
    }
    tail.long_frames_per_minute = long_frames * 60.0 / tail.covered_seconds;
    std::sort(valid.begin(), valid.end(),
              [](const Sample& a, const Sample& b) { return a.frametime_ms > b.frametime_ms; });
    // The worst 1% of frames, at least one frame: walk from the slowest sample down.
    const double want = std::max(1.0, tail.frames * 0.01);
    double taken = 0.0;
    double time_ms = 0.0;
    for (const Sample& s : valid) {
        const double frames = s.seconds * 1000.0 / s.frametime_ms;
        const double use = std::min(frames, want - taken);
        taken += use;
        time_ms += use * s.frametime_ms;
        if (taken >= want) {
            break;
        }
    }
    tail.low_1pct_fps = taken > 0.0 ? 1000.0 * taken / time_ms : 0.0;
    return tail;
}

enum class SettleState { Settled, TooShort, Drifting };

struct Settle {
    SettleState state{SettleState::TooShort};
    double covered_seconds{};
    double drift{}; ///< |second - first| / first, mean frametime of the two halves; 0 when too short
};

/// "settled" needs a full window and the mean frametime of its two halves within SETTLE_DRIFT. The halves split the
/// covered time in two; the sample that straddles the middle counts for the part on each side.
inline Settle ComputeSettle(const std::deque<Sample>& samples, double window = WINDOW_SECONDS) {
    Settle result;
    for (const Sample& s : samples) {
        if (s.frametime_ms > 0.0 && s.seconds > 0.0) {
            result.covered_seconds += s.seconds;
        }
    }
    if (result.covered_seconds < window) {
        return result;
    }
    const double middle = result.covered_seconds / 2.0;
    double at = 0.0;
    double first_frames = 0.0, first_seconds = 0.0, second_frames = 0.0, second_seconds = 0.0;
    for (const Sample& s : samples) {
        if (!(s.frametime_ms > 0.0 && s.seconds > 0.0)) {
            continue;
        }
        const double in_first = std::clamp(middle - at, 0.0, s.seconds);
        const double in_second = s.seconds - in_first;
        first_seconds += in_first;
        first_frames += in_first * 1000.0 / s.frametime_ms;
        second_seconds += in_second;
        second_frames += in_second * 1000.0 / s.frametime_ms;
        at += s.seconds;
    }
    if (first_frames <= 0.0 || second_frames <= 0.0) {
        return result;
    }
    const double first_mean = first_seconds * 1000.0 / first_frames;
    const double second_mean = second_seconds * 1000.0 / second_frames;
    result.drift = std::abs(second_mean - first_mean) / first_mean;
    result.state = result.drift > SETTLE_DRIFT ? SettleState::Drifting : SettleState::Settled;
    return result;
}

} // namespace Common::OverlayFigures

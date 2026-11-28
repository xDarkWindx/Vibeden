// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

// Pure figures of the performance overlay's capture context (docs/performance-roadmap.md 0): the tail of the last 60 s
// and whether the run has settled. No Qt and no clock: the overlay keeps the samples and calls these at its own update
// rate, only while it is visible. A sample is ONE presented frame (review Overlay-B1, performance-roadmap 7.1: with the
// mean of an update interval as the sample, 99 frames of 19 ms and one of 119 ms showed no frame above 40 ms and a 1%
// low of 50 FPS). The frames come from FrameCapture, which the emulation feeds only while the overlay asks for it.
namespace Common::OverlayFigures {

inline constexpr double WINDOW_SECONDS = 60.0;
inline constexpr double LONG_FRAME_MS = 40.0;
inline constexpr double SETTLE_DRIFT = 0.05;
/// Below this many frames the 1% low is the single worst update, not a percentile; the overlay says the count.
inline constexpr double FULL_PERCENTILE_FRAMES = 1000.0;

struct Sample {
    double frametime_ms; ///< time of the frame (of each frame, when the sample stands for several equal ones)
    double seconds;      ///< time the sample covers: the frame's own time for one frame
};

/// One presented frame as a sample.
[[nodiscard]] constexpr Sample FrameSample(double frametime_ms) {
    return {frametime_ms, frametime_ms / 1000.0};
}

/// The time of each presented frame, kept only while someone asks (the overlay, while visible): the presenting thread
/// pays one relaxed load per frame when off, and one clock value and a short lock when on. Bounded: frames beyond
/// MaxFrames that nobody took are dropped and counted, never grown without limit.
class FrameCapture {
public:
    static constexpr std::size_t MaxFrames = 8192;

    /// Turning it off forgets what was kept and the last frame's time: a later capture starts empty.
    void Enable(bool on) {
        if (enabled.exchange(on, std::memory_order_relaxed) == on) {
            return;
        }
        std::scoped_lock lock{mutex};
        frames_ms.clear();
        has_last = false;
        dropped = 0;
    }
    [[nodiscard]] bool Enabled() const {
        return enabled.load(std::memory_order_relaxed);
    }
    /// A frame was presented at `now_ms` (any monotonic clock, in milliseconds). The first one only starts the count.
    void Present(double now_ms) {
        if (!Enabled()) [[likely]] {
            return;
        }
        std::scoped_lock lock{mutex};
        if (has_last) {
            if (frames_ms.size() < MaxFrames) {
                frames_ms.push_back(now_ms - last_ms);
            } else {
                ++dropped;
            }
        }
        last_ms = now_ms;
        has_last = true;
    }
    /// The frames since the last Take, oldest first; `dropped_out`: how many were lost to the bound since then.
    [[nodiscard]] std::vector<double> Take(std::size_t* dropped_out = nullptr) {
        std::scoped_lock lock{mutex};
        if (dropped_out != nullptr) {
            *dropped_out = dropped;
        }
        dropped = 0;
        std::vector<double> out;
        out.swap(frames_ms);
        return out;
    }

private:
    std::atomic<bool> enabled{false};
    std::mutex mutex;
    std::vector<double> frames_ms;
    double last_ms{};
    bool has_last{};
    std::size_t dropped{};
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

/// The non-default policies as the overlays show them, split from the ", "-separated text of
/// Core::Policy::NonDefaultPolicies(): one entry per line in the policies panel. `non_default` counts the "name=mode"
/// entries; anything else (the text is "invalid registry" when the registry failed) stays an entry, shown, never dropped.
struct PolicyList {
    std::vector<std::string> entries;
    std::size_t non_default{};
};

[[nodiscard]] inline PolicyList SplitPolicies(std::string_view policies) {
    PolicyList list;
    while (!policies.empty()) {
        const std::size_t comma = policies.find(", ");
        const std::string_view entry = policies.substr(0, comma);
        policies = comma == std::string_view::npos ? std::string_view{} : policies.substr(comma + 2);
        if (entry.empty()) {
            continue;
        }
        if (entry.find('=') != std::string_view::npos) {
            ++list.non_default;
        }
        list.entries.emplace_back(entry);
    }
    return list;
}

/// The performance overlay's one-line summary (the policies panel has the whole list): "default", "N non-default", or
/// the first entry that is not "name=mode" (an error text) verbatim, so a broken registry does not read as a count.
[[nodiscard]] inline std::string PolicySummary(const PolicyList& list) {
    if (list.entries.empty()) {
        return "default";
    }
    if (list.non_default != list.entries.size()) {
        return *std::find_if(list.entries.begin(), list.entries.end(),
                             [](const std::string& entry) { return entry.find('=') == std::string::npos; });
    }
    return std::to_string(list.non_default) + " non-default";
}

/// The emulator's environment switches as the overlays show them (user, 2026-11-28): every `EDEN_*` variable but
/// `EDEN_POLICY` (its policies are listed already), as "NAME=value", sorted, so a screenshot says which experiment keys
/// were on. `environment` holds "NAME=value" strings (the process environment); anything without '=' is skipped.
[[nodiscard]] inline std::vector<std::string> EnvironmentSwitches(const std::vector<std::string>& environment) {
    constexpr std::string_view prefix = "EDEN_";
    constexpr std::string_view policy = "EDEN_POLICY=";
    std::vector<std::string> switches;
    for (const std::string& entry : environment) {
        const std::string_view view{entry};
        if (view.substr(0, prefix.size()) != prefix || view.substr(0, policy.size()) == policy ||
            view.find('=') == std::string_view::npos) {
            continue;
        }
        switches.push_back(entry);
    }
    std::sort(switches.begin(), switches.end());
    return switches;
}

/// The policies panel's columns, each up to `max_rows` entries joined by '\n': as few columns as hold every entry,
/// balanced (rows split evenly, the last column the shortest), never cutting one, so a screenshot shows the whole list.
/// `max_rows` is how many lines fit in the height the panel has; 0 counts as 1.
[[nodiscard]] inline std::vector<std::string> PolicyColumns(const std::vector<std::string>& entries,
                                                             std::size_t max_rows) {
    std::vector<std::string> columns;
    if (entries.empty()) {
        return columns;
    }
    max_rows = std::max<std::size_t>(max_rows, 1);
    const std::size_t count = (entries.size() + max_rows - 1) / max_rows;
    const std::size_t rows = (entries.size() + count - 1) / count;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (i % rows == 0) {
            columns.emplace_back();
        } else {
            columns.back() += '\n';
        }
        columns.back() += entries[i];
    }
    return columns;
}

} // namespace Common::OverlayFigures

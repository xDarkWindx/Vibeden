// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/critical-path-study.md 10.37.2 and 10.40 (E2-2): the pure parts of the policy e2_samples_budget, a declared
// performance experiment of the posted path (render_thread=on) on what the samples budget (render_view.h
// SamplesPostBudget) charges. No Vulkan, no engine type: the rasterizer and the query cache call these with the real
// registers and slots, src/tests/video_core/e2_samples_budget.cpp (tools/frame-stats-harness) with the real Ledger.

#include <atomic>
#include <cstdint>
#include <string>

#include "video_core/shader_build_stats.h"

namespace VideoCommon::E2SamplesBudget {

/// In the order of the policy's modes (core/policy_registry.h, kE2SamplesBudgetModes).
enum class Mode : unsigned char { Off = 0, Zpass = 1, Full = 2 };

/// E2-2a (and e2-2): a posted draw or clear is charged to the samples budget only when its own zpass counter is on.
[[nodiscard]] constexpr bool SkipsZpassOff(Mode mode) noexcept {
    return mode == Mode::Zpass || mode == Mode::Full;
}

/// E, at the post: whether the draw or clear reserves a step and a bank slot of the budget. The answer is also the bit
/// the slot carries to R (render prepares by it, never by its own view of the register). Off: always, as before.
[[nodiscard]] constexpr bool ChargesSamples(Mode mode, bool zpass_enabled) noexcept {
    return !SkipsZpassOff(mode) || zpass_enabled;
}

/// R, at the play: whether PrepareCounter runs. By the slot's bit; the register R's CounterEnable reads only adds a
/// PrepareCounter when the two disagree the other way (a StartCounter without its preparation would throw in
/// Ledger::Begin with a full tail, sample_segments.h). That case is a defect, counted by Diverges.
[[nodiscard]] constexpr bool RenderPrepares(bool slot_bit, bool register_enabled) noexcept {
    return slot_bit || register_enabled;
}

/// R: the slot's bit and the register R reads disagree (E's view and R's view of zpass_pixel_count_enable differ). Only
/// meaningful with the policy on (with off the bit is always set).
[[nodiscard]] constexpr bool Diverges(Mode mode, bool slot_bit, bool register_enabled) noexcept {
    return mode != Mode::Off && slot_bit != register_enabled;
}

/// E2-2b: the budget pays a packet and gives back a whole tail of steps or reports instead of refusing at the limit (the
/// seal then happens on R). Not with EDEN_QUERY_SEGMENT_VALUES=1: that seal takes a staging download (not R's).
[[nodiscard]] constexpr bool Recharges(Mode mode, bool diagnose_values) noexcept {
    return mode == Mode::Full && !diagnose_values;
}

/// The mode as the policy spells it, for the log and the statistics line.
[[nodiscard]] constexpr const char* Name(Mode mode) noexcept {
    switch (mode) {
    case Mode::Off:
        return "off";
    case Mode::Zpass:
        return "e2-2a";
    case Mode::Full:
        return "e2-2";
    }
    return "off";
}

/// The window counts of the "Render thread" line's e2_samples_budget part (relaxed; taken by the statistics report).
struct Snapshot {
    std::uint64_t uncharged_draws{};   ///< posted draws E did not charge (their zpass counter off)
    std::uint64_t uncharged_clears{};  ///< posted clears E did not charge
    std::uint64_t divergences{};       ///< R: the slot's bit and R's register differ (must be 0)
    std::uint64_t recharged_slices{};  ///< E2-2b: a packet paid for a whole tail of steps
    std::uint64_t recharged_reports{}; ///< E2-2b: a packet paid for a whole tail of reports
};

struct Counters {
    std::atomic<std::uint64_t> uncharged_draws{}, uncharged_clears{}, divergences{}, recharged_slices{},
        recharged_reports{};

    static void Add(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {
        counter.fetch_add(value, std::memory_order_relaxed);
    }
    /// Single-writer increment (E only, taken on E by MaybeReport): avoids a LOCK XADD per draw.
    static void AddSingleWriter(std::atomic<std::uint64_t>& counter, std::uint64_t value) noexcept {
        counter.store(counter.load(std::memory_order_relaxed) + value, std::memory_order_relaxed);
    }
    [[nodiscard]] Snapshot Take() noexcept {
        const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
        Snapshot s;
        s.uncharged_draws = take(uncharged_draws);
        s.uncharged_clears = take(uncharged_clears);
        s.divergences = take(divergences);
        s.recharged_slices = take(recharged_slices);
        s.recharged_reports = take(recharged_reports);
        return s;
    }
};
/// The emulator's (one rasterizer).
inline Counters counters;

/// E2-2b as in effect (Recharges with render_thread=on), set once by the rasterizer's constructor before any packet is
/// posted: the query cache's seal alarm and the statistics read it (a seal by slices, reset or a full tail inside a
/// posted packet is then paid, not a defect).
inline std::atomic<bool> seals_paid{false};

/// The e2_samples_budget part of the "Render thread" line: empty with the policy off; with it on, always said (zeros
/// included). `render_thread_on`: the policy acts only on the posted path. `recharging`: E2-2b in effect.
[[nodiscard]] inline std::string FormatLine(const Snapshot& c, double seconds, Mode mode, bool render_thread_on,
                                            bool recharging) {
    if (mode == Mode::Off) {
        return {};
    }
    std::string line = std::string{"; e2_samples_budget="} + Name(mode);
    if (!render_thread_on) {
        return line + ": inactive (render_thread is not on)";
    }
    using ShaderBuildStats::Fixed;
    const auto per_second = [&](std::uint64_t value) {
        return Fixed(seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0, 0) + "/s";
    };
    line += ": uncharged draws " + per_second(c.uncharged_draws) + ", clears " + per_second(c.uncharged_clears) +
            "; zpass bit against R's register (must be 0) " + std::to_string(c.divergences);
    if (mode == Mode::Full) {
        if (recharging) {
            line += "; packets paid for a tail of steps " + per_second(c.recharged_slices) + ", of reports " +
                    per_second(c.recharged_reports);
        } else {
            line += "; recharge off (EDEN_QUERY_SEGMENT_VALUES=1)";
        }
    }
    return line;
}

} // namespace VideoCommon::E2SamplesBudget

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

// D4 (docs/ocarina-walk-design.md 30 and 31), statistics only: where each draw.end of the 3D engine goes. The
// draw-preparing thread owns the counters (BackStats::DrawThread), so nothing here is atomic.
namespace VideoCommon::DrawEndOutcomes {

/// What DrawManager::ProcessDraw did with a draw. The early returns keep the order of its checks.
enum class Outcome : std::uint8_t {
    Drawn,           ///< Handed to the rasterizer
    ConditionFalse,  ///< Render condition false (Maxwell3D::ShouldExecute)
    ZeroCount,       ///< Native path: no vertex or index
    ZeroInstances,   ///< Native path: instance count zero
    ExecutionFailed, ///< Native path: native execution already marked failed
    Other,           ///< Native path: not the Vulkan backend (marks the execution failed)
    Count,
};

/// The native-path checks of ProcessDraw, in its order (count, instances, failed execution, backend). `is_vulkan` is
/// called only when the earlier checks pass, as ProcessDraw reads the setting only then.
template <typename IsVulkan>
constexpr Outcome ClassifyNative(std::uint32_t count, std::uint32_t instance_count, bool execution_failed,
                                 IsVulkan&& is_vulkan) {
    if (count == 0) return Outcome::ZeroCount;
    if (instance_count == 0) return Outcome::ZeroInstances;
    if (execution_failed) return Outcome::ExecutionFailed;
    if (!is_vulkan()) return Outcome::Other;
    return Outcome::Drawn;
}

struct Counters {
    /// draw.end in general or inline-index mode, by what ProcessDraw did.
    std::array<std::uint64_t, static_cast<std::size_t>(Outcome::Count)> ends{};
    std::uint64_t inline_index{};       ///< ... of which in inline-index mode
    std::uint64_t accumulated{};        ///< draw.end in instance mode: the instance waits for the deferred draw
    std::uint64_t deferred{};           ///< Deferred draws issued (DrawDeferred)
    std::uint64_t deferred_instances{}; ///< ... and their instances
    /// PD2-E5-D1: draws that meet the OCCL_LEAN condition (render_view.h IsOcclLeanDraw), counted by the preparing thread
    /// when it draws or posts (a draw lent to R is not counted).
    std::uint64_t occl_lean_candidates{};
};

/// One draw.end that reached ProcessDraw. An out-of-range outcome is counted as Other, not dropped.
inline void NoteEnd(Counters& counters, Outcome outcome, bool inline_index) {
    const auto index = static_cast<std::size_t>(outcome);
    ++counters.ends[index < counters.ends.size() ? index : static_cast<std::size_t>(Outcome::Other)];
    if (inline_index) ++counters.inline_index;
}

inline void NoteAccumulated(Counters& counters) {
    ++counters.accumulated;
}

inline void NoteDeferred(Counters& counters, std::uint32_t instances) {
    ++counters.deferred;
    counters.deferred_instances += instances;
}

/// The alarm of the report line (docs/back-thread-split-plan.md 3.29): a draw.end that returned early because the native
/// execution had already failed, in the window (the count, not the rounded rate).
[[nodiscard]] inline bool Alarm(const Counters& counts) {
    return counts.ends[static_cast<std::size_t>(Outcome::ExecutionFailed)] != 0;
}

/// `not_sent_by_front`: draw.end the split's front left out inside an instance loop (C-2, docs/ocarina-walk-design.md
/// 38); with the instances accumulated on the back, they add up to what the back alone counted before C-2.
inline std::string Report(const Counters& counts, std::uint64_t not_sent_by_front, double seconds) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(0);
    const auto rate = [&](std::uint64_t value) { return static_cast<double>(value) / seconds; };
    const auto end = [&](Outcome outcome) { return rate(counts.ends[static_cast<std::size_t>(outcome)]); };
    out << "Draw ends (D4): drew " << end(Outcome::Drawn) << "/s, returned early (condition false "
        << end(Outcome::ConditionFalse) << "/s, count zero " << end(Outcome::ZeroCount) << "/s, instance count zero "
        << end(Outcome::ZeroInstances) << "/s, execution failed " << end(Outcome::ExecutionFailed) << "/s, other "
        << end(Outcome::Other) << "/s), inline index among them " << rate(counts.inline_index)
        << "/s; instances accumulated " << rate(counts.accumulated) << "/s on the back, not sent by the front "
        << rate(not_sent_by_front) << "/s; deferred draws "
        << rate(counts.deferred) << "/s with " << rate(counts.deferred_instances) << " instances/s ("
        << std::setprecision(2)
        << (counts.deferred != 0 ? static_cast<double>(counts.deferred_instances) /
                                       static_cast<double>(counts.deferred)
                                 : 0.0)
        << " per draw); occl-lean candidates " << std::setprecision(0) << rate(counts.occl_lean_candidates) << "/s";
    return out.str();
}

} // namespace VideoCommon::DrawEndOutcomes

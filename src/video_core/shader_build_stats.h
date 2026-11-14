// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <locale>
#include <sstream>
#include <string>

// docs/speed-round.md V4.3, statistics only: what loading and building shader pipelines costs, and the log lines that
// say it. Pure (integers, strings and atomics; no Vulkan, no log, no clock of its own), so that the tests run THE lines
// the emulator prints (src/tests/video_core/shader_build_stats.cpp, built by tools/frame-stats-harness).
namespace VideoCommon::ShaderBuildStats {

/// A decimal number with `digits` after the point, always with a dot (the log is read by tools/perf-report).
[[nodiscard]] inline std::string Fixed(double value, int digits) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.setf(std::ios::fixed);
    out.precision(digits);
    out << value;
    return out.str();
}

/// V4.3 item 1: one load of the disk pipeline cache (PipelineCache::LoadDiskResources), one line per run.
struct LoadTotals {
    std::uint64_t records{};        ///< Records read from the file (pipelines of every kind)
    std::uint64_t graphics_built{}; ///< Queued and ended with a pipeline
    std::uint64_t compute_built{};
    std::uint64_t failed{};         ///< Queued and ended without a pipeline (refused or failed)
    std::uint64_t stale{};          ///< Skipped: written by another translation (FileEnvironment::IsStale)
    std::uint64_t device{};         ///< Skipped: the key needs a dynamic state or feature this device lacks, or the reverse
    std::uint64_t duplicates{};     ///< Skipped: the same graphics key twice
    double seconds{};               ///< From the start of the load to the end of the last build
    std::uint64_t threads{};        ///< Pipeline workers that built them
    bool stopped{};                 ///< The load was asked to stop before the end
};

/// `[Shaders] load: ...`, printed always (statistics on or off): it is one line per run.
[[nodiscard]] inline std::string FormatLoad(const LoadTotals& t) {
    std::string text = "[Shaders] load: " + std::to_string(t.records) + " records read; " +
                       std::to_string(t.graphics_built) + " graphics and " + std::to_string(t.compute_built) +
                       " compute pipelines built, " + std::to_string(t.failed) + " failed; skipped " +
                       std::to_string(t.stale) + " by an older translation, " + std::to_string(t.device) +
                       " by a device feature, " + std::to_string(t.duplicates) + " duplicate keys; " +
                       Fixed(t.seconds, 2) + " s on " + std::to_string(t.threads) + " threads";
    if (t.stopped) {
        text += "; stopped before the end";
    }
    return text;
}

} // namespace VideoCommon::ShaderBuildStats

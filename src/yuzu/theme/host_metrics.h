// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

// Host figures the status leaf and the overlay show next to the game's (desenho-tecnico-ui-temas.md
// 8.4 item 4, 8b): memory of the process, memory free in the system and the process's CPU share.
// The arithmetic is pure, over readings the caller supplies, so the tests feed it by hand; ReadHost
// takes one reading from the system (Windows: GetProcessMemoryInfo, GlobalMemoryStatusEx and
// GetProcessTimes; Linux: /proc/self/statm, sysinfo and getrusage). No Qt.
namespace DesktopTheme {

// One reading. An unknown value (another platform, a failed call) is empty and shows as "n/a".
struct HostReading {
    std::optional<std::uint64_t> process_bytes; // resident memory (working set) of the process
    std::optional<std::uint64_t> free_bytes;    // physical memory free for programs
    std::optional<std::uint64_t> total_bytes;   // physical memory installed
    std::optional<std::uint64_t> cpu_ns;        // user plus kernel CPU time of the process so far
    std::uint64_t wall_ns{};                    // a steady clock, for the CPU share
    unsigned logical_cpus{};
};

struct HostMetrics {
    std::optional<std::uint64_t> process_bytes;
    std::optional<std::uint64_t> free_bytes;
    std::optional<std::uint64_t> total_bytes;
    // Percent of the whole machine (every logical CPU busy with this process is 100), over the time
    // since the previous reading; empty on the first reading or when time did not advance.
    std::optional<double> cpu_percent;
};

// CPU time over wall time over logical CPUs, as a percent clamped to 0..100. Empty when either
// reading lacks the CPU time, the wall clock did not advance, the CPU time went back or the count of
// CPUs is unknown.
[[nodiscard]] std::optional<double> CpuPercent(const HostReading& previous, const HostReading& now);
[[nodiscard]] HostMetrics ComputeHostMetrics(const std::optional<HostReading>& previous,
                                             const HostReading& now);

// The resident set of /proc/self/statm ("size resident shared ..." in pages) in bytes.
[[nodiscard]] std::optional<std::uint64_t> ParseStatmResident(std::string_view statm,
                                                              std::uint64_t page_size);

// One reading from the running system: three system calls, no allocation beyond the statm line.
[[nodiscard]] HostReading ReadHost();

// Keeps the previous reading for the CPU share. Owned and called by one thread (the UI's), at the
// status bar cadence (500 ms), only while something shows the figures.
class HostSampler {
public:
    HostMetrics Sample();
    // The next sample starts a new CPU window (after a pause in sampling the share would average
    // over the gap).
    void Reset() {
        previous.reset();
    }

private:
    std::optional<HostReading> previous;
};

} // namespace DesktopTheme

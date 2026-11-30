// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "yuzu/theme/host_metrics.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <thread>

#ifdef _WIN32
// clang-format off
#include <windows.h>
#include <psapi.h>
// clang-format on
#elif defined(__linux__)
#include <fstream>
#include <string>
#include <sys/resource.h>
#include <sys/sysinfo.h>
#include <unistd.h>
#endif

namespace DesktopTheme {

std::optional<double> CpuPercent(const HostReading& previous, const HostReading& now) {
    if (!previous.cpu_ns || !now.cpu_ns || now.logical_cpus == 0 || now.wall_ns <= previous.wall_ns ||
        *now.cpu_ns < *previous.cpu_ns) {
        return std::nullopt;
    }
    const double cpu = static_cast<double>(*now.cpu_ns - *previous.cpu_ns);
    const double wall = static_cast<double>(now.wall_ns - previous.wall_ns);
    return std::clamp(cpu / (wall * static_cast<double>(now.logical_cpus)) * 100.0, 0.0, 100.0);
}

HostMetrics ComputeHostMetrics(const std::optional<HostReading>& previous, const HostReading& now) {
    HostMetrics metrics;
    metrics.process_bytes = now.process_bytes;
    metrics.free_bytes = now.free_bytes;
    metrics.total_bytes = now.total_bytes;
    if (previous) {
        metrics.cpu_percent = CpuPercent(*previous, now);
    }
    return metrics;
}

std::optional<std::uint64_t> ParseStatmResident(std::string_view statm, std::uint64_t page_size) {
    // "size resident shared text lib data dt": the second number.
    const auto space = statm.find(' ');
    if (space == std::string_view::npos || page_size == 0) {
        return std::nullopt;
    }
    const auto rest = statm.substr(space + 1);
    std::uint64_t pages = 0;
    const auto [end, ec] = std::from_chars(rest.data(), rest.data() + rest.size(), pages);
    if (ec != std::errc{} || end == rest.data() ||
        (end != rest.data() + rest.size() && *end != ' ' && *end != '\n')) {
        return std::nullopt;
    }
    return pages * page_size;
}

HostReading ReadHost() {
    HostReading reading;
    reading.wall_ns = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
    reading.logical_cpus = std::thread::hardware_concurrency();
#ifdef _WIN32
    const HANDLE process = GetCurrentProcess();
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    // The K32 entry point lives in kernel32 (Windows 7 and later): no psapi.lib to link.
    if (K32GetProcessMemoryInfo(process, &counters, sizeof(counters))) {
        reading.process_bytes = counters.WorkingSetSize;
    }
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status)) {
        reading.free_bytes = status.ullAvailPhys;
        reading.total_bytes = status.ullTotalPhys;
    }
    FILETIME created{}, exited{}, kernel{}, user{};
    if (GetProcessTimes(process, &created, &exited, &kernel, &user)) {
        const auto ticks = [](const FILETIME& t) {
            return (static_cast<std::uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime;
        };
        reading.cpu_ns = (ticks(kernel) + ticks(user)) * 100; // FILETIME counts 100 ns
    }
#elif defined(__linux__)
    if (std::ifstream statm("/proc/self/statm"); statm) {
        std::string line;
        std::getline(statm, line);
        reading.process_bytes =
            ParseStatmResident(line, static_cast<std::uint64_t>(sysconf(_SC_PAGESIZE)));
    }
    struct sysinfo info {};
    if (sysinfo(&info) == 0) {
        // Free plus buffers: the page cache counts as used here, so this reads lower than the
        // "available" figure of Windows for the same load.
        reading.free_bytes = (static_cast<std::uint64_t>(info.freeram) + info.bufferram) * info.mem_unit;
        reading.total_bytes = static_cast<std::uint64_t>(info.totalram) * info.mem_unit;
    }
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
        const auto ns = [](const timeval& t) {
            return static_cast<std::uint64_t>(t.tv_sec) * 1'000'000'000ULL +
                   static_cast<std::uint64_t>(t.tv_usec) * 1'000ULL;
        };
        reading.cpu_ns = ns(usage.ru_utime) + ns(usage.ru_stime);
    }
#endif
    // Other systems: memory and CPU stay unknown and show as "n/a".
    return reading;
}

HostMetrics HostSampler::Sample() {
    const HostReading now = ReadHost();
    HostMetrics metrics = ComputeHostMetrics(previous, now);
    previous = now;
    return metrics;
}

} // namespace DesktopTheme

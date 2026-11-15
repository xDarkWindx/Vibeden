// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

#include "video_core/draw_path_stats.h"

// docs/draw-path-plan.md 13 (GW), statistics only: the waits for the host GPU of the threads that are not the draw
// thread, by origin: the scheduler's Wait(tick) (what called it) and the guest threads blocked in
// GPU::Impl::WaitForSyncOperation (per guest core, the read path OnCPURead apart from the other callers). Pure (atomics,
// integers and strings; no Vulkan, no thread-local, no clock): the timers that feed it live in back_thread_stats.h and
// the tests run THE counters and THE line the emulator logs (src/tests/video_core/gpu_wait_origins.cpp, built by
// tools/frame-stats-harness).
//
// Threads: every cell is written by whichever thread waited (relaxed atomics, as BackStats::Shared is) and taken by the
// report on the draw thread; a count and its ticks taken a chunk apart do not matter at a four-second window.
namespace VideoCommon::GpuWaitOrigins {

/// What called Scheduler::Wait on a thread that is not the draw thread. `Other` is every call that set no origin.
enum class Origin : std::uint8_t {
    Other,
    Fence,       ///< InnerFence::Wait (vk_fence_manager.cpp)
    Present,     ///< Swapchain::AcquireNextImage (vk_swapchain.cpp)
    BufferCache, ///< BufferCacheRuntime::Wait (vk_buffer_cache.cpp)
    Count,
};
inline constexpr std::size_t OriginCount = static_cast<std::size_t>(Origin::Count);

struct Cell {
    std::atomic<std::uint64_t> count{};
    std::atomic<std::uint64_t> ticks{};
    void Add(std::uint64_t waited) {
        count.fetch_add(1, std::memory_order_relaxed);
        ticks.fetch_add(waited, std::memory_order_relaxed);
    }
};

/// The two kinds of caller of WaitForSyncOperation: the guest's read of memory the GPU wrote (OnCPURead) and the rest.
enum class SyncCaller : std::size_t { Read, Other, Count };
inline constexpr std::size_t SyncCallerCount = static_cast<std::size_t>(SyncCaller::Count);

/// `Cores` guest cores and one more row for every thread that is not one.
template <std::size_t Cores>
struct Counters {
    std::array<Cell, OriginCount> scheduler;
    std::array<std::array<Cell, SyncCallerCount>, Cores + 1> sync;

    void AddScheduler(Origin origin, std::uint64_t waited) {
        scheduler[static_cast<std::size_t>(origin)].Add(waited);
    }
    /// `core` at or above Cores is a thread that is not a guest core.
    void AddSync(std::size_t core, SyncCaller caller, std::uint64_t waited) {
        sync[(std::min)(core, Cores)][static_cast<std::size_t>(caller)].Add(waited);
    }
};

struct CellTotals {
    std::uint64_t count{};
    std::uint64_t ticks{};
};

template <std::size_t Cores>
struct Totals {
    std::array<CellTotals, OriginCount> scheduler{};
    std::array<std::array<CellTotals, SyncCallerCount>, Cores + 1> sync{};
};

[[nodiscard]] inline CellTotals TakeCell(Cell& cell) {
    return {DrawPathStats::Detail::Take(cell.count), DrawPathStats::Detail::Take(cell.ticks)};
}

template <std::size_t Cores>
[[nodiscard]] Totals<Cores> Take(Counters<Cores>& counters) {
    Totals<Cores> totals;
    for (std::size_t origin = 0; origin < OriginCount; ++origin) {
        totals.scheduler[origin] = TakeCell(counters.scheduler[origin]);
    }
    for (std::size_t core = 0; core <= Cores; ++core) {
        for (std::size_t caller = 0; caller < SyncCallerCount; ++caller) {
            totals.sync[core][caller] = TakeCell(counters.sync[core][caller]);
        }
    }
    return totals;
}

/// The line of 13 (full level, group held). `seconds`: the window's length; `ticks_per_us`: the clock of the stamps.
template <std::size_t Cores>
[[nodiscard]] std::string FormatGpuWaits(const Totals<Cores>& t, double seconds, double ticks_per_us) {
    using DrawPathStats::Fixed;
    namespace Detail = DrawPathStats::Detail;
    const auto cell = [&](const CellTotals& c) {
        return Fixed(Detail::PerSecond(c.count, seconds), 1) + "/s " +
               Fixed(ticks_per_us > 0.0 ? Detail::PerSecond(c.ticks, seconds) / ticks_per_us : 0.0, 0) + " us/s";
    };
    static constexpr std::array<const char*, OriginCount> names{
        "other", "fence (InnerFence::Wait)", "presentation (vk_swapchain.cpp)",
        "buffer cache runtime (BufferCacheRuntime::Wait)"};
    // The order of the line: the three named origins, then the rest.
    static constexpr std::array<Origin, OriginCount> order{Origin::Fence, Origin::Present, Origin::BufferCache,
                                                           Origin::Other};
    std::string line = "GPU waits off the back thread by origin (GW, draw-path-plan 13): Wait(tick) on other threads: ";
    for (std::size_t i = 0; i < OriginCount; ++i) {
        const auto origin = static_cast<std::size_t>(order[i]);
        line += std::string{i != 0 ? ", " : ""} + names[origin] + " " + cell(t.scheduler[origin]);
    }
    line += "; guest threads in WaitForSyncOperation (OnCPURead | other callers), by guest core: ";
    for (std::size_t core = 0; core <= Cores; ++core) {
        line += std::string{core != 0 ? "; " : ""} + (core < Cores ? "core " + std::to_string(core) : "other threads") +
                " " + cell(t.sync[core][static_cast<std::size_t>(SyncCaller::Read)]) + " | " +
                cell(t.sync[core][static_cast<std::size_t>(SyncCaller::Other)]);
    }
    return line;
}

} // namespace VideoCommon::GpuWaitOrigins

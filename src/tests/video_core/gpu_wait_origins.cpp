// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 13 (GW): video_core/gpu_wait_origins.h, the counters of the waits for the host GPU by origin and
// the line the emulator logs. Run by tools/frame-stats-harness (-O2, ThreadSanitizer, ASan+UBSan) and its
// gpu-wait-mutants.py.

#include <cstdint>
#include <string>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/gpu_wait_origins.h"

namespace {
namespace W = VideoCommon::GpuWaitOrigins;
constexpr std::size_t Cores = 4;
using Counters = W::Counters<Cores>;

bool Contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}
} // namespace

TEST_CASE("GPU waits: each origin counts in its own cell", "[gpu-wait-origins]") {
    Counters counters;
    counters.AddScheduler(W::Origin::Fence, 10);
    counters.AddScheduler(W::Origin::Fence, 20);
    counters.AddScheduler(W::Origin::Present, 300);
    counters.AddScheduler(W::Origin::BufferCache, 4000);
    counters.AddScheduler(W::Origin::Other, 50000);
    const auto t = W::Take(counters);
    CHECK(t.scheduler[static_cast<std::size_t>(W::Origin::Fence)].count == 2);
    CHECK(t.scheduler[static_cast<std::size_t>(W::Origin::Fence)].ticks == 30);
    CHECK(t.scheduler[static_cast<std::size_t>(W::Origin::Present)].count == 1);
    CHECK(t.scheduler[static_cast<std::size_t>(W::Origin::Present)].ticks == 300);
    CHECK(t.scheduler[static_cast<std::size_t>(W::Origin::BufferCache)].ticks == 4000);
    CHECK(t.scheduler[static_cast<std::size_t>(W::Origin::Other)].ticks == 50000);
    // The take emptied them.
    const auto again = W::Take(counters);
    for (const auto& cell : again.scheduler) {
        CHECK(cell.count == 0);
        CHECK(cell.ticks == 0);
    }
}

TEST_CASE("GPU waits: the sync operation waits go to the row of the core and the column of the caller", "[gpu-wait-origins]") {
    Counters counters;
    counters.AddSync(0, W::SyncCaller::Read, 1);
    counters.AddSync(2, W::SyncCaller::Other, 20);
    counters.AddSync(2, W::SyncCaller::Read, 300);
    counters.AddSync(2, W::SyncCaller::Read, 300);
    // Cores itself and anything above are the threads that are not a guest core.
    counters.AddSync(Cores, W::SyncCaller::Other, 4000);
    counters.AddSync(Cores + 7, W::SyncCaller::Read, 50000);
    const auto t = W::Take(counters);
    constexpr auto read = static_cast<std::size_t>(W::SyncCaller::Read);
    constexpr auto other = static_cast<std::size_t>(W::SyncCaller::Other);
    CHECK(t.sync[0][read].count == 1);
    CHECK(t.sync[0][other].count == 0);
    CHECK(t.sync[2][read].count == 2);
    CHECK(t.sync[2][read].ticks == 600);
    CHECK(t.sync[2][other].ticks == 20);
    CHECK(t.sync[Cores][other].ticks == 4000);
    CHECK(t.sync[Cores][read].ticks == 50000);
    CHECK(t.sync[1][read].count == 0);
    CHECK(t.sync[3][other].count == 0);
    // The take emptied them.
    const auto again = W::Take(counters);
    for (const auto& row : again.sync) {
        for (const auto& cell : row) {
            CHECK(cell.count == 0);
            CHECK(cell.ticks == 0);
        }
    }
}

TEST_CASE("GPU waits: waiting threads lose no count", "[gpu-wait-origins]") {
    Counters counters;
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) {
        threads.emplace_back([&counters, i] {
            for (int n = 0; n < 5000; ++n) {
                counters.AddScheduler(W::Origin::Fence, 1);
                counters.AddSync(static_cast<std::size_t>(i), W::SyncCaller::Read, 2);
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    const auto t = W::Take(counters);
    CHECK(t.scheduler[static_cast<std::size_t>(W::Origin::Fence)].count == 20000);
    CHECK(t.scheduler[static_cast<std::size_t>(W::Origin::Fence)].ticks == 20000);
    for (std::size_t core = 0; core < 4; ++core) {
        CHECK(t.sync[core][static_cast<std::size_t>(W::SyncCaller::Read)].ticks == 10000);
    }
}

TEST_CASE("GPU waits: the line, per second and per microsecond, by origin and by core", "[gpu-wait-origins]") {
    W::Totals<Cores> t;
    t.scheduler[static_cast<std::size_t>(W::Origin::Fence)] = {1270, 2'000'000};
    t.scheduler[static_cast<std::size_t>(W::Origin::Present)] = {50, 6'000'000};
    t.scheduler[static_cast<std::size_t>(W::Origin::BufferCache)] = {10, 300'000};
    t.scheduler[static_cast<std::size_t>(W::Origin::Other)] = {90, 40'000};
    t.sync[1][static_cast<std::size_t>(W::SyncCaller::Read)] = {30, 1'500'000};
    t.sync[1][static_cast<std::size_t>(W::SyncCaller::Other)] = {5, 90'000};
    t.sync[Cores][static_cast<std::size_t>(W::SyncCaller::Other)] = {70, 3'000'000};
    // A window of 10 seconds on a clock of 1000 ticks per microsecond.
    const std::string line = W::FormatGpuWaits(t, 10.0, 1000.0);
    CHECK(line.rfind("GPU waits off the back thread by origin (GW, draw-path-plan 13): Wait(tick) on other threads: "
                     "fence (InnerFence::Wait) 127.0/s 200 us/s, presentation (vk_swapchain.cpp) 5.0/s 600 us/s, "
                     "buffer cache runtime (BufferCacheRuntime::Wait) 1.0/s 30 us/s, other 9.0/s 4 us/s; ",
                     0) == 0);
    CHECK(Contains(line, "guest threads in WaitForSyncOperation (OnCPURead | other callers), by guest core: "
                         "core 0 0.0/s 0 us/s | 0.0/s 0 us/s; core 1 3.0/s 150 us/s | 0.5/s 9 us/s; core 2 "));
    CHECK(Contains(line, "; other threads 0.0/s 0 us/s | 7.0/s 300 us/s"));
    // No clock, no division by zero.
    CHECK(Contains(W::FormatGpuWaits(t, 10.0, 0.0), "fence (InnerFence::Wait) 127.0/s 0 us/s"));
}

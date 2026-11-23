// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <string>
#include <thread>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "common/thread_budget.h"
#include "common/thread_budget_view.h"

namespace TB = Common::ThreadBudget;
namespace TV = Common::ThreadBudgetView;
using Catch::Approx;
using TB::Group;

namespace {
TB::Sample Valid(std::initializer_list<TB::ThreadShare> threads) {
    TB::Sample sample;
    sample.supported = true;
    sample.valid = true;
    sample.seconds = 0.5;
    for (const TB::ThreadShare& thread : threads) {
        sample.threads[sample.count++] = thread;
    }
    return sample;
}

const TV::Row& RowOf(const TV::View& view, Group group) {
    return view.rows[static_cast<std::size_t>(group)];
}
} // namespace

TEST_CASE("Overlay threads: a share times the frame time is ms per frame, work is CPU less spin", "[overlay][threads]") {
    // 60 fps: 16.67 ms per frame. The back burned half the wall time, a fifth of it spinning.
    const auto view = TV::Make(Valid({{Group::Back, 0.5, 0.1}}), 60.0);
    REQUIRE(view.state == TV::State::Valid);
    REQUIRE(view.frame_ms == Approx(1000.0 / 60.0));
    const TV::Row& back = RowOf(view, Group::Back);
    REQUIRE(back.present);
    REQUIRE(back.work_share == Approx(0.4));
    REQUIRE(back.work_ms == Approx(0.4 * 1000.0 / 60.0));
    REQUIRE(back.spin_ms == Approx(0.1 * 1000.0 / 60.0));
}

TEST_CASE("Overlay threads: work saturates at zero and one", "[overlay][threads]") {
    // A spin preempted by the OS is wall time with no CPU: more spin than CPU reads as no work, never negative.
    REQUIRE(TV::Work(0.2, 0.3) == 0.0);
    REQUIRE(TV::Work(1.04, 0.0) == 1.0);
    const auto view = TV::Make(Valid({{Group::Render, 0.2, 0.3}}), 30.0);
    REQUIRE(RowOf(view, Group::Render).work_ms == 0.0);
    REQUIRE(RowOf(view, Group::Render).spin_ms == Approx(0.3 * 1000.0 / 30.0));
}

TEST_CASE("Overlay threads: a group shows its busiest thread by work", "[overlay][threads]") {
    // The guest cores stamp no spin: the busiest is the larger CPU share. Two front entries: the larger CPU share with
    // more spin loses to the one with more work.
    const auto view = TV::Make(Valid({{Group::Game, 0.3, 0.0}, {Group::Game, 0.7, 0.0}, {Group::Game, 0.5, 0.0},
                                      {Group::Front, 0.9, 0.6}, {Group::Front, 0.5, 0.0}}),
                               50.0);
    REQUIRE(RowOf(view, Group::Game).work_share == Approx(0.7));
    REQUIRE(RowOf(view, Group::Front).work_share == Approx(0.5));
    REQUIRE(RowOf(view, Group::Front).spin_share == Approx(0.0));
}

TEST_CASE("Overlay threads: limited by the thread whose work passes 85% of the frame", "[overlay][threads]") {
    const auto none = TV::Make(Valid({{Group::Back, 0.84, 0.0}, {Group::Front, 0.95, 0.2}}), 40.0);
    REQUIRE_FALSE(none.limited);
    REQUIRE(TV::Lines(none).find("limited") == std::string::npos);

    const auto back = TV::Make(Valid({{Group::Back, 0.85, 0.0}, {Group::Game, 0.6, 0.0}}), 40.0);
    REQUIRE(back.limited);
    REQUIRE(back.limit == Group::Back);

    // Both over: the larger one.
    const auto render = TV::Make(Valid({{Group::Back, 0.88, 0.0}, {Group::Render, 0.97, 0.0}}), 40.0);
    REQUIRE(render.limit == Group::Render);
    REQUIRE(render.limit_share == Approx(0.97));
    REQUIRE(TV::Lines(render).find("limited by render (97% of the frame)") != std::string::npos);

    // The game is never the verdict: its CPU time includes the guest's own busy waits.
    const auto game = TV::Make(Valid({{Group::Back, 0.63, 0.0}, {Group::Game, 0.93, 0.0}}), 26.0);
    REQUIRE_FALSE(game.limited);
    REQUIRE(TV::Lines(game).find("limited") == std::string::npos);
    const auto behind_game = TV::Make(Valid({{Group::Back, 0.9, 0.0}, {Group::Game, 0.99, 0.0}}), 26.0);
    REQUIRE(behind_game.limit == Group::Back);
}

TEST_CASE("Overlay threads: a group without a thread has no row", "[overlay][threads]") {
    // render_thread=off: no "GPURender"; no split: no "GPUBack".
    const auto view = TV::Make(Valid({{Group::Front, 0.5, 0.05}, {Group::Game, 0.25, 0.0}}), 60.0);
    REQUIRE_FALSE(RowOf(view, Group::Render).present);
    REQUIRE_FALSE(RowOf(view, Group::Back).present);
    REQUIRE(TV::Lines(view) == "front 7.5 ms (+0.8 spin)\ngame 4.2 ms");
}

TEST_CASE("Overlay threads: first sample, no clock and no frames say so", "[overlay][threads]") {
    TB::Sample first;
    first.supported = true; // valid false: the first Take after Reset only sets baselines
    REQUIRE(TV::Make(first, 60.0).state == TV::State::NoData);
    REQUIRE(TV::Lines(TV::Make(first, 60.0)) == "threads: no data yet");
    REQUIRE(TV::LogLine(TV::Make(first, 60.0)) == "[ThreadBudget] threads: no data yet");

    TB::Sample unsupported;
    REQUIRE(TV::Lines(TV::Make(unsupported, 60.0)) == "threads: n/a");

    const auto menu = TV::Make(Valid({{Group::Front, 0.5, 0.0}}), 0.0);
    REQUIRE(menu.state == TV::State::NoFrames);
    REQUIRE(TV::Make(Valid({{Group::Front, 0.5, 0.0}}), std::nan("")).state == TV::State::NoFrames);
}

TEST_CASE("Overlay threads: the overlay lines and the log line carry the same figures", "[overlay][threads]") {
    auto sample = Valid({{Group::Front, 0.6, 0.1},
                         {Group::Back, 0.95, 0.05},
                         {Group::Render, 0.9, 0.45},
                         {Group::Worker, 0.2, 0.0},
                         {Group::Fence, 0.01, 0.0},
                         {Group::Game, 0.5, 0.0}});
    sample.dropped = 2;
    const auto view = TV::Make(sample, 50.0); // 20 ms per frame
    REQUIRE(TV::Lines(view) == "front 10.0 ms (+2.0 spin) | back 18.0 ms (+1.0 spin) | render 9.0 ms (+9.0 spin)\n"
                               "worker 4.0 ms | fence 0.2 ms | game 10.0 ms\n"
                               "limited by back (90% of the frame)\n"
                               "threads not kept: 2");
    REQUIRE(TV::LogLine(view) ==
            "[ThreadBudget] frame 20.0 ms | front 10.0 ms (+2.0 spin) | back 18.0 ms (+1.0 spin) | render 9.0 ms "
            "(+9.0 spin) | worker 4.0 ms | fence 0.2 ms | game 10.0 ms | limited by back (90% of the frame) | threads "
            "not kept: 2");
}

TEST_CASE("Overlay threads: names map to groups, other threads are ignored", "[overlay][threads]") {
    Group group{};
    REQUIRE((TB::GroupOf("GPU", group) && group == Group::Front));
    REQUIRE((TB::GroupOf("GPUBack", group) && group == Group::Back));
    REQUIRE((TB::GroupOf("GPURender", group) && group == Group::Render));
    REQUIRE((TB::GroupOf("VulkanWorker", group) && group == Group::Worker));
    REQUIRE((TB::GroupOf("GPUFencingThread", group) && group == Group::Fence));
    REQUIRE((TB::GroupOf("CPUCore_3", group) && group == Group::Game));
    REQUIRE((TB::GroupOf("CPUThread", group) && group == Group::Game));
    REQUIRE_FALSE(TB::GroupOf("GPUx", group));
    REQUIRE_FALSE(TB::GroupOf("VulkanPresent", group));
    REQUIRE_FALSE(TB::GroupOf("AudioRenderSystemManager", group));
}

TEST_CASE("Overlay threads: the spin edges do nothing unless wanted and registered", "[overlay][threads]") {
    TB::SetWanted(false);
    std::uint64_t start = TB::SpinBegin();
    REQUIRE(start == 0);
    TB::SetWanted(true);
    // This thread (the test runner) is not registered.
    start = TB::SpinBegin();
    REQUIRE(start == 0);
    TB::SetWanted(false);
}

TEST_CASE("Overlay threads: the report's wish for the spin edges is independent of the overlay's", "[overlay][threads]") {
    // docs/back-thread-split-plan.md 3.38: the statistics report reads the spin too; hiding the overlay must not stop it.
    TB::SetWanted(false);
    TB::SetReportWanted(false);
    REQUIRE_FALSE(TB::Wanted());
    TB::SetReportWanted(true);
    REQUIRE(TB::Wanted());
    TB::SetWanted(true);
    TB::SetWanted(false); // the overlay hidden again
    REQUIRE(TB::Wanted());
    TB::SetReportWanted(false);
    REQUIRE_FALSE(TB::Wanted());
    TB::SetWanted(true);
    TB::SetReportWanted(false); // the statistics off: the overlay still asks
    REQUIRE(TB::Wanted());
    TB::SetWanted(false);
    REQUIRE_FALSE(TB::Wanted());
}

TEST_CASE("Overlay threads: the report's Threads line says the busiest thread of each group in % of the window",
          "[overlay][threads]") {
    auto sample = Valid({{Group::Front, 0.6, 0.1},
                         {Group::Back, 0.95, 0.05},
                         {Group::Worker, 0.2, 0.0},
                         {Group::Game, 0.3, 0.0},
                         {Group::Game, 0.5, 0.0}});
    REQUIRE(TV::ReportLine(sample) == "Threads: front 50.0% (+10.0% spin), back 90.0% (+5.0% spin), worker 20.0%, game "
                                      "50.0%; busiest thread of each group, % of the window, work = CPU - spin");
    sample.dropped = 3;
    REQUIRE(TV::ReportLine(sample).ends_with("; threads not kept: 3"));
    TB::Sample first;
    first.supported = true;
    REQUIRE(TV::ReportLine(first) == "Threads: no data yet (this window sets the baselines)");
    REQUIRE(TV::ReportLine(TB::Sample{}) == "Threads: n/a (no per-thread CPU clock here)");
    REQUIRE(TV::ReportLine(Valid({})) ==
            "Threads: none measured; busiest thread of each group, % of the window, work = CPU - spin");
}

TEST_CASE("Overlay threads: a window under 0.1 s is not a sample", "[overlay][threads]") {
    TB::Reset();
    REQUIRE_FALSE(TB::Take().valid); // baselines
    // Right after: mostly the clocks' own steps.
    const TB::Sample short_window = TB::Take();
    REQUIRE_FALSE(short_window.valid);
    REQUIRE(short_window.count == 0);
}

#ifdef __linux__
namespace {
using namespace std::chrono_literals;

/// Shares of the group's entries in `sample` (count and the first one).
struct Seen {
    std::size_t count{};
    TB::ThreadShare first{};
};
Seen Find(const TB::Sample& sample, Group group) {
    Seen seen;
    for (std::size_t i = 0; i < sample.count; ++i) {
        if (sample.threads[i].group == group) {
            if (seen.count++ == 0) {
                seen.first = sample.threads[i];
            }
        }
    }
    return seen;
}

void Burn(const std::atomic<bool>& stop) {
    volatile std::uint64_t sink = 0;
    while (!stop.load(std::memory_order_relaxed)) {
        sink = sink + 1;
    }
}

/// Runs `body` on a thread named `name`; the thread lives until `stop`.
struct Named {
    std::atomic<bool> stop{false};
    std::atomic<bool> ready{false};
    std::thread thread;
    template <class F>
    Named(const char* name, F body) {
        thread = std::thread([this, name, body] {
            TB::RegisterThread(name);
            ready.store(true);
            body(stop);
        });
        while (!ready.load()) {
            std::this_thread::yield();
        }
    }
    ~Named() {
        stop.store(true);
        thread.join();
    }
};
} // namespace

TEST_CASE("Overlay threads: real threads, a burner is busy and a sleeper is not", "[overlay][threads][linux]") {
    TB::SetWanted(true);
    Named burner{"GPUBack", Burn};
    Named sleeper{"GPU", [](const std::atomic<bool>& stop) {
                      while (!stop.load()) {
                          std::this_thread::sleep_for(5ms);
                      }
                  }};
    Named ignored{"AudioThing", Burn};
    // A window long enough to be valid, then Reset: the next Take only sets the baselines.
    (void)TB::Take();
    std::this_thread::sleep_for(150ms);
    TB::Reset();
    REQUIRE_FALSE(TB::Take().valid); // baselines
    std::this_thread::sleep_for(400ms);
    const TB::Sample sample = TB::Take();
    TB::SetWanted(false);
    REQUIRE(sample.supported);
    REQUIRE(sample.valid);
    REQUIRE(sample.seconds == Approx(0.4).margin(0.2));
    const Seen back = Find(sample, Group::Back);
    const Seen front = Find(sample, Group::Front);
    REQUIRE(back.count == 1);
    REQUIRE(front.count == 1);
    // Four cores and three busy threads at most: the burner gets most of one (wide margin for the sanitizer builds).
    REQUIRE(back.first.cpu > 0.3);
    REQUIRE(back.first.cpu < 1.1);
    REQUIRE(back.first.spin == 0.0);
    REQUIRE(front.first.cpu < 0.1);
    // The thread outside the groups never shows.
    REQUIRE(sample.count == 2);
}

TEST_CASE("Overlay threads: real threads, a spin inside the edges is spin, not work", "[overlay][threads][linux]") {
    TB::SetWanted(true);
    // A render thread that spins the whole time, between SpinBegin and SpinEnd, in episodes of about 1 ms.
    Named spinner{"GPURender", [](const std::atomic<bool>& stop) {
                      while (!stop.load()) {
                          std::uint64_t spin = TB::SpinBegin();
                          const auto until = std::chrono::steady_clock::now() + 1ms;
                          while (std::chrono::steady_clock::now() < until) {
                          }
                          TB::SpinEnd(spin);
                      }
                  }};
    TB::Reset();
    (void)TB::Take();
    std::this_thread::sleep_for(400ms);
    const TB::Sample sample = TB::Take();
    TB::SetWanted(false);
    REQUIRE(sample.valid);
    const Seen render = Find(sample, Group::Render);
    REQUIRE(render.count == 1);
    REQUIRE(render.first.cpu > 0.3);
    REQUIRE(render.first.spin > 0.3);
    REQUIRE(render.first.spin < 1.1); // in wall time, not in stamp ticks
    // Work is CPU less spin: near zero (the edges themselves and the clock reads are the only work).
    REQUIRE(TV::Work(render.first.cpu, render.first.spin) < 0.15);
}

TEST_CASE("Overlay threads: not wanted, the spin is not stamped", "[overlay][threads][linux]") {
    TB::SetWanted(false);
    Named spinner{"GPURender", [](const std::atomic<bool>& stop) {
                      while (!stop.load()) {
                          std::uint64_t spin = TB::SpinBegin();
                          const auto until = std::chrono::steady_clock::now() + 1ms;
                          while (std::chrono::steady_clock::now() < until) {
                          }
                          TB::SpinEnd(spin);
                      }
                  }};
    TB::Reset();
    (void)TB::Take();
    std::this_thread::sleep_for(300ms);
    const TB::Sample sample = TB::Take();
    const Seen render = Find(sample, Group::Render);
    REQUIRE(render.count == 1);
    REQUIRE(render.first.cpu > 0.3);
    REQUIRE(render.first.spin == 0.0);
}

TEST_CASE("Overlay threads: a thread that ends and is born again starts a new baseline", "[overlay][threads][linux]") {
    TB::SetWanted(true);
    TB::Reset();
    std::size_t first_count{};
    std::uint64_t dropped{};
    {
        Named old_life{"GPUBack", Burn};
        dropped = TB::Take().dropped; // baselines, with the first life alive
        std::this_thread::sleep_for(150ms);
        first_count = Find(TB::Take(), Group::Back).count;
    } // the first life ends: its guard frees the slot
    REQUIRE(first_count == 1);
    Named new_life{"GPUBack", [](const std::atomic<bool>& stop) {
                       while (!stop.load()) {
                           std::this_thread::sleep_for(5ms);
                       }
                   }};
    std::this_thread::sleep_for(150ms);
    // The new life's first reading is a baseline: nothing of the old life's CPU time, and no dead entry.
    const TB::Sample rebirth = TB::Take();
    REQUIRE(rebirth.valid);
    REQUIRE(Find(rebirth, Group::Back).count == 0);
    std::this_thread::sleep_for(150ms);
    const TB::Sample next = TB::Take();
    TB::SetWanted(false);
    const Seen back = Find(next, Group::Back);
    REQUIRE(back.count == 1);
    // The sleeper's own time, not the burner's.
    REQUIRE(back.first.cpu < 0.1);
    // The first life's slot left with it: never read again, never counted as lost.
    REQUIRE(next.dropped == dropped);
}

TEST_CASE("Overlay threads: two readers keep their own windows", "[overlay][threads][linux]") {
    // docs/back-thread-split-plan.md 3.38: the statistics report reads with a Reader of its own; the overlay's Take and
    // Reset (every refresh, every time it is shown again) do not move the report's window, nor the other way round.
    TB::SetWanted(false);
    TB::SetReportWanted(true);
    Named spinner{"GPUBack", [](const std::atomic<bool>& stop) {
                      while (!stop.load()) {
                          std::uint64_t spin = TB::SpinBegin();
                          const auto until = std::chrono::steady_clock::now() + 1ms;
                          while (std::chrono::steady_clock::now() < until) {
                          }
                          TB::SpinEnd(spin);
                      }
                  }};
    TB::Reader report;
    REQUIRE_FALSE(TB::Take(report).valid); // the report's baselines
    TB::Reset();
    (void)TB::Take(); // the overlay's baselines
    std::this_thread::sleep_for(200ms);
    const TB::Sample overlay = TB::Take();
    TB::Reset(); // the overlay hidden and shown again
    REQUIRE_FALSE(TB::Take().valid);
    std::this_thread::sleep_for(200ms);
    const TB::Sample report_sample = TB::Take(report);
    TB::SetReportWanted(false);
    REQUIRE(overlay.valid);
    REQUIRE(overlay.seconds == Approx(0.2).margin(0.15));
    REQUIRE(report_sample.valid);
    // The report's window spans both sleeps, whatever the overlay did in between.
    REQUIRE(report_sample.seconds == Approx(0.4).margin(0.2));
    REQUIRE(report_sample.seconds > overlay.seconds + 0.1);
    const Seen back = Find(report_sample, Group::Back);
    REQUIRE(back.count == 1);
    REQUIRE(back.first.cpu > 0.3);
    // Only the report asked: the spin was stamped all the same.
    REQUIRE(back.first.spin > 0.3);
}

TEST_CASE("Overlay threads: a thread renamed into another group starts a new baseline for every reader",
          "[overlay][threads][linux]") {
    // Its CPU time keeps growing across the rename: without the new generation the first reading under the new group
    // would carry the time it spent in the old one.
    std::atomic<bool> rename{false};
    std::atomic<bool> renamed{false};
    Named thread{"GPU", [&rename, &renamed](const std::atomic<bool>& stop) {
                     while (!rename.load(std::memory_order_relaxed)) {
                     }
                     TB::RegisterThread("GPUBack");
                     renamed.store(true);
                     Burn(stop);
                 }};
    TB::Reader reader;
    REQUIRE_FALSE(TB::Take(reader).valid); // baselines, the thread a front
    std::this_thread::sleep_for(150ms);
    rename.store(true);
    while (!renamed.load()) {
        std::this_thread::yield();
    }
    const TB::Sample first = TB::Take(reader);
    REQUIRE(first.valid);
    REQUIRE(Find(first, Group::Back).count == 0); // its first reading as a back is a baseline
    REQUIRE(Find(first, Group::Front).count == 0);
    std::this_thread::sleep_for(150ms);
    const TB::Sample next = TB::Take(reader);
    REQUIRE(Find(next, Group::Back).count == 1);
}

TEST_CASE("Overlay threads: a thread renamed out of the groups leaves", "[overlay][threads][linux]") {
    TB::SetWanted(true);
    std::atomic<bool> renamed{false};
    Named thread{"GPUFencingThread", [&renamed](const std::atomic<bool>& stop) {
                     TB::RegisterThread("SomethingElse");
                     renamed.store(true);
                     Burn(stop);
                 }};
    while (!renamed.load()) {
        std::this_thread::yield();
    }
    // Registered and gone: its spin edges no longer count, and it never shows.
    TB::Reset();
    (void)TB::Take();
    std::this_thread::sleep_for(150ms);
    const TB::Sample sample = TB::Take();
    TB::SetWanted(false);
    REQUIRE(Find(sample, Group::Fence).count == 0);
}
#endif

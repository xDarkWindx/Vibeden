// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 26 (PD-1b): video_core/draw_side_worker.h, the helper thread of the back thread that runs the
// texture side of a draw under draw_sides=parallel, its job slot and its back-only gate. Run by tools/frame-stats-harness
// (-O2, ThreadSanitizer, ASan+UBSan) and its draw-side-worker-mutants.py.
//
// Every case declares the Worker last, so that its destructor (Stop, which finishes a job still running) runs while what
// the job touches is still alive: a case that fails a REQUIRE ends cleanly.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/draw_side_worker.h"

namespace {
namespace W = VideoCommon::DrawSideWorker;
using namespace std::chrono_literals;

// An entry only the back may use, gated as the emulator gates one (DRAW_SIDE_BACK_ONLY): on the helper it is posted to the
// back.
struct BackOnly {
    std::thread::id back;
    std::vector<int> served; // written only on the back thread
    bool back_done{};        // the back's own work finished (written and read on the back)
    bool wrong_thread{};
    bool before_back_work{};

    int Call(int value) {
        DRAW_SIDE_BACK_ONLY(Scheduler, Call(value));
        if (std::this_thread::get_id() != back) {
            wrong_thread = true;
            return -1;
        }
        if (!back_done) {
            before_back_work = true;
        }
        served.push_back(value);
        return value * 2;
    }
};

} // namespace

TEST_CASE("draw side worker: the gate is false on the back and in a served request, true on the helper", "[draw-side-worker]") {
    CHECK_FALSE(W::OnHelper());
    bool on_helper_in_job = false;
    bool on_helper_in_request = true;
    std::thread::id job_thread;
    std::thread::id request_thread;
    W::JobReport report;
    W::Worker worker{0ns};
    auto job = [&] {
        on_helper_in_job = W::OnHelper();
        job_thread = std::this_thread::get_id();
        if (on_helper_in_job) {
            W::RunOnBack(W::RequestKind::Memory, [&] {
                on_helper_in_request = W::OnHelper();
                request_thread = std::this_thread::get_id();
            });
        }
    };
    CHECK_FALSE(worker.Started());
    worker.StartCallable(job);
    CHECK(worker.Started());
    worker.Join(report);
    CHECK(on_helper_in_job);
    CHECK_FALSE(on_helper_in_request);
    CHECK(job_thread != std::this_thread::get_id());
    CHECK(request_thread == std::this_thread::get_id());
    CHECK_FALSE(W::OnHelper());
    CHECK(report.requests[static_cast<std::size_t>(W::RequestKind::Memory)] == 1);
    CHECK(report.TotalRequests() == 1);
}

TEST_CASE("draw side worker: requests run on the back after its own work, in order, and return their value", "[draw-side-worker]") {
    BackOnly entry;
    entry.back = std::this_thread::get_id();
    std::vector<int> returned;
    std::vector<std::size_t> served_when_returned;
    W::JobReport report;
    W::Worker worker{50us};
    auto job = [&] {
        for (int value = 0; value < 64; ++value) {
            returned.push_back(entry.Call(value));
            served_when_returned.push_back(entry.served.size()); // the request ran before Call returned
        }
    };
    worker.StartCallable(job);
    std::this_thread::sleep_for(5ms); // the back's own work: the buffer side
    entry.back_done = true;
    worker.Join(report);
    REQUIRE(returned.size() == 64);
    CHECK_FALSE(entry.wrong_thread);
    CHECK_FALSE(entry.before_back_work);
    REQUIRE(entry.served.size() == 64);
    for (int value = 0; value < 64; ++value) {
        INFO(value);
        CHECK(entry.served[value] == value);
        CHECK(returned[value] == value * 2);
        CHECK(served_when_returned[value] == static_cast<std::size_t>(value) + 1);
    }
    CHECK(report.requests[static_cast<std::size_t>(W::RequestKind::Scheduler)] == 64);
    CHECK(report.TotalRequests() == 64);
}

TEST_CASE("draw side worker: a request returning a reference gives the back's object", "[draw-side-worker]") {
    int back_object = 7;
    int* seen = nullptr;
    W::JobReport report;
    W::Worker worker{0ns};
    auto job = [&] {
        int& ref = W::RunOnBack(W::RequestKind::Staging, [&]() -> int& { return back_object; });
        seen = &ref;
    };
    worker.StartCallable(job);
    worker.Join(report);
    CHECK(seen == &back_object);
    CHECK(report.requests[static_cast<std::size_t>(W::RequestKind::Staging)] == 1);
}

TEST_CASE("draw side worker: an exception of the job is rethrown by the join, after the back's work", "[draw-side-worker]") {
    bool before_throw = false;
    W::JobReport report;
    W::Worker worker{0ns};
    auto job = [&] {
        before_throw = true;
        throw std::runtime_error("texture side failed");
    };
    worker.StartCallable(job);
    std::this_thread::sleep_for(1ms);
    bool thrown = false;
    try {
        worker.Join(report);
    } catch (const std::runtime_error& error) {
        thrown = std::string{error.what()} == "texture side failed";
    }
    CHECK(thrown);
    CHECK(before_throw);
    // The worker takes the next job as usual and the exception does not come back.
    bool second = false;
    auto next = [&] { second = true; };
    worker.StartCallable(next);
    CHECK_NOTHROW(worker.Join(report));
    CHECK(second);
}

TEST_CASE("draw side worker: an exception of a served request reaches the helper", "[draw-side-worker]") {
    bool caught = false;
    bool after = false;
    W::JobReport report;
    W::Worker worker{0ns};
    auto job = [&] {
        try {
            W::RunOnBack(W::RequestKind::Blit, [] { throw std::logic_error("back-only entry failed"); });
        } catch (const std::logic_error&) {
            caught = true;
        }
        after = W::RunOnBack(W::RequestKind::Blit, [] { return 3; }) == 3;
    };
    worker.StartCallable(job);
    CHECK_NOTHROW(worker.Join(report));
    CHECK(caught);
    CHECK(after);
    CHECK(report.requests[static_cast<std::size_t>(W::RequestKind::Blit)] == 2);
}

TEST_CASE("draw side worker: stop while the helper sleeps; a job published to a sleeping helper wakes it", "[draw-side-worker]") {
    int runs = 0;
    W::JobReport report;
    W::Worker worker{0ns}; // no spin: the helper sleeps right after each job
    auto job = [&] { ++runs; };
    worker.StartCallable(job);
    worker.Join(report);
    std::this_thread::sleep_for(20ms);
    worker.StartCallable(job);
    worker.Join(report);
    CHECK(report.helper_slept);
    CHECK(runs == 2);
    std::this_thread::sleep_for(20ms);
    const auto start = std::chrono::steady_clock::now();
    worker.Stop();
    CHECK_FALSE(worker.Started());
    CHECK(std::chrono::steady_clock::now() - start < 2s);
    worker.Stop(); // idempotent
}

TEST_CASE("draw side worker: stop while the helper spins; a job published to a spinning helper finds it awake", "[draw-side-worker]") {
    int runs = 0;
    W::JobReport report;
    W::Worker worker{30s}; // the helper spins for the whole case
    auto job = [&] { ++runs; };
    worker.StartCallable(job);
    worker.Join(report);
    std::this_thread::sleep_for(2ms);
    worker.StartCallable(job);
    worker.Join(report);
    CHECK_FALSE(report.helper_slept);
    CHECK(runs == 2);
    const auto start = std::chrono::steady_clock::now();
    worker.Stop();
    CHECK_FALSE(worker.Started());
    CHECK(std::chrono::steady_clock::now() - start < 2s);
}

TEST_CASE("draw side worker: a worker never started stops at once", "[draw-side-worker]") {
    W::Worker worker{0ns};
    CHECK_FALSE(worker.Started());
    worker.Stop();
    CHECK_FALSE(worker.Started());
}

TEST_CASE("draw side worker: many jobs, some with requests, alternate with the back's work", "[draw-side-worker]") {
    BackOnly entry;
    entry.back = std::this_thread::get_id();
    std::uint64_t helper_sum = 0;
    std::uint64_t back_sum = 0;
    W::JobReport report;
    W::Worker worker{20us};
    int round = 0;
    auto job = [&] {
        helper_sum += static_cast<std::uint64_t>(round);
        if (round % 7 == 0) {
            (void)entry.Call(round);
        }
    };
    std::uint64_t expected_helper = 0;
    std::size_t expected_requests = 0;
    for (round = 0; round < 2000; ++round) {
        entry.back_done = false;
        worker.StartCallable(job);
        back_sum += static_cast<std::uint64_t>(round) * 3; // the back's own work, on its own data
        entry.back_done = true;
        worker.Join(report);
        expected_helper += static_cast<std::uint64_t>(round);
        expected_requests += round % 7 == 0 ? 1 : 0;
        REQUIRE(helper_sum == expected_helper);
        REQUIRE(report.TotalRequests() == (round % 7 == 0 ? 1U : 0U));
        if (round % 500 == 499) {
            std::this_thread::sleep_for(1ms); // lets the helper fall asleep now and then
        }
    }
    CHECK(entry.served.size() == expected_requests);
    CHECK_FALSE(entry.wrong_thread);
    CHECK_FALSE(entry.before_back_work);
    CHECK(back_sum == 3ULL * 1999 * 2000 / 2);
}

TEST_CASE("draw side worker: the statistics clock times the join and the served requests", "[draw-side-worker]") {
    static std::atomic<std::uint64_t> ticks{0};
    const W::Clock clock = [] { return ticks.fetch_add(1, std::memory_order_relaxed) + 1; };
    W::JobReport report;
    W::Worker worker{0ns, clock};
    auto job = [&] { W::RunOnBack(W::RequestKind::ComputePass, [] {}); };
    worker.StartCallable(job);
    worker.Join(report);
    CHECK(report.serve > 0);
    CHECK(report.join_wait > 0);
    CHECK(report.requests[static_cast<std::size_t>(W::RequestKind::ComputePass)] == 1);
    CHECK(std::string{W::RequestKindName(W::RequestKind::ComputePass)} == "compute pass");
    CHECK(std::string{W::RequestKindName(W::RequestKind::Memory)} == "memory");
    CHECK(std::string{W::RequestKindName(W::RequestKind::Allocator)} == "allocator");
}

TEST_CASE("draw side worker: the line of the report adds the jobs, by kind and by reason, and Take empties it", "[draw-side-worker]") {
    W::ParallelStats stats;
    W::JobReport first;
    first.requests[static_cast<std::size_t>(W::RequestKind::Scheduler)] = 3;
    first.requests[static_cast<std::size_t>(W::RequestKind::Allocator)] = 1;
    first.join_wait = 400;
    first.serve = 200;
    first.helper_spin = 100;
    first.helper_slept = true;
    W::JobReport second;
    second.join_wait = 400;
    stats.NoteJob(first);
    stats.NoteJob(second);
    stats.NoteSerial(W::SerialReason::SidesProbes);
    stats.NoteSerial(W::SerialReason::TextureSpansProbe);
    stats.NoteSerial(W::SerialReason::TextureSpansProbe);
    // 2 s, 100 ticks per microsecond.
    const std::string line = W::FormatLine(stats, 100.0, 2.0);
    CHECK(line ==
          "Draw sides parallel (PD-1b, draw-path-plan 26): draws parallel 1/s, with requests to the back 50.0%; requests "
          "by kind: scheduler 2/s, staging 0/s, blit 0/s, compute pass 0/s, memory 0/s, allocator 0/s; serial draws by "
          "reason: sides probes 0/s, texture spans probe 1/s; us per parallel draw: back wait at join 4.00, back serving "
          "1.00, helper spin 0.50; helper woken from sleep 0/s");
    // docs/back-thread-split-plan.md 3.38: without the worker's clock (the basic level) the times are not measured.
    CHECK(W::FormatLine(stats, 100.0, 2.0, false).find("us per parallel draw: back wait at join n/a, back serving n/a, "
                                                         "helper spin n/a; helper woken") != std::string::npos);
    const W::ParallelStats taken = stats.Take();
    CHECK(taken.draws == 2);
    CHECK(taken.draws_with_requests == 1);
    CHECK(taken.requests[static_cast<std::size_t>(W::RequestKind::Allocator)] == 1);
    CHECK(taken.serial[1] == 2);
    CHECK(taken.helper_woken == 1);
    CHECK(stats.draws == 0);
    CHECK(stats.requests[0] == 0);
    CHECK(stats.serial[1] == 0);
}

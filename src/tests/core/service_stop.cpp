// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.14: the stop of service threads and of the VSyncThread runs once, and a service server
// that arrives after phase 1 closed the admission is refused and counted (core/service_stop.h). 10.16: the audio render
// manager's stop runs once, refuses later registrations, and leaves no System::Stop waiting for its joined thread.

#include <atomic>
#include <chrono>
#include <future>
#include <thread>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "core/service_stop.h"

namespace {

using namespace std::chrono_literals;

// The shape of ServerManager and Conductor: an explicit Stop in phase 1, then the destructor's Stop.
struct StoppedTwice {
    explicit StoppedTwice(int& runs_) : runs{runs_} {}
    ~StoppedTwice() {
        Stop();
    }
    bool Stop() {
        return once.Run([this] { ++runs; });
    }
    int& runs;
    Core::StopOnce once;
};

} // namespace

TEST_CASE("StopOnce runs the stop on the first call only", "[service-stop]") {
    Core::StopOnce once;
    int runs = 0;
    CHECK_FALSE(once.Done());
    CHECK(once.Run([&] { ++runs; }));
    CHECK(once.Done());
    CHECK_FALSE(once.Run([&] { ++runs; }));
    CHECK_FALSE(once.Run([&] { ++runs; }));
    CHECK(runs == 1);
}

TEST_CASE("StopOnce: the destructor's stop after an explicit stop does nothing", "[service-stop]") {
    int runs = 0;
    {
        StoppedTwice object{runs};
        CHECK(object.Stop());
        CHECK_FALSE(object.Stop());
        CHECK(runs == 1);
    }
    CHECK(runs == 1);
    {
        // Never stopped explicitly (a server refused before its loop, a Container that never saw the stop request):
        // the destructor still stops it.
        StoppedTwice object{runs};
    }
    CHECK(runs == 2);
}

TEST_CASE("StopOnce: a second caller returns only after the first stop finished", "[service-stop]") {
    Core::StopOnce once;
    std::atomic<int> runs{0};
    std::atomic<bool> finished{false};
    std::promise<void> entered;
    std::promise<void> release;
    auto release_future = release.get_future();

    std::thread first([&] {
        once.Run([&] {
            ++runs;
            entered.set_value();
            release_future.wait();
            finished = true;
        });
    });
    entered.get_future().wait();

    std::atomic<bool> second_saw_finished{false};
    auto second = std::async(std::launch::async, [&] {
        const bool ran = once.Run([&] { ++runs; });
        second_saw_finished = finished.load();
        return ran;
    });
    // While the first stop is still joining, the second call must not have returned. A bounded wait, not a poll: the
    // correct version always times out here.
    CHECK(second.wait_for(50ms) == std::future_status::timeout);
    release.set_value();
    CHECK_FALSE(second.get());
    first.join();
    CHECK(second_saw_finished);
    CHECK(runs == 1);
}

TEST_CASE("ServiceAdmission refuses and counts servers after it closes", "[service-stop]") {
    Core::ServiceAdmission admission;
    CHECK_FALSE(admission.Closed());
    CHECK(admission.Admit());
    CHECK(admission.Admit());
    CHECK(admission.Rejected() == 0);

    admission.Close();
    CHECK(admission.Closed());
    CHECK_FALSE(admission.Admit());
    CHECK_FALSE(admission.Admit());
    CHECK(admission.Rejected() == 2);

    // The next session's kernel opens it again from zero.
    admission.Open();
    CHECK_FALSE(admission.Closed());
    CHECK(admission.Admit());
    CHECK(admission.Rejected() == 0);
}

namespace {

// Starts `wait` on its own thread and reports whether it returned within `limit`. A wait that did not return is
// released with `release` before the result is read, so a broken latch fails the case by assertion, never by a hang.
template <typename Wait, typename Release>
bool ReturnsWithin(std::chrono::milliseconds limit, Wait&& wait, Release&& release) {
    auto waiter = std::async(std::launch::async, std::forward<Wait>(wait));
    const bool returned = waiter.wait_for(limit) == std::future_status::ready;
    if (!returned) {
        release();
    }
    waiter.get();
    return returned;
}

} // namespace

TEST_CASE("TerminateLatch: Set wakes one Wait and is consumed by it", "[service-stop]") {
    Core::TerminateLatch latch;
    latch.Set();
    CHECK(ReturnsWithin(2s, [&] { latch.Wait(); }, [&] { latch.Set(); }));
    // Consumed: the next Wait parks until the next Set (the AudioRenderSystemManager cycle), as Common::Event does.
    CHECK_FALSE(ReturnsWithin(50ms, [&] { latch.Wait(); }, [&] { latch.Set(); }));
    latch.Set();
    latch.Reset();
    CHECK_FALSE(ReturnsWithin(50ms, [&] { latch.Wait(); }, [&] { latch.Set(); }));
    CHECK_FALSE(latch.Terminated());
}

TEST_CASE("TerminateLatch: Terminate wakes a parked Wait and every later one, and Reset does not undo it",
          "[service-stop]") {
    Core::TerminateLatch latch;
    std::promise<void> parked;
    auto parked_future = parked.get_future();
    auto waiter = std::async(std::launch::async, [&] {
        parked.set_value();
        latch.Wait();
    });
    parked_future.wait();
    // The waiter is parked (or about to be): no Set will come, as from a manager thread already joined.
    CHECK(waiter.wait_for(50ms) == std::future_status::timeout);
    latch.Terminate();
    const bool woken = waiter.wait_for(2s) == std::future_status::ready;
    if (!woken) {
        latch.Set();
    }
    waiter.get();
    CHECK(woken);
    CHECK(latch.Terminated());

    // A Stop after a Start (a second wait), and the destructor's Stop after phase 4: both return at once.
    CHECK(ReturnsWithin(2s, [&] { latch.Wait(); }, [&] { latch.Set(); }));
    latch.Reset();
    CHECK(ReturnsWithin(2s, [&] { latch.Wait(); }, [&] { latch.Set(); }));
    CHECK(latch.Terminated());
}

TEST_CASE("StopRegistry: stops once, terminates the registered waiters after the threads, refuses later registrations",
          "[service-stop]") {
    // A model of AudioCore::Renderer::SystemManager (which needs Core::System and does not build here): the admission
    // and the order are the real ones, the thread is a stand-in that is joined by stop_threads.
    Core::ServiceAdmission admission;
    Core::TerminateLatch registered_waiter;
    int thread_stops = 0;
    int terminations = 0;
    bool threads_stopped_before_terminate = false;
    const auto stop = [&] {
        return Core::StopRegistry(
            admission, [&] { ++thread_stops; },
            [&] {
                threads_stopped_before_terminate = thread_stops == 1;
                ++terminations;
                registered_waiter.Terminate();
            });
    };

    CHECK(admission.Admit());
    CHECK(stop());
    CHECK(thread_stops == 1);
    CHECK(terminations == 1);
    CHECK(threads_stopped_before_terminate);
    CHECK(registered_waiter.Terminated());

    // The destructor's Stop (and any later one) does nothing.
    CHECK_FALSE(stop());
    CHECK(thread_stops == 1);
    CHECK(terminations == 1);

    // An Add after the stop is refused and counted.
    CHECK_FALSE(admission.Admit());
    CHECK_FALSE(admission.Admit());
    CHECK(admission.Rejected() == 2);

    // The session destroyed after phase 4 stops its system: the wait returns at once.
    CHECK(ReturnsWithin(2s, [&] { registered_waiter.Wait(); }, [&] { registered_waiter.Set(); }));
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.14: the stop of service threads and of the VSyncThread runs once, and a service server
// that arrives after phase 1 closed the admission is refused and counted (core/service_stop.h).

#include <atomic>
#include <chrono>
#include <future>
#include <thread>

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

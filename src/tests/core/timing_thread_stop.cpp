// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.213: CoreTiming::Reset stops HostTiming before waking it (core/timing_thread_stop.h).

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stop_token>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "core/timing_thread_stop.h"

namespace {

using namespace std::chrono_literals;

// An auto-reset event like Common::Event that also counts how often the loop parked on it. With `hold_after_set`, Set
// returns only once the loop woke and either parked again or left: the worst interleaving for a Set that comes before
// the stop request, made certain instead of rare.
class ParkingEvent {
public:
    explicit ParkingEvent(bool hold_after_set_) : hold_after_set{hold_after_set_} {}

    // Waits at most `bound`, so a lost wake fails the test by assertion instead of hanging it.
    bool Wait(std::chrono::milliseconds bound) {
        std::unique_lock lock{mutex};
        ++parks;
        cv.notify_all();
        if (!cv.wait_for(lock, bound, [this] { return is_set; })) {
            return false;
        }
        is_set = false;
        return true;
    }

    void Set() {
        std::unique_lock lock{mutex};
        const int parks_before = parks;
        is_set = true;
        cv.notify_all();
        if (hold_after_set) {
            cv.wait_for(lock, 2s, [&] { return left || (!is_set && parks > parks_before); });
        }
    }

    void Leave() {
        std::scoped_lock lock{mutex};
        left = true;
        cv.notify_all();
    }

    bool WaitParked(int count) {
        std::unique_lock lock{mutex};
        return cv.wait_for(lock, 2s, [&] { return parks >= count; });
    }

    bool IsSet() {
        std::scoped_lock lock{mutex};
        return is_set;
    }

private:
    const bool hold_after_set;
    std::mutex mutex;
    std::condition_variable cv;
    bool is_set{};
    bool left{};
    int parks{};
};

// The shape of HostTiming's paused loop: check the token, park on the pause event.
struct PausedLoop {
    ParkingEvent pause;
    ParkingEvent wake{false};
    std::atomic<bool> lost_wake{};
    std::jthread thread;

    explicit PausedLoop(bool hold_after_set) : pause{hold_after_set} {
        thread = std::jthread([this](std::stop_token token) {
            while (!token.stop_requested()) {
                if (!pause.Wait(1500ms)) {
                    lost_wake = true;
                    break;
                }
            }
            pause.Leave();
        });
    }
};

} // namespace

TEST_CASE("timing thread stop: a loop parked on the pause event leaves even when the wake is seen first",
          "[timing-thread-stop]") {
    PausedLoop loop{true};
    REQUIRE(loop.pause.WaitParked(1));
    Core::Timing::StopAndJoin(loop.thread, loop.pause, loop.wake);
    CHECK_FALSE(loop.lost_wake.load());
    CHECK_FALSE(loop.thread.joinable());
}

TEST_CASE("timing thread stop: a loop that has not parked yet leaves on its first check", "[timing-thread-stop]") {
    // Stopped right after the start, before or while the loop reaches its first Wait.
    PausedLoop loop{false};
    Core::Timing::StopAndJoin(loop.thread, loop.pause, loop.wake);
    CHECK_FALSE(loop.lost_wake.load());
    CHECK_FALSE(loop.thread.joinable());
}

TEST_CASE("timing thread stop: the events are woken after the stop", "[timing-thread-stop]") {
    PausedLoop loop{false};
    REQUIRE(loop.pause.WaitParked(1));
    Core::Timing::StopAndJoin(loop.thread, loop.pause, loop.wake);
    // The loop consumed the pause wake; the other event stays set for whoever parks on it next.
    CHECK(loop.wake.IsSet());
    CHECK_FALSE(loop.lost_wake.load());
}

TEST_CASE("timing thread stop: a thread that is not running is left alone", "[timing-thread-stop]") {
    std::jthread idle;
    ParkingEvent pause{false};
    Core::Timing::StopAndJoin(idle, pause);
    CHECK_FALSE(idle.joinable());
    CHECK_FALSE(pause.IsSet());
}

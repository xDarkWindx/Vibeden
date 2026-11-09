// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <catch2/catch_test_macros.hpp>
#include "video_core/fence_shutdown.h"

TEST_CASE("Fence shutdown cannot notify between a false predicate and wait", "[fence-shutdown][fence-deferred]") {
    std::mutex guard, gate_mutex;
    std::condition_variable cv, gate;
    std::atomic<bool> entered{}, returning{};
    bool stopped_inside_predicate = false;
    bool first = true;
    std::jthread worker([&](std::stop_token token) {
        std::unique_lock lock{guard};
        cv.wait(lock, [&] {
            // Hold the real condition-variable predicate after its false decision, before wait
            // unlocks guard. The broken destructor can stop+notify here; the fixed one must wait.
            const bool ready = token.stop_requested();
            if (first) {
                first = false;
                std::stop_callback callback(token, [&] { gate.notify_all(); });
                entered.store(true, std::memory_order_release);
                entered.notify_all();
                std::unique_lock gate_lock{gate_mutex};
                gate.wait_for(gate_lock, std::chrono::milliseconds(100), [&] {
                    return token.stop_requested();
                });
                stopped_inside_predicate = token.stop_requested();
                returning.store(true, std::memory_order_release);
                returning.notify_all();
            }
            return ready;
        });
    });
    entered.wait(false, std::memory_order_acquire);
    std::jthread stopper([&] { VideoCommon::StopFenceThread(worker, guard, cv); });
    returning.wait(false, std::memory_order_acquire);
    // Rescue the deliberately broken case too: lock acquisition proves wait has atomically
    // released guard. A missing-lock mutation therefore fails an assertion, never hangs/crashes.
    {
        std::scoped_lock lock{guard};
        cv.notify_all();
    }
    stopper.join();
    CHECK_FALSE(stopped_inside_predicate);
}

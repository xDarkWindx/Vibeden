// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.210: video_core/sync_requests.h, the queue of GPU::Impl's sync operations and its end at
// shutdown (the hang on close with read traps). Run by tools/frame-stats-harness and its sync-requests-mutants.py. A
// wait that does not end fails by assertion after a bound: its thread and the state it reaches (all in one heap object)
// are left behind on purpose, never joined or destroyed under it.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <thread>
#include <utility>
#include <catch2/catch_test_macros.hpp>
#include "common/bounded_threadsafe_queue.h"
#include "video_core/front_wake.h"
#include "video_core/render_thread.h"
#include "video_core/sync_requests.h"

namespace {
using VideoCommon::SyncRequests;
using namespace std::chrono_literals;

constexpr auto kBound = 5s; ///< a wait that must end, ends well within this
constexpr auto kNever = 1h; ///< no slow note in a case that does not look at it

/// GPU::Impl's wiring (one serve at a time through the ExclusiveServer), and every state a case's threads touch.
struct Gpu {
    SyncRequests queue;
    VideoCommon::RenderThread::ExclusiveServer server;
    std::atomic<std::uint64_t> dropped{};
    std::atomic<int> runs{};
    std::atomic<int> notes{};
    std::atomic<bool> first_done{};
    std::atomic<bool> second_ran{};
    std::atomic<bool> second_returned{};
    std::atomic<bool> first_seen_done{};
    std::promise<void> entered;
    std::promise<void> release;
    std::shared_future<void> released{release.get_future().share()};

    void Serve() {
        server.ServeUntilEmpty([this] { dropped += queue.ServeQueued(); }, [this] { return queue.Pending(); });
    }
    void Wait(std::uint64_t fence, std::chrono::steady_clock::duration slow_after = kNever) {
        queue.Wait(
            fence, [this] { Serve(); },
            [this](std::uint64_t, std::uint64_t, std::chrono::steady_clock::duration) { ++notes; }, slow_after);
    }
};

/// A thread that must return within the bound. On a miss the thread is detached and the Gpu leaked, so the case
/// fails by assertion instead of hanging or destroying a queue the thread still waits on.
class Bounded {
public:
    template <class Body>
    explicit Bounded(Body&& body) : task{std::forward<Body>(body)}, done{task.get_future()}, thread{std::move(task)} {}
    ~Bounded() {
        if (thread.joinable()) {
            thread.detach();
        }
    }
    [[nodiscard]] bool Returned(std::unique_ptr<Gpu>& owner) {
        if (done.wait_for(kBound) != std::future_status::ready) {
            thread.detach();
            (void)owner.release();
            return false;
        }
        thread.join();
        return true;
    }

private:
    std::packaged_task<void()> task;
    std::future<void> done;
    std::thread thread;
};

/// One serve on its own thread, bounded as a wait (a serve that never ends fails by assertion).
bool ServeReturns(std::unique_ptr<Gpu>& gpu) {
    Gpu* const g = gpu.get();
    Bounded serve{[g] { g->Serve(); }};
    return serve.Returned(gpu);
}
} // namespace

TEST_CASE("sync requests: served in order, each wait ends with its own request run", "[sync-requests]") {
    auto gpu = std::make_unique<Gpu>();
    Gpu* const g = gpu.get();
    const std::uint64_t first = g->queue.Push([g] { g->first_done = g->runs == 0; ++g->runs; });
    const std::uint64_t second = g->queue.Push([g] { g->second_ran = g->runs == 1; ++g->runs; });
    CHECK(second == first + 1);
    CHECK(g->queue.MaybePending());
    CHECK(g->queue.LastFence() == second);
    CHECK(g->queue.CurrentFence() == 0);
    REQUIRE(ServeReturns(gpu));
    CHECK(g->first_done);
    CHECK(g->second_ran);
    CHECK(g->queue.CurrentFence() == second);
    CHECK_FALSE(g->queue.MaybePending());
    CHECK(g->dropped == 0);
    CHECK(g->queue.Abandoned() == 0);
    Bounded waiter{[g, second] { g->Wait(second); }};
    REQUIRE(waiter.Returned(gpu));
}

TEST_CASE("sync requests: a waiter whose request is served later by another thread returns after it ran",
          "[sync-requests]") {
    auto gpu = std::make_unique<Gpu>();
    Gpu* const g = gpu.get();
    const std::uint64_t fence = g->queue.Push([g] { ++g->runs; });
    Bounded server{[g] {
        std::this_thread::sleep_for(20ms);
        g->Serve();
    }};
    Bounded waiter{[g, fence] { g->Wait(fence); }};
    REQUIRE(waiter.Returned(gpu));
    REQUIRE(server.Returned(gpu));
    CHECK(g->runs == 1);
    CHECK_FALSE(g->queue.Stopped());
}

TEST_CASE("sync requests: a request queued and never served is dropped at Stop, and its waiter returns",
          "[sync-requests]") {
    // The hang on close (32.206): a guest read queued its operation after the GPU thread's last serve and waited
    // forever. Stop comes while it waits.
    auto gpu = std::make_unique<Gpu>();
    Gpu* const g = gpu.get();
    const std::uint64_t fence = g->queue.Push([g] { ++g->runs; });
    Bounded waiter{[g, fence] { g->Wait(fence); }};
    std::this_thread::sleep_for(20ms);
    g->queue.Stop();
    REQUIRE(waiter.Returned(gpu));
    CHECK(g->runs == 0);
    CHECK(g->queue.Stopped());
    CHECK(g->queue.Abandoned() == 1);
    CHECK(g->dropped == 1);
    CHECK(g->queue.CurrentFence() == fence);
    CHECK_FALSE(g->queue.MaybePending());
}

TEST_CASE("sync requests: Stop then a serve drops what is queued; a request queued later is dropped by its waiter",
          "[sync-requests]") {
    auto gpu = std::make_unique<Gpu>();
    Gpu* const g = gpu.get();
    (void)g->queue.Push([g] { ++g->runs; });
    (void)g->queue.Push([g] { ++g->runs; });
    g->queue.Stop();
    REQUIRE(ServeReturns(gpu)); // NotifyShutdown's serve
    CHECK(g->dropped == 2);
    CHECK(g->queue.CurrentFence() == 2);
    const std::uint64_t late = g->queue.Push([g] { ++g->runs; });
    CHECK(g->queue.MaybePending());
    Bounded waiter{[g, late] { g->Wait(late); }};
    REQUIRE(waiter.Returned(gpu));
    CHECK(g->runs == 0);
    CHECK(g->queue.Abandoned() == 3);
    CHECK(g->queue.CurrentFence() == late);
}

TEST_CASE("sync requests: after Stop a waiter does not return before the request another server is running",
          "[sync-requests]") {
    // A server is inside request 1 when Stop comes. The waiter of request 2 finds the server busy: it must wait for
    // that server to finish request 1 and drop request 2; the waiter of request 1 returns only after it ran.
    auto gpu = std::make_unique<Gpu>();
    Gpu* const g = gpu.get();
    const std::uint64_t first = g->queue.Push([g] {
        g->entered.set_value();
        g->released.wait();
        g->first_done = true;
    });
    const std::uint64_t second = g->queue.Push([g] { g->second_ran = true; });
    Bounded server{[g] { g->Serve(); }};
    g->entered.get_future().wait();
    g->queue.Stop();
    Bounded second_waiter{[g, second] {
        g->Wait(second);
        g->first_seen_done = g->first_done.load();
        g->second_returned = true;
    }};
    std::this_thread::sleep_for(30ms);
    CHECK_FALSE(g->second_returned); // request 1 still runs, so request 2 is not completed
    g->release.set_value();
    Bounded first_waiter{[g, first] { g->Wait(first); }};
    REQUIRE(first_waiter.Returned(gpu));
    REQUIRE(second_waiter.Returned(gpu));
    REQUIRE(server.Returned(gpu));
    CHECK(g->first_done);
    CHECK(g->first_seen_done);
    CHECK(g->second_returned);
    CHECK_FALSE(g->second_ran);
    CHECK(g->queue.Abandoned() == 1);
    CHECK(g->queue.CurrentFence() == second);
}

TEST_CASE("sync requests: a wait that passes the slow bound notes it once and goes on waiting", "[sync-requests]") {
    auto gpu = std::make_unique<Gpu>();
    Gpu* const g = gpu.get();
    const std::uint64_t fence = g->queue.Push([g] { ++g->runs; });
    Bounded server{[g] {
        std::this_thread::sleep_for(120ms);
        g->Serve();
    }};
    Bounded waiter{[g, fence] { g->Wait(fence, 10ms); }};
    REQUIRE(waiter.Returned(gpu));
    REQUIRE(server.Returned(gpu));
    CHECK(g->runs == 1);
    CHECK(g->notes == 1);
}

TEST_CASE("sync requests: a wait that ends before the slow bound notes nothing", "[sync-requests]") {
    auto gpu = std::make_unique<Gpu>();
    Gpu* const g = gpu.get();
    const std::uint64_t fence = g->queue.Push([] {});
    REQUIRE(ServeReturns(gpu));
    Bounded waiter{[g, fence] { g->Wait(fence, 10ms); }};
    REQUIRE(waiter.Returned(gpu));
    CHECK(g->notes == 0);
}

TEST_CASE("FN2-F1 fire-and-forget operations keep readback fences in order", "[sync-requests]") {
    SyncRequests queue;
    const auto ignore_slow = [](auto, auto, auto) {};
    auto wait = [&](std::uint64_t fence) {
        queue.Wait(fence, [&] { queue.ServeQueued(); }, ignore_slow, kNever);
    };
    std::uint64_t first_present = 10;
    std::uint64_t readback = 10;
    std::uint64_t last_present = 10;
    REQUIRE(queue.TryPushFireAndForget([&] { first_present = queue.CurrentFence(); }));
    const auto fence = queue.Push([&] { readback = queue.CurrentFence(); });
    REQUIRE(queue.TryPushFireAndForget([&] { last_present = queue.CurrentFence(); }));
    CHECK(fence == 2);
    CHECK(queue.ServeQueued() == 0);
    wait(fence);
    CHECK(first_present == 0);
    CHECK(readback == 1);
    CHECK(last_present == 2);

    queue.Stop();
    CHECK_FALSE(queue.TryPushFireAndForget([] { FAIL("stopped presentation ran"); }));
    REQUIRE(queue.LastFence() == 3);
    const auto dropped = queue.Push([] { FAIL("stopped readback ran"); });
    CHECK(dropped == 4);
    wait(dropped);
    CHECK(queue.CurrentFence() == dropped);
    CHECK(queue.Abandoned() == 2);
}

TEST_CASE("FN2-F1 wakes both an empty command wait and a suspended front", "[sync-requests]") {
    using Queue = Common::SPSCQueue<int, 1>;
    using Pop = Queue::PopWaitResult;
    Queue queue{};
    int value = -1;
    const std::stop_source running;
    queue.WakeConsumer(); // before entering the condition-variable wait
    CHECK(queue.PopOrWakeWait(value, running.get_token()) == Pop::Woken);
    CHECK_FALSE(queue.HasAuxWake());
    CHECK(value == -1);

    REQUIRE(queue.TryEmplace(9));
    queue.WakeConsumer(); // independent of queue capacity
    CHECK(queue.PopOrWakeWait(value, running.get_token()) == Pop::Popped);
    CHECK(value == 9);
    CHECK(queue.HasAuxWake());
    CHECK(queue.PopOrWakeWait(value, running.get_token()) == Pop::Woken);

    using namespace VideoCommon::FrontWake;
    Event event;
    queue.WakeConsumer();
    event.Notify(Origin::Command);
    event.Arm();
    CHECK(queue.ConsumeAuxWake()); // an earlier notification is cleared by Arm, the queue wake remains
    CHECK_FALSE(event.Sleep(0us));
    event.Arm();
    CHECK_FALSE(queue.HasAuxWake());
    queue.WakeConsumer();
    event.Notify(Origin::Command);
    CHECK(event.Sleep(0us));
    CHECK(queue.ConsumeAuxWake());

    std::stop_source stopped;
    REQUIRE(stopped.request_stop());
    CHECK(queue.PopOrWakeWait(value, stopped.get_token()) == Pop::Stopped);
}

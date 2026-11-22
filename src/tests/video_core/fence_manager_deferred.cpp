// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// 7.5.11 B2: FenceManager::SignalFenceCoalescedDeferred, the REAL video_core/fence_manager.h with stand-ins for the
// GPU, the settings and the diagnostics (tools/query-publication-harness/stub). Fake fences complete when the test says so.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <catch2/catch_test_macros.hpp>
#include "video_core/fence_manager.h"

namespace {
struct FakeFence : VideoCommon::FenceBase {
    explicit FakeFence(bool is_stubbed_ = false) : FenceBase(is_stubbed_) {}
    std::mutex m;
    std::condition_variable cv;
    bool signaled = false;
    void Signal() {
        std::scoped_lock lock{m};
        signaled = true;
        cv.notify_all();
    }
};
using FencePtr = std::shared_ptr<FakeFence>;

struct FakeCache {
    std::mutex mutex;
    bool wait = false; ///< Committed flushes: the sync check then pops a fence only once it is signaled
    bool ShouldWaitAsyncFlushes() const { return wait; }
    bool HasUncommittedFlushes() const { return false; }
    void PopAsyncFlushes() {}
    template <class NoteGuestWrite>
    void PopAsyncFlushes(NoteGuestWrite&&) {}
    void NoteGuestWrite(DAddr, u64) {}
    void CommitAsyncFlushes() {}
    void AccumulateFlushes() {}
};

template <bool Async>
struct Traits {
    using FenceType = FencePtr;
    using TextureCacheType = FakeCache;
    using BufferCacheType = FakeCache;
    using QueryCacheType = FakeCache;
    static constexpr bool HAS_ASYNC_CHECK = Async;
};

template <bool Async>
class TestManager : public VideoCommon::FenceManager<Traits<Async>> {
    using Base = VideoCommon::FenceManager<Traits<Async>>;
public:
    explicit TestManager(Tegra::GPU& gpu, FakeCache& t, FakeCache& b, FakeCache& q)
        : Base(rasterizer_stub, gpu, t, b, q) {}
    ~TestManager() override {
        // Complete what is left so the fence thread can finish.
        for (auto& fence : created) fence->Signal();
    }
    std::vector<FencePtr> created;
    std::atomic<int> created_count{};
    /// The fence manager asks for a stubbed fence when no flush is pending (always, with these caches); the fakes
    /// ignore that unless a test sets this, so that a test can hold a fence until it completes it.
    bool honor_stubbed = false;
    FencePtr CreateFence(bool is_stubbed) override {
        auto fence = std::make_shared<FakeFence>(honor_stubbed && is_stubbed);
        std::scoped_lock lock{created_mutex};
        created.push_back(fence);
        created_count.fetch_add(1);
        return fence;
    }
    void QueueFence(FencePtr&) override {}
    bool IsFenceSignaled(FencePtr& fence) const override {
        std::scoped_lock lock{fence->m};
        return fence->signaled;
    }
    void WaitFence(FencePtr& fence) override {
        std::unique_lock lock{fence->m};
        fence->cv.wait(lock, [&] { return fence->signaled; });
    }
    void CompleteAll() {
        std::scoped_lock lock{created_mutex};
        for (auto& fence : created) fence->Signal();
    }
    using Base::SignalFenceCoalescedDeferred;
    using Base::SignalFenceCoalesced;
    using Base::FlushCoalesced;
    using Base::SignalFence;
    using Base::WaitPendingFences;
    bool InFlight() const {
        return this->PendingFenceWork().fences_in_flight;
    }
    VideoCore::RasterizerInterface rasterizer_stub;
    std::mutex created_mutex;
};

struct Rig {
    Tegra::GPU gpu;
    FakeCache texture, buffer, query;
};

struct FenceMode {
    explicit FenceMode(Settings::FenceMode mode) { Settings::fence_mode = mode; }
    ~FenceMode() { Settings::fence_mode = Settings::FenceMode::RelaxedDefault; }
};
} // namespace

TEST_CASE("Deferred coalesced operation waits for a fence, then runs after its completion (sync check)", "[fence-deferred]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    int ran = 0;
    manager.SignalFenceCoalescedDeferred([&] { ++ran; });
    REQUIRE(ran == 0);                    // never before a fence
    REQUIRE(manager.created_count == 0);  // and no fence was forced
    manager.FlushCoalesced();             // GPU thread idle: the pending mark makes the fence
    REQUIRE(manager.created_count == 1);
    REQUIRE(ran == 0);                    // created, not completed
    manager.WaitPendingFences(false);     // not signaled, no force wait here
    manager.CompleteAll();
    manager.WaitPendingFences(false);     // sync check: Pop then the operation
    REQUIRE(ran == 1);
}

TEST_CASE("Deferred coalesced operation is taken by a later regular fence", "[fence-deferred]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    int ran = 0, regular = 0;
    manager.SignalFenceCoalescedDeferred([&] { ++ran; });
    manager.SignalFence([&] { ++regular; }); // a regular fence in the relaxed mode runs its own operation at once
    REQUIRE(manager.created_count == 1);
    REQUIRE(regular == 1);
    REQUIRE(ran == 0);
    manager.CompleteAll();
    manager.WaitPendingFences(false);
    REQUIRE(ran == 1);
}

TEST_CASE("Deferred coalesced operations reach the 256 count trigger", "[fence-deferred]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    int ran = 0;
    for (int i = 0; i < 255; ++i) manager.SignalFenceCoalescedDeferred([&] { ++ran; });
    manager.WaitPendingFences(false);
    REQUIRE(manager.created_count == 0); // 255 and under 4 ms: no fence yet (the 4 ms bound is time, not asserted)
    manager.SignalFenceCoalescedDeferred([&] { ++ran; });
    manager.WaitPendingFences(false);
    REQUIRE(manager.created_count == 1);
    manager.CompleteAll();
    manager.WaitPendingFences(false);
    REQUIRE(ran == 256);
}

TEST_CASE("Deferred coalesced operation with the delayed behaviour is a regular fence", "[fence-deferred]") {
    FenceMode mode{Settings::FenceMode::Accurate};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    int ran = 0;
    manager.SignalFenceCoalescedDeferred([&] { ++ran; });
    REQUIRE(manager.created_count == 1);
    REQUIRE(ran == 0);
    manager.CompleteAll();
    manager.WaitPendingFences(false);
    REQUIRE(ran == 1);
}

TEST_CASE("Deferred coalesced sample runs on the fencing thread after a delayed completion, no other trigger", "[fence-deferred]") {
    // 7.5.11 B2: one report with a fence, then GPU idleness and a waiting CPU, no other fence or report.
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    // Declared before the manager: the fencing thread outlives the test body until the manager is destroyed.
    std::atomic<int> ran{0};
    std::thread::id fencing_thread{};
    std::mutex m;
    std::condition_variable cv;
    TestManager<true> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    manager.SignalFenceCoalescedDeferred([&] {
        {
            std::scoped_lock lock{m};
            fencing_thread = std::this_thread::get_id();
        }
        ran.fetch_add(1);
        cv.notify_all();
    });
    REQUIRE(ran == 0);
    manager.FlushCoalesced(); // OnGpuThreadIdle
    REQUIRE(manager.created_count == 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    REQUIRE(ran == 0); // the backend fence has not completed
    manager.CompleteAll();
    {
        std::unique_lock lock{m};
        REQUIRE(cv.wait_for(lock, std::chrono::seconds(10), [&] { return ran.load() == 1; }));
        REQUIRE(fencing_thread != std::this_thread::get_id());
    }
}

// docs/speed-round.md V9.1: native_acquire_fences=quiet decides with the count of fences in flight, so it is kept with
// the statistics off (this stub's BackStats::Enabled() is false). A fence enters the count when it is queued and
// leaves it only after its downloads and operations ran, on each path that pops a fence.
TEST_CASE("Fences in flight are counted with the statistics off, until their operations ran (sync check)", "[fence-deferred]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    rig.buffer.wait = true; // without it the sync check pops fences that are not signaled
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    REQUIRE_FALSE(manager.InFlight());
    int ran = 0;
    manager.SignalFenceCoalescedDeferred([&] { ++ran; });
    REQUIRE_FALSE(manager.InFlight()); // an uncommitted operation is not a fence in flight
    REQUIRE(manager.PendingFenceWork().uncommitted_operations);
    manager.FlushCoalesced();
    REQUIRE(manager.InFlight());
    REQUIRE_FALSE(manager.PendingFenceWork().uncommitted_operations);
    manager.SignalFence([] {}); // a second fence behind it
    // Without the fencing thread the check that does not wait is SignalOrdering's (WaitPendingFences always waits
    // there: TryReleasePendingFences<true>).
    manager.SignalOrdering(); // neither completed: both stay
    REQUIRE(ran == 0);
    REQUIRE(manager.InFlight());
    manager.created.front()->Signal(); // only the first completes
    manager.SignalOrdering();
    REQUIRE(ran == 1);
    REQUIRE(manager.InFlight()); // the second is still queued
    manager.CompleteAll();
    manager.SignalOrdering();
    REQUIRE_FALSE(manager.InFlight());
    // The forced wait (the acquire's ReleaseFences(true)) pops every fence through the same path.
    manager.SignalFence([] {});
    REQUIRE(manager.InFlight());
    manager.CompleteAll();
    manager.WaitPendingFences(true);
    REQUIRE_FALSE(manager.InFlight());
}

TEST_CASE("Fences in flight leave the count only after the fencing thread ran their operations", "[fence-deferred]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    std::mutex m;
    std::condition_variable cv;
    bool entered = false, release = false;
    int written = 0; // what the operation delivers, read by this thread once the count drops
    TestManager<true> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    manager.SignalFenceCoalescedDeferred([&] {
        std::unique_lock lock{m};
        entered = true;
        cv.notify_all();
        cv.wait(lock, [&] { return release; });
        lock.unlock();
        written = 7; // after the lock: only the count's release/acquire orders it with the read below
    });
    manager.FlushCoalesced();
    REQUIRE(manager.InFlight());
    manager.CompleteAll();
    {
        // The fencing thread popped the fence and runs its operation: the fence is still in flight.
        std::unique_lock lock{m};
        REQUIRE(cv.wait_for(lock, std::chrono::seconds(10), [&] { return entered; }));
    }
    // CHECK, not REQUIRE: the operation must be let go either way, or the fencing thread never ends.
    CHECK(manager.InFlight());
    {
        std::scoped_lock lock{m};
        release = true;
    }
    cv.notify_all();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (manager.InFlight() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    REQUIRE_FALSE(manager.InFlight());
    REQUIRE(written == 7);
}

TEST_CASE("A stubbed fence enters and leaves the count like any other (fencing thread)", "[fence-deferred]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    std::atomic<int> ran{0};
    TestManager<true> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    manager.honor_stubbed = true; // no flush is pending: the manager asks for stubbed fences, not waited on
    for (int i = 0; i < 3; ++i) {
        manager.SignalFenceCoalescedDeferred([&] { ran.fetch_add(1); });
        manager.FlushCoalesced();
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while ((manager.InFlight() || ran.load() != 3) && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    REQUIRE(ran.load() == 3);
    REQUIRE_FALSE(manager.InFlight());
    REQUIRE(manager.created_count == 3);
    REQUIRE(manager.created.front()->IsStubbed());
}

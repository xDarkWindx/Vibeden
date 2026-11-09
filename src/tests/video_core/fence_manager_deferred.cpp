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
    FakeFence() : FenceBase(false) {}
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
    bool ShouldWaitAsyncFlushes() const { return false; }
    bool HasUncommittedFlushes() const { return false; }
    void PopAsyncFlushes() {}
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
    FencePtr CreateFence(bool) override {
        auto fence = std::make_shared<FakeFence>();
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

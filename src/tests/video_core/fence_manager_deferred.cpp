// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// 7.5.11 B2: FenceManager::SignalFenceCoalescedDeferred, the REAL video_core/fence_manager.h with stand-ins for the
// GPU, the settings and the diagnostics (tools/query-publication-harness/stub). Fake fences complete when the test says so.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <functional>
#include <type_traits>
#include <new>
#include <vector>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <catch2/catch_test_macros.hpp>
#include "video_core/fence_manager.h"
#include "video_core/query_cache/query_publication.h"
#include "video_core/render_view.h"

// QC-1: the allocations of at least 1 KiB (an operation list is 2 KiB at its first reserve) made while a test counts them.
namespace {
std::atomic<bool> g_count_large{false};
std::atomic<unsigned long> g_large_allocations{0};
thread_local std::size_t fail_allocation_size{};
thread_local bool watch_pool_allocation{};
thread_local bool saw_pool_allocation{};
} // namespace
void* operator new(std::size_t size) {
    if (fail_allocation_size != 0 && size == fail_allocation_size) {
        fail_allocation_size = 0;
        throw std::bad_alloc{};
    }
    if (watch_pool_allocation && size == sizeof(std::vector<std::function<void()>>)) {
        saw_pool_allocation = true;
    }
    if (size >= 1024 && g_count_large.load(std::memory_order_relaxed)) {
        g_large_allocations.fetch_add(1, std::memory_order_relaxed);
    }
    if (void* pointer = std::malloc(size ? size : 1)) {
        return pointer;
    }
    throw std::bad_alloc{};
}
void operator delete(void* pointer) noexcept {
    std::free(pointer);
}
void operator delete(void* pointer, std::size_t) noexcept {
    std::free(pointer);
}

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
    bool HasUncommittedFlushes() const { return uncommitted; }
    void PopAsyncFlushes() {}
    /// BC3-B7: a texture cache that has downloaded buffers at this fence tells the callback where, and the buffer cache's
    /// NoteGuestWrite (the keep table's generation) is what the manager gives it.
    std::vector<std::pair<DAddr, u64>> downloaded_by_the_fence;
    std::vector<std::pair<DAddr, u64>> noted;
    unsigned uniform_epochs = 0;
    bool uncertain_download = false;
    void NoteExternalQuietUniformWrite() { ++uniform_epochs; }
    template <class Note, class Fallback>
    void PopAsyncFlushes(Note&& note, Fallback&& fallback) {
        for (const auto& [address, size] : downloaded_by_the_fence) note(address, size);
        if (uncertain_download) {
            fallback();
        }
    }
    void NoteGuestWrite(DAddr address, u64 size) { noted.emplace_back(address, size); }
    void CommitAsyncFlushes() { ++commits; }
    void AccumulateFlushes() {}
    /// FN2 (posted_fence=post): what a posted fence asks instead. `uncommitted` is what HasUncommittedFlushes would say (the
    /// whole cache), `at_seat` the buffer cache's lots up to the render thread's position, `render` the query cache's render
    /// streamers; the render commit hands `render_operations` to the append it is given (UnregisterPending's operation).
    int commits = 0;
    int render_commits = 0;
    bool uncommitted = false;
    bool at_seat = false;
    bool render = false;
    int render_operations = 0;
    int render_operations_ran = 0;
    bool HasUncommittedFlushesAtSeat() const { return at_seat; }
    bool HasUncommittedRenderFlushes() const { return render; }
    template <class Append>
    void CommitRenderAsyncFlushes(Append&& append, void* context) {
        ++render_commits;
        for (int i = 0; i < render_operations; ++i) {
            append(context, std::function<void()>([this] { ++render_operations_ran; }));
        }
    }
};

/// BC4-B5 (docs/draw-path-plan.md 32.111): stands for the proxy MSVC's debug iterators allocate whenever a list is constructed
/// (default, copy, move, or from another allocator): every construction of the allocator is counted while `counting`. swap
/// with equal allocators and move assignment construct none, as they allocate no proxy there.
thread_local bool counting_list_constructions{};
thread_local int list_constructions{};
template <typename T>
struct ListAllocator {
    using value_type = T;
    using propagate_on_container_move_assignment = std::true_type;
    using is_always_equal = std::true_type;
    ListAllocator() noexcept { Count(); }
    ListAllocator(const ListAllocator&) noexcept { Count(); }
    template <typename U>
    ListAllocator(const ListAllocator<U>&) noexcept { Count(); }
    ListAllocator& operator=(const ListAllocator&) noexcept = default;
    T* allocate(std::size_t count) { return std::allocator<T>{}.allocate(count); }
    void deallocate(T* pointer, std::size_t count) noexcept { std::allocator<T>{}.deallocate(pointer, count); }
    template <typename U>
    bool operator==(const ListAllocator<U>&) const noexcept { return true; }
    static void Count() noexcept {
        if (counting_list_constructions) {
            ++list_constructions;
        }
    }
};

template <bool Async>
struct Traits {
    using OperationAllocator = ListAllocator<std::function<void()>>;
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
    using Base::SyncOperation;
    using Base::SpareOperations;
    using Base::SignalFenceCoalesced;
    /// What the rasterizer's wrappers do: the delayed answer read once from the settings (VideoCommon::FencesDelayed) and
    /// passed. The tests that do not care about the difference call these.
    void SignalFenceCoalesced(std::function<void()>&& func) {
        Base::SignalFenceCoalesced(std::move(func), VideoCommon::FencesDelayed());
    }
    void SignalFenceCoalescedDeferred(std::function<void()>&& func) {
        Base::SignalFenceCoalescedDeferred(std::move(func), VideoCommon::FencesDelayed());
    }
    using Base::FlushCoalesced;
    using Base::SignalFence;
    using Base::SignalOrdering;
    using Base::SignalReference;
    using Base::SignalSyncPoint;
    using Base::WaitPendingFences;
    using Base::PostFenceOnBack;
    using Base::SignalFencePosted;
    using Base::CoalescedDue;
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

// docs/critical-path-study.md 10.129 F1 (10.133): the rasterizer reads the delayed answer once, decides what to reach with
// it and passes it; the two coalesced paths act on the answer passed, whatever the settings say when they run.
TEST_CASE("FencesDelayed follows the fence behaviour and the GPU accuracy", "[fence-deferred][f1]") {
    {
        FenceMode mode{Settings::FenceMode::RelaxedDefault};
        CHECK_FALSE(VideoCommon::FencesDelayed());
    }
    {
        FenceMode mode{Settings::FenceMode::DefaultHigh};
        CHECK(VideoCommon::FencesDelayed());
    }
    {
        FenceMode mode{Settings::FenceMode::Accurate};
        CHECK(VideoCommon::FencesDelayed());
    }
}

TEST_CASE("A coalesced signal passed as not delayed runs now with no fence, whatever the settings say", "[fence-deferred][f1]") {
    FenceMode mode{Settings::FenceMode::Accurate}; // the settings changed after the caller read them
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    int ran = 0;
    manager.SignalFenceCoalesced([&] { ++ran; }, false);
    CHECK(ran == 1);
    CHECK(manager.created_count == 0);
    CHECK(manager.PendingFenceWork().coalesced_pending);
}

TEST_CASE("A coalesced signal passed as delayed rides on a fence of its own, whatever the settings say", "[fence-deferred][f1]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault}; // the settings changed after the caller read them
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    int ran = 0;
    manager.SignalFenceCoalesced([&] { ++ran; }, true);
    CHECK(manager.created_count == 1);
    CHECK(ran == 0); // after the fence completed, not before: SignalFence is told the delay, it does not read it again
    CHECK_FALSE(manager.PendingFenceWork().coalesced_pending);
    manager.CompleteAll();
    manager.WaitPendingFences(false);
    CHECK(ran == 1);
}

TEST_CASE("A deferred coalesced signal passed as not delayed waits in the list, whatever the settings say", "[fence-deferred][f1]") {
    FenceMode mode{Settings::FenceMode::Accurate};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    int ran = 0;
    manager.SignalFenceCoalescedDeferred([&] { ++ran; }, false);
    CHECK(ran == 0);
    CHECK(manager.created_count == 0);
    CHECK(manager.PendingFenceWork().uncommitted_operations);
    CHECK(manager.PendingFenceWork().coalesced_pending);
}

TEST_CASE("A deferred coalesced signal passed as delayed runs only after its own fence, whatever the settings say",
          "[fence-deferred][f1]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    int ran = 0;
    manager.SignalFenceCoalescedDeferred([&] { ++ran; }, true);
    CHECK(manager.created_count == 1);
    CHECK(ran == 0);
    CHECK_FALSE(manager.PendingFenceWork().uncommitted_operations);
    manager.CompleteAll();
    manager.WaitPendingFences(false);
    CHECK(ran == 1);
}

// docs/critical-path-study.md 10.142 FN1-B2, 10.147: the owner check. The entries of the queue (the first group) call it once
// each, before they do anything; the entry that calls another entry is one call; the second group never calls it.
namespace {
struct OwnerProbe {
    int calls = 0;
    int created_at_call = -1; ///< the fences made when the last call came
    const std::atomic<int>* created = nullptr;
    static void Hook(void* self) noexcept {
        auto& probe = *static_cast<OwnerProbe*>(self);
        ++probe.calls;
        probe.created_at_call = probe.created->load();
    }
};
} // namespace

TEST_CASE("FN1-B2: each entry of the queue calls the owner check once, before it does anything", "[fence-deferred][fn1]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    OwnerProbe probe;
    probe.created = &manager.created_count;
    manager.SetOwnerCheck(&OwnerProbe::Hook, &probe);
    const auto once = [&](const char* what, auto&& entry, int fences_made) {
        INFO(what);
        const int before = probe.calls;
        const int created_before = manager.created_count;
        entry();
        CHECK(probe.calls == before + 1);
        CHECK(probe.created_at_call == created_before); // before the entry made its fence
        CHECK(manager.created_count == created_before + fences_made);
    };
    once("SignalFence", [&] { manager.SignalFence([] {}); }, 1);
    once("SignalFence, delay forced", [&] { manager.SignalFence([] {}, true); }, 1);
    once("SignalSyncPoint", [&] { manager.SignalSyncPoint(3); }, 1);
    once("SignalReference", [&] { manager.SignalReference(); }, 1);
    once("SyncOperation", [&] { manager.SyncOperation([] {}); }, 0);
    once("SignalFenceCoalescedDeferred, not delayed", [&] { manager.SignalFenceCoalescedDeferred([] {}, false); }, 0);
    once("SignalFenceCoalescedDeferred, delayed: the fence it makes is not a second call",
         [&] { manager.SignalFenceCoalescedDeferred([] {}, true); }, 1);
    once("FlushCoalesced with the mark off", [&] { manager.FlushCoalesced(); }, 0);
    manager.SignalFenceCoalesced([] {}, false);
    once("FlushCoalesced with the mark on: the fence is not a second call", [&] { manager.FlushCoalesced(); }, 1);
    once("WaitPendingFences with nothing pending", [&] { manager.WaitPendingFences(false); }, 0);
    manager.SignalFenceCoalesced([] {}, false);
    once("WaitPendingFences forced with the mark on: the fence is not a second call", [&] { manager.WaitPendingFences(true); }, 1);
    once("SignalOrdering: the release of a manager with no fence thread", [&] { manager.SignalOrdering(); }, 0);
}

TEST_CASE("FN1-B2: the second group never calls the owner check", "[fence-deferred][fn1]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    OwnerProbe probe;
    probe.created = &manager.created_count;
    manager.SetOwnerCheck(&OwnerProbe::Hook, &probe);
    int ran = 0;
    manager.SignalFenceCoalesced([&] { ++ran; }, false); // runs the operation, moves two atomics
    manager.SignalFenceCoalesced([&] { ++ran; }, false);
    CHECK(ran == 2);
    CHECK(probe.calls == 0);
    // The reads from any thread.
    CHECK(manager.CoalescedPending());
    CHECK(manager.CoalescedSignals() == 2);
    CHECK(probe.calls == 0);
    // With a delay it is a regular fence: the entry of the first group, once.
    manager.SignalFenceCoalesced([&] { ++ran; }, true);
    CHECK(probe.calls == 1);
    CHECK(manager.created_count == 1);
    // A manager with a fence thread has no release to enter in SignalOrdering.
    TestManager<true> async{rig.gpu, rig.texture, rig.buffer, rig.query};
    OwnerProbe async_probe;
    async_probe.created = &async.created_count;
    async.SetOwnerCheck(&OwnerProbe::Hook, &async_probe);
    async.SignalOrdering();
    CHECK(async_probe.calls == 0);
}

TEST_CASE("FN1-B2: with no owner check set nothing is called and the entries work", "[fence-deferred][fn1]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    OwnerProbe probe;
    probe.created = &manager.created_count;
    manager.SetOwnerCheck(&OwnerProbe::Hook, &probe);
    manager.SetOwnerCheck(nullptr, nullptr); // what the rasterizer's shutdown does
    int ran = 0;
    manager.SignalFence([&] { ++ran; });
    manager.SignalSyncPoint(1);
    manager.SignalReference();
    manager.SyncOperation([] {});
    manager.SignalFenceCoalescedDeferred([] {}, false);
    manager.FlushCoalesced();
    manager.WaitPendingFences(true);
    manager.SignalOrdering();
    CHECK(ran == 1);
    CHECK(probe.calls == 0);
}

// docs/critical-path-study.md 10.148, 10.151 (acceptance): the owner count of FN1-B2 is 0 with coalesced_signal_wait=none. The real
// manager and the real owner check (FenceOwnerOk) with the rasterizer's wrapper modelled by its one decision
// (DecideCoalescedSignal): the wrapper reaches R (it is then caught up) unless the decision says Skip, and the owner check
// asks whether R is caught up when E enters. R is behind at every signal. The wrapper itself (vk_rasterizer.cpp) is Windows only.
namespace {
struct ReachModel {
    bool caught_up = false;
    int outside = 0;
    static void Hook(void* self) noexcept {
        auto& model = *static_cast<ReachModel*>(self);
        if (!VideoCommon::RenderView::FenceOwnerOk(false, true, model.caught_up, model.caught_up)) {
            ++model.outside;
        }
    }
};
} // namespace

TEST_CASE("F1 none: the Deferred entry never enters the queue with R behind (owner count 0)", "[fence-deferred][f1n]") {
    namespace RV = VideoCommon::RenderView;
    FenceMode fence_mode{Settings::FenceMode::RelaxedDefault};
    for (const RV::CoalescedSignalWaitMode wait : {RV::CoalescedSignalWaitMode::Catchup, RV::CoalescedSignalWaitMode::None}) {
        for (const bool delayed : {false, true}) {
            INFO("wait " << static_cast<int>(wait) << " delayed " << delayed);
            Rig rig;
            TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
            ReachModel model;
            manager.SetOwnerCheck(&ReachModel::Hook, &model);
            int ran = 0;
            for (int i = 0; i < 3; ++i) {
                model.caught_up = false; // R behind at the signal
                if (RV::DecideCoalescedSignal(delayed, wait, RV::CoalescedSignalEntry::Deferred) != RV::CoalescedSignalRoute::Skip) {
                    model.caught_up = true; // the wrapper reached R
                }
                manager.SignalFenceCoalescedDeferred([&] { ++ran; }, delayed);
            }
            CHECK(model.outside == 0);
            model.caught_up = true; // the entries below are made with R caught up: they are not what this case counts
            manager.FlushCoalesced();
            manager.CompleteAll();
            manager.WaitPendingFences(false);
            CHECK(ran == 3);
        }
    }
}

TEST_CASE("F1 none: the Now entry may skip R, it is not an entry of the queue; the probe does count a Deferred entry with R behind", "[fence-deferred][f1n]") {
    namespace RV = VideoCommon::RenderView;
    FenceMode fence_mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    ReachModel model;
    manager.SetOwnerCheck(&ReachModel::Hook, &model);
    int ran = 0;
    CHECK(RV::DecideCoalescedSignal(false, RV::CoalescedSignalWaitMode::None, RV::CoalescedSignalEntry::Now) ==
          RV::CoalescedSignalRoute::Skip);
    manager.SignalFenceCoalesced([&] { ++ran; }, false); // R stays behind
    CHECK(ran == 1);
    CHECK(model.outside == 0);
    // The probe is live: the entry the wrapper no longer lets through is counted.
    manager.SignalFenceCoalescedDeferred([&] { ++ran; }, false);
    CHECK(model.outside == 1);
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

// ---- QC-1 (docs/draw-path-plan.md 32.96 item 1, 32.100 BC4-D3): the operation lists are vectors recycled through a pool.

namespace {
template <bool Async>
void DrainCompletedFences(TestManager<Async>& manager) {
    manager.CompleteAll();
    manager.WaitPendingFences(false);
    if constexpr (Async) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
        while (manager.InFlight() && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::yield();
        }
    }
    REQUIRE_FALSE(manager.InFlight());
}

template <bool Async>
void CheckColdReserveFailure() {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    rig.buffer.wait = true;
    std::vector<int> order;
    TestManager<Async> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    manager.SignalFenceCoalescedDeferred([&] { order.push_back(1); });
    fail_allocation_size = 64 * sizeof(std::function<void()>);
    bool reserve_error_escaped = false;
    try {
        manager.FlushCoalesced();
    } catch (const std::bad_alloc&) {
        reserve_error_escaped = true;
    }
    const bool failed_as_requested = fail_allocation_size == 0;
    fail_allocation_size = 0;
    CHECK_FALSE(reserve_error_escaped);
    REQUIRE(failed_as_requested);
    CHECK(manager.InFlight());
    CHECK(manager.created_count == 1);

    manager.SyncOperation([&] { order.push_back(2); });
    manager.SignalFence([] {});
    DrainCompletedFences(manager);
    const std::vector<int> expected{1, 2};
    CHECK(order == expected);
}

template <bool Async>
void CheckPoolReturn() {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    rig.buffer.wait = true;
    bool second_ran = false;
    bool pool_allocated = false;
    TestManager<Async> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    manager.SyncOperation([] {
        saw_pool_allocation = false;
        watch_pool_allocation = true;
    });
    manager.SignalFence([] {});
    manager.SyncOperation([&] {
        pool_allocated = saw_pool_allocation;
        watch_pool_allocation = false;
        second_ran = true;
    });
    manager.SignalFence([] {});
    DrainCompletedFences(manager);
    CHECK(second_ran);
    CHECK_FALSE(pool_allocated);
}
} // namespace

TEST_CASE("A failed cold reserve preserves both fences and their FIFO operations", "[fence-deferred][qc1]") {
    SECTION("sync check") { CheckColdReserveFailure<false>(); }
    SECTION("fencing thread") { CheckColdReserveFailure<true>(); }
}

TEST_CASE("Returning the first operation list to the pool does not allocate", "[fence-deferred][qc1]") {
    SECTION("sync check") { CheckPoolReturn<false>(); }
    SECTION("fencing thread") { CheckPoolReturn<true>(); }
}

TEST_CASE("Operation lists are recycled: no list is allocated in steady state, in order and once each (sync check)",
          "[fence-deferred][qc1]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    std::vector<int> order;
    int next = 0;
    // One fence per cycle with 20 small operations (they fit the inline storage of a std::function: no allocation of theirs).
    const auto cycle = [&](bool record) {
        for (int i = 0; i < 20; ++i) {
            const int value = next++;
            if (record) {
                manager.SyncOperation([&order, value] { order.push_back(value); });
            } else {
                manager.SyncOperation([] {});
            }
        }
        manager.SignalFence([] {});
        manager.created.clear(); // the manager holds the fences; keep this vector small
        manager.TickFrame();     // and the ring that keeps the released ones for a few frames
    };
    for (int warmup = 0; warmup < 10; ++warmup) cycle(false);
    g_large_allocations = 0;
    g_count_large = true;
    for (int i = 0; i < 1000; ++i) cycle(false);
    g_count_large = false;
    CHECK(g_large_allocations.load() == 0);
    // Order and exactly-once survive the reuse: every operation of the next cycles runs once, in the order it was made.
    order.clear();
    const int first = next;
    for (int i = 0; i < 5; ++i) cycle(true);
    manager.SignalFence([] {}); // releases the last fence
    REQUIRE(order.size() == 100);
    for (size_t i = 0; i < order.size(); ++i) REQUIRE(order[i] == first + static_cast<int>(i));
    CHECK(manager.SpareOperations().max_capacity <= 4096);
}

TEST_CASE("Operation lists: a burst past 4096 does not stay in the pool, and the pool holds at most 16",
          "[fence-deferred][qc1]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    rig.buffer.wait = true; // fences stay until signaled, so that many lists are queued at once
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    int ran = 0;
    for (int i = 0; i < 5000; ++i) manager.SyncOperation([&ran] { ++ran; });
    manager.SignalFence([] {});
    for (int fence = 0; fence < 24; ++fence) {
        for (int i = 0; i < 10; ++i) manager.SyncOperation([&ran] { ++ran; });
        manager.SignalFence([] {});
    }
    manager.CompleteAll();
    manager.SignalOrdering(); // releases all 25 fences: 25 lists come back
    manager.WaitPendingFences(true);
    REQUIRE(ran == 5000 + 24 * 10);
    const auto spare = manager.SpareOperations();
    CHECK(spare.lists <= 16);
    CHECK(spare.lists >= 1);
    CHECK(spare.max_capacity <= 4096); // the burst's list (capacity of 5000 or more) was dropped
}

TEST_CASE("Operation lists under the fencing thread: E, a render thread serialized with it, and the fences, all exactly once",
          "[fence-deferred][qc1]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<true> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    std::atomic<long> ran{0};
    long produced = 0;
    // BC4-D3: E and R both make operations and fences, never at the same time (the render thread works while E waits in
    // CatchUpRender, and gets the turn back through the same mutex): the producer baton. The fencing thread runs alongside.
    std::mutex baton;
    std::condition_variable turn_cv;
    int turn = 0; // 0: E, 1: R
    std::atomic<bool> done{false};
    std::thread completer([&] {
        while (!done.load()) {
            {
                std::scoped_lock lock{manager.created_mutex};
                for (auto& fence : manager.created) fence->Signal();
                manager.created.clear();
            }
            std::this_thread::yield();
        }
    });
    constexpr int rounds = 1500;
    const auto produce = [&](int who) {
        for (int round = 0; round < rounds; ++round) {
            std::unique_lock lock{baton};
            turn_cv.wait(lock, [&] { return turn == who; });
            const int count = 3 + (round + who) % 9;
            for (int i = 0; i < count; ++i) {
                manager.SyncOperation([&ran] { ran.fetch_add(1, std::memory_order_relaxed); });
                ++produced; // serialized by the baton
            }
            manager.SignalFence([] {});
            turn = 1 - who;
            turn_cv.notify_all();
        }
    };
    std::thread render([&] { produce(1); });
    produce(0);
    render.join();
    // Everything left: the fences complete, the fencing thread delivers.
    manager.SignalFence([] {});
    for (int wait = 0; wait < 5000 && manager.InFlight(); ++wait) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    done = true;
    completer.join();
    REQUIRE_FALSE(manager.InFlight());
    CHECK(ran.load() == produced);
    CHECK(produced > 10000);
}

TEST_CASE("A texture download delivered at a fence is told to the buffer cache with its address and extent (BC3-B7)",
          "[fence-deferred][bc3]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    rig.texture.downloaded_by_the_fence = {{0x1000, 64}, {0x7000, 8}};
    rig.texture.uncertain_download = true;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    manager.SignalFence([] {});
    CHECK(rig.buffer.noted.empty()); // the fence has not been released yet
    manager.SignalFence([] {});      // the next one releases the first: PopAsyncFlushes, with the buffer cache's notice
    CHECK(rig.buffer.noted == std::vector<std::pair<DAddr, u64>>{{0x1000, 64}, {0x7000, 8}});
    CHECK(rig.buffer.uniform_epochs == 1);
}

TEST_CASE("Operation lists: taking the next list under the lock constructs none, from an empty pool or a warm one (BC4-B5)",
          "[fence-deferred][qc1]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    rig.buffer.wait = true; // no fence is released inside the SignalFence measured: only the take and the push run
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    int ran = 0;
    // The one construction left is the list moved into pending_operations (deque::emplace_back), not the take.
    const auto signal_constructions = [&] {
        list_constructions = 0;
        counting_list_constructions = true;
        manager.SignalFence([] {});
        counting_list_constructions = false;
        return list_constructions;
    };
    // Cold: the pool is empty, the producer keeps an empty list (prewarmed after the lock).
    REQUIRE(manager.SpareOperations().lists == 0);
    manager.SyncOperation([&ran] { ++ran; });
    CHECK(signal_constructions() == 1);
    // Release it: its list comes back to the pool.
    manager.CompleteAll();
    manager.SignalOrdering();
    manager.WaitPendingFences(true);
    REQUIRE(ran == 1);
    const auto warm = manager.SpareOperations().lists;
    REQUIRE(warm >= 1);
    // Hot: the list comes out of the pool by swap.
    manager.SyncOperation([&ran] { ++ran; });
    CHECK(signal_constructions() == 1);
    CHECK(manager.SpareOperations().lists == warm - 1); // the warm list was taken, not left in the pool
    manager.CompleteAll();
    manager.SignalOrdering();
    manager.WaitPendingFences(true);
    CHECK(ran == 2);
}

// docs/critical-path-study.md 10.135 F1-B1: with the wait gone, the two coalesced signals run on two threads at once (a QMD
// release on the back through SignalFenceCoalesced, a report with a fence that rode a render packet through
// SignalFenceCoalescedDeferred). They share the pending mark and the count, which are atomics; `uncommitted_operations` is
// not, and stays with the thread that has the render parked, or the render itself (the rule is in the header).
namespace {
/// Releases the threads of a case together, so that their loops overlap.
struct StartGate {
    std::atomic<bool> open{false};
    void Wait() const {
        while (!open.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
    }
};
} // namespace

TEST_CASE("Two coalesced signals in parallel: no signal is lost from the count, the mark ends up set", "[fence-deferred][f1b1]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    // Rounds, so that a count that loses signals only now and then is caught: each round has both threads signalling
    // through the same few cache lines for as long as the shorter one runs.
    constexpr u32 kRounds = 12;
    constexpr u32 kDeferred = 40000;  // the render's reports with a fence (each appends one operation)
    constexpr u32 kImmediate = 40000; // the back's QMD releases (each touches the marks only)
    std::atomic<u32> back_ran{0};
    u32 rounds_with_the_sum = 0;
    u32 rounds_with_the_mark = 0;
    u32 rounds_in_order = 0;
    for (u32 round = 0; round < kRounds; ++round) {
        back_ran = 0;
        StartGate gate;
        std::thread back([&] {
            gate.Wait();
            for (u32 i = 0; i < kImmediate; ++i) {
                manager.SignalFenceCoalesced([&back_ran] { back_ran.fetch_add(1, std::memory_order_relaxed); }, false);
            }
        });
        std::vector<u32> delivered;
        delivered.reserve(kDeferred);
        std::thread render([&] {
            gate.Wait();
            for (u32 i = 0; i < kDeferred; ++i) {
                manager.SignalFenceCoalescedDeferred([&delivered, i] { delivered.push_back(i); }, false);
            }
        });
        gate.open.store(true, std::memory_order_release);
        back.join();
        render.join();
        // Every signal was counted once: the sum of the two threads, and the mark is on (no regular fence has run).
        rounds_with_the_sum += manager.CoalescedSignals() == kDeferred + kImmediate ? 1 : 0;
        rounds_with_the_mark += manager.PendingFenceWork().coalesced_pending ? 1 : 0;
        REQUIRE(back_ran.load() == kImmediate);
        REQUIRE(manager.created_count == static_cast<int>(round)); // nothing in the parallel part made a fence
        // The count is over 256: the next check of the render thread makes the fence that covers them all, and resets both.
        manager.WaitPendingFences(false);
        REQUIRE(manager.created_count == static_cast<int>(round) + 1);
        CHECK(manager.CoalescedSignals() == 0);
        CHECK_FALSE(manager.PendingFenceWork().coalesced_pending);
        // Each operation the render appended is delivered once, in the order it appended them.
        manager.CompleteAll();
        manager.WaitPendingFences(false);
        REQUIRE(delivered.size() == kDeferred);
        bool in_order = true;
        for (u32 i = 0; i < kDeferred; ++i) {
            in_order = in_order && delivered[i] == i;
        }
        rounds_in_order += in_order ? 1 : 0;
    }
    CHECK(rounds_with_the_sum == kRounds);
    CHECK(rounds_with_the_mark == kRounds);
    CHECK(rounds_in_order == kRounds);
}

TEST_CASE("Two coalesced signals in parallel with regular fences resetting the marks: each operation once, in the order appended",
          "[fence-deferred][f1b1]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    constexpr u32 kAppended = 6000;
    constexpr u32 kImmediate = 60000;
    constexpr u32 kHandOffEvery = 50; // a thread with the render parked appends a batch (below)
    constexpr u32 kBatch = 5;
    std::atomic<u32> back_ran{0};
    StartGate gate;
    std::thread back([&] {
        gate.Wait();
        for (u32 i = 0; i < kImmediate; ++i) {
            manager.SignalFenceCoalesced([&back_ran] { back_ran.fetch_add(1, std::memory_order_relaxed); }, false);
        }
    });
    // The hand-off: the render stops at `turn` 1, the helper (the caller that caught the render up) appends its batch and
    // gives the render back. release/acquire on `turn` is the happens-before the header's rule asks of such a caller.
    std::atomic<u32> turn{0};
    std::atomic<bool> render_done{false};
    std::vector<u32> appended; // the order the operations were appended in, written by whoever appends (never at once)
    std::vector<u32> delivered;
    appended.reserve(kAppended + kBatch * (kAppended / kHandOffEvery + 1));
    u32 next_id = 0;
    std::thread helper([&] {
        gate.Wait();
        for (;;) {
            while (turn.load(std::memory_order_acquire) != 1) {
                if (render_done.load(std::memory_order_acquire)) {
                    return;
                }
                std::this_thread::yield();
            }
            for (u32 k = 0; k < kBatch; ++k) {
                const u32 id = next_id++;
                appended.push_back(id);
                manager.SignalFenceCoalescedDeferred([&delivered, id] { delivered.push_back(id); }, false);
            }
            turn.store(0, std::memory_order_release);
        }
    });
    std::thread render([&] {
        gate.Wait();
        for (u32 i = 0; i < kAppended; ++i) {
            const u32 id = next_id++;
            appended.push_back(id);
            manager.SignalFenceCoalescedDeferred([&delivered, id] { delivered.push_back(id); }, false);
            if (i % 7 == 6) {
                manager.SignalFence([] {}); // a regular fence: takes the list and resets the marks under the back's signals
            }
            if (i % kHandOffEvery == kHandOffEvery - 1) {
                turn.store(1, std::memory_order_release);
                while (turn.load(std::memory_order_acquire) != 0) {
                    std::this_thread::yield();
                }
            }
        }
        render_done.store(true, std::memory_order_release);
    });
    gate.open.store(true, std::memory_order_release);
    render.join();
    helper.join();
    back.join();
    manager.FlushCoalesced();
    manager.SignalFence([] {}); // whatever is left in the list
    manager.CompleteAll();
    manager.WaitPendingFences(false);
    CHECK(back_ran.load() == kImmediate);
    REQUIRE(delivered.size() == appended.size());
    CHECK(delivered == appended); // once each, in the order of whoever appended
    CHECK(manager.PendingFenceWork().fences_in_flight == false);
}

// docs/critical-path-study.md 10.135 F1-B2: the QMD release that adds (kepler_compute.cpp, `add_release`) reaches the render
// through the stream-write guard (RenderPages::NoteStreamWrite) BEFORE it reads the word, in the bound form and in the
// unbound one. No harness compiles kepler_compute.cpp (its native QMD path needs the engine, the memory manager and the
// session), so this case reads the real source: it takes the order the lambda makes the calls in, and plays that order on a
// model of one guest word and one earlier write of the render. The order is the real one; the word and the render are the
// model. The integration (the real guard on the real memory manager) is not covered here: it is for the Windows run.
namespace {
std::string KeplerComputeSource() {
    // The mutants point this at a mutated copy; the plain run reads the file of the tree this test file is in.
    std::string path = __FILE__;
    if (const char* override_path = std::getenv("VIBEDEN_KEPLER_COMPUTE_SOURCE")) {
        path = override_path;
    } else {
        const auto cut = path.rfind("src/tests/video_core/");
        REQUIRE(cut != std::string::npos);
        path = path.substr(0, cut) + "src/video_core/engines/kepler_compute.cpp";
    }
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file.good());
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

enum class AddStep { Guard, ReadWord, WriteWord, AddAtDevice };

/// The calls of `segment` in the order they appear: the guard, the read of the word, the plain write, the add at the device.
std::vector<AddStep> StepsOf(const std::string& segment) {
    const std::pair<const char*, AddStep> names[] = {
        {"RenderPages::NoteStreamWrite(", AddStep::Guard},
        {"memory_manager.Read<u32>(address)", AddStep::ReadWord},
        {"memory_manager.Write<u32>(address", AddStep::WriteWord},
        {"memory_manager.AddU32AtDevice(", AddStep::AddAtDevice},
    };
    std::vector<std::pair<std::size_t, AddStep>> found;
    for (const auto& [name, step] : names) {
        for (std::size_t at = segment.find(name); at != std::string::npos; at = segment.find(name, at + 1)) {
            found.emplace_back(at, step);
        }
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<AddStep> steps;
    for (const auto& entry : found) {
        steps.push_back(entry.second);
    }
    return steps;
}

/// One guest word and one write of the render that is not played yet. The guard is what catches the render up (the render's
/// write lands), as the stream-write guard does; MemoryManager::Write guards too, before its own store.
struct GuardedWord {
    u32 word{};
    std::optional<u32> render_write;
    u32 base{};
    void CatchUp() {
        if (render_write) {
            word = *render_write;
            render_write.reset();
        }
    }
    /// Plays the steps; the value left in the word is what the release publishes.
    template <class Steps>
    u32 Play(const Steps& steps, u32 increment) {
        for (const AddStep step : steps) {
            switch (step) {
            case AddStep::Guard:
                CatchUp();
                break;
            case AddStep::ReadWord:
                base = word;
                break;
            case AddStep::WriteWord:
                CatchUp(); // MemoryManager::Write
                word = base + increment;
                break;
            case AddStep::AddAtDevice:
                word += increment; // one add: reads and writes the word at once
                break;
            }
        }
        return word;
    }
};
} // namespace

TEST_CASE("QMD release that adds: both forms reach the render before they read, so an earlier render write changes the base",
          "[fence-deferred][f1b2]") {
    const std::string source = KeplerComputeSource();
    const std::size_t head = source.find("auto add_release = [");
    const std::size_t tail = source.find("SignalFenceCoalesced(std::move(add_release))");
    REQUIRE(head != std::string::npos);
    REQUIRE(tail != std::string::npos);
    REQUIRE(head < tail);
    const std::string lambda = source.substr(head, tail - head);
    const std::size_t bound_head = lambda.find("if (target.bound) {");
    REQUIRE(bound_head != std::string::npos);
    const std::size_t bound_tail = lambda.find("return;", bound_head);
    REQUIRE(bound_tail != std::string::npos);
    const std::vector<AddStep> bound = StepsOf(lambda.substr(bound_head, bound_tail - bound_head));
    const std::vector<AddStep> unbound = StepsOf(lambda.substr(bound_tail));
    constexpr u32 kBefore = 10;   // the word when the release reaches the page
    constexpr u32 kRendered = 50; // what the render wrote there before (a report with a fence that rode a packet)
    constexpr u32 kIncrement = 3;
    for (const auto* form : {&bound, &unbound}) {
        INFO((form == &bound ? "bound form" : "unbound form"));
        REQUIRE_FALSE(form->empty());
        CHECK(form->front() == AddStep::Guard); // the guard is the first call: before the read of the word
        GuardedWord word{.word = kBefore, .render_write = kRendered};
        // The value published is the new base (the render's write) plus the increment, not the old base plus it.
        CHECK(word.Play(*form, kIncrement) == kRendered + kIncrement);
        CHECK_FALSE(word.render_write.has_value());
    }
    // The model sees the difference: the order the unbound form had before F1-B2 (read, then the guard at the write) loses
    // the render's write.
    GuardedWord late{.word = kBefore, .render_write = kRendered};
    const std::array<AddStep, 2> before_f1b2{AddStep::ReadWord, AddStep::WriteWord};
    CHECK(late.Play(before_f1b2, kIncrement) == kBefore + kIncrement);
}

// docs/critical-path-study.md 10.135 Q1-B1: one counter report with a fence, from the caller's decision to the publication. The
// caller reads the delayed answer once (VideoCommon::FencesDelayed()); the choice between publishing at once and the queue of a
// fence is QueryPublication::PublishesAtOnce on that answer; the signal gets the same answer and does not read the settings;
// what E counts follows what happened. This is the order CounterReportAt follows (the source cases below hold it to it), on
// the real fence manager and the real pure pieces; the cache around them is a word of guest memory.
namespace {
struct ReportRun {
    bool published_at_once{};
    int word{};
    int created_fences{};
    VideoCommon::QueryPublication::OnEngineCount counted{};
};

/// `decided` is what the caller read; `settings` is what the accuracy says when the report is published. `visible` is told
/// the word before any fence completed.
ReportRun RunFenceReport(bool decided, Settings::FenceMode settings, bool is_fence, bool final_at_creation, int& visible) {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    ReportRun run;
    Settings::fence_mode = settings; // the accuracy changed after the caller decided
    const bool at_once = VideoCommon::QueryPublication::PublishesAtOnce(decided, is_fence, final_at_creation);
    auto operation = [&run] { run.word = 7; };
    if (is_fence) {
        if (at_once) {
            manager.SignalFenceCoalesced(std::move(operation), decided);
        } else {
            manager.SignalFenceCoalescedDeferred(std::move(operation), decided);
        }
    }
    run.published_at_once = at_once;
    run.created_fences = manager.created_count;
    visible = run.word;
    run.counted = VideoCommon::QueryPublication::CountOnEngine(at_once, is_fence);
    manager.CompleteAll();
    manager.WaitPendingFences(false);
    return run;
}
} // namespace

TEST_CASE("A report decided as published at once is visible at once, though the accuracy turned delayed before the publication",
          "[fence-deferred][q1b1]") {
    int visible = -1;
    const ReportRun run = RunFenceReport(false, Settings::FenceMode::Accurate, true, true, visible);
    CHECK(run.published_at_once);
    CHECK(visible == 7);            // the value is there before any fence completed
    CHECK(run.created_fences == 0); // and no fence of its own was made for it
    CHECK(run.counted.reports == 1);
    CHECK(run.counted.fence_reports == 1);
}

TEST_CASE("A report decided as delayed waits for its fence, though the accuracy turned relaxed before the publication",
          "[fence-deferred][q1b1]") {
    int visible = -1;
    const ReportRun run = RunFenceReport(true, Settings::FenceMode::RelaxedDefault, true, true, visible);
    CHECK_FALSE(run.published_at_once);
    CHECK(visible == 0);             // not before its fence
    CHECK(run.created_fences == 1);  // the fence of its own
    CHECK(run.counted.reports == 0); // nothing ran on E: nothing counted
    CHECK(run.counted.fence_reports == 0);
    CHECK(run.word == 7); // after the fence completed
}

TEST_CASE("A sample report with a fence never counts as run on E, whatever the accuracy", "[fence-deferred][q1b1]") {
    for (const bool decided : {false, true}) {
        INFO("decided=" << decided);
        int visible = -1;
        const ReportRun run = RunFenceReport(decided, Settings::FenceMode::RelaxedDefault, true, false, visible);
        CHECK_FALSE(run.published_at_once); // not final at creation: it publishes in fencing order
        CHECK(run.counted.reports == 0);
    }
}

// The cases below hold the glue to that order by the source: no harness compiles query_cache.h (its traits need the engine) or
// vk_rasterizer.cpp, so they read the real text, and the mutants point them at a mutated copy (VIBEDEN_QUERY_CACHE_SOURCE,
// VIBEDEN_VK_RASTERIZER_SOURCE), as the F1-B2 case does for kepler_compute.cpp. What they hold is the text of the decisions
// (which value each call site passes, and no re-read of the settings); what the integrated run does with it is for the
// Windows run.
namespace {
std::string SourceOf(const char* override_name, const char* relative) {
    std::string path = __FILE__;
    if (const char* override_path = std::getenv(override_name)) {
        path = override_path;
    } else {
        const auto cut = path.rfind("src/tests/video_core/");
        REQUIRE(cut != std::string::npos);
        path = path.substr(0, cut) + relative;
    }
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file.good());
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

/// The text from `head` to the first `tail` after it.
std::string Between(const std::string& source, std::string_view head, std::string_view tail) {
    const std::size_t from = source.find(head);
    REQUIRE(from != std::string::npos);
    const std::size_t to = source.find(tail, from + head.size());
    REQUIRE(to != std::string::npos);
    return source.substr(from, to - from);
}

std::size_t Count(const std::string& text, std::string_view what) {
    std::size_t count = 0;
    for (std::size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + what.size())) {
        ++count;
    }
    return count;
}

bool ReadsTheAccuracy(const std::string& text) {
    return text.find("Settings::") != std::string::npos || text.find("VideoCommon::FencesDelayed(") != std::string::npos;
}
} // namespace

TEST_CASE("CounterReportAt chooses by the decision it is given and reads no setting", "[fence-deferred][q1b1]") {
    const std::string source = SourceOf("VIBEDEN_QUERY_CACHE_SOURCE", "src/video_core/query_cache/query_cache.h");
    const std::string body = Between(source, "bool QueryCacheBase<Traits>::CounterReportAt(",
                                     "void QueryCacheBase<Traits>::UnregisterPending()");
    CHECK(body.find("u32 payload, u32 subreport, bool fences_delayed) {") != std::string::npos);
    CHECK(Count(body, "QueryPublication::PublishesAtOnce(fences_delayed, is_fence, final_at_creation)") == 1);
    CHECK(Count(body, "const bool is_synced = ") == 1);
    CHECK_FALSE(ReadsTheAccuracy(body));
}

TEST_CASE("The rasterizer reports through ReportAt with one decision: the carried bit for a carried report",
          "[fence-deferred][q1b1]") {
    const std::string source = SourceOf("VIBEDEN_VK_RASTERIZER_SOURCE", "src/video_core/renderer_vulkan/vk_rasterizer.cpp");
    // No other call: every report goes through the one that hands the decision to the signal as well.
    CHECK(Count(source, "query_cache.CounterReportAt(") == 1);
    CHECK(Count(source, "query_cache.CounterReport(") == 0);
    const std::string report_at =
        Between(source, "bool RasterizerVulkan::ReportAt(", "bool RasterizerVulkan::TryPayloadQueryOnEngine(");
    CHECK(report_at.find("handed_fence_decision.Hand(fences_delayed);") != std::string::npos);
    CHECK(report_at.find("return query_cache.CounterReportAt(device_addr, type, flags, payload, subreport, fences_delayed);") !=
          std::string::npos);
    CHECK_FALSE(ReadsTheAccuracy(report_at));
    // A report played from a packet or a drain acts on the answer E took when it accepted it (the bit), not on a new one.
    const std::string carried =
        Between(source, "void RasterizerVulkan::RunCarried(", "bool RasterizerVulkan::FlushPendingCarriedAsPacket(");
    CHECK(carried.find("RV::CarriedReportFencesDelayed(op.query)") != std::string::npos);
    CHECK_FALSE(ReadsTheAccuracy(carried));
    // And E took it once, at the post, into the packet.
    const std::string post = Between(source, "bool RasterizerVulkan::TryPostQuery(", "void RasterizerVulkan::PlayDraw(");
    CHECK(Count(post, "const bool fences_delayed = VideoCommon::FencesDelayed();") == 1);
    CHECK(post.find("op.query.fences_delayed = fences_delayed;") != std::string::npos);
    // What E counts of a report it ran follows ReportAt's answer.
    const std::string on_engine =
        Between(source, "bool RasterizerVulkan::TryPayloadQueryOnEngine(", "void RasterizerVulkan::CheckPayloadVerify(");
    CHECK(on_engine.find("const bool published_at_once = ReportAt(device_addr, type, flags, payload, subreport, in.fences_delayed);") !=
          std::string::npos);
    CHECK(on_engine.find("CountOnEngine(published_at_once, in.fence)") != std::string::npos);
}

// docs/critical-path-study.md 10.176 item 2 (FN2, posted_fence=post): the back's half at the post (PostFenceOnBack) and the
// render thread's when it plays the Fence packet (SignalFencePosted).
TEST_CASE("FN2: a posted sync point increments the guest at the post and the host only when the render thread plays it",
          "[fence-deferred][fn2]") {
    for (const auto fence_mode : {Settings::FenceMode::RelaxedDefault, Settings::FenceMode::Accurate}) {
        FenceMode mode{fence_mode};
        INFO("fence mode " << static_cast<int>(fence_mode));
        Rig rig;
        TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
        auto& syncpoints = rig.gpu.Host1x().GetSyncpointManager();
        manager.PostFenceOnBack(7);
        CHECK(syncpoints.guest == std::vector<u32>{7});
        CHECK(syncpoints.host.empty()); // R has not played the packet: the host value must not move yet
        CHECK(manager.created_count == 0);
        manager.SignalFencePosted(7);
        CHECK(manager.created_count == 1);
        CHECK(syncpoints.guest == std::vector<u32>{7}); // the guest once, by the back
        // The two steps that would reach R or the back's state are left out (the fence's own Queue submits in the packet).
        CHECK(manager.rasterizer_stub.flushes == 0);
        CHECK(manager.rasterizer_stub.invalidations == 0);
        if (fence_mode == Settings::FenceMode::Accurate) {
            CHECK(syncpoints.host.empty()); // delayed: after the fence completed
            manager.CompleteAll();
            manager.WaitPendingFences(false);
        }
        CHECK(syncpoints.host == std::vector<u32>{7});
    }
    // A reference fence: no increment at all.
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    manager.PostFenceOnBack(std::nullopt);
    manager.SignalFencePosted(std::nullopt);
    CHECK(manager.created_count == 1);
    CHECK(rig.gpu.Host1x().GetSyncpointManager().guest.empty());
    CHECK(rig.gpu.Host1x().GetSyncpointManager().host.empty());
}

TEST_CASE("FN2: the back resets the mark at the post; the render thread playing fence p keeps a mark set for q > p",
          "[fence-deferred][fn2]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    int ran = 0;
    manager.SignalFenceCoalesced([&] { ++ran; }, false); // a signal before p: fence p covers it
    REQUIRE(manager.PendingFenceWork().coalesced_pending);
    manager.PostFenceOnBack(std::nullopt); // the back posts p
    CHECK_FALSE(manager.PendingFenceWork().coalesced_pending);
    manager.SignalFenceCoalesced([&] { ++ran; }, false); // the back, preparing q > p, sets the mark again
    REQUIRE(manager.PendingFenceWork().coalesced_pending);
    manager.SignalFencePosted(std::nullopt); // R plays p
    CHECK(manager.PendingFenceWork().coalesced_pending); // still owed: the next release must not skip
    CHECK(ran == 2);
}

TEST_CASE("FN2: the mark is owed its fence at 256 signals or 4 ms after the last fence, the post included",
          "[fence-deferred][fn2]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    manager.PostFenceOnBack(std::nullopt); // the time of the last fence: now
    const auto now = std::chrono::steady_clock::now();
    for (int i = 0; i < 255; ++i) {
        manager.SignalFenceCoalesced([] {}, false);
    }
    CHECK_FALSE(manager.CoalescedDue(now));
    CHECK(manager.CoalescedDue(now + std::chrono::milliseconds{5}));
    manager.SignalFenceCoalesced([] {}, false);
    CHECK(manager.CoalescedDue(now));
    manager.PostFenceOnBack(std::nullopt); // the count goes back to 0 with the post
    CHECK_FALSE(manager.CoalescedDue(std::chrono::steady_clock::now()));
}

TEST_CASE("FN2: a posted fence asks the caches at the render thread's place and commits the render streamers only",
          "[fence-deferred][fn2]") {
    FenceMode mode{Settings::FenceMode::RelaxedDefault};
    Rig rig;
    TestManager<false> manager{rig.gpu, rig.texture, rig.buffer, rig.query};
    manager.honor_stubbed = true;
    // Lots of a later packet q and a Payload report of the back are pending: the whole-cache answers say so, the posted ones
    // do not, and the posted fence neither flushes them nor commits the back's streamers.
    rig.buffer.uncommitted = true;
    rig.query.uncommitted = true;
    rig.query.render_operations = 2;
    manager.SignalFencePosted(std::nullopt);
    REQUIRE(manager.created_count == 1);
    CHECK(manager.created.back()->IsStubbed());
    CHECK(rig.query.commits == 0);
    CHECK(rig.query.render_commits == 1);
    CHECK(rig.texture.commits == 1);
    CHECK(rig.buffer.commits == 1);
    // The render streamers' operations went to this fence's list, not to SyncOperation: they run when it is popped.
    CHECK(rig.query.render_operations_ran == 0);
    manager.CompleteAll();
    manager.WaitPendingFences(false);
    CHECK(rig.query.render_operations_ran == 2);
    // Each posted answer alone makes the fence a real one.
    for (int which = 0; which < 3; ++which) {
        Rig r;
        TestManager<false> m{r.gpu, r.texture, r.buffer, r.query};
        m.honor_stubbed = true;
        (which == 0 ? r.texture.uncommitted : which == 1 ? r.buffer.at_seat : r.query.render) = true;
        m.SignalFencePosted(std::nullopt);
        INFO("which " << which);
        CHECK_FALSE(m.created.back()->IsStubbed());
        CHECK(m.rasterizer_stub.flushes == 0);
    }
}

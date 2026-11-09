// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Real FenceManager and production pressure helpers; stand-ins supply only caches, GPU ticks/values.
#include <atomic>
#include <condition_variable>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/fence_manager.h"
#include "video_core/query_cache/sample_segments.h"
using namespace VideoCommon::Samples;
namespace {
struct Cache {
    std::mutex mutex;
    bool ShouldWaitAsyncFlushes() const { return false; }
    bool HasUncommittedFlushes() const { return false; }
    void PopAsyncFlushes() {}
    void CommitAsyncFlushes() {}
    void AccumulateFlushes() {}
};
struct Query {
    Ledger ledger;
    Totals totals;
    std::mutex mutex;
    std::vector<std::shared_ptr<Packet>> pending;
    std::deque<std::vector<std::shared_ptr<Packet>>> batches;
    std::function<void(std::function<void()>)> operation;
    std::atomic<uint64_t> last_value{};
    bool ShouldWaitAsyncFlushes() const { return true; }
    bool HasUncommittedFlushes() const { return !pending.empty(); }
    void CommitAsyncFlushes() {
        auto batch = std::move(pending);
        pending.clear();
        operation([batch] {
            for (const auto& p : batch) {
                p->published.store(true, std::memory_order_release);
                p->published.notify_all();
            }
        });
        std::scoped_lock lock{mutex};
        batches.push_back(std::move(batch));
    }
    void PopAsyncFlushes() {
        std::vector<std::shared_ptr<Packet>> batch;
        {
            std::scoped_lock lock{mutex};
            batch = std::move(batches.front());
            batches.pop_front();
        }
        for (const auto& p : batch) {
            p->absolute = totals.Complete(*p, [](const Span&, size_t) { return uint64_t{1}; });
            p->gpu_done = true;
            p->cpu_done = true;
        }
    }
    void Seal(bool report) {
        auto p = ledger.Seal(report ? std::optional<size_t>{0} : std::nullopt);
        pending.push_back(p);
        if (report) operation([this, p] { last_value.store(p->absolute, std::memory_order_release); });
    }
};
struct Fence : VideoCommon::FenceBase {
    explicit Fence(bool stubbed) : FenceBase(stubbed) {}
    std::mutex mutex;
    std::condition_variable cv;
    bool completed{};
    void Complete() {
        std::scoped_lock lock{mutex};
        completed = true;
        cv.notify_all();
    }
};
using FencePtr = std::shared_ptr<Fence>;
struct Traits {
    using FenceType = FencePtr;
    using TextureCacheType = Cache;
    using BufferCacheType = Cache;
    using QueryCacheType = Query;
    static constexpr bool HAS_ASYNC_CHECK = true;
};
class Manager : public VideoCommon::FenceManager<Traits> {
public:
    Manager(Tegra::GPU& gpu, Cache& texture, Cache& buffer, Query& query)
        : VideoCommon::FenceManager<Traits>(rasterizer, gpu, texture, buffer, query) {
        query.operation = [this](std::function<void()> f) { SyncOperation(std::move(f)); };
    }
    ~Manager() override { if (submitted) submitted->Complete(); }
    FencePtr CreateFence(bool stubbed) override { return std::make_shared<Fence>(stubbed); }
    void QueueFence(FencePtr& fence) override {
        submitted = fence;
        queued.store(true, std::memory_order_release);
        queued.notify_all();
    }
    bool IsFenceSignaled(FencePtr& fence) const override {
        std::scoped_lock lock{fence->mutex};
        return fence->completed;
    }
    void WaitFence(FencePtr& fence) override {
        std::unique_lock lock{fence->mutex};
        fence->cv.wait(lock, [&] { return fence->completed; });
    }
    FencePtr submitted;
    std::atomic<bool> queued{};
    VideoCore::RasterizerInterface rasterizer;
};
}
TEST_CASE("Sample pressure uses real Commit Pop operations without any report", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Tegra::GPU gpu;
    Cache texture, buffer;
    Query query;
    Manager manager{gpu, texture, buffer, query};
    for (size_t epoch = 0; epoch < 8; ++epoch) {
        for (size_t i = 0; i < 256; ++i) {
            query.ledger.Begin(epoch, 1, i);
            query.ledger.Pause();
        }
        query.Seal(false);
        query.ledger.Reset();
    }
    size_t waits = 0;
    Prepare(query.ledger, [&] { query.ledger.Pause(); }, [&] { query.Seal(false); }, [&] {
        DrainPackets(query.ledger, [&] { manager.SignalFence([] {}); }, [&](Packet& last) {
            ++waits;
            REQUIRE(manager.submitted);
            CHECK_FALSE(manager.submitted->IsStubbed());
            CHECK_FALSE(last.cpu_done.load());
            // The producer holds no cache lock while allowing the fencing thread to finish.
            CHECK(texture.mutex.try_lock());
            texture.mutex.unlock();
            CHECK(buffer.mutex.try_lock());
            buffer.mutex.unlock();
            manager.submitted->Complete();
            last.published.wait(false, std::memory_order_acquire);
            CHECK(last.cpu_done.load());
            CHECK(last.gpu_done.load());
            CHECK(last.absolute == 256);
        });
    });
    CHECK(waits == 1);
    CHECK(query.ledger.InFlight() == 0);
    query.ledger.Begin(9, 1, 0); // ninth packet may now reserve, without a guest report/fence
    query.ledger.Pause();
    CHECK(query.ledger.Slices() == 1);
}

TEST_CASE("Sample pressure retires only after real report operations", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Tegra::GPU gpu;
    Cache texture, buffer;
    Query query;
    Manager manager{gpu, texture, buffer, query};
    for (size_t i = 0; i < 8; ++i) {
        query.ledger.Begin(i, 1, 0);
        query.ledger.Pause();
        query.Seal(true);
    }
    DrainPackets(query.ledger, [&] { manager.SignalFence([] {}); }, [&](Packet& last) {
        REQUIRE(manager.submitted);
        CHECK(query.last_value.load() == 0);
        CHECK_FALSE(last.published.load());
        manager.submitted->Complete();
        last.published.wait(false, std::memory_order_acquire);
        CHECK(query.last_value.load(std::memory_order_acquire) == 8);
    });
    CHECK(query.ledger.InFlight() == 0);
}

TEST_CASE("Forced release waits for real Pop with relaxed fences", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Tegra::GPU gpu;
    Cache texture, buffer;
    Query query;
    Manager manager{gpu, texture, buffer, query};
    query.ledger.Begin(0, 1, 0);
    query.ledger.Pause();
    query.Seal(false);
    std::atomic<bool> returned{};
    std::jthread waiter([&] {
        manager.WaitPendingFences(true);
        returned.store(true, std::memory_order_release);
    });
    manager.queued.wait(false, std::memory_order_acquire);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const bool returned_before_completion = returned.load(std::memory_order_acquire);
    manager.submitted->Complete();
    waiter.join();
    CHECK_FALSE(returned_before_completion);
    CHECK(returned.load(std::memory_order_acquire));
    CHECK(query.ledger.Packets().front()->cpu_done.load(std::memory_order_acquire));
}

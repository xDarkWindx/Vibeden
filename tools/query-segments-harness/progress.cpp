// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Real FenceManager and production pressure and synchronization helpers; stand-ins supply only caches,
// GPU ticks/values. The query stand-in follows the production call order (inventory 7.5.19, 7.5.23):
//   SignalFence -> ShouldFlush -> CommitAsyncFlushes -> synchronization (any streamer pending makes
//   every streamer presync, as QueryCacheBase::NotifyWFI) -> push of what is pending;
// and the Pop of a packet returns only after the submission that holds its end of query was
// requested, which a stub fence never does (GetQueryResults with WAIT on unsubmitted work).
#include <atomic>
#include <condition_variable>
#include <chrono>
#include <functional>
#include <memory>
#include <stdexcept>
#include <mutex>
#include <thread>
#include <utility>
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
    template <class NoteGuestWrite>
    void PopAsyncFlushes(NoteGuestWrite&&) {}
    void NoteGuestWrite(DAddr, u64) {}
    void CommitAsyncFlushes() {}
    void AccumulateFlushes() {}
};
/// A packet and the recorded position of its end of query (what a submission must reach).
using Needed = std::pair<std::shared_ptr<Packet>, uint64_t>;
struct Query {
    Ledger ledger;
    Totals totals;
    std::mutex mutex;
    std::vector<std::shared_ptr<Packet>> pending_sync; // SamplesStreamer::pending_sync
    std::vector<std::shared_ptr<Packet>> pending;      // SamplesStreamer::pending_flush
    std::vector<Needed> needs;
    std::deque<std::vector<Needed>> batches;
    std::function<void(std::function<void()>)> operation;
    std::atomic<uint64_t> last_value{};
    bool other_streamer_pending{}; // another streamer's pending sync (any Payload report)
    uint64_t recorded{};
    std::atomic<uint64_t> flushed{};
    size_t syncs{};          // synchronizations that really ran (each costs barriers)
    size_t sealed_in_sync{}; // packets without a report born inside a synchronization: must stay zero
    size_t sealed_in_sync_all{}; // every packet born inside a synchronization
    size_t reports_made{};
    size_t report_drains{};
    std::function<void()> drain_hook;
    bool in_sync{};

    bool ShouldWaitAsyncFlushes() const { return true; }
    /// SamplesStreamer::HasUnsyncedQueries, by the production helper: a packet not yet pushed, or a report on the
    /// tail (the commit seals it into this fence, inventory 7.5.32). Asked before the commit.
    bool HasUncommittedFlushes() const { return FlushPending(ledger, !pending.empty()); }
    /// SamplesStreamer::WriteCounter, by the production helper: the active slice ends, a full ring is drained FIRST
    /// (7.5-B7: the report's place is reserved), and the report joins the open tail; it does not seal. The drain is the
    /// one the streamer runs (a real fence and the wait for its publication), set by the rig.
    void Report() {
        PrepareReport(ledger, 0, 8, [this] { ledger.Pause(); }, [this] { Seal(false); }, [this] {
            if (!drain_hook) throw std::logic_error("a report found the ring full and no drain was provided");
            ++report_drains;
            drain_hook();
        });
        ledger.AddReport(reports_made++);
    }
    /// SamplesStreamer::Checkpoint: the end of query and the copies are recorded, not submitted. `report` adds one
    /// more report at the end of the tail first (the form the older cases use).
    void Seal(bool report) {
        if (report) Report();
        auto p = ledger.Seal();
        needs.emplace_back(p, ++recorded);
        pending_sync.push_back(p);
        pending.push_back(p);
        // A packet born inside a synchronization is right only when the tail had a report (the fence was real,
        // 7.5.32); one without a report is the stub fence of 7.5.19.
        if (in_sync && p->reports.empty()) ++sealed_in_sync;
        if (in_sync) ++sealed_in_sync_all;
        if (!p->reports.empty()) {
            operation([this, p] { last_value.store(p->reports.back().absolute, std::memory_order_release); });
        }
    }
    /// QueryCacheBase::NotifyWFI, with the samples' two decisions taken by the production helpers.
    void Sync() {
        if (!other_streamer_pending && !SyncPending(ledger, !pending_sync.empty())) return;
        ++syncs;
        in_sync = true;
        Presync(ledger, [this] { ledger.Pause(); }, [this] { Seal(false); });
        in_sync = false;
        other_streamer_pending = false; // SyncWrites of every streamer
        pending_sync.clear();
    }
    /// Scheduler flush: everything recorded so far is submitted.
    void Flush() {
        flushed.store(recorded, std::memory_order_release);
        flushed.notify_all();
    }
    void CommitAsyncFlushes() {
        Sync();
        std::vector<std::shared_ptr<Packet>> raw = std::move(pending);
        pending.clear();
        std::vector<Needed> batch;
        for (const auto& p : raw) {
            for (const auto& need : needs) {
                if (need.first == p) batch.push_back(need);
            }
        }
        operation([raw] {
            for (const auto& p : raw) {
                p->published.store(true, std::memory_order_release);
                p->published.notify_all();
            }
        });
        std::scoped_lock lock{mutex};
        batches.push_back(std::move(batch));
    }
    void PopAsyncFlushes() {
        std::vector<Needed> batch;
        {
            std::scoped_lock lock{mutex};
            batch = std::move(batches.front());
            batches.pop_front();
        }
        for (const auto& [p, need] : batch) {
            for (uint64_t seen = flushed.load(std::memory_order_acquire); seen < need;
                 seen = flushed.load(std::memory_order_acquire)) {
                flushed.wait(seen, std::memory_order_acquire);
            }
            p->absolute = totals.Complete(*p, [](const Span&, size_t) { return uint64_t{1}; });
            p->gpu_done = true;
            p->cpu_done = true;
        }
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
    Manager(Tegra::GPU& gpu, Cache& texture, Cache& buffer, Query& query_, bool instant_gpu_ = false)
        : VideoCommon::FenceManager<Traits>(rasterizer, gpu, texture, buffer, query_), query{query_},
          instant_gpu{instant_gpu_} {
        query.operation = [this](std::function<void()> f) { SyncOperation(std::move(f)); };
    }
    ~Manager() override {
        if (submitted) submitted->Complete();
        query.flushed.store(~uint64_t{0}, std::memory_order_release);
        query.flushed.notify_all();
    }
    FencePtr CreateFence(bool stubbed) override {
        ++(stubbed ? stub_fences : real_fences);
        return std::make_shared<Fence>(stubbed);
    }
    /// InnerFence::Queue: only a real fence submits.
    void QueueFence(FencePtr& fence) override {
        if (!fence->IsStubbed()) query.Flush();
        submitted = fence;
        queued.store(true, std::memory_order_release);
        queued.notify_all();
    }
    bool IsFenceSignaled(FencePtr& fence) const override {
        std::scoped_lock lock{fence->mutex};
        return instant_gpu || fence->completed;
    }
    void WaitFence(FencePtr& fence) override {
        if (instant_gpu) return;
        std::unique_lock lock{fence->mutex};
        fence->cv.wait(lock, [&] { return fence->completed; });
    }
    Query& query;
    bool instant_gpu;
    FencePtr submitted;
    std::atomic<bool> queued{};
    size_t stub_fences{}, real_fences{};
    VideoCore::RasterizerInterface rasterizer;
};
/// The new cases: an instantaneous GPU, so the only thing that can stop progress is work that was
/// never submitted.
struct Rig {
    Tegra::GPU gpu;
    Cache texture, buffer;
    Query query;
    Manager manager{gpu, texture, buffer, query, true};
    Rig() { query.drain_hook = [this] { Drain(); }; }
    void Slice(size_t slot) {
        query.ledger.Begin(0, 1, slot);
        query.ledger.Pause();
    }
    /// Whether `work` came back within 300 ms with nobody submitting. A work that did not is rescued
    /// (somebody finally submits) so the case fails by its CHECK, never by a timeout or a hang.
    template <typename Work>
    bool ReturnsWithoutRescue(Work&& work) {
        std::atomic<bool> returned{};
        std::atomic<bool> threw{};
        std::jthread waiter([&] {
            // A refusal (the ledger's invariants throw) is a failed assertion of the case, never a terminate.
            try {
                work();
            } catch (const std::logic_error&) {
                threw.store(true, std::memory_order_release);
            }
            returned.store(true, std::memory_order_release);
        });
        for (int i = 0; i < 300 && !returned.load(std::memory_order_acquire); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const bool before = returned.load(std::memory_order_acquire) && !threw.load(std::memory_order_acquire);
        query.flushed.store(~uint64_t{0}, std::memory_order_release);
        query.flushed.notify_all();
        waiter.join();
        return before && !threw.load(std::memory_order_acquire);
    }
    void Drain() {
        DrainPackets(query.ledger, [&] { manager.SignalFence([] {}); },
                     [](Packet& last) { last.published.wait(false, std::memory_order_acquire); });
    }
};
}
TEST_CASE("Sample pressure uses real Commit Pop operations without any report", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Tegra::GPU gpu;
    Cache texture, buffer;
    Query query;
    Manager manager{gpu, texture, buffer, query};
    for (size_t epoch = 0; epoch < MaxPackets; ++epoch) {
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
    query.ledger.Begin(MaxPackets + 1, 1, 0); // the packet beyond the ring may now reserve, without a guest report/fence
    query.ledger.Pause();
    CHECK(query.ledger.Slices() == 1);
}

TEST_CASE("Sample pressure retires only after real report operations", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Tegra::GPU gpu;
    Cache texture, buffer;
    Query query;
    Manager manager{gpu, texture, buffer, query};
    for (size_t i = 0; i < MaxPackets; ++i) {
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
        CHECK(query.last_value.load(std::memory_order_acquire) == MaxPackets);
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

// Inventory 7.5.19: a packet sealed inside a fence commit rides a fence that was already decided to
// be a stub; its Pop waits on unsubmitted work and whoever waits for the fencing thread never returns.
TEST_CASE("Forced release with an open tail and nothing pending returns without a synchronization", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Rig rig;
    rig.Slice(0);
    CHECK(rig.ReturnsWithoutRescue([&] { rig.manager.WaitPendingFences(true); }));
    CHECK(rig.query.syncs == 0); // an open tail alone is not synchronization work
    CHECK(rig.query.sealed_in_sync == 0);
    CHECK(rig.query.ledger.InFlight() == 0);
    CHECK(rig.query.ledger.Slices() == 1); // the tail is still open
    CHECK(rig.manager.real_fences == 0);
}

// The common situation: any Payload report (a semaphore release) leaves another streamer pending, the
// synchronization runs for every streamer, and the samples must still not seal inside the commit.
TEST_CASE("Forced release with an open tail and another streamer pending returns", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Rig rig;
    rig.Slice(0);
    rig.query.other_streamer_pending = true;
    CHECK(rig.ReturnsWithoutRescue([&] { rig.manager.WaitPendingFences(true); }));
    CHECK(rig.query.syncs == 1);
    CHECK(rig.query.sealed_in_sync == 0);
    CHECK(rig.query.ledger.InFlight() == 0);
    CHECK(rig.query.ledger.Slices() == 1);
}

TEST_CASE("A fence over an open tail leaves nothing for a later drain to wait on", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Rig rig;
    rig.Slice(0);
    rig.query.other_streamer_pending = true;
    rig.manager.SignalFence([] {});
    CHECK(rig.manager.stub_fences == 1);
    CHECK(rig.ReturnsWithoutRescue([&] { rig.Drain(); }));
    CHECK(rig.query.sealed_in_sync == 0);
    CHECK(rig.query.ledger.InFlight() == 0);
}

TEST_CASE("A fence is real exactly when a packet is pending before its commit", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Rig rig;
    rig.manager.SignalFence([] {}); // nothing pending
    CHECK(rig.manager.stub_fences == 1);
    CHECK(rig.manager.real_fences == 0);
    rig.Slice(0);
    rig.query.Seal(true); // a packet sealed by pressure, with its report: pending before any fence
    rig.manager.SignalFence([] {});
    CHECK(rig.manager.real_fences == 1);
    CHECK(rig.ReturnsWithoutRescue([&] { rig.Drain(); }));
    CHECK(rig.query.ledger.InFlight() == 0);
    CHECK(rig.query.last_value.load(std::memory_order_acquire) == 1);
}

// Inventory 7.5.32. The report does not seal; the fence that covers it does, inside its commit, so the fence
// manager must see the report BEFORE the commit (HasUnsyncedQueries) or this fence is a stub whose Pop waits on
// unsubmitted work.
TEST_CASE("A report alone on the open tail makes the fence real and the commit seals it", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Rig rig;
    rig.Slice(0);
    rig.query.Report();
    CHECK(rig.query.ledger.InFlight() == 0); // nothing sealed by the report itself
    CHECK(rig.query.ledger.TailHasReport());
    rig.manager.SignalFence([] {});
    CHECK(rig.manager.stub_fences == 0);
    CHECK(rig.manager.real_fences == 1);
    CHECK(rig.query.syncs == 1);
    CHECK(rig.query.sealed_in_sync_all == 1);
    CHECK(rig.query.sealed_in_sync == 0); // the packet had a report
    CHECK(rig.query.ledger.InFlight() == 1);
    CHECK_FALSE(rig.query.ledger.TailHasReport());
    CHECK(rig.ReturnsWithoutRescue([&] { rig.Drain(); }));
    CHECK(rig.query.ledger.InFlight() == 0);
    CHECK(rig.query.last_value.load(std::memory_order_acquire) == 1);
}

TEST_CASE("The forced release over a tail with a report returns", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Rig rig;
    rig.Slice(0);
    rig.Slice(1);
    rig.query.Report();
    rig.Slice(2);
    CHECK(rig.ReturnsWithoutRescue([&] { rig.manager.WaitPendingFences(true); }));
    CHECK(rig.query.syncs == 1);
    CHECK(rig.query.sealed_in_sync == 0);
    CHECK(rig.manager.real_fences >= 1);
    REQUIRE(rig.query.ledger.InFlight() == 1);
    CHECK(rig.query.ledger.Packets().front()->reports.front().slices == 2);
    CHECK(rig.query.ledger.Packets().front()->count == 3); // the slice after the report rides the same packet
    CHECK(rig.query.last_value.load(std::memory_order_acquire) == 2);
}

// 7.5-B7. 64 times (report, wait for idle) with the publication delayed (no fence runs), then a report with no draw.
// With the ring full the report must drain first, or the synchronization after it finds a tail with a report and no
// slot to seal into: the consumer would read the previous value, or a fence would publish the report without its value.
namespace {
void FillRingWithReportsAndWaits(Rig& rig) {
    for (size_t i = 0; i < MaxPackets; ++i) {
        rig.Slice(i % 16);
        rig.query.Report();
        rig.query.Sync(); // NotifyWFI: seals the report into a packet of its own; nothing is published
    }
    REQUIRE(rig.query.ledger.InFlight() == MaxPackets);
    REQUIRE_FALSE(rig.query.ledger.TailHasReport());
    REQUIRE(rig.query.report_drains == 0);
}
} // namespace

TEST_CASE("A report with the ring full drains first and a wait for idle then seals it", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Rig rig;
    FillRingWithReportsAndWaits(rig);
    CHECK(rig.ReturnsWithoutRescue([&] { rig.query.Report(); })); // the 65th, no draw
    CHECK(rig.query.report_drains == 1);                          // drained BEFORE the report was registered
    CHECK(rig.query.ledger.TailHasReport());
    CHECK(rig.query.ledger.InFlight() < MaxPackets);
    // The consumer of the conditional render: NotifyWFI. It must seal the report, not refuse it or skip it.
    bool refused = false;
    try {
        rig.query.Sync();
    } catch (const std::logic_error&) {
        refused = true;
    }
    CHECK_FALSE(refused);
    CHECK_FALSE(rig.query.ledger.TailHasReport());
    REQUIRE(rig.query.ledger.InFlight() >= 1);
    CHECK(rig.query.ledger.Packets().back()->reports.size() == 1);
    CHECK(rig.query.ledger.Packets().back()->count == 0); // no draw: position 0, the carry of the epoch
    // The fence that follows publishes the operation with the final value: the 64 slices of the epoch.
    try {
        rig.manager.SignalFence([] {});
    } catch (const std::logic_error&) {
        refused = true;
    }
    CHECK_FALSE(refused);
    CHECK(rig.ReturnsWithoutRescue([&] { rig.Drain(); }));
    CHECK(rig.query.last_value.load(std::memory_order_acquire) == MaxPackets);
}

TEST_CASE("A report with the ring full and a fence over it publishes the report with its final value", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Rig rig;
    FillRingWithReportsAndWaits(rig);
    CHECK(rig.ReturnsWithoutRescue([&] { rig.query.Report(); }));
    CHECK(rig.query.report_drains == 1);
    // The fence commit is the synchronization: it seals the tail into a real fence, and the operation of the report
    // finishes with the value the 64 slices add up to.
    bool refused = false;
    try {
        rig.manager.SignalFence([] {});
    } catch (const std::logic_error&) {
        refused = true;
    }
    CHECK_FALSE(refused);
    CHECK(rig.manager.real_fences >= 2);
    CHECK(rig.query.sealed_in_sync == 0);
    CHECK(rig.ReturnsWithoutRescue([&] { rig.Drain(); }));
    CHECK(rig.query.last_value.load(std::memory_order_acquire) == MaxPackets);
    CHECK(rig.query.ledger.InFlight() == 0);
}

TEST_CASE("A wait for idle or the conditional consumer seals a tail with a report", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Rig rig;
    rig.Slice(0);
    rig.query.Report();
    // NotifyWFI alone, with no fence: the synchronization seals, and the next fence takes the packet.
    rig.query.Sync();
    CHECK(rig.query.syncs == 1);
    CHECK(rig.query.ledger.InFlight() == 1);
    CHECK_FALSE(rig.query.ledger.TailHasReport());
    rig.manager.SignalFence([] {});
    CHECK(rig.manager.real_fences == 1);
    CHECK(rig.ReturnsWithoutRescue([&] { rig.Drain(); }));
    CHECK(rig.query.last_value.load(std::memory_order_acquire) == 1);
}

TEST_CASE("A tail without a report is not sealed by a synchronization another streamer starts", "[query-segments-progress]") {
    Settings::fence_mode = Settings::FenceMode::RelaxedDefault;
    Rig rig;
    rig.Slice(0);
    rig.Slice(1);
    rig.query.other_streamer_pending = true;
    rig.query.Sync();
    CHECK(rig.query.syncs == 1);
    CHECK(rig.query.sealed_in_sync_all == 0);
    CHECK(rig.query.ledger.InFlight() == 0);
    CHECK(rig.query.ledger.Slices() == 2);
}

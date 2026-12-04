// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// 7.5.13: the publication sections of the query cache (video_core/query_cache/query_publication.h, the code
// QueryCacheBase::CounterReport runs) and the atomic QueryBase::flags. The hook is a test-only type parameter;
// the production instantiation uses the empty NoHook.

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/query_cache/query_base.h"
#include "video_core/front_wake.h"
#include "video_core/query_cache/query_publication.h"
#include "video_core/query_cache/query_stream.h"

namespace {
using namespace VideoCommon;
namespace QP = VideoCommon::QueryPublication;
using Outcome = QP::Outcome;

constexpr auto Final = QueryFlagBits::IsFinalValueSynced;

struct FakeQuery {
    AtomicQueryFlags flags{Final};
    u64 value{};
    u32 id{};
};

struct FakeStreamer {
    u64 amend{};
    u64 accumulation{};
    u64 GetAmendValue() const { return amend; }
    void SetAccumulationValue(u64 v) { accumulation = v; }
};

// page -> (offset -> location), as in QueryCacheBase::cached_queries; a location is the query id.
using Cache = std::unordered_map<u64, std::unordered_map<u32, u32>>;

struct World {
    std::mutex cache_mutex;
    Cache cache;
    std::vector<FakeQuery> queries = std::vector<FakeQuery>(8);
    std::mutex memory_mutex; // only guards the test's own log of writes, never the production sections
    std::vector<u32> write_order;
    u64 memory{};
    static constexpr u64 Page = 7;
    static constexpr u32 Offset = 0x40;
    World() {
        for (u32 i = 0; i < queries.size(); ++i) queries[i].id = i;
    }
    void Register(u32 id) { cache[Page][Offset] = id; }
    auto Obtain() {
        return [this](u32 id) -> FakeQuery* { return &queries[id]; };
    }
    auto Writer(FakeQuery& q) {
        return [this, &q] {
            std::scoped_lock lock{memory_mutex};
            memory = q.value;
            write_order.push_back(q.id);
        };
    }
    template <typename Hook = QP::NoHook>
    Outcome Finish(bool early, FakeQuery& q, FakeStreamer& streamer) {
        return QP::FinishReport<Hook>(early, cache_mutex, cache, Page, Offset, Obtain(), streamer, q,
                                      Writer(q));
    }
    bool AddressRegistered() const {
        const auto it = cache.find(Page);
        return it != cache.end() && it->second.contains(Offset);
    }
};

// Holds the thread that set `block_here` inside a section, after its decision.
struct HoldHook {
    static inline thread_local bool block_here = false;
    static inline std::mutex m;
    static inline std::condition_variable cv;
    static inline bool inside = false, release = false;
    static void Reset() {
        std::scoped_lock lock{m};
        inside = release = false;
    }
    static void AfterDecision() {
        if (!block_here) return;
        std::unique_lock lock{m};
        inside = true;
        cv.notify_all();
        cv.wait(lock, [] { return release; });
    }
    static void WaitInside() {
        std::unique_lock lock{m};
        REQUIRE(cv.wait_for(lock, std::chrono::seconds(10), [] { return inside; }));
    }
    static void Release() {
        std::scoped_lock lock{m};
        release = true;
        cv.notify_all();
    }
};
} // namespace

TEST_CASE("Atomic query flags keep every bit set concurrently", "[query-publication]") {
    // Three threads set different bits of the same flags word; a load/store pair would lose some of them.
    for (int round = 0; round < 200; ++round) {
        AtomicQueryFlags flags;
        std::thread a([&] { flags |= QueryFlagBits::IsRewritten; });
        std::thread b([&] { flags |= QueryFlagBits::IsFinalValueSynced; });
        std::thread c([&] { flags |= QueryFlagBits::IsInvalidated; });
        a.join(); b.join(); c.join();
        REQUIRE(True(flags & QueryFlagBits::IsRewritten));
        REQUIRE(True(flags & QueryFlagBits::IsFinalValueSynced));
        REQUIRE(True(flags & QueryFlagBits::IsInvalidated));
    }
    AtomicQueryFlags f{QueryFlagBits::HasTimestamp | Final};
    f &= ~Final;
    REQUIRE(True(f & QueryFlagBits::HasTimestamp));
    REQUIRE(False(f & Final));
    AtomicQueryFlags copy = f;
    f |= QueryFlagBits::IsHostSynced;
    REQUIRE(False(copy & QueryFlagBits::IsHostSynced));
}

TEST_CASE("Deferred publication writes, and accumulates, a final value", "[query-publication]") {
    World w;
    FakeStreamer s{.amend = 5};
    w.queries[1].value = 10;
    w.Register(1);
    REQUIRE(w.Finish(false, w.queries[1], s) == Outcome::Written);
    REQUIRE(w.memory == 15);
    REQUIRE(s.accumulation == 15);
    REQUIRE(w.AddressRegistered()); // retirement erases it later (UnregisterPending), not the publication
}

TEST_CASE("A report that is invalidated or not final writes and accumulates nothing", "[query-publication]") {
    World w;
    FakeStreamer s{.amend = 5};
    w.queries[1].value = 10;
    w.queries[1].flags |= QueryFlagBits::IsInvalidated;
    REQUIRE(w.Finish(false, w.queries[1], s) == Outcome::Invalidated);
    w.queries[2].flags &= ~Final;
    w.queries[2].value = 10;
    REQUIRE(w.Finish(false, w.queries[2], s) == Outcome::NotFinal);
    REQUIRE(w.write_order.empty());
    REQUIRE(s.accumulation == 0);
    REQUIRE(w.queries[1].value == 10);
    REQUIRE(w.queries[2].value == 10);
}

TEST_CASE("The section tests rewritten and invalidated under the lock", "[query-publication]") {
    // The flags can change between the unlocked checks and the section; PublishDeferred decides again.
    for (const auto bit : {QueryFlagBits::IsRewritten, QueryFlagBits::IsInvalidated}) {
        World w;
        FakeQuery q;
        q.value = 3;
        q.flags |= bit;
        REQUIRE_FALSE(QP::PublishDeferred(w.cache_mutex, q, w.Writer(q)));
        REQUIRE(w.write_order.empty());
    }
}

TEST_CASE("A rewritten report accumulates but does not write", "[query-publication]") {
    World w;
    FakeStreamer s{.amend = 100};
    w.queries[1].value = 1;
    w.queries[1].flags |= QueryFlagBits::IsRewritten;
    REQUIRE(w.Finish(false, w.queries[1], s) == Outcome::Suppressed);
    REQUIRE(w.write_order.empty());
    REQUIRE(w.memory == 0);
    // The next report's amend base still includes it.
    REQUIRE(s.accumulation == 101);
}

TEST_CASE("Early publication marks the older report rewritten and erases its entry", "[query-publication]") {
    World w;
    FakeStreamer s;
    w.queries[1].value = 111; // R1, registered at X
    w.Register(1);
    w.cache[World::Page + 1][World::Offset] = 5; // another address stays
    w.queries[2].value = 222; // R2, final at creation
    REQUIRE(w.Finish(true, w.queries[2], s) == Outcome::Written);
    REQUIRE(w.memory == 222);
    REQUIRE(True(w.queries[1].flags & QueryFlagBits::IsRewritten));
    REQUIRE_FALSE(w.AddressRegistered());
    REQUIRE(w.cache[World::Page + 1].contains(World::Offset));
    // R1's fence operation now neither writes nor reaches the memory R2 wrote.
    FakeStreamer s2;
    REQUIRE(w.Finish(false, w.queries[1], s2) == Outcome::Suppressed);
    REQUIRE(w.memory == 222);
}

TEST_CASE("Early publication with nothing registered writes and registers nothing", "[query-publication]") {
    World w;
    FakeStreamer s;
    w.queries[2].value = 9;
    REQUIRE(w.Finish(true, w.queries[2], s) == Outcome::Written);
    REQUIRE(w.memory == 9);
    REQUIRE(w.cache.empty());
}

TEST_CASE("R1 held inside its section: the newer early publication waits and wins", "[query-publication]") {
    // 7.5.12: R1 decides, R2 marks and publishes, R1 writes the old value. With the decision and the write
    // in one section R2 cannot enter between them.
    World w;
    FakeStreamer s1, s2;
    w.queries[1].value = 111;
    w.queries[2].value = 222;
    w.Register(1);
    HoldHook::Reset();
    std::atomic<bool> r2_done{false};
    std::thread r1([&] {
        HoldHook::block_here = true;
        REQUIRE(w.Finish<HoldHook>(false, w.queries[1], s1) == Outcome::Written);
    });
    HoldHook::WaitInside();
    std::thread r2([&] {
        REQUIRE(w.Finish<HoldHook>(true, w.queries[2], s2) == Outcome::Written);
        r2_done.store(true);
    });
    for (int i = 0; i < 50 && !r2_done.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(4));
    HoldHook::Release();
    r1.join();
    r2.join();
    REQUIRE(w.write_order == std::vector<u32>{1, 2});
    REQUIRE(w.memory == 222);
    REQUIRE_FALSE(w.AddressRegistered());
}

TEST_CASE("R2 publishes first: R1 resumes, sees the mark and does not write", "[query-publication]") {
    World w;
    FakeStreamer s1, s2;
    w.queries[1].value = 111;
    w.queries[2].value = 222;
    w.Register(1);
    // R1 is the deferred operation: its unlocked checks passed, then R2 runs completely, then R1 enters.
    REQUIRE(w.Finish(true, w.queries[2], s2) == Outcome::Written);
    REQUIRE(w.Finish(false, w.queries[1], s1) == Outcome::Suppressed);
    REQUIRE(w.write_order == std::vector<u32>{2});
    REQUIRE(w.memory == 222);
    REQUIRE(s1.accumulation == 111); // R1 still accumulated
}

TEST_CASE("Concurrent flag marking, publication and unregistration stay consistent", "[query-publication]") {
    // For ThreadSanitizer: the producer marks IsRewritten/IsInvalidated and publishes early, the fencing
    // thread marks IsFinalValueSynced and publishes deferred, all on the same two reports.
    for (int round = 0; round < 100; ++round) {
        World w;
        FakeStreamer s1, s2;
        w.queries[1].flags = QueryFlagBits{};
        w.queries[1].value = 1;
        w.queries[2].value = 2;
        w.Register(1);
        std::thread producer([&] {
            w.Finish(true, w.queries[2], s2);
            w.queries[1].flags |= QueryFlagBits::IsInvalidated;
        });
        std::thread fencing([&] {
            w.queries[1].flags |= Final;
            w.Finish(false, w.queries[1], s1);
        });
        producer.join();
        fencing.join();
        REQUIRE(w.memory != 0);
        REQUIRE_FALSE(w.AddressRegistered());
        // R2 is the newest, so when both wrote it wrote last.
        if (w.write_order.size() == 2) REQUIRE(w.write_order.back() == 2);
    }
}

TEST_CASE("Final absolute sample is not written again by publication", "[query-publication]") {
    struct Value {
        u64 bits{91};
        unsigned writes{};
        operator u64() const { return bits; }
        Value& operator+=(u64 delta) { ++writes; bits += delta; return *this; }
    };
    struct AbsoluteQuery {
        AtomicQueryFlags flags{Final};
        Value value;
    } query;
    World world;
    FakeStreamer streamer;
    u64 written = 0;
    const auto outcome = QP::FinishReport(false, world.cache_mutex, world.cache,
        World::Page, World::Offset, world.Obtain(), streamer, query,
        [&] { written = query.value; });
    CHECK(outcome == Outcome::Written);
    CHECK(written == 91);
    CHECK(streamer.accumulation == 91);
    CHECK(query.value.writes == 0);
}

namespace {
// The registration CounterReportAt does under the cache mutex, with the production decision (QP::Supersede).
void RegisterOver(World& w, u32 id) {
    std::scoped_lock lock{w.cache_mutex};
    auto& sub = w.cache[World::Page];
    if (const auto it = sub.find(World::Offset); it != sub.end()) {
        QP::Supersede(w.queries[it->second]);
    }
    sub[World::Offset] = id;
}
} // namespace

TEST_CASE("At-once: a newer fence-marked report rewrites the older one", "[query-publication][sl2]") {
    World w;
    for (const u32 id : {1u, 2u}) {
        w.queries[id].flags |= QueryFlagBits::IsFence;
        w.queries[id].value = id;
        RegisterOver(w, id);
    }
    CHECK(True(w.queries[1].flags & QueryFlagBits::IsRewritten));
    FakeStreamer s;
    CHECK(w.Finish(false, w.queries[1], s) == Outcome::Suppressed);
}

// docs/critical-path-study.md 10.135 Q1-B1: the choice between publishing at once and the queue of a fence is the caller's
// decision, nothing else (CounterReportAt passes it in; it reads no setting).
TEST_CASE("PublishesAtOnce: a report with a fence, final at creation, with the fences not delayed, and nothing else",
          "[query-publication][q1b1]") {
    for (const bool delayed : {false, true}) {
        for (const bool fence : {false, true}) {
            for (const bool final_at_creation : {false, true}) {
                INFO("delayed=" << delayed << " fence=" << fence << " final=" << final_at_creation);
                CHECK(QP::PublishesAtOnce(delayed, fence, final_at_creation) == (!delayed && fence && final_at_creation));
            }
        }
    }
}

TEST_CASE("CountOnEngine: only a report published at once counts, and its fence count follows the fence mark",
          "[query-publication][q1b1]") {
    for (const bool fence : {false, true}) {
        INFO("fence=" << fence);
        const auto counted = QP::CountOnEngine(true, fence);
        CHECK(counted.reports == 1);
        CHECK(counted.fence_reports == (fence ? 1u : 0u));
        const auto queued = QP::CountOnEngine(false, fence); // went to a fence's queue: it ran nowhere yet
        CHECK(queued.reports == 0);
        CHECK(queued.fence_reports == 0);
    }
}

namespace {
struct TestStreamQuery : QueryBase {
    static inline std::atomic<int> live_count{0};
    u64 tag{};

    TestStreamQuery(DAddr addr, u64 value_, u64 tag_)
        : QueryBase(addr, QueryFlagBits::IsFinalValueSynced, value_), tag{tag_} {
        live_count.fetch_add(1, std::memory_order_relaxed);
    }
    ~TestStreamQuery() {
        live_count.fetch_sub(1, std::memory_order_relaxed);
    }
};

class TestSimpleStreamer : public SimpleStreamer<TestStreamQuery> {
public:
    explicit TestSimpleStreamer(size_t id_) : SimpleStreamer<TestStreamQuery>(id_) {}

    size_t WriteCounter(VAddr address, [[maybe_unused]] bool has_timestamp, u32 value,
                        [[maybe_unused]] std::optional<u32> subreport = std::nullopt) override {
        return BuildQuery(address, static_cast<u64>(value), u64{0});
    }

    size_t Build(DAddr addr, u64 value, u64 tag) {
        return BuildQuery(addr, value, tag);
    }

    using SimpleStreamer<TestStreamQuery>::Free;

    TestStreamQuery* Lookup(size_t query_id) {
        return GetQuery(query_id);
    }

    TestStreamQuery& Slot(size_t query_id) {
        return SlotAt(query_id);
    }

    const TestStreamQuery& ConstSlot(size_t query_id) const {
        return SlotAt(query_id);
    }
};
} // namespace

TEST_CASE("SimpleStreamer concurrent BuildQuery/Free and lock-free GetQuery across chunk growth",
          "[query-publication]") {
    TestStreamQuery::live_count.store(0, std::memory_order_relaxed);
    {
        TestSimpleStreamer streamer{0};
        CHECK(streamer.Lookup(0) == nullptr);

        // Single-slot boundary check: slot_count == 1 while chunk 0 has capacity 64.
        const size_t first_id = streamer.Build(0x1000, 77, 1);
        REQUIRE(first_id == 0);
        TestStreamQuery* const first_ptr = streamer.Lookup(first_id);
        REQUIRE(first_ptr != nullptr);
        CHECK(streamer.Lookup(1) == nullptr);
        CHECK(&streamer.Slot(first_id) == first_ptr);
        CHECK(&streamer.ConstSlot(first_id) == first_ptr);
        streamer.Free(first_id);

        constexpr size_t kNumLive = 2200; // crosses chunks of size 64, 128, 256, 512, 1024, 2048
        std::vector<std::atomic<size_t>> live_ids(kNumLive);
        std::vector<std::atomic<TestStreamQuery*>> expected_ptrs(kNumLive);
        for (size_t i = 0; i < kNumLive; ++i) {
            live_ids[i].store(0, std::memory_order_relaxed);
            expected_ptrs[i].store(nullptr, std::memory_order_relaxed);
        }
        std::atomic<size_t> published_live{0};
        std::atomic<bool> consumer_ready{false};
        std::atomic<bool> producer_done{false};
        std::atomic<bool> consumer_ok{true};
        std::atomic<bool> reuse_ok{true};
        std::atomic<size_t> consumer_lookups{0};
        size_t total_allocated_slots = 1; // slot 0 was created above and freed for reuse

        std::thread consumer([&] {
            static constexpr std::array<size_t, 11> kBoundaryIndices{
                0, 63, 64, 191, 192, 447, 448, 959, 960, 1983, 1984};
            auto verify_idx = [&](size_t idx) {
                const size_t id = live_ids[idx].load(std::memory_order_relaxed);
                TestStreamQuery* const expected = expected_ptrs[idx].load(std::memory_order_relaxed);
                TestStreamQuery* const actual = streamer.Lookup(id);
                if (actual == nullptr || actual != expected ||
                    actual->guest_address != static_cast<DAddr>(0x2000 + idx * 16) ||
                    actual->value != static_cast<u64>(idx * 3 + 11) ||
                    actual->tag != static_cast<u64>(idx ^ 0x5A5Au)) {
                    consumer_ok.store(false, std::memory_order_relaxed);
                }
                consumer_lookups.fetch_add(1, std::memory_order_relaxed);
            };
            consumer_ready.store(true, std::memory_order_release);
            bool done = false;
            do {
                done = producer_done.load(std::memory_order_acquire);
                const size_t n = published_live.load(std::memory_order_acquire);
                if (n == 0) {
                    if (!done) {
                        std::this_thread::yield();
                    }
                    continue;
                }
                for (const size_t idx : kBoundaryIndices) {
                    if (idx < n) {
                        verify_idx(idx);
                    }
                }
                const size_t window_start = n > 16 ? n - 16 : 0;
                for (size_t idx = window_start; idx < n; ++idx) {
                    verify_idx(idx);
                }
                if (streamer.Lookup(1000000) != nullptr) {
                    consumer_ok.store(false, std::memory_order_relaxed);
                }
            } while (!done);
        });

        while (!consumer_ready.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }

        for (size_t i = 0; i < kNumLive; ++i) {
            const size_t id = streamer.Build(static_cast<DAddr>(0x2000 + i * 16),
                                             static_cast<u64>(i * 3 + 11),
                                             static_cast<u64>(i ^ 0x5A5Au));
            if (id >= total_allocated_slots) {
                total_allocated_slots = id + 1;
            }
            TestStreamQuery* const ptr = streamer.Lookup(id);
            if (ptr == nullptr || (i == 0 && (id != first_id || ptr != first_ptr))) {
                reuse_ok.store(false, std::memory_order_relaxed);
            }
            live_ids[i].store(id, std::memory_order_relaxed);
            expected_ptrs[i].store(ptr, std::memory_order_relaxed);
            published_live.store(i + 1, std::memory_order_release);

            if ((i & 3u) == 0) {
                const size_t scratch = streamer.Build(0x9000 + i, 0xCAFE0000ULL + i, i);
                if (scratch >= total_allocated_slots) {
                    total_allocated_slots = scratch + 1;
                }
                TestStreamQuery* const scratch_ptr = streamer.Lookup(scratch);
                if (scratch_ptr == nullptr || scratch_ptr->value != 0xCAFE0000ULL + i) {
                    reuse_ok.store(false, std::memory_order_relaxed);
                }
                streamer.Free(scratch);

                // Next Build must pop and reconstruct the just-freed slot in place.
                const size_t reused = streamer.Build(0xA000 + i, 0xBEEF0000ULL + i, i + 1);
                TestStreamQuery* const reused_ptr = streamer.Lookup(reused);
                if (reused != scratch || reused_ptr != scratch_ptr ||
                    reused_ptr->value != 0xBEEF0000ULL + i) {
                    reuse_ok.store(false, std::memory_order_relaxed);
                }
                streamer.Free(reused);
            }
            if ((i & 63u) == 63u) {
                std::this_thread::yield();
            }
        }
        producer_done.store(true, std::memory_order_release);
        consumer.join();

        REQUIRE(consumer_ok.load());
        REQUIRE(reuse_ok.load());
        CHECK(consumer_lookups.load() > 0);
        CHECK(total_allocated_slots >= kNumLive);
        CHECK(streamer.Lookup(total_allocated_slots) == nullptr);
        CHECK(streamer.Lookup(total_allocated_slots + 64) == nullptr);

        for (size_t i = 0; i < kNumLive; ++i) {
            const size_t id = live_ids[i].load(std::memory_order_relaxed);
            TestStreamQuery* const expected = expected_ptrs[i].load(std::memory_order_relaxed);
            TestStreamQuery* const actual = streamer.Lookup(id);
            REQUIRE(actual == expected);
            CHECK(&streamer.Slot(id) == expected);
            CHECK(&streamer.ConstSlot(id) == expected);
            CHECK(actual->guest_address == static_cast<DAddr>(0x2000 + i * 16));
            CHECK(actual->value == static_cast<u64>(i * 3 + 11));
            CHECK(actual->tag == static_cast<u64>(i ^ 0x5A5Au));
        }
    }
    CHECK(TestStreamQuery::live_count.load() == 0);
}

TEST_CASE("Long report (16 B) overlap coverage including +4, +8 timestamp, and cross-page boundary",
          "[query-publication]") {
    static_assert(QP::kShortReportBytes == 4);
    static_assert(QP::kLongReportBytes == 16);
    CHECK(QP::ReportByteSize(false) == 4);
    CHECK(QP::ReportByteSize(true) == 16);

    constexpr u64 kBase = 0x1000;
    // Short 4B report covers [0x1000, 0x1004) only.
    CHECK_FALSE(QP::ReportOverlaps(kBase, false, kBase - 4, kBase));
    CHECK(QP::ReportOverlaps(kBase, false, kBase, kBase + 4));
    CHECK_FALSE(QP::ReportOverlaps(kBase, false, kBase + 4, kBase + 8));
    CHECK_FALSE(QP::ReportOverlaps(kBase, false, kBase + 8, kBase + 12));
    CHECK_FALSE(QP::ReportOverlaps(kBase, false, kBase + 12, kBase + 16));
    CHECK_FALSE(QP::ReportOverlaps(kBase, false, kBase + 16, kBase + 20));

    // Long 16B report covers value [+0..+8) and timestamp [+8..+16).
    CHECK_FALSE(QP::ReportOverlaps(kBase, true, kBase - 4, kBase));
    CHECK(QP::ReportOverlaps(kBase, true, kBase, kBase + 4));
    CHECK(QP::ReportOverlaps(kBase, true, kBase + 4, kBase + 8));
    CHECK(QP::ReportOverlaps(kBase, true, kBase + 8, kBase + 12));
    CHECK(QP::ReportOverlaps(kBase, true, kBase + 12, kBase + 16));
    CHECK_FALSE(QP::ReportOverlaps(kBase, true, kBase + 16, kBase + 20));

    // Cross-page boundary: 16B report starting at 0x1FF8 (page 1) spills into [0x2000, 0x2008).
    constexpr u64 kPageBits = 12;
    const auto [first_page, last_page] = QP::CachePageRange(0x2000, 8, kPageBits);
    CHECK(first_page == 1);
    CHECK(last_page == 2);
    CHECK(QP::ReportOverlaps(0x1FF8, true, 0x2000, 0x2008));
    CHECK_FALSE(QP::ReportOverlaps(0x1FF8, false, 0x2000, 0x2008));

    // Step-back window boundaries: 0x1FFF + 16 == 0x200F, so 0x200E reaches page 1 and 0x200F does not.
    CHECK(QP::CachePageRange(0x200E, 1, kPageBits) == std::pair<u64, u64>{1, 2});
    CHECK(QP::CachePageRange(0x200F, 1, kPageBits) == std::pair<u64, u64>{2, 2});
    // Near zero (no unsigned underflow) and exact page end (does not spill to next page).
    CHECK(QP::CachePageRange(0, 4, kPageBits) == std::pair<u64, u64>{0, 0});
    CHECK(QP::CachePageRange(8, 4, kPageBits) == std::pair<u64, u64>{0, 0});
    CHECK(QP::CachePageRange(0x1FFC, 4, kPageBits) == std::pair<u64, u64>{1, 1});
}

TEST_CASE("SemiFlushQueryDirty preserves FrontWake latch notification and fence-phase timestamps",
          "[query-publication]") {
    // 1. Short non-fence final report: semi-flush emits complete publication effects once (including
    //    lighting a suspended AcquireEqual channel's FrontWake latch so advancing RAM to N+1 before
    //    the channel polls does not hang it), marks IsGuestSynced, and skips later deferred write.
    {
        World w;
        FakeStreamer s;
        auto& q = w.queries[1];
        q.flags = Final | QueryFlagBits::IsHostManaged;
        q.value = 77ULL;
        w.Register(1);

        constexpr u64 kDevice = 0x3000'0100ULL;
        const int owner_token = 0;
        FrontWake::SuspendedWords words;
        REQUIRE(words.Add(&owner_token, kDevice, 77U, FrontWake::SuspendedWords::OpEqual));

        u32 guest_ram = 0;
        int short_writes = 0;
        int latch_notifies = 0;

        auto write_short = [&](u32 v) -> bool {
            ++short_writes;
            guest_ram = v;
            if (words.OnWrite(kDevice, v)) {
                ++latch_notifies;
            }
            return true;
        };

        CHECK_FALSE(QP::TrySemiFlushReport(q, write_short));
        CHECK(short_writes == 1);
        CHECK(latch_notifies == 1);
        CHECK(guest_ram == 77U);
        CHECK(True(q.flags & QueryFlagBits::IsGuestSynced));

        // Counter advances to N+1 in RAM before the suspended channel polls (equality in RAM is now false).
        guest_ram = 78U;
        CHECK_FALSE(words.OnWrite(kDevice, 78U));

        // The latch lit by the semi-flush stays lit, resuming the suspended channel.
        u64 lit_pos = 0;
        CHECK(words.TakeLit(&owner_token, lit_pos));
        CHECK(lit_pos == FrontWake::SuspendedWords::UnknownPosition);

        // Second semi-flush is a no-op (no duplicate write or wake).
        CHECK_FALSE(QP::TrySemiFlushReport(q, write_short));
        CHECK(short_writes == 1);
        CHECK(latch_notifies == 1);

        // Deferred fence publication runs later: must not re-write or re-notify and must report Written.
        int deferred_writes = 0;
        const auto outcome = QP::FinishReport(
            false, w.cache_mutex, w.cache, World::Page, World::Offset, w.Obtain(), s, q, [&] {
                ++deferred_writes;
                guest_ram = static_cast<u32>(q.value);
                (void)words.OnWrite(kDevice, static_cast<u32>(q.value));
            });
        CHECK(outcome == Outcome::Written);
        CHECK(deferred_writes == 0);
        CHECK(guest_ram == 78U);
        CHECK(s.accumulation == 77ULL);
        CHECK_FALSE(words.TakeLit(&owner_token, lit_pos));
        words.Remove(&owner_token);
    }

    // 2. Long report (HasTimestamp), even if IsFinalValueSynced is already set: must NOT publish
    //    prematurely or sample a pre-fence timestamp; TrySemiFlushReport requests host sync so
    //    FinishReport publishes at fence-completion phase once with timestamp, value, and latch wake.
    {
        World w;
        FakeStreamer s;
        auto& q = w.queries[1];
        q.flags = Final | QueryFlagBits::HasTimestamp | QueryFlagBits::IsHostManaged;
        q.value = 0x0000'0000'0000'002AULL; // low word = 42
        w.Register(1);

        constexpr u64 kDevice = 0x3000'0200ULL;
        const int owner_token = 0;
        FrontWake::SuspendedWords words;
        REQUIRE(words.Add(&owner_token, kDevice, 42U, FrontWake::SuspendedWords::OpEqual));

        u64 guest_value = 0;
        u64 guest_timestamp = 0;
        u64 current_tick = 1000; // pre-fence tick: must NOT be published
        int short_writes = 0;
        int deferred_writes = 0;
        std::vector<std::string> write_steps;

        CHECK(QP::TrySemiFlushReport(q, [&](u32) {
            ++short_writes;
            return true;
        }));
        CHECK(short_writes == 0);
        CHECK(guest_timestamp == 0);
        CHECK(guest_value == 0);
        CHECK(False(q.flags & QueryFlagBits::IsGuestSynced));
        u64 lit_pos = 0;
        CHECK_FALSE(words.TakeLit(&owner_token, lit_pos));

        // RequestGuestHostSync advances the fence; FinishReport executes at fence-completion tick 5000.
        current_tick = 5000;
        const auto outcome = QP::FinishReport(
            false, w.cache_mutex, w.cache, World::Page, World::Offset, w.Obtain(), s, q, [&] {
                ++deferred_writes;
                guest_timestamp = current_tick;
                write_steps.emplace_back("timestamp");
                guest_value = q.value;
                write_steps.emplace_back("value");
                (void)words.OnWrite(kDevice, static_cast<u32>(q.value));
            });
        CHECK(outcome == Outcome::Written);
        CHECK(deferred_writes == 1);
        CHECK(write_steps == std::vector<std::string>{"timestamp", "value"});
        CHECK(guest_timestamp == 5000);
        CHECK(guest_value == 42ULL);
        CHECK(True(q.flags & QueryFlagBits::IsGuestSynced));

        // Counter advances to 43 before poll: latch lit at fence completion still wakes the channel.
        guest_value = 43ULL;
        CHECK_FALSE(words.OnWrite(kDevice, 43U));
        CHECK(words.TakeLit(&owner_token, lit_pos));

        // Subsequent FlushRegion sees IsGuestSynced and requests no sync.
        CHECK_FALSE(QP::TrySemiFlushReport(q, [&](u32) {
            ++short_writes;
            return true;
        }));
        CHECK(short_writes == 0);
        words.Remove(&owner_token);
    }

    // 3. Short fence-gated report (IsFence, e.g. delayed fence payload with IsFinalValueSynced):
    //    must wait for RequestGuestHostSync rather than releasing the fence prematurely.
    {
        World w;
        FakeStreamer s;
        auto& q = w.queries[1];
        q.flags = Final | QueryFlagBits::IsFence;
        q.value = 99ULL;
        w.Register(1);

        constexpr u64 kDevice = 0x3000'0300ULL;
        const int owner_token = 0;
        FrontWake::SuspendedWords words;
        REQUIRE(words.Add(&owner_token, kDevice, 99U, FrontWake::SuspendedWords::OpEqual));

        int short_writes = 0;
        CHECK(QP::TrySemiFlushReport(q, [&](u32) {
            ++short_writes;
            return true;
        }));
        CHECK(short_writes == 0);
        CHECK(False(q.flags & QueryFlagBits::IsGuestSynced));

        u32 guest_ram = 0;
        int deferred_writes = 0;
        const auto outcome = QP::FinishReport(
            false, w.cache_mutex, w.cache, World::Page, World::Offset, w.Obtain(), s, q, [&] {
                ++deferred_writes;
                guest_ram = static_cast<u32>(q.value);
                (void)words.OnWrite(kDevice, guest_ram);
            });
        CHECK(outcome == Outcome::Written);
        CHECK(deferred_writes == 1);
        CHECK(guest_ram == 99U);
        guest_ram = 100U;
        u64 lit_pos = 0;
        CHECK(words.TakeLit(&owner_token, lit_pos));
        words.Remove(&owner_token);
    }

    // 4. Failed short write (unmapped pointer): does not mark IsGuestSynced.
    {
        FakeQuery q;
        q.flags = Final | QueryFlagBits::IsHostManaged;
        q.value = 42;
        CHECK_FALSE(QP::TrySemiFlushReport(q, [](u32) { return false; }));
        CHECK(False(q.flags & QueryFlagBits::IsGuestSynced));
    }

    // 5. Invalidated or rewritten reports write nothing and request no host sync (even with HasTimestamp/IsFence).
    for (const auto bit : {QueryFlagBits::IsInvalidated, QueryFlagBits::IsRewritten}) {
        FakeQuery q;
        q.flags = Final | QueryFlagBits::HasTimestamp | QueryFlagBits::IsFence |
                  QueryFlagBits::IsHostManaged | bit;
        q.value = 55;
        int writes = 0;
        CHECK_FALSE(QP::TrySemiFlushReport(q, [&](u32) {
            ++writes;
            return true;
        }));
        CHECK(writes == 0);
        CHECK(False(q.flags & QueryFlagBits::IsGuestSynced));
    }

    // 6. Non-final host-managed report requires RequestGuestHostSync(); non-host-managed non-final does not.
    {
        FakeQuery host_q;
        host_q.flags = QueryFlagBits::IsHostManaged;
        int writes = 0;
        CHECK(QP::TrySemiFlushReport(host_q, [&](u32) {
            ++writes;
            return true;
        }));
        CHECK(writes == 0);

        FakeQuery guest_q;
        guest_q.flags = QueryFlagBits{};
        CHECK_FALSE(QP::TrySemiFlushReport(guest_q, [&](u32) {
            ++writes;
            return true;
        }));
        CHECK(writes == 0);
    }
}

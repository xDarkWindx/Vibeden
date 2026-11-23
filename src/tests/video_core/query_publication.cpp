// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// 7.5.13: the publication sections of the query cache (video_core/query_cache/query_publication.h, the code
// QueryCacheBase::CounterReport runs) and the atomic QueryBase::flags. The hook is a test-only type parameter;
// the production instantiation uses the empty NoHook.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/query_cache/query_base.h"
#include "video_core/front_wake.h"
#include "video_core/query_cache/query_publication.h"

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

// SL-2 (release_landing=fenced): a fence-marked report is its own fence operation and is never skipped for a newer one.
namespace {
constexpr u64 Word = (World::Page << 12) | World::Offset; // the device word of World's address (4 KiB pages here)

// The registration CounterReportAt does under the cache mutex, with the production decision (QP::Supersede).
void RegisterOver(World& w, QP::InOrderReports<u32>& in_order, u32 id, bool fenced) {
    std::scoped_lock lock{w.cache_mutex};
    auto& sub = w.cache[World::Page];
    if (const auto it = sub.find(World::Offset); it != sub.end()) {
        QP::Supersede(w.queries[it->second], it->second, Word, fenced, in_order, w.Obtain());
    }
    sub[World::Offset] = id;
}
} // namespace

TEST_CASE("Fenced: two fence-marked reports to one address both land in order, and the first one lights its waiter",
          "[query-publication][sl2]") {
    namespace FW = VideoCommon::FrontWake;
    World w;
    QP::InOrderReports<u32> in_order;
    FW::SuspendedWords words;
    int channel = 0;
    REQUIRE(words.Add(&channel, Word, 1, FW::SuspendedWords::OpEqual)); // a channel waits for == 1
    for (const u32 id : {1u, 2u}) {
        w.queries[id].flags |= QueryFlagBits::IsFence;
        w.queries[id].value = id; // R1 releases 1, R2 releases 2
        RegisterOver(w, in_order, id, true);
    }
    CHECK_FALSE(True(w.queries[1].flags & QueryFlagBits::IsRewritten));
    CHECK(in_order.Size() == 1);
    // The fences run in order; each landing is published and lights the latch it meets (PublishLandedReport).
    std::vector<u64> landed;
    for (const u32 id : {1u, 2u}) {
        FakeStreamer s;
        FakeQuery& q = w.queries[id];
        const auto outcome = QP::FinishReport(false, w.cache_mutex, w.cache, World::Page, World::Offset, w.Obtain(), s, q,
                                              [&] {
                                                  w.memory = q.value;
                                                  landed.push_back(q.value);
                                                  (void)words.OnWrite(Word, static_cast<u32>(q.value));
                                              });
        CHECK(outcome == Outcome::Written);
        std::scoped_lock lock{w.cache_mutex};
        in_order.Remove(id); // UnregisterPending
    }
    CHECK(landed == std::vector<u64>{1, 2});
    CHECK(w.memory == 2);
    CHECK(in_order.Empty());
    std::uint64_t position = 0;
    CHECK(words.TakeLit(&channel, position)); // the word now holds 2, but 1 landed: the waiter goes on
}

TEST_CASE("Fenced: a write out of fence order reaches the fence-marked reports kept at the word",
          "[query-publication][sl2]") {
    for (const bool invalidate : {false, true}) {
        World w;
        QP::InOrderReports<u32> in_order;
        for (const u32 id : {1u, 2u}) {
            w.queries[id].flags |= QueryFlagBits::IsFence;
            w.queries[id].value = id;
            RegisterOver(w, in_order, id, true);
        }
        if (invalidate) {
            // InvalidateRegion: the map's report (R2) and, through InvalidateInOrder, the kept one (R1).
            std::scoped_lock lock{w.cache_mutex};
            w.queries[w.cache[World::Page][World::Offset]].flags |= QueryFlagBits::IsInvalidated;
            w.cache[World::Page].erase(World::Offset);
            QP::OutOfOrder(Word, 4, QueryFlagBits::IsInvalidated, in_order, w.Obtain());
        } else {
            // A report that is not fence-marked registers over them (it lands out of fence order).
            w.queries[3].value = 3;
            RegisterOver(w, in_order, 3, false);
        }
        CHECK(in_order.Empty());
        for (const u32 id : {1u, 2u}) {
            FakeStreamer s;
            const Outcome outcome = w.Finish(false, w.queries[id], s);
            CHECK(outcome == (invalidate ? Outcome::Invalidated : Outcome::Suppressed));
        }
        CHECK(w.write_order.empty());
    }
    // Another word in the kept list is not touched.
    World w;
    QP::InOrderReports<u32> in_order;
    in_order.Add(Word + 4, 5);
    QP::OutOfOrder(Word, 4, QueryFlagBits::IsInvalidated, in_order, w.Obtain());
    CHECK(in_order.Size() == 1);
    CHECK_FALSE(True(w.queries[5].flags & QueryFlagBits::IsInvalidated));
}

TEST_CASE("At-once: a newer fence-marked report still rewrites the older one", "[query-publication][sl2]") {
    World w;
    QP::InOrderReports<u32> in_order;
    for (const u32 id : {1u, 2u}) {
        w.queries[id].flags |= QueryFlagBits::IsFence;
        w.queries[id].value = id;
        RegisterOver(w, in_order, id, false);
    }
    CHECK(True(w.queries[1].flags & QueryFlagBits::IsRewritten));
    CHECK(in_order.Empty());
    FakeStreamer s;
    CHECK(w.Finish(false, w.queries[1], s) == Outcome::Suppressed);
}

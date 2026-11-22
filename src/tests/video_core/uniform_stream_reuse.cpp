// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.30 item 1 (BC-U1): video_core/buffer_cache/uniform_stream_reuse.h. Run by
// tools/frame-stats-harness and its uniform-stream-reuse-mutants.py.

#include <array>
#include <barrier>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
// The intrusive list's splice checks use the source only in debug builds.
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include "video_core/buffer_cache/memory_tracker_base.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
#include "video_core/buffer_cache/uniform_stream_reuse.h"
#include "video_core/render_thread.h"

namespace {
namespace U = VideoCommon::UniformStreamReuse;

struct Ref {
    std::uint32_t id{};
};
using T = U::Table<Ref>;

std::vector<std::uint8_t> Bytes(std::uint8_t fill, std::uint32_t size) {
    return std::vector<std::uint8_t>(size, fill);
}

// One bind as the buffer cache does it: find, and on a miss copy into the entry and commit.
struct Bind {
    U::Table<Ref>::Verdict::Kind kind;
    std::uint32_t ref_id;
};
Bind DoBind(T& table, std::size_t stage, std::uint32_t slot, std::uint64_t address, const std::vector<std::uint8_t>& bytes,
            std::uint64_t epoch, std::uint32_t& next_ref) {
    const auto verdict = table.Find(stage, slot, address, static_cast<std::uint32_t>(bytes.size()), epoch, bytes.data());
    using Kind = T::Verdict::Kind;
    if (verdict.kind == Kind::Hit) {
        return {Kind::Hit, verdict.copy->ref.id};
    }
    if (verdict.kind == Kind::Miss) {
        std::memcpy(verdict.fill->data, bytes.data(), bytes.size());
        table.Commit(*verdict.fill, Ref{next_ref}, address, static_cast<std::uint32_t>(bytes.size()), epoch);
        return {Kind::Miss, next_ref++};
    }
    return {Kind::Direct, 0};
}
} // namespace

TEST_CASE("uniform stream reuse: the same bytes in the same epoch hit; a changed byte, size, address or epoch miss",
          "[uniform-stream-reuse]") {
    T table;
    std::uint32_t next = 1;
    const auto a = Bytes(7, 64);
    CHECK(DoBind(table, 1, 2, 0x1000, a, 10, next).kind == T::Verdict::Kind::Miss);
    const Bind hit = DoBind(table, 1, 2, 0x1000, a, 10, next);
    CHECK(hit.kind == T::Verdict::Kind::Hit);
    CHECK(hit.ref_id == 1); // the first copy's reference
    auto changed = a;
    changed[63] ^= 1;
    CHECK(DoBind(table, 1, 2, 0x1000, changed, 10, next).kind == T::Verdict::Kind::Miss);
    CHECK(DoBind(table, 1, 2, 0x1000, changed, 10, next).kind == T::Verdict::Kind::Hit);
    // The epoch moved: the stream region of the old copy may be recycled, so no hit.
    CHECK(DoBind(table, 1, 2, 0x1000, changed, 11, next).kind == T::Verdict::Kind::Miss);
    CHECK(DoBind(table, 1, 2, 0x1000, changed, 11, next).kind == T::Verdict::Kind::Hit);
    // An older epoch does not match either (a copy is for its own tick only).
    CHECK(DoBind(table, 1, 2, 0x1000, changed, 10, next).kind == T::Verdict::Kind::Miss);
    // Another address with the same bytes, another size with the same prefix.
    T other;
    next = 1;
    CHECK(DoBind(other, 0, 0, 0x2000, a, 5, next).kind == T::Verdict::Kind::Miss);
    CHECK(DoBind(other, 0, 0, 0x2040, a, 5, next).kind == T::Verdict::Kind::Miss);
    CHECK(DoBind(other, 0, 0, 0x2000, Bytes(7, 48), 5, next).kind == T::Verdict::Kind::Miss);
}

TEST_CASE("uniform stream reuse: a copy displaced from its private entry is found again by address and size (2-way)",
          "[uniform-stream-reuse]") {
    T table;
    std::uint32_t next = 1;
    const auto a = Bytes(1, 32);
    const auto b = Bytes(2, 32);
    CHECK(DoBind(table, 0, 0, 0x1000, a, 4, next).kind == T::Verdict::Kind::Miss); // ref 1
    CHECK(DoBind(table, 0, 0, 0x1100, b, 4, next).kind == T::Verdict::Kind::Miss); // ref 2 replaces the private entry
    const Bind again = DoBind(table, 0, 0, 0x1000, a, 4, next);
    CHECK(again.kind == T::Verdict::Kind::Hit);
    CHECK(again.ref_id == 1);
    // The private one is the last stored: both still hit alternately.
    const Bind second = DoBind(table, 0, 0, 0x1100, b, 4, next);
    CHECK(second.kind == T::Verdict::Kind::Hit);
    CHECK(second.ref_id == 2);
    // A bind of another (stage, slot) of the same address and bytes hits the shared copy by address.
    const Bind shared = DoBind(table, 3, 5, 0x1000, a, 4, next);
    CHECK(shared.kind == T::Verdict::Kind::Hit);
    CHECK(shared.ref_id == 1);
    // A displaced copy from an older epoch is not kept.
    CHECK(DoBind(table, 0, 0, 0x1000, a, 5, next).kind == T::Verdict::Kind::Miss);
}

TEST_CASE("uniform stream reuse: eight misses in a row bypass the table for 64 binds, then it is evaluated again",
          "[uniform-stream-reuse]") {
    T table;
    std::uint32_t next = 1;
    for (std::uint32_t i = 0; i < U::MissStreakLimit; ++i) {
        CHECK(DoBind(table, 2, 3, 0x5000, Bytes(static_cast<std::uint8_t>(i), 16), 1, next).kind ==
              T::Verdict::Kind::Miss);
    }
    // Bypassed: even bytes that would hit go direct.
    const auto same = Bytes(99, 16);
    for (std::uint32_t i = 0; i < U::BypassBinds; ++i) {
        INFO("bypassed bind " << i);
        CHECK(DoBind(table, 2, 3, 0x5000, same, 1, next).kind == T::Verdict::Kind::Direct);
    }
    // Another slot is not bypassed meanwhile.
    CHECK(DoBind(table, 2, 4, 0x5000, same, 1, next).kind == T::Verdict::Kind::Miss);
    // After the bypass: evaluated again from a clean streak.
    CHECK(DoBind(table, 2, 3, 0x5000, same, 1, next).kind == T::Verdict::Kind::Miss);
    CHECK(DoBind(table, 2, 3, 0x5000, same, 1, next).kind == T::Verdict::Kind::Hit);
    // A hit clears the streak: the first miss and six more, a hit, six more misses do not bypass.
    T streak;
    next = 1;
    const auto fixed = Bytes(9, 8);
    CHECK(DoBind(streak, 0, 1, 0x100, fixed, 1, next).kind == T::Verdict::Kind::Miss);
    for (std::uint32_t round = 0; round < 3; ++round) {
        for (std::uint32_t i = 0; i < U::MissStreakLimit - 2; ++i) {
            CHECK(DoBind(streak, 0, 1, 0x1000 + (round * 16 + i) * 0x40, Bytes(static_cast<std::uint8_t>(100 + i), 8), 1, next).kind ==
                  T::Verdict::Kind::Miss);
        }
        CHECK(DoBind(streak, 0, 1, 0x100, fixed, 1, next).kind == T::Verdict::Kind::Hit);
    }
}

TEST_CASE("uniform stream reuse: sizes the table does not take and out-of-range slots", "[uniform-stream-reuse]") {
    T table;
    std::uint32_t next = 1;
    CHECK(DoBind(table, 0, 0, 0x1000, Bytes(1, U::MaxBytes), 1, next).kind == T::Verdict::Kind::Miss);
    CHECK(DoBind(table, 0, 0, 0x1000, Bytes(1, U::MaxBytes), 1, next).kind == T::Verdict::Kind::Hit);
    CHECK(DoBind(table, 0, 0, 0x1000, Bytes(1, U::MaxBytes + 4), 1, next).kind == T::Verdict::Kind::Direct);
    CHECK(DoBind(table, 0, 0, 0x1000, Bytes(1, 0), 1, next).kind == T::Verdict::Kind::Direct);
    CHECK(DoBind(table, U::NumStages, 0, 0x1000, Bytes(1, 16), 1, next).kind == T::Verdict::Kind::Direct);
    CHECK(DoBind(table, 0, U::NumSlots, 0x1000, Bytes(1, 16), 1, next).kind == T::Verdict::Kind::Direct);
    // Nothing empties the table: an entry answers only for its own tick.
    CHECK(DoBind(table, 0, 0, 0x1000, Bytes(1, U::MaxBytes), 2, next).kind == T::Verdict::Kind::Miss);
}

TEST_CASE("uniform stream reuse: the hit is decided by the bytes, so a reused ref is never of other bytes (verify's rule)",
          "[uniform-stream-reuse]") {
    // Random binds against a model that keeps, per epoch, the ref bound for each (address, bytes): a hit must name the ref
    // whose copy equals the bytes asked for.
    T table;
    std::uint32_t next = 1;
    std::vector<std::vector<std::uint8_t>> by_ref(1);
    std::uint64_t state = 12345;
    const auto random = [&state] {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::uint32_t>(state >> 33);
    };
    std::uint64_t hits = 0;
    for (int i = 0; i < 20000; ++i) {
        const std::uint64_t epoch = 1 + random() % 4;
        const std::size_t stage = random() % U::NumStages;
        const std::uint32_t slot = random() % U::NumSlots;
        const std::uint64_t address = 0x1000 + (random() % 6) * 0x40;
        const std::uint32_t size = 16 * (1 + random() % 3);
        const auto bytes = Bytes(static_cast<std::uint8_t>(random() % 3), size);
        const std::uint32_t before = next;
        const Bind bind = DoBind(table, stage, slot, address, bytes, epoch, next);
        if (bind.kind == T::Verdict::Kind::Miss) {
            REQUIRE(bind.ref_id == before);
            by_ref.resize(next);
            by_ref[bind.ref_id] = bytes;
        } else if (bind.kind == T::Verdict::Kind::Hit) {
            ++hits;
            REQUIRE(bind.ref_id < by_ref.size());
            REQUIRE(by_ref[bind.ref_id] == bytes);
        }
    }
    CHECK(hits > 500);
}

TEST_CASE("uniform stream reuse counters: taken per window and the line says them per second", "[uniform-stream-reuse]") {
    U::Counters counters;
    counters.hits = 30;
    counters.misses = 10;
    counters.direct_skips = 4;
    counters.bytes_saved = 2000;
    counters.verify_mismatches = 1;
    const U::Totals t = U::Take(counters);
    CHECK(t.hits == 30);
    CHECK(t.misses == 10);
    CHECK(t.direct_skips == 4);
    CHECK(t.bytes_saved == 2000);
    CHECK(t.verify_mismatches == 1);
    CHECK(U::Take(counters).hits == 0);
    CHECK(U::Format(t, 2.0, U::Mode::On) ==
          "Uniform stream reuse (BC-U1, draw-path-plan 32.30): uniform_stream_reuse=on; hits 15/s, misses 5/s, bound "
          "directly 2/s, bytes saved 1000/s; verify mismatches (must be 0) 1 in the window");
    CHECK(U::Format(t, 2.0, U::Mode::Verify).find("uniform_stream_reuse=verify") != std::string::npos);
}

namespace {
struct CachePageSink {
    void UpdatePagesCachedCount(DAddr, std::size_t, s32) {}
    void UpdatePagesCachedBatch(std::span<const std::pair<DAddr, std::size_t>>, s32) {}
};

using KeepTable = U::UniformKeepTable<Ref>;
using KeepVerdict = KeepTable::Verdict;

struct KeepFixture {
    static constexpr DAddr Address = (u64{4} << 20) - 16;
    static constexpr u32 Size = 32;
    CachePageSink sink;
    VideoCommon::MemoryTrackerBase<CachePageSink> tracker{sink};
    KeepTable table;

    KeepFixture() {
        tracker.UnmarkRegionAsCpuModified(Address, Size); // a tracked range spanning two managers
    }

    KeepVerdict Lookup(u64 epoch) {
        u64 sum{};
        const bool tracked = !tracker.IsRegionCpuModified(Address, Size);
        const bool has_sum = tracked && tracker.DirtyGenerationSum(Address, Size, sum);
        const auto result = table.Lookup(0, 0, Address, Size, epoch, tracked, has_sum, sum);
        if (result != KeepVerdict::Provable) {
            table.At(0, 0) = {Ref{1}, epoch, Address, sum, 0, Size, tracked, has_sum};
        }
        return result;
    }
};
}

TEST_CASE("uniform keep requires matching tracking, range, generation and tick", "[uniform-stream-reuse]") {
    KeepTable table;
    table.At(0, 0) = {Ref{2}, 3, 0x1000, 91, 0, 8, true, true};
    CHECK(table.Lookup(0, 0, 0x1000, 8, 3, true, true, 91) == KeepVerdict::Provable);
    CHECK(table.Lookup(0, 0, 0x1000, 8, 3, false, true, 91) == KeepVerdict::Untracked);
    CHECK(table.Lookup(0, 0, 0x1000, 8, 3, true, false, 91) == KeepVerdict::Untracked);
    CHECK(table.Lookup(0, 0, 0x1004, 8, 3, true, true, 91) == KeepVerdict::Range);
    CHECK(table.Lookup(0, 0, 0x1000, 4, 3, true, true, 91) == KeepVerdict::Range);
    CHECK(table.Lookup(0, 0, 0x1000, 8, 3, true, true, 92) == KeepVerdict::Generation);
    table.At(0, 0).tracked = false;
    CHECK(table.Lookup(0, 0, 0x1000, 8, 3, true, true, 91) == KeepVerdict::Untracked);
}

TEST_CASE("uniform keep bypasses dirty tracking for 64 binds after eight misses", "[uniform-stream-reuse]") {
    KeepTable table;
    for (unsigned i = 0; i < U::MissStreakLimit; ++i) {
        REQUIRE(table.CheckBinding(0, 0, 8));
        CHECK(table.Lookup(0, 0, 0x1000, 8, 3, false, false, 0) == KeepVerdict::Untracked);
    }
    for (unsigned i = 0; i < U::BypassBinds; ++i) {
        CHECK_FALSE(table.CheckBinding(0, 0, 8));
        CHECK(table.CheckBinding(0, 1, 8));
    }
    CHECK(table.CheckBinding(0, 0, 8));
}

TEST_CASE("uniform keep sees writes bypassing CPU dirty bits in both tracked managers", "[uniform-stream-reuse]") {
    struct Write {
        const char* path;
        DAddr address;
        u64 size;
    };
    constexpr auto address = KeepFixture::Address;
    constexpr std::array writes{
        Write{"InlineMemory", address, 4},
        Write{"CachedWriteMemory upload", address + 3, 5},
        Write{"DownloadMemory", address + 8, 10},
        Write{"ClearBuffer", address + 16, 4},
        Write{"CopyBuffer", address + 12, 12},
        Write{"texture buffer download at a fence", address + 20, 5},
        Write{"MaxwellDMA remap_const", address + 15, 2},
    };
    for (const auto& write : writes) {
        DYNAMIC_SECTION(write.path) {
            KeepFixture cache;
            REQUIRE(cache.Lookup(1) == KeepVerdict::Range);
            REQUIRE(cache.Lookup(1) == KeepVerdict::Provable);
            cache.tracker.RaiseDirtyGenerationRange(write.address, write.size);
            CHECK_FALSE(cache.tracker.IsRegionCpuModified(KeepFixture::Address, KeepFixture::Size));
            CHECK(cache.Lookup(1) == KeepVerdict::Generation);
            CHECK(cache.Lookup(1) == KeepVerdict::Provable);
        }
    }
}

TEST_CASE("uniform keep notices cached CB data after flush and cap advancement", "[uniform-stream-reuse]") {
    KeepFixture cache;
    VideoCommon::RenderThread::CappedTicks ticks;
    ticks.Arm(10);
    REQUIRE(cache.Lookup(ticks.Cap()) == KeepVerdict::Range);
    cache.tracker.CachedCpuWrite(KeepFixture::Address, KeepFixture::Size);
    cache.tracker.FlushCachedWrites();
    CHECK(cache.Lookup(ticks.Cap()) == KeepVerdict::Untracked);
    cache.tracker.UnmarkRegionAsCpuModified(KeepFixture::Address, KeepFixture::Size);
    REQUIRE(cache.Lookup(ticks.Cap()) == KeepVerdict::Range);
    REQUIRE(cache.Lookup(ticks.Cap()) == KeepVerdict::Provable);
    ticks.Publish(11);
    CHECK(cache.Lookup(ticks.Cap()) == KeepVerdict::Tick);
}

TEST_CASE("uniform keep serializes generation checks with fences and direct DMA writes", "[uniform-stream-reuse]") {
    KeepFixture cache;
    std::mutex buffer_cache_mutex;
    std::barrier start{2};
    bool correct = true;
    unsigned version = 0;
    constexpr unsigned iterations = 128;
    REQUIRE(cache.Lookup(1) == KeepVerdict::Range);
    std::thread binder([&] {
        start.arrive_and_wait();
        unsigned last_seen = 0;
        do {
            {
                std::scoped_lock lock{buffer_cache_mutex};
                const auto expected = last_seen == version ? KeepVerdict::Provable : KeepVerdict::Generation;
                correct &= cache.Lookup(1) == expected;
                correct &= cache.Lookup(1) == KeepVerdict::Provable;
                last_seen = version;
            }
            std::this_thread::yield();
        } while (last_seen != iterations);
    });
    std::thread writer([&] {
        start.arrive_and_wait();
        for (unsigned i = 0; i < iterations; ++i) {
            {
                std::scoped_lock lock{buffer_cache_mutex};
                cache.tracker.RaiseDirtyGenerationRange(KeepFixture::Address + (i % 2) * 20, 1);
                ++version;
            }
            std::this_thread::yield();
        }
    });
    binder.join();
    writer.join();
    CHECK(correct);
}

TEST_CASE("uniform keep verifies RAM hashes and reports mismatches", "[uniform-stream-reuse]") {
    U::KeepCounters counters;
    CHECK(U::VerifyKeepHash(333, 333, counters));
    CHECK_FALSE(U::VerifyKeepHash(333, 334, counters));
    counters.provable.store(2);
    counters.miss_tick.store(4);
    const auto totals = U::Take(counters);
    CHECK(totals.verify_mismatches == 1);
    CHECK(U::Take(counters).verify_mismatches == 0);
    const auto line = U::Format(totals, 1.0, U::Mode::KeepVerify);
    CHECK(line.find("uniform_stream_reuse=keep-verify; relaxed mitigation, provable 2/s") != std::string::npos);
    CHECK(line.find("tick 4/s") != std::string::npos);
}

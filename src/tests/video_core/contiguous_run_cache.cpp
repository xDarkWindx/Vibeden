// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/speed-round.md V8.3: video_core/contiguous_run_cache.h, the memo of MemoryManager::DeviceContiguousSize, against
// a small page table of its own. Run by tools/frame-stats-harness (-O2, ThreadSanitizer, ASan+UBSan) and its
// contiguous-run-mutants.py.

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <random>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/contiguous_run_cache.h"

namespace {
using VideoCommon::ContiguousRun;
using Cache = VideoCommon::ContiguousRunCache<8>;
using Store = Cache::StoreResult;

constexpr std::uint64_t PAGE = 0x1000;
constexpr std::uint64_t BIG = 0x10000; // 16 pages

ContiguousRun Run(std::uint64_t gpu_addr, std::uint64_t size, bool complete) {
    return {.gpu_addr = gpu_addr, .device_addr = 0x80000000 + gpu_addr, .size = size, .complete = complete};
}

/// Find, and on a miss keep `run` with the ticket Find gave (what DeviceContiguousSize does with its walk).
Store Keep(Cache& cache, const ContiguousRun& run) {
    const auto found = cache.Find(run.gpu_addr, 1);
    REQUIRE_FALSE(found.hit);
    return cache.Store(found.ticket, run);
}

bool Hit(const Cache& cache, std::uint64_t gpu_addr, std::uint64_t max_size = 1) {
    return cache.Find(gpu_addr, max_size).hit;
}
} // namespace

TEST_CASE("Contiguous runs: a kept run answers as before, a miss walks", "[contiguous-run]") {
    Cache cache;
    CHECK_FALSE(Hit(cache, 0x100000));
    REQUIRE(Keep(cache, Run(0x100000, 0x8000, true)) == Store::Kept);
    // Reaches the request: the request.
    auto found = cache.Find(0x101000, 0x2000);
    CHECK(found.hit);
    CHECK(found.size == 0x2000);
    // A complete run that ends short: what is left of it.
    found = cache.Find(0x104000, 0x10000);
    CHECK(found.hit);
    CHECK(found.size == 0x4000);
    // Outside the run (its end is exclusive): a miss.
    CHECK_FALSE(Hit(cache, 0x108000));
    CHECK_FALSE(Hit(cache, 0xFF000));
    // An incomplete run (stopped at its walk limit) that ends short of the request is no answer.
    REQUIRE(Keep(cache, Run(0x200000, 0x4000, false)) == Store::Kept);
    CHECK(cache.Find(0x200000, 0x4000).hit);
    CHECK_FALSE(cache.Find(0x200000, 0x5000).hit);
    // An empty run (unmapped start) is not kept.
    CHECK(Keep(cache, Run(0x300000, 0, true)) == Store::NotKeptEmpty);
    CHECK(cache.ValidRuns() == 2);
}

TEST_CASE("Contiguous runs: a change drops the runs it overlaps or touches, and only those", "[contiguous-run]") {
    // Runs at the starts of big pages 0x10, 0x20, 0x30 and 0x40 (in units of BIG), each two pages long.
    const auto fill = [](Cache& cache) {
        for (std::uint64_t big = 0x10; big <= 0x40; big += 0x10) {
            REQUIRE(Keep(cache, Run(big * BIG, 2 * PAGE, true)) == Store::Kept);
        }
    };
    SECTION("overlap") {
        Cache cache;
        fill(cache);
        CHECK(cache.BeginChange(0x20 * BIG + PAGE, PAGE, BIG) == 1);
        CHECK(cache.EndChange(0x20 * BIG + PAGE, PAGE, BIG) == 0);
        CHECK_FALSE(Hit(cache, 0x20 * BIG));
        CHECK(Hit(cache, 0x10 * BIG));
        CHECK(Hit(cache, 0x30 * BIG));
        CHECK(Hit(cache, 0x40 * BIG));
    }
    SECTION("a change that starts where a complete run stopped (it may lengthen it)") {
        Cache cache;
        // The run ends on a big page boundary and the change starts there: only the closed comparison catches it.
        REQUIRE(Keep(cache, Run(0x50 * BIG, BIG, true)) == Store::Kept);
        CHECK(cache.BeginChange(0x51 * BIG, BIG, BIG) == 1);
        CHECK(cache.EndChange(0x51 * BIG, BIG, BIG) == 0);
        CHECK_FALSE(Hit(cache, 0x50 * BIG));
    }
    SECTION("a change that ends where a run starts") {
        Cache cache;
        REQUIRE(Keep(cache, Run(0x50 * BIG, BIG, true)) == Store::Kept);
        CHECK(cache.BeginChange(0x4F * BIG, BIG, BIG) == 1);
        CHECK(cache.EndChange(0x4F * BIG, BIG, BIG) == 0);
        CHECK_FALSE(Hit(cache, 0x50 * BIG));
    }
    SECTION("widened to the big page: a change elsewhere in the run's big page drops it") {
        Cache cache;
        fill(cache);
        // Pages 8 and 9 of big page 0x30: no byte in common with the run at its pages 0 and 1.
        CHECK(cache.BeginChange(0x30 * BIG + 8 * PAGE, 2 * PAGE, BIG) == 1);
        CHECK(cache.EndChange(0x30 * BIG + 8 * PAGE, 2 * PAGE, BIG) == 0);
        CHECK_FALSE(Hit(cache, 0x30 * BIG));
        CHECK(Hit(cache, 0x20 * BIG));
        CHECK(Hit(cache, 0x40 * BIG));
    }
    SECTION("distant runs survive; the end of a change drops again what it touches") {
        Cache cache;
        fill(cache);
        CHECK(cache.BeginChange(0x80 * BIG, 4 * BIG, BIG) == 0);
        CHECK(cache.EndChange(0x80 * BIG, 4 * BIG, BIG) == 0);
        CHECK(cache.ValidRuns() == 4);
        for (std::uint64_t big = 0x10; big <= 0x40; big += 0x10) {
            CHECK(Hit(cache, big * BIG));
        }
    }
    SECTION("closed comparison, not wider: one big page of gap keeps the run") {
        Cache cache;
        REQUIRE(Keep(cache, Run(0x50 * BIG, BIG, true)) == Store::Kept);
        CHECK(cache.BeginChange(0x52 * BIG, BIG, BIG) == 0);
        CHECK(cache.EndChange(0x52 * BIG, BIG, BIG) == 0);
        CHECK(Hit(cache, 0x50 * BIG));
        CHECK(Cache::Touches(Run(0x50 * BIG, BIG, true), 0x51 * BIG, 1, BIG));
        CHECK_FALSE(Cache::Touches(Run(0x50 * BIG, BIG, true), 0x52 * BIG, 1, BIG));
        CHECK(Cache::Touches(Run(0x50 * BIG, BIG, true), 0x4F * BIG, BIG, BIG));
        CHECK_FALSE(Cache::Touches(Run(0x50 * BIG, BIG, true), 0x4E * BIG, BIG, BIG));
    }
}

TEST_CASE("Contiguous runs: a walk made while a change is in progress, or across one, is not kept", "[contiguous-run]") {
    Cache cache;
    SECTION("change in progress at Find and at Store") {
        cache.BeginChange(0x900000, PAGE, BIG);
        const auto found = cache.Find(0x100000, 1);
        CHECK(cache.Store(found.ticket, Run(0x100000, PAGE, true)) == Store::NotKeptChange);
        cache.EndChange(0x900000, PAGE, BIG);
        CHECK_FALSE(Hit(cache, 0x100000));
    }
    SECTION("change in progress at Find, ended before Store") {
        cache.BeginChange(0x900000, PAGE, BIG);
        const auto found = cache.Find(0x100000, 1);
        cache.EndChange(0x900000, PAGE, BIG);
        CHECK(cache.Store(found.ticket, Run(0x100000, PAGE, true)) == Store::NotKeptChange);
        CHECK_FALSE(Hit(cache, 0x100000));
    }
    SECTION("change begun during the walk, still in progress at Store") {
        const auto found = cache.Find(0x100000, 1);
        cache.BeginChange(0x900000, PAGE, BIG);
        CHECK(cache.Store(found.ticket, Run(0x100000, PAGE, true)) == Store::NotKeptChange);
        cache.EndChange(0x900000, PAGE, BIG);
    }
    SECTION("a whole change during the walk, far away") {
        const auto found = cache.Find(0x100000, 1);
        cache.BeginChange(0x900000, PAGE, BIG);
        cache.EndChange(0x900000, PAGE, BIG);
        CHECK(cache.Store(found.ticket, Run(0x100000, PAGE, true)) == Store::NotKeptChange);
        CHECK_FALSE(Hit(cache, 0x100000));
    }
    SECTION("two changes overlapping in time: kept only once both ended") {
        cache.BeginChange(0x900000, PAGE, BIG);
        cache.BeginChange(0xA00000, PAGE, BIG);
        cache.EndChange(0x900000, PAGE, BIG);
        auto found = cache.Find(0x100000, 1);
        CHECK(cache.Store(found.ticket, Run(0x100000, PAGE, true)) == Store::NotKeptChange);
        cache.EndChange(0xA00000, PAGE, BIG);
        found = cache.Find(0x100000, 1);
        CHECK(cache.Store(found.ticket, Run(0x100000, PAGE, true)) == Store::Kept);
        CHECK(Hit(cache, 0x100000));
    }
}

TEST_CASE("Contiguous runs: a full table evicts in round robin and says when it evicts a valid run", "[contiguous-run]") {
    Cache cache;
    for (std::uint64_t i = 0; i < 8; ++i) {
        REQUIRE(Keep(cache, Run(0x100000 * (i + 1), PAGE, true)) == Store::Kept);
    }
    CHECK(cache.ValidRuns() == 8);
    CHECK(Keep(cache, Run(0x100000 * 9, PAGE, true)) == Store::KeptEvictingValid);
    CHECK_FALSE(Hit(cache, 0x100000)); // the oldest went
    CHECK(Hit(cache, 0x200000));
    CHECK(Hit(cache, 0x900000));
    // A dropped slot is reused without counting an eviction.
    cache.BeginChange(0x200000, PAGE, PAGE);
    cache.EndChange(0x200000, PAGE, PAGE);
    CHECK(Keep(cache, Run(0x100000 * 10, PAGE, true)) == Store::Kept);
    CHECK(cache.ValidRuns() == 8);
}

namespace {
/// A page table of 256 pages of 4 KiB, 16 per big page, whose entries a writer changes while readers walk it: each
/// entry is a device page number or -1 (unmapped). Atomic entries, so the test itself has no data race.
struct Table {
    static constexpr std::size_t PAGES = 256;
    std::array<std::atomic<std::int64_t>, PAGES> entries{};
    /// Even: no change in progress; it moves before BeginChange and after EndChange (a seqlock for the oracle only).
    std::atomic<std::uint64_t> sequence{};

    /// The walk of MemoryManager::WalkContiguousRun, on small pages.
    ContiguousRun Walk(std::uint64_t gpu_addr, std::uint64_t limit) const {
        ContiguousRun run{.gpu_addr = gpu_addr, .complete = true};
        const std::int64_t start = entries[gpu_addr / PAGE].load(std::memory_order_relaxed);
        if (start < 0) {
            return run;
        }
        run.device_addr = static_cast<std::uint64_t>(start) * PAGE + gpu_addr % PAGE;
        std::uint64_t length = 0;
        while (length < limit) {
            const std::uint64_t current = gpu_addr + length;
            if (current / PAGE >= PAGES) {
                break;
            }
            const std::int64_t entry = entries[current / PAGE].load(std::memory_order_relaxed);
            if (entry < 0 || static_cast<std::uint64_t>(entry) * PAGE + current % PAGE != run.device_addr + length) {
                break;
            }
            length += PAGE - current % PAGE;
        }
        run.complete = length < limit;
        run.size = length;
        return run;
    }
};

/// DeviceContiguousSize over the cache: Find, else walk and Store.
std::uint64_t Size(Cache& cache, const Table& table, std::uint64_t gpu_addr, std::uint64_t max_size, bool& hit) {
    const auto found = cache.Find(gpu_addr, max_size);
    hit = found.hit;
    if (found.hit) {
        return found.size;
    }
    const ContiguousRun run = table.Walk(gpu_addr, max_size * 2);
    (void)cache.Store(found.ticket, run);
    return run.size < max_size ? run.size : max_size;
}
} // namespace

TEST_CASE("Contiguous runs: readers against a writer of ranges never get a stale answer", "[contiguous-run]") {
    Table table;
    for (std::size_t page = 0; page < Table::PAGES; ++page) {
        table.entries[page].store(static_cast<std::int64_t>(0x1000 + page), std::memory_order_relaxed);
    }
    Cache cache;
    std::atomic<bool> stop{false};
    std::atomic<std::uint64_t> checked_hits{}, stale{};
    std::thread writer{[&] {
        std::mt19937 rng{11};
        for (int change = 0; change < 2000; ++change) {
            const std::uint64_t first = rng() % Table::PAGES;
            const std::uint64_t count = 1 + rng() % 6;
            const std::uint64_t last = first + count > Table::PAGES ? Table::PAGES : first + count;
            const std::int64_t device = (rng() % 4 == 0) ? -1 : static_cast<std::int64_t>(rng() % 0x4000);
            table.sequence.fetch_add(1, std::memory_order_acq_rel);
            cache.BeginChange(first * PAGE, (last - first) * PAGE, BIG);
            for (std::uint64_t page = first; page < last; ++page) {
                table.entries[page].store(device < 0 ? -1 : device + static_cast<std::int64_t>(page - first),
                                          std::memory_order_relaxed);
            }
            cache.EndChange(first * PAGE, (last - first) * PAGE, BIG);
            table.sequence.fetch_add(1, std::memory_order_acq_rel);
            // Leave the readers time to keep runs and hit them between changes.
            std::this_thread::sleep_for(std::chrono::microseconds(20));
        }
        stop.store(true, std::memory_order_release);
    }};
    std::vector<std::thread> readers;
    for (unsigned seed = 0; seed < 3; ++seed) {
        readers.emplace_back([&, seed] {
            std::mt19937 rng{100 + seed};
            while (!stop.load(std::memory_order_acquire)) {
                // Few distinct starts, so that kept runs are found again; some in the middle of a page.
                const std::uint64_t gpu_addr = (rng() % 64) * 4 * PAGE + (rng() % 2) * 0x800;
                const std::uint64_t max_size = PAGE * (1 + rng() % 8);
                const std::uint64_t before = table.sequence.load(std::memory_order_acquire);
                bool hit = false;
                const std::uint64_t size = Size(cache, table, gpu_addr, max_size, hit);
                if (!hit || before % 2 != 0) {
                    continue;
                }
                // The oracle: a walk of the table now, if no change began since before the Find.
                const ContiguousRun now = table.Walk(gpu_addr, max_size);
                if (table.sequence.load(std::memory_order_acquire) != before) {
                    continue;
                }
                const std::uint64_t expected = now.size < max_size ? now.size : max_size;
                checked_hits.fetch_add(1, std::memory_order_relaxed);
                if (size != expected) {
                    stale.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }
    writer.join();
    for (auto& reader : readers) {
        reader.join();
    }
    INFO("hits checked against a fresh walk: " << checked_hits.load());
    CHECK(checked_hits.load() > 0);
    CHECK(stale.load() == 0);
}

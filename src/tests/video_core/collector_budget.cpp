// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The budget of a pass of the texture cache's garbage collector (docs/gpu-contract-inventory.md 7.10.37) against the
// real video_core/texture_cache/collector_budget.h. The pass itself (RunGarbageCollector) is read in the review.

#include <atomic>
#include <cstddef>
#include <thread>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "common/common_types.h"
#include "common/lru_cache.h"
#include "video_core/texture_cache/collector_budget.h"

namespace {
using namespace VideoCommon::CollectorBudget;

// Walks `takeable` (true: the pass deletes the image, false: it skips it) as RunGarbageCollector walks its LRU, and
// returns how many images it looked at and how many it deleted.
struct Walk {
    std::size_t examined{};
    std::size_t deleted{};
    bool cut{};
};
Walk Run(Budget budget, const std::vector<bool>& takeable) {
    Walk walk;
    for (const bool take : takeable) {
        if (!budget.Examine()) {
            break;
        }
        ++walk.examined;
        if (take) {
            budget.Deleted();
            ++walk.deleted;
        } else {
            budget.Skipped(); // as Cleanup does for an image it may not take (a no-op unless refund_skips)
        }
    }
    walk.cut = budget.Cut();
    return walk;
}
} // namespace

TEST_CASE("collector budget: skipped images do not spend the deletions", "[collector-budget]") {
    // Ten old images the pass may not take, then three it may: the old budget of 10 stopped before them.
    std::vector<bool> lru(10, false);
    lru.insert(lru.end(), 3, true);
    const Walk walk = Run({.deletions = 10, .examined = 0}, lru);
    CHECK(walk.deleted == 3);
    CHECK(walk.examined == 13);
}

TEST_CASE("collector budget: the deletions stop the pass", "[collector-budget]") {
    const Walk walk = Run({.deletions = 2, .examined = 0}, std::vector<bool>(8, true));
    CHECK(walk.deleted == 2);
    CHECK(walk.examined == 2);
    Budget none{.deletions = 0, .examined = 0};
    CHECK_FALSE(none.Examine());
    CHECK(none.examined == 0);
}

TEST_CASE("collector budget: the images looked at have their own cap, whatever is skipped", "[collector-budget]") {
    const Walk walk = Run({.deletions = 10, .examined = 0}, std::vector<bool>(MaxExamined * 4, false));
    CHECK(walk.examined == MaxExamined);
    CHECK(walk.deleted == 0);
    // The image at the cap is not looked at even if it could be taken.
    std::vector<bool> lru(MaxExamined, false);
    lru.push_back(true);
    CHECK(Run({.deletions = 10, .examined = 0}, lru).deleted == 0);
    std::vector<bool> fits(MaxExamined - 1, false);
    fits.push_back(true);
    CHECK(Run({.deletions = 10, .examined = 0}, fits).deleted == 1);
    CHECK(MaxExamined == 256);
}

namespace {
struct LruTraits {
    using ObjectType = bool; // true: the pass may take the image
    using TickType = u64;
};

// RunGarbageCollector's walk with the real LRU: `images` lists the images from the cold end (take?, tick); images with
// a tick above `threshold` are too young and end the walk at the age filter.
struct LruWalk {
    Budget budget;
    std::size_t visited{};
    std::size_t deleted{};
};
LruWalk RunLru(Budget budget, const std::vector<std::pair<bool, u64>>& images, u64 threshold) {
    Common::LeastRecentlyUsedCache<LruTraits> lru;
    for (const auto& [take, tick] : images) {
        lru.Insert(take, tick);
    }
    LruWalk walk{.budget = budget};
    lru.ForEachItemBelow(threshold, [&walk](bool take) {
        if (!walk.budget.Examine()) {
            return true;
        }
        ++walk.visited;
        if (!take) {
            walk.budget.Skipped();
            return false;
        }
        walk.budget.Deleted();
        ++walk.deleted;
        return false;
    });
    return walk;
}
std::vector<std::pair<bool, u64>> Old(std::size_t count, bool take) {
    return std::vector<std::pair<bool, u64>>(count, {take, 1});
}
} // namespace

TEST_CASE("collector budget: the cut is recorded when the next visit of the right age is denied (VM-1-D2)",
          "[collector-budget]") {
    constexpr u64 threshold = 10;
    // List exhausted: exactly the cap of untakeable old images and nothing behind them. The old test said "cut".
    {
        const LruWalk walk = RunLru(Budget{.deletions = 10}, Old(MaxExamined, false), threshold);
        CHECK(walk.visited == MaxExamined);
        CHECK(walk.budget.examined == MaxExamined);
        CHECK_FALSE(walk.budget.Cut());
    }
    // Next image young: the walk stops at the age filter before the cap can deny anything.
    {
        auto images = Old(MaxExamined, false);
        images.emplace_back(true, threshold + 1);
        const LruWalk walk = RunLru(Budget{.deletions = 10}, images, threshold);
        CHECK(walk.visited == MaxExamined);
        CHECK_FALSE(walk.budget.Cut());
    }
    // Next image visitable: old enough, the cap denies it.
    {
        auto images = Old(MaxExamined, false);
        images.emplace_back(true, threshold);
        const LruWalk walk = RunLru(Budget{.deletions = 10}, images, threshold);
        CHECK(walk.visited == MaxExamined);
        CHECK(walk.deleted == 0);
        CHECK(walk.budget.cut_examined);
        CHECK_FALSE(walk.budget.cut_walked);
    }
    // Deletions zero: the budget of deletions denies the next visit, not a cap.
    {
        auto images = Old(MaxExamined - 1, true);
        images.emplace_back(true, threshold);
        const LruWalk walk = RunLru(Budget{.deletions = MaxExamined - 1}, images, threshold);
        CHECK(walk.deleted == MaxExamined - 1);
        CHECK(walk.budget.examined == MaxExamined - 1);
        CHECK_FALSE(walk.budget.Cut());
        // The cap reached with the last deletion spent is no cut either; with a deletion left it is.
        const LruWalk spent = RunLru(Budget{.deletions = MaxExamined}, Old(MaxExamined + 1, true), threshold);
        CHECK(spent.deleted == MaxExamined);
        CHECK_FALSE(spent.budget.Cut());
        const LruWalk left = RunLru(Budget{.deletions = MaxExamined + 1}, Old(MaxExamined + 1, true), threshold);
        CHECK(left.budget.cut_examined);
    }
}

TEST_CASE("collector budget: the two caps are told apart (VM-1-D2)", "[collector-budget]") {
    constexpr u64 threshold = 10;
    // skip-free: 4096 untakeable images are walked without spending the first cap; the 4097th is denied by the second.
    const Budget skip_free{.deletions = 10, .refund_skips = true};
    CHECK_FALSE(RunLru(skip_free, Old(MaxWalked, false), threshold).budget.Cut());
    const LruWalk walked = RunLru(skip_free, Old(MaxWalked + 1, false), threshold);
    CHECK(walked.budget.cut_walked);
    CHECK_FALSE(walked.budget.cut_examined);
    CHECK(walked.visited == MaxWalked);
    // legacy never has the second cap: the first denies, and only the first is reported.
    const LruWalk legacy = RunLru(Budget{.deletions = 10}, Old(MaxWalked + 1, false), threshold);
    CHECK(legacy.budget.cut_examined);
    CHECK_FALSE(legacy.budget.cut_walked);
    // Both caps reached by the same denial: both are said.
    auto images = Old(MaxWalked - MaxExamined, false);
    const auto takeable = Old(MaxExamined + 1, true);
    images.insert(images.end(), takeable.begin(), takeable.end());
    const LruWalk both = RunLru(Budget{.deletions = 1000, .refund_skips = true}, images, threshold);
    CHECK(both.deleted == MaxExamined);
    CHECK(both.budget.cut_examined);
    CHECK(both.budget.cut_walked);
}

TEST_CASE("collector budget: a pass is published as one unit with its skips, reason and clock (VM-1-D2)",
          "[collector-budget]") {
    ReachWindow window;
    const std::uint64_t slow = SlowPassTicks(2.0);
    CHECK(slow == 600);
    CHECK(SlowPassTicks(0.0) == 0);
    window.Publish(PassRecord{.examined = 256, .walked = 300, .cut_examined = true, .skipped = {200, 40, 16},
                              .downloads = 1, .ticks = 100},
                   slow);
    window.Publish(PassRecord{.examined = 5, .walked = 5, .cut_walked = true, .downloads = 3, .ticks = 900}, slow);
    window.Publish(PassRecord{.examined = 7, .walked = 9, .skipped = {1, 0, 0}, .ticks = 50}, 0);
    const ReachTotals taken = window.Take();
    CHECK(taken.passes == 3);
    CHECK(taken.cut_examined == 1);
    CHECK(taken.cut_walked == 1);
    CHECK(taken.examined == 268);
    CHECK(taken.walked == 314);
    CHECK(taken.skipped == std::array<std::uint64_t, 3>{201, 40, 16});
    CHECK(taken.downloads == 4);
    CHECK(taken.ticks_sum == 1050);
    CHECK(taken.ticks_max == 900);
    CHECK(taken.max_walked == 5);
    CHECK(taken.max_downloads == 3);
    CHECK(taken.slow == 1);
    CHECK(taken.unrated == 1);
    // The window starts empty.
    const ReachTotals next = window.Take();
    CHECK(next.passes == 0);
    CHECK(next.ticks_max == 0);
    CHECK(next.skipped[0] == 0);
}

TEST_CASE("collector budget: a window change keeps numerator and denominator together (VM-1-D2)", "[collector-budget]") {
    ReachWindow window;
    constexpr std::uint64_t Passes = 200000;
    std::atomic<bool> go{false};
    std::atomic<bool> done{false};
    std::thread writer([&] {
        while (!go.load()) {
        }
        for (std::uint64_t pass = 0; pass < Passes; ++pass) {
            // Every pass is cut, walks 7 and skips 3 of reason 0: a window with cuts != passes, or skips != 3 * passes,
            // would have mixed two passes' fields or lost one between the reads.
            window.Publish(PassRecord{.walked = 7, .cut_examined = true, .skipped = {3, 0, 0}, .ticks = 1}, 10);
        }
        done.store(true);
    });
    go.store(true);
    std::uint64_t passes = 0;
    bool consistent = true;
    // Taken while the writer runs and once after it ended; a pass lost between the copy and the reset shows in the sum.
    for (bool last = false; !last;) {
        last = done.load();
        const ReachTotals taken = window.Take();
        consistent = consistent && taken.cut_examined == taken.passes && taken.walked == 7 * taken.passes &&
                     taken.skipped[0] == 3 * taken.passes && taken.ticks_sum == taken.passes;
        passes += taken.passes;
    }
    writer.join();
    CHECK(consistent);
    CHECK(passes == Passes);
    CHECK(window.Take().passes == 0);
}

TEST_CASE("collector budget: 500 untakeable images ahead of the candidates (VM-1, 7.10.43)", "[collector-budget]") {
    // The cold end of the LRU: 500 images the pass may not take, then candidates it may.
    std::vector<bool> lru(500, false);
    lru.insert(lru.end(), 30, true);
    // legacy: the untakeable ones spend the cap of 256, nothing dies.
    const Walk legacy = Run(Budget{.deletions = 10, .examined = 0}, lru);
    REQUIRE(legacy.deleted == 0);
    REQUIRE(legacy.examined == MaxExamined);
    REQUIRE(legacy.cut);
    // skip-free: they do not; the pass reaches the candidates and spends its deletions.
    const Walk skip_free = Run(Budget{.deletions = 10, .examined = 0, .walked = 0, .refund_skips = true}, lru);
    REQUIRE(skip_free.deleted == 10);
    REQUIRE(skip_free.examined == 510);
    REQUIRE_FALSE(skip_free.cut);
}

TEST_CASE("collector budget: the second cap stops a skip-free pass walking only untakeable images", "[collector-budget]") {
    std::vector<bool> lru(MaxWalked + 1000, false);
    lru.insert(lru.end(), 5, true);
    const Walk walk = Run(Budget{.deletions = 10, .examined = 0, .walked = 0, .refund_skips = true}, lru);
    REQUIRE(walk.examined == MaxWalked);
    REQUIRE(walk.deleted == 0);
    REQUIRE(walk.cut);
    // The images it may take still spend the first cap in skip-free: 256 candidates behind 100 untakeable ones.
    std::vector<bool> mixed(100, false);
    mixed.insert(mixed.end(), 400, true);
    const Walk capped = Run(Budget{.deletions = 1000, .examined = 0, .walked = 0, .refund_skips = true}, mixed);
    REQUIRE(capped.deleted == MaxExamined);
    REQUIRE(capped.examined == 100 + MaxExamined);
    REQUIRE(capped.cut);
    // The value is documented and printed by the reach report; the cases above only use the name.
    CHECK(MaxWalked == 4096);
}

TEST_CASE("collector budget: giving back a skipped image does not wrap below zero", "[collector-budget]") {
    Budget budget{.deletions = 10, .examined = 0, .walked = 0, .refund_skips = true};
    budget.Skipped();
    REQUIRE(budget.examined == 0);
    REQUIRE(budget.Examine());
    budget.Skipped();
    REQUIRE(budget.examined == 0);
    REQUIRE(budget.walked == 1);
}

TEST_CASE("collector budget: who is taken does not change with the policy", "[collector-budget]") {
    // The same short LRU, within both caps: both modes delete exactly the same candidates.
    const std::vector<bool> lru{false, true, false, false, true, true, false, true};
    const Walk legacy = Run(Budget{.deletions = 10, .examined = 0}, lru);
    const Walk skip_free = Run(Budget{.deletions = 10, .examined = 0, .walked = 0, .refund_skips = true}, lru);
    REQUIRE(legacy.deleted == 4);
    REQUIRE(skip_free.deleted == 4);
    REQUIRE(legacy.examined == skip_free.examined);
}

TEST_CASE("collector budget: a deletion past the budget does not wrap", "[collector-budget]") {
    Budget budget{.deletions = 1, .examined = 0};
    budget.Deleted();
    budget.Deleted();
    CHECK(budget.deletions == 0);
    CHECK_FALSE(budget.Examine());
}

TEST_CASE("collector budget: the sentenced bytes leave with their ring slot, TICKS ticks later", "[collector-budget]") {
    SentencedBytes<3> ring;
    ring.Push(100);
    ring.Push(20);
    CHECK(ring.Total() == 120);
    ring.Tick();
    ring.Push(5);
    CHECK(ring.Total() == 125);
    ring.Tick();
    CHECK(ring.Total() == 125);
    // The third tick frees the slot of the first two images, as DelayedDestructionRing<T, 3> does.
    ring.Tick();
    CHECK(ring.Total() == 5);
    ring.Tick();
    CHECK(ring.Total() == 0);
    // A freed slot starts empty when it is the current one again.
    ring.Push(7);
    ring.Tick();
    ring.Tick();
    ring.Tick();
    CHECK(ring.Total() == 0);
}

TEST_CASE("collector budget: the collector's memory is the driver's without the sentenced bytes, never below zero",
          "[collector-budget]") {
    SentencedBytes<8> ring;
    CHECK(ring.Exclude(1000) == 1000);
    ring.Push(300);
    CHECK(ring.Exclude(1000) == 700);
    CHECK(ring.Exclude(300) == 0);
    CHECK(ring.Exclude(200) == 0);
    CHECK(ring.Exclude(301) == 1);
}

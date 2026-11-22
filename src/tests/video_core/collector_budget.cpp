// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The budget of a pass of the texture cache's garbage collector (docs/gpu-contract-inventory.md 7.10.37) against the
// real video_core/texture_cache/collector_budget.h. The pass itself (RunGarbageCollector) is read in the review.

#include <cstddef>
#include <vector>
#include <catch2/catch_test_macros.hpp>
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
    walk.cut = budget.CutByCap();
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

TEST_CASE("collector budget: a pass cut by the cap with deletions left says so (VM-1)", "[collector-budget]") {
    // 500 images the pass may not take, then candidates: the cap ends the pass with every deletion still to spend.
    Budget budget{.deletions = 10, .examined = 0};
    while (budget.Examine()) {
    }
    REQUIRE(budget.examined == MaxExamined);
    REQUIRE(budget.CutByCap());
    // A pass that spent its deletions before the cap was not cut by it, and neither was one that ran out of images.
    Budget spent{.deletions = 2, .examined = 0};
    for (int image = 0; image < 2 && spent.Examine(); ++image) {
        spent.Deleted();
    }
    REQUIRE_FALSE(spent.Examine());
    REQUIRE_FALSE(spent.CutByCap());
    Budget short_lru{.deletions = 10, .examined = 0};
    for (int image = 0; image < 5; ++image) {
        REQUIRE(short_lru.Examine());
    }
    REQUIRE_FALSE(short_lru.CutByCap());
    // The cap reached with the last deletion spent is not a cut either.
    Budget both{.deletions = 1, .examined = MaxExamined - 1};
    REQUIRE(both.Examine());
    both.Deleted();
    REQUIRE_FALSE(both.CutByCap());
    // One image short of the cap is not a cut: the pass could still look at one more.
    const Budget almost{.deletions = 10, .examined = MaxExamined - 1};
    REQUIRE_FALSE(almost.CutByCap());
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

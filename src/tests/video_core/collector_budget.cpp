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
        }
    }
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

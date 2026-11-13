// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Smell-D4 (docs/native-shader-gaps.md S15.57, S15.60): common/log_budget.h, the log limiter that starts again with
// each game. Pure: builds alone (g++ -std=c++20 -I src with Catch2).

#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/log_budget.h"

TEST_CASE("A log budget logs the first occurrences and then powers of two", "[log-budget]") {
    Common::LogBudget budget{5};
    std::vector<bool> logged;
    for (int occurrence = 1; occurrence <= 17; ++occurrence) {
        const auto note = budget.Next(7);
        REQUIRE(note.total == static_cast<std::uint64_t>(occurrence));
        logged.push_back(note.log);
    }
    // 1 to 5 (5 is not a power of two, so the first count is what logs it), then 8 and 16.
    const std::vector<bool> expected{true, true, true, true, true, false, false, true, false,
                                     false, false, false, false, false, false, true, false};
    REQUIRE(logged == expected);
}

TEST_CASE("A log budget starts again when the session changes", "[log-budget]") {
    Common::LogBudget budget{2};
    for (int occurrence = 0; occurrence < 5; ++occurrence) {
        (void)budget.Next(1);
    }
    REQUIRE_FALSE(budget.Next(1).log); // the sixth of session 1
    const auto first_of_next = budget.Next(2);
    REQUIRE(first_of_next.total == 1);
    REQUIRE(first_of_next.log);
    REQUIRE(budget.Next(2).log);
    REQUIRE_FALSE(budget.Next(2).log);
    // The process session: BeginLogSession moves every budget to a new session.
    const std::uint32_t before = Common::log_session_generation.load();
    Common::BeginLogSession();
    REQUIRE(Common::log_session_generation.load() == before + 1);
    REQUIRE(budget.Next().total == 1);
}

TEST_CASE("A log budget counts every occurrence from two threads", "[log-budget]") {
    Common::LogBudget budget;
    constexpr int per_thread = 20000;
    std::vector<std::thread> threads;
    for (int thread = 0; thread < 2; ++thread) {
        threads.emplace_back([&] {
            for (int occurrence = 0; occurrence < per_thread; ++occurrence) {
                (void)budget.Next(3);
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    REQUIRE(budget.Next(3).total == 2 * per_thread + 1);
}

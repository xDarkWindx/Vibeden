// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Lote A of docs/architecture-plan.md 14 (A6): the pure commit-limit wait.

#include <catch2/catch_test_macros.hpp>

#include "common/commit_wait.h"

namespace CW = Common::CommitWait;
using Decision = CW::NewHandlerWindow::Decision;

TEST_CASE("commit wait: which errors mean out of commit", "[commit-wait]") {
    for (const std::uint32_t error : {1455u, 8u, 14u, 1450u, 1454u}) {
        CHECK(CW::IsOutOfCommitError(error));
    }
    CHECK_FALSE(CW::IsOutOfCommitError(0));
    CHECK_FALSE(CW::IsOutOfCommitError(5));    // access denied
    CHECK_FALSE(CW::IsOutOfCommitError(87));   // invalid parameter
    CHECK_FALSE(CW::IsOutOfCommitError(1456));
}

TEST_CASE("commit wait: success at once sleeps nothing", "[commit-wait]") {
    int attempts = 0;
    std::uint64_t slept = 0;
    const auto outcome = CW::CommitWaitLoop([&] { ++attempts; return 0u; }, [&](std::uint64_t ms) { slept += ms; });
    CHECK(outcome.success);
    CHECK(outcome.error == 0);
    CHECK(attempts == 1);
    CHECK(slept == 0);
    CHECK(outcome.waited_ms == 0);
}

TEST_CASE("commit wait: an error that is not out of commit ends at once", "[commit-wait]") {
    int attempts = 0;
    std::uint64_t slept = 0;
    const auto outcome = CW::CommitWaitLoop([&] { ++attempts; return 87u; }, [&](std::uint64_t ms) { slept += ms; });
    CHECK_FALSE(outcome.success);
    CHECK(outcome.error == 87);
    CHECK(attempts == 1);
    CHECK(slept == 0);
}

TEST_CASE("commit wait: recovers before the limit", "[commit-wait]") {
    int attempts = 0;
    std::uint64_t slept = 0;
    const auto outcome =
        CW::CommitWaitLoop([&] { return ++attempts <= 3 ? 1455u : 0u; }, [&](std::uint64_t ms) { slept += ms; });
    CHECK(outcome.success);
    CHECK(attempts == 4);
    CHECK(slept == 3 * CW::RetryIntervalMs);
    CHECK(outcome.waited_ms == slept);
}

TEST_CASE("commit wait: gives up after five seconds of waiting", "[commit-wait]") {
    int attempts = 0;
    std::uint64_t slept = 0;
    const auto outcome = CW::CommitWaitLoop([&] { ++attempts; return 1455u; }, [&](std::uint64_t ms) { slept += ms; });
    CHECK_FALSE(outcome.success);
    CHECK(outcome.error == 1455);
    CHECK(slept == CW::MaxWaitMs);
    CHECK(attempts == static_cast<int>(CW::MaxWaitMs / CW::RetryIntervalMs) + 1);
    // Recovering on the very last attempt still counts.
    attempts = 0;
    const int last = static_cast<int>(CW::MaxWaitMs / CW::RetryIntervalMs) + 1;
    const auto late = CW::CommitWaitLoop([&] { return ++attempts == last ? 0u : 1455u; }, [](std::uint64_t) {});
    CHECK(late.success);
}

TEST_CASE("commit wait: the new handler window retries inside five seconds", "[commit-wait]") {
    CW::NewHandlerWindow window;
    constexpr std::uint64_t room = std::uint64_t{1} << 30;
    CHECK(window.Step(1000, room) == Decision::Retry); // first failure opens the window
    CHECK(window.Step(1100, room) == Decision::Retry);
    CHECK(window.Step(5999, room) == Decision::Retry); // 4999 ms after the first
    CHECK(window.Step(6000 - 1, room) == Decision::Retry);
}

TEST_CASE("commit wait: the new handler window gives up at five seconds, without asking again", "[commit-wait]") {
    CW::NewHandlerWindow window;
    constexpr std::uint64_t room = std::uint64_t{1} << 30;
    std::uint64_t now = 1000;
    CHECK(window.Step(now, room) == Decision::Retry);
    Decision decision = Decision::Retry;
    for (now += 100; now <= 1000 + CW::MaxWaitMs + 100 && decision == Decision::Retry; now += 100) {
        decision = window.Step(now, room); // failures 100 ms apart: one incident
    }
    CHECK(decision == Decision::GiveUp);
    CHECK(now - 100 == 1000 + CW::MaxWaitMs); // exactly at the limit
    // The incident is over: the next failure starts a new window.
    // (within the 250 ms gap, so only the give-up itself can have reset the window)
    CHECK(window.Step(1000 + CW::MaxWaitMs + 50, room) == Decision::Retry);
}

TEST_CASE("commit wait: the new handler window gives up when commit is not the problem", "[commit-wait]") {
    CW::NewHandlerWindow window;
    CHECK(window.Step(0, std::nullopt) == Decision::GiveUp);                       // no commit information
    CHECK(window.Step(10, CW::MaxRetryCommitRoom + 1) == Decision::GiveUp);        // plenty of commit left
    CHECK(window.Step(20, CW::MaxRetryCommitRoom) == Decision::Retry);             // exactly 4 GiB: still ours
    // Also after the window ran out: a lot of room or none gives up at five seconds and later.
    CHECK(window.Step(20 + CW::MaxWaitMs, std::nullopt) == Decision::GiveUp);
    CHECK(window.Step(20 + CW::MaxWaitMs + 10, CW::MaxRetryCommitRoom + 1) == Decision::GiveUp);
}

TEST_CASE("commit wait: a gap over 250 ms starts a new window", "[commit-wait]") {
    CW::NewHandlerWindow window;
    constexpr std::uint64_t room = 1;
    CHECK(window.Step(0, room) == Decision::Retry);
    CHECK(window.Step(250, room) == Decision::Retry); // exactly the gap: same incident
    CHECK(window.Step(500, room) == Decision::Retry);
    // 4900 ms of one incident...
    for (std::uint64_t t = 750; t <= 4900; t += 250) {
        CHECK(window.Step(t, room) == Decision::Retry);
    }
    // ...a 251 ms silence resets it: 5151 would have been over 5000 from the start.
    CHECK(window.Step(4900 + 251, room) == Decision::Retry);
    CHECK(window.Step(4900 + 251 + 4000, room) == Decision::Retry); // 4000 ms after the new first, but a gap > 250 too
    // Without a gap the old window gives up.
    CW::NewHandlerWindow steady;
    std::uint64_t t = 0;
    Decision d = Decision::Retry;
    while (d == Decision::Retry && t < 20000) {
        d = steady.Step(t, room);
        t += 250;
    }
    CHECK(d == Decision::GiveUp);
    CHECK(t - 250 == CW::MaxWaitMs);
    // A clock that went back starts over rather than wrapping the subtraction.
    CW::NewHandlerWindow back;
    CHECK(back.Step(9000, room) == Decision::Retry);
    CHECK(back.Step(100, room) == Decision::Retry);
}

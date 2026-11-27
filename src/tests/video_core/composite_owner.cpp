// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Inventory 7.8 step 1: the production tracker (video_core/composite_owner.h) with real threads.
#include <atomic>
#include <optional>
#include <thread>
#include <type_traits>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/composite_owner.h"

using namespace VideoCommon::CompositeOwner;

namespace {
/// Runs `body` on a fresh thread, waits for it and returns its result. Assertions stay on the test thread:
/// a failing REQUIRE on another thread would terminate the process instead of failing the case.
template <class Body>
auto OnOtherThread(Body&& body) {
    std::optional<std::invoke_result_t<Body>> result;
    std::thread thread{[&] { result = body(); }};
    thread.join();
    return *result;
}
} // namespace

TEST_CASE("composite owner: same thread is not counted", "[composite-owner]") {
    Tracker tracker;
    tracker.RecordOwner();
    for (int i = 0; i < 3; ++i) {
        const auto obs = tracker.Check();
        REQUIRE(obs.verdict == Verdict::Owner);
        REQUIRE_FALSE(obs.first);
    }
    REQUIRE(tracker.OffOwnerCount() == 0);
    REQUIRE(tracker.NoOwnerCount() == 0);
}

TEST_CASE("composite owner: another thread is counted and warned once", "[composite-owner]") {
    Tracker tracker;
    tracker.RecordOwner();
    const auto owner = CurrentThreadToken();
    int firsts = 0;
    for (int i = 0; i < 3; ++i) {
        const auto obs = OnOtherThread([&] { return tracker.Check(); });
        REQUIRE(obs.verdict == Verdict::OffOwner);
        REQUIRE(obs.owner == owner);
        REQUIRE(obs.current != owner);
        firsts += obs.first ? 1 : 0;
    }
    REQUIRE(tracker.OffOwnerCount() == 3);
    REQUIRE(firsts == 1);
    REQUIRE(tracker.NoOwnerCount() == 0);
}

TEST_CASE("composite owner: missing owner is counted apart and never matches", "[composite-owner]") {
    Tracker tracker;
    const auto a = tracker.Check();
    const auto b = tracker.Check();
    REQUIRE(a.verdict == Verdict::NoOwner);
    REQUIRE(a.first);
    REQUIRE(b.verdict == Verdict::NoOwner);
    REQUIRE_FALSE(b.first);
    REQUIRE(tracker.NoOwnerCount() == 2);
    REQUIRE(tracker.OffOwnerCount() == 0);
    // Another thread is "no owner" too before any TickWork ran: not a match, not an off-owner.
    REQUIRE(OnOtherThread([&] { return tracker.Check().verdict; }) == Verdict::NoOwner);
    REQUIRE(tracker.OffOwnerCount() == 0);
}

TEST_CASE("composite owner: the owner moves at the next TickWork", "[composite-owner]") {
    Tracker tracker;
    tracker.RecordOwner(); // this thread (split off)
    struct Seen {
        Verdict before;
        Verdict after;
    };
    const Seen seen = OnOtherThread([&] {
        const Verdict before = tracker.Check().verdict; // the other thread is not the owner yet
        tracker.RecordOwner();                           // split on: TickWork now runs there
        return Seen{before, tracker.Check().verdict};
    });
    REQUIRE(seen.before == Verdict::OffOwner);
    REQUIRE(seen.after == Verdict::Owner);
    const auto obs = tracker.Check(); // the first thread is now the off-owner one
    REQUIRE(obs.verdict == Verdict::OffOwner);
    REQUIRE_FALSE(obs.first); // already warned in this session
    REQUIRE(tracker.OffOwnerCount() == 2);
}

TEST_CASE("composite owner: tokens are non-zero and distinct per thread", "[composite-owner]") {
    const auto here = CurrentThreadToken();
    REQUIRE(here != 0);
    REQUIRE(CurrentThreadToken() == here);
    const auto other = OnOtherThread([] { return CurrentThreadToken(); });
    REQUIRE(other != 0);
    REQUIRE(other != here);
}

TEST_CASE("composite owner: concurrent checks count every off-owner call", "[composite-owner][threads]") {
    Tracker tracker;
    tracker.RecordOwner();
    constexpr int kThreads = 4;
    constexpr int kCalls = 2000;
    std::atomic<int> firsts{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&] {
            for (int i = 0; i < kCalls; ++i) {
                if (tracker.Check().first) {
                    firsts.fetch_add(1);
                }
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    REQUIRE(tracker.OffOwnerCount() == kThreads * kCalls);
    REQUIRE(firsts.load() == 1);
}

// docs/critical-path-study.md 10.47 item 3 (D1-D1): the frame-end apply asks, without counting, whether it is on the TickWork thread.
TEST_CASE("composite owner: IsCurrentOwner answers without counting and never matches with no owner", "[composite-owner]") {
    Tracker tracker;
    CHECK_FALSE(tracker.IsCurrentOwner()); // no TickWork yet: nothing is proven
    tracker.RecordOwner();
    CHECK(tracker.IsCurrentOwner());
    CHECK_FALSE(OnOtherThread([&] { return tracker.IsCurrentOwner(); }));
    // Asked from the other thread it counted nothing and warned of nothing.
    CHECK(tracker.OffOwnerCount() == 0);
    CHECK(tracker.NoOwnerCount() == 0);
    const auto obs = tracker.Check();
    CHECK(obs.verdict == Verdict::Owner);
}

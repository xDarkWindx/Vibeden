// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.13 (PD2-E5-T1): the plan of deferred framebuffer removals. The cache's own call sites
// (GetFramebufferId, TickFrame, RemoveFramebuffers) are in texture_cache.h, which no harness builds; the model below
// repeats their order and the mutants cover the plan, not that order (stated in the delivery's report).

#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/texture_cache/pending_framebuffer_removals.h"

namespace V = VideoCommon;

namespace {
/// What the texture cache does around the plan, with the scheduler's flush and the ring as observable logs.
struct Model {
    V::PendingRemovalPlan<int> plan;
    std::vector<std::string> log;
    std::vector<int> ring; ///< sentenced objects, not yet ticked out

    void Flush() { log.push_back("flush"); }
    void Drain() {
        (void)plan.Drain([this] { Flush(); }, [this](int id) { ring.push_back(id); log.push_back("sentence"); });
    }
    /// A thread that does not own the scheduler: no flush, no sentence.
    void UnmapRemove(int id) { plan.Defer(id); }
    /// E or R.
    void FlushingRemove(int id) {
        Drain();
        Flush();
        ring.push_back(id);
        log.push_back("sentence");
    }
    void GetFramebufferId() { Drain(); }
    void TickFrame() {
        Drain();
        log.push_back("tick");
        ring.clear();
    }
};
} // namespace

TEST_CASE("pending framebuffer removals: a deferred removal touches nothing until drained", "[pending-fb]") {
    Model m;
    m.UnmapRemove(7);
    m.UnmapRemove(8);
    CHECK(m.log.empty()); // no flush from the third thread
    CHECK(m.ring.empty());
    CHECK(m.plan.Size() == 2);
    CHECK_FALSE(m.plan.Empty());
}

TEST_CASE("pending framebuffer removals: the drain flushes once, then sentences in order", "[pending-fb]") {
    Model m;
    m.UnmapRemove(7);
    m.UnmapRemove(8);
    m.UnmapRemove(9);
    m.Drain();
    CHECK(m.log == std::vector<std::string>{"flush", "sentence", "sentence", "sentence"});
    CHECK(m.ring == std::vector<int>{7, 8, 9});
    CHECK(m.plan.Empty());
}

TEST_CASE("pending framebuffer removals: an empty plan drains with one check and no scheduler call", "[pending-fb]") {
    Model m;
    CHECK(m.plan.Drain([&] { m.Flush(); }, [](int) {}) == 0);
    CHECK(m.log.empty());
}

TEST_CASE("pending framebuffer removals: the drain returns how many it sentenced", "[pending-fb]") {
    V::PendingRemovalPlan<int> plan;
    plan.Defer(1);
    plan.Defer(2);
    int flushes = 0;
    CHECK(plan.Drain([&] { ++flushes; }, [](int) {}) == 2);
    CHECK(flushes == 1);
}

TEST_CASE("pending framebuffer removals: TickFrame drains before the ring ticks", "[pending-fb]") {
    Model m;
    m.UnmapRemove(5);
    m.TickFrame();
    // Sentenced and flushed first, then the tick.
    CHECK(m.log == std::vector<std::string>{"flush", "sentence", "tick"});
}

TEST_CASE("pending framebuffer removals: no duplicate when GetFramebufferId drained before TickFrame", "[pending-fb]") {
    Model m;
    m.UnmapRemove(5);
    m.GetFramebufferId();
    CHECK(m.ring == std::vector<int>{5});
    m.log.clear();
    m.TickFrame();
    CHECK(m.log == std::vector<std::string>{"tick"}); // nothing left to flush or sentence
    // A second removal after the drain is sentenced once, by the next drain.
    m.UnmapRemove(6);
    m.TickFrame();
    CHECK(m.log == std::vector<std::string>{"tick", "flush", "sentence", "tick"});
}

TEST_CASE("pending framebuffer removals: a flushing removal drains the pending ones first", "[pending-fb]") {
    Model m;
    m.UnmapRemove(1);
    m.FlushingRemove(2);
    CHECK(m.ring == std::vector<int>{1, 2});
    CHECK(m.log == std::vector<std::string>{"flush", "sentence", "flush", "sentence"});
    CHECK(m.plan.Empty());
}

TEST_CASE("pending framebuffer removals: a removal deferred during a drain stays for the next one", "[pending-fb]") {
    V::PendingRemovalPlan<int> plan;
    plan.Defer(1);
    std::vector<int> sentenced;
    CHECK(plan.Drain([] {}, [&](int id) { sentenced.push_back(id); }) == 1);
    plan.Defer(2);
    CHECK(plan.Size() == 1);
    CHECK(sentenced == std::vector<int>{1});
}

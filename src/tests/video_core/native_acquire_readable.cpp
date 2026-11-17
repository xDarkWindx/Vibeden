// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 27 (C-3, step A): video_core/engines/native_acquire_readable.h, the decision whether a fresh
// native acquire is met without the drain, the contradiction check after the drain, the counters and THE line. Run by
// tools/frame-stats-harness (-O2, ThreadSanitizer, ASan+UBSan) and its macro-read-md-mutants.py.

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/engines/native_acquire_readable.h"

namespace {
namespace R = Tegra::Engines::NativeAcquireReadable;
using R::Reason;
using Queued = VideoCommon::MacroReadSim::QueuedWrite;

constexpr std::uint32_t OpEqual = 0x1;
constexpr std::uint32_t OpMask = 0x8;

/// A gequal acquire for 10 whose word is 12 and that every condition allows.
R::Inputs Met() {
    R::Inputs in;
    in.op = R::OpAcquireGequal;
    in.value = 10;
    in.word = 12;
    in.tracker_available = true;
    in.lists_cut = true;
    return in;
}

bool Contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}
} // namespace

TEST_CASE("Native acquire readable: every condition holds, the acquire is met without the drain",
          "[native-acquire-readable]") {
    const R::Decision decision = R::Decide(Met());
    CHECK(decision.satisfied);
    CHECK(decision.reason == Reason::None);
    R::Inputs equal = Met();
    equal.word = 10; // gequal: the word equal to the value satisfies
    CHECK(R::Decide(equal).satisfied);
    R::Inputs wrapped = Met();
    wrapped.value = 0;
    wrapped.word = 0;
    CHECK(R::Decide(wrapped).satisfied);
}

TEST_CASE("Native acquire readable: each condition alone asks for the drain, with its reason", "[native-acquire-readable]") {
    using Change = void (*)(R::Inputs&);
    const std::vector<std::pair<Reason, Change>> cases{
        {Reason::NoTracker, [](R::Inputs& in) { in.tracker_available = false; }},
        {Reason::ListsOff, [](R::Inputs& in) { in.lists_cut = false; }},
        {Reason::NotGequal, [](R::Inputs& in) { in.op = OpEqual; }},
        {Reason::NotGequal, [](R::Inputs& in) { in.op = OpMask; }},
        {Reason::NotGequal, [](R::Inputs& in) { in.op = 0x2; }}, // a release, never an acquire to answer
        {Reason::Unmapped, [](R::Inputs& in) { in.word.reset(); }},
        {Reason::Unsatisfied, [](R::Inputs& in) { in.word = 9; }},
        {Reason::Unsatisfied, [](R::Inputs& in) { in.word = 0; }},
        {Reason::PageGpuWritten, [](R::Inputs& in) { in.page_gpu_written = true; }},
        {Reason::QueuedWrite, [](R::Inputs& in) { in.queued = Queued::Exact; }},
        {Reason::QueuedMaybe, [](R::Inputs& in) { in.queued = Queued::Maybe; }},
        {Reason::DispatchSince, [](R::Inputs& in) { in.dispatch_since = true; }},
        {Reason::UnrangedSince, [](R::Inputs& in) { in.unranged_since = true; }},
        {Reason::SyncpointShim, [](R::Inputs& in) { in.syncpoint_shim = true; }},
        {Reason::DelayedFences, [](R::Inputs& in) { in.delayed_fences = true; }},
    };
    for (std::size_t index = 0; index < cases.size(); ++index) {
        INFO(index);
        R::Inputs in = Met();
        cases[index].second(in);
        const R::Decision decision = R::Decide(in);
        CHECK_FALSE(decision.satisfied);
        CHECK(decision.reason == cases[index].first);
    }
}

TEST_CASE("Native acquire readable: the first reason that holds is the one counted, in the order of the enum",
          "[native-acquire-readable]") {
    // Everything wrong at once: each step clears the first reason and the next one shows.
    R::Inputs in = Met();
    in.tracker_available = false;
    in.lists_cut = false;
    in.op = OpEqual;
    in.word = 1;
    in.page_gpu_written = true;
    in.queued = Queued::Exact;
    in.dispatch_since = true;
    in.unranged_since = true;
    in.syncpoint_shim = true;
    in.delayed_fences = true;
    CHECK(R::Decide(in).reason == Reason::NoTracker);
    in.tracker_available = true;
    CHECK(R::Decide(in).reason == Reason::ListsOff);
    in.lists_cut = true;
    CHECK(R::Decide(in).reason == Reason::NotGequal);
    in.op = R::OpAcquireGequal;
    CHECK(R::Decide(in).reason == Reason::PageGpuWritten);
    in.page_gpu_written = false;
    CHECK(R::Decide(in).reason == Reason::QueuedWrite);
    in.queued = Queued::Maybe;
    CHECK(R::Decide(in).reason == Reason::QueuedMaybe);
    in.queued = Queued::None;
    CHECK(R::Decide(in).reason == Reason::DispatchSince);
    in.dispatch_since = false;
    CHECK(R::Decide(in).reason == Reason::UnrangedSince);
    in.unranged_since = false;
    CHECK(R::Decide(in).reason == Reason::SyncpointShim);
    in.syncpoint_shim = false;
    CHECK(R::Decide(in).reason == Reason::DelayedFences);
    in.delayed_fences = false;
    // The word's reasons come last: it is read only when nothing else asks for the drain.
    in.word.reset();
    CHECK(R::Decide(in).reason == Reason::Unmapped);
    in.word = 1;
    CHECK(R::Decide(in).reason == Reason::Unsatisfied);
    in.word = 11;
    CHECK(R::Decide(in).satisfied);
}

TEST_CASE("Native acquire readable: the word may be read only when no writer of the back can touch it (C3-B1)",
          "[native-acquire-readable]") {
    // The read is a plain copy: each condition that leaves a back writer possible forbids it, whatever the word.
    CHECK(R::MayReadWord(Met()));
    const std::vector<std::function<void(R::Inputs&)>> unsafe{
        [](R::Inputs& in) { in.tracker_available = false; },
        [](R::Inputs& in) { in.lists_cut = false; },
        [](R::Inputs& in) { in.op = 0x2; },
        [](R::Inputs& in) { in.page_gpu_written = true; },
        [](R::Inputs& in) { in.queued = Queued::Exact; },
        [](R::Inputs& in) { in.queued = Queued::Maybe; }, // also an unaligned or untranslatable address
        [](R::Inputs& in) { in.dispatch_since = true; },
        [](R::Inputs& in) { in.unranged_since = true; },
        [](R::Inputs& in) { in.syncpoint_shim = true; },
        [](R::Inputs& in) { in.delayed_fences = true; },
    };
    for (const auto& make_unsafe : unsafe) {
        R::Inputs in = Met();
        make_unsafe(in);
        CHECK_FALSE(R::MayReadWord(in));
        // Without the word the decision still names the writer, not "unmapped".
        in.word.reset();
        const R::Decision decision = R::Decide(in);
        CHECK_FALSE(decision.satisfied);
        CHECK(decision.reason != Reason::Unmapped);
        CHECK(decision.reason != Reason::Unsatisfied);
    }
    // The word itself never decides whether it may be read.
    R::Inputs in = Met();
    in.word.reset();
    CHECK(R::MayReadWord(in));
    in.word = 0;
    CHECK(R::MayReadWord(in));
}

TEST_CASE("Native acquire readable: the drain contradicts a met decision when unmet or when the word went down",
          "[native-acquire-readable]") {
    const R::Decision met{true, Reason::None};
    const R::Decision refused{false, Reason::DispatchSince};
    CHECK_FALSE(R::Contradicts(met, 12, true, 12));
    CHECK_FALSE(R::Contradicts(met, 12, true, 13)); // a later release raised it: still met
    CHECK(R::Contradicts(met, 12, false, 12));      // unmet after the drain (the drained read saw another value)
    CHECK(R::Contradicts(met, 12, true, 11));       // lower: a reset the decision did not see, even if still met
    CHECK(R::Contradicts(met, 12, false, 3));
    // A refused decision is never contradicted: the drained path decided anyway.
    CHECK_FALSE(R::Contradicts(refused, 12, false, 3));
    CHECK_FALSE(R::Contradicts(refused, 12, true, 11));
}

TEST_CASE("Native acquire readable: counters, take and the line", "[native-acquire-readable]") {
    R::Counters counters;
    const R::Decision met{true, Reason::None};
    R::Count(counters, met, false, false);              // met, back caught up
    R::Count(counters, met, true, false);               // met, work still queued
    R::Count(counters, met, true, true);                // met, queued, contradicted
    R::Count(counters, {false, Reason::QueuedMaybe}, true, false);
    R::Count(counters, {false, Reason::QueuedMaybe}, false, true); // a refusal is never counted as contradicted
    R::Count(counters, {false, Reason::DelayedFences}, false, false);
    const R::Totals t = R::Take(counters);
    CHECK(t.seen == 6);
    CHECK(t.satisfied == 3);
    CHECK(t.caught_up == 1);
    CHECK(t.contradicted == 1);
    CHECK(t.refused[static_cast<std::size_t>(Reason::QueuedMaybe)] == 2);
    CHECK(t.refused[static_cast<std::size_t>(Reason::DelayedFences)] == 1);
    CHECK(t.refused[static_cast<std::size_t>(Reason::None)] == 0);
    CHECK(t.refused[static_cast<std::size_t>(Reason::QueuedWrite)] == 0);
    const R::Totals again = R::Take(counters);
    CHECK(again.seen == 0);
    CHECK(again.satisfied == 0);
    CHECK(again.refused[static_cast<std::size_t>(Reason::QueuedMaybe)] == 0);

    R::Totals line_totals;
    line_totals.seen = 40;
    line_totals.satisfied = 20;
    line_totals.caught_up = 6;
    line_totals.contradicted = 2;
    for (std::size_t reason = 1; reason < R::ReasonCount; ++reason) {
        line_totals.refused[reason] = reason * 2; // reason r at r/s over 2 s
    }
    const std::string line = R::Format(line_totals, 2.0, true);
    CHECK(line.starts_with("Native acquire answer (C-3, draw-path-plan 27): native_acquire_answer=verify; "));
    CHECK(Contains(line, "fresh native acquires decided 20/s, met without the drain 10/s (back caught up 3/s, work "
                         "still queued 7/s), of those contradicted by the drain (an error) 1/s (2 in the window)"));
    CHECK(Contains(line, "; drain because: no tracker 1/s, lists off 2/s, not gequal 3/s, page GPU-written 4/s, "
                         "write queued to the word 5/s, maybe queued 6/s, dispatch since 7/s, unranged since 8/s, "
                         "syncpoint shim 9/s, delayed fences 10/s, unmapped 11/s, word unmet 12/s"));
    CHECK(line.ends_with("word unmet 12/s"));
    CHECK(R::Format(R::Totals{}, 4.0, false).starts_with(
        "Native acquire answer (C-3, draw-path-plan 27): native_acquire_answer=drain (nothing decided); fresh native "
        "acquires decided 0/s"));
    CHECK(Contains(R::Format(R::Totals{}, 0.0, true), "decided 0/s"));
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Experiment (policy render_catch_ups, docs/draw-path-plan.md 32.204): video_core/render_catch_ups.h. Run by
// tools/frame-stats-harness and its render-catch-ups-mutants.py.

#include <cstddef>
#include <cstdint>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "video_core/render_catch_ups.h"

namespace {
namespace C = VideoCommon::RenderCatchUps;

/// A payload release published at once: not a fence, relaxed ordering, nothing at its word.
constexpr C::ReleaseInputs FreeRelease() {
    C::ReleaseInputs in;
    in.payload = true;
    in.address = true;
    return in;
}

/// A flush over pages nothing touches, with every source of evidence kept.
constexpr C::FlushInputs FreeFlush() {
    C::FlushInputs in;
    in.lists_fed = true;
    in.targets_marked = true;
    return in;
}

/// The lazy lookup, counting its calls.
struct Lookup {
    bool answer{};
    int calls{};
    bool operator()() {
        ++calls;
        return answer;
    }
};

C::Release Release(const C::ReleaseInputs& in, bool foreign = false) {
    Lookup lookup{foreign};
    return C::DecideRelease(in, lookup);
}

C::Flush Flush(const C::FlushInputs& in, bool registered = false) {
    Lookup lookup{registered};
    return C::DecideFlush(in, lookup);
}

} // namespace

TEST_CASE("render_catch_ups: a payload release published at once is cut", "[render-catch-ups]") {
    CHECK(Release(FreeRelease()) == C::Release::Cut);
    // A fence released at once (no delayed fences) is published in place too.
    auto fence = FreeRelease();
    fence.is_fence = true;
    fence.ordering_accurate = true; // a fence does not go through the ordering's sync operation
    CHECK(Release(fence) == C::Release::Cut);
}

TEST_CASE("render_catch_ups: a release that reaches the scheduler, the fence manager's queues or R's streamers catches up",
          "[render-catch-ups]") {
    auto in = FreeRelease();
    in.fatal_halt = true;
    CHECK(Release(in) == C::Release::Halted);

    in = FreeRelease();
    in.payload = false;
    CHECK(Release(in) == C::Release::NotPayload);

    in = FreeRelease();
    in.address = false;
    CHECK(Release(in) == C::Release::NoAddress);

    in = FreeRelease();
    in.landing_fenced = true;
    CHECK(Release(in) == C::Release::LandingFenced);
    in.is_fence = true;
    CHECK(Release(in) == C::Release::LandingFenced);

    in = FreeRelease();
    in.is_fence = true;
    in.fences_delayed = true;
    CHECK(Release(in) == C::Release::FenceDelayed);

    in = FreeRelease();
    in.ordering_accurate = true;
    CHECK(Release(in) == C::Release::OrderingAccurate);
    // Delayed fences do not touch a report that is not a fence (it is published early).
    in = FreeRelease();
    in.fences_delayed = true;
    CHECK(Release(in) == C::Release::Cut);

    in = FreeRelease();
    in.posted_report = true;
    CHECK(Release(in) == C::Release::PostedReport);

    CHECK(Release(FreeRelease(), true) == C::Release::ForeignReport);
}

TEST_CASE("render_catch_ups: the first reason wins and the address map is asked only last", "[render-catch-ups]") {
    C::ReleaseInputs in;
    in.fatal_halt = true; // everything else against it too
    in.landing_fenced = true;
    in.is_fence = true;
    in.fences_delayed = true;
    in.posted_report = true;
    Lookup lookup{true};
    CHECK(C::DecideRelease(in, lookup) == C::Release::Halted);
    in.fatal_halt = false;
    CHECK(C::DecideRelease(in, lookup) == C::Release::NotPayload);
    in.payload = true;
    CHECK(C::DecideRelease(in, lookup) == C::Release::NoAddress);
    in.address = true;
    CHECK(C::DecideRelease(in, lookup) == C::Release::LandingFenced);
    in.landing_fenced = false;
    CHECK(C::DecideRelease(in, lookup) == C::Release::FenceDelayed);
    in.fences_delayed = false;
    CHECK(C::DecideRelease(in, lookup) == C::Release::PostedReport);
    CHECK(lookup.calls == 0);
    in.posted_report = false;
    CHECK(C::DecideRelease(in, lookup) == C::Release::ForeignReport);
    CHECK(lookup.calls == 1);
    lookup.answer = false;
    CHECK(C::DecideRelease(in, lookup) == C::Release::Cut);
    CHECK(lookup.calls == 2);
}

TEST_CASE("render_catch_ups: a flush over pages nothing touches is cut", "[render-catch-ups]") {
    CHECK(Flush(FreeFlush()) == C::Flush::Cut);
}

TEST_CASE("render_catch_ups: a flush with anything to download or anything posted over its pages catches up",
          "[render-catch-ups]") {
    auto in = FreeFlush();
    in.fatal_halt = true;
    CHECK(Flush(in) == C::Flush::Halted);
    in = FreeFlush();
    in.empty = true;
    CHECK(Flush(in) == C::Flush::Empty);
    in = FreeFlush();
    in.lists_fed = false;
    CHECK(Flush(in) == C::Flush::ListsNotFed);
    in = FreeFlush();
    in.targets_marked = false;
    CHECK(Flush(in) == C::Flush::TargetsUnmarked);
    in = FreeFlush();
    in.marking_uncertain = true;
    CHECK(Flush(in) == C::Flush::MarkingUncertain);
    in = FreeFlush();
    in.posted_report = true;
    CHECK(Flush(in) == C::Flush::PostedReport);
    in = FreeFlush();
    in.image = true;
    CHECK(Flush(in) == C::Flush::Image);
    in = FreeFlush();
    in.render_target = true;
    CHECK(Flush(in) == C::Flush::RenderTarget);
    in = FreeFlush();
    in.gpu_written = true;
    CHECK(Flush(in) == C::Flush::GpuWritten);
    CHECK(Flush(FreeFlush(), true) == C::Flush::RegisteredReport);
}

TEST_CASE("render_catch_ups: a flush's first reason wins and the query cache is asked only last", "[render-catch-ups]") {
    C::FlushInputs in;
    in.fatal_halt = true;
    in.empty = true;
    in.marking_uncertain = true;
    in.posted_report = true;
    in.image = true;
    in.render_target = true;
    in.gpu_written = true;
    Lookup lookup{true};
    CHECK(C::DecideFlush(in, lookup) == C::Flush::Halted);
    in.fatal_halt = false;
    CHECK(C::DecideFlush(in, lookup) == C::Flush::Empty);
    in.empty = false;
    CHECK(C::DecideFlush(in, lookup) == C::Flush::ListsNotFed);
    in.lists_fed = true;
    CHECK(C::DecideFlush(in, lookup) == C::Flush::TargetsUnmarked);
    in.targets_marked = true;
    CHECK(C::DecideFlush(in, lookup) == C::Flush::MarkingUncertain);
    in.marking_uncertain = false;
    CHECK(C::DecideFlush(in, lookup) == C::Flush::PostedReport);
    in.posted_report = false;
    CHECK(C::DecideFlush(in, lookup) == C::Flush::Image);
    in.image = false;
    CHECK(C::DecideFlush(in, lookup) == C::Flush::RenderTarget);
    in.render_target = false;
    CHECK(C::DecideFlush(in, lookup) == C::Flush::GpuWritten);
    CHECK(lookup.calls == 0);
    in.gpu_written = false;
    CHECK(C::DecideFlush(in, lookup) == C::Flush::RegisteredReport);
    CHECK(lookup.calls == 1);
    lookup.answer = false;
    CHECK(C::DecideFlush(in, lookup) == C::Flush::Cut);
    CHECK(lookup.calls == 2);
}

TEST_CASE("render_catch_ups: the action of a verdict in each mode", "[render-catch-ups]") {
    CHECK(C::ActionOf(C::Mode::All, true) == C::Action::CatchUp);
    CHECK(C::ActionOf(C::Mode::All, false) == C::Action::CatchUp);
    CHECK(C::ActionOf(C::Mode::Cut, true) == C::Action::Skip);
    CHECK(C::ActionOf(C::Mode::Cut, false) == C::Action::CatchUp);
    CHECK(C::ActionOf(C::Mode::Verify, true) == C::Action::Verify);
    CHECK(C::ActionOf(C::Mode::Verify, false) == C::Action::CatchUp);
}

TEST_CASE("render_catch_ups: counters, the verify alarm and its log budget", "[render-catch-ups]") {
    C::Counters c;
    C::NoteRelease(c, C::Release::Cut, true, true);
    C::NoteRelease(c, C::Release::Cut, false, true);
    C::NoteRelease(c, C::Release::ForeignReport, true, true);
    C::NoteRelease(c, C::Release::Cut, true, false); // below the line's level: nothing
    C::NoteFlush(c, C::Flush::Cut, true, true);
    C::NoteFlush(c, C::Flush::Cut, false, true);
    C::NoteFlush(c, C::Flush::GpuWritten, true, true);
    C::NoteFlush(c, C::Flush::GpuWritten, false, true);
    C::NoteFlush(c, C::Flush::Cut, true, false);
    CHECK_FALSE(C::NoteCompared(c, false));
    for (std::uint64_t i = 0; i < C::kLoggedDifferences; ++i) {
        CHECK(C::NoteCompared(c, true));
    }
    CHECK_FALSE(C::NoteCompared(c, true)); // past the budget: counted, not logged
    c.not_compared.fetch_add(3);

    auto t = C::Take(c);
    CHECK(t.release[static_cast<std::size_t>(C::Release::Cut)] == 2);
    CHECK(t.release[static_cast<std::size_t>(C::Release::ForeignReport)] == 1);
    CHECK(t.release_cut_behind == 1);
    CHECK(t.flush[static_cast<std::size_t>(C::Flush::Cut)] == 2);
    CHECK(t.flush[static_cast<std::size_t>(C::Flush::GpuWritten)] == 2);
    CHECK(t.flush_cut_behind == 1);
    CHECK(t.compared == C::kLoggedDifferences + 2);
    CHECK(t.not_compared == 3);
    CHECK(t.differences == C::kLoggedDifferences + 1);
    CHECK(t.differences_total == C::kLoggedDifferences + 1);
    CHECK(t.Alarm());

    // A second window starts from zero but keeps the total.
    t = C::Take(c);
    CHECK(t.release[0] == 0);
    CHECK(t.flush[0] == 0);
    CHECK(t.release_cut_behind == 0);
    CHECK(t.flush_cut_behind == 0);
    CHECK(t.compared == 0);
    CHECK(t.not_compared == 0);
    CHECK(t.differences == 0);
    CHECK(t.differences_total == C::kLoggedDifferences + 1);
    CHECK_FALSE(t.Alarm());
}

TEST_CASE("render_catch_ups: the line", "[render-catch-ups]") {
    C::Totals t;
    t.release[static_cast<std::size_t>(C::Release::Cut)] = 3000;
    t.release_cut_behind = 1000;
    t.release[static_cast<std::size_t>(C::Release::NotPayload)] = 400;
    t.release[static_cast<std::size_t>(C::Release::ForeignReport)] = 20;
    t.flush[static_cast<std::size_t>(C::Flush::Cut)] = 1200;
    t.flush_cut_behind = 600;
    t.flush[static_cast<std::size_t>(C::Flush::GpuWritten)] = 200;
    t.flush[static_cast<std::size_t>(C::Flush::RegisteredReport)] = 2;
    t.compared = 40;
    t.not_compared = 4;
    t.differences = 1;
    t.differences_total = 5;
    CHECK(C::Format(t, 2.0, C::Mode::Verify) ==
          "Render catch-ups (render_catch_ups=verify): releases cut 1500/s (R behind 500/s), caught up by reason: halted "
          "0/s, not payload 200/s, no address 0/s, fenced landing 0/s, delayed fence 0/s, accurate ordering 0/s, posted "
          "report 0/s, other counter's report 10/s; flushes cut 600/s (R behind 300/s), caught up by reason: halted 0/s, "
          "empty 0/s, lists not fed 0/s, targets not marked 0/s, marking uncertain 0/s, posted report 0/s, image page "
          "0/s, render target 0/s, GPU-written page 100/s, registered report 1/s; verify: compared 20/s, flushes over 64 "
          "KiB not compared 2/s, differences (must be 0) 1 in the window, 5 in total");
    CHECK(C::Format(t, 0.0, C::Mode::Cut).starts_with("Render catch-ups (render_catch_ups=cut): releases cut 0/s"));
    CHECK(std::string{C::ModeName(C::Mode::All)} == "all");
    CHECK(std::string{C::ModeName(C::Mode::Cut)} == "cut");
}

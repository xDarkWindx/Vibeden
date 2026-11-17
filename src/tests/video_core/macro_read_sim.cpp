// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 14.1 (MD-0): video_core/macro_read_sim.h, the classification of a macro's memory reads under the
// rules of the draft mechanism, and the line the emulator logs. Run by tools/frame-stats-harness (-O2, ThreadSanitizer,
// ASan+UBSan) and its macro-read-mutants.py.

#include <cstdint>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/macro_read_sim.h"

namespace {
namespace M = VideoCommon::MacroReadSim;
using M::Reason;

constexpr std::uint64_t Page = 0x10000; // a page-aligned GPU address

bool Contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

std::uint64_t Count(const M::Totals& t, Reason reason) {
    return t.reasons[static_cast<std::size_t>(reason)];
}

/// A simulation whose page at `Page` has a snapshot at position 100.
M::Simulation Snapped() {
    M::Simulation sim;
    CHECK(sim.OnRead(Page, 4, 100) == Reason::NoSnapshot);
    return sim;
}
} // namespace

TEST_CASE("Macro read simulation: no snapshot, then a hit while nothing was sent", "[macro-read-sim]") {
    M::Simulation sim;
    CHECK(sim.OnRead(Page, 4, 100) == Reason::NoSnapshot);
    CHECK(sim.OnRead(Page, 4, 100) == Reason::Hit);
    CHECK(sim.OnRead(Page + 8, 2, 150) == Reason::Hit); // other words of the same page
    // A page beside it has no snapshot; a read across both has no snapshot of the second.
    CHECK(sim.OnRead(Page + 0xff8, 4, 160) == Reason::NoSnapshot);
    const M::Totals t = sim.Take();
    CHECK(t.reads == 4);
    CHECK(t.words == 14);
    CHECK(Count(t, Reason::NoSnapshot) == 2);
    CHECK(Count(t, Reason::Hit) == 2);
    CHECK(t.pages == 2); // the page of Page and the page after it, snapshotted by the read across both
}

TEST_CASE("Macro read simulation: the reasons come in the order of 14.1", "[macro-read-sim]") {
    // Everything noted after the snapshot at 100: each reason must win over the ones below it.
    const auto everything = [](M::Simulation& sim) {
        sim.NoteUnranged(110);
        sim.NoteDispatch(111);
        sim.NoteUpload(Page, 112);
        sim.NoteReport(Page + 16, 113);
    };
    {
        M::Simulation sim = Snapped();
        everything(sim);
        CHECK(sim.OnRead(Page, 8, 120) == Reason::Unranged);
    }
    {
        M::Simulation sim = Snapped();
        sim.NoteDispatch(111);
        sim.NoteUpload(Page, 112);
        CHECK(sim.OnRead(Page, 8, 120) == Reason::Dispatch);
    }
    {
        // Collision wins over a report: a word of the read is unknown.
        M::Simulation sim(4, 16);
        CHECK(sim.OnRead(Page, 4, 100) == Reason::NoSnapshot);
        sim.NoteReport(Page, 112);
        sim.NoteUpload(Page + 16, 113); // the cell of key (Page + 16) / 4 is the cell of the first report word
        CHECK(sim.OnRead(Page, 4, 120) == Reason::Collision);
    }
    {
        // A report in the words wins over uploads that cover all the others.
        M::Simulation sim = Snapped();
        sim.NoteUpload(Page, 112);
        sim.NoteUpload(Page + 4, 113);
        sim.NoteReport(Page + 8, 114);
        CHECK(sim.OnRead(Page, 4, 120) == Reason::Written);
    }
    {
        // An unaligned read is unknown only after the reasons above it: an unranged writer or a dispatch wins.
        M::Simulation sim = Snapped();
        sim.NoteUnranged(110);
        CHECK(sim.OnRead(Page + 2, 1, 120) == Reason::Unranged);
        M::Simulation dispatch = Snapped();
        dispatch.NoteDispatch(110);
        CHECK(dispatch.OnRead(Page + 2, 1, 120) == Reason::Dispatch);
    }
    {
        // No snapshot wins over everything, in the same simulation (the page after has none).
        M::Simulation sim = Snapped();
        everything(sim);
        CHECK(sim.OnRead(Page + 0x1000, 4, 120) == Reason::NoSnapshot);
    }
}

TEST_CASE("Macro read simulation: a miss takes a new snapshot, a hit and a forwardable read do not", "[macro-read-sim]") {
    M::Simulation sim = Snapped();
    sim.NoteReport(Page, 110);
    CHECK(sim.OnRead(Page, 4, 120) == Reason::Written);
    // The miss took the snapshot at 120: the report at 110 is before it.
    CHECK(sim.OnRead(Page, 4, 130) == Reason::Hit);
    // A dispatch after the snapshot: a miss again, and the snapshot moves to 150.
    sim.NoteDispatch(140);
    CHECK(sim.OnRead(Page, 4, 150) == Reason::Dispatch);
    CHECK(sim.OnRead(Page, 4, 160) == Reason::Hit);
    // A forwardable read keeps the snapshot: the upload stays "since" for the next read too.
    sim.NoteUpload(Page, 170);
    CHECK(sim.OnRead(Page, 1, 180) == Reason::Forwardable);
    CHECK(sim.OnRead(Page, 1, 190) == Reason::Forwardable);
    // A hit keeps it as well: the dispatch at 200 is after the snapshot of 150, so the first read of it misses.
    sim.NoteDispatch(200);
    CHECK(sim.OnRead(Page + 8, 1, 210) == Reason::Dispatch);
    const M::Totals t = sim.Take();
    CHECK(Count(t, Reason::Hit) == 2);
    CHECK(Count(t, Reason::Forwardable) == 2);
    CHECK(Count(t, Reason::Dispatch) == 2);
}

TEST_CASE("Macro read simulation: forwardable needs an upload over every word read", "[macro-read-sim]") {
    M::Simulation sim = Snapped();
    sim.NoteUpload(Page, 110);
    sim.NoteUpload(Page + 4, 111);
    CHECK(sim.OnRead(Page, 2, 120) == Reason::Forwardable);
    // One more word that no upload covered: the read is not forwardable (and the miss takes a new snapshot).
    CHECK(sim.OnRead(Page, 3, 130) == Reason::Written);
    CHECK(sim.OnRead(Page, 3, 140) == Reason::Hit);
    // A later upload over a report on the same word: the last write is the upload's.
    sim.NoteReport(Page + 32, 150);
    sim.NoteUpload(Page + 32, 151);
    sim.NoteUpload(Page + 36, 152);
    sim.NoteUpload(Page + 40, 153);
    sim.NoteUpload(Page + 44, 154);
    CHECK(sim.OnRead(Page + 32, 4, 160) == Reason::Forwardable);
    // A report covers its 16 bytes: a read of its last word alone is a read of a written word.
    sim.NoteReport(Page + 64, 170);
    CHECK(sim.OnRead(Page + 76, 1, 180) == Reason::Written);
    const M::Totals t = sim.Take();
    CHECK(t.uploads == 6);
    CHECK(t.reports == 2);
}

TEST_CASE("Macro read simulation: a cell taken by another word is unknown only when it is newer than the snapshot",
          "[macro-read-sim]") {
    // Four noted-word cells: the keys Page / 4 and Page / 4 + 4 share one.
    {
        M::Simulation sim(4, 16);
        sim.OnRead(Page, 1, 100);
        sim.NoteUpload(Page, 90);      // before the snapshot
        sim.NoteUpload(Page + 16, 95); // takes the cell, still before the snapshot
        CHECK(sim.OnRead(Page, 1, 110) == Reason::Hit);
    }
    {
        M::Simulation sim(4, 16);
        sim.OnRead(Page, 1, 100);
        sim.NoteUpload(Page, 90);
        sim.NoteUpload(Page + 16, 105); // newer than the snapshot: the write of Page may have been lost
        CHECK(sim.OnRead(Page, 1, 110) == Reason::Collision);
    }
    {
        // The same cell holding the word itself is not a collision.
        M::Simulation sim(4, 16);
        sim.OnRead(Page, 1, 100);
        sim.NoteUpload(Page, 105);
        CHECK(sim.OnRead(Page, 1, 110) == Reason::Forwardable);
    }
    {
        // An unaligned read cannot be keyed by word.
        M::Simulation sim = Snapped();
        CHECK(sim.OnRead(Page + 2, 1, 110) == Reason::Collision);
    }
}

TEST_CASE("Macro read simulation: since means a position greater than the snapshot's", "[macro-read-sim]") {
    // Events at the snapshot's position are before it (the entry was committed by then); one more is after it.
    M::Simulation sim = Snapped();
    sim.NoteUnranged(100);
    sim.NoteDispatch(100);
    sim.NoteUpload(Page, 100);
    sim.NoteReport(Page + 16, 100);
    sim.NoteDraw(100);
    sim.NoteDeferred(100);
    CHECK(sim.OnRead(Page, 8, 110) == Reason::Hit);
    CHECK(sim.OnRead(Page, 8, 111) == Reason::Hit);
    M::Totals t = sim.Take();
    CHECK(t.hit_by[0] == 2); // neither a draw nor a deferred call since
    M::Simulation after = Snapped();
    after.NoteUnranged(101);
    CHECK(after.OnRead(Page, 8, 110) == Reason::Unranged);
    M::Simulation dispatch = Snapped();
    dispatch.NoteDispatch(101);
    CHECK(dispatch.OnRead(Page, 8, 110) == Reason::Dispatch);
    M::Simulation upload = Snapped();
    upload.NoteUpload(Page, 101);
    CHECK(upload.OnRead(Page, 1, 110) == Reason::Forwardable);
    M::Simulation report = Snapped();
    report.NoteReport(Page, 101);
    CHECK(report.OnRead(Page, 1, 110) == Reason::Written);
}

TEST_CASE("Macro read simulation: hits and forwardable reads by the draw and the deferred call since", "[macro-read-sim]") {
    M::Simulation sim = Snapped(); // snapshot at 100
    CHECK(sim.OnRead(Page, 1, 101) == Reason::Hit);
    sim.NoteDraw(110);
    CHECK(sim.OnRead(Page, 1, 111) == Reason::Hit);
    sim.NoteDeferred(120);
    CHECK(sim.OnRead(Page, 1, 121) == Reason::Hit);
    // A new snapshot, then only a deferred call.
    sim.NoteDispatch(130);
    CHECK(sim.OnRead(Page, 1, 131) == Reason::Dispatch);
    sim.NoteDeferred(140);
    CHECK(sim.OnRead(Page, 1, 141) == Reason::Hit);
    // A new snapshot, a draw and an upload that covers the word.
    sim.NoteDispatch(150);
    CHECK(sim.OnRead(Page, 1, 151) == Reason::Dispatch);
    sim.NoteDraw(160);
    sim.NoteUpload(Page, 161);
    CHECK(sim.OnRead(Page, 1, 162) == Reason::Forwardable);
    sim.NoteDeferred(170);
    CHECK(sim.OnRead(Page, 1, 171) == Reason::Forwardable);
    const M::Totals t = sim.Take();
    // Index = draw * 2 + deferred.
    CHECK(t.hit_by[0] == 1);
    CHECK(t.hit_by[2] == 1);
    CHECK(t.hit_by[3] == 1);
    CHECK(t.hit_by[1] == 1);
    CHECK(t.forwardable_by[2] == 1);
    CHECK(t.forwardable_by[3] == 1);
    CHECK(t.forwardable_by[0] == 0);
    CHECK(t.forwardable_by[1] == 0);
}

TEST_CASE("Macro read simulation: a read across pages uses the oldest snapshot", "[macro-read-sim]") {
    M::Simulation sim;
    sim.OnRead(Page, 1, 100);
    sim.OnRead(Page + 0x1000, 1, 200);
    sim.NoteDispatch(150); // after the first page's snapshot, before the second's
    CHECK(sim.OnRead(Page + 0xffc, 2, 300) == Reason::Dispatch);
    // Both pages have the snapshot at 300 now.
    CHECK(sim.OnRead(Page + 0xffc, 2, 310) == Reason::Hit);
    // Each word is judged by the snapshot of its own page: an upload before the second page's snapshot is in it already.
    M::Simulation own;
    own.OnRead(Page, 1, 100);
    own.OnRead(Page + 0x1000, 1, 200);
    own.NoteUpload(Page + 0x1000, 150);
    CHECK(own.OnRead(Page + 0xffc, 2, 300) == Reason::Hit);
    // A cell taken by another page forgets the snapshot of the first.
    M::Simulation small(16, 2);
    small.OnRead(Page, 1, 100);
    small.OnRead(Page + 0x2000, 1, 110); // the same page cell
    CHECK(small.OnRead(Page, 1, 120) == Reason::NoSnapshot);
    const M::Totals replaced = small.Take();
    CHECK(replaced.snapshots_replaced == 2);
    CHECK(replaced.pages == 1);
}

TEST_CASE("Macro read simulation: a reset forgets what was noted", "[macro-read-sim]") {
    M::Simulation sim = Snapped();
    sim.NoteUnranged(110);
    sim.Reset();
    CHECK(sim.OnRead(Page, 4, 5) == Reason::NoSnapshot);
    CHECK(sim.OnRead(Page, 4, 6) == Reason::Hit);
    CHECK(sim.Take().reads == 2);
}

TEST_CASE("Macro read simulation: publish, take and the line", "[macro-read-sim]") {
    M::Simulation sim = Snapped();
    sim.NoteUpload(Page, 110);
    sim.NoteReport(Page + 16, 111);
    sim.NoteDraw(112);
    CHECK(sim.OnRead(Page, 1, 120) == Reason::Forwardable);
    CHECK(sim.OnRead(Page + 16, 4, 121) == Reason::Written);
    CHECK(sim.OnRead(Page + 16, 4, 122) == Reason::Hit);
    M::Counters counters;
    M::Publish(sim, counters);
    // Published once: the simulation starts counting again, the counters add.
    sim.NoteDeferred(130);
    CHECK(sim.OnRead(Page + 16, 4, 131) == Reason::Hit);
    M::Publish(sim, counters);
    const M::Totals t = M::TakeCounters(counters);
    CHECK(t.reads == 5);
    CHECK(t.words == 4 + 1 + 4 + 4 + 4);
    CHECK(Count(t, Reason::NoSnapshot) == 1);
    CHECK(Count(t, Reason::Forwardable) == 1);
    CHECK(Count(t, Reason::Written) == 1);
    CHECK(Count(t, Reason::Hit) == 2);
    CHECK(t.hit_by[0] == 1);
    CHECK(t.hit_by[1] == 1);
    CHECK(t.forwardable_by[2] == 1);
    CHECK(t.uploads == 1);
    CHECK(t.reports == 1);
    CHECK(t.pages == 1);
    // The take emptied the counts; the gauge stays.
    const M::Totals again = M::TakeCounters(counters);
    CHECK(again.reads == 0);
    CHECK(again.pages == 1);

    // The line, over a window of 10 seconds: rates are per second, the page count is a count.
    M::Totals w;
    w.reads = 1000;
    w.words = 2500;
    w.reasons = {10, 20, 30, 40, 50, 60, 790};
    w.hit_by = {100, 200, 300, 190};
    w.forwardable_by = {10, 20, 30, 0};
    w.uploads = 5000;
    w.reports = 70;
    w.snapshots_replaced = 3;
    w.pages = 12;
    const std::string line = M::FormatMacroReads(w, 10.0);
    CHECK(line.rfind("Macro memory read simulation (MD-0, draw-path-plan 14.1; every read still drains): reads 100/s, "
                     "2.5 words each; pages with a snapshot 12 (3 replaced by another page); ",
                     0) == 0);
    CHECK(Contains(line, "no snapshot 1/s, unranged writer since 2/s, compute dispatch since 3/s, table collision 4/s, "
                         "noted write that is not an upload over all the words 5/s, forwardable 6/s, hit 79/s"));
    CHECK(Contains(line, "hits by what was sent since the snapshot: draw+deferred 19/s, draw only 30/s, deferred only 20/s, "
                         "neither 10/s"));
    CHECK(Contains(line, "forwardable: draw+deferred 0/s, draw only 3/s, deferred only 2/s, neither 1/s"));
    CHECK(Contains(line, "noted per s: upload words 500/s, reports 7/s"));
    // No reads: no division by zero.
    const std::string quiet = M::FormatMacroReads(M::Totals{}, 10.0);
    CHECK(Contains(quiet, "reads 0/s, 0.0 words each"));
}

TEST_CASE("Macro read simulation: the tracker names what dropped a snapshot and classifies as if it had not",
          "[macro-read-sim]") {
    using M::Source;
    const std::vector<M::Segment> read{{Page, 4}};
    const std::vector<M::Segment> across{{Page + 0x1000 - 8, 4}};
    M::Tracker tracker(1 << 6, 1 << 4);
    std::uint64_t oldest = 0;
    tracker.Snapshot(read, 100, 7);
    // Untagged until a source is noted; a note without a source keeps the last one (the simulation's notes have none).
    tracker.NoteUnranged(101);
    CHECK(tracker.InvalidatedBy(read, 7).source == Source::Untagged);
    tracker.NoteUnrangedSource(Source::Engine2D);
    M::Invalidation cause = tracker.InvalidatedBy(read, 7);
    CHECK(cause.source == Source::Engine2D);
    CHECK_FALSE(cause.both);
    CHECK(cause.complete);
    CHECK(tracker.Classify(read, 7, oldest, nullptr) == Reason::Unranged);
    CHECK(tracker.ClassifyStale(read, 7, nullptr) == Reason::Hit);
    // A host wait since: it wins, with both.
    tracker.NoteHostWait();
    tracker.NoteHostWaitSource(Source::HostWaitListCut);
    cause = tracker.InvalidatedBy(read, 7);
    CHECK(cause.source == Source::HostWaitListCut);
    CHECK(cause.both);
    CHECK(tracker.ClassifyStale(read, 7, nullptr) == Reason::Hit);
    // Another address space or a page without a snapshot: incomplete.
    CHECK_FALSE(tracker.InvalidatedBy(read, 8).complete);
    CHECK_FALSE(tracker.InvalidatedBy(across, 7).complete);
    CHECK(tracker.ClassifyStale(across, 7, nullptr) == Reason::NoSnapshot);
    // The stale classification still sees the later reasons, and the forwards.
    std::uint32_t forward[4]{};
    for (std::uint32_t word = 0; word < 4; ++word) {
        tracker.NoteUpload(Page + word * 4, 40 + word, 102);
    }
    CHECK(tracker.ClassifyStale(read, 7, forward) == Reason::Forwardable);
    CHECK(forward[3] == 43);
    tracker.NoteDispatch(103);
    CHECK(tracker.ClassifyStale(read, 7, nullptr) == Reason::Dispatch);
    // A new snapshot is valid again; a reset forgets the sources.
    tracker.Snapshot(read, 104, 7);
    CHECK(tracker.Classify(read, 7, oldest, nullptr) == Reason::Hit);
    tracker.Reset();
    tracker.Snapshot(read, 1, 7);
    tracker.NoteHostWait();
    CHECK(tracker.InvalidatedBy(read, 7).source == Source::Untagged);
}

TEST_CASE("Macro read tracker: the relaxed classification ignores host waits, unranged notes and dispatches, not the "
          "noted writes",
          "[macro-read-sim]") {
    using M::Segment;
    M::Tracker tracker(1 << 10, 1 << 6);
    const std::vector<Segment> read{{Page, 4}};
    const std::vector<Segment> across{{Page + 0x1000 - 8, 2}, {Page + 0x1000, 2}};
    tracker.Snapshot(read, 100, 7);
    tracker.Snapshot({{Page + 0x2000, 1}}, 90, 7); // another page, older
    tracker.NoteHostWait();
    tracker.NoteUnranged(101);
    tracker.NoteDispatch(102);
    M::Relaxed relaxed = tracker.ClassifyRelaxed(read, 7, nullptr);
    CHECK(relaxed.complete);
    CHECK(relaxed.oldest == 100);
    CHECK(relaxed.reason == Reason::Hit);
    // The oldest over every page read, in either order.
    CHECK(tracker.ClassifyRelaxed({{Page, 1}, {Page + 0x2000, 1}}, 7, nullptr).oldest == 90);
    CHECK(tracker.ClassifyRelaxed({{Page + 0x2000, 1}, {Page, 1}}, 7, nullptr).oldest == 90);
    // Incomplete: a page without a snapshot, or one of another address space.
    CHECK_FALSE(tracker.ClassifyRelaxed(across, 7, nullptr).complete);
    CHECK_FALSE(tracker.ClassifyRelaxed(read, 8, nullptr).complete);
    // The noted writes: forwardable, written, collision.
    std::uint32_t forward[4]{};
    for (std::uint32_t word = 0; word < 4; ++word) {
        tracker.NoteUpload(Page + word * 4, 40 + word, 103);
    }
    relaxed = tracker.ClassifyRelaxed(read, 7, forward);
    CHECK(relaxed.reason == Reason::Forwardable);
    CHECK(forward[2] == 42);
    tracker.NoteWrite(Page + 8, 4, 104);
    CHECK(tracker.ClassifyRelaxed(read, 7, nullptr).reason == Reason::Written);
    tracker.NoteUpload(Page + (1 << 10) * 4, 1, 105); // the cell of the first word, another word
    CHECK(tracker.ClassifyRelaxed(read, 7, nullptr).reason == Reason::Collision);
    // A write at the snapshot's position is not since.
    tracker.Snapshot(read, 105, 7);
    CHECK(tracker.ClassifyRelaxed(read, 7, nullptr).reason == Reason::Hit);
    // An unaligned read is unknown.
    CHECK(tracker.ClassifyRelaxed({{Page + 2, 1}}, 7, nullptr).reason == Reason::Collision);
}

TEST_CASE("Macro read tracker: the first blocker under the relaxed rules", "[macro-read-sim]") {
    using M::Blocker;
    const M::Relaxed hit{true, 100, Reason::Hit};
    const M::RelaxedNotes none{};
    CHECK(M::FirstBlocker(hit, none, 0) == Blocker::None);
    CHECK(M::FirstBlocker({true, 100, Reason::Forwardable}, none, 0) == Blocker::None);
    CHECK(M::FirstBlocker({true, 100, Reason::Written}, none, 0) == Blocker::Written);
    CHECK(M::FirstBlocker({true, 100, Reason::Collision}, none, 0) == Blocker::Written);
    // Each note counts only above the oldest snapshot.
    CHECK(M::FirstBlocker(hit, {100, 100, 100}, 0) == Blocker::None);
    CHECK(M::FirstBlocker(hit, {101, 0, 0}, 0) == Blocker::UnrangedOther);
    CHECK(M::FirstBlocker(hit, {0, 101, 0}, 0) == Blocker::Upload);
    CHECK(M::FirstBlocker(hit, {0, 0, 101}, 100) == Blocker::LaunchQueued);
    CHECK(M::FirstBlocker(hit, {0, 0, 101}, 101) == Blocker::LaunchRan);
    CHECK(M::FirstBlocker(hit, {0, 0, 101}, 200) == Blocker::LaunchRan);
    // The order.
    CHECK(M::FirstBlocker({true, 100, Reason::Written}, {101, 101, 101}, 0) == Blocker::Written);
    CHECK(M::FirstBlocker(hit, {101, 101, 101}, 0) == Blocker::UnrangedOther);
    CHECK(M::FirstBlocker(hit, {0, 101, 101}, 0) == Blocker::Upload);
}

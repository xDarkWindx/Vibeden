// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdint>
#include <optional>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "video_core/engines/acquire_answer.h"

namespace {

namespace A = Tegra::Engines::AcquireAnswer;

// Every condition before the notes holds: a gequal acquire of `value`, nothing queued.
A::Inputs Ready(std::uint32_t value) {
    A::Inputs in;
    in.op = A::OpAcquireGequal;
    in.value = value;
    in.front_macros = true;
    in.releases_land_at_once = true;
    in.lists_fed = true;
    in.translated = true;
    return in;
}

struct Reader {
    std::optional<std::uint32_t> word;
    int calls = 0;
    std::optional<std::uint32_t> operator()() {
        ++calls;
        return word;
    }
};

} // namespace

TEST_CASE("AcquireAnswer notes: the last release of a word decides while queued, nothing once the back ran it",
          "[acquire-answer]") {
    A::ReleaseNotes notes;
    CHECK(notes.At(0x1000, 0).kind == A::QueuedKind::None);
    notes.Note(0x1000, 5, true, 100);
    {
        const A::Queued q = notes.At(0x1000, 99);
        CHECK(q.kind == A::QueuedKind::Known);
        CHECK(q.payload == 5);
        CHECK(q.position == 100);
    }
    // Ran: the position is at or below the consumed one.
    CHECK(notes.At(0x1000, 100).kind == A::QueuedKind::None);
    // The last note replaces the earlier one of the same word.
    notes.Note(0x1000, 3, true, 120);
    CHECK(notes.At(0x1000, 110).payload == 3);
    notes.Note(0x1000, 0, false, 130);
    CHECK(notes.At(0x1000, 110).kind == A::QueuedKind::Unknown);
    // Another word in another slot is not touched.
    CHECK(notes.At(0x1004, 0).kind == A::QueuedKind::None);
    notes.Reset();
    CHECK(notes.At(0x1000, 0).kind == A::QueuedKind::None);
}

TEST_CASE("AcquireAnswer notes: an evicted note is never taken for nothing queued", "[acquire-answer]") {
    A::ReleaseNotes notes;
    // Two words with the same slot, found by search over the table's fold.
    const std::uint64_t first = 0x1000;
    const std::uint64_t key = first >> 2;
    const auto slot = [](std::uint64_t k) { return (k ^ (k >> A::ReleaseNotes::SlotBits)) & (A::ReleaseNotes::Slots - 1); };
    std::uint64_t other_key = key + 1;
    while (slot(other_key) != slot(key)) {
        ++other_key;
    }
    const std::uint64_t second = other_key << 2;
    notes.Note(first, 7, true, 100);
    notes.Note(second, 9, true, 200);
    // Ours may still be queued under the other word's queued note.
    const A::Queued evicted = notes.At(first, 150);
    CHECK(evicted.kind == A::QueuedKind::Evicted);
    CHECK(notes.At(second, 150).payload == 9);
    // Once the other word's note ran, ours (older) ran too.
    CHECK(notes.At(first, 200).kind == A::QueuedKind::None);
}

TEST_CASE("AcquireAnswer notes: a 16-byte release writes the payload as 64 bits and an unknown timestamp; unaligned is "
          "unknown",
          "[acquire-answer]") {
    A::ReleaseNotes notes;
    notes.NoteRelease(0x2000, 11, 16, 50);
    CHECK(notes.At(0x2000, 0).kind == A::QueuedKind::Known);
    CHECK(notes.At(0x2000, 0).payload == 11);
    CHECK(notes.At(0x2004, 0).kind == A::QueuedKind::Known);
    CHECK(notes.At(0x2004, 0).payload == 0);
    CHECK(notes.At(0x2008, 0).kind == A::QueuedKind::Unknown);
    CHECK(notes.At(0x200c, 0).kind == A::QueuedKind::Unknown);
    CHECK(notes.At(0x2010, 0).kind == A::QueuedKind::None);
    notes.NoteRelease(0x3000, 4, 4, 60);
    CHECK(notes.At(0x3000, 0).kind == A::QueuedKind::Known);
    CHECK(notes.At(0x3004, 0).kind == A::QueuedKind::None);
    notes.Note(0x4002, 1, true, 70);
    CHECK(notes.At(0x4000, 0).kind == A::QueuedKind::Unknown);
    CHECK(notes.At(0x4004, 0).kind == A::QueuedKind::Unknown);
}

TEST_CASE("AcquireAnswer decision: the reasons that drain come first, in order, and the word is never read for them",
          "[acquire-answer]") {
    const auto expect = [](A::Inputs in, A::Reason reason) {
        Reader read{5};
        const A::Decision d = A::Decide(in, read);
        CHECK(d.answer == A::Answer::Drain);
        CHECK(d.reason == reason);
        CHECK(read.calls == 0);
    };
    A::Inputs in = Ready(5);
    in.op = 0x1; // equal
    expect(in, A::Reason::NotGequal);
    in = Ready(5);
    in.op = 0x8; // mask
    in.front_macros = false;
    expect(in, A::Reason::NotGequal);
    in = Ready(5);
    in.front_macros = false;
    in.releases_land_at_once = false;
    expect(in, A::Reason::NoFrontMacros);
    in = Ready(5);
    in.releases_land_at_once = false;
    in.lists_fed = false;
    expect(in, A::Reason::ReleasesLate);
    in = Ready(5);
    in.lists_fed = false;
    in.translated = false;
    expect(in, A::Reason::ListsUnfed);
    in = Ready(5);
    in.translated = false;
    in.syncpoint_shim = true;
    expect(in, A::Reason::Untranslated);
    in = Ready(5);
    in.syncpoint_shim = true;
    in.page_gpu_written = true;
    expect(in, A::Reason::SyncpointShim);
    in = Ready(5);
    in.page_gpu_written = true;
    in.queued = {A::QueuedKind::Known, 9, 10};
    expect(in, A::Reason::PageGpuWritten);
    in = Ready(5);
    in.queued = {A::QueuedKind::Unknown, 0, 10};
    expect(in, A::Reason::QueuedUnknown);
    in = Ready(5);
    in.queued = {A::QueuedKind::Evicted, 0, 10};
    expect(in, A::Reason::NoteEvicted);
}

TEST_CASE("AcquireAnswer decision: a queued known release meets or falls short without a read; memory decides otherwise",
          "[acquire-answer]") {
    {
        A::Inputs in = Ready(5);
        in.queued = {A::QueuedKind::Known, 5, 77};
        Reader read{0};
        const A::Decision d = A::Decide(in, read);
        CHECK(d.answer == A::Answer::MetByQueued);
        CHECK(d.release_position == 77);
        CHECK(read.calls == 0);
    }
    {
        A::Inputs in = Ready(5);
        in.queued = {A::QueuedKind::Known, 4, 77};
        Reader read{9}; // memory would meet it: the queued release writes 4 over it
        const A::Decision d = A::Decide(in, read);
        CHECK(d.answer == A::Answer::NotMet);
        CHECK_FALSE(d.word);
        CHECK(read.calls == 0);
    }
    {
        Reader read{5};
        const A::Decision d = A::Decide(Ready(5), read);
        CHECK(d.answer == A::Answer::Met);
        CHECK(d.word == 5u);
        CHECK(read.calls == 1);
    }
    {
        Reader read{4};
        const A::Decision d = A::Decide(Ready(5), read);
        CHECK(d.answer == A::Answer::NotMet);
        CHECK(d.word == 4u);
    }
    {
        Reader read{std::nullopt};
        const A::Decision d = A::Decide(Ready(5), read);
        CHECK(d.answer == A::Answer::Drain);
        CHECK(d.reason == A::Reason::Untranslated);
    }
}

TEST_CASE("AcquireAnswer polls: met resumes; not met waits until the 1 ms valve; idle turns and drain reasons drain",
          "[acquire-answer]") {
    A::Decision met{A::Answer::Met, A::Reason::None, 0, 5u};
    A::Decision queued{A::Answer::MetByQueued, A::Reason::None, 9, std::nullopt};
    A::Decision not_met{A::Answer::NotMet, A::Reason::None, 0, 1u};
    A::Decision drain{A::Answer::Drain, A::Reason::NotGequal, 0, std::nullopt};
    CHECK(A::OnPoll(met, true, false).step == A::PollStep::Resume);
    CHECK(A::OnPoll(queued, false, true).step == A::PollStep::Resume);
    CHECK(A::OnPoll(drain, false, false).step == A::PollStep::Drain);
    CHECK(A::OnPoll(drain, false, false).cause == A::DrainCause::Reason);
    CHECK(A::OnPoll(not_met, true, false).cause == A::DrainCause::Idle);
    CHECK(A::OnPoll(not_met, false, true).cause == A::DrainCause::Valve);
    CHECK(A::OnPoll(not_met, false, false).step == A::PollStep::Wait);

    A::Valve valve;
    CHECK(valve.Open(0));
    valve.Drained(10'000'000);
    CHECK_FALSE(valve.Open(10'000'000));
    CHECK_FALSE(valve.Open(10'000'000 + A::ValveNanoseconds - 1));
    CHECK(valve.Open(10'000'000 + A::ValveNanoseconds));
    CHECK(valve.Open(5)); // a clock that went back opens it
}

TEST_CASE("AcquireAnswer verify: late, unlanded, wrong and decreased against the drained word", "[acquire-answer]") {
    const A::Decision met{A::Answer::Met, A::Reason::None, 0, 7u};
    const A::Decision queued{A::Answer::MetByQueued, A::Reason::None, 9, std::nullopt};
    const A::Decision not_met{A::Answer::NotMet, A::Reason::None, 0, 1u};
    const A::Decision drain{A::Answer::Drain, A::Reason::NotGequal, 0, std::nullopt};
    CHECK(A::Compare(met, true, 7) == A::Disagreement::None);
    CHECK(A::Compare(met, true, 8) == A::Disagreement::None);
    CHECK(A::Compare(met, true, 6) == A::Disagreement::Decreased);
    CHECK(A::Compare(met, false, 1) == A::Disagreement::Wrong);
    CHECK(A::Compare(queued, true, 9) == A::Disagreement::None);
    CHECK(A::Compare(queued, false, 1) == A::Disagreement::Unlanded);
    CHECK(A::Compare(not_met, false, 1) == A::Disagreement::None);
    CHECK(A::Compare(not_met, true, 9) == A::Disagreement::Late);
    CHECK(A::Compare(drain, false, 0) == A::Disagreement::None);
    CHECK(A::Compare(drain, true, 0) == A::Disagreement::None);
}

TEST_CASE("AcquireAnswer counters: each decision lands in its site and bucket; the line says them per second",
          "[acquire-answer]") {
    A::Counters counters;
    A::CountDecision(counters.fresh, {A::Answer::Met, A::Reason::None, 0, 5u});
    A::CountDecision(counters.fresh, {A::Answer::MetByQueued, A::Reason::None, 3, std::nullopt});
    A::CountDecision(counters.fresh, {A::Answer::MetByQueued, A::Reason::None, 3, std::nullopt});
    A::CountDecision(counters.fresh, {A::Answer::Drain, A::Reason::PageGpuWritten, 0, std::nullopt});
    A::CountDecision(counters.poll, {A::Answer::NotMet, A::Reason::None, 0, 1u});
    A::Add(counters.poll_waits);
    A::Add(counters.disagreements[static_cast<std::size_t>(A::Disagreement::Wrong)]);
    const A::Totals t = A::Take(counters);
    CHECK(t.fresh.seen == 4);
    CHECK(t.fresh.met == 1);
    CHECK(t.fresh.by_queued == 2);
    CHECK(t.fresh.drained[static_cast<std::size_t>(A::Reason::PageGpuWritten)] == 1);
    CHECK(t.poll.seen == 1);
    CHECK(t.poll.not_met == 1);
    CHECK(t.poll_waits == 1);
    CHECK(A::Take(counters).fresh.seen == 0); // taken
    const std::string line = A::Format(t, 2.0, A::Mode::Noted);
    CHECK(line.starts_with("Acquire answer (C-3 relaxed, draw-path-plan 27): acquire_answer=noted; fresh 2/s: met from "
                           "memory 1/s, by a queued release 1/s"));
    CHECK(line.find("page GPU-written 1/s") != std::string::npos);
    CHECK(line.find("waits without a drain 1/s") != std::string::npos);
    CHECK(line.ends_with("wrong (an error) 1, decreased (the monotone assumption broke) 0 in the window"));
    CHECK(A::Format(A::Totals{}, 1.0, A::Mode::Drain).find("acquire_answer=drain (nothing decided)") !=
          std::string::npos);
    CHECK(A::Format(A::Totals{}, 0.0, A::Mode::Verify).find("acquire_answer=verify (what noted") != std::string::npos);
}

TEST_CASE("AcquireAnswer counters: the front counts while the report thread takes, nothing is lost (TSan)",
          "[acquire-answer]") {
    // The notes are the front's alone; the counters are the only state two threads share.
    A::Counters counters;
    constexpr int Rounds = 20000;
    std::uint64_t taken = 0;
    std::thread front([&] {
        for (int i = 0; i < Rounds; ++i) {
            A::CountDecision(counters.fresh, {A::Answer::MetByQueued, A::Reason::None, 1, std::nullopt});
        }
    });
    for (int i = 0; i < 200; ++i) {
        taken += A::Take(counters).fresh.by_queued;
    }
    front.join();
    taken += A::Take(counters).fresh.by_queued;
    CHECK(taken == Rounds);
}

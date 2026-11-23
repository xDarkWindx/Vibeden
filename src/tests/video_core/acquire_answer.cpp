// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdint>
#include <map>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "video_core/engines/acquire_answer.h"

namespace {

namespace A = Tegra::Engines::AcquireAnswer;

// A stable translation (the mapping generation starts at 1 and is odd while no change is in progress).
constexpr A::Translation T{1, 1};

A::Queued Q(A::QueuedKind kind, std::uint32_t payload, std::uint64_t position) {
    return {kind, payload, position, T};
}

// Every condition before the notes holds: a gequal acquire of `value`, nothing queued.
A::Inputs Ready(std::uint32_t value) {
    A::Inputs in;
    in.op = A::OpAcquireGequal;
    in.value = value;
    in.front_macros = true;
    in.releases_land_at_once = true;
    in.lists_fed = true;
    in.translated = true;
    in.translation = T;
    in.translation_after = T.generation;
    return in;
}

} // namespace

TEST_CASE("AcquireAnswer notes: the last release of a word decides while queued, nothing once the back ran it",
          "[acquire-answer]") {
    A::ReleaseNotes notes;
    CHECK(notes.At(0x1000, 0).kind == A::QueuedKind::None);
    notes.Note(0x1000, 5, true, 100, T);
    {
        const A::Queued q = notes.At(0x1000, 99);
        CHECK(q.kind == A::QueuedKind::Known);
        CHECK(q.payload == 5);
        CHECK(q.position == 100);
    }
    // Ran: the position is at or below the consumed one.
    CHECK(notes.At(0x1000, 100).kind == A::QueuedKind::None);
    // The last note replaces the earlier one of the same word.
    notes.Note(0x1000, 3, true, 120, T);
    CHECK(notes.At(0x1000, 110).payload == 3);
    notes.Note(0x1000, 0, false, 130, T);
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
    notes.Note(first, 7, true, 100, T);
    notes.Note(second, 9, true, 200, T);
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
    notes.NoteRelease(0x2000, 11, 16, 50, T);
    CHECK(notes.At(0x2000, 0).kind == A::QueuedKind::Known);
    CHECK(notes.At(0x2000, 0).payload == 11);
    CHECK(notes.At(0x2004, 0).kind == A::QueuedKind::Known);
    CHECK(notes.At(0x2004, 0).payload == 0);
    CHECK(notes.At(0x2008, 0).kind == A::QueuedKind::Unknown);
    CHECK(notes.At(0x200c, 0).kind == A::QueuedKind::Unknown);
    CHECK(notes.At(0x2010, 0).kind == A::QueuedKind::None);
    notes.NoteRelease(0x3000, 4, 4, 60, T);
    CHECK(notes.At(0x3000, 0).kind == A::QueuedKind::Known);
    CHECK(notes.At(0x3004, 0).kind == A::QueuedKind::None);
    notes.Note(0x4002, 1, true, 70, T);
    CHECK(notes.At(0x4000, 0).kind == A::QueuedKind::Unknown);
    CHECK(notes.At(0x4004, 0).kind == A::QueuedKind::Unknown);
}

TEST_CASE("AcquireAnswer decision: the reasons that drain come first, in order",
          "[acquire-answer]") {
    const auto expect = [](A::Inputs in, A::Reason reason) {
        const A::Decision d = A::Decide(in);
        CHECK(d.answer == A::Answer::Drain);
        CHECK(d.reason == reason);
    };
    A::Inputs in = Ready(5);
    in.op = 0x2; // unknown op
    expect(in, A::Reason::UnsupportedOp);
    in = Ready(5);
    in.op = 0x8; // mask
    in.front_macros = false;
    expect(in, A::Reason::UnsupportedOp);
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
    in.queued = Q(A::QueuedKind::Known, 9, 10);
    expect(in, A::Reason::PageGpuWritten);
    in = Ready(5);
    in.queued = Q(A::QueuedKind::Unknown, 0, 10);
    expect(in, A::Reason::QueuedUnknown);
    in = Ready(5);
    in.queued = Q(A::QueuedKind::Evicted, 0, 10);
    expect(in, A::Reason::NoteEvicted);
}

TEST_CASE("AcquireAnswer decision: a queued known release meets or falls short; with nothing queued it drains, memory is "
          "never read before the drain (C3-B1)",
          "[acquire-answer]") {
    {
        A::Inputs in = Ready(5);
        in.queued = Q(A::QueuedKind::Known, 5, 77);
        const A::Decision d = A::Decide(in);
        CHECK(d.answer == A::Answer::MetByQueued);
        CHECK(d.release_position == 77);
    }
    {
        A::Inputs in = Ready(5);
        in.queued = Q(A::QueuedKind::Known, 4, 77);
        const A::Decision d = A::Decide(in);
        CHECK(d.answer == A::Answer::NotMet);
    }
    {
        // Nothing queued at the word: only memory could answer, and it is read after the drain.
        const A::Decision d = A::Decide(Ready(5));
        CHECK(d.answer == A::Answer::Drain);
        CHECK(d.reason == A::Reason::NoQueuedRelease);
    }
}

TEST_CASE("AcquireAnswer decision: a pending QMD release (no note at the word, compute queued) drains under noted and "
          "under verify; only a queued release passes, and only with noted (C3-B1)",
          "[acquire-answer]") {
    // The QMD release is published by the back with a plain copy and never noted by the front: the word may be written
    // at any time until the back ran it, so the front must not touch it before a drain, in either mode.
    const A::Decision pending_qmd = A::Decide(Ready(5));
    REQUIRE(pending_qmd.answer == A::Answer::Drain);
    CHECK_FALSE(A::PassesWithoutDrain(A::Mode::Noted, pending_qmd));
    CHECK_FALSE(A::PassesWithoutDrain(A::Mode::Verify, pending_qmd));
    CHECK_FALSE(A::PassesWithoutDrain(A::Mode::Drain, pending_qmd));
    // A busy poll of a suspended acquire on that word waits without a drain and without a read; the valve and idle
    // turns drain (and read after the drain).
    CHECK(A::OnPoll(A::OpAcquireGequal, pending_qmd, false, false).step == A::PollStep::Wait);
    CHECK(A::OnPoll(A::OpAcquireGequal, pending_qmd, false, true).cause == A::DrainCause::Valve);
    CHECK(A::OnPoll(A::OpAcquireGequal, pending_qmd, true, false).cause == A::DrainCause::Idle);
    A::Inputs in = Ready(5);
    in.queued = Q(A::QueuedKind::Known, 6, 9);
    const A::Decision queued = A::Decide(in);
    CHECK(A::PassesWithoutDrain(A::Mode::Noted, queued));
    CHECK_FALSE(A::PassesWithoutDrain(A::Mode::Verify, queued));
    CHECK_FALSE(A::PassesWithoutDrain(A::Mode::Drain, queued));
    in.queued = Q(A::QueuedKind::Known, 4, 9);
    CHECK_FALSE(A::PassesWithoutDrain(A::Mode::Noted, A::Decide(in)));
}

TEST_CASE("AcquireAnswer decision: a note authorizes the acquire only in the translation the release used (C3-B2)",
          "[acquire-answer]") {
    // The release to GPU address X was noted at device page A; the back translates X again when it runs it. Model of a
    // remap of X from A to B before the acquire, which comes through an alias of A, with the real generation.
    VideoCommon::MapGeneration generation;
    const std::uint64_t noted_at = generation.Read();
    A::ReleaseNotes notes;
    notes.NoteRelease(0x5000, 9, 4, 40, {7, noted_at});
    A::Inputs in = Ready(5);
    in.translation = {7, generation.Read()};
    in.queued = notes.At(0x5000, 0);
    // Control: no remap, the queued release meets the acquire.
    CHECK(A::Decide(in).answer == A::Answer::MetByQueued);
    std::uint64_t during = 0;
    {
        const auto change = generation.Change();
        during = generation.Read();
    }
    // A remap in progress at the acquire, and a remap done before it: the alias of the old page must drain.
    in.translation = {7, during};
    in.translation_after = during;
    CHECK(A::Decide(in).reason == A::Reason::MappingMoved);
    in.translation = {7, generation.Read()};
    in.translation_after = generation.Read(); // stable around the lookup: the note's own translation moved
    CHECK(A::Decide(in).answer == A::Answer::Drain);
    CHECK(A::Decide(in).reason == A::Reason::MappingMoved);
    // The same holds for a known-short note (no wait on a release that writes elsewhere).
    notes.NoteRelease(0x6000, 1, 4, 50, {7, noted_at});
    in.queued = notes.At(0x6000, 0);
    CHECK(A::Decide(in).reason == A::Reason::MappingMoved);
    // Another address space: the generations do not compare.
    in.queued = notes.At(0x5000, 0);
    in.translation = {8, noted_at};
    in.translation_after = noted_at;
    CHECK(A::Decide(in).reason == A::Reason::OtherSpace);
    // A note taken during a change never matches, even an acquire read in the same change.
    notes.NoteRelease(0x7000, 9, 4, 60, {7, during});
    in.queued = notes.At(0x7000, 0);
    in.translation = {7, during};
    CHECK(A::Decide(in).reason == A::Reason::MappingMoved);
}

TEST_CASE("AcquireAnswer decision: the acquire's translation must hold from before the lookup to after it (C3-B3)",
          "[acquire-answer]") {
    // Model of MemoryManager::Map remapping the acquire's GPU address from page A to page B with the real generation:
    // the front reads the generation, translates (to A), looks the word up, and reads the generation again.
    for (const bool queued : {false, true}) {
        INFO("decided by " << (queued ? "a queued note" : "a published value"));
        VideoCommon::MapGeneration generation;
        A::Inputs in = Ready(5);
        const auto answer_from_a = [&] {
            if (queued) {
                in.queued = {A::QueuedKind::Known, 9, 40, {7, in.translation.generation}};
                in.published = {};
            } else {
                in.queued = {};
                in.published = {true, 9, 40, A::Producer::Qmd};
            }
        };
        const A::Answer met = queued ? A::Answer::MetByQueued : A::Answer::MetByPublished;
        // Stable: read, translate, read again, the same odd generation.
        in.translation = {7, generation.Read()};
        answer_from_a();
        in.translation_after = generation.Read();
        CHECK(A::Decide(in).answer == met);
        // A change already open at the translation: both reads see the same even generation.
        {
            const auto change = generation.Change();
            in.translation = {7, generation.Read()};
            answer_from_a();
            in.translation_after = generation.Read();
        }
        CHECK(A::Decide(in).answer == A::Answer::Drain);
        CHECK(A::Decide(in).reason == A::Reason::MappingMoved);
        // A whole change between the translation and the second read: stable before and after, not equal.
        in.translation = {7, generation.Read()};
        answer_from_a();
        {
            const auto change = generation.Change();
        }
        in.translation_after = generation.Read();
        CHECK(A::Decide(in).answer == A::Answer::Drain);
        CHECK(A::Decide(in).reason == A::Reason::MappingMoved);
        // A change that opens after the translation and is still open at the second read.
        in.translation = {7, generation.Read()};
        answer_from_a();
        {
            const auto change = generation.Change();
            in.translation_after = generation.Read();
        }
        CHECK(A::Decide(in).reason == A::Reason::MappingMoved);
        CHECK_FALSE(A::PassesWithoutDrain(A::Mode::Noted, A::Decide(in)));
    }
}

TEST_CASE("AcquireAnswer publication: a noted release publishes at the word that answered the acquire, even after a remap "
          "between the answer and the back's translation (C3-B2)",
          "[acquire-answer]") {
    // Model: GPU address X of the release, an alias Y of the same device page A; the page table is the map; memory is
    // indexed by device address. The front binds and notes the release, answers the acquire through Y, then (after the
    // decision, before the back runs the release) X is remapped to B.
    constexpr std::uint64_t X = 0x10000, Y = 0x20000, A_ = 0x5000, B_ = 0x9000;
    for (const bool remap : {false, true}) {
        INFO("remap " << remap);
        VideoCommon::MapGeneration generation;
        std::map<std::uint64_t, std::uint64_t> table{{X, A_}, {Y, A_}};
        std::map<std::uint64_t, std::uint32_t> memory;
        const A::Translation at_note{7, generation.Read()};
        const A::ReleaseTarget target{table.at(X), true};
        A::ReleaseNotes notes;
        notes.NoteRelease(target.device, 9, 4, 40, at_note);
        A::Inputs in = Ready(5);
        in.translation = {7, generation.Read()};
        in.queued = notes.At(table.at(Y), 0);
        REQUIRE(A::Decide(in).answer == A::Answer::MetByQueued);
        if (remap) {
            const auto change = generation.Change();
            table[X] = B_;
        }
        // The back runs the release.
        A::Publish(
            target, [&](std::uint64_t device) { memory[device] = 9; return true; },
            [&] { memory[table.at(X)] = 9; });
        // The acquire passed through Y: the word it names holds the release.
        CHECK(memory[table.at(Y)] >= 5);
        CHECK(memory.count(B_) == 0);
    }
    // A release no note names keeps the back's translation (and an acquire on it drained: no note).
    {
        std::map<std::uint64_t, std::uint64_t> table{{X, B_}};
        std::map<std::uint64_t, std::uint32_t> memory;
        A::Publish(
            A::ReleaseTarget{}, [&](std::uint64_t device) { memory[device] = 1; return true; },
            [&] { memory[table.at(X)] = 2; });
        CHECK(memory[B_] == 2);
        CHECK(memory.size() == 1);
    }
    // A backend that cannot publish at a device address falls back to the GPU address (the caller logs it).
    {
        int at_gpu = 0;
        A::Publish(
            A::ReleaseTarget{A_, true}, [](std::uint64_t) { return false; }, [&] { ++at_gpu; });
        CHECK(at_gpu == 1);
    }
}

TEST_CASE("AcquireAnswer published: the back's landed value answers when nothing is queued; a queued note still decides "
          "first",
          "[acquire-answer]") {
    A::PublishedWords table;
    CHECK_FALSE(table.At(0x1000).found);
    table.Publish(0x1000, 7, 120, A::Producer::QmdAdd);
    {
        const auto seen = table.At(0x1000);
        CHECK(seen.found);
        CHECK(seen.value == 7);
        CHECK(seen.position == 120);
        CHECK(seen.producer == A::Producer::QmdAdd);
    }
    CHECK_FALSE(table.At(0x1004).found);
    A::Inputs in = Ready(5);
    in.published = table.At(0x1000);
    {
        const A::Decision d = A::Decide(in);
        CHECK(d.answer == A::Answer::MetByPublished);
        CHECK(d.release_position == 120);
        CHECK(d.producer == A::Producer::QmdAdd);
        CHECK(d.value == 7);
        CHECK(A::PassesWithoutDrain(A::Mode::Noted, d));
        CHECK_FALSE(A::PassesWithoutDrain(A::Mode::Verify, d));
        CHECK(A::OnPoll(A::OpAcquireGequal, d, false, false).step == A::PollStep::Resume);
    }
    in.value = 7; // equal meets (greater or equal)
    CHECK(A::Decide(in).answer == A::Answer::MetByPublished);
    in.value = 8; // published 7 falls short: not met, without a drain on a poll
    CHECK(A::Decide(in).answer == A::Answer::NotMet);
    CHECK(A::OnPoll(A::OpAcquireGequal, A::Decide(in), false, false).step == A::PollStep::Wait);
    CHECK_FALSE(A::PassesWithoutDrain(A::Mode::Noted, A::Decide(in)));
    // A queued release the front noted runs after what the back published: it decides.
    in.value = 5;
    in.queued = Q(A::QueuedKind::Known, 3, 200);
    CHECK(A::Decide(in).answer == A::Answer::NotMet);
    in.queued = Q(A::QueuedKind::Unknown, 0, 200);
    CHECK(A::Decide(in).reason == A::Reason::QueuedUnknown);
    // The reasons before the notes still drain first (a page the GPU wrote through the buffer cache).
    in.queued = {};
    in.page_gpu_written = true;
    CHECK(A::Decide(in).reason == A::Reason::PageGpuWritten);
    // A word written with an unpublished value is forgotten; a later word in the same slot replaces it.
    table.Forget(0x1000);
    CHECK_FALSE(table.At(0x1000).found);
    table.Publish(0x1000, 9, 130, A::Producer::Qmd);
    const auto slot = [](std::uint64_t k) { return (k ^ (k >> A::PublishedWords::SlotBits)) & (A::PublishedWords::Slots - 1); };
    std::uint64_t other = (0x1000 >> 2) + 1;
    while (slot(other) != slot(0x1000 >> 2)) {
        ++other;
    }
    table.Forget(other << 2); // another word: ours stays
    CHECK(table.At(0x1000).value == 9);
    table.Publish(other << 2, 1, 140, A::Producer::Puller);
    CHECK_FALSE(table.At(0x1000).found);
    CHECK(table.At(other << 2).value == 1);
    // Not kept: unaligned and the first word.
    table.Publish(0x2002, 4, 1, A::Producer::Dma);
    CHECK_FALSE(table.At(0x2000).found);
    table.Publish(0x0, 4, 1, A::Producer::Dma);
    CHECK_FALSE(table.At(0x0).found);
    table.Reset();
    CHECK_FALSE(table.At(other << 2).found);
}

TEST_CASE("AcquireAnswer published: only a producer's scope on the back thread with publishing on publishes",
          "[acquire-answer]") {
    auto& table = A::SessionPublishedWords();
    table.Reset();
    A::publishing_enabled.store(true);
    A::PublishLanded(0x3000, 5); // no scope: a deferred write on another thread
    CHECK_FALSE(table.At(0x3000).found);
    {
        A::PublishScope scope{A::Producer::Qmd}; // not the back thread
        A::PublishLanded(0x3000, 5);
    }
    CHECK_FALSE(table.At(0x3000).found);
    A::on_back_thread = true;
    A::back_entry_position = 41;
    {
        A::PublishScope scope{A::Producer::Report3D};
        A::PublishLanded(0x3000, 5);
        A::PublishLanded(0x3004, 0);
        A::ForgetLanded(0x3004);
    }
    CHECK(table.At(0x3000).value == 5);
    CHECK(table.At(0x3000).position == 42); // after the entry's start: its end
    CHECK(table.At(0x3000).producer == A::Producer::Report3D);
    CHECK_FALSE(table.At(0x3004).found);
    {
        // A 16-byte report: the payload as 64 bits, then a timestamp that is not a semaphore value.
        A::PublishScope scope{A::Producer::Dma};
        A::PublishLanded(0x4008, 3);
        A::PublishLandedReport(0x4000, 0x0000000200000011ULL, true);
        A::PublishLandedReport(0x5000, 0x0000000200000013ULL, false);
    }
    CHECK(table.At(0x4000).value == 0x11);
    CHECK(table.At(0x4004).value == 2);
    CHECK_FALSE(table.At(0x4008).found);
    CHECK(table.At(0x5000).value == 0x13);
    CHECK_FALSE(table.At(0x5004).found);
    A::PublishLandedReport(0x6000, 1, false); // no scope
    CHECK_FALSE(table.At(0x6000).found);
    A::PublishLanded(0x3008, 1); // the scope ended
    CHECK_FALSE(table.At(0x3008).found);
    A::publishing_enabled.store(false);
    {
        A::PublishScope scope{A::Producer::Qmd}; // publishing off (acquire_answer=drain)
        A::PublishLanded(0x3008, 1);
    }
    CHECK_FALSE(table.At(0x3008).found);
    A::on_back_thread = false;
    table.Reset();
}

TEST_CASE("AcquireAnswer published: the back publishes while the front reads; a found value always belongs to its word "
          "(TSan)",
          "[acquire-answer]") {
    A::PublishedWords table;
    constexpr std::uint32_t Rounds = 50000;
    std::atomic<bool> done{};
    std::thread back([&] {
        for (std::uint32_t i = 1; i <= Rounds; ++i) {
            const std::uint64_t word = 0x10000 + std::uint64_t{i % 64} * 4 * A::PublishedWords::Slots; // same slot
            table.Publish(word, static_cast<std::uint32_t>(word >> 2) ^ i, i * 2, A::Producer::Qmd);
        }
        done.store(true);
    });
    std::uint64_t found = 0, mismatched = 0, positions_back = 0;
    for (bool last = false; !last;) {
        last = done.load(); // one more pass after the back finished: the table is not empty then
        for (std::uint64_t k = 0; k < 64; ++k) {
            const std::uint64_t word = 0x10000 + k * 4 * A::PublishedWords::Slots;
            const auto seen = table.At(word);
            if (!seen.found) {
                continue;
            }
            ++found;
            const std::uint32_t i = seen.value ^ static_cast<std::uint32_t>(word >> 2);
            // The value names a round of this word, and the position is never older than that round's.
            mismatched += (i == 0 || i > Rounds || i % 64 != k) ? 1 : 0;
            positions_back += seen.position < std::uint64_t{i} * 2 ? 1 : 0;
        }
    }
    back.join();
    CHECK(found > 0);
    CHECK(mismatched == 0);
    CHECK(positions_back == 0);
}

TEST_CASE("AcquireAnswer published: two writers on one word; the same writer's last publish wins, a handoff with another "
          "value invalidates until the last writer publishes again",
          "[acquire-answer]") {
    using W = A::PublishedWords::Writer;
    A::PublishedWords table;
    constexpr std::uint64_t word = 0x5000;
    // One writer: program order, the last publish wins (the default writer is the back).
    table.Publish(word, 1, 10, A::Producer::Puller);
    table.Publish(word, 2, 20, A::Producer::Qmd);
    CHECK(table.At(word).value == 2);
    CHECK(table.At(word).position == 20);
    CHECK(table.At(word).producer == A::Producer::Qmd);
    // The fence thread lands the same value: the table is right either way; the larger position and the later meta stay.
    table.Publish(word, 2, 15, A::Producer::Report3D, W::Fence);
    CHECK(table.At(word).found);
    CHECK(table.At(word).position == 20);
    CHECK(table.At(word).producer == A::Producer::Report3D);
    // The back publishes another value after the fence thread's: memory may hold either; the slot says "not found".
    table.Publish(word, 3, 30, A::Producer::Report3D, W::Back);
    CHECK_FALSE(table.At(word).found);
    // The writer that wrote last publishes again: its own order holds, the slot is valid.
    table.Publish(word, 4, 40, A::Producer::Report3D, W::Back);
    REQUIRE(table.At(word).found);
    CHECK(table.At(word).value == 4);
    CHECK(table.At(word).position == 40);
    // The fence thread publishes another value over the back's: invalid; the other word of the table is untouched.
    table.Publish(word + 4, 9, 41, A::Producer::Qmd, W::Fence);
    table.Publish(word, 5, 50, A::Producer::Qmd, W::Fence);
    CHECK_FALSE(table.At(word).found);
    CHECK(table.At(word + 4).value == 9);
    // An invalid slot stays invalid for the writer that did not write last (it is a handoff again) ...
    table.Publish(word, 6, 60, A::Producer::Qmd, W::Back);
    CHECK_FALSE(table.At(word).found);
    // ... and a Forget by one writer is a write of an unknown value: invalid, valid again at the same writer's publish.
    table.Publish(word, 7, 70, A::Producer::Qmd, W::Back);
    CHECK(table.At(word).value == 7);
    table.Publish(word, 7, 75, A::Producer::Qmd, W::Fence); // same value, other writer: kept
    CHECK(table.At(word).position == 75);
    CHECK(table.At(word).value == 7);
    table.Forget(word, W::Fence);
    CHECK_FALSE(table.At(word).found);
    table.Publish(word, 8, 80, A::Producer::Qmd, W::Fence);
    CHECK(table.At(word).value == 8);
    table.Forget(word, W::Back);
    table.Publish(word, 8, 90, A::Producer::Qmd, W::Fence); // the same value does not rescue a forgotten word
    CHECK_FALSE(table.At(word).found);
    // A Forget of a word that is not in the slot leaves the slot's word alone.
    table.Publish(word, 11, 100, A::Producer::Qmd, W::Fence);
    table.Forget(word + 8, W::Back);
    CHECK(table.At(word).value == 11);
}

TEST_CASE("AcquireAnswer published: two writers and a reader on one slot never see a value with another write's meta "
          "(TSan)",
          "[acquire-answer]") {
    using W = A::PublishedWords::Writer;
    A::PublishedWords table;
    constexpr std::uint64_t word = 0x7000;
    constexpr std::uint32_t Rounds = 60000;
    // Every write carries value v, position v * 2 + 1 and producer v % 5: a pair from two writes breaks one of them.
    // The back writes even values, the fence thread odd ones, so every handoff changes the value.
    const auto writer = [&](std::uint32_t first, W who) {
        for (std::uint32_t v = first; v <= Rounds; v += 2) {
            table.Publish(word, v, std::uint64_t{v} * 2 + 1, static_cast<A::Producer>(v % 5), who);
            if (v % 97 == 0) {
                table.Forget(word + 4, who); // another word of the slot's neighbourhood: must not disturb this one
            }
        }
    };
    std::atomic<int> finished{};
    std::thread back([&] {
        writer(2, W::Back);
        finished.fetch_add(1);
    });
    std::thread fence([&] {
        writer(1, W::Fence);
        finished.fetch_add(1);
    });
    std::uint64_t found = 0, torn = 0;
    for (bool last = false; !last;) {
        last = finished.load() == 2; // one more pass after both stopped
        for (int i = 0; i < 64; ++i) {
            const auto seen = table.At(word);
            if (!seen.found) {
                continue;
            }
            ++found;
            const std::uint32_t v = seen.value;
            torn += (v == 0 || v > Rounds || seen.position != std::uint64_t{v} * 2 + 1 ||
                     seen.producer != static_cast<A::Producer>(v % 5))
                        ? 1
                        : 0;
        }
    }
    back.join();
    fence.join();
    CHECK(torn == 0);
    // The last write to each writer's own value is Rounds - 1 (odd, fence) or Rounds (even, back): after both stopped
    // the table either holds the last publish in lock order or is invalid, never anything else.
    const auto end = table.At(word);
    CHECK((!end.found || end.value == Rounds || end.value == Rounds - 1));
    CHECK(found > 0);
}

TEST_CASE("AcquireAnswer polls: met resumes; not met waits until the 1 ms valve; idle turns and drain reasons drain",
          "[acquire-answer]") {
    A::Decision queued{A::Answer::MetByQueued, A::Reason::None, 9};
    A::Decision not_met{A::Answer::NotMet, A::Reason::None, 0};
    A::Decision drain{A::Answer::Drain, A::Reason::UnsupportedOp, 0};
    CHECK(A::OnPoll(A::OpAcquireGequal, queued, true, false).step == A::PollStep::Resume);
    CHECK(A::OnPoll(A::OpAcquireGequal, queued, false, true).step == A::PollStep::Resume);
    CHECK(A::OnPoll(A::OpAcquireGequal, drain, false, false).step == A::PollStep::Drain);
    CHECK(A::OnPoll(A::OpAcquireGequal, drain, false, false).cause == A::DrainCause::Reason);
    CHECK(A::OnPoll(A::OpAcquireGequal, not_met, true, false).cause == A::DrainCause::Idle);
    CHECK(A::OnPoll(A::OpAcquireGequal, not_met, false, true).cause == A::DrainCause::Valve);
    CHECK(A::OnPoll(A::OpAcquireGequal, not_met, false, false).step == A::PollStep::Wait);

    A::Valve valve;
    CHECK(valve.Open(0));
    valve.Drained(10'000'000);
    CHECK_FALSE(valve.Open(10'000'000));
    CHECK_FALSE(valve.Open(10'000'000 + A::ValveNanoseconds - 1));
    CHECK(valve.Open(10'000'000 + A::ValveNanoseconds));
    CHECK(valve.Open(5)); // a clock that went back opens it
}

TEST_CASE("AcquireAnswer verify: late, unlanded, wrong and decreased against the drained word", "[acquire-answer]") {
    const A::Decision queued{A::Answer::MetByQueued, A::Reason::None, 9};
    const A::Decision not_met{A::Answer::NotMet, A::Reason::None, 0};
    const A::Decision drain{A::Answer::Drain, A::Reason::UnsupportedOp, 0};
    CHECK(A::Compare(queued, true, 9) == A::Disagreement::None);
    CHECK(A::Compare(queued, false, 1) == A::Disagreement::Unlanded);
    CHECK(A::Compare(not_met, false, 1) == A::Disagreement::None);
    CHECK(A::Compare(not_met, true, 9) == A::Disagreement::Late);
    CHECK(A::Compare(drain, false, 1) == A::Disagreement::None);
    CHECK(A::Compare(drain, true, 9) == A::Disagreement::None);
    const A::Decision published{A::Answer::MetByPublished, A::Reason::None, 9, A::Producer::Qmd, 7};
    CHECK(A::Compare(published, true, 7) == A::Disagreement::None);
    CHECK(A::Compare(published, true, 8) == A::Disagreement::None);
    CHECK(A::Compare(published, true, 6) == A::Disagreement::Decreased);
    CHECK(A::Compare(published, false, 1) == A::Disagreement::Wrong);
}

TEST_CASE("AcquireAnswer counters: each decision lands in its site and bucket; the line says them per second",
          "[acquire-answer]") {
    A::Counters counters;
    A::CountDecision(counters.fresh, {A::Answer::Drain, A::Reason::NoQueuedRelease, 0});
    A::CountDecision(counters.fresh, {A::Answer::MetByQueued, A::Reason::None, 3});
    A::CountDecision(counters.fresh, {A::Answer::MetByQueued, A::Reason::None, 3});
    A::CountDecision(counters.fresh, {A::Answer::Drain, A::Reason::PageGpuWritten, 0});
    A::CountDecision(counters.poll, {A::Answer::NotMet, A::Reason::None, 0});
    for (int i = 0; i < 4; ++i) { // 4 in 2 s: 2/s
        A::CountDecision(counters.fresh, {A::Answer::MetByPublished, A::Reason::None, 3, A::Producer::QmdAdd, 5});
    }
    A::CountDecision(counters.poll, {A::Answer::MetByPublished, A::Reason::None, 3, A::Producer::Report3D, 5});
    A::Add(counters.poll_waits);
    for (int i = 0; i < 3; ++i) {
        A::Add(counters.unnoted_compute_queued); // 3 in 2 s: 2/s, apart from the waits' 1/s
    }
    A::Add(counters.disagreements[static_cast<std::size_t>(A::Disagreement::Unlanded)]);
    const A::Totals t = A::Take(counters);
    CHECK(t.fresh.seen == 8);
    CHECK(t.fresh.by_queued == 2);
    CHECK(t.fresh.by_published[static_cast<std::size_t>(A::Producer::QmdAdd)] == 4);
    CHECK(t.poll.by_published[static_cast<std::size_t>(A::Producer::Report3D)] == 1);
    CHECK(t.fresh.drained[static_cast<std::size_t>(A::Reason::NoQueuedRelease)] == 1);
    CHECK(t.fresh.drained[static_cast<std::size_t>(A::Reason::PageGpuWritten)] == 1);
    CHECK(t.poll.seen == 2);
    CHECK(t.poll.not_met == 1);
    CHECK(t.poll_waits == 1);
    CHECK(A::Take(counters).fresh.seen == 0); // taken
    const std::string line = A::Format(t, 2.0, A::Mode::Noted);
    CHECK(line.starts_with("Acquire answer (C-3 relaxed, draw-path-plan 27): acquire_answer=noted; fresh 4/s: met by a "
                           "queued release 1/s, met by a published release: puller 0/s, QMD 0/s, QMD add 2/s, 3D "
                           "report 0/s, DMA 0/s, other 0/s, not met (then drained) 0/s; drained because unsupported op 0/s"));
    CHECK(line.find("; polls 1/s: met by a queued release 0/s, met by a published release: puller 0/s, QMD 0/s, QMD add "
                    "0/s, 3D report 1/s,") != std::string::npos);
    CHECK(line.find("page GPU-written 1/s") != std::string::npos);
    CHECK(line.find("no queued release 1/s, mapping moved 0/s, other address space 0/s; no queued release while "
                    "compute was queued 2/s") != std::string::npos);
    CHECK(line.find("waits without a drain 1/s") != std::string::npos);
    CHECK(line.ends_with("verify: late 0, unlanded (an error) 1, wrong (an error) 0, decreased (the monotone assumption "
                         "broke) 0 in the window"));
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
            A::CountDecision(counters.fresh, {A::Answer::MetByQueued, A::Reason::None, 1});
        }
    });
    for (int i = 0; i < 200; ++i) {
        taken += A::Take(counters).fresh.by_queued;
    }
    front.join();
    taken += A::Take(counters).fresh.by_queued;
    CHECK(taken == Rounds);
}

// C3-E1 (draw-path-plan 32.20 item 1, 32.22 C3-E1-B1): the equal acquire.
TEST_CASE("AcquireAnswer equal: a queued release answers by equality; a published value never does", "[acquire-answer]") {
    CHECK(A::OpSupported(A::OpAcquireEqual));
    CHECK(A::OpSupported(A::OpAcquireGequal));
    CHECK_FALSE(A::OpSupported(0x8)); // mask
    CHECK_FALSE(A::OpSupported(0x2));
    CHECK(A::Meets(A::OpAcquireEqual, 5, 5));
    CHECK_FALSE(A::Meets(A::OpAcquireEqual, 6, 5)); // above is not equal
    CHECK_FALSE(A::Meets(A::OpAcquireEqual, 4, 5));
    CHECK(A::Meets(A::OpAcquireGequal, 6, 5));
    CHECK_FALSE(A::Meets(A::OpAcquireGequal, 4, 5));

    A::Inputs in = Ready(5);
    in.op = A::OpAcquireEqual;
    // The last release the front sent: equal to the value meets it (ordered by the back as the hardware); another
    // payload, above or below, does not (the word will hold it).
    in.queued = Q(A::QueuedKind::Known, 5, 90);
    {
        const A::Decision d = A::Decide(in);
        CHECK(d.answer == A::Answer::MetByQueued);
        CHECK(d.release_position == 90);
        CHECK(A::PassesWithoutDrain(A::Mode::Noted, d));
    }
    for (const std::uint32_t payload : {4U, 6U}) {
        in.queued = Q(A::QueuedKind::Known, payload, 90);
        CHECK(A::Decide(in).answer == A::Answer::NotMet);
    }
    in.queued = Q(A::QueuedKind::Unknown, 0, 90);
    CHECK(A::Decide(in).reason == A::Reason::QueuedUnknown);
    in.queued = {A::QueuedKind::Evicted, 0, 90, {}};
    CHECK(A::Decide(in).reason == A::Reason::NoteEvicted);

    // Nothing queued, but the word was published equal to the value: the guest CPU may have written it since (the table
    // does not see it), so it is NOT met. A fresh acquire drains and reads; a poll waits for the valve.
    in.queued = {};
    in.published = {true, 5, 70, A::Producer::Qmd};
    const A::Decision d = A::Decide(in);
    CHECK(d.answer == A::Answer::NotMet);
    CHECK(d.answer != A::Answer::MetByPublished);
    CHECK(d.value == 5);
    CHECK_FALSE(A::PassesWithoutDrain(A::Mode::Noted, d));
    // Lote1-B1: an equal acquire's poll never waits (and the valve and idle causes do not apply: it drains for the reason).
    for (const bool idle : {false, true}) {
        for (const bool valve : {false, true}) {
            CHECK(A::OnPoll(A::OpAcquireEqual, d, idle, valve).step == A::PollStep::Drain);
            CHECK(A::OnPoll(A::OpAcquireEqual, d, idle, valve).cause == A::DrainCause::Reason);
        }
    }
    // Any published value (above, below) is not met either; the same published value does meet a gequal acquire.
    for (const std::uint32_t value : {3U, 9U}) {
        in.published = {true, value, 70, A::Producer::QmdAdd};
        CHECK(A::Decide(in).answer == A::Answer::NotMet);
    }
    in.op = A::OpAcquireGequal;
    in.published = {true, 5, 70, A::Producer::Qmd};
    CHECK(A::Decide(in).answer == A::Answer::MetByPublished);
    // Nothing published and nothing queued still drains for both.
    in.op = A::OpAcquireEqual;
    in.published = {};
    CHECK(A::Decide(in).reason == A::Reason::NoQueuedRelease);

    // The reasons before the notes hold for equal too; a mask acquire is unsupported.
    in = Ready(5);
    in.op = A::OpAcquireEqual;
    in.front_macros = false;
    CHECK(A::Decide(in).reason == A::Reason::NoFrontMacros);
    in = Ready(5);
    in.op = 0x8;
    CHECK(A::Decide(in).reason == A::Reason::UnsupportedOp);
}

TEST_CASE("AcquireAnswer equal: verify compares by equality; the poll counters split the equal acquires",
          "[acquire-answer]") {
    const A::Decision queued{A::Answer::MetByQueued, A::Reason::None, 9, A::Producer::Puller, 5};
    CHECK(A::Compare(queued, true, 5) == A::Disagreement::None);
    CHECK(A::Compare(queued, false, 4) == A::Disagreement::Unlanded);
    const A::Decision not_met{A::Answer::NotMet, A::Reason::None, 0, A::Producer::Qmd, 5};
    CHECK(A::Compare(not_met, true, 5) == A::Disagreement::Late); // published equal, memory equal too: a wait only
    CHECK(A::Compare(not_met, false, 0) == A::Disagreement::None); // the CPU zeroed it: waiting was right

    A::Counters counters;
    A::Add(counters.poll_waits);
    A::Add(counters.poll_waits);
    A::Add(counters.poll_equal_waits);
    for (int i = 0; i < 2; ++i) {
        A::Add(counters.poll_valve);
        A::Add(counters.poll_equal_valve);
    }
    A::Add(counters.poll_idle);
    const A::Totals t = A::Take(counters);
    CHECK(t.poll_waits == 2);
    CHECK(t.poll_equal_waits == 1);
    CHECK(t.poll_valve == 2);
    CHECK(t.poll_equal_valve == 2);
    CHECK(t.poll_idle == 1);
    CHECK(t.poll_equal_idle == 0);
    CHECK(A::Take(counters).poll_equal_waits == 0);
    const std::string line = A::Format(t, 1.0, A::Mode::Noted);
    CHECK(line.find("(waits without a drain 2/s, valve drains 2/s, idle-turn drains 1/s; of them the equal acquires: "
                    "waits 1/s, valve drains 2/s, idle-turn drains 0/s)") != std::string::npos);
}

// C3-E2 (draw-path-plan 32.20 item 2): a QMD reduction (add) noted by the front.
TEST_CASE("AcquireAnswer add notes: an add on a published word, chained on a queued note, drains when it cannot be told",
          "[acquire-answer]") {
    const A::PublishedWords::Seen seen{true, 10, 50, A::Producer::Qmd};
    const A::PublishedWords::Seen none{};
    {
        // Nothing queued, a published base: KnownAdd of base + delta at the add's position.
        A::ReleaseNotes notes;
        notes.NoteAdd(0x1000, 3, 100, T, 0, seen);
        const A::Queued q = notes.At(0x1000, 99);
        CHECK(q.kind == A::QueuedKind::KnownAdd);
        CHECK(q.payload == 13);
        CHECK(q.position == 100);
        CHECK(q.translation.generation == T.generation);
        // An add chained on it: the sum grows, the kind stays, the position moves to the newest add.
        notes.NoteAdd(0x1000, 4, 120, T, 99, seen);
        const A::Queued chained = notes.At(0x1000, 99);
        CHECK(chained.kind == A::QueuedKind::KnownAdd);
        CHECK(chained.payload == 17);
        CHECK(chained.position == 120);
    }
    {
        // A store queued first: the add is exact on it (the kind stays Known: an equal acquire may use it).
        A::ReleaseNotes notes;
        notes.NoteRelease(0x1000, 5, 4, 100, T);
        notes.NoteAdd(0x1000, 2, 110, T, 0, seen);
        const A::Queued q = notes.At(0x1000, 0);
        CHECK(q.kind == A::QueuedKind::Known);
        CHECK(q.payload == 7);
        CHECK(q.position == 110);
    }
    {
        // The base ran already (the note's position is at or below consumed): the published value is the base again.
        A::ReleaseNotes notes;
        notes.NoteRelease(0x1000, 5, 4, 100, T);
        notes.NoteAdd(0x1000, 2, 150, T, 100, seen);
        const A::Queued q = notes.At(0x1000, 100);
        CHECK(q.kind == A::QueuedKind::KnownAdd);
        CHECK(q.payload == 12);
    }
    const auto unknown = [&](A::ReleaseNotes& notes, std::uint64_t address, std::uint64_t consumed) {
        const A::Queued q = notes.At(address, consumed);
        CHECK(q.kind == A::QueuedKind::Unknown);
    };
    {   // Nothing published and nothing queued: Unknown, so the acquire drains rather than read a stale word.
        A::ReleaseNotes notes;
        notes.NoteAdd(0x1000, 1, 100, T, 0, none);
        unknown(notes, 0x1000, 0);
    }
    {   // An unknown note queued: it stays unknown.
        A::ReleaseNotes notes;
        notes.Note(0x1000, 0, false, 100, T);
        notes.NoteAdd(0x1000, 1, 110, T, 0, seen);
        unknown(notes, 0x1000, 0);
    }
    {   // A note from another translation: the add does not join it.
        A::ReleaseNotes notes;
        notes.NoteRelease(0x1000, 5, 4, 100, T);
        notes.NoteAdd(0x1000, 1, 110, {T.space, T.generation + 2}, 0, seen);
        unknown(notes, 0x1000, 0);
        A::ReleaseNotes other_space;
        other_space.NoteRelease(0x1000, 5, 4, 100, T);
        other_space.NoteAdd(0x1000, 1, 110, {T.space + 1, T.generation}, 0, seen);
        unknown(other_space, 0x1000, 0);
    }
    {   // Another word's queued note in the slot (a collision): ours is Unknown, never the other word's value.
        A::ReleaseNotes notes;
        const std::uint64_t other = 0x1000 + (std::uint64_t{1} << (A::ReleaseNotes::SlotBits + 2));
        // Find a word in the same slot as 0x1000 by search, so the test does not depend on the fold.
        std::uint64_t collider = 0;
        for (std::uint64_t word = 0x2000; word < 0x2000 + (std::uint64_t{1} << 20); word += 4) {
            A::ReleaseNotes probe;
            probe.Note(0x1000, 1, true, 10, T);
            probe.Note(word, 2, true, 11, T);
            if (probe.At(0x1000, 0).kind == A::QueuedKind::Evicted) {
                collider = word;
                break;
            }
        }
        (void)other;
        REQUIRE(collider != 0);
        notes.Note(collider, 2, true, 100, T);
        notes.NoteAdd(0x1000, 1, 110, T, 0, seen);
        unknown(notes, 0x1000, 0);
    }
    {   // u32 overflow of the sum: of a base, and of a chained note.
        A::ReleaseNotes notes;
        notes.NoteAdd(0x1000, 5, 100, T, 0, {true, 0xfffffffeU, 50, A::Producer::Qmd});
        unknown(notes, 0x1000, 0);
        A::ReleaseNotes chained;
        chained.NoteAdd(0x1000, 1, 100, T, 0, {true, 0xfffffffeU, 50, A::Producer::Qmd});
        CHECK(chained.At(0x1000, 0).payload == 0xffffffffU); // exactly the maximum: still fine
        chained.NoteAdd(0x1000, 1, 110, T, 0, seen);
        unknown(chained, 0x1000, 0);
    }
    {   // An unaligned address writes part of two words: both unknown.
        A::ReleaseNotes notes;
        notes.NoteAdd(0x1002, 1, 100, T, 0, seen);
        unknown(notes, 0x1000, 0);
        unknown(notes, 0x1004, 0);
    }
}

TEST_CASE("AcquireAnswer add notes: the decision by a KnownAdd note answers gequal and drains an equal acquire",
          "[acquire-answer]") {
    A::Inputs in = Ready(12);
    in.queued = Q(A::QueuedKind::KnownAdd, 13, 100);
    {
        const A::Decision d = A::Decide(in);
        CHECK(d.answer == A::Answer::MetByQueued);
        CHECK(d.release_position == 100);
        CHECK(d.producer == A::Producer::QmdAdd);
        CHECK(d.value == 13);
        CHECK(A::PassesWithoutDrain(A::Mode::Noted, d));
    }
    in.value = 13;
    CHECK(A::Decide(in).answer == A::Answer::MetByQueued);
    in.value = 14; // falls short: the sum will not meet it
    {
        const A::Decision d = A::Decide(in);
        CHECK(d.answer == A::Answer::NotMet);
        CHECK(d.producer == A::Producer::QmdAdd);
        CHECK(A::OnPoll(A::OpAcquireGequal, d, false, false).step == A::PollStep::Wait);
    }
    // Equal: the sum rests on a published base the CPU may have reset, so it drains, even for an exact match.
    in.op = A::OpAcquireEqual;
    in.value = 13;
    {
        const A::Decision d = A::Decide(in);
        CHECK(d.answer == A::Answer::Drain);
        CHECK(d.reason == A::Reason::QueuedUnknown);
    }
    // The translation checks apply to it as to a store.
    in = Ready(12);
    in.queued = {A::QueuedKind::KnownAdd, 13, 100, {T.space, T.generation + 2}};
    CHECK(A::Decide(in).reason == A::Reason::MappingMoved);
    in.queued = {A::QueuedKind::KnownAdd, 13, 100, {T.space + 1, T.generation}};
    CHECK(A::Decide(in).reason == A::Reason::OtherSpace);
    // Verify: a noted add that did not land is unlanded; one that did is not a disagreement.
    const A::Decision met{A::Answer::MetByQueued, A::Reason::None, 100, A::Producer::QmdAdd, 13};
    CHECK(A::Compare(met, true, 13) == A::Disagreement::None);
    CHECK(A::Compare(met, false, 9) == A::Disagreement::Unlanded);
}

// PD2-E5-D1 (draw-path-plan 32.23 [D]): the last producer published at the word of a drained acquire.
TEST_CASE("AcquireAnswer drained acquires carry the last producer published at the word", "[acquire-answer]") {
    A::Inputs in = Ready(5);
    in.lists_fed = false; // a drain for a reason before the notes
    in.published = {true, 3, 10, A::Producer::Dma};
    {
        const A::Decision d = A::Decide(in);
        CHECK(d.answer == A::Answer::Drain);
        CHECK(d.last_producer == static_cast<std::uint8_t>(A::Producer::Dma));
    }
    in.published = {};
    CHECK(A::Decide(in).last_producer == A::ProducerCount); // none
    // A drain on the notes (an unknown one) names it as well.
    in = Ready(5);
    in.queued = Q(A::QueuedKind::Unknown, 0, 9);
    in.published = {true, 3, 10, A::Producer::QmdAdd};
    CHECK(A::Decide(in).last_producer == static_cast<std::uint8_t>(A::Producer::QmdAdd));

    A::Counters counters;
    in = Ready(5);
    in.lists_fed = false;
    in.published = {true, 3, 10, A::Producer::Report3D};
    A::CountDecision(counters.fresh, A::Decide(in));
    A::CountDecision(counters.fresh, A::Decide(in));
    A::CountDecision(counters.poll, A::Decide(Ready(5) /* ready: no published, no queued -> drains */));
    const A::Totals t = A::Take(counters);
    CHECK(t.fresh.drained_producer[static_cast<std::size_t>(A::Producer::Report3D)] == 2);
    CHECK(t.poll.drained_producer[A::ProducerCount] == 1);
    CHECK(t.fresh.drained_producer[A::ProducerCount] == 0);
    const std::string line = A::Format(t, 1.0, A::Mode::Noted);
    CHECK(line.find("; drained acquires by the last producer published at the word: fresh puller 0/s, QMD 0/s, QMD add "
                    "0/s, 3D report 2/s, DMA 0/s, other 0/s, none 0/s; polls puller 0/s, QMD 0/s, QMD add 0/s, 3D "
                    "report 0/s, DMA 0/s, other 0/s, none 1/s; verify: late") != std::string::npos);
    CHECK(A::Take(counters).fresh.drained_producer[static_cast<std::size_t>(A::Producer::Report3D)] == 0);
}

TEST_CASE("AcquireAnswer polls: a counter that passes the target of an equal acquire while it waits is seen (Lote1-B1)",
          "[acquire-answer]") {
    const auto never_waits = [](const A::Decision& decision) {
        for (const bool idle : {false, true}) {
            for (const bool valve : {false, true}) {
                CHECK(A::OnPoll(A::OpAcquireEqual, decision, idle, valve).step == A::PollStep::Drain);
                CHECK(A::OnPoll(A::OpAcquireEqual, decision, idle, valve).cause == A::DrainCause::Reason);
            }
        }
    };
    // NotMet by a short Known note (the counter will hold N+1 > the target N: waiting would miss N).
    A::Inputs in = Ready(5);
    in.op = A::OpAcquireEqual;
    in.queued = Q(A::QueuedKind::Known, 6, 90);
    const A::Decision short_note = A::Decide(in);
    CHECK(short_note.answer == A::Answer::NotMet);
    never_waits(short_note);
    // NotMet by a published value.
    in.queued = {};
    in.published = {true, 5, 70, A::Producer::Report3D};
    const A::Decision published = A::Decide(in);
    CHECK(published.answer == A::Answer::NotMet);
    never_waits(published);
    // Drain for nothing noted or published: the gequal poll waits on this one, the equal one drains.
    in.published = {};
    const A::Decision none = A::Decide(in);
    CHECK(none.reason == A::Reason::NoQueuedRelease);
    never_waits(none);
    in.op = A::OpAcquireGequal;
    CHECK(A::OnPoll(A::OpAcquireGequal, A::Decide(in), false, false).step == A::PollStep::Wait);
    // Met still resumes for both.
    in.op = A::OpAcquireEqual;
    in.queued = Q(A::QueuedKind::Known, 5, 90);
    CHECK(A::OnPoll(A::OpAcquireEqual, A::Decide(in), false, false).step == A::PollStep::Resume);
}

// C3-E3 (draw-path-plan 32.28): the 3D report notes (pure part) and the counters of 32.29 D1/D2.
TEST_CASE("AcquireAnswer 3D report: the register decodes to a known release, an unknown write or nothing",
          "[acquire-answer]") {
    const auto query = [](std::uint32_t operation, std::uint32_t report, bool short_query) {
        return operation | (report << 23) | (short_query ? 1U << 28 : 0U);
    };
    const auto check = [&](std::uint32_t raw, A::ReportNoteKind kind, std::uint32_t bytes) {
        const A::ReportNote note = A::ClassifyReportQuery(raw);
        CHECK(note.kind == kind);
        CHECK(note.bytes == bytes);
    };
    check(query(0, 0, true), A::ReportNoteKind::KnownRelease, 4);
    check(query(0, 0, false), A::ReportNoteKind::KnownRelease, 16);
    check(query(0, 2, true), A::ReportNoteKind::UnknownWrite, 4);   // a release of another report
    check(query(0, 21, false), A::ReportNoteKind::UnknownWrite, 16);
    check(query(2, 0, true), A::ReportNoteKind::UnknownWrite, 4);   // report only
    check(query(2, 21, false), A::ReportNoteKind::UnknownWrite, 16);
    check(query(1, 0, true), A::ReportNoteKind::None, 0);           // acquire
    check(query(3, 0, false), A::ReportNoteKind::None, 0);          // trap
}

TEST_CASE("AcquireAnswer 3D report notes: an equal acquire is met by a queued 4 or 16 byte release; an unknown write drops it",
          "[acquire-answer]") {
    for (const std::uint64_t bytes : {4ULL, 16ULL}) {
        INFO("bytes " << bytes);
        A::ReleaseNotes notes;
        notes.NoteRelease(0x1000, 7, bytes, 100, T, A::Producer::Report3D);
        const A::Queued q = notes.At(0x1000, 0);
        CHECK(q.kind == A::QueuedKind::Known);
        CHECK(q.producer == static_cast<std::uint8_t>(A::Producer::Report3D));
        A::Inputs in = Ready(7);
        in.op = A::OpAcquireEqual;
        in.queued = q;
        const A::Decision d = A::Decide(in);
        CHECK(d.answer == A::Answer::MetByQueued);
        CHECK(d.producer == A::Producer::Report3D);
        in.value = 8;
        CHECK(A::Decide(in).answer == A::Answer::NotMet);
        CHECK(A::Decide(in).producer == A::Producer::Report3D);
        // Long: the second word holds zero known, the timestamp words are unknown.
        CHECK(notes.At(0x1004, 0).kind == (bytes > 4 ? A::QueuedKind::Known : A::QueuedKind::None));
        CHECK(notes.At(0x1008, 0).kind == (bytes > 4 ? A::QueuedKind::Unknown : A::QueuedKind::None));
        // An unknown write of the same size at the word drops the Known note.
        notes.NoteUnknown(0x1000, bytes, 120, T);
        CHECK(notes.At(0x1000, 0).kind == A::QueuedKind::Unknown);
        CHECK(notes.At(0x1000, 0).position == 120);
        CHECK(notes.At(0x100c, 0).kind == (bytes > 4 ? A::QueuedKind::Unknown : A::QueuedKind::None));
        CHECK(notes.At(0x1004, 0).kind == (bytes > 4 ? A::QueuedKind::Unknown : A::QueuedKind::None)); // was Known zero
        in.queued = notes.At(0x1000, 0);
        in.value = 7;
        CHECK(A::Decide(in).reason == A::Reason::QueuedUnknown);
    }
}

TEST_CASE("AcquireAnswer counters: not met by producer and the equal ones whose target was already published",
          "[acquire-answer]") {
    A::Counters counters;
    A::Inputs in = Ready(5);
    in.op = A::OpAcquireEqual;
    in.published = {true, 5, 70, A::Producer::Report3D};
    const A::Decision match = A::Decide(in);
    CHECK(match.published_equals_target);
    in.published = {true, 6, 70, A::Producer::Report3D};
    const A::Decision other = A::Decide(in);
    CHECK_FALSE(other.published_equals_target);
    A::CountDecision(counters.fresh, match);
    A::CountDecision(counters.fresh, other);
    A::CountDecision(counters.poll, match);
    in.published = {};
    in.queued = Q(A::QueuedKind::Known, 6, 90);
    A::CountDecision(counters.poll, A::Decide(in)); // a puller note, short: not met, no published
    const A::Totals t = A::Take(counters);
    CHECK(t.fresh.not_met_producer[static_cast<std::size_t>(A::Producer::Report3D)] == 2);
    CHECK(t.fresh.not_met_equal_published == 1);
    CHECK(t.poll.not_met_equal_published == 1);
    CHECK(t.poll.not_met_producer[static_cast<std::size_t>(A::Producer::Puller)] == 1);
    const std::string line = A::Format(t, 1.0, A::Mode::Noted);
    CHECK(line.find("; not met by the producer of the note or published value: fresh puller 0/s, QMD 0/s, QMD add 0/s, "
                    "3D report 2/s, DMA 0/s, other 0/s; polls puller 1/s, QMD 0/s, QMD add 0/s, 3D report 1/s, DMA 0/s, "
                    "other 0/s; equal acquires not met with the target already published: fresh 1/s, polls 1/s") !=
          std::string::npos);
}

// SL-3 (acquire_equal=latched, docs/critical-path-study.md 8.6): the latch of a suspended equal acquire.
TEST_CASE("AcquireAnswer SL-3: a write that lands with the target lights the latch, which stays lit until taken",
          "[acquire-answer][sl3]") {
    namespace FW = VideoCommon::FrontWake;
    FW::SuspendedWords words;
    int owner = 0;
    std::uint64_t position = 0;
    REQUIRE(words.Add(&owner, 0x1000, 5, A::OpAcquireEqual));
    CHECK_FALSE(words.TakeLit(&owner, position));
    // A write that does not meet it, or lands on another word, lights nothing.
    CHECK_FALSE(words.OnWrite(0x1000, 4, 30));
    CHECK_FALSE(words.OnWrite(0x1004, 5, 30));
    CHECK_FALSE(words.TakeLit(&owner, position));
    CHECK(words.OnWrite(0x1000, 5, 40));
    CHECK(words.TakeLit(&owner, position));
    CHECK(position == 40);
    CHECK_FALSE(words.TakeLit(&owner, position)); // taken: dark again
}

TEST_CASE("AcquireAnswer SL-3: a counter that goes from N to N+1 before the poll is seen by the latch",
          "[acquire-answer][sl3]") {
    namespace FW = VideoCommon::FrontWake;
    FW::SuspendedWords words;
    int owner = 0;
    std::uint64_t position = 0;
    REQUIRE(words.Add(&owner, 0x2000, 7, A::OpAcquireEqual));
    CHECK(words.OnWrite(0x2000, 7, 50));
    CHECK_FALSE(words.OnWrite(0x2000, 8, 60)); // N+1 does not meet N, and does not unlight it
    // The poll comes after both: with the word read it would see 8 and wait for ever; the latch says 7 landed.
    CHECK(words.TakeLit(&owner, position));
    CHECK(position == 50);
    // Two lighting writes before one poll: the front waits for the later entry.
    CHECK(words.OnWrite(0x2000, 7, 70));
    CHECK(words.OnWrite(0x2000, 7, 90));
    CHECK(words.TakeLit(&owner, position));
    CHECK(position == 90);
    // A new registration (a new suspension) starts dark; a removed one lights nothing.
    CHECK(words.OnWrite(0x2000, 7, 100));
    REQUIRE(words.Add(&owner, 0x2000, 7, A::OpAcquireEqual));
    CHECK_FALSE(words.TakeLit(&owner, position));
    words.Remove(&owner);
    CHECK_FALSE(words.OnWrite(0x2000, 7, 110));
}

TEST_CASE("AcquireAnswer SL-3: a full table does not register (the poll keeps the drain)", "[acquire-answer][sl3]") {
    namespace FW = VideoCommon::FrontWake;
    FW::SuspendedWords words;
    std::array<int, FW::SuspendedWords::Capacity + 1> owners{};
    for (std::size_t i = 0; i < FW::SuspendedWords::Capacity; ++i) {
        REQUIRE(words.Add(&owners[i], 0x1000 + 4 * i, 1, A::OpAcquireEqual));
    }
    CHECK_FALSE(words.Add(&owners[FW::SuspendedWords::Capacity], 0x9000, 1, A::OpAcquireEqual));
    std::uint64_t position = 0;
    CHECK_FALSE(words.OnWrite(0x9000, 1, 5));
    CHECK_FALSE(words.TakeLit(&owners[FW::SuspendedWords::Capacity], position));
    // A mask acquire is never met by the latch.
    words.Clear();
    REQUIRE(words.Add(&owners[0], 0x1000, 1, 0x8));
    CHECK_FALSE(words.OnWrite(0x1000, 1, 5));
}

TEST_CASE("AcquireAnswer SL-3: OnLanded lights the latch only while it is tracked", "[acquire-answer][sl3]") {
    namespace FW = VideoCommon::FrontWake;
    int owner = 0;
    std::uint64_t position = 0;
    FW::SessionWords().Clear();
    REQUIRE(FW::SessionWords().Add(&owner, 0x3000, 2, A::OpAcquireEqual));
    FW::tracking.store(false);
    FW::OnLanded(0x3000, 2, 11);
    CHECK_FALSE(FW::SessionWords().TakeLit(&owner, position)); // default: nothing runs
    FW::latching.store(true);
    FW::tracking.store(true); // the latch without front_wake: lit, and no notification
    (void)FW::SessionEvent().TakeNotified(FW::Origin::Latch);
    FW::OnLanded(0x3000, 2, 12);
    CHECK(FW::SessionWords().TakeLit(&owner, position));
    CHECK(position == 12);
    CHECK(FW::SessionEvent().TakeNotified(FW::Origin::Latch) == 0);
    FW::latching.store(false);
    FW::tracking.store(false);
    FW::SessionWords().Clear();
}

TEST_CASE("AcquireAnswer SL-3: the poll of a suspended equal acquire resumes, waits or drains by the valve",
          "[acquire-answer][sl3]") {
    CHECK(A::OnEqualPoll(true, false) == A::EqualPollStep::Resume);
    CHECK(A::OnEqualPoll(true, true) == A::EqualPollStep::Resume);
    CHECK(A::OnEqualPoll(false, false) == A::EqualPollStep::Wait);
    CHECK(A::OnEqualPoll(false, true) == A::EqualPollStep::Drain);
    // The valve: the drain of the suspension arms it, 1 ms later it opens (a write the latch does not see: the guest CPU).
    A::Valve valve;
    valve.Drained(1'000'000);
    CHECK(A::OnEqualPoll(false, valve.Open(1'500'000)) == A::EqualPollStep::Wait);
    CHECK(A::OnEqualPoll(false, valve.Open(2'000'000)) == A::EqualPollStep::Drain);
}

TEST_CASE("AcquireAnswer SL-3: a fresh equal acquire is a candidate only with the target published and nothing queued",
          "[acquire-answer][sl3]") {
    A::Inputs in = Ready(5);
    in.op = A::OpAcquireEqual;
    in.published = {true, 5, 77, A::Producer::Qmd};
    const A::Decision published = A::Decide(in);
    CHECK(A::FreshEqualCandidate(A::OpAcquireEqual, published));
    CHECK(published.published_position == 77);
    // Memory decides: equal goes on, anything else (the guest CPU reset the word) is today's drain.
    CHECK(A::FreshEqualMemoryAgrees(5, 5));
    CHECK_FALSE(A::FreshEqualMemoryAgrees(0, 5));
    CHECK_FALSE(A::FreshEqualMemoryAgrees(6, 5));
    // A published value that is not the target, a gequal acquire, a queued release, a GPU-written page: not a candidate.
    in.published.value = 4;
    CHECK_FALSE(A::FreshEqualCandidate(A::OpAcquireEqual, A::Decide(in)));
    in = Ready(5);
    in.published = {true, 5, 77, A::Producer::Qmd};
    CHECK_FALSE(A::FreshEqualCandidate(A::OpAcquireGequal, A::Decide(in)));
    in.op = A::OpAcquireEqual;
    in.queued = Q(A::QueuedKind::Known, 6, 90);
    CHECK_FALSE(A::FreshEqualCandidate(A::OpAcquireEqual, A::Decide(in)));
    in.queued = Q(A::QueuedKind::Unknown, 0, 90);
    CHECK_FALSE(A::FreshEqualCandidate(A::OpAcquireEqual, A::Decide(in)));
    in.queued = {};
    in.page_gpu_written = true;
    CHECK_FALSE(A::FreshEqualCandidate(A::OpAcquireEqual, A::Decide(in)));
    in.page_gpu_written = false;
    in.published.found = false;
    CHECK_FALSE(A::FreshEqualCandidate(A::OpAcquireEqual, A::Decide(in)));
}

// docs/draw-path-plan.md 32.154 (the stuck channel with the word at the target): one resume looks at a suspended acquire
// twice, the front loop's look (Scheduler::ResumePending) and then the step's (Puller::ResumeNativeAcquire). These model
// one look as Puller::LookAtNativeAcquire takes it, through the pure decision functions, over several rounds.
namespace {

// A gequal look with acquire_answer=noted: Decide, OnPoll and the valve; a drain reads `memory_word`.
struct GequalLook {
    A::Inputs in;
    A::Valve valve;
    std::uint32_t memory_word{};
    int drains{};
    bool operator()(bool idle, std::uint64_t now) {
        const A::Decision decision = A::Decide(in);
        const A::Poll poll = A::OnPoll(in.op, decision, idle, valve.Open(now));
        if (poll.step == A::PollStep::Resume) {
            return true;
        }
        if (poll.step == A::PollStep::Wait) {
            return false;
        }
        valve.Drained(now);
        ++drains;
        return A::Meets(in.op, memory_word, in.value);
    }
};

// An equal look with acquire_equal=latched: the latch, OnEqualPoll and the valve; a drain reads `memory_word`.
struct EqualLatchLook {
    VideoCommon::FrontWake::SuspendedWords* words{};
    const void* owner{};
    std::uint32_t target{};
    A::Valve valve;
    std::uint32_t memory_word{};
    bool operator()(std::uint64_t now) {
        std::uint64_t position = 0;
        const bool lit = words->TakeLit(owner, position);
        switch (A::OnEqualPoll(lit, valve.Open(now))) {
        case A::EqualPollStep::Resume:
            return true;
        case A::EqualPollStep::Wait:
            return false;
        case A::EqualPollStep::Drain:
            break;
        }
        valve.Drained(now);
        return memory_word == target;
    }
};

// Rounds of the front loop every `period` ns: each look that says "ready" is followed at once by the step's look.
// Whether the step resumed the channel within `rounds`.
template <class Look>
bool StepResumes(A::ResumeMemo& memo, bool keep, int rounds, std::uint64_t period, Look&& look) {
    for (int round = 1; round <= rounds; ++round) {
        const std::uint64_t now = static_cast<std::uint64_t>(round) * period;
        if (memo.Check(keep, [&] { return look(now); }) && memo.Check(keep, [&] { return look(now); })) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("AcquireAnswer ResumeMemo: a gequal acquire met in memory resumes although the published slot cannot see it",
          "[acquire-answer][resume-memo]") {
    // release_landing=fenced: the word landed (memory 0x4d6) but its published slot was invalidated by the two writers,
    // so Decide finds nothing (NoQueuedRelease) and a busy poll waits for the valve.
    GequalLook look;
    look.in = Ready(0x4d6);
    look.memory_word = 0x4d6;
    look.valve.Drained(0); // the suspension's own drain
    REQUIRE(A::Decide(look.in).reason == A::Reason::NoQueuedRelease);
    GequalLook stuck = look;
    // The memo: the first valve drain finds the word, and the step resumes within one valve period.
    A::ResumeMemo memo;
    CHECK(StepResumes(memo, true, 3, 500'000, [&](std::uint64_t now) { return look(false, now); }));
    CHECK(look.drains == 1);
    memo.Clear(); // the resume
    CHECK_FALSE(memo.Held());
    // Without it the step's look finds the valve its predecessor just closed and waits, every round (the alarm's state).
    A::ResumeMemo none;
    CHECK_FALSE(StepResumes(none, false, 16, 500'000, [&](std::uint64_t now) { return stuck(false, now); }));
    CHECK(stuck.drains > 4);
    // An idle look drains at once; the busy step after it resumes on the memo.
    GequalLook idle = look;
    idle.valve = {};
    idle.valve.Drained(1'000'000);
    A::ResumeMemo idle_memo;
    CHECK(idle_memo.Check(true, [&] { return idle(true, 1'000'100); }));
    CHECK(idle_memo.Check(true, [&] { return idle(false, 1'000'200); }));
}

TEST_CASE("AcquireAnswer ResumeMemo: an equal acquire whose latch the first look took resumes at the step",
          "[acquire-answer][resume-memo][sl3]") {
    namespace FW = VideoCommon::FrontWake;
    int owner = 0;
    for (const bool keep : {true, false}) {
        FW::SuspendedWords words;
        REQUIRE(words.Add(&owner, 0x3000, 1, A::OpAcquireEqual));
        EqualLatchLook look;
        look.words = &words;
        look.owner = &owner;
        look.target = 1;
        look.valve.Drained(0);
        look.memory_word = 1;
        CHECK(words.OnWrite(0x3000, 1, 10)); // the landing lights the latch
        // The front loop's look takes the latch; the step's look finds it dark and the valve closed; later rounds drain
        // on the valve and find the word, and each step after them waits again.
        A::ResumeMemo memo;
        CHECK(StepResumes(memo, keep, 16, 600'000, [&](std::uint64_t now) { return look(now); }) == keep);
    }
}

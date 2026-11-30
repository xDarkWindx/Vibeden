// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdint>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "video_core/engines/front_release_notes.h"

namespace {

namespace A = Tegra::Engines::AcquireAnswer;
namespace F = Tegra::Engines::FrontReleaseNotes;

constexpr A::Translation T{1, 1};

// The decision of a gequal or equal acquire of `value` at 0x1000 with the notes' word, every other input ready.
A::Decision DecideAt(const A::ReleaseNotes& notes, std::uint32_t op, std::uint32_t value, std::uint64_t consumed) {
    A::Inputs in;
    in.op = op;
    in.value = value;
    in.front_macros = true;
    in.releases_land_at_once = true;
    in.lists_fed = true;
    in.translated = true;
    in.translation = T;
    in.translation_after = T.generation;
    in.queued = notes.At(0x1000, consumed);
    return A::Decide(in);
}

} // namespace

TEST_CASE("FrontReleaseNotes copy launch: one word, four words or nothing, from semaphore_type", "[front-release-notes]") {
    CHECK_FALSE(F::ClassifyCopyLaunch(0).writes);
    CHECK(F::ClassifyCopyLaunch(1u << 3).writes);
    CHECK(F::ClassifyCopyLaunch(1u << 3).bytes == 4);
    CHECK(F::ClassifyCopyLaunch(2u << 3).bytes == 16);
    CHECK_FALSE(F::ClassifyCopyLaunch(3u << 3).writes); // the back asserts and writes nothing
    // Other launch bits do not matter.
    CHECK(F::ClassifyCopyLaunch((1u << 3) | 0x3 | (1u << 19)).bytes == 4);
}

TEST_CASE("FrontReleaseNotes copy semaphore copy: a word counts in the start and engine it was written in",
          "[front-release-notes]") {
    F::CopySemaphoreCopy copy;
    const int engine_a = 0;
    const int engine_b = 0;
    CHECK_FALSE(copy.At(&engine_a, 1).address_known);
    copy.Write(&engine_a, 0x240, 0x1ff, 1); // only the low 8 bits of upper are the address
    copy.Write(&engine_a, 0x241, 0x2000, 1);
    auto at = copy.At(&engine_a, 1);
    CHECK(at.address_known);
    CHECK_FALSE(at.payload_known);
    CHECK(at.address == ((std::uint64_t{0xff} << 32) | 0x2000));
    copy.Write(&engine_a, 0x242, 9, 1);
    copy.Write(&engine_a, 0x300, 1u << 3, 1); // not a semaphore register: ignored
    at = copy.At(&engine_a, 1);
    CHECK(at.payload_known);
    CHECK(at.payload == 9);
    // A new start of the split: what was copied in the previous one counts for nothing.
    CHECK_FALSE(copy.At(&engine_a, 2).address_known);
    CHECK_FALSE(copy.At(&engine_a, 2).payload_known);
    copy.Write(&engine_a, 0x242, 10, 2);
    CHECK(copy.At(&engine_a, 2).payload_known);
    CHECK_FALSE(copy.At(&engine_a, 2).address_known);
    // Another engine starts over.
    copy.Write(&engine_b, 0x241, 0x3000, 2);
    CHECK_FALSE(copy.At(&engine_a, 2).payload_known);
    CHECK_FALSE(copy.At(&engine_b, 2).payload_known);
    CHECK_FALSE(copy.At(&engine_b, 2).address_known);
    CHECK_FALSE(copy.At(&engine_b, 0).address_known); // 0 is never a start
}

TEST_CASE("FrontReleaseNotes blind write: a known note older than it reads as a lower bound until the back ran it",
          "[front-release-notes]") {
    A::ReleaseNotes notes;
    notes.NoteRelease(0x1000, 5, 4, 100, T, A::Producer::Report3D);
    // No blind write: the note is exact, an equal acquire of 5 passes.
    CHECK(notes.At(0x1000, 0).kind == A::QueuedKind::Known);
    CHECK(DecideAt(notes, A::OpAcquireEqual, 5, 0).answer == A::Answer::MetByQueued);
    notes.NoteBlind(110);
    CHECK(notes.At(0x1000, 0).kind == A::QueuedKind::KnownAdd);
    CHECK(notes.At(0x1000, 0).payload == 5);
    // gequal keeps what the note says (the word does not drop); equal drains.
    CHECK(DecideAt(notes, A::OpAcquireGequal, 5, 0).answer == A::Answer::MetByQueued);
    CHECK(DecideAt(notes, A::OpAcquireGequal, 6, 0).answer == A::Answer::NotMet);
    CHECK(DecideAt(notes, A::OpAcquireEqual, 5, 0).answer == A::Answer::Drain);
    CHECK(DecideAt(notes, A::OpAcquireEqual, 5, 0).reason == A::Reason::QueuedUnknown);
    // The back ran both: nothing queued.
    CHECK(notes.At(0x1000, 110).kind == A::QueuedKind::None);
    // A note sent after the blind write is exact again.
    notes.NoteRelease(0x1000, 7, 4, 120, T, A::Producer::Dma);
    CHECK(notes.At(0x1000, 0).kind == A::QueuedKind::Known);
    // Unknown and evicted notes stay what they are.
    notes.NoteUnknown(0x2000, 4, 105, T);
    CHECK(notes.At(0x2000, 0).kind == A::QueuedKind::Unknown);
    // A reset forgets it.
    notes.Reset();
    notes.NoteRelease(0x1000, 5, 4, 100, T);
    CHECK(notes.At(0x1000, 0).kind == A::QueuedKind::Known);
}

TEST_CASE("FrontReleaseNotes blind write: an add on a known base older than it is a lower bound", "[front-release-notes]") {
    const A::PublishedWords::Seen none{};
    {
        A::ReleaseNotes notes;
        notes.NoteRelease(0x1000, 5, 4, 100, T);
        notes.NoteAdd(0x1000, 2, 120, T, 0, none);
        CHECK(notes.At(0x1000, 0).kind == A::QueuedKind::Known); // exact base: exact sum
        CHECK(notes.At(0x1000, 0).payload == 7);
    }
    {
        A::ReleaseNotes notes;
        notes.NoteRelease(0x1000, 5, 4, 100, T);
        notes.NoteBlind(110);
        notes.NoteAdd(0x1000, 2, 120, T, 0, none);
        const A::Queued queued = notes.At(0x1000, 0);
        CHECK(queued.kind == A::QueuedKind::KnownAdd);
        CHECK(queued.payload == 7);
        CHECK(queued.producer == static_cast<std::uint8_t>(A::Producer::QmdAdd));
        // The back ran the blind write: the add is still a lower bound (its base was not exact when it was noted).
        CHECK(notes.At(0x1000, 115).kind == A::QueuedKind::KnownAdd);
    }
    {
        // The back ran the blind write before the add was noted: the base is exact again.
        A::ReleaseNotes notes;
        notes.NoteRelease(0x1000, 5, 4, 112, T);
        notes.NoteBlind(110);
        notes.NoteAdd(0x1000, 2, 120, T, 111, none);
        CHECK(notes.At(0x1000, 111).kind == A::QueuedKind::Known);
    }
}

TEST_CASE("FrontReleaseNotes line: the mode, the notes and the acquires met by a queued release by producer",
          "[front-release-notes]") {
    // Start from zero whatever ran before in this process.
    (void)F::Format(false, 1.0);
    F::Count(F::SessionCounters().report_known);
    F::Count(F::SessionCounters().report_known);
    F::Count(F::SessionCounters().copy_unknown);
    A::Counters::Site site;
    A::CountDecision(site, {A::Answer::MetByQueued, A::Reason::None, 10, A::Producer::Report3D, 5});
    A::CountDecision(site, {A::Answer::MetByQueued, A::Reason::None, 10, A::Producer::Dma, 5});
    A::CountDecision(site, {A::Answer::MetByQueued, A::Reason::None, 10, A::Producer::Dma, 5});
    const std::string line = F::Format(true, 2.0);
    CHECK(line.starts_with("Front release notes (SL-4, front_release_notes=all): 3D reports noted known 1/s, unknown "
                           "0/s; copy semaphores noted known 0/s, unknown 1/s, without an address 0/s"));
    CHECK(line.find("by producer: puller 0/s, QMD 0/s, QMD add 0/s, 3D report 1/s, DMA 1/s, other 0/s") !=
          std::string::npos);
    // Taken: the next window starts at zero.
    CHECK(F::Format(false, 1.0).find("3D reports noted known 0/s") != std::string::npos);
}

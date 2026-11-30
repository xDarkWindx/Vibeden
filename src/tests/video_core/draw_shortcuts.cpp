// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 18.2: the pure decisions and the two statistics lines of video_core/draw_shortcuts.h. Run by
// tools/frame-stats-harness (the [draw-shortcuts] cases) and by the emulator's test target.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include "video_core/draw_shortcuts.h"

namespace DS = VideoCommon::DrawShortcuts;

namespace {
DS::PipelineKeyReuse AllClean() {
    return {.pipeline_valid = true, .same_channel = true, .registers_clean = true,
            .shaders_clean = true, .topology_same = true, .settings_same = true};
}
} // namespace

TEST_CASE("draw shortcuts: the pipeline key is skipped only when every input is clean", "[draw-shortcuts]") {
    CHECK(DS::MaySkipPipelineKey(AllClean()));
    auto in = AllClean();
    in.pipeline_valid = false;
    CHECK_FALSE(DS::MaySkipPipelineKey(in));
    in = AllClean();
    in.same_channel = false;
    CHECK_FALSE(DS::MaySkipPipelineKey(in));
    in = AllClean();
    in.registers_clean = false;
    CHECK_FALSE(DS::MaySkipPipelineKey(in));
    in = AllClean();
    in.shaders_clean = false;
    CHECK_FALSE(DS::MaySkipPipelineKey(in));
    in = AllClean();
    in.topology_same = false;
    CHECK_FALSE(DS::MaySkipPipelineKey(in));
    in = AllClean();
    in.settings_same = false;
    CHECK_FALSE(DS::MaySkipPipelineKey(in));
}

TEST_CASE("draw shortcuts: the index bind is skipped only when handle, offset and type repeat", "[draw-shortcuts]") {
    const DS::IndexBind last{.buffer = 0x10, .offset = 64, .type = 1, .known = true};
    CHECK(DS::MaySkipIndexBind(last, last));
    DS::IndexBind other = last;
    other.buffer = 0x11;
    CHECK_FALSE(DS::MaySkipIndexBind(last, other));
    other = last;
    other.offset = 68;
    CHECK_FALSE(DS::MaySkipIndexBind(last, other));
    other = last;
    other.type = 0;
    CHECK_FALSE(DS::MaySkipIndexBind(last, other));
    // A new command buffer: nothing known, so the first bind is recorded even when the values repeat.
    DS::IndexBind fresh = last;
    fresh.known = false;
    CHECK_FALSE(DS::MaySkipIndexBind(fresh, last));
    CHECK_FALSE(DS::MaySkipIndexBind(DS::IndexBind{}, DS::IndexBind{}));
}

TEST_CASE("draw shortcuts: the rescaling push is skipped only when layout and all six words repeat", "[draw-shortcuts]") {
    DS::RescalePush last{.layout = 7, .words = {1, 2, 3, 4, 5, 6}, .known = true};
    CHECK(DS::MaySkipRescalePush(last, last));
    DS::RescalePush other = last;
    other.layout = 8;
    CHECK_FALSE(DS::MaySkipRescalePush(last, other));
    for (std::size_t word = 0; word < DS::RescaleWords; ++word) {
        other = last;
        other.words[word] += 1;
        INFO(word);
        CHECK_FALSE(DS::MaySkipRescalePush(last, other));
    }
    DS::RescalePush fresh = last;
    fresh.known = false;
    CHECK_FALSE(DS::MaySkipRescalePush(fresh, last));
}

TEST_CASE("draw shortcuts: the first cache with something follows the order the caches are applied", "[draw-shortcuts]") {
    using F = DS::FirstChange;
    CHECK(DS::ClassifyQuiet({}) == F::None);
    CHECK(DS::ClassifyQuiet({.image = true}) == F::Image);
    CHECK(DS::ClassifyQuiet({.buffer_armed = true}) == F::BufferArmed);
    CHECK(DS::ClassifyQuiet({.buffer_gpu_modified = true}) == F::BufferGpuModified);
    CHECK(DS::ClassifyQuiet({.shader = true}) == F::Shader);
    CHECK(DS::ClassifyQuiet({.query = true}) == F::Query);
    CHECK(DS::ClassifyQuiet({.image = true, .buffer_armed = true, .shader = true, .query = true}) == F::Image);
    CHECK(DS::ClassifyQuiet({.buffer_armed = true, .buffer_gpu_modified = true, .shader = true}) ==
          F::BufferGpuModified);
    CHECK(DS::ClassifyQuiet({.buffer_armed = true, .shader = true, .query = true}) == F::BufferArmed);
    CHECK(DS::ClassifyQuiet({.shader = true, .query = true}) == F::Shader);
}

TEST_CASE("draw shortcuts: the Draw shortcuts line", "[draw-shortcuts]") {
    DS::Counters counters;
    for (int i = 0; i < 8; ++i) {
        DS::NoteDraw(counters, DS::Item::PipelineKey, false);
    }
    DS::NoteDraw(counters, DS::Item::PipelineKey, true);
    for (int i = 0; i < 4; ++i) {
        DS::NoteDraw(counters, DS::Item::IndexBind, false);
    }
    DS::NoteDraw(counters, DS::Item::RescalePush, false);
    DS::NoteDraw(counters, DS::Item::RescalePush, true);
    DS::NoteDraw(counters, DS::Item::RescalePush, true);
    const auto totals = DS::Take(counters);
    CHECK(totals.taken[0] == 8);
    CHECK(totals.differed[0] == 1);
    CHECK(totals.taken[1] == 4);
    CHECK(totals.differed[1] == 0);
    CHECK(totals.taken[2] == 1);
    CHECK(totals.differed[2] == 2);
    CHECK(DS::Format(totals, 2.0) ==
          "Draw shortcuts (draw-path-plan 18.2): pipeline key 4/s taken, 1 differed; index bind 2/s taken, 0 differed; "
          "rescaling push 0/s taken, 2 differed (a difference is a defect: the old result was used)");
    // Taken empties the counters.
    const auto again = DS::Take(counters);
    CHECK(again.taken[0] == 0);
    CHECK(again.differed[2] == 0);
}

TEST_CASE("draw shortcuts: the Quiet invalidations line", "[draw-shortcuts]") {
    using F = DS::FirstChange;
    using K = DS::QuietKind;
    DS::QuietCounters counters;
    for (int i = 0; i < 6; ++i) {
        DS::NoteQuiet(counters, K::FlushBatch, F::None);
    }
    DS::NoteQuiet(counters, K::FlushBatch, F::Image);
    DS::NoteQuiet(counters, K::FlushBatch, F::BufferArmed);
    DS::NoteQuiet(counters, K::FlushBatch, F::BufferGpuModified);
    DS::NoteQuiet(counters, K::FlushBatch, F::Shader);
    DS::NoteQuiet(counters, K::InlineUpload, F::Query);
    DS::NoteQuiet(counters, K::InlineUpload, F::None);
    const auto totals = DS::TakeQuiet(counters);
    CHECK(totals.Batches(K::FlushBatch) == 10);
    CHECK(totals.Batches(K::InlineUpload) == 2);
    CHECK(DS::FormatQuiet(totals, 1.0) ==
          "Quiet invalidations (ID-0): flush caching batches 10/s, quiet 60.0%; first cache with something: image 1/s, "
          "buffer armed 1/s, buffer GPU-modified 1/s, shader 1/s, query 0/s; inline upload invalidations 2/s, quiet "
          "50.0%; first cache with something: image 0/s, buffer armed 0/s, buffer GPU-modified 0/s, shader 0/s, query 1/s; "
          "quiet bits (draw-path-plan 20.1): off");
    CHECK(DS::FormatQuiet(DS::QuietTotals{}, 1.0).find("quiet 0.0%") != std::string::npos);
}

TEST_CASE("draw shortcuts: the quiet bits part of the Quiet invalidations line and the self-check", "[draw-shortcuts]") {
    using F = DS::FirstChange;
    using K = DS::QuietKind;
    using V = DS::BitsVerdict;
    // The verdict: only a batch the bits called quiet is judged; a classification that found something is a disagreement
    // while the bits still say quiet, and a race with an arming site once they do not.
    CHECK(DS::JudgeQuietBits(false, F::None, false) == V::NotAsked);
    CHECK(DS::JudgeQuietBits(false, F::Image, true) == V::NotAsked);
    CHECK(DS::JudgeQuietBits(true, F::None, true) == V::Agree);
    CHECK(DS::JudgeQuietBits(true, F::None, false) == V::Agree);
    CHECK(DS::JudgeQuietBits(true, F::Query, true) == V::Disagree);
    CHECK(DS::JudgeQuietBits(true, F::Shader, false) == V::Raced);
    for (const F first : {F::Image, F::BufferArmed, F::BufferGpuModified, F::Shader, F::Query}) {
        CHECK(DS::JudgeQuietBits(true, first, true) == V::Disagree);
        CHECK(DS::JudgeQuietBits(true, first, false) == V::Raced);
    }
    CHECK(std::string{DS::FirstChangeName(F::Image)} == "an image");
    CHECK(std::string{DS::FirstChangeName(F::Shader)} == "a shader entry or a pending removal");
    DS::QuietCounters counters;
    DS::NoteBitsVerdict(counters, K::FlushBatch, V::NotAsked);
    for (int i = 0; i < 5; ++i) {
        DS::NoteBitsVerdict(counters, K::FlushBatch, V::Agree);
    }
    DS::NoteBitsVerdict(counters, K::FlushBatch, V::Raced);
    DS::NoteBitsVerdict(counters, K::InlineUpload, V::Agree);
    DS::NoteBitsVerdict(counters, K::InlineUpload, V::Disagree);
    DS::NoteBitsVerdict(counters, K::InlineUpload, V::Disagree);
    auto totals = DS::TakeQuiet(counters);
    CHECK(totals.bits_quiet[0] == 6);
    CHECK(totals.bits_quiet[1] == 3);
    CHECK(totals.disagreed == 2);
    CHECK(totals.raced == 1);
    const auto again = DS::TakeQuiet(counters); // Take empties the counters
    CHECK(again.bits_quiet[0] == 0);
    CHECK(again.disagreed == 0);
    CHECK(again.raced == 0);
    totals.bits_on = true;
    totals.bits_set = 40;
    totals.bits_cleared = 12;
    totals.epoch_conflicts = 2;
    const std::string line = DS::FormatQuiet(totals, 2.0);
    CHECK(line.ends_with("; quiet bits (draw-path-plan 20.1): called quiet by the bits, flush caching 3/s, inline 2/s; bits set "
                         "20/s, cleared by arming 6/s, epoch conflicts 1/s; self-check disagreements 2 (must be 0), raced with "
                         "an arming 1"));
    // The first parts of the line are not touched by the bits part.
    CHECK(line.starts_with("Quiet invalidations (ID-0): flush caching batches 0/s, quiet 0.0%;"));
}

namespace {
// docs/critical-path-study.md 10.133 T2: a texture owner whose quiet answer per range the test scripts, and a log of the
// order of the fence, the tests and the notices.
struct NoticeWorld {
    std::vector<std::string> events;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> told;
    std::vector<std::uint64_t> active; ///< addresses of the ranges whose pages are NOT quiet; every other range is

    bool Quiet(std::uint64_t address, std::uint64_t size) {
        events.push_back("test " + std::to_string(address));
        (void)size;
        for (const std::uint64_t a : active) {
            if (a == address) {
                return false;
            }
        }
        return true;
    }
    DS::TextureNoticeBefore Before(DS::PendingTextureNotices& pending, std::uint64_t address, std::uint64_t size) {
        return DS::NoteTextureNotice(pending, address, size,
                                     [&](std::uint64_t a, std::uint64_t s) { return Quiet(a, s); });
    }
    std::uint32_t After(DS::PendingTextureNotices& pending) {
        return DS::CompleteTextureNotices(
            pending, [&] { events.push_back("fence"); }, [&](std::uint64_t a, std::uint64_t s) { return Quiet(a, s); },
            [&](std::uint64_t a, std::uint64_t s) {
                events.push_back("notify " + std::to_string(a));
                told.emplace_back(a, s);
            });
    }
};
} // namespace

TEST_CASE("texture notice: an owner active before the store is told before it, and nothing waits for after",
          "[draw-shortcuts]") {
    using B = DS::TextureNoticeBefore;
    NoticeWorld world;
    world.active = {0x1000};
    DS::PendingTextureNotices pending;
    CHECK(world.Before(pending, 0x1000, 8) == B::LockNow);
    CHECK(pending.count == 0);
    world.events.clear();
    CHECK(world.After(pending) == 0);
    CHECK(world.events.empty()); // no fence and no test: nothing was noted
    CHECK(world.told.empty());
}

TEST_CASE("texture notice: quiet before and quiet after skips the notice; the after-test fences first",
          "[draw-shortcuts]") {
    using B = DS::TextureNoticeBefore;
    NoticeWorld world;
    DS::PendingTextureNotices pending;
    CHECK(world.Before(pending, 0x2000, 16) == B::Noted);
    REQUIRE(pending.count == 1);
    CHECK(pending.ranges[0].address == 0x2000);
    CHECK(pending.ranges[0].size == 16);
    world.events.clear();
    // ... the store ...
    CHECK(world.After(pending) == 0);
    CHECK(world.events == std::vector<std::string>{"fence", "test 8192"});
    CHECK(world.told.empty());
    CHECK(pending.count == 0);
    // A second completion has nothing left.
    world.events.clear();
    CHECK(world.After(pending) == 0);
    CHECK(world.events.empty());
}

TEST_CASE("texture notice: quiet before and active after (the owner armed in between) is told after the store",
          "[draw-shortcuts]") {
    using B = DS::TextureNoticeBefore;
    NoticeWorld world;
    DS::PendingTextureNotices pending;
    CHECK(world.Before(pending, 0x3000, 4) == B::Noted);
    world.events.clear();
    world.active = {0x3000}; // the owner arms between the before-test and the after-test
    CHECK(world.After(pending) == 1);
    CHECK(world.events == std::vector<std::string>{"fence", "test 12288", "notify 12288"});
    REQUIRE(world.told.size() == 1);
    CHECK(world.told[0] == std::pair<std::uint64_t, std::uint64_t>{0x3000, 4});
    CHECK(pending.count == 0);
}

TEST_CASE("texture notice: an exclusive store that fails runs the same after-test", "[draw-shortcuts]") {
    using B = DS::TextureNoticeBefore;
    // The decision is not told whether a store happened: the same calls and the same answers with and without one.
    for (const bool arm_between : {false, true}) {
        INFO(arm_between);
        NoticeWorld world;
        DS::PendingTextureNotices pending;
        CHECK(world.Before(pending, 0x4000, 8) == B::Noted);
        world.events.clear();
        // ... the compare-and-swap fails: nothing stored ...
        if (arm_between) {
            world.active = {0x4000};
        }
        CHECK(world.After(pending) == (arm_between ? 1u : 0u));
        REQUIRE(world.events.size() >= 2);
        CHECK(world.events[0] == "fence");
        CHECK(world.events[1] == "test 16384");
        CHECK(world.told.size() == (arm_between ? 1u : 0u));
        CHECK(pending.count == 0); // no range stays pending on the thread
    }
}

TEST_CASE("texture notice: several ranges (device aliases) get one decision each", "[draw-shortcuts]") {
    using B = DS::TextureNoticeBefore;
    NoticeWorld world;
    world.active = {0x6000};
    DS::PendingTextureNotices pending;
    CHECK(world.Before(pending, 0x5000, 8) == B::Noted);
    CHECK(world.Before(pending, 0x6000, 8) == B::LockNow);
    CHECK(world.Before(pending, 0x7000, 8) == B::Noted);
    CHECK(world.Before(pending, 0x8000, 8) == B::Noted);
    CHECK(pending.count == 3);
    world.events.clear();
    world.active = {0x7000}; // armed in between: only this one is told after
    CHECK(world.After(pending) == 1);
    CHECK(world.events == std::vector<std::string>{"fence", "test 20480", "test 28672", "notify 28672", "test 32768"});
    REQUIRE(world.told.size() == 1);
    CHECK(world.told[0].first == 0x7000);
}

TEST_CASE("texture notice: a range that does not fit the note is told before the store", "[draw-shortcuts]") {
    using B = DS::TextureNoticeBefore;
    NoticeWorld world;
    DS::PendingTextureNotices pending;
    for (std::uint32_t slot = 0; slot < DS::PendingTextureNotices::Slots; ++slot) {
        CHECK(world.Before(pending, 0x10000 + slot * 0x1000, 8) == B::Noted);
    }
    CHECK(pending.count == DS::PendingTextureNotices::Slots);
    // Past the slots: told now; the noted ones are untouched.
    CHECK(world.Before(pending, 0x20000, 8) == B::Overflow);
    CHECK(pending.count == DS::PendingTextureNotices::Slots);
    CHECK(pending.ranges[DS::PendingTextureNotices::Slots - 1].address == 0x13000);
    // A size past 32 bits never fits a slot, even with slots free.
    DS::PendingTextureNotices fresh;
    CHECK(world.Before(fresh, 0x30000, std::uint64_t{1} << 32) == B::Unfit);
    CHECK(fresh.count == 0);
    CHECK(world.Before(fresh, 0x30000, (std::uint64_t{1} << 32) - 1) == B::Noted);
    CHECK(fresh.ranges[0].size == 0xffffffffu);
    // An active range is LockNow whatever the slots say.
    world.active = {0x20000};
    CHECK(world.Before(pending, 0x20000, 8) == B::LockNow);
    // The thread's own pending set starts empty.
    CHECK(DS::ThreadTextureNotices().count == 0);
}

TEST_CASE("texture notice: the counters and the CPU write texture notice line", "[draw-shortcuts]") {
    using B = DS::TextureNoticeBefore;
    using V = DS::BitsVerdict;
    DS::TextureNoticeCounters counters;
    for (int i = 0; i < 6; ++i) {
        DS::NoteTextureBefore(counters, B::Noted);
    }
    for (int i = 0; i < 4; ++i) {
        DS::NoteTextureBefore(counters, B::LockNow);
    }
    DS::NoteTextureBefore(counters, B::Overflow);
    DS::NoteTextureBefore(counters, B::Overflow);
    DS::NoteTextureBefore(counters, B::Unfit);
    DS::NoteTextureAfter(counters, 4, 1);
    DS::NoteTextureAfter(counters, 2, 0);
    DS::NoteTextureVerify(counters, V::NotAsked);
    DS::NoteTextureVerify(counters, V::NotAsked);
    DS::NoteTextureVerify(counters, V::NotAsked);
    DS::NoteTextureVerify(counters, V::Agree);
    DS::NoteTextureVerify(counters, V::Disagree);
    DS::NoteTextureVerify(counters, V::Raced);
    DS::NoteTextureVerify(counters, V::Raced);
    const DS::TextureNoticeTotals t = DS::TakeTextureNotice(counters);
    CHECK(t.noted == 6);
    CHECK(t.locked_before == 4);
    CHECK(t.overflow == 2);
    CHECK(t.unfit == 1);
    CHECK(t.quiet_after == 5);
    CHECK(t.told_after == 1);
    CHECK(t.not_compared == 3);
    CHECK(t.compared == 4); // agree, disagree and the two races
    CHECK(t.disagree == 1);
    CHECK(t.raced == 2);
    const DS::TextureNoticeTotals again = DS::TakeTextureNotice(counters); // Take empties the counters
    CHECK(again.noted == 0);
    CHECK(again.quiet_after == 0);
    CHECK(again.compared == 0);
    CHECK(again.disagree == 0);
    CHECK(DS::FormatTextureNotice(t, false, 1.0) ==
          "CPU write texture notice (critical-path-study 10.133 T2): map: told before the store (owner active) 4/s, "
          "noted 6/s (quiet after the store 5/s, told after it 1/s); told before the store past the slots 2/s, too "
          "large to note 1/s");
    CHECK(DS::FormatTextureNotice(t, true, 1.0) ==
          "CPU write texture notice (critical-path-study 10.133 T2): verify: compared 4/s, not compared (bits not "
          "quiet) 3/s; disagree 1 (must be 0), raced with an arming 2");
    // The rate is per second of the window.
    CHECK(DS::FormatTextureNotice(t, false, 2.0).find("noted 3/s") != std::string::npos);
}

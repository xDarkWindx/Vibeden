// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 18.2: the pure decisions and the two statistics lines of video_core/draw_shortcuts.h. Run by
// tools/frame-stats-harness (the [draw-shortcuts] cases) and by the emulator's test target.

#include <catch2/catch_test_macros.hpp>
#include "video_core/draw_shortcuts.h"

namespace DS = VideoCommon::DrawShortcuts;

namespace {
DS::PipelineKeyReuse AllClean() {
    return {.policy_on = true, .pipeline_valid = true, .same_channel = true, .registers_clean = true,
            .shaders_clean = true, .topology_same = true, .settings_same = true};
}
} // namespace

TEST_CASE("draw shortcuts: the pipeline key is skipped only when every input is clean", "[draw-shortcuts]") {
    CHECK(DS::MaySkipPipelineKey(AllClean()));
    auto in = AllClean();
    in.policy_on = false;
    CHECK_FALSE(DS::MaySkipPipelineKey(in));
    in = AllClean();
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
    CHECK(DS::MaySkipIndexBind(true, last, last));
    CHECK_FALSE(DS::MaySkipIndexBind(false, last, last));
    DS::IndexBind other = last;
    other.buffer = 0x11;
    CHECK_FALSE(DS::MaySkipIndexBind(true, last, other));
    other = last;
    other.offset = 68;
    CHECK_FALSE(DS::MaySkipIndexBind(true, last, other));
    other = last;
    other.type = 0;
    CHECK_FALSE(DS::MaySkipIndexBind(true, last, other));
    // A new command buffer: nothing known, so the first bind is recorded even when the values repeat.
    DS::IndexBind fresh = last;
    fresh.known = false;
    CHECK_FALSE(DS::MaySkipIndexBind(true, fresh, last));
    CHECK_FALSE(DS::MaySkipIndexBind(true, DS::IndexBind{}, DS::IndexBind{}));
}

TEST_CASE("draw shortcuts: the rescaling push is skipped only when layout and all six words repeat", "[draw-shortcuts]") {
    DS::RescalePush last{.layout = 7, .words = {1, 2, 3, 4, 5, 6}, .known = true};
    CHECK(DS::MaySkipRescalePush(true, last, last));
    CHECK_FALSE(DS::MaySkipRescalePush(false, last, last));
    DS::RescalePush other = last;
    other.layout = 8;
    CHECK_FALSE(DS::MaySkipRescalePush(true, last, other));
    for (std::size_t word = 0; word < DS::RescaleWords; ++word) {
        other = last;
        other.words[word] += 1;
        INFO(word);
        CHECK_FALSE(DS::MaySkipRescalePush(true, last, other));
    }
    DS::RescalePush fresh = last;
    fresh.known = false;
    CHECK_FALSE(DS::MaySkipRescalePush(true, fresh, last));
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

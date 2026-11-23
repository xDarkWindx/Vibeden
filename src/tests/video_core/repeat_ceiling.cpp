// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// XP-4 (docs/draw-path-plan.md 32.145): the two ceilings against the real video_core/repeat_ceiling.h. The signatures'
// inputs (vk_rasterizer.cpp NoteRepeatDraw, dma_pusher.cpp ProcessCommands) are read in the review.

#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/repeat_ceiling.h"

namespace {
using namespace VideoCommon::RepeatCeiling;
constexpr std::uint32_t Header(std::uint32_t mode, std::uint32_t method, std::uint32_t count) {
    return (mode << 29) | (count << 16) | method;
}
} // namespace

TEST_CASE("repeat ceiling: a list's words, hash and macro call words", "[repeat-ceiling]") {
    // increasing to 0xDFF and 0xE00 (one below, one macro), non-increasing on 0xE10 (2 macro), inline 0xE20 (1 macro),
    // increase once from 0xDFF (first below, the rest on 0xE00).
    const std::vector<std::uint32_t> words{Header(1, 0xDFF, 2), 7, 8,       Header(3, 0xE10, 2), 1, 2,
                                           Header(4, 0xE20, 5), Header(5, 0xDFF, 3), 4, 5, 6};
    const ListScan scan = ScanList(words);
    REQUIRE(scan.words == words.size());
    REQUIRE(scan.macro_words == 1 + 2 + 1 + 2);
    // A count past the end stops at the end.
    const std::vector<std::uint32_t> short_list{Header(3, 0xE00, 9), 1};
    REQUIRE(ScanList(short_list).macro_words == 1);
    // The hash is the words', in order.
    std::vector<std::uint32_t> swapped = words;
    std::swap(swapped[1], swapped[2]);
    REQUIRE(ScanList(swapped).hash != scan.hash);
    REQUIRE(ScanList(words).hash == scan.hash);
}

TEST_CASE("repeat ceiling: a list repeats when its hash was in the previous frame", "[repeat-ceiling]") {
    ListTotals totals;
    ListRepeat tracker;
    const ListScan a{.hash = 1, .words = 10, .macro_words = 3};
    const ListScan b{.hash = 2, .words = 5, .macro_words = 0};
    tracker.Note(1, a, totals); // frame 1: nothing before
    tracker.Note(2, a, totals); // frame 2: a was in frame 1
    tracker.Note(2, b, totals);
    tracker.Note(3, b, totals); // frame 3: b was in frame 2
    tracker.Note(4, a, totals); // frame 4: a was not in frame 3
    REQUIRE(totals.lists == 5);
    REQUIRE(totals.frames == 4);
    REQUIRE(totals.words == 40);
    REQUIRE(totals.repeated_words == 10 + 5);
    REQUIRE(totals.macro_words == 9);
}

TEST_CASE("repeat ceiling: a draw repeats in total and by part", "[repeat-ceiling]") {
    DrawTotals totals;
    DrawRepeat tracker;
    const DrawSignature first{.pipeline = 1, .textures = 2, .buffers = 3};
    const DrawSignature new_buffers{.pipeline = 1, .textures = 2, .buffers = 4};
    tracker.Note(1, first, totals);
    tracker.Note(2, first, totals);       // repeated whole
    tracker.Note(2, new_buffers, totals); // pipeline and textures repeat, buffers do not
    REQUIRE(totals.draws == 3);
    REQUIRE(totals.frames == 2);
    REQUIRE(totals.repeated == 1);
    REQUIRE(totals.repeated_pipeline == 2);
    REQUIRE(totals.repeated_textures == 2);
    REQUIRE(totals.repeated_buffers == 1);
    // Frame 3 compares with frame 2 only.
    tracker.Note(3, new_buffers, totals);
    REQUIRE(totals.repeated == 2);
}

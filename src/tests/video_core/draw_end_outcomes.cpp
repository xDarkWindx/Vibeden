// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// D4 (docs/ocarina-walk-design.md 30 and 31) against the real video_core/draw_end_outcomes.h.
#include <cstdint>
#include <catch2/catch_test_macros.hpp>
#include "video_core/draw_end_outcomes.h"
using namespace VideoCommon::DrawEndOutcomes;

TEST_CASE("Draw end native checks keep the order of ProcessDraw", "[draw-end-outcomes]") {
    int backend_reads = 0;
    const auto vulkan = [&backend_reads] { ++backend_reads; return true; };
    const auto other = [&backend_reads] { ++backend_reads; return false; };
    CHECK(ClassifyNative(3, 1, false, vulkan) == Outcome::Drawn);
    CHECK(ClassifyNative(3, 1, false, other) == Outcome::Other);
    CHECK(backend_reads == 2);
    // Each earlier check wins over every later one, and none of them reads the backend setting.
    CHECK(ClassifyNative(0, 0, true, other) == Outcome::ZeroCount);
    CHECK(ClassifyNative(0, 1, false, vulkan) == Outcome::ZeroCount);
    CHECK(ClassifyNative(3, 0, true, other) == Outcome::ZeroInstances);
    CHECK(ClassifyNative(3, 1, true, other) == Outcome::ExecutionFailed);
    CHECK(backend_reads == 2);
}

TEST_CASE("Draw end counters keep every outcome, inline index, accumulation and deferred instances apart",
          "[draw-end-outcomes]") {
    Counters counts{};
    NoteEnd(counts, Outcome::Drawn, false);
    NoteEnd(counts, Outcome::Drawn, true);
    NoteEnd(counts, Outcome::ConditionFalse, false);
    NoteEnd(counts, Outcome::ZeroCount, false);
    NoteEnd(counts, Outcome::ZeroInstances, false);
    NoteEnd(counts, Outcome::ExecutionFailed, true);
    NoteEnd(counts, Outcome::Other, false);
    NoteEnd(counts, static_cast<Outcome>(200), false); // out of range: counted as other, not dropped
    NoteAccumulated(counts);
    NoteAccumulated(counts);
    NoteDeferred(counts, 3);
    NoteDeferred(counts, 5);
    CHECK(counts.ends[static_cast<std::size_t>(Outcome::Drawn)] == 2);
    CHECK(counts.ends[static_cast<std::size_t>(Outcome::ConditionFalse)] == 1);
    CHECK(counts.ends[static_cast<std::size_t>(Outcome::ZeroCount)] == 1);
    CHECK(counts.ends[static_cast<std::size_t>(Outcome::ZeroInstances)] == 1);
    CHECK(counts.ends[static_cast<std::size_t>(Outcome::ExecutionFailed)] == 1);
    CHECK(counts.ends[static_cast<std::size_t>(Outcome::Other)] == 2);
    CHECK(counts.inline_index == 2);
    CHECK(counts.accumulated == 2);
    CHECK(counts.deferred == 2);
    CHECK(counts.deferred_instances == 8);
}

TEST_CASE("Draw end report gives rates, the draw.end the front did not send and instances per deferred draw",
          "[draw-end-outcomes]") {
    Counters counts{};
    for (std::size_t i = 0; i < counts.ends.size(); ++i) counts.ends[i] = (i + 1) * 4;
    counts.inline_index = 28;
    counts.accumulated = 32;
    counts.deferred = 8;
    counts.deferred_instances = 20;
    counts.occl_lean_candidates = 40;
    CHECK(Report(counts, 12, 4.0) ==
          "Draw ends (D4): drew 1/s, returned early (condition false 2/s, count zero 3/s, instance count zero 4/s, "
          "execution failed 5/s, other 6/s), inline index among them 7/s; instances accumulated 8/s on the back, not "
          "sent by the front 3/s; deferred draws 2/s with 5 instances/s (2.50 per draw); occl-lean candidates 10/s");
    CHECK(Report(Counters{}, 0, 4.0) ==
          "Draw ends (D4): drew 0/s, returned early (condition false 0/s, count zero 0/s, instance count zero 0/s, "
          "execution failed 0/s, other 0/s), inline index among them 0/s; instances accumulated 0/s on the back, not "
          "sent by the front 0/s; deferred draws 0/s with 0 instances/s (0.00 per draw); occl-lean candidates 0/s");
}

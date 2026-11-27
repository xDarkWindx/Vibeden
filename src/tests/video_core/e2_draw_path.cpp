// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.31 (E2-1): the pure parts of video_core/e2_draw_path.h, the real header. The engine, the
// draw state and the GPU memory are models here (Maxwell3D and the memory manager do not build in tools/frame-stats-harness);
// the rasterizer instantiates the same templates with the real types.

#include <string>

#include <catch2/catch_test_macros.hpp>

#include "video_core/e2_draw_path.h"

namespace E2 = VideoCommon::E2DrawPath;

TEST_CASE("e2_draw_path: the modes, what each turns on and their names", "[e2-draw-path]") {
    CHECK_FALSE(E2::CompactState(E2::Mode::Off));
    CHECK(E2::CompactState(E2::Mode::State));
    CHECK(E2::CompactState(E2::Mode::SingleLock));
    CHECK_FALSE(E2::SingleBufferLock(E2::Mode::Off));
    CHECK_FALSE(E2::SingleBufferLock(E2::Mode::State));
    CHECK(E2::SingleBufferLock(E2::Mode::SingleLock));
    CHECK(std::string{E2::Name(E2::Mode::Off)} == "off");
    CHECK(std::string{E2::Name(E2::Mode::State)} == "e2-1-state");
    CHECK(std::string{E2::Name(E2::Mode::SingleLock)} == "e2-1");
    // The values of the policy's mode indices (core/policy_registry.h E2DrawPath).
    CHECK(static_cast<int>(E2::Mode::Off) == 0);
    CHECK(static_cast<int>(E2::Mode::State) == 1);
    CHECK(static_cast<int>(E2::Mode::SingleLock) == 2);
}

TEST_CASE("e2_draw_path: the Render thread line part, empty with off, inactive without the render thread",
          "[e2-draw-path]") {
    E2::Counters counters;
    E2::Counters::Add(counters.compact_packets, 20);
    E2::Counters::Add(counters.mask_fills, 10);
    E2::Counters::Add(counters.mask_visits, 6);
    E2::Counters::Add(counters.mask_full, 2);
    E2::Counters::Add(counters.pointer_reads, 40);
    E2::Counters::Add(counters.word_reads, 4);
    E2::Counters::Add(counters.single_locks, 8);
    E2::Counters::Add(counters.relocks, 2);
    const E2::Snapshot window = counters.Take();
    CHECK(E2::FormatLine(window, 2.0, E2::Mode::Off, true).empty());
    CHECK(E2::FormatLine(window, 2.0, E2::Mode::State, false) ==
          "; e2_draw_path=e2-1-state: inactive (render_thread is not on)");
    CHECK(E2::FormatLine(window, 2.0, E2::Mode::State, true) ==
          "; e2_draw_path=e2-1-state: topology-only packets 10/s, cbuf mask fills 5/s (bindings visited 3/s, full "
          "compares for a bind outside the mask 1/s), handle words by page pointer 20/s, by word 2/s");
    CHECK(E2::FormatLine(window, 2.0, E2::Mode::SingleLock, true) ==
          "; e2_draw_path=e2-1: topology-only packets 10/s, cbuf mask fills 5/s (bindings visited 3/s, full "
          "compares for a bind outside the mask 1/s), handle words by page pointer 20/s, by word 2/s, draws under one "
          "buffer lock 4/s (relocked 1/s)");
    // Taken: the next window starts at zero and still says its zeros.
    const E2::Snapshot next = counters.Take();
    CHECK(next.compact_packets == 0);
    CHECK(next.relocks == 0);
    CHECK(E2::FormatLine(next, 1.0, E2::Mode::State, true).find("topology-only packets 0/s") != std::string::npos);
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.37.2 and 10.40 (E2-2): the pure parts of video_core/e2_samples_budget.h, the real header.

#include <string>

#include <catch2/catch_test_macros.hpp>

#include "video_core/e2_samples_budget.h"

namespace E2SB = VideoCommon::E2SamplesBudget;

TEST_CASE("e2_samples_budget: the modes, what each turns on and their names", "[e2-samples-budget]") {
    CHECK_FALSE(E2SB::SkipsZpassOff(E2SB::Mode::Off));
    CHECK(E2SB::SkipsZpassOff(E2SB::Mode::Zpass));
    CHECK(E2SB::SkipsZpassOff(E2SB::Mode::Full));
    // E2-2b only with e2-2, and never with EDEN_QUERY_SEGMENT_VALUES=1.
    CHECK_FALSE(E2SB::Recharges(E2SB::Mode::Off, false));
    CHECK_FALSE(E2SB::Recharges(E2SB::Mode::Zpass, false));
    CHECK(E2SB::Recharges(E2SB::Mode::Full, false));
    CHECK_FALSE(E2SB::Recharges(E2SB::Mode::Full, true));
    CHECK(std::string{E2SB::Name(E2SB::Mode::Off)} == "off");
    CHECK(std::string{E2SB::Name(E2SB::Mode::Zpass)} == "e2-2a");
    CHECK(std::string{E2SB::Name(E2SB::Mode::Full)} == "e2-2");
    // The values of the policy's mode indices (core/policy_registry.h E2SamplesBudget).
    CHECK(static_cast<int>(E2SB::Mode::Off) == 0);
    CHECK(static_cast<int>(E2SB::Mode::Zpass) == 1);
    CHECK(static_cast<int>(E2SB::Mode::Full) == 2);
}

TEST_CASE("e2_samples_budget: the Render thread line part, empty with off, inactive without the render thread",
          "[e2-samples-budget]") {
    E2SB::Counters counters;
    E2SB::Counters::Add(counters.uncharged_draws, 40);
    E2SB::Counters::Add(counters.uncharged_clears, 4);
    E2SB::Counters::Add(counters.divergences, 1);
    E2SB::Counters::Add(counters.recharged_slices, 6);
    E2SB::Counters::Add(counters.recharged_reports, 2);
    const E2SB::Snapshot window = counters.Take();
    CHECK(E2SB::FormatLine(window, 2.0, E2SB::Mode::Off, true, true).empty());
    CHECK(E2SB::FormatLine(window, 2.0, E2SB::Mode::Zpass, false, false) ==
          "; e2_samples_budget=e2-2a: inactive (render_thread is not on)");
    CHECK(E2SB::FormatLine(window, 2.0, E2SB::Mode::Zpass, true, false) ==
          "; e2_samples_budget=e2-2a: uncharged draws 20/s, clears 2/s; zpass bit against R's register (must be 0) 1");
    CHECK(E2SB::FormatLine(window, 2.0, E2SB::Mode::Full, true, true) ==
          "; e2_samples_budget=e2-2: uncharged draws 20/s, clears 2/s; zpass bit against R's register (must be 0) 1; "
          "packets paid for a tail of steps 3/s, of reports 1/s");
    CHECK(E2SB::FormatLine(window, 2.0, E2SB::Mode::Full, true, false) ==
          "; e2_samples_budget=e2-2: uncharged draws 20/s, clears 2/s; zpass bit against R's register (must be 0) 1; "
          "recharge off (EDEN_QUERY_SEGMENT_VALUES=1)");
    // Taken: the next window starts at zero and still says its zeros.
    const E2SB::Snapshot next = counters.Take();
    CHECK(next.uncharged_draws == 0);
    CHECK(next.divergences == 0);
    CHECK(next.recharged_reports == 0);
    CHECK(E2SB::FormatLine(next, 1.0, E2SB::Mode::Zpass, true, false).find("uncharged draws 0/s") != std::string::npos);
}

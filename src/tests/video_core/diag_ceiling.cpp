// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.3: the pure decisions of video_core/diag_ceiling.h. Run by tools/policy-harness (the
// [policy-pure] cases) and by the emulator's test target.

#include <cstring>
#include <catch2/catch_test_macros.hpp>
#include "core/policy_registry.h"
#include "video_core/diag_ceiling.h"

namespace DC = VideoCommon::DiagCeiling;

TEST_CASE("policy diag_ceiling: only early-no-flush leaves out the flush the early copies ask for", "[policy-pure]") {
    CHECK_FALSE(DC::SkipsEarlyCopyFlush(DC::Mode::Off));
    CHECK(DC::SkipsEarlyCopyFlush(DC::Mode::EarlyNoFlush));
    // Off: the flush is made when either side wants it (the code before the policy).
    CHECK_FALSE(DC::Flushes(DC::Mode::Off, false, false));
    CHECK(DC::Flushes(DC::Mode::Off, true, false));
    CHECK(DC::Flushes(DC::Mode::Off, false, true));
    CHECK(DC::Flushes(DC::Mode::Off, true, true));
    // early-no-flush: what the early copies add is left out, the listed page copies' flush never is.
    CHECK_FALSE(DC::Flushes(DC::Mode::EarlyNoFlush, false, false));
    CHECK_FALSE(DC::Flushes(DC::Mode::EarlyNoFlush, true, false));
    CHECK(DC::Flushes(DC::Mode::EarlyNoFlush, false, true));
    CHECK(DC::Flushes(DC::Mode::EarlyNoFlush, true, true));
}

TEST_CASE("policy diag_ceiling: a flush counts as skipped only when it was asked for and nobody else needed the submit",
          "[policy-pure]") {
    CHECK(DC::CountsSkippedFlush(DC::Mode::EarlyNoFlush, true, false));
    CHECK_FALSE(DC::CountsSkippedFlush(DC::Mode::EarlyNoFlush, true, true)); // the list copies submit anyway
    CHECK_FALSE(DC::CountsSkippedFlush(DC::Mode::EarlyNoFlush, false, false));
    CHECK_FALSE(DC::CountsSkippedFlush(DC::Mode::EarlyNoFlush, false, true));
    for (const bool early : {false, true}) {
        for (const bool other : {false, true}) {
            CHECK_FALSE(DC::CountsSkippedFlush(DC::Mode::Off, early, other)); // off counts nothing
        }
    }
}

TEST_CASE("policy diag_ceiling: the mode order and the names follow the registry", "[policy-pure]") {
    namespace P = Core::Policy;
    CHECK(static_cast<unsigned>(P::DiagCeiling::Off) == static_cast<unsigned>(DC::Mode::Off));
    CHECK(static_cast<unsigned>(P::DiagCeiling::EarlyNoFlush) == static_cast<unsigned>(DC::Mode::EarlyNoFlush));
    const auto& entry = P::kEntries[P::IndexOf("diag_ceiling")];
    REQUIRE(entry.modes.size() == 2);
    for (unsigned mode = 0; mode < 2; ++mode) {
        INFO(mode);
        CHECK(entry.modes[mode].name == DC::Name(static_cast<DC::Mode>(mode)));
    }
    CHECK(std::strcmp(DC::Name(DC::Mode::EarlyNoFlush), "early-no-flush") == 0);
}

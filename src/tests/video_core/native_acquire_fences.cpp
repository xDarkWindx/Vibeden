// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/speed-round.md V1.2: the decision of video_core/engines/native_acquire_fences.h (policy native_acquire_fences).
// Run by tools/policy-harness (the [policy-pure] cases) and by the emulator's test target.

#include <catch2/catch_test_macros.hpp>
#include "video_core/engines/native_acquire_fences.h"

namespace NAF = Tegra::Engines::NativeAcquireFences;

TEST_CASE("policy native_acquire_fences: the acquire releases without forcing in idle, forces in force",
          "[policy-pure]") {
    CHECK(NAF::AtAcquire(NAF::Mode::Idle) == NAF::Action::Release);
    CHECK(NAF::AtAcquire(NAF::Mode::Force) == NAF::Action::Force);
}

TEST_CASE("policy native_acquire_fences: idle forces once per suspension, and only on an idle turn", "[policy-pure]") {
    NAF::Suspension suspension;
    suspension.Begin();
    CHECK_FALSE(suspension.Forced());
    // Busy turns (the guest queue had a command): nothing, and they do not use up the forced wait.
    CHECK(suspension.OnCheck(NAF::Mode::Idle, false) == NAF::Action::None);
    CHECK(suspension.OnCheck(NAF::Mode::Idle, false) == NAF::Action::None);
    CHECK_FALSE(suspension.Forced());
    // The first idle turn forces; the later ones only release, busy turns in between change nothing.
    CHECK(suspension.OnCheck(NAF::Mode::Idle, true) == NAF::Action::Force);
    CHECK(suspension.Forced());
    CHECK(suspension.OnCheck(NAF::Mode::Idle, true) == NAF::Action::Release);
    CHECK(suspension.OnCheck(NAF::Mode::Idle, false) == NAF::Action::None);
    CHECK(suspension.OnCheck(NAF::Mode::Idle, true) == NAF::Action::Release);
    // A new suspension owes its forced wait again.
    suspension.Begin();
    CHECK_FALSE(suspension.Forced());
    CHECK(suspension.OnCheck(NAF::Mode::Idle, true) == NAF::Action::Force);
    CHECK(suspension.OnCheck(NAF::Mode::Idle, true) == NAF::Action::Release);
}

TEST_CASE("policy native_acquire_fences: force neither waits nor releases while suspended, as before V1",
          "[policy-pure]") {
    NAF::Suspension suspension;
    suspension.Begin();
    for (int turn = 0; turn < 3; ++turn) {
        CHECK(suspension.OnCheck(NAF::Mode::Force, true) == NAF::Action::None);
        CHECK(suspension.OnCheck(NAF::Mode::Force, false) == NAF::Action::None);
    }
    CHECK_FALSE(suspension.Forced());
}

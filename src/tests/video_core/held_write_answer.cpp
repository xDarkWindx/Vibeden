// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 11 items 3 and 5 against the real video_core/held_write_answer.h: what the guest thread asks
// and remembers, with the policy at lock and at mirror.

#include <catch2/catch_test_macros.hpp>

#include "video_core/held_write_answer.h"

using VideoCommon::HeldMirrorAnswer;
using VideoCommon::HeldWritePlan;
using VideoCommon::PlanHeldWrite;

TEST_CASE("policy held write answer: with the policy at lock the mirror is never read and the plan is the one of before",
          "[policy-pure][held-write-answer]") {
    for (const HeldMirrorAnswer answer :
         {HeldMirrorAnswer::NoMirror, HeldMirrorAnswer::NotCovered, HeldMirrorAnswer::Covered}) {
        int queries = 0;
        const auto query = [&] {
            ++queries;
            return answer;
        };
        // Another page than the last held one: ask the lock, and remember the page if it holds.
        CHECK(PlanHeldWrite(false, false, query) == HeldWritePlan{.ask_locked = true, .remember_page = true});
        // The page this core last had held: no question at all.
        CHECK(PlanHeldWrite(false, true, query) == HeldWritePlan{.ask_locked = false, .remember_page = true});
        CHECK(queries == 0);
    }
}

TEST_CASE("policy held write answer: with the policy at mirror the mirror decides and last_address is not used",
          "[policy-pure][held-write-answer]") {
    for (const bool same_page : {false, true}) {
        INFO("same page as the last held one: " << same_page);
        int queries = 0;
        const auto ask = [&](HeldMirrorAnswer answer) {
            return PlanHeldWrite(true, same_page, [&] {
                ++queries;
                return answer;
            });
        };
        // Covered: held with no lock, and nothing is remembered.
        CHECK(ask(HeldMirrorAnswer::Covered) == HeldWritePlan{.ask_locked = false, .remember_page = false});
        // Not covered: the lock is asked even on the page the core last had held (the mirror is the answer, item 5), and
        // the page is not remembered.
        CHECK(ask(HeldMirrorAnswer::NotCovered) == HeldWritePlan{.ask_locked = true, .remember_page = false});
        CHECK(queries == 2);
        // A renderer with no mirror: planned as with lock.
        CHECK(ask(HeldMirrorAnswer::NoMirror) ==
              HeldWritePlan{.ask_locked = !same_page, .remember_page = true});
        CHECK(queries == 3);
    }
}

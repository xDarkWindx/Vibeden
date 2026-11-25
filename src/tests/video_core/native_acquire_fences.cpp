// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/speed-round.md V1.2 and V9.1: the decision of video_core/engines/native_acquire_fences.h (policy native_acquire_fences).
// Run by tools/policy-harness (the [policy-pure] cases) and by the emulator's test target.

#include <optional>
#include <catch2/catch_test_macros.hpp>
#include "video_core/engines/native_acquire_fences.h"

namespace NAF = Tegra::Engines::NativeAcquireFences;
using VideoCommon::FenceWaitStats::FenceWork;

namespace {
// Each field that makes a wait pending (FenceWaitStats::IsQuiet), one at a time.
constexpr FenceWork kPendingStates[] = {
    {.fences_in_flight = true},
    {.uncommitted_operations = true},
    {.committed_flushes = true},
    {.uncommitted_flushes = true},
    {.fences_in_flight = true, .coalesced_pending = true},
};
} // namespace

TEST_CASE("policy native_acquire_fences: the acquire releases without forcing in idle, forces in force",
          "[policy-pure]") {
    // Idle and force do not look at the fence state: the same action whatever it is, and they do not ask for it.
    using State = std::optional<FenceWork>;
    for (const State& work : {State{}, State{FenceWork{}}, State{kPendingStates[0]}}) {
        CHECK(NAF::AtAcquire(NAF::Mode::Idle, work) == NAF::Action::Release);
        CHECK(NAF::AtAcquire(NAF::Mode::Force, work) == NAF::Action::Force);
    }
    CHECK_FALSE(NAF::ReadsFenceWork(NAF::Mode::Idle));
    CHECK_FALSE(NAF::ReadsFenceWork(NAF::Mode::Force));
}

TEST_CASE("policy native_acquire_fences: quiet skips the forced wait only when no fence work is pending",
          "[policy-pure]") {
    // V9.1: the quiet mode reads the fence manager's state after the drain.
    CHECK(NAF::ReadsFenceWork(NAF::Mode::Quiet));
    // Nothing to deliver: no forced wait, only the release the coalescing rule may still do.
    CHECK(NAF::AtAcquire(NAF::Mode::Quiet, FenceWork{}) == NAF::Action::Release);
    // A coalesced mark alone has no operation left (FenceWaitStats::IsQuiet): still quiet.
    CHECK(NAF::AtAcquire(NAF::Mode::Quiet, FenceWork{.coalesced_pending = true}) == NAF::Action::Release);
    // Anything pending: the forced wait, as force (it delivers downloads the guest reads, V1.5).
    for (const FenceWork& work : kPendingStates) {
        CHECK(NAF::AtAcquire(NAF::Mode::Quiet, work) == NAF::Action::Force);
    }
    // A backend that does not give the state is treated as pending.
    CHECK(NAF::AtAcquire(NAF::Mode::Quiet, std::nullopt) == NAF::Action::Force);
}

TEST_CASE("policy native_acquire_fences: quiet neither waits nor releases while suspended, as force",
          "[policy-pure]") {
    NAF::Suspension suspension;
    suspension.Begin();
    for (int turn = 0; turn < 3; ++turn) {
        CHECK(suspension.OnCheck(NAF::Mode::Quiet, true) == NAF::Action::None);
        CHECK(suspension.OnCheck(NAF::Mode::Quiet, false) == NAF::Action::None);
    }
    CHECK_FALSE(suspension.Forced());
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

// 32.177 of docs/draw-path-plan.md: deliver forces only for a pending buffer or image download; deliver-queries for a
// query flush too. Everything else pending (fences in flight, operations, the old flush fields) does not force.
TEST_CASE("policy native_acquire_fences: deliver forces only for a pending download, deliver-queries for a query too",
          "[policy-pure]") {
    CHECK(NAF::ReadsFenceWork(NAF::Mode::Deliver));
    CHECK(NAF::ReadsFenceWork(NAF::Mode::DeliverQueries));
    CHECK(NAF::Delivers(NAF::Mode::Deliver));
    CHECK(NAF::Delivers(NAF::Mode::DeliverQueries));
    for (const NAF::Mode mode : {NAF::Mode::Idle, NAF::Mode::Force, NAF::Mode::Quiet}) {
        CHECK_FALSE(NAF::Delivers(mode));
    }
    // Nothing pending, or a coalesced mark: no forced wait, in both.
    for (const NAF::Mode mode : {NAF::Mode::Deliver, NAF::Mode::DeliverQueries}) {
        CHECK(NAF::AtAcquire(mode, FenceWork{}) == NAF::Action::Release);
        CHECK(NAF::AtAcquire(mode, FenceWork{.coalesced_pending = true}) == NAF::Action::Release);
        // What quiet forces for, with no download or query behind it: fences in flight, operations, and the old
        // flush fields (they do not say which cache; the split fields do).
        for (const FenceWork& work : kPendingStates) {
            CHECK(NAF::AtAcquire(mode, work) == NAF::Action::Release);
        }
        CHECK(NAF::AtAcquire(mode, FenceWork{.fences_in_flight = true,
                                             .uncommitted_operations = true,
                                             .committed_flushes = true,
                                             .uncommitted_flushes = true}) == NAF::Action::Release);
        // A pending download, committed to any queued fence or not: the forced wait, alone or with anything else.
        CHECK(NAF::AtAcquire(mode, FenceWork{.committed_downloads = true}) == NAF::Action::Force);
        CHECK(NAF::AtAcquire(mode, FenceWork{.uncommitted_downloads = true}) == NAF::Action::Force);
        CHECK(NAF::AtAcquire(mode, FenceWork{.fences_in_flight = true, .committed_flushes = true,
                                             .committed_downloads = true, .committed_queries = true}) ==
              NAF::Action::Force);
        // A backend that does not give the state is treated as pending.
        CHECK(NAF::AtAcquire(mode, std::nullopt) == NAF::Action::Force);
    }
    // Query flushes alone: deliver does not force, deliver-queries does.
    for (const FenceWork& work : {FenceWork{.committed_queries = true}, FenceWork{.uncommitted_queries = true},
                                  FenceWork{.fences_in_flight = true, .uncommitted_flushes = true,
                                            .uncommitted_queries = true}}) {
        CHECK(NAF::AtAcquire(NAF::Mode::Deliver, work) == NAF::Action::Release);
        CHECK(NAF::AtAcquire(NAF::Mode::DeliverQueries, work) == NAF::Action::Force);
    }
    // The modes before 32.177 do not look at the split fields: quiet forces for them as for any pending work, and a
    // state with only the split fields set (impossible from the fence manager) is quiet for it.
    CHECK(NAF::AtAcquire(NAF::Mode::Quiet, FenceWork{.uncommitted_flushes = true, .uncommitted_queries = true}) ==
          NAF::Action::Force);
    CHECK(NAF::AtAcquire(NAF::Mode::Quiet, FenceWork{.committed_downloads = true}) == NAF::Action::Release);
    CHECK(NAF::AtAcquire(NAF::Mode::Idle, FenceWork{.committed_downloads = true}) == NAF::Action::Release);
    CHECK(NAF::AtAcquire(NAF::Mode::Force, FenceWork{}) == NAF::Action::Force);
}

TEST_CASE("policy native_acquire_fences: the deliver modes force once per suspension on an idle turn, as idle",
          "[policy-pure]") {
    for (const NAF::Mode mode : {NAF::Mode::Deliver, NAF::Mode::DeliverQueries}) {
        NAF::Suspension suspension;
        suspension.Begin();
        CHECK(suspension.OnCheck(mode, false) == NAF::Action::None);
        CHECK_FALSE(suspension.Forced());
        CHECK(suspension.OnCheck(mode, true) == NAF::Action::Force);
        CHECK(suspension.Forced());
        CHECK(suspension.OnCheck(mode, true) == NAF::Action::Release);
        CHECK(suspension.OnCheck(mode, false) == NAF::Action::None);
        suspension.Begin();
        CHECK(suspension.OnCheck(mode, true) == NAF::Action::Force);
    }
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

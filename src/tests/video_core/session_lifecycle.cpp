// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.7.4 (E1 part A): video_core/session_lifecycle.h (the four shutdown phases, the hooks'
// registry and its violations) and the SyncpointManager steps of the shutdown (CancelWaits, ClearPendingActions,
// FlushHostActions), with the real manager (video_core/host1x/syncpoint_manager.cpp), and the unmaps held from phase 1
// to the drain after phase 4 (10.19 and 10.23, core/deferred_unmaps.h, over models of the SMMU, a GPU address space, its VA
// allocator and the heap mapper), with the maps refused in the window (10.32) and the batches refused whole (10.35). Run by
// tools/frame-stats-harness (-O2, TSan, ASan+UBSan) and its session-lifecycle-mutants.py. A wait that does not end fails
// by assertion after a bound; its thread is detached with its state on the heap, never destroyed under it.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "common/bounded_threadsafe_queue.h"
#include "core/deferred_unmaps.h"
#include "video_core/host1x/syncpoint_manager.h"
#include "video_core/render_pages.h"
#include "video_core/render_thread.h"
#include "video_core/session_lifecycle.h"

namespace {
using VideoCommon::SessionDiscard;
using VideoCommon::SessionLifecycle;
using VideoCommon::SessionState;
using namespace std::chrono_literals;

constexpr auto kBound = 5s;

/// A clock that moves only when told: phase times are exact.
std::atomic<std::uint64_t> fake_now{0};
std::uint64_t FakeClock() {
    return fake_now.load(std::memory_order_relaxed);
}

/// What the sink received (the emulator's log).
struct SinkLog {
    std::vector<std::pair<SessionLifecycle::Level, std::string>> lines;
};
SinkLog* sink_log = nullptr;
void CaptureSink(SessionLifecycle::Level level, const char* text) {
    if (sink_log != nullptr) {
        sink_log->lines.emplace_back(level, text);
    }
}
struct ScopedSink {
    SinkLog log;
    explicit ScopedSink(SessionLifecycle& lifecycle) {
        sink_log = &log;
        lifecycle.SetSink(&CaptureSink);
    }
    ~ScopedSink() {
        sink_log = nullptr;
    }
    [[nodiscard]] std::size_t Errors() const {
        std::size_t errors = 0;
        for (const auto& [level, text] : log.lines) {
            errors += level == SessionLifecycle::Level::Error && text.starts_with("[SessionLifecycle]") ? 1 : 0;
        }
        return errors;
    }
    [[nodiscard]] std::size_t Warnings() const {
        std::size_t warnings = 0;
        for (const auto& [level, text] : log.lines) {
            warnings += level == SessionLifecycle::Level::Warning && text.starts_with("[SessionLifecycle]") ? 1 : 0;
        }
        return warnings;
    }
};

void NoDrawThread(void*) {}
void NoStreamWrite(void*, void*, std::uint64_t, std::uint64_t) {}
bool NoFrontDrain(void*) {
    return false;
}
void NoFlushCarried(void*, VideoCommon::RenderThread::CarriedFlush) {}

void ArmAll(SessionLifecycle& lifecycle, VideoCommon::RenderPages::Marks* marks, const void* owner) {
    REQUIRE(lifecycle.ArmDrawThread(&NoDrawThread, nullptr, owner));
    REQUIRE(lifecycle.ArmStreamWrite(&NoStreamWrite, nullptr, owner));
    REQUIRE(lifecycle.ArmFrontDrain(&NoFrontDrain, nullptr, owner));
    REQUIRE(lifecycle.ArmFlushCarried(&NoFlushCarried, nullptr, owner));
    REQUIRE(lifecycle.ArmRenderPages(marks, owner));
}

[[nodiscard]] bool FrontBackArmed(const SessionLifecycle& lifecycle) {
    const auto& hooks = lifecycle.Hooks();
    return hooks.draw_thread.Armed() || hooks.stream_write.Armed() || hooks.front_drain.Armed() ||
           hooks.flush_carried.Armed();
}
[[nodiscard]] bool RenderArmed(const SessionLifecycle& lifecycle) {
    return lifecycle.Hooks().render_pages.load() != nullptr;
}

/// The hooks' functions in the concurrent case: a null context is counted (a hook armed without it), never followed.
std::atomic<std::uint64_t> null_contexts{0};
template <class T>
T* ContextOf(void* context) {
    if (context == nullptr) {
        null_contexts.fetch_add(1, std::memory_order_relaxed);
    }
    return static_cast<T*>(context);
}

/// A shutdown whose phases do what the emulator's do with the hooks, and record what they saw.
struct Recorder {
    std::vector<int> order;
    std::vector<SessionState> states;
};

} // namespace

TEST_CASE("session lifecycle: the four phases run in order, each timed, and the state ends Stopped",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    lifecycle.SetClock(&FakeClock);
    ScopedSink sink{lifecycle};
    REQUIRE(lifecycle.State() == SessionState::Idle);
    REQUIRE(lifecycle.Begin());
    REQUIRE(lifecycle.State() == SessionState::Running);
    Recorder recorder;
    const auto phase = [&](int number, std::uint64_t took) {
        return [&recorder, &lifecycle, number, took] {
            recorder.order.push_back(number);
            recorder.states.push_back(lifecycle.State());
            fake_now.fetch_add(took);
        };
    };
    REQUIRE(lifecycle.Shutdown(phase(1, 1'000'000), [&] {
        phase(2, 2'500'000)();
        lifecycle.NoteDiscards(SessionDiscard::Ring, 7);
        lifecycle.NoteDiscards(SessionDiscard::Syncpoints, 2);
        lifecycle.NoteDiscards(SessionDiscard::Syncpoints, 0); // nothing to add
    },
                               [&] {
                                   phase(3, 3'000'000)();
                                   lifecycle.NoteDiscards(SessionDiscard::Fences, 3);
                                   lifecycle.NoteDiscards(SessionDiscard::PipelineTasks, 4);
                                   lifecycle.NoteDiscards(SessionDiscard::FrontQueue, 5);
                               },
                               phase(4, 4'000'000)));
    CHECK(recorder.order == std::vector<int>{1, 2, 3, 4});
    CHECK(recorder.states == std::vector<SessionState>{SessionState::StoppingProducers, SessionState::StoppingFrontBack,
                                                       SessionState::StoppingRenderFences,
                                                       SessionState::DrainingWorker});
    CHECK(lifecycle.State() == SessionState::Stopped);
    CHECK(lifecycle.StartedFrom() == SessionState::Running);
    CHECK(lifecycle.PhaseNs(0) == 1'000'000);
    CHECK(lifecycle.PhaseNs(1) == 2'500'000);
    CHECK(lifecycle.PhaseNs(2) == 3'000'000);
    CHECK(lifecycle.PhaseNs(3) == 4'000'000);
    CHECK(lifecycle.PhaseNs(4) == 0);
    CHECK(lifecycle.Discards(SessionDiscard::Ring) == 7);
    CHECK(lifecycle.Discards(SessionDiscard::Syncpoints) == 2);
    CHECK(lifecycle.Discards(SessionDiscard::Fences) == 3);
    CHECK(lifecycle.Discards(SessionDiscard::PipelineTasks) == 4);
    CHECK(lifecycle.Discards(SessionDiscard::FrontQueue) == 5);
    CHECK(lifecycle.Violations() == 0);
    CHECK(sink.Errors() == 0);
    CHECK(lifecycle.Summary() ==
          "[SessionLifecycle] state=Stopped from=Running phase_ms=1.000/2.500/3.000/4.000 discards syncpoints=2 "
          "fences=3 ring=7 pipeline_tasks=4 front_queue=5 deferred_unmaps=0 dropped_unmaps=0 null_accesses=0 "
          "refused_remaps=0 owner_fallbacks=0 violations=0");
    // The next session starts with the counts cleared.
    REQUIRE(lifecycle.Reset());
    CHECK(lifecycle.State() == SessionState::Idle);
    CHECK(lifecycle.PhaseNs(1) == 0);
    CHECK(lifecycle.Discards(SessionDiscard::Ring) == 0);
}

TEST_CASE("session lifecycle: Shutdown is idempotent (repeated, from Idle, after a failed Load)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    int runs = 0;
    const auto count = [&runs] { ++runs; };
    SECTION("repeated after a session") {
        REQUIRE(lifecycle.Begin());
        REQUIRE(lifecycle.Shutdown(count, count, count, count));
        CHECK(runs == 4);
        CHECK_FALSE(lifecycle.Shutdown(count, count, count, count));
        CHECK_FALSE(lifecycle.Shutdown(count, count, count, count));
        CHECK(runs == 4);
        CHECK(lifecycle.RepeatedShutdowns() == 2);
        CHECK(lifecycle.State() == SessionState::Stopped);
        CHECK(lifecycle.Violations() == 0);
    }
    SECTION("from Idle: a Load that failed before Begin still runs the phases, once") {
        REQUIRE(lifecycle.Reset());
        REQUIRE(lifecycle.Shutdown(count, count, count, count));
        CHECK(runs == 4);
        CHECK(lifecycle.StartedFrom() == SessionState::Idle);
        CHECK(lifecycle.State() == SessionState::Stopped);
        // The frontend's own shutdown after the failed Load does nothing.
        CHECK_FALSE(lifecycle.Shutdown(count, count, count, count));
        CHECK(runs == 4);
        // And the next Load starts a clean session.
        REQUIRE(lifecycle.Reset());
        REQUIRE(lifecycle.Begin());
        REQUIRE(lifecycle.Shutdown(count, count, count, count));
        CHECK(runs == 8);
        CHECK(lifecycle.Violations() == 0);
    }
    SECTION("re-entered from a phase: refused and counted, the outer one goes on") {
        REQUIRE(lifecycle.Begin());
        bool inner = true;
        REQUIRE(lifecycle.Shutdown(
            [&] {
                ++runs;
                inner = lifecycle.Shutdown(count, count, count, count);
            },
            count, count, count));
        CHECK_FALSE(inner);
        CHECK(runs == 4);
        CHECK(lifecycle.Violations() == 1);
        CHECK(sink.Errors() == 1);
        CHECK(lifecycle.State() == SessionState::Stopped);
    }
}

TEST_CASE("session lifecycle: front/back hooks clear in phase 2, the render hook in phase 3", "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    VideoCommon::RenderPages::Marks marks{20};
    int owner = 0;
    ArmAll(lifecycle, &marks, &owner);
    REQUIRE(lifecycle.Begin());
    bool render_kept_in_phase_2 = false;
    bool front_back_off_in_phase_3 = false;
    REQUIRE(lifecycle.Shutdown([] {},
                               [&] {
                                   lifecycle.ClearFrontBack();
                                   CHECK_FALSE(FrontBackArmed(lifecycle));
                                   // R may still be playing a packet: its marks stay until it is joined.
                                   render_kept_in_phase_2 = RenderArmed(lifecycle);
                               },
                               [&] {
                                   front_back_off_in_phase_3 = !FrontBackArmed(lifecycle);
                                   lifecycle.ClearRender();
                                   CHECK_FALSE(RenderArmed(lifecycle));
                               },
                               [] {}));
    CHECK(render_kept_in_phase_2);
    CHECK(front_back_off_in_phase_3);
    CHECK(lifecycle.Violations() == 0);
    CHECK(sink.Errors() == 0);
    // Everything is disarmed by the phases: the owner's destructor has nothing to do and says nothing.
    CHECK_FALSE(lifecycle.ClearIfOwner(&owner));
    CHECK(lifecycle.OwnerFallbacks() == 0);
    CHECK(sink.Warnings() == 0);
}

TEST_CASE("session lifecycle: a disarm out of its phase, or one forgotten, is counted and still disarms",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    VideoCommon::RenderPages::Marks marks{20};
    int owner = 0;
    ArmAll(lifecycle, &marks, &owner);
    REQUIRE(lifecycle.Begin());
    SECTION("ClearRender in phase 2 and ClearFrontBack in phase 3") {
        REQUIRE(lifecycle.Shutdown([] {},
                                   [&] {
                                       lifecycle.ClearRender(); // too early: R may still read the marks
                                       CHECK_FALSE(RenderArmed(lifecycle));
                                   },
                                   [&] { lifecycle.ClearFrontBack(); }, [] {}));
        // ClearRender out of phase 2, front/back still armed after phase 2, ClearFrontBack out of phase 3.
        CHECK(lifecycle.Violations() == 3);
        CHECK(sink.Errors() == 3);
    }
    SECTION("forgotten: the phases' end disarms and counts") {
        bool front_back_off_in_phase_3 = false;
        bool render_off_in_phase_4 = false;
        REQUIRE(lifecycle.Shutdown([] {}, [] {}, [&] { front_back_off_in_phase_3 = !FrontBackArmed(lifecycle); },
                                   [&] { render_off_in_phase_4 = !RenderArmed(lifecycle); }));
        CHECK(front_back_off_in_phase_3);
        CHECK(render_off_in_phase_4);
        CHECK(lifecycle.Violations() == 2);
        CHECK(sink.Errors() == 2);
    }
    SECTION("one front/back hook left armed after phase 2") {
        lifecycle.ClearFrontBack(); // while Running: counted
        REQUIRE(lifecycle.ArmFrontDrain(&NoFrontDrain, nullptr, &owner));
        bool front_drain_off_in_phase_3 = false;
        REQUIRE(lifecycle.Shutdown([] {}, [] {},
                                   [&] {
                                       front_drain_off_in_phase_3 = !lifecycle.Hooks().front_drain.Armed();
                                       lifecycle.ClearRender();
                                   },
                                   [] {}));
        CHECK(front_drain_off_in_phase_3);
        CHECK(lifecycle.Violations() == 2);
    }
    SECTION("ClearFrontBack while Running") {
        lifecycle.ClearFrontBack();
        CHECK_FALSE(FrontBackArmed(lifecycle));
        CHECK(RenderArmed(lifecycle));
        CHECK(lifecycle.Violations() == 1);
    }
    CHECK(lifecycle.Summary().ends_with("violations=" + std::to_string(lifecycle.Violations())));
}

TEST_CASE("session lifecycle: ClearIfOwner is the destructor's counted fallback", "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    VideoCommon::RenderPages::Marks marks{20};
    int owner = 0;
    int stranger = 0;
    ArmAll(lifecycle, &marks, &owner);
    CHECK_FALSE(lifecycle.ClearIfOwner(&stranger));
    CHECK_FALSE(lifecycle.ClearIfOwner(nullptr));
    CHECK(FrontBackArmed(lifecycle));
    CHECK(lifecycle.ClearIfOwner(&owner));
    CHECK_FALSE(FrontBackArmed(lifecycle));
    CHECK_FALSE(RenderArmed(lifecycle));
    CHECK(lifecycle.OwnerFallbacks() == 1);
    CHECK(sink.Warnings() == 1);
    CHECK_FALSE(lifecycle.ClearIfOwner(&owner)); // idempotent
    CHECK(lifecycle.OwnerFallbacks() == 1);
    CHECK(sink.Warnings() == 1);
    CHECK(lifecycle.Violations() == 0); // a fallback is a warning, not a violation
    CHECK(lifecycle.Summary().find("owner_fallbacks=1") != std::string::npos);
    // A rasterizer with the split's hooks only (render_thread off: no marks) is an owner too.
    REQUIRE(lifecycle.ArmDrawThread(&NoDrawThread, nullptr, &owner));
    CHECK(lifecycle.ClearIfOwner(&owner));
    CHECK_FALSE(FrontBackArmed(lifecycle));
    CHECK(lifecycle.OwnerFallbacks() == 2);
}

TEST_CASE("session lifecycle: registration and Reset out of state are refused and counted", "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    VideoCommon::RenderPages::Marks marks{20};
    int owner = 0;
    SECTION("registration in Idle and Running is accepted") {
        ArmAll(lifecycle, &marks, &owner);
        REQUIRE(lifecycle.Begin());
        CHECK(lifecycle.ArmDrawThread(&NoDrawThread, nullptr, &owner));
        CHECK(lifecycle.Violations() == 0);
    }
    SECTION("registration during a phase and after Stopped is refused") {
        REQUIRE(lifecycle.Begin());
        bool armed_in_phase = true;
        REQUIRE(lifecycle.Shutdown([&] { armed_in_phase = lifecycle.ArmStreamWrite(&NoStreamWrite, nullptr, &owner); },
                                   [] {}, [] {}, [] {}));
        CHECK_FALSE(armed_in_phase);
        CHECK_FALSE(lifecycle.ArmFrontDrain(&NoFrontDrain, nullptr, &owner));
        CHECK_FALSE(lifecycle.ArmFlushCarried(&NoFlushCarried, nullptr, &owner));
        CHECK_FALSE(lifecycle.ArmDrawThread(&NoDrawThread, nullptr, &owner));
        CHECK_FALSE(lifecycle.ArmRenderPages(&marks, &owner));
        CHECK_FALSE(FrontBackArmed(lifecycle));
        CHECK_FALSE(RenderArmed(lifecycle));
        CHECK(lifecycle.Violations() == 5);
        CHECK(sink.Errors() == 5);
    }
    SECTION("Reset and Begin out of state") {
        REQUIRE(lifecycle.Begin());
        CHECK_FALSE(lifecycle.Begin());
        CHECK_FALSE(lifecycle.Reset()); // a Load over a running session
        CHECK(lifecycle.State() == SessionState::Running);
        CHECK(lifecycle.Violations() == 2);
        CHECK(sink.Errors() == 2);
        REQUIRE_FALSE(sink.log.lines.empty());
        CHECK(sink.log.lines.back().second.starts_with("[SessionLifecycle] Reset from Running"));
    }
    SECTION("Reset with a hook still armed disarms it, counted") {
        ArmAll(lifecycle, &marks, &owner);
        REQUIRE(lifecycle.Reset());
        CHECK_FALSE(FrontBackArmed(lifecycle));
        CHECK_FALSE(RenderArmed(lifecycle));
        // Reset clears the session's counts after it counted this one: the error went to the log.
        CHECK(sink.Errors() == 1);
    }
}

TEST_CASE("session lifecycle: SyncpointManager::CancelWaits wakes WaitHost and WaitGuest", "[session-lifecycle]") {
    struct State {
        Tegra::Host1x::SyncpointManager manager;
        std::promise<void> host_done;
        std::promise<void> guest_done;
    };
    auto state = std::make_shared<State>();
    auto host_done = state->host_done.get_future();
    auto guest_done = state->guest_done.get_future();
    std::thread([state] {
        state->manager.WaitHost(3, 10);
        state->host_done.set_value();
    }).detach();
    std::thread([state] {
        state->manager.WaitGuest(4, 1);
        state->guest_done.set_value();
    }).detach();
    // An increment that does not reach the value leaves both parked.
    state->manager.IncrementHost(3);
    CHECK(host_done.wait_for(50ms) == std::future_status::timeout);
    CHECK_FALSE(state->manager.WaitsCancelled());
    state->manager.CancelWaits();
    REQUIRE(host_done.wait_for(kBound) == std::future_status::ready);
    REQUIRE(guest_done.wait_for(kBound) == std::future_status::ready);
    CHECK(state->manager.WaitsCancelled());
    // The values are what they were. A wait that starts from here on returns at once: the next case, with a bound.
    CHECK(state->manager.GetHostSyncpointValue(3) == 1);
    CHECK(state->manager.GetHostSyncpointValue(5) == 0);
}

TEST_CASE("session lifecycle: SyncpointManager::FlushHostActions returns only after a running action (E1-A-B1)",
          "[session-lifecycle]") {
    // nvhost_ctrl frees its events after this barrier: an action already out of the list (Signalling) must have returned.
    struct State {
        Tegra::Host1x::SyncpointManager manager;
        std::promise<void> action_started;
        std::promise<void> release_action;
        std::shared_future<void> release{release_action.get_future().share()};
        std::atomic<bool> action_returned{false};
        std::atomic<bool> returned_before_flush{false};
        std::promise<void> flushed;
    };
    auto state = std::make_shared<State>();
    auto started = state->action_started.get_future();
    auto flushed = state->flushed.get_future();
    state->manager.RegisterHostAction(6, 1, [state] {
        state->action_started.set_value();
        (void)state->release.wait_for(kBound);
        state->action_returned.store(true, std::memory_order_release);
    });
    std::thread([state] { state->manager.IncrementHost(6); }).detach();
    REQUIRE(started.wait_for(kBound) == std::future_status::ready);
    std::thread([state] {
        state->manager.FlushHostActions();
        state->returned_before_flush.store(state->action_returned.load(std::memory_order_acquire),
                                           std::memory_order_release);
        state->flushed.set_value();
    }).detach();
    // The action is still running: the barrier waits.
    CHECK(flushed.wait_for(50ms) == std::future_status::timeout);
    state->release_action.set_value();
    REQUIRE(flushed.wait_for(kBound) == std::future_status::ready);
    CHECK(state->returned_before_flush.load(std::memory_order_acquire));
    // With no action running it returns at once.
    state->manager.FlushHostActions();
}

TEST_CASE("session lifecycle: a WaitHost or WaitGuest that starts after CancelWaits returns at once (E1-A-B3)",
          "[session-lifecycle]") {
    // The cancel is sticky: an NvHostCtrl ioctl on its way to StallApplication/WaitHost when phase 1 cancels does not
    // sleep past it.
    struct State {
        Tegra::Host1x::SyncpointManager manager;
        std::promise<void> host_done;
        std::promise<void> guest_done;
    };
    auto state = std::make_shared<State>();
    auto host_done = state->host_done.get_future();
    auto guest_done = state->guest_done.get_future();
    state->manager.CancelWaits();
    std::thread([state] {
        state->manager.WaitHost(9, 10);
        state->host_done.set_value();
    }).detach();
    std::thread([state] {
        state->manager.WaitGuest(9, 10);
        state->guest_done.set_value();
    }).detach();
    REQUIRE(host_done.wait_for(kBound) == std::future_status::ready);
    REQUIRE(guest_done.wait_for(kBound) == std::future_status::ready);
    CHECK(state->manager.GetHostSyncpointValue(9) == 0);
}

TEST_CASE("session lifecycle: the GPU thread's unrun commands are counted, the taken one included (E1-A-B4)",
          "[session-lifecycle]") {
    // The GPU thread's queue type: an empty queue and one with abandoned work must not read the same.
    Common::SPSCQueue<int, 8> queue;
    int scratch = -1;
    CHECK(VideoCommon::DropUnrunCommands(queue, scratch, false) == 0);
    // Popped and left before it ran, with nothing behind it.
    CHECK(VideoCommon::DropUnrunCommands(queue, scratch, true) == 1);
    for (int i = 1; i <= 3; ++i) {
        queue.EmplaceWait(i);
    }
    CHECK(VideoCommon::DropUnrunCommands(queue, scratch, false) == 3);
    CHECK_FALSE(queue.TryPop(scratch)); // dropped: the queue is empty
    queue.EmplaceWait(4);
    queue.EmplaceWait(5);
    CHECK(VideoCommon::DropUnrunCommands(queue, scratch, true) == 3);
    // The GPU thread learns from PopWait whether `next` was taken: a stop request ends it without a pop, even with a
    // command waiting (that one is counted from the queue, not twice).
    std::stop_source stop;
    queue.EmplaceWait(6);
    CHECK(queue.PopWait(scratch, stop.get_token()));
    CHECK(scratch == 6);
    queue.EmplaceWait(7);
    stop.request_stop();
    scratch = -1;
    CHECK_FALSE(queue.PopWait(scratch, stop.get_token()));
    CHECK(scratch == -1);
    CHECK(VideoCommon::DropUnrunCommands(queue, scratch, false) == 1);
}

TEST_CASE("session lifecycle: SyncpointManager::ClearPendingActions drops the actions without running them",
          "[session-lifecycle]") {
    Tegra::Host1x::SyncpointManager manager;
    auto captured = std::make_shared<int>(0);
    int ran = 0;
    // Reached already: runs at once and is not kept.
    manager.RegisterGuestAction(1, 0, [&ran, captured] { ++ran; });
    CHECK(ran == 1);
    for (u32 i = 0; i < 3; ++i) {
        manager.RegisterGuestAction(2 + i, 5, [&ran, captured] { ++ran; });
    }
    manager.RegisterHostAction(7, 2, [&ran, captured] { ++ran; });
    manager.RegisterHostAction(7, 3, [&ran, captured] { ++ran; });
    REQUIRE(captured.use_count() == 6);
    CHECK(manager.ClearPendingActions() == 5);
    CHECK(ran == 1);
    CHECK(captured.use_count() == 1); // the callables and what they captured are gone
    for (int i = 0; i < 5; ++i) {
        manager.IncrementGuest(2);
    }
    manager.IncrementHost(7);
    manager.IncrementHost(7);
    manager.IncrementHost(7);
    CHECK(ran == 1);
    CHECK(manager.ClearPendingActions() == 0);
}

TEST_CASE("session lifecycle: deregistering an action that already ran leaves the next one on its syncpoint (E1-A-B1)",
          "[session-lifecycle]") {
    // nvhost_ctrl's clear (or destructor) in the Waiting branch races IncrementHost: the action may have run and left
    // the list, and another wait may have registered on the same syncpoint, possibly in the same list node. Cancelling
    // the old handle must not remove the new action (the guest would wait forever for its notification).
    Tegra::Host1x::SyncpointManager manager;
    int ran_a = 0;
    int ran_b = 0;
    const auto a = manager.RegisterHostAction(4, 1, [&ran_a] { ++ran_a; });
    manager.IncrementHost(4);
    REQUIRE(ran_a == 1); // A ran and left the list
    const auto b = manager.RegisterHostAction(4, 2, [&ran_b] { ++ran_b; });
    CHECK_FALSE(manager.DeregisterHostAction(4, a)); // already gone: a no-op
    manager.IncrementHost(4);
    CHECK(ran_b == 1);
    CHECK(ran_a == 1);
    CHECK_FALSE(manager.DeregisterHostAction(4, b));

    // The same on the guest side.
    const auto ga = manager.RegisterGuestAction(4, 1, [&ran_a] { ++ran_a; });
    manager.IncrementGuest(4);
    REQUIRE(ran_a == 2);
    manager.RegisterGuestAction(4, 2, [&ran_b] { ++ran_b; });
    CHECK_FALSE(manager.DeregisterGuestAction(4, ga));
    manager.IncrementGuest(4);
    CHECK(ran_b == 2);
}

TEST_CASE("session lifecycle: deregistering a pending action removes exactly that one (E1-A-B1)", "[session-lifecycle]") {
    Tegra::Host1x::SyncpointManager manager;
    int ran_first = 0;
    int ran_second = 0;
    // Two actions pending on the same syncpoint and value: the handle names one of them, not a position.
    manager.RegisterHostAction(8, 1, [&ran_first] { ++ran_first; });
    const auto second = manager.RegisterHostAction(8, 1, [&ran_second] { ++ran_second; });
    CHECK(manager.DeregisterHostAction(8, second));
    CHECK_FALSE(manager.DeregisterHostAction(8, second)); // twice: the second call finds nothing
    // A handle that names no action (default, or one that ran at registration) is a no-op.
    CHECK_FALSE(manager.DeregisterHostAction(8, {}));
    const auto at_once = manager.RegisterHostAction(8, 0, [] {});
    CHECK_FALSE(manager.DeregisterHostAction(8, at_once));
    manager.IncrementHost(8);
    CHECK(ran_first == 1);
    CHECK(ran_second == 0);
}

TEST_CASE("session lifecycle: producers joined before ClearFrontBack and R before ClearRender (ThreadSanitizer)",
          "[session-lifecycle]") {
    namespace RT = VideoCommon::RenderThread;
    namespace RP = VideoCommon::RenderPages;
    auto& lifecycle = SessionLifecycle::Current();
    // The process's lifecycle: the hooks' readers (render_thread.h, render_pages.h) read this one.
    REQUIRE(lifecycle.Reset());
    ScopedSink sink{lifecycle};
    struct Context {
        std::atomic<std::uint64_t> draw_thread{};
        std::atomic<std::uint64_t> stream_writes{};
        std::atomic<std::uint64_t> drains{};
        std::atomic<std::uint64_t> flushes{};
    };
    auto context = std::make_unique<Context>();
    auto marks = std::make_unique<RP::Marks>(20);
    int owner = 0;
    // A call without its context is counted, not followed (the context is stored before the function).
    null_contexts.store(0);
    REQUIRE(lifecycle.ArmDrawThread(
        [](void* c) {
            if (Context* const self = ContextOf<Context>(c)) {
                self->draw_thread.fetch_add(1, std::memory_order_relaxed);
            }
        },
        context.get(), &owner));
    REQUIRE(lifecycle.ArmStreamWrite(
        [](void* c, void*, std::uint64_t, std::uint64_t) {
            if (Context* const self = ContextOf<Context>(c)) {
                self->stream_writes.fetch_add(1, std::memory_order_relaxed);
            }
        },
        context.get(), &owner));
    REQUIRE(lifecycle.ArmFrontDrain(
        [](void* c) {
            if (Context* const self = ContextOf<Context>(c)) {
                self->drains.fetch_add(1, std::memory_order_relaxed);
            }
            return true;
        },
        context.get(), &owner));
    REQUIRE(lifecycle.ArmFlushCarried(
        [](void* c, RT::CarriedFlush) {
            if (Context* const self = ContextOf<Context>(c)) {
                self->flushes.fetch_add(1, std::memory_order_relaxed);
            }
        },
        context.get(), &owner));
    REQUIRE(lifecycle.ArmRenderPages(marks.get(), &owner));
    REQUIRE(lifecycle.Begin());

    std::atomic<bool> stop_front_back{false};
    std::atomic<bool> stop_render{false};
    std::atomic<int> started{0};
    // The front and the back call the four hooks; R registers images.
    std::thread front([&] {
        started.fetch_add(1);
        while (!stop_front_back.load(std::memory_order_acquire)) {
            RT::TakeDrawThread();
            RP::NoteStreamWrite(nullptr, 0x1000, 4);
            (void)RT::WaitForRenderAtDrain();
        }
    });
    std::thread back([&] {
        started.fetch_add(1);
        while (!stop_front_back.load(std::memory_order_acquire)) {
            RT::FlushCarriedOnBack(RT::CarriedFlush::Idle);
            RT::TakeDrawThread();
        }
    });
    std::atomic<std::uint64_t> registrations{0};
    std::thread render([&] {
        started.fetch_add(1);
        while (!stop_render.load(std::memory_order_acquire)) {
            (void)RP::ImageRegistered(0x2000, 0x100);
            registrations.fetch_add(1, std::memory_order_relaxed);
        }
    });
    // Whatever a phase did, no thread outlives the case (a mutant that skips a phase fails by assertion, not by
    // std::terminate on a joinable thread).
    struct Joiner {
        std::atomic<bool>& stop_front_back;
        std::atomic<bool>& stop_render;
        std::thread& front;
        std::thread& back;
        std::thread& render;
        ~Joiner() {
            stop_front_back.store(true);
            stop_render.store(true);
            for (std::thread* thread : {&front, &back, &render}) {
                if (thread->joinable()) {
                    thread->join();
                }
            }
        }
    } joiner{stop_front_back, stop_render, front, back, render};
    // Every thread has made calls through the armed hooks before the shutdown starts.
    const auto deadline = std::chrono::steady_clock::now() + kBound;
    while ((context->flushes.load() == 0 || context->drains.load() == 0 || registrations.load() == 0) &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    REQUIRE(null_contexts.load() == 0);
    REQUIRE(context->flushes.load() != 0);
    REQUIRE(context->drains.load() != 0);
    REQUIRE(started.load() == 3);

    std::uint64_t draw_after_phase_2 = 0;
    REQUIRE(lifecycle.Shutdown([] {},
                               [&] {
                                   stop_front_back.store(true, std::memory_order_release);
                                   if (front.joinable()) {
                                       front.join();
                                   }
                                   if (back.joinable()) {
                                       back.join();
                                   }
                                   lifecycle.ClearFrontBack();
                                   // A caller after the clear reaches nothing.
                                   draw_after_phase_2 = context->draw_thread.load();
                                   RT::TakeDrawThread();
                                   RP::NoteStreamWrite(nullptr, 0, 1);
                                   CHECK_FALSE(RT::WaitForRenderAtDrain());
                                   RT::FlushCarriedOnBack(RT::CarriedFlush::Drain);
                                   CHECK(context->draw_thread.load() == draw_after_phase_2);
                                   // R still runs and still marks: its hook outlives the front's.
                                   CHECK(RenderArmed(lifecycle));
                               },
                               [&] {
                                   stop_render.store(true, std::memory_order_release);
                                   if (render.joinable()) {
                                       render.join();
                                   }
                                   lifecycle.ClearRender();
                               },
                               [] {}));
    REQUIRE_FALSE(front.joinable());
    REQUIRE_FALSE(render.joinable());
    // The hooks' targets can go now: no thread can reach them (ASan sees a late call).
    CHECK(marks->AnyImage(0x2000, 1));
    const std::uint64_t flushes = context->flushes.load();
    context.reset();
    marks.reset();
    RT::TakeDrawThread();
    RP::NoteStreamWrite(nullptr, 0, 1);
    RT::FlushCarriedOnBack(RT::CarriedFlush::Full);
    CHECK_FALSE(RP::ImageRegistered(0x2000, 0x100));
    CHECK(flushes != 0);
    CHECK(lifecycle.Violations() == 0);
    CHECK(sink.Errors() == 0);
    // The process's lifecycle is left for the next case (and the other files' direct uses of its hooks).
    lifecycle.SetSink(nullptr);
    REQUIRE(lifecycle.Reset());
}

// ---- docs/critical-path-study.md 10.19 (E1-A-B2): unmaps held from phase 1 to the drain after phase 4 ----------------
//
// The real Core::DeferredUnmapQueue and Core::DeferredUnmapOwners with the real lifecycle window, behind two models whose
// entry points are written as the real ones (Defer first, the body otherwise; the drain runs the bodies): the SMMU
// (Core::DeviceMemoryManager: Unmap, Free, UnregisterProcess) and a GPU address space (Tegra::MemoryManager::Unmap). The
// real classes need the kernel, the device memory and the rasterizer, which do not build here. The GPU reader is the
// GPU thread fetching a GPFIFO: GPU VA -> device page -> the guest backing.

namespace {

/// What the bodies ran, in order (the real ones: the rasterizer's invalidation, the page tables, the allocator).
struct Ledger {
    std::mutex mutex;
    std::vector<std::string> ran;
    void Note(const char* what, std::size_t where) {
        std::scoped_lock lock{mutex};
        ran.push_back(std::string{what} + " " + std::to_string(where));
    }
    std::vector<std::string> Ran() {
        std::scoped_lock lock{mutex};
        return ran;
    }
};

constexpr std::size_t kPageBytes = 16;

struct ModelSmmu {
    struct Request {
        enum class Kind : std::uint8_t { Unmap, Free, UnregisterProcess };
        Kind kind;
        std::size_t address;
        std::size_t size;
        std::size_t asid;
    };
    static constexpr std::size_t kPages = 64;

    ModelSmmu(SessionLifecycle& lifecycle, Ledger& ledger_) : ledger{ledger_}, deferred{lifecycle} {}

    /// First fit; page 0 is never handed out (0 means "no space", as in the real allocator).
    std::size_t Allocate(std::size_t size) {
        std::scoped_lock lock{allocator_mutex};
        for (std::size_t start = 1; start + size <= kPages; ++start) {
            bool free = true;
            for (std::size_t i = 0; i < size && free; ++i) {
                free = !allocated[start + i];
            }
            if (free) {
                for (std::size_t i = 0; i < size; ++i) {
                    allocated[start + i] = true;
                }
                return start;
            }
        }
        return 0;
    }
    [[nodiscard]] bool Allocated(std::size_t page) {
        std::scoped_lock lock{allocator_mutex};
        return allocated[page];
    }
    /// As DeviceMemoryManager::Map (10.32): refused over a held Unmap or Free in the window.
    bool Map(std::size_t address, std::size_t size, std::uint8_t* backing) {
        if (deferred.RefuseOverlap(
                [address, size](const Request& held) {
                    return held.kind != Request::Kind::UnregisterProcess &&
                           Core::RangesOverlap(held.address, held.size, address, size);
                },
                "SMMU map", address, size)) {
            return false;
        }
        map_calls.fetch_add(1, std::memory_order_relaxed);
        for (std::size_t i = 0; i < size; ++i) {
            pages[address + i].store(backing + i * kPageBytes, std::memory_order_release);
        }
        return true;
    }
    std::size_t RegisterProcess(void* memory) {
        const std::size_t asid = next_asid++;
        processes[asid].store(memory, std::memory_order_release);
        return asid;
    }
    [[nodiscard]] std::uint8_t* Translate(std::size_t address) const {
        return pages[address].load(std::memory_order_acquire);
    }
    [[nodiscard]] void* Process(std::size_t asid) const {
        return processes[asid].load(std::memory_order_acquire);
    }

    // The entry points, as in device_memory_manager.inc.
    void Unmap(std::size_t address, std::size_t size) {
        const auto body = deferred.DeferOrEnter({Request::Kind::Unmap, address, size, 0});
        if (!body) {
            return;
        }
        UnmapNow(address, size);
    }
    void Free(std::size_t address, std::size_t size) {
        const auto body = deferred.DeferOrEnter({Request::Kind::Free, address, size, 0});
        if (!body) {
            return;
        }
        FreeNow(address, size);
    }
    void UnregisterProcess(std::size_t asid) {
        const auto body = deferred.DeferOrEnter({Request::Kind::UnregisterProcess, 0, 0, asid});
        if (!body) {
            return;
        }
        UnregisterProcessNow(asid);
    }
    std::size_t DrainDeferredUnmaps() {
        return deferred.Drain([this](const Request& request) {
            switch (request.kind) {
            case Request::Kind::Unmap:
                UnmapNow(request.address, request.size);
                break;
            case Request::Kind::Free:
                FreeNow(request.address, request.size);
                break;
            case Request::Kind::UnregisterProcess:
                UnregisterProcessNow(request.asid);
                break;
            }
        });
    }

    void UnmapNow(std::size_t address, std::size_t size) {
        // 10.23 (c): where the rasterizer's invalidation would block the body (a cache lock held by a GPU thread).
        if (inside_unmap_body) {
            inside_unmap_body();
        }
        ledger.Note("unmap", address);
        for (std::size_t i = 0; i < size; ++i) {
            pages[address + i].store(nullptr, std::memory_order_release);
        }
    }
    void FreeNow(std::size_t address, std::size_t size) {
        ledger.Note("free", address);
        std::scoped_lock lock{allocator_mutex};
        for (std::size_t i = 0; i < size; ++i) {
            allocated[address + i] = false;
        }
    }
    void UnregisterProcessNow(std::size_t asid) {
        ledger.Note("unregister", asid);
        processes[asid].store(nullptr, std::memory_order_release);
    }

    Ledger& ledger;
    std::function<void()> inside_unmap_body;
    std::atomic<std::size_t> map_calls{0};
    std::array<std::atomic<std::uint8_t*>, kPages> pages{};
    std::mutex allocator_mutex;
    std::array<bool, kPages> allocated{};
    std::array<std::atomic<void*>, 4> processes{};
    std::size_t next_asid = 1;
    Core::DeferredUnmapQueue<Request> deferred;
};

struct ModelGpuVa {
    struct Request {
        enum class Kind : std::uint8_t { Unmap, MapSparse };
        Kind kind;
        std::size_t gpu_addr;
        std::size_t size;
    };
    /// A Reserved entry (MapSparse): no device page behind it, reads as unmapped.
    static constexpr std::size_t kReserved = ~std::size_t{0};
    using Owners = Core::DeferredUnmapOwners<ModelGpuVa>;
    static constexpr std::size_t kPages = 64;

    ModelGpuVa(SessionLifecycle& lifecycle, Owners& owners_, Ledger& ledger_)
        : owners{owners_}, ledger{ledger_}, deferred{lifecycle} {
        owners.Add(this);
    }
    ~ModelGpuVa() {
        owners.Remove(this);
    }
    ModelGpuVa(const ModelGpuVa&) = delete;
    ModelGpuVa& operator=(const ModelGpuVa&) = delete;

    /// As Tegra::MemoryManager::RefusesRemap and Map (10.32; `released`: 10.35).
    [[nodiscard]] bool RefusesRemap(std::size_t gpu_addr, std::size_t size,
                                    const Core::RequestReleases* released = nullptr) {
        return deferred.RefuseOverlap(
            [gpu_addr, size](const Request& held) {
                return Core::RangesOverlap(held.gpu_addr, held.size, gpu_addr, size);
            },
            released == nullptr ? "GPU VA map" : "GPU VA map batch", gpu_addr, size, released);
    }
    bool Map(std::size_t gpu_addr, std::size_t device_addr, std::size_t size) {
        if (RefusesRemap(gpu_addr, size)) {
            return false;
        }
        for (std::size_t i = 0; i < size; ++i) {
            table[gpu_addr + i].store(device_addr + i + 1, std::memory_order_release);
        }
        return true;
    }
    /// The device page, or 0 when unmapped.
    [[nodiscard]] std::size_t Translate(std::size_t gpu_addr) const {
        const std::size_t entry = table[gpu_addr].load(std::memory_order_acquire);
        return entry == 0 || entry == kReserved ? 0 : entry - 1;
    }
    [[nodiscard]] bool Mapped(std::size_t gpu_addr) const {
        const std::size_t entry = table[gpu_addr].load(std::memory_order_acquire);
        return entry != 0 && entry != kReserved;
    }
    [[nodiscard]] bool Reserved(std::size_t gpu_addr) const {
        return table[gpu_addr].load(std::memory_order_acquire) == kReserved;
    }

    // The entry points, as in memory_manager.cpp.
    void Unmap(std::size_t gpu_addr, std::size_t size) {
        if (size == 0) {
            return;
        }
        const auto body = deferred.DeferOrEnter({Request::Kind::Unmap, gpu_addr, size});
        if (!body) {
            return;
        }
        UnmapNow(gpu_addr, size);
    }
    void MapSparse(std::size_t gpu_addr, std::size_t size) {
        const auto body = deferred.DeferOrEnter({Request::Kind::MapSparse, gpu_addr, size});
        if (!body) {
            return;
        }
        MapSparseNow(gpu_addr, size);
    }
    /// As Tegra::MemoryManager::DrainDeferredUnmaps.
    static std::size_t DrainDeferredUnmaps(Owners& owners) {
        return owners.DrainAll([](ModelGpuVa& manager) {
            return manager.deferred.Drain([&manager](const Request& request) {
                switch (request.kind) {
                case Request::Kind::Unmap:
                    manager.UnmapNow(request.gpu_addr, request.size);
                    break;
                case Request::Kind::MapSparse:
                    manager.MapSparseNow(request.gpu_addr, request.size);
                    break;
                }
            });
        });
    }

    void MapSparseNow(std::size_t gpu_addr, std::size_t size) {
        ledger.Note("gpu-sparse", gpu_addr);
        for (std::size_t i = 0; i < size; ++i) {
            table[gpu_addr + i].store(kReserved, std::memory_order_release);
        }
    }

    void UnmapNow(std::size_t gpu_addr, std::size_t size) {
        ledger.Note("gpu-unmap", gpu_addr);
        for (std::size_t i = 0; i < size; ++i) {
            table[gpu_addr + i].store(0, std::memory_order_release);
        }
    }

    Owners& owners;
    Ledger& ledger;
    std::array<std::atomic<std::size_t>, kPages> table{};
    Core::DeferredUnmapQueue<Request> deferred;
};

/// A session with a command list pinned: its guest backing mapped in the SMMU and in the GPU's VA, the process
/// registered. The list's pages carry a marker the reader checks.
struct PinnedList {
    static constexpr std::size_t kVa = 40;
    static constexpr std::size_t kSize = 4;
    static constexpr std::uint8_t kMarker = 0x5a;

    explicit PinnedList(SessionLifecycle& lifecycle)
        : smmu{lifecycle, ledger}, gpu{lifecycle, owners, ledger}, guest(ModelSmmu::kPages * kPageBytes, 0) {
        asid = smmu.RegisterProcess(&process_marker);
        device = smmu.Allocate(kSize);
        for (std::size_t i = 0; i < kSize; ++i) {
            guest[i * kPageBytes] = kMarker;
        }
        smmu.Map(device, kSize, guest.data());
        gpu.Map(kVa, device, kSize);
    }

    /// What the GPU thread fetches at `va`: the guest byte, or -1 when the translation is gone at either level.
    [[nodiscard]] int Read(std::size_t va) const {
        if (!gpu.Mapped(va)) {
            return -1;
        }
        const std::uint8_t* const backing = smmu.Translate(gpu.Translate(va));
        return backing == nullptr ? -1 : *backing;
    }
    [[nodiscard]] bool ListReadable() const {
        for (std::size_t i = 0; i < kSize; ++i) {
            if (Read(kVa + i) != kMarker) {
                return false;
            }
        }
        return true;
    }

    /// Container::CloseSession by IPC (NVDRV's destructor while ServerManager::Stop waits for the session): nvmap's
    /// UnmapHandle (GMMU pin, then SMMU Unmap and Free), then the process.
    void CloseSessionByIpc() {
        gpu.Unmap(kVa, kSize);
        smmu.Unmap(device, kSize);
        smmu.Free(device, kSize);
        smmu.UnregisterProcess(asid);
    }
    /// GpuMemoryRelease's timer: FinishRelease -> FreeHandle -> UnmapHandle.
    void ReleaseByTimer() {
        gpu.Unmap(kVa, kSize);
        smmu.Unmap(device, kSize);
        smmu.Free(device, kSize);
    }

    /// The drain of core.cpp's phase 4: the GPU VA queues, then the SMMU's.
    std::size_t Drain() {
        return ModelGpuVa::DrainDeferredUnmaps(owners) + smmu.DrainDeferredUnmaps();
    }

    Ledger ledger;
    ModelGpuVa::Owners owners;
    ModelSmmu smmu;
    ModelGpuVa gpu;
    std::vector<std::uint8_t> guest;
    int process_marker = 0;
    std::size_t asid = 0;
    std::size_t device = 0;
};

/// The checks every phase makes while the requests are held.
void CheckHeld(PinnedList& list) {
    CHECK(list.ListReadable());
    CHECK(list.smmu.Allocated(list.device));
    CHECK(list.smmu.Allocated(list.device + PinnedList::kSize - 1));
    CHECK(list.smmu.Process(list.asid) == &list.process_marker);
    CHECK(list.ledger.Ran().empty());
}

void CheckDrained(PinnedList& list) {
    CHECK(list.Read(PinnedList::kVa) == -1);
    CHECK(list.smmu.Translate(list.device) == nullptr);
    CHECK_FALSE(list.smmu.Allocated(list.device));
    // Idempotent: a second drain finds nothing, every cleanup ran once.
    const std::vector<std::string> once = list.ledger.Ran();
    CHECK(list.Drain() == 0);
    CHECK(list.ledger.Ran() == once);
}

} // namespace

TEST_CASE("session lifecycle: a session closed by IPC in phase 1 keeps the list's translation until the drain (10.19)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    PinnedList list{lifecycle};
    REQUIRE(lifecycle.Begin());
    REQUIRE(list.ListReadable());
    std::size_t drained = 0;
    REQUIRE(lifecycle.Shutdown(
        [&] {
            REQUIRE(lifecycle.BeginUnmapDeferral());
            list.CloseSessionByIpc();
            CHECK(lifecycle.Discards(SessionDiscard::DeferredUnmaps) == 4);
            CheckHeld(list);
            // The allocator does not hand the held range out again.
            const std::size_t other = list.smmu.Allocate(PinnedList::kSize);
            CHECK(other != 0);
            CHECK(other != list.device);
        },
        [&] { CheckHeld(list); }, [&] { CheckHeld(list); },
        [&] {
            CheckHeld(list);
            lifecycle.EndUnmapDeferral();
            drained = list.Drain();
        }));
    CHECK(drained == 4);
    // Strict order: the GPU VA first, then the SMMU's Unmap -> Free -> UnregisterProcess.
    CHECK(list.ledger.Ran() == std::vector<std::string>{"gpu-unmap 40", "unmap 1", "free 1", "unregister 1"});
    CHECK(list.smmu.Process(list.asid) == nullptr);
    CheckDrained(list);
    CHECK_FALSE(lifecycle.IsDeferringUnmaps());
    CHECK(lifecycle.Violations() == 0);
    CHECK(sink.Errors() == 0);
    CHECK(lifecycle.Summary().find(" deferred_unmaps=4 dropped_unmaps=0 ") != std::string::npos);
}

TEST_CASE("session lifecycle: a GpuMemoryRelease timer eligible in phase 1 keeps the translation until the drain (10.19)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    PinnedList list{lifecycle};
    REQUIRE(lifecycle.Begin());
    std::size_t drained = 0;
    REQUIRE(lifecycle.Shutdown(
        [&] {
            REQUIRE(lifecycle.BeginUnmapDeferral());
            // The timer fires on its own thread before ClearPendingEvents, which is phase 1's (joined in it).
            std::thread timer([&] { list.ReleaseByTimer(); });
            timer.join();
            CHECK(lifecycle.Discards(SessionDiscard::DeferredUnmaps) == 3);
            CheckHeld(list);
        },
        [&] { CheckHeld(list); }, [&] { CheckHeld(list); },
        [&] {
            CheckHeld(list);
            lifecycle.EndUnmapDeferral();
            drained = list.Drain();
        }));
    CHECK(drained == 3);
    CHECK(list.ledger.Ran() == std::vector<std::string>{"gpu-unmap 40", "unmap 1", "free 1"});
    CHECK(list.smmu.Process(list.asid) == &list.process_marker);
    CheckDrained(list);
    CHECK(lifecycle.Violations() == 0);
}

TEST_CASE("session lifecycle: outside the shutdown unmaps run at once and nothing is held (10.19)", "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    PinnedList list{lifecycle};
    REQUIRE(lifecycle.Begin());
    CHECK_FALSE(lifecycle.IsDeferringUnmaps());
    // The window opens only at phase 1's entry.
    CHECK_FALSE(lifecycle.BeginUnmapDeferral());
    CHECK_FALSE(lifecycle.IsDeferringUnmaps());
    CHECK(lifecycle.Violations() == 1);
    CHECK(sink.Errors() == 1);
    list.CloseSessionByIpc();
    CHECK(list.ledger.Ran() == std::vector<std::string>{"gpu-unmap 40", "unmap 1", "free 1", "unregister 1"});
    CHECK(list.Read(PinnedList::kVa) == -1);
    CHECK_FALSE(list.smmu.Allocated(list.device));
    CHECK(list.smmu.deferred.Pending() == 0);
    CHECK(list.gpu.deferred.Pending() == 0);
    CHECK(lifecycle.Discards(SessionDiscard::DeferredUnmaps) == 0);
    CHECK(list.Drain() == 0);
}

TEST_CASE("session lifecycle: the unmap window ends in phase 4; ended early or left open, it is counted (10.19)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    PinnedList list{lifecycle};
    REQUIRE(lifecycle.Begin());
    SECTION("ended in phase 2: a violation, and later unmaps run at once (the old behaviour)") {
        REQUIRE(lifecycle.Shutdown([&] { REQUIRE(lifecycle.BeginUnmapDeferral()); },
                                   [&] {
                                       lifecycle.EndUnmapDeferral();
                                       CHECK_FALSE(lifecycle.IsDeferringUnmaps());
                                       list.ReleaseByTimer();
                                       CHECK(list.ledger.Ran().size() == 3);
                                   },
                                   [] {}, [] {}));
        CHECK(lifecycle.Violations() == 1);
        CHECK(sink.Errors() == 1);
    }
    SECTION("left open after phase 4: a violation, closed, the held requests stay for a drain") {
        REQUIRE(lifecycle.Shutdown(
            [&] {
                REQUIRE(lifecycle.BeginUnmapDeferral());
                list.ReleaseByTimer();
            },
            [] {}, [] {}, [] {}));
        CHECK_FALSE(lifecycle.IsDeferringUnmaps());
        CHECK(lifecycle.Violations() == 1);
        CHECK(sink.Errors() == 1);
        CHECK(list.ListReadable());
        CHECK(list.Drain() == 3);
        CheckDrained(list);
    }
}

TEST_CASE("session lifecycle: a map that would swap the memory behind an address with a held release is refused and "
          "counted; the held release runs at the drain (10.32 b)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    PinnedList list{lifecycle};
    // Another buffer, mapped in the SMMU, that a MapBufferEx (Fixed) or Remap in phase 1 would place at the list's VA,
    // and a heap or nvmap pin that would map other memory at the list's device pages.
    std::vector<std::uint8_t> other(PinnedList::kSize * kPageBytes, 0);
    other[0] = 0x77;
    const std::size_t other_device = list.smmu.Allocate(PinnedList::kSize);
    REQUIRE(list.smmu.Map(other_device, PinnedList::kSize, other.data()));
    REQUIRE(lifecycle.Begin());
    REQUIRE(lifecycle.Shutdown(
        [&] {
            REQUIRE(lifecycle.BeginUnmapDeferral());
            list.gpu.Unmap(PinnedList::kVa, PinnedList::kSize);
            // The GPU VA: the held Unmap would erase the new entry at the drain; refused, the list stays readable.
            CHECK_FALSE(list.gpu.Map(PinnedList::kVa + 1, other_device, 2));
            CHECK(list.Read(PinnedList::kVa + 1) == PinnedList::kMarker);
            CHECK(lifecycle.Discards(SessionDiscard::RefusedRemaps) == 1);
            // The SMMU: the device pages accepted GPU work reads keep their memory.
            list.smmu.Unmap(list.device, PinnedList::kSize);
            CHECK_FALSE(list.smmu.Map(list.device, PinnedList::kSize, other.data()));
            CHECK(list.smmu.Translate(list.device) == list.guest.data());
            CHECK(list.ListReadable());
            CHECK(lifecycle.Discards(SessionDiscard::RefusedRemaps) == 2);
        },
        [&] { CHECK(list.ListReadable()); }, [] {},
        [&] {
            lifecycle.EndUnmapDeferral();
            CHECK(list.Drain() == 2);
        }));
    // Each held release ran once, over the old mappings only.
    CHECK(list.ledger.Ran() == std::vector<std::string>{"gpu-unmap 40", "unmap 1"});
    CHECK(list.Read(PinnedList::kVa) == -1);
    CHECK(list.smmu.Translate(list.device) == nullptr);
    CHECK(list.smmu.Translate(other_device) != nullptr);
    CHECK(list.Drain() == 0);
    CHECK(lifecycle.Discards(SessionDiscard::DeferredUnmaps) == 2);
    CHECK(lifecycle.Summary().find(" refused_remaps=2 ") != std::string::npos);
    // Never silent: one warning each (the 1st and the 2nd refusal), not an error.
    CHECK(sink.Warnings() == 2);
    CHECK(sink.Errors() == 0);
    CHECK(lifecycle.Violations() == 0);
}

TEST_CASE("session lifecycle: every live address space is drained; one destroyed before takes its unmaps, counted (10.19)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    PinnedList list{lifecycle};
    // An address space bound to no channel that lives on (nvhost_as_gpu keeps it): the drain reaches it too.
    ModelGpuVa alive{lifecycle, list.owners, list.ledger};
    alive.Map(16, list.device, 2);
    REQUIRE(lifecycle.Begin());
    REQUIRE(lifecycle.Shutdown(
        [&] {
            REQUIRE(lifecycle.BeginUnmapDeferral());
            // Another, closed with its session in phase 1.
            auto unbound = std::make_unique<ModelGpuVa>(lifecycle, list.owners, list.ledger);
            unbound->Map(8, list.device, 2);
            CHECK(list.owners.Size() == 3);
            unbound->Unmap(8, 2);
            CHECK(unbound->deferred.Pending() == 1);
            unbound.reset();
            CHECK(list.owners.Size() == 2);
            list.gpu.Unmap(PinnedList::kVa, PinnedList::kSize);
            alive.Unmap(16, 2);
            CHECK(alive.Mapped(16));
        },
        [] {}, [] {},
        [&] {
            lifecycle.EndUnmapDeferral();
            // A dangling owner (failed above) is not followed: the case fails by assertion, not by a crash.
            if (list.owners.Size() == 2) {
                CHECK(list.Drain() == 2);
            }
        }));
    CHECK(list.ledger.Ran() == std::vector<std::string>{"gpu-unmap 40", "gpu-unmap 16"});
    CHECK_FALSE(alive.Mapped(16));
    CHECK(lifecycle.Discards(SessionDiscard::DeferredUnmaps) == 3);
    CHECK(lifecycle.Discards(SessionDiscard::DroppedUnmaps) == 1);
    CHECK(lifecycle.Summary().find(" deferred_unmaps=3 dropped_unmaps=1 ") != std::string::npos);
    CHECK(lifecycle.Violations() == 0);
}

TEST_CASE("session lifecycle: the GPU thread reads a held list while sessions close on other threads (10.19, TSan)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    PinnedList list{lifecycle};
    REQUIRE(lifecycle.Begin());
    std::atomic<bool> stop{false};
    std::atomic<std::uint64_t> reads{0};
    std::atomic<std::uint64_t> bad_reads{0};
    // The GPU thread fetching an accepted GPFIFO until phase 2 joins it.
    std::thread gpu_thread([&] {
        while (!stop.load(std::memory_order_acquire)) {
            if (!list.ListReadable()) {
                bad_reads.fetch_add(1, std::memory_order_relaxed);
            }
            reads.fetch_add(1, std::memory_order_relaxed);
        }
    });
    struct Joiner {
        std::atomic<bool>& stop;
        std::thread& thread;
        ~Joiner() {
            stop.store(true);
            if (thread.joinable()) {
                thread.join();
            }
        }
    } joiner{stop, gpu_thread};
    const auto wait_reads = [&](std::uint64_t at_least) {
        const auto deadline = std::chrono::steady_clock::now() + kBound;
        while (reads.load() < at_least && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::yield();
        }
        return reads.load() >= at_least;
    };
    REQUIRE(wait_reads(100));
    REQUIRE(lifecycle.Shutdown(
        [&] {
            REQUIRE(lifecycle.BeginUnmapDeferral());
            // A service thread closing the session and the timer releasing the same handle, at once.
            std::thread service([&] { list.CloseSessionByIpc(); });
            std::thread timer([&] { list.ReleaseByTimer(); });
            service.join();
            timer.join();
            CHECK(wait_reads(reads.load() + 1000));
        },
        [&] {
            stop.store(true, std::memory_order_release);
            gpu_thread.join();
        },
        [] {},
        [&] {
            lifecycle.EndUnmapDeferral();
            CHECK(list.Drain() == 7);
        }));
    CHECK(bad_reads.load() == 0);
    CHECK(lifecycle.Discards(SessionDiscard::DeferredUnmaps) == 7);
    CHECK(list.Read(PinnedList::kVa) == -1);
    CHECK(lifecycle.Violations() == 0);
}

// ---- docs/critical-path-study.md 10.23 (E1-A-B2, closes 10.22) ---------------------------------------------------------

namespace {

/// Polls `done` (yielding) until it holds or `bound` passes; returns whether it held.
template <class Done>
bool WaitUntil(Done&& done, std::chrono::steady_clock::duration bound = kBound) {
    const auto deadline = std::chrono::steady_clock::now() + bound;
    while (!done() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    return done();
}

/// A GPU VA allocator whose Free goes through the gate, as nvhost_as_gpu::FreeVaLocked (each address space's small and
/// big page allocators) and Host1x::FreePinRange (the GMMU pin allocator). First fit from page 1, as FlatAllocator.
struct ModelVaAllocator {
    struct Request {
        std::size_t page;
        std::size_t count;
    };
    using Owners = Core::DeferredUnmapOwners<ModelVaAllocator>;
    static constexpr std::size_t kPages = 64;

    ModelVaAllocator(SessionLifecycle& lifecycle, Owners& owners_, Ledger& ledger_)
        : owners{owners_}, ledger{ledger_}, deferred{lifecycle} {
        owners.Add(this);
    }
    ~ModelVaAllocator() {
        owners.Remove(this);
    }
    ModelVaAllocator(const ModelVaAllocator&) = delete;
    ModelVaAllocator& operator=(const ModelVaAllocator&) = delete;

    std::size_t Allocate(std::size_t count) {
        std::scoped_lock lock{mutex};
        for (std::size_t start = 1; start + count <= kPages; ++start) {
            bool free = true;
            for (std::size_t i = 0; i < count && free; ++i) {
                free = !allocated[start + i];
            }
            if (free) {
                for (std::size_t i = 0; i < count; ++i) {
                    allocated[start + i] = true;
                }
                return start;
            }
        }
        return 0;
    }
    [[nodiscard]] bool Allocated(std::size_t page) {
        std::scoped_lock lock{mutex};
        return allocated[page];
    }
    /// FlatAllocator::AllocateFixed: marks the range, whatever it held before.
    void AllocateFixed(std::size_t page, std::size_t count) {
        std::scoped_lock lock{mutex};
        for (std::size_t i = 0; i < count; ++i) {
            allocated[page + i] = true;
        }
    }
    /// As nvhost_as_gpu::RefusesVaReuseLocked (10.32).
    [[nodiscard]] bool RefusesReuse(std::size_t page, std::size_t count) {
        return deferred.RefuseOverlap(
            [page, count](const Request& held) { return Core::RangesOverlap(held.page, held.count, page, count); },
            "GPU VA reservation", page, count);
    }
    // The entry point, as nvhost_as_gpu::FreeVaLocked and Host1x::FreePinRange.
    void Free(std::size_t page, std::size_t count) {
        const auto body = deferred.DeferOrEnter({page, count});
        if (!body) {
            return;
        }
        FreeNow(page, count);
    }
    /// As nvhost_as_gpu::DrainDeferredVaFrees (each live device, under its mutex).
    static std::size_t DrainDeferredFrees(Owners& owners) {
        return owners.DrainAll([](ModelVaAllocator& allocator) {
            return allocator.deferred.Drain(
                [&allocator](const Request& request) { allocator.FreeNow(request.page, request.count); });
        });
    }
    void FreeNow(std::size_t page, std::size_t count) {
        ledger.Note("va-free", page);
        std::scoped_lock lock{mutex};
        for (std::size_t i = 0; i < count; ++i) {
            allocated[page + i] = false;
        }
    }

    Owners& owners;
    Ledger& ledger;
    std::mutex mutex;
    std::array<bool, kPages> allocated{};
    Core::DeferredUnmapQueue<Request> deferred;
};

} // namespace

TEST_CASE("session lifecycle: a VA range freed in phase 1 is not handed out again until the drain (10.23 b)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    PinnedList list{lifecycle};
    ModelVaAllocator::Owners va_owners;
    ModelVaAllocator va{lifecycle, va_owners, list.ledger};
    // MapBufferEx (not fixed): a VA range from the allocator, mapped to the list's device pages.
    const std::size_t old_va = va.Allocate(PinnedList::kSize);
    REQUIRE(old_va != 0);
    list.gpu.Map(old_va, list.device, PinnedList::kSize);
    // Another buffer, already in the SMMU, that a MapBufferEx in phase 1 places.
    std::vector<std::uint8_t> other(PinnedList::kSize * kPageBytes, 0);
    other[0] = 0x77;
    const std::size_t other_device = list.smmu.Allocate(PinnedList::kSize);
    list.smmu.Map(other_device, PinnedList::kSize, other.data());
    std::size_t new_va = 0;
    REQUIRE(lifecycle.Begin());
    REQUIRE(lifecycle.Shutdown(
        [&] {
            REQUIRE(lifecycle.BeginUnmapDeferral());
            // UnmapBuffer: the allocator's Free, then the GMMU's Unmap; both held.
            va.Free(old_va, PinnedList::kSize);
            list.gpu.Unmap(old_va, PinnedList::kSize);
            CHECK(va.Allocated(old_va));
            // MapBufferEx of the other buffer: it cannot take the held range, so the list keeps its translation.
            new_va = va.Allocate(PinnedList::kSize);
            CHECK(new_va != 0);
            CHECK(new_va != old_va);
            list.gpu.Map(new_va, other_device, PinnedList::kSize);
            CHECK(list.Read(old_va) == PinnedList::kMarker);
            CHECK(list.Read(new_va) == 0x77);
        },
        [&] { CHECK(list.Read(old_va) == PinnedList::kMarker); }, [] {},
        [&] {
            lifecycle.EndUnmapDeferral();
            // core.cpp's order: the GPU VA, then the VA allocators, then the SMMU.
            CHECK(ModelGpuVa::DrainDeferredUnmaps(list.owners) == 1);
            CHECK(ModelVaAllocator::DrainDeferredFrees(va_owners) == 1);
            CHECK(list.smmu.DrainDeferredUnmaps() == 0);
        }));
    const std::string old_name = std::to_string(old_va);
    CHECK(list.ledger.Ran() == std::vector<std::string>{"gpu-unmap " + old_name, "va-free " + old_name});
    CHECK_FALSE(va.Allocated(old_va));
    CHECK(list.Read(old_va) == -1);
    CHECK(list.Read(new_va) == 0x77);
    // Once and only once: a second drain finds nothing, and the range is free for the next session.
    CHECK(ModelVaAllocator::DrainDeferredFrees(va_owners) == 0);
    CHECK(va.Allocate(PinnedList::kSize) == old_va);
    CHECK(lifecycle.Discards(SessionDiscard::DeferredUnmaps) == 2);
    CHECK(lifecycle.Violations() == 0);
}

namespace {

/// NvCore::HeapMapper (heap_mapper.cpp) over the SMMU model: a session's preallocated heap mapped at a fixed device
/// address (VAddr page p -> device page base + p), each page counted as m_mapped_ranges counts overlaps. Unmap goes
/// through the gate under the mapper's guard and leaves the count as it is while held; the destructor drops the held
/// requests and unmaps every page still counted.
struct ModelHeapMapper {
    struct Request {
        std::size_t page;
        std::size_t count;
    };
    using Owners = Core::DeferredUnmapOwners<ModelHeapMapper>;
    static constexpr std::size_t kPages = 8;

    ModelHeapMapper(SessionLifecycle& lifecycle, Owners& owners_, ModelSmmu& smmu_, std::size_t base_,
                    std::uint8_t* backing_)
        : owners{owners_}, smmu{smmu_}, base{base_}, backing{backing_}, deferred{lifecycle} {
        owners.Add(this);
    }
    ~ModelHeapMapper() {
        owners.Remove(this);
        deferred.Discard();
        for (std::size_t page = 0; page < kPages; ++page) {
            if (mapped[page] != 0) {
                smmu.Unmap(base + page, 1);
            }
        }
    }
    ModelHeapMapper(const ModelHeapMapper&) = delete;
    ModelHeapMapper& operator=(const ModelHeapMapper&) = delete;

    std::size_t Map(std::size_t page, std::size_t count) {
        std::scoped_lock lock{guard};
        for (std::size_t i = page; i < page + count; ++i) {
            if (mapped[i]++ == 0) {
                smmu.Map(base + i, 1, backing + i * kPageBytes);
            }
        }
        return base + page;
    }
    void Unmap(std::size_t page, std::size_t count) {
        std::scoped_lock lock{guard};
        const auto body = deferred.DeferOrEnter({page, count});
        if (!body) {
            return;
        }
        UnmapLocked(page, count);
    }
    /// As HeapMapper::DrainDeferredUnmaps.
    static std::size_t DrainDeferredUnmaps(Owners& owners) {
        return owners.DrainAll([](ModelHeapMapper& mapper) {
            std::scoped_lock lock{mapper.guard};
            return mapper.deferred.Drain(
                [&mapper](const Request& request) { mapper.UnmapLocked(request.page, request.count); });
        });
    }
    void UnmapLocked(std::size_t page, std::size_t count) {
        for (std::size_t i = page; i < page + count; ++i) {
            if (--mapped[i] == 0) {
                smmu.Unmap(base + i, 1);
            }
        }
    }
    [[nodiscard]] int Count(std::size_t page) {
        std::scoped_lock lock{guard};
        return mapped[page];
    }

    Owners& owners;
    ModelSmmu& smmu;
    std::size_t base;
    std::uint8_t* backing;
    std::mutex guard;
    std::array<int, kPages> mapped{};
    Core::DeferredUnmapQueue<Request> deferred;
};

} // namespace

TEST_CASE("session lifecycle: a heap mapper's Unmap in phase 1 keeps the range mapped and counted; a Map of the same "
          "VAddr does not map the fixed DAddr again (10.23 b)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    PinnedList list{lifecycle};
    std::vector<std::uint8_t> heap(ModelHeapMapper::kPages * kPageBytes, 0);
    heap[2 * kPageBytes] = 0x66;
    heap[3 * kPageBytes] = 0x66;
    const std::size_t base = list.smmu.Allocate(ModelHeapMapper::kPages);
    REQUIRE(base != 0);
    ModelHeapMapper::Owners heap_owners;
    auto mapper = std::make_unique<ModelHeapMapper>(lifecycle, heap_owners, list.smmu, base, heap.data());
    // nvmap's PinHandle of a handle in the heap, mapped by the GPU at VA 50.
    const std::size_t device = mapper->Map(2, 2);
    constexpr std::size_t kHeapVa = 50;
    list.gpu.Map(kHeapVa, device, 2);
    REQUIRE(list.Read(kHeapVa) == 0x66);
    const std::size_t maps_before = list.smmu.map_calls.load();
    REQUIRE(lifecycle.Begin());
    SECTION("the mapper lives on: the held Unmap runs at the drain, over the count the new Map added") {
        REQUIRE(lifecycle.Shutdown(
            [&] {
                REQUIRE(lifecycle.BeginUnmapDeferral());
                // UnmapHandle (in_heap): held, the range stays mapped and counted.
                mapper->Unmap(2, 2);
                CHECK(mapper->Count(2) == 1);
                CHECK(list.Read(kHeapVa) == 0x66);
                // A new handle pinned at the same VAddr: the range is mapped, so no SMMU Map over it.
                CHECK(mapper->Map(2, 2) == device);
                CHECK(mapper->Count(2) == 2);
                CHECK(list.smmu.map_calls.load() == maps_before);
            },
            [&] { CHECK(list.Read(kHeapVa) == 0x66); }, [] {},
            [&] {
                lifecycle.EndUnmapDeferral();
                // core.cpp's order: GPU VA, VA allocators, heap mappers, then the SMMU.
                CHECK(ModelGpuVa::DrainDeferredUnmaps(list.owners) == 0);
                CHECK(ModelHeapMapper::DrainDeferredUnmaps(heap_owners) == 1);
                CHECK(list.smmu.DrainDeferredUnmaps() == 0);
            }));
        // The new handle's mapping is the one left: nothing was unmapped.
        CHECK(mapper->Count(2) == 1);
        CHECK(list.Read(kHeapVa) == 0x66);
        CHECK(list.ledger.Ran().empty());
        CHECK(ModelHeapMapper::DrainDeferredUnmaps(heap_owners) == 0);
        // Its own Unmap, after the shutdown, runs at once: once.
        mapper->Unmap(2, 2);
        CHECK(list.ledger.Ran() == std::vector<std::string>{"unmap " + std::to_string(device),
                                                            "unmap " + std::to_string(device + 1)});
        CHECK(lifecycle.Discards(SessionDiscard::DeferredUnmaps) == 1);
    }
    SECTION("the session closes in phase 1: the destructor unmaps the held range once, through the SMMU's queue") {
        REQUIRE(lifecycle.Shutdown(
            [&] {
                REQUIRE(lifecycle.BeginUnmapDeferral());
                mapper->Unmap(2, 2);
                // Container::CloseSession: mapper.reset().
                mapper.reset();
                CHECK(heap_owners.Size() == 0);
                CHECK(list.smmu.deferred.Pending() == 2);
                CHECK(list.Read(kHeapVa) == 0x66);
            },
            [] {}, [] {},
            [&] {
                lifecycle.EndUnmapDeferral();
                // A dangling owner (failed above) is not followed: the case fails by assertion, not by a crash.
                if (heap_owners.Size() == 0) {
                    CHECK(ModelHeapMapper::DrainDeferredUnmaps(heap_owners) == 0);
                }
                CHECK(list.smmu.DrainDeferredUnmaps() == 2);
            }));
        CHECK(list.ledger.Ran() == std::vector<std::string>{"unmap " + std::to_string(device),
                                                            "unmap " + std::to_string(device + 1)});
        CHECK(list.Read(kHeapVa) == -1);
        // The held heap request went with the mapper without being lost: not a dropped unmap.
        CHECK(lifecycle.Discards(SessionDiscard::DroppedUnmaps) == 0);
        CHECK(lifecycle.Discards(SessionDiscard::DeferredUnmaps) == 3);
    }
    CHECK(lifecycle.Violations() == 0);
}

TEST_CASE("session lifecycle: a sparse mapping released in phase 1 keeps its Mapped entries until the drain, in FIFO "
          "with the Unmap (10.23 a)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    PinnedList list{lifecycle};
    // A buffer mapped into a sparse allocation (MapBufferEx, Fixed, into AllocateSpace(Sparse)).
    constexpr std::size_t kSparseVa = 24;
    list.gpu.Map(kSparseVa, list.device, PinnedList::kSize);
    REQUIRE(lifecycle.Begin());
    REQUIRE(lifecycle.Shutdown(
        [&] {
            REQUIRE(lifecycle.BeginUnmapDeferral());
            // UnmapBuffer of the sparse mapping (back to Reserved), then FreeSpace of the allocation (Unmap).
            list.gpu.MapSparse(kSparseVa, PinnedList::kSize);
            CHECK(list.Read(kSparseVa) == PinnedList::kMarker);
            list.gpu.Unmap(kSparseVa, PinnedList::kSize);
            CHECK(list.gpu.deferred.Pending() == 2);
            CHECK(list.Read(kSparseVa + PinnedList::kSize - 1) == PinnedList::kMarker);
        },
        [&] { CHECK(list.Read(kSparseVa) == PinnedList::kMarker); }, [] {},
        [&] {
            CHECK(list.gpu.Mapped(kSparseVa));
            lifecycle.EndUnmapDeferral();
            CHECK(list.Drain() == 2);
        }));
    // FIFO: the sparse release, then the unmap; the range ends free, not reserved.
    CHECK(list.ledger.Ran() == std::vector<std::string>{"gpu-sparse 24", "gpu-unmap 24"});
    CHECK_FALSE(list.gpu.Mapped(kSparseVa));
    CHECK_FALSE(list.gpu.Reserved(kSparseVa));
    CHECK(lifecycle.Discards(SessionDiscard::DeferredUnmaps) == 2);
    // Outside the window a sparse release runs at once.
    list.gpu.Map(kSparseVa, list.device, PinnedList::kSize);
    list.gpu.MapSparse(kSparseVa, PinnedList::kSize);
    CHECK(list.gpu.Reserved(kSparseVa));
    CHECK(list.gpu.deferred.Pending() == 0);
    CHECK(lifecycle.Violations() == 0);
}

TEST_CASE("session lifecycle: phase 1's entry waits for an unmap body already running; one after the flag is held "
          "(10.23 c, TSan)",
          "[session-lifecycle]") {
    // On the heap: a control thread stuck in BeginUnmapDeferral (a lost wake) is detached with it, never destroyed under it.
    struct State {
        SessionLifecycle lifecycle;
        PinnedList list{lifecycle};
        std::promise<void> entered;
        std::promise<void> release;
        std::shared_future<void> released{release.get_future().share()};
        std::atomic<bool> begin_returned{false};
        std::atomic<bool> body_ended_before_begin_returned{false};
        std::atomic<bool> stopped{false};
        std::atomic<std::size_t> drained{0};
    };
    const auto state = std::make_shared<State>();
    SessionLifecycle& lifecycle = state->lifecycle;
    PinnedList& list = state->list;
    std::future<void> entered = state->entered.get_future();
    // The body of an SMMU Unmap from a session closing just before the shutdown, blocked inside (a cache lock a GPU
    // thread holds) when phase 1 begins.
    list.smmu.inside_unmap_body = [s = state.get()] {
        s->entered.set_value();
        s->released.wait();
    };
    REQUIRE(lifecycle.Begin());
    bool released = false;
    std::thread service([s = state] { s->list.smmu.Unmap(s->list.device, PinnedList::kSize); });
    std::thread control;
    struct Cleanup {
        State& state;
        bool& released;
        std::thread& service;
        std::thread& control;
        ~Cleanup() {
            if (!released) {
                state.release.set_value();
            }
            if (service.joinable()) {
                service.join();
            }
            if (control.joinable()) {
                if (state.stopped.load()) {
                    control.join();
                } else {
                    control.detach();
                }
            }
        }
    } cleanup{*state, released, service, control};
    REQUIRE(entered.wait_for(kBound) == std::future_status::ready);
    CHECK(lifecycle.UnmapBodiesInFlight() == 1);
    control = std::thread([s = state] {
        s->lifecycle.Shutdown(
            [&] {
                s->lifecycle.BeginUnmapDeferral();
                const std::vector<std::string> ran = s->list.ledger.Ran();
                s->body_ended_before_begin_returned.store(std::find(ran.begin(), ran.end(), "unmap 1") != ran.end());
                s->begin_returned.store(true);
            },
            [] {}, [] {},
            [&] {
                s->lifecycle.EndUnmapDeferral();
                s->drained.store(s->list.Drain());
            });
        s->stopped.store(true);
    });
    REQUIRE(WaitUntil([&] { return lifecycle.IsDeferringUnmaps(); }));
    // Calls after the flag go straight to the queue: they neither run nor wait behind the running body.
    list.gpu.Unmap(PinnedList::kVa, PinnedList::kSize);
    list.smmu.Free(list.device, PinnedList::kSize);
    CHECK(list.gpu.deferred.Pending() == 1);
    CHECK(list.smmu.deferred.Pending() == 1);
    CHECK(list.ledger.Ran().empty());
    // Phase 1 does not go on while the body runs.
    CHECK_FALSE(WaitUntil([&] { return state->begin_returned.load(); }, 100ms));
    CHECK(lifecycle.State() == SessionState::StoppingProducers);
    state->release.set_value();
    released = true;
    service.join();
    REQUIRE(WaitUntil([&] { return state->stopped.load(); }));
    control.join();
    CHECK(state->body_ended_before_begin_returned.load());
    CHECK(state->drained.load() == 2);
    CHECK(list.ledger.Ran() == std::vector<std::string>{"unmap 1", "gpu-unmap 40", "free 1"});
    CHECK(lifecycle.UnmapBodiesInFlight() == 0);
    CHECK(lifecycle.Discards(SessionDiscard::DeferredUnmaps) == 2);
    CHECK(lifecycle.Violations() == 0);
}

TEST_CASE("session lifecycle: with no body running, phase 1's entry does not wait; bodies outside the window are not "
          "counted after they end (10.23 c)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    PinnedList list{lifecycle};
    REQUIRE(lifecycle.Begin());
    list.ReleaseByTimer();
    // A count left behind would make the BeginUnmapDeferral below wait forever: stop here instead.
    REQUIRE(lifecycle.UnmapBodiesInFlight() == 0);
    CHECK(list.ledger.Ran().size() == 3);
    {
        // Nested, as HeapMapper's body calling the SMMU's Unmap: both counted while they run.
        const VideoCommon::UnmapBody outer = lifecycle.EnterUnmapBody();
        REQUIRE(outer);
        const VideoCommon::UnmapBody inner = lifecycle.EnterUnmapBody();
        REQUIRE(inner);
        CHECK(lifecycle.UnmapBodiesInFlight() == 2);
    }
    REQUIRE(lifecycle.UnmapBodiesInFlight() == 0);
    REQUIRE(lifecycle.Shutdown([&] { REQUIRE(lifecycle.BeginUnmapDeferral()); }, [] {}, [] {},
                               [&] {
                                   // Inside the window an entry is not engaged and leaves no count behind.
                                   const VideoCommon::UnmapBody held = lifecycle.EnterUnmapBody();
                                   CHECK_FALSE(held);
                                   CHECK(lifecycle.UnmapBodiesInFlight() == 0);
                                   lifecycle.EndUnmapDeferral();
                               }));
    CHECK(lifecycle.Violations() == 0);
}

namespace {

/// The mapped-page lambdas of Tegra::MemoryManager::ReadBlockImpl and WriteBlockImpl (memory_manager.cpp), over the
/// SMMU model: the device page's host pointer, null once that page was unmapped. Only the null branch asks the
/// lifecycle; outside the window it falls to what the real code always did (a copy through null), counted here instead.
struct ModelBlockAccess {
    SessionLifecycle& lifecycle;
    ModelSmmu& smmu;
    std::size_t old_null_reads = 0;
    std::size_t old_null_writes = 0;

    void Read(std::size_t device, std::uint8_t* dest, std::size_t size) {
        const std::uint8_t* const physical = smmu.Translate(device);
        if (physical == nullptr) [[unlikely]] {
            if (lifecycle.AbsorbNullRead(dest, size)) {
                return;
            }
            ++old_null_reads;
            return;
        }
        std::memcpy(dest, physical, size);
    }
    void Write(std::size_t device, const std::uint8_t* src, std::size_t size) {
        std::uint8_t* const physical = smmu.Translate(device);
        if (physical == nullptr) [[unlikely]] {
            if (lifecycle.AbsorbNullWrite()) {
                return;
            }
            ++old_null_writes;
            return;
        }
        std::memcpy(physical, src, size);
    }
};

} // namespace

TEST_CASE("session lifecycle: a GPU VA access that finds no host page reads zeros or is skipped, counted, only while "
          "the window is open (10.23 d)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    PinnedList list{lifecycle};
    ModelBlockAccess access{lifecycle, list.smmu};
    std::array<std::uint8_t, kPageBytes> bytes{};
    const std::array<std::uint8_t, kPageBytes> zeros{};
    const std::array<std::uint8_t, kPageBytes> written{0x11, 0x22};
    REQUIRE(lifecycle.Begin());
    // Mapped: the access goes through.
    access.Read(list.device, bytes.data(), bytes.size());
    CHECK(bytes[0] == PinnedList::kMarker);
    // An SMMU unmap that ran just before the shutdown (its GPU VA mapping still there): outside the window the null
    // branch does what it did before.
    list.smmu.Unmap(list.device, PinnedList::kSize);
    REQUIRE(list.Read(PinnedList::kVa) == -1);
    access.Read(list.device, bytes.data(), bytes.size());
    access.Write(list.device, written.data(), written.size());
    CHECK(access.old_null_reads == 1);
    CHECK(access.old_null_writes == 1);
    CHECK(lifecycle.Discards(SessionDiscard::NullAccesses) == 0);
    REQUIRE(lifecycle.UnmapBodiesInFlight() == 0); // else BeginUnmapDeferral would wait forever
    REQUIRE(lifecycle.Shutdown(
        [&] {
            REQUIRE(lifecycle.BeginUnmapDeferral());
            // The GPU thread fetches the list in phase 1: zeros, not a copy through null; the write is skipped.
            bytes.fill(0xcc);
            access.Read(list.device, bytes.data(), bytes.size());
            CHECK(bytes == zeros);
            access.Write(list.device, written.data(), written.size());
            CHECK(access.old_null_reads == 1);
            CHECK(access.old_null_writes == 1);
            CHECK(lifecycle.Discards(SessionDiscard::NullAccesses) == 2);
        },
        [] {}, [] {},
        [&] {
            lifecycle.EndUnmapDeferral();
            // Closed: the old behaviour again.
            access.Read(list.device, bytes.data(), bytes.size());
            CHECK(access.old_null_reads == 2);
        }));
    CHECK(lifecycle.Discards(SessionDiscard::NullAccesses) == 2);
    CHECK(lifecycle.Summary().find(" null_accesses=2 ") != std::string::npos);
    CHECK(lifecycle.Violations() == 0);
}

// ---- docs/critical-path-study.md 10.32 (E1-A-B2, closes 10.26): maps and reservations refused in the window ----------

namespace {

/// nvhost_as_gpu::AllocateSpace (Fixed): refused when a held VA Free or GMMU request overlaps, before anything changes.
bool AllocateSpaceFixed(ModelVaAllocator& va, ModelGpuVa& gpu, std::size_t page, std::size_t count) {
    if (va.RefusesReuse(page, count) || gpu.RefusesRemap(page, count)) {
        return false;
    }
    va.AllocateFixed(page, count);
    return true;
}

} // namespace

TEST_CASE("session lifecycle: a fixed re-reservation at an address whose release is held is refused and counted; the "
          "held release runs once at the drain (10.32 a)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    PinnedList list{lifecycle};
    ModelVaAllocator::Owners va_owners;
    ModelVaAllocator va{lifecycle, va_owners, list.ledger};
    // AllocateSpace (Fixed, Sparse) before the shutdown: the range reserved in the allocator and in the GPU VA.
    constexpr std::size_t kPage = 20;
    constexpr std::size_t kCount = 4;
    REQUIRE(AllocateSpaceFixed(va, list.gpu, kPage, kCount));
    list.gpu.MapSparse(kPage, kCount);
    REQUIRE(list.gpu.Reserved(kPage));
    REQUIRE(lifecycle.UnmapBodiesInFlight() == 0); // else BeginUnmapDeferral would wait forever
    REQUIRE(lifecycle.Begin());
    REQUIRE(lifecycle.Shutdown(
        [&] {
            REQUIRE(lifecycle.BeginUnmapDeferral());
            // FreeSpace: the GMMU's Unmap, then the allocator's Free; both held.
            list.gpu.Unmap(kPage, kCount);
            va.Free(kPage, kCount);
            // The same fixed address asked again: refused (the held Free would release it at the drain), each time.
            for (int attempt = 0; attempt < 5; ++attempt) {
                CHECK_FALSE(AllocateSpaceFixed(va, list.gpu, kPage, kCount));
            }
            // Partly over it: refused too.
            CHECK_FALSE(AllocateSpaceFixed(va, list.gpu, kPage + kCount - 1, kCount));
            CHECK(va.Allocated(kPage));
            CHECK(lifecycle.Discards(SessionDiscard::RefusedRemaps) == 6);
        },
        [] {}, [] {},
        [&] {
            lifecycle.EndUnmapDeferral();
            CHECK(ModelGpuVa::DrainDeferredUnmaps(list.owners) == 1);
            CHECK(ModelVaAllocator::DrainDeferredFrees(va_owners) == 1);
        }));
    const std::string name = std::to_string(kPage);
    CHECK(list.ledger.Ran() == std::vector<std::string>{"gpu-sparse " + name, "gpu-unmap " + name, "va-free " + name});
    CHECK_FALSE(va.Allocated(kPage));
    CHECK_FALSE(list.gpu.Reserved(kPage));
    CHECK(ModelVaAllocator::DrainDeferredFrees(va_owners) == 0);
    CHECK(ModelGpuVa::DrainDeferredUnmaps(list.owners) == 0);
    // Rate-limited, never silent: the 1st, 2nd and 4th refusal warned, naming what was refused.
    CHECK(sink.Warnings() == 3);
    REQUIRE_FALSE(sink.log.lines.empty());
    CHECK(sink.log.lines.front().second.find("GPU VA reservation refused") != std::string::npos);
    CHECK(sink.log.lines.front().second.find("refused_remaps=1)") != std::string::npos);
    CHECK(lifecycle.Summary().find(" refused_remaps=6 ") != std::string::npos);
    CHECK(lifecycle.Discards(SessionDiscard::DeferredUnmaps) == 2);
    // After the drain the address is free for the next session's reservation.
    CHECK(AllocateSpaceFixed(va, list.gpu, kPage, kCount));
    CHECK(lifecycle.Violations() == 0);
}

TEST_CASE("session lifecycle: in the window a map or reservation that does not overlap a held release is accepted "
          "(10.32 c)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    PinnedList list{lifecycle};
    ModelVaAllocator::Owners va_owners;
    ModelVaAllocator va{lifecycle, va_owners, list.ledger};
    std::vector<std::uint8_t> other(PinnedList::kSize * kPageBytes, 0);
    other[0] = 0x77;
    // Right after the list's device pages [1, 5).
    const std::size_t other_device = list.smmu.Allocate(PinnedList::kSize);
    REQUIRE(other_device == list.device + PinnedList::kSize);
    REQUIRE(lifecycle.Begin());
    REQUIRE(lifecycle.Shutdown(
        [&] {
            REQUIRE(lifecycle.BeginUnmapDeferral());
            list.gpu.Unmap(PinnedList::kVa, PinnedList::kSize);
            list.smmu.Unmap(list.device, PinnedList::kSize);
            va.Free(PinnedList::kVa, PinnedList::kSize);
            CHECK(list.gpu.deferred.Pending() == 1);
            CHECK(list.smmu.deferred.Pending() == 1);
            CHECK(va.deferred.Pending() == 1);
            // Next to the held ranges, on either side: accepted.
            CHECK(list.smmu.Map(other_device, PinnedList::kSize, other.data()));
            CHECK(list.gpu.Map(PinnedList::kVa + PinnedList::kSize, other_device, PinnedList::kSize));
            CHECK(list.gpu.Map(PinnedList::kVa - 2, other_device, 2));
            CHECK(AllocateSpaceFixed(va, list.gpu, PinnedList::kVa + 2 * PinnedList::kSize, 2));
            CHECK(list.Read(PinnedList::kVa + PinnedList::kSize) == 0x77);
            CHECK(list.Read(PinnedList::kVa - 2) == 0x77);
            CHECK(list.ListReadable());
        },
        [] {}, [] {},
        [&] {
            lifecycle.EndUnmapDeferral();
            CHECK(list.Drain() == 2);
            CHECK(ModelVaAllocator::DrainDeferredFrees(va_owners) == 1);
        }));
    CHECK(lifecycle.Discards(SessionDiscard::RefusedRemaps) == 0);
    CHECK(list.Read(PinnedList::kVa + PinnedList::kSize) == 0x77);
    CHECK(list.Read(PinnedList::kVa) == -1);
    CHECK(sink.Warnings() == 0);
    CHECK(lifecycle.Summary().find(" refused_remaps=0 ") != std::string::npos);
    CHECK(lifecycle.Violations() == 0);
}

TEST_CASE("session lifecycle: outside the window nothing is refused, held requests or not (10.32 d)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    ScopedSink sink{lifecycle};
    PinnedList list{lifecycle};
    ModelVaAllocator::Owners va_owners;
    ModelVaAllocator va{lifecycle, va_owners, list.ledger};
    std::vector<std::uint8_t> other(PinnedList::kSize * kPageBytes, 0);
    other[0] = 0x77;
    REQUIRE(lifecycle.Begin());
    // Running: a remap over a live mapping is the guest's business.
    CHECK(list.gpu.Map(PinnedList::kVa, list.device, PinnedList::kSize));
    CHECK(AllocateSpaceFixed(va, list.gpu, PinnedList::kVa, PinnedList::kSize));
    REQUIRE(lifecycle.Shutdown(
        [&] {
            REQUIRE(lifecycle.BeginUnmapDeferral());
            list.gpu.Unmap(PinnedList::kVa, PinnedList::kSize);
            list.smmu.Unmap(list.device, PinnedList::kSize);
            va.Free(PinnedList::kVa, PinnedList::kSize);
        },
        [&] {
            // The window ended early (a violation, the old behaviour): the held requests stay queued, and maps over
            // them are accepted again.
            lifecycle.EndUnmapDeferral();
            CHECK(list.gpu.deferred.Pending() == 1);
            CHECK(list.smmu.deferred.Pending() == 1);
            CHECK(va.deferred.Pending() == 1);
            CHECK(list.smmu.Map(list.device, PinnedList::kSize, other.data()));
            CHECK(list.gpu.Map(PinnedList::kVa, list.device, PinnedList::kSize));
            CHECK(AllocateSpaceFixed(va, list.gpu, PinnedList::kVa, PinnedList::kSize));
            CHECK(list.Read(PinnedList::kVa) == 0x77);
        },
        [] {},
        [&] {
            CHECK(list.Drain() == 2);
            CHECK(ModelVaAllocator::DrainDeferredFrees(va_owners) == 1);
        }));
    CHECK(lifecycle.Discards(SessionDiscard::RefusedRemaps) == 0);
    CHECK(sink.Warnings() == 0);
    CHECK(lifecycle.Violations() == 1);
}

// ---- docs/critical-path-study.md 10.35 (E1-A-B2, closes 10.33): a batch that conflicts in the window is refused whole --

namespace {

/// One entry of nvhost_as_gpu's Remap or NativeRemap: `device` 0 returns the range to sparse (MapSparse, a release that
/// the window holds); otherwise the range maps to a pinned handle's device pages.
struct RemapEntry {
    std::size_t gpu_addr;
    std::size_t size;
    std::size_t device;
};

/// What nvhost_as_gpu keeps of these batches next to the GPU VA: the pins it takes and its records (NativeRemap's
/// native_sparse_mappings; for Remap, what the guest was told), per page the device page or kSparse, written only when
/// the batch reports success.
struct ModelRemapService {
    static constexpr std::size_t kNone = 0;
    static constexpr std::size_t kSparse = ModelGpuVa::kReserved;

    explicit ModelRemapService(ModelGpuVa& gpu_) : gpu{gpu_} {}

    /// As nvhost_as_gpu::Remap: in the window the whole batch first (10.35), then each entry, with 10.32's gate before
    /// each pin. Returns whether the batch reports success.
    bool Remap(const std::vector<RemapEntry>& entries) {
        if (gpu.deferred.Deferring()) {
            Core::RequestReleases released;
            for (const RemapEntry& entry : entries) {
                if (entry.device == 0) {
                    released.Add(entry.gpu_addr, entry.size);
                } else if (gpu.RefusesRemap(entry.gpu_addr, entry.size, &released)) {
                    return false;
                }
            }
        }
        if (after_validation) {
            after_validation();
        }
        for (const RemapEntry& entry : entries) {
            if (entry.device == 0) {
                gpu.MapSparse(entry.gpu_addr, entry.size);
            } else {
                if (gpu.RefusesRemap(entry.gpu_addr, entry.size)) {
                    return false;
                }
                ++pins;
                gpu.Map(entry.gpu_addr, entry.device, entry.size);
            }
        }
        Commit(entries);
        return true;
    }

    /// As nvhost_as_gpu::NativeRemap: every entry validated (10.32's gate, with the batch's releases: 10.35) before the
    /// pins and the first change.
    bool NativeRemap(const std::vector<RemapEntry>& entries) {
        const bool deferring = gpu.deferred.Deferring();
        Core::RequestReleases released;
        for (const RemapEntry& entry : entries) {
            if (entry.device != 0) {
                if (gpu.RefusesRemap(entry.gpu_addr, entry.size, &released)) {
                    return false;
                }
            } else if (deferring) {
                released.Add(entry.gpu_addr, entry.size);
            }
        }
        if (after_validation) {
            after_validation();
        }
        for (const RemapEntry& entry : entries) {
            pins += entry.device != 0 ? 1 : 0;
        }
        for (const RemapEntry& entry : entries) {
            if (entry.device == 0) {
                gpu.MapSparse(entry.gpu_addr, entry.size);
            } else {
                gpu.Map(entry.gpu_addr, entry.device, entry.size);
            }
        }
        Commit(entries);
        return true;
    }

    bool Run(bool native, const std::vector<RemapEntry>& entries) {
        return native ? NativeRemap(entries) : Remap(entries);
    }

    enum class Outcome : std::uint8_t { Success, Busy, Refused };

    /// As the entry of each map or remap method of nvhost_as_gpu (10.38): the guard first, `Busy` with nothing touched when
    /// the shutdown began, otherwise the whole request under the rule the guard saw.
    Outcome Guarded(SessionLifecycle& lifecycle, bool native, const std::vector<RemapEntry>& entries) {
        const VideoCommon::MapRequestGuard request = lifecycle.EnterMapRequest();
        if (!request) {
            lifecycle.NoteRefusedRemap("GPU VA map request", 0, 0);
            return Outcome::Busy;
        }
        return Run(native, entries) ? Outcome::Success : Outcome::Refused;
    }

    /// Called once a request has validated its batch and before it applies the first change (10.36's decisive point).
    std::function<void()> after_validation;

    void Commit(const std::vector<RemapEntry>& entries) {
        for (const RemapEntry& entry : entries) {
            for (std::size_t i = 0; i < entry.size; ++i) {
                records[entry.gpu_addr + i] = entry.device == 0 ? kSparse : entry.device + i;
            }
        }
    }

    /// Whether, on every page the service has a record of, the GPU sees what the record says.
    [[nodiscard]] bool RecordsSeenByGpu() const {
        for (std::size_t page = 0; page < ModelGpuVa::kPages; ++page) {
            const std::size_t record = records[page];
            if (record == kNone) {
                continue;
            }
            const bool seen = record == kSparse ? gpu.Reserved(page) : gpu.Mapped(page) && gpu.Translate(page) == record;
            if (!seen) {
                return false;
            }
        }
        return true;
    }

    ModelGpuVa& gpu;
    std::size_t pins = 0;
    std::array<std::size_t, ModelGpuVa::kPages> records{};
};

/// The address space of these cases: two sparse reservations, [8, 16) and [40, 48) (AllocateSpace(Sparse), run before
/// the shutdown), and a buffer of device pages 30.. mapped over [8, 16) by a first batch.
constexpr std::size_t kSparseA = 8;
constexpr std::size_t kSparseB = 40;
constexpr std::size_t kSparseSize = 8;
constexpr std::size_t kFirstDevice = 30;

void PrepareSparse(ModelGpuVa& gpu, ModelRemapService& service, bool native) {
    gpu.MapSparse(kSparseA, kSparseSize);
    gpu.MapSparse(kSparseB, kSparseSize);
    service.Commit({{kSparseA, kSparseSize, 0}, {kSparseB, kSparseSize, 0}});
    REQUIRE(service.Run(native, {{kSparseA, kSparseSize, kFirstDevice}}));
    REQUIRE(service.RecordsSeenByGpu());
    REQUIRE(gpu.deferred.Pending() == 0);
}

} // namespace

TEST_CASE("session lifecycle: in the window a batch that releases a range and maps it again is refused whole; nothing "
          "applies and the records stay what the GPU sees (10.35 a)",
          "[session-lifecycle]") {
    for (const bool native : {false, true}) {
        INFO((native ? "NativeRemap" : "Remap"));
        SessionLifecycle lifecycle;
        ScopedSink sink{lifecycle};
        Ledger ledger;
        ModelGpuVa::Owners owners;
        ModelGpuVa gpu{lifecycle, owners, ledger};
        ModelRemapService service{gpu};
        PrepareSparse(gpu, service, native);
        const std::size_t pins = service.pins;
        REQUIRE(lifecycle.UnmapBodiesInFlight() == 0);
        REQUIRE(lifecycle.Begin());
        REQUIRE(lifecycle.Shutdown(
            [&] {
                REQUIRE(lifecycle.BeginUnmapDeferral());
                // Back to sparse, then other memory at the same address; and the same with the map partly over it,
                // after a map elsewhere that does not conflict.
                CHECK_FALSE(service.Run(native, {{kSparseA, 4, 0}, {kSparseA, 4, 50}}));
                CHECK_FALSE(service.Run(native, {{kSparseA, 4, 0}, {kSparseB, 2, 56}, {kSparseA + 3, 2, 50}}));
                CHECK(gpu.deferred.Pending() == 0);
                CHECK(service.pins == pins);
                CHECK(gpu.Translate(kSparseA) == kFirstDevice);
                CHECK(gpu.Reserved(kSparseB));
                CHECK(service.RecordsSeenByGpu());
                CHECK(lifecycle.Discards(SessionDiscard::RefusedRemaps) == 2);
            },
            [] {}, [] {},
            [&] {
                lifecycle.EndUnmapDeferral();
                CHECK(ModelGpuVa::DrainDeferredUnmaps(owners) == 0);
            }));
        CHECK(service.RecordsSeenByGpu());
        CHECK(gpu.Translate(kSparseA + 3) == kFirstDevice + 3);
        // Never silent: the 1st and the 2nd refusal warned, naming the batch.
        CHECK(sink.Warnings() == 2);
        REQUIRE_FALSE(sink.log.lines.empty());
        CHECK(sink.log.lines.front().second.find("GPU VA map batch refused") != std::string::npos);
        CHECK(lifecycle.Summary().find(" refused_remaps=2 ") != std::string::npos);
        CHECK(lifecycle.Violations() == 0);
    }
}

TEST_CASE("session lifecycle: in the window a batch with one entry over a held release is refused whole, the entries "
          "before it included (10.35 b)",
          "[session-lifecycle]") {
    for (const bool native : {false, true}) {
        INFO((native ? "NativeRemap" : "Remap"));
        SessionLifecycle lifecycle;
        ScopedSink sink{lifecycle};
        Ledger ledger;
        ModelGpuVa::Owners owners;
        ModelGpuVa gpu{lifecycle, owners, ledger};
        ModelRemapService service{gpu};
        PrepareSparse(gpu, service, native);
        REQUIRE(service.Run(native, {{kSparseB, 2, 60}}));
        const std::size_t pins = service.pins;
        REQUIRE(lifecycle.UnmapBodiesInFlight() == 0);
        REQUIRE(lifecycle.Begin());
        REQUIRE(lifecycle.Shutdown(
            [&] {
                REQUIRE(lifecycle.BeginUnmapDeferral());
                // An earlier request returned [40, 42) to sparse: held.
                CHECK(service.Run(native, {{kSparseB, 2, 0}}));
                CHECK(gpu.deferred.Pending() == 1);
                // A map and a release that do not conflict, then a map over the held release.
                CHECK_FALSE(service.Run(native, {{kSparseA, 2, 50}, {kSparseA + 4, 2, 0}, {kSparseB + 1, 2, 56}}));
                CHECK(gpu.deferred.Pending() == 1);
                CHECK(service.pins == pins);
                CHECK(gpu.Translate(kSparseA) == kFirstDevice);
                CHECK(gpu.Translate(kSparseA + 4) == kFirstDevice + 4);
                CHECK(gpu.Translate(kSparseB) == 60);
                CHECK(lifecycle.Discards(SessionDiscard::RefusedRemaps) == 1);
            },
            [] {}, [] {},
            [&] {
                lifecycle.EndUnmapDeferral();
                CHECK(ModelGpuVa::DrainDeferredUnmaps(owners) == 1);
            }));
        // The held release ran once; every record is what the GPU sees.
        CHECK(service.RecordsSeenByGpu());
        CHECK(gpu.Reserved(kSparseB));
        CHECK(gpu.Translate(kSparseA + 4) == kFirstDevice + 4);
        CHECK(sink.Warnings() == 1);
        CHECK(lifecycle.Violations() == 0);
    }
}

TEST_CASE("session lifecycle: in the window a batch with no conflict applies whole; its releases are held and the "
          "records are what the GPU sees after the drain (10.35 c)",
          "[session-lifecycle]") {
    for (const bool native : {false, true}) {
        INFO((native ? "NativeRemap" : "Remap"));
        SessionLifecycle lifecycle;
        ScopedSink sink{lifecycle};
        Ledger ledger;
        ModelGpuVa::Owners owners;
        ModelGpuVa gpu{lifecycle, owners, ledger};
        ModelRemapService service{gpu};
        PrepareSparse(gpu, service, native);
        const std::size_t pins = service.pins;
        REQUIRE(lifecycle.UnmapBodiesInFlight() == 0);
        REQUIRE(lifecycle.Begin());
        REQUIRE(lifecycle.Shutdown(
            [&] {
                REQUIRE(lifecycle.BeginUnmapDeferral());
                // Maps next to a release of the same batch, on either side, one in the other reservation, and a release
                // after a map of the same range (the drain runs it after the map: the right order).
                CHECK(service.Run(native, {{kSparseA, 2, 50},
                                           {kSparseA + 2, 2, 0},
                                           {kSparseA + 4, 2, 54},
                                           {kSparseB, 2, 60},
                                           {kSparseB + 4, 2, 62},
                                           {kSparseB + 4, 2, 0}}));
                CHECK(service.pins == pins + 4);
                CHECK(gpu.Translate(kSparseA) == 50);
                CHECK(gpu.Translate(kSparseA + 4) == 54);
                CHECK(gpu.Translate(kSparseB) == 60);
                // The releases are held: the GPU sees the old pages until the drain.
                CHECK(gpu.deferred.Pending() == 2);
                CHECK(gpu.Translate(kSparseA + 2) == kFirstDevice + 2);
                CHECK(gpu.Translate(kSparseB + 4) == 62);
            },
            [] {}, [] {},
            [&] {
                lifecycle.EndUnmapDeferral();
                CHECK(ModelGpuVa::DrainDeferredUnmaps(owners) == 2);
            }));
        CHECK(service.RecordsSeenByGpu());
        CHECK(gpu.Reserved(kSparseA + 2));
        CHECK(gpu.Reserved(kSparseB + 4));
        CHECK(lifecycle.Discards(SessionDiscard::RefusedRemaps) == 0);
        CHECK(sink.Warnings() == 0);
        CHECK(lifecycle.Violations() == 0);
    }
}

TEST_CASE("session lifecycle: outside the window a batch that releases a range and maps it again applies at once "
          "(10.35 d)",
          "[session-lifecycle]") {
    for (const bool native : {false, true}) {
        INFO((native ? "NativeRemap" : "Remap"));
        SessionLifecycle lifecycle;
        ScopedSink sink{lifecycle};
        Ledger ledger;
        ModelGpuVa::Owners owners;
        ModelGpuVa gpu{lifecycle, owners, ledger};
        ModelRemapService service{gpu};
        REQUIRE(lifecycle.Begin());
        PrepareSparse(gpu, service, native);
        const std::size_t pins = service.pins;
        CHECK(service.Run(native, {{kSparseA, 4, 0}, {kSparseA, 4, 50}, {kSparseB, 2, 0}}));
        CHECK(service.pins == pins + 1);
        CHECK(gpu.deferred.Pending() == 0);
        CHECK(gpu.Translate(kSparseA) == 50);
        CHECK(gpu.Reserved(kSparseB));
        CHECK(service.RecordsSeenByGpu());
        CHECK(lifecycle.Discards(SessionDiscard::RefusedRemaps) == 0);
        CHECK(sink.Warnings() == 0);
        CHECK(lifecycle.Violations() == 0);
    }
}

TEST_CASE("session lifecycle: a map request is counted in flight while its guard lives; after the shutdown began no guard "
          "engages, and the end of the window opens the gate again (10.38 a)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    REQUIRE(lifecycle.Begin());
    CHECK_FALSE(lifecycle.IsBlockingMapRequests());
    {
        VideoCommon::MapRequestGuard outer = lifecycle.EnterMapRequest();
        REQUIRE(outer);
        // Moved, as the guard returned by value: still one count.
        const VideoCommon::MapRequestGuard moved{std::move(outer)};
        CHECK_FALSE(outer);
        CHECK(moved);
        CHECK(lifecycle.MapRequestsInFlight() == 1);
        // The unmap side is untouched by a map request.
        CHECK(lifecycle.UnmapBodiesInFlight() == 0);
    }
    REQUIRE(lifecycle.MapRequestsInFlight() == 0);
    REQUIRE(lifecycle.Shutdown(
        [&] {
            REQUIRE(lifecycle.BeginUnmapDeferral());
            CHECK(lifecycle.IsBlockingMapRequests());
            CHECK(lifecycle.IsDeferringUnmaps());
            // Refused entries leave no count behind (a left one would hold the next shutdown forever).
            const VideoCommon::MapRequestGuard refused = lifecycle.EnterMapRequest();
            CHECK_FALSE(refused);
            CHECK(lifecycle.MapRequestsInFlight() == 0);
        },
        [] {}, [] {},
        [&] {
            lifecycle.EndUnmapDeferral();
            CHECK_FALSE(lifecycle.IsBlockingMapRequests());
            CHECK_FALSE(lifecycle.IsDeferringUnmaps());
        }));
    CHECK(lifecycle.Violations() == 0);
    // After Stopped, Reset takes the session back to Idle with the gate open.
    REQUIRE(lifecycle.Reset());
    const VideoCommon::MapRequestGuard again = lifecycle.EnterMapRequest();
    CHECK(again);
    CHECK(lifecycle.MapRequestsInFlight() == 1);
}

TEST_CASE("session lifecycle: a window left open after phase 4 ends with its map gate, counted (10.38 b)",
          "[session-lifecycle]") {
    SessionLifecycle lifecycle;
    REQUIRE(lifecycle.Begin());
    REQUIRE(lifecycle.Shutdown([&] { REQUIRE(lifecycle.BeginUnmapDeferral()); }, [] {}, [] {}, [] {}));
    // The drain never called EndUnmapDeferral: ended by the shutdown itself, with a violation, and neither flag is left on.
    CHECK(lifecycle.Violations() == 1);
    CHECK_FALSE(lifecycle.IsDeferringUnmaps());
    CHECK_FALSE(lifecycle.IsBlockingMapRequests());
    REQUIRE(lifecycle.Reset());
    CHECK_FALSE(lifecycle.IsBlockingMapRequests());
    CHECK(lifecycle.EnterMapRequest());
}

TEST_CASE("session lifecycle: a request that began before the shutdown runs whole under the normal rule; the window opens "
          "after it ends, and a request that arrives meanwhile is refused with nothing touched (10.38 c, TSan)",
          "[session-lifecycle]") {
    for (const bool native : {false, true}) {
        INFO((native ? "NativeRemap" : "Remap"));
        // On the heap: a thread stuck in a wait that never ends is detached with its state, never destroyed under it.
        struct State {
            SessionLifecycle lifecycle;
            ScopedSink sink{lifecycle};
            Ledger ledger;
            ModelGpuVa::Owners owners;
            ModelGpuVa gpu{lifecycle, owners, ledger};
            ModelRemapService service{gpu};
            std::promise<void> entered;
            std::promise<void> release;
            std::shared_future<void> released{release.get_future().share()};
            std::atomic<bool> begin_returned{false};
            std::atomic<bool> stopped{false};
            std::atomic<bool> a_done{false};
            std::atomic<bool> hooked{false};
            std::atomic<int> a_outcome{-1};
        };
        const auto state = std::make_shared<State>();
        SessionLifecycle& lifecycle = state->lifecycle;
        ModelGpuVa& gpu = state->gpu;
        ModelRemapService& service = state->service;
        PrepareSparse(gpu, service, native);
        const std::size_t pins = service.pins;
        std::future<void> entered = state->entered.get_future();
        REQUIRE(lifecycle.Begin());
        // The decisive point of 10.36: validated under the closed window, stopped before the first change.
        service.after_validation = [s = state.get()] {
            if (s->hooked.exchange(true)) {
                return; // only the request under test stops here
            }
            s->entered.set_value();
            s->released.wait();
        };
        bool released = false;
        std::thread request_a;
        std::thread control;
        struct Cleanup {
            State& state;
            bool& released;
            std::thread& request_a;
            std::thread& control;
            ~Cleanup() {
                if (!released) {
                    state.release.set_value();
                }
                if (request_a.joinable()) {
                    request_a.join();
                }
                if (control.joinable()) {
                    if (state.stopped.load()) {
                        control.join();
                    } else {
                        control.detach();
                    }
                }
            }
        } cleanup{*state, released, request_a, control};
        // Thread A: a batch that returns a range to sparse and maps the same range again.
        request_a = std::thread([s = state, native] {
            const auto outcome = s->service.Guarded(s->lifecycle, native, {{kSparseA, 4, 0}, {kSparseA, 4, 50}});
            s->a_outcome.store(static_cast<int>(outcome));
            s->a_done.store(true);
        });
        REQUIRE(entered.wait_for(kBound) == std::future_status::ready);
        CHECK(lifecycle.MapRequestsInFlight() == 1);
        // Thread B: the shutdown's first step.
        control = std::thread([s = state] {
            s->lifecycle.Shutdown(
                [&] {
                    s->lifecycle.BeginUnmapDeferral();
                    s->begin_returned.store(true);
                },
                [] {}, [] {},
                [&] {
                    s->lifecycle.EndUnmapDeferral();
                    ModelGpuVa::DrainDeferredUnmaps(s->owners);
                });
            s->stopped.store(true);
        });
        REQUIRE(WaitUntil([&] { return lifecycle.IsBlockingMapRequests(); }));
        // B waits for A with the window still closed.
        CHECK_FALSE(WaitUntil([&] { return state->begin_returned.load(); }, 100ms));
        CHECK_FALSE(lifecycle.IsDeferringUnmaps());
        CHECK(lifecycle.State() == SessionState::StoppingProducers);
        // Thread C (this one): a new batch is refused at once, nothing mapped, pinned, held or recorded.
        const auto records = service.records;
        CHECK(service.Guarded(lifecycle, native, {{kSparseB, 2, 56}}) == ModelRemapService::Outcome::Busy);
        CHECK(service.pins == pins);
        CHECK(gpu.Reserved(kSparseB));
        CHECK(gpu.deferred.Pending() == 0);
        CHECK(service.records == records);
        CHECK(lifecycle.Discards(SessionDiscard::RefusedRemaps) == 1);
        CHECK(lifecycle.MapRequestsInFlight() == 1);
        CHECK_FALSE(state->a_done.load());
        // A goes on and applies its whole batch under the normal rule: the release ran, then the map.
        state->release.set_value();
        released = true;
        request_a.join();
        CHECK(state->a_outcome.load() == static_cast<int>(ModelRemapService::Outcome::Success));
        CHECK(gpu.deferred.Pending() == 0);
        CHECK(gpu.Translate(kSparseA) == 50);
        CHECK(gpu.Translate(kSparseA + 3) == 53);
        CHECK(gpu.Translate(kSparseA + 4) == kFirstDevice + 4);
        CHECK(service.RecordsSeenByGpu());
        // Only now does B go on and open the window.
        REQUIRE(WaitUntil([&] { return state->stopped.load(); }));
        control.join();
        CHECK(state->begin_returned.load());
        CHECK(lifecycle.MapRequestsInFlight() == 0);
        CHECK_FALSE(lifecycle.IsBlockingMapRequests());
        CHECK(service.RecordsSeenByGpu());
        CHECK(lifecycle.Discards(SessionDiscard::RefusedRemaps) == 1);
        CHECK(state->sink.Warnings() == 1);
        CHECK(lifecycle.Violations() == 0);
    }
}

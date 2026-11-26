// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.7.4 (E1 part A): video_core/session_lifecycle.h (the four shutdown phases, the hooks'
// registry and its violations) and the SyncpointManager steps of the shutdown (CancelWaits, ClearPendingActions,
// FlushHostActions), with the real manager (video_core/host1x/syncpoint_manager.cpp). Run by tools/frame-stats-harness
// (-O2, TSan, ASan+UBSan) and its session-lifecycle-mutants.py. A wait that does not end fails by assertion after a
// bound; its thread is detached with its state on the heap, never destroyed under it.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "common/bounded_threadsafe_queue.h"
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
          "fences=3 ring=7 pipeline_tasks=4 front_queue=5 owner_fallbacks=0 violations=0");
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

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// docs/critical-path-study.md 10.7.2 (E1 part A): the emulation session's lifecycle with one owner and four shutdown
// phases, and the registry of the hooks the rasterizer arms for the GPU threads. Before it, each thread was stopped by
// whoever destroyed its owner, in member order: the renderer was torn down while channels, shader_notify and the
// Vulkan worker could still be reached (32.209), and the hooks were loose globals disarmed in a destructor.
//
// States only move forward: Idle -> Running -> StoppingProducers (phase 1) -> StoppingFrontBack (phase 2) ->
// StoppingRenderFences (phase 3) -> DrainingWorker (phase 4) -> Stopped; Reset() takes Stopped back to Idle at the start
// of the next session. Shutdown() runs on the control thread and is idempotent: from Stopped it does nothing; from Idle
// (a Load that failed before Begin) it runs the four phases, which tolerate missing parts.
//
// Nothing fails in silence (AGENTS.md 5.1): a registration outside Idle/Running, a disarm outside its phase, a Reset
// outside Idle/Stopped, a re-entered Shutdown and a hook still armed after its phase are counted in `violations` and sent to
// the sink as errors ("[SessionLifecycle] ..."); the per-phase times and the discards are in Summary().
//
// The hooks keep the hot-path cost of the loose globals they replace: one acquire load of a function pointer from a
// constant-initialised global (no guard, no mutex, no allocation), and one relaxed load of its context when armed.
//
// Pure (standard library only: no log, no Vulkan); the tests are src/tests/video_core/session_lifecycle.cpp, built by
// tools/frame-stats-harness with ThreadSanitizer among others.

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace VideoCommon {

namespace RenderPages {
class Marks;
} // namespace RenderPages

/// docs/critical-path-study.md 10.140 (U1): the session's page ledger, defined in video_core/page_ledger.h (which includes
/// this header).
class PageLedger;

namespace RenderThread {
/// Defined in video_core/render_thread.h.
enum class CarriedFlush : std::uint8_t;
} // namespace RenderThread

enum class SessionState : std::uint8_t {
    Idle,
    Running,
    StoppingProducers,
    StoppingFrontBack,
    StoppingRenderFences,
    DrainingWorker,
    Stopped,
};

[[nodiscard]] constexpr const char* SessionStateName(SessionState state) noexcept {
    switch (state) {
    case SessionState::Idle:
        return "Idle";
    case SessionState::Running:
        return "Running";
    case SessionState::StoppingProducers:
        return "StoppingProducers";
    case SessionState::StoppingFrontBack:
        return "StoppingFrontBack";
    case SessionState::StoppingRenderFences:
        return "StoppingRenderFences";
    case SessionState::DrainingWorker:
        return "DrainingWorker";
    case SessionState::Stopped:
        return "Stopped";
    }
    return "Unknown";
}

/// What was left behind by a stopped consumer and dropped without running (counted, printed when > 0).
enum class SessionDiscard : std::uint8_t {
    Syncpoints,    ///< syncpoint actions still registered after the producers stopped (ClearPendingActions)
    Fences,        ///< fences still queued when the fence thread was joined (FenceManager::Stop)
    Ring,          ///< ring words the back thread had not run when it was joined (GpuSplit::Stop)
    PipelineTasks, ///< pipeline worker tasks queued but not started when the workers stopped
    FrontQueue,    ///< commands the GPU thread accepted and never ran when its loop ended (DropUnrunCommands)
    DeferredUnmaps, ///< unmap/free requests held from phase 1 to the drain after phase 4 (10.19; run then, not dropped)
    DroppedUnmaps,  ///< held requests whose owner was destroyed before the drain (they go with its tables)
    NullAccesses,   ///< GPU VA reads/writes that found no host page while the window was open (10.23; zeroed/skipped)
    RefusedRemaps,  ///< maps/reservations refused in the window: they overlapped a held request (10.32; not done)
    Count,
};

/// Phase 2 (E1-A-B4, docs/critical-path-study.md 10.12): what the GPU thread leaves when its loop ends on the stop request:
/// every command still in its queue, plus the one it took (`taken_not_run`) and left before running it. Pops the queue
/// empty through `scratch`; the commands are dropped (a blocked pusher's wait ends on the same stop token). Runs once, at
/// the end of the loop: nothing on the command path.
template <class Queue, class Item>
[[nodiscard]] std::uint64_t DropUnrunCommands(Queue& queue, Item& scratch, bool taken_not_run) {
    std::uint64_t dropped = taken_not_run ? 1 : 0;
    while (queue.TryPop(scratch)) {
        ++dropped;
    }
    return dropped;
}

inline constexpr std::size_t kSessionPhases = 4;

template <class Function>
struct SessionHook {
    std::atomic<Function*> function{};
    std::atomic<void*> context{};

    [[nodiscard]] bool Armed() const noexcept {
        return function.load(std::memory_order_acquire) != nullptr;
    }
};

/// The hooks of a session. Read lock-free by their callers; written only through SessionLifecycle.
struct SessionHooks {
    /// Front and back (cleared in phase 2): the thread that runs the GPU methods changes (RenderThread::TakeDrawThread).
    SessionHook<void(void*)> draw_thread;
    /// E's stream writes, before the memory manager writes (RenderPages::NoteStreamWrite).
    SessionHook<void(void*, void*, std::uint64_t, std::uint64_t)> stream_write;
    /// E's stream writes with an already-translated single-page device address (RenderPages::NoteStreamWriteDevice).
    SessionHook<void(void*, void*, std::uint64_t, std::uint64_t, std::uint64_t)> stream_write_device;
    /// The front's drain waits for R (RenderThread::WaitForRenderAtDrain).
    SessionHook<bool(void*)> front_drain;
    /// The back flushes E's carried operations (RenderThread::FlushCarriedOnBack).
    SessionHook<void(void*, RenderThread::CarriedFlush)> flush_carried;
    /// Render (cleared in phase 3, after R is joined): the marks R's image registrations read (RenderPages::ImageRegistered).
    std::atomic<RenderPages::Marks*> render_pages{};
};

class SessionLifecycle;

/// docs/critical-path-study.md 10.23 item 3: an unmap body running at once (SessionLifecycle::EnterUnmapBody). While it
/// is engaged the body counts as in flight and BeginUnmapDeferral waits for it; it leaves when destroyed. Disengaged:
/// the window was open and the caller holds the request instead.
class UnmapBody {
public:
    UnmapBody() noexcept = default;
    explicit UnmapBody(SessionLifecycle* lifecycle_) noexcept : lifecycle{lifecycle_} {}
    UnmapBody(UnmapBody&& other) noexcept : lifecycle{other.lifecycle} {
        other.lifecycle = nullptr;
    }
    UnmapBody& operator=(UnmapBody&&) = delete;
    UnmapBody(const UnmapBody&) = delete;
    UnmapBody& operator=(const UnmapBody&) = delete;
    inline ~UnmapBody();

    [[nodiscard]] explicit operator bool() const noexcept {
        return lifecycle != nullptr;
    }

private:
    SessionLifecycle* lifecycle{};
};

/// docs/critical-path-study.md 10.38: a map or remap request running at once (SessionLifecycle::EnterMapRequest). While
/// it is engaged the request counts as in flight and BeginUnmapDeferral waits for it before it opens the window, so the
/// request runs whole under the normal rule; it leaves when destroyed. Disengaged: the shutdown began and the caller
/// refuses the request (nothing was touched).
class MapRequestGuard {
public:
    MapRequestGuard() noexcept = default;
    explicit MapRequestGuard(SessionLifecycle* lifecycle_) noexcept : lifecycle{lifecycle_} {}
    MapRequestGuard(MapRequestGuard&& other) noexcept : lifecycle{other.lifecycle} {
        other.lifecycle = nullptr;
    }
    MapRequestGuard& operator=(MapRequestGuard&&) = delete;
    MapRequestGuard(const MapRequestGuard&) = delete;
    MapRequestGuard& operator=(const MapRequestGuard&) = delete;
    inline ~MapRequestGuard();

    [[nodiscard]] explicit operator bool() const noexcept {
        return lifecycle != nullptr;
    }

private:
    SessionLifecycle* lifecycle{};
};

class SessionLifecycle {
public:
    enum class Level : std::uint8_t { Warning, Error };
    using Sink = void (*)(Level level, const char* text);
    using Clock = std::uint64_t (*)();

    constexpr SessionLifecycle() = default;
    SessionLifecycle(const SessionLifecycle&) = delete;
    SessionLifecycle& operator=(const SessionLifecycle&) = delete;

    /// The process's lifecycle (the one the emulator drives and the hooks' callers read).
    [[nodiscard]] static SessionLifecycle& Current() noexcept;

    [[nodiscard]] SessionHooks& Hooks() noexcept {
        return hooks;
    }
    [[nodiscard]] const SessionHooks& Hooks() const noexcept {
        return hooks;
    }

    /// Where errors and warnings go (the emulator's log); without one they are only counted.
    void SetSink(Sink sink_) noexcept {
        sink.store(sink_, std::memory_order_release);
    }
    /// docs/critical-path-study.md 10.140 (U1): the page ledger this lifecycle begins at every accepted Reset, and how
    /// (PageLedger::BeginSession; this header cannot see the class). Without one, Reset begins nothing (the tests).
    void SetPageLedger(PageLedger* ledger_, void (*begin)(PageLedger&)) noexcept {
        page_ledger_begin.store(begin, std::memory_order_relaxed);
        page_ledger.store(ledger_, std::memory_order_release);
    }

    /// Nanoseconds for the phase times; null restores the steady clock.
    void SetClock(Clock clock_) noexcept {
        clock.store(clock_, std::memory_order_release);
    }

    [[nodiscard]] SessionState State() const noexcept {
        return state.load(std::memory_order_acquire);
    }

    // ---- Control thread -------------------------------------------------------------------------------------------

    /// Start of a session (Load): Stopped or Idle -> Idle, with the per-session counts cleared. Elsewhere: a violation.
    bool Reset() {
        const SessionState current = State();
        if (current != SessionState::Idle && current != SessionState::Stopped) {
            Violation("Reset from %s (only from Idle or Stopped): the state is left as it is", SessionStateName(current));
            return false;
        }
        if (AnyArmed()) {
            Violation("Reset with hooks still armed: disarmed now");
            DisarmFrontBack();
            DisarmRender();
        }
        phase_ns = {};
        for (auto& discard : discards) {
            discard.store(0, std::memory_order_relaxed);
        }
        violations.store(0, std::memory_order_relaxed);
        owner_fallbacks.store(0, std::memory_order_relaxed);
        repeated_shutdowns = 0;
        started_from = SessionState::Idle;
        defer_unmaps.store(false, std::memory_order_release);
        block_map_requests.store(false, std::memory_order_release);
        in_flight_map_requests.store(0, std::memory_order_relaxed);
        owner.store(nullptr, std::memory_order_relaxed);
        // U1: the one begin of the ledger's parts, here because nothing of the session exists yet (the previous one ran
        // its four phases, or none was built). A refused Reset begins nothing: the running session's threads still write
        // the parts, and each part's creator clears it as before (PageLedger::CreatorClears).
        if (PageLedger* const ledger = page_ledger.load(std::memory_order_acquire); ledger != nullptr) {
            if (const auto begin = page_ledger_begin.load(std::memory_order_relaxed); begin != nullptr) {
                begin(*ledger);
            }
        }
        state.store(SessionState::Idle, std::memory_order_release);
        return true;
    }

    /// The session's game is loaded: Idle -> Running.
    bool Begin() {
        const SessionState current = State();
        if (current != SessionState::Idle) {
            Violation("Begin from %s (only from Idle)", SessionStateName(current));
            return false;
        }
        state.store(SessionState::Running, std::memory_order_release);
        return true;
    }

    /// The four phases, in order (docs/critical-path-study.md 10.7.2), each timed. Returns false when it ran none: from
    /// Stopped (repeated, counted) or re-entered from a phase (a violation).
    template <class StopProducers, class StopFrontBack, class StopRenderFences, class DrainWorker>
    bool Shutdown(StopProducers&& stop_producers, StopFrontBack&& stop_front_back, StopRenderFences&& stop_render_fences,
                  DrainWorker&& drain_worker) {
        const SessionState current = State();
        if (current == SessionState::Stopped) {
            ++repeated_shutdowns;
            return false;
        }
        if (current != SessionState::Idle && current != SessionState::Running) {
            Violation("Shutdown re-entered during %s: ignored", SessionStateName(current));
            return false;
        }
        started_from = current;
        RunPhase(0, SessionState::StoppingProducers, stop_producers);
        RunPhase(1, SessionState::StoppingFrontBack, stop_front_back);
        if (FrontBackArmed()) {
            Violation("front/back hooks still armed after phase 2: disarmed now");
            DisarmFrontBack();
        }
        RunPhase(2, SessionState::StoppingRenderFences, stop_render_fences);
        if (hooks.render_pages.load(std::memory_order_acquire) != nullptr) {
            Violation("render hook still armed after phase 3: disarmed now");
            DisarmRender();
        }
        RunPhase(3, SessionState::DrainingWorker, drain_worker);
        if (IsDeferringUnmaps()) {
            Violation("unmap deferral still on after phase 4: ended now, its requests left queued");
            defer_unmaps.store(false, std::memory_order_release);
            block_map_requests.store(false, std::memory_order_release);
        }
        state.store(SessionState::Stopped, std::memory_order_release);
        return true;
    }

    // ---- Registration (control thread, while the renderer is built) -------------------------------------------------

    bool ArmDrawThread(void (*function)(void*), void* context, const void* by) {
        return Arm(hooks.draw_thread, function, context, by, "draw_thread");
    }
    bool ArmStreamWrite(void (*function)(void*, void*, std::uint64_t, std::uint64_t), void* context, const void* by) {
        return Arm(hooks.stream_write, function, context, by, "stream_write");
    }
    bool ArmStreamWriteDevice(void (*function)(void*, void*, std::uint64_t, std::uint64_t, std::uint64_t),
                              void* context, const void* by) {
        return Arm(hooks.stream_write_device, function, context, by, "stream_write_device");
    }
    bool ArmFrontDrain(bool (*function)(void*), void* context, const void* by) {
        return Arm(hooks.front_drain, function, context, by, "front_drain");
    }
    bool ArmFlushCarried(void (*function)(void*, RenderThread::CarriedFlush), void* context, const void* by) {
        return Arm(hooks.flush_carried, function, context, by, "flush_carried");
    }
    bool ArmRenderPages(RenderPages::Marks* marks, const void* by) {
        if (!MayRegister("render_pages")) {
            return false;
        }
        owner.store(by, std::memory_order_relaxed);
        hooks.render_pages.store(marks, std::memory_order_release);
        return true;
    }

    // ---- Disarm --------------------------------------------------------------------------------------------------

    /// Phase 2, after the front (GPU) and back (GPUBack) threads are joined: no caller of the four hooks is left.
    void ClearFrontBack() {
        if (State() != SessionState::StoppingFrontBack) {
            Violation("ClearFrontBack during %s (only in phase 2): disarmed anyway", SessionStateName(State()));
        }
        DisarmFrontBack();
    }

    /// Phase 3, after the render thread (GPURender) is joined: no image registration reads the marks.
    void ClearRender() {
        if (State() != SessionState::StoppingRenderFences) {
            Violation("ClearRender during %s (only in phase 3): disarmed anyway", SessionStateName(State()));
        }
        DisarmRender();
    }

    /// The owner's destructor, as a fallback (a constructor that failed, a renderer destroyed without the phases): disarms
    /// every hook it armed and warns, counted. Returns whether anything was armed.
    bool ClearIfOwner(const void* by) {
        if (by == nullptr || owner.load(std::memory_order_relaxed) != by || !AnyArmed()) {
            return false;
        }
        owner_fallbacks.fetch_add(1, std::memory_order_relaxed);
        Report(Level::Warning, "[SessionLifecycle] hooks disarmed by their owner's destructor during %s, not by the phases",
               SessionStateName(State()));
        DisarmFrontBack();
        DisarmRender();
        owner.store(nullptr, std::memory_order_relaxed);
        return true;
    }

    // ---- Unmap deferral (docs/critical-path-study.md 10.19 and 10.23, E1-A-B2) -----------------------------------
    //
    // From phase 1's entry to the drain after phase 4, the points where device and GPU VA mappings and their address
    // ranges go (Core::DeviceMemoryManager Unmap/Free/UnregisterProcess, Tegra::MemoryManager Unmap/MapSparse, the heap
    // mapper's Unmap, the GPU VA allocators' Free) queue the request instead of running it: a session closed by IPC, a
    // GpuMemoryRelease timer or vi's OnTerminate may drop a mapping, or free a range a later Map takes, that a GPFIFO
    // still being fetched reads until phase 2. The requests run, in order, once every GPU thread is gone.
    //
    // 10.23: a body that began before the window opened is waited for. Each entry point counts itself in flight before
    // it reads the window (EnterUnmapBody), and BeginUnmapDeferral publishes the window before it reads the count, all
    // sequentially consistent: either the entry sees the window and holds its request, or the beginning sees the entry
    // and waits until its body ends. No lost wake: the last body out notifies after the count reached zero, and the wait
    // compares the count itself (std::atomic wait: a condition variable has no constexpr constructor, and this object
    // is a constinit global).

    /// Phase 1's entry (control thread), before anything else of phase 1. Returns once no unmap body runs; from then on
    /// none starts until EndUnmapDeferral. Elsewhere: a violation, and the window stays as it was.
    bool BeginUnmapDeferral() {
        if (State() != SessionState::StoppingProducers) {
            Violation("BeginUnmapDeferral during %s (only at phase 1's entry): refused", SessionStateName(State()));
            return false;
        }
        // 10.38 step 1: no new map request starts, and the ones accepted finish under the normal rule (the window is
        // still closed). Step 2, only after that: the window opens, so no request ever changes rule in the middle.
        block_map_requests.store(true, std::memory_order_seq_cst);
        for (std::uint32_t running = in_flight_map_requests.load(std::memory_order_seq_cst); running != 0;
             running = in_flight_map_requests.load(std::memory_order_seq_cst)) {
            in_flight_map_requests.wait(running, std::memory_order_seq_cst);
        }
        defer_unmaps.store(true, std::memory_order_seq_cst);
        for (std::uint32_t running = in_flight_unmaps.load(std::memory_order_seq_cst); running != 0;
             running = in_flight_unmaps.load(std::memory_order_seq_cst)) {
            in_flight_unmaps.wait(running, std::memory_order_seq_cst);
        }
        return true;
    }

    /// At an unmap entry point (any thread): engaged when the caller runs the body now (counted in flight until the
    /// result is destroyed); disengaged when the window is open and the caller must hold the request.
    [[nodiscard]] UnmapBody EnterUnmapBody() noexcept {
        in_flight_unmaps.fetch_add(1, std::memory_order_seq_cst);
        if (defer_unmaps.load(std::memory_order_seq_cst)) {
            LeaveUnmapBody();
            return UnmapBody{};
        }
        return UnmapBody{this};
    }

    /// An unmap body's end (UnmapBody's destructor): wakes BeginUnmapDeferral when it was the last one in flight.
    void LeaveUnmapBody() noexcept {
        if (in_flight_unmaps.fetch_sub(1, std::memory_order_seq_cst) == 1 &&
            defer_unmaps.load(std::memory_order_seq_cst)) {
            in_flight_unmaps.notify_all();
        }
    }

    /// 10.38, at a map or remap entry point (any thread), before it touches anything: engaged when the request runs
    /// whole under the normal rule (counted in flight until the result is destroyed); disengaged once the shutdown
    /// began, and the caller refuses the request (NvResult::Busy). Same protocol as EnterUnmapBody.
    [[nodiscard]] MapRequestGuard EnterMapRequest() noexcept {
        in_flight_map_requests.fetch_add(1, std::memory_order_seq_cst);
        if (block_map_requests.load(std::memory_order_seq_cst)) {
            LeaveMapRequest();
            return MapRequestGuard{};
        }
        return MapRequestGuard{this};
    }

    /// A map request's end (MapRequestGuard's destructor): wakes BeginUnmapDeferral when it was the last one in flight.
    void LeaveMapRequest() noexcept {
        if (in_flight_map_requests.fetch_sub(1, std::memory_order_seq_cst) == 1 &&
            block_map_requests.load(std::memory_order_seq_cst)) {
            in_flight_map_requests.notify_all();
        }
    }

    [[nodiscard]] std::uint32_t MapRequestsInFlight() const noexcept {
        return in_flight_map_requests.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool IsBlockingMapRequests() const noexcept {
        return block_map_requests.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::uint32_t UnmapBodiesInFlight() const noexcept {
        return in_flight_unmaps.load(std::memory_order_acquire);
    }

    /// 10.23 item 3, the second guard: a GPU VA read (Tegra::MemoryManager::ReadBlockImpl) whose device page has no host
    /// pointer, called on that [[unlikely]] null branch only. With the window open (an unmap that ran just before it
    /// opened), the bytes read as zero and the access is counted. Outside it, false: the caller does what it did before.
    [[nodiscard]] bool AbsorbNullRead(void* dest, std::size_t size) noexcept {
        if (!IsDeferringUnmaps()) {
            return false;
        }
        std::memset(dest, 0, size);
        NoteDiscards(SessionDiscard::NullAccesses, 1);
        return true;
    }

    /// The same for a write (WriteBlockImpl): the caller skips the bytes; counted. False outside the window.
    [[nodiscard]] bool AbsorbNullWrite() noexcept {
        if (!IsDeferringUnmaps()) {
            return false;
        }
        NoteDiscards(SessionDiscard::NullAccesses, 1);
        return true;
    }

    /// docs/critical-path-study.md 10.32 (closes 10.26): a map or reservation refused in the window because its range
    /// overlaps a held request of the same owner (Core::DeferredUnmapQueue::RefuseOverlap). Accepted, the held release
    /// would erase it at the drain, or the memory behind an address accepted GPU work still reads would change; the
    /// window only has live services until StopServiceThreads and the guest is terminating, so refusing loses nothing.
    /// Counted; warned on the 1st, 2nd, 4th, 8th... refusal of the session (rate-limited, never silent).
    void NoteRefusedRemap(const char* where, std::uint64_t address, std::uint64_t size) {
        const std::uint64_t count =
            discards[static_cast<std::size_t>(SessionDiscard::RefusedRemaps)].fetch_add(1, std::memory_order_relaxed) + 1;
        if ((count & (count - 1)) == 0) {
            Report(Level::Warning,
                   "[SessionLifecycle] %s refused during the shutdown: [%#llx, +%#llx) overlaps a held unmap "
                   "(refused_remaps=%llu)",
                   where, static_cast<unsigned long long>(address), static_cast<unsigned long long>(size),
                   static_cast<unsigned long long>(count));
        }
    }

    /// Phase 4, after the worker drained and before the drain of the queues (control thread). Out of phase 4: a
    /// violation, and the window ends anyway (the old behaviour: unmaps run at once).
    void EndUnmapDeferral() {
        if (State() != SessionState::DrainingWorker) {
            Violation("EndUnmapDeferral during %s (only in phase 4): ended anyway", SessionStateName(State()));
        }
        defer_unmaps.store(false, std::memory_order_release);
        block_map_requests.store(false, std::memory_order_release);
    }

    /// Read at each unmap entry point (any thread): one acquire load, false outside the shutdown.
    [[nodiscard]] bool IsDeferringUnmaps() const noexcept {
        return defer_unmaps.load(std::memory_order_acquire);
    }

    // ---- Counts (any thread) ---------------------------------------------------------------------------------------

    void NoteDiscards(SessionDiscard kind, std::uint64_t count) noexcept {
        if (count != 0) {
            discards[static_cast<std::size_t>(kind)].fetch_add(count, std::memory_order_relaxed);
        }
    }

    [[nodiscard]] std::uint64_t Discards(SessionDiscard kind) const noexcept {
        return discards[static_cast<std::size_t>(kind)].load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t Violations() const noexcept {
        return violations.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t OwnerFallbacks() const noexcept {
        return owner_fallbacks.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t RepeatedShutdowns() const noexcept {
        return repeated_shutdowns;
    }
    /// Nanoseconds the phase took in the last Shutdown (0 before).
    [[nodiscard]] std::uint64_t PhaseNs(std::size_t phase) const noexcept {
        return phase < kSessionPhases ? phase_ns[phase] : 0;
    }
    [[nodiscard]] SessionState StartedFrom() const noexcept {
        return started_from;
    }

    /// The line logged at the end of a shutdown.
    [[nodiscard]] std::string Summary() const {
        char text[512];
        std::snprintf(text, sizeof(text),
                      "[SessionLifecycle] state=%s from=%s phase_ms=%.3f/%.3f/%.3f/%.3f discards syncpoints=%llu "
                      "fences=%llu ring=%llu pipeline_tasks=%llu front_queue=%llu deferred_unmaps=%llu dropped_unmaps=%llu "
                      "null_accesses=%llu refused_remaps=%llu owner_fallbacks=%llu violations=%llu",
                      SessionStateName(State()), SessionStateName(started_from), Ms(phase_ns[0]), Ms(phase_ns[1]),
                      Ms(phase_ns[2]), Ms(phase_ns[3]),
                      static_cast<unsigned long long>(Discards(SessionDiscard::Syncpoints)),
                      static_cast<unsigned long long>(Discards(SessionDiscard::Fences)),
                      static_cast<unsigned long long>(Discards(SessionDiscard::Ring)),
                      static_cast<unsigned long long>(Discards(SessionDiscard::PipelineTasks)),
                      static_cast<unsigned long long>(Discards(SessionDiscard::FrontQueue)),
                      static_cast<unsigned long long>(Discards(SessionDiscard::DeferredUnmaps)),
                      static_cast<unsigned long long>(Discards(SessionDiscard::DroppedUnmaps)),
                      static_cast<unsigned long long>(Discards(SessionDiscard::NullAccesses)),
                      static_cast<unsigned long long>(Discards(SessionDiscard::RefusedRemaps)),
                      static_cast<unsigned long long>(OwnerFallbacks()),
                      static_cast<unsigned long long>(Violations()));
        return text;
    }

private:
    static double Ms(std::uint64_t ns) noexcept {
        return static_cast<double>(ns) / 1e6;
    }

    std::uint64_t Now() const {
        if (const Clock now = clock.load(std::memory_order_acquire); now != nullptr) {
            return now();
        }
        return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                              std::chrono::steady_clock::now().time_since_epoch())
                                              .count());
    }

    template <class Phase>
    void RunPhase(std::size_t index, SessionState phase_state, Phase& phase) {
        state.store(phase_state, std::memory_order_release);
        const std::uint64_t start = Now();
        phase();
        phase_ns[index] = Now() - start;
    }

    template <class... Args>
    void Report(Level level, const char* format, Args... args) const {
        if (const Sink to = sink.load(std::memory_order_acquire); to != nullptr) {
            char text[256];
            if constexpr (sizeof...(Args) == 0) {
                std::snprintf(text, sizeof(text), "%s", format);
            } else {
                std::snprintf(text, sizeof(text), format, args...);
            }
            to(level, text);
        }
    }

    template <class... Args>
    void Violation(const char* format, Args... args) {
        violations.fetch_add(1, std::memory_order_relaxed);
        char prefixed[256];
        std::snprintf(prefixed, sizeof(prefixed), "[SessionLifecycle] %s", format);
        Report(Level::Error, prefixed, args...);
    }

    bool MayRegister(const char* name) {
        const SessionState current = State();
        if (current != SessionState::Idle && current != SessionState::Running) {
            Violation("hook %s registered during %s (only in Idle or Running): refused", name,
                      SessionStateName(current));
            return false;
        }
        return true;
    }

    template <class Function>
    bool Arm(SessionHook<Function>& hook, Function* function, void* context, const void* by, const char* name) {
        if (!MayRegister(name)) {
            return false;
        }
        owner.store(by, std::memory_order_relaxed);
        // The context first: a caller that sees the function (acquire) sees its context.
        hook.context.store(context, std::memory_order_relaxed);
        hook.function.store(function, std::memory_order_release);
        return true;
    }

    [[nodiscard]] bool FrontBackArmed() const noexcept {
        return hooks.draw_thread.Armed() || hooks.stream_write.Armed() || hooks.stream_write_device.Armed() ||
               hooks.front_drain.Armed() || hooks.flush_carried.Armed();
    }
    [[nodiscard]] bool AnyArmed() const noexcept {
        return FrontBackArmed() || hooks.render_pages.load(std::memory_order_acquire) != nullptr;
    }

    void DisarmFrontBack() noexcept {
        hooks.draw_thread.function.store(nullptr, std::memory_order_release);
        hooks.stream_write.function.store(nullptr, std::memory_order_release);
        hooks.stream_write_device.function.store(nullptr, std::memory_order_release);
        hooks.front_drain.function.store(nullptr, std::memory_order_release);
        hooks.flush_carried.function.store(nullptr, std::memory_order_release);
    }
    void DisarmRender() noexcept {
        hooks.render_pages.store(nullptr, std::memory_order_release);
    }

    SessionHooks hooks{};
    std::atomic<SessionState> state{SessionState::Idle};
    std::atomic<Sink> sink{};
    std::atomic<Clock> clock{};
    std::atomic<const void*> owner{};
    std::atomic<PageLedger*> page_ledger{};
    std::atomic<void (*)(PageLedger&)> page_ledger_begin{};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(SessionDiscard::Count)> discards{};
    std::atomic<std::uint64_t> violations{};
    std::atomic<std::uint64_t> owner_fallbacks{};
    std::atomic<bool> defer_unmaps{};
    std::atomic<std::uint32_t> in_flight_unmaps{};
    // 10.38: the first step of the barrier, ahead of defer_unmaps.
    std::atomic<bool> block_map_requests{};
    std::atomic<std::uint32_t> in_flight_map_requests{};
    // Control thread only.
    std::array<std::uint64_t, kSessionPhases> phase_ns{};
    std::uint64_t repeated_shutdowns{};
    SessionState started_from{SessionState::Idle};
};

/// Constant-initialised: the hooks' callers read it with no guard.
inline constinit SessionLifecycle session_lifecycle{};

inline SessionLifecycle& SessionLifecycle::Current() noexcept {
    return session_lifecycle;
}

inline MapRequestGuard::~MapRequestGuard() {
    if (lifecycle != nullptr) {
        lifecycle->LeaveMapRequest();
    }
}

inline UnmapBody::~UnmapBody() {
    if (lifecycle != nullptr) {
        lifecycle->LeaveUnmapBody();
    }
}

} // namespace VideoCommon

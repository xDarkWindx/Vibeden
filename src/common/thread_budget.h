// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>

#if defined(_M_X64) || defined(__x86_64__)
#ifdef _MSC_VER
#include <intrin.h>
#else
#include <x86intrin.h>
#endif
#define COMMON_THREAD_BUDGET_TSC 1
#endif

// How busy each thread that sets the frame rate is, for the performance overlay's thread rows. Own port of
// xDarkWindx/xFritchx c36d853 (src/common/frame_budget.{h,cpp}); what differs:
//  - The spin is not work. Our GPU threads spin in Pause while they wait (a profile showed the back spinning ~3.2 ms per
//    frame and the render thread ~10 of its ~21 ms of CPU, docs/draw-path-plan.md 32.162), so CPU time alone would call
//    them twice as busy as they are. Each registered thread also adds up the time it spun waiting, stamped only at the
//    edges of its wait loops (SpinBegin when the spin starts, SpinEnd when it ends or the thread goes to sleep; nothing per
//    work item) and only while the overlay asks (Wanted). The overlay shows work = CPU - spin, and the spin beside it.
//  - A thread that ends is dropped by a thread-local guard on its way out, so a slot never keeps a dead thread's handle
//    and a thread of the next game starts a fresh baseline (Fritchii polls the handle; on Linux a dead thread's clock id
//    can name a new thread that reused its id).
//  - No GPU timestamps (that needs the scheduler: not done here), no process CPU share.
//  - Two readers, each with its own baselines (Reader): the overlay (Take()) and the statistics report's "Threads:" line
//    (docs/back-thread-split-plan.md 3.38, Take(Reader&) every 4 s), so neither moves the other's window. The spin edges
//    run while either asks (SetWanted from the overlay, SetReportWanted from the statistics).
//
// Interference (AGENTS.md 5.9 and 5.10). Never free:
//  - Always: RegisterThread at each thread start (a mutex, and on Windows one DuplicateHandle) and one thread-local guard.
//  - Overlay hidden and statistics off: one relaxed load of the wanted flags where a wait loop starts to spin (not on the
//    waits that end at their first check), nothing else; no clock, no system call.
//  - Overlay visible or statistics on: two time stamps (rdtsc on x86-64, steady_clock elsewhere) per spin episode on the
//    threads that spin, and an add to a thread-owned counter; on the reading thread, at each Take, one system call per
//    registered thread (QueryThreadCycleTime or GetThreadTimes, or clock_gettime) and a mutex the threads only take at
//    start and exit.
// Spin is wall time between the two stamps: a spin preempted by the OS counts as spin though it burned no CPU, so work
// reads a little low then (saturated at zero by the view, common/thread_budget_view.h).
namespace Common::ThreadBudget {

/// Front: "GPU" (the GPU thread; the split's front). Back: "GPUBack". Render: "GPURender" (render_thread=on).
/// Worker: "VulkanWorker". Fence: "GPUFencingThread". Game: "CPUCore_N" or "CPUThread" (the guest cores).
enum class Group : std::uint8_t { Front, Back, Render, Worker, Fence, Game, Count };
inline constexpr std::size_t Groups = static_cast<std::size_t>(Group::Count);
/// Threads kept at once; more are counted (Sample::dropped), never silently lost.
inline constexpr std::size_t MaxThreads = 32;

/// The group of a thread name, false for a thread the rows do not show.
[[nodiscard]] bool GroupOf(const char* name, Group& group);

namespace Detail {
/// Who asks for the spin edges: OverlayBit (SetWanted), ReportBit (SetReportWanted). Zero: nobody.
inline constexpr std::uint8_t OverlayBit = 1;
inline constexpr std::uint8_t ReportBit = 2;
inline std::atomic<std::uint8_t> wanted{0};
/// This thread's spin counter (in Stamp ticks), written only by this thread; null when the thread is not registered.
inline thread_local std::atomic<std::uint64_t>* spin_ticks{nullptr};

/// A time stamp in ticks: the TSC on x86-64, steady_clock elsewhere. Take calibrates ticks against the wall clock.
[[nodiscard]] inline std::uint64_t Stamp() {
#ifdef COMMON_THREAD_BUDGET_TSC
    return __rdtsc();
#else
    return static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
#endif
}
} // namespace Detail

/// From the UI: the thread rows are on screen (true) or not. With neither asking, the spin edges cost one relaxed load.
inline void SetWanted(bool on) {
    if (on) {
        Detail::wanted.fetch_or(Detail::OverlayBit, std::memory_order_relaxed);
    } else {
        Detail::wanted.fetch_and(static_cast<std::uint8_t>(~Detail::OverlayBit), std::memory_order_relaxed);
    }
}
/// From the statistics (VideoCommon::BackStats, with EDEN_BACK_THREAD_STATS on): the report's "Threads:" line reads the
/// spin too. Independent of SetWanted: hiding the overlay does not stop the report's spin edges, nor the other way round.
inline void SetReportWanted(bool on) {
    if (on) {
        Detail::wanted.fetch_or(Detail::ReportBit, std::memory_order_relaxed);
    } else {
        Detail::wanted.fetch_and(static_cast<std::uint8_t>(~Detail::ReportBit), std::memory_order_relaxed);
    }
}
[[nodiscard]] inline bool Wanted() {
    return Detail::wanted.load(std::memory_order_relaxed) != 0;
}

/// A wait loop starts spinning: the start stamp, or 0 when nobody asks or this thread is not registered.
[[nodiscard]] inline std::uint64_t SpinBegin() {
    if (!Wanted()) [[likely]] {
        return 0;
    }
    if (Detail::spin_ticks == nullptr) {
        return 0;
    }
    const std::uint64_t now = Detail::Stamp();
    return now != 0 ? now : 1;
}

/// The spin that started at `start` ended (the wait is over, or the thread goes to sleep): adds it to this thread's
/// counter and clears `start`, so a second call adds nothing. No-op for 0.
inline void SpinEnd(std::uint64_t& start) {
    if (start == 0) [[likely]] {
        return;
    }
    if (std::atomic<std::uint64_t>* const counter = Detail::spin_ticks) {
        const std::uint64_t now = Detail::Stamp();
        // Only this thread writes its counter: a plain add, no locked instruction. The UI reads it relaxed.
        counter->store(counter->load(std::memory_order_relaxed) + (now > start ? now - start : 0),
                       std::memory_order_relaxed);
    }
    start = 0;
}

/// From Common::SetCurrentThreadName: keeps the threads of the groups above, ignores the rest. A thread named again
/// takes its new group, or leaves when the new name has none.
void RegisterThread(const char* name);

/// One thread over the wall time since the previous Take: CPU share and spin share (each may pass 1 a little: the
/// clocks are read one after another, not at once; the view saturates).
struct ThreadShare {
    Group group{};
    double cpu{};
    double spin{};
};

struct Sample {
    bool supported{};  ///< false where no per-thread CPU clock exists (the rows say "n/a")
    bool valid{};      ///< false on the first Take after Reset (it only sets the baselines) or with a window under 0.1 s
    double seconds{};  ///< wall time since the previous Take
    std::size_t count{};
    std::array<ThreadShare, MaxThreads> threads{};
    std::uint64_t dropped{}; ///< threads not kept since the process started (more than MaxThreads alive)
};

/// One reader's window: the time of its previous Take and, per slot, the thread it saw there (by the slot's generation)
/// with that thread's CPU and spin then. Owned by its caller, used by one thread at a time; Take(Reader&) runs under the
/// registry's mutex.
struct Reader {
    bool started{};
    std::chrono::steady_clock::time_point wall{};
    std::uint64_t stamp{};
    std::array<std::uint64_t, MaxThreads> generation{}; ///< 0: the slot's thread was never seen by this reader
    std::array<std::uint64_t, MaxThreads> last_cpu{};
    std::array<std::uint64_t, MaxThreads> last_spin{};
};

/// Shares since this reader's previous Take. A slot whose thread this reader has not seen yet (new, renamed, or the clock
/// source changed) only sets its baseline.
[[nodiscard]] Sample Take(Reader& reader);

/// Shares since the previous call, with the overlay's own reader. One caller (the UI thread).
[[nodiscard]] Sample Take();

/// Forgets a reader's previous Take, so its next one only sets baselines.
void Reset(Reader& reader);

/// Forgets the overlay reader's previous Take (the overlay shown again).
void Reset();

} // namespace Common::ThreadBudget

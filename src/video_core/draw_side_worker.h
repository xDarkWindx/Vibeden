// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <thread>
#include <type_traits>
#include <string>
#include <utility>

#if defined(_M_X64) || defined(__x86_64__) || defined(_M_IX86) || defined(__i386__)
#include <immintrin.h>
#endif

#include "video_core/shader_build_stats.h"

// docs/draw-path-plan.md 26 (PD-1b, policy draw_sides=parallel): the helper thread that runs the texture side of a draw
// while the back thread runs the buffer side.
//
// Shape (closed design, items 2, 3 and 5):
//  - One Worker per back thread (the Vulkan pipeline cache owns it, so it stops with the rasterizer). The thread is created
//    by the first Start. One job slot: the back publishes a job (Start), runs its own work, then Join spins until the helper
//    says the job is done. There is no queue of jobs: the back never starts a second job before joining the first.
//  - Between jobs the helper spins for a bounded time, then sleeps on an atomic wait; Start wakes it only when it sleeps.
//  - The back-only gate: on the helper thread OnHelper() is true. Every entry that only the back thread may use tests it
//    and, on the helper, calls RunOnBack, which posts the call and waits until the back has run it (in Join, after the back
//    finished its own work). The value it returns and an exception it throws come back to the helper. Requests are served
//    one at a time, in the order the helper makes them (the helper waits for each). Inside a served request the code runs
//    on the back, so the gate is false there and the entry runs for real.
//  - An exception that leaves the job is kept and rethrown by Join, on the back, after its own work.
//
// Pure (standard library only: no Vulkan, no log), so that the tests run THE worker (src/tests/video_core/
// draw_side_worker.cpp, built by tools/frame-stats-harness with ThreadSanitizer among others).
//
// Memory order: the job slot and the request slot are plain fields handed over by `phase` (release on the store that
// publishes, acquire on the load that sees it). The helper reads the job after seeing `sequence` change (acquire), the back
// reads the job's effects after seeing Done (acquire). Waking: the helper stores `sleeping` then reads `sequence`, the back
// bumps `sequence` then reads `sleeping`, all sequentially consistent, so one of the two sees the other (no lost wake-up).
namespace VideoCommon::DrawSideWorker {

/// What the helper asked the back to run (the "Draw sides parallel" line counts them by kind).
enum class RequestKind : std::uint8_t {
    Scheduler,   ///< Vulkan scheduler: records, render pass, flush, ticks
    Staging,     ///< staging buffer pool
    Blit,        ///< BlitImageHelper
    ComputePass, ///< compute passes of the texture cache (ASTC, BC encode, 3D unswizzle) and their descriptor queue
    Memory,      ///< rasterizer entries the memory manager calls (flush and invalidation of guest memory)
    Allocator,   ///< the VMA allocator (created externally synchronized): image and buffer creation and destruction
    Count,
};
inline constexpr std::size_t RequestKindCount = static_cast<std::size_t>(RequestKind::Count);

[[nodiscard]] constexpr const char* RequestKindName(RequestKind kind) {
    switch (kind) {
    case RequestKind::Scheduler:
        return "scheduler";
    case RequestKind::Staging:
        return "staging";
    case RequestKind::Blit:
        return "blit";
    case RequestKind::ComputePass:
        return "compute pass";
    case RequestKind::Memory:
        return "memory";
    case RequestKind::Allocator:
        return "allocator";
    case RequestKind::Count:
        break;
    }
    return "?";
}

/// A clock for the statistics (BackStats::Stamp in the emulator). Null: nothing is timed.
using Clock = std::uint64_t (*)();

/// What one job did, read by the back after Join.
struct JobReport {
    std::array<std::uint32_t, RequestKindCount> requests{}; ///< requests served, by kind
    std::uint64_t join_wait{};    ///< back: ticks in Join not serving a request (waiting for the helper)
    std::uint64_t serve{};        ///< back: ticks running requests
    std::uint64_t helper_spin{};  ///< helper: ticks spinning before it picked this job up (0 when it slept)
    bool helper_slept{};          ///< helper: it was asleep when the job was published
    [[nodiscard]] std::uint32_t TotalRequests() const {
        std::uint32_t total = 0;
        for (const std::uint32_t count : requests) {
            total += count;
        }
        return total;
    }
};

class Worker;

namespace Detail {
/// The worker whose helper this thread is; null on every other thread.
inline thread_local Worker* helper{nullptr};

inline void Relax() {
#if defined(_M_X64) || defined(__x86_64__) || defined(_M_IX86) || defined(__i386__)
    _mm_pause();
#else
    std::this_thread::yield();
#endif
}

/// A spin that relaxes the core and, after a while, yields it (the other side may have been descheduled).
struct Backoff {
    std::uint32_t spins{};
    void Pause() {
        if (++spins < 4096) {
            Relax();
        } else {
            std::this_thread::yield();
        }
    }
};
} // namespace Detail

/// The back-only gate: true only on a helper thread. One load of a thread-local pointer and a predictable branch.
[[nodiscard]] inline bool OnHelper() noexcept {
    return Detail::helper != nullptr;
}

class Worker {
public:
    /// `idle_spin`: how long the helper spins between jobs before it sleeps. `clock`: see Clock.
    explicit Worker(std::chrono::nanoseconds idle_spin_ = std::chrono::microseconds{50}, Clock clock_ = nullptr)
        : idle_spin{idle_spin_}, clock{clock_} {}
    ~Worker() {
        Stop();
    }
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    /// Back: runs `job(context)` on the helper (created by the first call). The job must not be running.
    void Start(void (*job_)(void*), void* context_) {
        if (!thread.joinable()) {
            thread = std::thread([this] { Loop(); });
        }
        job = job_;
        job_context = context_;
        report = {};
        phase.store(Running, std::memory_order_relaxed);
        sequence.fetch_add(1, std::memory_order_seq_cst);
        if (sleeping.load(std::memory_order_seq_cst)) {
            sequence.notify_one();
        }
    }
    /// Back: Start with a callable that lives until Join returns.
    template <class F>
    void StartCallable(F& callable) {
        Start([](void* context) { (*static_cast<F*>(context))(); }, &callable);
    }

    /// Back: serves the helper's requests, in order, until the job is done. Writes what the job did into `out`, then
    /// rethrows the exception that left the job, if any.
    void Join(JobReport& out) {
        Detail::Backoff backoff;
        std::uint64_t mark = clock ? clock() : 0;
        for (;;) {
            const std::uint32_t now = phase.load(std::memory_order_acquire);
            if (now == Done) {
                break;
            }
            if (now != Request) {
                backoff.Pause();
                continue;
            }
            backoff = {};
            if (clock) {
                const std::uint64_t at = clock();
                report.join_wait += at - mark;
                mark = at;
            }
            try {
                request(request_context);
            } catch (...) {
                request_exception = std::current_exception();
            }
            ++report.requests[static_cast<std::size_t>(request_kind)];
            if (clock) {
                const std::uint64_t at = clock();
                report.serve += at - mark;
                mark = at;
            }
            phase.store(Running, std::memory_order_release);
        }
        if (clock) {
            report.join_wait += clock() - mark;
        }
        phase.store(Idle, std::memory_order_relaxed);
        out = report;
        if (std::exception_ptr failed = std::exchange(job_exception, nullptr)) {
            std::rethrow_exception(failed);
        }
    }

    /// Back (or the owner): ends the helper, whether it spins or sleeps. Idempotent. A job still running (a Join skipped by
    /// an unwinding back) is finished first, with its requests served here, so that the helper never waits forever for a
    /// back that is gone; its exception is dropped.
    void Stop() {
        if (!thread.joinable()) {
            return;
        }
        stop.store(true, std::memory_order_seq_cst);
        sequence.fetch_add(1, std::memory_order_seq_cst);
        sequence.notify_one();
        Detail::Backoff backoff;
        while (!exited.load(std::memory_order_acquire)) {
            if (phase.load(std::memory_order_acquire) == Request) {
                try {
                    request(request_context);
                } catch (...) {
                    request_exception = std::current_exception();
                }
                phase.store(Running, std::memory_order_release);
                continue;
            }
            backoff.Pause();
        }
        thread.join();
        job_exception = nullptr;
    }

    /// Whether the helper thread exists (the first Start made it and Stop did not end it).
    [[nodiscard]] bool Started() const {
        return thread.joinable();
    }

    /// Helper only (OnHelper()): runs `call` on the back and waits for it. Returns what it returns; rethrows what it throws.
    template <class F>
    std::invoke_result_t<F&> Post(RequestKind kind, F&& call) {
        using Result = std::invoke_result_t<F&>;
        if constexpr (std::is_void_v<Result>) {
            Serve(kind, [&] { call(); });
        } else if constexpr (std::is_reference_v<Result>) {
            std::remove_reference_t<Result>* result{};
            Serve(kind, [&] { result = &call(); });
            return static_cast<Result>(*result);
        } else {
            std::optional<Result> result;
            Serve(kind, [&] { result.emplace(call()); });
            return std::move(*result);
        }
    }

private:
    enum : std::uint32_t { Idle, Running, Request, Done };

    template <class G>
    void Serve(RequestKind kind, G&& call) {
        request = [](void* context) { (*static_cast<std::remove_reference_t<G>*>(context))(); };
        request_context = &call;
        request_kind = kind;
        phase.store(Request, std::memory_order_release);
        Detail::Backoff backoff;
        while (phase.load(std::memory_order_acquire) == Request) {
            backoff.Pause();
        }
        if (std::exception_ptr failed = std::exchange(request_exception, nullptr)) {
            std::rethrow_exception(failed);
        }
    }

    void Loop() {
        Detail::helper = this;
        std::uint32_t seen = 0;
        for (;;) {
            // Between jobs: spin for idle_spin, then sleep until the sequence moves.
            std::uint32_t now = sequence.load(std::memory_order_acquire);
            std::uint64_t spin = 0;
            bool slept = false;
            if (now == seen) {
                const std::uint64_t spin_start = clock ? clock() : 0;
                const auto deadline = std::chrono::steady_clock::now() + idle_spin;
                for (std::uint32_t round = 0; now == seen; ++round) {
                    Detail::Relax();
                    if ((round & 63) == 63 && std::chrono::steady_clock::now() >= deadline) {
                        break;
                    }
                    now = sequence.load(std::memory_order_acquire);
                }
                if (clock) {
                    spin = clock() - spin_start;
                }
                while (now == seen) {
                    sleeping.store(true, std::memory_order_seq_cst);
                    now = sequence.load(std::memory_order_seq_cst);
                    if (now == seen) {
                        slept = true;
                        sequence.wait(seen, std::memory_order_seq_cst);
                        now = sequence.load(std::memory_order_acquire);
                    }
                    sleeping.store(false, std::memory_order_relaxed);
                }
                if (slept) {
                    spin = 0;
                }
            }
            seen = now;
            if (stop.load(std::memory_order_seq_cst)) {
                break;
            }
            report.helper_spin = spin;
            report.helper_slept = slept;
            try {
                job(job_context);
            } catch (...) {
                job_exception = std::current_exception();
            }
            phase.store(Done, std::memory_order_release);
        }
        Detail::helper = nullptr;
        exited.store(true, std::memory_order_release);
    }

    const std::chrono::nanoseconds idle_spin;
    const Clock clock;

    std::atomic<std::uint32_t> phase{Idle};
    std::atomic<std::uint32_t> sequence{0};
    std::atomic<bool> sleeping{false};
    std::atomic<bool> stop{false};
    std::atomic<bool> exited{false};

    // The job slot (back writes before publishing, helper reads after seeing it).
    void (*job)(void*){};
    void* job_context{};
    std::exception_ptr job_exception;
    // The request slot (helper writes before Request, back reads after seeing it).
    void (*request)(void*){};
    void* request_context{};
    RequestKind request_kind{RequestKind::Scheduler};
    std::exception_ptr request_exception;

    JobReport report;
    std::thread thread;
};

/// Helper only: runs `call` on the back thread (the one whose helper this is) and returns its value. Entries that only the
/// back may use call it after testing OnHelper():
///     if (DrawSideWorker::OnHelper()) [[unlikely]] {
///         return DrawSideWorker::RunOnBack(DrawSideWorker::RequestKind::Scheduler, [&] { return Flush(a, b); });
///     }
template <class F>
std::invoke_result_t<F&> RunOnBack(RequestKind kind, F&& call) {
    return Detail::helper->Post(kind, std::forward<F>(call));
}

/// Why a draw under draw_sides=parallel ran its sides one after the other on the back (as split does).
enum class SerialReason : std::uint8_t {
    SidesProbes,       ///< the "Draw sides" probes and the descriptor range self-check (full level of the perf group)
    TextureSpansProbe, ///< the texture spans by compact table (full level of the textures group): the helper marks no span
    Count,
};
inline constexpr std::size_t SerialReasonCount = static_cast<std::size_t>(SerialReason::Count);

/// The "Draw sides parallel" line (Perf group, basic level): the back thread's own counters, taken by the 4 s report on that
/// thread (as BackStats::draw_thread is). Only the back writes them, after Join.
struct ParallelStats {
    std::uint64_t draws{};               ///< draws whose texture side ran on the helper
    std::uint64_t draws_with_requests{}; ///< ... that asked the back for something
    std::array<std::uint64_t, RequestKindCount> requests{};
    std::array<std::uint64_t, SerialReasonCount> serial{};
    std::uint64_t join_wait{};    ///< ticks the back waited in Join (not serving)
    std::uint64_t serve{};        ///< ticks the back ran requests
    std::uint64_t helper_spin{};  ///< ticks the helper spun between jobs
    std::uint64_t helper_woken{}; ///< jobs that found the helper asleep

    void NoteJob(const JobReport& job) {
        ++draws;
        const std::uint32_t asked = job.TotalRequests();
        draws_with_requests += asked != 0 ? 1 : 0;
        for (std::size_t kind = 0; kind < RequestKindCount; ++kind) {
            requests[kind] += job.requests[kind];
        }
        join_wait += job.join_wait;
        serve += job.serve;
        helper_spin += job.helper_spin;
        helper_woken += job.helper_slept ? 1 : 0;
    }
    void NoteSerial(SerialReason reason) {
        ++serial[static_cast<std::size_t>(reason)];
    }
    [[nodiscard]] ParallelStats Take() {
        const ParallelStats taken = *this;
        *this = {};
        return taken;
    }
};
inline ParallelStats parallel_stats;

/// `timed`: whether the worker had a clock (docs/back-thread-split-plan.md 3.38: the per-draw times are of the medium
/// level of the statistics); without, they say n/a.
[[nodiscard]] inline std::string FormatLine(const ParallelStats& s, double ticks_per_us, double seconds,
                                            bool timed = true) {
    using ShaderBuildStats::Fixed;
    const auto per_second = [&](std::uint64_t value) {
        return Fixed(seconds > 0.0 ? static_cast<double>(value) / seconds : 0.0, 0) + "/s";
    };
    const auto us_per_draw = [&](std::uint64_t ticks) -> std::string {
        if (!timed) {
            return "n/a";
        }
        return Fixed(ticks_per_us > 0.0 && s.draws != 0
                         ? static_cast<double>(ticks) / ticks_per_us / static_cast<double>(s.draws)
                         : 0.0,
                     2);
    };
    std::string line = "Draw sides parallel (PD-1b, draw-path-plan 26): draws parallel " + per_second(s.draws) +
                       ", with requests to the back " +
                       Fixed(s.draws != 0 ? 100.0 * static_cast<double>(s.draws_with_requests) / static_cast<double>(s.draws)
                                          : 0.0,
                             1) +
                       "%; requests by kind:";
    for (std::size_t kind = 0; kind < RequestKindCount; ++kind) {
        line += std::string{kind != 0 ? ", " : " "} + RequestKindName(static_cast<RequestKind>(kind)) + " " +
                per_second(s.requests[kind]);
    }
    line += "; serial draws by reason: sides probes " + per_second(s.serial[0]) + ", texture spans probe " +
            per_second(s.serial[1]) + "; us per parallel draw: back wait at join " + us_per_draw(s.join_wait) +
            ", back serving " + us_per_draw(s.serve) + ", helper spin " + us_per_draw(s.helper_spin) +
            "; helper woken from sleep " + per_second(s.helper_woken);
    return line;
}

} // namespace VideoCommon::DrawSideWorker

/// The gate of an entry only the back thread may use, first statement of its body: on the helper, the call (the entry
/// itself, called again with its own arguments) is run by the back and its value returned. `kind` names a RequestKind.
///     u64 Scheduler::Flush(VkSemaphore signal, VkSemaphore wait) {
///         DRAW_SIDE_BACK_ONLY(Scheduler, Flush(signal, wait));
#define DRAW_SIDE_BACK_ONLY(kind, ...)                                                                                   \
    if (::VideoCommon::DrawSideWorker::OnHelper()) [[unlikely]] {                                                        \
        return ::VideoCommon::DrawSideWorker::RunOnBack(::VideoCommon::DrawSideWorker::RequestKind::kind,                \
                                                         [&]() -> decltype(auto) { return __VA_ARGS__; });               \
    }

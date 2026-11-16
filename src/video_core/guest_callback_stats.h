// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

#include "video_core/draw_path_stats.h"

// docs/draw-path-plan.md 19 (19.1), statistics only: what the guest threads ask the emulator through the JIT's callbacks,
// by guest core and per second: counter reads (CNTPCT), reads and writes of memory that did not go through the fast path
// of the JIT (the slow callbacks), of the reads how many hit a page cached for the GPU (Memory::HandleRasterizerDownload)
// and of those how many found the page modified by the GPU and flushed it (GPU::Impl::OnCPURead), and SVC calls. Pure
// (atomics, integers and strings; no thread-local, no clock): the notes that feed it live in back_thread_stats.h.
//
// Threads: a cell is written by the guest thread of its core (relaxed fetch_add; the row of the threads that are not a
// guest core can have several writers), one cache line per row so the cores do not share a line, and taken by the report
// on the draw thread.
namespace VideoCommon::GuestCallbacks {

enum class Kind : std::size_t {
    CounterRead, ///< The JIT's CNTPCT callback (DynarmicCallbacks64::GetCNTPCT)
    SlowRead,    ///< A MemoryRead callback; a 128-bit read counts two (it is two 64-bit reads of the memory)
    CachedRead,  ///< Of the slow reads, those whose page is cached for the GPU (HandleRasterizerDownload ran)
    GpuModified, ///< Of the cached reads, those that found GPU-modified bytes and waited for the flush
    SlowWrite,   ///< A MemoryWrite or MemoryWriteExclusive callback; a 128-bit write counts two
    Svc,         ///< The JIT's SVC callback (CallSVC)
    Count,
};
inline constexpr std::size_t KindCount = static_cast<std::size_t>(Kind::Count);

/// `Cores` guest cores and one more row for every thread that is not one.
template <std::size_t Cores>
struct Counters {
    struct alignas(64) Row {
        std::array<std::atomic<std::uint64_t>, KindCount> cell{};
    };
    std::array<Row, Cores + 1> rows;

    /// `core` at or above Cores is a thread that is not a guest core.
    void Add(std::size_t core, Kind kind, std::uint64_t n = 1) {
        rows[(std::min)(core, Cores)].cell[static_cast<std::size_t>(kind)].fetch_add(n, std::memory_order_relaxed);
    }
};

template <std::size_t Cores>
struct Totals {
    std::array<std::array<std::uint64_t, KindCount>, Cores + 1> rows{};
};

template <std::size_t Cores>
[[nodiscard]] Totals<Cores> Take(Counters<Cores>& counters) {
    Totals<Cores> totals;
    for (std::size_t core = 0; core <= Cores; ++core) {
        for (std::size_t kind = 0; kind < KindCount; ++kind) {
            totals.rows[core][kind] = DrawPathStats::Detail::Take(counters.rows[core].cell[kind]);
        }
    }
    return totals;
}

/// The line of 19.1 (basic level, group perf). `seconds`: the window's length.
template <std::size_t Cores>
[[nodiscard]] std::string Format(const Totals<Cores>& t, double seconds) {
    using DrawPathStats::Fixed;
    namespace Detail = DrawPathStats::Detail;
    std::string line = "Guest callbacks by core (draw-path-plan 19):";
    for (std::size_t core = 0; core <= Cores; ++core) {
        const auto rate = [&](Kind kind) {
            return Fixed(Detail::PerSecond(t.rows[core][static_cast<std::size_t>(kind)], seconds), 0);
        };
        line += std::string{core != 0 ? ";" : ""} + " " + (core < Cores ? "core " + std::to_string(core) : "other threads") +
                ": counter reads " + rate(Kind::CounterRead) + "/s, slow reads " + rate(Kind::SlowRead) + "/s (cached pages " +
                rate(Kind::CachedRead) + "/s, of them GPU-modified " + rate(Kind::GpuModified) + "/s), slow writes " +
                rate(Kind::SlowWrite) + "/s, SVCs " + rate(Kind::Svc) + "/s";
    }
    return line;
}

} // namespace VideoCommon::GuestCallbacks

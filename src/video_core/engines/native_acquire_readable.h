// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "video_core/macro_read_sim.h"

// docs/draw-path-plan.md 27 (C-3, step A): whether a fresh native semaphore acquire could be answered "met" by the split's
// front without draining the back (policy native_acquire_answer). Step A only verifies: the puller decides with this,
// drains as before, and counts the decisions the drained word contradicts (Contradicts). Satisfied needs every condition
// of 27: a gequal acquire whose word, read without a cache and only once the other conditions hold (MayReadWord),
// already satisfies it; the word's page never written through
// the buffer cache (GpuWrittenPages, fed only with gpu_written_lists=cut); no write noted to the word, no compute
// dispatch and no writer without a range above the back's consumed position (the macro memory read tracker,
// macro_read_sim.h); not the syncpoint shim; fences not delayed (with them a puller release lands at fence completion,
// after the back ran its entry). Blind spots kept on purpose and left to the verify counters: a release by a compute QMD
// or a DMA semaphore already executed by the back but still in flight on the host GPU, and a counter report written
// asynchronously by the query cache.
// Pure: no engine, no Vulkan, no globals; the caller (Tegra::Engines::Puller) gathers the inputs and owns the counters.
namespace Tegra::Engines::NativeAcquireReadable {

/// GpuSemaphoreOperation::AcquireGequal (puller.h; checked there with a static_assert).
inline constexpr std::uint32_t OpAcquireGequal = 0x4;

/// Why the decision asks for the drain, the first that holds in this order. None: Satisfied.
enum class Reason : std::uint8_t {
    None,
    NoTracker,      ///< no macro memory read tracker (policy macro_memory_reads=drain, no front macros, no split)
    ListsOff,       ///< gpu_written_lists=off: the page bits are not fed
    NotGequal,      ///< equal and mask acquires are not answered (a reset could make an older word match)
    PageGpuWritten, ///< the word's page was written by the GPU through the buffer cache
    QueuedWrite,    ///< a write noted to the word is above the consumed position
    QueuedMaybe,    ///< the word's cell in the tracker holds another word above the consumed position
    DispatchSince,  ///< a compute dispatch above the consumed position (its writes are known to the back only)
    UnrangedSince,  ///< a writer without a range above the consumed position
    SyncpointShim,  ///< the word is in the native syncpoint shim (read from the syncpoint manager)
    DelayedFences,  ///< fences are delayed (High GPU accuracy or Balanced/Accurate fence behaviour)
    // The word is read only when nothing above holds (MayReadWord), so its two reasons come last.
    Unmapped,       ///< the word does not read (not mapped): the drained path decides
    Unsatisfied,    ///< the word read before the drain does not satisfy the acquire
    Count,
};
inline constexpr std::size_t ReasonCount = static_cast<std::size_t>(Reason::Count);

struct Inputs {
    std::uint32_t op{};                ///< the acquire's GpuSemaphoreOperation, raw
    std::uint32_t value{};             ///< the semaphore sequence the acquire waits for
    /// The word read before the drain without a cache; empty: not mapped, or not read (MayReadWord false).
    std::optional<std::uint32_t> word;
    bool page_gpu_written{};
    VideoCommon::MacroReadSim::QueuedWrite queued{VideoCommon::MacroReadSim::QueuedWrite::None};
    bool dispatch_since{};   ///< the tracker's last dispatch is above the consumed position
    bool unranged_since{};   ///< the tracker's last writer without a range is above the consumed position
    bool syncpoint_shim{};
    bool delayed_fences{};
    bool tracker_available{};
    bool lists_cut{};        ///< gpu_written_lists=cut
};

struct Decision {
    bool satisfied{};
    Reason reason{Reason::None}; ///< None when satisfied
};

/// The reason, among those that do not need the word, why the decision asks for the drain; None when there is none.
[[nodiscard]] constexpr Reason ReasonBeforeWord(const Inputs& in) {
    if (!in.tracker_available) {
        return Reason::NoTracker;
    }
    if (!in.lists_cut) {
        return Reason::ListsOff;
    }
    if (in.op != OpAcquireGequal) {
        return Reason::NotGequal;
    }
    if (in.page_gpu_written) {
        return Reason::PageGpuWritten;
    }
    if (in.queued == VideoCommon::MacroReadSim::QueuedWrite::Exact) {
        return Reason::QueuedWrite;
    }
    if (in.queued == VideoCommon::MacroReadSim::QueuedWrite::Maybe) {
        return Reason::QueuedMaybe;
    }
    if (in.dispatch_since) {
        return Reason::DispatchSince;
    }
    if (in.unranged_since) {
        return Reason::UnrangedSince;
    }
    if (in.syncpoint_shim) {
        return Reason::SyncpointShim;
    }
    if (in.delayed_fences) {
        return Reason::DelayedFences;
    }
    return Reason::None;
}

/// Whether the caller may read the word from guest memory without the drain (review C3-B1). The read is a plain copy
/// with no lock, so it is made only when no writer of the back can be touching the word: no write noted to it (an
/// unaligned or untranslatable address counts as Maybe), no dispatch and no writer without a range above the consumed
/// position, a page the buffer cache never wrote, no syncpoint shim, fences not delayed. What is left is the guest CPU
/// itself, which races with its own GPU on the hardware too. Every input but `word` must be filled before the call.
[[nodiscard]] constexpr bool MayReadWord(const Inputs& in) {
    return ReasonBeforeWord(in) == Reason::None;
}

[[nodiscard]] constexpr Decision Decide(const Inputs& in) {
    const auto drain = [](Reason reason) { return Decision{false, reason}; };
    if (const Reason before = ReasonBeforeWord(in); before != Reason::None) {
        return drain(before);
    }
    if (!in.word) {
        return drain(Reason::Unmapped);
    }
    if (*in.word < in.value) {
        return drain(Reason::Unsatisfied);
    }
    return {true, Reason::None};
}

/// After the drain (verify): whether the drained acquire contradicts a Satisfied decision. `drained_ready`: the drained
/// word satisfies the acquire (the puller's ready() before any fence work); `drained_word`: that word. A word lower than
/// the one read before the drain is a contradiction even if it still satisfies: a write the decision did not see landed.
[[nodiscard]] constexpr bool Contradicts(const Decision& decision, std::uint32_t word_before, bool drained_ready,
                                         std::uint32_t drained_word) {
    return decision.satisfied && (!drained_ready || drained_word < word_before);
}

/// The counters of the "Native acquire answer" line, written by the front with relaxed atomics (only while the
/// statistics run) and taken by the report.
struct Counters {
    std::atomic<std::uint64_t> seen{};         ///< fresh native acquires decided (verify)
    std::atomic<std::uint64_t> satisfied{};    ///< decided Satisfied
    std::atomic<std::uint64_t> caught_up{};    ///< of those, with nothing queued above the consumed position
    std::atomic<std::uint64_t> contradicted{}; ///< of those, contradicted by the drain (a defect)
    std::array<std::atomic<std::uint64_t>, ReasonCount> refused{}; ///< by reason; [None] unused
};

struct Totals {
    std::uint64_t seen{};
    std::uint64_t satisfied{};
    std::uint64_t caught_up{};
    std::uint64_t contradicted{};
    std::array<std::uint64_t, ReasonCount> refused{};
};

/// One decided acquire. `work_queued`: something sent is above the consumed position (what a narrowed cut would still
/// wait for). `contradicted`: Contradicts after the drain.
inline void Count(Counters& counters, const Decision& decision, bool work_queued, bool contradicted) {
    const auto add = [](std::atomic<std::uint64_t>& counter) { counter.fetch_add(1, std::memory_order_relaxed); };
    add(counters.seen);
    if (!decision.satisfied) {
        add(counters.refused[static_cast<std::size_t>(decision.reason)]);
        return;
    }
    add(counters.satisfied);
    if (!work_queued) {
        add(counters.caught_up);
    }
    if (contradicted) {
        add(counters.contradicted);
    }
}

[[nodiscard]] inline Totals Take(Counters& counters) {
    const auto take = [](std::atomic<std::uint64_t>& counter) { return counter.exchange(0, std::memory_order_relaxed); };
    Totals totals;
    totals.seen = take(counters.seen);
    totals.satisfied = take(counters.satisfied);
    totals.caught_up = take(counters.caught_up);
    totals.contradicted = take(counters.contradicted);
    for (std::size_t reason = 0; reason < ReasonCount; ++reason) {
        totals.refused[reason] = take(counters.refused[reason]);
    }
    return totals;
}

/// The line (Split group, basic level). `verify`: the policy's mode; with drain nothing is decided and every count is 0.
[[nodiscard]] inline std::string Format(const Totals& t, double seconds, bool verify) {
    // Rounded to the nearest unit per second; a non-positive window gives 0.
    const auto rate = [seconds](std::uint64_t value) {
        const double per_second = seconds > 0 ? static_cast<double>(value) / seconds : 0.0;
        return std::to_string(static_cast<std::uint64_t>(per_second + 0.5)) + "/s";
    };
    const auto refused = [&](Reason reason) { return rate(t.refused[static_cast<std::size_t>(reason)]); };
    std::string line = "Native acquire answer (C-3, draw-path-plan 27): native_acquire_answer=";
    line += verify ? "verify" : "drain (nothing decided)";
    line += "; fresh native acquires decided " + rate(t.seen) + ", met without the drain " + rate(t.satisfied) +
            " (back caught up " + rate(t.caught_up) + ", work still queued " + rate(t.satisfied - t.caught_up) +
            "), of those contradicted by the drain (an error) " + rate(t.contradicted) + " (" +
            std::to_string(t.contradicted) + " in the window)";
    line += "; drain because: no tracker " + refused(Reason::NoTracker) + ", lists off " + refused(Reason::ListsOff) +
            ", not gequal " + refused(Reason::NotGequal) + ", page GPU-written " + refused(Reason::PageGpuWritten) +
            ", write queued to the word " + refused(Reason::QueuedWrite) + ", maybe queued " +
            refused(Reason::QueuedMaybe) + ", dispatch since " + refused(Reason::DispatchSince) + ", unranged since " +
            refused(Reason::UnrangedSince) + ", syncpoint shim " + refused(Reason::SyncpointShim) +
            ", delayed fences " + refused(Reason::DelayedFences) + ", unmapped " + refused(Reason::Unmapped) +
            ", word unmet " + refused(Reason::Unsatisfied);
    return line;
}

} // namespace Tegra::Engines::NativeAcquireReadable

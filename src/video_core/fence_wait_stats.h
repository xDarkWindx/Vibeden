// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <string>

// D5 (docs/ocarina-walk-design.md 30 and 31), statistics only: what the forced fence wait of an unmet native
// semaphore acquire (engines/puller.cpp, ReleaseFences(true)) had to wait for, and what it delivered.
namespace VideoCommon::FenceWaitStats {

/// One query flush batch (QueryCacheBase::PopAsyncFlushes): `run` pops every streamer of the batch, and only then is the
/// batch counted in `delivered` (null: the statistics are off). The boundary is "every streamer's PopUnsyncedQueries has
/// returned", that is the results completed on the host; it is not a claim that they are written to guest memory, which
/// depends on the streamer and on the fence operations that follow (Walk-B7, ocarina-walk-design.md 33 to 35).
template <typename Run>
void RunQueryBatch(Run&& run, std::atomic<std::uint64_t>* delivered) {
    run();
    if (delivered) {
        delivered->fetch_add(1, std::memory_order_relaxed);
    }
}

/// The fence manager's state when the wait is called (FenceManager::PendingFenceWork; docs/speed-round.md V9.1 decides
/// native_acquire_fences=quiet with it, so it is valid with the statistics off).
struct FenceWork {
    bool fences_in_flight{};       ///< Fences queued or still being waited on by the fence thread
    bool uncommitted_operations{}; ///< Operations waiting for the next fence
    bool committed_flushes{};      ///< Downloads or queries tied to a queued fence (ShouldWait)
    bool uncommitted_flushes{};    ///< Downloads or queries the next fence would commit (ShouldFlush)
    bool coalesced_pending{};      ///< A coalesced signal whose fence is not created yet (no operation left)
    /// draw-path-plan.md 32.177 (native_acquire_fences=deliver): the flushes above split by cache, over every queued
    /// fence and not only the oldest (committed_flushes is ShouldWait, the oldest's). Downloads: the buffer cache's and
    /// the texture cache's, written to guest memory when their fence completes; queries: the query cache's batches.
    bool committed_downloads{};   ///< Buffer or image downloads in the batch of any queued fence
    bool uncommitted_downloads{}; ///< Buffer or image downloads the next fence would commit
    bool committed_queries{};     ///< Query flushes in the batch of any queued fence
    bool uncommitted_queries{};   ///< Query flushes the next fence would commit
};

/// 32.177: a buffer or image download destined to guest memory is pending, committed to a queued fence or not.
[[nodiscard]] constexpr bool DownloadPending(const FenceWork& work) {
    return work.committed_downloads || work.uncommitted_downloads;
}

/// 32.177: a query flush is pending, committed to a queued fence or not.
[[nodiscard]] constexpr bool QueryFlushPending(const FenceWork& work) {
    return work.committed_queries || work.uncommitted_queries;
}

/// Quiet: the wait could only invalidate the GPU cache, as nothing is in flight and no fence work is pending. The
/// condition of Fritchii fritchii-v5.8.4 (FenceManager::FencesQuiet, strict, used by its EXP3 to skip the drain): a
/// coalesced mark alone does not count, as its operations already ran.
[[nodiscard]] constexpr bool IsQuiet(const FenceWork& work) {
    return !work.fences_in_flight && !work.uncommitted_operations && !work.committed_flushes &&
           !work.uncommitted_flushes;
}

enum class Reason : std::uint8_t { FencesInFlight, UncommittedOperations, CommittedFlushes, UncommittedFlushes, Count };

/// 32.177: what the fence manager held at a decision of native_acquire_fences=deliver or deliver-queries (not exclusive).
enum class DeliverReason : std::uint8_t {
    CommittedDownloads,
    UncommittedDownloads,
    CommittedQueries,
    UncommittedQueries,
    FencesInFlight,
    UncommittedOperations,
    Count
};
using DeliverReasons = std::array<bool, static_cast<std::size_t>(DeliverReason::Count)>;

[[nodiscard]] constexpr DeliverReasons ReasonsOf(const FenceWork& work) {
    DeliverReasons reasons{};
    reasons[static_cast<std::size_t>(DeliverReason::CommittedDownloads)] = work.committed_downloads;
    reasons[static_cast<std::size_t>(DeliverReason::UncommittedDownloads)] = work.uncommitted_downloads;
    reasons[static_cast<std::size_t>(DeliverReason::CommittedQueries)] = work.committed_queries;
    reasons[static_cast<std::size_t>(DeliverReason::UncommittedQueries)] = work.uncommitted_queries;
    reasons[static_cast<std::size_t>(DeliverReason::FencesInFlight)] = work.fences_in_flight;
    reasons[static_cast<std::size_t>(DeliverReason::UncommittedOperations)] = work.uncommitted_operations;
    return reasons;
}

/// One report window, from the shared counters.
struct Totals {
    std::uint64_t quiet{};
    std::uint64_t pending{};
    std::uint64_t unknown{}; ///< The backend gives no fence state (OpenGL)
    std::array<std::uint64_t, static_cast<std::size_t>(Reason::Count)> reasons{}; ///< Among pending; not exclusive
    std::uint64_t coalesced{};      ///< Waits with a coalesced mark, quiet or not
    std::uint64_t quiet_bytes{};    ///< Buffer download bytes written to guest memory during quiet waits (expected 0)
    std::uint64_t pending_bytes{};
    /// The guest size of the images written back during the waits: a ceiling, as it includes the padding a linear
    /// image's pitch leaves unwritten (Walk-B8).
    std::uint64_t quiet_image_bytes{};
    std::uint64_t pending_image_bytes{};
    std::uint64_t quiet_batches{};  ///< Query flush batches published during quiet waits (expected 0)
    std::uint64_t pending_batches{};
    /// docs/speed-round.md V9.1: the time of the forced waits by kind, in microseconds over the window (the wait and
    /// the read of the word after it; unknown waits are not timed by kind), and the quiet waits that
    /// native_acquire_fences=quiet skipped at an unmet acquire (not among `quiet`, which counts waits done).
    double pending_wait_us{};
    double quiet_wait_us{};
    std::uint64_t quiet_skipped{};
    /// 32.177: the decisions of native_acquire_fences=deliver and deliver-queries at an unmet acquire: forced waits run
    /// (not those release_landing=fenced avoids) and waits skipped, each by what the fence manager held (DeliverReason,
    /// not exclusive); skipped with nothing pending at all (FenceWaitStats::IsQuiet) apart.
    std::uint64_t deliver_forced{};
    std::uint64_t deliver_skipped{};
    std::uint64_t deliver_skipped_quiet{};
    std::array<std::uint64_t, static_cast<std::size_t>(DeliverReason::Count)> deliver_forced_reasons{};
    std::array<std::uint64_t, static_cast<std::size_t>(DeliverReason::Count)> deliver_skipped_reasons{};
};

/// Which counters one wait adds to (the shared atomics mirror Totals field by field).
struct WaitNote {
    enum class Kind : std::uint8_t { Quiet, Pending, Unknown } kind{};
    std::array<bool, static_cast<std::size_t>(Reason::Count)> reasons{};
    bool coalesced{};
};

[[nodiscard]] constexpr WaitNote Classify(const std::optional<FenceWork>& work) {
    WaitNote note{};
    if (!work) {
        note.kind = WaitNote::Kind::Unknown;
        return note;
    }
    note.coalesced = work->coalesced_pending;
    if (IsQuiet(*work)) {
        note.kind = WaitNote::Kind::Quiet;
        return note;
    }
    note.kind = WaitNote::Kind::Pending;
    note.reasons[static_cast<std::size_t>(Reason::FencesInFlight)] = work->fences_in_flight;
    note.reasons[static_cast<std::size_t>(Reason::UncommittedOperations)] = work->uncommitted_operations;
    note.reasons[static_cast<std::size_t>(Reason::CommittedFlushes)] = work->committed_flushes;
    note.reasons[static_cast<std::size_t>(Reason::UncommittedFlushes)] = work->uncommitted_flushes;
    return note;
}

/// The alarm of the report line (docs/back-thread-split-plan.md 3.29): a wait whose fence state is unknown, or buffer
/// bytes or query batches delivered by a quiet wait (the "expected 0" of Totals), in the window.
[[nodiscard]] inline bool Alarm(const Totals& t) {
    return t.unknown != 0 || t.quiet_bytes != 0 || t.quiet_batches != 0;
}

inline std::string Report(const Totals& t, double seconds) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(0);
    const auto rate = [&](std::uint64_t value) { return static_cast<double>(value) / seconds; };
    const auto reason = [&](Reason r) { return rate(t.reasons[static_cast<std::size_t>(r)]); };
    out << "Acquire fence waits (D5): quiet " << rate(t.quiet) << "/s, pending " << rate(t.pending)
        << "/s (fences in flight " << reason(Reason::FencesInFlight) << "/s, uncommitted operations "
        << reason(Reason::UncommittedOperations) << "/s, committed flushes " << reason(Reason::CommittedFlushes)
        << "/s, uncommitted flushes " << reason(Reason::UncommittedFlushes) << "/s), unknown " << rate(t.unknown)
        << "/s, coalesced mark " << rate(t.coalesced) << "/s; delivered by pending waits "
        << rate(t.pending_bytes) << " buffer download bytes/s, " << rate(t.pending_image_bytes)
        << " guest-size bytes of images written back/s (a ceiling: it includes linear padding) and "
        << rate(t.pending_batches) << " query batches completed on the host/s; by quiet waits " << rate(t.quiet_bytes)
        << " buffer bytes/s, " << rate(t.quiet_image_bytes) << " image bytes/s and " << rate(t.quiet_batches)
        << " batches/s; forced wait time: pending " << t.pending_wait_us / seconds << " us/s, quiet "
        << t.quiet_wait_us / seconds << " us/s; quiet waits skipped (native_acquire_fences=quiet) "
        << rate(t.quiet_skipped) << "/s";
    const auto deliver_reasons = [&](const auto& reasons) {
        const auto at = [&](DeliverReason r) { return rate(reasons[static_cast<std::size_t>(r)]); };
        out << "committed downloads " << at(DeliverReason::CommittedDownloads) << "/s, uncommitted downloads "
            << at(DeliverReason::UncommittedDownloads) << "/s, committed queries " << at(DeliverReason::CommittedQueries)
            << "/s, uncommitted queries " << at(DeliverReason::UncommittedQueries) << "/s, fences in flight "
            << at(DeliverReason::FencesInFlight) << "/s, uncommitted operations "
            << at(DeliverReason::UncommittedOperations) << "/s";
    };
    out << "; deliver modes: forced " << rate(t.deliver_forced) << "/s (";
    deliver_reasons(t.deliver_forced_reasons);
    out << "), skipped " << rate(t.deliver_skipped) << "/s (";
    deliver_reasons(t.deliver_skipped_reasons);
    out << ", nothing pending " << rate(t.deliver_skipped_quiet) << "/s)";
    return out.str();
}

} // namespace VideoCommon::FenceWaitStats

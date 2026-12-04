// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <utility>
#include <vector>

#include "video_core/query_cache/query_base.h"

namespace VideoCommon::QueryPublication {

/// Test hook point. The production build instantiates the sections with NoHook, an empty inline
/// function, so the hook costs neither a branch nor a call; a test passes a type of its own to hold
/// a thread inside a section (7.5.13).
struct NoHook {
    static void AfterDecision() noexcept {}
};

inline constexpr std::size_t kShortReportBytes = sizeof(u32);
inline constexpr std::size_t kLongReportBytes = sizeof(u64) * 2;

/// Number of guest bytes written by a report: 16 bytes (value + timestamp) or 4 bytes (short).
[[nodiscard]] constexpr std::size_t ReportByteSize(bool has_timestamp) noexcept {
    return has_timestamp ? kLongReportBytes : kShortReportBytes;
}

/// Inclusive [first_page, last_page] in cached_queries that can hold a report overlapping
/// [addr, addr + size). Precondition: size > 0. Steps back by (kLongReportBytes - 1) so a
/// 16-byte report starting near the end of page - 1 that crosses into `addr`'s page is found.
[[nodiscard]] constexpr std::pair<u64, u64> CachePageRange(u64 addr, std::size_t size,
                                                           u64 page_bits) noexcept {
    const u64 min_addr = addr >= (kLongReportBytes - 1) ? addr - (kLongReportBytes - 1) : u64{0};
    const u64 last_addr = addr + static_cast<u64>(size - 1);
    return {min_addr >> page_bits, last_addr >> page_bits};
}

/// Whether a report at [report_addr, report_addr + ReportByteSize(has_timestamp)) overlaps
/// [range_begin, range_end).
[[nodiscard]] constexpr bool ReportOverlaps(u64 report_addr, bool has_timestamp, u64 range_begin,
                                            u64 range_end) noexcept {
    return report_addr < range_end && range_begin < report_addr + ReportByteSize(has_timestamp);
}

/// Publication of a report whose value arrives with the fence, in order, on the fencing thread.
/// The decision (not rewritten, not invalidated, not already semi-flushed) and the write to guest
/// memory form one section under `mutex` (the cache mutex), so a newer report that publishes early
/// in the meantime cannot slip between R1's decision and R1's write. Returns whether the value was
/// written (including already published cleanly via SemiFlushQueryDirty).
/// `write` must not wait for the GPU, a fence or another lock.
template <typename Hook = NoHook, typename Mutex, typename Query, typename Write>
bool PublishDeferred(Mutex& mutex, Query& query, Write&& write) {
    std::scoped_lock lock{mutex};
    if (True(query.flags & (QueryFlagBits::IsRewritten | QueryFlagBits::IsInvalidated))) {
        return false;
    }
    if (True(query.flags & QueryFlagBits::IsGuestSynced)) {
        return true;
    }
    Hook::AfterDecision();
    write();
    query.flags |= QueryFlagBits::IsGuestSynced;
    return true;
}

/// Publication of a report that is final at its creation, on the producer thread. Under `mutex`:
/// the report registered at the same guest address, if any, is marked IsRewritten and its entry is
/// erased (the map says who answers for an address; the older report still retires through the
/// fence queue), then the value is written. `Cache` is the two-level address map of the query cache,
/// `obtain` maps its stored location to the query.
template <typename Hook = NoHook, typename Mutex, typename Cache, typename Key, typename SubKey,
          typename Obtain, typename Write>
void PublishEarly(Mutex& mutex, Cache& cached_queries, const Key& page, const SubKey& offset,
                  Obtain&& obtain, Write&& write) {
    std::scoped_lock lock{mutex};
    const auto page_it = cached_queries.find(page);
    if (page_it != cached_queries.end()) {
        auto& sub_container = page_it->second;
        const auto it = sub_container.find(offset);
        if (it != sub_container.end()) {
            if (auto* old_query = obtain(it->second)) {
                old_query->flags |= QueryFlagBits::IsRewritten;
            }
            sub_container.erase(it);
        }
    }
    Hook::AfterDecision();
    write();
}

/// The producer registers a newer report at the word `old_query` held (under the cache mutex): any newer report wins out of
/// fence order, so the older is rewritten (not written when its operation runs). The fence-marked reports no longer keep
/// their older ones to land in fence order (SL-2, release_landing=fenced, retired with its policy: docs/critical-path-study.md
/// 10.7.3).
template <typename Query>
void Supersede(Query& old_query) {
    old_query.flags |= QueryFlagBits::IsRewritten;
}

/// docs/critical-path-study.md 10.135 Q1-B1: whether a report is published at once on the thread that makes it (its operation
/// runs inside the coalesced signal, with no registration) instead of waiting for a fence. A report with a fence that is final
/// at creation takes it when the fences are not delayed. `fences_delayed` is the decision of whoever asked for the report
/// (VideoCommon::FencesDelayed(), read once where it was decided); this reads nothing else, so the report and the signal it
/// is handed to cannot disagree when the accuracy changes in between.
[[nodiscard]] constexpr bool PublishesAtOnce(bool fences_delayed, bool is_fence, bool final_at_creation) noexcept {
    return !fences_delayed && is_fence && final_at_creation;
}

/// What E counts of a Payload report it ran itself (render_view.h CheckCounters payload_reports_on_e, and
/// payload_fence_reports_on_e for one with a fence): only a report that was published at once on E (CounterReportAt answered
/// true). A report that went to the queue of a fence ran nowhere yet, and counting it would show a success the run did not make
/// (10.135 Q1-B1).
struct OnEngineCount {
    std::uint64_t reports{};
    std::uint64_t fence_reports{};
};
[[nodiscard]] constexpr OnEngineCount CountOnEngine(bool published_at_once, bool is_fence) noexcept {
    if (!published_at_once) {
        return {};
    }
    return {1, is_fence ? 1u : 0u};
}

enum class Outcome {
    Invalidated, ///< the guest invalidated the address: nothing accumulated, nothing written
    NotFinal,    ///< the value is not final yet: nothing accumulated, nothing written (logged by the caller)
    Suppressed,  ///< accumulated, but a newer report (or an invalidation) won the address: not written
    Written,     ///< accumulated and written to guest memory
};

/// The body of a report's fence operation, shared by the early and the deferred paths so the tests
/// run the production code. `early` selects the producer-thread publication of a report that was
/// final at creation. The checks that need no lock come first; the accumulation advances whenever a
/// final value exists, even if the write is suppressed, because the next report's amend base must
/// include this one. `streamer` provides GetAmendValue() and SetAccumulationValue(u64).
template <typename Hook = NoHook, typename Mutex, typename Cache, typename Key, typename SubKey,
          typename Obtain, typename Streamer, typename Query, typename Write>
Outcome FinishReport(bool early, Mutex& mutex, Cache& cached_queries, const Key& page,
                     const SubKey& offset, Obtain&& obtain, Streamer& streamer, Query& query,
                     Write&& write) {
    if (True(query.flags & QueryFlagBits::IsInvalidated)) {
        return Outcome::Invalidated;
    }
    if (False(query.flags & QueryFlagBits::IsFinalValueSynced)) [[unlikely]] {
        return Outcome::NotFinal;
    }
    // Sample snapshots are already absolute (amend == 0) when their final flag is released.
    // Do not write even the same value afterwards: SemiFlush may already be reading it.
    const auto amend = streamer.GetAmendValue();
    if (amend != 0) {
        query.value += amend;
    }
    streamer.SetAccumulationValue(query.value);
    if (early) {
        PublishEarly<Hook>(mutex, cached_queries, page, offset, obtain, write);
        return Outcome::Written;
    }
    return PublishDeferred<Hook>(mutex, query, write) ? Outcome::Written : Outcome::Suppressed;
}

/// FlushRegion's per-query semi-flush decision, called under the cache mutex.
/// Returns true iff the caller must call RequestGuestHostSync() (WaitPendingFences) so the
/// deferred fence operation runs FinishCounterReport at the agreed fence-completion phase.
///
/// Only a short, non-fence report whose value is already final (IsFinalValueSynced) publishes
/// directly here; `write_short` must emit the complete publication effects (guest RAM store,
/// uniform write notice, and AcquireAnswer::PublishLandedReport / FrontWake latch notification),
/// and this helper marks IsGuestSynced so the later deferred fence operation skips re-publishing.
/// Long reports (HasTimestamp) and fence-gated reports (IsFence) always request host sync so
/// timestamp capture and fence release happen once at fence completion with full publication effects.
template <typename Query, typename WriteShort>
[[nodiscard]] bool TrySemiFlushReport(Query& query, WriteShort&& write_short) {
    if (True(query.flags & (QueryFlagBits::IsInvalidated | QueryFlagBits::IsRewritten |
                            QueryFlagBits::IsGuestSynced))) {
        return false;
    }
    if (True(query.flags & (QueryFlagBits::HasTimestamp | QueryFlagBits::IsFence))) {
        return true;
    }
    if (True(query.flags & QueryFlagBits::IsFinalValueSynced)) {
        if (write_short(static_cast<u32>(query.value))) {
            query.flags |= QueryFlagBits::IsGuestSynced;
        }
        return false;
    }
    return True(query.flags & QueryFlagBits::IsHostManaged) &&
           False(query.flags & QueryFlagBits::IsGuestSynced);
}

} // namespace VideoCommon::QueryPublication

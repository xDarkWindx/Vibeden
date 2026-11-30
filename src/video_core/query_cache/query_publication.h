// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

#include "video_core/query_cache/query_base.h"

namespace VideoCommon::QueryPublication {

/// Test hook point. The production build instantiates the sections with NoHook, an empty inline
/// function, so the hook costs neither a branch nor a call; a test passes a type of its own to hold
/// a thread inside a section (7.5.13).
struct NoHook {
    static void AfterDecision() noexcept {}
};

/// Publication of a report whose value arrives with the fence, in order, on the fencing thread.
/// The decision (not rewritten, not invalidated) and the write to guest memory form one section
/// under `mutex` (the cache mutex), so a newer report that publishes early in the meantime cannot
/// slip between R1's decision and R1's write. Returns whether the value was written.
/// `write` must not wait for the GPU, a fence or another lock.
template <typename Hook = NoHook, typename Mutex, typename Query, typename Write>
bool PublishDeferred(Mutex& mutex, Query& query, Write&& write) {
    std::scoped_lock lock{mutex};
    if (True(query.flags & (QueryFlagBits::IsRewritten | QueryFlagBits::IsInvalidated))) {
        return false;
    }
    Hook::AfterDecision();
    write();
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

} // namespace VideoCommon::QueryPublication

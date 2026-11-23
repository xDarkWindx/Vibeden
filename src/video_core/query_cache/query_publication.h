// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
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

/// SL-2 (release_landing=fenced; xDarkWindx/xLichx 1d471c6 query_cache.h 399-402: a fence-marked report is its own fence
/// operation and is never skipped for a newer report). Fence-marked reports a newer fence-marked report took the address
/// from: each still lands, in its fence's order, before the newer one overwrites it. A writer that wins the address out
/// of fence order (an early report, a report the back syncs, an invalidation) must reach them too, or one would land
/// after it. Kept under the cache mutex; empty while the policy is at-once. `Location` is the cache's stored location.
template <typename Location>
class InOrderReports {
public:
    void Add(u64 address, Location location) {
        entries.push_back({address, location});
    }
    /// Calls `func(location)` for each kept report whose word overlaps [begin, end) and forgets it.
    template <typename Func>
    void Take(u64 begin, u64 end, Func&& func) {
        std::erase_if(entries, [&](const Entry& entry) {
            if (entry.address < end && begin < entry.address + sizeof(u32)) {
                func(entry.location);
                return true;
            }
            return false;
        });
    }
    /// The report left the cache (it landed and its slot is freed).
    void Remove(const Location& location) {
        std::erase_if(entries, [&](const Entry& entry) { return Same(entry.location, location); });
    }
    [[nodiscard]] bool Empty() const {
        return entries.empty();
    }
    [[nodiscard]] std::size_t Size() const {
        return entries.size();
    }

private:
    struct Entry {
        u64 address;
        Location location;
    };
    [[nodiscard]] static bool Same(const Location& a, const Location& b) {
        if constexpr (requires { a.raw; }) {
            return a.raw == b.raw;
        } else {
            return a == b;
        }
    }
    std::vector<Entry> entries;
};

/// A write that wins [address, address + size) out of fence order (an early report: IsRewritten; an invalidation:
/// IsInvalidated) reaches the fence-marked reports kept there (under the cache mutex).
template <typename Location, typename Obtain>
void OutOfOrder(u64 address, u64 size, QueryFlagBits mark, InOrderReports<Location>& in_order, Obtain&& obtain) {
    if (in_order.Empty()) [[likely]] {
        return;
    }
    in_order.Take(address, address + size, [&](const Location& location) {
        if (auto* const query = obtain(location)) {
            query->flags |= mark;
        }
    });
}

/// The producer registers a report at `address`, whose word `old_location` (`old_query`) held (under the cache mutex).
/// A fence-marked newer report over a fence-marked older one with release_landing=fenced (`in_fence_order`): the older is
/// kept to land first (InOrderReports). Any other newer report wins out of fence order: the older is rewritten (not
/// written when its operation runs) and so is every fence-marked report still kept at the word.
template <typename Query, typename Location, typename Obtain>
void Supersede(Query& old_query, const Location& old_location, u64 address, bool in_fence_order,
               InOrderReports<Location>& in_order, Obtain&& obtain) {
    if (in_fence_order && True(old_query.flags & QueryFlagBits::IsFence)) {
        in_order.Add(address, old_location);
        return;
    }
    old_query.flags |= QueryFlagBits::IsRewritten;
    OutOfOrder(address, sizeof(u32), QueryFlagBits::IsRewritten, in_order, obtain);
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

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include "common/container/unordered_map.h"
#include <utility>
#include <vector>

#include "common/assert.h"
#include "common/bit_field.h"
#include "common/common_types.h"
#include "video_core/control/channel_state_cache.h"
#include "video_core/host1x/gpu_device_memory_manager.h"
#include "video_core/query_cache/query_base.h"
#include "video_core/query_cache/query_publication.h"
#include "video_core/query_cache/types.h"

namespace VideoCore {
class RasterizerInterface;
}

namespace Tegra {
class GPU;
}

namespace VideoCommon {

class ActiveReportPages; // video_core/page_ledger.h

struct LookupData {
    VAddr address;
    QueryBase* found_query;
};

template <typename Traits>
class QueryCacheBase : public VideoCommon::ChannelSetupCaches<VideoCommon::ChannelInfo> {
    using RuntimeType = typename Traits::RuntimeType;

public:
    union QueryLocation {
        BitField<27, 5, u32> stream_id;
        BitField<0, 27, u32> query_id;
        u32 raw;

        std::pair<size_t, size_t> unpack() const {
            return {static_cast<size_t>(stream_id.Value()), static_cast<size_t>(query_id.Value())};
        }
    };

    explicit QueryCacheBase(Tegra::GPU& gpu, VideoCore::RasterizerInterface& rasterizer_,
                            Tegra::MaxwellDeviceMemoryManager& device_memory_,
                            RuntimeType& runtime_);

    ~QueryCacheBase();

    /// docs/draw-path-plan.md 29 (PD-2 E4c): the render thread's view engine for this cache and its runtime.
    void UseView3DEngine(Tegra::Engines::Maxwell3D* engine);

    void InvalidateRegion(VAddr addr, std::size_t size) {
        IterateCache<true>(addr, size,
                           [this](QueryLocation location) { InvalidateQuery(location); });
    }

    /// docs/draw-path-plan.md 18.2 item 5, statistics only: whether a cached query lies in the range (InvalidateRegion
    /// would drop it). Takes the cache lock; changes nothing.
    [[nodiscard]] bool AnyQueryIn(VAddr addr, std::size_t size) {
        bool found = false;
        IterateCache<false>(addr, size, [&found](QueryLocation) { found = true; });
        return found;
    }

    void FlushRegion(VAddr addr, std::size_t size, const char* caller = "FlushRegion") {
        bool result = false;
        u64 max_dirty_seq = 0;
        bool missing_seq = false;
        u32 first_stream = 0xFFFFFFFFu;
        u32 first_flags = 0;
        DAddr first_addr = 0;
        // No early exit: SemiFlushQueryDirty writes final values back for every query of the range.
        IterateCache<false>(addr, size, [this, &result, &max_dirty_seq, &missing_seq, &first_stream,
                                         &first_flags, &first_addr](QueryLocation location) {
            u64 dirty_seq = 0;
            u32 dirty_flags = 0;
            DAddr dirty_addr = 0;
            if (SemiFlushQueryDirtyWithSeq(location, dirty_seq, dirty_flags, dirty_addr)) {
                result = true;
                if (first_stream == 0xFFFFFFFFu) {
                    first_stream = static_cast<u32>(location.stream_id.Value());
                    first_flags = dirty_flags;
                    first_addr = dirty_addr;
                }
                if (dirty_seq == 0) {
                    missing_seq = true;
                } else if (dirty_seq > max_dirty_seq) {
                    max_dirty_seq = dirty_seq;
                }
            }
        });
        if (result) {
            RequestGuestHostSyncForSeq(missing_seq ? u64{0} : max_dirty_seq, caller, first_stream,
                                       first_flags, first_addr, size);
        }
    }

    enum class NonBlockingFlushStatus : u8 {
        Ready,
        PendingCommitted,
        PendingUncommitted,
    };

    /// Non-blocking variant of FlushRegion for low-accuracy occlusion predicates: semi-flushes any
    /// already-synced queries in [addr, addr + size) and reports whether any remaining dirty query
    /// is still uncommitted (commit_seq == 0, needs an async fence seal) or already committed.
    [[nodiscard]] NonBlockingFlushStatus TryFlushRegionNonBlocking(VAddr addr, std::size_t size) {
        bool pending = false;
        bool has_uncommitted = false;
        IterateCache<false>(addr, size, [this, &pending, &has_uncommitted](QueryLocation location) {
            u64 dirty_seq = 0;
            u32 dirty_flags = 0;
            DAddr dirty_addr = 0;
            if (SemiFlushQueryDirtyWithSeq(location, dirty_seq, dirty_flags, dirty_addr)) {
                pending = true;
                if (dirty_seq == 0) {
                    has_uncommitted = true;
                }
            }
        });
        if (!pending) {
            return NonBlockingFlushStatus::Ready;
        }
        return has_uncommitted ? NonBlockingFlushStatus::PendingUncommitted
                               : NonBlockingFlushStatus::PendingCommitted;
    }

    static u64 BuildMask(std::span<const QueryType> types) {
        u64 mask = 0;
        for (auto query_type : types) {
            mask |= 1ULL << (static_cast<u64>(query_type));
        }
        return mask;
    }

    /// Return true when a CPU region is modified from the GPU
    [[nodiscard]] bool IsRegionGpuModified(VAddr addr, size_t size) {
        bool result = false;
        IterateCache<false>(addr, size, [this, &result](QueryLocation location) {
            result |= IsQueryDirty(location);
            return result;
        });
        return result;
    }

    void PrepareCounter(QueryType counter_type);

    void CounterEnable(QueryType counter_type, bool is_enabled);

    void CounterReset(QueryType counter_type);

    void CounterClose(QueryType counter_type);

    /// `fences_delayed`: the decision of the caller (VideoCommon::FencesDelayed(), read once where the report was decided),
    /// which this does not read again (docs/critical-path-study.md 10.135 Q1-B1).
    void CounterReport(GPUVAddr addr, QueryType counter_type, QueryPropertiesFlags flags,
                       u32 payload, u32 subreport, bool fences_delayed);
    /// CounterReport at a device address the caller already translated (docs/draw-path-plan.md 30.3, C3-B2: a puller
    /// release bound to the translation the split's front used for its note). Returns whether the report was published at
    /// once, on this thread, before returning (QueryPublication::PublishesAtOnce, or the early write of a Payload report with
    /// no fence); false when it waits for a fence or for a later synchronization (10.135 Q1-B1).
    bool CounterReportAt(DAddr cpu_addr, QueryType counter_type, QueryPropertiesFlags flags, u32 payload,
                         u32 subreport, bool fences_delayed);

    void NotifyWFI();

    bool AccelerateHostConditionalRendering();

    // Async downloads
    void CommitAsyncFlushes();

    bool HasUncommittedFlushes() const;

    /// docs/critical-path-study.md 10.178 FN2-B1 (posted_fence=post), with the owners of streamer_owner.h. Item 2, the back
    /// thread at the post: whether its own streamers have nothing pending (HasPendingSync and HasUnsyncedQueries, read by the
    /// owner). Otherwise the fence reaches the render thread (reason "guest queries").
    [[nodiscard]] bool BackStreamersQuiet() const;
    /// Item 3, the render thread playing a posted fence: CommitAsyncFlushes over the render thread's streamers only (by item 2
    /// the back's have nothing up to the packet), with UnregisterPending's operation handed to `append` (the fence manager's
    /// list, which is the render thread's: FN1-B2) instead of RasterizerInterface::SyncOperation, which would reach R.
    /// A plain pointer and context, not a member template: the fence manager's translation units do not see the definitions
    /// of query_cache.h (they are instantiated with the cache).
    using AppendOperation = void (*)(void* context, std::function<void()>&& operation);
    void CommitRenderAsyncFlushes(AppendOperation append, void* context);
    /// Item 3: HasUncommittedFlushes over the render thread's streamers only.
    [[nodiscard]] bool HasUncommittedRenderFlushes() const;

    bool ShouldWaitAsyncFlushes();

    void PopAsyncFlushes();

    void NotifySegment(bool resume);

    void BindToChannel(s32 id) override;

    /// Count report operations not yet finished, per address (exact_query_flush), and per page in the page ledger's
    /// active report owner `pages` when given (docs/critical-path-study.md 10.147 U4-B2: whenever the render thread runs).
    /// `count_feeds`: each operation counted is also counted in RenderMarks::counters.report_feeds (the cost of feeding
    /// with exact_query_flush off). Set once, before any report.
    void SetTrackActiveQueries(bool on, ActiveReportPages* pages = nullptr, bool count_feeds = false) noexcept;
    /// Whether a counted report operation over [addr, addr + size) has not finished yet. With no tracking it answers
    /// true (nothing says otherwise); a range of 64 words or more asks the pages (true without them).
    [[nodiscard]] bool HasActiveQueryInRange(DAddr addr, u64 size) const noexcept;

protected:
    /// O(1) bitmask-indexed page table for cached queries within a single 4 KiB device page.
    /// Avoids O(N) hash-table scans in IterateCache/FlushRegion when hundreds of occlusion
    /// queries share one page while keeping exact support for arbitrary unaligned offsets.
    struct QueryPageTable {
        static_assert(Core::DEVICE_PAGESIZE == 4096, "QueryPageTable assumes 4 KiB device pages");
        static constexpr u32 AlignedWords = 1024;
        static constexpr u32 MaskChunks = AlignedWords / 64;
        using Entry = std::pair<u32, QueryLocation>;
        using iterator = Entry*;

        std::array<u64, MaskChunks> aligned_mask{};
        std::unique_ptr<std::array<Entry, AlignedWords>> aligned_entries;
        std::vector<Entry> unaligned;

        [[nodiscard]] iterator end() noexcept {
            return nullptr;
        }

        [[nodiscard]] iterator find(u32 offset) noexcept {
            if ((offset & 3U) == 0 && offset < Core::DEVICE_PAGESIZE) [[likely]] {
                const u32 idx = offset >> 2;
                if (aligned_entries && ((aligned_mask[idx >> 6] >> (idx & 63U)) & 1ULL) != 0) {
                    return &(*aligned_entries)[idx];
                }
                return nullptr;
            }
            for (auto& entry : unaligned) {
                if (entry.first == offset) {
                    return &entry;
                }
            }
            return nullptr;
        }

        void insert_or_assign(u32 offset, QueryLocation loc) {
            if ((offset & 3U) == 0 && offset < Core::DEVICE_PAGESIZE) [[likely]] {
                if (!aligned_entries) [[unlikely]] {
                    aligned_entries = std::make_unique<std::array<Entry, AlignedWords>>();
                }
                const u32 idx = offset >> 2;
                (*aligned_entries)[idx] = {offset, loc};
                aligned_mask[idx >> 6] |= u64{1} << (idx & 63U);
                return;
            }
            for (auto& entry : unaligned) {
                if (entry.first == offset) {
                    entry.second = loc;
                    return;
                }
            }
            unaligned.emplace_back(offset, loc);
        }

        void erase(iterator it) noexcept {
            if (it == nullptr) {
                return;
            }
            const u32 offset = it->first;
            if ((offset & 3U) == 0 && offset < Core::DEVICE_PAGESIZE && aligned_entries) [[likely]] {
                const u32 idx = offset >> 2;
                if (it == &(*aligned_entries)[idx]) [[likely]] {
                    aligned_mask[idx >> 6] &= ~(u64{1} << (idx & 63U));
                    return;
                }
            }
            for (auto iter = unaligned.begin(); iter != unaligned.end(); ++iter) {
                if (&(*iter) == it) {
                    unaligned.erase(iter);
                    return;
                }
            }
        }
    };

    template <bool remove_from_cache, typename Func>
    void IterateCache(VAddr addr, std::size_t size, Func&& func) {
        // invoke_result_t: the struct itself (invoke_result) never equals bool, so no callback stopped the walk
        // (inherited). A callback that returns true ends it.
        static constexpr bool RETURNS_BOOL =
            std::is_same_v<std::invoke_result_t<Func, QueryLocation>, bool>;
        if (size == 0) {
            return;
        }
        const u64 addr_begin = addr;
        const u64 addr_end = addr_begin + size;

        const auto [page_begin, page_end] =
            QueryPublication::CachePageRange(addr_begin, size, Core::DEVICE_PAGEBITS);
        std::scoped_lock lock(cache_mutex);
        for (u64 page = page_begin; page <= page_end; ++page) {
            const auto it = cached_queries.find(page);
            if (it == std::end(cached_queries)) {
                continue;
            }
            const u64 page_start = page << Core::DEVICE_PAGEBITS;
            // Every report spans at most kLongReportBytes (16 bytes), so only offsets in
            // [min_off, max_off) can possibly overlap [addr_begin, addr_end).
            constexpr u64 max_span_minus_1 = QueryPublication::kLongReportBytes - 1;
            const u32 min_off = addr_begin > page_start + max_span_minus_1
                                    ? static_cast<u32>((std::min<u64>)(Core::DEVICE_PAGESIZE,
                                                                       addr_begin - page_start - max_span_minus_1))
                                    : 0U;
            const u32 max_off =
                addr_end > page_start
                    ? static_cast<u32>((std::min<u64>)(Core::DEVICE_PAGESIZE, addr_end - page_start))
                    : 0U;
            if (min_off >= max_off) {
                continue;
            }
            const auto in_range = [this, page_start, addr_begin, addr_end](
                                      const u32 query_offset, const QueryLocation location) {
                return QueryPublication::ReportOverlaps(
                    page_start + query_offset, QueryHasTimestamp(location), addr_begin, addr_end);
            };
            auto& contents = it->second;
            if (contents.aligned_entries) [[likely]] {
                const u32 first_word = (min_off + 3U) >> 2;
                const u32 end_word = (max_off + 3U) >> 2;
                if (first_word < end_word) {
                    const u32 first_chunk = first_word >> 6;
                    const u32 last_chunk = (end_word - 1U) >> 6;
                    for (u32 chunk = first_chunk; chunk <= last_chunk; ++chunk) {
                        u64 mask = contents.aligned_mask[chunk];
                        if (chunk == first_chunk) {
                            mask &= (~u64{0}) << (first_word & 63U);
                        }
                        if (chunk == last_chunk) {
                            const u32 rem = end_word & 63U;
                            if (rem != 0) {
                                mask &= (u64{1} << rem) - 1U;
                            }
                        }
                        while (mask != 0) {
                            const u32 bit = static_cast<u32>(std::countr_zero(mask));
                            mask &= mask - 1U;
                            const u32 word_idx = (chunk << 6) | bit;
                            auto& query = (*contents.aligned_entries)[word_idx];
                            if (!in_range(query.first, query.second)) {
                                continue;
                            }
                            const QueryLocation loc = query.second;
                            if constexpr (remove_from_cache) {
                                contents.aligned_mask[chunk] &= ~(u64{1} << bit);
                            }
                            if constexpr (RETURNS_BOOL) {
                                if (func(loc)) {
                                    return;
                                }
                            } else {
                                func(loc);
                            }
                        }
                    }
                }
            }
            if (!contents.unaligned.empty()) [[unlikely]] {
                for (size_t i = 0; i < contents.unaligned.size();) {
                    auto& query = contents.unaligned[i];
                    if (!in_range(query.first, query.second)) {
                        ++i;
                        continue;
                    }
                    const QueryLocation loc = query.second;
                    if constexpr (remove_from_cache) {
                        contents.unaligned.erase(contents.unaligned.begin() + static_cast<std::ptrdiff_t>(i));
                    } else {
                        ++i;
                    }
                    if constexpr (RETURNS_BOOL) {
                        if (func(loc)) {
                            return;
                        }
                    } else {
                        func(loc);
                    }
                }
            }
        }
    }

    using ContentCache = ::Common::unordered_map<u64, QueryPageTable>;

    void InvalidateQuery(QueryLocation location);
    bool QueryHasTimestamp(QueryLocation location) const;
    /// SL-2 (release_landing=fenced): InvalidateRegion for the fence-marked reports kept to land in order.
    bool IsQueryDirty(QueryLocation location);
    bool SemiFlushQueryDirty(QueryLocation location);
    bool SemiFlushQueryDirtyWithSeq(QueryLocation location, u64& out_seq, u32& out_flags,
                                    DAddr& out_addr);
    void RequestGuestHostSync();
    void RequestGuestHostSyncForSeq(u64 target_seq, const char* caller, u32 stream_id, u32 flags,
                                    DAddr addr, std::size_t size);
    void UnregisterPending();
    /// NotifyWFI and CommitAsyncFlushes over the streamers of `mask` (all of them, or the render thread's: FN2-B1 item 3).
    /// `sync_operation` takes UnregisterPending's operation.
    void NotifyWFIIn(u64 mask);
    template <class SyncOperation>
    void CommitAsyncFlushesIn(u64 mask, SyncOperation&& sync_operation);
    [[nodiscard]] bool HasUncommittedFlushesIn(u64 mask) const;

    /// docs/draw-path-plan.md 23 (RR1 item 3): what the operation CounterReport hands to the fence manager does when it
    /// runs (the value of the report written to guest memory, and its registration).
    template <typename Streamer, typename Query>
    void FinishCounterReport(bool is_synced, Streamer* streamer, Query* query_base, QueryLocation query_location,
                             u8* pointer, u8* pointer_timestamp, u64 early_page, u32 early_offset);

    ::Common::unordered_map<u64, QueryPageTable> cached_queries;
    std::mutex cache_mutex;

    struct QueryCacheBaseImpl;
    friend struct QueryCacheBaseImpl;
    friend RuntimeType;

    std::unique_ptr<QueryCacheBaseImpl> impl;
};

} // namespace VideoCommon

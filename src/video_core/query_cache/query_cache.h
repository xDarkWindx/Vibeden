// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <memory>
#include <mutex>
#include "common/container/unordered_map.h"
#include <utility>

#include "common/assert.h"
#include "common/common_types.h"
#include "common/logging.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/gpu.h"
#include "video_core/host1x/gpu_device_memory_manager.h"
#include "video_core/lot_census.h"
#include "video_core/memory_manager.h"
#include "video_core/query_cache/bank_base.h"
#include "video_core/query_cache/query_base.h"
#include "video_core/query_cache/query_cache_base.h"
#include "video_core/query_cache/query_publication.h"
#include "video_core/query_cache/query_stream.h"
#include "video_core/query_cache/streamer_owner.h"
#include "video_core/query_cache/types.h"
#include "core/policy_registry.h"
#include "video_core/quiet_pages.h"
#include "video_core/ring_shortcuts.h"
#include "video_core/accuracy_parts.h"
#include "video_core/back_thread_stats.h"
#include "common/log_budget.h"
#include "video_core/engines/acquire_answer.h"
#include "video_core/front_wake.h"

namespace VideoCommon {

using Maxwell = Tegra::Engines::Maxwell3D;

struct SyncValuesStruct {
    VAddr address;
    u64 value;
    u64 size;

    static constexpr bool GeneratesBaseBuffer = true;
};

template <typename Traits>
class GuestStreamer : public SimpleStreamer<GuestQuery> {
public:
    using RuntimeType = typename Traits::RuntimeType;

    GuestStreamer(size_t id_, RuntimeType& runtime_)
        : SimpleStreamer<GuestQuery>(id_), runtime{runtime_} {}

    virtual ~GuestStreamer() = default;

    size_t WriteCounter(VAddr address, bool has_timestamp, u32 value,
                        std::optional<u32> subreport = std::nullopt) override {
        auto new_id = BuildQuery(has_timestamp, address, static_cast<u64>(value));
        pending_sync.push_back(new_id);
        VideoCommon::LotCensus::NoteAdd(VideoCommon::LotCensus::Lot::QueryGuest); // EDEN_LOT_CENSUS (SB1): a payload report, on E
        return new_id;
    }

    bool HasPendingSync() const override {
        return !pending_sync.empty();
    }

    void SyncWrites() override {
        if (pending_sync.empty()) {
            return;
        }
        std::vector<SyncValuesStruct> sync_values;
        sync_values.reserve(pending_sync.size());
        TakePendingSync([&](const SyncValuesStruct& value) { sync_values.push_back(value); });
        if (sync_capture != nullptr) [[unlikely]] {
            sync_capture->insert(sync_capture->end(), sync_values.begin(), sync_values.end());
        }
        if (sync_values.size() > 0) {
            runtime.template SyncValues<SyncValuesStruct>(sync_values);
        }
    }

    /// docs/critical-path-study.md 10.129 W1 (wfi_guest_sync). Every member below is E's, as SyncWrites and WriteCounter
    /// are: the guest streamer is written only by Payload reports, which run on E (or on the thread holding E's methods);
    /// the render thread plays samples reports only.
    ///
    /// carry: takes what SyncWrites would write now, in its order and with its filter (a rewritten or invalidated report is
    /// left out), marks each one taken host-synced and empties the pending list, as SyncWrites does; `visit(value)` gets
    /// each value instead of the copy SyncWrites records (a posted WFI carries them to the render thread).
    template <typename Visit>
    void TakePendingSync(Visit&& visit) {
        // EDEN_LOT_CENSUS (SB1): who takes the payload lot (SyncWrites inside a fence commit or a WFI, or W1's carry).
        VideoCommon::LotCensus::NoteCommit(VideoCommon::LotCensus::Lot::QueryGuest, !pending_sync.empty());
        for (size_t pending_id : pending_sync) {
            auto& query = this->SlotAt(pending_id);
            if (SkipsSync(query)) {
                continue;
            }
            query.flags |= QueryFlagBits::IsHostSynced;
            visit(SyncValueOf(query));
        }
        pending_sync.clear();
    }
    /// verify: what TakePendingSync would take now, with the id of each, changing nothing.
    template <typename Visit>
    void PeekPendingSync(Visit&& visit) const {
        for (size_t pending_id : pending_sync) {
            const auto& query = this->SlotAt(pending_id);
            if (!SkipsSync(query)) {
                visit(pending_id, SyncValueOf(query));
            }
        }
    }
    /// verify: whether the report a peek returned is still one SyncWrites writes (a guest CPU write may have invalidated it
    /// since; the flags are atomic).
    [[nodiscard]] bool StillSyncs(size_t query_id) const {
        return !SkipsSync(this->SlotAt(query_id));
    }
    /// verify: while set, SyncWrites appends what it writes to `capture` (nullptr ends it).
    void SetSyncCapture(std::vector<SyncValuesStruct>* capture) {
        sync_capture = capture;
    }

private:
    /// SyncWrites' filter: a report rewritten by a newer one, or invalidated, writes nothing.
    [[nodiscard]] static bool SkipsSync(const GuestQuery& query) {
        return True(query.flags & QueryFlagBits::IsRewritten) || True(query.flags & QueryFlagBits::IsInvalidated);
    }
    [[nodiscard]] static SyncValuesStruct SyncValueOf(const GuestQuery& query) {
        return SyncValuesStruct{
            .address = query.guest_address,
            .value = query.value,
            .size = static_cast<u64>(True(query.flags & QueryFlagBits::HasTimestamp) ? 8 : 4)};
    }

    RuntimeType& runtime;
    std::deque<size_t> pending_sync;
    std::vector<SyncValuesStruct>* sync_capture{};
};

template <typename Traits>
class StubStreamer : public GuestStreamer<Traits> {
public:
    using RuntimeType = typename Traits::RuntimeType;

    StubStreamer(size_t id_, RuntimeType& runtime_, u32 stub_value_)
        : GuestStreamer<Traits>(id_, runtime_), stub_value{stub_value_} {}

    ~StubStreamer() override = default;

    size_t WriteCounter(VAddr address, bool has_timestamp, [[maybe_unused]] u32 value,
                        std::optional<u32> subreport = std::nullopt) override {
        size_t new_id =
            GuestStreamer<Traits>::WriteCounter(address, has_timestamp, stub_value, subreport);
        return new_id;
    }

private:
    u32 stub_value;
};

template <typename Traits>
struct QueryCacheBase<Traits>::QueryCacheBaseImpl {
    using RuntimeType = typename Traits::RuntimeType;

    QueryCacheBaseImpl(QueryCacheBase<Traits>* owner_, VideoCore::RasterizerInterface& rasterizer_,
                       Tegra::MaxwellDeviceMemoryManager& device_memory_, RuntimeType& runtime_,
                       Tegra::GPU& gpu_)
        : owner{owner_}, rasterizer{rasterizer_}, device_memory{device_memory_}, runtime{runtime_},
          gpu{gpu_} {
        streamer_mask = 0;
        for (size_t i = 0; i < static_cast<size_t>(QueryType::MaxQueryTypes); i++) {
            streamers[i] = runtime.GetStreamerInterface(static_cast<QueryType>(i));
            if (streamers[i]) {
                streamer_mask |= 1ULL << streamers[i]->GetId();
                owners.Note(streamers[i]->GetId(), StreamerOwnership::OwnerOf(static_cast<QueryType>(i)));
            }
        }
        if (owners.conflicting != 0) [[unlikely]] {
            // Nothing fails silently (docs/critical-path-study.md 10.178 FN2-B1 item 1): a streamer two types map to with
            // different owners is kept with the back (the render thread never commits it at a posted fence).
            LOG_ERROR(HW_GPU,
                      "[FencePost] query streamers {:#x} are mapped from report types of both owners; they are kept with "
                      "the back thread",
                      owners.conflicting);
        }
    }

    template <typename Func>
    void ForEachStreamerIn(u64 mask, Func&& func) {
        // invoke_result_t, as in IterateCache: a callback that returns true ends the walk (it never did).
        static constexpr bool RETURNS_BOOL =
            std::is_same_v<std::invoke_result_t<Func, StreamerInterface*>, bool>;
        while (mask != 0) {
            size_t position = std::countr_zero(mask);
            mask &= ~(1ULL << position);
            if constexpr (RETURNS_BOOL) {
                if (func(streamers[position])) {
                    return;
                }
            } else {
                func(streamers[position]);
            }
        }
    }

    template <typename Func>
    void ForEachStreamer(Func&& func) {
        ForEachStreamerIn(streamer_mask, func);
    }

    QueryBase* ObtainQuery(QueryCacheBase<Traits>::QueryLocation location) {
        size_t which_stream = location.stream_id.Value();
        auto* streamer = streamers[which_stream];
        if (!streamer) {
            return nullptr;
        }
        return streamer->GetQuery(location.query_id.Value());
    }

    QueryCacheBase<Traits>* owner;
    VideoCore::RasterizerInterface& rasterizer;
    Tegra::MaxwellDeviceMemoryManager& device_memory;
    RuntimeType& runtime;
    Tegra::GPU& gpu;
    std::array<StreamerInterface*, static_cast<size_t>(QueryType::MaxQueryTypes)> streamers;
    u64 streamer_mask;
    /// docs/critical-path-study.md 10.178 FN2-B1 item 1: the streamers of each side (streamer_owner.h), set once here.
    StreamerOwnership::Masks owners{};
    std::mutex flush_guard;
    std::deque<u64> flushes_pending;
    struct ReportOperation {
        QueryCacheBase* cache;
        QueryBase* query_base;
        u8* pointer;
        u8* pointer_timestamp;
        DAddr cpu_addr;
        u32 location; ///< QueryLocation::raw; the small members last, so that they share one word
        bool is_synced;
        bool tracked;       ///< exact_query_flush: counted in active_query_buckets at creation
        bool has_timestamp; ///< the bytes it counted: 16 with a timestamp, 4 otherwise
        void operator()() const {
            QueryLocation query_location{};
            query_location.raw = location;
            auto* const op_streamer = cache->impl->streamers[query_location.stream_id.Value()];
            cache->FinishCounterReport(is_synced, op_streamer, query_base, query_location, pointer, pointer_timestamp,
                                       cpu_addr >> Core::DEVICE_PAGEBITS,
                                       static_cast<u32>(cpu_addr & Core::DEVICE_PAGEMASK));
            if (tracked) {
                // Landed (memcpy before, release here) or dropped as Invalidated/Suppressed.
                cache->impl->NoteActiveQuery(cpu_addr, has_timestamp, false);
            }
        }
    };
    static_assert(sizeof(ReportOperation) <= 48);
    static_assert(std::is_trivially_copyable_v<ReportOperation>);
    static_assert(std::is_nothrow_move_constructible_v<ReportOperation>);
    std::shared_ptr<std::vector<ReportOperation>> active_report_run;
    u64 active_report_run_stamp{};

    std::vector<QueryCacheBase<Traits>::QueryLocation> pending_unregister;

    /// exact_query_flush (policy): the report operations made but not finished yet, counted per hashed word of
    /// their bytes (a collision only answers "active": safe). Counted only while `track_active_queries` holds, which the
    /// rasterizer sets once before any report.
    static constexpr std::size_t ActiveQueryBuckets = 32768;
    static constexpr std::size_t ActiveQueryMask = ActiveQueryBuckets - 1;
    std::array<std::atomic<u32>, ActiveQueryBuckets> active_query_buckets{};
    bool track_active_queries{};
    /// docs/critical-path-study.md 10.147 U4-B2: the page ledger's active report owner, changed where the words are
    /// (null: not fed). The ledger keeps it past this cache, until the next session begins.
    ActiveReportPages* active_report_pages{};
    bool count_report_feeds{};

    void NoteActiveQuery(DAddr cpu_addr, bool has_timestamp, bool add) noexcept {
        const u64 bytes = has_timestamp ? 16 : 4;
        for (u64 w = cpu_addr >> 2; w <= (cpu_addr + bytes - 1) >> 2; ++w) {
            if (add) {
                active_query_buckets[w & ActiveQueryMask].fetch_add(1, std::memory_order_release);
            } else {
                active_query_buckets[w & ActiveQueryMask].fetch_sub(1, std::memory_order_release);
            }
        }
        if (active_report_pages != nullptr) {
            if (add) {
                active_report_pages->Add(cpu_addr, bytes);
            } else {
                active_report_pages->Remove(cpu_addr, bytes);
            }
        }
        if (add && count_report_feeds) {
            RenderMarks::counters.report_feeds.fetch_add(1, std::memory_order_relaxed);
        }
    }
    [[nodiscard]] bool HasActiveQueryInRange(DAddr addr, u64 size) const noexcept {
        if (size == 0) {
            return false;
        }
        if (!track_active_queries) {
            return true; // 10.147 U4-B2: an index not fed says nothing, so the report may be active
        }
        const u64 first = addr >> 2;
        const u64 last = (addr + size - 1) >> 2;
        if (last - first >= 64) {
            // A wide range asks the ledger by page instead of answering "active" by size (U4-B2).
            return active_report_pages == nullptr || active_report_pages->Any(addr, size);
        }
        for (u64 w = first; w <= last; ++w) {
            if (active_query_buckets[w & ActiveQueryMask].load(std::memory_order_acquire) != 0) {
                return true;
            }
        }
        return false;
    }
};

template <typename Traits>
QueryCacheBase<Traits>::QueryCacheBase(Tegra::GPU& gpu_,
                                       VideoCore::RasterizerInterface& rasterizer_,
                                       Tegra::MaxwellDeviceMemoryManager& device_memory_,
                                       RuntimeType& runtime_)
    : cached_queries{} {
    impl = std::make_unique<QueryCacheBase<Traits>::QueryCacheBaseImpl>(
        this, rasterizer_, device_memory_, runtime_, gpu_);
}

template <typename Traits>
QueryCacheBase<Traits>::~QueryCacheBase() = default;

template <typename Traits>
void QueryCacheBase<Traits>::PrepareCounter(QueryType counter_type) {
    impl->streamers[static_cast<size_t>(counter_type)]->PrepareCounter();
}

template <typename Traits>
void QueryCacheBase<Traits>::CounterEnable(QueryType counter_type, bool is_enabled) {
    size_t index = static_cast<size_t>(counter_type);
    StreamerInterface* streamer = impl->streamers[index];
    if (!streamer) [[unlikely]] {
        UNREACHABLE();
        return;
    }
    if (is_enabled) {
        streamer->StartCounter();
    } else {
        streamer->PauseCounter();
    }
}

template <typename Traits>
void QueryCacheBase<Traits>::CounterClose(QueryType counter_type) {
    size_t index = static_cast<size_t>(counter_type);
    StreamerInterface* streamer = impl->streamers[index];
    if (!streamer) [[unlikely]] {
        UNREACHABLE();
        return;
    }
    streamer->CloseCounter();
}

template <typename Traits>
void QueryCacheBase<Traits>::CounterReset(QueryType counter_type) {
    size_t index = static_cast<size_t>(counter_type);
    StreamerInterface* streamer = impl->streamers[index];
    if (!streamer) [[unlikely]] {
        UNIMPLEMENTED();
        return;
    }
    streamer->ResetCounter();
}

template <typename Traits>
void QueryCacheBase<Traits>::UseView3DEngine(Tegra::Engines::Maxwell3D* engine) {
    this->UseMaxwell3D(engine);
    impl->runtime.Bind3DEngine(engine);
}

template <typename Traits>
void QueryCacheBase<Traits>::BindToChannel(s32 id) {
    VideoCommon::ChannelSetupCaches<VideoCommon::ChannelInfo>::BindToChannel(id);
    impl->runtime.Bind3DEngine(maxwell3d);
}

template <typename Traits>
void QueryCacheBase<Traits>::SetTrackActiveQueries(bool on, ActiveReportPages* pages, bool count_feeds) noexcept {
    impl->track_active_queries = on;
    impl->active_report_pages = on ? pages : nullptr;
    impl->count_report_feeds = on && count_feeds;
}

template <typename Traits>
bool QueryCacheBase<Traits>::HasActiveQueryInRange(DAddr addr, u64 size) const noexcept {
    return impl->HasActiveQueryInRange(addr, size);
}

template <typename Traits>
template <typename Streamer, typename Query>
void QueryCacheBase<Traits>::FinishCounterReport(bool is_synced, Streamer* streamer, Query* query_base,
                                                 QueryLocation query_location, u8* pointer, u8* pointer_timestamp,
                                                 u64 early_page, u32 early_offset) {
    const auto write = [this, query_base, pointer, pointer_timestamp, early_page, early_offset] {
        // docs/draw-path-plan.md 27 (the QMD feed): the words land here; a producer's scope on the split's back
        // publishes them for the front (nothing outside a scope: a deferred operation on another thread).
        const u64 device = (early_page << Core::DEVICE_PAGEBITS) | early_offset;
        const bool has_timestamp = True(query_base->flags & QueryFlagBits::HasTimestamp);
        if (pointer == nullptr || (has_timestamp && pointer_timestamp == nullptr)) [[unlikely]] {
            static Common::LogBudget budget{16};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(HW_GPU,
                          "FinishCounterReport skipped write: unmapped guest address {:#x} (has_timestamp={}, {} in this session)",
                          device, has_timestamp, note.total);
            }
            return;
        }
        const auto uniform_write = impl->rasterizer.BeginExternalUniformWrite();
        if (has_timestamp) {
            u64 timestamp = impl->gpu.GetTicks();
            std::memcpy(pointer_timestamp, &timestamp, sizeof(timestamp));
            std::memcpy(pointer, &query_base->value, sizeof(query_base->value));
            impl->rasterizer.NoteExternalUniformWrite(device, sizeof(u64) * 2);
            Tegra::Engines::AcquireAnswer::PublishLandedReport(device, query_base->value, true);
        } else {
            u32 value = static_cast<u32>(query_base->value);
            std::memcpy(pointer, &value, sizeof(value));
            impl->rasterizer.NoteExternalUniformWrite(device, sizeof(value));
            Tegra::Engines::AcquireAnswer::PublishLandedReport(device, value, false);
        }
    };
    // Early (final at creation, producer thread): the report registered at this address, if any,
    // is marked rewritten and unregistered, then the value is written. Deferred (fencing thread):
    // decision and write are one section under the cache mutex (7.5.13).
    const auto outcome = VideoCommon::QueryPublication::FinishReport(
        is_synced, cache_mutex, cached_queries, early_page, early_offset,
        [this](QueryLocation loc) { return impl->ObtainQuery(loc); }, *streamer, *query_base, write);
    if (outcome == VideoCommon::QueryPublication::Outcome::NotFinal) [[unlikely]] {
        LOG_ERROR(HW_GPU, "Query report value not synchronized. Consider increasing GPU accuracy.");
    }
    // SL-2 (AGENTS.md 5.1): a deferred report the publication drops (the guest invalidated the address, or a newer report
    // won it) is counted, and logged when a suspended channel waits for that word: its release never lands.
    if (outcome == VideoCommon::QueryPublication::Outcome::Invalidated ||
        outcome == VideoCommon::QueryPublication::Outcome::Suppressed) [[unlikely]] {
        const bool invalidated = outcome == VideoCommon::QueryPublication::Outcome::Invalidated;
        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium release landing line (3.38)
            VideoCommon::BackStats::Add(invalidated ? VideoCommon::BackStats::shared.report_dropped_invalidated
                                                    : VideoCommon::BackStats::shared.report_dropped_suppressed,
                                        1);
        }
        const u64 device = (early_page << Core::DEVICE_PAGEBITS) | early_offset;
        if (VideoCommon::FrontWake::SessionWords().Waits(device)) {
            static Common::LogBudget budget{16};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(HW_GPU,
                          "[ReleaseLanding] a report to {:#x}, which a suspended channel waits for, was dropped ({}): its "
                          "value {:#x} never lands; {} in this session",
                          device, invalidated ? "the address was invalidated" : "a newer report won the address",
                          static_cast<u32>(query_base->value), note.total);
            }
        }
    }
    if (!is_synced) [[likely]] {
        impl->pending_unregister.push_back(query_location);
    }
}

template <typename Traits>
void QueryCacheBase<Traits>::CounterReport(GPUVAddr addr, QueryType counter_type,
                                           QueryPropertiesFlags flags, u32 payload, u32 subreport,
                                           bool fences_delayed) {
    auto cpu_addr_opt = gpu_memory->GpuToCpuAddress(addr);
    if (!cpu_addr_opt) [[unlikely]] {
        return;
    }
    CounterReportAt(*cpu_addr_opt, counter_type, flags, payload, subreport, fences_delayed);
}

template <typename Traits>
bool QueryCacheBase<Traits>::CounterReportAt(DAddr cpu_addr, QueryType counter_type, QueryPropertiesFlags flags,
                                             u32 payload, u32 subreport, bool fences_delayed) {
    const bool has_timestamp = True(flags & QueryPropertiesFlags::HasTimeout);
    const bool is_fence = True(flags & QueryPropertiesFlags::IsAFence);
    size_t streamer_id = static_cast<size_t>(counter_type);
    auto* streamer = impl->streamers[streamer_id];
    if (streamer == nullptr) [[unlikely]] {
        counter_type = QueryType::Payload;
        payload = 1U;
        streamer_id = static_cast<size_t>(counter_type);
        streamer = impl->streamers[streamer_id];
    }
    const size_t new_query_id = streamer->WriteCounter(cpu_addr, has_timestamp, payload, subreport);
    auto* query = streamer->GetQuery(new_query_id);
    if (is_fence) {
        query->flags |= QueryFlagBits::IsFence;
    }
    QueryLocation query_location{};
    query_location.stream_id.Assign(static_cast<u32>(streamer_id));
    query_location.query_id.Assign(static_cast<u32>(new_query_id));
    const auto gen_caching_indexing = [](VAddr cur_addr) {
        return std::make_pair<u64, u32>(cur_addr >> Core::DEVICE_PAGEBITS,
                                        static_cast<u32>(cur_addr & Core::DEVICE_PAGEMASK));
    };
    u8* pointer = impl->device_memory.template GetPointer<u8>(cpu_addr);
    u8* pointer_timestamp = impl->device_memory.template GetPointer<u8>(cpu_addr + 8);
    // The release-early concession of the relaxed fence behaviour (the operation runs on the producer
    // right away, with no registration) applies only to reports whose value is final at creation, as
    // Payload is. An accumulated report (samples) follows the normal path even with IsAFence: it is
    // registered, receives rewrites and invalidations, and publishes its final value in fencing order (7.5.9).
    const bool final_at_creation = True(query->flags & QueryFlagBits::IsFinalValueSynced);
    // docs/critical-path-study.md 10.135 Q1-B1: the choice is the caller's (`fences_delayed`, read once where the report was
    // decided), never read from the settings here: the accuracy can change while the game runs, and a report accepted as
    // published at once must not turn into one that waits for a fence.
    const bool is_synced = QueryPublication::PublishesAtOnce(fences_delayed, is_fence, final_at_creation);
    const u64 early_page = gen_caching_indexing(cpu_addr).first;
    const u32 early_offset = gen_caching_indexing(cpu_addr).second;
    // docs/draw-path-plan.md 32.96 item 1 (QC-1): the operation is stored by value in the fence manager's queues as a
    // std::function, which keeps a capture that does not fit its inline storage on the heap (the lambda this replaces was 56
    // bytes: one `operator new` per report, 55,000 a second, and one more when the fence manager's deque took it). This
    // named functor is 48 bytes, what the MSVC library keeps inline (a library with a smaller inline storage still allocates;
    // hypothesis, it is not in the cloud). The streamer is not captured: `impl->streamers` is filled once by the
    // constructor and never changes, so the fencing thread reads it from the stream id of the location. Everything the
    // value of the report is read from (`pointer`, `pointer_timestamp`, `query_base`) is still resolved here, on the
    // producer: nothing of the device memory or of the query slots is looked up on the fencing thread. It is built only where
    // it is handed over (a Payload report published at once never makes one).
    using ReportOperation = typename QueryCacheBaseImpl::ReportOperation;
    const auto make_operation = [&]() -> ReportOperation {
        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held,
                                           VideoCommon::BackStatsSelection::Level::Full)) {
            VideoCommon::RingShortcuts::NoteCompactReport(VideoCommon::BackStats::shared.ring_shortcuts);
        }
        const bool tracked = impl->track_active_queries;
        if (tracked) {
            impl->NoteActiveQuery(cpu_addr, has_timestamp, true);
        }
        return ReportOperation{this,     query,          pointer,       pointer_timestamp, cpu_addr, query_location.raw,
                               is_synced, tracked, has_timestamp};
    };
    if (is_fence) {
        if (is_synced) {
            impl->rasterizer.SignalFenceCoalesced(make_operation());
        } else {
            // Not final at creation (or no relaxed concession): the fence manager keeps the operation
            // until a fence covers it, and the fences the coalescing already has drive the progress.
            impl->rasterizer.SignalFenceCoalescedDeferred(make_operation());
        }
    } else {
        if (!VideoCommon::IsHighAccuracyPart(VideoCommon::HighAccuracyPart::QueryOrdering) &&
            counter_type == QueryType::Payload) {
            const auto write_payload = [&] {
                const auto uniform_write = impl->rasterizer.BeginExternalUniformWrite();
                if (has_timestamp) {
                    u64 timestamp = impl->gpu.GetTicks();
                    u64 value = static_cast<u64>(payload);
                    std::memcpy(pointer_timestamp, &timestamp, sizeof(timestamp));
                    std::memcpy(pointer, &value, sizeof(value));
                } else {
                    std::memcpy(pointer, &payload, sizeof(payload));
                }
                // docs/draw-path-plan.md 27 (the QMD feed): published for the split's front inside a producer's scope.
                impl->rasterizer.NoteExternalUniformWrite(cpu_addr, has_timestamp ? sizeof(u64) * 2 : sizeof(payload));
                Tegra::Engines::AcquireAnswer::PublishLandedReport(cpu_addr, payload, has_timestamp);
            };
            VideoCommon::QueryPublication::PublishEarly(
                cache_mutex, cached_queries, early_page, early_offset,
                [this](QueryLocation loc) { return impl->ObtainQuery(loc); }, write_payload);
            streamer->Free(new_query_id);
            return true; // published above, on this thread
        }
        // Coalesce consecutive non-fence sample reports into a single batched FenceManager operation run
        // whenever no other operation or fence commit intervened since our last run was queued.
        const u64 stamp =
            (!is_synced && counter_type == QueryType::ZPassPixelCount64)
                ? impl->rasterizer.CurrentOperationStamp()
                : 0;
        if (stamp != 0 && impl->active_report_run && stamp == impl->active_report_run_stamp) {
            impl->active_report_run->push_back(make_operation());
        } else if (stamp != 0) {
            auto run = std::make_shared<std::vector<ReportOperation>>();
            run->reserve(256);
            run->push_back(make_operation());
            impl->active_report_run = run;
            impl->rasterizer.SyncOperation([run = std::move(run)] {
                for (const auto& op : *run) {
                    op();
                }
            });
            impl->active_report_run_stamp = impl->rasterizer.CurrentOperationStamp();
        } else {
            impl->rasterizer.SyncOperation(make_operation());
        }
    }
    if (is_synced) {
        // The signal ran the operation at once (the caller's decision, handed to it too: ReportAt).
        streamer->Free(new_query_id);
        return true;
    }
    query->commit_seq = impl->rasterizer.LastQueuedFenceOpSeq();
    auto [cont_addr, base] = gen_caching_indexing(cpu_addr);
    {
        std::scoped_lock lock(cache_mutex);
        // docs/draw-path-plan.md 20.1: a registered query makes a write over its word do work (InvalidateRegion drops it), so
        // the quiet bits of its page go, in the critical section that registers it (AnyQueryIn, the classification, takes the
        // same mutex). The 16 bytes are the value and the timestamp of the report.
        if (QuietPages* const quiet = SessionQuietPages()) {
            quiet->Arm(cpu_addr, 16);
        }
        auto it1 = cached_queries.try_emplace(cont_addr);
        auto& sub_container = it1.first->second;
        auto it_current = sub_container.find(base);
        if (it_current == sub_container.end()) {
            sub_container.insert_or_assign(base, query_location);
            return false; // registered: it waits for its fence
        }
        // A newer report rewrites the older (QueryPublication::Supersede).
        auto* old_query = impl->ObtainQuery(it_current->second);
        VideoCommon::QueryPublication::Supersede(*old_query);
        sub_container.insert_or_assign(base, query_location);
    }
    return false;
}

template <typename Traits>
void QueryCacheBase<Traits>::UnregisterPending() {
    const auto gen_caching_indexing = [](VAddr cur_addr) {
        return std::make_pair<u64, u32>(cur_addr >> Core::DEVICE_PAGEBITS,
                                        static_cast<u32>(cur_addr & Core::DEVICE_PAGEMASK));
    };
    std::scoped_lock lock(cache_mutex);
    for (QueryLocation loc : impl->pending_unregister) {
        const auto [streamer_id, query_id] = loc.unpack();
        auto* streamer = impl->streamers[streamer_id];
        if (!streamer) [[unlikely]] {
            continue;
        }
        auto* query = streamer->GetQuery(query_id);
        auto [cont_addr, base] = gen_caching_indexing(query->guest_address);
        auto it1 = cached_queries.find(cont_addr);
        if (it1 != cached_queries.end()) {
            auto it2 = it1->second.find(base);
            if (it2 != it1->second.end()) {
                if (it2->second.raw == loc.raw) {
                    it1->second.erase(it2);
                }
            }
        }
        streamer->Free(query_id);
    }
    impl->pending_unregister.clear();
}

template <typename Traits>
void QueryCacheBase<Traits>::NotifyWFI() {
    NotifyWFIIn(impl->streamer_mask);
}

template <typename Traits>
void QueryCacheBase<Traits>::NotifyWFIIn(u64 mask) {
    bool should_sync = false;
    impl->ForEachStreamerIn(mask,
        [&should_sync](StreamerInterface* streamer) { should_sync |= streamer->HasPendingSync(); });
    if (!should_sync) {
        return;
    }

    impl->ForEachStreamerIn(mask, [](StreamerInterface* streamer) { streamer->PresyncWrites(); });
    impl->runtime.Barriers(true);
    impl->ForEachStreamerIn(mask, [](StreamerInterface* streamer) { streamer->SyncWrites(); });
    impl->runtime.Barriers(false);
}

template <typename Traits>
void QueryCacheBase<Traits>::NotifySegment(bool resume) {
    if (resume) {
        impl->runtime.ResumeHostConditionalRendering();
    } else {
        impl->runtime.PauseHostConditionalRendering();
    }
}

template <typename Traits>
bool QueryCacheBase<Traits>::AccelerateHostConditionalRendering() {
    bool qc_dirty = false;
    const auto gen_lookup = [this, &qc_dirty](GPUVAddr address) -> VideoCommon::LookupData {
        auto cpu_addr_opt = gpu_memory->GpuToCpuAddress(address);
        if (!cpu_addr_opt) [[unlikely]] {
            return VideoCommon::LookupData{
                .address = 0,
                .found_query = nullptr,
            };
        }
        VAddr cpu_addr = *cpu_addr_opt;
        std::scoped_lock lock(cache_mutex);
        auto it1 = cached_queries.find(cpu_addr >> Core::DEVICE_PAGEBITS);
        if (it1 == cached_queries.end()) {
            return VideoCommon::LookupData{
                .address = cpu_addr,
                .found_query = nullptr,
            };
        }
        auto& sub_container = it1->second;
        auto it_current = sub_container.find(cpu_addr & Core::DEVICE_PAGEMASK);

        if (it_current == sub_container.end()) {
            auto it_current_2 = sub_container.find((cpu_addr & Core::DEVICE_PAGEMASK) + 4);
            if (it_current_2 == sub_container.end()) {
                return VideoCommon::LookupData{
                    .address = cpu_addr,
                    .found_query = nullptr,
                };
            }
            it_current = it_current_2;
        }
        auto* query = impl->ObtainQuery(it_current->second);
        qc_dirty |= True(query->flags & QueryFlagBits::IsHostManaged) &&
                    False(query->flags & QueryFlagBits::IsGuestSynced);
        return VideoCommon::LookupData{
            .address = cpu_addr,
            .found_query = query,
        };
    };

    auto& regs = maxwell3d->regs;
    if (regs.render_enable_override != Maxwell::Regs::RenderEnable::Override::UseRenderEnable) {
        impl->runtime.EndHostConditionalRendering();
        return false;
    }
    const ComparisonMode mode = static_cast<ComparisonMode>(regs.render_enable.mode);
    const GPUVAddr address = regs.render_enable.Address();
    if (mode == ComparisonMode::Conditional || mode == ComparisonMode::IfEqual ||
        mode == ComparisonMode::IfNotEqual) {
        NotifyWFI(); // Snapshot the query before either the GPU or exact CPU conditional consumes it.
    }
    switch (mode) {
    case ComparisonMode::True:
        impl->runtime.EndHostConditionalRendering();
        return false;
    case ComparisonMode::False:
        impl->runtime.EndHostConditionalRendering();
        return false;
    case ComparisonMode::Conditional: {
        VideoCommon::LookupData object_1{gen_lookup(address)};
        return impl->runtime.HostConditionalRenderingCompareValue(object_1, qc_dirty);
    }
    case ComparisonMode::IfEqual: {
        VideoCommon::LookupData object_1{gen_lookup(address)};
        VideoCommon::LookupData object_2{gen_lookup(address + 16)};
        return impl->runtime.HostConditionalRenderingCompareValues(object_1, object_2, qc_dirty,
                                                                   true);
    }
    case ComparisonMode::IfNotEqual: {
        VideoCommon::LookupData object_1{gen_lookup(address)};
        VideoCommon::LookupData object_2{gen_lookup(address + 16)};
        return impl->runtime.HostConditionalRenderingCompareValues(object_1, object_2, qc_dirty,
                                                                   false);
    }
    default:
        return false;
    }
}

// Async downloads
template <typename Traits>
void QueryCacheBase<Traits>::CommitAsyncFlushes() {
    CommitAsyncFlushesIn(impl->streamer_mask, [this](std::function<void()>&& func) {
        impl->rasterizer.SyncOperation(std::move(func));
    });
}

template <typename Traits>
void QueryCacheBase<Traits>::CommitRenderAsyncFlushes(AppendOperation append, void* context) {
    CommitAsyncFlushesIn(impl->owners.render,
                         [append, context](std::function<void()>&& func) { append(context, std::move(func)); });
}

template <typename Traits>
template <class SyncOperation>
void QueryCacheBase<Traits>::CommitAsyncFlushesIn(u64 streamers_in, SyncOperation&& sync_operation) {
    // The fence manager decides whether this fence is a stub from HasUncommittedFlushes, before the
    // commit. Work that only appears during the synchronization below would be taken by a fence that
    // never submits, and its Pop would wait on unsubmitted GPU work (inventory 7.5.19). No streamer
    // does that; this is here so that one that ever does is named in the log instead of hanging silently.
    u64 before{};
    impl->ForEachStreamerIn(streamers_in, [&before](StreamerInterface* streamer) {
        if (streamer->HasUnsyncedQueries()) {
            before |= 1ULL << streamer->GetId();
        }
    });
    // Make sure to have the results synced in Host.
    NotifyWFIIn(streamers_in);

    u64 mask{};
    {
        std::scoped_lock lk(impl->flush_guard);
        impl->ForEachStreamerIn(streamers_in, [&mask](StreamerInterface* streamer) {
            bool local_result = streamer->HasUnsyncedQueries();
            if (local_result) {
                mask |= 1ULL << streamer->GetId();
            }
        });
        impl->flushes_pending.push_back(mask);
    }
    if (const u64 born = mask & ~before; born != 0) [[unlikely]] {
        static std::atomic<u64> total{};
        const u64 count = ++total;
        if (count <= 32 || count % 1024 == 0) {
            LOG_ERROR(HW_GPU,
                      "Query work born inside a fence commit (streamer mask {:#x}, {} so far): the fence "
                      "may be a stub and its completion may wait on unsubmitted work",
                      born, count);
        }
    }
    std::function<void()> func([this] { UnregisterPending(); });
    sync_operation(std::move(func));
    if (mask == 0) {
        return;
    }
    u64 ran_mask = ~mask;
    while (mask) {
        impl->ForEachStreamerIn(mask, [&mask, &ran_mask](StreamerInterface* streamer) {
            u64 dep_mask = streamer->GetDependentMask();
            if ((dep_mask & ~ran_mask) != 0) {
                return;
            }
            u64 index = streamer->GetId();
            ran_mask |= (1ULL << index);
            mask &= ~(1ULL << index);
            streamer->PushUnsyncedQueries();
        });
    }
}

template <typename Traits>
bool QueryCacheBase<Traits>::HasUncommittedFlushes() const {
    return HasUncommittedFlushesIn(impl->streamer_mask);
}

template <typename Traits>
bool QueryCacheBase<Traits>::HasUncommittedRenderFlushes() const {
    return HasUncommittedFlushesIn(impl->owners.render);
}

template <typename Traits>
bool QueryCacheBase<Traits>::BackStreamersQuiet() const {
    bool pending = false;
    impl->ForEachStreamerIn(impl->owners.back, [&pending](StreamerInterface* streamer) {
        pending = streamer->HasPendingSync() || streamer->HasUnsyncedQueries();
        return pending;
    });
    return !pending;
}

template <typename Traits>
bool QueryCacheBase<Traits>::HasUncommittedFlushesIn(u64 streamers_in) const {
    bool result = false;
    impl->ForEachStreamerIn(streamers_in, [&result](StreamerInterface* streamer) {
        result |= streamer->HasUnsyncedQueries();
        return result;
    });
    return result;
}

template <typename Traits>
bool QueryCacheBase<Traits>::ShouldWaitAsyncFlushes() {
    std::scoped_lock lk(impl->flush_guard);
    return !impl->flushes_pending.empty() && impl->flushes_pending.front() != 0ULL;
}

template <typename Traits>
void QueryCacheBase<Traits>::PopAsyncFlushes() {
    u64 mask;
    {
        std::scoped_lock lk(impl->flush_guard);
        mask = impl->flushes_pending.front();
        impl->flushes_pending.pop_front();
    }
    if (mask == 0) {
        return;
    }
    // D5 statistics: the batch is counted once all of its streamers have popped (FenceWaitStats::RunQueryBatch).
    FenceWaitStats::RunQueryBatch(
        [&] {
            u64 ran_mask = ~mask;
            while (mask) {
                impl->ForEachStreamerIn(mask, [&mask, &ran_mask](StreamerInterface* streamer) {
                    u64 dep_mask = streamer->GetDependenceMask();
                    if ((dep_mask & ~ran_mask) != 0) {
                        return;
                    }
                    u64 index = streamer->GetId();
                    ran_mask |= (1ULL << index);
                    mask &= ~(1ULL << index);
                    streamer->PopUnsyncedQueries();
                });
            }
        },
        BackStats::Enabled() ? &BackStats::shared.delivered_query_batches_total : nullptr);
}

// Invalidation

template <typename Traits>
void QueryCacheBase<Traits>::InvalidateQuery(QueryCacheBase<Traits>::QueryLocation location) {
    auto* query_base = impl->ObtainQuery(location);
    if (!query_base) {
        return;
    }
    query_base->flags |= QueryFlagBits::IsInvalidated;
}

template <typename Traits>
bool QueryCacheBase<Traits>::QueryHasTimestamp(
    QueryCacheBase<Traits>::QueryLocation location) const {
    auto* query_base = impl->ObtainQuery(location);
    return query_base != nullptr && True(query_base->flags & QueryFlagBits::HasTimestamp);
}

template <typename Traits>
bool QueryCacheBase<Traits>::IsQueryDirty(QueryCacheBase<Traits>::QueryLocation location) {
    auto* query_base = impl->ObtainQuery(location);
    if (!query_base) {
        return false;
    }
    return True(query_base->flags & QueryFlagBits::IsHostManaged) &&
           False(query_base->flags & QueryFlagBits::IsGuestSynced);
}

template <typename Traits>
bool QueryCacheBase<Traits>::SemiFlushQueryDirty(QueryCacheBase<Traits>::QueryLocation location) {
    u64 seq = 0;
    u32 flags = 0;
    DAddr addr = 0;
    return SemiFlushQueryDirtyWithSeq(location, seq, flags, addr);
}

template <typename Traits>
bool QueryCacheBase<Traits>::SemiFlushQueryDirtyWithSeq(
    QueryCacheBase<Traits>::QueryLocation location, u64& out_seq, u32& out_flags, DAddr& out_addr) {
    auto* query_base = impl->ObtainQuery(location);
    if (!query_base) {
        return false;
    }
    static const bool targeted_wait = [] {
        const char* val = std::getenv("EDEN_QUERY_TARGETED_WAIT");
        return !(val != nullptr && val[0] == '0');
    }();
    const DAddr guest_address = query_base->guest_address;
    // Also semi-flush timestamped non-fence reports whose final value is already synced:
    // timestamp is host-clock GetTicks(), matching FinishCounterReport byte-for-byte.
    if (targeted_wait) {
        const QueryFlagBits cur_flags = query_base->flags;
        if (False(cur_flags & (QueryFlagBits::IsInvalidated | QueryFlagBits::IsRewritten |
                               QueryFlagBits::IsGuestSynced | QueryFlagBits::IsFence)) &&
            True(cur_flags & QueryFlagBits::HasTimestamp) &&
            True(cur_flags & QueryFlagBits::IsFinalValueSynced)) {
            u8* const ptr = impl->device_memory.template GetPointer<u8>(guest_address);
            u8* const ptr_ts = impl->device_memory.template GetPointer<u8>(guest_address + 8);
            if (ptr != nullptr && ptr_ts != nullptr) [[likely]] {
                const auto uniform_write = impl->rasterizer.BeginExternalUniformWrite();
                const u64 timestamp = impl->gpu.GetTicks();
                std::memcpy(ptr_ts, &timestamp, sizeof(timestamp));
                std::memcpy(ptr, &query_base->value, sizeof(query_base->value));
                impl->rasterizer.NoteExternalUniformWrite(guest_address, sizeof(u64) * 2);
                Tegra::Engines::AcquireAnswer::PublishLandedReport(guest_address, query_base->value, true);
                query_base->flags |= QueryFlagBits::IsGuestSynced;
                return false;
            }
        }
    }
    const auto write_short = [this, guest_address](u32 value_l) -> bool {
        auto* const ptr = impl->device_memory.template GetPointer<u8>(guest_address);
        if (ptr == nullptr) [[unlikely]] {
            static Common::LogBudget budget{16};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(HW_GPU,
                          "SemiFlushQueryDirty skipped short report: unmapped guest address {:#x} ({} in this session)",
                          guest_address, note.total);
            }
            return false;
        }
        const auto uniform_write = impl->rasterizer.BeginExternalUniformWrite();
        std::memcpy(ptr, &value_l, sizeof(value_l));
        impl->rasterizer.NoteExternalUniformWrite(guest_address, sizeof(value_l));
        Tegra::Engines::AcquireAnswer::PublishLandedReport(guest_address, value_l, false);
        return true;
    };
    const bool dirty = QueryPublication::TrySemiFlushReport(*query_base, write_short);
    if (dirty) {
        out_seq = query_base->commit_seq;
        out_flags = static_cast<u32>(static_cast<QueryFlagBits>(query_base->flags));
        out_addr = guest_address;
    }
    return dirty;
}

template <typename Traits>
void QueryCacheBase<Traits>::RequestGuestHostSync() {
    impl->rasterizer.ReleaseFences();
}

template <typename Traits>
void QueryCacheBase<Traits>::RequestGuestHostSyncForSeq(u64 target_seq, const char* /*caller*/,
                                                        u32 /*stream_id*/, u32 /*flags*/,
                                                        DAddr /*addr*/, std::size_t /*size*/) {
    static const bool targeted_wait = [] {
        const char* val = std::getenv("EDEN_QUERY_TARGETED_WAIT");
        const bool on = !(val != nullptr && val[0] == '0');
        LOG_INFO(HW_GPU, "[QuerySync] EDEN_QUERY_TARGETED_WAIT={}", on ? 1 : 0);
        return on;
    }();
    if (targeted_wait && target_seq != 0) {
        impl->rasterizer.WaitForFenceSeq(target_seq);
    } else {
        impl->rasterizer.ReleaseFences();
    }
}

} // namespace VideoCommon

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <new>
#include <queue>
#include <thread>
#include <utility>
#include <vector>

#include "video_core/fence_shutdown.h"
#include "video_core/back_thread_stats.h"
#include "video_core/fence_wait_stats.h"
#include "common/common_types.h"
#include "common/settings.h"
#include "common/thread.h"
#include "video_core/delayed_destruction_ring.h"
#include "video_core/gpu.h"
#include "video_core/host1x/host1x.h"
#include "video_core/host1x/syncpoint_manager.h"
#include "video_core/rasterizer_interface.h"

namespace VideoCommon {

class FenceBase {
public:
    explicit FenceBase(bool is_stubbed_) : is_stubbed{is_stubbed_} {}

    bool IsStubbed() const {
        return is_stubbed;
    }

protected:
    bool is_stubbed;
};

/// The allocator of the operation lists: std::allocator, or Traits::OperationAllocator where a test counts what the lists
/// construct (BC4-B5, docs/draw-path-plan.md 32.111: under MSVC's debug iterators every list constructed allocates a proxy).
template <typename Traits>
struct FenceOperationAllocator {
    using type = std::allocator<std::function<void()>>;
};
template <typename Traits>
    requires requires { typename Traits::OperationAllocator; }
struct FenceOperationAllocator<Traits> {
    using type = typename Traits::OperationAllocator;
};

template <typename Traits>
class FenceManager {
    using TFence = typename Traits::FenceType;
    using TTextureCache = typename Traits::TextureCacheType;
    using TBufferCache = typename Traits::BufferCacheType;
    using TQueryCache = typename Traits::QueryCacheType;
    static constexpr bool can_async_check = Traits::HAS_ASYNC_CHECK;

public:
    /// Notify the fence manager about a new frame
    void TickFrame() {
        std::unique_lock lock(ring_guard);
        delayed_destruction_ring.Tick();
    }

    // Unlike other fences, this one doesn't
    void SignalOrdering() {
        if constexpr (!can_async_check) {
            TryReleasePendingFences<false>();
        }
        std::scoped_lock lock{buffer_cache.mutex};
        buffer_cache.AccumulateFlushes();
    }

    void SignalReference() {
        std::function<void()> do_nothing([] {});
        SignalFence(std::move(do_nothing));
    }

    void SyncOperation(std::function<void()>&& func) {
        uncommitted_operations.emplace_back(std::move(func));
    }

    /// With the default fence behaviour the operation runs immediately and the backend fence only
    /// drives the asynchronous flushes. Each fence costs a queue submit, and a game that releases a
    /// semaphore after every tiny dispatch then spends its frame in vkQueueSubmit, so the fence is
    /// deferred to the end of the command list (or to the next regular fence) instead.
    void SignalFenceCoalesced(std::function<void()>&& func) {
        const bool delay_fence = Settings::IsGPUFenceBehaviorDefault() ? Settings::IsGPULevelHigh() : Settings::IsGPUFenceBehaviorBalanced() || Settings::IsGPUFenceBehaviorAccurate();
        if (delay_fence) {
            if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Queries, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium fences line (3.38)
                BackStats::Add(BackStats::shared.coalesced_delayed, 1);
            }
            SignalFence(std::move(func));
            return;
        }
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Queries, VideoCommon::BackStatsSelection::Level::Medium)) {
            BackStats::Add(BackStats::shared.coalesced_now, 1);
        }
        func();
        coalesced_pending = true;
        ++coalesced_count;
    }

    /// Like SignalFenceCoalesced for an operation that must not run before a fence has completed
    /// (a report whose value only exists after the GPU is done). With the relaxed behaviour the
    /// operation is appended to the uncommitted operations, which the next fence takes and runs after
    /// its completion and Pop, and the pending-coalesced mark is set so that the triggers the
    /// coalescing already has (end of list, GPU thread idleness, any later fence) create that fence.
    /// Nothing waits here and no lock is taken: same owner and thread as SignalFenceCoalesced. With
    /// the delayed behaviour every fence is already regular and the operation rides on its own.
    void SignalFenceCoalescedDeferred(std::function<void()>&& func) {
        const bool delay_fence = Settings::IsGPUFenceBehaviorDefault() ? Settings::IsGPULevelHigh() : Settings::IsGPUFenceBehaviorBalanced() || Settings::IsGPUFenceBehaviorAccurate();
        if (delay_fence) {
            SignalFence(std::move(func));
            return;
        }
        uncommitted_operations.emplace_back(std::move(func));
        coalesced_pending = true;
        ++coalesced_count;
    }

    /// Creates the fence that covers pending coalesced signals, if any.
    void FlushCoalesced() {
        if (coalesced_pending) {
            SignalFence([] {});
        }
    }

    /// docs/draw-path-plan.md 32.175 (report_fences=batched|posted, experiment): the operation of a release that must land
    /// behind a fence (SL-2's SignalFenceBehind) joins the uncommitted operations without a fence of its own; the next fence
    /// of any kind takes it, after the downloads committed at that fence, in the order the operations were appended. The
    /// owner makes that fence soon (FlushBatched when its thread runs dry, or after a cap); WaitPendingFences makes it
    /// too, so a caller that waits for fence work never waits on a batched operation no fence covers. Same producer
    /// discipline as SyncOperation: no lock, one thread at a time.
    void SignalFenceBatched(std::function<void()>&& func) {
        uncommitted_operations.emplace_back(std::move(func));
        batched_pending = true;
        ++batched_count;
    }

    /// Whether a batched operation waits for a fence (the producer's view).
    [[nodiscard]] bool BatchedPending() const noexcept {
        return batched_pending;
    }

    /// Creates the one fence that covers the batched operations, if any; returns how many it covers.
    u32 FlushBatched() {
        if (!batched_pending) {
            return 0;
        }
        const u32 covered = batched_count;
        SignalFence([] {});
        return covered;
    }

    void SignalFence(std::function<void()>&& func, bool force_delay = false) {
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Queries, VideoCommon::BackStatsSelection::Level::Medium)) {
            BackStats::Add(BackStats::shared.fences_signaled, 1);
        }
        // This fence is created after every coalesced signal, so it covers them.
        coalesced_pending = false;
        coalesced_count = 0;
        if (batched_pending) [[unlikely]] {
            // 32.175: and the batched operations appended before it (they ride in the list this fence takes below).
            if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
                BackStats::Add(BackStats::shared.fence_batch_fences, 1);
                BackStats::Add(BackStats::shared.fence_batched_ops, batched_count);
            }
            batched_pending = false;
            batched_count = 0;
        }
        last_coalesced_fence = std::chrono::steady_clock::now();
        const bool delay_fence = force_delay || (Settings::IsGPUFenceBehaviorDefault() ? Settings::IsGPULevelHigh() : Settings::IsGPUFenceBehaviorBalanced() || Settings::IsGPUFenceBehaviorAccurate());
        const bool should_flush = ShouldFlush();
        last_signal_stubbed = !should_flush; // NAF-M: read by the same thread right after, in WaitPendingFences
        if constexpr (!can_async_check) {
            TryReleasePendingFences<false>();
        }
        CommitAsyncFlushes();
        TFence new_fence = CreateFence(!should_flush);
        std::unique_lock lock{guard, std::defer_lock};
        if constexpr (can_async_check) {
            lock.lock();
        }
        if (delay_fence) {
            uncommitted_operations.emplace_back(std::move(func));
        }
        pending_operations.emplace_back(std::move(uncommitted_operations));
        TakeSpareOperations();
        QueueFence(new_fence);
        if (!delay_fence) {
            func();
        }
        fences.push(std::move(new_fence));
        // docs/speed-round.md V9.1: kept with the statistics off too, as native_acquire_fences=quiet decides with it.
        // With the fence thread this runs under `guard`, before the thread can pop the fence: the count never goes
        // below the fences really queued.
        fences_in_flight.fetch_add(1, std::memory_order_relaxed);
        if (should_flush) {
            rasterizer.FlushCommands();
        }
        if constexpr (can_async_check) {
            lock.unlock();
            cv.notify_all();
        }
        // Only the producer uses this list. Prewarming an empty one is optional and cannot abort a fence.
        if (uncommitted_operations.capacity() == 0) {
            try {
                uncommitted_operations.reserve(kInitialReserve);
            } catch (const std::bad_alloc&) {
                // The next append can grow the list on demand.
            }
        }
        rasterizer.InvalidateGPUCache();
    }

    void SignalSyncPoint(u32 value) {
        syncpoint_manager.IncrementGuest(value);
        std::function<void()> func([this, value] { syncpoint_manager.IncrementHost(value); });
        SignalFence(std::move(func));
    }

    void WaitPendingFences([[maybe_unused]] bool force) {
        if (batched_pending) [[unlikely]] {
            // 32.175: whoever releases or waits for fence work gets the batched operations a fence, whatever `force`.
            SignalFence([] {});
        }
        if (coalesced_pending) {
            // Every list end would otherwise cost a fence and a submit; sync points and the
            // regular fences cover whatever is still pending when they arrive.
            const auto now = std::chrono::steady_clock::now();
            if (force || coalesced_count >= 256 || now - last_coalesced_fence >= std::chrono::milliseconds{4}) {
                SignalFence([] {});
            }
        }
        if constexpr (!can_async_check) {
            TryReleasePendingFences<true>();
        } else {
            if (!force) {
                return;
            }
            // NAF-M (draw-path-plan.md 32.131), statistics only: where the time of this wait goes. The marker's
            // operation runs on the fence thread and writes `tail` before it raises the flag the front waits on.
            const bool tail_probe = BackStats::ForcedWaitSliceProbe();
            ForcedWaitSlice::Tail tail;
            if (tail_probe) {
                tail.start = BackStats::Stamp();
            }
            std::mutex wait_mutex;
            std::condition_variable wait_cv;
            std::atomic<bool> wait_finished{};
            std::function<void()> func([&] {
                if (tail_probe) {
                    tail.done = BackStats::Stamp();
                    tail.prev_finished = last_finished_stamp.load(std::memory_order_relaxed);
                }
                std::scoped_lock lk(wait_mutex);
                wait_finished.store(true, std::memory_order_relaxed);
                wait_cv.notify_all();
            });
            SignalFence(std::move(func), true);
            if (tail_probe) {
                // The front's own fields only: the fence thread may be writing `done` and `prev_finished` now, and its
                // writes are ordered before the front's read of the flag below.
                tail.stubbed = last_signal_stubbed;
                tail.queued = BackStats::Stamp();
            }
            std::unique_lock lk(wait_mutex);
            wait_cv.wait(
                lk, [&wait_finished] { return wait_finished.load(std::memory_order_relaxed); });
            if (tail_probe) {
                tail.end = BackStats::Stamp();
                BackStats::shared.forced_wait_tail.Note(tail, BackStats::TicksPerMicrosecond());
            }
        }
    }

    /// What WaitPendingFences(true) would have to wait for or deliver: read by native_acquire_fences=quiet to decide
    /// (docs/speed-round.md V9.1) and by the D5 statistics. Owner thread only (the GPU thread after a full drain of the
    /// split, the one that then calls WaitPendingFences); every field is kept with the statistics off. A fence leaves
    /// the count only after its downloads and operations ran; the acquire load pairs with that release, so a zero
    /// count means what they wrote to guest memory is visible to this thread.
    /// QC-1, for the tests: the recycled operation lists (count and the largest capacity). Quiescent manager only.
    struct SpareOperationStats {
        size_t lists{};
        size_t max_capacity{};
    };
    [[nodiscard]] SpareOperationStats SpareOperations() const {
        SpareOperationStats stats{num_spare_operations, 0};
        for (size_t i = 0; i < num_spare_operations; ++i) {
            stats.max_capacity = (std::max)(stats.max_capacity, spare_operations[i].capacity());
        }
        return stats;
    }

    FenceWaitStats::FenceWork PendingFenceWork() const {
        FenceWaitStats::FenceWork work{
            .fences_in_flight = fences_in_flight.load(std::memory_order_acquire) != 0,
            .uncommitted_operations = !uncommitted_operations.empty(),
            .committed_flushes = ShouldWait(),
            .uncommitted_flushes = ShouldFlush(),
            .coalesced_pending = coalesced_pending,
        };
        // draw-path-plan.md 32.177: the same flushes by cache and over every queued fence (native_acquire_fences=deliver).
        // Under the caches' lock the fence thread's PopAsyncFlushes has either written a buffer or image batch to guest
        // memory and popped it, or not begun it. A query batch leaves its queue before its results are written
        // (QueryCacheBase::PopAsyncFlushes): one being delivered right now may read as gone, with its fence still in
        // flight (deliver-queries tolerates that; deliver does not force for queries at all).
        {
            std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
            work.committed_downloads =
                texture_cache.HasCommittedAsyncFlushes() || buffer_cache.HasCommittedAsyncFlushes();
            work.uncommitted_downloads = texture_cache.HasUncommittedFlushes() || buffer_cache.HasUncommittedFlushes();
        }
        work.committed_queries = query_cache.HasCommittedAsyncFlushes();
        work.uncommitted_queries = query_cache.HasUncommittedFlushes();
        return work;
    }

protected:
    explicit FenceManager(VideoCore::RasterizerInterface& rasterizer_, Tegra::GPU& gpu_,
                          TTextureCache& texture_cache_, TBufferCache& buffer_cache_,
                          TQueryCache& query_cache_)
        : rasterizer{rasterizer_}, gpu{gpu_}, syncpoint_manager{gpu.Host1x().GetSyncpointManager()},
          texture_cache{texture_cache_}, buffer_cache{buffer_cache_}, query_cache{query_cache_} {
        if constexpr (can_async_check) {
            fence_thread =
                std::jthread([this](std::stop_token token) { ReleaseThreadFunc(token); });
        }
    }

    virtual ~FenceManager() {
        if constexpr (can_async_check) {
            StopFenceThread(fence_thread, guard, cv);
        }
    }

    /// Creates a Fence Interface, does not create a backend fence if 'is_stubbed' is
    /// true
    virtual TFence CreateFence(bool is_stubbed) = 0;
    /// Queues a fence into the backend if the fence isn't stubbed.
    virtual void QueueFence(TFence& fence) = 0;
    /// Notifies that the backend fence has been signaled/reached in host GPU.
    virtual bool IsFenceSignaled(TFence& fence) const = 0;
    /// Waits until a fence has been signalled by the host GPU.
    virtual void WaitFence(TFence& fence) = 0;

    VideoCore::RasterizerInterface& rasterizer;
    Tegra::GPU& gpu;
    Tegra::Host1x::SyncpointManager& syncpoint_manager;
    TTextureCache& texture_cache;
    TBufferCache& buffer_cache;
    TQueryCache& query_cache;

private:
    template <bool force_wait>
    void TryReleasePendingFences() {
        while (!fences.empty()) {
            TFence& current_fence = fences.front();
            if (ShouldWait() && !IsFenceSignaled(current_fence)) {
                if constexpr (force_wait) {
                    WaitFence(current_fence);
                } else {
                    return;
                }
            }
            PopAsyncFlushes();
            auto operations = std::move(pending_operations.front());
            pending_operations.pop_front();
            for (auto& operation : operations) {
                operation();
            }
            operations.clear();
            RecycleOperations(std::move(operations)); // one thread here: no guard
            {
                std::unique_lock lock(ring_guard);
                delayed_destruction_ring.Push(std::move(current_fence));
            }
            fences.pop();
            fences_in_flight.fetch_sub(1, std::memory_order_release); // after its downloads and operations
        }
    }

    void ReleaseThreadFunc(std::stop_token stop_token) {
        Common::SetCurrentThreadName("GPUFencingThread");
        Common::SetCurrentThreadPriority(Common::ThreadPriority::High);
        Common::SetCurrentThreadToPerformanceCores();

        TFence current_fence;
        OperationList current_operations;
        while (!stop_token.stop_requested()) {
            {
                std::unique_lock lock(guard);
                // QC-1: the list the last fence ran (cleared outside the lock below) goes back to the pool under the lock
                // this loop takes anyway: no mutex is added.
                RecycleOperations(std::move(current_operations));
                cv.wait(lock, [&] { return stop_token.stop_requested() || !fences.empty(); });
                if (stop_token.stop_requested()) [[unlikely]] {
                    return;
                }
                current_fence = std::move(fences.front());
                current_operations = std::move(pending_operations.front());
                fences.pop();
                pending_operations.pop_front();
            }
            if (!current_fence->IsStubbed()) {
                WaitFence(current_fence);
            }
            PopAsyncFlushes();
            for (auto& operation : current_operations) {
                operation();
            }
            current_operations.clear(); // the callables die here, outside `guard`
            {
                std::unique_lock lock(ring_guard);
                delayed_destruction_ring.Push(std::move(current_fence));
            }
            // After its downloads and operations: until then the fence still has work to deliver. Release: they
            // happen before a reader's acquire load that sees the count drop (PendingFenceWork).
            fences_in_flight.fetch_sub(1, std::memory_order_release);
            if (BackStats::ForcedWaitSliceProbe()) {
                last_finished_stamp.store(BackStats::Stamp(), std::memory_order_relaxed); // NAF-M
            }
        }
    }

    bool ShouldWait() const {
        std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
        return texture_cache.ShouldWaitAsyncFlushes() || buffer_cache.ShouldWaitAsyncFlushes() ||
               query_cache.ShouldWaitAsyncFlushes();
    }

    bool ShouldFlush() const {
        std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
        return texture_cache.HasUncommittedFlushes() || buffer_cache.HasUncommittedFlushes() ||
               query_cache.HasUncommittedFlushes();
    }

    void PopAsyncFlushes() {
        {
            std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
            texture_cache.PopAsyncFlushes([this](DAddr addr, u64 size) {
                buffer_cache.NoteGuestWrite(addr, size);
            });
            buffer_cache.PopAsyncFlushes();
        }
        query_cache.PopAsyncFlushes();
    }

    void CommitAsyncFlushes() {
        {
            std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
            texture_cache.CommitAsyncFlushes();
            buffer_cache.CommitAsyncFlushes();
        }
        query_cache.CommitAsyncFlushes();
    }

    bool coalesced_pending{};
    u32 coalesced_count{};
    /// 32.175 (SignalFenceBatched): batched operations in `uncommitted_operations` that no fence covers yet, and how many.
    bool batched_pending{};
    u32 batched_count{};
    /// Queued fences whose downloads and operations have not run yet (SignalFence adds, TryReleasePendingFences and
    /// ReleaseThreadFunc remove; docs/speed-round.md V9.1). Always kept, read by PendingFenceWork.
    std::atomic<u32> fences_in_flight{};
    /// NAF-M (draw-path-plan.md 32.131), statistics only: when the fence thread finished its last fence (written there),
    /// and whether the fence the owner signalled last was a stub (the owner thread only).
    std::atomic<u64> last_finished_stamp{};
    bool last_signal_stubbed{};

    std::chrono::steady_clock::time_point last_coalesced_fence{std::chrono::steady_clock::now()};
    std::queue<TFence> fences;
    /// QC-1 (docs/draw-path-plan.md 32.96 item 1): vectors, not deques (an MSVC deque of 32-byte elements allocates a block
    /// per element), recycled through `spare_operations`.
    using OperationList = std::vector<std::function<void()>, typename FenceOperationAllocator<Traits>::type>;
    static constexpr size_t kMaxSpareLists = 16;
    static constexpr size_t kMaxRetainedCapacity = 4096;
    static constexpr size_t kInitialReserve = 64;
    OperationList uncommitted_operations;
    std::deque<OperationList> pending_operations;
    /// Emptied lists with their capacity, taken by SignalFence for the next uncommitted list. Under `guard` with the fence
    /// thread (SignalFence holds it where it pulls, the thread where it pushes); one thread without it.
    std::array<OperationList, kMaxSpareLists> spare_operations;
    size_t num_spare_operations{};

    /// Makes `uncommitted_operations` (just moved into pending_operations) a warm list from the pool, or leaves it empty
    /// for the producer to prewarm after releasing `guard`. No list is constructed here, under `guard` (BC4-B5, 32.111):
    /// with MSVC's debug iterators a construction allocates a proxy inside a noexcept constructor, and a failure there
    /// terminates. swap and clear allocate nothing; the slot keeps the empty list until RecycleOperations assigns it.
    void TakeSpareOperations() noexcept {
        uncommitted_operations.clear(); // moved from: empty in practice, cleared so it is by contract
        if (num_spare_operations != 0) {
            uncommitted_operations.swap(spare_operations[--num_spare_operations]);
        }
    }
    /// Returns an already emptied list to the fixed pool if its capacity fits and there is a slot.
    void RecycleOperations(OperationList&& list) noexcept {
        if (list.capacity() == 0 || list.capacity() > kMaxRetainedCapacity || num_spare_operations >= kMaxSpareLists) {
            return;
        }
        spare_operations[num_spare_operations++] = std::move(list);
    }

    std::mutex guard;
    std::mutex ring_guard;
    std::condition_variable cv;

    std::jthread fence_thread;

    DelayedDestructionRing<TFence, 8> delayed_destruction_ring;
};

} // namespace VideoCommon

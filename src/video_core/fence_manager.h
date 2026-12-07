// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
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
#include "video_core/buffer_cache/download_lots.h"
#include "video_core/delayed_destruction_ring.h"
#include "video_core/gpu.h"
#include "video_core/lot_census.h"
#include "video_core/host1x/host1x.h"
#include "video_core/host1x/syncpoint_manager.h"
#include "video_core/rasterizer_interface.h"

namespace VideoCommon {

/// Whether the fences are delayed: every fence is then a regular one and its operation runs after the fence completed
/// (the relaxed default coalesces them instead). The two settings it reads are runtime modifiable (the status bar changes
/// the accuracy while the game runs), so a caller that decides something with it and hands the work to the fence manager
/// reads it once and passes the answer (SignalFenceCoalesced*), or the two could disagree.
[[nodiscard]] inline bool FencesDelayed() {
    return Settings::IsGPUFenceBehaviorDefault() ? Settings::IsGPULevelHigh()
                                                 : Settings::IsGPUFenceBehaviorBalanced() || Settings::IsGPUFenceBehaviorAccurate();
}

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
            NoteOwnerEntry(); // the release without a fence thread pops the queue (with the fence thread there is none here)
            TryReleasePendingFences<false>();
        }
        std::scoped_lock lock{buffer_cache.mutex};
        buffer_cache.AccumulateFlushes();
    }

    void SignalReference() {
        NoteOwnerEntry();
        std::function<void()> do_nothing([] {});
        SignalFenceBody(std::move(do_nothing), false);
    }

    void SyncOperation(std::function<void()>&& func) {
        NoteOwnerEntry();
        uncommitted_operations.emplace_back(std::move(func));
        ++operation_stamp;
        last_queued_op_seq = next_commit_seq.load(std::memory_order_relaxed);
    }

    [[nodiscard]] u64 CurrentOperationStamp() const noexcept {
        return operation_stamp;
    }

    /// docs/critical-path-study.md 10.142 FN1-B2, 10.147: who may enter. The render's (or whoever has it parked, with it
    /// caught up before the call) are the queue and what moves it: SignalFence, SignalSyncPoint, SignalReference,
    /// SyncOperation, SignalFenceCoalescedDeferred, WaitPendingFences, FlushCoalesced, SignalOrdering's release (only a
    /// manager with no fence thread has one; with the fence thread the release pops under `guard`, which is not an entry),
    /// and the fields uncommitted_operations, pending_operations, fences, last_coalesced_fence and last_signal_stubbed.
    /// Any thread may enter SignalFenceCoalesced without a delay (it runs the operation and moves two atomics; with a delay
    /// it is a regular fence, so a SignalFence entry) and read CoalescedPending and CoalescedSignals. `check` is called once
    /// at each entry of the first group, with the context given, before the entry does anything, and the owner decides and
    /// counts: the manager has no idea of the threads. An entry that calls another entry (WaitPendingFences to the fence it
    /// creates) is one call of it. Set before any entry; null (the default): nothing is called, a null test at each entry.
    /// The second group never calls it.
    using OwnerCheck = void (*)(void* context) noexcept;
    void SetOwnerCheck(OwnerCheck check, void* context) noexcept {
        owner_check = check;
        owner_context = context;
    }

    /// With the default fence behaviour the operation runs immediately and the backend fence only
    /// drives the asynchronous flushes. Each fence costs a queue submit, and a game that releases a
    /// semaphore after every tiny dispatch then spends its frame in vkQueueSubmit, so the fence is
    /// deferred to the end of the command list (or to the next regular fence) instead.
    /// `fences_delayed` is the decision of the caller (FencesDelayed(), read once where it decided what to reach before
    /// the signal): this never reads the settings again, so that the two cannot disagree when the accuracy changes in
    /// between. Delayed, the operation rides on a fence of its own (the delay is passed on, not read again by SignalFence).
    void SignalFenceCoalesced(std::function<void()>&& func, bool fences_delayed) {
        if (fences_delayed) {
            if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Queries, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium fences line (3.38)
                BackStats::Add(BackStats::shared.coalesced_delayed, 1);
            }
            SignalFence(std::move(func), true); // a regular fence, so the entry of the first group
            return;
        }
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Queries, VideoCommon::BackStatsSelection::Level::Medium)) {
            BackStats::Add(BackStats::shared.coalesced_now, 1);
        }
        func();
        coalesced_pending.store(true, std::memory_order_relaxed);
        coalesced_count.fetch_add(1, std::memory_order_relaxed);
    }

    /// Like SignalFenceCoalesced for an operation that must not run before a fence has completed
    /// (a report whose value only exists after the GPU is done). With the relaxed behaviour the
    /// operation is appended to the uncommitted operations, which the next fence takes and runs after
    /// its completion and Pop, and the pending-coalesced mark is set so that the triggers the
    /// coalescing already has (end of list, GPU thread idleness, any later fence) create that fence.
    /// Nothing waits here and no lock is taken. With the delayed behaviour every fence is already regular and the operation
    /// rides on its own. `fences_delayed` as in SignalFenceCoalesced.
    /// Who touches what (docs/critical-path-study.md 10.135 F1-B1): the two coalesced signals run on two threads at once
    /// (a QMD release on the back, a report with a fence that rode a render packet, on the render), so the pending mark and
    /// the count are atomics (below). `uncommitted_operations` is NOT: only the render thread, or a thread that has the
    /// render parked (it caught the render up before the call and it stays parked until the call returns), may append to it
    /// (SyncOperation, this function, SignalFence's own delayed operation), and only a regular fence (SignalFence), made
    /// with the render caught up, empties it. SignalFenceCoalesced with `fences_delayed` false never touches it.
    void SignalFenceCoalescedDeferred(std::function<void()>&& func, bool fences_delayed) {
        NoteOwnerEntry();
        if (fences_delayed) {
            SignalFenceBody(std::move(func), true);
            return;
        }
        uncommitted_operations.emplace_back(std::move(func));
        ++operation_stamp;
        last_queued_op_seq = next_commit_seq.load(std::memory_order_relaxed);
        coalesced_pending.store(true, std::memory_order_relaxed);
        coalesced_count.fetch_add(1, std::memory_order_relaxed);
    }

    /// Creates the fence that covers pending coalesced signals, if any.
    void FlushCoalesced() {
        NoteOwnerEntry();
        if (coalesced_pending.load(std::memory_order_relaxed)) {
            SignalFenceBody([] {}, false);
        }
    }

    void SignalFence(std::function<void()>&& func, bool force_delay = false) {
        NoteOwnerEntry();
        SignalFenceBody(std::move(func), force_delay);
    }

private:
    /// The fence itself, with no owner check: what the entries above call once they checked (an entry that calls another is
    /// one call of the owner check).
    void SignalFenceBody(std::function<void()>&& func, bool force_delay) {
        // This fence is created after every coalesced signal, so it covers them.
        ResetCoalesced();
        SignalFenceCore<false>(std::move(func), force_delay);
    }

    /// The fence after the reset of the coalesced mark. `Posted` (posted_fence=post, FN2): the render thread playing a Fence
    /// packet. The caches then answer at the packet's place (ShouldFlushPosted, CommitAsyncFlushesPosted), and the two steps
    /// that reach the render thread or the back's state are left out: FlushCommands (the fence's own Queue submits inside the
    /// packet) and InvalidateGPUCache (the back called it at the post).
    template <bool Posted>
    void SignalFenceCore(std::function<void()>&& func, bool force_delay) {
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Queries, VideoCommon::BackStatsSelection::Level::Medium)) {
            BackStats::Add(BackStats::shared.fences_signaled, 1);
        }
        const bool delay_fence = force_delay || FencesDelayed();
        const bool should_flush = Posted ? ShouldFlushPosted() : ShouldFlush();
        last_signal_stubbed = !should_flush; // NAF-M: read by the same thread right after, in WaitPendingFences
        if constexpr (!can_async_check) {
            TryReleasePendingFences<false>();
        }
        bool has_tex_flush = false;
        if constexpr (Posted) {
            has_tex_flush = CommitAsyncFlushesPosted();
        } else {
            has_tex_flush = CommitAsyncFlushes();
        }
        TFence new_fence = CreateFence(!should_flush);
        std::unique_lock lock{guard, std::defer_lock};
        if constexpr (can_async_check) {
            lock.lock();
        }
        const u64 seq = next_commit_seq.fetch_add(1, std::memory_order_relaxed);
        last_queued_op_seq = seq;
        if (delay_fence) {
            uncommitted_operations.emplace_back(std::move(func));
        }
        ++operation_stamp;
        pending_operations.emplace_back(std::move(uncommitted_operations));
        pending_seqs.push_back(seq);
        pending_has_tex_flush.push_back(has_tex_flush ? 1 : 0);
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
        if (!Posted && should_flush) {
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
        if constexpr (!Posted) {
            rasterizer.InvalidateGPUCache();
        }
    }

    /// The reset of the coalesced mark, its count and the time of the last fence, by whoever creates or posts the fence
    /// that covers them. Relaxed, see the fields: a mark a signal sets after this store only asks for one fence more.
    void ResetCoalesced() noexcept {
        coalesced_pending.store(false, std::memory_order_relaxed);
        coalesced_count.store(0, std::memory_order_relaxed);
        last_coalesced_fence.store(std::chrono::steady_clock::now().time_since_epoch().count(), std::memory_order_relaxed);
    }

public:
    /// posted_fence=post (docs/critical-path-study.md 10.176 item 2, FN2), the back thread's half at the post: the guest
    /// increment of a sync point, and the reset of the coalesced mark, its count and the time of the last fence. The back
    /// resets them here and the render thread does not at the touch: the render thread touching fence p would erase a mark the
    /// back set for a later packet q > p, and the next release would skip with a fence owed (FN1-B1 from the other side).
    /// Reset at the post, the mark loses only signals of before p, which fence p covers; a signal the render thread sets in a
    /// packet before p after the post only asks for one fence more. Not an entry of the queue (the back touches none of its
    /// fields): the owner check is not called.
    void PostFenceOnBack(std::optional<u32> sync_point) {
        if (sync_point) {
            syncpoint_manager.IncrementGuest(*sync_point);
        }
        ResetCoalesced();
    }

    /// FN2, the render thread playing the Fence packet the back posted: the fence of SignalFenceBody without the reset (the
    /// back did it at the post), FlushCommands and InvalidateGPUCache (SignalFenceCore<true>). FencesDelayed is read once,
    /// here. A sync point's host increment is the operation, created here: it runs as SignalSyncPoint's does (at once after the
    /// queue, or on the fence thread with the fences delayed), after the render thread recorded everything before the packet.
    void SignalFencePosted(std::optional<u32> sync_point) {
        NoteOwnerEntry();
        if (sync_point) {
            const u32 value = *sync_point;
            SignalFenceCore<true>(std::function<void()>([this, value] { syncpoint_manager.IncrementHost(value); }), false);
        } else {
            SignalFenceCore<true>(std::function<void()>([] {}), false);
        }
    }

    /// FN2: whether the coalesced mark is owed its fence now (WaitPendingFences' rule: 256 signals, or 4 ms since the last
    /// fence). Any thread: the count and the time are atomics (relaxed; a stale value moves the fence by a signal).
    [[nodiscard]] bool CoalescedDue(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()) const {
        const auto last = std::chrono::steady_clock::time_point{
            std::chrono::steady_clock::duration{last_coalesced_fence.load(std::memory_order_relaxed)}};
        return coalesced_count.load(std::memory_order_relaxed) >= 256 || now - last >= std::chrono::milliseconds{4};
    }

    /// FN2: the waits of the render thread for the two cache locks while it played posted fences, since the last call (count,
    /// nanoseconds). Any thread.
    [[nodiscard]] std::pair<u64, u64> TakePostedLockWaits() noexcept {
        return {posted_lock_waits.exchange(0, std::memory_order_relaxed),
                posted_lock_wait_ns.exchange(0, std::memory_order_relaxed)};
    }

    void SignalSyncPoint(u32 value) {
        NoteOwnerEntry();
        syncpoint_manager.IncrementGuest(value);
        std::function<void()> func([this, value] { syncpoint_manager.IncrementHost(value); });
        SignalFenceBody(std::move(func), false);
    }

    [[nodiscard]] u64 LastQueuedOpSeq() const noexcept {
        return last_queued_op_seq;
    }

    [[nodiscard]] u64 NextCommitSeq() const noexcept {
        return next_commit_seq.load(std::memory_order_relaxed);
    }

    [[nodiscard]] u64 CompletedCommitSeq() const noexcept {
        return completed_commit_seq.load(std::memory_order_acquire);
    }

    /// Wait for an ALREADY-COMMITTED fence sequence (target_seq < NextCommitSeq()) without touching
    /// owner-only FenceManager state, allowing the render thread to continue running concurrently.
    void WaitForCommittedSeqOnly(u64 target_seq) {
        if constexpr (!can_async_check) {
            TryReleasePendingFences<true>();
            return;
        } else {
            if (target_seq == 0 ||
                completed_commit_seq.load(std::memory_order_acquire) >= target_seq) {
                return;
            }
            seq_waiters.fetch_add(1, std::memory_order_seq_cst);
            {
                std::unique_lock lk{seq_wait_mutex};
                seq_wait_cv.wait(lk, [&] {
                    return completed_commit_seq.load(std::memory_order_seq_cst) >= target_seq ||
                           seq_stopped.load(std::memory_order_acquire);
                });
            }
            seq_waiters.fetch_sub(1, std::memory_order_relaxed);
        }
    }

    /// Wait only until fence `target_seq` (and all earlier fences) have finished PopAsyncFlushes and operations.
    /// Does not push a tail marker fence behind unrelated newer fences already queued.
    void WaitForCommitSeq(u64 target_seq) {
        NoteOwnerEntry();
        if constexpr (!can_async_check) {
            TryReleasePendingFences<true>();
            return;
        } else {
            if (target_seq == 0) {
                WaitPendingFences(true);
                return;
            }
            if (completed_commit_seq.load(std::memory_order_acquire) >= target_seq) {
                return;
            }
            if (target_seq >= next_commit_seq.load(std::memory_order_relaxed)) {
                SignalFenceBody([] {}, false);
            }
            WaitForCommittedSeqOnly(target_seq);
        }
    }

    void WaitPendingFences([[maybe_unused]] bool force) {
        NoteOwnerEntry();
        if (coalesced_pending.load(std::memory_order_relaxed)) {
            // Every list end would otherwise cost a fence and a submit; sync points and the
            // regular fences cover whatever is still pending when they arrive.
            if (force || CoalescedDue()) {
                SignalFenceBody([] {}, false);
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
            SignalFenceBody(std::move(func), true);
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

    /// F1-B1, for the tests: the coalesced signals counted since the last regular fence (the count WaitPendingFences compares
    /// with 256).
    [[nodiscard]] u32 CoalescedSignals() const {
        return coalesced_count.load(std::memory_order_relaxed);
    }

    /// The mark of the coalesced signals whose fence is not created yet, for any thread (docs/critical-path-study.md 10.142
    /// FN1-B2: a read, not a use of the queue). Relaxed, as the field: the caller that decides with it (posted_fence, a
    /// skipped ReleaseFences(false)) also checks that R is caught up, because R is the thread that may set it late, and reads
    /// this mark AFTER that observation (FN1-B4: R sets it before it publishes that it played).
    [[nodiscard]] bool CoalescedPending() const {
        return coalesced_pending.load(std::memory_order_relaxed);
    }

    /// Shutdown phase 3 (docs/critical-path-study.md 10.7.2), with no producer of fences left: joins the fence thread
    /// (it leaves without running what is still queued) and drops the fences still queued without running their
    /// operations. Returns how many were dropped. Idempotent; the destructor only joins.
    u64 Stop() {
        seq_stopped.store(true, std::memory_order_release);
        {
            std::scoped_lock slk{seq_wait_mutex};
            seq_wait_cv.notify_all();
        }
        if constexpr (can_async_check) {
            if (fence_thread.joinable()) {
                StopFenceThread(fence_thread, guard, cv);
            }
        }
        std::queue<TFence> dropped_fences;
        std::deque<OperationList> dropped_operations;
        {
            std::scoped_lock lock{guard};
            dropped_fences.swap(fences);
            dropped_operations.swap(pending_operations);
            pending_seqs.clear();
            pending_has_tex_flush.clear();
            committed_tex_flushes_in_flight.store(0, std::memory_order_release);
            fences_in_flight.store(0, std::memory_order_release);
        }
        // The fences and the callables die here, outside `guard`.
        return static_cast<u64>(dropped_fences.size());
    }

    FenceWaitStats::FenceWork PendingFenceWork() const {
        return {
            .fences_in_flight = fences_in_flight.load(std::memory_order_acquire) != 0,
            .uncommitted_operations = !uncommitted_operations.empty(),
            .committed_flushes = ShouldWait(),
            .uncommitted_flushes = ShouldFlush(),
            .coalesced_pending = coalesced_pending.load(std::memory_order_relaxed),
        };
    }

    /// Temporary diagnostic switch (EDEN_DIAG_DELAY_FENCE_US): synthetic busy-wait on the fence release thread.
    void SetDiagDelayUs(u32 us) noexcept {
        diag_delay_us.store(us, std::memory_order_relaxed);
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
            // Joined already when Stop ran (shutdown phase 3).
            if (fence_thread.joinable()) {
                StopFenceThread(fence_thread, guard, cv);
            }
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
            const bool has_tex_flush = !pending_has_tex_flush.empty() && pending_has_tex_flush.front() != 0;
            if (ShouldWait(has_tex_flush) && !IsFenceSignaled(current_fence)) {
                if constexpr (force_wait) {
                    WaitFence(current_fence);
                } else {
                    return;
                }
            }
            PopAsyncFlushes(has_tex_flush);
            auto operations = std::move(pending_operations.front());
            pending_operations.pop_front();
            const u64 current_seq = pending_seqs.front();
            pending_seqs.pop_front();
            if (!pending_has_tex_flush.empty()) {
                pending_has_tex_flush.pop_front();
            }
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
            completed_commit_seq.store(current_seq, std::memory_order_release);
        }
    }

    void ReleaseThreadFunc(std::stop_token stop_token) {
        Common::SetCurrentThreadName("GPUFencingThread");
        Common::SetCurrentThreadPriority(Common::ThreadPriority::High);
        Common::SetCurrentThreadToPerformanceCores();
        // docs/critical-path-study.md 10.152 SB2 rule 2: a lot subtraction here acts at the played position.
        VideoCommon::DownloadLots::fence_thread = true;
        if (VideoCommon::LotCensus::Enabled()) {
            VideoCommon::LotCensus::fence_thread = true; // EDEN_LOT_CENSUS (SB1): the thread's own flag, read by its notes
        }

        TFence current_fence;
        OperationList current_operations;
        u64 current_seq = 0;
        bool current_has_tex_flush = false;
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
                current_seq = pending_seqs.front();
                current_has_tex_flush = !pending_has_tex_flush.empty() && pending_has_tex_flush.front() != 0;
                fences.pop();
                pending_operations.pop_front();
                pending_seqs.pop_front();
                if (!pending_has_tex_flush.empty()) {
                    pending_has_tex_flush.pop_front();
                }
            }
            if (!current_fence->IsStubbed()) {
                WaitFence(current_fence);
            }
            if (const u32 delay_us = diag_delay_us.load(std::memory_order_relaxed); delay_us != 0) [[unlikely]] {
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::microseconds(delay_us);
                while (std::chrono::steady_clock::now() < deadline) {
                }
            }
            PopAsyncFlushes(current_has_tex_flush);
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
            // Seq-cst Dekker pair with WaitForCommitSeq so a concurrent waiter never misses completion.
            completed_commit_seq.store(current_seq, std::memory_order_seq_cst);
            if (seq_waiters.load(std::memory_order_seq_cst) != 0) [[unlikely]] {
                std::scoped_lock slk{seq_wait_mutex};
                seq_wait_cv.notify_all();
            }
            if (BackStats::ForcedWaitSliceProbe()) {
                last_finished_stamp.store(BackStats::Stamp(), std::memory_order_relaxed); // NAF-M
            }
        }
    }

    bool ShouldWait(bool has_tex_flush = true) const {
        if (has_tex_flush && committed_tex_flushes_in_flight.load(std::memory_order_acquire) != 0) {
            std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
            return texture_cache.ShouldWaitAsyncFlushes() || buffer_cache.ShouldWaitAsyncFlushes() ||
                   query_cache.ShouldWaitAsyncFlushes();
        }
        std::scoped_lock lock{buffer_cache.mutex};
        return buffer_cache.ShouldWaitAsyncFlushes() || query_cache.ShouldWaitAsyncFlushes();
    }

    bool ShouldFlush() const {
        if (texture_cache.HasPendingUncommittedDownloads()) {
            std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
            return texture_cache.HasUncommittedFlushes() || buffer_cache.HasUncommittedFlushes() ||
                   query_cache.HasUncommittedFlushes();
        }
        std::scoped_lock lock{buffer_cache.mutex};
        return buffer_cache.HasUncommittedFlushes() || query_cache.HasUncommittedFlushes();
    }

    /// FN2, the render thread at a posted fence: the two cache locks, the wait for them counted (TakePostedLockWaits).
    [[nodiscard]] std::pair<std::unique_lock<decltype(TBufferCache::mutex)>, std::unique_lock<decltype(TTextureCache::mutex)>>
    LockCachesPosted() {
        std::unique_lock buffer_lock{buffer_cache.mutex, std::defer_lock};
        std::unique_lock texture_lock{texture_cache.mutex, std::defer_lock};
        if (std::try_lock(buffer_lock, texture_lock) != -1) {
            const auto start = std::chrono::steady_clock::now();
            std::lock(buffer_lock, texture_lock);
            const auto waited = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start);
            posted_lock_waits.fetch_add(1, std::memory_order_relaxed);
            posted_lock_wait_ns.fetch_add(static_cast<u64>(waited.count()), std::memory_order_relaxed);
        }
        return {std::move(buffer_lock), std::move(texture_lock)};
    }

    /// FN2-D1 and FN2-B1 item 3: the buffer cache's lots only up to the render thread's position, the query cache's render
    /// streamers only (the back's have nothing up to the packet: it required them quiet at the post).
    bool ShouldFlushPosted() {
        if (texture_cache.HasPendingUncommittedDownloads()) {
            const auto locks = LockCachesPosted();
            if (texture_cache.HasUncommittedFlushes() || buffer_cache.HasUncommittedFlushesAtSeat()) {
                return true;
            }
        } else {
            std::scoped_lock lock{buffer_cache.mutex};
            if (buffer_cache.HasUncommittedFlushesAtSeat()) {
                return true;
            }
        }
        return query_cache.HasUncommittedRenderFlushes();
    }

    void PopAsyncFlushes(bool has_tex_flush) {
        if (has_tex_flush) {
            {
                std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
                texture_cache.PopAsyncFlushes(
                    [this](DAddr addr, u64 size) { buffer_cache.NoteGuestWrite(addr, size); },
                    [this] { buffer_cache.NoteExternalQuietUniformWrite(); });
            }
            committed_tex_flushes_in_flight.fetch_sub(1, std::memory_order_release);
        }
        {
            std::scoped_lock lock{buffer_cache.mutex};
            buffer_cache.PopAsyncFlushes();
        }
        query_cache.PopAsyncFlushes();
    }

    [[nodiscard]] bool CommitAsyncFlushes() {
        VideoCommon::LotCensus::NoteFenceCommit(); // EDEN_LOT_CENSUS (SB1): once per fence, before the caches' own commits
        bool committed_tex = false;
        if (texture_cache.HasPendingUncommittedDownloads()) {
            std::scoped_lock lock{buffer_cache.mutex, texture_cache.mutex};
            if (texture_cache.HasUncommittedFlushes()) {
                texture_cache.CommitAsyncFlushes();
                committed_tex = true;
                committed_tex_flushes_in_flight.fetch_add(1, std::memory_order_release);
            }
            buffer_cache.CommitAsyncFlushes();
        } else {
            std::scoped_lock lock{buffer_cache.mutex};
            buffer_cache.CommitAsyncFlushes();
        }
        query_cache.CommitAsyncFlushes();
        return committed_tex;
    }

    /// FN2: the commit of a posted fence. The buffer cache takes its lots up to the render thread's position (SB2 rule 3, its
    /// seat); the query cache commits its render streamers and hands UnregisterPending's operation straight to the list, which
    /// is the render thread's (FN1-B2), instead of RasterizerInterface::SyncOperation, which would reach the render thread.
    [[nodiscard]] bool CommitAsyncFlushesPosted() {
        VideoCommon::LotCensus::NoteFenceCommit(); // EDEN_LOT_CENSUS (SB1): once per fence, as CommitAsyncFlushes
        bool committed_tex = false;
        if (texture_cache.HasPendingUncommittedDownloads()) {
            const auto locks = LockCachesPosted();
            if (texture_cache.HasUncommittedFlushes()) {
                texture_cache.CommitAsyncFlushes();
                committed_tex = true;
                committed_tex_flushes_in_flight.fetch_add(1, std::memory_order_release);
            }
            buffer_cache.CommitAsyncFlushes();
        } else {
            std::scoped_lock lock{buffer_cache.mutex};
            buffer_cache.CommitAsyncFlushes();
        }
        query_cache.CommitRenderAsyncFlushes(
            [](void* self, std::function<void()>&& func) {
                auto* const mgr = static_cast<FenceManager*>(self);
                mgr->uncommitted_operations.emplace_back(std::move(func));
                ++mgr->operation_stamp;
            },
            this);
        return committed_tex;
    }

    /// The mark and the count of the coalesced signals whose fence is not created yet (F1-B1). Written by the two signals
    /// on two threads, and reset by SignalFence on the render thread (or the thread that has it parked); read by
    /// WaitPendingFences, FlushCoalesced and PendingFenceWork. Every access is relaxed, on purpose: neither carries data.
    /// The mark only has to end up set (a store of true never needs to be seen before anything else), the count only has
    /// to add up (a read-modify-write: no signal is lost) and is compared with a bound, so a stale value moves the fence
    /// by one signal. What a signal made visible (its operation's writes, the list it appended to) is ordered by the
    /// hand-off that lets its thread touch that state at all (the render parked, see SignalFenceCoalescedDeferred), never by
    /// these two. A reset that lands between a signal's two updates leaves a mark without count or the reverse: one fence
    /// too early or too late by a signal, and the next signal sets both again. Release/acquire here would order nothing.
    std::atomic<bool> coalesced_pending{};
    std::atomic<u32> coalesced_count{};
    /// Queued fences whose downloads and operations have not run yet (SignalFence adds, TryReleasePendingFences and
    /// ReleaseThreadFunc remove; docs/speed-round.md V9.1). Always kept, read by PendingFenceWork.
    std::atomic<u32> fences_in_flight{};
    /// NAF-M (draw-path-plan.md 32.131), statistics only: when the fence thread finished its last fence (written there),
    /// and whether the fence the owner signalled last was a stub (the owner thread only).
    std::atomic<u64> last_finished_stamp{};
    bool last_signal_stubbed{};

    /// The time of the last fence, as steady_clock ticks since its epoch: written by whoever resets the mark (the render
    /// thread's fences, the back at a post: FN2) and read by CoalescedDue on either. Relaxed, as the mark.
    std::atomic<std::chrono::steady_clock::rep> last_coalesced_fence{std::chrono::steady_clock::now().time_since_epoch().count()};
    /// FN2: the render thread's waits for the two cache locks at a posted fence (LockCachesPosted).
    std::atomic<u64> posted_lock_waits{};
    std::atomic<u64> posted_lock_wait_ns{};
    /// Temporary diagnostic switch (EDEN_DIAG_DELAY_FENCE_US): synthetic busy-wait per released fence.
    std::atomic<u32> diag_delay_us{0};
    std::queue<TFence> fences;
    std::deque<u64> pending_seqs;
    std::deque<u8> pending_has_tex_flush;
    std::atomic<u32> committed_tex_flushes_in_flight{0};
    std::atomic<u64> next_commit_seq{1};
    std::atomic<u64> completed_commit_seq{0};
    std::atomic<u32> seq_waiters{0};
    std::atomic<bool> seq_stopped{false};
    u64 last_queued_op_seq{0};
    u64 operation_stamp{1};
    std::mutex seq_wait_mutex;
    std::condition_variable seq_wait_cv;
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

    /// SetOwnerCheck's: null (the default) means no check, a null test at each entry of the first group.
    OwnerCheck owner_check{};
    void* owner_context{};
    void NoteOwnerEntry() const noexcept {
        if (owner_check != nullptr) [[unlikely]] {
            owner_check(owner_context);
        }
    }

    std::mutex guard;
    std::mutex ring_guard;
    std::condition_variable cv;

    std::jthread fence_thread;

    DelayedDestructionRing<TFence, 8> delayed_destruction_ring;
};

} // namespace VideoCommon

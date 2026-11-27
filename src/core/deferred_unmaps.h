// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// docs/critical-path-study.md 10.19 (E1-A-B2): the queue of unmap requests held during the shutdown. From phase 1's entry
// to the drain after phase 4 (VideoCommon::SessionLifecycle::BeginUnmapDeferral/EndUnmapDeferral), the two points every
// device or GPU VA unmap goes through (Core::DeviceMemoryManager::Unmap/Free/UnregisterProcess and
// Tegra::MemoryManager::Unmap) hand their request to Defer and return, leaving the translation, the allocator and the
// registered process as they were: a session closed by IPC while ServerManager::Stop waits for it, a GpuMemoryRelease
// timer that fires before ClearPendingEvents and vi's OnTerminate all reach those points while a GPFIFO already accepted
// may still be fetched (phases 1 and 2). Drain runs the requests in the order they came, once, with every GPU thread gone.
//
// 10.23 widens the same gate: Tegra::MemoryManager::MapSparse (a sparse mapping's release), the GPU VA allocators' Free
// (nvhost_as_gpu and Host1x's pin allocator) and the heap mapper's Unmap queue too, so that no range is handed out again
// before the drain; and each entry counts itself in flight (DeferOrEnter), so that the window's opening waits for a body
// that began before it.
//
// Outside the window, DeferOrEnter costs two sequentially consistent read-modify-writes of the lifecycle's in-flight
// count and one load of its flag (no lock, no allocation); unmap is not on the draw path (ioctls, session teardown,
// timers). The queue's mutex is a leaf: DeferOrEnter takes nothing else under it, so a caller may hold its own locks
// (nvmap's handle and queue locks, the container's session guard, the heap mapper's guard, nvhost_as_gpu's mutex).
//
// 10.32 (closes 10.26): while the window is open, a new map or reservation whose range overlaps a held request of the same
// owner is refused at its entry point (RefuseOverlap): accepted, the held release would erase it at the drain, or swap the
// memory behind an address that accepted GPU work still reads. Outside the window RefuseOverlap is one acquire load of the
// flag and a branch (maps are ioctls and pins, not draws).
//
// 10.35 (closes 10.33): one request can release a range and map it again (a Remap or NativeRemap batch whose earlier
// entry returns a range to sparse and a later one maps it). In the window the release is held, so the map would be
// refused after the earlier entries applied, and the request could report success with records the GPU does not see.
// Such a request checks all its entries first (RequestReleases with RefuseOverlap) and is refused whole, before it
// changes anything. Outside the window it does not build the set (Deferring: one acquire load per request).
//
// Pure (standard library and the pure lifecycle header); tests: src/tests/video_core/session_lifecycle.cpp
// (tools/frame-stats-harness, -O2, TSan, ASan+UBSan, and session-lifecycle-mutants.py).

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

#include "video_core/session_lifecycle.h"

namespace Core {

/// Whether [a, a + a_size) and [b, b + b_size) share a byte; an empty range overlaps nothing.
[[nodiscard]] constexpr bool RangesOverlap(std::uint64_t a, std::uint64_t a_size, std::uint64_t b,
                                           std::uint64_t b_size) noexcept {
    return a_size != 0 && b_size != 0 && a < b + b_size && b < a + a_size;
}

/// 10.35: the ranges a request's earlier entries release (held in the window), for its pre-pass. Built only while the
/// window is open; a request has at most a few hundred entries (NativeRemap: 256), so a linear scan is enough.
class RequestReleases {
public:
    void Add(std::uint64_t address, std::uint64_t size) {
        if (size != 0) {
            ranges.push_back({address, size});
        }
    }

    [[nodiscard]] bool Overlaps(std::uint64_t address, std::uint64_t size) const noexcept {
        return std::any_of(ranges.begin(), ranges.end(), [address, size](const Range& released) {
            return RangesOverlap(released.address, released.size, address, size);
        });
    }

private:
    struct Range {
        std::uint64_t address;
        std::uint64_t size;
    };
    std::vector<Range> ranges;
};

template <class Request>
class DeferredUnmapQueue {
public:
    explicit DeferredUnmapQueue(
        VideoCommon::SessionLifecycle& lifecycle_ = VideoCommon::SessionLifecycle::Current()) noexcept
        : lifecycle{&lifecycle_} {}

    /// An owner destroyed before the drain (an address space nobody references any more): its requests go with its
    /// tables, which no GPU thread reads. Counted, not run.
    ~DeferredUnmapQueue() {
        lifecycle->NoteDiscards(VideoCommon::SessionDiscard::DroppedUnmaps, requests.size());
    }

    DeferredUnmapQueue(const DeferredUnmapQueue&) = delete;
    DeferredUnmapQueue& operator=(const DeferredUnmapQueue&) = delete;

    /// At the entry point (10.23 item 3), before the body touches anything: engaged when the caller runs the body now,
    /// counted in flight until the result is destroyed (keep it for the whole body); disengaged when the request was
    /// queued, and the caller returns without touching its tables.
    [[nodiscard]] VideoCommon::UnmapBody DeferOrEnter(const Request& request) {
        for (;;) {
            if (VideoCommon::UnmapBody body = lifecycle->EnterUnmapBody()) [[likely]] {
                return body;
            }
            std::scoped_lock lock{mutex};
            // Again under the lock: the window closes before the drain takes this lock, so a request that raced the close
            // either enters again (and runs at once) or is taken by that drain, never left behind it.
            if (lifecycle->IsDeferringUnmaps()) {
                requests.push_back(request);
                lifecycle->NoteDiscards(VideoCommon::SessionDiscard::DeferredUnmaps, 1);
                return {};
            }
        }
    }

    /// 10.32: at a map or reservation entry point, before it changes anything. True (refused: the caller returns its
    /// failure value) when the window is open and `overlaps(request)` holds for a held request, or (10.35) the range
    /// overlaps one that an earlier entry of the same request releases (`released`, which that entry's release would
    /// hold); counted as RefusedRemaps and warned (rate-limited) by the lifecycle. Reads the queue under its own leaf
    /// lock only.
    template <class Overlaps>
    [[nodiscard]] bool RefuseOverlap(Overlaps&& overlaps, const char* where, std::uint64_t address, std::uint64_t size,
                                     const RequestReleases* released = nullptr) {
        if (!lifecycle->IsDeferringUnmaps()) [[likely]] {
            return false;
        }
        if (released == nullptr || !released->Overlaps(address, size)) {
            std::scoped_lock lock{mutex};
            if (std::none_of(requests.begin(), requests.end(), overlaps)) {
                return false;
            }
        }
        lifecycle->NoteRefusedRemap(where, address, size);
        return true;
    }

    /// 10.35: whether the window is open, for a request that must check all its entries before it applies one (one
    /// acquire load). Racy by nature: a window that opens after this read is met by each entry point's own gate.
    [[nodiscard]] bool Deferring() const noexcept {
        return lifecycle->IsDeferringUnmaps();
    }

    /// Drops the held requests without running them or counting them as dropped: for an owner whose destructor already
    /// does what they would (the heap mapper unmaps every range it still holds). Returns how many there were.
    std::size_t Discard() {
        std::scoped_lock lock{mutex};
        const std::size_t count = requests.size();
        requests.clear();
        return count;
    }

    /// Runs the held requests in arrival order, outside the lock, and returns how many ran. A second call finds the
    /// queue empty: each request runs once. `run` must perform the request itself, not call the entry point again.
    template <class Run>
    std::size_t Drain(Run&& run) {
        std::vector<Request> taken;
        {
            std::scoped_lock lock{mutex};
            taken.swap(requests);
        }
        for (const Request& request : taken) {
            run(request);
        }
        return taken.size();
    }

    [[nodiscard]] std::size_t Pending() const {
        std::scoped_lock lock{mutex};
        return requests.size();
    }

private:
    VideoCommon::SessionLifecycle* lifecycle;
    mutable std::mutex mutex;
    std::vector<Request> requests;
};

/// The live owners of a queue of one type, so that the drain reaches every one: Tegra::MemoryManager has one per address
/// space (nvhost_as_gpu) plus Host1x's, and an address space bound to no channel is still alive and still queues. An
/// owner adds itself when built and removes itself when destroyed. Lock order: this mutex, then an owner's queue mutex.
template <class Owner>
class DeferredUnmapOwners {
public:
    void Add(Owner* owner) {
        std::scoped_lock lock{mutex};
        owners.push_back(owner);
    }

    void Remove(Owner* owner) {
        std::scoped_lock lock{mutex};
        owners.erase(std::remove(owners.begin(), owners.end(), owner), owners.end());
    }

    /// Calls `drain_one(owner)` (which returns how many requests it ran) for every live owner, under this mutex so none
    /// is destroyed meanwhile; returns the total.
    template <class DrainOne>
    std::size_t DrainAll(DrainOne&& drain_one) {
        std::scoped_lock lock{mutex};
        std::size_t total = 0;
        for (Owner* owner : owners) {
            total += drain_one(*owner);
        }
        return total;
    }

    [[nodiscard]] std::size_t Size() const {
        std::scoped_lock lock{mutex};
        return owners.size();
    }

private:
    mutable std::mutex mutex;
    std::vector<Owner*> owners;
};

} // namespace Core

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
// Outside the window, Defer costs one acquire load of the lifecycle's flag (no lock, no allocation); unmap is not on the
// draw path (ioctls, session teardown, timers). The queue's mutex is a leaf: Defer takes nothing else under it, so a
// caller may hold its own locks (nvmap's handle and queue locks, the container's session guard, the heap mapper's guard).
//
// Pure (standard library and the pure lifecycle header); tests: src/tests/video_core/session_lifecycle.cpp
// (tools/frame-stats-harness, -O2, TSan, ASan+UBSan, and session-lifecycle-mutants.py).

#include <algorithm>
#include <cstddef>
#include <mutex>
#include <vector>

#include "video_core/session_lifecycle.h"

namespace Core {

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

    /// At the entry point: true when the request was queued (the caller returns without touching its tables).
    [[nodiscard]] bool Defer(const Request& request) {
        if (!lifecycle->IsDeferringUnmaps()) [[likely]] {
            return false;
        }
        std::scoped_lock lock{mutex};
        // Again under the lock: the window closes before the drain takes this lock, so a request that raced the close
        // either runs at once here or is taken by that drain, never left behind it.
        if (!lifecycle->IsDeferringUnmaps()) {
            return false;
        }
        requests.push_back(request);
        lifecycle->NoteDiscards(VideoCommon::SessionDiscard::DeferredUnmaps, 1);
        return true;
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

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// docs/draw-path-plan.md 32.210: the queue of GPU::Impl's sync operations (RequestSyncOperation, TickWork,
// WaitForSyncOperation) and its end at shutdown. GPU::Impl::BeginShutdown stops it (shutdown phase 1) while the threads
// that serve it (the GPU thread, the back thread under the split, the render thread for a lent draw) and the guest cores
// still run, until Kernel::ShutdownCores joins the cores. A guest read (GPU::Impl::OnCPURead) that queued its
// operation after the last serve waited forever and ShutdownCores waited for it: the emulator hung on close (32.206,
// with read traps, which make those reads frequent). After Stop, a request is dropped without running and its waiter goes on; the
// waiter serves the drop itself, through the same one-at-a-time server, so completions keep the queue's order and a
// request still running on another server is never left behind by a waiter that returned. Pure (std only).

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <list>
#include <mutex>
#include <utility>

namespace VideoCommon {

class SyncRequests {
public:
    using Request = std::function<void()>;

    /// Queues a request; returns its fence. The flag is set under the lock, with the request already queued.
    [[nodiscard]] std::uint64_t Push(Request&& request) {
        std::scoped_lock lock{mutex};
        return EnqueueLocked(std::move(request));
    }

    [[nodiscard]] bool TryPushFireAndForget(Request&& request) {
        std::scoped_lock lock{mutex};
        if (stopped) {
            request = nullptr;
            ++abandoned;
            return false;
        }
        (void)EnqueueLocked(std::move(request));
        return true;
    }

    /// TickWork's look before the lock: false only when no request is queued as seen under the lock.
    [[nodiscard]] bool MaybePending() const {
        return has_requests.load(std::memory_order_acquire);
    }

    /// The server's look after it lets go (ExclusiveServer's `pending`).
    [[nodiscard]] bool Pending() const {
        return has_requests.load(std::memory_order_seq_cst);
    }

    [[nodiscard]] std::uint64_t CurrentFence() const {
        return current_fence.load(std::memory_order_acquire);
    }

    /// The body of one serve (one server at a time, ExclusiveServer): empties the queue in order, running each request
    /// outside the lock; after Stop, drops them without running. Returns the requests dropped by this serve.
    std::uint64_t ServeQueued() {
        std::unique_lock lock{mutex};
        std::uint64_t dropped = 0;
        while (!requests.empty()) {
            Request request = std::move(requests.front());
            requests.pop_front();
            if (stopped) {
                // Its captures may point into the waiter's frame: destroyed here, before the waiter can return.
                request = nullptr;
                ++dropped;
            } else {
                lock.unlock();
                request();
                request = nullptr;
                lock.lock();
            }
            current_fence.fetch_add(1, std::memory_order_release);
            cv.notify_all();
        }
        abandoned += dropped;
        // Under the lock with the queue empty: no request can be queued between the loop's last check and this store.
        has_requests.store(false, std::memory_order_relaxed);
        return dropped;
    }

    /// No thread serves the queue from here on: the waiters drop what is queued (and what comes later) themselves.
    void Stop() {
        {
            std::scoped_lock lock{mutex};
            stopped = true;
        }
        cv.notify_all();
    }

    /// The fence of the newest request queued.
    [[nodiscard]] std::uint64_t LastFence() const {
        std::scoped_lock lock{mutex};
        return last_fence;
    }

    [[nodiscard]] bool Stopped() const {
        std::scoped_lock lock{mutex};
        return stopped;
    }

    /// Requests dropped by Stop's rule so far.
    [[nodiscard]] std::uint64_t Abandoned() const {
        std::scoped_lock lock{mutex};
        return abandoned;
    }

    /// Waits until the request of `fence` completed (ran or was dropped). `serve_now()` runs one serve through the
    /// one-at-a-time server (it returns at once when another thread serves: that one completes the queue); it is called
    /// only after Stop. `on_slow(fence, current, waited)` is called once, without the lock, when the wait passes
    /// `slow_after` (diagnostic of a wait that does not end).
    template <class ServeNow, class OnSlow>
    void Wait(std::uint64_t fence, ServeNow&& serve_now, OnSlow&& on_slow,
              std::chrono::steady_clock::duration slow_after) {
        std::unique_lock lock{mutex};
        const auto done = [this, fence] { return CurrentFence() >= fence; };
        if (done()) {
            return;
        }
        const auto start = std::chrono::steady_clock::now();
        bool slow_noted = false;
        while (!done()) {
            if (stopped) {
                lock.unlock();
                serve_now();
                lock.lock();
                if (done()) {
                    return;
                }
                // Another server holds the queue: it notifies after each request it completes.
                cv.wait(lock, done);
                return;
            }
            const auto deadline = start + slow_after;
            if (!slow_noted) {
                if (cv.wait_until(lock, deadline, [&] { return done() || stopped; })) {
                    continue;
                }
                slow_noted = true;
                const std::uint64_t current = CurrentFence();
                lock.unlock();
                on_slow(fence, current, std::chrono::steady_clock::now() - start);
                lock.lock();
                continue;
            }
            cv.wait(lock, [&] { return done() || stopped; });
        }
    }

private:
    std::uint64_t EnqueueLocked(Request&& request) {
        requests.emplace_back(std::move(request));
        const auto fence = ++last_fence;
        has_requests.store(true, std::memory_order_seq_cst);
        return fence;
    }

    mutable std::mutex mutex;
    std::condition_variable cv;
    std::list<Request> requests;
    std::uint64_t last_fence{};
    std::atomic<std::uint64_t> current_fence{};
    /// Set with each request queued, cleared under the lock once a serve emptied the queue; read without the lock.
    std::atomic<bool> has_requests{};
    bool stopped{};
    std::uint64_t abandoned{};
};

} // namespace VideoCommon

// SPDX-FileCopyrightText: 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <list>
#include <mutex>

#include "common/common_types.h"

namespace Tegra {

namespace Host1x {

class SyncpointManager {
public:
    u32 GetGuestSyncpointValue(u32 id) const {
        return syncpoints_guest[id].load(std::memory_order_acquire);
    }

    u32 GetHostSyncpointValue(u32 id) const {
        return syncpoints_host[id].load(std::memory_order_acquire);
    }

    struct RegisteredAction {
        explicit RegisteredAction(u64 id_, u32 expected_value_, std::function<void()>&& action_)
            : id{id_}, expected_value{expected_value_}, action{std::move(action_)} {}
        u64 id;
        u32 expected_value;
        std::function<void()> action;
    };

    /// E1-A-B1 (docs/critical-path-study.md 10.18): a registered action is named by an ID that is never reused, not by
    /// its list node. An action that already ran left the list, and a later registration on the same syncpoint may get
    /// the same node address; deregistering the old handle must then find nothing instead of erasing the new action.
    /// id 0 names no action (it ran at registration, or the handle was reset).
    struct ActionHandle {
        u64 id{};
    };

    template <typename Func>
    ActionHandle RegisterGuestAction(u32 syncpoint_id, u32 expected_value, Func&& action) {
        return RegisterAction(syncpoints_guest[syncpoint_id], guest_action_storage[syncpoint_id],
                              expected_value, std::move(action));
    }

    template <typename Func>
    ActionHandle RegisterHostAction(u32 syncpoint_id, u32 expected_value, Func&& action) {
        return RegisterAction(syncpoints_host[syncpoint_id], host_action_storage[syncpoint_id],
                              expected_value, std::move(action));
    }

    /// Removes the action without running it, under the guard. Returns false when it is no longer registered (it ran
    /// or was dropped, or the handle names none): a no-op by design, since a caller racing Increment cannot know.
    bool DeregisterGuestAction(u32 syncpoint_id, const ActionHandle& handle);

    bool DeregisterHostAction(u32 syncpoint_id, const ActionHandle& handle);

    /// Called when IncrementHost advances a syncpoint, outside `guard` and before waking waiters.
    using HostMirrorFn = void (*)(void* owner, u32 syncpoint_id, u32 new_value);
    using HostIncrementHookFn = void (*)(void* owner, u32 syncpoint_id);

    void SetHostMirror(void* owner, HostMirrorFn fn);
    void ClearHostMirror(void* owner);
    void SetHostIncrementHook(void* owner, HostIncrementHookFn fn);
    void ClearHostIncrementHook(void* owner);

    void IncrementGuest(u32 syncpoint_id);

    void IncrementHost(u32 syncpoint_id);

    void WaitGuest(u32 syncpoint_id, u32 expected_value);

    void WaitHost(u32 syncpoint_id, u32 expected_value);

    /// Session shutdown, phase 1 (docs/critical-path-study.md 10.7.2): every WaitHost/WaitGuest returns, now and from
    /// here on, whether or not its value was reached, so that a service thread parked in one (NvHostCtrl's wait under
    /// StallApplication) lets StopServiceThreads finish. The manager belongs to the session (Host1x is rebuilt per game).
    void CancelWaits();

    /// Session shutdown, phase 2: destroys the guest and host actions still registered (Composite's syncpoint action
    /// captures GPU::Impl*) without running them. Returns how many were dropped.
    [[nodiscard]] u64 ClearPendingActions();

    /// E1-A-B1 (docs/critical-path-study.md 10.12): returns once no action/hook is running. Increment splices due
    /// actions out under `guard` and runs them unlocked while `active_action_runners > 0`, so waiting until it reaches
    /// zero is an exact barrier without holding `guard` during callbacks.
    void FlushHostActions();

    [[nodiscard]] bool WaitsCancelled() const {
        return waits_cancelled.load(std::memory_order_acquire);
    }

    bool IsReadyGuest(u32 syncpoint_id, u32 expected_value) const {
        return syncpoints_guest[syncpoint_id].load(std::memory_order_acquire) >= expected_value;
    }

    bool IsReadyHost(u32 syncpoint_id, u32 expected_value) const {
        return syncpoints_host[syncpoint_id].load(std::memory_order_acquire) >= expected_value;
    }

private:
    void Increment(std::atomic<u32>& syncpoint, std::condition_variable& wait_cv,
                   std::list<RegisteredAction>& action_storage, u32 syncpoint_id, bool is_host);

    ActionHandle RegisterAction(std::atomic<u32>& syncpoint,
                                std::list<RegisteredAction>& action_storage, u32 expected_value,
                                std::function<void()>&& action);

    bool DeregisterAction(std::list<RegisteredAction>& action_storage, const ActionHandle& handle);

    void Wait(std::atomic<u32>& syncpoint, std::condition_variable& wait_cv, u32 expected_value);

    static constexpr size_t NUM_MAX_SYNCPOINTS = 192;

    std::array<std::atomic<u32>, NUM_MAX_SYNCPOINTS> syncpoints_guest{};
    std::array<std::atomic<u32>, NUM_MAX_SYNCPOINTS> syncpoints_host{};

    std::array<std::list<RegisteredAction>, NUM_MAX_SYNCPOINTS> guest_action_storage;
    std::array<std::list<RegisteredAction>, NUM_MAX_SYNCPOINTS> host_action_storage;

    std::atomic<bool> waits_cancelled{false};

    /// The last action ID handed out; under `guard`. 64 bits do not wrap within a session.
    u64 last_action_id{};
    u32 active_action_runners{};
    void* host_mirror_owner{};
    HostMirrorFn host_mirror_fn{};
    void* host_increment_hook_owner{};
    HostIncrementHookFn host_increment_hook_fn{};

    std::mutex guard;
    std::condition_variable wait_guest_cv;
    std::condition_variable wait_host_cv;
    std::condition_variable action_flush_cv;
};

} // namespace Host1x

} // namespace Tegra

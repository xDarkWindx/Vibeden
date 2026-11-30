// SPDX-FileCopyrightText: Copyright 2025 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include "video_core/host1x/syncpoint_manager.h"

namespace Tegra {

namespace Host1x {

SyncpointManager::ActionHandle SyncpointManager::RegisterAction(
    std::atomic<u32>& syncpoint, std::list<RegisteredAction>& action_storage, u32 expected_value,
    std::function<void()>&& action) {
    if (syncpoint.load(std::memory_order_acquire) >= expected_value) {
        action();
        return {};
    }

    std::scoped_lock lk(guard);
    if (syncpoint.load(std::memory_order_relaxed) >= expected_value) {
        action();
        return {};
    }
    auto it = action_storage.begin();
    while (it != action_storage.end()) {
        if (it->expected_value >= expected_value) {
            break;
        }
        ++it;
    }
    const u64 id = ++last_action_id;
    action_storage.emplace(it, id, expected_value, std::move(action));
    return ActionHandle{id};
}

bool SyncpointManager::DeregisterAction(std::list<RegisteredAction>& action_storage,
                                        const ActionHandle& handle) {
    // Looked up by ID under the guard (E1-A-B1): the caller races Increment, which may already have run and erased this
    // action; its node may since hold another action on the same syncpoint, so a stale node is never compared. The guard
    // is taken even for id 0 (never stored): nvhost_ctrl relies on it as the barrier for an action in flight.
    std::scoped_lock lk(guard);
    for (auto it = action_storage.begin(); it != action_storage.end(); ++it) {
        if (it->id == handle.id) {
            action_storage.erase(it);
            return true;
        }
    }
    return false;
}

bool SyncpointManager::DeregisterGuestAction(u32 syncpoint_id, const ActionHandle& handle) {
    return DeregisterAction(guest_action_storage[syncpoint_id], handle);
}

bool SyncpointManager::DeregisterHostAction(u32 syncpoint_id, const ActionHandle& handle) {
    return DeregisterAction(host_action_storage[syncpoint_id], handle);
}

void SyncpointManager::IncrementGuest(u32 syncpoint_id) {
    Increment(syncpoints_guest[syncpoint_id], wait_guest_cv, guest_action_storage[syncpoint_id]);
}

void SyncpointManager::IncrementHost(u32 syncpoint_id) {
    Increment(syncpoints_host[syncpoint_id], wait_host_cv, host_action_storage[syncpoint_id]);
}

void SyncpointManager::WaitGuest(u32 syncpoint_id, u32 expected_value) {
    Wait(syncpoints_guest[syncpoint_id], wait_guest_cv, expected_value);
}

void SyncpointManager::WaitHost(u32 syncpoint_id, u32 expected_value) {
    Wait(syncpoints_host[syncpoint_id], wait_host_cv, expected_value);
}

void SyncpointManager::Increment(std::atomic<u32>& syncpoint, std::condition_variable& wait_cv,
                                 std::list<RegisteredAction>& action_storage) {
    auto new_value{syncpoint.fetch_add(1, std::memory_order_acq_rel) + 1};

    std::scoped_lock lk(guard);
    auto it = action_storage.begin();
    while (it != action_storage.end()) {
        if (it->expected_value > new_value) {
            break;
        }
        it->action();
        it = action_storage.erase(it);
    }
    wait_cv.notify_all();
}

void SyncpointManager::CancelWaits() {
    {
        // Under the guard: a waiter that tested the predicate holds it until it sleeps, so the store cannot fall
        // between its test and its wait (the notification below would be lost).
        std::scoped_lock lk(guard);
        waits_cancelled.store(true, std::memory_order_release);
    }
    wait_guest_cv.notify_all();
    wait_host_cv.notify_all();
}

void SyncpointManager::FlushHostActions() {
    // An action in flight holds the guard (Increment): acquiring it waits for that action to return.
    std::scoped_lock lk(guard);
}

u64 SyncpointManager::ClearPendingActions() {
    std::array<std::list<RegisteredAction>, NUM_MAX_SYNCPOINTS> dropped_guest;
    std::array<std::list<RegisteredAction>, NUM_MAX_SYNCPOINTS> dropped_host;
    u64 dropped = 0;
    {
        std::scoped_lock lk(guard);
        for (size_t i = 0; i < NUM_MAX_SYNCPOINTS; ++i) {
            dropped += guest_action_storage[i].size() + host_action_storage[i].size();
            dropped_guest[i].swap(guest_action_storage[i]);
            dropped_host[i].swap(host_action_storage[i]);
        }
    }
    // The callables (and what they captured) are destroyed here, outside the guard.
    return dropped;
}

void SyncpointManager::Wait(std::atomic<u32>& syncpoint, std::condition_variable& wait_cv,
                            u32 expected_value) {
    const auto pred = [&]() {
        return syncpoint.load(std::memory_order_acquire) >= expected_value ||
               waits_cancelled.load(std::memory_order_acquire);
    };
    if (pred()) {
        return;
    }

    std::unique_lock lk(guard);
    wait_cv.wait(lk, pred);
}

} // namespace Host1x

} // namespace Tegra

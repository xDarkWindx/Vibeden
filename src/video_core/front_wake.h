// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>

// SL-1 (docs/critical-path-study.md 8.4 to 8.6, policy front_wake=event; own port of the mechanism of xDarkWindx/xLichx
// 1d471c6, gpu_thread.cpp 102-178 and nx2.h Nx2PendingWake and Nx2SemaphoreWaiters::OnWrite): the front, with a channel
// suspended and the guest queue empty, waits on an event instead of sleeping 1 ms. What wakes it: a new guest command
// (ThreadManager::PushCommand) and a write that lands on a word a suspended channel waits for, with a value that meets
// it (the back, or the fence thread for a report behind a fence). A guest CPU store sends nothing: the front polls in
// short slices for a while after its last progress, then sleeps in longer ones.
namespace VideoCommon::FrontWake {

/// Why the front woke (the counters of the line).
enum class Origin : std::uint8_t { Command, Latch, Count };

class Event {
public:
    void Notify(Origin origin) {
        notified[static_cast<std::size_t>(origin)].fetch_add(1, std::memory_order_relaxed);
        if (!woken.exchange(true, std::memory_order_seq_cst) && sleeping.load(std::memory_order_seq_cst)) {
            std::scoped_lock lock{mutex};
            condition.notify_one();
        }
    }

    /// The front, before it looks at the channels: a notification from here on ends the next wait at once.
    void Arm() {
        woken.store(false, std::memory_order_seq_cst);
    }

    /// Spins (yielding) until `until` or a notification; true when notified.
    [[nodiscard]] bool Poll(std::chrono::steady_clock::time_point until) {
        while (std::chrono::steady_clock::now() < until) {
            if (woken.load(std::memory_order_acquire)) {
                return true;
            }
            std::this_thread::yield();
        }
        return woken.load(std::memory_order_acquire);
    }

    /// Blocks for at most `duration` or until a notification; true when notified.
    [[nodiscard]] bool Sleep(std::chrono::microseconds duration) {
        std::unique_lock lock{mutex};
        sleeping.store(true, std::memory_order_seq_cst);
        const bool notified_now =
            condition.wait_for(lock, duration, [this] { return woken.load(std::memory_order_seq_cst); });
        sleeping.store(false, std::memory_order_seq_cst);
        return notified_now;
    }

    [[nodiscard]] std::uint64_t TakeNotified(Origin origin) {
        return notified[static_cast<std::size_t>(origin)].exchange(0, std::memory_order_relaxed);
    }

private:
    std::atomic<bool> woken{false};
    std::atomic<bool> sleeping{false};
    std::mutex mutex;
    std::condition_variable condition;
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(Origin::Count)> notified{};
};

/// Off unless front_wake=event (set before the GPU thread starts): the hooks then cost one relaxed load.
inline std::atomic<bool> enabled{false};

[[nodiscard]] inline Event& SessionEvent() {
    static Event event;
    return event;
}

/// The words suspended channels wait for (one per channel, keyed by its Puller), for the latch. Written by the front
/// (Add, Remove); read by the writers (OnWrite: the back, the fence thread) under a mutex, held for no callback; the
/// writers pay one atomic load while nothing waits.
class SuspendedWords {
public:
    static constexpr std::size_t Capacity = 64;
    static constexpr std::uint32_t OpEqual = 0x1;
    static constexpr std::uint32_t OpGequal = 0x4;

    /// False when the table is full: that channel is not woken by its latch (the polls still find it).
    bool Add(const void* owner, std::uint64_t device, std::uint32_t value, std::uint32_t op) {
        std::scoped_lock lock{mutex};
        Entry* slot = nullptr;
        for (auto& entry : entries) {
            if (entry.owner == owner) {
                slot = &entry;
                break;
            }
            if (slot == nullptr && entry.owner == nullptr) {
                slot = &entry;
            }
        }
        if (slot == nullptr) {
            return false;
        }
        if (slot->owner == nullptr) {
            count.fetch_add(1, std::memory_order_release);
        }
        *slot = {owner, device, value, op};
        return true;
    }

    void Remove(const void* owner) {
        if (count.load(std::memory_order_acquire) == 0) {
            return;
        }
        std::scoped_lock lock{mutex};
        for (auto& entry : entries) {
            if (entry.owner == owner) {
                entry = {};
                count.fetch_sub(1, std::memory_order_release);
            }
        }
    }

    [[nodiscard]] bool Waits(std::uint64_t device) {
        if (count.load(std::memory_order_acquire) == 0) {
            return false;
        }
        std::scoped_lock lock{mutex};
        for (const auto& entry : entries) {
            if (entry.owner != nullptr && entry.device == device) {
                return true;
            }
        }
        return false;
    }

    /// A write of `value` landed at the word at `device`: true when it meets a suspended channel (the caller wakes the
    /// front). A mask acquire is never met here: its polls find it.
    [[nodiscard]] bool OnWrite(std::uint64_t device, std::uint32_t value) {
        if (count.load(std::memory_order_acquire) == 0) [[likely]] {
            return false;
        }
        std::scoped_lock lock{mutex};
        for (const auto& entry : entries) {
            if (entry.owner != nullptr && entry.device == device && Meets(entry.op, entry.value, value)) {
                return true;
            }
        }
        return false;
    }

    void Clear() {
        std::scoped_lock lock{mutex};
        entries = {};
        count.store(0, std::memory_order_release);
    }

    [[nodiscard]] static constexpr bool Meets(std::uint32_t op, std::uint32_t target, std::uint32_t value) {
        return op == OpEqual ? value == target : op == OpGequal ? value >= target : false;
    }

private:
    struct Entry {
        const void* owner{};
        std::uint64_t device{};
        std::uint32_t value{};
        std::uint32_t op{};
    };
    std::mutex mutex;
    std::array<Entry, Capacity> entries{};
    std::atomic<std::size_t> count{};
};

[[nodiscard]] inline SuspendedWords& SessionWords() {
    static SuspendedWords words;
    return words;
}

/// Called where a write lands in guest memory (acquire_answer.h PublishLanded and PublishLandedReport).
inline void OnLanded(std::uint64_t device, std::uint32_t value) {
    if (enabled.load(std::memory_order_relaxed) && SessionWords().OnWrite(device, value)) [[unlikely]] {
        SessionEvent().Notify(Origin::Latch);
    }
}

} // namespace VideoCommon::FrontWake

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <mutex>

#include "common/common_types.h"

namespace Core {

/// Physically serializes guest CPU stores on RasterizerCachedMemory pages (HandleRasterizerWrite -> RAM store ->
/// CompleteRasterizerWrite) against GPU read-download landings (photo + WriteBlockUnsafe in BufferCache), closing the
/// during-copy overwrite race window (docs/critical-path-study.md 10.224 [B]) with zero locks on the common guest CPU
/// write path.
class LandingWriteGate {
public:
    static constexpr std::size_t kDedicatedSlots = 16;
    static constexpr std::size_t kSharedSlot = kDedicatedSlots;

    void BeginGuestWrite(std::size_t thread_slot) noexcept {
        if (thread_slot < kDedicatedSlots) {
            slots_[thread_slot].depth.store(1, std::memory_order_seq_cst);
            if (active_landings_.load(std::memory_order_seq_cst) == 0) [[likely]] {
                return;
            }
            slots_[thread_slot].depth.store(0, std::memory_order_release);
            WaitAndEnterDedicated(thread_slot);
            return;
        }
        slots_[kSharedSlot].depth.fetch_add(1, std::memory_order_seq_cst);
        if (active_landings_.load(std::memory_order_seq_cst) == 0) [[likely]] {
            return;
        }
        slots_[kSharedSlot].depth.fetch_sub(1, std::memory_order_release);
        WaitAndEnterShared();
    }

    void EndGuestWrite(std::size_t thread_slot) noexcept {
        if (thread_slot < kDedicatedSlots) {
            slots_[thread_slot].depth.store(0, std::memory_order_release);
        } else {
            slots_[kSharedSlot].depth.fetch_sub(1, std::memory_order_release);
        }
    }

    class LandingScope {
    public:
        explicit LandingScope(LandingWriteGate& gate) noexcept : gate_{gate} {
            gate_.BeginLanding();
        }
        ~LandingScope() {
            gate_.EndLanding();
        }
        LandingScope(const LandingScope&) = delete;
        LandingScope& operator=(const LandingScope&) = delete;

    private:
        LandingWriteGate& gate_;
    };

    void DrainInFlightGuestWrites() noexcept {
        BeginLanding();
        EndLanding();
    }

    [[nodiscard]] u64 LandingEpoch() const noexcept {
        return landing_epoch_.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool AnyLandingActive() const noexcept {
        return active_landings_.load(std::memory_order_seq_cst) != 0;
    }

    void BeginLanding() noexcept {
        {
            std::scoped_lock lock{gate_mutex_};
            landing_epoch_.fetch_add(1, std::memory_order_seq_cst);
            active_landings_.fetch_add(1, std::memory_order_seq_cst);
        }
        for (std::size_t i = 0; i <= kSharedSlot; ++i) {
            while (slots_[i].depth.load(std::memory_order_seq_cst) != 0) {
                // Each guest write holds depth only across Collect + memcpy (never buffer_cache.mutex).
            }
        }
    }

    void EndLanding() noexcept {
        bool notify = false;
        {
            std::scoped_lock lock{gate_mutex_};
            notify = active_landings_.fetch_sub(1, std::memory_order_release) == 1;
        }
        if (notify) {
            gate_cv_.notify_all();
        }
    }

private:
    void WaitAndEnterDedicated(std::size_t slot) noexcept {
        for (;;) {
            {
                std::unique_lock lock{gate_mutex_};
                gate_cv_.wait(lock, [this] { return active_landings_.load(std::memory_order_acquire) == 0; });
            }
            slots_[slot].depth.store(1, std::memory_order_seq_cst);
            if (active_landings_.load(std::memory_order_seq_cst) == 0) {
                return;
            }
            slots_[slot].depth.store(0, std::memory_order_release);
        }
    }

    void WaitAndEnterShared() noexcept {
        for (;;) {
            {
                std::unique_lock lock{gate_mutex_};
                gate_cv_.wait(lock, [this] { return active_landings_.load(std::memory_order_acquire) == 0; });
            }
            slots_[kSharedSlot].depth.fetch_add(1, std::memory_order_seq_cst);
            if (active_landings_.load(std::memory_order_seq_cst) == 0) {
                return;
            }
            slots_[kSharedSlot].depth.fetch_sub(1, std::memory_order_release);
        }
    }

    struct alignas(64) Slot {
        std::atomic<u32> depth{0};
    };
    std::array<Slot, kDedicatedSlots + 1> slots_{};
    alignas(64) std::atomic<u32> active_landings_{0};
    alignas(64) std::atomic<u64> landing_epoch_{0};
    std::mutex gate_mutex_;
    std::condition_variable gate_cv_;
};

[[nodiscard]] inline LandingWriteGate& SessionLandingWriteGate() noexcept {
    static LandingWriteGate gate;
    return gate;
}

} // namespace Core

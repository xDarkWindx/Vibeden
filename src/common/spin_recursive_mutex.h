// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <cstdint>
#include <thread>

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
#include <immintrin.h>
#endif

namespace Common {

/// Recursive mutex that spins briefly before sleeping on C++20 atomic::wait.
/// Ported/adapted from Frizti/Fritchii v65 (61fa4fdd) src/common/spin_recursive_mutex.h:
/// GPU cache locks are acquired tens of thousands of times per second and held for microseconds;
/// std::recursive_mutex puts waiters to sleep immediately, incurring OS wakeup latency.
class SpinRecursiveMutex {
public:
    void lock() {
        const std::uint32_t self = CurrentThreadToken();
        if (owner.load(std::memory_order_relaxed) == self) {
            ++depth;
            return;
        }
        std::uint32_t expected = 0;
        if (!state.compare_exchange_strong(expected, 1, std::memory_order_acquire,
                                           std::memory_order_relaxed)) {
            LockContended();
        }
        owner.store(self, std::memory_order_relaxed);
        depth = 1;
    }

    [[nodiscard]] bool try_lock() {
        const std::uint32_t self = CurrentThreadToken();
        if (owner.load(std::memory_order_relaxed) == self) {
            ++depth;
            return true;
        }
        std::uint32_t expected = 0;
        if (!state.compare_exchange_strong(expected, 1, std::memory_order_acquire,
                                           std::memory_order_relaxed)) {
            return false;
        }
        owner.store(self, std::memory_order_relaxed);
        depth = 1;
        return true;
    }

    void unlock() {
        if (--depth != 0) {
            return;
        }
        owner.store(0, std::memory_order_relaxed);
        if (state.exchange(0, std::memory_order_seq_cst) == 2) {
            state.notify_one();
        }
    }

private:
    static constexpr int SpinCount = 1024;

    // Zero-initialized TLS token avoids MSVC's std::this_thread::get_id() -> _Thrd_id -> GetCurrentThreadId DLL hops.
    [[nodiscard]] static std::uint32_t CurrentThreadToken() noexcept {
        if (tls_token == 0) [[unlikely]] {
            std::uint32_t id = next_token.fetch_add(1, std::memory_order_relaxed);
            if (id == 0) {
                id = next_token.fetch_add(1, std::memory_order_relaxed);
            }
            tls_token = id;
        }
        return tls_token;
    }

    static void Pause() noexcept {
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
        _mm_pause();
#elif defined(__aarch64__)
        asm volatile("yield");
#endif
    }

    void LockContended() {
        for (int spin = 0; spin < SpinCount; ++spin) {
            Pause();
            if (state.load(std::memory_order_relaxed) == 0) {
                std::uint32_t expected = 0;
                if (state.compare_exchange_weak(expected, 1, std::memory_order_acquire,
                                                std::memory_order_relaxed)) {
                    return;
                }
            }
        }
        while (state.exchange(2, std::memory_order_acquire) != 0) {
            state.wait(2, std::memory_order_relaxed);
        }
    }

    static inline std::atomic<std::uint32_t> next_token{1};
    static inline thread_local std::uint32_t tls_token{0};

    std::atomic<std::uint32_t> state{0}; ///< 0 free, 1 held, 2 held with sleepers
    std::atomic<std::uint32_t> owner{0};
    std::uint32_t depth{};
};

} // namespace Common

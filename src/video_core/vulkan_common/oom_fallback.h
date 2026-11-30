// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <cstdint>

// Lote A of docs/architecture-plan.md 14 (A3 and A4): the pure decisions of the Vulkan out-of-memory fallbacks. No Vulkan
// header: results are the raw VkResult values (checked against the real enum where the header is used).
//  - A3: a guest buffer that hit out-of-memory releases the staging pool's idle buffers, but at most once per second
//    (Fritchii cfd69216 / 05a9b32c, Lichii #1931/#1963); a storm of failures must not sweep the pool on every one.
//  - A4: a sampler the driver refuses at maxSamplerAllocationCount borrows an existing one (Fritchii ba590516), never from
//    an empty variant list (A4-B1).
namespace Vulkan::OomFallback {

using Result = std::int32_t;
inline constexpr Result ErrorOutOfHostMemory = -1;   // VK_ERROR_OUT_OF_HOST_MEMORY
inline constexpr Result ErrorOutOfDeviceMemory = -2; // VK_ERROR_OUT_OF_DEVICE_MEMORY
inline constexpr Result ErrorTooManyObjects = -10;   // VK_ERROR_TOO_MANY_OBJECTS

/// Whether a buffer creation failure is memory pressure the fallback may relieve.
[[nodiscard]] constexpr bool IsMemoryPressure(Result result) {
    return result == ErrorOutOfHostMemory || result == ErrorOutOfDeviceMemory;
}

/// Whether a sampler creation failure is one a borrowed sampler can stand in for (the driver's object limit or memory).
[[nodiscard]] constexpr bool IsSamplerBorrowable(Result result) {
    return result == ErrorTooManyObjects || IsMemoryPressure(result);
}

/// A3: at most one release per Interval. The first call fires; later ones only when Interval has passed since the last
/// one that fired. Thread-safe and lock-free (the buffers are created on the back and on the render thread).
class ReleaseCooldown {
public:
    static constexpr std::uint64_t IntervalMs = 1000;

    [[nodiscard]] bool TryFire(std::uint64_t now_ms) {
        std::uint64_t seen = state.load(std::memory_order_relaxed);
        for (;;) {
            // state is 0 before the first firing and last + 1 after (so a firing at 0 ms is told from "never").
            if (seen != 0 && (now_ms < seen - 1 || now_ms - (seen - 1) < IntervalMs)) {
                return false;
            }
            if (state.compare_exchange_weak(seen, now_ms + 1, std::memory_order_relaxed)) {
                return true;
            }
        }
    }

private:
    std::atomic<std::uint64_t> state{0};
};

/// A4: which sampler stands in for one the driver refused. The cache's first variant when the sampler has one, else the
/// runtime's spare (published by the first successful creation); a null Handle{} means nothing can serve: rethrow.
/// With no variant yet (the constructor's first Emplace) only the spare can serve, never an `existing` that is not there.
template <typename Handle>
[[nodiscard]] constexpr Handle SelectFallbackSampler(Result result, bool has_existing, Handle existing, Handle spare) {
    if (!IsSamplerBorrowable(result)) {
        return Handle{};
    }
    if (has_existing && existing != Handle{}) {
        return existing;
    }
    return spare;
}

} // namespace Vulkan::OomFallback

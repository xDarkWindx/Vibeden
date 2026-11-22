// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// The budget of one pass of the texture cache's garbage collector over its LRU (docs/gpu-contract-inventory.md
// 7.10.37). The pass used to spend one iteration on every image it looked at, so the oldest images it may not take
// (GPU-written below the expected memory, costly to load, decoding) used up the budget every frame and the images
// behind them were never reached. Now an iteration is spent on a deletion only, and the images looked at have a cap of
// their own, so a pass stays bounded whatever it skips. Pure on purpose: tools/clear-cover-harness builds this file.
namespace VideoCommon::CollectorBudget {

/// Images one pass looks at, at most, deleted or skipped.
inline constexpr std::size_t MaxExamined = 256;

/// Images one pass walks, at most, in collector_reach=skip-free (7.10.43): the images it may not take no longer spend
/// MaxExamined, so this second cap bounds what a pass costs.
inline constexpr std::size_t MaxWalked = 4096;

struct Budget {
    std::size_t deletions{};
    std::size_t examined{};
    std::size_t walked{};
    /// collector_reach=skip-free: an image the pass may not take is given back to `examined` (Skipped).
    bool refund_skips{};

    /// Whether the pass looks at one more image; counts it.
    [[nodiscard]] constexpr bool Examine() {
        if (deletions == 0 || examined == MaxExamined || (refund_skips && walked == MaxWalked)) {
            return false;
        }
        ++examined;
        ++walked;
        return true;
    }

    /// The image looked at last may not be taken. In skip-free it did not spend the cap of images looked at.
    constexpr void Skipped() {
        if (refund_skips && examined != 0) {
            --examined;
        }
    }

    /// The pass ended because the cap on the images looked at was reached while deletions were left: images the pass
    /// might have taken further down the LRU were not reached (VM-1, docs/gpu-contract-inventory.md 7.10.43).
    [[nodiscard]] constexpr bool CutByCap() const {
        return deletions != 0 && (examined == MaxExamined || (refund_skips && walked == MaxWalked));
    }

    /// The image looked at last is deleted.
    constexpr void Deleted() {
        if (deletions != 0) {
            --deletions;
        }
    }
};

/// The estimated bytes of the deleted images that still wait in the delayed destruction ring (TICKS slots). The driver
/// counts their memory until the ring frees them, so the collector would delete again for memory already on its way
/// out; it decides on the driver's figure minus Total(). Pushed and ticked together with the ring, which starts at the
/// same slot.
template <std::size_t TICKS>
class SentencedBytes {
public:
    static_assert(TICKS > 0);

    /// The ring frees its oldest slot and makes it the current one.
    constexpr void Tick() {
        index = (index + 1) % TICKS;
        total -= bytes[index];
        bytes[index] = 0;
    }

    /// An image of `size` bytes enters the current slot.
    constexpr void Push(std::uint64_t size) {
        bytes[index] += size;
        total += size;
    }

    [[nodiscard]] constexpr std::uint64_t Total() const {
        return total;
    }

    /// The memory the collector decides on: the driver's usage without the sentenced images, never below zero.
    [[nodiscard]] constexpr std::uint64_t Exclude(std::uint64_t device_usage) const {
        return device_usage > total ? device_usage - total : 0;
    }

private:
    std::size_t index = 0;
    std::uint64_t total = 0;
    std::array<std::uint64_t, TICKS> bytes{};
};

} // namespace VideoCommon::CollectorBudget

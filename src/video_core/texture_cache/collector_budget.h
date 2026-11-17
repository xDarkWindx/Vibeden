// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>

// The budget of one pass of the texture cache's garbage collector over its LRU (docs/gpu-contract-inventory.md
// 7.10.37). The pass used to spend one iteration on every image it looked at, so the oldest images it may not take
// (GPU-written below the expected memory, costly to load, decoding) used up the budget every frame and the images
// behind them were never reached. Now an iteration is spent on a deletion only, and the images looked at have a cap of
// their own, so a pass stays bounded whatever it skips. Pure on purpose: tools/clear-cover-harness builds this file.
namespace VideoCommon::CollectorBudget {

/// Images one pass looks at, at most, deleted or skipped.
inline constexpr std::size_t MaxExamined = 256;

struct Budget {
    std::size_t deletions{};
    std::size_t examined{};

    /// Whether the pass looks at one more image; counts it.
    [[nodiscard]] constexpr bool Examine() {
        if (deletions == 0 || examined == MaxExamined) {
            return false;
        }
        ++examined;
        return true;
    }

    /// The image looked at last is deleted.
    constexpr void Deleted() {
        if (deletions != 0) {
            --deletions;
        }
    }
};

} // namespace VideoCommon::CollectorBudget

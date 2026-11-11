// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>

#include "common/common_types.h"

// The alarms of the discard of contained images (docs/gpu-contract-inventory.md 7.10.18, step 2; a declared
// mitigation, AGENTS.md 4.1). They are not statistics: the counters here always count and the error lines are always
// written, whatever EDEN_BACK_THREAD_STATS says. The record itself is texture_cache/discarded_ranges.h.
namespace VideoCommon::DiscardWatch {

/// Totals since the process started. Written by whoever observes (the texture cache's thread, and for the readers
/// outside it their own threads); read by the report of the back thread statistics when those are on.
struct Counters {
    /// Discards refused because the record of ranges was full: the image was kept, as with contained_images=keep.
    std::atomic<u64> refused_full{};
    /// Observation 1, TextureCache::DownloadMemory: reads through the cache that touch a discarded range and may
    /// hold a byte the discarded image had and the new target's clear did not write (an alarm), and those that do not.
    std::atomic<u64> cover_alarms{};
    std::atomic<u64> harmless_reads{};
};
inline Counters counters;

/// Whether the n-th occurrence (from 1) of an error is written: the first eight, then each power of two. The line
/// carries n, so the log tells how many there were without the statistics.
[[nodiscard]] constexpr bool ShouldLog(u64 n) {
    return n <= 8 || (n & (n - 1)) == 0;
}

} // namespace VideoCommon::DiscardWatch

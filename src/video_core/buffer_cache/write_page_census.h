// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace VideoCommon {

/// Statistics only (docs/critical-path-study.md 10.110): do the guest writes of RasterizerVulkan::OnCPUWrite land on the
/// same few 4 KiB pages batch after batch? A batch is one epoch (one OnCachedWrites call). Per report period the table
/// says how many distinct pages were written, how many of them in at least 90% of the period's batches ("steady"), and
/// what share of the calls those steady pages take. Not thread safe: the owner serialises Note, Summarize and Clear
/// (the rasterizer does it with buffer_cache.mutex). Nothing here is allocated; the table is a plain member.
class WritePageCensus {
public:
    /// Power of two. At most MaxPages distinct pages are tracked (a load of 3/4 keeps linear probing short); a call on a
    /// new page past that is counted in overflow_calls instead, never dropped without a trace.
    static constexpr std::size_t Capacity = 4096;
    static constexpr std::size_t MaxPages = Capacity / 4 * 3;
    /// A page is steady when it was written in at least this many percent of the period's epochs.
    static constexpr std::uint64_t SteadyPercent = 90;

    struct Summary {
        std::uint64_t distinct_pages = 0;
        std::uint64_t steady_pages = 0;
        std::uint64_t calls = 0;           ///< Every call noted on a tracked page (overflow_calls not included)
        std::uint64_t calls_on_steady = 0; ///< Of `calls`, those on steady pages
        std::uint64_t overflow_calls = 0;  ///< Calls on a page the full table could not take
    };

    /// One call that wrote `page` (address >> 12) during `epoch`. A write that spans two pages is two notes.
    void Note(std::uint64_t page, std::uint64_t epoch) {
        std::size_t slot = Slot(page);
        for (std::size_t probes = 0; probes < Capacity; ++probes, slot = (slot + 1) & (Capacity - 1)) {
            Entry& entry = entries[slot];
            if (!entry.used) {
                if (used_count >= MaxPages) {
                    ++overflow_calls;
                    return;
                }
                entry = Entry{true, page, 1, 1, epoch};
                ++used_count;
                return;
            }
            if (entry.page == page) {
                ++entry.calls;
                if (entry.last_epoch != epoch) {
                    ++entry.epochs;
                    entry.last_epoch = epoch;
                }
                return;
            }
        }
        ++overflow_calls; // unreachable while MaxPages < Capacity, kept so that a full table can never loop or lose a call
    }

    /// `epochs_in_period` is the number of batches of the period (the epoch counter now minus the one at the period's
    /// start). With 0 no page is steady: there is nothing to be steady in.
    [[nodiscard]] Summary Summarize(std::uint64_t epochs_in_period) const {
        Summary summary;
        summary.overflow_calls = overflow_calls;
        for (const Entry& entry : entries) {
            if (!entry.used) {
                continue;
            }
            ++summary.distinct_pages;
            summary.calls += entry.calls;
            if (epochs_in_period > 0 && entry.epochs * 100 >= epochs_in_period * SteadyPercent) {
                ++summary.steady_pages;
                summary.calls_on_steady += entry.calls;
            }
        }
        return summary;
    }

    void Clear() {
        entries = {};
        used_count = 0;
        overflow_calls = 0;
    }

private:
    struct Entry {
        bool used = false;
        std::uint64_t page = 0;
        std::uint64_t calls = 0;
        std::uint64_t epochs = 0;
        std::uint64_t last_epoch = 0;
    };

    [[nodiscard]] static std::size_t Slot(std::uint64_t page) {
        return static_cast<std::size_t>((page * 0x9E3779B97F4A7C15ULL) >> (64 - 12)); // 12 = log2(Capacity)
    }
    static_assert(Capacity == (std::size_t{1} << 12), "Slot hashes to 12 bits");

    std::array<Entry, Capacity> entries{};
    std::size_t used_count = 0;
    std::uint64_t overflow_calls = 0;
};

} // namespace VideoCommon

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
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
    /// VM-1-D2 (docs/gpu-contract-inventory.md 7.10.46): set by Examine when it denied the visit to an image that had
    /// passed the age filter (the LRU walk only calls the pass for those) because a cap was reached while deletions were
    /// left: the cap of images looked at, and the cap of images walked. A pass that ran out of old images, met a young
    /// one or spent its deletions never sets them.
    bool cut_examined{};
    bool cut_walked{};

    /// Whether the pass looks at one more image; counts it.
    [[nodiscard]] constexpr bool Examine() {
        if (deletions == 0) {
            return false;
        }
        const bool by_examined = examined == MaxExamined;
        const bool by_walked = refund_skips && walked == MaxWalked;
        if (by_examined || by_walked) {
            cut_examined = cut_examined || by_examined;
            cut_walked = cut_walked || by_walked;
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

    /// The pass was cut: it denied an image it might have taken further down the LRU (VM-1, 7.10.43).
    [[nodiscard]] constexpr bool Cut() const {
        return cut_examined || cut_walked;
    }

    /// The image looked at last is deleted.
    constexpr void Deleted() {
        if (deletions != 0) {
            --deletions;
        }
    }
};

/// What the diagnostic knows of one real pass (VM-1-D2): published as one unit, so the report never reads the skips of
/// one pass with the reason or the clock of another.
struct PassRecord {
    std::size_t examined{};
    std::size_t walked{};
    bool cut_examined{};
    bool cut_walked{};
    /// Images skipped by reason: [0] costly to load, [1] must be downloaded, [2] decoding.
    std::array<std::uint64_t, 3> skipped{};
    /// Images the pass downloaded before deleting them.
    std::uint64_t downloads{};
    /// The clock of the whole pass, in ticks of the statistics clock, downloads and their waits for the GPU included.
    std::uint64_t ticks{};
};

/// A pass above this is reported (VM-1, 7.10.43: the pass must stay under 0.3 ms).
inline constexpr std::uint64_t SlowPassMicros = 300;

/// The ticks of SlowPassMicros at `ticks_per_us`; 0 while the rate is not known (before the first report).
[[nodiscard]] constexpr std::uint64_t SlowPassTicks(double ticks_per_us) {
    return ticks_per_us > 0.0 ? static_cast<std::uint64_t>(ticks_per_us * static_cast<double>(SlowPassMicros)) : 0;
}

/// The passes of one report window, summed. Every field of one window comes from the same passes.
struct ReachTotals {
    std::uint64_t passes{};
    std::uint64_t cut_examined{};
    std::uint64_t cut_walked{};
    std::uint64_t examined{};
    std::uint64_t walked{};
    std::array<std::uint64_t, 3> skipped{};
    std::uint64_t downloads{};
    std::uint64_t ticks_sum{};
    /// The longest pass, with what that pass walked and downloaded.
    std::uint64_t ticks_max{};
    std::uint64_t max_walked{};
    std::uint64_t max_downloads{};
    /// Passes above SlowPassMicros, and passes whose clock rate was not known to judge them.
    std::uint64_t slow{};
    std::uint64_t unrated{};
};

/// The collector's passes of the window: written by the thread that runs the collector, taken by the report's thread.
/// A pass is published whole and the window is taken whole, under a spin lock held for a few additions (statistics on
/// only; nothing here runs with them off), so a window change keeps the numerator and the denominator of every ratio
/// of the line together.
class ReachWindow {
public:
    void Publish(const PassRecord& pass, std::uint64_t slow_ticks) {
        Lock();
        ++totals.passes;
        totals.cut_examined += pass.cut_examined ? 1 : 0;
        totals.cut_walked += pass.cut_walked ? 1 : 0;
        totals.examined += pass.examined;
        totals.walked += pass.walked;
        for (std::size_t reason = 0; reason < pass.skipped.size(); ++reason) {
            totals.skipped[reason] += pass.skipped[reason];
        }
        totals.downloads += pass.downloads;
        totals.ticks_sum += pass.ticks;
        if (pass.ticks >= totals.ticks_max) {
            totals.ticks_max = pass.ticks;
            totals.max_walked = pass.walked;
            totals.max_downloads = pass.downloads;
        }
        if (slow_ticks == 0) {
            ++totals.unrated;
        } else if (pass.ticks > slow_ticks) {
            ++totals.slow;
        }
        Unlock();
    }

    /// The window so far; the next one starts empty.
    [[nodiscard]] ReachTotals Take() {
        Lock();
        const ReachTotals taken = totals;
        totals = ReachTotals{};
        Unlock();
        return taken;
    }

private:
    void Lock() {
        while (locked.test_and_set(std::memory_order_acquire)) {
        }
    }
    void Unlock() {
        locked.clear(std::memory_order_release);
    }

    std::atomic_flag locked; // clear by default since C++20
    ReachTotals totals{};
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

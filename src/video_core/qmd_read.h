// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace VideoCommon::QmdRead {

// Experiment QR-1 (policy qmd_read, AGENTS.md 4.1). The compute engine reads the 256-byte QMD it is about to run in
// NativeQmdScheduler::Signal. "flush" reads it through MemoryManager::ReadBlock (the GPU-modified regions under it are
// downloaded first, a wait for the GPU); "direct" reads guest memory as it is (MemoryManager::ReadBlockUnsafe), RELAXED:
// a QMD field the GPU wrote and that was not downloaded yet reads stale; "verify" reads both, compares, counts and uses the
// flushing one. This header is pure: the mode, the choice of reads, the comparison and the counters.

/// The policy's modes, in the order of Core::Policy::QmdRead.
enum class Mode : std::uint8_t { Flush = 0, Direct = 1, Verify = 2 };

/// The same 64 words as NativeQmdScheduler::Descriptor.
using Descriptor = std::array<std::uint32_t, 64>;

/// Which reads a mode makes, and where the descriptor the scheduler uses comes from.
struct Plan {
    bool read_direct;
    bool read_flush;
    bool compare;
    /// The scheduler uses the direct read (only "direct"); otherwise the flushing one.
    bool use_direct;
};
[[nodiscard]] constexpr Plan PlanFor(Mode mode) noexcept {
    switch (mode) {
    case Mode::Direct:
        return {true, false, false, true};
    case Mode::Verify:
        return {true, true, true, false};
    case Mode::Flush:
    default:
        return {false, true, false, false};
    }
}

/// A bit per word of the two descriptors that differ (bit i is word i).
[[nodiscard]] constexpr std::uint64_t DifferingWords(const Descriptor& a, const Descriptor& b) noexcept {
    std::uint64_t mask = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        mask |= std::uint64_t{a[i] != b[i]} << i;
    }
    return mask;
}

[[nodiscard]] constexpr const char* ModeName(Mode mode) noexcept {
    return mode == Mode::Direct ? "direct" : mode == Mode::Verify ? "verify" : "flush";
}

/// How many differing reads are reported one by one (the address and the word indices).
inline constexpr std::uint64_t kLoggedDifferences = 16;

/// The counters of the "QMD reads (qmd_read)" line (relaxed). Only touched with the policy off "flush".
struct Counters {
    std::atomic<std::uint64_t> reads{};
    /// verify: reads whose region the buffer cache or texture cache had marked modified by the GPU (the flush would have
    /// downloaded it).
    std::atomic<std::uint64_t> region_modified{};
    /// verify: reads whose two descriptors differed, and the words that differed in them.
    std::atomic<std::uint64_t> mismatched_reads{};
    std::atomic<std::uint64_t> differing_words{};
    /// verify: mismatched reads since the process started (never taken), for the first kLoggedDifferences.
    std::atomic<std::uint64_t> mismatched_total{};
};
struct Totals {
    std::uint64_t reads{}, region_modified{}, mismatched_reads{}, differing_words{}, mismatched_total{};
};
[[nodiscard]] inline Totals Take(Counters& c) {
    const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
    return {take(c.reads), take(c.region_modified), take(c.mismatched_reads), take(c.differing_words),
            c.mismatched_total.load(std::memory_order_relaxed)};
}

/// Reads one QMD by `mode` into `out`. `direct(Descriptor&)` and `flush(Descriptor&)` fill a descriptor from guest memory;
/// `modified()` says whether the region is marked modified by the GPU (verify only, called before either read);
/// `on_difference(mask)` is called for each of the first kLoggedDifferences differing reads. With "flush" nothing else
/// runs: no counter, no query.
template <class Direct, class Flush, class Modified, class OnDifference>
void Fetch(Mode mode, Descriptor& out, Counters& counters, Direct&& direct, Flush&& flush, Modified&& modified,
           OnDifference&& on_difference) {
    const Plan plan = PlanFor(mode);
    if (!plan.read_direct) {
        flush(out);
        return;
    }
    counters.reads.fetch_add(1, std::memory_order_relaxed);
    if (!plan.compare) {
        direct(out);
        return;
    }
    if (modified()) {
        counters.region_modified.fetch_add(1, std::memory_order_relaxed);
    }
    Descriptor other{};
    direct(other);
    flush(out);
    if (const std::uint64_t mask = DifferingWords(out, other); mask != 0) {
        counters.mismatched_reads.fetch_add(1, std::memory_order_relaxed);
        counters.differing_words.fetch_add(static_cast<std::uint64_t>(std::popcount(mask)), std::memory_order_relaxed);
        if (counters.mismatched_total.fetch_add(1, std::memory_order_relaxed) < kLoggedDifferences) {
            on_difference(mask);
        }
    }
}

/// The indices of the words in `mask`, "3 17 40".
[[nodiscard]] inline std::string WordList(std::uint64_t mask) {
    std::string text;
    for (std::uint64_t rest = mask; rest != 0; rest &= rest - 1) {
        if (!text.empty()) {
            text += ' ';
        }
        text += std::to_string(std::countr_zero(rest));
    }
    return text;
}

[[nodiscard]] inline std::string Format(const Totals& t, double seconds, Mode mode) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(0);
    const auto rate = [&](std::uint64_t value) { return seconds > 0 ? static_cast<double>(value) / seconds : 0.0; };
    out << "QMD reads (qmd_read, QR-1): qmd_read=" << ModeName(mode) << "; reads " << rate(t.reads) << "/s";
    if (mode == Mode::Verify) {
        out << "; region marked GPU-modified " << rate(t.region_modified) << "/s; verify mismatches (must be 0) "
            << rate(t.mismatched_reads) << "/s, " << t.mismatched_reads << " in the window, " << t.mismatched_total
            << " in total; words differing " << t.differing_words << " in the window";
    }
    return out.str();
}

} // namespace VideoCommon::QmdRead

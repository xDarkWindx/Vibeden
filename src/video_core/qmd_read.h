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

// QR-1 (policy qmd_read; inline is the default since docs/draw-path-plan.md 32.215). The compute engine reads the
// 256-byte QMD it is about to run in NativeQmdScheduler::Signal. Two scopes: Inline, the read of the QMD the inline launch (method 0x107) wrote a moment
// before, at the same address, inside that launch; Other, every other read (dependencies, 0xaf/0xb0 signals of QMDs
// written earlier, chained QMDs). Modes:
//   flush  the read through MemoryManager::ReadBlock, which first flushes the GPU-modified regions under it (a download,
//          so a wait for the GPU), as before.
//   inline the Inline scope is served from the engine's registers (the 64 words the launch just wrote); Other reads flush.
//          EXACT by construction: nothing runs on the back between the write and the read, and what the GPU had pending on
//          those bytes was written before the inline copy, which overwrote it.
//   direct as inline, and Other reads take guest memory as it is (MemoryManager::ReadBlockUnsafe), RELAXED: a field the GPU
//          wrote and that was not downloaded yet reads stale.
//   verify reads the new way of "direct" (registers for Inline, memory for Other) and the way of "flush", compares per
//          scope, counts and logs, and uses the flushing read (as flush).
// This header is pure: the mode, the source per mode and scope, the comparison and the counters.

/// The policy's modes, in the order of Core::Policy::QmdRead.
enum class Mode : std::uint8_t { Flush = 0, Inline = 1, Direct = 2, Verify = 3 };
enum class Scope : std::uint8_t { Inline = 0, Other = 1 };
/// Where a descriptor comes from.
enum class Source : std::uint8_t { Flush, Registers, Memory };

/// The same 64 words as NativeQmdScheduler::Descriptor.
using Descriptor = std::array<std::uint32_t, 64>;

/// What a mode does for a scope: the cheap source it reads (Flush: none, the read of today), and whether the flushing
/// read is made as well and compared (verify; the scheduler then uses the flushing one).
struct Plan {
    Source fast;
    bool compare;
};
[[nodiscard]] constexpr Plan PlanFor(Mode mode, Scope scope) noexcept {
    const Source fast = scope == Scope::Inline ? Source::Registers : Source::Memory;
    switch (mode) {
    case Mode::Inline:
        return {scope == Scope::Inline ? Source::Registers : Source::Flush, false};
    case Mode::Direct:
        return {fast, false};
    case Mode::Verify:
        return {fast, true};
    case Mode::Flush:
    default:
        return {Source::Flush, false};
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
    return mode == Mode::Inline ? "inline" : mode == Mode::Direct ? "direct" : mode == Mode::Verify ? "verify" : "flush";
}
[[nodiscard]] constexpr const char* ScopeName(Scope scope) noexcept {
    return scope == Scope::Inline ? "inline" : "other";
}

/// How many differing reads of each scope are reported one by one (the address and the word indices).
inline constexpr std::uint64_t kLoggedDifferences = 16;

/// The counters of one scope (relaxed). Only touched with the policy off "flush".
struct ScopeCounters {
    std::atomic<std::uint64_t> reads{};
    /// verify: reads whose region the caches had marked modified by the GPU (the flush would have downloaded it).
    std::atomic<std::uint64_t> region_modified{};
    /// verify: reads whose two descriptors differed, and the words that differed in them.
    std::atomic<std::uint64_t> mismatched_reads{};
    std::atomic<std::uint64_t> differing_words{};
    /// verify: mismatched reads since the process started (never taken), for the first kLoggedDifferences.
    std::atomic<std::uint64_t> mismatched_total{};
};
struct Counters {
    std::array<ScopeCounters, 2> scope;
    [[nodiscard]] ScopeCounters& operator[](Scope s) {
        return scope[static_cast<std::size_t>(s)];
    }
};
struct ScopeTotals {
    std::uint64_t reads{}, region_modified{}, mismatched_reads{}, differing_words{}, mismatched_total{};
};
struct Totals {
    std::array<ScopeTotals, 2> scope;
    [[nodiscard]] const ScopeTotals& operator[](Scope s) const {
        return scope[static_cast<std::size_t>(s)];
    }
    [[nodiscard]] ScopeTotals& operator[](Scope s) {
        return scope[static_cast<std::size_t>(s)];
    }
    /// Either scope found a difference in the window (the alarm of the line).
    [[nodiscard]] bool Mismatched() const {
        return scope[0].mismatched_reads != 0 || scope[1].mismatched_reads != 0;
    }
};
[[nodiscard]] inline Totals Take(Counters& c) {
    const auto take = [](std::atomic<std::uint64_t>& value) { return value.exchange(0, std::memory_order_relaxed); };
    Totals t;
    for (std::size_t i = 0; i < 2; ++i) {
        ScopeCounters& from = c.scope[i];
        t.scope[i] = {take(from.reads), take(from.region_modified), take(from.mismatched_reads),
                      take(from.differing_words), from.mismatched_total.load(std::memory_order_relaxed)};
    }
    return t;
}

/// Reads one QMD of `scope` by `mode` into `out`. `registers`, `memory` and `flush` (each `void(Descriptor&)`) fill a
/// descriptor from the engine's registers, from guest memory as it is, and through the flushing read; `modified()` says
/// whether the region is marked modified by the GPU (verify only, called before the reads); `on_difference(scope, mask)`
/// is called for each of the first kLoggedDifferences differing reads of a scope. With "flush" nothing else runs: no
/// counter, no query.
template <class Registers, class Memory, class Flush, class Modified, class OnDifference>
void Fetch(Mode mode, Scope scope, Descriptor& out, Counters& counters, Registers&& registers, Memory&& memory,
           Flush&& flush, Modified&& modified, OnDifference&& on_difference) {
    const Plan plan = PlanFor(mode, scope);
    if (mode == Mode::Flush) {
        flush(out);
        return;
    }
    ScopeCounters& count = counters[scope];
    count.reads.fetch_add(1, std::memory_order_relaxed);
    if (plan.fast == Source::Flush) { // inline mode, an Other read: today's read
        flush(out);
        return;
    }
    const auto fast = [&](Descriptor& to) {
        if (plan.fast == Source::Registers) {
            registers(to);
        } else {
            memory(to);
        }
    };
    if (!plan.compare) {
        fast(out);
        return;
    }
    if (modified()) {
        count.region_modified.fetch_add(1, std::memory_order_relaxed);
    }
    Descriptor other{};
    fast(other);
    flush(out);
    if (const std::uint64_t mask = DifferingWords(out, other); mask != 0) {
        count.mismatched_reads.fetch_add(1, std::memory_order_relaxed);
        count.differing_words.fetch_add(static_cast<std::uint64_t>(std::popcount(mask)), std::memory_order_relaxed);
        if (count.mismatched_total.fetch_add(1, std::memory_order_relaxed) < kLoggedDifferences) {
            on_difference(scope, mask);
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
    out << "QMD reads (qmd_read, QR-1): qmd_read=" << ModeName(mode) << "; reads inline " << rate(t[Scope::Inline].reads)
        << "/s, other " << rate(t[Scope::Other].reads) << "/s";
    if (mode == Mode::Verify) {
        for (const Scope scope : {Scope::Inline, Scope::Other}) {
            const ScopeTotals& s = t[scope];
            out << "; " << ScopeName(scope) << ": region marked GPU-modified " << rate(s.region_modified)
                << "/s, verify mismatches (must be 0) " << rate(s.mismatched_reads) << "/s, " << s.mismatched_reads
                << " in the window, " << s.mismatched_total << " in total, words differing " << s.differing_words;
        }
    }
    return out.str();
}

} // namespace VideoCommon::QmdRead

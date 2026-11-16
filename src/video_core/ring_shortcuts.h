// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "video_core/draw_path_stats.h"
#include "video_core/draw_shortcuts.h"

// docs/draw-path-plan.md 23 (RR1, policy ring_shortcuts): the decisions of the three cuts in what the back thread does for
// register writes, and the statistics line that counts them. Pure (integers, strings and atomics; no engine, no memory
// manager, no Vulkan, no log), so that the tests run THE decisions and THE line the emulator uses
// (src/tests/video_core/ring_shortcuts.cpp, built by tools/frame-stats-harness).
//
// Threads: every decision is taken by the thread that applies the engine's commands (the back thread with the split, the GPU
// thread without it) on state it owns; nothing here is shared. The counters are relaxed atomics, as the other draw-path
// counters.
namespace VideoCommon::RingShortcuts {

using DrawPathStats::Fixed;
namespace Detail = DrawPathStats::Detail;

// ---------------------------------------------------------------------------------------------------------------------
// Item 1: a macro write to a method that executes nothing takes the short path.

/// The front's decision when it sends a macro's write (Maxwell3D::FrontWrite): the entry is marked quiet when the policy is
/// on and the method is not executable. The mark is a claim the back checks again (RouteQuietMacroWrite).
[[nodiscard]] constexpr bool MarkQuietMacroWrite(bool policy_on, bool executable) noexcept {
    return policy_on && !executable;
}

/// The back's decision for a macro's write: the short path (shadow RAM and dirty flags, what Maxwell3D::ConsumeSinkImpl does
/// for the same entry) only when the entry is marked, the method still does not execute anything and it lies inside the
/// register file (a method at or past `registers` goes to the macro machinery or is an error in CallMethod, which keeps it).
[[nodiscard]] constexpr bool RouteQuietMacroWrite(bool marked, bool executable, std::uint32_t method,
                                                  std::uint32_t registers) noexcept {
    return marked && !executable && method < registers;
}

// ---------------------------------------------------------------------------------------------------------------------
// Item 2: constant buffer words with the translation of the current page and without accumulating quiet pages.

/// The translation of the page the constant buffer is being written to: GPU page -> device address of the page, valid while
/// the page and the mapping generation of the GPU address space (video_core/map_generation.h) are the same. The reader
/// protocol is the generation's: Fill takes the value READ BEFORE the table was read, Lookup takes a new read and accepts
/// only an equal one. The device address is kept, never the host pointer: the device-to-host mapping has no generation.
class TranslationMemo {
public:
    static constexpr std::uint64_t PageBits = 12;
    static constexpr std::uint64_t PageSize = std::uint64_t{1} << PageBits;
    static constexpr std::uint64_t PageMask = PageSize - 1;

    /// The device address of gpu_addr when [gpu_addr, gpu_addr + size) lies inside the memoized page and the generation is
    /// the one the memo was filled with.
    [[nodiscard]] constexpr std::optional<std::uint64_t> Lookup(std::uint64_t gpu_addr, std::uint64_t size,
                                                                std::uint64_t generation) const noexcept {
        if (!valid || generation != generation_ || size == 0) {
            return std::nullopt;
        }
        const std::uint64_t last = gpu_addr + size - 1;
        if (last < gpu_addr) {
            return std::nullopt;
        }
        const std::uint64_t page = gpu_addr >> PageBits;
        if (page != gpu_page_ || (last >> PageBits) != page) {
            return std::nullopt;
        }
        return device_page_ + (gpu_addr & PageMask);
    }

    /// Keeps the translation of the page of gpu_addr: `device_addr` is the device address of gpu_addr itself, and
    /// `generation_before` the generation read before the translation was.
    constexpr void Fill(std::uint64_t gpu_addr, std::uint64_t device_addr, std::uint64_t generation_before) noexcept {
        valid = true;
        gpu_page_ = gpu_addr >> PageBits;
        device_page_ = device_addr - (gpu_addr & PageMask);
        generation_ = generation_before;
    }

    constexpr void Drop() noexcept {
        valid = false;
    }

    [[nodiscard]] constexpr bool Valid() const noexcept {
        return valid;
    }

private:
    bool valid{false};
    std::uint64_t gpu_page_{};
    std::uint64_t device_page_{};
    std::uint64_t generation_{};
};

/// Whether the range of a constant buffer write is left out of the invalidation accumulator: the policy is on, the quiet bit of
/// every page of the range is set and the shader cache has no pending removals. The guest words were written before this
/// runs, and the bits are asked FIRST (QuietPages::AllQuiet fences before it looks; docs/draw-path-plan.md 20.1): the
/// removals are not asked when the bits already say no, and nothing is asked with the policy off. The same two conditions, in
/// the same order, as RasterizerVulkan::InnerInvalidation.
template <class BitsQuiet, class RemovalsPending>
[[nodiscard]] constexpr bool MaySkipAccumulator(bool policy_on, BitsQuiet&& bits_quiet,
                                                RemovalsPending&& removals_pending) {
    return policy_on && bits_quiet() && !removals_pending();
}

// ---------------------------------------------------------------------------------------------------------------------
// The line "Ring shortcuts (draw-path-plan 23)": how often each item acted and, for the quiet skip of item 2, what its
// self-check (full level of the group held) found. A disagreement is a defect.

struct Counters {
    /// Item 1: macro writes applied by the short path / by the full CallMethod.
    std::atomic<std::uint64_t> macro_short{};
    std::atomic<std::uint64_t> macro_full{};
    /// Item 2: constant buffer writes that used the memo path (short write) and, of those, the memo hits; the writes that
    /// took the path of today because the page could not be written through a pointer or the write crossed a page.
    std::atomic<std::uint64_t> cb_short{};
    std::atomic<std::uint64_t> cb_memo_hits{};
    std::atomic<std::uint64_t> cb_fallback{};
    /// ... and of the short writes, those left out of the accumulator.
    std::atomic<std::uint64_t> cb_left_out{};
    /// The self-check of the left-out writes: classified under the locks, and the verdicts.
    std::atomic<std::uint64_t> cb_checked{};
    std::atomic<std::uint64_t> cb_disagreed{};
    std::atomic<std::uint64_t> cb_raced{};
    /// Item 3: reports built with the compact capture.
    std::atomic<std::uint64_t> reports_compact{};
};

struct Totals {
    bool on{};
    std::uint64_t macro_short{};
    std::uint64_t macro_full{};
    std::uint64_t cb_short{};
    std::uint64_t cb_memo_hits{};
    std::uint64_t cb_fallback{};
    std::uint64_t cb_left_out{};
    std::uint64_t cb_checked{};
    std::uint64_t cb_disagreed{};
    std::uint64_t cb_raced{};
    std::uint64_t reports_compact{};
};

/// A macro write applied on the back: by the short path or by CallMethod.
inline void NoteMacroWrite(Counters& counters, bool short_path) {
    Detail::Add(short_path ? counters.macro_short : counters.macro_full, 1);
}

/// A constant buffer write by the memo path: `memo_hit` when the translation came from the memo, `left_out` when the range
/// was not added to the accumulator.
inline void NoteConstBufferWrite(Counters& counters, bool memo_hit, bool left_out) {
    Detail::Add(counters.cb_short, 1);
    if (memo_hit) {
        Detail::Add(counters.cb_memo_hits, 1);
    }
    if (left_out) {
        Detail::Add(counters.cb_left_out, 1);
    }
}

/// A constant buffer write that took the path of today (the memo path could not write it).
inline void NoteConstBufferFallback(Counters& counters) {
    Detail::Add(counters.cb_fallback, 1);
}

/// The judgement of the self-check of a write the bits called quiet (NotAsked counts nothing).
inline void NoteConstBufferVerdict(Counters& counters, DrawShortcuts::BitsVerdict verdict) {
    if (verdict == DrawShortcuts::BitsVerdict::NotAsked) {
        return;
    }
    Detail::Add(counters.cb_checked, 1);
    if (verdict == DrawShortcuts::BitsVerdict::Disagree) {
        Detail::Add(counters.cb_disagreed, 1);
    } else if (verdict == DrawShortcuts::BitsVerdict::Raced) {
        Detail::Add(counters.cb_raced, 1);
    }
}

inline void NoteCompactReport(Counters& counters) {
    Detail::Add(counters.reports_compact, 1);
}

[[nodiscard]] inline Totals Take(Counters& counters, bool on) {
    Totals totals;
    totals.on = on;
    totals.macro_short = Detail::Take(counters.macro_short);
    totals.macro_full = Detail::Take(counters.macro_full);
    totals.cb_short = Detail::Take(counters.cb_short);
    totals.cb_memo_hits = Detail::Take(counters.cb_memo_hits);
    totals.cb_fallback = Detail::Take(counters.cb_fallback);
    totals.cb_left_out = Detail::Take(counters.cb_left_out);
    totals.cb_checked = Detail::Take(counters.cb_checked);
    totals.cb_disagreed = Detail::Take(counters.cb_disagreed);
    totals.cb_raced = Detail::Take(counters.cb_raced);
    totals.reports_compact = Detail::Take(counters.reports_compact);
    return totals;
}

[[nodiscard]] inline std::string Format(const Totals& t, double seconds) {
    std::string line = "Ring shortcuts (draw-path-plan 23): ";
    if (!t.on) {
        return line + "off";
    }
    const auto rate = [&](std::uint64_t value) { return Fixed(Detail::PerSecond(value, seconds), 0) + "/s"; };
    line += "macro writes to methods that execute nothing, short path " + rate(t.macro_short) + ", full path " +
            rate(t.macro_full);
    line += "; constant buffer words, short write " + rate(t.cb_short) + " (translation memo hit " +
            Fixed(Detail::Percent(t.cb_memo_hits, t.cb_short), 1) + "%, left out of the accumulator " +
            Fixed(Detail::Percent(t.cb_left_out, t.cb_short), 1) + "%), path of before " + rate(t.cb_fallback);
    line += "; self-check of the left out: " + std::to_string(t.cb_checked) + " classified, disagreements " +
            std::to_string(t.cb_disagreed) + " (must be 0), raced with an arming " + std::to_string(t.cb_raced);
    line += "; reports with the compact capture " + rate(t.reports_compact);
    return line;
}

} // namespace VideoCommon::RingShortcuts

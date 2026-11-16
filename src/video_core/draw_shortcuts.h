// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

#include "video_core/draw_path_stats.h"

// docs/draw-path-plan.md 18.2 (policy draw_shortcuts): the decisions of the local cuts of the draw path, and the two
// statistics lines that count them. Pure (integers, strings and atomics; no Vulkan, no log), so that the tests run THE
// decisions and THE lines the emulator uses (src/tests/video_core/draw_shortcuts.cpp, built by tools/frame-stats-harness).
//
// Threads: every decision is taken by the thread that records (the back/draw thread) on state it owns; nothing here is
// shared. The counters are relaxed atomics, as the other draw-path counters (DrawPathStats::FlushCounters).
namespace VideoCommon::DrawShortcuts {

using DrawPathStats::Fixed;
namespace Detail = DrawPathStats::Detail;

// ---------------------------------------------------------------------------------------------------------------------
// Item 1: the pipeline key is refreshed only when something it reads may have changed.

/// What a draw knows when it asks whether the pipeline of the previous draw is the one for this draw.
struct PipelineKeyReuse {
    bool policy_on{};         ///< draw_shortcuts=on
    bool pipeline_valid{};    ///< the held pipeline was returned for the key now held, by the last draw that asked
    bool same_channel{};      ///< the 3D engine is the one that draw asked with
    bool registers_clean{};   ///< no register that Refresh or the key build read was written since that draw
    bool shaders_clean{};     ///< the shader stages resolved to the same programs (hashes equal) as for that draw
    bool topology_same{};     ///< the draw topology (read from draw_state, not a register) is the one of that draw
    bool settings_same{};     ///< the run-time settings the key reads equal those of that draw
};

[[nodiscard]] constexpr bool MaySkipPipelineKey(const PipelineKeyReuse& in) noexcept {
    return in.policy_on && in.pipeline_valid && in.same_channel && in.registers_clean && in.shaders_clean &&
           in.topology_same && in.settings_same;
}

// ---------------------------------------------------------------------------------------------------------------------
// Item 2: the index buffer is bound only when the host binding changes.

/// What the last vkCmdBindIndexBuffer of the current command buffer was (the handle, not the buffer id).
struct IndexBind {
    std::uint64_t buffer{};
    std::uint64_t offset{};
    std::uint32_t type{};
    bool known{}; ///< false at the start of a command buffer and after a bind this state did not make

    [[nodiscard]] constexpr bool operator==(const IndexBind& rhs) const noexcept {
        return buffer == rhs.buffer && offset == rhs.offset && type == rhs.type && known == rhs.known;
    }
};

[[nodiscard]] constexpr bool MaySkipIndexBind(bool policy_on, const IndexBind& last, const IndexBind& wanted) noexcept {
    return policy_on && last.known && wanted.known && last.buffer == wanted.buffer && last.offset == wanted.offset &&
           last.type == wanted.type;
}

// ---------------------------------------------------------------------------------------------------------------------
// Item 4: the rescaling push constants are pushed only when they change.

inline constexpr std::size_t RescaleWords = 6;

/// The last rescaling push of the current command buffer: the pipeline layout it used and the words.
struct RescalePush {
    std::uint64_t layout{};
    std::array<std::uint32_t, RescaleWords> words{};
    bool known{}; ///< false at the start of a command buffer

    [[nodiscard]] constexpr bool operator==(const RescalePush& rhs) const noexcept {
        return layout == rhs.layout && words == rhs.words && known == rhs.known;
    }
};

[[nodiscard]] constexpr bool MaySkipRescalePush(bool policy_on, const RescalePush& last,
                                                const RescalePush& wanted) noexcept {
    return policy_on && last.known && wanted.known && last.layout == wanted.layout && last.words == wanted.words;
}

// ---------------------------------------------------------------------------------------------------------------------
// The line "Draw shortcuts (draw-path-plan 18.2)": per item, the draws that took the shortcut and the draws where the
// self-check (full level of the group descriptors) found the old result different. A difference is a defect.

enum class Item : std::size_t {
    PipelineKey,
    IndexBind,
    RescalePush,
    Count,
};
inline constexpr std::size_t ItemCount = static_cast<std::size_t>(Item::Count);

struct Counters {
    std::array<std::atomic<std::uint64_t>, ItemCount> taken{};
    std::array<std::atomic<std::uint64_t>, ItemCount> differed{};
};

struct Totals {
    std::array<std::uint64_t, ItemCount> taken{};
    std::array<std::uint64_t, ItemCount> differed{};
};

/// One draw that took the shortcut (`differed` false) or whose old result differed (true; the old result was used, so the
/// draw does not count as taken).
inline void NoteDraw(Counters& counters, Item item, bool differed) {
    const auto index = static_cast<std::size_t>(item);
    Detail::Add(differed ? counters.differed[index] : counters.taken[index], 1);
}

[[nodiscard]] inline Totals Take(Counters& counters) {
    Totals totals;
    for (std::size_t item = 0; item < ItemCount; ++item) {
        totals.taken[item] = Detail::Take(counters.taken[item]);
        totals.differed[item] = Detail::Take(counters.differed[item]);
    }
    return totals;
}

[[nodiscard]] inline std::string Format(const Totals& t, double seconds) {
    const auto part = [&](Item item, const char* name) {
        const auto index = static_cast<std::size_t>(item);
        return std::string{name} + " " + Fixed(Detail::PerSecond(t.taken[index], seconds), 0) + "/s taken, " +
               std::to_string(t.differed[index]) + " differed";
    };
    std::string line = "Draw shortcuts (draw-path-plan 18.2): ";
    line += part(Item::PipelineKey, "pipeline key") + "; " + part(Item::IndexBind, "index bind") + "; " +
            part(Item::RescalePush, "rescaling push");
    line += " (a difference is a defect: the old result was used)";
    return line;
}

// ---------------------------------------------------------------------------------------------------------------------
// Item 5: the line "Quiet invalidations (ID-0)": of the batches RasterizerVulkan::InnerInvalidation hands the caches, and
// separately of the inline-upload invalidations, how many change nothing in any cache.

/// What each cache answers about the ranges of a batch, without changing anything.
struct QuietProbe {
    bool image{};               ///< an image in the ranges that the write would mark (not CPU-modified yet)
    bool buffer_armed{};        ///< a registered buffer page the write would change (not yet CPU-modified)
    bool buffer_gpu_modified{}; ///< a registered buffer range the GPU wrote
    bool shader{};              ///< a shader on the pages
    bool query{};               ///< a cached query on the pages
};

enum class FirstChange : std::size_t {
    None, ///< quiet
    Image,
    BufferArmed,
    BufferGpuModified,
    Shader,
    Query,
    Count,
};
inline constexpr std::size_t FirstChangeCount = static_cast<std::size_t>(FirstChange::Count);

/// The first cache with something, in the order the caches are asked (the order InnerInvalidation applies them).
[[nodiscard]] constexpr FirstChange ClassifyQuiet(const QuietProbe& probe) noexcept {
    if (probe.image) {
        return FirstChange::Image;
    }
    if (probe.buffer_gpu_modified) {
        return FirstChange::BufferGpuModified;
    }
    if (probe.buffer_armed) {
        return FirstChange::BufferArmed;
    }
    if (probe.shader) {
        return FirstChange::Shader;
    }
    if (probe.query) {
        return FirstChange::Query;
    }
    return FirstChange::None;
}

enum class QuietKind : std::size_t {
    FlushBatch,   ///< RasterizerVulkan::InnerInvalidation (FlushCaching)
    InlineUpload, ///< RasterizerVulkan::AccelerateInlineToMemory
    Count,
};
inline constexpr std::size_t QuietKindCount = static_cast<std::size_t>(QuietKind::Count);

/// docs/draw-path-plan.md 20.1, the self-check: a batch the quiet bits called quiet, judged against the locked classification
/// (full statistics level only; the full path of today runs for every batch then).
enum class BitsVerdict : std::size_t {
    NotAsked, ///< the bits did not call the batch quiet: nothing to judge
    Agree,    ///< the bits said quiet and so did the classification
    Disagree, ///< the classification found something and the bits still say quiet afterwards: a defect
    Raced,    ///< the classification found something and the bits (or the pending removals) changed meanwhile: an arming site
              ///< ran between the two, which is what the protocol allows
};

/// `bits_quiet`: the verdict of the bits before the locks; `first`: the classification; `bits_still_quiet`: the bits asked
/// again AFTER the classification (every arming site clears them in the critical section of its change, so a change the
/// classification saw has cleared them by then).
[[nodiscard]] constexpr BitsVerdict JudgeQuietBits(bool bits_quiet, FirstChange first, bool bits_still_quiet) noexcept {
    if (!bits_quiet) {
        return BitsVerdict::NotAsked;
    }
    if (first == FirstChange::None) {
        return BitsVerdict::Agree;
    }
    return bits_still_quiet ? BitsVerdict::Disagree : BitsVerdict::Raced;
}

[[nodiscard]] constexpr const char* FirstChangeName(FirstChange first) noexcept {
    switch (first) {
    case FirstChange::None:
        return "nothing";
    case FirstChange::Image:
        return "an image";
    case FirstChange::BufferArmed:
        return "an armed buffer page";
    case FirstChange::BufferGpuModified:
        return "a GPU-modified buffer range";
    case FirstChange::Shader:
        return "a shader entry or a pending removal";
    case FirstChange::Query:
        return "a query";
    case FirstChange::Count:
        break;
    }
    return "?";
}

struct QuietCounters {
    std::array<std::array<std::atomic<std::uint64_t>, FirstChangeCount>, QuietKindCount> by_first{};
    /// Batches the bits called quiet (self-check pass only), per kind.
    std::array<std::atomic<std::uint64_t>, QuietKindCount> bits_quiet{};
    std::atomic<std::uint64_t> disagreed{}; ///< BitsVerdict::Disagree
    std::atomic<std::uint64_t> raced{};     ///< BitsVerdict::Raced
};

struct QuietTotals {
    std::array<std::array<std::uint64_t, FirstChangeCount>, QuietKindCount> by_first{};
    std::array<std::uint64_t, QuietKindCount> bits_quiet{};
    std::uint64_t disagreed{};
    std::uint64_t raced{};
    /// The map itself (QuietPages::Take); `bits_on` false with the policy off.
    bool bits_on{};
    std::uint64_t bits_set{};
    std::uint64_t bits_cleared{};
    std::uint64_t epoch_conflicts{};

    [[nodiscard]] std::uint64_t Batches(QuietKind kind) const {
        std::uint64_t sum = 0;
        for (const std::uint64_t value : by_first[static_cast<std::size_t>(kind)]) {
            sum += value;
        }
        return sum;
    }
};

inline void NoteQuiet(QuietCounters& counters, QuietKind kind, FirstChange first) {
    Detail::Add(counters.by_first[static_cast<std::size_t>(kind)][static_cast<std::size_t>(first)], 1);
}

/// A batch the bits called quiet, and the judgement of the self-check (NotAsked counts nothing).
inline void NoteBitsVerdict(QuietCounters& counters, QuietKind kind, BitsVerdict verdict) {
    if (verdict == BitsVerdict::NotAsked) {
        return;
    }
    Detail::Add(counters.bits_quiet[static_cast<std::size_t>(kind)], 1);
    if (verdict == BitsVerdict::Disagree) {
        Detail::Add(counters.disagreed, 1);
    } else if (verdict == BitsVerdict::Raced) {
        Detail::Add(counters.raced, 1);
    }
}

[[nodiscard]] inline QuietTotals TakeQuiet(QuietCounters& counters) {
    QuietTotals totals;
    for (std::size_t kind = 0; kind < QuietKindCount; ++kind) {
        for (std::size_t first = 0; first < FirstChangeCount; ++first) {
            totals.by_first[kind][first] = Detail::Take(counters.by_first[kind][first]);
        }
        totals.bits_quiet[kind] = Detail::Take(counters.bits_quiet[kind]);
    }
    totals.disagreed = Detail::Take(counters.disagreed);
    totals.raced = Detail::Take(counters.raced);
    return totals;
}

[[nodiscard]] inline std::string FormatQuiet(const QuietTotals& t, double seconds) {
    const auto rate = [&](std::uint64_t value) { return Fixed(Detail::PerSecond(value, seconds), 0) + "/s"; };
    const auto group = [&](QuietKind kind, const char* name) {
        const auto& by_first = t.by_first[static_cast<std::size_t>(kind)];
        const std::uint64_t batches = t.Batches(kind);
        const auto first = [&](FirstChange which) { return rate(by_first[static_cast<std::size_t>(which)]); };
        std::string text = std::string{name} + " " + rate(batches) + ", quiet " +
                           Fixed(Detail::Percent(by_first[static_cast<std::size_t>(FirstChange::None)], batches), 1) +
                           "%; first cache with something: image " + first(FirstChange::Image) + ", buffer armed " +
                           first(FirstChange::BufferArmed) + ", buffer GPU-modified " +
                           first(FirstChange::BufferGpuModified) + ", shader " + first(FirstChange::Shader) +
                           ", query " + first(FirstChange::Query);
        return text;
    };
    std::string line = "Quiet invalidations (ID-0): ";
    line += group(QuietKind::FlushBatch, "flush caching batches") + "; " +
            group(QuietKind::InlineUpload, "inline upload invalidations");
    // docs/draw-path-plan.md 20.1: the quiet bits. With the full level the bits do not skip the locks: the batches they
    // call quiet also run the locked classification, which is what the last two numbers are about.
    if (!t.bits_on) {
        return line + "; quiet bits (draw-path-plan 20.1): off";
    }
    line += "; quiet bits (draw-path-plan 20.1): called quiet by the bits, flush caching " +
            rate(t.bits_quiet[static_cast<std::size_t>(QuietKind::FlushBatch)]) + ", inline " +
            rate(t.bits_quiet[static_cast<std::size_t>(QuietKind::InlineUpload)]) + "; bits set " + rate(t.bits_set) +
            ", cleared by arming " + rate(t.bits_cleared) + ", epoch conflicts " + rate(t.epoch_conflicts) +
            "; self-check disagreements " + std::to_string(t.disagreed) + " (must be 0), raced with an arming " +
            std::to_string(t.raced);
    return line;
}

} // namespace VideoCommon::DrawShortcuts

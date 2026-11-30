// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>

#include "video_core/draw_path_stats.h"

// docs/draw-path-plan.md 18.2 (draw_shortcuts, always on since E1-B): the decisions of the local cuts of the draw path, and the two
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
    bool pipeline_valid{};    ///< the held pipeline was returned for the key now held, by the last draw that asked
    bool same_channel{};      ///< the 3D engine is the one that draw asked with
    bool registers_clean{};   ///< no register that Refresh or the key build read was written since that draw
    bool shaders_clean{};     ///< the shader stages resolved to the same programs (hashes equal) as for that draw
    bool topology_same{};     ///< the draw topology (read from draw_state, not a register) is the one of that draw
    bool settings_same{};     ///< the run-time settings the key reads equal those of that draw
};

[[nodiscard]] constexpr bool MaySkipPipelineKey(const PipelineKeyReuse& in) noexcept {
    return in.pipeline_valid && in.same_channel && in.registers_clean && in.shaders_clean &&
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

[[nodiscard]] constexpr bool MaySkipIndexBind(const IndexBind& last, const IndexBind& wanted) noexcept {
    return last.known && wanted.known && last.buffer == wanted.buffer && last.offset == wanted.offset &&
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

[[nodiscard]] constexpr bool MaySkipRescalePush(const RescalePush& last, const RescalePush& wanted) noexcept {
    return last.known && wanted.known && last.layout == wanted.layout && last.words == wanted.words;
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

// ---------------------------------------------------------------------------------------------------------------------
// Item 6 (docs/critical-path-study.md 10.126, G1 consumer 3, and 10.133 T2; policy cpu_write_texture_notice=map): the
// texture half of a guest CPU write, by the texture owner's quiet bit (video_core/quiet_pages.h, QuietOwner::Texture).
// Two tests:
//   BEFORE the store (RasterizerVulkan::OnCPUWrite): a range with a page whose bit is clear takes the texture cache lock
//   and is told now, in the order of today (T-B2: an owner already active keeps its notice before the store). A range
//   whose pages are all quiet is noted on the writing thread instead (NoteTextureNotice).
//   AFTER the store (core/memory.cpp CompleteRasterizerWrite, the hook every write site runs; LW-B1): a full fence, then
//   each noted range is tested again (CompleteTextureNotices). Still quiet: nothing; the owner clears the bit before it
//   reads guest memory, so it reads the stored bytes. Not quiet any more (the owner armed in between): the lock and the
//   notice now, after the store.
// The decision does not know whether a store happened: an exclusive store that fails runs the same after-test, and the
// extra notice it may give is harmless. Ranges past the slots (device aliases of one guest page) and a range whose size
// does not fit a slot are told now, before the store, as today.
// Threads: the pending ranges belong to the writing thread (ThreadTextureNotices); nothing here is shared.

/// One noted range (a device address; one guest write piece, so a size past 32 bits does not fit and is told now).
struct NoticeRange {
    std::uint64_t address{};
    std::uint32_t size{};
    bool image{}; ///< verify: the classification under the lock, before the store, found an image the write marks
};

/// The ranges noted by this thread since its last CompleteTextureNotices.
struct PendingTextureNotices {
    static constexpr std::uint32_t Slots = 4;
    std::array<NoticeRange, Slots> ranges{};
    std::uint32_t count{};
};

/// What the before-test decided for one range.
enum class TextureNoticeBefore : std::uint8_t {
    LockNow,  ///< a page of the range is not quiet: the lock and the notice now, before the store
    Noted,    ///< quiet: noted for the test after the store, no lock now
    Overflow, ///< quiet, but every slot is taken (aliases): the lock and the notice now, counted
    Unfit,    ///< quiet, but the size does not fit a slot: the lock and the notice now, counted
};

/// The before-test of one range. `quiet(address, size)` answers whether every page of the range has the texture owner's
/// bit; it needs no fence here, because a stale "quiet" only moves the decision to the after-test, which fences.
template <class Quiet>
[[nodiscard]] TextureNoticeBefore NoteTextureNotice(PendingTextureNotices& pending, std::uint64_t address,
                                                    std::uint64_t size, Quiet&& quiet) {
    if (!quiet(address, size)) {
        return TextureNoticeBefore::LockNow;
    }
    if (size > (std::numeric_limits<std::uint32_t>::max)()) {
        return TextureNoticeBefore::Unfit;
    }
    if (pending.count >= PendingTextureNotices::Slots) {
        return TextureNoticeBefore::Overflow;
    }
    pending.ranges[pending.count] = {address, static_cast<std::uint32_t>(size)};
    ++pending.count;
    return TextureNoticeBefore::Noted;
}

/// The after-test, once the store is in guest memory (or failed). `fence()` is the full barrier between the store and the
/// first bit test (the order of quiet_pages.h: without it the store and the test can pass each other); `quiet` is asked
/// after it, once per noted range, and `notify(address, size)` tells the texture cache (with its lock) the ranges no
/// longer quiet. The pending ranges are emptied first. Returns the ranges told.
template <class Fence, class Quiet, class Notify>
std::uint32_t CompleteTextureNotices(PendingTextureNotices& pending, Fence&& fence, Quiet&& quiet, Notify&& notify) {
    const std::uint32_t count = pending.count;
    if (count == 0) {
        return 0;
    }
    pending.count = 0;
    fence();
    std::uint32_t told = 0;
    for (std::uint32_t index = 0; index < count; ++index) {
        const NoticeRange range = pending.ranges[index];
        if (!quiet(range.address, std::uint64_t{range.size})) {
            notify(range.address, std::uint64_t{range.size});
            ++told;
        }
    }
    return told;
}

/// The writing thread's pending ranges (one per thread, whatever the rasterizer).
[[nodiscard]] inline PendingTextureNotices& ThreadTextureNotices() noexcept {
    thread_local PendingTextureNotices pending;
    return pending;
}

/// The line "CPU write texture notice": what the two tests decided (map, counted with the statistics on) and what the
/// check of verify found (counted always). Relaxed atomics, guest threads add, the report takes.
struct TextureNoticeCounters {
    std::atomic<std::uint64_t> locked_before{}; ///< map: the owner active before the store (LockNow)
    std::atomic<std::uint64_t> noted{};         ///< map: noted for after the store
    std::atomic<std::uint64_t> overflow{};      ///< quiet, past the slots, told before the store (verify: not judged)
    std::atomic<std::uint64_t> unfit{};         ///< quiet, size past a slot, told before the store (verify: not judged)
    std::atomic<std::uint64_t> quiet_after{};   ///< map: noted and still quiet after the store: no lock at all
    std::atomic<std::uint64_t> told_after{};    ///< map: noted, the owner armed in between: told after the store
    std::atomic<std::uint64_t> compared{};      ///< verify: quiet before the store, judged by the shadow after it
    std::atomic<std::uint64_t> not_compared{};  ///< verify: the bits said not quiet (the lock either way): not judged
    std::atomic<std::uint64_t> disagree{};      ///< verify: an image to mark, the bits quiet after the store (must be 0)
    std::atomic<std::uint64_t> raced{};         ///< verify: an image to mark, the owner armed during the write
    std::atomic<std::uint64_t> armed_pages{};   ///< verify: pages quiet before the store and armed when the shadow tests
};

struct TextureNoticeTotals {
    std::uint64_t locked_before{};
    std::uint64_t noted{};
    std::uint64_t overflow{};
    std::uint64_t unfit{};
    std::uint64_t quiet_after{};
    std::uint64_t told_after{};
    std::uint64_t compared{};
    std::uint64_t not_compared{};
    std::uint64_t disagree{};
    std::uint64_t raced{};
    std::uint64_t armed_pages{};
};

inline TextureNoticeCounters texture_notice_counters;

/// One before-test of map.
inline void NoteTextureBefore(TextureNoticeCounters& counters, TextureNoticeBefore before) {
    switch (before) {
    case TextureNoticeBefore::LockNow:
        Detail::Add(counters.locked_before, 1);
        return;
    case TextureNoticeBefore::Noted:
        Detail::Add(counters.noted, 1);
        return;
    case TextureNoticeBefore::Overflow:
        Detail::Add(counters.overflow, 1);
        return;
    case TextureNoticeBefore::Unfit:
        Detail::Add(counters.unfit, 1);
        return;
    }
}

/// One after-test of map: `noted` ranges were tested, `told` of them were no longer quiet.
inline void NoteTextureAfter(TextureNoticeCounters& counters, std::uint32_t noted, std::uint32_t told) {
    Detail::Add(counters.told_after, told);
    Detail::Add(counters.quiet_after, noted - told);
}

/// One range under verify, by the verdict of JudgeQuietBits (the bits before the store, the classification under the
/// lock, the bits again after the store: the shadow of map's after-test).
inline void NoteTextureVerify(TextureNoticeCounters& counters, BitsVerdict verdict) {
    if (verdict == BitsVerdict::NotAsked) {
        Detail::Add(counters.not_compared, 1);
        return;
    }
    Detail::Add(counters.compared, 1);
    if (verdict == BitsVerdict::Disagree) {
        Detail::Add(counters.disagree, 1);
    } else if (verdict == BitsVerdict::Raced) {
        Detail::Add(counters.raced, 1);
    }
}

[[nodiscard]] inline TextureNoticeTotals TakeTextureNotice(TextureNoticeCounters& counters) {
    TextureNoticeTotals t;
    t.locked_before = Detail::Take(counters.locked_before);
    t.noted = Detail::Take(counters.noted);
    t.overflow = Detail::Take(counters.overflow);
    t.unfit = Detail::Take(counters.unfit);
    t.quiet_after = Detail::Take(counters.quiet_after);
    t.told_after = Detail::Take(counters.told_after);
    t.compared = Detail::Take(counters.compared);
    t.not_compared = Detail::Take(counters.not_compared);
    t.disagree = Detail::Take(counters.disagree);
    t.raced = Detail::Take(counters.raced);
    t.armed_pages = Detail::Take(counters.armed_pages);
    return t;
}

/// `verify`: the mode is verify (else map). The map part counts only with the statistics on; verify's part always.
[[nodiscard]] inline std::string FormatTextureNotice(const TextureNoticeTotals& t, bool verify, double seconds) {
    const auto rate = [&](std::uint64_t value) { return Fixed(Detail::PerSecond(value, seconds), 0) + "/s"; };
    std::string line = "CPU write texture notice (critical-path-study 10.133 T2): ";
    if (verify) {
        return line + "verify: compared " + rate(t.compared) + ", not compared (bits not quiet) " +
               rate(t.not_compared) + ", past the slots " + rate(t.overflow) + ", too large " + rate(t.unfit) +
               "; pages armed during the write " + rate(t.armed_pages) + "; disagree " + std::to_string(t.disagree) +
               " (must be 0), raced with an arming " + std::to_string(t.raced);
    }
    return line + "map: told before the store (owner active) " + rate(t.locked_before) + ", noted " + rate(t.noted) +
           " (quiet after the store " + rate(t.quiet_after) + ", told after it " + rate(t.told_after) +
           "); told before the store past the slots " + rate(t.overflow) + ", too large to note " + rate(t.unfit);
}

// The flow as one component (docs/critical-path-study.md 10.135, T2-B1): note the range before the store, and after it
// the barrier, the test again and the notice, with the owner's map and the notice as parameters, so that the tests drive
// the same calls RasterizerVulkan::OnCPUWrite and CompleteCPUWrite make. Locked never reaches it (the rasterizer keeps
// the code of before).
//   `Map`: the owner's quiet map, QuietPages or a stand-in: AllQuietUnfenced(address, size), a static Fence() and
//   PageBits. Null: no owner map (no Vulkan session): every range is told before the store, every range map noted is
//   told after it, none dropped.
//   `notify(address, size)`: the notice with the texture cache lock; returns whether the classification under the lock
//   found an image the write marks (RasterizerVulkan::TextureWriteLocked). Only verify reads the answer.
//   `count_map`: map's counters (the statistics are on); verify counts always.
// Threads: the writing guest thread, on its own pending ranges; the map is shared (atomics) and the notice takes its lock.

/// The two modes that reach the component (cpu_write_texture_notice).
enum class TextureNoticeMode : std::uint8_t {
    Map,    ///< the two tests; told before the store only when the owner is already active
    Verify, ///< told before the store as locked; the two tests of map run in shadow and are judged
};

/// What the completion of one write found.
struct TextureNoticeCompletion {
    std::uint32_t told{};         ///< map: ranges told after the store
    std::uint32_t disagree{};     ///< verify: ranges with an image to mark whose bits stayed quiet through the store
    NoticeRange first_disagree{}; ///< verify: the first of them (for the caller's log)
};

/// Before the store, for one range of the write.
template <class Map, class Notify>
void TextureNoticeBeforeStore(TextureNoticeMode mode, const Map* map, PendingTextureNotices& pending,
                              std::uint64_t address, std::uint64_t size, Notify&& notify,
                              TextureNoticeCounters& counters, bool count_map) {
    if (map == nullptr) {
        (void)notify(address, size);
        return;
    }
    if (mode == TextureNoticeMode::Map) {
        // No fence before this test: a stale "quiet" only moves the range to the after-test, which fences.
        const TextureNoticeBefore before = NoteTextureNotice(
            pending, address, size,
            [map](std::uint64_t range_address, std::uint64_t range_size) {
                return map->AllQuietUnfenced(range_address, range_size);
            });
        if (count_map) {
            NoteTextureBefore(counters, before);
        }
        if (before != TextureNoticeBefore::Noted) {
            (void)notify(address, size);
        }
        return;
    }
    // Verify: map's before-test (fenced, so the shadow judges the bits a store-ordered reader would see), then the notice
    // of locked for every range. A range map would have noted is noted here too, with what the classification found, and
    // judged by the shadow after the store; past the slots map tells before the store, so there is nothing to judge.
    Map::Fence();
    const bool quiet_before = map->AllQuietUnfenced(address, size);
    const TextureNoticeBefore before =
        NoteTextureNotice(pending, address, size, [quiet_before](std::uint64_t, std::uint64_t) { return quiet_before; });
    const bool marks = notify(address, size);
    switch (before) {
    case TextureNoticeBefore::Noted:
        pending.ranges[pending.count - 1].image = marks;
        return;
    case TextureNoticeBefore::LockNow:
        NoteTextureVerify(counters, BitsVerdict::NotAsked);
        return;
    case TextureNoticeBefore::Overflow:
    case TextureNoticeBefore::Unfit:
        NoteTextureBefore(counters, before);
        return;
    }
}

/// Pages of a range noted quiet whose bit is clear now (an arming site ran during the write). After the fence.
template <class Map>
[[nodiscard]] std::uint64_t ArmedPages(const Map& map, const NoticeRange& range) {
    if (range.size == 0) {
        return 0;
    }
    constexpr std::uint64_t page_size = std::uint64_t{1} << Map::PageBits;
    const std::uint64_t last = (range.address + range.size - 1) >> Map::PageBits;
    std::uint64_t armed = 0;
    for (std::uint64_t page = range.address >> Map::PageBits; page <= last; ++page) {
        if (!map.AllQuietUnfenced(page << Map::PageBits, page_size)) {
            ++armed;
        }
    }
    return armed;
}

/// After the store (or a failed exclusive store), for every range this thread noted.
template <class Map, class Notify>
TextureNoticeCompletion TextureNoticeAfterStore(TextureNoticeMode mode, const Map* map, PendingTextureNotices& pending,
                                                Notify&& notify, TextureNoticeCounters& counters, bool count_map) {
    TextureNoticeCompletion completion;
    const std::uint32_t noted = pending.count;
    if (mode == TextureNoticeMode::Verify) {
        // The shadow: map's after-test, judged and never acted on (verify told every range before the store). Bits quiet
        // after the store with an image to mark is a write map would have left untold.
        if (noted == 0) {
            return completion;
        }
        pending.count = 0;
        Map::Fence();
        for (std::uint32_t index = 0; index < noted; ++index) {
            const NoticeRange& range = pending.ranges[index];
            if (map == nullptr) {
                NoteTextureVerify(counters, BitsVerdict::NotAsked);
                continue;
            }
            const bool quiet_after = map->AllQuietUnfenced(range.address, std::uint64_t{range.size});
            if (!quiet_after) {
                Detail::Add(counters.armed_pages, ArmedPages(*map, range));
            }
            const BitsVerdict verdict =
                JudgeQuietBits(true, range.image ? FirstChange::Image : FirstChange::None, quiet_after);
            NoteTextureVerify(counters, verdict);
            if (verdict == BitsVerdict::Disagree) {
                if (completion.disagree == 0) {
                    completion.first_disagree = range;
                }
                ++completion.disagree;
            }
        }
        return completion;
    }
    completion.told = CompleteTextureNotices(
        pending, [] { Map::Fence(); },
        [map](std::uint64_t range_address, std::uint64_t range_size) {
            return map != nullptr && map->AllQuietUnfenced(range_address, range_size);
        },
        [&notify](std::uint64_t range_address, std::uint64_t range_size) { (void)notify(range_address, range_size); });
    if (count_map && noted != 0) {
        NoteTextureAfter(counters, noted, completion.told);
    }
    return completion;
}

} // namespace VideoCommon::DrawShortcuts

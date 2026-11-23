// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

#include "video_core/draw_path_stats.h"

// P-4 (docs/ocarina-walk-design.md 5, "Escritas de macro em bloco"; policy macro_write_batch, an experiment off by default):
// the split's front joins the 3D macro writes it marked quiet (RR1 item 1: the method executes nothing) into one ring entry
// of (method, argument) pairs, and the back applies the block in one loop. Pure (integers, strings and atomics; no engine,
// no ring of its own, no log), so that the tests run THE block decision, THE codec and THE statistics line the emulator
// uses (src/tests/video_core/macro_write_batch.cpp, built by tools/frame-stats-harness).
//
// A run of quiet writes starts as today's single entry (a write alone costs the ring and the back what it did before); the
// second write that can join turns that entry into a block (a head and the two pairs), and the next ones are appended to
// it. A run is open while it is the last entry written and the back cannot have seen it: it grows in place only while
// nothing was reserved after it and the front has not published it. So a published entry never changes, and a quiet write
// that cannot join starts a new run in the ring position its own entry would have had. Threads: the front owns Block and
// writes the ring words; the back reads a block only after the publish that makes it visible (the ring's release/acquire),
// as any other entry.
namespace VideoCommon::MacroWriteBatch {

namespace Detail = DrawPathStats::Detail;
using DrawPathStats::Fixed;

/// The policy's modes, in its order (Core::Policy::MacroWriteBatch takes the same values).
enum class Mode : std::uint8_t { Off = 0, On = 1, Verify = 2 };

/// The most pairs in one block. The publish (front_publish: every 256 words, or 8 while the back waits) closes a run first
/// in practice; the cap bounds an entry while the back is not reading.
inline constexpr std::uint32_t MaxWrites = 256;

/// What a quiet write did with the open run.
enum class Start : std::uint8_t {
    Extend = 0,   ///< appended to the open block
    Join,         ///< the open run was one single entry: it became a block of two
    AfterEntry,   ///< no open run: none yet, or something was written after it (another entry, an engine switch)
    AfterPublish, ///< the run was published: the back may be reading it
    Full,         ///< the block holds MaxWrites pairs
    RingWrap,     ///< the words it needs would cross the ring's end
    RingFull,     ///< no free words after the run as far as the front knows (its cached read position)
    Count,
};

/// The open run: the ring position of its entry, its writes (0: none; 1: today's single entry; more: a block) and the
/// first write's pair (for the Join). Front only.
struct Block {
    std::uint64_t head{};
    std::uint32_t count{};
    std::uint64_t first{};
};

[[nodiscard]] constexpr std::uint64_t Pack(std::uint32_t method, std::uint32_t argument) noexcept {
    return std::uint64_t{method & 0xffff} | (std::uint64_t{argument} << 32);
}
[[nodiscard]] constexpr std::uint32_t PairMethod(std::uint64_t pair) noexcept {
    return static_cast<std::uint32_t>(pair & 0xffff);
}
[[nodiscard]] constexpr std::uint32_t PairArgument(std::uint64_t pair) noexcept {
    return static_cast<std::uint32_t>(pair >> 32);
}
/// The head word: the ring's entry kind (low bits, GpuSplit::Kind::MacroBlock) and the pairs after it (high half).
[[nodiscard]] constexpr std::uint64_t Head(std::uint64_t kind, std::uint32_t count) noexcept {
    return kind | (std::uint64_t{count} << 32);
}
[[nodiscard]] constexpr std::uint32_t Count(std::uint64_t head) noexcept {
    return static_cast<std::uint32_t>(head >> 32);
}
/// The ring words of a run of `count` writes (one or more): a single entry, or a head and the pairs.
[[nodiscard]] constexpr std::uint64_t RunWords(std::uint32_t count) noexcept {
    return count == 1 ? 1 : std::uint64_t{1} + count;
}

/// What the next quiet write may do with `block` at `write_position`: join it only while the run is the last entry
/// written (nothing after it), not published (`published`: the front's last published position), below the cap, and the
/// words the write adds (two for the Join, one after) are in the same pass of the ring (`ring_words`, a power of two) and
/// free (`consumed`: the back's position as the front last read it). Otherwise why it starts a run.
[[nodiscard]] constexpr Start Classify(const Block& block, std::uint64_t write_position, std::uint64_t published,
                                       std::uint64_t consumed, std::uint64_t ring_words) noexcept {
    if (block.count == 0 || block.head + RunWords(block.count) != write_position) {
        return Start::AfterEntry;
    }
    if (block.head < published) {
        return Start::AfterPublish;
    }
    if (block.count >= MaxWrites) {
        return Start::Full;
    }
    const std::uint64_t needed = block.count == 1 ? 2 : 1;
    const std::uint64_t index = write_position & (ring_words - 1);
    if (index == 0 || index + needed > ring_words) {
        return Start::RingWrap;
    }
    if (write_position + needed - consumed > ring_words) {
        return Start::RingFull;
    }
    return block.count == 1 ? Start::Join : Start::Extend;
}

/// The front's step for one quiet write. `Ring` gives WritePosition(), Published(), Consumed(), Words(), Word(position)
/// (a reference to the ring word), Reserve(words) (room for an entry, which may skip to the ring's start first) and
/// Commit(words) (which may publish): GpuSplit's own, or the tests'. `kind` is the block head's entry kind and `single`
/// the word of the write's own single entry (what the caller sends without the batch). Returns what it did.
template <class Ring>
Start Append(Block& block, Ring& ring, std::uint64_t kind, std::uint64_t single, std::uint32_t method,
             std::uint32_t argument) {
    const Start start = Classify(block, ring.WritePosition(), ring.Published(), ring.Consumed(), ring.Words());
    const std::uint64_t pair = Pack(method, argument);
    if (start == Start::Extend) {
        ring.Word(ring.WritePosition()) = pair;
        ++block.count;
        // The head last: every word is written before the Commit that may publish them.
        ring.Word(block.head) = Head(kind, block.count);
        ring.Commit(1);
        return start;
    }
    if (start == Start::Join) {
        // The single entry at head becomes the block's head; its write is the first pair (at head + 1, the write position).
        ring.Word(ring.WritePosition()) = block.first;
        ring.Word(ring.WritePosition() + 1) = pair;
        block.count = 2;
        ring.Word(block.head) = Head(kind, 2);
        ring.Commit(2);
        return start;
    }
    std::uint64_t* const entry = ring.Reserve(1);
    block.head = ring.WritePosition(); // after Reserve (a one-word entry never skips to the ring's start, but may wait)
    block.count = 1;
    block.first = pair;
    entry[0] = single;
    ring.Commit(1);
    return start;
}

/// The back's walk of a block entry: `apply(method, argument)` for each pair, in order. Returns the entry's words.
template <class Apply>
std::size_t ForEachWrite(const std::uint64_t* entry, Apply&& apply) {
    const std::uint32_t count = Count(entry[0]);
    for (std::uint32_t i = 0; i < count; ++i) {
        apply(PairMethod(entry[1 + i]), PairArgument(entry[1 + i]));
    }
    return std::size_t{1} + count;
}

/// The shadow RAM modes (Maxwell3D::Regs::ShadowRamControl takes the same values).
enum class Shadow : std::uint32_t { Track = 0, TrackWithFilter = 1, Passthrough = 2, Replay = 3 };

/// verify: what a quiet write of `argument` must leave (Maxwell3D::ProcessShadowRam then ProcessDirtyRegisters), from the
/// shadow word before it: the register and the shadow word.
struct Expected {
    std::uint32_t reg;
    std::uint32_t shadow;
};
[[nodiscard]] constexpr Expected ExpectedAfter(std::uint32_t control, std::uint32_t shadow_before,
                                               std::uint32_t argument) noexcept {
    switch (static_cast<Shadow>(control)) {
    case Shadow::Track:
    case Shadow::TrackWithFilter:
        return {argument, argument};
    case Shadow::Replay:
        return {shadow_before, shadow_before};
    case Shadow::Passthrough:
        break;
    }
    // Passthrough, and a value outside the enum (ProcessShadowRam passes the argument through for both).
    return {argument, shadow_before};
}
/// verify: whether the state a pair left is the quiet write's (`dirty`: every dirty flag of the method is set).
[[nodiscard]] constexpr bool SameAsQuiet(const Expected& expected, std::uint32_t reg, std::uint32_t shadow,
                                         bool dirty) noexcept {
    return expected.reg == reg && expected.shadow == shadow && dirty;
}

// ---------------------------------------------------------------------------------------------------------------------
// The line "Macro write batch (P-4)", only with the policy on or verify and EDEN_BACK_THREAD_STATS.

struct Counters {
    /// Front: quiet writes by what Append did (Extend and Join: in a block; the others started a run, by cause).
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(Start::Count)> starts{};
    /// Front: macro writes that went as their own entry with the policy on (the method executes something, or ring_shortcuts
    /// is off and nothing is marked quiet).
    std::atomic<std::uint64_t> left_out{};
    /// Back: pairs of a block the back applied by CallMethod (its own check of the quiet claim said no).
    std::atomic<std::uint64_t> back_full{};
    /// Back, verify: pairs checked and those whose state differed from the quiet write's or broke the block's conditions.
    std::atomic<std::uint64_t> verify_checked{};
    std::atomic<std::uint64_t> verify_mismatches{};
};

struct Totals {
    Mode mode{};
    std::array<std::uint64_t, static_cast<std::size_t>(Start::Count)> starts{};
    std::uint64_t left_out{};
    std::uint64_t back_full{};
    std::uint64_t verify_checked{};
    std::uint64_t verify_mismatches{};
};

inline void NoteStart(Counters& counters, Start start) {
    Detail::Add(counters.starts[static_cast<std::size_t>(start)], 1);
}
inline void NoteLeftOut(Counters& counters) {
    Detail::Add(counters.left_out, 1);
}
inline void NoteBackFull(Counters& counters, std::uint64_t pairs) {
    Detail::Add(counters.back_full, pairs);
}
inline void NoteVerify(Counters& counters, bool same) {
    Detail::Add(counters.verify_checked, 1);
    if (!same) {
        Detail::Add(counters.verify_mismatches, 1);
    }
}

[[nodiscard]] inline Totals Take(Counters& counters, Mode mode) {
    Totals totals;
    totals.mode = mode;
    for (std::size_t i = 0; i < totals.starts.size(); ++i) {
        totals.starts[i] = Detail::Take(counters.starts[i]);
    }
    totals.left_out = Detail::Take(counters.left_out);
    totals.back_full = Detail::Take(counters.back_full);
    totals.verify_checked = Detail::Take(counters.verify_checked);
    totals.verify_mismatches = Detail::Take(counters.verify_mismatches);
    return totals;
}

/// The blocks made (one per Join).
[[nodiscard]] inline std::uint64_t Blocks(const Totals& t) {
    return t.starts[static_cast<std::size_t>(Start::Join)];
}
/// The quiet writes that went in a block: two per Join and one per Extend.
[[nodiscard]] inline std::uint64_t BlockWrites(const Totals& t) {
    return 2 * Blocks(t) + t.starts[static_cast<std::size_t>(Start::Extend)];
}
/// The runs started (each as a single entry; a Join later turns one into a block).
[[nodiscard]] inline std::uint64_t Runs(const Totals& t) {
    std::uint64_t runs = 0;
    for (std::size_t i = 0; i < t.starts.size(); ++i) {
        if (i != static_cast<std::size_t>(Start::Extend) && i != static_cast<std::size_t>(Start::Join)) {
            runs += t.starts[i];
        }
    }
    return runs;
}

[[nodiscard]] inline std::string Format(const Totals& t, double seconds) {
    std::string line = "Macro write batch (P-4): ";
    if (t.mode == Mode::Off) {
        return line + "off";
    }
    const auto rate = [&](std::uint64_t value) { return Fixed(Detail::PerSecond(value, seconds), 0) + "/s"; };
    const auto start = [&](Start s) { return rate(t.starts[static_cast<std::size_t>(s)]); };
    const std::uint64_t blocks = Blocks(t);
    const std::uint64_t in_blocks = BlockWrites(t);
    const std::uint64_t runs = Runs(t);
    line += t.mode == Mode::Verify ? "verify" : "on";
    line += "; blocks " + rate(blocks) + ", writes per block " +
            Fixed(blocks == 0 ? 0.0 : static_cast<double>(in_blocks) / static_cast<double>(blocks), 2) +
            ", writes in blocks " + rate(in_blocks) + ", quiet writes left single " +
            rate(runs >= blocks ? runs - blocks : 0);
    line += "; a run started: after another entry " + start(Start::AfterEntry) + ", after a publish " +
            start(Start::AfterPublish) + ", block full " + start(Start::Full) + ", at the ring's end " +
            start(Start::RingWrap) + ", ring full " + start(Start::RingFull);
    line += "; macro writes left out (method executes something, or not marked quiet) " + rate(t.left_out);
    line += "; pairs the back applied by CallMethod " + rate(t.back_full);
    if (t.mode == Mode::Verify) {
        line += "; verify: " + std::to_string(t.verify_checked) + " pairs checked, mismatches " +
                std::to_string(t.verify_mismatches) + " (must be 0)";
    }
    return line;
}

} // namespace VideoCommon::MacroWriteBatch

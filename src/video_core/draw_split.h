// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <exception>

#include "video_core/draw_sides.h"

// docs/draw-path-plan.md 24.3 (PD-1a): the pure parts of a draw prepared as "pre-step, texture side, buffer side, join" on
// one thread (policy draw_sides=split). Two crossings of the legacy order are removed here:
//
//   1. The descriptor queue. Legacy advances one cursor with the buffer and texture additions alternating per stage, and the
//      descriptor update template / push-descriptor layout assume that order (DescriptorLayoutBuilder::Add: per stage, the
//      constant buffers, storage buffers, texture buffers and image buffers, then textures and images). Each side needs the
//      place of its own entries: ComputeRanges gives them from the counts of the stage's descriptors alone, so the bytes of
//      the payload of a draw are the ones the legacy order writes.
//   2. The dirty flags. Both caches write bits of one std::bitset (a read-modify-write of a word the other side's bits live
//      in). Under split a side writes its changes into a DirtyOverlay and the join applies them. A side still sees its own
//      pending changes when it reads a flag it wrote (ReadFlag); a flag one side writes and the other reads in the same draw
//      is counted by Conflicts (none exist today: texture side flags are the render target and rescale ones, buffer side
//      flags are the vertex and index ones).
//
// Pure (integers and the flags container passed in), so the tests run THE code the emulator runs
// (src/tests/video_core/draw_split.cpp, built by tools/frame-stats-harness).
// Threads: the overlay pointer is thread-local, set only by the thread that prepares draws and only while a side runs; a
// write from any other thread goes to the flags as before. One thread in PD-1a: nothing here is atomic.
namespace VideoCommon::DrawSplit {

// ---------------------------------------------------------------------------------------------------------------------
// The descriptor queue ranges.

inline constexpr std::size_t kMaxStages = 5;

/// What one stage puts into the descriptor queue, by the side that writes it: `buffer` is the entries of its constant,
/// storage, texture-buffer and image-buffer descriptors (BindHostStageBuffers), `texture` those of its texture and image
/// descriptors (PushImageDescriptors). Each is the sum of the descriptors' `count`, as NumDescriptors gives.
struct StageEntries {
    std::uint32_t buffer{};
    std::uint32_t texture{};
};

struct StageRange {
    std::uint32_t buffer_offset{};
    std::uint32_t buffer_count{};
    std::uint32_t texture_offset{};
    std::uint32_t texture_count{};
};

struct DrawRanges {
    std::array<StageRange, kMaxStages> stage{};
    std::uint32_t total{};
};

/// The entry offsets inside the range a draw acquires, in the layout order: stage 0 buffer, stage 0 texture, stage 1
/// buffer, and so on.
[[nodiscard]] constexpr DrawRanges ComputeRanges(const std::array<StageEntries, kMaxStages>& counts) {
    DrawRanges ranges{};
    std::uint32_t offset = 0;
    for (std::size_t stage = 0; stage < kMaxStages; ++stage) {
        StageRange& range = ranges.stage[stage];
        range.buffer_offset = offset;
        range.buffer_count = counts[stage].buffer;
        offset += counts[stage].buffer;
        range.texture_offset = offset;
        range.texture_count = counts[stage].texture;
        offset += counts[stage].texture;
    }
    ranges.total = offset;
    return ranges;
}

/// Whether the ranges tile [0, total) in layout order, with no gap and no overlap, and `total` is the sum of the counts.
[[nodiscard]] constexpr bool Tiles(const DrawRanges& ranges, const std::array<StageEntries, kMaxStages>& counts) {
    std::uint32_t next = 0;
    for (std::size_t stage = 0; stage < kMaxStages; ++stage) {
        const StageRange& range = ranges.stage[stage];
        if (range.buffer_offset != next || range.buffer_count != counts[stage].buffer) {
            return false;
        }
        next += range.buffer_count;
        if (range.texture_offset != next || range.texture_count != counts[stage].texture) {
            return false;
        }
        next += range.texture_count;
    }
    return next == ranges.total;
}

/// What a range check found for one range or one draw.
enum class RangeVerdict : std::uint8_t { Exact, Short, Long };

/// The entries a side wrote into its range against the entries the range holds.
[[nodiscard]] constexpr RangeVerdict JudgeRange(std::uint32_t expected, std::uint32_t written) {
    return written == expected ? RangeVerdict::Exact : (written < expected ? RangeVerdict::Short : RangeVerdict::Long);
}

// ---------------------------------------------------------------------------------------------------------------------
// The dirty flags.

/// The changes a side made to the dirty flags during one draw, and what it read from the flags themselves. For each flag
/// the last write wins (a set after a clear, or a clear after a set, leaves one of them pending), which is what applying
/// the writes in program order to the flags gives.
class DirtyOverlay {
public:
    static constexpr std::size_t kFlags = 256;
    static constexpr std::size_t kWords = kFlags / 64;
    using Mask = std::array<std::uint64_t, kWords>;

    void Reset() {
        *this = DirtyOverlay{};
    }

    /// A write to flag `index` by the side that owns this overlay.
    void Write(std::size_t index, bool value) {
        const std::size_t word = index / 64;
        const std::uint64_t bit = std::uint64_t{1} << (index % 64);
        written_[word] |= bit;
        if (value) {
            set_[word] |= bit;
            clear_[word] &= ~bit;
        } else {
            clear_[word] |= bit;
            set_[word] &= ~bit;
        }
    }

    /// A read of flag `index` by the side that owns this overlay: its own pending change if it made one, else the flag
    /// itself (`real`), which is noted so that Conflicts can say if the other side wrote it.
    [[nodiscard]] bool Read(std::size_t index, bool real) {
        const std::size_t word = index / 64;
        const std::uint64_t bit = std::uint64_t{1} << (index % 64);
        if ((set_[word] & bit) != 0) {
            return true;
        }
        if ((clear_[word] & bit) != 0) {
            return false;
        }
        read_real_[word] |= bit;
        return real;
    }

    /// Flags that something else set in the flags themselves, at once, while this side was running (the scheduler's command
    /// buffer invalidation sets the vertex buffer flags when a submission happens inside a side). Every reader sees them
    /// already; what the overlay must do is keep this side's own earlier pending clear of them from undoing the set at the
    /// join, as the legacy order (flag cleared, then set by the submission) ends. They are not counted as written by the
    /// side, because nothing depends on the order of a set that every reader saw.
    template <class Flags>
    void NoteSets(const Flags& mask) {
        for (std::size_t index = 0; index < kFlags; ++index) {
            if (mask[index]) {
                set_[index / 64] |= std::uint64_t{1} << (index % 64);
                clear_[index / 64] &= ~(std::uint64_t{1} << (index % 64));
            }
        }
    }

    /// NoteSets for one flag.
    void NoteSet(std::size_t index) {
        set_[index / 64] |= std::uint64_t{1} << (index % 64);
        clear_[index / 64] &= ~(std::uint64_t{1} << (index % 64));
    }
    /// The pending changes applied to the flags (bitset-like: operator[] gives a reference to a bool).
    template <class Flags>
    void ApplyTo(Flags& flags) const {
        for (std::size_t word = 0; word < kWords; ++word) {
            for (std::uint64_t bits = clear_[word]; bits != 0; bits &= bits - 1) {
                flags[word * 64 + static_cast<std::size_t>(std::countr_zero(bits))] = false;
            }
            for (std::uint64_t bits = set_[word]; bits != 0; bits &= bits - 1) {
                flags[word * 64 + static_cast<std::size_t>(std::countr_zero(bits))] = true;
            }
        }
    }

    [[nodiscard]] bool Empty() const {
        for (std::size_t word = 0; word < kWords; ++word) {
            if (written_[word] != 0) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] const Mask& Written() const { return written_; }
    [[nodiscard]] const Mask& ReadReal() const { return read_real_; }
    [[nodiscard]] const Mask& Set() const { return set_; }
    [[nodiscard]] const Mask& Clear() const { return clear_; }

private:
    Mask set_{};       ///< flags whose last write was a set
    Mask clear_{};     ///< flags whose last write was a clear
    Mask written_{};   ///< flags written at all
    Mask read_real_{}; ///< flags read from the flags themselves (no pending change of this side)
};

/// Flags where the order of the two sides would be observable: written by both, or written by one and read from the flags
/// by the other. Zero by construction today; a nonzero count is a defect (the legacy order had the writer first or second
/// depending on the stage).
[[nodiscard]] inline std::uint32_t Conflicts(const DirtyOverlay& a, const DirtyOverlay& b) {
    std::uint32_t count = 0;
    for (std::size_t word = 0; word < DirtyOverlay::kWords; ++word) {
        const std::uint64_t bad = (a.Written()[word] & b.Written()[word]) | (a.ReadReal()[word] & b.Written()[word]) |
                                  (b.ReadReal()[word] & a.Written()[word]);
        count += static_cast<std::uint32_t>(std::popcount(bad));
    }
    return count;
}

/// The overlay of the side the thread is running, or null: flag writes and reads go to the flags themselves.
inline thread_local DirtyOverlay* current_overlay{nullptr};

/// A write to a dirty flag from a cache. With an overlay current the change is pending; else it is made now, and counted by
/// the PD-0 probe as a write both sides read (`site`).
template <class Flags>
inline void WriteFlag(Flags& flags, std::size_t index, bool value, DrawSides::Site site) {
    if (DirtyOverlay* const overlay = current_overlay) [[unlikely]] {
        overlay->Write(index, value);
        return;
    }
    DrawSides::SharedWrite(site);
    flags[index] = value;
}

/// A read of a dirty flag from a cache: through the overlay of the side being run, if there is one.
template <class Flags>
[[nodiscard]] inline bool ReadFlag(const Flags& flags, std::size_t index) {
    if (DirtyOverlay* const overlay = current_overlay) [[unlikely]] {
        return overlay->Read(index, flags[index]);
    }
    return flags[index];
}

/// Makes `overlay` the current one for the thread for the scope of a side. A side that ends by an exception applies its
/// pending changes at once to `flags` (the legacy order had made them before the exception); a normal end leaves them for
/// the join.
template <class Flags>
class OverlayScope {
public:
    OverlayScope(DirtyOverlay& overlay_, Flags& flags_)
        : overlay{overlay_}, flags{flags_}, exceptions{std::uncaught_exceptions()}, previous{current_overlay} {
        current_overlay = &overlay;
    }
    ~OverlayScope() {
        current_overlay = previous;
        if (std::uncaught_exceptions() > exceptions) {
            overlay.ApplyTo(flags);
            overlay.Reset();
        }
    }
    OverlayScope(const OverlayScope&) = delete;
    OverlayScope& operator=(const OverlayScope&) = delete;

private:
    DirtyOverlay& overlay;
    Flags& flags;
    int exceptions;
    DirtyOverlay* previous;
};

/// docs/draw-path-plan.md 26 (PD-1b, draw_sides=parallel): makes `overlay` the current one for the thread for a scope and
/// restores the previous one at its end, an exception included, and never applies it: the flags themselves may be read by
/// the other side's thread meanwhile, so a side run on the helper (and the buffer side running next to it) leaves every
/// pending change to the join, which applies them on the back after both sides ended.
class CurrentOverlay {
public:
    explicit CurrentOverlay(DirtyOverlay& overlay) : previous{current_overlay} {
        current_overlay = &overlay;
    }
    ~CurrentOverlay() {
        current_overlay = previous; // an exception included
    }
    CurrentOverlay(const CurrentOverlay&) = delete;
    CurrentOverlay& operator=(const CurrentOverlay&) = delete;

private:
    DirtyOverlay* previous;
};

/// docs/draw-path-plan.md 26 (PD-1b, draw_sides=parallel): sets the state tracker makes in the flags themselves (a
/// submission, a render pass or a viewport invalidation) while a parallel draw is open. Under split they are made at once and
/// noted in the current side (NoteSets). Under parallel two things change: the helper reads the flag words while the back
/// runs, so the back must not write them until the join; and a submission the helper asked for is served after the buffer
/// side, so its sets come later in time than every pending change of both overlays and must be applied after both. They are
/// only ever written on the back thread (the helper reaches the scheduler through the back-only gate).
class LateSets {
public:
    using Mask = DirtyOverlay::Mask;
    void Set(std::size_t index) {
        mask_[index / 64] |= std::uint64_t{1} << (index % 64);
    }
    template <class Flags>
    void SetAll(const Flags& mask) {
        for (std::size_t index = 0; index < DirtyOverlay::kFlags; ++index) {
            if (mask[index]) {
                Set(index);
            }
        }
    }
    template <class Flags>
    void ApplyTo(Flags& flags) const {
        for (std::size_t word = 0; word < DirtyOverlay::kWords; ++word) {
            for (std::uint64_t bits = mask_[word]; bits != 0; bits &= bits - 1) {
                const std::size_t index = word * 64 + static_cast<std::size_t>(std::countr_zero(bits));
                flags[index] = true;
            }
        }
    }
    [[nodiscard]] const Mask& Bits() const {
        return mask_;
    }

private:
    Mask mask_{};
};

/// The late sets of the parallel draw the thread has open, or null (no parallel draw: sets go to the flags at once).
inline thread_local LateSets* current_late_sets{nullptr};

/// Makes `late` the thread's late sets for a scope (the buffer side and the join of a parallel draw, on the back).
class LateSetsScope {
public:
    explicit LateSetsScope(LateSets& late) : previous{current_late_sets} {
        current_late_sets = &late;
    }
    ~LateSetsScope() {
        current_late_sets = previous;
    }
    LateSetsScope(const LateSetsScope&) = delete;
    LateSetsScope& operator=(const LateSetsScope&) = delete;

private:
    LateSets* previous;
};

/// A set of every flag in `mask` by the state tracker. Inside a side the current overlay notes it, so that the side reads it
/// and its own earlier pending clears do not undo it; with late sets current the flags are left alone until the join.
template <class Flags>
inline void TrackerSets(Flags& flags, const Flags& mask) {
    if (LateSets* const late = current_late_sets) [[unlikely]] {
        late->SetAll(mask);
    } else {
        flags |= mask;
    }
    if (DirtyOverlay* const overlay = current_overlay) [[unlikely]] {
        overlay->NoteSets(mask);
    }
}

/// TrackerSets for one flag.
template <class Flags>
inline void TrackerSet(Flags& flags, std::size_t index) {
    if (LateSets* const late = current_late_sets) [[unlikely]] {
        late->Set(index);
    } else {
        flags[index] = true;
    }
    if (DirtyOverlay* const overlay = current_overlay) [[unlikely]] {
        overlay->NoteSet(index);
    }
}

/// The join of a parallel draw: the texture side's pending changes, the buffer side's, then the late sets, which happened
/// after both (a request the helper made is served after the buffer side) or are conservative (a set after a clear of the
/// same flag only costs a rebind).
template <class Flags>
inline void ApplyParallelJoin(Flags& flags, const DirtyOverlay& texture, const DirtyOverlay& buffer, const LateSets& late) {
    texture.ApplyTo(flags);
    buffer.ApplyTo(flags);
    late.ApplyTo(flags);
}

} // namespace VideoCommon::DrawSplit

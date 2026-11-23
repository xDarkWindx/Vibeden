// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <unordered_set>

// XP-4 (docs/draw-path-plan.md 32.145): the ceiling of two ideas that take work away, measured before any cache exists.
// A, repeated draws: a signature of what the back resolves for a draw (pipeline; texture and sampler handles; constant
// buffer, storage, vertex and index bindings), and whether it was already in the set of the previous frame, in total and
// per part. B, repeated command lists: a hash of each submitted list's words, the share of the words in lists whose hash
// was in the previous frame's set, and the share of words that are macro calls. Diagnostic only (EDEN_BACK_THREAD_STATS,
// medium level of the work group). Pure: the callers compute the inputs; each tracker belongs to one thread (A to the
// draw thread, B to the front) and moves to the next frame when the frame number it is given changes.
namespace VideoCommon::RepeatCeiling {

[[nodiscard]] constexpr std::uint64_t Mix(std::uint64_t hash, std::uint64_t value) {
    // splitmix64 of the running hash and the value: order-sensitive, cheap.
    std::uint64_t z = hash + 0x9e3779b97f4a7c15ULL + value;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

/// The previous frame's set and the current one of a kind of hash.
class FrameSet {
public:
    [[nodiscard]] bool InPrevious(std::uint64_t hash) const {
        return previous.contains(hash);
    }
    void Note(std::uint64_t hash) {
        current.insert(hash);
    }
    void NextFrame() {
        previous.swap(current);
        current.clear();
    }

private:
    std::unordered_set<std::uint64_t> previous;
    std::unordered_set<std::uint64_t> current;
};

struct DrawSignature {
    std::uint64_t pipeline{};
    std::uint64_t textures{};
    std::uint64_t buffers{};
    [[nodiscard]] constexpr std::uint64_t All() const {
        return Mix(Mix(Mix(0, pipeline), textures), buffers);
    }
};

/// The window's totals (the report takes and zeroes them; relaxed atomics written by one thread).
struct DrawTotals {
    std::atomic<std::uint64_t> draws{}, frames{}, repeated{}, repeated_pipeline{}, repeated_textures{},
        repeated_buffers{};
};

class DrawRepeat {
public:
    /// One draw, in frame `frame`.
    void Note(std::uint64_t frame, const DrawSignature& signature, DrawTotals& totals) {
        Advance(frame, totals);
        const std::uint64_t all = signature.All();
        totals.draws.fetch_add(1, std::memory_order_relaxed);
        totals.repeated.fetch_add(all_set.InPrevious(all) ? 1 : 0, std::memory_order_relaxed);
        totals.repeated_pipeline.fetch_add(pipeline_set.InPrevious(signature.pipeline) ? 1 : 0,
                                           std::memory_order_relaxed);
        totals.repeated_textures.fetch_add(texture_set.InPrevious(signature.textures) ? 1 : 0,
                                           std::memory_order_relaxed);
        totals.repeated_buffers.fetch_add(buffer_set.InPrevious(signature.buffers) ? 1 : 0, std::memory_order_relaxed);
        all_set.Note(all);
        pipeline_set.Note(signature.pipeline);
        texture_set.Note(signature.textures);
        buffer_set.Note(signature.buffers);
    }

private:
    void Advance(std::uint64_t frame, DrawTotals& totals) {
        if (frame == last_frame) {
            return;
        }
        // A frame with no draw between two noted ones still counts as one step: the sets compare consecutive frames
        // that had draws.
        last_frame = frame;
        totals.frames.fetch_add(1, std::memory_order_relaxed);
        all_set.NextFrame();
        pipeline_set.NextFrame();
        texture_set.NextFrame();
        buffer_set.NextFrame();
    }
    std::uint64_t last_frame{~std::uint64_t{0}};
    FrameSet all_set, pipeline_set, texture_set, buffer_set;
};

/// What a command list's words say: their hash, their count, and the data words sent to methods at or above
/// `macro_first` (the macro registers of the 3D engine, 0xE00).
struct ListScan {
    std::uint64_t hash{};
    std::uint64_t words{};
    std::uint64_t macro_words{};
};

/// Parses the pushbuffer headers as the DMA pusher does (dma_pusher.h CommandHeader): method bits 0-12, count bits 16-28,
/// mode bits 29-31 (1 increasing, 3 non-increasing, 4 inline, 5 increase once; 0 and 2 the old forms of 1 and 3).
[[nodiscard]] inline ListScan ScanList(std::span<const std::uint32_t> words, std::uint32_t macro_first = 0xE00) {
    ListScan scan;
    scan.words = words.size();
    std::uint64_t hash = 0;
    for (const std::uint32_t word : words) {
        hash = Mix(hash, word);
    }
    scan.hash = hash;
    for (std::size_t index = 0; index < words.size();) {
        const std::uint32_t header = words[index];
        const std::uint32_t method = header & 0x1fff;
        const std::uint32_t count = (header >> 16) & 0x1fff;
        const std::uint32_t mode = header >> 29;
        ++index;
        switch (mode) {
        case 4: // inline: the value is in the header
            scan.macro_words += method >= macro_first ? 1 : 0;
            break;
        case 0:
        case 1:
        case 2:
        case 3:
        case 5: {
            const std::size_t data = (std::min)(static_cast<std::size_t>(count), words.size() - index);
            for (std::size_t i = 0; i < data; ++i) {
                const std::uint32_t target = mode == 0 || mode == 1   ? method + static_cast<std::uint32_t>(i)
                                             : mode == 5 && i != 0    ? method + 1
                                                                      : method;
                scan.macro_words += target >= macro_first ? 1 : 0;
            }
            index += data;
            break;
        }
        default: // 6 and 7: not a method header; counted as one word of nothing
            break;
        }
    }
    return scan;
}

struct ListTotals {
    std::atomic<std::uint64_t> lists{}, frames{}, words{}, repeated_words{}, macro_words{};
};

class ListRepeat {
public:
    void Note(std::uint64_t frame, const ListScan& scan, ListTotals& totals) {
        if (frame != last_frame) {
            last_frame = frame;
            totals.frames.fetch_add(1, std::memory_order_relaxed);
            set.NextFrame();
        }
        totals.lists.fetch_add(1, std::memory_order_relaxed);
        totals.words.fetch_add(scan.words, std::memory_order_relaxed);
        totals.macro_words.fetch_add(scan.macro_words, std::memory_order_relaxed);
        totals.repeated_words.fetch_add(set.InPrevious(scan.hash) ? scan.words : 0, std::memory_order_relaxed);
        set.Note(scan.hash);
    }

private:
    std::uint64_t last_frame{~std::uint64_t{0}};
    FrameSet set;
};

/// The frame number both trackers read: the rasterizer's TickFrame counts it.
inline std::atomic<std::uint64_t> frame_number{};

} // namespace VideoCommon::RepeatCeiling

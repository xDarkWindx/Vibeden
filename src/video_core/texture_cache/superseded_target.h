// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

// The superseded render target (docs/gpu-contract-inventory.md 7.10.37, policy superseded_targets).
//
// When the game resizes a render target at the same address, the new image does not replace the old one in the texture
// cache: the old one stays registered (alias or bad overlap), GPU-written, and the collector neither takes it below the
// expected memory nor deletes it above without a download and a GPU wait. This file decides, from plain facts the cache
// reads, whether such an image may be deleted WITHOUT a download. A delete is a declared mitigation: its range goes to
// the record of discarded ranges (discarded_ranges.h), whose readers alarm on a read that may lose its bytes.
//
// Own port of the cold sweep of xDarkWindx/xFritchx 85c513f (TextureCache::SweepColdImages and ColdSuperseded, switch
// EXP58), rewritten on our contracts: there it watches only BadOverlap images and an image of another shape that merely
// overlaps counts; here any registered image is a candidate and the newer image must cover the whole range.
//
// Pure on purpose (integers and booleans only): tools/clear-cover-harness builds this file alone.
namespace VideoCommon::SupersededTarget {

/// Frames without use before an image may be deleted (the reference's SupersededFrames).
inline constexpr std::uint64_t MinIdleFrames = 60;
/// Deletions per frame at most (the reference's MaxPerFrame).
inline constexpr std::uint32_t MaxDeletionsPerFrame = 16;
/// Image slots the sweep visits per frame at most (a cursor over the slots, kept from frame to frame).
inline constexpr std::uint32_t MaxSlotsPerFrame = 256;
/// Walks of the images over a candidate's range per frame at most (the cover test, and the alive gauge).
inline constexpr std::uint32_t MaxCoverWalksPerFrame = 32;

/// The answer, and the first condition that keeps the image. In the order they are tested.
enum class Reason : std::uint8_t {
    Delete,
    NotGpuOnly,     ///< (1) not written by the GPU, or written by the CPU since
    Shape,          ///< (2) not 2D with one level, one layer and one sample; or sparse, converted, remapped, decoding
    ReadByCpu,      ///< (4) the CPU read it (flush area) or a DMA copy downloaded it, once
    Recent,         ///< (5) used in the last MinIdleFrames frames
    Bound,          ///< (3) bound as a render target now
    DownloadQueued, ///< (3) a download of it is queued
    NotCovered,     ///< (6) no newer image of another shape covers its whole range
    Count,
};

/// What the cache knows of the candidate image.
struct Facts {
    bool gpu_modified{};
    bool cpu_modified{};
    bool type_2d{};
    std::uint32_t levels{};
    std::uint32_t layers{};
    std::uint32_t samples{};
    /// Sparse (flag or info), Converted or CostlyLoad, Remapped, AsynchronousDecode or IsDecoding.
    bool excluded_flags{};
    /// ImageInfo::forced_flushed or ImageInfo::dma_downloaded.
    bool read_by_cpu{};
    bool bound{};
    bool download_queued{};
    std::uint64_t last_use{}; ///< Frame of its last use (the cache's LRU tick)
    std::uint64_t begin{};    ///< Guest range [begin, end)
    std::uint64_t end{};
    std::uint32_t width{};
    std::uint32_t height{};
    std::uint32_t format{};
};

/// Another registered image over the candidate's range.
struct Other {
    std::uint64_t begin{};
    std::uint64_t end{};
    std::uint32_t width{};
    std::uint32_t height{};
    std::uint32_t format{};
    std::uint64_t last_use{};
};

/// Conditions (1), (2), (4) and (5): the image's own facts and its age, without bound, queued nor cover. The cache
/// tests this first and only reads the rest for an image that passes it.
[[nodiscard]] constexpr Reason JudgeOwn(const Facts& image, std::uint64_t now) {
    if (!image.gpu_modified || image.cpu_modified) {
        return Reason::NotGpuOnly;
    }
    if (!image.type_2d || image.levels != 1 || image.layers != 1 || image.samples != 1 || image.excluded_flags) {
        return Reason::Shape;
    }
    if (image.read_by_cpu) {
        return Reason::ReadByCpu;
    }
    // A last use in the future (a tick reset) is recent, never old.
    if (image.last_use > now || now - image.last_use < MinIdleFrames) {
        return Reason::Recent;
    }
    return Reason::Delete;
}

/// Condition (6) for one other image: it covers the candidate's whole range, has another shape (size or format) and
/// was used after it.
[[nodiscard]] constexpr bool Covers(const Facts& image, const Other& other) {
    const bool whole = image.begin < image.end && other.begin <= image.begin && image.end <= other.end;
    const bool other_shape =
        other.width != image.width || other.height != image.height || other.format != image.format;
    return whole && other_shape && other.last_use > image.last_use;
}

/// The index in `others` of the newest image that covers the candidate (condition 6), or others.size() if none.
[[nodiscard]] constexpr std::size_t Coverer(const Facts& image, std::span<const Other> others) {
    std::size_t found = others.size();
    for (std::size_t index = 0; index < others.size(); ++index) {
        if (Covers(image, others[index]) && (found == others.size() || others[index].last_use > others[found].last_use)) {
            found = index;
        }
    }
    return found;
}

/// The whole decision, conditions (1) to (6), first failing condition named.
[[nodiscard]] constexpr Reason Decide(const Facts& image, std::span<const Other> others, std::uint64_t now) {
    if (const Reason own = JudgeOwn(image, now); own != Reason::Delete) {
        return own;
    }
    if (image.bound) {
        return Reason::Bound;
    }
    if (image.download_queued) {
        return Reason::DownloadQueued;
    }
    if (Coverer(image, others) == others.size()) {
        return Reason::NotCovered;
    }
    return Reason::Delete;
}

/// For the gauge of superseded images still alive: conditions (1), (2) and (6) hold, whatever else keeps the image.
[[nodiscard]] constexpr bool Superseded(const Facts& image, std::span<const Other> others, std::uint64_t now) {
    const Reason own = JudgeOwn(image, now);
    return own != Reason::NotGpuOnly && own != Reason::Shape && Coverer(image, others) != others.size();
}

} // namespace VideoCommon::SupersededTarget

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// VM-0 (docs/gpu-contract-inventory.md 7.10.38): what the images the texture cache keeps alive are, by class and by age
// since their last use, to tell which part of a memory that only grows the collector may not take. Diagnostic only
// (EDEN_BACK_THREAD_STATS, medium level of the textures group); nothing here decides anything. Pure on purpose: the
// classification is a function of the flags the collector itself reads, and tools/clear-cover-harness builds this file.
namespace VideoCommon::VideoMemoryCensus {

/// The classes follow the tests of RunGarbageCollector (texture_cache.h): an image the collector spares below the
/// critical memory (CostlyLoad), one it spares below the expected memory because it must be downloaded first, one that
/// overlaps another and does not fit (BadOverlap: deleted without a download), and the rest. An image with several of
/// the properties takes the first of this order.
enum class Class : std::uint8_t { CostlyLoad, NeedsDownload, BadOverlap, Other };
inline constexpr std::size_t ClassCount = 4;

/// Frames since the last use: up to 50 (the collector's own lowest threshold), 51 to 600, above 600.
enum class Age : std::uint8_t { Recent, Middle, Old };
inline constexpr std::size_t AgeCount = 3;
inline constexpr std::uint64_t RecentFrames = 50;
inline constexpr std::uint64_t MiddleFrames = 600;

/// `downloadable` is TextureCache::IsDownloadable. NeedsDownload is "precisa de download e não é BadOverlap", the
/// collector's `must_download`.
[[nodiscard]] constexpr Class Classify(bool costly_load, bool downloadable, bool bad_overlap) {
    if (costly_load) {
        return Class::CostlyLoad;
    }
    if (bad_overlap) {
        return Class::BadOverlap;
    }
    return downloadable ? Class::NeedsDownload : Class::Other;
}

/// An image used after `frame_tick` (a tick ahead of the clock) is as recent as one used now.
[[nodiscard]] constexpr Age AgeOf(std::uint64_t frame_tick, std::uint64_t last_use) {
    const std::uint64_t idle = frame_tick > last_use ? frame_tick - last_use : 0;
    return idle <= RecentFrames ? Age::Recent : idle <= MiddleFrames ? Age::Middle : Age::Old;
}

/// VM-0-D3 (7.10.40): a sample is taken on request. The report asks (request number n, counted from 1); the cache's thread
/// takes it in its next frame and publishes it under that number, with the begin number written before the cells and the
/// end number after them. What the report finds, given the request it made in the previous report (`expected`):
enum class SampleState : std::uint8_t {
    Absent,     ///< No sample was ever published (the first window, or no frame since the first request).
    New,        ///< The sample answers the request of the previous report.
    Reused,     ///< An older sample: no frame took the request since (low FPS, or a stalled cache thread).
    InProgress, ///< The cache's thread is writing one: the cells may mix two samples and are not read.
};

[[nodiscard]] constexpr SampleState Judge(std::uint64_t begin, std::uint64_t end, std::uint64_t expected) {
    if (begin != end) {
        return SampleState::InProgress;
    }
    if (end == 0) {
        return SampleState::Absent;
    }
    return end == expected ? SampleState::New : SampleState::Reused;
}

/// A signed change between two samples of one quantity (the totals are unsigned and may shrink).
[[nodiscard]] constexpr std::int64_t Change(std::uint64_t before, std::uint64_t after) {
    return after >= before ? static_cast<std::int64_t>(after - before) : -static_cast<std::int64_t>(before - after);
}

/// How much of the collector's change the census change explains, in percent (the reading rule of 7.10.40: under 50 and
/// the class hypothesis is inconclusive). Nothing to explain when the collector total did not grow: -1.
[[nodiscard]] constexpr std::int64_t ExplainedPercent(std::int64_t census_change, std::int64_t collector_change) {
    return collector_change > 0 ? census_change * 100 / collector_change : -1;
}

struct Census {
    std::array<std::array<std::uint64_t, AgeCount>, ClassCount> images{};
    std::array<std::array<std::uint64_t, AgeCount>, ClassCount> bytes{};

    constexpr void Add(Class cls, Age age, std::uint64_t size_bytes) {
        ++images[static_cast<std::size_t>(cls)][static_cast<std::size_t>(age)];
        bytes[static_cast<std::size_t>(cls)][static_cast<std::size_t>(age)] += size_bytes;
    }
};

} // namespace VideoCommon::VideoMemoryCensus

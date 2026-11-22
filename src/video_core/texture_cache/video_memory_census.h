// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>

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

/// VM-0-D3 and D4 (7.10.40, 7.10.42): a sample is taken on request. The report asks (request number n, counted from 1);
/// the cache's thread takes it in its next frame and publishes it whole, under that number (SampleBox). What the report
/// finds, given the request it made in the previous report (`expected`) and whether it could read a coherent sample:
enum class SampleState : std::uint8_t {
    Absent,     ///< No sample was ever published (the first window, or no frame since the first request).
    New,        ///< The sample answers the request of the previous report.
    Reused,     ///< An older sample: no frame took the request since (low FPS, or a stalled cache thread).
    InProgress, ///< The sample kept changing while it was read: nothing of it is printed.
};

[[nodiscard]] constexpr SampleState Judge(bool coherent, std::uint64_t request, std::uint64_t expected) {
    if (!coherent) {
        return SampleState::InProgress;
    }
    if (request == 0) {
        return SampleState::Absent;
    }
    return request == expected ? SampleState::New : SampleState::Reused;
}

/// A signed change between two samples of one quantity (the totals are unsigned and may shrink).
[[nodiscard]] constexpr std::int64_t Change(std::uint64_t before, std::uint64_t after) {
    return after >= before ? static_cast<std::int64_t>(after - before) : -static_cast<std::int64_t>(before - after);
}

/// How much of the collector's change the census change explains, in percent (the reading rule of 7.10.40: under 50 and
/// the class hypothesis is inconclusive). There is something to explain only when the collector total grew; the
/// numerator is held at zero when the census shrank (the share explained cannot be negative: the growth is all outside
/// it, and the signed changes are printed beside it). No growth: nothing.
[[nodiscard]] constexpr std::optional<std::int64_t> ExplainedPercent(std::int64_t census_change,
                                                                     std::int64_t collector_change) {
    if (collector_change <= 0) {
        return std::nullopt;
    }
    return (census_change > 0 ? census_change : 0) * 100 / collector_change;
}

/// Ticks from the stamp of a sample to the report's, 0 for a sample published after the report took its stamp.
[[nodiscard]] constexpr std::uint64_t AgeTicks(std::uint64_t report_stamp, std::uint64_t sample_stamp) {
    return report_stamp > sample_stamp ? report_stamp - sample_stamp : 0;
}

/// Everything a sample says, taken in one frame of the cache: the cells (classes by age), the scaled copies apart, the
/// total the collector decides on in that frame (after the superseded target sweep, before its pass) and where it came
/// from, the Stamp of the pass, its length and the number of passes so far.
struct Sample {
    std::uint64_t request{};
    std::uint64_t stamp{};
    std::uint64_t pass_ticks{};
    std::uint64_t passes{};
    std::uint64_t scaled_bytes{};
    std::uint64_t collector_total{};
    bool collector_from_driver{};
    std::array<std::uint64_t, ClassCount * AgeCount> images{};
    std::array<std::uint64_t, ClassCount * AgeCount> bytes{};
};

/// One writer at a time (the cache's thread, under the cache lock) and a reader on another thread, with atomics only:
/// the version is odd while a sample is written, and a reader that saw it change copies again, so a sample that is read
/// has all its fields from one generation.
class SampleBox {
public:
    void Publish(const Sample& sample) {
        BeginPublish();
        EndPublish(sample);
    }

    /// The two halves of Publish, apart so that a test can read between them: the version is odd from Begin to End.
    void BeginPublish() {
        version_.store(version_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
    }

    void EndPublish(const Sample& sample) {
        request_.store(sample.request, std::memory_order_relaxed);
        stamp_.store(sample.stamp, std::memory_order_relaxed);
        pass_ticks_.store(sample.pass_ticks, std::memory_order_relaxed);
        passes_.store(sample.passes, std::memory_order_relaxed);
        scaled_bytes_.store(sample.scaled_bytes, std::memory_order_relaxed);
        collector_total_.store(sample.collector_total, std::memory_order_relaxed);
        collector_from_driver_.store(sample.collector_from_driver, std::memory_order_relaxed);
        for (std::size_t cell = 0; cell < images_.size(); ++cell) {
            images_[cell].store(sample.images[cell], std::memory_order_relaxed);
            bytes_[cell].store(sample.bytes[cell], std::memory_order_relaxed);
        }
        version_.store(version_.load(std::memory_order_relaxed) + 1, std::memory_order_release);
    }

    /// Copies the sample; false when it kept changing for `tries` copies. `between` runs after each copy and before the
    /// check (empty in the report; the tests change the sample there).
    template <typename Between>
    [[nodiscard]] bool Read(Sample& out, Between&& between, int tries = 4) const {
        for (int attempt = 0; attempt < tries; ++attempt) {
            const std::uint64_t before = version_.load(std::memory_order_acquire);
            if ((before & 1) != 0) {
                continue;
            }
            Sample copy;
            copy.request = request_.load(std::memory_order_relaxed);
            copy.stamp = stamp_.load(std::memory_order_relaxed);
            copy.pass_ticks = pass_ticks_.load(std::memory_order_relaxed);
            copy.passes = passes_.load(std::memory_order_relaxed);
            copy.scaled_bytes = scaled_bytes_.load(std::memory_order_relaxed);
            copy.collector_total = collector_total_.load(std::memory_order_relaxed);
            copy.collector_from_driver = collector_from_driver_.load(std::memory_order_relaxed);
            for (std::size_t cell = 0; cell < images_.size(); ++cell) {
                copy.images[cell] = images_[cell].load(std::memory_order_relaxed);
                copy.bytes[cell] = bytes_[cell].load(std::memory_order_relaxed);
            }
            between();
            std::atomic_thread_fence(std::memory_order_acquire);
            if (version_.load(std::memory_order_relaxed) == before) {
                out = copy;
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool Read(Sample& out) const {
        return Read(out, [] {});
    }

    /// A new session: nothing published (no producer or reader runs).
    void Reset() {
        Publish(Sample{});
        version_.store(0, std::memory_order_relaxed);
    }

private:
    std::atomic<std::uint64_t> version_{0};
    std::atomic<std::uint64_t> request_{0}, stamp_{0}, pass_ticks_{0}, passes_{0}, scaled_bytes_{0}, collector_total_{0};
    std::atomic<bool> collector_from_driver_{false};
    std::array<std::atomic<std::uint64_t>, ClassCount * AgeCount> images_{}, bytes_{};
};

struct Census {
    std::array<std::array<std::uint64_t, AgeCount>, ClassCount> images{};
    std::array<std::array<std::uint64_t, AgeCount>, ClassCount> bytes{};

    constexpr void Add(Class cls, Age age, std::uint64_t size_bytes) {
        ++images[static_cast<std::size_t>(cls)][static_cast<std::size_t>(age)];
        bytes[static_cast<std::size_t>(cls)][static_cast<std::size_t>(age)] += size_bytes;
    }
};

} // namespace VideoCommon::VideoMemoryCensus

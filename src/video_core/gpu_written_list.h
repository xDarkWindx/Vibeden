// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/gpu-produced-data-plan.md 15.13 step 5(c) with 15.15 step 3: the words a command list entry in a page the GPU
// wrote is executed with. The version decided in 15.12: the copy taken at submission, with the bytes the GPU wrote
// (by work before the last host-level wait, which the front waited for) taken from memory after the flush. Where the
// GPU wrote is the provenance the back keeps (`gpu_written_words`, 15.15): sticky for the session, never erased by a
// download or a CPU write. An entry without a copy from its submission (resumed after an acquire, deferred) is read
// whole from memory after the flush (15.13 step 6(ii)).
//
// The entry is split by page and each piece translated on its own: the pages of one GPU range need not be contiguous
// in the device space. A page with no translation has no device bytes; its piece keeps the copy (or zero without one).
// Pure: the caller gives the translation, the provenance and the memory reader.

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

#include <boost/container/small_vector.hpp>

#include "video_core/gpu_written_pages.h"

namespace VideoCommon::GpuWrittenList {

/// One piece of an entry inside one page: where it starts in the entry, its device address (nullopt: not mapped), its
/// size in bytes.
struct Chunk {
    std::uint64_t offset{};
    std::optional<std::uint64_t> device;
    std::uint64_t size{};
};

using Chunks = boost::container::small_vector<Chunk, 4>;

inline constexpr std::uint64_t PageSize = 0x1000;

/// Splits [address, address + size) at the page borders and translates each piece with `translate(page_address)`,
/// which answers the device address of the start of that page (or nullopt).
template <typename Translate>
Chunks SplitByPage(std::uint64_t address, std::uint64_t size, Translate&& translate) {
    Chunks chunks;
    std::uint64_t offset = 0;
    while (offset < size) {
        const std::uint64_t at = address + offset;
        const std::uint64_t page = at & ~(PageSize - 1);
        const std::uint64_t piece = (std::min)(size - offset, page + PageSize - at);
        const std::optional<std::uint64_t> base = translate(page);
        chunks.push_back(Chunk{offset, base ? std::optional<std::uint64_t>{*base + (at - page)} : std::nullopt, piece});
        offset += piece;
    }
    return chunks;
}

/// docs/gpu-produced-data-plan.md 15.13 step 3 with 15.25 item 3 and 15.27 (CL-D9): what the bits say of an entry.
struct EntryPages {
    /// A page of the entry has its GPU-written bit: the entry is positive.
    bool written{};
    /// Only when no page is written: the first device page a written binding reaches past its mark. Such an entry is
    /// counted and logged, not consumed. An entry with a written page is not looked at for this (CL-D9).
    std::optional<std::uint64_t> reach_page;
};

/// Classifies [address, + size) page by page; `translate(address)` answers the device address of `address` (nullopt:
/// not mapped). Stops at the first written page.
template <typename Translate>
EntryPages ClassifyEntry(std::uint64_t address, std::uint64_t size, Translate&& translate, const GpuWrittenPages& written,
                         const GpuWrittenPages& reach) {
    EntryPages result;
    const std::uint64_t end = address + size;
    for (std::uint64_t at = address; at < end;) {
        const std::uint64_t page_end = (at & ~(PageSize - 1)) + PageSize;
        const std::uint64_t piece = (std::min)(end, page_end) - at;
        if (const std::optional<std::uint64_t> device = translate(at)) {
            if (written.Any(*device, piece)) {
                return {true, std::nullopt};
            }
            if (!result.reach_page && reach.Any(*device, piece)) {
                result.reach_page = *device & ~(PageSize - 1);
            }
        }
        at += piece;
    }
    return result;
}

/// docs/gpu-produced-data-plan.md 15.25 item 7 (CL-B7): the consumer runs only when the policy asks for it and the
/// renderer has it. A renderer without it makes cut an effective off, said in a warning line, with no cut wait and no
/// registry.
[[nodiscard]] constexpr bool ConsumerOn(bool policy_cut, bool renderer_has_consumer) {
    return policy_cut && renderer_has_consumer;
}

struct Composed {
    /// Bytes taken from memory because the provenance says the GPU wrote them (with a copy from the submission).
    std::uint64_t gpu_bytes{};
    /// Bytes taken from memory because there was no copy from the submission (resumed or deferred entry).
    std::uint64_t memory_bytes{};
};

/// What reading a positive entry did (the buffer cache's ReadGpuWrittenList), for the counters and the log.
struct EntryRead {
    Composed composed;
    /// Pages that became list pages with this entry.
    std::uint32_t new_list_pages{};
    /// Bytes the download before the composition copied back from the GPU (0: no GPU-modified range was still to
    /// download in the entry; 15.51 (a)).
    std::uint64_t downloaded_bytes{};
};

/// What taking the front's snapshot did (15.59, the rasterizer's TakeGpuWrittenListSnapshot), for the counters.
struct SnapshotTaken {
    /// Pages that became list pages with the entry that asked for the snapshot.
    std::uint32_t new_list_pages{};
    /// Bytes the download over every known list page copied back from the GPU.
    std::uint64_t downloaded_bytes{};
};

/// Fills `out` with the entry's bytes. `submitted`: the copy from the submission, the same size as `out`, or empty when
/// there is none. `for_each_gpu_written(device, size, func)` calls `func(start, end)` for every provenance range that
/// cuts [device, device + size), clipped or not (this clips). `read(device, destination, size)` reads memory after the
/// flush.
template <typename ForEachGpuWritten, typename Read>
Composed Compose(std::span<std::uint8_t> out, std::span<const std::uint8_t> submitted, std::span<const Chunk> chunks,
                 ForEachGpuWritten&& for_each_gpu_written, Read&& read) {
    Composed result;
    if (submitted.empty()) {
        // No copy: memory after the flush, the whole entry.
        std::memset(out.data(), 0, out.size());
        for (const Chunk& chunk : chunks) {
            if (chunk.device) {
                read(*chunk.device, out.data() + chunk.offset, chunk.size);
                result.memory_bytes += chunk.size;
            }
        }
        return result;
    }
    std::memcpy(out.data(), submitted.data(), out.size());
    for (const Chunk& chunk : chunks) {
        if (!chunk.device) {
            continue;
        }
        const std::uint64_t begin = *chunk.device;
        const std::uint64_t end = begin + chunk.size;
        for_each_gpu_written(begin, chunk.size, [&](std::uint64_t start, std::uint64_t stop) {
            const std::uint64_t from = (std::max)(start, begin);
            const std::uint64_t to = (std::min)(stop, end);
            if (from >= to) {
                return;
            }
            read(from, out.data() + chunk.offset + (from - begin), to - from);
            result.gpu_bytes += to - from;
        });
    }
    return result;
}

/// docs/gpu-produced-data-plan.md 15.59 (LW-1): the CPU-overwrite generation. Bumped (release) by the buffer cache, under
/// its lock, wherever a CPU write or an invalidation can change bytes the GPU wrote on a known list page (OnCPUWrite's
/// count of 15.13 step 6(iv), a retirement of 15.36, WriteMemory over those words); read by the front (acquire) to know
/// whether its snapshot still holds. Monotonic for the process: a snapshot never outlives its DmaPusher.
[[nodiscard]] inline std::atomic<std::uint64_t>& SessionCpuOverwriteGeneration() {
    static std::atomic<std::uint64_t> generation{0};
    return generation;
}
inline void NoteCpuOverwrite() {
    SessionCpuOverwriteGeneration().fetch_add(1, std::memory_order_release);
}
[[nodiscard]] inline std::uint64_t CpuOverwriteGeneration() {
    return SessionCpuOverwriteGeneration().load(std::memory_order_acquire);
}

/// Why the front uses its snapshot for a positive entry, or takes a new one (15.59 item 4, the counters).
enum class SnapshotReason : std::uint8_t {
    Use,           ///< the snapshot holds: compose from it, no drain, no cache
    First,         ///< no snapshot yet (or it was dropped)
    NewEpoch,      ///< a cut since the snapshot
    CpuGeneration, ///< a CPU write over GPU words of a list page since the snapshot
    PageOutside,   ///< a page of the entry is not one the snapshot covers
};

/// docs/gpu-produced-data-plan.md 15.59 (LW-1): what the front keeps of the GPU-written list pages at one cut. Taken right
/// after a full drain (the buffer cache fills it under its lock); afterwards only the front reads it, with no cache. Holds
/// the cut epoch and the CPU-overwrite generation it was taken at, the list pages it covers (page-aligned runs, sorted and
/// joined) and, inside them, the provenance's ranges (sorted, disjoint) with their bytes from memory after the download.
/// The storage is kept between snapshots (Build clears, it does not free).
class ListSnapshot {
public:
    struct Run {
        std::uint64_t begin{};
        std::uint64_t end{};
    };
    struct Range {
        std::uint64_t begin{};
        std::uint64_t end{};
        std::uint64_t offset{}; ///< where its bytes start in `bytes`
    };
    struct Composed {
        GpuWrittenList::Composed composed;
        /// Bytes `read` asked outside the copied ranges (zero-filled): never expected; the caller reports them.
        std::uint64_t missed_bytes{};
    };

    /// `list_runs(func)` calls func(begin, end) for the list pages (any order; rounded out to pages here).
    /// `for_each_gpu_written(address, size, func)` calls func(start, end) for the provenance that cuts the range (clipped
    /// or not, any order, overlapping or not). `read(address, destination, size)` reads memory after the download.
    template <typename ListRuns, typename ForEachGpuWritten, typename Read>
    void Build(std::uint64_t epoch_, std::uint64_t generation_, ListRuns&& list_runs,
               ForEachGpuWritten&& for_each_gpu_written, Read&& read) {
        Clear();
        list_runs([&](std::uint64_t begin, std::uint64_t end) {
            const std::uint64_t first = begin & ~(PageSize - 1);
            const std::uint64_t last = (end + PageSize - 1) & ~(PageSize - 1);
            if (first < last) {
                runs.push_back(Run{first, last});
            }
        });
        Normalize(runs);
        for (const Run& run : runs) {
            for_each_gpu_written(run.begin, run.end - run.begin, [&](std::uint64_t start, std::uint64_t stop) {
                const std::uint64_t from = (std::max)(start, run.begin);
                const std::uint64_t to = (std::min)(stop, run.end);
                if (from < to) {
                    ranges.push_back(Range{from, to, 0});
                }
            });
        }
        Normalize(ranges);
        std::uint64_t total = 0;
        for (Range& range : ranges) {
            range.offset = total;
            total += range.end - range.begin;
        }
        bytes.resize(static_cast<std::size_t>(total));
        for (const Range& range : ranges) {
            read(range.begin, bytes.data() + range.offset, range.end - range.begin);
        }
        epoch = epoch_;
        generation = generation_;
        valid = true;
    }

    /// Every page of every mapped chunk is a list page of the snapshot.
    [[nodiscard]] bool Covers(std::span<const Chunk> chunks) const {
        for (const Chunk& chunk : chunks) {
            if (!chunk.device || chunk.size == 0) {
                continue;
            }
            const std::uint64_t first = *chunk.device & ~(PageSize - 1);
            const std::uint64_t last = (*chunk.device + chunk.size + PageSize - 1) & ~(PageSize - 1);
            // Runs are joined, so a covered stretch of pages is inside one run.
            const auto it = std::partition_point(runs.begin(), runs.end(),
                                                 [first](const Run& run) { return run.end <= first; });
            if (it == runs.end() || it->begin > first || it->end < last) {
                return false;
            }
        }
        return true;
    }

    /// Whether a positive entry with these chunks may be composed from the snapshot now, or why not.
    [[nodiscard]] SnapshotReason Decide(std::uint64_t epoch_now, std::uint64_t generation_now,
                                        std::span<const Chunk> chunks) const {
        if (!valid) {
            return SnapshotReason::First;
        }
        if (epoch != epoch_now) {
            return SnapshotReason::NewEpoch;
        }
        if (generation != generation_now) {
            return SnapshotReason::CpuGeneration;
        }
        if (!Covers(chunks)) {
            return SnapshotReason::PageOutside;
        }
        return SnapshotReason::Use;
    }

    /// GpuWrittenList::Compose with the snapshot as provenance and memory. `submitted` must not be empty (an entry
    /// without a copy is read from memory after a flush, never from here).
    Composed ComposeFrom(std::span<std::uint8_t> out, std::span<const std::uint8_t> submitted,
                         std::span<const Chunk> chunks) const {
        Composed result;
        result.composed = Compose(
            out, submitted, chunks,
            [this](std::uint64_t address, std::uint64_t size, auto&& func) {
                const std::uint64_t end = address + size;
                auto it = std::partition_point(ranges.begin(), ranges.end(),
                                               [address](const Range& range) { return range.end <= address; });
                for (; it != ranges.end() && it->begin < end; ++it) {
                    func(it->begin, it->end);
                }
            },
            [this, &result](std::uint64_t address, std::uint8_t* destination, std::uint64_t size) {
                const auto it = std::partition_point(ranges.begin(), ranges.end(),
                                                     [address](const Range& range) { return range.end <= address; });
                if (it == ranges.end() || it->begin > address || address + size > it->end) {
                    std::memset(destination, 0, static_cast<std::size_t>(size));
                    result.missed_bytes += size;
                    return;
                }
                std::memcpy(destination, bytes.data() + it->offset + (address - it->begin),
                            static_cast<std::size_t>(size));
            });
        return result;
    }

    /// Drops the content, keeps the storage.
    void Clear() {
        runs.clear();
        ranges.clear();
        bytes.clear();
        valid = false;
    }

    [[nodiscard]] bool Valid() const {
        return valid;
    }
    [[nodiscard]] std::uint64_t Epoch() const {
        return epoch;
    }
    [[nodiscard]] std::uint64_t Generation() const {
        return generation;
    }
    /// Bytes copied into the snapshot (the provenance inside its list pages).
    [[nodiscard]] std::uint64_t CopiedBytes() const {
        return bytes.size();
    }
    [[nodiscard]] std::uint64_t Pages() const {
        std::uint64_t pages = 0;
        for (const Run& run : runs) {
            pages += (run.end - run.begin) / PageSize;
        }
        return pages;
    }
    [[nodiscard]] std::size_t RangeCount() const {
        return ranges.size();
    }
    /// The byte storage kept between snapshots (tests: no reallocation once it is large enough).
    [[nodiscard]] const std::uint8_t* BytesData() const {
        return bytes.data();
    }

private:
    /// Sorts by begin and joins overlapping or touching pieces; nothing to do on input already sorted and apart.
    template <typename Piece>
    static void Normalize(std::vector<Piece>& pieces) {
        bool ordered = true;
        for (std::size_t i = 1; i < pieces.size(); ++i) {
            if (pieces[i].begin <= pieces[i - 1].end) {
                ordered = false;
                break;
            }
        }
        if (ordered) {
            return;
        }
        std::sort(pieces.begin(), pieces.end(), [](const Piece& a, const Piece& b) { return a.begin < b.begin; });
        std::size_t kept = 0;
        for (std::size_t i = 1; i < pieces.size(); ++i) {
            if (pieces[i].begin <= pieces[kept].end) {
                pieces[kept].end = (std::max)(pieces[kept].end, pieces[i].end);
            } else {
                pieces[++kept] = pieces[i];
            }
        }
        pieces.resize(kept + 1);
    }

    std::vector<Run> runs;
    std::vector<Range> ranges;
    std::vector<std::uint8_t> bytes;
    std::uint64_t epoch{};
    std::uint64_t generation{};
    bool valid{};
};

/// docs/gpu-produced-data-plan.md 15.61 (LW-1b, gpu_list_reads=auto): which way the front reads the positive entries of
/// one cut epoch, the snapshot (cut) or the read per entry (entry), by the measured cost per entry of each. Pure: the
/// caller measures the ticks (no clock here) and says which epoch (the cut epoch of the split) they belong to.
///
/// Per mode it keeps an exponential moving average, alpha = 1/8 (a double; one sample moves it by an eighth of the
/// distance), of the cost per entry of an epoch: the ticks the front spent on the positive entries of that epoch in that
/// mode, divided by their number. An epoch with no entry is not a sample. The mode is decided at the first positive
/// entry of an epoch and stays for the whole epoch (the snapshot is per epoch; changing the mode in the middle would make
/// one epoch pay for both). Rule: start in Snapshot; a mode never measured is tried next (a probe); then the cheaper
/// average wins (a tie keeps Snapshot); every `ProbeEpochs()` measured epochs of the preferred mode (64 times the ratio of the dearer average to the
/// cheaper, clamped to 1..16: a probe of a much dearer mode is a visible spike, so it comes the less often), one epoch uses the
/// other mode so its average does not go stale (a probe).
class ReadModeChooser {
public:
    enum class Mode : std::uint8_t { Snapshot = 0, Entry = 1 };
    static constexpr std::uint32_t ProbeInterval = 64;
    static constexpr double MaxProbeScale = 16.0;
    static constexpr double Alpha = 1.0 / 8.0;

    struct Counters {
        std::uint64_t epochs[2]{}; ///< epochs decided, by Mode
        std::uint64_t probes{};    ///< epochs in the non-preferred mode (refresh or first measure)
        std::uint64_t switches{};  ///< changes of the preferred mode
    };

    /// The mode for `epoch`, decided at its first call; the same answer for the rest of the epoch.
    [[nodiscard]] Mode ModeFor(std::uint64_t epoch) {
        if (open && epoch == current_epoch) {
            return current_mode;
        }
        Fold();
        open = true;
        current_epoch = epoch;
        probing = false;
        if (!measured[0]) {
            current_mode = Mode::Snapshot;
        } else if (!measured[1]) {
            current_mode = Mode::Entry;
            probing = true;
        } else {
            const Mode best = average[1] < average[0] ? Mode::Entry : Mode::Snapshot;
            if (best != preferred) {
                preferred = best;
                ++counters.switches;
            }
            current_mode = best;
            if (static_cast<double>(since_probe) >= ProbeEpochs()) {
                current_mode = best == Mode::Snapshot ? Mode::Entry : Mode::Snapshot;
                probing = true;
            }
        }
        if (probing) {
            ++counters.probes;
            since_probe = 0;
        }
        ++counters.epochs[static_cast<std::size_t>(current_mode)];
        return current_mode;
    }

    /// One positive entry of `epoch` cost `ticks` in the mode ModeFor gave for it.
    void Note(std::uint64_t epoch, std::uint64_t ticks) {
        (void)ModeFor(epoch);
        epoch_ticks += ticks;
        ++epoch_entries;
    }

    [[nodiscard]] bool Measured(Mode mode) const { return measured[static_cast<std::size_t>(mode)]; }
    /// Average ticks per entry of the mode (0 until measured).
    [[nodiscard]] double Average(Mode mode) const { return average[static_cast<std::size_t>(mode)]; }
    [[nodiscard]] const Counters& GetCounters() const { return counters; }
    [[nodiscard]] Mode Preferred() const { return preferred; }
    /// Measured epochs of the preferred mode between two probes: ProbeInterval x clamp(dearer / cheaper, 1, 16).
    [[nodiscard]] double ProbeEpochs() const {
        const double cheap = (std::min)(average[0], average[1]);
        const double dear = (std::max)(average[0], average[1]);
        const double ratio = cheap > 0.0 ? dear / cheap : (dear > 0.0 ? MaxProbeScale : 1.0);
        return ProbeInterval * (std::clamp)(ratio, 1.0, MaxProbeScale);
    }

private:
    /// Closes the open epoch: a sample for its mode if it had entries; a probe does not count toward the next probe.
    void Fold() {
        if (open && epoch_entries != 0) {
            const std::size_t index = static_cast<std::size_t>(current_mode);
            const double sample = static_cast<double>(epoch_ticks) / static_cast<double>(epoch_entries);
            average[index] = measured[index] ? average[index] + (sample - average[index]) * Alpha : sample;
            measured[index] = true;
            if (!probing) {
                ++since_probe;
            }
        }
        epoch_ticks = 0;
        epoch_entries = 0;
    }

    Counters counters;
    double average[2]{};
    bool measured[2]{};
    Mode preferred{Mode::Snapshot};
    Mode current_mode{Mode::Snapshot};
    std::uint64_t current_epoch{};
    std::uint64_t epoch_ticks{};
    std::uint64_t epoch_entries{};
    std::uint32_t since_probe{};
    bool open{};
    bool probing{};
};

} // namespace VideoCommon::GpuWrittenList

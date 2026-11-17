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
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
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

/// docs/gpu-produced-data-plan.md 15.66 (LW-B1): the guest memory layer notifies a CPU write BEFORE its store, so the
/// bump at the notice (OnCPUWrite) can precede a snapshot that still copies the old bytes (a partial word keeps its
/// provenance) under the new generation. The notice marks the write in flight on its own thread; the memory layer
/// completes it right after the store with a second bump (release, after the store), so a snapshot taken between the
/// two no longer matches once the store is visible, and a snapshot that reads the second bump (acquire) sees the store.
/// Per thread: OnCPUWrite runs synchronously on the writing thread. Not in flight: one thread-local read.
[[nodiscard]] inline bool& CpuOverwriteInFlight() noexcept {
    thread_local bool in_flight = false;
    return in_flight;
}
/// The bump at the notice of a guest CPU write whose store follows on this thread (BufferCache::OnCPUWrite).
inline void NoteCpuOverwriteNotice() {
    NoteCpuOverwrite();
    CpuOverwriteInFlight() = true;
}
/// After the store of a guest CPU write on a rasterizer page (core/memory.cpp): the second bump, only when the notice
/// on this thread bumped. Also safe with no store (a cache operation, a failed exclusive store): one more bump.
inline void CompleteCpuOverwrite() {
    bool& in_flight = CpuOverwriteInFlight();
    if (in_flight) [[unlikely]] {
        in_flight = false;
        NoteCpuOverwrite();
    }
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

/// docs/gpu-produced-data-plan.md 15.65 (LW-1c, gpu_list_reads=auto): per cut epoch, whether a positive entry the held
/// snapshot cannot serve is read by the entry path (rent: cost E per entry) or by taking the snapshot (buy: cost S, after
/// which each entry of the epoch costs C to compose). Pure and deterministic: the caller measures the ticks (no clock
/// here) and says which cut epoch an entry belongs to.
///
/// Costs are exponential moving averages, alpha 1/8, the first sample taken as is; n_hat, the positive entries per epoch,
/// alpha 1/4, over the epochs that had at least one. Break-even b = S / (E - C) entries, at least 1; never buying when
/// E <= C; 8 while S or E is unknown. At the first entry of an epoch (Open) the plan is made: buy at the first entry when
/// n_hat >= b, otherwise rent, and buy at the entry where the entries rented in this epoch reach floor(b) (rented to that
/// point, the epoch costs at most twice the better fixed choice for it). Once bought, the epoch stays bought: an entry the
/// snapshot can no longer serve (a page outside it, the CPU generation) is a new buy (a retake). Refresh: every
/// RefreshRentEvery-th epoch with an entry, a plan to buy at the first entry rents first up to b (E is measured again);
/// every RefreshBuyEvery-th, a plan to only rent buys at the first entry (S is measured again).
class ListReadDecider {
public:
    enum class Decision : std::uint8_t { Rent, Buy };
    static constexpr double CostAlpha = 1.0 / 8.0;
    static constexpr double EntriesAlpha = 1.0 / 4.0;
    static constexpr double BootstrapBreakEven = 8.0;
    static constexpr std::uint64_t RefreshRentEvery = 256;
    static constexpr std::uint64_t RefreshBuyEvery = 512;

    struct Counters {
        std::uint64_t bought_first{};   ///< closed epochs that bought at their first entry
        std::uint64_t bought_mid{};     ///< ... that rented first and bought later
        std::uint64_t rented_only{};    ///< ... that never bought
        std::uint64_t refreshes{};      ///< epochs whose plan a refresh turned around
        std::uint64_t retakes{};        ///< buys after the epoch's first (the snapshot could not serve an entry)
        std::uint64_t regime_changes{}; ///< predictions going from buying at the first entry to renting or back
    };

    /// Asked for a positive entry of `epoch` that the held snapshot cannot serve. A new epoch closes the open one.
    [[nodiscard]] Decision AtEntry(std::uint64_t epoch) {
        if (!open || epoch != current_epoch) {
            Open(epoch);
        }
        if (bought) {
            return Decision::Buy;
        }
        if (plan_buy_first && entries == 0) {
            return Decision::Buy;
        }
        const double b = BreakEven();
        return static_cast<double>(rented) >= std::floor(b) ? Decision::Buy : Decision::Rent;
    }

    /// The entry AtEntry answered Rent for was read by the entry path in `ticks`.
    void NoteRent(std::uint64_t ticks) {
        Sample(e_cost, e_known, ticks);
        ++rented;
        ++entries;
    }
    /// The entry AtEntry answered Buy for took the snapshot and was composed from it in `ticks`.
    void NoteBuy(std::uint64_t ticks) {
        Sample(s_cost, s_known, ticks);
        if (bought) {
            ++counters.retakes;
        } else {
            bought = true;
            bought_first = entries == 0;
        }
        ++entries;
    }
    /// An entry of the open epoch was composed from the held snapshot in `ticks`.
    void NoteCompose(std::uint64_t ticks) {
        Sample(c_cost, c_known, ticks);
        ++entries;
    }

    /// b in entries: S / (E - C), at least 1; infinity (never buy) when E <= C; the bootstrap 8 while S or E is unknown.
    [[nodiscard]] double BreakEven() const {
        if (!s_known || !e_known) {
            return BootstrapBreakEven;
        }
        const double margin = e_cost - (c_known ? c_cost : 0.0);
        if (margin <= 0.0) {
            return std::numeric_limits<double>::infinity();
        }
        return (std::max)(1.0, s_cost / margin);
    }
    [[nodiscard]] bool Known() const { return s_known && e_known; }
    [[nodiscard]] bool ComposeKnown() const { return c_known; }
    [[nodiscard]] double SnapshotCost() const { return s_cost; }
    [[nodiscard]] double EntryCost() const { return e_cost; }
    [[nodiscard]] double ComposeCost() const { return c_cost; }
    [[nodiscard]] double EntriesPerEpoch() const { return n_hat; }
    /// Entries of the open epoch noted so far (rented, bought and composed).
    [[nodiscard]] std::uint64_t EntriesThisEpoch() const { return entries; }
    /// The plan of the open epoch: buy at its first entry; whether a refresh made it; the prediction without refresh.
    [[nodiscard]] bool PlanBuyFirst() const { return plan_buy_first; }
    [[nodiscard]] bool Refreshing() const { return refreshing; }
    [[nodiscard]] bool PredictsBuyFirst() const { return predicted_buy_first; }
    [[nodiscard]] const Counters& GetCounters() const { return counters; }

private:
    static void Sample(double& average, bool& known, std::uint64_t ticks) {
        const double sample = static_cast<double>(ticks);
        average = known ? average + (sample - average) * CostAlpha : sample;
        known = true;
    }

    /// Closes the open epoch (an epoch with no entry noted is neither a sample nor counted) and plans `epoch`.
    void Open(std::uint64_t epoch) {
        if (open && entries != 0) {
            const double sample = static_cast<double>(entries);
            n_hat = n_known ? n_hat + (sample - n_hat) * EntriesAlpha : sample;
            n_known = true;
            if (!bought) {
                ++counters.rented_only;
            } else if (bought_first) {
                ++counters.bought_first;
            } else {
                ++counters.bought_mid;
            }
        }
        open = true;
        current_epoch = epoch;
        entries = 0;
        rented = 0;
        bought = false;
        bought_first = false;
        ++epochs_planned;
        const bool predicted = Known() && n_known && n_hat >= BreakEven();
        if (predicted != predicted_buy_first) {
            ++counters.regime_changes;
        }
        predicted_buy_first = predicted;
        plan_buy_first = predicted;
        refreshing = false;
        if (predicted && epochs_planned % RefreshRentEvery == 0) {
            plan_buy_first = false;
            refreshing = true;
        } else if (!predicted && epochs_planned % RefreshBuyEvery == 0) {
            plan_buy_first = true;
            refreshing = true;
        }
        if (refreshing) {
            ++counters.refreshes;
        }
    }

    Counters counters;
    double s_cost{};
    double e_cost{};
    double c_cost{};
    double n_hat{};
    bool s_known{};
    bool e_known{};
    bool c_known{};
    bool n_known{};
    std::uint64_t current_epoch{};
    std::uint64_t epochs_planned{};
    std::uint64_t entries{};
    std::uint64_t rented{};
    bool open{};
    bool bought{};
    bool bought_first{};
    bool plan_buy_first{};
    bool predicted_buy_first{};
    bool refreshing{};
};

} // namespace VideoCommon::GpuWrittenList

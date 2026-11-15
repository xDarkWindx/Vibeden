// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "video_core/draw_path_stats.h"

// docs/draw-path-plan.md 14.1 (MD-0), statistics only: how many of the memory reads a native macro makes on the split's
// front could skip the drain, under each rule, counted without changing any read (every read still drains). Pure
// (integers, vectors and atomics; no engine, no ring, no Vulkan, no log): the caller hands in positions of the ring
// (GpuSplit::CommandCapturePosition(), read after the entry it describes was committed, so that "after the snapshot" is
// "position greater than the snapshot's") and the tests run THE class and THE line the emulator logs
// (src/tests/video_core/macro_read_sim.cpp, built by tools/frame-stats-harness).
//
// Threads: the simulation is the split front's own (plain integers; the front reads and notes, nothing else touches it).
// What it counted goes to relaxed atomics at the end of each macro (Publish), as DrawPathStats::MacroCounters does, and
// the report takes them. Addresses are in the GPU address space of the channel; the simulation does not resolve aliases
// (two mappings of the same memory are two different words for it) and does not tell channels apart.
namespace VideoCommon::MacroReadSim {

/// The first reason that holds, in this order (14.1). The last two are the ones that could skip the drain.
enum class Reason : std::size_t {
    NoSnapshot,  ///< a page read has no snapshot (never read, or its cell was taken by another page)
    Unranged,    ///< something wrote guest memory since the snapshot and the front does not know where
    Dispatch,    ///< a compute dispatch since the snapshot (its writes are known to the back only)
    Collision,   ///< a word's cell in the noted-write table holds another word, newer than the snapshot: unknown
    Written,     ///< a noted write on the words read that is not an upload covering all of them (a report, or part)
    Forwardable, ///< every word was written by an upload since the snapshot: the value is the upload's own
    Hit,         ///< nothing sent since the snapshot can change the bytes read
    Count,
};
inline constexpr std::size_t ReasonCount = static_cast<std::size_t>(Reason::Count);

enum class WriteKind : std::uint8_t { None, Upload, Report };

/// What one window counted (plain integers on the front; the published form is MacroReadCounters).
struct Totals {
    std::uint64_t reads{};
    std::uint64_t words{};
    std::array<std::uint64_t, ReasonCount> reasons{};
    /// Hits and forwardable reads by what was sent since the snapshot: index = draw * 2 + deferred (a draw sent since;
    /// an unclassified deferred call since).
    std::array<std::uint64_t, 4> hit_by{};
    std::array<std::uint64_t, 4> forwardable_by{};
    std::uint64_t uploads{}; ///< words of upload noted
    std::uint64_t reports{}; ///< reports noted
    std::uint64_t snapshots_replaced{}; ///< a snapshot cell taken by another page
    std::uint64_t pages{};  ///< gauge: pages with a snapshot
};

class Simulation {
public:
    /// Both sizes are powers of two. The defaults: 1 MiB-ish of noted words and 64K pages.
    explicit Simulation(std::size_t write_cells = std::size_t{1} << 16, std::size_t page_cells = std::size_t{1} << 14)
        : writes(write_cells), pages(page_cells), write_mask{write_cells - 1}, page_mask{page_cells - 1} {}

    /// One 4-byte word of upload at `address` (a const_buffer.buffer write, address before the offset moved).
    void NoteUpload(std::uint64_t address, std::uint64_t position) {
        Note(address >> 2, WriteKind::Upload, position);
        ++totals.uploads;
    }
    /// A report: the 16 bytes at `address`.
    void NoteReport(std::uint64_t address, std::uint64_t position) {
        for (std::uint64_t key = address >> 2; key <= (address + 15) >> 2; ++key) {
            Note(key, WriteKind::Report, position);
        }
        ++totals.reports;
    }
    void NoteDraw(std::uint64_t position) {
        last_draw = position;
    }
    void NoteDispatch(std::uint64_t position) {
        last_dispatch = position;
    }
    void NoteUnranged(std::uint64_t position) {
        last_unranged = position;
    }
    void NoteDeferred(std::uint64_t position) {
        last_deferred = position;
    }

    /// A macro memory read of `words` 4-byte words at `address`, `position` being the ring's write position now.
    Reason OnRead(std::uint64_t address, std::uint64_t word_count, std::uint64_t position) {
        ++totals.reads;
        totals.words += word_count;
        std::uint64_t oldest = position;
        Reason reason = Classify(address, word_count, oldest);
        const std::size_t since = (last_draw > oldest ? 2 : 0) + (last_deferred > oldest ? 1 : 0);
        if (reason == Reason::Hit) {
            ++totals.hit_by[since];
        } else if (reason == Reason::Forwardable) {
            ++totals.forwardable_by[since];
        } else if (word_count != 0) {
            Snapshot(address, word_count, position);
        }
        ++totals.reasons[static_cast<std::size_t>(reason)];
        return reason;
    }

    /// The window's counts, and starts again (snapshots and noted writes stay).
    [[nodiscard]] Totals Take() {
        totals.pages = used;
        return std::exchange(totals, Totals{});
    }
    /// A new ring (the split restarted): positions begin again, so nothing noted before means anything.
    void Reset() {
        std::fill(writes.begin(), writes.end(), WriteCell{});
        std::fill(pages.begin(), pages.end(), PageCell{});
        used = 0;
        last_draw = last_dispatch = last_unranged = last_deferred = 0;
        totals = Totals{};
    }

private:
    struct WriteCell {
        std::uint64_t key{};
        std::uint64_t position{};
        WriteKind kind{WriteKind::None};
    };
    struct PageCell {
        std::uint64_t page{};
        std::uint64_t position{};
        bool taken{};
    };

    void Note(std::uint64_t key, WriteKind kind, std::uint64_t position) {
        writes[key & write_mask] = {key, position, kind};
    }

    [[nodiscard]] const PageCell* Find(std::uint64_t page) const {
        const PageCell& cell = pages[page & page_mask];
        return cell.taken && cell.page == page ? &cell : nullptr;
    }

    /// `oldest` comes in as the position now and leaves as the oldest snapshot among the pages read.
    Reason Classify(std::uint64_t address, std::uint64_t word_count, std::uint64_t& oldest) const {
        if (word_count == 0) {
            return Reason::Hit; // nothing is read: no rule could ask for a drain
        }
        const std::uint64_t first_page = address >> 12;
        const std::uint64_t last_page = (address + word_count * 4 - 1) >> 12;
        std::uint64_t snapshot_oldest = ~std::uint64_t{0};
        for (std::uint64_t page = first_page; page <= last_page; ++page) {
            const PageCell* cell = Find(page);
            if (cell == nullptr) {
                return Reason::NoSnapshot;
            }
            snapshot_oldest = (std::min)(snapshot_oldest, cell->position);
        }
        oldest = snapshot_oldest;
        if (last_unranged > oldest) {
            return Reason::Unranged;
        }
        if (last_dispatch > oldest) {
            return Reason::Dispatch;
        }
        if ((address & 3) != 0) {
            return Reason::Collision; // words are keyed by address / 4: an unaligned read is unknown
        }
        std::uint64_t uploaded = 0;
        bool reported = false;
        bool collided = false;
        for (std::uint64_t index = 0; index < word_count; ++index) {
            const std::uint64_t key = (address >> 2) + index;
            const WriteCell& cell = writes[key & write_mask];
            const std::uint64_t snapshot = Find((key << 2) >> 12)->position;
            if (cell.kind == WriteKind::None || cell.position <= snapshot) {
                continue;
            }
            if (cell.key != key) {
                collided = true;
            } else if (cell.kind == WriteKind::Upload) {
                ++uploaded;
            } else {
                reported = true;
            }
        }
        if (collided) {
            return Reason::Collision;
        }
        if (reported || (uploaded != 0 && uploaded != word_count)) {
            return Reason::Written;
        }
        return uploaded == word_count ? Reason::Forwardable : Reason::Hit;
    }

    void Snapshot(std::uint64_t address, std::uint64_t word_count, std::uint64_t position) {
        const std::uint64_t first_page = address >> 12;
        const std::uint64_t last_page = (address + word_count * 4 - 1) >> 12;
        for (std::uint64_t page = first_page; page <= last_page; ++page) {
            PageCell& cell = pages[page & page_mask];
            if (!cell.taken) {
                ++used;
            } else if (cell.page != page) {
                ++totals.snapshots_replaced;
            }
            cell = {page, position, true};
        }
    }

    std::vector<WriteCell> writes;
    std::vector<PageCell> pages;
    std::size_t write_mask;
    std::size_t page_mask;
    std::uint64_t used{};
    std::uint64_t last_draw{}, last_dispatch{}, last_unranged{}, last_deferred{};
    Totals totals{};
};

/// The published form of Totals: relaxed atomics, written by the front at the end of each macro and taken by the report.
struct Counters {
    std::atomic<std::uint64_t> reads{}, words{};
    std::array<std::atomic<std::uint64_t>, ReasonCount> reasons{};
    std::array<std::atomic<std::uint64_t>, 4> hit_by{}, forwardable_by{};
    std::atomic<std::uint64_t> uploads{}, reports{}, snapshots_replaced{};
    std::atomic<std::uint64_t> pages{}; ///< gauge
};

inline void Publish(Simulation& simulation, Counters& counters) {
    const Totals t = simulation.Take();
    using DrawPathStats::Detail::Add;
    Add(counters.reads, t.reads);
    Add(counters.words, t.words);
    for (std::size_t reason = 0; reason < ReasonCount; ++reason) {
        Add(counters.reasons[reason], t.reasons[reason]);
    }
    for (std::size_t since = 0; since < 4; ++since) {
        Add(counters.hit_by[since], t.hit_by[since]);
        Add(counters.forwardable_by[since], t.forwardable_by[since]);
    }
    Add(counters.uploads, t.uploads);
    Add(counters.reports, t.reports);
    Add(counters.snapshots_replaced, t.snapshots_replaced);
    counters.pages.store(t.pages, std::memory_order_relaxed);
}

[[nodiscard]] inline Totals TakeCounters(Counters& counters) {
    using DrawPathStats::Detail::Take;
    Totals t;
    t.reads = Take(counters.reads);
    t.words = Take(counters.words);
    for (std::size_t reason = 0; reason < ReasonCount; ++reason) {
        t.reasons[reason] = Take(counters.reasons[reason]);
    }
    for (std::size_t since = 0; since < 4; ++since) {
        t.hit_by[since] = Take(counters.hit_by[since]);
        t.forwardable_by[since] = Take(counters.forwardable_by[since]);
    }
    t.uploads = Take(counters.uploads);
    t.reports = Take(counters.reports);
    t.snapshots_replaced = Take(counters.snapshots_replaced);
    t.pages = counters.pages.load(std::memory_order_relaxed);
    return t;
}

/// The line of 14.1 (full level, group engine). `seconds` is the window's length.
[[nodiscard]] inline std::string FormatMacroReads(const Totals& t, double seconds) {
    using DrawPathStats::Fixed;
    namespace Detail = DrawPathStats::Detail;
    const auto rate = [&](std::uint64_t value) { return Fixed(Detail::PerSecond(value, seconds), 0) + "/s"; };
    const auto reason = [&](Reason r) { return rate(t.reasons[static_cast<std::size_t>(r)]); };
    const auto combos = [&](const std::array<std::uint64_t, 4>& by) {
        return "draw+deferred " + rate(by[3]) + ", draw only " + rate(by[2]) + ", deferred only " + rate(by[1]) +
               ", neither " + rate(by[0]);
    };
    std::string line = "Macro memory read simulation (MD-0, draw-path-plan 14.1; every read still drains): reads ";
    line += rate(t.reads) + ", " + Fixed(Detail::Ratio(t.words, t.reads), 1) + " words each; pages with a snapshot ";
    line += std::to_string(t.pages) + " (" + std::to_string(t.snapshots_replaced) + " replaced by another page); ";
    line += "first reason that holds, per s: no snapshot " + reason(Reason::NoSnapshot);
    line += ", unranged writer since " + reason(Reason::Unranged);
    line += ", compute dispatch since " + reason(Reason::Dispatch);
    line += ", table collision " + reason(Reason::Collision);
    line += ", noted write that is not an upload over all the words " + reason(Reason::Written);
    line += ", forwardable " + reason(Reason::Forwardable) + ", hit " + reason(Reason::Hit);
    line += "; hits by what was sent since the snapshot: " + combos(t.hit_by);
    line += "; forwardable: " + combos(t.forwardable_by);
    line += "; noted per s: upload words " + rate(t.uploads) + ", reports " + rate(t.reports);
    return line;
}

} // namespace VideoCommon::MacroReadSim

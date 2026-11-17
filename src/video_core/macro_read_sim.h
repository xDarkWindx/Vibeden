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
    /// A page's snapshot was taken through another address space, i.e. another channel's memory manager (the mechanism
    /// only; the simulation has one space). Not the map generation any more (14.4): a remap changes which device page a
    /// GPU page names, never what a device page holds. Decided with the no-snapshot test, before the others; listed last
    /// (and still called Generation) so the order of the line's columns does not move.
    Generation,
    /// MD only (MacroReadMd::GuardGpuWrittenPages, docs/draw-path-plan.md 28, MD-B1): the snapshot rules would answer,
    /// but a page read has its bit set in the session's GPU-written pages (a buffer the GPU wrote through a binding: a
    /// draw's storage or texture buffer, transform feedback, a dispatch, a copy). Tested after every reason above, so
    /// those keep their meaning; listed after them for the same reason.
    GpuWrittenPage,
    /// MD only: the snapshot rules would answer, but the GPU-written page bits are not fed (gpu_written_lists other than
    /// cut), so a clean bit says nothing: every such read takes the drained path.
    GpuWrittenUnfed,
    Count,
};
inline constexpr std::size_t ReasonCount = static_cast<std::size_t>(Reason::Count);

enum class WriteKind : std::uint8_t { None, Upload, Report };

/// docs/draw-path-plan.md 27 (C-3): whether a noted write to one word may still be queued for the back (Tracker::QueuedAt).
enum class QueuedWrite : std::uint8_t {
    None,  ///< every write noted to the word ran: its cell is empty or its position is at or below the consumed one
    Exact, ///< a write noted to this very word is above the consumed position
    Maybe, ///< the word's cell holds another word above the consumed position: a write to ours may hide under it
};

/// Statistics only (docs/draw-path-plan.md 14.3, the miss reason "unranged writer or host wait since"): which note dropped
/// the snapshots. Kept by the Tracker only when its owner asks (Mechanism with statistics on); Untagged is the default of a
/// note that names none (the MD-0 simulation, tests), so a production caller left untagged shows in the line.
enum class Source : std::uint8_t {
    HostWaitIdle,    ///< the puller's WaitForIdle
    HostWait3DIdle,  ///< the 3D engine's wait_for_idle
    HostWaitListCut, ///< a command list entry with the sync bit (GpuSplit::NoteListCut)
    Engine2D,        ///< an entry to the 2D engine (NoteEngineEntry)
    EngineDma,       ///< an entry to the DMA engine
    EngineOther,     ///< an entry to another engine (inline to memory, or one the front does not know)
    Defer,           ///< GpuSplit::DeferUnranged
    Unnoted3D,       ///< GpuSplit::NoteUnnoted3DEntry
    Inline3D,        ///< the 3D launch_dma / inline_data
    Untranslatable,  ///< an upload or write that is unaligned or does not translate
    Untagged,
    Count,
};
inline constexpr std::size_t SourceCount = static_cast<std::size_t>(Source::Count);

/// What dropped the snapshots of a read missed as Unranged (Tracker::InvalidatedBy).
struct Invalidation {
    Source source{Source::Untagged}; ///< the latest host wait newer than a snapshot's epoch, else the latest unranged note
    bool both{};                     ///< a host wait AND an unranged note newer than the snapshots
    bool complete{};                 ///< every page read has a snapshot of this address space (a stale one may be used)
};

/// Statistics only (Tracker::ClassifyRelaxed): a read's snapshots with every host wait, unranged note and dispatch
/// ignored.
struct Relaxed {
    bool complete{};       ///< every page read has a snapshot of the read's address space
    std::uint64_t oldest{}; ///< the oldest of those snapshots (complete only)
    Reason reason{};       ///< the noted-write rules alone: Collision, Written, Forwardable or Hit (complete only)
};

/// Statistics only (docs/draw-path-plan.md 14.3, the MD what-if): the first thing that would still refuse a read's
/// snapshots under a relaxed rule set, in which host waits, the unranged notes of the compute macro's flushes
/// (Source::Defer) and the compute entries that are not launches drop nothing. In the order they are tested.
enum class Blocker : std::uint8_t {
    Written,       ///< the noted-write rules refuse: a noted write that is not an upload over all the words, a collision
    UnrangedOther, ///< an unranged note of another source than Defer, newer than the oldest snapshot
    Upload,        ///< a compute inline upload (exec or data) newer than the oldest snapshot
    LaunchQueued,  ///< a compute launch newer than the oldest snapshot, not yet run by the back
    LaunchRan,     ///< a compute launch newer than the oldest snapshot, already run by the back
    None,          ///< nothing: answerable under the relaxed rules
    Count,
};
inline constexpr std::size_t BlockerCount = static_cast<std::size_t>(Blocker::Count);

/// The positions the relaxed rules look at (0: none since the last reset), kept by the MD mechanism while it publishes.
struct RelaxedNotes {
    std::uint64_t unranged_other{}; ///< the last unranged note whose source is not Defer
    std::uint64_t upload{};         ///< the last compute entry of class UploadData
    std::uint64_t launch{};         ///< the last compute entry of class Launch
};

/// The first blocker of a read whose snapshots are all there (`relaxed.complete`), `consumed` being the position the back
/// has run up to (GpuSplit::ConsumedNow) when the read is decided.
[[nodiscard]] inline Blocker FirstBlocker(const Relaxed& relaxed, const RelaxedNotes& notes, std::uint64_t consumed) {
    if (relaxed.reason == Reason::Collision || relaxed.reason == Reason::Written) {
        return Blocker::Written;
    }
    if (notes.unranged_other > relaxed.oldest) {
        return Blocker::UnrangedOther;
    }
    if (notes.upload > relaxed.oldest) {
        return Blocker::Upload;
    }
    if (notes.launch > relaxed.oldest) {
        // The newest launch since: once it ran, every older one ran too.
        return notes.launch > consumed ? Blocker::LaunchQueued : Blocker::LaunchRan;
    }
    return Blocker::None;
}

/// `words` 4-byte words at `address` (in the address space of the caller: GPU addresses for the simulation, device
/// addresses for the MD mechanism of macro_read_md.h).
struct Segment {
    std::uint64_t address{};
    std::uint64_t words{};
};

/// The noted writes (with the value of an upload), the page snapshots and the classification, shared by the MD-0
/// statistics simulation and the MD mechanism (docs/draw-path-plan.md 14.3): one body, so the two cannot disagree on a
/// reason. Plain integers and vectors; one thread (the front).
class Tracker {
public:
    explicit Tracker(std::size_t write_cells, std::size_t page_cells)
        : writes(write_cells), pages(page_cells), write_mask{write_cells - 1}, page_mask{page_cells - 1} {}

    /// One 4-byte word of upload at `address` (a multiple of 4), with its value.
    void NoteUpload(std::uint64_t address, std::uint32_t value, std::uint64_t position) {
        Note(address >> 2, WriteKind::Upload, position, value);
    }
    /// A write of `bytes` bytes at `address` whose value the front does not know (a report, a semaphore): every word it
    /// touches is written, none can be forwarded.
    void NoteWrite(std::uint64_t address, std::uint64_t bytes, std::uint64_t position) {
        for (std::uint64_t key = address >> 2; key <= (address + bytes - 1) >> 2; ++key) {
            Note(key, WriteKind::Report, position, 0);
        }
    }
    void NoteDispatch(std::uint64_t position) {
        last_dispatch = position;
    }
    void NoteUnranged(std::uint64_t position) {
        last_unranged = position;
    }
    /// A host-level wait (the 3D wait_for_idle, the puller's WaitForIdle, a command list entry with the sync bit): a
    /// point in the order of events, not an entry, so it has no ring position that could tell it from a snapshot taken
    /// at the same position just before it. Every snapshot taken before it is dropped (the writes of the GPU the wait
    /// makes visible are not followed).
    void NoteHostWait() {
        ++host_epoch;
    }
    /// Statistics only: the source of the unranged note or host wait just noted (call right after it).
    void NoteUnrangedSource(Source source) {
        last_unranged_source = source;
    }
    void NoteHostWaitSource(Source source) {
        last_host_source = source;
    }

    /// Statistics only, for a read Classify called Unranged: which note dropped its snapshots. A host wait newer than a
    /// page's epoch wins over an unranged note newer than the oldest snapshot; with both, `both`. Pages without a snapshot
    /// of `space` are skipped (they leave `complete` false).
    [[nodiscard]] Invalidation InvalidatedBy(const std::vector<Segment>& segments, std::uint64_t space) const {
        Invalidation result{Source::Untagged, false, true};
        bool host = false;
        std::uint64_t oldest = ~std::uint64_t{0};
        for (const Segment& segment : segments) {
            if (segment.words == 0) {
                continue;
            }
            const std::uint64_t last_page = (segment.address + segment.words * 4 - 1) >> 12;
            for (std::uint64_t page = segment.address >> 12; page <= last_page; ++page) {
                const PageCell* cell = Find(page);
                if (cell == nullptr || cell->space != space) {
                    result.complete = false;
                    continue;
                }
                host = host || cell->host_epoch != host_epoch;
                oldest = (std::min)(oldest, cell->position);
            }
        }
        const bool unranged = oldest != ~std::uint64_t{0} && last_unranged > oldest;
        result.both = host && unranged;
        result.source = host ? last_host_source : unranged ? last_unranged_source : Source::Untagged;
        return result;
    }

    /// The first reason that holds for reading `segments` through the address space `space`. `oldest` comes in as the
    /// position now and leaves as the oldest snapshot among the pages read. On Forwardable, `forward` (when not null,
    /// room for every word of the segments) has the value of the newest upload of each word.
    [[nodiscard]] Reason Classify(const std::vector<Segment>& segments, std::uint64_t space, std::uint64_t& oldest,
                                  std::uint32_t* forward) const {
        return ClassifyAs(segments, space, oldest, forward, false);
    }
    /// Statistics only: Classify as if no unranged note and no host wait had been noted (the stale snapshots kept), for
    /// the ceiling of the reason Unranged. Never decides a read.
    [[nodiscard]] Reason ClassifyStale(const std::vector<Segment>& segments, std::uint64_t space,
                                       std::uint32_t* forward) const {
        std::uint64_t oldest = 0;
        return ClassifyAs(segments, space, oldest, forward, true);
    }

private:
    [[nodiscard]] Reason ClassifyAs(const std::vector<Segment>& segments, std::uint64_t space, std::uint64_t& oldest,
                                    std::uint32_t* forward, bool stale) const {
        std::uint64_t total = 0;
        std::uint64_t snapshot_oldest = ~std::uint64_t{0};
        for (const Segment& segment : segments) {
            if (segment.words == 0) {
                continue;
            }
            total += segment.words;
            const std::uint64_t last_page = (segment.address + segment.words * 4 - 1) >> 12;
            for (std::uint64_t page = segment.address >> 12; page <= last_page; ++page) {
                const PageCell* cell = Find(page);
                if (cell == nullptr) {
                    return Reason::NoSnapshot;
                }
                if (cell->space != space) {
                    return Reason::Generation;
                }
                if (!stale && cell->host_epoch != host_epoch) {
                    return Reason::Unranged;
                }
                snapshot_oldest = (std::min)(snapshot_oldest, cell->position);
            }
        }
        if (total == 0) {
            return Reason::Hit; // nothing is read: no rule could ask for a drain
        }
        oldest = snapshot_oldest;
        if (!stale && last_unranged > oldest) {
            return Reason::Unranged;
        }
        if (last_dispatch > oldest) {
            return Reason::Dispatch;
        }
        return ClassifyWrites(segments, forward);
    }

    /// The noted-write rules alone (every page read has a snapshot; some word is read): Collision, Written, Forwardable
    /// or Hit.
    [[nodiscard]] Reason ClassifyWrites(const std::vector<Segment>& segments, std::uint32_t* forward) const {
        std::uint64_t total = 0;
        for (const Segment& segment : segments) {
            total += segment.words;
        }
        std::uint64_t uploaded = 0;
        bool reported = false;
        bool collided = false;
        std::uint64_t word = 0;
        for (const Segment& segment : segments) {
            if ((segment.address & 3) != 0) {
                return Reason::Collision; // words are keyed by address / 4: an unaligned read is unknown
            }
            for (std::uint64_t index = 0; index < segment.words; ++index, ++word) {
                const std::uint64_t key = (segment.address >> 2) + index;
                const WriteCell& cell = writes[key & write_mask];
                const std::uint64_t snapshot = Find((key << 2) >> 12)->position;
                if (cell.kind == WriteKind::None || cell.position <= snapshot) {
                    continue;
                }
                if (cell.key != key) {
                    collided = true;
                } else if (cell.kind == WriteKind::Upload) {
                    ++uploaded;
                    if (forward != nullptr) {
                        forward[word] = cell.value;
                    }
                } else {
                    reported = true;
                }
            }
        }
        if (collided) {
            return Reason::Collision;
        }
        if (reported || (uploaded != 0 && uploaded != total)) {
            return Reason::Written;
        }
        return uploaded == total ? Reason::Forwardable : Reason::Hit;
    }

public:
    /// Statistics only (the MD what-if, docs/draw-path-plan.md 14.3): the snapshots of a read with host waits, unranged
    /// notes and dispatches all ignored. `complete`: every page read has a snapshot of `space` (else nothing else is set);
    /// `oldest`: the oldest of them; `reason`: what the noted-write rules alone decide (Collision, Written, Forwardable
    /// or Hit), with `forward` filled as in Classify. Never decides a read.
    [[nodiscard]] Relaxed ClassifyRelaxed(const std::vector<Segment>& segments, std::uint64_t space,
                                          std::uint32_t* forward) const {
        Relaxed result{false, ~std::uint64_t{0}, Reason::Hit};
        std::uint64_t total = 0;
        for (const Segment& segment : segments) {
            if (segment.words == 0) {
                continue;
            }
            total += segment.words;
            const std::uint64_t last_page = (segment.address + segment.words * 4 - 1) >> 12;
            for (std::uint64_t page = segment.address >> 12; page <= last_page; ++page) {
                const PageCell* cell = Find(page);
                if (cell == nullptr || cell->space != space) {
                    return result;
                }
                result.oldest = (std::min)(result.oldest, cell->position);
            }
        }
        if (total == 0) {
            return result; // nothing is read: nothing to tell
        }
        result.complete = true;
        result.reason = ClassifyWrites(segments, forward);
        return result;
    }

    /// docs/draw-path-plan.md 27 (C-3): whether a write noted to the 4-byte word at `address` may not have run yet, given
    /// `consumed`, a position the back has executed up to (GpuSplit::ConsumedNow). Why "cell position <= consumed" means
    /// every older note of the slot ran: the notes come in the order of their positions, which only grow, and a note
    /// replaces its slot's cell; so every note the cell ever held, of this word or of another, has a position at or
    /// below the cell's. A note of our word evicted by a newer note of another word above `consumed` cannot be ruled
    /// out: Maybe. A stale (lower) `consumed` only turns None into Exact or Maybe, never the reverse.
    [[nodiscard]] QueuedWrite QueuedAt(std::uint64_t address, std::uint64_t consumed) const {
        const std::uint64_t key = address >> 2;
        const WriteCell& cell = writes[key & write_mask];
        if (cell.kind == WriteKind::None || cell.position <= consumed) {
            return QueuedWrite::None;
        }
        return cell.key == key ? QueuedWrite::Exact : QueuedWrite::Maybe;
    }
    /// The position of the last compute dispatch noted (0: none since the last Reset).
    [[nodiscard]] std::uint64_t LastDispatch() const {
        return last_dispatch;
    }
    /// The position of the last writer noted without a range (0: none since the last Reset).
    [[nodiscard]] std::uint64_t LastUnranged() const {
        return last_unranged;
    }

    /// Stores (replaces) the snapshot of every page `segments` touch.
    void Snapshot(const std::vector<Segment>& segments, std::uint64_t position, std::uint64_t space) {
        for (const Segment& segment : segments) {
            if (segment.words == 0) {
                continue;
            }
            const std::uint64_t last_page = (segment.address + segment.words * 4 - 1) >> 12;
            for (std::uint64_t page = segment.address >> 12; page <= last_page; ++page) {
                PageCell& cell = pages[page & page_mask];
                if (!cell.taken) {
                    ++used;
                } else if (cell.page != page) {
                    ++replaced;
                }
                cell = {page, position, space, host_epoch, true};
            }
        }
    }

    /// A new ring (the split restarted): positions begin again, so nothing noted before means anything.
    void Reset() {
        std::fill(writes.begin(), writes.end(), WriteCell{});
        std::fill(pages.begin(), pages.end(), PageCell{});
        used = 0;
        replaced = 0;
        last_dispatch = last_unranged = 0;
        host_epoch = 0;
        last_unranged_source = last_host_source = Source::Untagged;
    }
    /// Pages with a snapshot now (gauge).
    [[nodiscard]] std::uint64_t Used() const {
        return used;
    }
    /// Snapshots taken by another page since the last call.
    [[nodiscard]] std::uint64_t TakeReplaced() {
        return std::exchange(replaced, 0);
    }

private:
    struct WriteCell {
        std::uint64_t key{};
        std::uint64_t position{};
        std::uint32_t value{};
        WriteKind kind{WriteKind::None};
    };
    struct PageCell {
        std::uint64_t page{};
        std::uint64_t position{};
        std::uint64_t space{}; ///< the address space (memory manager id) the snapshot was taken through
        std::uint64_t host_epoch{};
        bool taken{};
    };

    void Note(std::uint64_t key, WriteKind kind, std::uint64_t position, std::uint32_t value) {
        writes[key & write_mask] = {key, position, value, kind};
    }

    [[nodiscard]] const PageCell* Find(std::uint64_t page) const {
        const PageCell& cell = pages[page & page_mask];
        return cell.taken && cell.page == page ? &cell : nullptr;
    }

    std::vector<WriteCell> writes;
    std::vector<PageCell> pages;
    std::size_t write_mask;
    std::size_t page_mask;
    std::uint64_t used{};
    std::uint64_t replaced{};
    std::uint64_t last_dispatch{}, last_unranged{};
    std::uint64_t host_epoch{}; ///< host waits so far; a snapshot keeps the count it was taken under
    Source last_unranged_source{Source::Untagged}, last_host_source{Source::Untagged}; ///< statistics only
};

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
        : tracker(write_cells, page_cells) {}

    /// One 4-byte word of upload at `address` (a const_buffer.buffer write, address before the offset moved).
    void NoteUpload(std::uint64_t address, std::uint64_t position) {
        tracker.NoteUpload(address, 0, position);
        ++totals.uploads;
    }
    /// A report: the 16 bytes at `address`.
    void NoteReport(std::uint64_t address, std::uint64_t position) {
        tracker.NoteWrite(address, 16, position);
        ++totals.reports;
    }
    void NoteDraw(std::uint64_t position) {
        last_draw = position;
    }
    void NoteDispatch(std::uint64_t position) {
        tracker.NoteDispatch(position);
    }
    void NoteUnranged(std::uint64_t position) {
        tracker.NoteUnranged(position);
    }
    void NoteDeferred(std::uint64_t position) {
        last_deferred = position;
    }

    /// A macro memory read of `words` 4-byte words at `address`, `position` being the ring's write position now.
    Reason OnRead(std::uint64_t address, std::uint64_t word_count, std::uint64_t position) {
        ++totals.reads;
        totals.words += word_count;
        std::uint64_t oldest = position;
        segment.assign(1, Segment{address, word_count});
        Reason reason = tracker.Classify(segment, 0, oldest, nullptr);
        const std::size_t since = (last_draw > oldest ? 2 : 0) + (last_deferred > oldest ? 1 : 0);
        if (reason == Reason::Hit) {
            ++totals.hit_by[since];
        } else if (reason == Reason::Forwardable) {
            ++totals.forwardable_by[since];
        } else if (word_count != 0) {
            tracker.Snapshot(segment, position, 0);
        }
        ++totals.reasons[static_cast<std::size_t>(reason)];
        return reason;
    }

    /// The window's counts, and starts again (snapshots and noted writes stay).
    [[nodiscard]] Totals Take() {
        totals.pages = tracker.Used();
        totals.snapshots_replaced += tracker.TakeReplaced();
        return std::exchange(totals, Totals{});
    }
    /// A new ring (the split restarted): positions begin again, so nothing noted before means anything.
    void Reset() {
        tracker.Reset();
        last_draw = last_deferred = 0;
        totals = Totals{};
    }

private:
    Tracker tracker;
    std::vector<Segment> segment; ///< the one segment of a read, kept to avoid an allocation per read
    std::uint64_t last_draw{}, last_deferred{};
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

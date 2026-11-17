// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "video_core/draw_path_stats.h"
#include "video_core/macro_read_sim.h"

// docs/draw-path-plan.md 14 and 14.3 (MD): answering a native macro's memory read on the split's front without the
// drain, when nothing sent since the last drained read of those pages can have changed the words. A declared experiment
// (policy macro_memory_reads = drain | verify | snapshot, default snapshot since 14.4: at drain no Mechanism object exists and AnswerRead
// is the drained read of before). Pure: no engine, no ring, no memory manager, no log; the caller's Env does the effects.
//
// Threads and owner: the Mechanism is the split front's own (the thread that runs Maxwell3D::FrontRunMacro and sends the
// entries it notes); nothing else touches it. Keys are DEVICE addresses (two GPU mappings of the same memory are one word);
// GPU pages are translated through a small memo validated by the map generation (the reader protocol of
// video_core/map_generation.h: the generation is read before the table). The snapshots do NOT carry the generation
// (14.4): they are keyed by the address space only, because a remap changes which device page a GPU page names and
// never what a device page holds; a new generation costs a walk of the table, not a drain. The classification is Tracker's, the same
// body the MD-0 statistics simulation runs (macro_read_sim.h).
namespace VideoCommon::MacroReadMd {

using MacroReadSim::Reason;
using MacroReadSim::Segment;
using MacroReadSim::Source;
using MacroReadSim::SourceCount;

enum class Mode : std::uint8_t { Drain, Verify, Snapshot };

/// Whether the policy creates a Mechanism at all: drain creates none, and the read is the drained read of before.
[[nodiscard]] constexpr bool Runs(Mode mode) {
    return mode != Mode::Drain;
}

[[nodiscard]] constexpr const char* ModeName(Mode mode) {
    return mode == Mode::Drain ? "drain" : mode == Mode::Verify ? "verify" : "snapshot";
}

/// How a read was answered by the decision (before the mode acts on it).
enum class Action : std::uint8_t { Miss, Hit, Forward };

struct Decision {
    Action action{Action::Miss};
    Reason reason{Reason::NoSnapshot}; ///< why it is a miss; Hit or Forwardable otherwise
};

/// What one window counted (plain integers on the front; the published form is Counters).
struct Totals {
    std::uint64_t reads{};
    std::uint64_t words{};
    std::uint64_t hits{};
    std::uint64_t forwards{};
    std::uint64_t untranslated{}; ///< taken the drained path before any decision: unaligned, not mapped, empty
    std::array<std::uint64_t, MacroReadSim::ReasonCount> misses{}; ///< by the reason of the decision
    std::uint64_t uploads{};   ///< words of upload noted
    std::uint64_t writes{};    ///< ranged writes noted other than uploads (reports, semaphores)
    std::uint64_t unranged{};  ///< writers noted without a range by the notes that translate (the rest are counted by their callers)
    std::uint64_t checks{};      ///< verify: hits and forwards compared against the drained words
    std::uint64_t differences{}; ///< verify: of those, the reads whose candidate words differed
    std::uint64_t differences_total{}; ///< gauge: the same, for the whole process
    std::uint64_t pages{};     ///< gauge: pages with a snapshot
    std::uint64_t replaced{};  ///< snapshots taken by another page
    // Statistics only (counted while the mechanism publishes): the miss reason Unranged explained.
    std::array<std::uint64_t, SourceCount> notes_by{};       ///< unranged notes and host waits, by source
    std::array<std::uint64_t, SourceCount> unranged_by{};    ///< misses Unranged, by the source that dropped the snapshots
    std::uint64_t unranged_both{};                           ///< of those, with a host wait and an unranged note since
    std::array<std::uint64_t, SourceCount> stale_same{};      ///< the stale snapshot would have answered the drained words
    std::array<std::uint64_t, SourceCount> stale_different{}; ///< it would have answered other words
    std::uint64_t stale_missing{};  ///< a page read has no stale snapshot of this address space: nothing to compare
    std::uint64_t stale_drains{};   ///< the stale snapshots would still miss for a later reason (dispatch, write, collision)
    Mode mode{Mode::Drain};
};

/// What AnswerRead needs from the engine. A test fills it with a model; the 3D engine with its memory manager.
///   std::uint64_t Generation()                      key of the translation memo: address space and map generation
///   std::uint64_t AddressSpace()                    key of the snapshots: which memory manager (channel) translates
///   std::optional<std::uint64_t> DevicePage(gpu)    device address of the GPU page at `gpu` (4 KiB aligned), if mapped
///   bool Readable(address, words)                   aligned and fully mapped (the checks of ReadMacroMemory)
///   void ReadUnsafe(address, span)                  the guest memory as it is now, no flush, no drain
///   void Drain()                                    split.Drain(DrainMacroMemory)
///   void FlushPages(address, bytes)                 flush the page-aligned range for all caches (the back is drained)
///   bool ReadSafe(address, span)                    ReadMacroMemory
///   std::uint64_t Position()                        split.CommandCapturePosition()
///   void OnDifference(address, index, cand, drained)  the rate-limited log line of verify
class Mechanism {
public:
    explicit Mechanism(Mode mode_, bool publish_ = false, std::size_t write_cells = std::size_t{1} << 16,
                       std::size_t page_cells = std::size_t{1} << 14)
        : mode{mode_}, publish{publish_}, tracker(write_cells, page_cells) {
        totals.mode = mode_;
    }

    [[nodiscard]] Mode GetMode() const {
        return mode;
    }
    /// Whether the front publishes the statistics at the end of each macro.
    [[nodiscard]] bool Publishes() const {
        return publish;
    }

    // ---- Notes, in the order the entries were sent; `position` is the ring position AFTER the entry was committed ----

    /// One 4-byte word of upload at the GPU address `address`, with its value. Unaligned or not translatable: unranged.
    template <class Env>
    void NoteUpload(Env& env, std::uint64_t address, std::uint32_t value, std::uint64_t position) {
        const auto device = Device(env, address);
        if ((address & 3) != 0 || !device) {
            NoteUnranged(position, Source::Untranslatable);
            return;
        }
        tracker.NoteUpload(*device, value, position);
        ++totals.uploads;
    }
    /// A write of `bytes` bytes at the GPU address `address` whose value the front does not know (a report, a
    /// semaphore). A page that does not translate: unranged.
    template <class Env>
    void NoteWrite(Env& env, std::uint64_t address, std::uint64_t bytes, std::uint64_t position) {
        const std::uint64_t last = address + bytes - 1;
        for (std::uint64_t page = address >> kPageBits; page <= last >> kPageBits; ++page) {
            const auto device = Device(env, page << kPageBits);
            if (!device) {
                NoteUnranged(position, Source::Untranslatable);
                return;
            }
            const std::uint64_t from = (std::max)(address, page << kPageBits);
            const std::uint64_t to = (std::min)(last, ((page + 1) << kPageBits) - 1);
            tracker.NoteWrite(*device + (from & kPageMask), to - from + 1, position);
        }
        ++totals.writes;
    }
    /// A writer whose range the front does not know: every snapshot is dropped. `source`: who, for the statistics.
    void NoteUnranged(std::uint64_t position, Source source = Source::Untagged) {
        tracker.NoteUnranged(position);
        ++totals.unranged;
        if (publish) [[unlikely]] {
            tracker.NoteUnrangedSource(source);
            ++totals.notes_by[static_cast<std::size_t>(source)];
        }
    }
    /// A host-level wait: every snapshot taken before it is dropped.
    void NoteHostWait(Source source = Source::Untagged) {
        tracker.NoteHostWait();
        ++totals.unranged;
        if (publish) [[unlikely]] {
            tracker.NoteHostWaitSource(source);
            ++totals.notes_by[static_cast<std::size_t>(source)];
        }
    }
    /// An entry to the compute engine: every snapshot is dropped in this stage.
    void NoteDispatch(std::uint64_t position) {
        tracker.NoteDispatch(position);
    }

    // ---- Reads ----

    /// Translates `words` words at the GPU address `address` into segments (one per GPU page) and reads the generation
    /// first (for the memo only). `space` leaves as the address space the snapshots are keyed by. False: not aligned or
    /// a page that does not translate.
    template <class Env>
    [[nodiscard]] bool Translate(Env& env, std::uint64_t address, std::uint64_t words, std::vector<Segment>& segments,
                                 std::uint64_t& space) {
        segments.clear();
        const std::uint64_t generation = env.Generation();
        space = env.AddressSpace();
        if ((address & 3) != 0) {
            return false;
        }
        const std::uint64_t last = address + words * 4 - 1;
        for (std::uint64_t page = address >> kPageBits; page <= last >> kPageBits; ++page) {
            const auto device = DeviceAt(env, page << kPageBits, generation);
            if (!device) {
                return false;
            }
            const std::uint64_t from = (std::max)(address, page << kPageBits);
            const std::uint64_t to = (std::min)(last, ((page + 1) << kPageBits) - 1);
            segments.push_back({*device + (from & kPageMask), (to - from + 1) / 4});
        }
        return true;
    }

    /// The decision for a read, with the words of the uploads when it is a forward (`forward`: room for every word).
    [[nodiscard]] Decision Decide(const std::vector<Segment>& segments, std::uint64_t space,
                                  std::uint32_t* forward) const {
        std::uint64_t oldest = 0;
        const Reason reason = tracker.Classify(segments, space, oldest, forward);
        if (reason == Reason::Hit) {
            return {Action::Hit, reason};
        }
        return {reason == Reason::Forwardable ? Action::Forward : Action::Miss, reason};
    }

    /// Statistics only: what dropped the snapshots of a read decided Unranged, and what the stale snapshots would have
    /// decided (Tracker::InvalidatedBy and ClassifyStale; `forward` as in Decide).
    [[nodiscard]] MacroReadSim::Invalidation InvalidatedBy(const std::vector<Segment>& segments,
                                                           std::uint64_t space) const {
        return tracker.InvalidatedBy(segments, space);
    }
    [[nodiscard]] Reason DecideStale(const std::vector<Segment>& segments, std::uint64_t space,
                                     std::uint32_t* forward) const {
        return tracker.ClassifyStale(segments, space, forward);
    }

    /// docs/draw-path-plan.md 27 (C-3): whether a write noted to the 4-byte word at the GPU address `address` may not have
    /// run yet on the back, which executed up to `consumed` (Tracker::QueuedAt, on the device address). An unaligned
    /// word or a page that does not translate: Maybe (the notes cannot be looked up).
    template <class Env>
    [[nodiscard]] MacroReadSim::QueuedWrite QueuedWriteAt(Env& env, std::uint64_t address, std::uint64_t consumed) {
        const auto device = Device(env, address);
        if (!device || (address & 3) != 0) {
            return MacroReadSim::QueuedWrite::Maybe;
        }
        return tracker.QueuedAt(*device, consumed);
    }
    /// The positions of the last compute dispatch and of the last writer without a range noted (0: none).
    [[nodiscard]] std::uint64_t LastDispatch() const {
        return tracker.LastDispatch();
    }
    [[nodiscard]] std::uint64_t LastUnranged() const {
        return tracker.LastUnranged();
    }

    /// The snapshot after a drained read: the pages of `segments` as they are now.
    void Store(const std::vector<Segment>& segments, std::uint64_t position, std::uint64_t space) {
        tracker.Snapshot(segments, position, space);
    }

    /// A new ring (the split restarted): positions begin again.
    void Reset() {
        tracker.Reset();
        for (MemoCell& cell : memo) {
            cell = MemoCell{};
        }
        const std::uint64_t kept = totals.differences_total;
        totals = Totals{};
        totals.differences_total = kept;
        totals.mode = mode;
    }

    /// The window's counts, and starts again (snapshots and noted writes stay).
    [[nodiscard]] Totals Take() {
        totals.pages = tracker.Used();
        totals.replaced += tracker.TakeReplaced();
        Totals window = totals;
        const std::uint64_t kept = totals.differences_total;
        totals = Totals{};
        totals.differences_total = kept;
        totals.mode = mode;
        return window;
    }

    Totals totals;                  ///< the window so far
    std::vector<Segment> read_segments;  ///< scratch of the read in progress
    std::vector<std::uint32_t> read_forward, read_candidate;

private:
    static constexpr unsigned kPageBits = 12;
    static constexpr std::uint64_t kPageMask = (std::uint64_t{1} << kPageBits) - 1;
    struct MemoCell {
        std::uint64_t gpu_page{};
        std::uint64_t device_page{};
        std::uint64_t generation{};
        bool valid{};
    };

    template <class Env>
    std::optional<std::uint64_t> Device(Env& env, std::uint64_t address) {
        return DeviceAt(env, address, env.Generation());
    }
    /// The device address of `address`. `generation` was read BEFORE this walk of the table.
    template <class Env>
    std::optional<std::uint64_t> DeviceAt(Env& env, std::uint64_t address, std::uint64_t generation) {
        const std::uint64_t page = address >> kPageBits;
        MemoCell& cell = memo[page & (memo.size() - 1)];
        if (cell.valid && cell.gpu_page == page && cell.generation == generation) {
            return cell.device_page + (address & kPageMask);
        }
        const std::optional<std::uint64_t> device = env.DevicePage(page << kPageBits);
        if (!device || (*device & kPageMask) != 0) {
            return std::nullopt;
        }
        cell = {page, *device, generation, true};
        return *device + (address & kPageMask);
    }

    Mode mode;
    bool publish;
    MacroReadSim::Tracker tracker;
    std::array<MemoCell, 256> memo{};
};

/// What an entry to another engine does to the snapshots (14.3): the 3D engine's own entries are noted by method
/// (front_sim_note.h); the compute engine's are dispatches (its writes are known to the back only); any other engine
/// (or one the front does not know) writes a range the front does not follow.
inline void NoteEngineEntry(Mechanism& mechanism, DrawPathStats::EngineClass engine, std::uint64_t position) {
    if (engine == DrawPathStats::EngineClass::Maxwell3D) {
        return;
    }
    if (engine == DrawPathStats::EngineClass::Compute) {
        mechanism.NoteDispatch(position);
    } else {
        mechanism.NoteUnranged(position, engine == DrawPathStats::EngineClass::TwoD  ? Source::Engine2D
                                         : engine == DrawPathStats::EngineClass::Dma ? Source::EngineDma
                                                                                     : Source::EngineOther);
    }
}

/// A semaphore the puller writes through the rasterizer's Query (Puller::ProcessSemaphoreTriggerMethod with WriteLong,
/// ProcessSemaphoreRelease): `bytes` bytes (4, or 16 with the timestamp) at the GPU address of the semaphore, whose
/// value the front does not know. `position`: after the entry that carries the Query was committed.
template <class Env>
inline void NoteSemaphoreWrite(Mechanism& mechanism, Env& env, std::uint64_t address, std::uint64_t bytes,
                               std::uint64_t position) {
    mechanism.NoteWrite(env, address, bytes, position);
}

/// Statistics only, for a miss Unranged before its drain: counts its source and, when the stale snapshots would have
/// answered (a hit or a forward), leaves their words in m.read_candidate and returns the source's index; SourceCount
/// when there is nothing to compare (counted here). The snapshots are not touched.
template <class Env>
std::size_t StaleCandidate(Mechanism& m, Env& env, std::uint64_t address, std::size_t count, std::uint64_t space) {
    const MacroReadSim::Invalidation cause = m.InvalidatedBy(m.read_segments, space);
    const auto source = static_cast<std::size_t>(cause.source);
    ++m.totals.unranged_by[source];
    m.totals.unranged_both += cause.both ? 1 : 0;
    if (!cause.complete) {
        ++m.totals.stale_missing;
        return SourceCount;
    }
    const Reason stale = m.DecideStale(m.read_segments, space, m.read_forward.data());
    if (stale != Reason::Hit && stale != Reason::Forwardable) {
        ++m.totals.stale_drains;
        return SourceCount;
    }
    m.read_candidate.resize(count);
    if (stale == Reason::Hit) {
        env.ReadUnsafe(address, std::span<std::uint32_t>{m.read_candidate});
    } else {
        std::copy(m.read_forward.begin(), m.read_forward.end(), m.read_candidate.begin());
    }
    return source;
}

/// The read of docs/draw-path-plan.md 14, for the macro's memory_read callback. `mechanism` is null with the policy at
/// drain: then this is the drained read of before and nothing else is touched. False: the read failed (the macro fails).
template <class Env>
bool AnswerRead(Mechanism* mechanism, Env& env, std::uint64_t address, std::span<std::uint32_t> words) {
    const auto drained_read = [&] {
        env.Drain();
        return env.ReadSafe(address, words);
    };
    if (mechanism == nullptr) {
        return drained_read();
    }
    Mechanism& m = *mechanism;
    ++m.totals.reads;
    m.totals.words += words.size();
    std::uint64_t space = 0;
    if (words.empty() || !env.Readable(address, words.size()) ||
        !m.Translate(env, address, words.size(), m.read_segments, space)) {
        ++m.totals.untranslated;
        return drained_read();
    }
    m.read_forward.resize(words.size());
    const Decision decision = m.Decide(m.read_segments, space, m.read_forward.data());
    if (decision.action == Action::Miss) {
        ++m.totals.misses[static_cast<std::size_t>(decision.reason)];
        // Statistics only: what the stale snapshots would have answered, taken before the drain as a hit would be.
        std::size_t stale_source = SourceCount; // SourceCount: nothing to compare after the read
        if (m.Publishes() && decision.reason == Reason::Unranged) [[unlikely]] {
            stale_source = StaleCandidate(m, env, address, words.size(), space);
        }
        // The snapshot is of the whole pages, as the caches hold them once the back is drained.
        env.Drain();
        env.FlushPages(address & ~std::uint64_t{0xfff}, ((address + words.size() * 4 + 0xfff) & ~std::uint64_t{0xfff}) -
                                                             (address & ~std::uint64_t{0xfff}));
        if (!env.ReadSafe(address, words)) {
            return false;
        }
        if (stale_source != SourceCount) [[unlikely]] {
            const bool same = std::equal(words.begin(), words.end(), m.read_candidate.begin());
            ++(same ? m.totals.stale_same : m.totals.stale_different)[stale_source];
        }
        m.Store(m.read_segments, env.Position(), space);
        return true;
    }
    if (decision.action == Action::Hit) {
        ++m.totals.hits;
    } else {
        ++m.totals.forwards;
    }
    if (m.GetMode() == Mode::Snapshot) {
        if (decision.action == Action::Hit) {
            env.ReadUnsafe(address, words);
        } else {
            std::copy(m.read_forward.begin(), m.read_forward.end(), words.begin());
        }
        return true;
    }
    // verify: the candidate is taken before the drain; the macro gets the drained words, and the snapshot stays.
    m.read_candidate.resize(words.size());
    if (decision.action == Action::Hit) {
        env.ReadUnsafe(address, std::span<std::uint32_t>{m.read_candidate});
    } else {
        m.read_candidate = m.read_forward;
    }
    if (!drained_read()) {
        return false;
    }
    ++m.totals.checks;
    for (std::size_t index = 0; index < words.size(); ++index) {
        if (m.read_candidate[index] != words[index]) {
            ++m.totals.differences;
            ++m.totals.differences_total;
            env.OnDifference(address, index, m.read_candidate[index], words[index]);
            break;
        }
    }
    return true;
}

/// The published form of Totals: relaxed atomics, written by the front at the end of each macro and taken by the report.
struct Counters {
    std::atomic<std::uint64_t> reads{}, words{}, hits{}, forwards{}, untranslated{};
    std::array<std::atomic<std::uint64_t>, MacroReadSim::ReasonCount> misses{};
    std::atomic<std::uint64_t> uploads{}, writes{}, unranged{}, checks{}, differences{}, replaced{};
    std::atomic<std::uint64_t> differences_total{}, pages{}; ///< gauges
    std::atomic<std::uint8_t> mode{};                        ///< gauge: Mode of the running mechanism (Drain: none)
    std::array<std::atomic<std::uint64_t>, SourceCount> notes_by{}, unranged_by{}, stale_same{}, stale_different{};
    std::atomic<std::uint64_t> unranged_both{}, stale_missing{}, stale_drains{};
};

inline void Publish(Mechanism& mechanism, Counters& counters) {
    const Totals t = mechanism.Take();
    using DrawPathStats::Detail::Add;
    Add(counters.reads, t.reads);
    Add(counters.words, t.words);
    Add(counters.hits, t.hits);
    Add(counters.forwards, t.forwards);
    Add(counters.untranslated, t.untranslated);
    for (std::size_t reason = 0; reason < MacroReadSim::ReasonCount; ++reason) {
        Add(counters.misses[reason], t.misses[reason]);
    }
    Add(counters.uploads, t.uploads);
    Add(counters.writes, t.writes);
    Add(counters.unranged, t.unranged);
    Add(counters.checks, t.checks);
    Add(counters.differences, t.differences);
    Add(counters.replaced, t.replaced);
    counters.differences_total.store(t.differences_total, std::memory_order_relaxed);
    counters.pages.store(t.pages, std::memory_order_relaxed);
    counters.mode.store(static_cast<std::uint8_t>(t.mode), std::memory_order_relaxed);
    for (std::size_t source = 0; source < SourceCount; ++source) {
        Add(counters.notes_by[source], t.notes_by[source]);
        Add(counters.unranged_by[source], t.unranged_by[source]);
        Add(counters.stale_same[source], t.stale_same[source]);
        Add(counters.stale_different[source], t.stale_different[source]);
    }
    Add(counters.unranged_both, t.unranged_both);
    Add(counters.stale_missing, t.stale_missing);
    Add(counters.stale_drains, t.stale_drains);
}

[[nodiscard]] inline Totals TakeCounters(Counters& counters) {
    using DrawPathStats::Detail::Take;
    Totals t;
    t.reads = Take(counters.reads);
    t.words = Take(counters.words);
    t.hits = Take(counters.hits);
    t.forwards = Take(counters.forwards);
    t.untranslated = Take(counters.untranslated);
    for (std::size_t reason = 0; reason < MacroReadSim::ReasonCount; ++reason) {
        t.misses[reason] = Take(counters.misses[reason]);
    }
    t.uploads = Take(counters.uploads);
    t.writes = Take(counters.writes);
    t.unranged = Take(counters.unranged);
    t.checks = Take(counters.checks);
    t.differences = Take(counters.differences);
    t.replaced = Take(counters.replaced);
    t.differences_total = counters.differences_total.load(std::memory_order_relaxed);
    t.pages = counters.pages.load(std::memory_order_relaxed);
    t.mode = static_cast<Mode>(counters.mode.load(std::memory_order_relaxed));
    for (std::size_t source = 0; source < SourceCount; ++source) {
        t.notes_by[source] = Take(counters.notes_by[source]);
        t.unranged_by[source] = Take(counters.unranged_by[source]);
        t.stale_same[source] = Take(counters.stale_same[source]);
        t.stale_different[source] = Take(counters.stale_different[source]);
    }
    t.unranged_both = Take(counters.unranged_both);
    t.stale_missing = Take(counters.stale_missing);
    t.stale_drains = Take(counters.stale_drains);
    return t;
}

/// The line of 14.3 (full level, group engine), printed only while a mechanism runs. `seconds`: the window's length.
[[nodiscard]] inline std::string FormatMacroMd(const Totals& t, double seconds) {
    using DrawPathStats::Fixed;
    namespace Detail = DrawPathStats::Detail;
    const auto rate = [&](std::uint64_t value) { return Fixed(Detail::PerSecond(value, seconds), 0) + "/s"; };
    const auto miss = [&](Reason r) { return rate(t.misses[static_cast<std::size_t>(r)]); };
    std::uint64_t misses = 0;
    for (const std::uint64_t value : t.misses) {
        misses += value;
    }
    std::string line = "Macro memory reads (MD, draw-path-plan 14.3; macro_memory_reads=";
    line += ModeName(t.mode);
    line += "): reads " + rate(t.reads) + ", " + Fixed(Detail::Ratio(t.words, t.reads), 1) + " words each; answered without ";
    line += "the drain: hits " + rate(t.hits) + ", forwards " + rate(t.forwards);
    line += "; drained: misses " + rate(misses) + " (no snapshot " + miss(Reason::NoSnapshot);
    line += ", other address space " + miss(Reason::Generation);
    line += ", unranged writer or host wait since " + miss(Reason::Unranged);
    line += ", compute dispatch since " + miss(Reason::Dispatch);
    line += ", table collision " + miss(Reason::Collision);
    line += ", noted write that is not an upload over all the words " + miss(Reason::Written);
    line += "), not translatable, unaligned or empty " + rate(t.untranslated);
    line += "; noted per s: upload words " + rate(t.uploads) + ", other ranged writes " + rate(t.writes);
    line += ", unranged " + rate(t.unranged);
    line += "; snapshot pages " + std::to_string(t.pages) + " (" + std::to_string(t.replaced) + " replaced by another page)";
    if (t.mode == Mode::Verify) {
        line += "; verify: checks " + rate(t.checks) + ", reads with different words " + std::to_string(t.differences) +
                " in the window and " + std::to_string(t.differences_total) + " in the process";
    }
    return line;
}

[[nodiscard]] constexpr const char* SourceName(Source source) {
    switch (source) {
    case Source::HostWaitIdle: return "puller wait for idle";
    case Source::HostWait3DIdle: return "3D wait_for_idle";
    case Source::HostWaitListCut: return "command list sync";
    case Source::Engine2D: return "2D engine";
    case Source::EngineDma: return "DMA engine";
    case Source::EngineOther: return "other engine";
    case Source::Defer: return "deferred unranged call";
    case Source::Unnoted3D: return "3D entry not noted";
    case Source::Inline3D: return "3D launch_dma or inline_data";
    case Source::Untranslatable: return "unaligned or untranslatable write";
    case Source::Untagged: return "untagged";
    case Source::Count: break;
    }
    return "?";
}

/// The second line of 14.3 (full level, group engine, right after FormatMacroMd): the miss reason "unranged writer or
/// host wait since" by its source, and how many of those misses the stale snapshot would have answered right.
[[nodiscard]] inline std::string FormatMacroMdCauses(const Totals& t, double seconds) {
    using DrawPathStats::Fixed;
    namespace Detail = DrawPathStats::Detail;
    const auto rate = [&](std::uint64_t value) { return Fixed(Detail::PerSecond(value, seconds), 0) + "/s"; };
    const auto by_source = [&](const auto& part) {
        std::string text;
        for (std::size_t source = 0; source < SourceCount; ++source) {
            text += (source == 0 ? "" : ", ") + std::string{SourceName(static_cast<Source>(source))} + " " + part(source);
        }
        return text;
    };
    std::string line = "Macro memory reads by cause (MD, draw-path-plan 14.3; statistics only): unranged notes and host "
                       "waits per s: ";
    line += by_source([&](std::size_t s) { return rate(t.notes_by[s]); });
    line += "; misses unranged writer or host wait since, by the latest that dropped the snapshot: ";
    line += by_source([&](std::size_t s) { return rate(t.unranged_by[s]); });
    line += "; of those with a host wait and an unranged note since " + rate(t.unranged_both);
    line += "; the stale snapshot would have answered the same or different words: ";
    line += by_source([&](std::size_t s) {
        return rate(t.stale_same[s]) + " same " + rate(t.stale_different[s]) + " different";
    });
    line += "; no stale snapshot " + rate(t.stale_missing) + ", stale snapshot would still drain " + rate(t.stale_drains);
    return line;
}

} // namespace VideoCommon::MacroReadMd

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
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "video_core/compute_entry_class.h"
#include "video_core/draw_path_stats.h"
#include "video_core/macro_effects.h"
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

/// Statistics only (the what-if): what the pages of a missed read are, sampled before its drain. The first that holds.
enum class PageClass : std::uint8_t {
    Plain,      ///< neither of the two below
    Report,     ///< a page that received a ranged write other than an upload (Mechanism::NoteWrite: reports, semaphores)
    GpuWritten, ///< a page whose bit is set in the session's GPU-written pages (VideoCommon::SessionGpuWrittenPages)
    Count,
};
inline constexpr std::size_t PageClassCount = static_cast<std::size_t>(PageClass::Count);
/// The outcomes of the what-if comparison: the candidate had the drained words, other words, or was not read.
inline constexpr std::size_t RelaxedOutcomeCount = 3;
inline constexpr std::size_t RelaxedNotCompared = 2;
using MacroReadSim::Blocker;
using MacroReadSim::BlockerCount;
/// Statistics only, the FrontRunOnBack what-if: the class of the macro whose call made a read (macro_effects.h).
using MacroClass = Tegra::MacroEffects::Eligibility;
inline constexpr std::size_t MacroClassCount = Tegra::MacroEffects::EligibilityCount;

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
    /// MD-B1 (docs/draw-path-plan.md 28), always counted: drained reads (with the bits fed) whose pages had no
    /// GPU-written bit before the drain and have one after it. The bit appeared while queued work ran: had the read been
    /// answered without the drain, it would have missed that write (the residue the bits cannot cover, seen on misses).
    std::uint64_t written_during_drain{};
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
    /// The stale snapshots would have answered from memory (Reason::Hit) and the candidate was not read: the back may be
    /// writing those bytes before the drain (MDStat-B1), so nothing is compared. Forwarded candidates still are.
    std::uint64_t stale_unread{};
    // Statistics only (counted while the mechanism publishes): the what-if of relaxed rules (MacroReadSim::Blocker).
    std::array<std::uint64_t, ComputeEntryClass::ClassCount> compute_entries{}; ///< compute entries noted, by class
    std::uint64_t relaxed_complete{};   ///< misses with a snapshot of every page read (the ones classified below)
    std::uint64_t relaxed_incomplete{}; ///< misses with a page read without one
    /// The complete misses by first blocker, page class and whether the words a hit would have answered (taken before
    /// the drain) were the drained ones: [blocker][page class][0 same, 1 different, 2 not compared]. Not compared: the
    /// candidate would come from memory, which is not read before the drain (MDStat-B1).
    std::array<std::array<std::array<std::uint64_t, RelaxedOutcomeCount>, PageClassCount>, BlockerCount> relaxed{};
    std::uint64_t became_gpu_written{}; ///< of those not GPU-written before the drain, GPU-written after it
    // Statistics only (counted while the mechanism publishes): the reads by the class of the running macro (NoteMacroRead).
    std::array<std::uint64_t, MacroClassCount> macro_reads{};       ///< reads that reached AnswerRead
    std::array<std::uint64_t, MacroClassCount> macro_drained{};     ///< of those, the reads AnswerRead drained for
    std::array<std::uint64_t, MacroClassCount> macro_wait_ticks{};  ///< Stamp() ticks the front waited in those drains
    std::array<std::uint64_t, MacroClassCount> macro_starts{};      ///< gauge: macro starts classified, current code
    /// Gauge: of the NotBackWritable macro starts (current code), the first refused method most of them have, and how
    /// many have it (0: none; on a tie the lowest method).
    std::uint32_t refused_method{};
    std::uint64_t refused_method_macros{};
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
///   std::uint64_t Consumed()                        split.ConsumedNow() (statistics only, the what-if)
///   bool GpuWrittenFed()                            whether the GPU-written page bits are fed (gpu_written_lists=cut)
///   bool GpuWritten(device)                         the session's GPU-written bit of the device page at `device`
///                                                   (VideoCommon::SessionGpuWrittenPages; read by every decision that
///                                                   would answer without the drain, MD-B1)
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
            if (publish) [[unlikely]] {
                report_pages.insert(*device >> kPageBits); // the what-if's page class, sticky
            }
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
            if (source != Source::Defer) {
                relaxed_notes.unranged_other = position; // the what-if keeps dropping on every other source
            }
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
    /// Statistics only (call while publishing, right after the entry's NoteEngineEntry): the class of a compute entry,
    /// for the what-if, in which only launches and inline uploads still drop snapshots.
    void NoteComputeEntry(ComputeEntryClass::Class entry, std::uint64_t position) {
        ++totals.compute_entries[static_cast<std::size_t>(entry)];
        if (entry == ComputeEntryClass::Class::Launch) {
            relaxed_notes.launch = position;
        } else if (entry == ComputeEntryClass::Class::UploadData) {
            relaxed_notes.upload = position;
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
    /// Statistics only: the what-if's view of a read (Tracker::ClassifyRelaxed) and its first blocker.
    [[nodiscard]] MacroReadSim::Relaxed DecideRelaxed(const std::vector<Segment>& segments, std::uint64_t space,
                                                      std::uint32_t* forward) const {
        return tracker.ClassifyRelaxed(segments, space, forward);
    }
    [[nodiscard]] Blocker FirstBlocker(const MacroReadSim::Relaxed& relaxed, std::uint64_t consumed) const {
        return MacroReadSim::FirstBlocker(relaxed, relaxed_notes, consumed);
    }
    /// Statistics only: whether the device page `page` (an address >> 12) ever received a NoteWrite while publishing.
    [[nodiscard]] bool ReportPage(std::uint64_t page) const {
        return report_pages.contains(page);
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
        relaxed_notes = {}; // positions begin again; the report pages are device pages and stay
        const std::uint64_t kept = totals.differences_total;
        totals = Totals{};
        totals.differences_total = kept;
        totals.mode = mode;
    }

    /// Statistics only (the caller counts only while Publishes()): the class of the macro at `start` of the macro code
    /// of `generation`, cached; `classify()` (a Tegra::MacroEffects::Verdict) runs once per start and generation, never
    /// per read. A new generation forgets every class.
    template <class Classify>
    MacroClass ClassOfMacro(std::uint32_t start, std::uint64_t generation, Classify&& classify) {
        if (generation != macro_generation) {
            macro_generation = generation;
            macro_classes.clear();
            macro_starts = {};
            refused_methods.clear();
        }
        if (start >= macro_classes.size()) {
            macro_classes.resize(std::size_t{start} + 1, 0);
        }
        std::uint8_t& cell = macro_classes[start];
        if (cell == 0) {
            const Tegra::MacroEffects::Verdict verdict = classify();
            const MacroClass found = verdict.eligibility;
            cell = static_cast<std::uint8_t>(static_cast<std::size_t>(found) + 1);
            ++macro_starts[static_cast<std::size_t>(found)];
            if (found == MacroClass::NotBackWritable) {
                ++refused_methods[verdict.method];
            }
        }
        return static_cast<MacroClass>(cell - 1);
    }
    /// Statistics only: one read that reached AnswerRead, by the class of its macro; `drained`: AnswerRead drained for
    /// it; `wait_ticks`: what the front waited in that drain (0 when it did not wait or the statistics did not time it).
    void NoteMacroRead(MacroClass macro_class, bool drained, std::uint64_t wait_ticks) {
        const auto index = static_cast<std::size_t>(macro_class);
        ++totals.macro_reads[index];
        totals.macro_drained[index] += drained ? 1 : 0;
        totals.macro_wait_ticks[index] += wait_ticks;
    }

    /// The window's counts, and starts again (snapshots and noted writes stay).
    [[nodiscard]] Totals Take() {
        totals.macro_starts = macro_starts;
        totals.refused_method = 0;
        totals.refused_method_macros = 0;
        for (const auto& [method, macros] : refused_methods) {
            if (macros > totals.refused_method_macros ||
                (macros == totals.refused_method_macros && method < totals.refused_method)) {
                totals.refused_method = method;
                totals.refused_method_macros = macros;
            }
        }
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
    std::vector<std::uint32_t> relaxed_forward, relaxed_candidate; ///< scratch of the what-if (statistics only)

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
    MacroReadSim::RelaxedNotes relaxed_notes;     ///< statistics only
    std::unordered_set<std::uint64_t> report_pages; ///< statistics only: device pages (>> 12) that received a NoteWrite
    // Statistics only (ClassOfMacro): by start, the class + 1 of each macro classified (0: not yet), for the code of
    // macro_generation, and how many starts each class has.
    std::vector<std::uint8_t> macro_classes;
    std::uint64_t macro_generation{~std::uint64_t{0}};
    std::array<std::uint64_t, MacroClassCount> macro_starts{};
    std::unordered_map<std::uint32_t, std::uint64_t> refused_methods; ///< NotBackWritable: first refused method -> starts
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
/// answered from forwarded uploads, leaves their words in m.read_candidate and returns the source's index; SourceCount
/// when there is nothing to compare (counted here). The snapshots are not touched. A candidate that would come from
/// memory (Reason::Hit) is never read (MDStat-B1): the back thread may be writing those bytes before the drain, so the
/// read would race it on the host; it is counted in stale_unread instead.
inline std::size_t StaleCandidate(Mechanism& m, std::size_t count, std::uint64_t space) {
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
    if (stale == Reason::Hit) {
        ++m.totals.stale_unread;
        return SourceCount;
    }
    m.read_candidate.resize(count);
    std::copy(m.read_forward.begin(), m.read_forward.end(), m.read_candidate.begin());
    return source;
}

/// Statistics only, the what-if (docs/draw-path-plan.md 14.3): what a missed read was before its drain.
struct RelaxedRead {
    bool counted{};                    ///< every page read had a snapshot: count after the read
    Blocker blocker{Blocker::None};
    PageClass page{PageClass::Plain};
    bool compared{};                   ///< the candidate is m.relaxed_candidate (forwarded uploads); else not compared
};

/// Whether any page of `segments` (device addresses) has its GPU-written bit set (Env::GpuWritten).
template <class Env>
bool AnyGpuWritten(Env& env, const std::vector<Segment>& segments) {
    for (const Segment& segment : segments) {
        if (segment.words == 0) {
            continue;
        }
        const std::uint64_t last_page = (segment.address + segment.words * 4 - 1) >> 12;
        for (std::uint64_t page = segment.address >> 12; page <= last_page; ++page) {
            if (env.GpuWritten(page << 12)) {
                return true;
            }
        }
    }
    return false;
}

/// Statistics only, for any miss before its drain: under the relaxed rules (MacroReadSim::Blocker), the first blocker,
/// the page class (the GPU-written bits sampled now, as a speculative answer would) and, in m.relaxed_candidate, the
/// words a hit would answer now when the noted-write rules forward them (the forwarded uploads). Memory is never read
/// here (MDStat-B1: the back thread may be writing those bytes before the drain): any other reason is classified and
/// counted as not compared. The snapshots are not touched; nothing is decided.
template <class Env>
RelaxedRead RelaxedBefore(Mechanism& m, Env& env, std::size_t count, std::uint64_t space) {
    m.relaxed_forward.resize(count);
    const MacroReadSim::Relaxed relaxed = m.DecideRelaxed(m.read_segments, space, m.relaxed_forward.data());
    if (!relaxed.complete) {
        ++m.totals.relaxed_incomplete;
        return {};
    }
    ++m.totals.relaxed_complete;
    RelaxedRead read{true, m.FirstBlocker(relaxed, env.Consumed()), PageClass::Plain};
    if (AnyGpuWritten(env, m.read_segments)) {
        read.page = PageClass::GpuWritten;
    } else {
        for (const Segment& segment : m.read_segments) {
            const std::uint64_t last_page = (segment.address + segment.words * 4 - 1) >> 12;
            for (std::uint64_t page = segment.address >> 12; segment.words != 0 && page <= last_page; ++page) {
                if (m.ReportPage(page)) {
                    read.page = PageClass::Report;
                }
            }
        }
    }
    if (relaxed.reason == Reason::Forwardable) {
        m.relaxed_candidate.resize(count);
        std::copy(m.relaxed_forward.begin(), m.relaxed_forward.end(), m.relaxed_candidate.begin());
        read.compared = true;
    }
    return read;
}

/// Statistics only, after the drained read of a miss RelaxedBefore counted: the comparison and the pages the drain made
/// GPU-written (a speculative answer of those was wrong by construction).
template <class Env>
void RelaxedAfter(Mechanism& m, Env& env, const RelaxedRead& read, std::span<const std::uint32_t> words) {
    const std::size_t outcome =
        !read.compared ? RelaxedNotCompared
                       : (std::equal(words.begin(), words.end(), m.relaxed_candidate.begin()) ? 0 : 1);
    ++m.totals.relaxed[static_cast<std::size_t>(read.blocker)][static_cast<std::size_t>(read.page)][outcome];
    if (read.page != PageClass::GpuWritten && AnyGpuWritten(env, m.read_segments)) {
        ++m.totals.became_gpu_written;
    }
}

/// docs/draw-path-plan.md 28 (MD-B1), the conservative fallback for the writes of the GPU that no note follows (a draw's
/// storage buffers, above all): a decision that would answer without the drain (a hit or a forward) stands only if the
/// GPU-written page bits are fed and no page of the read has its bit set. Otherwise the read is a miss, and the drained
/// path flushes the pages and sees the write. Tested after every snapshot rule, so a read those refuse keeps its reason.
/// What it cannot see: a page's FIRST GPU write by work still queued when the read is decided (the back sets the bit when
/// it records that work); Totals::written_during_drain counts the same event on the drained reads.
template <class Env>
[[nodiscard]] Decision GuardGpuWrittenPages(Env& env, const std::vector<Segment>& segments, Decision decision) {
    if (decision.action == Action::Miss) {
        return decision;
    }
    if (!env.GpuWrittenFed()) {
        return {Action::Miss, Reason::GpuWrittenUnfed}; // a clean bit would say nothing: never pretend the page is clean
    }
    if (AnyGpuWritten(env, segments)) {
        return {Action::Miss, Reason::GpuWrittenPage};
    }
    return decision;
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
    const Decision decision =
        GuardGpuWrittenPages(env, m.read_segments, m.Decide(m.read_segments, space, m.read_forward.data()));
    if (decision.action == Action::Miss) {
        ++m.totals.misses[static_cast<std::size_t>(decision.reason)];
        // MD-B1: whether the pages were clean before the drain (a GPU-written page is not; unfed bits say nothing).
        const bool clean_before = decision.reason != Reason::GpuWrittenPage &&
                                  decision.reason != Reason::GpuWrittenUnfed && env.GpuWrittenFed() &&
                                  !AnyGpuWritten(env, m.read_segments);
        // Statistics only: what the stale snapshots would have answered, taken before the drain as a hit would be.
        std::size_t stale_source = SourceCount; // SourceCount: nothing to compare after the read
        if (m.Publishes() && decision.reason == Reason::Unranged) [[unlikely]] {
            stale_source = StaleCandidate(m, words.size(), space);
        }
        RelaxedRead relaxed; // statistics only: not counted unless publishing
        if (m.Publishes()) [[unlikely]] {
            relaxed = RelaxedBefore(m, env, words.size(), space);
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
        if (relaxed.counted) [[unlikely]] {
            RelaxedAfter(m, env, relaxed, words);
        }
        if (clean_before && AnyGpuWritten(env, m.read_segments)) {
            ++m.totals.written_during_drain;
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
    std::atomic<std::uint64_t> written_during_drain{};
    std::atomic<std::uint64_t> differences_total{}, pages{}; ///< gauges
    std::atomic<std::uint8_t> mode{};                        ///< gauge: Mode of the running mechanism (Drain: none)
    std::array<std::atomic<std::uint64_t>, SourceCount> notes_by{}, unranged_by{}, stale_same{}, stale_different{};
    std::atomic<std::uint64_t> unranged_both{}, stale_missing{}, stale_drains{}, stale_unread{};
    std::array<std::atomic<std::uint64_t>, ComputeEntryClass::ClassCount> compute_entries{};
    std::atomic<std::uint64_t> relaxed_complete{}, relaxed_incomplete{}, became_gpu_written{};
    std::array<std::array<std::array<std::atomic<std::uint64_t>, RelaxedOutcomeCount>, PageClassCount>, BlockerCount> relaxed{};
    std::array<std::atomic<std::uint64_t>, MacroClassCount> macro_reads{}, macro_drained{}, macro_wait_ticks{};
    std::array<std::atomic<std::uint64_t>, MacroClassCount> macro_starts{}; ///< gauge
    std::atomic<std::uint32_t> refused_method{};         ///< gauge
    std::atomic<std::uint64_t> refused_method_macros{};  ///< gauge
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
    Add(counters.written_during_drain, t.written_during_drain);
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
    Add(counters.stale_unread, t.stale_unread);
    for (std::size_t entry = 0; entry < ComputeEntryClass::ClassCount; ++entry) {
        Add(counters.compute_entries[entry], t.compute_entries[entry]);
    }
    Add(counters.relaxed_complete, t.relaxed_complete);
    Add(counters.relaxed_incomplete, t.relaxed_incomplete);
    Add(counters.became_gpu_written, t.became_gpu_written);
    for (std::size_t blocker = 0; blocker < BlockerCount; ++blocker) {
        for (std::size_t page = 0; page < PageClassCount; ++page) {
            for (std::size_t outcome = 0; outcome < RelaxedOutcomeCount; ++outcome) {
                Add(counters.relaxed[blocker][page][outcome], t.relaxed[blocker][page][outcome]);
            }
        }
    }
    for (std::size_t c = 0; c < MacroClassCount; ++c) {
        Add(counters.macro_reads[c], t.macro_reads[c]);
        Add(counters.macro_drained[c], t.macro_drained[c]);
        Add(counters.macro_wait_ticks[c], t.macro_wait_ticks[c]);
        counters.macro_starts[c].store(t.macro_starts[c], std::memory_order_relaxed);
    }
    counters.refused_method.store(t.refused_method, std::memory_order_relaxed);
    counters.refused_method_macros.store(t.refused_method_macros, std::memory_order_relaxed);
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
    t.written_during_drain = Take(counters.written_during_drain);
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
    t.stale_unread = Take(counters.stale_unread);
    for (std::size_t entry = 0; entry < ComputeEntryClass::ClassCount; ++entry) {
        t.compute_entries[entry] = Take(counters.compute_entries[entry]);
    }
    t.relaxed_complete = Take(counters.relaxed_complete);
    t.relaxed_incomplete = Take(counters.relaxed_incomplete);
    t.became_gpu_written = Take(counters.became_gpu_written);
    for (std::size_t blocker = 0; blocker < BlockerCount; ++blocker) {
        for (std::size_t page = 0; page < PageClassCount; ++page) {
            for (std::size_t outcome = 0; outcome < RelaxedOutcomeCount; ++outcome) {
                t.relaxed[blocker][page][outcome] = Take(counters.relaxed[blocker][page][outcome]);
            }
        }
    }
    for (std::size_t c = 0; c < MacroClassCount; ++c) {
        t.macro_reads[c] = Take(counters.macro_reads[c]);
        t.macro_drained[c] = Take(counters.macro_drained[c]);
        t.macro_wait_ticks[c] = Take(counters.macro_wait_ticks[c]);
        t.macro_starts[c] = counters.macro_starts[c].load(std::memory_order_relaxed);
    }
    t.refused_method = counters.refused_method.load(std::memory_order_relaxed);
    t.refused_method_macros = counters.refused_method_macros.load(std::memory_order_relaxed);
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
    line += ", GPU-written page " + miss(Reason::GpuWrittenPage);
    line += ", GPU-written pages not tracked (gpu_written_lists off) " + miss(Reason::GpuWrittenUnfed);
    line += "), not translatable, unaligned or empty " + rate(t.untranslated);
    line += "; noted per s: upload words " + rate(t.uploads) + ", other ranged writes " + rate(t.writes);
    line += ", unranged " + rate(t.unranged);
    line += "; drained reads whose pages became GPU-written during the drain " + rate(t.written_during_drain);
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
    line += "; no stale snapshot " + rate(t.stale_missing) + ", stale snapshot would still drain " + rate(t.stale_drains) +
            ", stale words from memory not read (the back may be writing them) " + rate(t.stale_unread);
    return line;
}

/// The third line of 14.3 (full level, group engine, right after FormatMacroMdCauses), statistics only: how many misses a
/// relaxed rule set would answer, and whether the answer would have been the drained words. Under it host waits, the
/// compute macro's flushes (Source::Defer) and compute entries that are not launches drop no snapshot; the first blocker
/// is the first that holds in the order of MacroReadSim::Blocker. Same/different: the words a hit would have answered
/// before the drain against the drained ones; not compared when they would come from memory (MDStat-B1).
[[nodiscard]] inline std::string FormatMacroMdWhatIf(const Totals& t, double seconds) {
    using DrawPathStats::Fixed;
    namespace Detail = DrawPathStats::Detail;
    const auto rate = [&](std::uint64_t value) { return Fixed(Detail::PerSecond(value, seconds), 0) + "/s"; };
    const auto entries = [&](ComputeEntryClass::Class c) { return rate(t.compute_entries[static_cast<std::size_t>(c)]); };
    const auto& r = t.relaxed;
    const auto total = [&](Blocker b) {
        std::uint64_t sum = 0;
        for (const auto& page : r[static_cast<std::size_t>(b)]) {
            sum += page[0] + page[1] + page[RelaxedNotCompared];
        }
        return rate(sum);
    };
    const auto pages = [&](Blocker b) {
        const auto& by = r[static_cast<std::size_t>(b)];
        const auto pair = [&](PageClass p) {
            const auto& cell = by[static_cast<std::size_t>(p)];
            return Fixed(Detail::PerSecond(cell[0], seconds), 0) + "/" + Fixed(Detail::PerSecond(cell[1], seconds), 0) +
                   "/" + Fixed(Detail::PerSecond(cell[RelaxedNotCompared], seconds), 0);
        };
        return "plain " + pair(PageClass::Plain) + ", report page " + pair(PageClass::Report) + ", GPU-written page " +
               pair(PageClass::GpuWritten);
    };
    using ComputeEntryClass::Class;
    std::string line = "Macro memory reads what-if (MD, draw-path-plan 14.3; statistics only): compute entries per s: "
                       "launch ";
    line += entries(Class::Launch) + ", upload data " + entries(Class::UploadData) + ", report " +
            entries(Class::Report) + ", other " + entries(Class::Other);
    line += "; misses with every page snapshotted " + rate(t.relaxed_complete) + " (without " +
            rate(t.relaxed_incomplete) + ")";
    line += "; first blocker if host waits, the compute macro's flushes and non-launch compute entries did not drop "
            "snapshots: written " + total(Blocker::Written);
    line += ", other unranged writer " + total(Blocker::UnrangedOther) + ", compute upload " + total(Blocker::Upload);
    line += ", launch still queued " + total(Blocker::LaunchQueued) + ", launch already run " +
            total(Blocker::LaunchRan) + ", none " + total(Blocker::None);
    line += "; by page class, same/different/not compared (memory words are not read before the drain) than the drained read, per s: none: " + pages(Blocker::None);
    line += "; launch already run: " + pages(Blocker::LaunchRan);
    line += "; launch still queued: " + pages(Blocker::LaunchQueued);
    line += "; compute upload: " + pages(Blocker::Upload);
    line += "; other unranged writer: " + pages(Blocker::UnrangedOther);
    line += "; written: " + pages(Blocker::Written);
    line += "; pages that became GPU-written during the drain " + rate(t.became_gpu_written);
    return line;
}

/// The fourth line of 14.3 (full level, group engine, right after FormatMacroMdWhatIf), statistics only: the reads by the
/// class of the macro that made them (Tegra::MacroEffects::Classify with the 3D engine's MacroBackWritable): eligible
/// to run whole on the split's back (FrontRunOnBack) or the first reason not. `ticks_per_us`: Stamp() ticks per us.
[[nodiscard]] inline std::string FormatMacroMdByMacro(const Totals& t, double ticks_per_us, double seconds) {
    using DrawPathStats::Fixed;
    namespace Detail = DrawPathStats::Detail;
    const auto rate = [&](std::uint64_t value) { return Fixed(Detail::PerSecond(value, seconds), 0); };
    const auto each = [&](const auto& part) {
        std::string text;
        for (std::size_t c = 0; c < MacroClassCount; ++c) {
            text += (c == 0 ? "" : ", ") + std::string{Tegra::MacroEffects::EligibilityName(static_cast<MacroClass>(c))} +
                    " " + part(c);
        }
        return text;
    };
    std::string line = "Macro memory reads by macro (FrontRunOnBack what-if, statistics only): macros seen: ";
    line += each([&](std::size_t c) { return std::to_string(t.macro_starts[c]); });
    line += "; reads/s and drained/s (front wait us/s) by class: ";
    line += each([&](std::size_t c) {
        const double wait = ticks_per_us > 0.0 && seconds > 0.0
                                ? static_cast<double>(t.macro_wait_ticks[c]) / ticks_per_us / seconds
                                : 0.0;
        return rate(t.macro_reads[c]) + "/" + rate(t.macro_drained[c]) + " (" + Fixed(wait, 0) + ")";
    });
    line += "; first method that kept a macro on the front, most frequent: ";
    if (t.refused_method_macros == 0) {
        line += "none";
    } else {
        std::string hex;
        for (std::uint32_t rest = t.refused_method; hex.empty() || rest != 0; rest >>= 4) {
            hex.insert(hex.begin(), "0123456789abcdef"[rest & 15]);
        }
        line += "0x" + hex + " (" + std::to_string(t.refused_method_macros) + " macros)";
    }
    return line;
}

} // namespace VideoCommon::MacroReadMd

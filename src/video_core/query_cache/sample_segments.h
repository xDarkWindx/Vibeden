// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace VideoCommon::Samples {
// Steps of one packet. A packet is a sequence of steps: a slice (one occlusion query) or a zeroing (a Reset of the
// counter that fell on a tail holding a report, inventory 7.5.47). The name stays from when only slices were steps;
// the budget, the snapshot and the reducer's input buffer are all sized by steps. The input holds only the slices'
// samples, packed (Span::offset): a zeroing takes no input position.
inline constexpr std::size_t MaxSlices = 256;
// Reports of one packet: a report sits between two steps, so a packet of MaxSlices steps has MaxSlices + 1
// positions (0 = before the first step, MaxSlices = after the last). Both ends of a packet can hold reports.
inline constexpr std::size_t MaxReports = MaxSlices + 1;
// Packet ring slots. A packet holds one until it is cpu_done, gpu_done and published. A forced drain
// happens only with the ring full, so this is also how many reports fit between two fence waits
// (inventory 7.5.29). Everything sized by it (buffers, downloads, MaxBanks) follows; the Ledger keeps
// the occupied slots in one 64-bit mask.
inline constexpr std::size_t MaxPackets = 64;
static_assert(MaxPackets <= 64, "Ledger::used is a 64-bit mask");

// `offset` is the index of the span's first sample in the packet's input buffer. The input is packed: a zeroing takes a
// step but no sample, so the k-th slice of a packet is input entry k, and a span runs on across a zeroing when its
// slots stay contiguous. One copy command per span: unpacked, a guest that resets the counter after every report
// split its packets into one copy per slice.
struct Span {
    std::size_t bank;
    std::uint64_t generation;
    std::size_t first;
    std::size_t count;
    std::size_t offset;
};

// A guest report registered on the open tail (inventory 7.5.32): its value is the value after the first `slices` steps
// of the packet (a slice adds, a zeroing sets zero) starting from the carry into the packet. `slices` counts steps,
// not only slices (7.5.47). `absolute` is written by CPU completion only.
// The bytes the host synchronization writes to the guest for a report (7.5-B10, inventory 7.5.40 part 3): 8 with a
// timestamp, 4 without, as the publication in guest memory does (QueryCacheBase::CounterReport writes the 64-bit
// value and a timestamp, or a 32-bit value). A report of 4 bytes next to a variable of the guest must not overwrite
// it with the high half of the counter. The value stays in the snapshot at 8-byte steps; the copy takes its low bytes.
constexpr std::size_t ReportWidth(bool has_timestamp) { return has_timestamp ? 8 : 4; }

struct Report {
    std::size_t query;
    std::size_t slices;
    // The guest region the host synchronization writes: [address, address + width). Both are fixed at registration and
    // do not change before the seal (inventory 7.5.40).
    std::uint64_t address{};
    std::size_t width{8};
    std::uint64_t absolute{};

    bool SameRegion(std::uint64_t other_address, std::size_t other_width) const {
        return address == other_address && width == other_width;
    }
    // Two regions cross when they share a byte: identical regions do, and so do A / A + 4 of 8 bytes each.
    bool Overlaps(std::uint64_t other_address, std::size_t other_width) const {
        return address < other_address + other_width && other_address < address + width;
    }

    // Where the GPU reducer leaves this report's value: entry `slices` (the steps before it) of the packet's snapshot.
    std::size_t ReportOffset() const { return slices * sizeof(std::uint64_t); }
};

// Immutable after Seal, except for the results and completion flags. CPU completion publishes the
// absolute values before IsFinalValueSynced; publication completion releases the ring slot last.
// `absolute` is the total at the end of the packet (the carry into the next one of the same epoch).
// `count` is the number of steps. `zero` has the bit of every step that is a zeroing (7.5.47): fixed at the seal, a
// copy of what the tail had, and the one the reducer receives (ReducerParams).
struct Packet {
    std::uint64_t epoch;
    std::uint64_t end;
    std::size_t buffer;
    std::size_t count;
    std::vector<Span> spans;
    std::vector<Report> reports;
    std::array<std::uint32_t, MaxSlices / 32> zero{};
    std::uint64_t absolute{};
    std::atomic<bool> cpu_done{};
    std::atomic<bool> gpu_done{};
    std::atomic<bool> published{};
    bool sync_missed_pin{}; ///< Producer-owned. A terminal coverage miss keeps this snapshot slot unavailable.

    bool IsZeroing(std::size_t step) const { return ((zero[step / 32] >> (step % 32)) & 1U) != 0; }
    bool Retirable() const {
        return !sync_missed_pin && cpu_done.load(std::memory_order_acquire) &&
               gpu_done.load(std::memory_order_acquire) && published.load(std::memory_order_acquire);
    }
};

// Producer-owned accounting, used directly by SamplesStreamer. No physical-bank sort, endpoint
// arithmetic, or mutable report prefix. The adapter owns query refs, Vulkan recording and fencing.
inline void ValidateGeneration(const Span& span, std::uint64_t generation) {
    if (span.generation != generation) throw std::logic_error("recycled sample bank generation");
}

class Ledger {
public:
    void Begin(std::size_t bank, std::uint64_t generation, std::size_t slot) {
        if (active || slices == MaxSlices || packets.size() == MaxPackets) {
            throw std::logic_error("sample slice reserved without pressure preparation");
        }
        active = true;
        last_is_zeroing = false;
        // The input is packed (Span::offset): a zeroing between two contiguous slots does not split their span.
        if (!tail.empty() && tail.back().bank == bank && tail.back().generation == generation &&
            tail.back().first + tail.back().count == slot) {
            ++tail.back().count;
        } else {
            tail.push_back({bank, generation, slot, 1, samples});
        }
        ++samples;
        ++slices;
        ++position;
    }

    // A zeroing step (inventory 7.5.47): the value that the packet carries is zero from here on, and the reports that
    // follow read an entry of their own. Only after a report (the tail has one) and with room for the step; the
    // adapter ends the active slice first. It does not seal and does not change the epoch.
    void AddZeroing() {
        if (active || slices == MaxSlices || tail_reports.empty()) {
            throw std::logic_error("sample zeroing without a report, with an active slice or past the step budget");
        }
        tail_zero[slices / 32] |= std::uint32_t{1} << (slices % 32);
        last_is_zeroing = true;
        ++slices;
        ++position;
    }
    // Whether the last step of the tail is a zeroing: a further Reset has nothing to do (the value is already zero).
    bool LastStepIsZeroing() const { return last_is_zeroing; }

    // Registers a report after the slices ended so far: `Slices()` of them precede it. It does not seal. The region is
    // the guest bytes its value is written to; the defaults are a placeholder for the cases that do not care.
    void AddReport(std::size_t query, std::uint64_t address = 0, std::size_t width = 8) {
        if (active || ReportsFull()) {
            throw std::logic_error("sample report registered with an active slice or past the report budget");
        }
        tail_reports.push_back({query, slices, address, width, 0});
        // e2_samples_budget (promoted from EDEN_SAMPLES_UNIFORM_ALIGN, 10.259): whether every report on the tail is
        // naturally aligned to one power-of-two width (such regions are identical or disjoint), kept here so the
        // budget's room needs no walk of the tail.
        if (tail_uniform_aligned) {
            const bool aligned = width != 0 && std::has_single_bit(width) && (address & (width - 1)) == 0 &&
                                 address <= (std::numeric_limits<std::uint64_t>::max)() - width;
            if (!aligned || (tail_uniform_width != 0 && width != tail_uniform_width)) {
                tail_uniform_aligned = false;
            } else {
                tail_uniform_width = width;
            }
        }
    }
    bool TailUniformAligned() const { return tail_uniform_aligned; }
    std::uint64_t TailUniformWidth() const { return tail_uniform_width; }
    // Whether a report at [address, address + width) would cross, without being identical to it, the region of a
    // report already on the tail (7.5-B8). One copy command takes the values of a packet, and Vulkan forbids
    // destination regions that overlap inside it, so such a report seals the tail before it enters.
    bool TailCrosses(std::uint64_t address, std::size_t width) const {
        for (const auto& report : tail_reports) {
            if (report.Overlaps(address, width) && !report.SameRegion(address, width)) return true;
        }
        return false;
    }

    void Pause() { active = false; }
    bool Active() const { return active; }
    std::size_t Slices() const { return slices; }
    std::size_t InFlight() const { return packets.size(); }
    // Reports on the open tail. They are what makes a synchronization seal it (inventory 7.5.32).
    bool TailHasReport() const { return !tail_reports.empty(); }
    std::size_t TailReports() const { return tail_reports.size(); }
    bool ReportsFull() const { return tail_reports.size() == MaxReports; }
    // L4-1 (docs/draw-path-plan.md 32.49, 32.53): `func(address, width)` for the region of each report on the open tail.
    template <typename Func>
    void ForEachTailRegion(Func&& func) const {
        for (const auto& report : tail_reports) func(report.address, report.width);
    }
    const auto& Tail() const { return tail; }
    const auto& Packets() const { return packets; }

    // `report` registers one more report at the end of the tail first (the form the single-report tests use).
    std::shared_ptr<Packet> Seal(std::optional<std::size_t> report = {}) {
        Retire();
        if (active || packets.size() == MaxPackets) {
            throw std::logic_error("sample checkpoint active or packet budget exhausted");
        }
        // The lowest slot no in-flight packet owns. A slot is in the mask from here until Retire.
        const auto buffer = static_cast<std::size_t>(std::countr_one(used));
        if (buffer >= MaxPackets) throw std::logic_error("sample packet slot mask full with a free budget");
        if (report) AddReport(*report); // may refuse (budget): before the slot is taken
        used |= std::uint64_t{1} << buffer;
        auto packet = std::make_shared<Packet>();
        packet->epoch = epoch;
        packet->end = position;
        packet->buffer = buffer;
        packet->count = static_cast<std::size_t>(position - cursor);
        packet->spans = std::move(tail);
        packet->reports = std::move(tail_reports);
        packet->zero = tail_zero;
        tail_zero = {};
        last_is_zeroing = false;
        packets.push_back(packet);
        tail.clear();
        tail_reports.clear();
        tail_uniform_aligned = true;
        tail_uniform_width = 0;
        slices = 0;
        samples = 0;
        cursor = position;
        return packet;
    }

    // The adapter drops the unconsumed tail's refs first. Old sealed packets remain immutable.
    void Reset() {
        if (active) throw std::logic_error("sample reset with an active query");
        if (!tail_reports.empty()) throw std::logic_error("sample reset with unsealed reports");
        tail.clear();
        tail_zero = {};
        last_is_zeroing = false;
        slices = 0;
        samples = 0;
        cursor = position;
        ++epoch;
    }

    void Retire() {
        while (!packets.empty() && packets.front()->Retirable()) {
            // The slot goes back only here, with all three completion conditions met.
            used &= ~(std::uint64_t{1} << packets.front()->buffer);
            packets.pop_front();
        }
    }
    std::uint64_t Cursor() const { return cursor; }

private:
    std::uint64_t epoch{1};
    std::uint64_t position{};
    std::uint64_t cursor{};
    std::size_t slices{};
    std::size_t samples{}; ///< slices on the tail, without the zeroings: the next span's input offset
    bool active{};
    bool last_is_zeroing{};
    std::array<std::uint32_t, MaxSlices / 32> tail_zero{};
    std::vector<Span> tail;
    std::vector<Report> tail_reports;
    bool tail_uniform_aligned{true}; ///< the tail's reports (none: true) share one naturally aligned power-of-two width
    std::uint64_t tail_uniform_width{};
    std::uint64_t used{}; // bit i: slot i belongs to a packet still in `packets`
    std::deque<std::shared_ptr<Packet>> packets;
};

// Fencing-owned, or synchronously used after submission on the three CPU-only drivers. Both uses
// are serialized by the adapter. Reports and tail checkpoints take exactly the same path.
class Totals {
public:
    // Fills the value of every report (the total after the first `slices` steps, from the carry of the epoch) and
    // returns the total at the end of the packet. A step is a slice, which adds, or a zeroing, which sets zero
    // (7.5.47); the packet's mask says which steps are zeroings, and the slices read the spans' samples in order.
    template <typename Read>
    std::uint64_t Complete(Packet& packet, Read&& read) {
        if (packet.epoch != epoch) {
            epoch = packet.epoch;
            total = 0;
        }
        std::size_t next = 0, done = 0;
        const auto flush_segment = [&] {
            while (next < packet.reports.size() && packet.reports[next].slices == done) {
                packet.reports[next++].absolute = total;
            }
        };
        // The zeroings at the current step, up to the next slice.
        const auto skip_zeroings = [&] {
            while (done < packet.count && packet.IsZeroing(done)) {
                total = 0;
                ++done;
                flush_segment();
            }
        };
        flush_segment();
        std::size_t sample = 0;
        for (const auto& span : packet.spans) {
            if (span.offset != sample) throw std::logic_error("sample packet span not packed after the one before");
            for (std::size_t i = 0; i < span.count; ++i) {
                skip_zeroings();
                if (done == packet.count) throw std::logic_error("sample packet slice past its steps");
                total += read(span, i);
                ++done;
                ++sample;
                flush_segment();
            }
        }
        skip_zeroings();
        if (done != packet.count) throw std::logic_error("sample packet step covered by no span and not a zeroing");
        if (next != packet.reports.size()) throw std::logic_error("sample report past the end of its packet");
        return total;
    }
private:
    std::uint64_t epoch{};
    std::uint64_t total{};
};
} // namespace VideoCommon::Samples

namespace VideoCommon::Samples {
// Commit MUST enqueue Pop and the publication-completion operation and submit their GPU work
// before Wait. Shared with the progress harness; never called with a cache or fence lock held.
template <typename Commit, typename Wait>
void DrainPackets(Ledger& ledger, Commit&& commit, Wait&& wait) {
    ledger.Retire();
    if (!ledger.InFlight()) return;
    auto last = ledger.Packets().back();
    commit();
    wait(*last);
    ledger.Retire();
}

/// Whether a synchronization (a fence commit, the guest's wait for idle, the conditional consumer) has
/// sample work to do: a packet whose report values have not been uploaded yet, or a report on the open
/// tail (it only exists once the synchronization seals it, inventory 7.5.32). The tail without a report is
/// not work: counting it made every fence with the occlusion counter open run the whole synchronization
/// (inventory 7.5.23).
[[nodiscard]] inline bool SyncPending(const Ledger& ledger, bool packets_pending) {
    return packets_pending || ledger.TailHasReport();
}

/// Whether the samples have work for the fence the fence manager is about to create (HasUnsyncedQueries),
/// asked BEFORE its commit: a sealed packet not yet pushed, or a report on the tail, which the commit
/// seals. A fence over either is real; a fence over neither must stay a stub, or its completion would
/// wait on query results nobody submitted (inventory 7.5.19).
[[nodiscard]] inline bool FlushPending(const Ledger& ledger, bool packets_pending) {
    return packets_pending || ledger.TailHasReport();
}

/// The samples' share of a synchronization: it ends the active slice and seals the tail if, and only
/// if, the tail has a report (inventory 7.5.32). A tail without one is left open: nothing consumes its
/// packet, and it would be sealed inside a fence commit already decided to be a stub (7.5.19).
/// Invariant (7.5-B7, inventory 7.5.37): a tail with a report implies a free slot in the ring, because a report is
/// only registered after PrepareReport drained a full ring and every seal consumes the whole tail. A tail with a
/// report and a full ring is therefore a defect, refused here with an exception and never skipped in silence:
/// skipping it would leave the report unsealed for a consumer that reads its value (the conditional render) or
/// for a fence that publishes its operation. `seal` is the one the streamer makes (Checkpoint), taken here so that
/// this rule is executed, and mutated, by the progress harness through the same call.
template <typename Pause, typename Seal>
void Presync(Ledger& ledger, Pause&& pause, Seal&& seal) {
    pause();
    ledger.Retire();
    if (!ledger.TailHasReport()) return;
    if (ledger.InFlight() >= MaxPackets) {
        throw std::logic_error("sample tail holds a report with the packet ring full (7.5-B7 invariant)");
    }
    seal();
}

/// What SyncWrites does with the reports of one sealed packet (inventory 7.5.32 item 6, 7.5.40). A report whose query
/// was rewritten or invalidated is skipped. Two reports of one packet either have disjoint regions or the identical
/// one (a partial crossing seals the tail before the report enters, PrepareReport): of the identical ones only the
/// later writes, because one copy command takes all the values of a packet. Every report that is not skipped is
/// marked synced, whether its value is written or covered by a later one.
struct ReportWrite {
    const Report* report;
    bool write;
};
template <typename Skip>
std::vector<ReportWrite> ReportsToSync(const Packet& packet, Skip&& skip) {
    std::vector<ReportWrite> result;
    std::map<std::pair<std::uint64_t, std::size_t>, std::size_t> latest; // region -> the entry that writes it so far
    for (const auto& report : packet.reports) {
        if (skip(report)) continue;
        const auto [it, inserted] = latest.try_emplace({report.address, report.width}, result.size());
        if (!inserted) {
            result[it->second].write = false;
            it->second = result.size();
        }
        result.push_back({&report, true});
    }
    return result;
}

/// WriteCounter, before the report is registered: ends the active slice and reserves the report's place
/// (7.5-B7, inventory 7.5.37). A full ring is drained FIRST, as the WriteCounter did before the reports stopped
/// sealing (same place, no lock, outside any fence commit): the ring then has a free slot, and the invariant "a
/// tail with a report implies a free slot" holds for the seal that comes after. A tail already holding MaxReports
/// seals first (inventory 7.5.32 item 4), and so does a tail holding a report whose region the new one crosses
/// without being identical (7.5-B8, 7.5.40): a packet never carries two destination regions that overlap partially.
/// Either seal can fill the ring again, so the slot is reserved again after it. The tail is looked at again after
/// the drain, because the commit of a drain can have sealed it itself. `address` and `width` are the region the
/// report's value is written to. The caller registers the report with Ledger::AddReport afterwards.
template <typename Pause, typename Checkpoint, typename Drain>
void PrepareReport(Ledger& ledger, std::uint64_t address, std::size_t width, Pause&& pause, Checkpoint&& checkpoint,
                   Drain&& drain) {
    pause();
    ledger.Retire();
    if (ledger.InFlight() == MaxPackets) drain();
    if (ledger.ReportsFull() || ledger.TailCrosses(address, width)) {
        checkpoint();
        if (ledger.InFlight() == MaxPackets) drain();
    }
}

/// A Reset that finds the tail with a report and no room for a zeroing step seals it before the reset discards it
/// (inventory 7.5.32 item 5, kept for the packet at its MaxSlices steps, 7.5.47). The drain that makes room runs a
/// fence commit, which can seal this very tail (Presync), so the tail is looked at again afterwards: it is sealed here
/// only if it still has a report, and never with the ring full.
template <typename Pause, typename Checkpoint, typename Drain>
void SealReportsForReset(Ledger& ledger, Pause&& pause, Checkpoint&& checkpoint, Drain&& drain) {
    pause();
    ledger.Retire();
    if (!ledger.TailHasReport()) return;
    if (ledger.InFlight() == MaxPackets) drain();
    if (ledger.TailHasReport()) checkpoint();
}

/// What ResetCounter did with the tail (inventory 7.5.47).
enum class ResetOutcome {
    Discard,     ///< The tail has no report: the caller discards it and changes the epoch, as always
    Zeroed,      ///< A zeroing step was appended to the tail: nothing was sealed and the epoch is the same
    AlreadyZero, ///< The last step already is a zeroing: nothing to do
    Sealed,      ///< The tail was full (MaxSlices steps) and was sealed: the caller discards the (empty) tail and changes the epoch
};

/// ResetCounter. A reset after a report no longer seals the packet (7.5.47): the guest zeroes the counter after every
/// report it reads, and a seal for each of them was the cost the Ocarina measured (7.5.45). The report registered
/// before it keeps the value of the entry it was given, and the reset becomes a zeroing step of the packet, which the
/// reports after it read as zero:
///  - a tail without a report is left to the caller, as before;
///  - a tail whose last step already is a zeroing needs nothing: the value is already zero;
///  - otherwise, with room (fewer than MaxSlices steps), the active slice ends and a zeroing is appended;
///  - a tail of MaxSlices steps is sealed as before (SealReportsForReset); the next packet opens a new epoch.
template <typename Pause, typename Checkpoint, typename Drain>
ResetOutcome ResetTail(Ledger& ledger, Pause&& pause, Checkpoint&& checkpoint, Drain&& drain) {
    pause();
    ledger.Retire();
    if (!ledger.TailHasReport()) return ResetOutcome::Discard;
    if (ledger.LastStepIsZeroing()) return ResetOutcome::AlreadyZero;
    if (ledger.Slices() < MaxSlices) {
        ledger.AddZeroing();
        return ResetOutcome::Zeroed;
    }
    SealReportsForReset(ledger, pause, checkpoint, drain);
    return ResetOutcome::Sealed;
}

template <typename Pause, typename Checkpoint, typename Drain>
void Prepare(Ledger& ledger, Pause&& pause, Checkpoint&& checkpoint, Drain&& drain) {
    ledger.Retire();
    if (ledger.InFlight() == MaxPackets) drain();
    if (ledger.Slices() == MaxSlices) {
        pause();
        checkpoint();
        if (ledger.InFlight() == MaxPackets) drain();
    }
}

/// The push constants of the reducer (host_shaders/queries_segment_sum.comp, block Params), 40 bytes. `zero` is the
/// packet's zeroing mask, one bit per step: a step with its bit on sets the total to zero and ignores the input.
/// Built from the packet once and captured by value in the recorded command (7.5.47): the tail's mask keeps changing
/// after the seal, the packet's does not.
struct ReducerParams {
    std::uint32_t count;
    std::uint32_t reset_epoch;
    std::array<std::uint32_t, MaxSlices / 32> zero;
};
static_assert(sizeof(ReducerParams) == 8 + MaxSlices / 8);
static_assert(sizeof(ReducerParams) <= 128, "the guaranteed minimum of maxPushConstantsSize");
inline ReducerParams MakeReducerParams(const Packet& packet, bool reset_epoch) {
    return {static_cast<std::uint32_t>(packet.count), reset_epoch ? 1U : 0U, packet.zero};
}

/// query_copy_wait (docs/env-switches.md): how the copies of a packet's samples wait for their queries.
/// Every: VK_QUERY_RESULT_WAIT_BIT on every copy (exact). The AMD drivers wait on each query of such a copy separately
/// (~28 us a query measured on an RX 9070 XT; the copies were most of the frame in a game with ~18k samples a second).
/// Last (relaxed, declared): only the copy of the packet's newest query waits; a transfer barrier then orders the copies
/// of the others, without the wait, after it. It assumes the queue completes queries in submission order, which the
/// Vulkan spec does not promise (porting xDarkWindx/xLichx d17f0ee vk_query_cache.cpp, which waits on the last query of
/// each bank range; here one wait for the whole packet).
enum class CopyWait : std::uint8_t { Every, Last };

/// The mode of the policy (0 auto, 1 wait, 2 last; core/policy_registry.h QueryCopyWait) on a driver: auto is Last on the
/// AMD drivers and Every on the others.
constexpr CopyWait ResolveCopyWait(std::uint8_t policy_mode, bool amd_driver) {
    switch (policy_mode) {
    case 0:
        return amd_driver ? CopyWait::Last : CopyWait::Every;
    case 1:
        return CopyWait::Every;
    case 2:
        return CopyWait::Last;
    }
    throw std::logic_error("query_copy_wait: unknown policy mode");
}

/// One copy of query results into the packet's input: `count` queries of span `span` from slot `first` to input entry
/// `offset`. `wait` is VK_QUERY_RESULT_WAIT_BIT.
struct SampleCopy {
    std::size_t span;
    std::size_t first;
    std::size_t count;
    std::size_t offset;
    bool wait;
};
/// The copies of a packet in recording order. With `waited`, the recorder puts a transfer-to-transfer barrier between
/// it and `rest`; `rest` copies never overlap each other or `waited`, and together they cover every sample once.
struct CopyPlan {
    std::optional<SampleCopy> waited;
    std::vector<SampleCopy> rest;
};
inline CopyPlan PlanCopies(const std::vector<Span>& spans, CopyWait mode) {
    CopyPlan plan;
    plan.rest.reserve(spans.size());
    if (mode == CopyWait::Every || spans.empty()) {
        for (std::size_t i = 0; i < spans.size(); ++i) {
            plan.rest.push_back({i, spans[i].first, spans[i].count, spans[i].offset, true});
        }
        return plan;
    }
    // The newest query of the packet is the last slot of its last span (the ledger appends in recording order).
    const std::size_t last = spans.size() - 1;
    const Span& newest = spans[last];
    plan.waited = SampleCopy{last, newest.first + newest.count - 1, 1, newest.offset + newest.count - 1, true};
    for (std::size_t i = 0; i < spans.size(); ++i) {
        const std::size_t count = i == last ? spans[i].count - 1 : spans[i].count;
        if (count != 0) plan.rest.push_back({i, spans[i].first, count, spans[i].offset, false});
    }
    return plan;
}
} // namespace VideoCommon::Samples

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Scenarios of the occlusion packet (inventory 7.5.47) shared by the CPU test (query_segments.cpp) and the harness that
// runs the production GLSL on Vulkan (tools/query-segments-harness/gpu.cpp): one script, built on the production Ledger
// and its helpers, with the value each report must publish written by hand from the recurrence (not computed by any
// of the two routes). A step is a slice or a zeroing; a Reset after a report is a zeroing.
#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>
#include "video_core/query_cache/sample_segments.h"

namespace QuerySegmentsCases {
using namespace VideoCommon::Samples;
using Key = std::tuple<std::size_t, std::uint64_t, std::size_t>;

struct Op {
    enum class Kind { Draw, Report, Reset, Seal, Sync };
    Kind kind;
    std::uint64_t value{};   // Draw: the samples of the slice
    std::size_t query{};     // Report: its id
    std::uint64_t address{}; // Report: the guest region it writes
    std::size_t width{8};
};
inline Op Draw(std::uint64_t value) { return {Op::Kind::Draw, value}; }
inline Op Report(std::size_t query, std::uint64_t address = 0, std::size_t width = 8) {
    return {Op::Kind::Report, 0, query, address, width};
}
inline Op Reset() { return {Op::Kind::Reset}; }
inline Op Seal() { return {Op::Kind::Seal}; }
inline Op Sync() { return {Op::Kind::Sync}; }

struct Scenario {
    std::string name;
    std::vector<Op> ops;
    std::map<std::size_t, std::uint64_t> expected; // report id -> the value it publishes
    std::uint64_t carry_out{};                     // the total at the end of the last packet
    std::size_t packets{};                         // sealed by the script and the end of it
    std::size_t zeroings{};                        // zeroing steps in all the packets
    std::size_t sealed_by_reset{};                 // resets that sealed (the packet was at its 256 steps)
};

struct Result {
    std::vector<std::shared_ptr<Packet>> packets;
    std::map<Key, std::uint64_t> source;
    std::vector<ResetOutcome> resets;
};

// Runs the script as the adapter would: Prepare before a slice, PrepareReport before a report, ResetTail for a Reset
// (with the epoch change that the adapter makes for Discard and Sealed), Presync for a synchronization. The ring never
// fills here: a drain is a defect of the script. The tail left at the end is sealed so that every report has a packet.
inline Result Execute(const Scenario& scenario) {
    Result result;
    Ledger ledger;
    const auto pause = [&] { ledger.Pause(); };
    const auto seal = [&] { result.packets.push_back(ledger.Seal()); };
    const auto drain = [] { throw std::logic_error("scenario filled the packet ring"); };
    std::size_t slot = 0;
    for (const auto& op : scenario.ops) {
        switch (op.kind) {
        case Op::Kind::Draw:
            Prepare(ledger, pause, seal, drain);
            result.source[{0, 1, slot}] = op.value;
            ledger.Begin(0, 1, slot++);
            ledger.Pause();
            break;
        case Op::Kind::Report:
            PrepareReport(ledger, op.address, op.width, pause, seal, drain);
            ledger.AddReport(op.query, op.address, op.width);
            break;
        case Op::Kind::Reset: {
            // A refusal of the ledger (a defect of the rule under test) is an outcome the checks see, not an escaped exception.
            ResetOutcome outcome = static_cast<ResetOutcome>(-1);
            try {
                outcome = ResetTail(ledger, pause, seal, drain);
            } catch (const std::logic_error&) {
            }
            result.resets.push_back(outcome);
            if (outcome == ResetOutcome::Discard || outcome == ResetOutcome::Sealed) ledger.Reset();
            break;
        }
        case Op::Kind::Seal:
            pause();
            seal();
            break;
        case Op::Kind::Sync:
            Presync(ledger, pause, seal);
            break;
        }
    }
    pause();
    if (ledger.Slices() != 0 || ledger.TailHasReport()) seal();
    return result;
}

inline std::vector<Op> Concat(std::vector<Op> a, const std::vector<Op>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

// The five rows of the table of 7.5.47 (the sequences that 7.5-B12 asked for), then the cases of 7.5-D20 and the
// budget. The values are the ones worked out by hand from v[j + 1] = zeroing[j] ? 0 : v[j] + sample[j].
inline std::vector<Scenario> Scenarios() {
    std::vector<Scenario> list;
    list.push_back({"draw(5) R1 Reset R2", {Draw(5), Report(1), Reset(), Report(2)}, {{1, 5}, {2, 0}}, 0, 1, 1, 0});
    list.push_back({"draw(5) R1 Reset sync", {Draw(5), Report(1), Reset(), Sync()}, {{1, 5}}, 0, 1, 1, 0});
    list.push_back({"draw(5) R1 Reset draw(7) R2", {Draw(5), Report(1), Reset(), Draw(7), Report(2)}, {{1, 5}, {2, 7}}, 7, 1, 1, 0});
    // The carry that enters the second packet is 9: R0 reads entry 0 (9), the zeroing is step 0, R1 reads entry 2.
    list.push_back({"carry 9 then R0 Reset draw(4) R1",
                    {Draw(9), Seal(), Report(1), Reset(), Draw(4), Report(2)}, {{1, 9}, {2, 4}}, 4, 2, 1, 0});
    {
        // MaxSlices - 1 slices (sum 1..MaxSlices-1), a report, a Reset taking the last step, and a report after it.
        constexpr std::uint64_t n = MaxSlices - 1;
        constexpr std::uint64_t sum = n * (n + 1) / 2;
        std::vector<Op> ops;
        for (std::uint64_t i = 1; i <= n; ++i) ops.push_back(Draw(i));
        ops.push_back(Report(1));
        ops.push_back(Reset());
        ops.push_back(Report(2));
        list.push_back({"MaxSlices-1 slices R Reset R'", ops, {{1, sum}, {2, 0}}, 0, 1, 1, 0});
    }
    list.push_back({"two Resets in a row spend one step", {Draw(5), Report(1), Reset(), Reset(), Report(2)}, {{1, 5}, {2, 0}}, 0, 1, 1, 0});
    // 7.5-D20: a Reset without a report discards the tail and changes the epoch: the next report does not inherit the 9.
    list.push_back({"discard without a report after a carry of 9",
                    {Draw(9), Report(1), Seal(), Draw(3), Reset(), Draw(4), Report(2)}, {{1, 9}, {2, 4}}, 4, 2, 0, 0});
    // A report that crosses the region of the one on the tail seals the tail first; the Reset that follows zeroes the new tail.
    list.push_back({"Reset after a seal by a crossing region",
                    {Draw(5), Report(1, 0x100), Report(2, 0x104), Reset(), Report(3, 0x200)},
                    {{1, 5}, {2, 5}, {3, 0}}, 0, 2, 1, 0});
    {
        // 257 reports fill the list, the 258th seals the tail, and the Reset that follows zeroes the new one.
        std::vector<Op> ops{Draw(6)};
        for (std::size_t q = 1; q <= MaxReports; ++q) ops.push_back(Report(q));
        ops.push_back(Report(MaxReports + 1));
        ops.push_back(Reset());
        ops.push_back(Report(MaxReports + 2));
        Scenario scenario{"Reset after a seal by a full report list", ops, {}, 0, 2, 1, 0};
        for (std::size_t q = 1; q <= MaxReports + 1; ++q) scenario.expected[q] = 6;
        scenario.expected[MaxReports + 2] = 0;
        list.push_back(scenario);
    }
    {
        // MaxSlices slices and a report: the Reset finds the packet at its budget, seals it, and the epoch changes.
        constexpr std::uint64_t n = MaxSlices;
        constexpr std::uint64_t sum = n * (n + 1) / 2;
        std::vector<Op> ops;
        for (std::uint64_t i = 1; i <= n; ++i) ops.push_back(Draw(i));
        ops.push_back(Report(1));
        ops.push_back(Reset());
        ops.push_back(Draw(3));
        ops.push_back(Report(2));
        list.push_back({"Reset at MaxSlices steps seals", ops, {{1, sum}, {2, 3}}, 3, 2, 0, 1});
    }
    return list;
}
} // namespace QuerySegmentsCases

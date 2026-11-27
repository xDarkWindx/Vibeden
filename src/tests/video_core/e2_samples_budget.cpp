// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.37.2 and 10.40 (E2-2): the pure parts of video_core/e2_samples_budget.h and of the
// samples budget (render_view.h SamplesPostBudget), the real headers, against the real Ledger (sample_segments.h). R's
// side is the Vulkan streamer's use of the Ledger (vk_query_cache.cpp) with no GPU: a drain is a failure.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/e2_samples_budget.h"
#include "video_core/query_cache/sample_segments.h"
#include "video_core/render_view.h"

namespace E2SB = VideoCommon::E2SamplesBudget;
namespace S = VideoCommon::Samples;
namespace V = VideoCommon::RenderView;

TEST_CASE("e2_samples_budget: the modes, what each turns on and their names", "[e2-samples-budget]") {
    CHECK_FALSE(E2SB::SkipsZpassOff(E2SB::Mode::Off));
    CHECK(E2SB::SkipsZpassOff(E2SB::Mode::Zpass));
    CHECK(E2SB::SkipsZpassOff(E2SB::Mode::Full));
    // E2-2b only with e2-2, and never with EDEN_QUERY_SEGMENT_VALUES=1.
    CHECK_FALSE(E2SB::Recharges(E2SB::Mode::Off, false));
    CHECK_FALSE(E2SB::Recharges(E2SB::Mode::Zpass, false));
    CHECK(E2SB::Recharges(E2SB::Mode::Full, false));
    CHECK_FALSE(E2SB::Recharges(E2SB::Mode::Full, true));
    CHECK(std::string{E2SB::Name(E2SB::Mode::Off)} == "off");
    CHECK(std::string{E2SB::Name(E2SB::Mode::Zpass)} == "e2-2a");
    CHECK(std::string{E2SB::Name(E2SB::Mode::Full)} == "e2-2");
    // The values of the policy's mode indices (core/policy_registry.h E2SamplesBudget).
    CHECK(static_cast<int>(E2SB::Mode::Off) == 0);
    CHECK(static_cast<int>(E2SB::Mode::Zpass) == 1);
    CHECK(static_cast<int>(E2SB::Mode::Full) == 2);
}

TEST_CASE("e2_samples_budget: the Render thread line part, empty with off, inactive without the render thread",
          "[e2-samples-budget]") {
    E2SB::Counters counters;
    E2SB::Counters::Add(counters.uncharged_draws, 40);
    E2SB::Counters::Add(counters.uncharged_clears, 4);
    E2SB::Counters::Add(counters.divergences, 1);
    E2SB::Counters::Add(counters.recharged_slices, 6);
    E2SB::Counters::Add(counters.recharged_reports, 2);
    const E2SB::Snapshot window = counters.Take();
    CHECK(E2SB::FormatLine(window, 2.0, E2SB::Mode::Off, true, true).empty());
    CHECK(E2SB::FormatLine(window, 2.0, E2SB::Mode::Zpass, false, false) ==
          "; e2_samples_budget=e2-2a: inactive (render_thread is not on)");
    CHECK(E2SB::FormatLine(window, 2.0, E2SB::Mode::Zpass, true, false) ==
          "; e2_samples_budget=e2-2a: uncharged draws 20/s, clears 2/s; zpass bit against R's register (must be 0) 1");
    CHECK(E2SB::FormatLine(window, 2.0, E2SB::Mode::Full, true, true) ==
          "; e2_samples_budget=e2-2: uncharged draws 20/s, clears 2/s; zpass bit against R's register (must be 0) 1; "
          "packets paid for a tail of steps 3/s, of reports 1/s");
    CHECK(E2SB::FormatLine(window, 2.0, E2SB::Mode::Full, true, false) ==
          "; e2_samples_budget=e2-2: uncharged draws 20/s, clears 2/s; zpass bit against R's register (must be 0) 1; "
          "recharge off (EDEN_QUERY_SEGMENT_VALUES=1)");
    // Taken: the next window starts at zero and still says its zeros.
    const E2SB::Snapshot next = counters.Take();
    CHECK(next.uncharged_draws == 0);
    CHECK(next.divergences == 0);
    CHECK(next.recharged_reports == 0);
    CHECK(E2SB::FormatLine(next, 1.0, E2SB::Mode::Zpass, true, false).find("uncharged draws 0/s") != std::string::npos);
}

TEST_CASE("e2_samples_budget E2-2a: E charges by its zpass register, R prepares by the slot's bit (10.40)",
          "[e2-samples-budget]") {
    // Off: every posted draw and clear is charged, whatever the register (the path of before).
    CHECK(E2SB::ChargesSamples(E2SB::Mode::Off, false));
    CHECK(E2SB::ChargesSamples(E2SB::Mode::Off, true));
    for (const E2SB::Mode mode : {E2SB::Mode::Zpass, E2SB::Mode::Full}) {
        CHECK_FALSE(E2SB::ChargesSamples(mode, false));
        CHECK(E2SB::ChargesSamples(mode, true));
    }
    // R: the bit decides; R's own register only adds a preparation (a StartCounter without one could throw).
    CHECK(E2SB::RenderPrepares(true, true));
    CHECK(E2SB::RenderPrepares(true, false)); // E charged it: R prepares, whatever its view says
    CHECK(E2SB::RenderPrepares(false, true)); // the defect: prepared anyway, counted
    CHECK_FALSE(E2SB::RenderPrepares(false, false));
    // The defect is counted only with the policy on (with off the bit is always set and the register says nothing).
    CHECK_FALSE(E2SB::Diverges(E2SB::Mode::Off, true, false));
    CHECK_FALSE(E2SB::Diverges(E2SB::Mode::Zpass, true, true));
    CHECK_FALSE(E2SB::Diverges(E2SB::Mode::Zpass, false, false));
    CHECK(E2SB::Diverges(E2SB::Mode::Zpass, true, false));
    CHECK(E2SB::Diverges(E2SB::Mode::Full, false, true));
}

namespace {

/// R's side of the samples counter, as the Vulkan streamer drives the Ledger (vk_query_cache.cpp PrepareCounter,
/// StartCounter, PauseCounter, WriteCounter, ResetCounter, PresyncWrites), with no GPU: nothing retires unless the test
/// says so, and a drain is counted (it must stay 0). Every seal is counted by its cause, as CheckpointFor does.
struct Model {
    S::Ledger ledger;
    std::size_t slot{};
    std::size_t query{};
    std::size_t drains{};
    std::array<std::size_t, static_cast<std::size_t>(V::SealCause::Count)> seals{};

    [[nodiscard]] std::size_t Seals() const {
        std::size_t total = 0;
        for (const std::size_t value : seals) {
            total += value;
        }
        return total;
    }
    [[nodiscard]] std::size_t SealsOf(V::SealCause cause) const {
        return seals[static_cast<std::size_t>(cause)];
    }
    void Pause() {
        ledger.Pause();
    }
    void Seal(V::SealCause cause) {
        REQUIRE(ledger.InFlight() < S::MaxPackets);
        (void)ledger.Seal();
        ++seals[static_cast<std::size_t>(cause)];
    }
    /// A posted draw or clear on R: PrepareCounter when `prepare` (the slot's bit, E2SamplesBudget::RenderPrepares), then
    /// CounterEnable by R's register: StartCounter (Ledger::Begin unless the counter is already active) or PauseCounter.
    /// `keep_active`: the counter stays on into the next draw (no pause in between), as the streamer leaves it.
    void Draw(bool prepare, bool counter_on, bool keep_active) {
        if (prepare) {
            S::Prepare(
                ledger, [this] { Pause(); }, [this] { Seal(V::SealCause::Slices); }, [this] { ++drains; });
        }
        if (!counter_on) {
            Pause();
            return;
        }
        if (!ledger.Active()) {
            ledger.Begin(0, 1, slot++);
        }
        if (!keep_active) {
            Pause();
        }
    }
    void Report(std::uint64_t address, std::size_t width) {
        S::PrepareReport(
            ledger, address, width, [this] { Pause(); },
            [this] { Seal(ledger.ReportsFull() ? V::SealCause::Full : V::SealCause::Cross); }, [this] { ++drains; });
        ledger.AddReport(query++, address, width);
    }
    void Reset() {
        const S::ResetOutcome outcome = S::ResetTail(
            ledger, [this] { Pause(); }, [this] { Seal(V::SealCause::Reset); }, [this] { ++drains; });
        if (outcome == S::ResetOutcome::Discard || outcome == S::ResetOutcome::Sealed) {
            ledger.Reset();
        }
    }
    void Wfi() {
        S::Presync(ledger, [this] { Pause(); }, [this] { Seal(V::SealCause::Sync); });
    }
    void RetireAll() {
        for (const auto& packet : ledger.Packets()) {
            packet->cpu_done = true;
            packet->gpu_done = true;
            packet->published = true;
        }
        ledger.Retire();
    }
    /// The streamer's Pressure (no bank limit here: a test of banks says so).
    V::SamplesPressure Pressure(bool with_regions) {
        ledger.Retire();
        V::SamplesPressure pressure;
        pressure.packets = S::MaxPackets - ledger.InFlight();
        pressure.slices = S::MaxSlices - ledger.Slices();
        pressure.reports = S::MaxReports - ledger.TailReports();
        pressure.bank_slots = 1'000'000;
        pressure.tail_has_report = ledger.TailHasReport();
        pressure.last_is_zeroing = ledger.LastStepIsZeroing();
        if (with_regions) {
            pressure.regions_known = true;
            ledger.ForEachTailRegion([&](std::uint64_t address, std::size_t width) {
                for (std::size_t i = 0; i < pressure.region_count; ++i) {
                    if (pressure.regions[i].address == address && pressure.regions[i].width == width) {
                        return;
                    }
                }
                if (pressure.region_count < V::MaxSampleRegions) {
                    pressure.regions[pressure.region_count++] = {address, width};
                } else {
                    pressure.regions_overflow = true;
                }
            });
        }
        return pressure;
    }
    /// Fills the open tail to `steps` steps (with E caught up: no budget involved).
    void FillSteps(std::size_t steps) {
        while (ledger.Slices() < steps) {
            ledger.Begin(0, 1, slot++);
            ledger.Pause();
        }
    }
};

} // namespace

TEST_CASE("e2_samples_budget E2-2a: a posted draw or clear with zpass off takes no step or slot of the budget and none of "
          "the Ledger; with off it takes them as before",
          "[e2-samples-budget]") {
    for (const E2SB::Mode mode : {E2SB::Mode::Off, E2SB::Mode::Zpass, E2SB::Mode::Full}) {
        INFO("mode " << E2SB::Name(mode));
        Model model;
        model.FillSteps(200);
        V::SamplesPostBudget budget;
        budget.Refresh(model.Pressure(true));
        const V::SamplesPressure before = budget.Room();
        std::vector<bool> bits;
        // 300 draws and clears with the counter off: more than the tail's room (56 steps), all posted only when uncharged.
        std::size_t posted = 0;
        for (int i = 0; i < 300; ++i) {
            const bool charged = E2SB::ChargesSamples(mode, false);
            if (charged && !(i % 2 == 0 ? budget.TryReserveDraw() : budget.TryReserveClear())) {
                break; // refused: lent (a catch-up), out of this test
            }
            bits.push_back(charged);
            ++posted;
        }
        for (const bool bit : bits) {
            model.Draw(E2SB::RenderPrepares(bit, false), false, false);
        }
        REQUIRE(model.drains == 0);
        if (mode == E2SB::Mode::Off) {
            // The budget stops at its limit (55 of 56) and R prepared each: no step was taken (the counter stayed off).
            CHECK(posted == before.slices - V::SamplesPostBudget::Margin);
            CHECK(budget.Room().slices == V::SamplesPostBudget::Margin);
            CHECK(budget.Room().bank_slots == before.bank_slots - posted);
        } else {
            CHECK(posted == 300);
            CHECK(budget.Room().slices == before.slices);
            CHECK(budget.Room().bank_slots == before.bank_slots);
            CHECK(budget.Room().packets == before.packets);
        }
        CHECK(model.ledger.Slices() == 200);
        CHECK(model.Seals() == 0);
    }
}

TEST_CASE("e2_samples_budget E2-2a: R prepares by the bit; deciding by its own register throws in Ledger::Begin when the "
          "views differ at a full tail (the B of 10.40)",
          "[e2-samples-budget]") {
    // E saw zpass off (the bit is clear, nothing charged); R's view says on. The tail is full.
    {
        Model model;
        model.FillSteps(S::MaxSlices);
        const bool bit = E2SB::ChargesSamples(E2SB::Mode::Zpass, false);
        REQUIRE_FALSE(bit);
        // By the bit (with the register's add): prepared, the tail seals first, and the draw's slice goes in.
        bool threw = false;
        try {
            model.Draw(E2SB::RenderPrepares(bit, true), true, false);
        } catch (const std::logic_error&) {
            threw = true;
        }
        REQUIRE_FALSE(threw);
        CHECK(model.SealsOf(V::SealCause::Slices) == 1);
        CHECK(model.ledger.Slices() == 1);
        CHECK(E2SB::Diverges(E2SB::Mode::Zpass, bit, true));
    }
    {
        // What the [B] of 10.40 forbids: no preparation and a start on a full tail throws.
        Model model;
        model.FillSteps(S::MaxSlices);
        CHECK_THROWS_AS(model.Draw(false, true, false), std::logic_error);
    }
    {
        // E charged it (zpass on); R's view says off: prepared all the same (paid), the counter is paused.
        Model model;
        model.FillSteps(S::MaxSlices);
        model.Draw(E2SB::RenderPrepares(true, false), false, false);
        CHECK(model.SealsOf(V::SealCause::Slices) == 1);
        CHECK(model.ledger.Slices() == 0);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// E2-2b (docs/critical-path-study.md 10.37.2 item 2): the budget pays a packet at a tail's limit; R seals there.

namespace {

enum class Op : std::uint8_t { Draw, Clear, Report, Reset, Wfi };
struct Posted {
    Op op;
    std::uint64_t address;
    std::size_t width;
    bool bit;          ///< the slot's zpass bit (draws and clears)
    bool counter_on;   ///< R's register (the same as E's here)
    bool keep_active;  ///< the counter stays on into the next draw
    std::size_t paid;  ///< packets the budget had spent since the refresh when this one was accepted
};

/// The counts of one adversarial sequence.
struct Round {
    std::size_t accepted{};
    std::size_t refusals{};
    std::array<std::size_t, static_cast<std::size_t>(V::SealCause::Count)> seals_by_cause{};
    std::uint64_t recharged_slices{};
    std::uint64_t recharged_reports{};
};

/// E posts ahead of R (R plays only now and then, and only part of what it was given), the GPU retires nothing between
/// refreshes, and each refresh comes after a refusal (a catch-up: R plays everything first).
Round RunAdversarial(std::uint32_t seed, E2SB::Mode mode, bool diagnose_values, int steps) {
    std::mt19937 rng{seed};
    const auto pick = [&rng](std::uint32_t bound) { return static_cast<std::uint32_t>(rng() % bound); };
    Model model;
    // A ring with a few free slots and a tail part full, sometimes with many reports on it.
    const std::size_t free_slots = 3 + pick(12);
    while (model.ledger.InFlight() < S::MaxPackets - free_slots) {
        model.ledger.Begin(0, 1, model.slot++);
        model.ledger.Pause();
        (void)model.ledger.Seal();
    }
    model.FillSteps(pick(S::MaxSlices));
    for (std::uint32_t i = pick(4) == 0 ? 200 + pick(57) : pick(8); i > 0; --i) {
        model.ledger.AddReport(model.query++, 0x8000 + std::uint64_t{pick(512)} * 4, pick(2) != 0 ? 8 : 4);
    }
    Round round;
    V::SamplesPostBudget budget;
    budget.SetRecharge(E2SB::Recharges(mode, diagnose_values));
    budget.Refresh(model.Pressure(true));
    std::size_t packets_at_refresh = budget.Room().packets;
    std::size_t seals_at_refresh = model.Seals();
    const auto paid = [&] { return packets_at_refresh - budget.Room().packets; };
    std::vector<Posted> queue;
    const auto play = [&](std::size_t count) {
        count = std::min(count, queue.size());
        for (std::size_t i = 0; i < count; ++i) {
            const Posted& posted = queue[i];
            // A Ledger refusal (logic_error) on R is a failure of the budget, reported as one.
            try {
                switch (posted.op) {
                case Op::Draw:
                case Op::Clear:
                    model.Draw(E2SB::RenderPrepares(posted.bit, posted.counter_on), posted.counter_on,
                               posted.keep_active);
                    break;
                case Op::Report:
                    model.Report(posted.address, posted.width);
                    break;
                case Op::Reset:
                    model.Reset();
                    break;
                case Op::Wfi:
                    model.Wfi();
                    break;
                }
            } catch (const std::logic_error& error) {
                FAIL("the Ledger refused on R: " << error.what());
            }
            // The proof of 10.37.2, checked: R never drains, the ring keeps a free slot, and the seals R made since the
            // refresh never outnumber the packets the budget had paid when it accepted this operation.
            REQUIRE(model.drains == 0);
            REQUIRE(model.ledger.InFlight() < S::MaxPackets);
            REQUIRE(model.Seals() - seals_at_refresh <= posted.paid);
        }
        queue.erase(queue.begin(), queue.begin() + static_cast<std::ptrdiff_t>(count));
    };
    const auto pressure = [&model](bool with_regions) { return model.Pressure(with_regions); };
    for (int step = 0; step < steps; ++step) {
        // R plays part of what it was given now and then, on its own (no catch-up, no refresh).
        if (!queue.empty() && pick(8) == 0) {
            play(1 + pick(static_cast<std::uint32_t>(queue.size())));
        }
        // One seed in four is report-heavy (the tail fills with reports before steps); WFIs, which seal a tail with a
        // report, are rare so the tails reach their limits.
        const std::uint32_t kind = pick(1000);
        const bool report_heavy = seed % 4 == 0;
        const Op op = kind < (report_heavy ? 150u : 550u)   ? Op::Draw
                      : kind < (report_heavy ? 200u : 650u) ? Op::Clear
                      : kind < 880                          ? Op::Report
                      : kind < 997                          ? Op::Reset
                                                            : Op::Wfi;
        // Mostly a few disjoint 8-byte regions (no crossing: the tail grows to its limits), now and then the near ones of
        // L4-1 (identical, A / A + 4 of 8 bytes, distinct: crossings seal on R).
        const bool near = pick(report_heavy ? 400 : 10) == 0;
        const std::uint64_t address = near ? 0x8000 + std::uint64_t{pick(24)} * 4 : 0x9000 + std::uint64_t{pick(6)} * 8;
        const std::size_t width = !near || pick(2) != 0 ? 8 : 4;
        const bool counter_on = pick(5) != 0;
        const bool keep_active = pick(3) == 0;
        const bool caught_up = queue.empty();
        const bool bit = E2SB::ChargesSamples(mode, counter_on);
        bool ok = false;
        switch (op) {
        case Op::Draw:
            ok = !bit || budget.TryReserveDraw(caught_up, 0, pressure);
            break;
        case Op::Clear:
            ok = !bit || budget.TryReserveClear(caught_up, 0, pressure);
            break;
        case Op::Report:
            ok = budget.TryReserveQuery(address, width, caught_up, 0, pressure);
            break;
        case Op::Reset:
            ok = budget.TryReserveReset(caught_up, 0, pressure);
            break;
        case Op::Wfi:
            ok = budget.TryReserveWfi(caught_up, 0, pressure);
            if (ok) {
                budget.CommitWfi();
            }
            break;
        }
        if (ok) {
            ++round.accepted;
            queue.push_back({op, address, width, bit, counter_on, keep_active, paid()});
            continue;
        }
        ++round.refusals;
        play(queue.size());
        if (pick(3) == 0 || budget.Room().packets <= V::SamplesPostBudget::Margin + 1) {
            model.RetireAll();
        }
        budget.Refresh(model.Pressure(pick(2) == 0));
        packets_at_refresh = budget.Room().packets;
        seals_at_refresh = model.Seals();
    }
    play(queue.size());
    round.seals_by_cause = model.seals;
    round.recharged_slices = budget.RechargedSlices();
    round.recharged_reports = budget.RechargedReports();
    return round;
}

} // namespace

TEST_CASE("e2_samples_budget E2-2b: R behind the budget seals only after the budget paid, against the real Ledger; the ring "
          "never fills and R never drains (10.37.2 proof)",
          "[e2-samples-budget]") {
    Round total;
    std::size_t refusals_without = 0;
    for (std::uint32_t seed = 1; seed <= 40; ++seed) {
        INFO("seed " << seed);
        const Round round = RunAdversarial(seed, E2SB::Mode::Full, false, 20000);
        total.accepted += round.accepted;
        total.refusals += round.refusals;
        total.recharged_slices += round.recharged_slices;
        total.recharged_reports += round.recharged_reports;
        for (std::size_t i = 0; i < round.seals_by_cause.size(); ++i) {
            total.seals_by_cause[i] += round.seals_by_cause[i];
            // Every seal R made is one SealOnRenderIsDefect lets through with E2-2b in effect (Sync: a posted WFI).
            if (round.seals_by_cause[i] != 0) {
                CHECK_FALSE(V::SealOnRenderIsDefect(static_cast<V::SealCause>(i), true, true));
            }
        }
        // The same sequence without the recharge (e2-2a) refuses more: the recharge is what posts on.
        refusals_without += RunAdversarial(seed, E2SB::Mode::Zpass, false, 20000).refusals;
    }
    // The rounds exercised what they claim: recharges of both kinds, and seals on R at each limit.
    CHECK(total.recharged_slices > 100);
    CHECK(total.recharged_reports > 10);
    CHECK(total.seals_by_cause[static_cast<std::size_t>(V::SealCause::Slices)] > 50);
    CHECK(total.seals_by_cause[static_cast<std::size_t>(V::SealCause::Full)] > 10);
    CHECK(total.seals_by_cause[static_cast<std::size_t>(V::SealCause::Reset)] > 0);
    CHECK(total.seals_by_cause[static_cast<std::size_t>(V::SealCause::Other)] == 0);
    CHECK(total.refusals < refusals_without);
}

TEST_CASE("e2_samples_budget E2-2b: the budget pays one step before the real seal and every 255 steps after; R seals at "
          "257 and every 256",
          "[e2-samples-budget]") {
    Model model;
    model.FillSteps(250); // six steps left in the real tail
    V::SamplesPostBudget budget;
    budget.SetRecharge(E2SB::Recharges(E2SB::Mode::Full, false));
    budget.Refresh(model.Pressure(true));
    const std::size_t packets = budget.Room().packets;
    // 300 draws posted with R not playing any of them.
    for (int i = 0; i < 300; ++i) {
        REQUIRE(budget.TryReserveDraw());
        // The budget pays at the sixth draw (one step left) and at the 261st (255 later).
        CHECK(packets - budget.Room().packets == (i >= 260 ? 2u : i >= 5 ? 1u : 0u));
    }
    CHECK(budget.RechargedSlices() == 2);
    for (int i = 0; i < 300; ++i) {
        model.Draw(true, true, false);
        // R seals at the 7th draw (257th step) and at the 263rd: each after the budget paid for it.
        CHECK(model.SealsOf(V::SealCause::Slices) == (i >= 262 ? 2u : i >= 6 ? 1u : 0u));
        REQUIRE(model.drains == 0);
    }
    CHECK(model.ledger.Slices() == 300 - 6 - 256);
    // Reports: paid one report before the full tail's seal.
    Model reports;
    for (std::size_t i = 0; i < S::MaxReports - 3; ++i) {
        reports.ledger.AddReport(reports.query++, 0x1000, 8); // the same region: no crossing
    }
    V::SamplesPostBudget report_budget;
    report_budget.SetRecharge(true);
    report_budget.Refresh(reports.Pressure(true));
    const std::size_t report_packets = report_budget.Room().packets;
    for (int i = 0; i < 10; ++i) {
        REQUIRE(report_budget.TryReserveQuery(0x1000, 8));
    }
    CHECK(report_budget.RechargedReports() == 1);
    CHECK(report_packets - report_budget.Room().packets == 1);
    for (int i = 0; i < 10; ++i) {
        reports.Report(0x1000, 8);
    }
    CHECK(reports.SealsOf(V::SealCause::Full) == 1);
    CHECK(reports.drains == 0);
}

TEST_CASE("e2_samples_budget E2-2b: a recharge leaves strict room; at its limit the budget refuses without paying",
          "[e2-samples-budget]") {
    V::SamplesPressure pressure;
    pressure.packets = V::SamplesPostBudget::Margin + 2;
    pressure.slices = V::SamplesPostBudget::Margin;
    pressure.reports = V::SamplesPostBudget::Margin;
    pressure.bank_slots = 100;
    pressure.tail_has_report = true;
    {
        V::SamplesPostBudget budget;
        budget.SetRecharge(true);
        budget.Refresh(pressure);
        CHECK(budget.TryReserveDraw()); // pays: Margin + 1 packets left, the step still has strict room
        CHECK(budget.Room().packets == V::SamplesPostBudget::Margin + 1);
        CHECK(budget.Room().slices == S::MaxSlices - 1);
        CHECK(budget.Room().bank_slots == 99);
    }
    {
        // One packet fewer: no recharge, a refusal that costs nothing.
        V::SamplesPressure tight = pressure;
        tight.packets = V::SamplesPostBudget::Margin + 1;
        V::SamplesPostBudget budget;
        budget.SetRecharge(true);
        budget.Refresh(tight);
        CHECK_FALSE(budget.TryReserveDraw());
        CHECK_FALSE(budget.TryReserveClear());
        CHECK_FALSE(budget.TryReserveReset());
        CHECK_FALSE(budget.TryReserveQuery(0x2000, 8));
        CHECK(budget.Room().packets == tight.packets);
        CHECK(budget.Room().slices == tight.slices);
        CHECK(budget.Room().reports == tight.reports);
        CHECK(budget.RechargedSlices() + budget.RechargedReports() == 0);
    }
    {
        // No bank slot for the step: no recharge either.
        V::SamplesPressure no_bank = pressure;
        no_bank.bank_slots = V::SamplesPostBudget::Margin;
        V::SamplesPostBudget budget;
        budget.SetRecharge(true);
        budget.Refresh(no_bank);
        CHECK_FALSE(budget.TryReserveDraw());
        CHECK(budget.Room().packets == no_bank.packets);
    }
    {
        // A reset's zeroing on a full tail: paid, the tail's reports, regions and report flag kept (a superset).
        V::SamplesPressure with_regions = pressure;
        with_regions.regions_known = true;
        with_regions.regions[0] = {0x3000, 8};
        with_regions.region_count = 1;
        V::SamplesPostBudget budget;
        budget.SetRecharge(true);
        budget.Refresh(with_regions);
        CHECK(budget.TryReserveReset());
        CHECK(budget.Room().packets == V::SamplesPostBudget::Margin + 1);
        CHECK(budget.Room().slices == S::MaxSlices - 1);
        CHECK(budget.Room().reports == with_regions.reports);
        CHECK(budget.Room().tail_has_report);
        CHECK(budget.Room().region_count == 1);
        // A report there pays for its full tail and keeps the steps; a crossing one spends its own packet as before.
        V::SamplesPostBudget reports;
        reports.SetRecharge(true);
        with_regions.packets = V::SamplesPostBudget::Margin + 3;
        reports.Refresh(with_regions);
        CHECK(reports.TryReserveQuery(0x3004, 8)); // crosses 0x3000: two packets (the tail of reports, the crossing)
        CHECK(reports.Room().packets == V::SamplesPostBudget::Margin + 1);
        CHECK(reports.Room().reports == S::MaxReports - 1);
        CHECK(reports.Room().slices == with_regions.slices);
        CHECK(reports.Room().region_count == 2);
        CHECK(reports.Room().tail_has_report);
    }
}

TEST_CASE("e2_samples_budget E2-2b: with EDEN_QUERY_SEGMENT_VALUES=1 or without e2-2 the budget refuses at the limit as "
          "before",
          "[e2-samples-budget]") {
    for (const bool diagnose_values : {true, false}) {
        for (const E2SB::Mode mode : {E2SB::Mode::Off, E2SB::Mode::Zpass, E2SB::Mode::Full}) {
            if (mode == E2SB::Mode::Full && !diagnose_values) {
                continue; // the recharge itself
            }
            INFO("mode " << E2SB::Name(mode) << ", diagnose_values " << diagnose_values);
            Model model;
            model.FillSteps(250);
            model.ledger.AddReport(model.query++, 0x1000, 8);
            V::SamplesPostBudget budget;
            budget.SetRecharge(E2SB::Recharges(mode, diagnose_values));
            CHECK_FALSE(budget.Recharging());
            budget.Refresh(model.Pressure(true));
            const std::size_t packets = budget.Room().packets;
            for (int i = 0; i < 5; ++i) {
                REQUIRE(budget.TryReserveDraw());
            }
            CHECK_FALSE(budget.TryReserveDraw());
            CHECK_FALSE(budget.TryReserveReset());
            CHECK(budget.Room().packets == packets);
            CHECK(budget.RechargedSlices() == 0);
        }
    }
    // A budget nobody configured does not recharge (the rasterizer sets it only with e2-2 in effect).
    CHECK_FALSE(V::SamplesPostBudget{}.Recharging());
}

TEST_CASE("e2_samples_budget E2-2b: with the recharge the seal causes it pays are not defects on R; other and a drain still "
          "are",
          "[e2-samples-budget]") {
    for (const V::SealCause cause : {V::SealCause::Slices, V::SealCause::Reset, V::SealCause::Full}) {
        CHECK(V::SealOnRenderIsDefect(cause));
        CHECK_FALSE(V::SealOnRenderIsDefect(cause, false, true));
    }
    CHECK(V::SealOnRenderIsDefect(V::SealCause::Other, false, true));
    CHECK(V::SealOnRenderIsDefect(V::SealCause::Other, true, true));
    CHECK(V::SealOnRenderIsDefect(V::SealCause::Sync, false, true));
    CHECK_FALSE(V::SealOnRenderIsDefect(V::SealCause::Sync, true, true));
    CHECK_FALSE(V::SealOnRenderIsDefect(V::SealCause::Cross, false, true));
    V::CheckSnapshot window{};
    window.samples_seals_posted[static_cast<std::size_t>(V::SealCause::Cross)] = 20;
    window.samples_seals_posted[static_cast<std::size_t>(V::SealCause::Full)] = 1;
    window.samples_seals_posted[static_cast<std::size_t>(V::SealCause::Slices)] = 4;
    window.samples_seals_posted[static_cast<std::size_t>(V::SealCause::Reset)] = 2;
    window.samples_seals_posted[static_cast<std::size_t>(V::SealCause::Other)] = 3;
    CHECK(V::FormatSamplesSeals(window, 2.0, false, true) ==
          "; samples seals in a posted packet: cross 10/s; paid by e2_samples_budget: full 1, slices 4, reset 2; must be "
          "0: other 3; reports without packet 0/s");
    CHECK(V::FormatSamplesSeals(window, 2.0, false) ==
          "; samples seals in a posted packet: cross 10/s; must be 0: full 1, slices 4, reset 2, other 3; reports without "
          "packet 0/s");
}

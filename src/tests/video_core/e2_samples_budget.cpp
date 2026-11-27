// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.37.2 and 10.40 (E2-2): the pure parts of video_core/e2_samples_budget.h and of the
// samples budget (render_view.h SamplesPostBudget), the real headers, against the real Ledger (sample_segments.h). R's
// side is the Vulkan streamer's use of the Ledger (vk_query_cache.cpp) with no GPU: a drain is a failure.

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
          "views differ at a full tail (10.40 [B])",
          "[e2-samples-budget]") {
    // E saw zpass off (the bit is clear, nothing charged); R's view says on. The tail is full.
    {
        Model model;
        model.FillSteps(S::MaxSlices);
        const bool bit = E2SB::ChargesSamples(E2SB::Mode::Zpass, false);
        REQUIRE_FALSE(bit);
        // By the bit (with the register's add): prepared, the tail seals first, and the draw's slice goes in.
        model.Draw(E2SB::RenderPrepares(bit, true), true, false);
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

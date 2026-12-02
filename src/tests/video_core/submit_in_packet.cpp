// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.152 SB3 with the condition of 10.159 ("SB3 e HT"): video_core/submit_in_packet.h, the
// render thread's submission inside a packet and the wait rule of a recorded tick against a stamped one. Run by
// tools/policy-harness (-O2, ASan+UBSan).

#include <cstdint>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/render_thread.h"
#include "video_core/submit_in_packet.h"

namespace {
namespace SIP = VideoCommon::SubmitInPacket;

/// The scheduler as the render thread sees it inside a packet: the open tick, the device's completed tick, and what each
/// wait did. A device wait for a tick that was never submitted would park the render thread forever: it is recorded as a
/// hang instead (the case fails on it).
struct Device {
    Device(std::uint64_t open_, std::uint64_t completed_) : open{open_}, completed{completed_} {}

    std::uint64_t open{};
    std::uint64_t completed{};
    std::vector<SIP::Reason> submits;
    std::vector<std::uint64_t> device_waits;
    std::vector<std::uint64_t> capped_waits;
    bool hang{};

    void Submit(SIP::Reason reason) {
        submits.push_back(reason);
        ++open; // the submitted tick runs; the GPU completes it whenever it is waited for
    }
    void WaitDevice(std::uint64_t tick) {
        device_waits.push_back(tick);
        if (tick >= open) {
            hang = true; // never submitted: the timeline never reaches it
            return;
        }
        completed = tick > completed ? tick : completed;
    }
    template <class Capped>
    SIP::Route Wait(SIP::TickRecord record, SIP::Counters& count, Capped&& capped) {
        return SIP::Wait(
            record, open, SIP::Reason::SamplesCounterDrain, [this](SIP::Reason reason) { Submit(reason); },
            [this](std::uint64_t tick) { WaitDevice(tick); },
            [this, &capped](std::uint64_t tick) {
                capped_waits.push_back(tick);
                capped(tick);
            },
            count);
    }
    SIP::Route Wait(SIP::TickRecord record, SIP::Counters& count) {
        return Wait(record, count, [](std::uint64_t) {});
    }
};

} // namespace

TEST_CASE("policy submit_in_packet: the samples counter submits in the packet only with the policy on and inside a posted packet",
          "[policy-pure]") {
    CHECK(SIP::CounterSubmitsInPacket(SIP::Mode::On, 12));
    CHECK(SIP::CounterSubmitsInPacket(SIP::Mode::On, 1));
    CHECK_FALSE(SIP::CounterSubmitsInPacket(SIP::Mode::On, 0));  // the back, a lent body: Finish as before
    CHECK_FALSE(SIP::CounterSubmitsInPacket(SIP::Mode::Off, 12)); // the default: Finish as before
    CHECK_FALSE(SIP::CounterSubmitsInPacket(SIP::Mode::Off, 0));
    CHECK(static_cast<int>(SIP::Mode::Off) == 0);
    CHECK(static_cast<int>(SIP::Mode::On) == 1);
}

TEST_CASE("policy submit_in_packet: the route of a record by its kind and the open tick", "[policy-pure]") {
    using SIP::Route;
    using SIP::TickRecord;
    CHECK(SIP::RouteFor(TickRecord::Recorded(0), 7) == Route::None);
    CHECK(SIP::RouteFor(TickRecord::Stamped(0), 7) == Route::None);
    CHECK(SIP::RouteFor(TickRecord::Recorded(7), 7) == Route::SubmitThenDevice);
    CHECK(SIP::RouteFor(TickRecord::Recorded(6), 7) == Route::Device);
    CHECK(SIP::RouteFor(TickRecord::Recorded(1), 7) == Route::Device);
    CHECK(SIP::RouteFor(TickRecord::Recorded(8), 7) == Route::Invalid);
    // A stamp goes through the cap whether its tick is open, submitted or past: the cap decides, not the device.
    CHECK(SIP::RouteFor(TickRecord::Stamped(7), 7) == Route::Cap);
    CHECK(SIP::RouteFor(TickRecord::Stamped(6), 7) == Route::Cap);
    CHECK(SIP::RouteFor(TickRecord::Stamped(8), 7) == Route::Cap);
    CHECK(TickRecord::Recorded(3).kind == SIP::TickKind::Recorded);
    CHECK(TickRecord::Stamped(3).kind == SIP::TickKind::Stamped);
    CHECK(TickRecord{}.kind == SIP::TickKind::Stamped); // a record of unknown origin is treated as a stamp
}

TEST_CASE("policy submit_in_packet: a wait for an open recording tick on the render thread submits first and does not hang",
          "[policy-pure]") {
    SIP::Counters count;
    Device device{7, 5};
    const auto record = SIP::TickRecord::Recorded(device.open); // the counter records its copy into the open tick
    CHECK(device.Wait(record, count) == SIP::Route::SubmitThenDevice);
    CHECK_FALSE(device.hang);
    REQUIRE(device.submits.size() == 1);
    CHECK(device.submits[0] == SIP::Reason::SamplesCounterDrain);
    CHECK(device.device_waits == std::vector<std::uint64_t>{7});
    CHECK(device.capped_waits.empty()); // never the cap
    CHECK(device.completed == 7);
    CHECK(device.open == 8);
    CHECK(count.recorded_open.load() == 1);
    CHECK(count.recorded_submitted.load() == 0);
    CHECK(count.stamped.load() == 0);
    CHECK(count.invalid.load() == 0);
}

TEST_CASE("policy submit_in_packet: a recorded tick already submitted is waited for on the device, with no second submission",
          "[policy-pure]") {
    SIP::Counters count;
    Device device{9, 5};
    CHECK(device.Wait(SIP::TickRecord::Recorded(8), count) == SIP::Route::Device);
    CHECK_FALSE(device.hang);
    CHECK(device.submits.empty());
    CHECK(device.device_waits == std::vector<std::uint64_t>{8});
    CHECK(device.capped_waits.empty());
    CHECK(count.recorded_submitted.load() == 1);
    CHECK(count.recorded_open.load() == 0);
}

TEST_CASE("policy submit_in_packet: a stamp is waited for by the cap, not submitted nor waited on the device",
          "[policy-pure]") {
    for (const std::uint64_t tick : {std::uint64_t{6}, std::uint64_t{7}}) {
        INFO(tick);
        SIP::Counters count;
        Device device{7, 5};
        CHECK(device.Wait(SIP::TickRecord::Stamped(tick), count) == SIP::Route::Cap);
        CHECK(device.submits.empty());
        CHECK(device.device_waits.empty());
        CHECK(device.capped_waits == std::vector<std::uint64_t>{tick});
        CHECK(count.stamped.load() == 1);
        CHECK(count.recorded_open.load() == 0);
        CHECK(count.recorded_submitted.load() == 0);
    }
}

TEST_CASE("policy submit_in_packet: tick 0 waits for nothing, of either kind", "[policy-pure]") {
    for (const auto record : {SIP::TickRecord::Recorded(0), SIP::TickRecord::Stamped(0)}) {
        SIP::Counters count;
        Device device{7, 5};
        CHECK(device.Wait(record, count) == SIP::Route::None);
        CHECK(device.submits.empty());
        CHECK(device.device_waits.empty());
        CHECK(device.capped_waits.empty());
        CHECK(count.stamped.load() + count.recorded_open.load() + count.recorded_submitted.load() + count.invalid.load() ==
              0);
    }
}

TEST_CASE("policy submit_in_packet: a recorded tick past the open tick is counted and waited for as before, never on the device",
          "[policy-pure]") {
    SIP::Counters count;
    Device device{7, 5};
    CHECK(device.Wait(SIP::TickRecord::Recorded(9), count) == SIP::Route::Invalid);
    CHECK(count.invalid.load() == 1);
    CHECK_FALSE(device.hang);
    CHECK(device.device_waits.empty());
    CHECK(device.capped_waits == std::vector<std::uint64_t>{9});
}

TEST_CASE("policy submit_in_packet: submitting in the packet publishes no cap and frees no stamp of a later packet (10.159)",
          "[policy-pure]") {
    // The back armed the cap at 5 and stamped staging with the open tick 7 for packet q, which the render thread records
    // later. The render thread, inside packet p < q, records the counter's copy into tick 7 and waits for it.
    VideoCommon::RenderThread::CappedTicks capped;
    capped.Arm(5);
    SIP::Counters count;
    Device device{7, 4};
    const std::uint64_t stamp_for_q = device.open;
    const auto complete = [&device](std::uint64_t tick) { return device.completed >= tick; };
    // The capped wait as the scheduler's: a tick no cap covers lets the waiting thread move the cap (its catch-up hook).
    const auto capped_wait = [&](std::uint64_t tick) {
        if (capped.WaitTarget(tick) == 0) {
            capped.Advance(device.open);
        }
    };
    CHECK(device.Wait(SIP::TickRecord::Recorded(device.open), count, capped_wait) == SIP::Route::SubmitThenDevice);
    CHECK(device.completed == 7); // the device ran tick 7, the stamp's tick included
    CHECK(capped.Cap() == 5);     // ... but no cap was published
    CHECK_FALSE(capped.Free(stamp_for_q, complete)); // q's stamp is not complete for the back: q is not recorded yet
    CHECK(capped.CompleteMark() < stamp_for_q);
    CHECK(count.submits[0].load() == 0); // the counters of SubmitInPacket itself are the scheduler's (NoteSubmit)
    count.NoteSubmit(SIP::Reason::SamplesCounterDrain);
    CHECK(count.submits[static_cast<std::size_t>(SIP::Reason::SamplesCounterDrain)].load() == 1);
    // FN2 (posted_fence=post): a fence's queue inside a posted packet is a reason of its own, counted apart and named.
    count.NoteSubmit(SIP::Reason::Fence);
    CHECK(count.submits[static_cast<std::size_t>(SIP::Reason::Fence)].load() == 1);
    CHECK(count.submits[static_cast<std::size_t>(SIP::Reason::SamplesCounterDrain)].load() == 1);
    CHECK(std::string_view{SIP::REASON_NAMES[static_cast<std::size_t>(SIP::Reason::Fence)]} == "fence");
}

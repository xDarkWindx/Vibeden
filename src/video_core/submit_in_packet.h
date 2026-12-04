// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// docs/critical-path-study.md 10.152 SB3 (foundation, policy submit_in_packet), with the condition of 10.159 ("SB3 e HT"):
// the render thread's submission inside a posted packet, and the two kinds of tick a wait can be for.
//  4. SubmitInPacket(reason): the render thread submits (a Flush, never a Finish) inside a packet while newer packets may be
//     queued. It publishes no cap (only RenderCap::MayPublish, through the scheduler's capped wait, publishes), so nothing the
//     back stamped for a later packet counts as complete for it; counted by reason. The samples counter's Finish in
//     PrepareCounter already submitted there without a name; with submit_in_packet=on its submission is this one (the wait
//     stays, on the recording tick below).
//  5. A tick record says which tick it is. Recorded: read by the thread that records, at the moment it records (exact): a wait
//     for it submits first when the tick is still open and then waits for the device directly, without the cap. Stamped: a
//     tick the back stamped while it prepared a packet the render thread records later: its wait goes through the cap
//     (Scheduler::Wait), as before. The two never mix: the record says which.
// Pure: the scheduler calls Wait with its own submission and waits; the tests drive it alone
// (src/tests/video_core/submit_in_packet.cpp, tools/policy-harness).
namespace VideoCommon::SubmitInPacket {

/// The policy submit_in_packet (core/policy_registry.h SubmitInPacket has the same values).
enum class Mode : std::uint8_t { Off = 0, On = 1 };

/// Why the render thread submits inside a packet.
/// Fence (docs/critical-path-study.md 10.176 item 2, FN2): the queue of a fence the render thread plays from a posted packet
/// (posted_fence=post), with no cap (the fence thread waits for its tick on the device).
enum class Reason : std::uint8_t { SamplesCounterDrain, Fence, HandleTableRead, Count };
inline constexpr std::size_t kReasons = static_cast<std::size_t>(Reason::Count);
inline constexpr std::array<const char*, kReasons> REASON_NAMES{"samples counter drain", "fence", "handle table read"};

/// Who wrote a tick (rule 5).
enum class TickKind : std::uint8_t { Recorded, Stamped };

struct TickRecord {
    std::uint64_t tick{};
    TickKind kind{TickKind::Stamped};

    /// Read by the thread that records, when it records (the scheduler's open tick then).
    [[nodiscard]] static constexpr TickRecord Recorded(std::uint64_t tick) noexcept {
        return {tick, TickKind::Recorded};
    }
    /// Stamped by the back for commands the render thread records later.
    [[nodiscard]] static constexpr TickRecord Stamped(std::uint64_t tick) noexcept {
        return {tick, TickKind::Stamped};
    }
};

/// The samples counter's submission (PrepareCounter, a closed bank whose successor is still in use): inside a posted packet
/// (`playing_packet`, RenderPages::playing_packet of the calling thread) with the policy on it is SubmitInPacket and a wait for
/// its recording tick; otherwise the scheduler's Finish, as before (the back, a lent body, or the policy off).
[[nodiscard]] constexpr bool CounterSubmitsInPacket(Mode mode, std::uint64_t playing_packet) noexcept {
    return mode == Mode::On && playing_packet != 0;
}

/// How a wait for a record goes, with `open_tick` the scheduler's current tick read by the thread that waits.
enum class Route : std::uint8_t {
    None,             ///< tick 0: never recorded, nothing to wait for
    Device,           ///< recorded and already submitted: the device's own wait
    SubmitThenDevice, ///< recorded in the open tick: SubmitInPacket first, then the device's wait
    Cap,              ///< stamped: the scheduler's capped wait, as before
    Invalid,          ///< recorded past the open tick: cannot be (counted, "must be 0"); the capped wait, as before
};

[[nodiscard]] constexpr Route RouteFor(TickRecord record, std::uint64_t open_tick) noexcept {
    if (record.tick == 0) {
        return Route::None;
    }
    if (record.kind == TickKind::Stamped) {
        return Route::Cap;
    }
    if (record.tick > open_tick) {
        return Route::Invalid;
    }
    return record.tick == open_tick ? Route::SubmitThenDevice : Route::Device;
}

/// Relaxed counters, read and reset by the statistics report (BackStats, "Submit in packet" line). Always counted: the
/// path is rare (a submission inside a packet), one fetch_add per event.
struct Counters {
    std::array<std::atomic<std::uint64_t>, kReasons> submits{}; ///< SubmitInPacket, by reason
    std::atomic<std::uint64_t> recorded_open{};      ///< recorded waits that submitted first
    std::atomic<std::uint64_t> recorded_submitted{}; ///< recorded waits whose tick was already submitted
    std::atomic<std::uint64_t> stamped{};            ///< stamped waits, through the cap
    std::atomic<std::uint64_t> invalid{};            ///< recorded ticks past the open tick: must be 0

    void NoteSubmit(Reason reason) noexcept {
        submits[static_cast<std::size_t>(reason)].fetch_add(1, std::memory_order_relaxed);
    }
};
inline Counters counters{};

/// Rule 5 for the thread that records now (the render thread inside a packet): `submit(reason)` is SubmitInPacket,
/// `wait_device(tick)` the device's wait, `wait_capped(tick)` the scheduler's capped wait. Returns the route taken.
template <class Submit, class WaitDevice, class WaitCapped>
Route Wait(TickRecord record, std::uint64_t open_tick, Reason reason, Submit&& submit, WaitDevice&& wait_device,
           WaitCapped&& wait_capped, Counters& count = counters) {
    const Route route = RouteFor(record, open_tick);
    switch (route) {
    case Route::None:
        break;
    case Route::SubmitThenDevice:
        count.recorded_open.fetch_add(1, std::memory_order_relaxed);
        submit(reason);
        wait_device(record.tick);
        break;
    case Route::Device:
        count.recorded_submitted.fetch_add(1, std::memory_order_relaxed);
        wait_device(record.tick);
        break;
    case Route::Cap:
        count.stamped.fetch_add(1, std::memory_order_relaxed);
        wait_capped(record.tick);
        break;
    case Route::Invalid:
        // Nothing fails silently: counted ("must be 0" on the statistics line, logged by the scheduler) and waited for as
        // before, which submits the open tick when it has to.
        count.invalid.fetch_add(1, std::memory_order_relaxed);
        wait_capped(record.tick);
        break;
    }
    return route;
}

} // namespace VideoCommon::SubmitInPacket

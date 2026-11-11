// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The GPU timestamp of query reports (docs/ocarina-walk-design.md 9.1, P-1). Own port of
// zortos293/lichii 2940d9fab (native nanosecond timestamps) and 01ee235c1 (GPU Clocks scales only
// the time since the last present), video_core/gpu_timestamp.h.
//
// Switch 2 titles read the report timestamp as nanoseconds and calibrate it against CPU time
// (grade: claim of the reference; measured here, Normal against Boost lifts the Ocarina walk,
// docs/gpu-contract-inventory.md 7.10.32). With the GPU Clocks setting they see GPU durations
// within a frame shortened, while a timestamp never runs ahead of the CPU clock and trails it by
// less than the time since the last present. Switch 1 titles keep GPU ticks divided by 1, 256 or
// 512, as before.

#pragma once

#include <atomic>

#include "common/common_types.h"
#include "common/settings_enums.h"

namespace Tegra {

/// How much faster Boost and Overclock make native GPU work look.
[[nodiscard]] constexpr u64 NativeClockDivisor(Settings::GpuClock clock) {
    switch (clock) {
    case Settings::GpuClock::Boost:
        return 4;
    case Settings::GpuClock::Overclock:
        return 16;
    default:
        return 1;
    }
}

/// The divisor of the legacy GPU ticks (the behaviour before P-1, for every title).
[[nodiscard]] constexpr u64 LegacyClockDivisor(Settings::GpuClock clock) {
    switch (clock) {
    case Settings::GpuClock::Boost:
        return 256;
    case Settings::GpuClock::Overclock:
        return 512;
    default:
        return 1;
    }
}

/// `native_ns`: nanoseconds since boot, with the time since `present_ns` divided by the clock's
/// divisor; otherwise the legacy GPU ticks. `Timing` gives GetGlobalTimeNs() (a std::chrono
/// duration) and GetGPUTicks().
template <typename Timing>
[[nodiscard]] u64 ReadGpuTimestamp(const Timing& timing, bool native_ns, Settings::GpuClock clock,
                                   u64 present_ns) {
    if (native_ns) {
        const u64 now = static_cast<u64>(timing.GetGlobalTimeNs().count());
        if (now <= present_ns) {
            return now;
        }
        return present_ns + (now - present_ns) / NativeClockDivisor(clock);
    }
    return timing.GetGPUTicks() / LegacyClockDivisor(clock);
}

/// The session state of the timestamp, owned by the GPU and recreated with it each game. Session
/// rule (Walk-D2): once a native channel was initialized, every report of this GPU gets
/// nanoseconds (with the policy at "nanoseconds"), a report of a legacy channel of the same
/// session included. Lock-free: channel init and presents write it, report publication reads it.
class GpuTimestampSession {
public:
    explicit GpuTimestampSession(bool policy_nanoseconds_) : policy_nanoseconds{policy_nanoseconds_} {}

    struct ChannelNote {
        bool first_native; ///< This was the first native channel: log the effective clock once
        bool mixed_abis;   ///< Both ABIs now seen, for the first time: warn once
    };

    ChannelNote NoteChannel(bool native_abi) {
        ChannelNote note{};
        if (native_abi) {
            note.first_native = !native_seen.exchange(true, std::memory_order_relaxed);
        } else {
            legacy_seen.store(true, std::memory_order_relaxed);
        }
        if (native_seen.load(std::memory_order_relaxed) && legacy_seen.load(std::memory_order_relaxed)) {
            note.mixed_abis = !mixed_warned.exchange(true, std::memory_order_relaxed);
        }
        return note;
    }

    /// Reports get nanoseconds: a native channel was seen and the policy asks for them.
    [[nodiscard]] bool Nanoseconds() const {
        return policy_nanoseconds && native_seen.load(std::memory_order_relaxed);
    }

    [[nodiscard]] bool PolicyNanoseconds() const {
        return policy_nanoseconds;
    }

    void NotePresent(u64 now_ns) {
        present_ns.store(now_ns, std::memory_order_relaxed);
    }

    [[nodiscard]] u64 PresentNs() const {
        return present_ns.load(std::memory_order_relaxed);
    }

private:
    const bool policy_nanoseconds;
    std::atomic<bool> native_seen{false};
    std::atomic<bool> legacy_seen{false};
    std::atomic<bool> mixed_warned{false};
    std::atomic<u64> present_ns{0};
};

} // namespace Tegra

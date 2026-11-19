// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/draw-path-plan.md 34 (JIT-CLOCK, guest_counter_read=inline): what the 64-bit JIT's x86-64 backend computes for a
// CNTPCT_EL0 read without calling back (dynarmic a64_emit_x64.cpp, EmitA64GetCNTPCT), and when it may. Pure.
// The plain read is Timing::GetGuestCounterTicks(ScaleClockTicks(high64(rdtsc * cntpct_rdtsc_factor)), native_abi). With
// the scale at 1 (CPU clock multiplier normal, sync_core_speed off) that is high64(rdtsc * factor), then, for a native ABI
// process, (t / CNTFREQ) * f + (t % CNTFREQ) * f / CNTFREQ, which equals floor(t * f / CNTFREQ): one 128-bit product and
// one division, bit-identical to the plain read while t * f / CNTFREQ fits 64 bits (tens of thousands of years of uptime).

#include <cstdint>

#include "core/guest_clock.h"
#include "core/hardware_properties.h"

namespace Core::Timing::InlineCounter {

/// The constants the JIT bakes in. `multiplier` 0: the counter is the scaled host counter itself.
struct Params {
    std::uint64_t factor{};
    std::uint64_t multiplier{};
    std::uint64_t divisor{1};
};

[[nodiscard]] constexpr Params Make(std::uint64_t cntpct_rdtsc_factor, bool native_abi) {
    if (!native_abi) {
        return {cntpct_rdtsc_factor, 0, 1};
    }
    return {cntpct_rdtsc_factor, GetGuestCounterFrequency(true), Hardware::CNTFREQ};
}

/// Why the inline read cannot be used for a JIT, or null when it can. The order is the log's: the first that applies.
[[nodiscard]] constexpr const char* Refusal(bool x86_64_host, bool invariant_counter, bool multicore,
                                            bool sync_core_speed) {
    if (!x86_64_host) {
        return "the host is not x86-64";
    }
    if (!invariant_counter) {
        return "the host counter is not invariant (the clock is not rdtsc)";
    }
    if (!multicore) {
        return "single core (the counter follows the cycle count)";
    }
    if (sync_core_speed) {
        return "sync_core_speed scales the counter by the speed limit";
    }
    return nullptr;
}

#if defined(__SIZEOF_INT128__)
/// The JIT's arithmetic on one rdtsc value, for the tests (compilers with a 128-bit integer).
[[nodiscard]] constexpr std::uint64_t Value(std::uint64_t tsc, const Params& params) {
    using U128 = unsigned __int128;
    const std::uint64_t scaled = static_cast<std::uint64_t>((U128{tsc} * params.factor) >> 64);
    if (params.multiplier == 0) {
        return scaled;
    }
    return static_cast<std::uint64_t>(U128{scaled} * params.multiplier / params.divisor);
}
#endif

} // namespace Core::Timing::InlineCounter

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "core/hardware_properties.h"

namespace Core::Timing {

constexpr u32 GetGuestCounterFrequency(bool native_abi) {
    return native_abi ? 31'250'000U : static_cast<u32>(Hardware::CNTFREQ);
}

// Keep scheduler time in its existing units; convert only counters exposed to guests.
constexpr u64 GetGuestCounterTicks(u64 ticks, bool native_abi) {
    if (!native_abi) {
        return ticks;
    }
    // 31'250'000 / 19'200'000 == 625 / 384 exactly (gcd = 50'000).
    // Dividing by 384 (3 << 7) compiles to shift + multiply with zero hardware divisions.
    constexpr u64 num = 625;
    constexpr u64 den = 384;
    static_assert(GetGuestCounterFrequency(true) * den == Hardware::CNTFREQ * num);
    return (ticks / den) * num + ((ticks % den) * num) / den;
}

} // namespace Core::Timing

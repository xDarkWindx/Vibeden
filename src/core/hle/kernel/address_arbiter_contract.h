// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <bit>
#include "common/common_types.h"
#include "core/hle/kernel/svc_types.h"

namespace Kernel::AddressArbiterContract {
constexpr s32 Low32(s64 value) {
    return std::bit_cast<s32>(static_cast<u32>(value));
}
constexpr bool IsAligned(u64 address, Svc::ArbitrationType type) {
    const u64 alignment = type == Svc::ArbitrationType::WaitIfEqual64 ? 8 : 4;
    return address % alignment == 0;
}
constexpr bool Equal64(s64 current, s64 value) {
    return current == value;
}
constexpr bool Equal32(s32 current, s64 value) {
    return current == Low32(value);
}
constexpr bool Less32(s32 current, s64 value) {
    return current < Low32(value);
}
template <typename ValidRange, typename ReadWord>
bool Read64(u64 address, s64* out, ValidRange&& valid, ReadWord&& read) {
    if (!valid(address, sizeof(s64))) {
        return false;
    }
    *out = std::bit_cast<s64>(read(address));
    return true;
}
} // namespace Kernel::AddressArbiterContract

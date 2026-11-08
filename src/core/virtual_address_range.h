// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <limits>
#include "common/common_types.h"

namespace Core::Memory {
// Retain the existing empty-range behavior: an unaligned base still checks its page.
// The final page is checked without incrementing past the address-space boundary.
template <typename IsValidPage>
bool IsValidAddressRange(u64 base, u64 size, u64 page_size, IsValidPage&& valid) {
    if (size > std::numeric_limits<u64>::max() - base) {
        return false;
    }
    const u64 end = base + size;
    u64 page = base - base % page_size;
    while (page < end) {
        if (!valid(page)) {
            return false;
        }
        if (end - page <= page_size) {
            break;
        }
        page += page_size;
    }
    return true;
}
} // namespace Core::Memory

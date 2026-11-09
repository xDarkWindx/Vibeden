// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <limits>
#include <stdexcept>
#include "common/alignment.h"
#include "common/common_types.h"

namespace VideoCommon {

struct CacheBufferRange {
    DAddr begin;
    DAddr end;
    u32 size;
};

/// Used for both the initial allocation and the overlap union. Never narrow a lost range into a valid allocation.
inline CacheBufferRange CheckedCacheBufferRange(DAddr begin, DAddr end) {
    const u64 size = end - begin;
    if (end < begin || size == 0 || size > (std::numeric_limits<u32>::max)()) {
        throw std::overflow_error("Buffer cache allocation/overlap exceeds supported 32-bit range");
    }
    return {begin, end, static_cast<u32>(size)};
}

inline CacheBufferRange AlignedCacheBufferRange(DAddr addr, u64 size, u64 page) {
    return CheckedCacheBufferRange(Common::AlignDown(addr, page), Common::AlignUp(addr + size, page));
}

} // namespace VideoCommon

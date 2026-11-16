// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#ifdef _MSC_VER
#include <intrin.h>
#endif

#include "common/common_types.h"

namespace Common::X64 {

#ifdef _MSC_VER
/// The counter without the two lfence of FencedRDTSC: it may execute a few instructions early or late against its
/// neighbours. For readers that only need a monotonic stamp, not an ordered one (the guest's CNTPCT reads).
__forceinline static u64 RDTSC() {
    return __rdtsc();
}
__forceinline static u64 FencedRDTSC() {
    _mm_lfence();
    _ReadWriteBarrier();
    const u64 result = __rdtsc();
    _mm_lfence();
    _ReadWriteBarrier();
    return result;
}
#else
static inline u64 RDTSC() {
    u64 eax;
    u64 edx;
    asm volatile("rdtsc\n\t" : "=a"(eax), "=d"(edx));
    return (edx << 32) | eax;
}
static inline u64 FencedRDTSC() {
    u64 eax;
    u64 edx;
    asm volatile("lfence\n\t"
                 "rdtsc\n\t"
                 "lfence\n\t"
                 : "=a"(eax), "=d"(edx));
    return (edx << 32) | eax;
}
#endif

u64 EstimateRDTSCFrequency();

} // namespace Common::X64

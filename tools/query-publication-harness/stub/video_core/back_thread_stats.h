// SPDX-License-Identifier: GPL-3.0-or-later
// Cloud-harness stand-in: the diagnostics are off, which is the production default.
#pragma once
#include "common/common_types.h"
#include "video_core/forced_wait_slice.h"
namespace BackStats {
struct Shared {
    u64 coalesced_delayed{}, coalesced_now{}, fences_signaled{};
    u64 posted_release_at_once{}, posted_release_deferred{}; // XP-1
    VideoCommon::ForcedWaitSlice::TailTotals forced_wait_tail;  // NAF-M
};
inline Shared shared;
inline bool Enabled() { return false; }
inline bool ForcedWaitSliceProbe() { return false; }
inline u64 Stamp() { return 0; }
inline double TicksPerMicrosecond() { return 0.0; }
inline void Add(u64&, u64) {}
} // namespace BackStats

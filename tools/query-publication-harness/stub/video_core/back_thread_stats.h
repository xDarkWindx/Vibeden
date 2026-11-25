// SPDX-License-Identifier: GPL-3.0-or-later
// Cloud-harness stand-in: the diagnostics are off, which is the production default.
#pragma once
#include "common/common_types.h"
#include "video_core/back_stats_selection.h"
#include "video_core/forced_wait_slice.h"
namespace BackStats {
struct Shared {
    u64 coalesced_delayed{}, coalesced_now{}, fences_signaled{};
    u64 fence_batched_ops{}, fence_batch_fences{}; // 32.175
    VideoCommon::ForcedWaitSlice::TailTotals forced_wait_tail;  // NAF-M
};
inline Shared shared;
inline bool Enabled() { return false; }
// docs/back-thread-split-plan.md 3.38: the probes of a level; off as Enabled.
inline bool Probes(VideoCommon::BackStatsSelection::Group, VideoCommon::BackStatsSelection::Level) { return false; }
inline bool ForcedWaitSliceProbe() { return false; }
inline u64 Stamp() { return 0; }
inline double TicksPerMicrosecond() { return 0.0; }
inline void Add(u64&, u64) {}
} // namespace BackStats

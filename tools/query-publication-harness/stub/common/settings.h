// SPDX-License-Identifier: GPL-3.0-or-later
// Cloud-harness stand-in for the three fence-behaviour queries the FenceManager reads.
#pragma once
namespace Settings {
enum class FenceMode { RelaxedDefault, DefaultHigh, Accurate };
inline FenceMode fence_mode = FenceMode::RelaxedDefault;
inline bool IsGPUFenceBehaviorDefault() { return fence_mode != FenceMode::Accurate; }
inline bool IsGPUFenceBehaviorBalanced() { return false; }
inline bool IsGPUFenceBehaviorAccurate() { return fence_mode == FenceMode::Accurate; }
inline bool IsGPULevelHigh() { return fence_mode == FenceMode::DefaultHigh; }
} // namespace Settings

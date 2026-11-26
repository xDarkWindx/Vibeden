// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/critical-path-study.md 10.3: what the diagnostic policy diag_ceiling removes from the Vulkan rasterizer. Pure, so
// the decision is tested without a driver (src/tests/video_core/diag_ceiling.cpp, run by tools/policy-harness). The image
// stays right whatever the mode (traps still serve every read); only read waits may grow.
namespace VideoCommon::DiagCeiling {

/// In the order of the policy's modes (core/policy_registry.h, kDiagCeilingModes).
enum class Mode : unsigned char { Off = 0, EarlyNoFlush = 1 };

/// The early read-back copies are still recorded, but the submit they ask for is not made: they ride the next natural one.
[[nodiscard]] constexpr bool SkipsEarlyCopyFlush(Mode mode) noexcept {
    return mode == Mode::EarlyNoFlush;
}

/// Whether the site flushes: `early_wants_flush` is what RecordEarlyDownloads returned, `other_flush` a flush the site makes
/// for another reason (the listed page copies), which this policy never touches.
[[nodiscard]] constexpr bool Flushes(Mode mode, bool early_wants_flush, bool other_flush) noexcept {
    return other_flush || (early_wants_flush && !SkipsEarlyCopyFlush(mode));
}

/// Whether a flush the early copies asked for was really avoided (counted): they asked, nobody else needed the submit.
[[nodiscard]] constexpr bool CountsSkippedFlush(Mode mode, bool early_wants_flush, bool other_flush) noexcept {
    return early_wants_flush && !other_flush && SkipsEarlyCopyFlush(mode);
}

/// The mode as the policy spells it, for the log line.
[[nodiscard]] constexpr const char* Name(Mode mode) noexcept {
    switch (mode) {
    case Mode::Off:
        return "off";
    case Mode::EarlyNoFlush:
        return "early-no-flush";
    }
    return "off";
}

} // namespace VideoCommon::DiagCeiling

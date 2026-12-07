// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Policy feedback_barrier (core/policy_registry.h, kFeedbackBarrierModes): when a draw that samples the bound depth image
// (TextureCache::CheckFeedbackLoop) ends the render pass. Pure, so the decision is tested without a driver
// (src/tests/video_core/feedback_barrier.cpp, run by tools/policy-harness and the test target).
//
// Why "written" is exact: the end of a render pass records a barrier from the attachment writes to every later shader read
// (Scheduler::EndRenderPass), and the next pass loads the attachment after it. A draw that samples the depth image inside
// a pass that has not written depth or stencil since it began reads what was loaded, already ordered by that barrier;
// ending the pass again orders nothing. Once the pass writes depth or stencil (a draw with depth or stencil writes, a
// depth clear inside the pass, a pass that begins with a clear), the next sampling draw ends it, as "always" does.
namespace VideoCommon::FeedbackBarrier {

/// In the order of the policy's modes.
enum class Mode : unsigned char { Always = 0, Written = 1 };

/// Whether a draw writes depth or stencil, from the registers its pipeline and dynamic state take: depth writes need the
/// depth test (Vulkan disables them without it); any enabled stencil test counts as a write (conservative: the masks and
/// operations are not looked at).
[[nodiscard]] constexpr bool DrawWritesDepthStencil(bool depth_test, bool depth_write, bool stencil_test) noexcept {
    return (depth_test && depth_write) || stencil_test;
}

/// The pass state at its begin: clean unless it begins with a clear or the draw it is begun for writes depth or stencil.
[[nodiscard]] constexpr bool CleanAtBegin(bool begins_with_clear, bool next_draw_writes) noexcept {
    return !begins_with_clear && !next_draw_writes;
}

/// Whether a sampling draw would read only what the pass loaded: no clear waits to be realized (it would begin a pass that
/// writes the attachment), and either no pass is open (the draw's pass loads after the last end barrier) or the open one
/// is clean.
[[nodiscard]] constexpr bool ReadsLoadedDepth(bool clear_pending, bool pass_open, bool pass_clean) noexcept {
    return !clear_pending && (!pass_open || pass_clean);
}

/// Whether CheckFeedbackLoop's barrier ends the render pass.
[[nodiscard]] constexpr bool EndsRenderPass(Mode mode, bool reads_loaded_depth) noexcept {
    return mode == Mode::Always || !reads_loaded_depth;
}

/// The mode as the policy spells it, for the log line.
[[nodiscard]] constexpr const char* Name(Mode mode) noexcept {
    switch (mode) {
    case Mode::Always:
        return "always";
    case Mode::Written:
        return "written";
    }
    return "unknown"; // not a mode of the policy: said, never shown as one
}

} // namespace VideoCommon::FeedbackBarrier

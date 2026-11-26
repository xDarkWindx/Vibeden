// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/draw-path-plan.md 16.1: what the diagnostic policy diag_skip removes from the Vulkan rasterizer. Pure, so the
// decision is tested without a driver (src/tests/video_core/diag_skip.cpp, run by tools/policy-harness). The image is
// wrong on purpose whenever the mode is not Off; the rasterizer says so once at creation.
namespace VideoCommon::DiagSkip {

/// In the order of the policy's modes (core/policy_registry.h, kDiagSkipModes).
enum class Mode : unsigned char { Off = 0, DrawCalls = 1, Draws = 2, DrawsDispatches = 3 };

/// PrepareDraw prepares everything and does not record the draw call (the draw function, the mesh launch).
[[nodiscard]] constexpr bool SkipsDrawCall(Mode mode) noexcept {
    return mode == Mode::DrawCalls;
}
/// Draw and DrawIndirect return at entry. Draw calls are not recorded either, because nothing is prepared.
[[nodiscard]] constexpr bool SkipsDraw(Mode mode) noexcept {
    return mode == Mode::Draws || mode == Mode::DrawsDispatches;
}
/// The entries test this before they carry words, post or lend the draw: with render_thread=on a draw lent to the render
/// thread only to be skipped there measures the lend, not the back without draws (docs/critical-path-study.md 10.27).
[[nodiscard]] constexpr bool SkipsDrawAtEntry(Mode mode) noexcept {
    return SkipsDraw(mode);
}
/// DispatchCompute returns at entry.
[[nodiscard]] constexpr bool SkipsDispatch(Mode mode) noexcept {
    return mode == Mode::DrawsDispatches;
}

/// docs/draw-path-plan.md 21: with a mode that skips the draws no draw creates the display target, so AccelerateDisplay finds no
/// image and the presentation fell back to the CPU path (unswizzle of the framebuffer from guest memory, about 10 ms of every
/// frame on the back thread). The layer leaves that upload out then and shows what it already holds. With `off` and
/// `draw-calls` (every draw is prepared, the target exists) nothing changes, and an image that was found is always used.
[[nodiscard]] constexpr bool SkipsRawFramebufferUpload(Mode mode, bool display_image_found) noexcept {
    return !display_image_found && SkipsDraw(mode);
}

/// The sentence the warning line adds for the modes that change the presentation, with its separator; empty for the others.
[[nodiscard]] constexpr const char* PresentationNote(Mode mode) noexcept {
    return SkipsDraw(mode) ? "; with no image of the framebuffer the presentation shows what its layer already holds and does "
                             "not upload the framebuffer from guest memory (no CPU presentation path, whose cost these modes "
                             "used to include)"
                           : "";
}

/// The mode as the policy spells it (the L4 names), for the log line.
[[nodiscard]] constexpr const char* Name(Mode mode) noexcept {
    switch (mode) {
    case Mode::Off:
        return "off";
    case Mode::DrawCalls:
        return "draw-calls";
    case Mode::Draws:
        return "draws";
    case Mode::DrawsDispatches:
        return "draws-dispatches";
    }
    return "off";
}

/// What the mode removes, for the warning line.
[[nodiscard]] constexpr const char* What(Mode mode) noexcept {
    switch (mode) {
    case Mode::Off:
        return "nothing";
    case Mode::DrawCalls:
        return "the draw calls are not recorded (everything else of each draw is prepared)";
    case Mode::Draws:
        return "Draw and DrawIndirect return at entry";
    case Mode::DrawsDispatches:
        return "Draw, DrawIndirect and DispatchCompute return at entry";
    }
    return "nothing";
}

} // namespace VideoCommon::DiagSkip

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 16.1: the pure decisions of video_core/diag_skip.h. Run by tools/policy-harness (the
// [policy-pure] cases) and by the emulator's test target.

#include <cstring>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "core/policy_registry.h"
#include "video_core/diag_skip.h"

namespace DS = VideoCommon::DiagSkip;

TEST_CASE("policy diag_skip: each mode removes exactly its part of the rasterizer", "[policy-pure]") {
    //                              draw call  draw   dispatch
    CHECK_FALSE(DS::SkipsDrawCall(DS::Mode::Off));
    CHECK_FALSE(DS::SkipsDraw(DS::Mode::Off));
    CHECK_FALSE(DS::SkipsDispatch(DS::Mode::Off));
    CHECK(DS::SkipsDrawCall(DS::Mode::DrawCalls));
    CHECK_FALSE(DS::SkipsDraw(DS::Mode::DrawCalls));
    CHECK_FALSE(DS::SkipsDispatch(DS::Mode::DrawCalls));
    CHECK_FALSE(DS::SkipsDrawCall(DS::Mode::Draws)); // nothing is prepared, so there is no call to leave out
    CHECK(DS::SkipsDraw(DS::Mode::Draws));
    CHECK_FALSE(DS::SkipsDispatch(DS::Mode::Draws));
    CHECK_FALSE(DS::SkipsDrawCall(DS::Mode::DrawsDispatches));
    CHECK(DS::SkipsDraw(DS::Mode::DrawsDispatches));
    CHECK(DS::SkipsDispatch(DS::Mode::DrawsDispatches));
}

TEST_CASE("policy diag_skip: a skipped draw is decided at entry, before it is posted or lent", "[policy-pure]") {
    // docs/critical-path-study.md 10.27: the entries (Draw, DrawIndirect) skip at entry only in the modes without draws;
    // draw-calls prepares every draw and goes the normal way, and a dispatch is not a draw.
    CHECK_FALSE(DS::SkipsDrawAtEntry(DS::Mode::Off));
    CHECK_FALSE(DS::SkipsDrawAtEntry(DS::Mode::DrawCalls));
    CHECK(DS::SkipsDrawAtEntry(DS::Mode::Draws));
    CHECK(DS::SkipsDrawAtEntry(DS::Mode::DrawsDispatches));
}

TEST_CASE("policy diag_skip: the mode order, the names and the warning text follow the registry", "[policy-pure]") {
    namespace P = Core::Policy;
    // The rasterizer casts the projection of the policy to the mode: both enumerations keep the registry's order.
    CHECK(static_cast<unsigned>(P::DiagSkip::Off) == static_cast<unsigned>(DS::Mode::Off));
    CHECK(static_cast<unsigned>(P::DiagSkip::DrawCalls) == static_cast<unsigned>(DS::Mode::DrawCalls));
    CHECK(static_cast<unsigned>(P::DiagSkip::Draws) == static_cast<unsigned>(DS::Mode::Draws));
    CHECK(static_cast<unsigned>(P::DiagSkip::DrawsDispatches) == static_cast<unsigned>(DS::Mode::DrawsDispatches));
    const auto& entry = P::kEntries[P::IndexOf("diag_skip")];
    REQUIRE(entry.modes.size() == 4);
    for (unsigned mode = 0; mode < 4; ++mode) {
        INFO(mode);
        CHECK(entry.modes[mode].name == DS::Name(static_cast<DS::Mode>(mode)));
    }
    CHECK(std::strcmp(DS::What(DS::Mode::Draws), "Draw and DrawIndirect return at entry") == 0);
    CHECK(std::strcmp(DS::What(DS::Mode::DrawCalls),
                      "the draw calls are not recorded (everything else of each draw is prepared)") == 0);
    CHECK(std::strcmp(DS::What(DS::Mode::DrawsDispatches),
                      "Draw, DrawIndirect and DispatchCompute return at entry") == 0);
}

TEST_CASE("policy diag_skip: the raw framebuffer upload is left out only when a skipping mode found no display image",
          "[policy-pure]") {
    // docs/draw-path-plan.md 21: the CPU presentation path is what a mode without draws fell into.
    for (const auto mode : {DS::Mode::Draws, DS::Mode::DrawsDispatches}) {
        CHECK(DS::SkipsRawFramebufferUpload(mode, false));
        CHECK_FALSE(DS::SkipsRawFramebufferUpload(mode, true)); // an image that exists is always presented
        CHECK(std::strlen(DS::PresentationNote(mode)) > 0);
    }
    // Off and draw-calls prepare every draw: the target exists, and when it does not the upload is the honest fallback.
    for (const auto mode : {DS::Mode::Off, DS::Mode::DrawCalls}) {
        CHECK_FALSE(DS::SkipsRawFramebufferUpload(mode, false));
        CHECK_FALSE(DS::SkipsRawFramebufferUpload(mode, true));
        CHECK(std::strcmp(DS::PresentationNote(mode), "") == 0);
    }
    CHECK(std::string{DS::PresentationNote(DS::Mode::Draws)}.starts_with("; with no image of the framebuffer"));
}

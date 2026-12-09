// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The pure decisions of video_core/feedback_barrier.h (policy feedback_barrier). Run by tools/policy-harness (the
// [policy-pure] cases) and by the emulator's test target.

#include <cstring>
#include <catch2/catch_test_macros.hpp>
#include "core/policy_registry.h"
#include "video_core/feedback_barrier.h"

namespace FB = VideoCommon::FeedbackBarrier;

TEST_CASE("policy feedback_barrier: a draw writes depth or stencil with a depth test that writes or any stencil test",
          "[policy-pure]") {
    CHECK_FALSE(FB::DrawWritesDepthStencil(false, false, false));
    CHECK_FALSE(FB::DrawWritesDepthStencil(false, true, false)); // depth writes need the depth test
    CHECK_FALSE(FB::DrawWritesDepthStencil(true, false, false));
    CHECK(FB::DrawWritesDepthStencil(true, true, false));
    for (const bool test : {false, true}) {
        for (const bool write : {false, true}) {
            CHECK(FB::DrawWritesDepthStencil(test, write, true)); // stencil counts as a write
        }
    }
}

TEST_CASE("policy feedback_barrier: a pass is clean at its begin only without a clear and a writing first draw",
          "[policy-pure]") {
    CHECK(FB::CleanAtBegin(false, false));
    CHECK_FALSE(FB::CleanAtBegin(true, false));
    CHECK_FALSE(FB::CleanAtBegin(false, true));
    CHECK_FALSE(FB::CleanAtBegin(true, true));
}

TEST_CASE("policy feedback_barrier: the draw reads loaded depth only with no pending clear and no dirty open pass",
          "[policy-pure]") {
    CHECK(FB::ReadsLoadedDepth(false, false, false)); // no pass: the draw's pass loads after the last end barrier
    CHECK(FB::ReadsLoadedDepth(false, false, true));
    CHECK(FB::ReadsLoadedDepth(false, true, true));
    CHECK_FALSE(FB::ReadsLoadedDepth(false, true, false));
    for (const bool open : {false, true}) {
        for (const bool clean : {false, true}) {
            CHECK_FALSE(FB::ReadsLoadedDepth(true, open, clean)); // a pending clear writes the attachment
        }
    }
}

TEST_CASE("policy feedback_barrier: always ends the pass every time, written only when the read is not of loaded depth",
          "[policy-pure]") {
    CHECK(FB::EndsRenderPass(FB::Mode::Always, false));
    CHECK(FB::EndsRenderPass(FB::Mode::Always, true));
    CHECK(FB::EndsRenderPass(FB::Mode::Written, false));
    CHECK_FALSE(FB::EndsRenderPass(FB::Mode::Written, true));
}

TEST_CASE("policy feedback_barrier: the mode order and the names follow the registry", "[policy-pure]") {
    namespace P = Core::Policy;
    CHECK(static_cast<unsigned>(P::FeedbackBarrier::Always) == static_cast<unsigned>(FB::Mode::Always));
    CHECK(static_cast<unsigned>(P::FeedbackBarrier::Written) == static_cast<unsigned>(FB::Mode::Written));
    const auto& entry = P::kEntries[P::IndexOf("feedback_barrier")];
    REQUIRE(entry.modes.size() == 2);
    for (unsigned mode = 0; mode < 2; ++mode) {
        INFO(mode);
        CHECK(entry.modes[mode].name == FB::Name(static_cast<FB::Mode>(mode)));
    }
    CHECK(std::strcmp(FB::Name(FB::Mode::Written), "written") == 0);
}

TEST_CASE("policy color_feedback: a colour sampling draw reads loaded colour only with no pending clear and no open pass",
          "[policy-pure]") {
    CHECK(FB::ReadsLoadedColor(false, false)); // its pass loads after the last end barrier
    CHECK_FALSE(FB::ReadsLoadedColor(false, true)); // an open pass is taken as written
    CHECK_FALSE(FB::ReadsLoadedColor(true, false)); // a pending clear writes the attachment
    CHECK_FALSE(FB::ReadsLoadedColor(true, true));
}

TEST_CASE("policy color_feedback: guest never ends the pass on its own, written only when the read is not of loaded colour",
          "[policy-pure]") {
    CHECK_FALSE(FB::EndsRenderPassForColor(FB::ColorMode::Guest, false));
    CHECK_FALSE(FB::EndsRenderPassForColor(FB::ColorMode::Guest, true));
    CHECK(FB::EndsRenderPassForColor(FB::ColorMode::Written, false));
    CHECK_FALSE(FB::EndsRenderPassForColor(FB::ColorMode::Written, true));
}

TEST_CASE("policy color_feedback: the mode order and the names follow the registry", "[policy-pure]") {
    namespace P = Core::Policy;
    CHECK(static_cast<unsigned>(P::ColorFeedback::Guest) == static_cast<unsigned>(FB::ColorMode::Guest));
    CHECK(static_cast<unsigned>(P::ColorFeedback::Written) == static_cast<unsigned>(FB::ColorMode::Written));
    const auto& entry = P::kEntries[P::IndexOf("color_feedback")];
    REQUIRE(entry.modes.size() == 2);
    for (unsigned mode = 0; mode < 2; ++mode) {
        INFO(mode);
        CHECK(entry.modes[mode].name == FB::Name(static_cast<FB::ColorMode>(mode)));
    }
    CHECK(std::strcmp(FB::Name(FB::ColorMode::Guest), "guest") == 0);
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/native-shader-gaps.md S16.44: the recipes and the pending bit of video_core/renderer_vulkan/compute_write_order.h.
// The expected masks are written here as Vulkan's numbers, not through the header's names, so that a drift of a name is
// caught too. Run by tools/policy-harness (the [policy-pure] cases) and by the emulator's test target.

#include <catch2/catch_test_macros.hpp>
#include "video_core/renderer_vulkan/compute_write_order.h"

namespace CWO = Vulkan::ComputeWriteOrder;

namespace {
// VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT.
constexpr std::uint32_t kGraphicsComputeTransfer = 0x8000u | 0x800u | 0x1000u;
} // namespace

TEST_CASE("compute write order: the render pass barrier comes once, and only after a dispatch", "[policy-pure]") {
    CWO::Tracker tracker;
    // No dispatch yet: no barrier, however many render passes begin.
    CHECK_FALSE(tracker.TakeRenderPassBarrier());
    CHECK_FALSE(tracker.TakeRenderPassBarrier());
    // Several dispatches before a render pass: one barrier covers them all.
    tracker.NoteDispatch();
    tracker.NoteDispatch();
    tracker.NoteDispatch();
    CHECK(tracker.TakeRenderPassBarrier());
    CHECK_FALSE(tracker.TakeRenderPassBarrier());
    // The next dispatch owes the barrier again.
    tracker.NoteDispatch();
    CHECK(tracker.TakeRenderPassBarrier());
    CHECK_FALSE(tracker.TakeRenderPassBarrier());
}

TEST_CASE("compute write order: the recipes record the masks of the design", "[policy-pure]") {
    // Before every dispatch, direct or indirect: GRAPHICS_COMPUTE_TRANSFER -> DRAW_INDIRECT | COMPUTE_SHADER,
    // MEMORY_WRITE -> MEMORY_READ | MEMORY_WRITE.
    CHECK(CWO::kDispatchBarrier.src_stage == kGraphicsComputeTransfer);
    CHECK(CWO::kDispatchBarrier.dst_stage == (0x2u | 0x800u));
    CHECK(CWO::kDispatchBarrier.src_access == 0x10000u);
    CHECK(CWO::kDispatchBarrier.dst_access == (0x8000u | 0x10000u));
    // Before the render pass after a dispatch: COMPUTE_SHADER -> ALL_GRAPHICS, SHADER_WRITE -> MEMORY_READ | MEMORY_WRITE.
    CHECK(CWO::kRenderPassBarrier.src_stage == 0x800u);
    CHECK(CWO::kRenderPassBarrier.dst_stage == 0x8000u);
    CHECK(CWO::kRenderPassBarrier.src_access == 0x40u);
    CHECK(CWO::kRenderPassBarrier.dst_access == (0x8000u | 0x10000u));
    // WaitForIdle: a pipeline barrier to ALL_COMMANDS, MEMORY_WRITE -> MEMORY_READ | MEMORY_WRITE.
    CHECK(CWO::kWaitForIdle.dst_stage == 0x10000u);
    CHECK(CWO::kWaitForIdle.src_access == 0x10000u);
    CHECK(CWO::kWaitForIdle.dst_access == (0x8000u | 0x10000u));
}

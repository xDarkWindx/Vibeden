// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Order of compute writes on the Vulkan backend (docs/native-shader-gaps.md S16.43 and S16.44): our port of the Vulkan half
// of Frizti/Fritchii 57ed438cdc (cherry-pick of zortos293/Lichii #295, 18cfe85563), behind the L4 policy
// compute_write_order=barrier|legacy (core/policy_registry.h).
//
// Without a declared dependency, Vulkan leaves undefined whether a later draw, an indirect read or the work after a wait for
// idle sees what a dispatch wrote. "barrier" (the default) records:
//   1. before every dispatch, direct or indirect, a barrier from every earlier graphics, compute and transfer write to the
//      indirect-argument read and the compute shader (read and write);
//   2. once after one or more dispatches, before the next render pass begins, a barrier from the compute shader's writes
//      to every graphics stage (Scheduler::BeginRenderPassImpl);
//   3. in WaitForIdle, a pipeline barrier with memory visibility to every later command, instead of an event pair with no
//      memory barrier that was never reset.
// "legacy" records exactly what the backend recorded before: the direct dispatch's narrower barrier, nothing before an
// indirect dispatch, nothing before a render pass, and the event pair in WaitForIdle.
//
// Pure (integers only, no Vulkan include) so that the tests run THE recipes the Vulkan side records. The values are Vulkan's;
// vk_rasterizer.cpp and vk_scheduler.cpp static_assert them against VK_*, so a drift is a compile error.

#include <cstdint>

namespace Vulkan::ComputeWriteOrder {

enum class Mode : std::uint8_t {
    Barrier, ///< the default: the three dependencies above
    Legacy,  ///< the backend before S16.44
};

enum class DispatchForm : std::uint8_t { Direct, Indirect };

/// Vulkan's numeric values of the stages and accesses these barriers use.
namespace Stage {
inline constexpr std::uint32_t DrawIndirect = 0x00000002;  // VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT
inline constexpr std::uint32_t ComputeShader = 0x00000800; // VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
inline constexpr std::uint32_t Transfer = 0x00001000;      // VK_PIPELINE_STAGE_TRANSFER_BIT
inline constexpr std::uint32_t AllGraphics = 0x00008000;   // VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT
inline constexpr std::uint32_t AllCommands = 0x00010000;   // VK_PIPELINE_STAGE_ALL_COMMANDS_BIT
/// vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER.
inline constexpr std::uint32_t GraphicsComputeTransfer = AllGraphics | ComputeShader | Transfer;
} // namespace Stage
namespace Access {
inline constexpr std::uint32_t ShaderWrite = 0x00000040; // VK_ACCESS_SHADER_WRITE_BIT
inline constexpr std::uint32_t MemoryRead = 0x00008000;  // VK_ACCESS_MEMORY_READ_BIT
inline constexpr std::uint32_t MemoryWrite = 0x00010000; // VK_ACCESS_MEMORY_WRITE_BIT
} // namespace Access

/// One vkCmdPipelineBarrier with one VkMemoryBarrier, or none when `record` is false.
struct Barrier {
    bool record;
    std::uint32_t src_stage;
    std::uint32_t dst_stage;
    std::uint32_t src_access;
    std::uint32_t dst_access;

    friend constexpr bool operator==(const Barrier&, const Barrier&) = default;
};

/// 1: the barrier recorded before a dispatch, after RequestOutsideRenderPassOperationContext.
[[nodiscard]] constexpr Barrier DispatchBarrier(Mode mode, DispatchForm form) {
    if (mode == Mode::Legacy) {
        // Before S16.44: the indirect branch recorded no barrier, and the direct one stopped at the compute shader's reads.
        if (form == DispatchForm::Indirect) {
            return {false, 0, 0, 0, 0};
        }
        return {true, Stage::GraphicsComputeTransfer, Stage::ComputeShader, Access::MemoryWrite, Access::MemoryRead};
    }
    // The indirect arguments may come from the work just before (DRAW_INDIRECT covers the read of the arguments), and the
    // write side is ordered too (write after write), which the reference leaves out; same cost.
    return {true, Stage::GraphicsComputeTransfer, Stage::DrawIndirect | Stage::ComputeShader, Access::MemoryWrite,
            Access::MemoryRead | Access::MemoryWrite};
}

/// 2: the barrier recorded before the BeginRenderPass that follows one or more dispatches (TakeRenderPassBarrier).
inline constexpr Barrier kRenderPassBarrier{true, Stage::ComputeShader, Stage::AllGraphics, Access::ShaderWrite,
                                            Access::MemoryRead | Access::MemoryWrite};

/// 3: what WaitForIdle records. The source stages are the ones WaitForIdle lists (they depend on the device), so they are
/// not here. `use_event`: the event pair of before S16.44 (SetEvent and WaitEvents to TOP_OF_PIPE, no memory barrier).
struct WaitForIdleOrder {
    bool use_event;
    std::uint32_t dst_stage;
    std::uint32_t src_access;
    std::uint32_t dst_access;

    friend constexpr bool operator==(const WaitForIdleOrder&, const WaitForIdleOrder&) = default;
};

[[nodiscard]] constexpr WaitForIdleOrder WaitForIdleRecipe(Mode mode) {
    if (mode == Mode::Legacy) {
        return {true, 0, 0, 0};
    }
    return {false, Stage::AllCommands, Access::MemoryWrite, Access::MemoryRead | Access::MemoryWrite};
}

/// The "compute writes pending" bit. State of the thread that records commands into the scheduler (the one that calls
/// Scheduler::Record, the back thread); no lock. It survives a Flush on purpose: the barrier is still owed in the next
/// command buffer, and a pipeline barrier orders against everything earlier in queue submission order.
class Tracker {
public:
    explicit constexpr Tracker(Mode mode_) : mode{mode_} {}

    [[nodiscard]] constexpr Mode GetMode() const {
        return mode;
    }

    /// A dispatch was recorded: the next render pass must see what it wrote.
    constexpr void NoteDispatch() {
        pending = true;
    }

    /// True once after one or more dispatches, then false until the next dispatch; never in legacy.
    [[nodiscard]] constexpr bool TakeRenderPassBarrier() {
        const bool take = pending && mode == Mode::Barrier;
        pending = false;
        return take;
    }

private:
    Mode mode;
    bool pending{};
};

} // namespace Vulkan::ComputeWriteOrder

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Order of compute writes on the Vulkan backend (docs/native-shader-gaps.md S16.43 and S16.44): our port of the Vulkan half
// of Frizti/Fritchii 57ed438cdc (cherry-pick of zortos293/Lichii #295, 18cfe85563). Always on: the policy
// compute_write_order (barrier|legacy) was retired with its promotion (docs/critical-path-study.md 10.7.3).
//
// Without a declared dependency, Vulkan leaves undefined whether a later draw, an indirect read or the work after a wait for
// idle sees what a dispatch wrote. The backend records:
//   1. before every dispatch, direct or indirect, a barrier from every earlier graphics, compute and transfer write to the
//      indirect-argument read and the compute shader (read and write);
//   2. once after one or more dispatches, before the next render pass begins, a barrier from the compute shader's writes
//      to every graphics stage (Scheduler::BeginRenderPassImpl);
//   3. in WaitForIdle, a pipeline barrier with memory visibility to every later command, instead of an event pair with no
//      memory barrier that was never reset.
//
// Pure (integers only, no Vulkan include) so that the tests run THE recipes the Vulkan side records. The values are Vulkan's;
// vk_rasterizer.cpp and vk_scheduler.cpp static_assert them against VK_*, so a drift is a compile error.

#include <cstdint>

namespace Vulkan::ComputeWriteOrder {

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

/// One vkCmdPipelineBarrier with one VkMemoryBarrier.
struct Barrier {
    std::uint32_t src_stage;
    std::uint32_t dst_stage;
    std::uint32_t src_access;
    std::uint32_t dst_access;

    friend constexpr bool operator==(const Barrier&, const Barrier&) = default;
};

/// 1: the barrier recorded before a dispatch, direct or indirect, after RequestOutsideRenderPassOperationContext. The
/// indirect arguments may come from the work just before (DRAW_INDIRECT covers the read of the arguments), and the write
/// side is ordered too (write after write), which the reference leaves out; same cost.
inline constexpr Barrier kDispatchBarrier{Stage::GraphicsComputeTransfer, Stage::DrawIndirect | Stage::ComputeShader,
                                          Access::MemoryWrite, Access::MemoryRead | Access::MemoryWrite};

/// 2: the barrier recorded before the BeginRenderPass that follows one or more dispatches (TakeRenderPassBarrier).
inline constexpr Barrier kRenderPassBarrier{Stage::ComputeShader, Stage::AllGraphics, Access::ShaderWrite,
                                            Access::MemoryRead | Access::MemoryWrite};

/// 3: what WaitForIdle records, a pipeline barrier with memory visibility to every later command. The source stages are
/// the ones WaitForIdle lists (they depend on the device), so they are not here.
struct WaitForIdleOrder {
    std::uint32_t dst_stage;
    std::uint32_t src_access;
    std::uint32_t dst_access;

    friend constexpr bool operator==(const WaitForIdleOrder&, const WaitForIdleOrder&) = default;
};
inline constexpr WaitForIdleOrder kWaitForIdle{Stage::AllCommands, Access::MemoryWrite,
                                               Access::MemoryRead | Access::MemoryWrite};

/// The "compute writes pending" bit. State of the thread that records commands into the scheduler (the one that calls
/// Scheduler::Record, the back thread); no lock. It survives a Flush on purpose: the barrier is still owed in the next
/// command buffer, and a pipeline barrier orders against everything earlier in queue submission order.
class Tracker {
public:
    /// A dispatch was recorded: the next render pass must see what it wrote.
    constexpr void NoteDispatch() {
        pending = true;
    }

    /// True once after one or more dispatches, then false until the next dispatch.
    [[nodiscard]] constexpr bool TakeRenderPassBarrier() {
        const bool take = pending;
        pending = false;
        return take;
    }

private:
    bool pending{};
};

} // namespace Vulkan::ComputeWriteOrder

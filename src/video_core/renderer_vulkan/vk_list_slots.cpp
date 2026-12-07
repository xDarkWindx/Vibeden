// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <cstring>

#include "common/logging.h"
#include "video_core/renderer_vulkan/vk_list_slots.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"

namespace Vulkan {

namespace {

namespace LI = VideoCommon::ListIndirect;

constexpr u32 SlotWordBytes = LI::SlotWords * sizeof(u32);
constexpr u32 ReadbackSlots = 16; // A small capture per recorded command; the front reads a few slots at once

/// Before a write of a slot: synchronize only the source buffer (earlier compute/graphics/transfer writes)
/// and the target slot range (earlier indirect/transfer reads), avoiding global ALL_COMMANDS stalls.
void BarrierBeforeWrite(vk::CommandBuffer cmdbuf, VkBuffer src, VkDeviceSize src_offset,
                        VkDeviceSize src_size, VkBuffer dst, VkDeviceSize dst_offset,
                        VkDeviceSize dst_size) {
    std::array<VkBufferMemoryBarrier, 2> barriers{};
    u32 count = 0;
    if (src != VK_NULL_HANDLE) {
        barriers[count++] = VkBufferMemoryBarrier{
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = src,
            .offset = src_offset,
            .size = src_size,
        };
    }
    if (dst != VK_NULL_HANDLE) {
        barriers[count++] = VkBufferMemoryBarrier{
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_SHADER_READ_BIT |
                             VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = dst,
            .offset = dst_offset,
            .size = dst_size,
        };
    }
    const VkPipelineStageFlags src_stage =
        src != VK_NULL_HANDLE
            ? (vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT)
            : (VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
               VK_PIPELINE_STAGE_TRANSFER_BIT);
    cmdbuf.PipelineBarrier(src_stage, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, {},
                           vk::Span<VkBufferMemoryBarrier>{barriers.data(), count}, {});
}

/// After it: the indirect dispatch/draw, a shader or a copy reads only this slot range.
void BarrierAfterWrite(vk::CommandBuffer cmdbuf, VkBuffer dst, VkDeviceSize dst_offset,
                       VkDeviceSize dst_size) {
    const VkBufferMemoryBarrier barrier{
        .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
        .pNext = nullptr,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_SHADER_READ_BIT |
                         VK_ACCESS_TRANSFER_READ_BIT,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .buffer = dst,
        .offset = dst_offset,
        .size = dst_size,
    };
    cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT,
                           VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
                               VK_PIPELINE_STAGE_TRANSFER_BIT,
                           0, barrier);
}

} // Anonymous namespace

ListSlotBuffer::ListSlotBuffer(MemoryAllocator& memory_allocator_, Scheduler& scheduler_)
    : memory_allocator{memory_allocator_}, scheduler{scheduler_},
      table{std::make_unique<LI::SlotTable>()} {}

ListSlotBuffer::~ListSlotBuffer() = default;

void ListSlotBuffer::Prepare() {
    if (buffer) {
        return;
    }
    buffer = memory_allocator.CreateBuffer(
        VkBufferCreateInfo{
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .size = VkDeviceSize{LI::SlotCount} * SlotBytes,
            .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                     VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = 0,
            .pQueueFamilyIndices = nullptr,
        },
        MemoryUsage::DeviceLocal);
    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([dst = *buffer](vk::CommandBuffer cmdbuf) {
        BarrierBeforeWrite(cmdbuf, VK_NULL_HANDLE, 0, 0, dst, 0, VK_WHOLE_SIZE);
        cmdbuf.FillBuffer(dst, 0, VK_WHOLE_SIZE, 0);
        BarrierAfterWrite(cmdbuf, dst, 0, VK_WHOLE_SIZE);
    });
}

void ListSlotBuffer::Snapshot(VkBuffer src, VkDeviceSize src_offset, u32 count, u32 slot) {
    if (src == VK_NULL_HANDLE || slot >= LI::SlotCount || count == 0 || count > LI::SlotWords) {
        return;
    }
    Prepare();
    draw_built[slot] = false;
    RecordSnapshot(src, src_offset, count, slot);
}

void ListSlotBuffer::RecordSnapshot(VkBuffer src, VkDeviceSize src_offset, u32 count, u32 slot) {
    if (!buffer || src == VK_NULL_HANDLE || slot >= LI::SlotCount || count == 0 || count > LI::SlotWords) {
        return;
    }
    const VkDeviceSize base = VkDeviceSize{slot} * SlotBytes;
    std::array<VkBufferCopy, 4> copies{};
    u32 regions = 0;
    copies[regions++] = VkBufferCopy{src_offset, base, VkDeviceSize{count} * sizeof(u32)};
    if (count == LI::SlotWords) {
        copies[regions++] = VkBufferCopy{src_offset, base + DispatchOffset, 4};
        copies[regions++] = VkBufferCopy{src_offset + 4, base + DispatchOffset + 4, 2};
        copies[regions++] = VkBufferCopy{src_offset + 8, base + DispatchOffset + 8, 2};
    }
    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([src, src_offset, src_size = VkDeviceSize{count} * sizeof(u32), dst = *buffer,
                      base, copies, regions](vk::CommandBuffer cmdbuf) {
        BarrierBeforeWrite(cmdbuf, src, src_offset, src_size, dst, base, SlotBytes);
        cmdbuf.CopyBuffer(src, dst, std::span<const VkBufferCopy>{copies.data(), regions});
        BarrierAfterWrite(cmdbuf, dst, base, SlotBytes);
    });
}

void ListSlotBuffer::SnapshotWords(std::span<const u32> words, u32 slot) {
    if (slot >= LI::SlotCount || words.empty() || words.size() > LI::SlotWords) {
        return;
    }
    Prepare();
    draw_built[slot] = false;
    std::array<u32, LI::SlotWords> raw{};
    std::copy(words.begin(), words.end(), raw.begin());
    const bool grid = words.size() == LI::SlotWords;
    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([dst = *buffer, base = VkDeviceSize{slot} * SlotBytes, raw, grid,
                      count = static_cast<u32>(words.size())](vk::CommandBuffer cmdbuf) {
        BarrierBeforeWrite(cmdbuf, VK_NULL_HANDLE, 0, 0, dst, base, SlotBytes);
        for (u32 k = 0; k < count; ++k) {
            cmdbuf.FillBuffer(dst, base + VkDeviceSize{k} * sizeof(u32), sizeof(u32), raw[k]);
        }
        if (grid) {
            cmdbuf.FillBuffer(dst, base + DispatchOffset, sizeof(u32), raw[0]);
            cmdbuf.FillBuffer(dst, base + DispatchOffset + 4, sizeof(u32), raw[1] & 0xffff);
            cmdbuf.FillBuffer(dst, base + DispatchOffset + 8, sizeof(u32), raw[2] & 0xffff);
        }
        BarrierAfterWrite(cmdbuf, dst, base, SlotBytes);
    });
}

void ListSlotBuffer::CopyWord(u32 slot, u32 word, VkBuffer dst, VkDeviceSize dst_offset) {
    if (dst == VK_NULL_HANDLE || slot >= LI::SlotCount || word >= LI::SlotWords) {
        return;
    }
    Prepare();
    const VkBufferCopy copy{VkDeviceSize{slot} * SlotBytes + VkDeviceSize{word} * sizeof(u32), dst_offset, sizeof(u32)};
    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([src = *buffer, dst, copy](vk::CommandBuffer cmdbuf) {
        // Source slot already had BarrierAfterWrite(TRANSFER_WRITE -> TRANSFER_READ). Scope barriers
        // strictly to the 4-byte destination word instead of stalling the whole GPU with ALL_COMMANDS.
        const VkBufferMemoryBarrier before{
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = dst,
            .offset = copy.dstOffset,
            .size = copy.size,
        };
        cmdbuf.PipelineBarrier(
            vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, 0, before);
        cmdbuf.CopyBuffer(src, dst, copy);
        const VkBufferMemoryBarrier after{
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = dst,
            .offset = copy.dstOffset,
            .size = copy.size,
        };
        cmdbuf.PipelineBarrier(
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT, 0,
            after);
    });
}

void ListSlotBuffer::Read(std::span<const u32> slots, std::span<u32> words) {
    std::fill(words.begin(), words.end(), 0U);
    if (!buffer) {
        LOG_ERROR(Render_Vulkan, "[ListIndirect] slots read before any snapshot: zero words");
        return;
    }
    if (!readback) {
        readback = memory_allocator.CreateBuffer(
            VkBufferCreateInfo{
                .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .size = VkDeviceSize{ReadbackSlots} * SlotWordBytes,
                .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                .queueFamilyIndexCount = 0,
                .pQueueFamilyIndices = nullptr,
            },
            MemoryUsage::Download);
    }
    for (size_t first = 0; first < slots.size(); first += ReadbackSlots) {
        const size_t count = (std::min<size_t>)(ReadbackSlots, slots.size() - first);
        std::array<VkBufferCopy, ReadbackSlots> copies{};
        for (size_t i = 0; i < count; ++i) {
            copies[i] = VkBufferCopy{VkDeviceSize{slots[first + i]} * SlotBytes, VkDeviceSize{i} * SlotWordBytes,
                                     SlotWordBytes};
        }
        scheduler.RequestOutsideRenderPassOperationContext();
        scheduler.Record([src = *buffer, dst = *readback, copies, count](vk::CommandBuffer cmdbuf) {
            const VkBufferMemoryBarrier before{
                .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .buffer = src,
                .offset = 0,
                .size = VK_WHOLE_SIZE,
            };
            cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                                   before);
            cmdbuf.CopyBuffer(src, dst, std::span<const VkBufferCopy>{copies.data(), count});
            const VkBufferMemoryBarrier after{
                .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .buffer = dst,
                .offset = 0,
                .size = VK_WHOLE_SIZE,
            };
            cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, after);
        });
        scheduler.Finish();
        readback.Invalidate();
        const size_t bytes = (std::min<size_t>)(count * SlotWordBytes, words.size_bytes() - first * SlotWordBytes);
        std::memcpy(words.data() + first * LI::SlotWords, readback.Mapped().data(), bytes);
    }
}

std::pair<VkBuffer, VkDeviceSize> ListSlotBuffer::DispatchArguments(u32 slot) const {
    return {buffer ? *buffer : VkBuffer{VK_NULL_HANDLE}, VkDeviceSize{slot} * SlotBytes + DispatchOffset};
}

void ListSlotBuffer::SnapshotDraw(VkBuffer src, VkDeviceSize src_offset, u32 slot, LI::DrawWords words) {
    if (src == VK_NULL_HANDLE || slot >= LI::SlotCount || words.count >= LI::DrawCallWords ||
        words.first >= LI::DrawCallWords) {
        return;
    }
    Prepare();
    draw_words[slot] = words;
    draw_built[slot] = true;
    RecordSnapshotDraw(src, src_offset, slot, words);
}

void ListSlotBuffer::RecordSnapshotDraw(VkBuffer src, VkDeviceSize src_offset, u32 slot, LI::DrawWords words) {
    if (!buffer || src == VK_NULL_HANDLE || slot >= LI::SlotCount || words.count >= LI::DrawCallWords ||
        words.first >= LI::DrawCallWords) {
        return;
    }
    const VkDeviceSize base = VkDeviceSize{slot} * SlotBytes;
    // Raw words, VkDrawIndirectCommand ({count, 1, first, 0}), and VkDrawMeshTasksIndirectCommandEXT ({count, 1, 1}).
    const std::array<VkBufferCopy, 4> copies{
        VkBufferCopy{src_offset, base, VkDeviceSize{LI::DrawCallWords} * sizeof(u32)},
        VkBufferCopy{src_offset + VkDeviceSize{words.count} * sizeof(u32), base + DrawOffset, sizeof(u32)},
        VkBufferCopy{src_offset + VkDeviceSize{words.first} * sizeof(u32), base + DrawOffset + 8, sizeof(u32)},
        VkBufferCopy{src_offset + VkDeviceSize{words.count} * sizeof(u32), base + MeshDrawOffset, sizeof(u32)},
    };
    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([src, src_offset, dst = *buffer, copies, base](vk::CommandBuffer cmdbuf) {
        BarrierBeforeWrite(cmdbuf, src, src_offset, VkDeviceSize{LI::DrawCallWords} * sizeof(u32),
                           dst, base, SlotBytes);
        cmdbuf.CopyBuffer(src, dst, std::span<const VkBufferCopy>{copies});
        cmdbuf.FillBuffer(dst, base + DrawOffset + 4, sizeof(u32), 1);
        cmdbuf.FillBuffer(dst, base + DrawOffset + 12, sizeof(u32), 0);
        cmdbuf.FillBuffer(dst, base + MeshDrawOffset + 4, sizeof(u32) * 2, 1);
        BarrierAfterWrite(cmdbuf, dst, base, SlotBytes);
    });
}

void ListSlotBuffer::SnapshotDrawWords(std::span<const u32, 2> raw, u32 slot, LI::DrawWords words) {
    if (slot >= LI::SlotCount || words.count >= LI::DrawCallWords || words.first >= LI::DrawCallWords) {
        return;
    }
    Prepare();
    draw_words[slot] = words;
    draw_built[slot] = true;
    const std::array<u32, 6> values{raw[0], raw[1], raw[words.count], 1U, raw[words.first], 0U};
    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([dst = *buffer, base = VkDeviceSize{slot} * SlotBytes, values](vk::CommandBuffer cmdbuf) {
        BarrierBeforeWrite(cmdbuf, VK_NULL_HANDLE, 0, 0, dst, base, SlotBytes);
        cmdbuf.FillBuffer(dst, base, sizeof(u32), values[0]);
        cmdbuf.FillBuffer(dst, base + 4, sizeof(u32), values[1]);
        for (u32 k = 0; k < 4; ++k) {
            cmdbuf.FillBuffer(dst, base + DrawOffset + VkDeviceSize{k} * sizeof(u32), sizeof(u32), values[2 + k]);
        }
        cmdbuf.FillBuffer(dst, base + MeshDrawOffset, sizeof(u32), values[2]);
        cmdbuf.FillBuffer(dst, base + MeshDrawOffset + 4, sizeof(u32) * 2, 1);
        BarrierAfterWrite(cmdbuf, dst, base, SlotBytes);
    });
}

std::optional<LI::DrawWords> ListSlotBuffer::DrawCommand(u32 slot) const {
    if (slot >= LI::SlotCount || !draw_built[slot]) {
        return std::nullopt;
    }
    return draw_words[slot];
}

std::pair<VkBuffer, VkDeviceSize> ListSlotBuffer::DrawArguments(u32 slot) const {
    return {buffer ? *buffer : VkBuffer{VK_NULL_HANDLE}, VkDeviceSize{slot} * SlotBytes + DrawOffset};
}

std::pair<VkBuffer, VkDeviceSize> ListSlotBuffer::MeshDrawArguments(u32 slot) const {
    return {buffer ? *buffer : VkBuffer{VK_NULL_HANDLE}, VkDeviceSize{slot} * SlotBytes + MeshDrawOffset};
}

} // namespace Vulkan

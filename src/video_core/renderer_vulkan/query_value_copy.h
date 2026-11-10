// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <vulkan/vulkan_core.h>

namespace Vulkan {

/// The dependency between two copies of query values (inventory 7.5.40 part 2, 7.5-B9): a transfer write that
/// must be visible to, and ordered before, the next transfer write. Two copies to overlapping destination bytes in
/// consecutive commands (the values of two packets, or of two streamers, at one guest address) are a write-after-write
/// conflict: without this the order the writes land in is not defined, and the older value can win. The barriers
/// QueryCacheRuntime::Barriers records around the whole synchronization are the complementary scopes (they order the
/// copies against the work before and after them, not against each other).
inline constexpr VkMemoryBarrier QUERY_VALUE_COPY_BARRIER{
    .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
    .pNext = nullptr,
    .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
    .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
};

/// Records the copy of query values into each destination buffer, a barrier before EVERY copy command (also when one
/// call groups several destination buffers: the copies of one group do not depend on each other, but the first of each
/// depends on whatever wrote the same bytes before). `CommandBuffer` is a vk::CommandBuffer, or the recorder a test
/// supplies; `destinations[i].first` is the destination buffer of `copies[i]`, a list of VkBufferCopy.
template <typename CommandBuffer, typename Destinations, typename Copies>
void RecordQueryValueCopies(CommandBuffer& cmdbuf, VkBuffer src_buffer, const Destinations& destinations,
                            const Copies& copies) {
    const std::size_t size = destinations.size();
    for (std::size_t i = 0; i < size; i++) {
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                               QUERY_VALUE_COPY_BARRIER);
        cmdbuf.CopyBuffer(src_buffer, destinations[i].first, copies[i]);
    }
}

} // namespace Vulkan

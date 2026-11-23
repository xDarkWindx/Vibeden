// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>
#include <span>
#include <utility>

#include "common/common_types.h"
#include "video_core/gpu_written_list_indirect.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {

class MemoryAllocator;
class Scheduler;

/// docs/critical-path-study.md 8.6, SL-5 (gpu_written_lists=indirect): the back's slots for carried command list words
/// (video_core/gpu_written_list_indirect.h). Own port of xDarkWindx/xLichx 1d471c6 Nx2ListSlots (renderer_vulkan/
/// nx2_list_slots.h), without its owed words (inline uploads of carried words are read back on the front, counted) and
/// without its check copies (gpu_list_reads=verify compares on the front, DmaPusher::VerifyCarriedEntry).
///
/// A slot is SlotBytes of device-local memory: the entry's words as the host GPU found them at the entry's place (raw),
/// and at DispatchOffset the same three as DispatchNativeCompute takes a grid: width, height & 0xffff, depth & 0xffff
/// (a VkDispatchIndirectCommand). Every recording is the back's (or the front's with the back drained, Read), outside a
/// render pass, between full barriers.
class ListSlotBuffer {
public:
    static constexpr u32 SlotBytes = 32;
    static constexpr u32 DispatchOffset = 16;

    explicit ListSlotBuffer(MemoryAllocator& memory_allocator_, Scheduler& scheduler_);
    ~ListSlotBuffer();

    [[nodiscard]] VideoCommon::ListIndirect::SlotTable& Table() {
        return *table;
    }

    /// Records the copy of the `count` words at `src_offset` of `src` (the buffer cache's, synchronized) into `slot`.
    void Snapshot(VkBuffer src, VkDeviceSize src_offset, u32 count, u32 slot);
    /// Records `words`, read on the CPU, into `slot` the same way (the fallback when the cache gives no buffer).
    void SnapshotWords(std::span<const u32> words, u32 slot);
    /// Records the copy of word `word` of `slot` to `dst_offset` of `dst` (an owed word landing in the buffer cache).
    void CopyWord(u32 slot, u32 word, VkBuffer dst, VkDeviceSize dst_offset);
    /// The raw words of `slot_ids`, three a slot, once the host GPU wrote them: submits and waits.
    void Read(std::span<const u32> slot_ids, std::span<u32> words);
    /// The buffer and offset of `slot`'s VkDispatchIndirectCommand; a null buffer before any snapshot.
    [[nodiscard]] std::pair<VkBuffer, VkDeviceSize> DispatchArguments(u32 slot) const;

private:
    /// The slots' buffer, created on first use and filled with zeros (the upper halves of height and depth stay 0).
    void Prepare();

    MemoryAllocator& memory_allocator;
    Scheduler& scheduler;
    std::unique_ptr<VideoCommon::ListIndirect::SlotTable> table;
    vk::Buffer buffer;
    vk::Buffer readback; ///< Read's, host-visible
};

} // namespace Vulkan

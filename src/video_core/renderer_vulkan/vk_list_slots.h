// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <memory>
#include <optional>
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
/// at DispatchOffset the same three as DispatchNativeCompute takes a grid: width, height & 0xffff, depth & 0xffff
/// (a VkDispatchIndirectCommand), and for the draw kind at DrawOffset a VkDrawIndirectCommand built from the two words:
/// the vertex count, one instance, the first vertex, instance 0. Every recording is the back's (or the front's with the
/// back drained, Read), outside a render pass, between full barriers.
class ListSlotBuffer {
public:
    static constexpr u32 SlotBytes = 64;
    static constexpr u32 DispatchOffset = 16;
    static constexpr u32 DrawOffset = 32;
    static constexpr u32 MeshDrawOffset = 48;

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

    /// The draw kind: Snapshot of two words, and `slot`'s draw command built from them by the host GPU (`words`).
    void SnapshotDraw(VkBuffer src, VkDeviceSize src_offset, u32 slot, VideoCommon::ListIndirect::DrawWords words);
    /// The same from two words read on the CPU (the fallback when the cache gives no buffer).
    void SnapshotDrawWords(std::span<const u32, 2> raw, u32 slot, VideoCommon::ListIndirect::DrawWords words);
    /// The words `slot`'s draw command was built from; none when the last snapshot of the slot was not a draw's. The
    /// back's (with the render thread, also the render thread's with the back parked).
    [[nodiscard]] std::optional<VideoCommon::ListIndirect::DrawWords> DrawCommand(u32 slot) const;
    /// The buffer and offset of `slot`'s VkDrawIndirectCommand.
    [[nodiscard]] std::pair<VkBuffer, VkDeviceSize> DrawArguments(u32 slot) const;
    /// The buffer and offset of `slot`'s VkDrawMeshTasksIndirectCommandEXT ({count, 1, 1}).
    [[nodiscard]] std::pair<VkBuffer, VkDeviceSize> MeshDrawArguments(u32 slot) const;

    [[nodiscard]] bool HasBuffer() const noexcept {
        return static_cast<bool>(buffer);
    }
    void MarkDrawCommand(u32 slot, VideoCommon::ListIndirect::DrawWords words) noexcept {
        if (slot < VideoCommon::ListIndirect::SlotCount) {
            draw_words[slot] = words;
            draw_built[slot] = true;
        }
    }
    void ClearDrawCommand(u32 slot) noexcept {
        if (slot < VideoCommon::ListIndirect::SlotCount) {
            draw_built[slot] = false;
        }
    }
    /// R-thread recording of Snapshot / SnapshotDraw (buffer already created; draw_words already set by E).
    void RecordSnapshot(VkBuffer src, VkDeviceSize src_offset, u32 count, u32 slot);
    void RecordSnapshotDraw(VkBuffer src, VkDeviceSize src_offset, u32 slot,
                            VideoCommon::ListIndirect::DrawWords words);

private:
    /// The slots' buffer, created on first use and filled with zeros (the upper halves of height and depth stay 0).
    void Prepare();

    MemoryAllocator& memory_allocator;
    Scheduler& scheduler;
    std::unique_ptr<VideoCommon::ListIndirect::SlotTable> table;
    vk::Buffer buffer;
    vk::Buffer readback; ///< Read's, host-visible
    /// Per slot: whether its draw command is built, and from which words (index 0 unused when not built).
    std::array<VideoCommon::ListIndirect::DrawWords, VideoCommon::ListIndirect::SlotCount> draw_words{};
    std::array<bool, VideoCommon::ListIndirect::SlotCount> draw_built{};
};

} // namespace Vulkan

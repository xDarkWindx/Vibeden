// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <atomic>
#include <bit>
#include <cstddef>
#include <cstring>
#include <variant>
#include <vector>
#include "common/assert.h"
#include "common/common_types.h"
#include "video_core/draw_sides.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {

class Device;
class Scheduler;

struct DescriptorAddress {
    VkDeviceAddress address;
    VkDeviceSize range;
    VkFormat format;
};

union DescriptorUpdateEntry {
    DescriptorUpdateEntry() = default;
    // The whole entry is zeroed and only the member's value bytes are copied: an image or address entry has 4 bytes of
    // padding and a texel buffer 16, and draws compare payloads with memcmp (GraphicsPipeline's reuse of the last
    // descriptor payload). Padding copied from the temporary made equal descriptors compare different.
    DescriptorUpdateEntry(VkDescriptorImageInfo image_) noexcept {
        static_assert(sizeof(DescriptorUpdateEntry) == 24);
        static_assert(offsetof(VkDescriptorImageInfo, imageLayout) == 16 && sizeof(VkImageLayout) == 4);
        raw_words[0] = std::bit_cast<u64>(image_.sampler);
        raw_words[1] = std::bit_cast<u64>(image_.imageView);
        raw_words[2] = static_cast<u64>(static_cast<u32>(image_.imageLayout));
    }
    DescriptorUpdateEntry(VkDescriptorBufferInfo buffer_) noexcept {
        static_assert(sizeof(VkDescriptorBufferInfo) == sizeof(DescriptorUpdateEntry));
        buffer = buffer_;
    }
    DescriptorUpdateEntry(VkBufferView texel_buffer_) noexcept {
        raw_words[0] = std::bit_cast<u64>(texel_buffer_);
        raw_words[1] = 0;
        raw_words[2] = 0;
    }
    DescriptorUpdateEntry(DescriptorAddress address_) noexcept {
        static_assert(offsetof(DescriptorAddress, format) == 16 && sizeof(VkFormat) == 4);
        raw_words[0] = address_.address;
        raw_words[1] = address_.range;
        raw_words[2] = static_cast<u64>(static_cast<u32>(address_.format));
    }
    std::monostate empty{};
    VkDescriptorImageInfo image;
    VkDescriptorBufferInfo buffer;
    VkBufferView texel_buffer;
    DescriptorAddress address;
    u64 raw_words[3];
};

/// docs/draw-path-plan.md 26 (PD-1b, item 4): a cursor of its own over the entries a draw acquired, for the side that does not
/// use the queue's cursor (the texture side, which under draw_sides=parallel runs on another thread than the buffer side,
/// whose buffer cache writes through the queue). It has the additions PushImageDescriptors uses, with the queue's probes.
/// Made by UpdateDescriptorQueue::RangeWriter at the offset of a range (video_core/draw_split.h).
class DescriptorRangeWriter {
public:
    DescriptorRangeWriter(DescriptorUpdateEntry* draw_start_, DescriptorUpdateEntry* cursor_) noexcept
        : draw_start{draw_start_}, cursor{cursor_} {}

    /// Where the next entry goes.
    [[nodiscard]] const DescriptorUpdateEntry* Cursor() const noexcept {
        return cursor;
    }
    /// Where it is, in entries from the start of the draw (the range self-check reads it).
    [[nodiscard]] size_t OffsetInDraw() const noexcept {
        return static_cast<size_t>(cursor - draw_start);
    }

    void AddEntries(const void* entries, size_t count) {
        VideoCommon::DrawSides::QueueAdd(count);
        std::memcpy(cursor, entries, count * sizeof(DescriptorUpdateEntry));
        cursor += count;
    }

    void AddSampledImage(VkImageView image_view, VkSampler sampler) {
        VideoCommon::DrawSides::QueueAdd();
        *(cursor++) = VkDescriptorImageInfo{
            .sampler = sampler,
            .imageView = image_view,
            .imageLayout = VK_IMAGE_LAYOUT_GENERAL,
        };
    }

    void AddImage(VkImageView image_view) {
        VideoCommon::DrawSides::QueueAdd();
        *(cursor++) = VkDescriptorImageInfo{
            .sampler = VK_NULL_HANDLE,
            .imageView = image_view,
            .imageLayout = VK_IMAGE_LAYOUT_GENERAL,
        };
    }

private:
    DescriptorUpdateEntry* draw_start;
    DescriptorUpdateEntry* cursor;
};

class UpdateDescriptorQueue final {
    // This should be plenty for the vast majority of cases. Most desktop platforms only
    // provide up to 3 swapchain images.
    static constexpr size_t FRAMES_IN_FLIGHT = 8;

public:
    static constexpr size_t GUEST_FRAME_PAYLOAD_SIZE = 0x80000;
    /// A frame's slice grows (doubling) up to this many times its initial size when it overflows.
    static constexpr size_t MAX_PAYLOAD_GROWTH = 4;
    static constexpr size_t COMPUTE_FRAME_PAYLOAD_SIZE = 0x20000;

    explicit UpdateDescriptorQueue(const Device& device_, size_t frame_payload_size_,
                                   bool supports_descriptor_buffer_ = false);
    ~UpdateDescriptorQueue();

    [[nodiscard]] bool UsesDescriptorBuffer() const noexcept {
        return use_descriptor_buffer;
    }

    void TickFrame();
    void Acquire(Scheduler& scheduler, size_t required_entries = 0,
                 bool use_descriptor_buffer_ = false) {
        VideoCommon::DrawSides::SharedWrite(VideoCommon::DrawSides::Site::QueueAcquire);
        use_descriptor_buffer = supports_descriptor_buffer && use_descriptor_buffer_;
        static constexpr size_t DEFAULT_REQUIRED_ENTRIES = 0x400;
        const size_t reserve = required_entries > 0 ? required_entries : DEFAULT_REQUIRED_ENTRIES;
        DEBUG_ASSERT_MSG(reserve < frame_payload_size, "Descriptor reservation {} >= frame capacity {}",
                         reserve, frame_payload_size);
        const size_t used = static_cast<size_t>(payload_cursor - payload_start);
        if (used + reserve >= frame_payload_size) [[unlikely]] {
            AcquireSlow(scheduler, used, reserve);
        }
        draw_start = payload_cursor;
        draw_reserved = reserve;
        upload_start = payload_cursor;
    }
    /// docs/draw-path-plan.md 29.9 (PD2-E4-B2): whether an Acquire of `required_entries` stays inside the frame's slice (no
    /// wait for the worker, no reallocation of the payload posted draws point into).
    [[nodiscard]] bool Fits(size_t required_entries) const noexcept {
        const size_t reserve = required_entries > 0 ? required_entries : 0x400;
        return static_cast<size_t>(payload_cursor - payload_start) + reserve < frame_payload_size;
    }

    const DescriptorUpdateEntry* UpdateData() const noexcept {
        return upload_start;
    }

    /// Bumps on ring wrap, overflow reset, and reallocation so callers know cached ring pointers may be stale.
    [[nodiscard]] u64 Generation() const noexcept {
        return generation.load(std::memory_order_acquire);
    }

    /// Where the next entry goes (the entries added since a call to this start there).
    [[nodiscard]] const DescriptorUpdateEntry* Cursor() const noexcept {
        return payload_cursor;
    }

    /// docs/draw-path-plan.md 24.3 (PD-1a, draw_sides=split): the entries of a draw are written by ranges, not by one cursor.
    /// SeekInDraw puts the cursor at an entry offset inside the entries the last Acquire reserved (the ranges come from
    /// video_core/draw_split.h and tile the pipeline's entries); OffsetInDraw says where it is; EndDrawRanges leaves it
    /// where the legacy order leaves it when every entry of the draw was written, so that the next Acquire starts there.
    void SeekInDraw(size_t offset) noexcept {
        DEBUG_ASSERT_MSG(offset <= draw_reserved, "Descriptor range offset {} past the {} entries reserved", offset,
                         draw_reserved);
        payload_cursor = draw_start + offset;
    }
    [[nodiscard]] size_t OffsetInDraw() const noexcept {
        return static_cast<size_t>(payload_cursor - draw_start);
    }
    /// A writer of its own at an entry offset inside the entries the last Acquire reserved; the queue's cursor does not move
    /// (docs/draw-path-plan.md 26).
    [[nodiscard]] DescriptorRangeWriter RangeWriter(size_t offset) noexcept {
        DEBUG_ASSERT_MSG(offset <= draw_reserved, "Descriptor range offset {} past the {} entries reserved", offset,
                         draw_reserved);
        return DescriptorRangeWriter{draw_start, draw_start + offset};
    }
    /// docs/draw-path-plan.md 29 (PD-2 E4b): the first entry of the draw Acquire reserved (a posted draw's texture side writes
    /// its ranges there from the render thread, through its own DescriptorRangeWriter).
    [[nodiscard]] DescriptorUpdateEntry* DrawStart() const noexcept {
        return draw_start;
    }
    void EndDrawRanges(size_t total) noexcept {
        DEBUG_ASSERT_MSG(total <= draw_reserved, "Descriptor draw of {} entries past the {} reserved", total,
                         draw_reserved);
        payload_cursor = draw_start + total;
    }
    /// Payload self-check (full statistics level only): the first `count` entries of the draw hold a pattern that no entry
    /// a side writes can equal, and CountUnwritten says how many still do after the sides ran.
    void FillUnwritten(size_t count) noexcept;
    [[nodiscard]] size_t CountUnwritten(size_t count) const noexcept;

    /// Appends count entries copied from raw entry bytes (entries written before, see Cursor).
    void AddEntries(const void* entries, size_t count) {
        VideoCommon::DrawSides::QueueAdd(count);
        std::memcpy(payload_cursor, entries, count * sizeof(DescriptorUpdateEntry));
        payload_cursor += count;
    }

    void AddSampledImage(VkImageView image_view, VkSampler sampler) {
        VideoCommon::DrawSides::QueueAdd();
        *(payload_cursor++) = VkDescriptorImageInfo{
            .sampler = sampler,
            .imageView = image_view,
            .imageLayout = VK_IMAGE_LAYOUT_GENERAL,
        };
    }

    void AddImage(VkImageView image_view) {
        VideoCommon::DrawSides::QueueAdd();
        *(payload_cursor++) = VkDescriptorImageInfo{
            .sampler = VK_NULL_HANDLE,
            .imageView = image_view,
            .imageLayout = VK_IMAGE_LAYOUT_GENERAL,
        };
    }

    void AddBuffer(VkBuffer buffer, VkDeviceSize offset, VkDeviceSize size) {
        VideoCommon::DrawSides::QueueAdd();
        *(payload_cursor++) = VkDescriptorBufferInfo{
            .buffer = buffer,
            .offset = offset,
            .range = size,
        };
    }

    void AddBuffer(VkBuffer buffer, VkDeviceAddress base_address, VkDeviceSize offset,
                   VkDeviceSize size) {
        if (!use_descriptor_buffer) {
            AddBuffer(buffer, offset, size);
            return;
        }
        VideoCommon::DrawSides::QueueAdd();
        *(payload_cursor++) = DescriptorAddress{
            .address = base_address == 0 ? 0 : base_address + offset,
            .range = base_address == 0 ? VK_WHOLE_SIZE : size,
            .format = VK_FORMAT_UNDEFINED,
        };
    }

    void AddTexelBuffer(VkBufferView texel_buffer) {
        VideoCommon::DrawSides::QueueAdd();
        *(payload_cursor++) = texel_buffer;
    }

    void AddTexelBuffer(VkBufferView texel_buffer, VkDeviceAddress base_address,
                        VkDeviceSize offset, VkDeviceSize size, VkFormat format) {
        if (!use_descriptor_buffer) {
            AddTexelBuffer(texel_buffer);
            return;
        }
        VideoCommon::DrawSides::QueueAdd();
        *(payload_cursor++) = DescriptorAddress{
            .address = base_address == 0 ? 0 : base_address + offset,
            .range = base_address == 0 ? VK_WHOLE_SIZE : size,
            .format = format,
        };
    }

private:
    void AcquireSlow(Scheduler& scheduler, size_t used, size_t reserve);

    const Device& device;
    size_t frame_payload_size;
    const size_t max_frame_payload_size;
    const bool supports_descriptor_buffer;
    bool use_descriptor_buffer{false};
    std::atomic<u64> generation{0};
    size_t frame_index{0};
    DescriptorUpdateEntry* payload_cursor = nullptr;
    DescriptorUpdateEntry* payload_start = nullptr;
    DescriptorUpdateEntry* draw_start = nullptr; ///< where the last Acquire put upload_start, writable
    size_t draw_reserved = 0;                    ///< the entries that Acquire reserved for the draw
    const DescriptorUpdateEntry* upload_start = nullptr;
    std::vector<DescriptorUpdateEntry> payload;
};

// TODO: should these be separate classes instead?
using GuestDescriptorQueue = UpdateDescriptorQueue;
using ComputePassDescriptorQueue = UpdateDescriptorQueue;

} // namespace Vulkan

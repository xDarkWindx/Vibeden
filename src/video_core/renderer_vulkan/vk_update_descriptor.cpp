// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <variant>
#include <boost/container/static_vector.hpp>

#include "common/assert.h"
#include "common/logging.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_update_descriptor.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {

UpdateDescriptorQueue::UpdateDescriptorQueue(const Device& device_, size_t frame_payload_size_,
                                             bool supports_descriptor_buffer_)
    : device{device_}, frame_payload_size{frame_payload_size_},
      max_frame_payload_size{frame_payload_size_ * MAX_PAYLOAD_GROWTH},
      supports_descriptor_buffer{supports_descriptor_buffer_},
      payload(frame_payload_size_ * FRAMES_IN_FLIGHT)
{
    payload_start = payload.data();
    payload_cursor = payload.data();
}

UpdateDescriptorQueue::~UpdateDescriptorQueue() = default;

void UpdateDescriptorQueue::TickFrame() {
    if (++frame_index >= FRAMES_IN_FLIGHT) {
        frame_index = 0;
        generation.fetch_add(1, std::memory_order_release);
    }
    payload_start = payload.data() + frame_index * frame_payload_size;
    payload_cursor = payload_start;
}

void UpdateDescriptorQueue::AcquireSlow(Scheduler& scheduler, size_t used, size_t reserve) {
    // The worker reads this slice until it has run the commands recorded with it: wait for it.
    // Every recorded command has run then, so nothing points into the payload and it may grow.
    // Fortune's Weave writes over a million descriptors a frame (buffer-backed texture arrays of
    // hundreds of records per draw) and overflowed twice per frame, each time stalling the GPU
    // thread until the worker drained; a bigger slice stops the overflows.
    scheduler.WaitWorker();
    generation.fetch_add(1, std::memory_order_release);
    if (frame_payload_size < max_frame_payload_size) {
        frame_payload_size *= 2;
        payload.assign(frame_payload_size * FRAMES_IN_FLIGHT, DescriptorUpdateEntry{});
        payload_start = payload.data() + frame_index * frame_payload_size;
        LOG_INFO(Render_Vulkan, "Descriptor payload grown to {} entries per frame (used={}, reserve={})",
                 frame_payload_size, used, reserve);
    } else {
        LOG_WARNING(Render_Vulkan, "Payload overflow (used={}, reserve={}, capacity={})",
                    used, reserve, frame_payload_size);
    }
    payload_cursor = payload_start;
}

namespace {
// A byte pattern for the unwritten check: the first word of a written entry is a handle, a pointer or an address, never
// eight of these bytes.
constexpr unsigned char UNWRITTEN_BYTE = 0xa5;
} // Anonymous namespace

void UpdateDescriptorQueue::FillUnwritten(size_t count) noexcept {
    std::memset(static_cast<void*>(draw_start), UNWRITTEN_BYTE, count * sizeof(DescriptorUpdateEntry));
}

size_t UpdateDescriptorQueue::CountUnwritten(size_t count) const noexcept {
    size_t unwritten = 0;
    for (size_t index = 0; index < count; ++index) {
        const auto* const bytes = reinterpret_cast<const unsigned char*>(draw_start + index);
        bool all_pattern = true;
        for (size_t i = 0; i < sizeof(DescriptorUpdateEntry); ++i) {
            if (bytes[i] != UNWRITTEN_BYTE) {
                all_pattern = false;
                break;
            }
        }
        unwritten += all_pattern ? 1 : 0;
    }
    return unwritten;
}

} // namespace Vulkan

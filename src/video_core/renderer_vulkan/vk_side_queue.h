// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <mutex>
#include <span>
#include <vector>

#include "common/common_types.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {

class Device;
class MasterSemaphore;

/// Dedicated graphics-family side queue for host read-back buffer copies (adapted from
/// Frizti/Fritchii vk_side_queue.h for Vibeden's dedicated present queue + async render thread).
///
/// Ordering invariants:
///  - Each side submission waits on the master timeline at `main_tick` (stage TRANSFER), ensuring
///    the newest main-queue write covering the copied bytes is complete and visible.
///  - Every subsequent main submission with `host_tick > main_tick` waits on this side semaphore
///    (MasterSemaphore::RequireSide) until completed, preventing later main writes from clobbering
///    the source buffer while the side copy is still reading it.
///  - `main_tick` waits never decrease across side submissions so an older writer never sits behind
///    a newer main-tick wait while main submissions between them wait for the later side copy.
class SideQueue {
public:
    struct Copy {
        VkBuffer src;
        VkBuffer dst;
        VkBufferCopy region;
    };

    explicit SideQueue(const Device& device, MasterSemaphore& master);
    ~SideQueue();

    SideQueue(const SideQueue&) = delete;
    SideQueue& operator=(const SideQueue&) = delete;

    /// Records and submits `copies` waiting only for `main_tick` on the master timeline.
    /// Returns the side timeline value to wait for, or 0 if not submitted (caller falls back to main).
    [[nodiscard]] u64 Submit(u64 main_tick, std::span<const Copy> copies);

    [[nodiscard]] bool IsDone(u64 value);
    [[nodiscard]] u64 RefreshDone();
    void Wait(u64 value);

    struct Stats {
        u64 submitted;
        u64 raised;
        u64 slow_waits;
        u64 not_queued;
    };
    [[nodiscard]] Stats TakeStats();

private:
    struct Slot {
        VkCommandBuffer cmdbuf{};
        u64 value{};
    };

    const Device& device;
    MasterSemaphore& master;
    vk::CommandPool pool;
    vk::CommandBuffers cmdbufs;
    vk::Semaphore semaphore;
    std::mutex mutex;
    std::vector<Slot> slots;
    size_t next_slot{};
    u64 next_value{1};
    u64 last_main_tick{0};
    std::atomic<u64> known{0};
    std::atomic<u64> submitted_count{0};
    std::atomic<u64> raised{0};
    std::atomic<u64> slow_waits{0};
    std::atomic<u64> not_queued{0};
};

} // namespace Vulkan

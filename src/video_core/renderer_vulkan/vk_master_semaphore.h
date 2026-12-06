// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <queue>
#include <vector>

#include "common/common_types.h"
#include "common/polyfill_thread.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Vulkan {

class Device;

class MasterSemaphore {
    using Waitable = std::pair<u64, vk::Fence>;

public:
    explicit MasterSemaphore(const Device& device);
    ~MasterSemaphore();

    /// Returns the current logical tick.
    [[nodiscard]] u64 CurrentTick() const noexcept {
        return current_tick.load(std::memory_order_acquire);
    }

    /// Returns the last known GPU tick.
    [[nodiscard]] u64 KnownGpuTick() const noexcept {
        return gpu_tick.load(std::memory_order_acquire);
    }

    /// Returns true when a tick has been hit by the GPU.
    [[nodiscard]] bool IsFree(u64 tick) const noexcept {
        return KnownGpuTick() >= tick;
    }

    /// Advance to the logical tick and return the old one
    [[nodiscard]] u64 NextTick() noexcept {
        return current_tick.fetch_add(1, std::memory_order_release);
    }

    /// Refresh the known GPU tick
    void Refresh();

    /// Waits for a tick to be hit on the GPU
    void Wait(u64 tick);

    /// As Wait, for at most `timeout_ns`: false when it timed out. Without timeline semaphores it waits as Wait and
    /// returns true (no timed wait there: the fence thread's tick has none).
    [[nodiscard]] bool WaitFor(u64 tick, u64 timeout_ns);

    /// Submits the device graphics queue, updating the tick as necessary
    VkResult SubmitQueue(vk::CommandBuffer& cmdbuf, vk::CommandBuffer& upload_cmdbuf,
                         VkSemaphore signal_semaphore, VkSemaphore wait_semaphore, u64 host_tick);

    /// The newest tick vkQueueSubmit has actually submitted on the main graphics queue.
    [[nodiscard]] u64 QueueSubmittedTick() const noexcept {
        return queue_submitted_tick.load(std::memory_order_acquire);
    }

    /// Raw handle of the master timeline semaphore (VK_NULL_HANDLE without timeline semaphores).
    [[nodiscard]] VkSemaphore TimelineHandle() const noexcept {
        return semaphore ? *semaphore : VK_NULL_HANDLE;
    }

    void SetSideSemaphore(const vk::Semaphore* side) noexcept {
        side_semaphore.store(side, std::memory_order_release);
    }

    void RequireSide(u64 value, u64 after_tick, u64 submitted);

    struct SideStats {
        u64 waits;
        u64 unsubmitted;
    };
    [[nodiscard]] SideStats TakeSideStats() noexcept {
        return SideStats{
            .waits = side_main_waits.exchange(0, std::memory_order_relaxed),
            .unsubmitted = side_unsubmitted.exchange(0, std::memory_order_relaxed),
        };
    }

private:
    VkResult SubmitQueueTimeline(vk::CommandBuffer& cmdbuf, vk::CommandBuffer& upload_cmdbuf,
                                 VkSemaphore signal_semaphore, VkSemaphore wait_semaphore,
                                 u64 host_tick);
    VkResult SubmitQueueFence(vk::CommandBuffer& cmdbuf, vk::CommandBuffer& upload_cmdbuf,
                              VkSemaphore signal_semaphore, VkSemaphore wait_semaphore,
                              u64 host_tick);

    void WaitThread(std::stop_token token);

    vk::Fence GetFreeFence();

private:
    const Device& device;             ///< Device.
    vk::Semaphore semaphore;          ///< Timeline semaphore.
    std::atomic<const vk::Semaphore*> side_semaphore{nullptr};
    struct SideWait {
        u64 value;
        u64 after_tick;
    };
    std::mutex side_mutex;
    std::vector<SideWait> side_waits;
    std::atomic<u64> side_pending{0};
    u64 side_submitted{0};
    std::atomic<u64> side_main_waits{0};
    std::atomic<u64> queue_submitted_tick{0};
    std::atomic<u64> side_unsubmitted{0};
    u64 side_reported{0};
    [[nodiscard]] u64 SideWaitValue(u64 host_tick, VkSemaphore& side_handle);
    alignas(64) std::atomic<u64> gpu_tick{0};     ///< Current known GPU tick.
    alignas(64) std::atomic<u64> current_tick{1}; ///< Current logical tick.
    alignas(64) std::mutex wait_mutex;
    std::mutex free_mutex;
    std::condition_variable_any wait_cv;
    std::queue<Waitable> wait_queue;  ///< Queue for the fences to be waited on by the wait thread.
    std::deque<vk::Fence> free_queue; ///< Holds available fences for submission.
    std::jthread debug_thread;        ///< Debug thread to workaround validation layer bugs.
    std::jthread wait_thread;         ///< Helper thread that waits for submitted fences.
};

} // namespace Vulkan

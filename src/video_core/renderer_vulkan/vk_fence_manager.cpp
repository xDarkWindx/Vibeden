// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <memory>

#include "video_core/lot_census.h"
#include "video_core/render_pages.h"
#include "video_core/submit_in_packet.h"
#include "video_core/renderer_vulkan/vk_buffer_cache.h"
#include "video_core/renderer_vulkan/vk_fence_manager.h"
#include "video_core/renderer_vulkan/vk_query_cache.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_texture_cache.h"
// FenceManager::PopAsyncFlushes hands the texture cache a lambda (BC3-B7: the buffer cache is told of the buffers it downloads),
// so TextureCache::PopAsyncFlushes is a member template that this translation unit instantiates: its definition is needed here.
#include "video_core/texture_cache/texture_cache.h"
#include "video_core/vulkan_common/vulkan_device.h"

namespace Vulkan {

InnerFence::InnerFence(Scheduler& scheduler_, bool is_stubbed_)
    : FenceBase{is_stubbed_}, scheduler{scheduler_} {}

InnerFence::~InnerFence() = default;

void InnerFence::Queue() {
    if (is_stubbed) {
        return;
    }
    // Get the current tick so we can wait for it
    wait_tick = scheduler.CurrentTick();
    const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::FenceQueue}; // EDEN_LOT_CENSUS (SB1)
    if (VideoCommon::RenderPages::playing_packet != 0) {
        // docs/critical-path-study.md 10.176 item 2 (FN2, posted_fence=post): a fence the render thread plays inside a posted
        // packet submits as SubmitInPacket (a Flush, no cap), counted by its reason; the fence thread waits for its tick on
        // the device without the cap, so the tick read above is exact.
        (void)scheduler.SubmitInPacket(VideoCommon::SubmitInPacket::Reason::Fence);
        return;
    }
    scheduler.Flush();
}

bool InnerFence::IsSignaled() const {
    if (is_stubbed) {
        return true;
    }
    return scheduler.IsFree(wait_tick);
}

void InnerFence::Wait() {
    if (is_stubbed) {
        return;
    }
    const VideoCommon::BackStats::WaitOriginScope origin{VideoCommon::GpuWaitOrigins::Origin::Fence}; // GW
    scheduler.Wait(wait_tick);
}

FenceManager::FenceManager(VideoCore::RasterizerInterface& rasterizer_, Tegra::GPU& gpu_,
                           TextureCache& texture_cache_, BufferCache& buffer_cache_,
                           QueryCache& query_cache_, const Device& device_, Scheduler& scheduler_)
    : GenericFenceManager{rasterizer_, gpu_, texture_cache_, buffer_cache_, query_cache_},
      scheduler{scheduler_} {}

Fence FenceManager::CreateFence(bool is_stubbed) {
    return std::make_shared<InnerFence>(scheduler, is_stubbed);
}

void FenceManager::QueueFence(Fence& fence) {
    fence->Queue();
}

bool FenceManager::IsFenceSignaled(Fence& fence) const {
    return fence->IsSignaled();
}

void FenceManager::WaitFence(Fence& fence) {
    fence->Wait();
}

} // namespace Vulkan

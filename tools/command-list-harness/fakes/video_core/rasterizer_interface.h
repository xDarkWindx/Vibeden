// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <functional>
#include <optional>
#include <span>
#include "common/common_types.h"
#include "video_core/gpu_written_list.h"
#include "video_core/gpu_written_list_indirect.h"
#include "video_core/query_cache/types.h"
#include "video_core/list_diag/cmd.h"
#include "video_core/cache_types.h"
#include "video_core/fence_wait_stats.h"
namespace Tegra { class MemoryManager; }
namespace VideoCore {
class RasterizerInterface { public:
    virtual ~RasterizerInterface()=default;
    // docs/gpu-produced-data-plan.md 15.25 and 15.59: the GPU-written command list reads. The base class answers "not
    // implemented" exactly as the real RasterizerInterface does; a test that wants them overrides these.
    [[nodiscard]] virtual bool SupportsGpuWrittenLists() const { return false; }
    [[nodiscard]] virtual std::optional<VideoCommon::GpuWrittenList::EntryRead> ReadGpuWrittenList(
        std::span<const VideoCommon::GpuWrittenList::Chunk>, std::span<const u8>, std::span<u8>) { return std::nullopt; }
    [[nodiscard]] virtual std::optional<VideoCommon::GpuWrittenList::SnapshotTaken> TakeGpuWrittenListSnapshot(
        std::span<const VideoCommon::GpuWrittenList::Chunk>, u64, VideoCommon::GpuWrittenList::ListSnapshot&) { return std::nullopt; }
    // The puller's PublishRelease (docs/draw-path-plan.md 27 and 30.3): the base class refuses the device address, as the
    // real one does, and Query is a no-op unless a test overrides it.
    virtual void Query(GPUVAddr, VideoCommon::QueryType, VideoCommon::QueryPropertiesFlags, u32, u32) {}
    [[nodiscard]] virtual bool QueryAtDevice(DAddr, VideoCommon::QueryType, VideoCommon::QueryPropertiesFlags, u32, u32) { return false; }
    // docs/critical-path-study.md 8.6, SL-5: no list slots here, as the real base class (every entry reads as cut).
    [[nodiscard]] virtual VideoCommon::ListIndirect::SlotTable* ListSlots() { return nullptr; }
    virtual void SnapshotListWords(GPUVAddr, u32, u32) {}
    virtual void SnapshotListDraw(GPUVAddr, u32, VideoCommon::ListIndirect::DrawWords) {}
    virtual void ReadListSlots(std::span<const u32>, std::span<u32> words) { std::fill(words.begin(), words.end(), 0U); }
    virtual bool SupportsCommandCapture() const { return false; }
    virtual void CaptureCommandList(const std::shared_ptr<VideoCommon::CmdDiag::Session>&,const std::shared_ptr<VideoCommon::CmdDiag::Request>&,const std::shared_ptr<Tegra::MemoryManager>&) {}
    virtual bool MustFlushRegion(DAddr,u64,VideoCommon::CacheType) { return false; }
    virtual void FlushRegion(DAddr,u64,VideoCommon::CacheType) {}
    virtual void SignalFence(std::function<void()> f) { f(); }
    virtual void SignalReference() {} virtual void WaitForIdle() {} virtual void InvalidateGPUCache() {}
    // docs/speed-round.md V1.2: the native acquire releases or forces the fences; a test that counts them overrides this.
    virtual void ReleaseFences(bool) {}
    virtual std::optional<VideoCommon::FenceWaitStats::FenceWork> PendingFenceWork() { return std::nullopt; }
};
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <functional>
#include <optional>
#include "video_core/list_diag/cmd.h"
#include "video_core/cache_types.h"
#include "video_core/fence_wait_stats.h"
namespace Tegra { class MemoryManager; }
namespace VideoCore {
class RasterizerInterface { public:
    virtual ~RasterizerInterface()=default;
    virtual bool SupportsCommandCapture() const { return false; }
    virtual void CaptureCommandList(const std::shared_ptr<VideoCommon::CmdDiag::Session>&,const std::shared_ptr<VideoCommon::CmdDiag::Request>&,const std::shared_ptr<Tegra::MemoryManager>&) {}
    virtual bool MustFlushRegion(DAddr,u64,VideoCommon::CacheType) { return false; }
    virtual void FlushRegion(DAddr,u64,VideoCommon::CacheType) {}
    virtual void SignalFence(std::function<void()> f) { f(); }
    virtual void SignalReference() {} virtual void WaitForIdle() {} virtual void InvalidateGPUCache() {}
    // docs/speed-round.md V1.2: the native acquire releases or forces the fences; a test that counts them overrides this.
    virtual void ReleaseFences(bool) {}
    virtual std::optional<VideoCommon::FenceWaitStats::FenceWork> FenceWorkForStats() { return std::nullopt; }
};
}

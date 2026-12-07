// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once
#include <algorithm>
#include <memory>

#include <functional>
#include <optional>
#include <span>
#include <utility>
#include "video_core/buffer_cache/verify_uniform_write_log.h"
#include "common/common_types.h"
#include "common/polyfill_thread.h"
#include "common/settings.h"
#include "video_core/cache_types.h"
#include "video_core/engines/fermi_2d.h"
#include "video_core/fence_wait_stats.h"
#include "video_core/gpu.h"
#include "video_core/gpu_written_list.h"
#include "video_core/gpu_written_list_indirect.h"
#include "video_core/held_write_answer.h"
#include "video_core/query_cache/types.h"
#include "video_core/rasterizer_download_area.h"

namespace Tegra {
class MemoryManager;
namespace Engines {
class AccelerateDMAInterface;
}
namespace Control {
struct ChannelState;
}
} // namespace Tegra

namespace VideoCommon::CmdDiag { struct Request; struct Session; }
namespace Tegra { class MemoryManager; }

namespace VideoCore {

enum class LoadCallbackStage {
    Prepare,
    Build,
    Complete,
};
using DiskResourceLoadCallback = std::function<void(LoadCallbackStage, std::size_t, std::size_t)>;

class RasterizerInterface {
public:
    virtual ~RasterizerInterface() = default;

    /// Dispatches a draw invocation
    virtual void Draw(bool is_indexed, u32 instance_count) = 0;

    /// Dispatches an indirect draw invocation
    virtual void DrawIndirect() {}

    /// Dispatches an draw texture invocation
    virtual void DrawTexture() = 0;

    /// Clear the current framebuffer
    virtual void Clear(u32 layer_count) = 0;

    /// Dispatches a compute shader invocation
    virtual void DispatchCompute() = 0;

    /// Resets the counter of a query
    virtual void ResetCounter(VideoCommon::QueryType type) = 0;

    /// Records a GPU query and caches it
    virtual void Query(GPUVAddr gpu_addr, VideoCommon::QueryType type,
                       VideoCommon::QueryPropertiesFlags flags, u32 payload, u32 subreport) = 0;

    /// docs/draw-path-plan.md 30.3 (C3-B2): Query at a device address the caller translated (a puller release the split's
    /// front noted, bound to that translation). Returns false when the backend cannot: the caller queries by GPU address.
    [[nodiscard]] virtual bool QueryAtDevice([[maybe_unused]] DAddr device_addr,
                                             [[maybe_unused]] VideoCommon::QueryType type,
                                             [[maybe_unused]] VideoCommon::QueryPropertiesFlags flags,
                                             [[maybe_unused]] u32 payload, [[maybe_unused]] u32 subreport) {
        return false;
    }

    /// Signal an uniform buffer binding
    virtual void BindGraphicsUniformBuffer(size_t stage, u32 index, GPUVAddr gpu_addr,
                                           u32 size) = 0;

    /// Signal disabling of a uniform buffer
    virtual void DisableGraphicsUniformBuffer(size_t stage, u32 index) = 0;

    /// Signal a GPU based semaphore as a fence
    virtual void SignalFence(std::function<void()>&& func) = 0;

    /// Called by the GPU thread before it blocks on an empty queue. Work and fences held back by
    /// FlushCommandsBatched / SignalFenceCoalesced must not wait for the next command list: a
    /// game that waits on the display leaves the GPU thread idle between frames.
    virtual void OnGpuThreadIdle() {}

    /// Flush at the end of a guest command list. Backends may hold small batches back so a game
    /// that submits one tiny command list per dispatch does not pay a queue submit for each.
    virtual void FlushCommandsBatched() {
        FlushCommands();
    }

    /// Like SignalFence, but the backend may merge several of these into one fence per command
    /// list. Only valid for signals that do not need to be ordered against the GPU individually.
    virtual void SignalFenceCoalesced(std::function<void()>&& func) {
        SignalFence(std::move(func));
    }

    /// Like SignalFenceCoalesced, but the operation never runs before a fence has completed: with the
    /// relaxed fence behaviour the backend keeps it until a fence covers it (a list end, GPU thread
    /// idleness or any later fence) instead of running it at once. For reports whose value only exists
    /// after the GPU is done. Without a backend that coalesces, it is a plain fence.
    /// SL-2 (release_landing=fenced): a fence of its own whose operation runs only after the host GPU passed it and its
    /// downloads landed, never at once. Without a backend that delays, a plain fence.
    virtual void SignalFenceBehind(std::function<void()>&& func) {
        SignalFence(std::move(func));
    }

    virtual void SignalFenceCoalescedDeferred(std::function<void()>&& func) {
        SignalFence(std::move(func));
    }

    /// Send an operation to be done after a certain amount of flushes.
    virtual void SyncOperation(std::function<void()>&& func) = 0;

    /// Signal a GPU based syncpoint as a fence
    virtual void SignalSyncPoint(u32 value) = 0;

    /// Signal a GPU based reference as point
    virtual void SignalReference() = 0;

    /// Release all pending fences.
    virtual void ReleaseFences(bool force = true) = 0;

    /// Sequence number of the fence that will execute the most recently queued SyncOperation or deferred signal.
    [[nodiscard]] virtual u64 LastQueuedFenceOpSeq() const {
        return 0;
    }

    /// Monotonic stamp identifying the tail of FenceManager::uncommitted_operations (for coalescing ReportRuns).
    [[nodiscard]] virtual u64 CurrentOperationStamp() const {
        return 0;
    }

    /// Wait only until fence sequence `seq` has completed its downloads and operations (committing it if still pending).
    virtual void WaitForFenceSeq(u64 /*seq*/) {
        ReleaseFences(true);
    }

    /// What ReleaseFences(true) would wait for or deliver, called by the thread that then calls it (the front after a
    /// full drain). Read by native_acquire_fences=quiet to decide (docs/speed-round.md V9.1) and by the D5 statistics;
    /// valid with the statistics off. Empty when the backend does not say: quiet then forces, D5 counts it as unknown.
    [[nodiscard]] virtual std::optional<VideoCommon::FenceWaitStats::FenceWork> PendingFenceWork() {
        return std::nullopt;
    }

    /// Notify rasterizer that all caches should be flushed to Switch memory
    virtual void FlushAll() = 0;

    /// Notify rasterizer that any caches of the specified region should be flushed to Switch memory
    virtual void FlushRegion(DAddr addr, u64 size,
                             VideoCommon::CacheType which = VideoCommon::CacheType::All) = 0;

    enum class NonBlockingQueryRead : u8 {
        Ready,
        Pending,
        Fallback,
    };

    /// Non-blocking query read check for conditional rendering macros under low GPU accuracy.
    /// Ready: caches are clean and all overlapping queries are synced in guest memory.
    /// Pending: texture/buffer caches are clean, but a query report is still pending in R or on GPU.
    /// Fallback: texture or buffer caches may have uncommitted data (caller must run exact ReadBlock).
    virtual NonBlockingQueryRead TryFlushQueryReadNonBlocking([[maybe_unused]] DAddr addr,
                                                              [[maybe_unused]] u64 size) {
        return NonBlockingQueryRead::Fallback;
    }

    /// Check if the the specified memory area requires flushing to CPU Memory.
    virtual bool MustFlushRegion(DAddr addr, u64 size,
                                 VideoCommon::CacheType which = VideoCommon::CacheType::All) = 0;

    virtual RasterizerDownloadArea GetFlushArea(DAddr addr, u64 size) = 0;

    /// docs/draw-path-plan.md 32.182 (native_read_back=trap): FlushRegion for a guest CPU read (GPU::Impl::OnCPURead). A
    /// backend whose caches keep read traps also takes the GPU writes over the pages the guest read before.
    virtual ReadFlushStatus FlushRegionForRead(DAddr addr, u64 size, [[maybe_unused]] DAddr required_addr = 0,
                                               [[maybe_unused]] u64 required_size = 0,
                                               [[maybe_unused]] bool force_sync = false) {
        FlushRegion(addr, size);
        return {};
    }

    /// docs/draw-path-plan.md 32.186 step 2 (native_read_back=trap-async): by the sync operation right after
    /// FlushRegionForRead, the tick of the read download it left in flight (0: none, the bytes are in guest memory).
    [[nodiscard]] virtual u64 TakeReadDownloadTick() {
        return 0;
    }

    /// By the reading guest thread after that operation: waits for the tick and writes the downloads up to it to guest
    /// memory. Reports whether the whole buffer area is clean for disarming and whether a claimed early entry was
    /// dropped during an unlisted Gather and requires a retry outside the buffer cache lock.
    virtual FinishReadResult FinishRead(u64, DAddr, u64, DAddr = 0, u64 = 0, u64 = 0) {
        return {};
    }

    /// Notify rasterizer that any caches of the specified region should be invalidated
    /// Guest write at a device address which bypassed ordinary cache invalidation.
    virtual VideoCommon::VerifyUniformWriteLog::WriteScope BeginExternalUniformWrite() {
        return VideoCommon::VerifyUniformWriteLog::WriteScope{nullptr};
    }
    virtual void NoteExternalUniformWrite(DAddr addr, u64 size) {}
    virtual void NoteExternalUniformEpoch() {}
    virtual void NoteDirectGuestWrite(DAddr addr, u64 size) {}

    virtual void InvalidateRegion(DAddr addr, u64 size,
                                  VideoCommon::CacheType which = VideoCommon::CacheType::All) = 0;

    virtual void InnerInvalidation(std::span<const std::pair<DAddr, std::size_t>> sequences) {
        if (!Settings::values.skip_cpu_inner_invalidation.GetValue()) {
            for (const auto& [cpu_addr, size] : sequences) {
                InvalidateRegion(cpu_addr, size);
            }
        }
    }

    /// docs/draw-path-plan.md 23 (RR1 item 2): called after a command (a constant buffer word) wrote guest memory in
    /// [addr, addr + size), instead of leaving the range to the next InnerInvalidation. True: no cache needs to be told, the
    /// range is not accumulated. False (the default, and always for a backend without quiet pages): the caller accumulates it.
    /// Any thread, no lock held by the caller.
    [[nodiscard]] virtual bool QuietCommandWrite([[maybe_unused]] DAddr addr, [[maybe_unused]] std::size_t size) {
        return false;
    }

    /// True when an inline command write whose bytes already match guest RAM at [addr, addr + size) can be skipped
    /// completely without corrupting GPU-modified buffers, render targets, textures, descriptor pools, or queries.
    [[nodiscard]] virtual bool CanSkipEqualCommandWrite([[maybe_unused]] DAddr addr,
                                                        [[maybe_unused]] std::size_t size) const {
        return false;
    }

    /// Notify rasterizer that any caches of the specified region are desync with guest
    virtual void OnCacheInvalidation(PAddr addr, u64 size) = 0;

    /// A guest CPU write to GPU-written memory, held back until now (InvalidateGPUCache, on the
    /// GPU thread): only those bytes changed.
    virtual void OnCachedWrite(DAddr addr, u64 size) {
        OnCacheInvalidation(addr, size);
    }

    /// The held writes of one InvalidateGPUCache at once: a backend can lock each cache once for
    /// all of them instead of once per region.
    virtual void OnCachedWrites(std::span<const std::pair<DAddr, u64>> writes) {
        for (const auto& [addr, size] : writes) {
            OnCachedWrite(addr, size);
        }
    }

    virtual bool TryCacheInvalidation(DAddr addr, u64 size) {
        if (MustFlushRegion(addr, size, VideoCommon::CacheType::BufferCache)) return false;
        OnCacheInvalidation(addr, size);
        return true;
    }

    virtual bool OnCPUWrite(PAddr addr, u64 size) = 0;

    /// docs/critical-path-study.md 10.133 T2 and 10.135 (cpu_write_texture_notice=map, and verify's shadow recheck). Called
    /// by the guest thread AFTER the store of a write (core/memory.cpp CompleteRasterizerWrite), only when OnCPUWrite left texture notices on this thread
    /// (video_core/draw_shortcuts.h ThreadTextureNotices): a full fence, the texture owner's bits tested again, and the
    /// ranges no longer quiet told to the texture cache with its lock. The default renderer never leaves any: nothing.
    virtual void CompleteCPUWrite() {}

    /// docs/critical-path-study.md 10.238, 10.240 (BW3): called by GPU::Impl::InvalidateGPUCache() with the
    /// SessionBw3FallbackPublished() epoch observed BEFORE GatherGPUDirtyMemory once all gathered writes are applied.
    virtual void NoteBw3FallbacksApplied([[maybe_unused]] u64 published_epoch) {}

    /// docs/draw-path-plan.md 11 (E2a), policy held_write_answer=mirror. Called by the guest thread BEFORE OnCPUWrite, with
    /// no lock, and it changes nothing (only the statistics selection `verify` takes the lock, to compare): whether a lock-free mirror of the buffer cache already
    /// knows that OnCPUWrite(addr, size) would answer "held" (every page of the range registered, GPU-modified and not
    /// a list page). The default is a renderer with no mirror: NoMirror, and the caller asks OnCPUWrite as always.
    [[nodiscard]] virtual VideoCommon::HeldMirrorAnswer QueryHeldWriteMirror([[maybe_unused]] DAddr addr,
                                                                          [[maybe_unused]] u64 size) {
        return VideoCommon::HeldMirrorAnswer::NoMirror;
    }

    /// Sync memory between guest and host.
    virtual void InvalidateGPUCache() = 0;

    /// Unmap memory range
    virtual void UnmapMemory(DAddr addr, u64 size) = 0;

    /// Remap GPU memory range. This means underneath backing memory changed
    virtual void ModifyGPUMemory(size_t as_id, GPUVAddr addr, u64 size) = 0;

    /// Notify rasterizer that any caches of the specified region should be flushed to Switch memory
    /// and invalidated
    virtual void FlushAndInvalidateRegion(
        DAddr addr, u64 size, VideoCommon::CacheType which = VideoCommon::CacheType::All) = 0;

    /// Notify the host renderer to wait for previous primitive and compute operations.
    virtual void WaitForIdle() = 0;

    /// Notify the host renderer to wait for reads and writes to render targets and flush caches.
    virtual void FragmentBarrier() = 0;

    /// Notify the host renderer to make available previous render target writes.
    virtual void TiledCacheBarrier() = 0;

    /// Notify the rasterizer to send all written commands to the host GPU.
    virtual void FlushCommands() = 0;

    /// Notify rasterizer that a frame is about to finish
    virtual void TickFrame() = 0;

    virtual void PrepareForComposite() {}

    virtual bool AccelerateConditionalRendering() {
        return false;
    }

    /// Attempt to use a faster method to perform a surface copy
    [[nodiscard]] virtual bool AccelerateSurfaceCopy(
        const Tegra::Engines::Fermi2D::Surface& src, const Tegra::Engines::Fermi2D::Surface& dst,
        const Tegra::Engines::Fermi2D::Config& copy_config) {
        return false;
    }

    [[nodiscard]] virtual Tegra::Engines::AccelerateDMAInterface& AccessAccelerateDMA() = 0;

    virtual void AccelerateInlineToMemory(GPUVAddr address, size_t copy_size,
                                          std::span<const u8> memory) = 0;

    /// Initialize disk cached resources for the game being emulated
    virtual void LoadDiskResources(u64 title_id, std::stop_token stop_loading,
                                   const DiskResourceLoadCallback& callback) {}

    /// docs/gpu-produced-data-plan.md 15.25 item 7 (CL-B7): whether ReadGpuWrittenList is implemented. Without it,
    /// gpu_written_lists=cut is an effective off (DmaPusher::BindRasterizer says so).
    [[nodiscard]] virtual bool SupportsGpuWrittenLists() const {
        return false;
    }

    /// docs/gpu-produced-data-plan.md 15.13 step 5 with 15.15: the words of a command list entry in a page the GPU
    /// wrote, from the buffer cache (the entry's pages become list pages, the entry is downloaded, the copy from the
    /// submission is composed with the bytes the GPU wrote). Called by the front with the back drained, or by the only
    /// GPU thread. nullopt: the backend does not do it, and the entry is read as before.
    [[nodiscard]] virtual std::optional<VideoCommon::GpuWrittenList::EntryRead> ReadGpuWrittenList(
        [[maybe_unused]] std::span<const VideoCommon::GpuWrittenList::Chunk> chunks,
        [[maybe_unused]] std::span<const u8> submitted, [[maybe_unused]] std::span<u8> out) {
        return std::nullopt;
    }

    /// docs/gpu-produced-data-plan.md 15.59 (LW-1): the entry's pages become list pages and `snapshot` is taken again over
    /// every known list page (download of what is dirty there, then the provenance's bytes), for cut epoch `epoch`. Called
    /// by the front with the back drained, only where ReadGpuWrittenList may be. nullopt: the backend does not do it,
    /// and the entry is read with ReadGpuWrittenList.
    [[nodiscard]] virtual std::optional<VideoCommon::GpuWrittenList::SnapshotTaken> TakeGpuWrittenListSnapshot(
        [[maybe_unused]] std::span<const VideoCommon::GpuWrittenList::Chunk> chunks, [[maybe_unused]] u64 epoch,
        [[maybe_unused]] VideoCommon::GpuWrittenList::ListSnapshot& snapshot) {
        return std::nullopt;
    }

    /// docs/critical-path-study.md 8.6, SL-5 (gpu_written_lists=indirect): the slots the back keeps carried command list
    /// words in (video_core/gpu_written_list_indirect.h). nullptr: the backend has none, and no entry is carried.
    [[nodiscard]] virtual VideoCommon::ListIndirect::SlotTable* ListSlots() {
        return nullptr;
    }
    /// SL-5, the back at a carried entry's place (after the work the front sent before it): the host GPU copies the
    /// `count` words at `gpu_addr` into `slot`.
    virtual void SnapshotListWords([[maybe_unused]] GPUVAddr gpu_addr, [[maybe_unused]] u32 count,
                                   [[maybe_unused]] u32 slot) {}
    /// SL-5, the draw kind: as SnapshotListWords for an entry of two words, and the host GPU also builds `slot`'s draw
    /// command from them (`words`: which is the vertex count and which the first vertex), for the array draws whose
    /// parameters are the slot's placeholders.
    virtual void SnapshotListDraw([[maybe_unused]] GPUVAddr gpu_addr, [[maybe_unused]] u32 slot,
                                  [[maybe_unused]] VideoCommon::ListIndirect::DrawWords words) {}
    /// SL-5, the back right after an inline upload wrote word `word` of `slot`'s placeholders at `gpu_addr`: the host GPU
    /// copies the slot word over it in the buffer cache, which then holds it as GPU-written (a download brings it to
    /// guest memory). False: not done (no buffer, or no order); the caller writes the word itself.
    [[nodiscard]] virtual bool LandListWord([[maybe_unused]] GPUVAddr gpu_addr, [[maybe_unused]] u32 slot,
                                            [[maybe_unused]] u32 word) {
        return false;
    }
    /// SL-5: the words of `slot_ids`, three a slot, once the host GPU wrote them (submits and waits). Called by the back, by
    /// the front with the back drained, or with the split stopped.
    virtual void ReadListSlots([[maybe_unused]] std::span<const u32> slot_ids, std::span<u32> words) {
        std::fill(words.begin(), words.end(), 0U);
    }

    virtual bool SupportsCommandCapture() const { return false; }
    virtual void CaptureCommandList(const std::shared_ptr<VideoCommon::CmdDiag::Session>& session,
        const std::shared_ptr<VideoCommon::CmdDiag::Request>& request,
        const std::shared_ptr<Tegra::MemoryManager>& memory) {}
    virtual void InitializeChannel(Tegra::Control::ChannelState& channel) {}

    virtual void BindChannel(Tegra::Control::ChannelState& channel) {}

    virtual void ReleaseChannel(s32 channel_id) {}

    /// Register the address as a Transform Feedback Object
    virtual void RegisterTransformFeedback(GPUVAddr tfb_object_addr) {}

    /// Returns true when the rasterizer has Draw Transform Feedback capabilities
    virtual bool HasDrawTransformFeedback() {
        return false;
    }
};
} // namespace VideoCore

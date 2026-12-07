// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <atomic>
#include <chrono>
#include <memory>
#include <array>

#include <boost/container/static_vector.hpp>

#include "common/common_types.h"
#include "core/policy_registry.h"
#include "video_core/back_thread_stats.h"
#include "video_core/buffer_cache/write_page_census.h"
#include "video_core/control/channel_state_cache.h"
#include "video_core/diag_ceiling.h"
#include "video_core/diag_skip.h"
#include "video_core/e2_samples_budget.h"
#include "video_core/render_thread.h"
#include "video_core/texture_cache/confirmed_gpu_images.h"
#include "video_core/engines/maxwell_dma.h"
#include "video_core/host1x/gpu_device_memory_manager.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/renderer_vulkan/blit_image.h"
#include "video_core/renderer_vulkan/vk_buffer_cache.h"
#include "video_core/renderer_vulkan/vk_list_slots.h"
#include "video_core/renderer_vulkan/vk_descriptor_buffer.h"
#include "video_core/renderer_vulkan/vk_descriptor_pool.h"
#include "video_core/renderer_vulkan/vk_fence_manager.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/renderer_vulkan/vk_query_cache.h"
#include "video_core/renderer_vulkan/vk_render_pass_cache.h"
#include "video_core/renderer_vulkan/vk_staging_buffer_pool.h"
#include "video_core/renderer_vulkan/vk_texture_cache.h"
#include "video_core/renderer_vulkan/vk_update_descriptor.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Core {
class System;
}

namespace Core::Frontend {
class EmuWindow;
}

namespace Tegra {

namespace Engines {
class Maxwell3D;
}

} // namespace Tegra

namespace VideoCommon {
class QuietPages;
}

namespace Vulkan {

struct FramebufferTextureInfo;

class StateTracker;
class RasterizerVulkan;

class AccelerateDMA : public Tegra::Engines::AccelerateDMAInterface {
public:
    explicit AccelerateDMA(RasterizerVulkan& rasterizer, BufferCache& buffer_cache, TextureCache& texture_cache,
                           Scheduler& scheduler);

    /// posted_buffer_ops other than off (docs/critical-path-study.md 10.133 B2): the rasterizer decides
    /// (RasterizerVulkan::AccelerateBufferOp); off: the body of before, R caught up by AccessAccelerateDMA.
    bool BufferCopy(GPUVAddr start_address, GPUVAddr end_address, u64 amount) override;

    bool BufferClear(GPUVAddr src_address, u64 amount, u32 value) override;

    /// The bodies of before, with R caught up (by AccessAccelerateDMA, or by AccelerateBufferOp on the path of before).
    bool BufferCopyCaughtUp(GPUVAddr src_address, GPUVAddr dest_address, u64 amount);
    bool BufferClearCaughtUp(GPUVAddr src_address, u64 amount, u32 value);

    bool ImageToBuffer(const Tegra::DMA::ImageCopy& copy_info, const Tegra::DMA::ImageOperand& src,
                       const Tegra::DMA::BufferOperand& dst) override;

    bool BufferToImage(const Tegra::DMA::ImageCopy& copy_info, const Tegra::DMA::BufferOperand& src,
                       const Tegra::DMA::ImageOperand& dst) override;

private:
    template <bool IS_IMAGE_UPLOAD>
    bool DmaBufferImageCopy(const Tegra::DMA::ImageCopy& copy_info,
                            const Tegra::DMA::BufferOperand& src,
                            const Tegra::DMA::ImageOperand& dst);

    RasterizerVulkan& rasterizer;
    BufferCache& buffer_cache;
    TextureCache& texture_cache;
    Scheduler& scheduler;
};

class RasterizerVulkan final : public VideoCore::RasterizerInterface,
                               protected VideoCommon::ChannelSetupCaches<VideoCommon::ChannelInfo> {
    /// docs/critical-path-study.md 10.133 B2: the DMA accelerator asks the rasterizer to decide a buffer operation and, for
    /// the copies with an image, to catch R up (posted_buffer_ops other than off).
    friend class AccelerateDMA;

public:
    explicit RasterizerVulkan(Core::Frontend::EmuWindow& emu_window_, Tegra::GPU& gpu_,
                              Tegra::MaxwellDeviceMemoryManager& device_memory_,
                              const Device& device_, MemoryAllocator& memory_allocator_,
                              StateTracker& state_tracker_, Scheduler& scheduler_);
    ~RasterizerVulkan() override;

    /// Shutdown phase 3 (docs/critical-path-study.md 10.7.2), after the GPU and back threads are joined: joins the
    /// render thread, disarms the render hook, joins the fence thread, stops the pipeline workers and retires a command
    /// capture. Idempotent; the destructor runs it as a fallback, with a warning, when the phases did not.
    void StopThreads();

    void Draw(bool is_indexed, u32 instance_count) override;
    void DrawIndirect() override;
    void DrawTexture() override;
    void Clear(u32 layer_count) override;
    void DispatchCompute() override;
    void ResetCounter(VideoCommon::QueryType type) override;
    void Query(GPUVAddr gpu_addr, VideoCommon::QueryType type,
               VideoCommon::QueryPropertiesFlags flags, u32 payload, u32 subreport) override;
    bool QueryAtDevice(DAddr device_addr, VideoCommon::QueryType type, VideoCommon::QueryPropertiesFlags flags,
                       u32 payload, u32 subreport) override;
    void BindGraphicsUniformBuffer(size_t stage, u32 index, GPUVAddr gpu_addr, u32 size) override;
    void DisableGraphicsUniformBuffer(size_t stage, u32 index) override;
    void FlushAll() override;
    void FlushRegion(DAddr addr, u64 size,
                     VideoCommon::CacheType which = VideoCommon::CacheType::All) override;
    VideoCore::RasterizerInterface::NonBlockingQueryRead TryFlushQueryReadNonBlocking(
        DAddr addr, u64 size) override;
    bool MustFlushRegion(DAddr addr, u64 size,
                         VideoCommon::CacheType which = VideoCommon::CacheType::All) override;
    VideoCore::RasterizerDownloadArea GetFlushArea(DAddr addr, u64 size) override;
    VideoCore::ReadFlushStatus FlushRegionForRead(DAddr addr, u64 size, DAddr required_addr = 0,
                                                  u64 required_size = 0, bool force_sync = false) override;
    [[nodiscard]] u64 TakeReadDownloadTick() override;
    VideoCore::FinishReadResult FinishRead(u64 tick, DAddr addr, u64 size, DAddr required_addr = 0,
                                           u64 required_size = 0, u64 claimed_dropped_epoch = 0) override;
    VideoCommon::VerifyUniformWriteLog::WriteScope BeginExternalUniformWrite() override;
    void NoteExternalUniformWrite(DAddr addr, u64 size) override;
    void NoteExternalUniformEpoch() override;
    void NoteDirectGuestWrite(DAddr addr, u64 size) override;
    void InvalidateRegion(DAddr addr, u64 size,
                          VideoCommon::CacheType which = VideoCommon::CacheType::All) override;
    void InnerInvalidation(std::span<const std::pair<DAddr, std::size_t>> sequences) override;
    [[nodiscard]] bool QuietCommandWrite(DAddr addr, std::size_t size) override;
    [[nodiscard]] bool CanSkipEqualCommandWrite(DAddr addr, std::size_t size) const override;
    void OnCacheInvalidation(DAddr addr, u64 size) override;
    void OnCachedWrite(DAddr addr, u64 size) override;
    void OnCachedWrites(std::span<const std::pair<DAddr, u64>> writes) override;
    bool TryCacheInvalidation(DAddr addr, u64 size) override;
    bool OnCPUWrite(DAddr addr, u64 size) override;
    void CompleteCPUWrite() override;
    void NoteBw3FallbacksApplied(u64 published_epoch) override;
    VideoCommon::HeldMirrorAnswer QueryHeldWriteMirror(DAddr addr, u64 size) override;
    void InvalidateGPUCache() override;
    void UnmapMemory(DAddr addr, u64 size) override;
    void ModifyGPUMemory(size_t as_id, GPUVAddr addr, u64 size) override;
    void SignalFence(std::function<void()>&& func) override;
    void SignalFenceCoalesced(std::function<void()>&& func) override;
    void SignalFenceCoalescedDeferred(std::function<void()>&& func) override;
    void SignalFenceBehind(std::function<void()>&& func) override;
    void FlushCommandsBatched() override;
    void OnGpuThreadIdle() override;
    void SyncOperation(std::function<void()>&& func) override;
    void SignalSyncPoint(u32 value) override;
    void SignalReference() override;
    void ReleaseFences(bool force = true) override;
    [[nodiscard]] u64 LastQueuedFenceOpSeq() const override;
    [[nodiscard]] u64 CurrentOperationStamp() const override;
    void WaitForFenceSeq(u64 seq) override;
    std::optional<VideoCommon::FenceWaitStats::FenceWork> PendingFenceWork() override;
    void FlushAndInvalidateRegion(
        DAddr addr, u64 size, VideoCommon::CacheType which = VideoCommon::CacheType::All) override;
    void WaitForIdle() override;
    void FragmentBarrier() override;
    void TiledCacheBarrier() override;
    void FlushCommands() override;
    void TickFrame() override;
    void PrepareForComposite() override;
    bool AccelerateConditionalRendering() override;
    bool HasDrawTransformFeedback() override;
    bool AccelerateSurfaceCopy(const Tegra::Engines::Fermi2D::Surface& src,
                               const Tegra::Engines::Fermi2D::Surface& dst,
                               const Tegra::Engines::Fermi2D::Config& copy_config) override;
    Tegra::Engines::AccelerateDMAInterface& AccessAccelerateDMA() override;
    /// Donkey Kong Bananza's indirect record reset, done on the CPU in place of its draw.
    bool TryNx2IndirectReset();
    /// The last pipeline drawn with was a mesh pipeline (S15-D28).
    bool last_draw_was_mesh{};
    /// E-only tag for ExactFlushIsClean failure reason (0=none, 1=tex, 2=posted, 3=active, 4=buf, 5=thread).
    u8 last_exact_flush_fail{0};

    /// Compact snapshot of the last SetVertexInputEXT emitted on the current command buffer (recording thread only).
    struct VertexInputSnapshot {
        std::array<u32, Tegra::Engines::Maxwell3D::Regs::NumVertexAttributes> attrib_raw{};
        std::array<u16, Tegra::Engines::Maxwell3D::Regs::NumVertexArrays> strides{};
        std::array<u32, Tegra::Engines::Maxwell3D::Regs::NumVertexArrays> frequencies{};
        u32 instancing_mask{};
        u32 max_attributes{};
        u32 max_bindings{};
        bool operator==(const VertexInputSnapshot&) const = default;
    };
    VertexInputSnapshot last_vertex_input{};

    struct PackedVertexBinding {
        u32 stride{};
        u32 divisor{};
        u8 binding{};
        u8 input_rate{};
        u16 pad{};
    };
    struct PackedVertexAttribute {
        VkFormat format{};
        u32 offset{};
        u8 location{};
        u8 binding{};
        u16 pad{};
    };
    struct CompactVertexInputSnapshot {
        std::array<PackedVertexBinding, Tegra::Engines::Maxwell3D::Regs::NumVertexArrays> bindings{};
        std::array<PackedVertexAttribute, Tegra::Engines::Maxwell3D::Regs::NumVertexAttributes> attributes{};
        u8 num_bindings{};
        u8 num_attributes{};
        bool valid{};
    };
    CompactVertexInputSnapshot last_compact_vertex_input{};

    void AccelerateInlineToMemory(GPUVAddr address, size_t copy_size,
                                  std::span<const u8> memory) override;
    void LoadDiskResources(u64 title_id, std::stop_token stop_loading,
                           const VideoCore::DiskResourceLoadCallback& callback) override;

    bool SupportsGpuWrittenLists() const override {
        return true;
    }
    std::optional<VideoCommon::GpuWrittenList::EntryRead> ReadGpuWrittenList(
        std::span<const VideoCommon::GpuWrittenList::Chunk> chunks, std::span<const u8> submitted,
        std::span<u8> out) override;
    std::optional<VideoCommon::GpuWrittenList::SnapshotTaken> TakeGpuWrittenListSnapshot(
        std::span<const VideoCommon::GpuWrittenList::Chunk> chunks, u64 epoch,
        VideoCommon::GpuWrittenList::ListSnapshot& snapshot) override;
    /// docs/critical-path-study.md 8.6, SL-5: the slots exist only with gpu_written_lists=indirect (vk_list_slots.h).
    VideoCommon::ListIndirect::SlotTable* ListSlots() override;
    void SnapshotListWords(GPUVAddr gpu_addr, u32 count, u32 slot) override;
    void SnapshotListDraw(GPUVAddr gpu_addr, u32 slot, VideoCommon::ListIndirect::DrawWords words) override;
    bool LandListWord(GPUVAddr gpu_addr, u32 slot, u32 word) override;
    void ReadListSlots(std::span<const u32> slot_ids, std::span<u32> words) override;
    bool SupportsCommandCapture() const override { return true; }
    void CaptureCommandList(const std::shared_ptr<VideoCommon::CmdDiag::Session>& session,
        const std::shared_ptr<VideoCommon::CmdDiag::Request>& request,
        const std::shared_ptr<Tegra::MemoryManager>& memory) override;
    void InitializeChannel(Tegra::Control::ChannelState& channel) override;

    void BindChannel(Tegra::Control::ChannelState& channel) override;

    void ReleaseChannel(s32 channel_id) override;
    std::optional<FramebufferTextureInfo> AccelerateDisplay(const Tegra::FramebufferConfig& config,
                                                            VAddr framebuffer_addr,
                                                            u32 pixel_stride);

    /// docs/draw-path-plan.md 16.1 and 21: the policy diag_skip as the constructor read it (the presentation layer asks).
    [[nodiscard]] VideoCommon::DiagSkip::Mode DiagSkipMode() const noexcept {
        return diag_skip;
    }

private:
    static constexpr const u64 NEEDS_D24[] = {
        0x01006A800016E000ULL, // SSBU
        0x0100E95004038000ULL, // XC2
        0x0100A6301214E000ULL, // FE:Engage
    };
    static constexpr size_t MAX_TEXTURES = 192;
    static constexpr size_t MAX_IMAGES = 48;
    static constexpr size_t MAX_IMAGE_VIEWS = MAX_TEXTURES + MAX_IMAGES;

    static constexpr VkDeviceSize DEFAULT_BUFFER_SIZE = 4 * sizeof(float);
    struct DrawLookup;

    template <typename Func>
    /// `indirect`: a mesh pipeline refuses the draw (B4, S15.37 contract 3); `instances`: a mesh draw launches its
    /// groups once (counted in [Mesh]). Arguments, not members, so no caller inherits the previous draw's (Smell-D6).
    void PrepareDraw(bool is_indexed, bool indirect, u32 instances, Func&&, const DrawLookup* lookup = nullptr,
                     bool allow_carried_mesh = false);

    /// docs/draw-path-plan.md 16.1 (policy diag_skip): the bookkeeping a skipped Draw, DrawIndirect or DispatchCompute
    /// still does, so that the statistics report and the work ticks go on without the draw.
    void NoteDiagSkipped(bool is_draw);
    /// docs/critical-path-study.md 10.3 (policy diag_ceiling): counts an early-copy flush that was not made.
    void NoteDiagCeilingSkipped(bool skipped);

    /// docs/draw-path-plan.md 29 (PD-2 E2, policy render_thread): runs `draw` (the entry that called it, called again) on
    /// the render thread with this thread's identity while this thread is parked; returns when it ran, rethrows what it
    /// threw.
    // Not named Draw: in the out-of-class definition the member Draw() hides a template parameter of that name (MSVC).
    template <typename Body>
    void LendDraw(Body&& draw);
    /// render_thread=verify: the owner check of the hand-off (`draw`: a draw body entered), its alarm logged.
    /// docs/draw-path-plan.md 29 (PD-2 E3): the first statement of every entry that touches what the render thread owns
    /// (scheduler, texture, pipeline and query caches, fences, state tracker), on the thread that lends draws (E): R plays
    /// everything E posted before E goes on (a catch-up; never waits while every draw is lent, counted when it would), and
    /// the view takes the engine's flags at the next draw. A no-op on R, on other threads and with render_thread=off.
    /// `site`: the entry, counted when R was behind (render_thread=on, docs/draw-path-plan.md 32 step 4a).
    void CatchUpRender(VideoCommon::RenderView::CatchUpSite site);
    /// docs/critical-path-study.md 10.129 F1, E at a coalesced signal: what the wrappers of FenceManager::SignalFenceCoalesced*
    /// do about R before the signal, by coalesced_signal_wait and the delayed answer they read once (the same one they hand
    /// to the fence manager) and the wrapper's entry: CatchUpRender(SignalFence), or nothing (counted; only the Now entry
    /// skips, the Deferred one appends to a list that is R's, 10.151).
    void ReachRenderForCoalescedSignal(bool fences_delayed, VideoCommon::RenderView::CoalescedSignalEntry entry);
    /// render_thread=verify, E, before lending a draw: the delta of the bound engine's written words (render_view.h Pack).
    void PackRenderView();
    /// render_thread=verify, R inside the lent packet (E parked): applies the delta, compares the view with the engine
    /// (counted, logged within a budget); after the draw, the view takes the flags the draw left.
    void ApplyRenderView();
    void AfterRenderViewDraw();
    /// render_thread=verify, R in the draw body: the E4 forecast of this draw (render_view.h ClassifyKind), counted.
    /// `capture`: CaptureHandles' answer for the draw (Posted when nothing was refused, or no pipeline).
    void ForecastDraw(bool indirect, bool texture, const GraphicsPipeline* pipeline,
                      VideoCommon::RenderView::LendReason capture);
    /// docs/draw-path-plan.md 29 (PD-2 E4c, render_thread=on): the engine the render thread's code reads (the bound
    /// channel's view engine; the bound engine with any other mode).
    [[nodiscard]] Tegra::Engines::Maxwell3D* RenderEngine() const noexcept;
    /// E4c, E with the render thread caught up: the view engine takes what the bound engine wrote since the last packet.
    void SyncViewEngine();
    /// E4c, at a channel bind (R caught up): the bound channel's view engine (made at its first bind, seeded), and the
    /// texture cache, query cache and state tracker pointed at it.
    void AttachViewEngine(Tegra::Control::ChannelState& channel);
    /// E4c: the scheduler's gate under render_thread=on: on E, the render thread is caught up first and E's pending buffer
    /// commands are replayed (E records only with the render thread idle).
    void GateOnEngine();
    /// Logs an owner check failure with the thread's name and the scheduler entry (rate-limited).
    void NoteOwnerViolation(const char* who);
    /// E4d: one posted draw by value, and the slots (vk_rasterizer.cpp).
    struct PostedSlot;
    struct PostedDraws;
    struct CarriedIndirectArgs {
        VkBuffer buffer{VK_NULL_HANDLE};
        VkDeviceSize offset{};
    };
    /// E4d, E: posts a plain (or carried indirect) draw (render_thread=on) or returns false with its lend reason counted.
    bool TryPostDraw(bool is_indexed, u32 instance_count, std::optional<DrawLookup>& lookup,
                     std::optional<CarriedIndirectArgs> carried_indirect = std::nullopt);
    void DrawDirect(bool is_indexed, u32 instance_count, const DrawLookup* lookup);
    /// docs/critical-path-study.md 8.6, SL-5, the draw kind: a non-indexed draw whose parameters name a slot (only with
    /// the slots). True: drawn indirectly from the slot's draw command (posted to the render thread when possible); false:
    /// the words were read back into the draw state (counted by reason), and the caller draws as before.
    bool DrawCarried(u32 instance_count);
    /// The indirect draw from `slot`'s draw command, on the thread that owns the draw (`lookup`: E's, reused).
    void DrawCarriedDirect(u32 slot, const DrawLookup* lookup, bool is_mesh = false);
    /// Replaces the draw state's placeholders by their words, read back from the slots (waits for the host GPU).
    void ReadCarriedDraw(VideoCommon::ListIndirect::DrawReadBack reason);
    /// SnapshotListWords and SnapshotListDraw (`draw`: the draw kind's command words).
    void SnapshotList(GPUVAddr gpu_addr, u32 count, u32 slot, std::optional<VideoCommon::ListIndirect::DrawWords> draw);
    /// E4d, R: plays a posted draw from its slot.
    static void PlayPosted(void* slot);
    /// PD2-E4-B3, R at the end of a posted draw/dispatch: the periodic submission, only when nothing was posted after `number`
    /// and E is not preparing a packet. `force_flush`: posted dispatch detached early read-back copies that want a flush.
    void MaybeSubmitAfterPlay(std::uint64_t number, bool force_flush = false);
    /// PD2-E4-B4, E: the render thread's native failures reach the shared context.
    void TakeNativeFailures();
    void PlayDraw(PostedSlot& slot);
    void ReadStagedHandleTables(PostedSlot& slot);
    void ReleaseStagedHandleTables(PostedSlot& slot);
    /// docs/critical-path-study.md 10.153 DC3 (posted_dispatch=on), E: posts a direct dispatch; false: the refusal is
    /// counted and the caller takes the path of before (R caught up at its entry).
    bool TryPostDispatch();
    /// DC3, R: plays a posted dispatch from its slot.
    void PlayDispatch(PostedSlot& slot);
    /// docs/draw-path-plan.md 32 (PD-2 E5), E: the next slot for a packet outside draws (waits for room like a draw), or
    /// null when E cannot post here (not E, no view engine); then EndPostedPacket fills the view update and posts it.
    PostedSlot* BeginPostedPacket();
    void EndPostedPacket(PostedSlot& slot);
    /// E5, R: plays a clear or a counter report from its slot, in stream order, with the draws' cap and submission rules.
    void PlayOutsideDraw(PostedSlot& slot);
    /// E5, E: posts a clear (render_thread=on); false: the caller catches R up and clears.
    bool TryPostClear(u32 layer_count);
    /// docs/critical-path-study.md 10.129 B1 (posted_blit=on), E: posts a must_accelerate surface copy as a Blit packet, the
    /// surfaces and the config by value (their pages already marked); false when E cannot post here (the caller catches R
    /// up and runs the copy).
    bool TryPostBlit(const Tegra::Engines::Fermi2D::Surface& src, const Tegra::Engines::Fermi2D::Surface& dst,
                     const Tegra::Engines::Fermi2D::Config& copy_config);
    /// E5, E: posts a counter report when render_view.h PostsQuery allows it; false: the caller catches R up.
    bool TryPostQuery(DAddr device_addr, VideoCommon::QueryType type, VideoCommon::QueryPropertiesFlags flags,
                      u32 payload, u32 subreport);
    /// E5 (32.3), E: posts the samples counter's reset when SamplesPostBudget has room; false: the caller catches R up.
    /// PD2-CARRY: the reset (and a report) is carried in the next packet, not posted alone.
    bool TryPostReset(VideoCommon::QueryType type);
    /// PD2-CARRY (docs/draw-path-plan.md 32.65 2.4), E: whether E can post a packet here (the test BeginPostedPacket makes).
    [[nodiscard]] bool CanPostPacket() const noexcept;
    /// PD2-CARRY, E: work R has not seen yet: a posted packet it has not played, or a carried operation not yet in a packet.
    [[nodiscard]] bool HasUnplayedWork() const noexcept;
    /// PD2-CARRY, E: puts an operation the budget accepted in the pending list (a full list leaves first as a packet of its own).
    /// Returns false when it had to run the operation on E at once (the unreachable full-list fallback).
    bool CarryOp(const VideoCommon::RenderView::CarriedOp& op);
    /// PD2-CARRY, E: the pending operations as a packet of their own (PacketKind::CarriedOnly); false when E cannot post.
    bool FlushPendingCarriedAsPacket(VideoCommon::RenderThread::CarriedFlush reason);
    /// PD2-CARRY, E with R caught up: runs the pending operations on E, in order (BC1-B1, BC1-B2).
    void DrainCarriedOnEngine();
    /// PD2-CARRY: runs one carried operation (E drained, or R playing a packet).
    void RunCarried(const VideoCommon::RenderView::CarriedOp& op);
    /// PD2-CARRY, R at the start of a packet: plays the packet's carried operations in order.
    void PlayCarried(PostedSlot& slot);
    /// PD2-CARRY (BC1-TRAP-1), E, from the split's back: pending operations leave when its ring runs dry, or when the front waits.
    void FlushCarriedOnBack(VideoCommon::RenderThread::CarriedFlush reason);
    /// PD2-CARRY (BC1-D7), the split's front at a drain or a rasterizer entry: R plays every posted packet, and E's pending
    /// carried operations are gone (flushed by E) before the front goes on. Returns whether it waited.
    bool WaitRenderAtFrontDrain();
    bool TryPostWaitForIdle();
    /// docs/critical-path-study.md 10.129 W1 (wfi_guest_sync=verify), E after a refused WFI caught R up: synchronizes every
    /// streamer as before (QueryCache::NotifyWFI) and, when the refusal peeked the guest values, compares them with what
    /// the guest streamer's SyncWrites wrote; otherwise counts a WFI with guest values as not compared.
    void NotifyWfiWithGuestVerify();
    void RecordWfiBarrier();
    void NoteSamplesSyncRange(std::optional<DAddr> address, std::size_t width);
    bool TryPostFragmentBarrier();
    /// The body of Clear on `engine` (E caught up, or R playing a posted clear). `posted_charged`: a posted clear's slot
    /// bit (e2_samples_budget, docs/critical-path-study.md 10.40); empty on the synchronous path (it always prepares).
    void ClearOn(Tegra::Engines::Maxwell3D& engine, u32 layer_count, std::optional<bool> posted_charged = std::nullopt);
    /// docs/critical-path-study.md 10.40, R: whether a posted draw or clear runs PrepareCounter, by E's bit in its slot;
    /// a bit that disagrees with the register R's CounterEnable reads is counted and logged (and prepared anyway).
    [[nodiscard]] bool PreparesZpass(bool slot_bit, bool register_enabled, std::uint64_t packet);
    /// E4d, E: the stream-write guard (render_pages.h), called by the memory manager before each write.
    void GuardStreamWrite(Tegra::MemoryManager& memory, GPUVAddr address, u64 size,
                          std::optional<DAddr> device_range = std::nullopt);
    /// The stream-write guard's answer for a write of [address, + size) by E (docs/critical-path-study.md 10.133 B2: the
    /// guard and a DMA buffer operation ask the same test).
    enum class StreamGuardAnswer : u8 {
        Idle,      ///< not E, or nothing R has not played: no test made, nothing to stamp
        RunAhead,  ///< no page R may still use: the write may run ahead of R (stamped)
        PostedUse, ///< a page with a posted use (image, pool, counter report) or a shader entry: R must play first,
                   ///< up to wait_up_to (render_marks=ledger may give a packet before the last posted, 10.153 U4)
        Remapped,  ///< the mapping changed during the test: R must play first
    };
    struct StreamGuardProbe {
        StreamGuardAnswer answer{StreamGuardAnswer::Idle};
        bool contained{};                ///< the range lies in one device page, or is the device range the caller gave
        std::optional<DAddr> single_page; ///< contained: its device address (unset when unmapped), kept for the stamp
        std::uint64_t wait_up_to{};       ///< PostedUse: the packet R must have played (Posted() at the test: all)
        /// render_marks=verify (10.153 U4): the ledger's inputs and answer, compared by the guard with the sticky one.
        bool compared{};
        bool sticky_target{}; ///< a sticky render target mark on a page (the sticky guard does not ask it)
        bool sticky_image{};  ///< a sticky image mark on a page
        VideoCommon::RenderMarks::StreamInputs ledger_in{};
        VideoCommon::RenderMarks::StreamDecision ledger{};
    };
    /// E: the guard's test alone. It waits for nothing, stamps nothing and counts nothing; it marks the pool pages of a
    /// remap made since the last post (RefreshPools), as the guard always did before testing (marks only make later tests
    /// stricter). `device_range` (docs/critical-path-study.md 10.135 B2-B1): the device range a DMA buffer operation
    /// touches, [*device_range, + size), tested as it is instead of translating `address` page by page.
    [[nodiscard]] StreamGuardProbe ProbeStreamWrite(Tegra::MemoryManager& memory, GPUVAddr address, u64 size,
                                                    std::optional<DAddr> device_range = std::nullopt);
    /// Whether an answer means R must play everything before the write lands.
    [[nodiscard]] static constexpr bool StreamWriteNeedsRender(StreamGuardAnswer answer) noexcept {
        return answer == StreamGuardAnswer::PostedUse || answer == StreamGuardAnswer::Remapped;
    }
    /// render_marks=verify, E in the guard after the sticky answer was acted on (a PostedUse waited for everything): the
    /// ledger's answer compared with it (render_marks counters; disagree and shadow_read_ahead logged).
    void CompareRenderMarks(Tegra::MemoryManager& memory, GPUVAddr address, u64 size, const StreamGuardProbe& probe,
                            bool sticky_waited);
    /// render_marks=verify, R running a carried report in the packet it plays: the report's page must hold a pending
    /// position at that packet (RenderMarks::ReportCovered); otherwise counted as uncovered and logged.
    void NoteReportCoverage(DAddr address, u64 bytes);
    /// E, after a RunAhead answer: the range's mapped pages were written ahead of R; `first_after` is the first packet
    /// posted after the write (render_pages.h StampWrite).
    void StampStreamWrite(Tegra::MemoryManager& memory, GPUVAddr address, u64 size, const StreamGuardProbe& probe,
                          std::uint64_t first_after);
    /// The invalidation entries: under render_thread=on the stream-write guard already caught the render thread up where
    /// it had to, so they run ahead of it (the caches they touch take their own locks); CatchUpRender otherwise.
    void CatchUpRenderUnlessGuarded();
    /// PD2-E4-B2: counts and logs a wait for the render thread made inside E's half (must never happen).
    void NoteWaitInsideHalf();
    /// PD2-E4-B3: the scheduler's hook for a wait past the cap: moves the cap where the calling thread can.
    void ProgressCap();
    /// E4d: a lent draw, counted by reason (render_thread=on).
    void NoteLend(VideoCommon::RenderView::LendReason reason);

    void FlushWork();

    void UpdateDynamicStates(const GraphicsPipeline* pipeline);

    void HandleTransformFeedback();

    void UpdateViewportsState(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateScissorsState(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateDepthBias(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateBlendConstants(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateDepthBounds(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateStencilFaces(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateLineWidth(Tegra::Engines::Maxwell3D::Regs& regs);

    void UpdateCullMode(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateDepthBoundsTestEnable(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateDepthTestEnable(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateDepthWriteEnable(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateDepthCompareOp(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdatePrimitiveRestartEnable(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateRasterizerDiscardEnable(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateConservativeRasterizationMode(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateLineStippleEnable(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateLineStipple(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateLineRasterizationMode(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateDepthBiasEnable(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateLogicOpEnable(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateDepthClampEnable(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateAlphaToCoverageEnable(Tegra::Engines::Maxwell3D::Regs& regs,
                                     const GraphicsPipeline* pipeline);
    void UpdateAlphaToOneEnable(Tegra::Engines::Maxwell3D::Regs& regs,
                                const GraphicsPipeline* pipeline);
    void UpdateFrontFace(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateStencilOp(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateStencilTestEnable(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateLogicOp(Tegra::Engines::Maxwell3D::Regs& regs);
    void UpdateBlending(Tegra::Engines::Maxwell3D::Regs& regs, const GraphicsPipeline* pipeline);
    void UpdateColorWriteEnable(Tegra::Engines::Maxwell3D::Regs& regs);

    void UpdateVertexInput(Tegra::Engines::Maxwell3D::Regs& regs);

    Tegra::GPU& gpu;
    Tegra::MaxwellDeviceMemoryManager& device_memory;

    const Device& device;
    MemoryAllocator& memory_allocator;
    StateTracker& state_tracker;
    Scheduler& scheduler;

    StagingBufferPool staging_pool;
    DescriptorPool descriptor_pool;
    GuestDescriptorQueue guest_descriptor_queue;
    ComputePassDescriptorQueue compute_pass_descriptor_queue;
    DescriptorBufferRing descriptor_buffer_ring;
    BlitImageHelper blit_image;
    RenderPassCache render_pass_cache;

    TextureCacheRuntime texture_cache_runtime;
    TextureCache texture_cache;
    BufferCacheRuntime buffer_cache_runtime;
    BufferCache buffer_cache;
    /// PD2-E5-B2 (render_view.h): E's only; refreshed at each catch-up of render_thread=on.
    VideoCommon::RenderView::SamplesPostBudget samples_budget;
    QueryCacheRuntime query_cache_runtime;
    QueryCache query_cache;
    PipelineCache pipeline_cache;
    AccelerateDMA accelerate_dma;
    FenceManager fence_manager;
    /// SL-5 (gpu_written_lists=indirect): created by the constructor with the policy only; null otherwise.
    std::unique_ptr<ListSlotBuffer> list_slots;

    /// docs/critical-path-study.md 10.110, statistics only (BackStats::WritePageCensusProbes): the 4 KiB pages the guest
    /// writes of OnCPUWrite touch, by batch. `write_census` and `write_census_mark` are guarded by buffer_cache.mutex:
    /// OnCPUWrite (guest threads) notes under it and TakeWriteCensus (the thread that reports) summarises and clears under
    /// it. `write_census_epoch` counts the OnCachedWrites calls: written only by the thread that calls OnCachedWrites (E,
    /// or E drained), read relaxed by the writers under the lock and by the report; a stale read only moves a write to the
    /// neighbouring batch.
    VideoCommon::WritePageCensus write_census;
    std::atomic<u64> write_census_epoch{0};
    u64 write_census_mark{0}; ///< The epoch at the start of the report period
    VideoCommon::BackStats::WriteCensusSource write_census_source;
    static bool TakeWriteCensus(void* self, VideoCommon::WritePageCensus::Summary& summary, u64& batches);

    /// docs/critical-path-study.md 10.133 T2: cpu_write_texture_notice (policy), read once; guest threads read it with no
    /// lock (it never changes). Locked: the texture half of OnCPUWrite is the code of before.
    const Core::Policy::CpuWriteTextureNotice cpu_write_texture_notice{Core::Policy::Session().cpu_write_texture_notice};
    /// docs/critical-path-study.md 10.232, 10.238, 10.240, 10.243 (BW3): cpu_write_buffer_notice (policy) and GPUBack
    /// same-list fallback consumer tracking.
    const Core::Policy::CpuWriteBufferNotice cpu_write_buffer_notice{Core::Policy::Session().cpu_write_buffer_notice};
    const bool bw3_self_active{cpu_write_buffer_notice == Core::Policy::CpuWriteBufferNotice::Self};
    VideoCommon::Bw3ConsumerState bw3_consumer{};
    void FlushPendingBw3Fallbacks() {
        if (!bw3_self_active) [[likely]] {
            return;
        }
        FlushPendingBw3FallbacksSlow();
    }
    void FlushPendingBw3FallbacksSlow();
    /// The texture half of a guest write with the texture cache lock (the path of before), and with `owner` (the texture
    /// owner's quiet map; null: the path of before alone) its setter: the epoch before the classification of the whole
    /// pages, the bits after the notice when no image would be marked (QuietPages::SetBatch). Any guest thread, before
    /// the store (OnCPUWrite) or after it (CompleteCPUWrite). Returns whether the classification found an image to mark
    /// (verify judges it against the bits after the store).
    bool TextureWriteLocked(DAddr addr, u64 size, VideoCommon::QuietPages* owner);

    void CollectCommandCapture();
    struct CommandCapture;
    std::unique_ptr<CommandCapture> command_capture;

    struct SpeculativeHandleTableCache;
    std::unique_ptr<SpeculativeHandleTableCache> speculative_handle_tables;
    void ClearSpeculativeHandleTables();

    /// Zero-per-draw-overhead cache of recently accelerated !must_accelerate Fermi2D surface blits.
    /// Validated against gpu_memory->CommandMapGeneration() and texture_cache.BlitProofRevokeEpoch().
    struct RecentAcceleratedBlitCache {
        static constexpr size_t kSlots = 16;
        struct Entry {
            size_t as_id{};
            u64 map_gen{};
            u64 revoke_epoch{};
            Tegra::Engines::Fermi2D::Surface src{};
            Tegra::Engines::Fermi2D::Surface dst{};
            Tegra::Engines::Fermi2D::Filter filter{};
            bool valid{};
        };
        std::array<Entry, kSlots> entries{};
        size_t next_slot{};

        static bool SameSurface(const Tegra::Engines::Fermi2D::Surface& a,
                                const Tegra::Engines::Fermi2D::Surface& b) noexcept {
            return a.addr_lower == b.addr_lower && a.addr_upper == b.addr_upper && a.width == b.width &&
                   a.height == b.height && a.format == b.format && a.linear == b.linear && a.pitch == b.pitch &&
                   a.depth == b.depth && a.layer == b.layer && a.block_width == b.block_width &&
                   a.block_height == b.block_height && a.block_depth == b.block_depth;
        }

        [[nodiscard]] bool Matches(size_t as_id, u64 map_gen, u64 revoke_epoch,
                                   const Tegra::Engines::Fermi2D::Surface& src,
                                   const Tegra::Engines::Fermi2D::Surface& dst,
                                   Tegra::Engines::Fermi2D::Filter filter) const noexcept {
            for (const Entry& e : entries) {
                if (e.valid && e.revoke_epoch == revoke_epoch && e.map_gen == map_gen && e.as_id == as_id &&
                    e.filter == filter && SameSurface(e.src, src) && SameSurface(e.dst, dst)) {
                    return true;
                }
            }
            return false;
        }

        void Record(size_t as_id, u64 map_gen, u64 revoke_epoch, const Tegra::Engines::Fermi2D::Surface& src,
                    const Tegra::Engines::Fermi2D::Surface& dst, Tegra::Engines::Fermi2D::Filter filter) noexcept {
            for (Entry& e : entries) {
                if (e.valid && e.as_id == as_id && e.filter == filter && SameSurface(e.src, src) &&
                    SameSurface(e.dst, dst)) {
                    e.map_gen = map_gen;
                    e.revoke_epoch = revoke_epoch;
                    return;
                }
            }
            entries[next_slot] = Entry{
                .as_id = as_id,
                .map_gen = map_gen,
                .revoke_epoch = revoke_epoch,
                .src = src,
                .dst = dst,
                .filter = filter,
                .valid = true,
            };
            next_slot = (next_slot + 1) % kSlots;
        }
    };
    RecentAcceleratedBlitCache recent_accelerated_blits;

    boost::container::static_vector<u32, MAX_IMAGE_VIEWS> image_view_indices;
    std::array<VideoCommon::ImageViewId, MAX_IMAGE_VIEWS> image_view_ids;
    boost::container::static_vector<VkSampler, MAX_TEXTURES> sampler_handles;

    u32 draw_counter = 0;
    /// EDEN_CAPTURE_FAST (default true): skip reading index program words on posted draws (cached once at startup).
    bool skip_capture_index_words = [] {
        const char* v = std::getenv("EDEN_CAPTURE_FAST");
        return v == nullptr || v[0] != '0';
    }();
    /// Policy diag_skip, read once by the constructor (docs/draw-path-plan.md 16.1). Off: nothing below changes.
    VideoCommon::DiagSkip::Mode diag_skip{VideoCommon::DiagSkip::Mode::Off};
    /// Policy diag_ceiling, read once by the constructor (docs/critical-path-study.md 10.3). Off: nothing below changes.
    VideoCommon::DiagCeiling::Mode diag_ceiling{VideoCommon::DiagCeiling::Mode::Off};
    /// Policy e2_samples_budget as in effect (docs/critical-path-study.md 10.37.2, 10.40): the selection when
    /// render_thread=on runs, off otherwise. Read once by the constructor; off: every path runs as before.
    VideoCommon::E2SamplesBudget::Mode e2_samples_budget{VideoCommon::E2SamplesBudget::Mode::Off};
    std::chrono::steady_clock::time_point last_list_flush{};
    u32 last_written_color_targets = 0xff;

    /// docs/draw-path-plan.md 29 (PD-2 E2, policy render_thread): the render thread every draw is lent to; null with off
    /// (or refused), so that a draw entry tests one pointer. Stopped first by the destructor, before any cache goes.
    std::unique_ptr<VideoCommon::RenderThread::Channel<>> render_thread;
    /// render_thread=verify: the owner checks run (the scheduler's gate and each draw body).
    /// docs/draw-path-plan.md 29 (PD-2 E3, render_thread=verify): R's register view, fed by a delta per lent draw and
    /// compared with the engine at each one (render_view.h). Null unless verify.
    struct RenderViewState;
    std::unique_ptr<RenderViewState> render_view;
    /// render_thread=on (E4): posted draws and the view engine.
    bool render_thread_on{};
    /// render_marks in effect (docs/critical-path-study.md 10.153 U4; set once at creation): sticky unless
    /// render_thread=on, said in the log.
    VideoCommon::RenderMarks::Mode render_marks{VideoCommon::RenderMarks::Mode::Sticky};
    /// StopThreads ran (phase 3, or the destructor's fallback).
    bool threads_stopped{};
    /// PD2-E5-M1 (docs/draw-path-plan.md 32.20 item 3): macro_query_reads=stale and render_thread=on (inactive, said in the
    /// log, otherwise).
    bool macro_query_reads_stale{};
    /// docs/critical-path-study.md 10.153 DC3: posted_dispatch=on with render_thread=on and compute_sides=split (inactive,
    /// said in the log, otherwise; set once at creation).
    bool posted_dispatch_on{};
    /// docs/draw-path-plan.md 32.182 (native_read_back=trap, experiment; read once, the policy is frozen per process): guest
    /// reads of native channels take the buffer cache's read traps (GetFlushArea, FlushRegionForRead).
    const bool read_traps_policy{Core::Policy::NativeReadBackTraps(Core::Policy::Session().native_read_back)};
    bool track_guest_read_protection{};
    /// FlushRegion of a macro's read of a counter report: whether the range is only a report's page, so it may be read
    /// without catching R up (render_view.h DecideMacroQueryRead).
    [[nodiscard]] bool MacroQueryReadIsStale(DAddr addr, u64 size);
    /// exact_query_flush (policy, docs/critical-path-study.md 10.125 P1; render_thread=on only): FlushRegion returns
    /// without catching R up when the range is clean in every cache asked (On), or runs in full and checks that prediction
    /// against guest memory (Verify).
    using ExactQueryFlushMode = VideoCommon::RenderView::ExactQueryFlushMode;
    ExactQueryFlushMode exact_query_flush{ExactQueryFlushMode::Off};
    [[nodiscard]] bool ExactFlushIsClean(DAddr addr, u64 size, VideoCommon::CacheType which);
    /// exact_query_flush=verify's process totals (E's only), said every 16384 ranges asked in [ExactQueryFlush] lines.
    VideoCommon::RenderView::ExactFlushVerifyCounts exact_flush_counts;
    /// E's bookkeeping for one range, as render_view.h DecideExactFlush and DecidePayloadOnEngine ask it.
    struct QueryFlushProbe;
    /// render_marks=verify (docs/critical-path-study.md 10.163 U4), E: one consumer's sticky decision against the
    /// ledger's (render_marks counters; a disagreement is logged).
    void CompareConsumer(VideoCommon::RenderMarks::Consumer consumer, bool sticky_free, bool ledger_free);
    /// payload_query_on_engine in effect (render_view.h ResolvePayloadOnEngine; set once at creation): off unless
    /// render_thread=on and exact_query_flush other than off.
    VideoCommon::RenderView::PayloadOnEngineMode payload_query_on_engine{VideoCommon::RenderView::PayloadOnEngineMode::Off};
    /// payload_query_on_engine=verify: a report's bytes read before the catch-up, compared after it (10.133 P1-B1).
    struct PayloadVerifyRead {
        DAddr addr{};
        u64 bytes{};
        std::array<u8, VideoCommon::RenderView::PayloadReportMaxBytes> before{};
    };
    /// payload_query_on_engine: runs a Payload report on E without catching R up when R cannot touch its bytes (on);
    /// false when it did not run it. With verify it never runs it: it fills `verify_read` for a report on would have run,
    /// and the caller catches R up, calls CheckPayloadVerify and makes the report as before.
    bool TryPayloadQueryOnEngine(DAddr device_addr, VideoCommon::QueryType type, VideoCommon::QueryPropertiesFlags flags,
                                 u32 payload, u32 subreport, std::optional<PayloadVerifyRead>& verify_read);
    /// docs/critical-path-study.md 10.135 Q1-B1: one counter report at a device address, with the fence decision of its caller
    /// (VideoCommon::FencesDelayed(), read once where the report was decided). A report with a fence hands the decision to
    /// the coalesced signal too, which takes it instead of reading the settings again; a decision the signal did not take is
    /// counted and logged (payload_fence_unhanded, must be 0).
    /// Returns whether the report was published at once on this thread (CounterReportAt's answer).
    bool ReportAt(DAddr device_addr, VideoCommon::QueryType type, VideoCommon::QueryPropertiesFlags flags, u32 payload,
                  u32 subreport, bool fences_delayed);
    /// After the catch-up and before the report writes: R changed the bytes in between (disagree), counted and logged.
    void CheckPayloadVerify(const std::optional<PayloadVerifyRead>& verify_read);
    /// posted_blit (policy, docs/critical-path-study.md 10.129 B1) as in effect: the selection with render_thread=on, off
    /// otherwise (said in the log). Read once by the constructor; off: every surface copy runs as before.
    VideoCommon::RenderView::PostedBlitMode posted_blit{VideoCommon::RenderView::PostedBlitMode::Off};
    /// P2-B (posted_blit=proven|proven-verify): probes ConfirmedGpuImages without waiting or taking locks.
    [[nodiscard]] VideoCommon::ConfirmedGpuImages::BlitProof ProbeProvenBlit(
        const Tegra::Engines::Fermi2D::Surface& src, const Tegra::Engines::Fermi2D::Surface& dst,
        const Tegra::Engines::Fermi2D::Config& copy_config);
    /// coalesced_signal_wait (policy, docs/critical-path-study.md 10.129 F1) as in effect: the selection with render_thread=on,
    /// catchup otherwise (said in the log). Read once by the constructor; catchup: every coalesced signal catches R up.
    VideoCommon::RenderView::CoalescedSignalWaitMode coalesced_signal_wait{
        VideoCommon::RenderView::CoalescedSignalWaitMode::Catchup};
    /// posted_fence (policy, docs/critical-path-study.md 10.147 FN1) as in effect: the selection with render_thread=on, off
    /// otherwise (said in the log). Read once by the constructor; off: every entry of the fence manager reaches R as before.
    VideoCommon::RenderView::PostedFenceMode posted_fence{VideoCommon::RenderView::PostedFenceMode::Off};
    /// posted_fence: counts an entry that still reaches R (mode on only, a relaxed add).
    void NoteFenceEntry(VideoCommon::RenderView::FenceEntry entry) noexcept;
    /// posted_fence, the owner contract of the fence manager's queue (docs/critical-path-study.md 10.142 FN1-B2): called by
    /// FenceManager::SetOwnerCheck's hook at each entry of the queue, it counts (must be 0) an entry on a thread that is
    /// neither R nor one that has R caught up. R is `render_thread->OnRender()`; E (`OnLender()`) has R when
    /// `CaughtUp()`; another thread when R played every published packet.
    void CheckFenceOwner() noexcept;
    /// posted_fence=post (docs/critical-path-study.md 10.176 item 2, FN2), E at SignalSyncPoint, SignalReference and
    /// ReleaseFences: the decision of render_view.h DecidePostedFence and, when it posts, the back's half (the guest
    /// increment and the reset of the coalesced mark, FenceManager::PostFenceOnBack), the Fence packet, the uniform note and
    /// InvalidateGPUCache. Returns true when the entry is done (posted, or a release skipped); false: the caller reaches R as
    /// before. Mode post only.
    bool TryPostFence(VideoCommon::RenderView::FencePostKind kind, std::optional<u32> sync_point, bool forced);
    /// FN2, R: the Fence packet E posted (FenceManager::SignalFencePosted), its lock waits counted.
    void PlayPostedFence(PostedSlot& slot);
    /// download_lots=positional in effect (the buffer cache took the seat probe): posted_fence=post needs it.
    bool download_lots_positional{};
    /// FN2: OnCachedWrites batches that caught R up (E's, or E with R drained); read around a post's InvalidateGPUCache.
    u64 cached_write_catchups{};
    /// posted_buffer_ops (policy, docs/critical-path-study.md 10.133 B2) as in effect: the selection with render_thread=on,
    /// off otherwise (said in the log). Read once by the constructor; off: AccessAccelerateDMA catches R up as before.
    VideoCommon::RenderView::PostedBufferOpsMode posted_buffer_ops{VideoCommon::RenderView::PostedBufferOpsMode::Off};
    /// posted_buffer_ops, E: a DMA buffer copy (`src_address` read) or clear (`value`; `amount` in words) by the decision
    /// of render_view.h DecidePostedBufferOp: posted (on), staged and replayed on E after the catch-up (staged), or the
    /// path of before with the catch-up. Returns what the operation returned to the DMA engine.
    bool AccelerateBufferOp(VideoCommon::RenderView::BufferOpKind kind, GPUVAddr src_address, GPUVAddr dest_address,
                            u64 amount, u32 value);
    /// posted_buffer_ops other than off, E: the decision and, when it takes the operation, its run (posted or staged),
    /// returning what the operation returned; empty: the path of before, its reason counted and R not caught up yet (the
    /// caller does both). An inline upload (docs/critical-path-study.md 10.141 IU1) passes its bytes in `inline_data`, its
    /// size in `amount`, and `context_ok` false when its own context refuses (EDEN_INLINE_DEFER set, or the quiet
    /// comparison's statistics level, which the posted route does not run).
    std::optional<bool> TryPostedBufferOp(VideoCommon::RenderView::BufferOpKind kind, GPUVAddr src_address,
                                          GPUVAddr dest_address, u64 amount, u32 value,
                                          std::span<const u8> inline_data = {}, bool context_ok = true);
    /// IU1, E after a taken inline upload wrote the guest words: the pipeline cache's notice of before (nothing for the
    /// other two operations).
    void NoteInlineShaders(bool inline_upload, DAddr device_address, u64 size);
    /// posted_buffer_ops, E, under the cache's lock: runs the operation in a detached command scope whose commands go to
    /// `out`, and counts a replay a caller forced before the scope ended (statistics on). `slot`: the posted slot (on: its
    /// E half, as a posted WFI's), null (staged).
    template <class Operation>
    bool RunBufferOpDetached(VideoCommon::BufferCommands::Packet& out, PostedSlot* slot, Operation&& operation);
    /// wfi_guest_sync (policy, docs/critical-path-study.md 10.129 W1) as in effect: the selection with render_thread=on,
    /// refuse otherwise (said in the log). Read once by the constructor; refuse: the WFI path of before.
    VideoCommon::RenderView::WfiGuestSyncMode wfi_guest_sync{VideoCommon::RenderView::WfiGuestSyncMode::Refuse};
    /// wfi_guest_sync, E's: the guest values (and, for verify, their report ids) peeked by the last TryPostWaitForIdle;
    /// `wfi_guest_verify_armed`: verify peeked them at a refusal for the guest values, NotifyWfiWithGuestVerify compares.
    std::vector<VideoCommon::RenderView::WfiGuestValue> wfi_guest_peek;
    std::vector<std::size_t> wfi_guest_peek_ids;
    std::vector<VideoCommon::RenderView::WfiGuestValue> wfi_guest_written;
    bool wfi_guest_verify_armed{};
    /// L4-1 (32.53): the samples counter's room for SamplesPostBudget::RefreshIfCaughtUp, read with R idle.
    struct SamplesPressureReader {
        QueryCacheRuntime& runtime;
        [[nodiscard]] VideoCommon::RenderView::SamplesPressure operator()(bool with_regions) const {
            return runtime.SamplesPressure(with_regions);
        }
        void operator()(VideoCommon::RenderView::SamplesPressure& out, bool with_regions) const {
            runtime.FillSamplesPressure(out, with_regions);
        }
    };
    [[nodiscard]] SamplesPressureReader SamplesPressureSource() noexcept {
        return SamplesPressureReader{query_cache_runtime};
    }
    /// PD2-E5-D1, statistics only: counts the draw if it is an OCCL_LEAN candidate (render_view.h IsOcclLeanDraw).
    void NoteOcclLeanCandidate(const GraphicsPipeline& pipeline);
    /// PD2-E5-A2: whether a conditional-rendering region may be open on R (set by the slow ACR path when it answered true or
    /// met a mode it does not know; cleared when an End is posted). Owner: whoever runs the methods (E, or the front after
    /// AdoptLender): the order is the stream's, not a thread's.
    bool hcr_may_be_active{false};
    /// E4d: the slots of the posted draws (one per ring place), the pools seen and the page marks.
    std::unique_ptr<PostedDraws> posted_draws;
    /// PD2-E4-B3: E prepares a posted draw (stamps ticks) or R submits, never both.
    VideoCommon::RenderThread::SubmitGate submit_gate;
    /// PD2-E4-B3: the ticks every thread may treat as complete, published at caught-up moments.
    VideoCommon::RenderThread::CappedTicks capped_ticks;
    /// UB2-A: notify retained uniforms after a quiet-path guest RAM write (on the lender thread without taking a lock, or
    /// through the external uniform write filter from any other thread).
    void NoteQuietUniformWrite(DAddr addr, u64 size);
    void NoteQuietUniformWriteRange(GPUVAddr gpu_addr, DAddr first_device, u64 size);
    /// PD2-E4-B4: native draws the render thread could not record, handed to E (the shared context's owner).
    std::atomic<std::uint64_t> native_failures{0};
    /// R only: a played posted dispatch detached early read-back copies that want a submission once caught up.
    bool pending_early_flush{false};
};

} // namespace Vulkan

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <limits>
#include <mutex>
#include <span>
#include <type_traits>
// TODO: find out which don't require stable iters
#include <unordered_map>
#include "common/container/unordered_map.h"
#include "common/container/unordered_set.h"
#include <vector>
#include <boost/container/small_vector.hpp>
#include <boost/container/static_vector.hpp>
#include <queue>

#include "common/common_types.h"
#include "common/hash.h"
#include "common/literals.h"
#include "common/lru_cache.h"
#include <ranges>
#include "common/scratch_buffer.h"
#include "common/slot_vector.h"
#include "common/spin_recursive_mutex.h"
#include "video_core/buffer_cache/verify_uniform_write_log.h"
#include "video_core/texture_cache/pending_download.h"
#include "video_core/texture_cache/pending_framebuffer_removals.h"
#include "video_core/texture_cache/resolve_stats.h"
#include "common/thread_worker.h"
#include "core/policy_registry.h"
#include "video_core/compatible_formats.h"
#include "video_core/control/channel_state_cache.h"
#include "video_core/delayed_destruction_ring.h"
#include "video_core/texture_cache/alias_cover.h"
#include "video_core/texture_cache/clear_cover.h"
#include "video_core/texture_cache/confirmed_gpu_images.h"
#include "video_core/texture_cache/collector_budget.h"
#include "video_core/engines/fermi_2d.h"
#include "video_core/gpu_written_pages.h"
#include "video_core/page_ledger.h"
#include "video_core/surface.h"
#include "video_core/texture_cache/descriptor_table.h"
#include "video_core/texture_cache/discarded_ranges.h"
#include "video_core/texture_cache/framebuffer_view_index.h"
#include "video_core/texture_cache/image_base.h"
#include "video_core/texture_cache/image_info.h"
#include "video_core/texture_cache/image_view_base.h"
#include "video_core/texture_cache/render_targets.h"
#include "video_core/texture_cache/superseded_target.h"
#include "video_core/texture_cache/video_memory_census.h"
#include "video_core/texture_cache/texture_bank_reuse.h"
#include "shader_recompiler/shader_info.h"
#include "video_core/texture_cache/types.h"
#include "video_core/texture_cache/view_descriptor_index.h"
#include "video_core/textures/texture.h"

namespace Tegra {
namespace Control {
struct ChannelState;
}
} // namespace Tegra

namespace VideoCommon::RenderView {
struct ComputeTables;
}

namespace VideoCommon::FrameStats {
class Recorder;
}

namespace VideoCommon {

using Tegra::Texture::TICEntry;
using Tegra::Texture::TSCEntry;
using VideoCore::Surface::PixelFormat;
using namespace Common::Literals;

struct ImageViewInOut {
    u32 index{};
    bool blacklist{};
    ImageViewId id{};
};

/// A compact table's resolved bank as CheckFeedbackLoop sees it: the stamp identifies these unique view ids.
struct FeedbackBank {
    u64 stamp{};
    std::span<const ImageViewId> ids;
};

struct AsyncDecodeContext {
    ImageId image_id;
    Common::ScratchBuffer<u8> decoded_data;
    boost::container::small_vector<BufferImageCopy, 16> copies;
    std::mutex mutex;
    std::atomic_bool complete;
    /// The image was deleted: drop the result instead of uploading it into the slot's next image.
    bool cancelled{};
};

using TextureCacheGPUMap = ::Common::unordered_map<u64, std::vector<ImageId>, Common::IdentityHash<u64>>;

class TextureCacheChannelInfo : public ChannelInfo {
public:
    TextureCacheChannelInfo() = delete;
    TextureCacheChannelInfo(Tegra::Control::ChannelState& state) noexcept;
    TextureCacheChannelInfo(const TextureCacheChannelInfo& state) = delete;
    TextureCacheChannelInfo& operator=(const TextureCacheChannelInfo&) = delete;

    DescriptorTable<TICEntry> graphics_image_table;
    DescriptorTable<TSCEntry> graphics_sampler_table;
    DescriptorTable<TICEntry> compute_image_table;
    DescriptorTable<TSCEntry> compute_sampler_table;

    // TODO: still relies on bad iterators :(
    std::unordered_map<TICEntry, ImageViewId> image_views;
    std::unordered_map<TSCEntry, SamplerId> samplers;

    // Direct-indexed by descriptor table index (grown on demand on first/changed read); avoids a
    // hash map lookup on every texture view and sampler of every draw.
    std::vector<SamplerId> graphics_sampler_ids;
    std::vector<SamplerId> compute_sampler_ids;
    std::vector<ImageViewId> graphics_image_view_ids;
    std::vector<ImageViewId> compute_image_view_ids;

    TextureCacheGPUMap* gpu_page_table = nullptr;
    TextureCacheGPUMap* sparse_page_table = nullptr;
};

template <typename R>
struct BindlessHeapDescriptorSetType {
    using type = void*;
};

template <typename R>
    requires requires(const R& r) { r.BindlessHeapDescriptorSet(); }
struct BindlessHeapDescriptorSetType<R> {
    using type = decltype(std::declval<const R&>().BindlessHeapDescriptorSet());
};

template <class P>
class TextureCache : public VideoCommon::ChannelSetupCaches<TextureCacheChannelInfo> {
    /// Address shift for caching images into a hash table
    static constexpr u64 YUZU_PAGEBITS = 20;

    /// Enables debugging features to the texture cache
    static constexpr bool ENABLE_VALIDATION = P::ENABLE_VALIDATION;
    /// Implement blits as copies between framebuffers
    static constexpr bool FRAMEBUFFER_BLITS = P::FRAMEBUFFER_BLITS;
    /// True when some copies have to be emulated
    static constexpr bool HAS_EMULATED_COPIES = P::HAS_EMULATED_COPIES;
    /// True when the API can provide info about the memory of the device.
    static constexpr bool HAS_DEVICE_MEMORY_INFO = P::HAS_DEVICE_MEMORY_INFO;
    /// True when the API can do asynchronous texture downloads.
    static constexpr bool IMPLEMENTS_ASYNC_DOWNLOADS = P::IMPLEMENTS_ASYNC_DOWNLOADS;

    static constexpr size_t UNSET_CHANNEL{(std::numeric_limits<size_t>::max)()};

#ifdef YUZU_LEGACY
    static constexpr s64 TARGET_THRESHOLD = 3_GiB;
#else
    static constexpr s64 TARGET_THRESHOLD = 4_GiB;
#endif

    static constexpr s64 DEFAULT_EXPECTED_MEMORY = 1_GiB + 125_MiB;
    static constexpr s64 DEFAULT_CRITICAL_MEMORY = 1_GiB + 625_MiB;
    static constexpr size_t GC_EMERGENCY_COUNTS = 2;

    using Runtime = typename P::Runtime;
    using Image = typename P::Image;
    using ImageAlloc = typename P::ImageAlloc;
    using ImageView = typename P::ImageView;
    using Sampler = typename P::Sampler;
    using Framebuffer = typename P::Framebuffer;
    using AsyncBuffer = typename P::AsyncBuffer;
    using BufferType = typename P::BufferType;

    struct PendingUnswizzle {
        ImageId image_id;
        VideoCommon::ImageInfo info;
        size_t current_offset = 0;
        size_t total_size = 0;
        AsyncBuffer staging_buffer;
        size_t last_submitted_offset = 0;
        size_t bytes_per_slice;
        bool initialized = false;
    };

    struct BlitImages {
        ImageId dst_id;
        ImageId src_id;
        PixelFormat dst_format;
        PixelFormat src_format;
    };

public:
    explicit TextureCache(Runtime&, Tegra::MaxwellDeviceMemoryManager&);

    /// Withdraws the published copy of the discarded ranges: the record goes with the cache.
    ~TextureCache();

    /// Notify the cache that a new frame has been queued
    void TickFrame();

    /// D2 (docs/ocarina-walk-design.md 12): where image uploads are noted, with the statistics on.
    /// Set once by the rasterizer before any draw; it outlives the cache. Never set on OpenGL.
    void SetFrameStats(FrameStats::Recorder* recorder) noexcept {
        frame_stats_recorder = recorder;
    }

    void SetExternalGuestWriteNotices(std::function<void(DAddr, u64)> notice,
                                      std::function<void()> fallback,
                                      std::function<VerifyUniformWriteLog::WriteScope()> begin) {
        external_guest_write = std::move(notice);
        external_guest_write_fallback = std::move(fallback);
        begin_external_guest_write = std::move(begin);
    }

    /// Return a constant reference to the given image view id
    [[nodiscard]] const ImageView& GetImageView(ImageViewId id) const noexcept;

    /// Return a reference to the given image view id
    [[nodiscard]] ImageView& GetImageView(ImageViewId id) noexcept;

    /// Get the imageview from the graphics descriptor table in the specified index
    [[nodiscard]] ImageView& GetImageView(u32 index) noexcept;

    /// P2-B: enable or disable publication to confirmed_gpu_images (clears the table when turned off).
    void SetConfirmedGpuImagesActive(bool active) noexcept {
        confirmed_gpu_images_active = active;
        if (!active) {
            confirmed_gpu_images.EvictAll();
        }
    }

    /// P2-B: lock-free publication table of clean, single-sample GPU-modified images (valid only while mutex or
    /// atomic seqlock reads are used).
    [[nodiscard]] const VideoCommon::ConfirmedGpuImages::Table& ConfirmedImages() const noexcept {
        return confirmed_gpu_images;
    }

    /// Monotonic epoch bumped whenever any image is deleted, unmapped, unregistered, CPU-written, or loses GpuModified.
    /// Zero per-draw cost: lets E safely reuse proven !must_accelerate surface blits under posted_blit=on.
    [[nodiscard]] u64 BlitProofRevokeEpoch() const noexcept {
        return blit_proof_revoke_epoch.load(std::memory_order_acquire);
    }

    void BumpBlitProofRevokeEpoch() noexcept {
        blit_proof_revoke_epoch.fetch_add(1, std::memory_order_release);
    }

    /// Mark an image as modified from the GPU
    void MarkModification(ImageId id) noexcept;

    /// Fill image_view_ids with the graphics/compute images in indices
    void FillImageViews(std::span<ImageViewInOut> views, bool compute, bool blacklist = true);

    /// Handle feedback loops during draws.
    void CheckFeedbackLoop(std::span<const ImageViewInOut> views);

    /// As above, for the views plus more_ids (views bound without an element-by-element copy, see
    /// compact_texture_table.h). Only which ids are bound matters, not how often.
    void CheckFeedbackLoop(std::span<const ImageViewInOut> views, std::span<const ImageViewId> more_ids,
                           std::span<const FeedbackBank> banks = {});

    /// True if any bound texture view (direct or inside compact feedback banks) aliases a currently
    /// active color or depth render target image. Used by deferred FragmentBarrier to break the
    /// render pass only when the next draw actually reads what the pass wrote.
    [[nodiscard]] bool SamplesRenderTarget(std::span<const ImageViewInOut> views,
                                           std::span<const ImageViewId> more_ids = {},
                                           std::span<const FeedbackBank> banks = {});

    /// As SamplesRenderTarget, for the colour render targets only (policy color_feedback, video_core/feedback_barrier.h:
    /// a sampled depth target is CheckFeedbackLoop's).
    [[nodiscard]] bool SamplesColorTarget(std::span<const ImageViewInOut> views,
                                          std::span<const ImageViewId> more_ids = {},
                                          std::span<const FeedbackBank> banks = {});

    /// True if [addr, addr + size) may hold an image ever marked GpuModified in this session (lock-free).
    [[nodiscard]] bool MayHaveGpuWrites(DAddr addr, size_t size) const noexcept {
        return gpu_written_pages.Any(addr, size, std::memory_order_acquire);
    }

    /// Get the sampler from the graphics/compute descriptor table in the specified index
    Sampler* GetSampler(u32 index, bool compute);

    /// Get the sampler id from the graphics/compute descriptor table in the specified index
    SamplerId GetSamplerId(u32 index, bool compute);

    /// Return a constant reference to the given sampler id
    [[nodiscard]] const Sampler& GetSampler(SamplerId id) const noexcept;

    /// Return a reference to the given sampler id
    [[nodiscard]] Sampler& GetSampler(SamplerId id) noexcept;

    /// Refresh the state for graphics image view and sampler descriptors
    void SynchronizeGraphicsDescriptors();

    /// Refresh the state for compute image view and sampler descriptors from the tables the caller read from the engine
    /// (docs/critical-path-study.md 10.141 DC2: the cache reads no compute engine state)
    void SynchronizeComputeDescriptors(const RenderView::ComputeTables& tables);

    /// Returns the global Set 1 bindless texture heap layout when supported by the runtime.
    [[nodiscard]] auto BindlessHeapSetLayout() const noexcept {
        if constexpr (requires { runtime.BindlessHeapSetLayout(); }) {
            return runtime.BindlessHeapSetLayout();
        } else {
            return nullptr;
        }
    }

    /// Marks the global Set 1 bindless texture heap for incremental TIC/TSC rescan on next use.
    /// Thread-safe: may be called without holding `mutex`.
    void MarkBindlessHeapDirty() noexcept {
        bindless_heap_dirty.store(true, std::memory_order_relaxed);
    }

    /// Synchronizes the global Set 1 bindless texture heap against active guest TIC/TSC tables
    /// and prepares active bindless images. Returns the Set 1 descriptor set handle.
    using BindlessDescriptorSet = typename BindlessHeapDescriptorSetType<Runtime>::type;
    [[nodiscard]] BindlessDescriptorSet SyncBindlessTextureHeap(bool compute);

    /// Updates the Render Targets if they can be rescaled
    /// @retval True if the Render Targets have been rescaled.
    bool RescaleRenderTargets();

    /// Update bound render targets and upload memory if necessary
    /// @param is_clear True when the render targets are being used for clears
    /// @param clear_cover What that clear writes, as the caller is about to record it (only with is_clear). A render
    ///                    target this call creates and that the clear covers is created without its guest bytes
    ///                    (docs/gpu-contract-inventory.md 7.10.11, step 1): the caller MUST record the clear before
    ///                    anything else reads the bound targets. Null: every new target is uploaded.
    void UpdateRenderTargets(bool is_clear, const ClearCover::Clear* clear_cover = nullptr);

    /// Find a framebuffer with the currently bound render targets
    /// UpdateRenderTargets should be called before this
    Framebuffer* GetFramebuffer();

    /// Mark images in a range as modified from the CPU
    void WriteMemory(DAddr cpu_addr, size_t size);

    /// docs/draw-path-plan.md 18.2 item 5, statistics only (under the cache lock): whether WriteMemory over the range
    /// would mark an image, that is, an image lies there that is not CPU-modified yet. Changes nothing.
    [[nodiscard]] bool WriteMemoryWouldMark(DAddr cpu_addr, size_t size);

    /// docs/draw-path-plan.md 20.1 (quiet invalidations), under the cache lock: the pages the image occupies (its map views,
    /// the segments of a sparse one) stop being quiet. Called BEFORE the image loses CpuModified (RefreshContents reads guest
    /// memory right after) and when it is registered. Nothing with the policy off.
    void ArmQuietPages(ImageId image_id, const ImageBase& image);

    /// Download contents of host images to guest memory in a region
    void DownloadMemory(DAddr cpu_addr, size_t size, bool from_cpu_read = false);

    std::optional<VideoCore::RasterizerDownloadArea> GetFlushArea(DAddr cpu_addr, u64 size);

    /// Remove images in a region
    void UnmapMemory(DAddr cpu_addr, size_t size);

    /// Remove images in a region
    void UnmapGPUMemory(size_t as_id, GPUVAddr gpu_addr, size_t size);

    /// Blit an image with the given parameters
    bool BlitImage(const Tegra::Engines::Fermi2D::Surface& dst,
                   const Tegra::Engines::Fermi2D::Surface& src,
                   const Tegra::Engines::Fermi2D::Config& copy);

    /// Try to find a cached image view in the given CPU address
    [[nodiscard]] std::pair<ImageView*, bool> TryFindFramebufferImageView(
        const Tegra::FramebufferConfig& config, DAddr cpu_addr);

    /// Return true when there are uncommitted images to be downloaded
    [[nodiscard]] bool HasUncommittedFlushes() const noexcept;

    /// Lock-free check for whether uncommitted_downloads is non-empty (updated under texture_cache.mutex).
    [[nodiscard]] bool HasPendingUncommittedDownloads() const noexcept {
        return has_uncommitted_downloads.load(std::memory_order_acquire);
    }

    /// Return true when the caller should wait for async downloads
    [[nodiscard]] bool ShouldWaitAsyncFlushes() const noexcept;

    /// Commit asynchronous downloads
    void CommitAsyncFlushes();

    /// Pop asynchronous downloads
    template <class NoteGuestWrite, class Fallback>
    void PopAsyncFlushes(NoteGuestWrite&& note_guest_write, Fallback&& fallback);

    [[nodiscard]] ImageId DmaImageId(const Tegra::DMA::ImageOperand& operand, bool is_upload);

    [[nodiscard]] std::pair<Image*, BufferImageCopy> DmaBufferImageCopy(
        const Tegra::DMA::ImageCopy& copy_info, const Tegra::DMA::BufferOperand& buffer_operand,
        const Tegra::DMA::ImageOperand& image_operand, ImageId image_id, bool modifies_image);

    void DownloadImageIntoBuffer(Image* image, BufferType buffer, size_t buffer_offset,
                                 std::span<const VideoCommon::BufferImageCopy> copies,
                                 GPUVAddr address = 0, size_t size = 0);

    /// Return true when a CPU region is modified from the GPU
    [[nodiscard]] bool IsRegionGpuModified(DAddr addr, size_t size);
    [[nodiscard]] bool HasImageInRegion(DAddr addr, size_t size);

    [[nodiscard]] bool IsRescaling() const noexcept;

    [[nodiscard]] bool IsRescaling(const ImageViewBase& image_view) const noexcept;

    /// Create channel state.
    void CreateChannel(Tegra::Control::ChannelState& channel) final override;

    /// Prepare an image to be used
    void PrepareImage(ImageId image_id, bool is_modification, bool invalidate);

    /// Texture banks reused between graphics draws (texture_bank_reuse.h). Bumped wherever a
    /// resolved bank may have become stale.
    [[nodiscard]] u64 BankGeneration() const noexcept {
        return bank_generation;
    }

    /// Bumped only where image views are erased (their ids may then name other views) or channels
    /// created. Within one view generation an image view id keeps its handles and its image's
    /// scaling, so descriptors made from the same ids are the same (see PushImageDescriptors).
    [[nodiscard]] u64 ViewGeneration() const noexcept {
        return view_generation;
    }

    /// Writes the view ids last resolved for these TIC indices into ids, if still valid, after
    /// redoing what reuse cannot skip (alias synchronization, LRU ticks). Returns the bank's stamp,
    /// or 0 if it has to be resolved (FillImageViews) and stored again.
    [[nodiscard]] u64 TryReuseViewBank(u64 hash, std::span<const u32> tics, std::span<ImageViewId> ids);

    /// Keeps view ids just resolved for these TIC indices. Returns their stamp, or 0 if they cannot
    /// be kept.
    u64 StoreViewBank(u64 hash, std::span<const u32> tics, std::span<const ImageViewId> ids);

    /// As TryReuseViewBank, for sampler ids of TSC indices.
    [[nodiscard]] u64 TryReuseSamplerBank(u64 hash, std::span<const u32> tscs, std::span<SamplerId> ids);

    /// As StoreViewBank, for sampler ids of TSC indices.
    u64 StoreSamplerBank(u64 hash, std::span<const u32> tscs, std::span<const SamplerId> ids);

    Common::SpinRecursiveMutex mutex;

private:
    /// SamplesRenderTarget (with_depth) and SamplesColorTarget.
    [[nodiscard]] bool SamplesTarget(std::span<const ImageViewInOut> views, std::span<const ImageViewId> more_ids,
                                     std::span<const FeedbackBank> banks, bool with_depth);

    /// Iterate over all page indices in a range
    template <typename Func>
    static void ForEachCPUPage(DAddr addr, size_t size, Func&& func) {
        static constexpr bool RETURNS_BOOL = std::is_same_v<std::invoke_result<Func, u64>, bool>;
        const u64 page_end = (addr + size - 1) >> YUZU_PAGEBITS;
        for (u64 page = addr >> YUZU_PAGEBITS; page <= page_end; ++page) {
            if constexpr (RETURNS_BOOL) {
                if (func(page)) {
                    break;
                }
            } else {
                func(page);
            }
        }
    }

    template <typename Func>
    static void ForEachGPUPage(GPUVAddr addr, size_t size, Func&& func) {
        static constexpr bool RETURNS_BOOL = std::is_same_v<std::invoke_result<Func, u64>, bool>;
        const u64 page_end = (addr + size - 1) >> YUZU_PAGEBITS;
        for (u64 page = addr >> YUZU_PAGEBITS; page <= page_end; ++page) {
            if constexpr (RETURNS_BOOL) {
                if (func(page)) {
                    break;
                }
            } else {
                func(page);
            }
        }
    }

    void OnGPUASRegister(size_t map_id) final override;

    /// Runs the Garbage Collector.
    void RunGarbageCollector();
    void RunGarbageCollectorV2(u64 raw_used, bool idle_only);

    /// EXP121: async downloads for garbage-collector evictions (no runtime.Finish() under mutex).
    struct CollectDownload {
        ImageId image_id{};
        AsyncBuffer map{};
        boost::container::small_vector<BufferImageCopy, 16> copies{};
        u64 tick{};
        u64 frame{};
        u64 lru_tick{};
        u64 image_modification{};
        u64 cache_modification{};
        u64 staging_bytes{};
        u64 memory_bytes{};
        bool cpu_modified{};
    };
    bool QueueCollectDownload(ImageId image_id);
    void DropCollectDownload(size_t index);
    void DropCollectDownloadForImage(ImageId image_id);
    void DropCollectDownloadsIn(DAddr cpu_addr, size_t size);
    void LandCollectDownloads();

    /// EXP43 / EXP56 / EXP64 / EXP68: general render-target churn elimination.
    enum RelocationGuard : u8 {
        GuardSampled = 1, ///< Sampled or copied from in a frame after the GPU wrote it
        GuardLoaded = 2,  ///< Rendered to without a clear in a frame after the GPU wrote it
        GuardCpuRead = 4, ///< Read by the CPU (GetFlushArea / DownloadMemory)
    };
    [[nodiscard]] static bool RelocationShaped(const ImageInfo& info) noexcept {
        return info.type == ImageType::e2D && info.resources.levels == 1 &&
               info.resources.layers == 1 && info.num_samples == 1 && !info.is_sparse;
    }
    [[nodiscard]] static u64 RelocationShapeKey(const ImageInfo& info) noexcept {
        return (u64{static_cast<u32>(info.format) & 0xFF} << 56) |
               (u64{info.num_samples & 0xF} << 52) |
               (u64{static_cast<u32>(info.resources.levels) & 0xF} << 48) |
               (u64{static_cast<u32>(info.resources.layers) & 0xFFF} << 36) |
               (u64{info.size.width & 0x3FFFF} << 18) | (info.size.height & 0x3FFFF);
    }
    [[nodiscard]] static bool RtChurnEnabled() noexcept {
        static const bool enabled = [] {
            const char* val = std::getenv("EDEN_TC_RT_CHURN");
            const bool on = !(val != nullptr && val[0] == '0');
            LOG_INFO(HW_GPU, "[TextureChurn] EDEN_TC_RT_CHURN={}", on ? 1 : 0);
            return on;
        }();
        return enabled;
    }
    void DropOverlapLinks(ImageId image_id);
    void NoteRelocationGuard(ImageBase& image, RelocationGuard reason);
    void CheckCrossFrameUse(ImageBase& image, bool is_modification, bool invalidate);
    [[nodiscard]] ImageId RelocationCandidate(const ImageInfo& new_info, GPUVAddr gpu_addr,
                                              DAddr cpu_addr);
    void RelocateImage(ImageId image_id, GPUVAddr gpu_addr, DAddr cpu_addr);
    u32 RetireSlotPredecessors(const ImageInfo& new_info, GPUVAddr gpu_addr);

    /// Deletes without a download, once per frame and boundedly, the render targets a newer image of another shape has
    /// superseded (docs/gpu-contract-inventory.md 7.10.37, policy superseded_targets=sweep): each range goes to
    /// `discarded_ranges` first, and a refused record keeps the image.
    void SweepSupersededTargets();
    /// VM-0 (7.10.38), statistics only: the census of the live images by class and age, once per report interval.
    void MaybeRunVideoMemoryCensus();
    /// The size of an image in the collector's total (RegisterImage, DeleteImage) and in the census.
    [[nodiscard]] u64 AccountedImageSize(const ImageBase& image) const noexcept;
    [[nodiscard]] VideoMemoryCensus::Class ClassOfImage(const ImageBase& image) const noexcept;

    /// Find or create an image view in the guest descriptor table
    ImageViewId VisitImageView(u32 index, bool compute);

    /// Invalidates any global Set 1 bindless texture heap slots referencing `image_view_id`.
    void OnBindlessImageViewDeleted(ImageViewId image_view_id);

    /// Find or create a framebuffer with the given render target parameters
    FramebufferId GetFramebufferId(const RenderTargets& key);

    /// Refresh the contents (pixel data) of an image
    [[nodiscard]] bool IsDownloadable(const ImageBase& image) const noexcept;

    void RefreshContents(Image& image, ImageId image_id);

    /// Large layered 2D arrays whose refresh uploads only the layers written since the last upload
    /// (and chunks transfers to <= 32 MiB staging buffers).
    [[nodiscard]] bool UploadsByLayer(const Image& image) const noexcept;

    /// Records the layers touched by a CPU write to [cpu_addr, +size) without untracking the image.
    void MarkLayersWritten(ImageId image_id, Image& image, DAddr cpu_addr, size_t size);

    /// Records the layers touched by a GPU range [gpu_addr, +size) (used for sparse maps/remaps).
    void MarkLayersWrittenGpu(Image& image, GPUVAddr gpu_addr, size_t size);

    /// Uploads a subset of layers for a plain or GPU-decoded ASTC 2D array in <= 32 MiB chunks.
    void UploadLayers(Image& image, std::span<const u32> layers, bool accelerated);

    /// Upload data from guest to an image
    template <typename StagingBuffer>
    void UploadImageContents(Image& image, StagingBuffer& staging_buffer, bool accelerated);

    /// Create a new image view from a guest descriptor
    [[nodiscard]] ImageViewId CreateImageView(const TICEntry& config);

    /// The render target an image is found or created for, and the clear about to be recorded on it, if any.
    struct RenderTargetRequest {
        const ClearCover::Clear* clear{};
        bool is_depth_stencil{};
        u32 color_index{};
    };

    /// Find or create an image from the given parameters
    /// @param target Set when the image is a render target of UpdateRenderTargets
    [[nodiscard]] ImageId FindOrInsertImage(const ImageInfo& info, GPUVAddr gpu_addr,
                                            RelaxedOptions options = RelaxedOptions{},
                                            const RenderTargetRequest* target = nullptr);

    /// Find an image from the given parameters
    [[nodiscard]] ImageId FindImage(const ImageInfo& info, GPUVAddr gpu_addr,
                                    RelaxedOptions options);

    /// Create an image from the given parameters
    [[nodiscard]] ImageId InsertImage(const ImageInfo& info, GPUVAddr gpu_addr,
                                      RelaxedOptions options,
                                      const RenderTargetRequest* target = nullptr);

    /// Create a new image and join perfectly matching existing images
    /// Remove joined images from the cache
    [[nodiscard]] ImageId JoinImages(const ImageInfo& info, GPUVAddr gpu_addr, DAddr cpu_addr,
                                     const RenderTargetRequest* target = nullptr);

    /// Whether the image JoinImages has just created is a render target that the clear about to be recorded covers
    /// and that receives nothing from another image, so that it needs no upload. Counts the answer for the statistics.
    [[nodiscard]] bool IsCreatedByCoveringClear(const RenderTargetRequest* target,
                                                const ImageBase& image, bool receives_contents);

    /// P-2a (docs/ocarina-walk-design.md 39, 41.2): whether an alias copy the join's copy loop will run writes every
    /// texel of the new image (AliasCover::WritesWholeImage on the copies AddImageAlias made). JoinImages calls it
    /// after the aliases are registered and before the copies run.
    [[nodiscard]] bool JoinHasWholeAliasCopy(const Image& new_image) const;

    /// Whether the non-alias GPU-modified overlap copies in join_copies_to_do together overwrite
    /// every subresource slice of new_image (e.g. a layered shadow map or colour array assembled
    /// from per-layer render targets), making an initial guest upload redundant.
    [[nodiscard]] bool JoinHasWholeOverlapCopy(const Image& new_image) const;

    /// D1 (docs/ocarina-walk-design.md 9.2), statistics only: why the new image of a join was uploaded or not (P-2a:
    /// the covering clear, or a whole alias copy) and whether an alias copy writes it whole. JoinImages calls it with
    /// the statistics on, for 1 MiB or more of guest bytes.
    void NoteJoinForStats(const Image& new_image, const RenderTargetRequest* target, AliasCover::Upload upload,
                          bool whole_alias_copy);

    /// Deletes, without a download, the registered images whose guest range lies whole inside the render target
    /// JoinImages has just created by a clear that covers it, and records each range in `discarded_ranges`
    /// (docs/gpu-contract-inventory.md 7.10.18, step 2; a declared mitigation, policy contained_images). Called at
    /// the end of JoinImages, when the creation no longer holds the id of any other image.
    void DiscardContainedImages(const RenderTargetRequest& target, ImageId new_image_id);

    /// Observation 1 of the discard (7.10.18): a read through this cache of [cpu_addr, cpu_addr + size), whoever
    /// asks for it, that touches a discarded range. An error line and a counter when a byte the discarded image had
    /// may not have been written by the clear of the target it was discarded for; a counter otherwise.
    void ObserveDiscardedRead(DAddr cpu_addr, size_t size);

    /// The area a clear without a scissor reaches on the bound render targets, from the registers; zero when it
    /// cannot be told from them.
    [[nodiscard]] ClearCover::Area ClearCoverArea() const;

    [[nodiscard]] ImageId FindDMAImage(const ImageInfo& info, GPUVAddr gpu_addr);

    /// The CPU address of an image at gpu_addr, or a stand-in fixed by the GPU address when the
    /// range has no CPU backing (so later lookups find the same image).
    [[nodiscard]] std::optional<DAddr> ImageCpuAddress(GPUVAddr gpu_addr, size_t size) const;

    /// Return a blit image pair from the given guest blit parameters
    [[nodiscard]] std::optional<BlitImages> GetBlitImages(
        const Tegra::Engines::Fermi2D::Surface& dst, const Tegra::Engines::Fermi2D::Surface& src,
        const Tegra::Engines::Fermi2D::Config& copy);

    /// Find or create a sampler from a guest descriptor sampler
    [[nodiscard]] SamplerId FindSampler(const TSCEntry& config, bool compute);

    /// Find or create an image view for the given color buffer index
    [[nodiscard]] ImageViewId FindColorBuffer(size_t index);

    /// Find or create an image view for the depth buffer
    [[nodiscard]] ImageViewId FindDepthBuffer();

    /// Find or create a view for a render target with the given image parameters
    [[nodiscard]] ImageViewId FindRenderTargetView(const ImageInfo& info, GPUVAddr gpu_addr,
                                                   const RenderTargetRequest& target);

    /// Iterates over all the images in a region calling func
    template <typename Func>
    void ForEachImageInRegion(DAddr cpu_addr, size_t size, Func&& func);

    template <typename Func>
    void ForEachImageInRegionGPU(size_t as_id, GPUVAddr gpu_addr, size_t size, Func&& func);

    template <typename Func>
    void ForEachSparseImageInRegion(size_t as_id, GPUVAddr gpu_addr, size_t size, Func&& func);

    /// Iterates over all the images in a region calling func
    template <typename Func>
    void ForEachSparseSegment(ImageBase& image, Func&& func);

    /// Find or create an image view in the given image with the passed parameters
    [[nodiscard]] ImageViewId FindOrEmplaceImageView(ImageId image_id, const ImageViewInfo& info);

    /// Register image in the page table
    void RegisterImage(ImageId image);

    /// Unregister image from the page table. `incoming`: the ranges of an image that replaces it and is not registered
    /// yet (JoinImages), live already, so its pages stay live (docs/critical-path-study.md 10.140, U3).
    void UnregisterImage(ImageId image, std::span<const LiveImage::Range> incoming = {});

    /// docs/critical-path-study.md 10.140 (U3) with 10.151: the cache's registration as the live image's calls read it
    /// (page_ledger.h, LiveImage::Arrive and Leave), under `mutex`.
    struct LiveImageTable {
        TextureCache& cache;

        [[nodiscard]] bool Sparse(ImageId id) const {
            return True(cache.slot_images[id].flags & ImageFlagBits::Sparse);
        }
        /// Written only by ImageBase's constructor: the range the image registered with.
        [[nodiscard]] LiveImage::Range Contiguous(ImageId id) const {
            const ImageBase& image = cache.slot_images[id];
            return LiveImage::Range{image.cpu_addr, image.guest_size_bytes};
        }
        /// The segments RegisterImage mapped (sparse_views), whatever the GPU maps there now.
        template <typename Visit>
        void ForEachRecordedSegment(ImageId id, Visit&& visit) const {
            const auto it = cache.sparse_views.find(id);
            if (it == cache.sparse_views.end()) {
                return;
            }
            for (const auto map_id : it->second) {
                const ImageMapView& map = cache.slot_map_views[map_id];
                visit(LiveImage::Range{map.cpu_addr, map.size});
            }
        }
        /// The GPU mapping now, for an image not registered yet.
        template <typename Visit>
        void ForEachSegmentNow(ImageId id, Visit&& visit) const {
            cache.ForEachSparseSegment(cache.slot_images[id],
                                       [&visit]([[maybe_unused]] GPUVAddr gpu_addr, DAddr cpu_addr, size_t size) {
                                           visit(LiveImage::Range{cpu_addr, size});
                                       });
        }
        /// Every view `page_table` lists in the 1 MiB buckets of the range, with its image.
        template <typename Visit>
        void ForEachViewInBuckets(const LiveImage::Range& range, Visit&& visit) const {
            if (range.size == 0) {
                return;
            }
            ForEachCPUPage(range.address, range.size, [this, &visit](u64 page) {
                const auto page_it = cache.page_table.find(page);
                if (page_it == cache.page_table.end()) {
                    return;
                }
                for (const ImageMapId map_id : page_it->second) {
                    const ImageMapView& map = cache.slot_map_views[map_id];
                    visit(LiveImage::Range{map.cpu_addr, map.size}, map.image_id);
                }
            });
        }
    };

    /// Track CPU reads and writes for image
    void TrackImage(ImageBase& image, ImageId image_id);

    /// Stop tracking CPU reads and writes for image
    void UntrackImage(ImageBase& image, ImageId image_id);

    /// Delete image from the cache
    /// fb_removal: Defer only from UnmapMemory (a thread that does not own the scheduler, docs/draw-path-plan.md 32.13).
    void DeleteImage(ImageId image, bool immediate_delete = false,
                     FramebufferRemoval fb_removal = FramebufferRemoval::Flush);

    /// Remove image views references from the cache
    void RemoveImageViewReferences(std::span<const ImageViewId> removed_views);

    /// Per image view, the (channel, descriptor) entries of the channels' image_views maps recorded for it, so that
    /// RemoveImageViewReferences erases just those instead of scanning every map (V2.1 of docs/speed-round.md; ported
    /// from Frizti/Fritchii 3871de9d). Filled in VisitImageView, the one place an entry enters a map.
    ViewDescriptorIndex<ImageViewId, TICEntry> image_view_descriptors;

    /// Remove framebuffers using the given image views from the cache
    void RemoveFramebuffers(std::span<const ImageViewId> removed_views,
                            FramebufferRemoval fb_removal = FramebufferRemoval::Flush);

    /// PD2-E5-T1: sentences the framebuffers UnmapMemory deferred (flushing the scheduler's deferred clear first). Called
    /// under the mutex on the thread that owns the scheduler: GetFramebufferId, TickFrame (before the rings tick) and
    /// every flushing RemoveFramebuffers. One check when there is nothing pending.
    void DrainPendingFramebufferRemovals();

    /// Mark an image as modified from the GPU
    void MarkModification(ImageBase& image, ImageId image_id) noexcept;

    /// Records the guest device pages covered by `image` in gpu_written_pages (before GpuModified is set).
    void NoteGpuModifiedPages(ImageId image_id, const ImageBase& image) noexcept;

    /// P2-B: returns true if `image` is non-sparse, single-sample, clean, and the sole registered image over its pages.
    [[nodiscard]] bool IsSoleRegisteredImage(ImageId image_id, const ImageBase& image) const noexcept;

    /// P2-B: publishes or refreshes `image` in confirmed_gpu_images when eligible; otherwise evicts `image_id`.
    void TryPublishConfirmedGpuImage(ImageId image_id, const ImageBase& image) noexcept;

    /// docs/critical-path-study.md 10.164 "Quem arma" item 2 (GR1, verify): `image` became GPU-modified (MarkModification,
    /// a join, an alias): unless forced_flushed, its guest pages arm the core's owner map, as TrackImage walks them
    /// (sparse segments, sentinel addresses skipped).
    void ArmImageReadTraps(ImageId image_id, ImageBase& image);

    /// Whether ArmImageReadTraps runs: the protection in effect is verify or owner (core/read_trap_pages.h
    /// DecideProtection, with the same backend/fastmem/NCE inputs the core uses; 10.234 GR2-B2).
    [[nodiscard]] static bool ImageReadTraps();

    /// Synchronize image aliases, copying data if needed
    void SynchronizeAliases(ImageId image_id);

    /// Prepare an image view to be used
    void PrepareImageView(ImageViewId image_view_id, bool is_modification, bool invalidate);

    /// Execute copies from one image to the other, even if they are incompatible
    void CopyImage(ImageId dst_id, ImageId src_id, std::vector<ImageCopy> copies);

    /// Bind an image view as render target, downloading resources preemtively if needed
    void BindRenderTarget(ImageViewId* old_id, ImageViewId new_id);

    /// Create a render target from a given image and image view parameters
    [[nodiscard]] std::pair<FramebufferId, ImageViewId> RenderTargetFromImage(
        ImageId, const ImageViewInfo& view_info);

    /// Returns true if the current clear parameters clear the whole image of a given image view
    [[nodiscard]] bool IsFullClear(ImageViewId id);

    [[nodiscard]] std::pair<u32, u32> PrepareDmaImage(ImageId dst_id, GPUVAddr base_addr,
                                                      bool mark_as_modified);

    bool ImageCanRescale(ImageBase& image);
    void InvalidateScale(Image& image);
    bool ScaleUp(Image& image);
    bool ScaleDown(Image& image);
    u64 GetScaledImageSizeBytes(const ImageBase& image);

    void QueueAsyncDecode(Image& image, ImageId image_id);
    void TickAsyncDecode();

    void QueueAsyncUnswizzle(Image& image, ImageId image_id);
    void TickAsyncUnswizzle();

    Runtime& runtime;

    Tegra::MaxwellDeviceMemoryManager& device_memory;
    std::deque<TextureCacheGPUMap> gpu_page_table_storage;

    RenderTargets render_targets;
    u64 render_targets_serial = 0;
    u32 rt_active_mask = 0;
    std::array<ImageId, 8> rt_image_id{};
    ImageId rt_depth_image_id{};
    u64 texture_bindings_serial = 0;
    u64 last_feedback_loop_serial = 0;
    u64 last_feedback_texture_serial = 0;
    bool last_feedback_loop_result = false;
    ::Common::unordered_map<u64, std::vector<std::pair<ImageId, ImageViewId>>> feedback_bank_images;
    u64 feedback_bank_generation = 0;
    FramebufferId last_framebuffer_id{};
    u64 last_framebuffer_serial = 0;
    PendingRemovalPlan<FramebufferId> pending_framebuffer_removals; ///< PD2-E5-T1; guarded by `mutex`

    VideoCommon::GpuWrittenPages gpu_written_pages;
    VideoCommon::FramebufferViewIndex<RenderTargets, FramebufferId, ImageViewId, NUM_RT + 1> framebuffers;
    ::Common::unordered_map<u64, std::vector<ImageMapId>, Common::IdentityHash<u64>> page_table;
    ::Common::unordered_map<ImageId, boost::container::small_vector<ImageViewId, 16>> sparse_views;

    DAddr virtual_invalid_space{};

    /// Where images were discarded without a download (7.10.18): nothing leaves it but what UnmapMemory unmaps.
    /// Touched under `mutex` like the rest of the cache.
    DiscardedRanges::Set discarded_ranges;

    /// docs/critical-path-study.md 10.164 (GR1): read once; frozen per process like the policy.
    const bool image_read_traps{ImageReadTraps()};

    /// The superseded target sweep (7.10.37): the next image slot it visits, kept from frame to frame so that every
    /// image is visited once per pass, and the superseded images alive seen so far in this pass (statistics only).
    u32 superseded_cursor = 0;
    /// VM-0: the last request of the report that a census pass answered, and the passes made.
    u64 video_memory_census_taken = 0;
    u64 video_memory_census_passes = 0;
    u64 superseded_alive_pass = 0;
    u64 superseded_alive_pass_bytes = 0;
    /// The first sweep refused because the record of discarded ranges was full has logged.
    bool superseded_refusal_logged = false;

    /// The clear of the UpdateRenderTargets call in progress, for the targets it resolves; null outside it.
    const ClearCover::Clear* render_target_clear{};

    /// The last upload of each image (statistics only, empty with them off; docs/perf-ledger.md 4, P8).
    ResolveStats::UploadTable upload_stats;
    /// The images deleted lately and the path of the deletion in progress (statistics only; P8, metrics 7 and 8).
    ResolveStats::DeletedTable deleted_stats;
    ResolveStats::DeletePath delete_path_stats{ResolveStats::DeleteOther};
    /// D1 (statistics only): why the last render target created in a clear was not covered, as the index of
    /// BackStats::shared.join_clear_uncovered's reason (ClearCover::Verdict, or Count when it receives contents).
    size_t join_clear_reason_stats{0};
    FrameStats::Recorder* frame_stats_recorder{};
    AliasCover::RecreatedSizes recreated_sizes_stats;
    /// The path that created each image and the path in progress (statistics only; P8, metric 13). Callers that create
    /// images name it with a ResolveStats::CreatePathScope; a render target names its own (RenderTargetRequest).
    ResolveStats::CreatedTable created_stats;
    ResolveStats::CreatePath create_path_stats{ResolveStats::CreatedOther};
    /// Folds the time of one upload (its steps already marked) into the interval's totals and its three dearest.
    void NoteUploadCostForStats(const ImageBase& image, const ResolveStats::UploadTimer& timer);
    /// The shape of an image as the statistics compare it.
    [[nodiscard]] static ResolveStats::ImageShape ShapeForStats(const ImageBase& image);
    /// Counts an upload of an image's guest bytes for the statistics: hashes them and compares with its last upload.
    void NoteUploadForStats(const ImageBase& image, std::span<const u8> guest_bytes);

    bool has_deleted_images = false;
    bool is_rescaling = false;

    /// Validates the entry's table and snapshot against the current graphics descriptor table.
    template <typename Table>
    [[nodiscard]] bool BankTableMatches(const TextureBankKey& entry, const Table& table) const;

    /// Fills the common part of a bank entry; false if the snapshot cannot be taken or does not
    /// hold what the table resolved (the guest rewrote an entry since).
    template <typename Table>
    bool CaptureBank(TextureBankKey& entry, u64 hash, std::span<const u32> indices, const Table& table);


    u64 bank_generation = 1;
    u64 view_generation = 1;
    u64 bank_stamp = 0;
    TextureBankCache<ViewBankEntry> view_banks;
    TextureBankCache<SamplerBankEntry> sampler_banks;
    u64 total_used_memory = 0;
    u64 minimum_memory;
    u64 expected_memory;
    u64 critical_memory;
    bool native_thresholds_applied = false;
    u64 budget_check_frames = 0;
    size_t gpu_unswizzle_maxsize = 0;
    size_t swizzle_chunk_size = 0;
    u32 swizzle_slices_per_batch = 0;

    struct BufferDownload {
        GPUVAddr address;
        size_t size;
    };

    using PendingDownload = PendingImageDownload<Image>;

    Common::SlotVector<Image> slot_images;
    Common::SlotVector<ImageMapView> slot_map_views;
    Common::SlotVector<ImageView> slot_image_views;
    Common::SlotVector<ImageAlloc> slot_image_allocs;
    Common::SlotVector<Sampler> slot_samplers;
    Common::SlotVector<Framebuffer> slot_framebuffers;
    Common::SlotVector<BufferDownload> slot_buffer_downloads;

    // TODO: This data structure is not optimal and it should be reworked

    std::vector<PendingDownload> uncommitted_downloads;
    std::atomic<bool> has_uncommitted_downloads{false};
    std::deque<std::vector<PendingDownload>> committed_downloads;
    std::vector<AsyncBuffer> uncommitted_async_buffers;
    std::deque<std::vector<AsyncBuffer>> async_buffers;
    std::deque<AsyncBuffer> async_buffers_death_ring;
    std::vector<CollectDownload> collect_downloads;
    u64 collect_download_staging = 0;
    u64 collect_download_memory = 0;
    u64 collect_async_queued = 0;
    u64 collect_async_landed = 0;
    u64 collect_async_dropped = 0;

    // EXP43 / EXP56 / EXP64 / EXP68 state and counters.
    ::Common::unordered_map<u64, u8> relocation_guarded_shapes;
    ::Common::unordered_map<GPUVAddr, u8> relocation_guarded_addresses;
    ::Common::unordered_map<GPUVAddr, std::pair<u32, u32>> clear_exact_pending;
    ::Common::unordered_set<GPUVAddr> clear_exact_unsafe;
    u64 rt_churn_relocated = 0;
    u64 rt_churn_retired = 0;
    u64 rt_churn_clear_exact = 0;
    u64 rt_churn_depth_skip = 0;
    u64 identical_upload_skips = 0;
    u64 identical_upload_skipped_bytes = 0;
    u64 sparse_partial_remaps = 0;

    struct LRUItemParams {
        using ObjectType = ImageId;
        using TickType = u64;
    };
    Common::LeastRecentlyUsedCache<LRUItemParams> lru_cache;

 #ifdef YUZU_LEGACY
    static constexpr size_t TICKS_TO_DESTROY = 6;
 #else
    static constexpr size_t TICKS_TO_DESTROY = 8;
#endif
    DelayedDestructionRing<Image, TICKS_TO_DESTROY> sentenced_images;
    /// The estimated bytes of `sentenced_images`, pushed and ticked with it (7.10.37): kept out of the driver's usage the
    /// collector decides on.
    CollectorBudget::SentencedBytes<TICKS_TO_DESTROY> sentenced_image_bytes;
    DelayedDestructionRing<ImageView, TICKS_TO_DESTROY> sentenced_image_view;
    DelayedDestructionRing<Framebuffer, TICKS_TO_DESTROY> sentenced_framebuffers;

    ::Common::unordered_map<GPUVAddr, ImageAllocId> image_allocs_table;

    Common::ScratchBuffer<u8> swizzle_data_buffer;
    Common::ScratchBuffer<u8> unswizzle_data_buffer;

    u64 modification_tick = 0;
    u64 frame_tick = 0;

    Common::ThreadWorker texture_decode_worker{1, "TextureDecoder", {},
                                               Common::ThreadPlacement::Efficiency};
    std::vector<std::unique_ptr<AsyncDecodeContext>> async_decodes;

    std::deque<PendingUnswizzle> unswizzle_queue;
    u8 current_unswizzle_frame{}; // read and decremented before the first unswizzle sets it

    // The live image's buffers (U3, under `mutex`), and the ranges of the image JoinImages makes, live before its
    // overlaps leave.
    LiveImage::Scratch live_image_scratch;
    std::vector<LiveImage::Range> live_registered;
    std::vector<LiveImage::Range> live_incoming;

    // Join caching
    boost::container::small_vector<ImageId, 4> join_overlap_ids;
    ::Common::unordered_set<ImageId> join_overlaps_found;
    boost::container::small_vector<ImageId, 4> join_left_aliased_ids;
    boost::container::small_vector<ImageId, 4> join_right_aliased_ids;
    ::Common::unordered_set<ImageId> join_ignore_textures;
    boost::container::small_vector<ImageId, 4> join_bad_overlap_ids;
    struct JoinCopy {
        bool is_alias;
        ImageId id;
    };
    boost::container::small_vector<JoinCopy, 4> join_copies_to_do;
    ::Common::unordered_map<ImageId, size_t> join_alias_indices;
    std::function<void(DAddr, u64)> external_guest_write;
    std::function<void()> external_guest_write_fallback;
    std::function<VerifyUniformWriteLog::WriteScope()> begin_external_guest_write;
    bool confirmed_gpu_images_active{false};
    VideoCommon::ConfirmedGpuImages::Table confirmed_gpu_images;
    std::atomic<u64> blit_proof_revoke_epoch{1};

    // Global Set 1 bindless texture heap tracking state (zero overhead when unused).
    std::atomic<bool> bindless_heap_dirty{true};
    bool bindless_heap_ever_used{false};
    bool bindless_active_slots_dirty{false};
    GPUVAddr bindless_tic_addr{0};
    u32 bindless_tic_limit{0};
    GPUVAddr bindless_tsc_addr{0};
    u32 bindless_tsc_limit{0};
    size_t bindless_channel_id{~size_t{0}};
    u64 bindless_heap_bank_gen{0};
    u64 bindless_heap_mod_tick{0};
    u64 bindless_heap_lru_frame{~u64{0}};
    std::vector<TICEntry> bindless_shadow_tics;
    std::vector<u8> bindless_tic_page_nonzero;
    std::vector<TSCEntry> bindless_shadow_tscs;
    std::vector<u8> bindless_tsc_page_nonzero;
    std::vector<ImageViewId> bindless_slot_views;
    std::vector<u32> bindless_active_slots;
    std::vector<u32> bindless_pending_null_slots;
    ::Common::unordered_map<ImageViewId, boost::container::small_vector<u32, 2>>
        bindless_view_to_slots;
};

} // namespace VideoCommon

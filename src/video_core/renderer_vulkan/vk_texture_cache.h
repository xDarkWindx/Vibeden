// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include "common/container/unordered_set.h"
#include "video_core/texture_cache/texture_cache_base.h"

#include "shader_recompiler/byte_addressed_image.h"
#include "shader_recompiler/shader_info.h"
#include "video_core/renderer_vulkan/vk_compute_pass.h"
#include "video_core/renderer_vulkan/vk_render_pass_cache.h"
#include "video_core/renderer_vulkan/vk_staging_buffer_pool.h"
#include "video_core/texture_cache/image_view_base.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"

namespace Settings {
struct ResolutionScalingInfo;
}

namespace Vulkan {

using Common::SlotVector;
using VideoCommon::ImageId;
using VideoCommon::NUM_RT;
using VideoCommon::Region2D;
using VideoCore::Surface::PixelFormat;

class BlitImageHelper;
class DescriptorPool;
class Device;
class Image;
class ImageView;
class Framebuffer;
class RenderPassCache;
class StagingBufferPool;
class Scheduler;

struct ByteAddressedShadow {
    VkImage original = VK_NULL_HANDLE;
    VkImage packed = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkBuffer bridge = VK_NULL_HANDLE;
    Shader::PackedImageExtent extent{};
};

static constexpr std::array<Shader::TextureType, Shader::Info::BINDLESS_TEXTURE_BINDINGS>
    BINDLESS_HEAP_TEXTURE_TYPES{{
        Shader::TextureType::Color1D,
        Shader::TextureType::Color2D,
        Shader::TextureType::Color3D,
        Shader::TextureType::ColorCube,
        Shader::TextureType::ColorArray1D,
        Shader::TextureType::ColorArray2D,
        Shader::TextureType::ColorArrayCube,
    }};

struct BindlessImageUpdate {
    u32 slot{};
    std::array<VkImageView, Shader::Info::BINDLESS_TEXTURE_BINDINGS> views{};
};

struct BindlessSamplerUpdate {
    u32 slot{};
    VkSampler sampler{VK_NULL_HANDLE};
};

class TextureCacheRuntime {
public:
    explicit TextureCacheRuntime(const Device& device_, Scheduler& scheduler_,
                                 MemoryAllocator& memory_allocator_,
                                 StagingBufferPool& staging_buffer_pool_,
                                 BlitImageHelper& blit_image_helper_,
                                 RenderPassCache& render_pass_cache_,
                                 DescriptorPool& descriptor_pool,
                                 ComputePassDescriptorQueue& compute_pass_descriptor_queue);

    using BindlessImageUpdate = Vulkan::BindlessImageUpdate;
    using BindlessSamplerUpdate = Vulkan::BindlessSamplerUpdate;
    static constexpr auto BindlessTextureTypes = Vulkan::BINDLESS_HEAP_TEXTURE_TYPES;

    [[nodiscard]] VkDescriptorSetLayout BindlessHeapSetLayout() const noexcept {
        return *bindless_heap_set_layout;
    }

    [[nodiscard]] VkDescriptorSet BindlessHeapDescriptorSet() const noexcept {
        return bindless_heap_set;
    }

    void UpdateBindlessHeap(std::span<const BindlessImageUpdate> image_updates,
                            std::span<const BindlessSamplerUpdate> sampler_updates);

    void Finish();

    [[nodiscard]] u64 CurrentTick() const noexcept;

    [[nodiscard]] bool IsFree(u64 tick) const noexcept;

    [[nodiscard]] u64 PendingAsyncFreeBytes() const noexcept;

    void FreeImageAsync(vk::Image&& image, u64 bytes);

    StagingBufferRef UploadStagingBuffer(size_t size, bool deferred = false);

    StagingBufferRef DownloadStagingBuffer(size_t size, bool deferred = false);

    void InvalidateStaging(const StagingBufferRef& ref);

    void FreeDeferredStagingBuffer(StagingBufferRef& ref);

    struct PooledImageKey {
        VkImageCreateFlags flags{};
        VkImageType image_type{};
        VkFormat format{};
        u32 width{};
        u32 height{};
        u32 depth{};
        u32 mip_levels{};
        u32 array_layers{};
        VkSampleCountFlagBits samples{};
        VkImageTiling tiling{};
        VkImageUsageFlags usage{};
        u64 view_formats_hash{};

        bool operator==(const PooledImageKey&) const noexcept = default;
    };

    struct PooledImageKeyHash {
        size_t operator()(const PooledImageKey& k) const noexcept {
            u64 h = 14695981039346656037ULL;
            auto mix = [&h](u64 v) noexcept {
                h ^= v;
                h *= 1099511628211ULL;
            };
            mix(static_cast<u64>(k.flags));
            mix(static_cast<u64>(k.image_type));
            mix(static_cast<u64>(k.format));
            mix((static_cast<u64>(k.width) << 32) | k.height);
            mix((static_cast<u64>(k.depth) << 32) | k.mip_levels);
            mix((static_cast<u64>(k.array_layers) << 32) | static_cast<u64>(k.samples));
            mix((static_cast<u64>(k.tiling) << 32) | static_cast<u64>(k.usage));
            mix(k.view_formats_hash);
            return static_cast<size_t>(h);
        }
    };

    [[nodiscard]] vk::Image AcquireOrCreateImage(const VideoCommon::ImageInfo& info,
                                                 std::span<const VkFormat> format_views,
                                                 PooledImageKey& out_key, u64& out_bytes,
                                                 std::optional<VkFormat> format_override = {});

    void ReturnPooledImage(const PooledImageKey& key, vk::Image&& image, u64 bytes);

    u64 FlushImagePool();

    void TickFrame();

    void FlushDeferredClear();

    u64 GetDeviceLocalMemory() const;

    u64 GetDeviceMemoryUsage() const;

    u64 GetDeviceMemoryBudget() const;

    [[nodiscard]] u64 GetAllocatorFreeSlackBytes() const;

    bool CanReportMemoryUsage() const;

    bool CanDownloadMsaa(const VideoCommon::ImageInfo& info) const;

    [[nodiscard]] VkImage AcquireMsaaScratchImage(const VkImageCreateInfo& image_ci);

    void ReleaseMsaaScratchImage(VkImage image);

    void BlitImage(Framebuffer* dst_framebuffer, ImageView& dst, ImageView& src,
                   const Region2D& dst_region, const Region2D& src_region,
                   Tegra::Engines::Fermi2D::Filter filter,
                   Tegra::Engines::Fermi2D::Operation operation);

    void CopyImage(Image& dst, Image& src, std::span<const VideoCommon::ImageCopy> copies);

    void CopyImageMSAA(Image& dst, Image& src, std::span<const VideoCommon::ImageCopy> copies);

    bool ShouldReinterpret(Image& dst, Image& src);

    void ReinterpretImage(Image& dst, Image& src, std::span<const VideoCommon::ImageCopy> copies);

    void ConvertImage(Framebuffer* dst, ImageView& dst_view, ImageView& src_view);

    bool CanAccelerateImageUpload(Image&) const noexcept {
        return false;
    }

    bool CanUploadMSAA() const noexcept {
        return true;
    }

    void AccelerateImageUpload(Image&, const StagingBufferRef&,
                               std::span<const VideoCommon::SwizzleParameters>,
                               u32 z_start, u32 z_count);

    [[nodiscard]] bool CanAccelerateImageUploadLayers(const Image& image) const noexcept;

    void AccelerateImageUploadLayers(Image&, const StagingBufferRef&,
                                     std::span<const VideoCommon::SwizzleParameters>,
                                     std::span<const u32> layers);

    /// Inventory 7.11.12, item 1: whether a new ASTC image takes the GPU transcode to BC1/BC3,
    /// decided once from the settings at its creation; `bc3` is set to the format it encodes.
    /// Counts the images that asked for the route and did not get it (statistics).
    [[nodiscard]] bool TakesAstcTranscodeRoute(const VideoCommon::ImageInfo& info, bool& bc3);

    /// Inventory 7.11.12, item 5, called by the texture cache before it reads the guest bytes of
    /// an accelerated upload. Returns true when the upload may go on accelerated: the image is not
    /// on the transcode route, or its temporary is now reserved for it. False means no temporary
    /// (out of memory, logged and counted) or an unexpected level layout: this upload goes the
    /// CPU's way whole, and the next upload of the image tries again.
    [[nodiscard]] bool ReserveAstcTranscode(const Image& image);

    /// The reservation must have been consumed by the accelerated upload of the same refresh; one
    /// left over is a defect (logged, asserted, and retired).
    void CheckAstcTranscodeConsumed();

    void InsertUploadMemoryBarrier() {}

    void TransitionImageLayout(Image& image);

    bool HasBrokenTextureViewFormats() const noexcept {
        // No known Vulkan driver has broken image views
        return false;
    }

    bool HasNativeBgr() const noexcept {
        // All known Vulkan drivers can natively handle BGR textures
        return true;
    }

    [[nodiscard]] VkBuffer GetTemporaryBuffer(size_t needed_size);

    struct ResolveShadow {
        vk::Image image;
        vk::ImageView view;
        VkFormat format = VK_FORMAT_UNDEFINED;
        VkExtent2D extent{};
        u32 layers = 0;
        VkImageAspectFlags aspect_mask = VK_IMAGE_ASPECT_COLOR_BIT;
        bool up_to_date = false;
    };

    [[nodiscard]] VkImageView GetOrCreateResolveShadow(VkImage msaa_image, VkFormat format,
                                                       VkExtent2D extent, u32 layers,
                                                       VkImageAspectFlags aspect_mask);

    [[nodiscard]] const ResolveShadow* GetValidResolveShadow(VkImage msaa_image) const;

    void InvalidateResolveShadow(VkImage msaa_image);

    void MarkResolveShadowUpToDate(VkImage msaa_image);

    void EraseResolveShadow(VkImage msaa_image);

    [[nodiscard]] ByteAddressedShadow CreateByteAddressedShadow(const ImageView& view);

    void RetireByteAddressedShadow(const ByteAddressedShadow& shadow);

    static void CopyByteAddressedShadow(vk::CommandBuffer cmdbuf,
                                        const ByteAddressedShadow& shadow, bool unpack);

    std::span<const VkFormat> ViewFormats(PixelFormat format) {
        return view_formats[static_cast<std::size_t>(format)];
    }

    void BarrierFeedbackLoop();

    bool IsFormatDitherable(VideoCore::Surface::PixelFormat format);
    bool IsFormatScalable(VideoCore::Surface::PixelFormat format);

    VkFormat GetSupportedFormat(VkFormat requested_format, VkFormatFeatureFlags required_features) const;

    const Device& device;
    Scheduler& scheduler;
    MemoryAllocator& memory_allocator;
    StagingBufferPool& staging_buffer_pool;
    BlitImageHelper& blit_image_helper;
    RenderPassCache& render_pass_cache;
    /// Lote A (A4): the first sampler any Sampler created; one that the driver refuses at its object limit borrows it.
    std::atomic<VkSampler> spare_sampler{VK_NULL_HANDLE};
    std::optional<ASTCDecoderPass> astc_decoder_pass;
    /// Present only when the GPU transcode route exists for this run (inventory 7.11.12, item 8).
    std::optional<BcEncoderPass> bc_encoder_pass;
    bool astc_transcode_bc3 = false; ///< The format of the route: BC3 (else BC1)

    std::optional<BlockLinearUnswizzle3DPass> bl3d_unswizzle_pass;
    const Settings::ResolutionScalingInfo& resolution;
    std::array<std::vector<VkFormat>, VideoCore::Surface::MaxPixelFormat> view_formats;

    static constexpr size_t indexing_slots = 8 * sizeof(size_t);
    std::array<vk::Buffer, indexing_slots> buffers{};
    struct MsaaScratchKey {
        VkFormat format;
        VkImageType type;
        u32 width;
        u32 height;
        u32 depth;
        u32 levels;
        u32 layers;
        VkImageUsageFlags usage;
        VkImageCreateFlags flags;

        bool operator==(const MsaaScratchKey&) const noexcept = default;
    };

    struct MsaaScratchImage {
        MsaaScratchKey key;
        vk::Image image;
        u64 tick;
        u32 unused_frames;
    };

    std::vector<MsaaScratchImage> msaa_scratch_images;

    /// The R8G8B8A8_UNORM image the ASTC decoder writes and the BC encoder reads (inventory
    /// 7.11.12, item 2). Owned by the runtime, on the thread that owns the texture cache.
    struct AstcTranscodeTemporary {
        vk::Image image;
        std::vector<vk::ImageView> views; ///< One storage view per level
        u32 width;
        u32 height;
        u32 levels;
        u32 layers;
        u64 bytes;         ///< Its memory requirement (statistics)
        u64 tick;          ///< The tick of the copy that last read it (item 6)
        u32 unused_frames; ///< Frames spent in the free list (item 7)
    };

    void TranscodeAstcToBc(Image& image, const StagingBufferRef& map,
                           std::span<const VideoCommon::SwizzleParameters> swizzles);

    [[nodiscard]] std::optional<AstcTranscodeTemporary> CreateAstcTranscodeTemporary(
        u32 width, u32 height, u32 levels, u32 layers);

    void NoteAstcTemporaryBytes() const;

    /// The temporary reserved by ReserveAstcTranscode and the image it was reserved for (an
    /// identity only, never dereferenced): consumed by that image's accelerated upload in the same
    /// RefreshContents.
    std::optional<AstcTranscodeTemporary> reserved_transcode;
    const Image* reserved_transcode_owner = nullptr;
    /// Temporaries whose copy the GPU may still be reading; they leave when their tick is free.
    std::vector<AstcTranscodeTemporary> retiring_transcodes;
    /// Temporaries the GPU is done with, kept for the next upload of the same shape (item 7,
    /// zortos 6d4c595): at most 256 MiB, each dropped after 60 frames unused.
    std::vector<AstcTranscodeTemporary> free_transcodes;
    u64 astc_temporary_in_flight_bytes = 0;
    u64 astc_temporary_free_bytes = 0;
    u32 unflushed_astc_transcodes = 0;
    u64 unflushed_astc_transcode_bytes = 0;
    /// The report interval of the last reading of the allocator's statistics (statistics only).
    u64 allocator_stats_interval{~u64{0}};
    ::Common::unordered_map<VkImage, ResolveShadow> resolve_shadows;
    std::vector<std::pair<u64, ResolveShadow>> pending_resolve_shadows;

    struct PendingByteAddressedShadow {
        u64 tick{};
        vk::Image image;
        vk::ImageView view;
        vk::Buffer bridge;
    };
    std::deque<PendingByteAddressedShadow> pending_byte_addressed_shadows;

    struct PooledImageEntry {
        PooledImageKey key;
        vk::Image image;
        u64 bytes{};
        u64 tick{};
        u32 unused_frames{};
    };
    std::mutex image_pool_mutex;
    std::vector<PooledImageEntry> retiring_image_pool;
    ::Common::unordered_map<PooledImageKey, std::vector<PooledImageEntry>, PooledImageKeyHash>
        free_image_pool;
    ::Common::unordered_set<PooledImageKey, PooledImageKeyHash> proven_image_shapes;
    u64 image_pool_free_bytes{};
    u64 image_pool_retiring_bytes{};
    u64 image_pool_hits{};
    u64 image_pool_misses{};
    u64 image_pool_evicts{};
    u64 image_pool_frame_counter{};
    std::atomic<bool> image_pool_under_pressure{false};

    void InitBindlessTextureHeap();

    vk::Sampler bindless_default_sampler;
    vk::DescriptorSetLayout bindless_heap_set_layout;
    vk::DescriptorPool bindless_heap_pool;
    vk::DescriptorSets bindless_heap_sets;
    VkDescriptorSet bindless_heap_set{VK_NULL_HANDLE};
    std::vector<VkDescriptorImageInfo> bindless_write_infos;
    std::vector<VkWriteDescriptorSet> bindless_write_descs;

    /// Low-priority background thread for destroying retired VkImage / VmaAllocation objects off
    /// GPUBack and outside texture_cache.mutex (adapted from Fritchii ImageFreeQueue). Declared last
    /// so it drains and joins before memory_allocator / device are destroyed.
    class AsyncImageFreeQueue {
    public:
        static constexpr u64 MaxPendingBytes = 256ULL << 20;

        explicit AsyncImageFreeQueue(bool enabled_);
        ~AsyncImageFreeQueue();

        AsyncImageFreeQueue(const AsyncImageFreeQueue&) = delete;
        AsyncImageFreeQueue& operator=(const AsyncImageFreeQueue&) = delete;

        [[nodiscard]] bool Enabled() const noexcept {
            return enabled;
        }
        [[nodiscard]] u64 PendingBytes() const noexcept {
            return pending_bytes.load(std::memory_order_acquire);
        }
        void Push(vk::Image&& image, u64 bytes);

    private:
        void Run(std::stop_token stop_token);

        bool enabled{};
        std::mutex mutex;
        std::condition_variable_any cv;
        std::vector<std::pair<vk::Image, u64>> queue;
        std::atomic<u64> pending_bytes{};
        std::jthread thread;
    };
    AsyncImageFreeQueue async_image_free;
};

class Framebuffer {
public:
    explicit Framebuffer(TextureCacheRuntime& runtime, std::span<ImageView*, NUM_RT> color_buffers,
                         ImageView* depth_buffer, const VideoCommon::RenderTargets& key);

    explicit Framebuffer(TextureCacheRuntime& runtime, ImageView* color_buffer,
                         ImageView* depth_buffer, VkExtent2D extent, bool is_rescaled);

    ~Framebuffer();

    Framebuffer(const Framebuffer&) = delete;
    Framebuffer& operator=(const Framebuffer&) = delete;

    Framebuffer(Framebuffer&&) = default;
    Framebuffer& operator=(Framebuffer&&) = default;

    void CreateFramebuffer(TextureCacheRuntime& runtime,
                           std::span<ImageView*, NUM_RT> color_buffers, ImageView* depth_buffer,
                           bool is_rescaled = false);

    [[nodiscard]] VkFramebuffer Handle() const noexcept {
        return *framebuffer;
    }

    [[nodiscard]] VkRenderPass RenderPass() const noexcept {
        return renderpass;
    }

    [[nodiscard]] const RenderPassKey& RenderPassKeyBase() const noexcept {
        return render_pass_key;
    }

    [[nodiscard]] VkRenderPass RenderPassVariant(u32 color_clear_mask, bool depth_stencil_clear,
                                                 u32 color_discard_mask,
                                                 bool depth_stencil_discard) const;

    [[nodiscard]] VkExtent2D RenderArea() const noexcept {
        return render_area;
    }

    [[nodiscard]] VkSampleCountFlagBits Samples() const noexcept {
        return samples;
    }

    [[nodiscard]] u32 NumColorBuffers() const noexcept {
        return num_color_buffers;
    }

    [[nodiscard]] u32 NumImages() const noexcept {
        return num_images;
    }

    [[nodiscard]] const std::array<VkImage, 9>& Images() const noexcept {
        return images;
    }

    [[nodiscard]] const std::array<VkImageSubresourceRange, 9>& ImageRanges() const noexcept {
        return image_ranges;
    }

    [[nodiscard]] bool HasAspectColorBit(size_t index) const noexcept {
        return (image_ranges.at(rt_map[index]).aspectMask & VK_IMAGE_ASPECT_COLOR_BIT) != 0;
    }

    [[nodiscard]] bool HasAspectDepthBit() const noexcept {
        return has_depth;
    }

    [[nodiscard]] bool HasAspectStencilBit() const noexcept {
        return has_stencil;
    }

    [[nodiscard]] bool IsRescaled() const noexcept {
        return is_rescaled;
    }

    [[nodiscard]] bool DiscardsMsaaColor() const noexcept {
        return discard_msaa_color;
    }

    [[nodiscard]] bool DiscardsMsaaDepthStencil() const noexcept {
        return discard_msaa_depth_stencil;
    }

    /// Records that a render pass has begun, so its resolve attachments will hold valid contents
    /// once it ends.
    void MarkResolveShadowsUpToDate() const;

private:
    static constexpr size_t NUM_MEMOIZED_RENDER_PASS_VARIANTS = 8;

    vk::Framebuffer framebuffer;
    VkRenderPass renderpass{};
    VkExtent2D render_area{};
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    u32 num_color_buffers = 0;
    u32 num_images = 0;
    std::array<VkImage, 9> images{};
    std::array<VkImageSubresourceRange, 9> image_ranges{};
    std::array<size_t, NUM_RT> rt_map{};
    bool has_depth{};
    bool has_stencil{};
    bool is_rescaled{};
    std::array<VkImage, 9> resolve_shadow_images{};
    u32 num_resolve_shadows = 0;
    TextureCacheRuntime* runtime_ptr{nullptr};
    RenderPassKey render_pass_key{};
    RenderPassCache* render_pass_cache{nullptr};
    bool discard_msaa_color{};
    bool discard_msaa_depth_stencil{};
    mutable std::array<u32, NUM_MEMOIZED_RENDER_PASS_VARIANTS> variant_keys{};
    mutable std::array<VkRenderPass, NUM_MEMOIZED_RENDER_PASS_VARIANTS> variant_render_passes{};
    mutable u32 num_memoized_variants{};
};

class Image : public VideoCommon::ImageBase {
public:
    explicit Image(TextureCacheRuntime&, const VideoCommon::ImageInfo& info, GPUVAddr gpu_addr,
                   VAddr cpu_addr);
    explicit Image(const VideoCommon::NullImageParams&);

    ~Image();

    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;

    Image(Image&&) = default;
    Image& operator=(Image&&) = default;

    void UploadMemory(VkBuffer buffer, VkDeviceSize offset,
                      std::span<const VideoCommon::BufferImageCopy> copies);

    void UploadMemory(const StagingBufferRef& map,
                      std::span<const VideoCommon::BufferImageCopy> copies);

    void DownloadMemory(VkBuffer buffer, size_t offset,
                        std::span<const VideoCommon::BufferImageCopy> copies);

    void DownloadMemory(std::span<VkBuffer> buffers, std::span<size_t> offsets,
                        std::span<const VideoCommon::BufferImageCopy> copies);

    void DownloadMemory(const StagingBufferRef& map,
                        std::span<const VideoCommon::BufferImageCopy> copies);

    void AllocateComputeUnswizzleImage();

    [[nodiscard]] VkImage Handle() const noexcept {
        return *(this->*current_image);
    }

    [[nodiscard]] VkImageAspectFlags AspectMask() const noexcept {
        return aspect_mask;
    }

    [[nodiscard]] VkImageUsageFlags UsageFlags() const noexcept {
        return (this->*current_image).UsageFlags();
    }

    /// Returns true when the image is already initialized without changing it.
    [[nodiscard]] bool IsInitialized() const noexcept {
        return initialized;
    }

    /// Returns true when the image is already initialized and mark it as initialized
    [[nodiscard]] bool ExchangeInitialization() noexcept {
        return std::exchange(initialized, true);
    }

    [[nodiscard]] u32 HostMipLevels() const noexcept {
        return static_cast<u32>((std::max)(info.resources.levels - static_cast<s32>(host_level_offset), 1));
    }

    VkImageView StorageImageView(s32 level) noexcept;

    VkImageView StorageImageLayerView(s32 level, u32 layer);

    /// Inventory 7.11.12, item 1: decoded and re-compressed to BC on the GPU, decided at creation.
    [[nodiscard]] bool UsesAstcTranscode() const noexcept {
        return astc_transcode;
    }

    /// The BC format of the transcode route: BC3, else BC1.
    [[nodiscard]] bool AstcTranscodeBc3() const noexcept {
        return astc_transcode_bc3;
    }

    bool IsRescaled() const noexcept;

    bool ScaleUp(bool ignore = false);

    bool ScaleDown(bool ignore = false);

    u64 allocation_tick;

    friend class BlockLinearUnswizzle3DPass;

private:
    bool BlitScaleHelper(bool scale_up);

    bool NeedsScaleHelper() const;

    Scheduler* scheduler{};
    TextureCacheRuntime* runtime{};

    vk::Image original_image;
    vk::Image scaled_image;
    TextureCacheRuntime::PooledImageKey original_pool_key{};
    u64 original_pool_bytes{};
    TextureCacheRuntime::PooledImageKey scaled_pool_key{};
    u64 scaled_pool_bytes{};

    vk::Buffer compute_unswizzle_buffer;
    VkDeviceSize compute_unswizzle_buffer_size = 0;
    bool has_compute_unswizzle_buffer = false;

    void AllocateComputeUnswizzleBuffer(u32 max_slices);

    // Use a pointer to field because it is relative, so that the object can be
    // moved without breaking the reference.
    vk::Image Image::*current_image{};

    std::vector<vk::ImageView> storage_image_views;
    std::vector<vk::ImageView> storage_layer_views;
    VkImageAspectFlags aspect_mask = 0;
    bool initialized = false;
    bool astc_transcode = false;
    bool astc_transcode_bc3 = false;

    std::optional<Framebuffer> scale_framebuffer;
    std::optional<Framebuffer> normal_framebuffer;
    std::unique_ptr<ImageView> scale_view;
    std::unique_ptr<ImageView> normal_view;
};

class ImageView : public VideoCommon::ImageViewBase {
public:
    explicit ImageView(TextureCacheRuntime&, const VideoCommon::ImageViewInfo&, ImageId, Image&);
    explicit ImageView(TextureCacheRuntime&, const VideoCommon::ImageViewInfo&, ImageId, Image&,
                       const SlotVector<Image>&);
    explicit ImageView(TextureCacheRuntime&, const VideoCommon::ImageInfo&,
                       const VideoCommon::ImageViewInfo&, GPUVAddr);
    explicit ImageView(TextureCacheRuntime&, const VideoCommon::NullImageViewParams&);

    ~ImageView();

    ImageView(const ImageView&) = delete;
    ImageView& operator=(const ImageView&) = delete;

    ImageView(ImageView&&) = default;
    ImageView& operator=(ImageView&&) = default;

    [[nodiscard]] VkImageView DepthView();

    [[nodiscard]] VkImageView StencilView();

    [[nodiscard]] VkImageView ColorView();

    [[nodiscard]] VkImageView StorageView(Shader::TextureType texture_type,
                                          Shader::ImageFormat image_format,
                                          bool is_byte_addressed = false);

    [[nodiscard]] const Image* BackingImage() const noexcept {
        return slot_images && image_id ? &(*slot_images)[image_id] : nullptr;
    }

    [[nodiscard]] bool IsRescaled() const noexcept;

    [[nodiscard]] VkImageView Handle(Shader::TextureType texture_type) const noexcept {
        return *image_views[static_cast<size_t>(texture_type)];
    }

    [[nodiscard]] VkImage ImageHandle() const noexcept {
        return image_handle;
    }

    [[nodiscard]] VkImageView RenderTarget() const noexcept {
        return render_target;
    }

    [[nodiscard]] VkSampleCountFlagBits Samples() const noexcept {
        return samples;
    }

    [[nodiscard]] bool SupportsDepthComparison() const noexcept {
        return supports_depth_comparison;
    }

    /// The aspect this view was created with (ImageViewAspectMask of its info): depth, stencil or color. Zero for a buffer
    /// view and for the null view, which have no image aspect.
    [[nodiscard]] VkImageAspectFlags ViewAspectMask() const noexcept {
        return view_aspect_mask;
    }

    [[nodiscard]] bool RequiresBorderColorFormat() const noexcept {
        return requires_border_color_format;
    }

    [[nodiscard]] bool SupportsMinmaxFilter() const noexcept {
        return supports_minmax_filter;
    }

    [[nodiscard]] const VkComponentMapping& Swizzle() const noexcept {
        return swizzle_mapping;
    }

    [[nodiscard]] bool HasIdentitySwizzle() const noexcept {
        return has_identity_swizzle;
    }

    [[nodiscard]] GPUVAddr GpuAddr() const noexcept {
        return gpu_addr;
    }

    [[nodiscard]] u32 BufferSize() const noexcept {
        return buffer_size;
    }

private:
    struct StorageViews {
        std::array<vk::ImageView, Shader::NUM_TEXTURE_TYPES> signeds;
        std::array<vk::ImageView, Shader::NUM_TEXTURE_TYPES> unsigneds;
        std::array<vk::ImageView, Shader::NUM_TEXTURE_TYPES> r64_unsigneds;
    };

    [[nodiscard]] vk::ImageView MakeView(VkFormat vk_format, VkImageAspectFlags aspect_mask,
                                         std::optional<Shader::TextureType> texture_type = std::nullopt);

    const Device* device = nullptr;
    const SlotVector<Image>* slot_images = nullptr;

    std::array<vk::ImageView, Shader::NUM_TEXTURE_TYPES> image_views;
    std::optional<StorageViews> storage_views;
    vk::ImageView byte_addressed_r32_view;
    vk::ImageView typeless_storage_view;
    vk::ImageView depth_view;
    vk::ImageView stencil_view;
    vk::ImageView color_view;
    vk::Image null_image;
    VkImage image_handle = VK_NULL_HANDLE;
    VkImageView render_target = VK_NULL_HANDLE;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    u32 buffer_size = 0;

    VkComponentMapping swizzle_mapping{};
    VkImageAspectFlags view_aspect_mask = 0;

    bool supports_depth_comparison = false;
    bool requires_border_color_format = false;
    bool supports_minmax_filter = false;
    bool has_identity_swizzle = true;
};

class ImageAlloc : public VideoCommon::ImageAllocBase {};

class CustomBorderColorBudget {
public:
    CustomBorderColorBudget() = default;
    ~CustomBorderColorBudget();

    CustomBorderColorBudget(const CustomBorderColorBudget&) = delete;
    CustomBorderColorBudget& operator=(const CustomBorderColorBudget&) = delete;

    CustomBorderColorBudget(CustomBorderColorBudget&& rhs) noexcept;
    CustomBorderColorBudget& operator=(CustomBorderColorBudget&& rhs) noexcept;

    bool TryAcquire(const Device& device, size_t count);

    /// Gives back `count` slots TryAcquire took (a sampler that was not created with its custom border colour).
    void GiveBack(size_t count) noexcept;

private:
    void Release() noexcept;

    const Device* device_ptr = nullptr;
    size_t held = 0;
};

class Sampler {
public:
    explicit Sampler(TextureCacheRuntime&, const Tegra::Texture::TSCEntry&);
    Sampler(Sampler&&) noexcept = default;
    Sampler& operator=(Sampler&&) noexcept = default;
    ~Sampler();

    [[nodiscard]] VkSampler Handle() const noexcept {
        return variants.front().handle;
    }

    [[nodiscard]] VkSampler HandleFor(const ImageView& image_view, bool is_depth);

private:
    struct VariantKey {
        bool reduce_anisotropy;
        bool force_nearest;
        bool drop_reduction;
        bool drop_custom_border;
        bool srgb_border;
        std::array<VkComponentSwizzle, 4> swizzle;

        bool operator==(const VariantKey&) const noexcept = default;

        [[nodiscard]] bool HasSwizzle() const noexcept {
            return swizzle != std::array<VkComponentSwizzle, 4>{};
        }
    };

    struct Variant {
        VariantKey key;
        vk::Sampler sampler; ///< null when `handle` is borrowed (A4)
        VkSampler handle{VK_NULL_HANDLE}; ///< resolved in Emplace: the sampler's own, or the one borrowed at the driver's limit
    };

    static constexpr size_t MAX_VARIANTS = 32;

    [[nodiscard]] VariantKey MakeKey(const ImageView& image_view, bool is_depth) const noexcept;
    [[nodiscard]] VkSampler Find(const VariantKey& key) const noexcept;
    VkSampler Emplace(VariantKey key);

    CustomBorderColorBudget custom_border_color_budget;
    std::vector<Variant> variants;
    std::atomic<VkSampler>* spare_sampler{nullptr}; ///< the runtime's: the first sampler ever created (A4)

    const Device* device_ptr{nullptr};
    VkSamplerCreateInfo base_ci{};
    VkSamplerReductionModeEXT reduction_mode{VK_SAMPLER_REDUCTION_MODE_WEIGHTED_AVERAGE_EXT};
    std::array<float, 4> border_color{};
    std::array<float, 4> srgb_border_color{};
    f32 default_anisotropy{1.0f};

    bool has_added_anisotropy{};
    bool has_linear_filtering{};
    bool has_depth_comparison{};
    bool has_minmax_reduction{};
    bool has_custom_border_colors{};
    bool has_srgb_border_color{};
    bool needs_swizzle_mapping{};
};

struct TextureCacheParams {
    static constexpr bool IS_OPENGL = false;
    static constexpr bool ENABLE_VALIDATION = true;
    static constexpr bool FRAMEBUFFER_BLITS = false;
    static constexpr bool HAS_EMULATED_COPIES = false;
    static constexpr bool HAS_DEVICE_MEMORY_INFO = true;
    static constexpr bool IMPLEMENTS_ASYNC_DOWNLOADS = true;
    static constexpr bool HAS_MSAA_DOWNLOADS = true;
    /// RefreshContents holds its input staging buffer deferred (inventory 7.11-B4): the pool stamps a
    /// non-deferred buffer's tick when handing it out, before the guest read may wait for the GPU.
    static constexpr bool DEFERRED_UPLOAD_STAGING = true;

    using Runtime = Vulkan::TextureCacheRuntime;
    using Image = Vulkan::Image;
    using ImageAlloc = Vulkan::ImageAlloc;
    using ImageView = Vulkan::ImageView;
    using Sampler = Vulkan::Sampler;
    using Framebuffer = Vulkan::Framebuffer;
    using AsyncBuffer = Vulkan::StagingBufferRef;
    using BufferType = VkBuffer;
};

using TextureCache = VideoCommon::TextureCache<TextureCacheParams>;

} // namespace Vulkan

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2019 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <limits>
#include <array>
#include <optional>
#include <span>
#include <memory>
#include <utility>
#include <vector>
#include <boost/container/small_vector.hpp>
#include <atomic>
#include <bit>
#include <cstdlib>
#include "common/thread.h"
#include "core/policy_registry.h"
#include <cstring>
#include <numeric>
#include "common/bit_util.h"
#include "common/settings.h"

#include "video_core/lot_census.h"
#include "shader_recompiler/exception.h"
#include "video_core/renderer_vulkan/vk_texture_cache.h"
#include "video_core/gpu_logging/gpu_logging.h"

#include "video_core/engines/fermi_2d.h"
#include "video_core/renderer_vulkan/blit_image.h"
#include "video_core/renderer_vulkan/maxwell_to_vk.h"
#include "video_core/renderer_vulkan/vk_compute_pass.h"
#include "video_core/renderer_vulkan/vk_render_pass_cache.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_staging_buffer_pool.h"
#include "video_core/surface.h"
#include "video_core/vulkan_common/oom_fallback.h"
#include "video_core/vulkan_common/vk_enum_string_helper.h"
#include "video_core/texture_cache/bc_transcode.h"
#include "video_core/texture_cache/depth_color_conversion.h"
#include "video_core/texture_cache/formatter.h"
#include "video_core/texture_cache/samples_helper.h"
#include "video_core/texture_cache/util.h"
#include "video_core/vulkan_common/vulkan_device.h"
#include "video_core/vulkan_common/vulkan_memory_allocator.h"
#include "video_core/vulkan_common/vulkan_wrapper.h"
#include "video_core/textures/decoders.h"

namespace Vulkan {

using Tegra::Engines::Fermi2D;
using Tegra::Texture::SwizzleSource;
using Tegra::Texture::TextureMipmapFilter;
using VideoCommon::BufferImageCopy;
using VideoCommon::ImageFlagBits;
using VideoCommon::ImageInfo;
using VideoCommon::ImageType;
using VideoCommon::SubresourceRange;
using VideoCore::Surface::BytesPerBlock;
using VideoCore::Surface::HasAlpha;
using VideoCore::Surface::IsPixelFormatASTC;
using VideoCore::Surface::IsPixelFormatInteger;
using VideoCore::Surface::IsPixelFormatSRGB;
using VideoCore::Surface::SurfaceType;

namespace {
constexpr bool ENABLE_MSAA_TILER_RESOLVE = true;
constexpr bool ENABLE_MSAA_RESOLVE_CONSUME = true;
constexpr bool ENABLE_MSAA_COLOR_DISCARD = true;
constexpr bool ENABLE_MSAA_DEPTH_STENCIL_DISCARD = true;

[[nodiscard]] constexpr bool NeedsExplicitBorderColorFormat(VkFormat format) {
    switch (format) {
    case VK_FORMAT_B4G4R4A4_UNORM_PACK16:
    case VK_FORMAT_B5G6R5_UNORM_PACK16:
    case VK_FORMAT_B5G5R5A1_UNORM_PACK16:
        return true;
    default:
        return false;
    }
}

constexpr VkBorderColor ConvertBorderColor(const std::array<float, 4>& color) {
    if (color == std::array<float, 4>{0, 0, 0, 0}) {
        return VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    } else if (color == std::array<float, 4>{0, 0, 0, 1}) {
        return VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
    } else if (color == std::array<float, 4>{1, 1, 1, 1}) {
        return VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    }
    if (color[0] + color[1] + color[2] > 1.35f) {
        // If color elements are brighter than roughly 0.5 average, use white border
        return VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    } else if (color[3] > 0.5f) {
        return VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
    } else {
        return VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    }
}

[[nodiscard]] VkImageType ConvertImageType(const ImageType type) {
    switch (type) {
    case ImageType::e1D:
        return VK_IMAGE_TYPE_1D;
    case ImageType::e2D:
    case ImageType::Linear:
        return VK_IMAGE_TYPE_2D;
    case ImageType::e3D:
        return VK_IMAGE_TYPE_3D;
    case ImageType::Buffer:
        break;
    }
    ASSERT_MSG(false, "Invalid image type={}", type);
    return {};
}

[[nodiscard]] VkSampleCountFlagBits ConvertSampleCount(u32 num_samples) {
    switch (num_samples) {
    case 1:
        return VK_SAMPLE_COUNT_1_BIT;
    case 2:
        return VK_SAMPLE_COUNT_2_BIT;
    case 4:
        return VK_SAMPLE_COUNT_4_BIT;
    case 8:
        return VK_SAMPLE_COUNT_8_BIT;
    case 16:
        return VK_SAMPLE_COUNT_16_BIT;
    default:
        ASSERT_MSG(false, "Invalid number of samples={}", num_samples);
        return VK_SAMPLE_COUNT_1_BIT;
    }
}

[[nodiscard]] VkImageUsageFlags ImageUsageFlags(const MaxwellToVK::FormatInfo& info,
                                                PixelFormat format, bool allow_storage = true) {
    VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                              VK_IMAGE_USAGE_SAMPLED_BIT;
    if (info.attachable) {
        switch (VideoCore::Surface::GetFormatType(format)) {
        case VideoCore::Surface::SurfaceType::ColorTexture:
            usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
            break;
        case VideoCore::Surface::SurfaceType::Depth:
        case VideoCore::Surface::SurfaceType::Stencil:
        case VideoCore::Surface::SurfaceType::DepthStencil:
            usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
            break;
        default:
            ASSERT_MSG(false, "Invalid surface type");
            break;
        }
    }
    if (info.storage && allow_storage) {
        usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    }
    return usage;
}

// An ASTC 2D array whose RGBA8 decode exceeds 1 GiB (e.g. 8192x8192x68 virtual terrain arrays,
// 24 GiB as RGBA8 / 6 GiB as BC3). Kept on the GPU ASTC decoder as RGBA8 with top mip levels
// trimmed (TrimmedHostInfo) so it fits in VRAM and never overflows staging/BC3 conversion.
// Ported from zortos293/lichii nx2 cc549b0 (vk_texture_cache.cpp).
[[nodiscard]] bool IsHugeAstcArray(const Device& device, const ImageInfo& info) {
    if (!IsPixelFormatASTC(info.format) || device.IsOptimalAstcSupported() ||
        info.type != ImageType::e2D || info.size.depth != 1) {
        return false;
    }
    u64 bytes = 0;
    for (s32 level = 0; level < info.resources.levels; ++level) {
        bytes += u64{(std::max)(info.size.width >> level, 1U)} *
                 (std::max)(info.size.height >> level, 1U) * 4;
    }
    return bytes * info.resources.layers > (u64{1} << 30);
}

constexpr std::array<VkFormat, 2> HugeAstcViewFormats{
    VK_FORMAT_A8B8G8R8_UNORM_PACK32,
    VK_FORMAT_A8B8G8R8_SRGB_PACK32,
};

[[nodiscard]] u64 TrimmedAstcArrayLimit(u64 device_local_memory) {
    static const u64 forced = [] {
        const char* value = std::getenv("EDEN_NX2_ASTC_ARRAY_MIB");
        if (value != nullptr && value[0] != '\0') {
            const u64 mib = std::strtoull(value, nullptr, 10);
            if (mib > 0) {
                LOG_INFO(Render_Vulkan, "EDEN_NX2_ASTC_ARRAY_MIB={} MiB", mib);
                return mib << 20;
            }
        }
        return u64{0};
    }();
    if (forced != 0) {
        return forced;
    }
    return device_local_memory < (u64{7} << 30) ? (u64{256} << 20) : (u64{512} << 20);
}

// A non-ASTC 2D color array whose host image exceeds 1 GiB (e.g. 8192x8192x68 BC6H virtual
// terrain arrays, ~5.8 GiB). Top mip levels are trimmed in TrimmedHostInfo so it fits in VRAM and
// uploads without multi-gigabyte unswizzle stalls.
[[nodiscard]] bool IsHugeColorArray(const Device& device, const ImageInfo& info) {
    if (IsPixelFormatASTC(info.format) || info.type != ImageType::e2D || info.size.depth != 1 ||
        info.resources.layers <= 1 || info.resources.levels <= 1 || info.num_samples != 1 ||
        info.layer_stride == 0 ||
        VideoCore::Surface::GetFormatType(info.format) !=
            VideoCore::Surface::SurfaceType::ColorTexture) {
        return false;
    }
    if (IsPixelFormatBCn(info.format) && !device.IsOptimalBcnSupported()) {
        return false;
    }
    return VideoCommon::CalculateUnswizzledSizeBytes(info) > (u64{1} << 30);
}

[[nodiscard]] ImageInfo TrimmedHostInfo(const Device& device, u64 device_local_memory,
                                        const ImageInfo& info, u32& level_offset) {
    level_offset = 0;
    const bool huge_astc = IsHugeAstcArray(device, info);
    if (!huge_astc && !IsHugeColorArray(device, info)) {
        return info;
    }
    const auto host_bytes = [&](u32 skip) {
        if (huge_astc) {
            u64 bytes = 0;
            for (s32 level = static_cast<s32>(skip); level < info.resources.levels; ++level) {
                bytes += u64{(std::max)(info.size.width >> level, 1U)} *
                         (std::max)(info.size.height >> level, 1U) * 4;
            }
            return bytes * info.resources.layers;
        }
        ImageInfo sub = info;
        sub.size.width = (std::max)(info.size.width >> skip, 1U);
        sub.size.height = (std::max)(info.size.height >> skip, 1U);
        sub.resources.levels -= static_cast<s32>(skip);
        return VideoCommon::CalculateUnswizzledSizeBytes(sub);
    };
    const u64 limit = TrimmedAstcArrayLimit(device_local_memory);
    while (level_offset + 1 < static_cast<u32>(info.resources.levels) &&
           host_bytes(level_offset) > limit) {
        ++level_offset;
    }
    ImageInfo host = info;
    host.size.width = (std::max)(info.size.width >> level_offset, 1U);
    host.size.height = (std::max)(info.size.height >> level_offset, 1U);
    host.resources.levels -= static_cast<s32>(level_offset);
    LOG_WARNING(Render_Vulkan,
                "{}x{}x{} {} image would be {} MiB on host; keeping mip levels {}+ ({}x{})",
                info.size.width, info.size.height, info.resources.layers, info.format,
                host_bytes(0) >> 20, level_offset, host.size.width, host.size.height);
    return host;
}

[[nodiscard]] SubresourceRange HostRange(const Image& image, SubresourceRange range) {
    const s32 skip = static_cast<s32>(image.host_level_offset);
    const s32 host_levels = (std::max)(image.info.resources.levels - skip, 1);
    const s64 first = std::clamp(s64{range.base.level} - skip, s64{0}, s64{host_levels} - 1);
    const s64 last = std::clamp(s64{range.base.level} - skip + range.extent.levels, first + 1,
                                s64{host_levels});
    range.base.level = static_cast<s32>(first);
    range.extent.levels = static_cast<s32>(last - first);
    return range;
}

[[nodiscard]] bool WillUseAcceleratedAstcDecode(const Device& device, const ImageInfo& info) {
    if (!IsPixelFormatASTC(info.format) || device.IsOptimalAstcSupported()) {
        return false;
    }
    if (IsHugeAstcArray(device, info)) {
        return true;
    }
    if (Settings::values.accelerate_astc.GetValue() != Settings::AstcDecodeMode::Gpu) {
        return false;
    }
    return Settings::values.astc_recompression.GetValue() ==
              Settings::AstcRecompression::Uncompressed &&
          info.size.depth == 1;
}

[[nodiscard]] bool IsCubeCompatible(const Device& device, const ImageInfo& info) {
    return info.type == ImageType::e2D && info.resources.layers >= 6 &&
           info.size.width == info.size.height && !device.HasBrokenCubeImageCompatibility();
}

[[nodiscard]] VkImageCreateInfo MakeImageCreateInfo(const Device& device, const ImageInfo& info,
                                                    std::optional<VkFormat> format_override = {}) {
    auto format_info =
        MaxwellToVK::SurfaceFormat(device, FormatType::Optimal, false, info.format);
    if (format_override) {
        format_info.format = *format_override;
        format_info.attachable = false;
        format_info.storage = true;
    }
    VkImageCreateFlags flags{};
    if (IsCubeCompatible(device, info)) {
        flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    }
    if (info.type == ImageType::e3D) {
        flags |= VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT;
    }
    const auto [samples_x, samples_y] = VideoCommon::SamplesLog2(info.num_samples);
    const bool allow_storage =
        info.num_samples == 1 || device.IsStorageImageMultisampleSupported();
    return VkImageCreateInfo{
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .pNext = nullptr,
        .flags = flags,
        .imageType = ConvertImageType(info.type),
        .format = format_info.format,
        .extent{
            .width = info.size.width >> samples_x,
            .height = info.size.height >> samples_y,
            .depth = info.size.depth,
        },
        .mipLevels = static_cast<u32>(info.resources.levels),
        .arrayLayers = static_cast<u32>(info.resources.layers),
        .samples = ConvertSampleCount(info.num_samples),
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = ImageUsageFlags(format_info, info.format, allow_storage),
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
}

[[nodiscard]] VkImageCreateInfo MakeMsaaScratchImageCreateInfo(const Device& device,
                                                               const ImageInfo& info,
                                                               VkImageUsageFlags usage) {
    ImageInfo temp_info = info;
    temp_info.num_samples = 1;
    VkImageCreateInfo image_ci = MakeImageCreateInfo(device, temp_info);
    image_ci.format =
        MaxwellToVK::SurfaceFormat(device, FormatType::Optimal, true, info.format).format;
    image_ci.usage = usage;
    return image_ci;
}

[[nodiscard]] bool ImagePoolEnabled() noexcept {
    static const bool enabled = [] {
        const char* val = std::getenv("EDEN_IMAGE_POOL");
        if (val != nullptr && val[0] == '0') {
            LOG_INFO(Render_Vulkan, "[ImagePool] EDEN_IMAGE_POOL=0 (disabled)");
            return false;
        }
        return true;
    }();
    return enabled;
}

[[nodiscard]] bool GcV2Enabled() noexcept {
    static const bool enabled = [] {
        const char* const val = std::getenv("EDEN_GC_V2");
        return val != nullptr && val[0] == '1';
    }();
    return enabled;
}

[[nodiscard]] u64 EstimateVkImageBytes(const VkImageCreateInfo& ci) noexcept {
    u64 num = 4;
    u64 den = 1;
    switch (ci.format) {
    case VK_FORMAT_BC1_RGB_UNORM_BLOCK:
    case VK_FORMAT_BC1_RGB_SRGB_BLOCK:
    case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
    case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
    case VK_FORMAT_BC4_UNORM_BLOCK:
    case VK_FORMAT_BC4_SNORM_BLOCK:
        num = 1;
        den = 2;
        break;
    case VK_FORMAT_BC2_UNORM_BLOCK:
    case VK_FORMAT_BC2_SRGB_BLOCK:
    case VK_FORMAT_BC3_UNORM_BLOCK:
    case VK_FORMAT_BC3_SRGB_BLOCK:
    case VK_FORMAT_BC5_UNORM_BLOCK:
    case VK_FORMAT_BC5_SNORM_BLOCK:
    case VK_FORMAT_BC6H_UFLOAT_BLOCK:
    case VK_FORMAT_BC6H_SFLOAT_BLOCK:
    case VK_FORMAT_BC7_UNORM_BLOCK:
    case VK_FORMAT_BC7_SRGB_BLOCK:
    case VK_FORMAT_R8_UNORM:
    case VK_FORMAT_R8_SNORM:
    case VK_FORMAT_R8_UINT:
    case VK_FORMAT_R8_SINT:
    case VK_FORMAT_S8_UINT:
        num = 1;
        break;
    case VK_FORMAT_R16_UNORM:
    case VK_FORMAT_R16_SNORM:
    case VK_FORMAT_R16_UINT:
    case VK_FORMAT_R16_SINT:
    case VK_FORMAT_R16_SFLOAT:
    case VK_FORMAT_R8G8_UNORM:
    case VK_FORMAT_R8G8_SNORM:
    case VK_FORMAT_R8G8_UINT:
    case VK_FORMAT_R8G8_SINT:
    case VK_FORMAT_R5G6B5_UNORM_PACK16:
    case VK_FORMAT_B5G6R5_UNORM_PACK16:
    case VK_FORMAT_D16_UNORM:
        num = 2;
        break;
    case VK_FORMAT_R16G16B16A16_UNORM:
    case VK_FORMAT_R16G16B16A16_SNORM:
    case VK_FORMAT_R16G16B16A16_UINT:
    case VK_FORMAT_R16G16B16A16_SINT:
    case VK_FORMAT_R16G16B16A16_SFLOAT:
    case VK_FORMAT_R32G32_UINT:
    case VK_FORMAT_R32G32_SINT:
    case VK_FORMAT_R32G32_SFLOAT:
    case VK_FORMAT_D32_SFLOAT_S8_UINT:
        num = 8;
        break;
    case VK_FORMAT_R32G32B32A32_UINT:
    case VK_FORMAT_R32G32B32A32_SINT:
    case VK_FORMAT_R32G32B32A32_SFLOAT:
        num = 16;
        break;
    default:
        break;
    }
    const u64 texels = static_cast<u64>(ci.extent.width) * static_cast<u64>(ci.extent.height) *
                       static_cast<u64>(ci.extent.depth) * static_cast<u64>(ci.arrayLayers) *
                       static_cast<u64>(ci.samples);
    u64 bytes = (texels * num) / den;
    if (ci.mipLevels > 1) {
        bytes += bytes / 3;
    }
    return bytes;
}

constexpr u64 MIN_POOLED_IMAGE_BYTES = 64ULL << 10;    // 64 KiB
constexpr u64 MIN_IMAGE_POOL_CAP_BYTES = 256ULL << 20; // 256 MiB
constexpr u64 MAX_IMAGE_POOL_CAP_BYTES = 1024ULL << 20; // 1024 MiB on 12-16 GB GPUs
constexpr u64 GC_V2_MIN_IMAGE_POOL_CAP_BYTES = 64ULL << 20;  // 64 MiB
constexpr u64 GC_V2_MAX_IMAGE_POOL_CAP_BYTES = 256ULL << 20; // 256 MiB
constexpr u64 GC_V2_DEDICATED_IMAGE_THRESHOLD_BYTES = 8ULL << 20; // 8 MiB
constexpr u32 UNPROVEN_IMAGE_POOL_TTL = 180;
constexpr u32 PROVEN_IMAGE_POOL_TTL = 1800;
constexpr u32 GC_V2_UNPROVEN_IMAGE_POOL_TTL = 60;
constexpr u32 GC_V2_PROVEN_IMAGE_POOL_TTL = 300;

[[nodiscard]] u64 ImagePoolCapBytes(u64 device_local_bytes) noexcept {
    if (GcV2Enabled()) {
        return std::clamp(device_local_bytes / 32ULL, GC_V2_MIN_IMAGE_POOL_CAP_BYTES,
                          GC_V2_MAX_IMAGE_POOL_CAP_BYTES);
    }
    return std::clamp(device_local_bytes / 12ULL, MIN_IMAGE_POOL_CAP_BYTES,
                      MAX_IMAGE_POOL_CAP_BYTES);
}

[[nodiscard]] u64 HashViewFormats(std::span<const VkFormat> view_formats) noexcept {
    u64 h = 14695981039346656037ULL;
    h ^= static_cast<u64>(view_formats.size());
    h *= 1099511628211ULL;
    for (const VkFormat fmt : view_formats) {
        h ^= static_cast<u64>(fmt);
        h *= 1099511628211ULL;
    }
    return h;
}

[[nodiscard]] vk::Image MakeImage(const Device& device, const MemoryAllocator& allocator,
                                  const ImageInfo& info, std::span<const VkFormat> view_formats,
                                  std::optional<VkFormat> format_override = {}) {
    if (info.type == ImageType::Buffer) {
        return vk::Image{};
    }
    VkImageCreateInfo image_ci = MakeImageCreateInfo(device, info, format_override);
    const VkImageFormatListCreateInfo image_format_list = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO,
        .pNext = nullptr,
        .viewFormatCount = static_cast<u32>(view_formats.size()),
        .pViewFormats = view_formats.data(),
    };
    if (view_formats.size() > 1) {
        image_ci.flags |=
            VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT;

        const bool has_storage_compatible_view =
            std::any_of(view_formats.begin(), view_formats.end(), [&device](VkFormat view_format) {
                return device.IsFormatSupported(view_format, VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT,
                                                FormatType::Optimal);
            });
        if (has_storage_compatible_view) {
            image_ci.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
        }

        if (device.IsKhrImageFormatListSupported()) {
            image_ci.pNext = &image_format_list;
        }
    }
    return allocator.CreateImage(image_ci);
}

[[nodiscard]] vk::ImageView MakeStorageView(const vk::Device& device, u32 level, VkImage image,
                                            VkFormat format, u32 base_layer = 0,
                                            u32 layer_count = VK_REMAINING_ARRAY_LAYERS) {
    static constexpr VkImageViewUsageCreateInfo storage_image_view_usage_create_info{
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO,
        .pNext = nullptr,
        .usage = VK_IMAGE_USAGE_STORAGE_BIT,
    };
    return device.CreateImageView(VkImageViewCreateInfo{
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .pNext = &storage_image_view_usage_create_info,
        .flags = 0,
        .image = image,
        .viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY,
        .format = format,
        .components{
            .r = VK_COMPONENT_SWIZZLE_IDENTITY,
            .g = VK_COMPONENT_SWIZZLE_IDENTITY,
            .b = VK_COMPONENT_SWIZZLE_IDENTITY,
            .a = VK_COMPONENT_SWIZZLE_IDENTITY,
        },
        .subresourceRange{
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .baseMipLevel = level,
            .levelCount = 1,
            .baseArrayLayer = base_layer,
            .layerCount = layer_count,
        },
    });
}

[[nodiscard]] VkImageAspectFlags ImageAspectMask(PixelFormat format) {
    switch (VideoCore::Surface::GetFormatType(format)) {
    case VideoCore::Surface::SurfaceType::ColorTexture:
        return VK_IMAGE_ASPECT_COLOR_BIT;
    case VideoCore::Surface::SurfaceType::Depth:
        return VK_IMAGE_ASPECT_DEPTH_BIT;
    case VideoCore::Surface::SurfaceType::Stencil:
        return VK_IMAGE_ASPECT_STENCIL_BIT;
    case VideoCore::Surface::SurfaceType::DepthStencil:
        return VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    default:
        ASSERT_MSG(false, "Invalid surface type");
        return VkImageAspectFlags{};
    }
}

[[nodiscard]] bool IsLdrAstcFormat(VkFormat format) {
    return format >= VK_FORMAT_ASTC_4x4_UNORM_BLOCK && format <= VK_FORMAT_ASTC_12x12_SRGB_BLOCK;
}

[[nodiscard]] VkImageAspectFlags ImageViewAspectMask(const VideoCommon::ImageViewInfo& info) {
    if (info.IsRenderTarget()) {
        return ImageAspectMask(info.format);
    }
    bool any_r =
        std::ranges::any_of(info.Swizzle(), [](SwizzleSource s) { return s == SwizzleSource::R; });
    switch (info.format) {
    case PixelFormat::D24_UNORM_S8_UINT:
    case PixelFormat::D32_FLOAT_S8_UINT:
        // R = depth, G = stencil
        return any_r ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_STENCIL_BIT;
    case PixelFormat::S8_UINT_D24_UNORM:
        // R = stencil, G = depth
        return any_r ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT;
    case PixelFormat::D16_UNORM:
    case PixelFormat::D32_FLOAT:
    case PixelFormat::X8_D24_UNORM:
        return VK_IMAGE_ASPECT_DEPTH_BIT;
    case PixelFormat::S8_UINT:
        return VK_IMAGE_ASPECT_STENCIL_BIT;
    default:
        return VK_IMAGE_ASPECT_COLOR_BIT;
    }
}

[[nodiscard]] VkComponentSwizzle ComponentSwizzle(SwizzleSource swizzle) {
    switch (swizzle) {
    case SwizzleSource::Zero:
        return VK_COMPONENT_SWIZZLE_ZERO;
    case SwizzleSource::R:
        return VK_COMPONENT_SWIZZLE_R;
    case SwizzleSource::G:
        return VK_COMPONENT_SWIZZLE_G;
    case SwizzleSource::B:
        return VK_COMPONENT_SWIZZLE_B;
    case SwizzleSource::A:
        return VK_COMPONENT_SWIZZLE_A;
    case SwizzleSource::OneFloat:
    case SwizzleSource::OneInt:
        return VK_COMPONENT_SWIZZLE_ONE;
    }
    ASSERT_MSG(false, "Invalid swizzle={}", swizzle);
    return VK_COMPONENT_SWIZZLE_ZERO;
}

void SanitizeDepthStencilSwizzle(std::array<SwizzleSource, 4>& swizzle,
                                 bool supports_depth_stencil_swizzle_one) {
    if (supports_depth_stencil_swizzle_one) {
        return;
    }
    std::replace_if(swizzle.begin(), swizzle.end(),
                    [](SwizzleSource value) {
                        return value == SwizzleSource::OneFloat ||
                               value == SwizzleSource::OneInt;
                    },
                    SwizzleSource::Zero);
}

[[nodiscard]] VkImageViewType ImageViewType(Shader::TextureType type) {
    switch (type) {
    case Shader::TextureType::Color1D:
        return VK_IMAGE_VIEW_TYPE_1D;
    case Shader::TextureType::Color2D:
    case Shader::TextureType::Color2DRect:
        return VK_IMAGE_VIEW_TYPE_2D;
    case Shader::TextureType::ColorCube:
        return VK_IMAGE_VIEW_TYPE_CUBE;
    case Shader::TextureType::Color3D:
        return VK_IMAGE_VIEW_TYPE_3D;
    case Shader::TextureType::ColorArray1D:
        return VK_IMAGE_VIEW_TYPE_1D_ARRAY;
    case Shader::TextureType::ColorArray2D:
        return VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    case Shader::TextureType::ColorArrayCube:
        return VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
    case Shader::TextureType::Buffer:
        ASSERT_MSG(false, "Texture buffers can't be image views");
        return VK_IMAGE_VIEW_TYPE_1D;
    }
    ASSERT_MSG(false, "Invalid image view type={}", type);
    return VK_IMAGE_VIEW_TYPE_2D;
}

[[nodiscard]] VkImageViewType ImageViewType(VideoCommon::ImageViewType type) {
    switch (type) {
    case VideoCommon::ImageViewType::e1D:
        return VK_IMAGE_VIEW_TYPE_1D;
    case VideoCommon::ImageViewType::e2D:
    case VideoCommon::ImageViewType::Rect:
        return VK_IMAGE_VIEW_TYPE_2D;
    case VideoCommon::ImageViewType::Cube:
        return VK_IMAGE_VIEW_TYPE_CUBE;
    case VideoCommon::ImageViewType::e3D:
        return VK_IMAGE_VIEW_TYPE_3D;
    case VideoCommon::ImageViewType::e1DArray:
        return VK_IMAGE_VIEW_TYPE_1D_ARRAY;
    case VideoCommon::ImageViewType::e2DArray:
        return VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    case VideoCommon::ImageViewType::CubeArray:
        return VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
    case VideoCommon::ImageViewType::Buffer:
        ASSERT_MSG(false, "Texture buffers can't be image views");
        return VK_IMAGE_VIEW_TYPE_1D;
    }
    ASSERT_MSG(false, "Invalid image view type={}", type);
    return VK_IMAGE_VIEW_TYPE_2D;
}

[[nodiscard]] VkImageSubresourceLayers MakeImageSubresourceLayers(
    VideoCommon::SubresourceLayers subresource, VkImageAspectFlags aspect_mask) {
    return VkImageSubresourceLayers{
        .aspectMask = aspect_mask,
        .mipLevel = static_cast<u32>(subresource.base_level),
        .baseArrayLayer = static_cast<u32>(subresource.base_layer),
        .layerCount = static_cast<u32>(subresource.num_layers),
    };
}

[[nodiscard]] VkOffset3D MakeOffset3D(VideoCommon::Offset3D offset3d) {
    return VkOffset3D{
        .x = offset3d.x,
        .y = offset3d.y,
        .z = offset3d.z,
    };
}

[[nodiscard]] VkExtent3D MakeExtent3D(VideoCommon::Extent3D extent3d) {
    return VkExtent3D{
        .width = static_cast<u32>(extent3d.width),
        .height = static_cast<u32>(extent3d.height),
        .depth = static_cast<u32>(extent3d.depth),
    };
}

[[nodiscard]] VkImageCopy MakeImageCopy(const VideoCommon::ImageCopy& copy,
                                        VkImageAspectFlags aspect_mask) noexcept {
    return VkImageCopy{
        .srcSubresource = MakeImageSubresourceLayers(copy.src_subresource, aspect_mask),
        .srcOffset = MakeOffset3D(copy.src_offset),
        .dstSubresource = MakeImageSubresourceLayers(copy.dst_subresource, aspect_mask),
        .dstOffset = MakeOffset3D(copy.dst_offset),
        .extent = MakeExtent3D(copy.extent),
    };
}

[[nodiscard]] VkBufferImageCopy MakeBufferImageCopy(const VideoCommon::ImageCopy& copy, bool is_src,
                                                    VkImageAspectFlags aspect_mask) noexcept {
    return VkBufferImageCopy{
        .bufferOffset = 0,
        .bufferRowLength = 0,
        .bufferImageHeight = 0,
        .imageSubresource = MakeImageSubresourceLayers(
            is_src ? copy.src_subresource : copy.dst_subresource, aspect_mask),
        .imageOffset = MakeOffset3D(is_src ? copy.src_offset : copy.dst_offset),
        .imageExtent = MakeExtent3D(copy.extent),
    };
}

[[maybe_unused]] [[nodiscard]] boost::container::small_vector<VkBufferCopy, 16>
TransformBufferCopies(std::span<const VideoCommon::BufferCopy> copies, size_t buffer_offset) {
    boost::container::small_vector<VkBufferCopy, 16> result(copies.size());
    std::ranges::transform(
        copies, result.begin(), [buffer_offset](const VideoCommon::BufferCopy& copy) {
            return VkBufferCopy{
                .srcOffset = static_cast<VkDeviceSize>(copy.src_offset + buffer_offset),
                .dstOffset = static_cast<VkDeviceSize>(copy.dst_offset),
                .size = static_cast<VkDeviceSize>(copy.size),
            };
        });
    return result;
}

[[nodiscard]] boost::container::small_vector<VkBufferImageCopy, 16> TransformBufferImageCopies(
    std::span<const BufferImageCopy> copies, size_t buffer_offset, VkImageAspectFlags aspect_mask) {
    struct Maker {
        VkBufferImageCopy operator()(const BufferImageCopy& copy) const {
            return VkBufferImageCopy{
                .bufferOffset = copy.buffer_offset + buffer_offset,
                .bufferRowLength = copy.buffer_row_length,
                .bufferImageHeight = copy.buffer_image_height,
                .imageSubresource =
                    {
                        .aspectMask = aspect_mask,
                        .mipLevel = static_cast<u32>(copy.image_subresource.base_level),
                        .baseArrayLayer = static_cast<u32>(copy.image_subresource.base_layer),
                        .layerCount = static_cast<u32>(copy.image_subresource.num_layers),
                    },
                .imageOffset =
                    {
                        .x = copy.image_offset.x,
                        .y = copy.image_offset.y,
                        .z = copy.image_offset.z,
                    },
                .imageExtent =
                    {
                        .width = copy.image_extent.width,
                        .height = copy.image_extent.height,
                        .depth = copy.image_extent.depth,
                    },
            };
        }
        size_t buffer_offset;
        VkImageAspectFlags aspect_mask;
    };
    if (aspect_mask == (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)) {
        boost::container::small_vector<VkBufferImageCopy, 16> result(copies.size() * 2);
        std::ranges::transform(copies, result.begin(),
                               Maker{buffer_offset, VK_IMAGE_ASPECT_DEPTH_BIT});
        std::ranges::transform(copies, result.begin() + copies.size(),
                               Maker{buffer_offset, VK_IMAGE_ASPECT_STENCIL_BIT});
        return result;
    } else {
        boost::container::small_vector<VkBufferImageCopy, 16> result(copies.size());
        std::ranges::transform(copies, result.begin(), Maker{buffer_offset, aspect_mask});
        return result;
    }
}

[[nodiscard]] VkImageSubresourceRange MakeSubresourceRange(VkImageAspectFlags aspect_mask,
                                                           const SubresourceRange& range) {
    return VkImageSubresourceRange{
        .aspectMask = aspect_mask,
        .baseMipLevel = static_cast<u32>(range.base.level),
        .levelCount = static_cast<u32>(range.extent.levels),
        .baseArrayLayer = static_cast<u32>(range.base.layer),
        .layerCount = static_cast<u32>(range.extent.layers),
    };
}

[[nodiscard]] VkImageSubresourceRange MakeSubresourceRange(const ImageView* image_view) {
    SubresourceRange range = image_view->range;
    if (True(image_view->flags & VideoCommon::ImageViewFlagBits::Slice)) {
        // Slice image views always affect a single layer, but their subresource range corresponds
        // to the slice. Override the value to affect a single layer.
        range.base.layer = 0;
        range.extent.layers = 1;
    }
    return MakeSubresourceRange(ImageAspectMask(image_view->format), range);
}

[[nodiscard]] VkImageSubresourceLayers MakeSubresourceLayers(const ImageView* image_view) {
    return VkImageSubresourceLayers{
        .aspectMask = ImageAspectMask(image_view->format),
        .mipLevel = static_cast<u32>(image_view->range.base.level),
        .baseArrayLayer = static_cast<u32>(image_view->range.base.layer),
        .layerCount = static_cast<u32>(image_view->range.extent.layers),
    };
}

[[nodiscard]] SwizzleSource ConvertGreenRed(SwizzleSource value) {
    switch (value) {
    case SwizzleSource::G:
        return SwizzleSource::R;
    default:
        return value;
    }
}

[[nodiscard]] SwizzleSource SwapBlueRed(SwizzleSource value) {
    switch (value) {
    case SwizzleSource::R:
        return SwizzleSource::B;
    case SwizzleSource::B:
        return SwizzleSource::R;
    default:
        return value;
    }
}

[[nodiscard]] SwizzleSource SwapGreenRed(SwizzleSource value) {
    switch (value) {
    case SwizzleSource::R:
        return SwizzleSource::G;
    case SwizzleSource::G:
        return SwizzleSource::R;
    default:
        return value;
    }
}

[[nodiscard]] SwizzleSource SwapSpecial(SwizzleSource value) {
    switch (value) {
    case SwizzleSource::A:
        return SwizzleSource::R;
    case SwizzleSource::R:
        return SwizzleSource::A;
    case SwizzleSource::G:
        return SwizzleSource::B;
    case SwizzleSource::B:
        return SwizzleSource::G;
    default:
        return value;
    }
}
struct RangedBarrierRange {
    u32 min_mip = (std::numeric_limits<u32>::max)();
    u32 max_mip = (std::numeric_limits<u32>::min)();
    u32 min_layer = (std::numeric_limits<u32>::max)();
    u32 max_layer = (std::numeric_limits<u32>::min)();

    void AddLayers(const VkImageSubresourceLayers& layers) {
        min_mip = (std::min)(min_mip, layers.mipLevel);
        max_mip = (std::max)(max_mip, layers.mipLevel + 1);
        min_layer = (std::min)(min_layer, layers.baseArrayLayer);
        max_layer = (std::max)(max_layer, layers.baseArrayLayer + layers.layerCount);
    }

    VkImageSubresourceRange SubresourceRange(VkImageAspectFlags aspect_mask) const noexcept {
        return VkImageSubresourceRange{
            .aspectMask = aspect_mask,
            .baseMipLevel = min_mip,
            .levelCount = max_mip - min_mip,
            .baseArrayLayer = min_layer,
            .layerCount = max_layer - min_layer,
        };
    }
};
void CopyBufferToImage(vk::CommandBuffer cmdbuf, VkBuffer src_buffer, VkImage image,
                       VkImageAspectFlags aspect_mask, bool is_initialized,
                       std::span<const VkBufferImageCopy> copies) {
    static constexpr VkAccessFlags WRITE_ACCESS_FLAGS =
                                           VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                           VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    static constexpr VkAccessFlags READ_ACCESS_FLAGS = VK_ACCESS_SHADER_READ_BIT |
                                                       VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                                                       VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;

    //  Compute exact mip/layer range being written to
    RangedBarrierRange range;
    for (const auto& region : copies) {
        range.AddLayers(region.imageSubresource);
    }
    const VkImageSubresourceRange subresource_range = range.SubresourceRange(aspect_mask);

    const VkImageMemoryBarrier read_barrier{
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = WRITE_ACCESS_FLAGS,
            .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .oldLayout = is_initialized ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = image,
            .subresourceRange = subresource_range,
    };

    const VkImageMemoryBarrier write_barrier{
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = WRITE_ACCESS_FLAGS | READ_ACCESS_FLAGS,
            .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_GENERAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = image,
            .subresourceRange = subresource_range,
    };

    cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT |
                           VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                           VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                           read_barrier);
    cmdbuf.CopyBufferToImage(src_buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, copies);
    // TODO: Move this to another API
    cmdbuf.PipelineBarrier(
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT |
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            0, nullptr, nullptr, write_barrier);
}

[[nodiscard]] VkImageBlit MakeImageBlit(const Region2D& dst_region, const Region2D& src_region,
                                        const VkImageSubresourceLayers& dst_layers,
                                        const VkImageSubresourceLayers& src_layers) {
    return VkImageBlit{
        .srcSubresource = src_layers,
        .srcOffsets =
            {
                {
                    .x = src_region.start.x,
                    .y = src_region.start.y,
                    .z = 0,
                },
                {
                    .x = src_region.end.x,
                    .y = src_region.end.y,
                    .z = 1,
                },
            },
        .dstSubresource = dst_layers,
        .dstOffsets =
            {
                {
                    .x = dst_region.start.x,
                    .y = dst_region.start.y,
                    .z = 0,
                },
                {
                    .x = dst_region.end.x,
                    .y = dst_region.end.y,
                    .z = 1,
                },
            },
    };
}

[[nodiscard]] bool HaveSameExtent(const Region2D& dst_region, const Region2D& src_region) {
    return dst_region.end.x - dst_region.start.x == src_region.end.x - src_region.start.x &&
           dst_region.end.y - dst_region.start.y == src_region.end.y - src_region.start.y;
}

[[nodiscard]] VkImageResolve MakeImageResolve(const Region2D& dst_region,
                                              const Region2D& src_region,
                                              const VkImageSubresourceLayers& dst_layers,
                                              const VkImageSubresourceLayers& src_layers) {
    return VkImageResolve{
        .srcSubresource = src_layers,
        .srcOffset =
            {
                .x = src_region.start.x,
                .y = src_region.start.y,
                .z = 0,
            },
        .dstSubresource = dst_layers,
        .dstOffset =
            {
                .x = dst_region.start.x,
                .y = dst_region.start.y,
                .z = 0,
            },
        .extent =
            {
                .width = static_cast<u32>(dst_region.end.x - dst_region.start.x),
                .height = static_cast<u32>(dst_region.end.y - dst_region.start.y),
                .depth = 1,
            },
    };
}

void TryTransformSwizzleIfNeeded(PixelFormat format, std::array<SwizzleSource, 4>& swizzle,
                                 bool emulate_bgr565, bool emulate_a4b4g4r4) {
    switch (format) {
    case PixelFormat::A1B5G5R5_UNORM:
        std::ranges::transform(swizzle, swizzle.begin(), SwapBlueRed);
        break;
    case PixelFormat::B5G6R5_UNORM:
        if (emulate_bgr565) {
            std::ranges::transform(swizzle, swizzle.begin(), SwapBlueRed);
        }
        break;
    case PixelFormat::A5B5G5R1_UNORM:
        std::ranges::transform(swizzle, swizzle.begin(), SwapSpecial);
        break;
    case PixelFormat::G4R4_UNORM:
        std::ranges::transform(swizzle, swizzle.begin(), SwapGreenRed);
        break;
    case PixelFormat::A4B4G4R4_UNORM:
        if (emulate_a4b4g4r4) {
            std::ranges::reverse(swizzle);
        }
        break;
    default:
        break;
    }
}



[[nodiscard]] VkFormat Format(Shader::ImageFormat format) {
    switch (format) {
    case Shader::ImageFormat::Typeless:
        break;
    case Shader::ImageFormat::R8_SINT:
        return VK_FORMAT_R8_SINT;
    case Shader::ImageFormat::R8_UINT:
        return VK_FORMAT_R8_UINT;
    case Shader::ImageFormat::R16_UINT:
        return VK_FORMAT_R16_UINT;
    case Shader::ImageFormat::R16_SINT:
        return VK_FORMAT_R16_SINT;
    case Shader::ImageFormat::R32_UINT:
        return VK_FORMAT_R32_UINT;
    case Shader::ImageFormat::R32G32_UINT:
        return VK_FORMAT_R32G32_UINT;
    case Shader::ImageFormat::R32G32B32A32_UINT:
        return VK_FORMAT_R32G32B32A32_UINT;
    case Shader::ImageFormat::R64_UINT:
        return VK_FORMAT_R64_UINT;
    }
    ASSERT_MSG(false, "Invalid image format={}", format);
    return VK_FORMAT_R32_UINT;
}

void BlitScale(Scheduler& scheduler, VkImage src_image, VkImage dst_image, const ImageInfo& info,
               VkImageAspectFlags aspect_mask, const Settings::ResolutionScalingInfo& resolution,
               bool up_scaling = true) {
    const bool is_2d = info.type == ImageType::e2D;
    const auto resources = info.resources;
    const VkExtent2D extent{
        .width = info.size.width,
        .height = info.size.height,
    };
    // Depth and integer formats must use NEAREST filter for blits.
    const bool is_color{aspect_mask == VK_IMAGE_ASPECT_COLOR_BIT};
    const bool is_bilinear{is_color && !IsPixelFormatInteger(info.format)};
    const VkFilter vk_filter = is_bilinear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;

    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([dst_image, src_image, extent, resources, aspect_mask, resolution, is_2d,
                      vk_filter, up_scaling](vk::CommandBuffer cmdbuf) {
        const u32 scaled_width = resolution.ScaleUp(extent.width);
        const u32 scaled_height = is_2d ? resolution.ScaleUp(extent.height) : extent.height;
        const VkOffset2D src_size{
            .x = static_cast<s32>(up_scaling ? extent.width : scaled_width),
            .y = static_cast<s32>(up_scaling ? extent.height : scaled_height),
        };
        const VkOffset2D dst_size{
            .x = static_cast<s32>(up_scaling ? scaled_width : extent.width),
            .y = static_cast<s32>(up_scaling ? scaled_height : extent.height),
        };
        boost::container::small_vector<VkImageBlit, 4> regions;
        regions.reserve(resources.levels);
        for (s32 level = 0; level < resources.levels; level++) {
            regions.push_back({
                .srcSubresource{
                    .aspectMask = aspect_mask,
                    .mipLevel = static_cast<u32>(level),
                    .baseArrayLayer = 0,
                    .layerCount = static_cast<u32>(resources.layers),
                },
                .srcOffsets{
                    {
                        .x = 0,
                        .y = 0,
                        .z = 0,
                    },
                    {
                        .x = (std::max)(1, src_size.x >> level),
                        .y = (std::max)(1, src_size.y >> level),
                        .z = 1,
                    },
                },
                .dstSubresource{
                    .aspectMask = aspect_mask,
                    .mipLevel = static_cast<u32>(level),
                    .baseArrayLayer = 0,
                    .layerCount = static_cast<u32>(resources.layers),
                },
                .dstOffsets{
                    {
                        .x = 0,
                        .y = 0,
                        .z = 0,
                    },
                    {
                        .x = (std::max)(1, dst_size.x >> level),
                        .y = (std::max)(1, dst_size.y >> level),
                        .z = 1,
                    },
                },
            });
        }
        const VkImageSubresourceRange subresource_range{
            .aspectMask = aspect_mask,
            .baseMipLevel = 0,
            .levelCount = VK_REMAINING_MIP_LEVELS,
            .baseArrayLayer = 0,
            .layerCount = VK_REMAINING_ARRAY_LAYERS,
        };
        const std::array read_barriers{
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = src_image,
                .subresourceRange = subresource_range,
            },
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT |
                                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, // Discard contents
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = dst_image,
                .subresourceRange = subresource_range,
            },
        };
        const std::array write_barriers{
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = 0,
                .dstAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = src_image,
                .subresourceRange = subresource_range,
            },
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = dst_image,
                .subresourceRange = subresource_range,
            },
        };
        cmdbuf.PipelineBarrier(vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       0, nullptr, nullptr, read_barriers);
        cmdbuf.BlitImage(src_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst_image,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, regions, vk_filter);
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, vk::PIPELINE_STAGE_GRAPHICS_COMPUTE,
                       0, nullptr, nullptr, write_barriers);
    });
}
} // Anonymous namespace

TextureCacheRuntime::TextureCacheRuntime(const Device& device_, Scheduler& scheduler_,
                                         MemoryAllocator& memory_allocator_,
                                         StagingBufferPool& staging_buffer_pool_,
                                         BlitImageHelper& blit_image_helper_,
                                         RenderPassCache& render_pass_cache_,
                                         DescriptorPool& descriptor_pool,
                                         ComputePassDescriptorQueue& compute_pass_descriptor_queue)
    : device{device_}, scheduler{scheduler_}, memory_allocator{memory_allocator_},
      staging_buffer_pool{staging_buffer_pool_}, blit_image_helper{blit_image_helper_},
      render_pass_cache{render_pass_cache_}, resolution{Settings::values.resolution_info},
      async_image_free{[] {
          // VMA is created thread-safe when render_thread=on (vulkan_device.cpp).
          if (Core::Policy::Session().render_thread != Core::Policy::RenderThread::On) {
              return false;
          }
          const char* val = std::getenv("EDEN_ASYNC_IMAGE_FREE");
          return !(val != nullptr && val[0] == '0');
      }()} {
    const Settings::AstcDecodeMode astc_mode = Settings::values.accelerate_astc.GetValue();
    const Settings::AstcRecompression recompression = Settings::values.astc_recompression.GetValue();
    if (astc_mode == Settings::AstcDecodeMode::Gpu) {
        astc_decoder_pass.emplace(device, scheduler, descriptor_pool, staging_buffer_pool,
                                  compute_pass_descriptor_queue, memory_allocator);
    }
    // Inventory 7.11.12, item 8: the ASTC path of this run, said once. The transcode route exists
    // only when the device takes R8G8B8A8_UNORM as a storage image (the temporary) and the final BC
    // formats as copy destination and sampled image; otherwise those images stay on the CPU.
    if (device.IsOptimalAstcSupported()) {
        LOG_INFO(Render_Vulkan, "ASTC path: native");
    } else if (astc_mode != Settings::AstcDecodeMode::Gpu) {
        LOG_INFO(Render_Vulkan, "ASTC path: CPU (accelerate_astc is {})",
                 astc_mode == Settings::AstcDecodeMode::CpuAsynchronous ? "CPU asynchronous" : "CPU");
    } else if (recompression == Settings::AstcRecompression::Uncompressed) {
        LOG_INFO(Render_Vulkan, "ASTC path: GPU decode to RGBA8, no recompression");
    } else {
        const bool bc3 = recompression == Settings::AstcRecompression::Bc3;
        const std::array<VkFormat, 2> bc_formats = bc3
            ? std::array{VK_FORMAT_BC3_UNORM_BLOCK, VK_FORMAT_BC3_SRGB_BLOCK}
            : std::array{VK_FORMAT_BC1_RGBA_UNORM_BLOCK, VK_FORMAT_BC1_RGBA_SRGB_BLOCK};
        const char* missing = nullptr;
        if (!device.IsFormatSupported(VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT,
                                      FormatType::Optimal)) {
            missing = "R8G8B8A8_UNORM as a storage image";
        }
        for (const VkFormat format : bc_formats) {
            if (!device.IsFormatSupported(format,
                                          VK_FORMAT_FEATURE_TRANSFER_DST_BIT |
                                              VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT,
                                          FormatType::Optimal)) {
                missing = bc3 ? "BC3 as a copy destination and sampled image"
                              : "BC1 as a copy destination and sampled image";
            }
        }
        if (missing == nullptr) {
            bc_encoder_pass.emplace(device, scheduler, descriptor_pool, compute_pass_descriptor_queue);
            astc_transcode_bc3 = bc3;
            LOG_INFO(Render_Vulkan,
                     "ASTC path: GPU decode and GPU transcode to {} (2D images; 3D or deeper images on the "
                     "CPU). The GPU encoder is a direct fit, not the CPU's stb_dxt: the image differs from it",
                     bc3 ? "BC3" : "BC1");
        } else {
            // The setting asks for the GPU and gets the CPU (7ae4902; docs/gpu-contract-inventory.md 7.10.24).
            LOG_WARNING(Render_Vulkan,
                        "ASTC path: CPU. accelerate_astc asks for the GPU with {} recompression, but the "
                        "device lacks {}. Expect slow texture uploads; Uncompressed uses more memory",
                        bc3 ? "BC3" : "BC1", missing);
        }
    }
    if (device.IsBindlessTextureHeapSupported()) {
        InitBindlessTextureHeap();
    }
    if (!device.IsKhrImageFormatListSupported()) {
        return;
    }
    for (size_t index_a = 0; index_a < VideoCore::Surface::MaxPixelFormat; index_a++) {
        const auto image_format = static_cast<PixelFormat>(index_a);
        if (IsPixelFormatASTC(image_format) && !device.IsOptimalAstcSupported()) {
            view_formats[index_a].push_back(VK_FORMAT_A8B8G8R8_UNORM_PACK32);
        }
        for (size_t index_b = 0; index_b < VideoCore::Surface::MaxPixelFormat; index_b++) {
            const auto view_format = static_cast<PixelFormat>(index_b);
            if (VideoCore::Surface::IsViewCompatible(image_format, view_format, false, true)) {
                const auto view_info =
                    MaxwellToVK::SurfaceFormat(device, FormatType::Optimal, true, view_format);
                view_formats[index_a].push_back(view_info.format);
            }
        }
        if (device.IsExtShaderImageAtomicInt64Supported() &&
            VideoCore::Surface::BytesPerBlock(image_format) == 8 &&
            !VideoCore::Surface::IsPixelFormatASTC(image_format) &&
            !VideoCore::Surface::IsPixelFormatBCn(image_format) &&
            !VideoCore::Surface::IsPixelFormatETC2(image_format) &&
            VideoCore::Surface::GetFormatType(image_format) ==
                VideoCore::Surface::SurfaceType::ColorTexture &&
            device.IsFormatSupported(VK_FORMAT_R64_UINT,
                                     VK_FORMAT_FEATURE_STORAGE_IMAGE_ATOMIC_BIT,
                                     FormatType::Optimal)) {
            view_formats[index_a].push_back(VK_FORMAT_R64_UINT);
        }
    }

    if (Settings::values.gpu_unswizzle_enabled.GetValue()) {
        bl3d_unswizzle_pass.emplace(device, scheduler, descriptor_pool,
                                   staging_buffer_pool, compute_pass_descriptor_queue);
    }
}

void TextureCacheRuntime::InitBindlessTextureHeap() {
    const vk::Device& dev = device.GetLogical();
    bindless_default_sampler = dev.CreateSampler({
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .magFilter = VK_FILTER_LINEAR,
        .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .mipLodBias = 0.0f,
        .anisotropyEnable = VK_FALSE,
        .maxAnisotropy = 1.0f,
        .compareEnable = VK_FALSE,
        .compareOp = VK_COMPARE_OP_NEVER,
        .minLod = 0.0f,
        .maxLod = VK_LOD_CLAMP_NONE,
        .borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK,
        .unnormalizedCoordinates = VK_FALSE,
    });

    constexpr u32 kTotalBindings = 1 + Shader::Info::BINDLESS_TEXTURE_BINDINGS;
    std::array<VkDescriptorSetLayoutBinding, kTotalBindings> bindings{};
    bindings[0] = {
        .binding = 0,
        .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
        .descriptorCount = Shader::Info::BINDLESS_SAMPLER_COUNT,
        .stageFlags = VK_SHADER_STAGE_ALL,
        .pImmutableSamplers = nullptr,
    };
    for (u32 b = 0; b < Shader::Info::BINDLESS_TEXTURE_BINDINGS; ++b) {
        bindings[1 + b] = {
            .binding = 1 + b,
            .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
            .descriptorCount = Shader::Info::BINDLESS_TEXTURE_COUNT,
            .stageFlags = VK_SHADER_STAGE_ALL,
            .pImmutableSamplers = nullptr,
        };
    }

    constexpr VkDescriptorBindingFlags kBindingFlags =
        VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
        VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
    std::array<VkDescriptorBindingFlags, kTotalBindings> binding_flags{};
    binding_flags.fill(kBindingFlags);
    const VkDescriptorSetLayoutBindingFlagsCreateInfo flags_ci{
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO,
        .pNext = nullptr,
        .bindingCount = kTotalBindings,
        .pBindingFlags = binding_flags.data(),
    };
    bindless_heap_set_layout = dev.CreateDescriptorSetLayout({
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .pNext = &flags_ci,
        .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT,
        .bindingCount = kTotalBindings,
        .pBindings = bindings.data(),
    });

    const std::array<VkDescriptorPoolSize, 2> pool_sizes{{
        {
            .type = VK_DESCRIPTOR_TYPE_SAMPLER,
            .descriptorCount = Shader::Info::BINDLESS_SAMPLER_COUNT,
        },
        {
            .type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
            .descriptorCount =
                Shader::Info::BINDLESS_TEXTURE_COUNT * Shader::Info::BINDLESS_TEXTURE_BINDINGS,
        },
    }};
    bindless_heap_pool = dev.CreateDescriptorPool({
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .pNext = nullptr,
        .flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT,
        .maxSets = 1,
        .poolSizeCount = static_cast<u32>(pool_sizes.size()),
        .pPoolSizes = pool_sizes.data(),
    });

    const VkDescriptorSetLayout layout_handle = *bindless_heap_set_layout;
    bindless_heap_sets = bindless_heap_pool.Allocate({
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .pNext = nullptr,
        .descriptorPool = *bindless_heap_pool,
        .descriptorSetCount = 1,
        .pSetLayouts = &layout_handle,
    });
    ASSERT(!bindless_heap_sets.IsOutOfPoolMemory());
    bindless_heap_set = bindless_heap_sets[0];

    // Pre-populate all sampler slots with the default sampler, and (when nullDescriptor is
    // supported) all image slots with VK_NULL_HANDLE so out-of-band dynamic indices never read
    // uninitialized descriptors.
    std::vector<VkDescriptorImageInfo> default_samplers(
        Shader::Info::BINDLESS_SAMPLER_COUNT,
        VkDescriptorImageInfo{
            .sampler = *bindless_default_sampler,
            .imageView = VK_NULL_HANDLE,
            .imageLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        });
    std::vector<VkDescriptorImageInfo> null_images;
    boost::container::small_vector<VkWriteDescriptorSet, kTotalBindings> init_writes;
    init_writes.push_back({
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .pNext = nullptr,
        .dstSet = bindless_heap_set,
        .dstBinding = 0,
        .dstArrayElement = 0,
        .descriptorCount = Shader::Info::BINDLESS_SAMPLER_COUNT,
        .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
        .pImageInfo = default_samplers.data(),
        .pBufferInfo = nullptr,
        .pTexelBufferView = nullptr,
    });
    if (device.HasNullDescriptor()) {
        null_images.assign(Shader::Info::BINDLESS_TEXTURE_COUNT,
                           VkDescriptorImageInfo{
                               .sampler = VK_NULL_HANDLE,
                               .imageView = VK_NULL_HANDLE,
                               .imageLayout = VK_IMAGE_LAYOUT_GENERAL,
                           });
        for (u32 b = 0; b < Shader::Info::BINDLESS_TEXTURE_BINDINGS; ++b) {
            init_writes.push_back({
                .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                .pNext = nullptr,
                .dstSet = bindless_heap_set,
                .dstBinding = 1 + b,
                .dstArrayElement = 0,
                .descriptorCount = Shader::Info::BINDLESS_TEXTURE_COUNT,
                .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                .pImageInfo = null_images.data(),
                .pBufferInfo = nullptr,
                .pTexelBufferView = nullptr,
            });
        }
    }
    dev.UpdateDescriptorSets(init_writes, {});
    LOG_INFO(Render_Vulkan,
             "[BindlessHeap] Set {} texture heap initialized (samplers={}, textures={}x{}, "
             "null_descriptor={})",
             Shader::Info::BINDLESS_HEAP_SET, Shader::Info::BINDLESS_SAMPLER_COUNT,
             Shader::Info::BINDLESS_TEXTURE_COUNT, Shader::Info::BINDLESS_TEXTURE_BINDINGS,
             device.HasNullDescriptor() ? "on" : "off");
}

void TextureCacheRuntime::UpdateBindlessHeap(
    std::span<const BindlessImageUpdate> image_updates,
    std::span<const BindlessSamplerUpdate> sampler_updates) {
    if (!bindless_heap_set || (image_updates.empty() && sampler_updates.empty())) {
        return;
    }
    const bool has_null_descriptor = device.HasNullDescriptor();
    const size_t max_writes =
        sampler_updates.size() + image_updates.size() * Shader::Info::BINDLESS_TEXTURE_BINDINGS;
    bindless_write_infos.clear();
    bindless_write_descs.clear();
    bindless_write_infos.reserve(max_writes);
    bindless_write_descs.reserve(max_writes);

    for (const BindlessSamplerUpdate& update : sampler_updates) {
        if (update.slot >= Shader::Info::BINDLESS_SAMPLER_COUNT) {
            continue;
        }
        const VkDescriptorImageInfo* const info_ptr = &bindless_write_infos.emplace_back(
            VkDescriptorImageInfo{
                .sampler = update.sampler ? update.sampler : *bindless_default_sampler,
                .imageView = VK_NULL_HANDLE,
                .imageLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            });
        bindless_write_descs.push_back({
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .pNext = nullptr,
            .dstSet = bindless_heap_set,
            .dstBinding = 0,
            .dstArrayElement = update.slot,
            .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
            .pImageInfo = info_ptr,
            .pBufferInfo = nullptr,
            .pTexelBufferView = nullptr,
        });
    }
    for (const BindlessImageUpdate& update : image_updates) {
        if (update.slot >= Shader::Info::BINDLESS_TEXTURE_COUNT) {
            continue;
        }
        for (u32 b = 0; b < Shader::Info::BINDLESS_TEXTURE_BINDINGS; ++b) {
            const VkImageView view = update.views[b];
            if (!view && !has_null_descriptor) {
                continue;
            }
            const VkDescriptorImageInfo* const info_ptr = &bindless_write_infos.emplace_back(
                VkDescriptorImageInfo{
                    .sampler = VK_NULL_HANDLE,
                    .imageView = view,
                    .imageLayout = VK_IMAGE_LAYOUT_GENERAL,
                });
            bindless_write_descs.push_back({
                .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                .pNext = nullptr,
                .dstSet = bindless_heap_set,
                .dstBinding = 1 + b,
                .dstArrayElement = update.slot,
                .descriptorCount = 1,
                .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                .pImageInfo = info_ptr,
                .pBufferInfo = nullptr,
                .pTexelBufferView = nullptr,
            });
        }
    }
    if (!bindless_write_descs.empty()) {
        device.GetLogical().UpdateDescriptorSets(bindless_write_descs, {});
    }
}

void TextureCacheRuntime::Finish() {
    const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::TextureRuntimeFinish}; // EDEN_LOT_CENSUS (SB1)
    scheduler.Finish();
}

u64 TextureCacheRuntime::CurrentTick() const noexcept {
    return scheduler.CurrentTick();
}

bool TextureCacheRuntime::IsFree(u64 tick) const noexcept {
    return scheduler.IsFree(tick);
}

u64 TextureCacheRuntime::PendingAsyncFreeBytes() const noexcept {
    return async_image_free.PendingBytes();
}

void TextureCacheRuntime::FreeImageAsync(vk::Image&& image, u64 bytes) {
    if (!image) {
        return;
    }
    if (async_image_free.Enabled() &&
        async_image_free.PendingBytes() <= AsyncImageFreeQueue::MaxPendingBytes) {
        async_image_free.Push(std::move(image), bytes);
        return;
    }
    image = vk::Image{};
}

TextureCacheRuntime::AsyncImageFreeQueue::AsyncImageFreeQueue(bool enabled_) : enabled{enabled_} {
    if (!enabled) {
        return;
    }
    LOG_INFO(Render_Vulkan, "[AsyncImageFree] EDEN_ASYNC_IMAGE_FREE=1 (destroying evicted VkImages off GPUBack)");
    thread = std::jthread([this](std::stop_token stop_token) { Run(stop_token); });
}

TextureCacheRuntime::AsyncImageFreeQueue::~AsyncImageFreeQueue() {
    if (thread.joinable()) {
        thread.request_stop();
        cv.notify_all();
        thread.join();
    }
}

void TextureCacheRuntime::AsyncImageFreeQueue::Push(vk::Image&& image, u64 bytes) {
    pending_bytes.fetch_add(bytes, std::memory_order_relaxed);
    {
        std::scoped_lock lk{mutex};
        queue.emplace_back(std::move(image), bytes);
    }
    cv.notify_one();
}

void TextureCacheRuntime::AsyncImageFreeQueue::Run(std::stop_token stop_token) {
    Common::SetCurrentThreadName("ImageFree");
    Common::SetCurrentThreadPriority(Common::ThreadPriority::Low);
    std::vector<std::pair<vk::Image, u64>> work;
    while (true) {
        {
            std::unique_lock lk{mutex};
            cv.wait(lk, stop_token, [this] { return !queue.empty(); });
            if (queue.empty()) {
                return;
            }
            work.swap(queue);
        }
        for (auto& [img, bytes] : work) {
            img = vk::Image{};
            pending_bytes.fetch_sub(bytes, std::memory_order_release);
        }
        work.clear();
    }
}

StagingBufferRef TextureCacheRuntime::UploadStagingBuffer(size_t size, bool deferred) {
    return staging_buffer_pool.Request(size, MemoryUsage::Upload, deferred);
}

StagingBufferRef TextureCacheRuntime::DownloadStagingBuffer(size_t size, bool deferred) {
    return staging_buffer_pool.Request(size, MemoryUsage::Download, deferred);
}

void TextureCacheRuntime::InvalidateStaging(const StagingBufferRef& ref) {
    staging_buffer_pool.Invalidate(ref);
}

void TextureCacheRuntime::FreeDeferredStagingBuffer(StagingBufferRef& ref) {
    staging_buffer_pool.FreeDeferred(ref);
}

bool TextureCacheRuntime::ShouldReinterpret(Image& dst, Image& src) {
    if (VideoCore::Surface::GetFormatType(dst.info.format) ==
            VideoCore::Surface::SurfaceType::DepthStencil &&
        !device.IsExtShaderStencilExportSupported()) {
        return true;
    }

    if (VideoCore::Surface::GetFormatType(src.info.format) ==
            VideoCore::Surface::SurfaceType::DepthStencil &&
        !device.IsExtShaderStencilExportSupported()) {
        return true;
    }

    if (dst.info.format == PixelFormat::D32_FLOAT_S8_UINT ||
        src.info.format == PixelFormat::D32_FLOAT_S8_UINT) {
        return true;
    }
    return false;
}

VkBuffer TextureCacheRuntime::GetTemporaryBuffer(size_t needed_size) {
    const auto level = (8 * sizeof(size_t)) - std::countl_zero(needed_size - 1ULL);
    if (buffers[level]) {
        return *buffers[level];
    }
    const auto new_size = Common::NextPow2(needed_size);
    static constexpr VkBufferUsageFlags flags =
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
        VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT;
    const VkBufferCreateInfo temp_ci = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .size = new_size,
        .usage = flags,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
    };
    buffers[level] = memory_allocator.CreateBuffer(temp_ci, MemoryUsage::DeviceLocal);
    return *buffers[level];
}

VkImageView TextureCacheRuntime::GetOrCreateResolveShadow(VkImage msaa_image, VkFormat format,
                                                          VkExtent2D extent, u32 layers,
                                                          VkImageAspectFlags aspect_mask) {
    ResolveShadow& shadow = resolve_shadows[msaa_image];
    if (shadow.image && shadow.format == format && shadow.extent.width == extent.width &&
        shadow.extent.height == extent.height && shadow.layers == layers &&
        shadow.aspect_mask == aspect_mask) {
        return *shadow.view;
    }
    VkImageUsageFlags shadow_usage =
        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if ((aspect_mask & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)) != 0) {
        shadow_usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    } else {
        shadow_usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    }
    if (shadow.image) {
        pending_resolve_shadows.emplace_back(scheduler.CurrentTick(), std::move(shadow));
    }
    shadow.image = memory_allocator.CreateImage(VkImageCreateInfo{
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = format,
        .extent = {extent.width, extent.height, 1},
        .mipLevels = 1,
        .arrayLayers = layers,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = shadow_usage,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    });
    shadow.view = device.GetLogical().CreateImageView(VkImageViewCreateInfo{
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .image = *shadow.image,
        .viewType = layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D,
        .format = format,
        .components{},
        .subresourceRange{
            .aspectMask = aspect_mask,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = layers,
        },
    });
    shadow.format = format;
    shadow.extent = extent;
    shadow.layers = layers;
    shadow.aspect_mask = aspect_mask;
    shadow.up_to_date = false;
    return *shadow.view;
}

const TextureCacheRuntime::ResolveShadow* TextureCacheRuntime::GetValidResolveShadow(
    VkImage msaa_image) const {
    const auto it = resolve_shadows.find(msaa_image);
    if (it == resolve_shadows.end() || !it->second.up_to_date || !it->second.image) {
        return nullptr;
    }
    return &it->second;
}

void TextureCacheRuntime::MarkResolveShadowUpToDate(VkImage msaa_image) {
    const auto it = resolve_shadows.find(msaa_image);
    if (it != resolve_shadows.end()) {
        it->second.up_to_date = true;
    }
}

void TextureCacheRuntime::InvalidateResolveShadow(VkImage msaa_image) {
    const auto it = resolve_shadows.find(msaa_image);
    if (it != resolve_shadows.end()) {
        it->second.up_to_date = false;
    }
}

void TextureCacheRuntime::EraseResolveShadow(VkImage msaa_image) {
    const auto it = resolve_shadows.find(msaa_image);
    if (it == resolve_shadows.end()) {
        return;
    }
    if (it->second.image) {
        pending_resolve_shadows.emplace_back(scheduler.CurrentTick(), std::move(it->second));
    }
    resolve_shadows.erase(it);
}

void TextureCacheRuntime::BarrierFeedbackLoop() {
    // Policy feedback_barrier (video_core/feedback_barrier.h): under written (the default), a draw that samples the bound
    // depth image ends the render pass only when what it would read was written in that pass; always ends it every time.
    namespace FB = VideoCommon::FeedbackBarrier;
    static const FB::Mode mode = [] {
        const auto m = static_cast<FB::Mode>(Core::Policy::Session().feedback_barrier);
        LOG_INFO(Render_Vulkan, "[FeedbackBarrier] mode {}", FB::Name(m));
        return m;
    }();
    // Counted by outcome (5.1): the barriers kept and the ones written leaves out, logged at powers of two from 1024.
    static std::atomic<u64> kept{};
    static std::atomic<u64> skipped{};
    const bool ends = FB::EndsRenderPass(mode, scheduler.ReadsLoadedDepth());
    const u64 total = (ends ? kept : skipped).fetch_add(1, std::memory_order_relaxed) + 1;
    if (total >= 1024 && std::has_single_bit(total)) {
        LOG_INFO(Render_Vulkan, "[FeedbackBarrier] {} {} so far (mode {}; kept {}, skipped {})",
                 ends ? "kept" : "skipped", total, FB::Name(mode), kept.load(std::memory_order_relaxed),
                 skipped.load(std::memory_order_relaxed));
    }
    if (ends) {
        scheduler.RequestOutsideRenderPassOperationContext();
    }
}

void TextureCacheRuntime::ReinterpretImage(Image& dst, Image& src,
                                           std::span<const VideoCommon::ImageCopy> copies) {
    if (ENABLE_MSAA_RESOLVE_CONSUME) {
        InvalidateResolveShadow(dst.Handle());
    }
    boost::container::small_vector<VkBufferImageCopy, 16> vk_in_copies(copies.size());
    boost::container::small_vector<VkBufferImageCopy, 16> vk_out_copies(copies.size());
    const VkImageAspectFlags src_aspect_mask = src.AspectMask();
    const VkImageAspectFlags dst_aspect_mask = dst.AspectMask();
    // A VkBufferImageCopy region may name only one aspect (VUID-VkBufferImageCopy-aspectMask-09103;
    // ported from Eglantine 70c22d14 / Lichii#89). Combined depth-stencil images were copied with
    // DEPTH|STENCIL in one region, causing immediate VK_ERROR_DEVICE_LOST on NVIDIA.
    const auto copy_aspect = [](VkImageAspectFlags mask) {
        return mask == (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)
                   ? VkImageAspectFlags{VK_IMAGE_ASPECT_DEPTH_BIT}
                   : mask;
    };
    const VkImageAspectFlags src_copy_aspect = copy_aspect(src_aspect_mask);
    const VkImageAspectFlags dst_copy_aspect = copy_aspect(dst_aspect_mask);

    const auto bpp_in = BytesPerBlock(src.info.format) / DefaultBlockWidth(src.info.format);
    const auto bpp_out = BytesPerBlock(dst.info.format) / DefaultBlockWidth(dst.info.format);
    std::ranges::transform(copies, vk_in_copies.begin(),
                           [src_copy_aspect, bpp_in, bpp_out](const auto& copy) {
                               auto copy2 = copy;
                               copy2.src_offset.x = (bpp_out * copy.src_offset.x) / bpp_in;
                               copy2.extent.width = (bpp_out * copy.extent.width) / bpp_in;
                               return MakeBufferImageCopy(copy2, true, src_copy_aspect);
                           });
    std::ranges::transform(copies, vk_out_copies.begin(), [dst_copy_aspect](const auto& copy) {
        return MakeBufferImageCopy(copy, false, dst_copy_aspect);
    });
    const u32 img_bpp = (std::max)(BytesPerBlock(src.info.format), BytesPerBlock(dst.info.format));
    size_t total_size = 0;
    for (const auto& copy : copies) {
        total_size += copy.extent.width * copy.extent.height * copy.extent.depth * img_bpp;
    }
    const VkBuffer copy_buffer = GetTemporaryBuffer(total_size);
    const VkImage dst_image = dst.Handle();
    const VkImage src_image = src.Handle();
    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([dst_image, src_image, copy_buffer, src_aspect_mask, dst_aspect_mask,
                      vk_in_copies, vk_out_copies](vk::CommandBuffer cmdbuf) {
        RangedBarrierRange dst_range;
        RangedBarrierRange src_range;
        for (const VkBufferImageCopy& copy : vk_in_copies) {
            src_range.AddLayers(copy.imageSubresource);
        }
        for (const VkBufferImageCopy& copy : vk_out_copies) {
            dst_range.AddLayers(copy.imageSubresource);
        }
        static constexpr VkMemoryBarrier READ_BARRIER{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
        };
        static constexpr VkMemoryBarrier WRITE_BARRIER{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
        };
        const std::array pre_barriers{
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = src_image,
                .subresourceRange = src_range.SubresourceRange(src_aspect_mask),
            },
        };
        const std::array middle_in_barrier{
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = 0,
                .dstAccessMask = 0,
                .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = src_image,
                .subresourceRange = src_range.SubresourceRange(src_aspect_mask),
            },
        };
        const std::array middle_out_barrier{
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = dst_image,
                .subresourceRange = dst_range.SubresourceRange(dst_aspect_mask),
            },
        };
        const std::array post_barriers{
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT |
                                 VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                                 VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = dst_image,
                .subresourceRange = dst_range.SubresourceRange(dst_aspect_mask),
            },
        };
        cmdbuf.PipelineBarrier(vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       0, {}, {}, pre_barriers);

        cmdbuf.CopyImageToBuffer(src_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, copy_buffer,
                                 vk_in_copies);
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, vk::PIPELINE_STAGE_GRAPHICS_COMPUTE,
                       0, WRITE_BARRIER, nullptr, middle_in_barrier);

        cmdbuf.PipelineBarrier(vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       0, READ_BARRIER, {}, middle_out_barrier);
        // middle_out_barrier transitioned dst_image to TRANSFER_DST_OPTIMAL (VUID-vkCmdCopyBufferToImage-dstImageLayout-00180).
        cmdbuf.CopyBufferToImage(copy_buffer, dst_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, vk_out_copies);
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, vk::PIPELINE_STAGE_GRAPHICS_COMPUTE,
                       0, {}, {}, post_barriers);
    });
}

void TextureCacheRuntime::BlitImage(Framebuffer* dst_framebuffer, ImageView& dst, ImageView& src,
                                    const Region2D& dst_region, const Region2D& src_region,
                                    Tegra::Engines::Fermi2D::Filter filter,
                                    Tegra::Engines::Fermi2D::Operation operation) {
    const VkImageAspectFlags aspect_mask = ImageAspectMask(src.format);
    const bool is_dst_msaa = dst.Samples() != VK_SAMPLE_COUNT_1_BIT;
    const bool is_src_msaa = src.Samples() != VK_SAMPLE_COUNT_1_BIT;
    if (aspect_mask != ImageAspectMask(dst.format)) {
        UNIMPLEMENTED_MSG("Incompatible blit from format {} to {}", src.format, dst.format);
        return;
    }
    if (aspect_mask == VK_IMAGE_ASPECT_COLOR_BIT && !is_src_msaa && !is_dst_msaa) {
        blit_image_helper.BlitColor(dst_framebuffer, src, dst_region, src_region, filter,
                                    operation);
        return;
    }
    ASSERT(src.format == dst.format);
    if (is_src_msaa && !is_dst_msaa &&
        (aspect_mask & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)) != 0) {
        if ((aspect_mask & VK_IMAGE_ASPECT_DEPTH_BIT) == 0) {
            UNIMPLEMENTED_MSG("Stencil-only MSAA resolve is not supported");
            return;
        }
        blit_image_helper.ResolveDepthStencil(dst_framebuffer, src, dst_region, src_region);
        return;
    }
    if (aspect_mask == (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)) {
        const auto format = src.format;
        const auto can_blit_depth_stencil = [this, format] {
            switch (format) {
            case VideoCore::Surface::PixelFormat::D24_UNORM_S8_UINT:
            case VideoCore::Surface::PixelFormat::S8_UINT_D24_UNORM:
                return device.IsBlitDepth24Stencil8Supported();
            case VideoCore::Surface::PixelFormat::D32_FLOAT_S8_UINT:
                return device.IsBlitDepth32Stencil8Supported();
            default:
                UNREACHABLE();
            }
        }();
        // Use shader-based depth/stencil blits if hardware doesn't support the format
        // Note: MSAA resolves (MSAA->single) use vkCmdResolveImage which works fine
        if (!can_blit_depth_stencil) {
            UNIMPLEMENTED_IF(is_src_msaa || is_dst_msaa);
            blit_image_helper.BlitDepthStencil(dst_framebuffer, src, dst_region, src_region,
                                               filter, operation);
            return;
        }
    }
    ASSERT(!(is_dst_msaa && !is_src_msaa));
    ASSERT(operation == Fermi2D::Operation::SrcCopy);

    const bool is_msaa_to_msaa = is_src_msaa && is_dst_msaa;
    if (is_msaa_to_msaa && aspect_mask == VK_IMAGE_ASPECT_COLOR_BIT) {
        blit_image_helper.BlitColorMSAA(dst_framebuffer, src, dst_region, src_region);
        return;
    }
    if (is_msaa_to_msaa) {
        blit_image_helper.BlitDepthStencilMSAA(dst_framebuffer, src, dst_region, src_region);
        return;
    }

    const bool is_resolve = is_src_msaa && !is_dst_msaa;
    if (is_resolve && !HaveSameExtent(dst_region, src_region)) {
        blit_image_helper.BlitColorMSAA(dst_framebuffer, src, dst_region, src_region);
        return;
    }

    const VkImage dst_image = dst.ImageHandle();
    const VkImage src_image = src.ImageHandle();
    const VkImageSubresourceLayers dst_layers = MakeSubresourceLayers(&dst);
    const VkImageSubresourceLayers src_layers = MakeSubresourceLayers(&src);
    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([filter, dst_region, src_region, dst_image, src_image, dst_layers, src_layers,
                      aspect_mask, is_resolve](vk::CommandBuffer cmdbuf) {
        const std::array read_barriers{
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT |
                                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
                .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = src_image,
                .subresourceRange{
                    .aspectMask = aspect_mask,
                    .baseMipLevel = 0,
                    .levelCount = VK_REMAINING_MIP_LEVELS,
                    .baseArrayLayer = 0,
                    .layerCount = VK_REMAINING_ARRAY_LAYERS,
                },
            },
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT |
                                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = dst_image,
                .subresourceRange{
                    .aspectMask = aspect_mask,
                    .baseMipLevel = 0,
                    .levelCount = VK_REMAINING_MIP_LEVELS,
                    .baseArrayLayer = 0,
                    .layerCount = VK_REMAINING_ARRAY_LAYERS,
                },
            },
        };
        VkImageMemoryBarrier write_barrier{
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT |
                             VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                             VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                             VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_GENERAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = dst_image,
            .subresourceRange{
                .aspectMask = aspect_mask,
                .baseMipLevel = 0,
                .levelCount = VK_REMAINING_MIP_LEVELS,
                .baseArrayLayer = 0,
                .layerCount = VK_REMAINING_ARRAY_LAYERS,
            },
        };
        cmdbuf.PipelineBarrier(vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       0, nullptr, nullptr, read_barriers);
        if (is_resolve) {
            cmdbuf.ResolveImage(src_image, VK_IMAGE_LAYOUT_GENERAL, dst_image,
                                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                MakeImageResolve(dst_region, src_region, dst_layers, src_layers));
        } else {
            const bool is_linear = filter == Fermi2D::Filter::Bilinear;
            const VkFilter vk_filter = is_linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
            cmdbuf.BlitImage(
                src_image, VK_IMAGE_LAYOUT_GENERAL, dst_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                MakeImageBlit(dst_region, src_region, dst_layers, src_layers), vk_filter);
        }
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, vk::PIPELINE_STAGE_GRAPHICS_COMPUTE,
                       0, write_barrier);
    });
}

void TextureCacheRuntime::ConvertImage(Framebuffer* dst, ImageView& dst_view, ImageView& src_view) {
    if (!dst->RenderPass()) {
        return;
    }

    // The pair decides the converter (texture_cache/depth_color_conversion.h, with X8_D24 <-> A8B8G8R8
    // ported from Frizti/Fritchii fritchii-v5.8.4 4f5c531, TextureCacheRuntime::ConvertImage).
    using Conversion = VideoCommon::DepthColorConversion;
    switch (VideoCommon::SelectDepthColorConversion(dst_view.format, src_view.format)) {
    case Conversion::D16ToR16:
        return blit_image_helper.ConvertD16ToR16(dst, src_view);
    case Conversion::D32FToABGR8:
        return blit_image_helper.ConvertD32FToABGR8(dst, src_view);
    case Conversion::X8D24ToABGR8:
        return blit_image_helper.ConvertX8D24ToABGR8(dst, src_view);
    case Conversion::D24S8ToABGR8:
        return blit_image_helper.ConvertD24S8ToABGR8(dst, src_view);
    case Conversion::S8D24ToABGR8:
        return blit_image_helper.ConvertS8D24ToABGR8(dst, src_view);
    case Conversion::D32ToR32:
        return blit_image_helper.ConvertD32ToR32(dst, src_view);
    case Conversion::R16ToD16:
        return blit_image_helper.ConvertR16ToD16(dst, src_view);
    case Conversion::ABGR8ToX8D24:
        return blit_image_helper.ConvertABGR8ToX8D24(dst, src_view);
    case Conversion::ABGR8ToD24S8:
        return blit_image_helper.ConvertABGR8ToD24S8(dst, src_view);
    case Conversion::ABGR8ToD32F:
        return blit_image_helper.ConvertABGR8ToD32F(dst, src_view);
    case Conversion::R32ToD32:
        return blit_image_helper.ConvertR32ToD32(dst, src_view);
    case Conversion::None:
        break;
    }

    if (src_view.format == PixelFormat::D32_FLOAT &&
        VideoCore::Surface::GetFormatType(dst_view.format) == SurfaceType::ColorTexture &&
        (dst_view.format == PixelFormat::B5G6R5_UNORM ||
         Settings::values.fix_bloom_effects.GetValue())) {
        const Region2D region{
            .start = {0, 0},
            .end = {static_cast<s32>(dst->RenderArea().width),
                    static_cast<s32>(dst->RenderArea().height)},
        };
        return blit_image_helper.BlitColor(dst, src_view, region, region,
                                        Tegra::Engines::Fermi2D::Filter::Point,
                                        Tegra::Engines::Fermi2D::Operation::SrcCopy);
    }

    // Nothing is copied: the destination keeps its old contents. Said once per pair at warning level
    // (it was a debug line, which a normal log never shows). The texture cache's thread is the only caller.
    static std::array<std::array<bool, VideoCore::Surface::MaxPixelFormat>, VideoCore::Surface::MaxPixelFormat> said{};
    const auto src_index = static_cast<size_t>(src_view.format);
    const auto dst_index = static_cast<size_t>(dst_view.format);
    if (src_index < said.size() && dst_index < said.size() && !said[src_index][dst_index]) {
        said[src_index][dst_index] = true;
        LOG_WARNING(Render_Vulkan,
                    "No texture conversion from {} to {}: the {}x{} destination keeps its old contents "
                    "(said once for this pair)",
                    src_view.format, dst_view.format, dst_view.size.width, dst_view.size.height);
    }
}

VkFormat TextureCacheRuntime::GetSupportedFormat(VkFormat requested_format,
                                                VkFormatFeatureFlags required_features) const {
    if (requested_format == VK_FORMAT_A8B8G8R8_SRGB_PACK32 &&
        (required_features & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) {
        // Force valid depth format when sRGB requested in depth context
        return VK_FORMAT_D24_UNORM_S8_UINT;
    }
    return requested_format;
}

// Helper functions for format compatibility checks
bool TextureCacheRuntime::IsFormatDitherable(PixelFormat format) {
    switch (format) {
    case PixelFormat::B8G8R8A8_UNORM:
    case PixelFormat::A8B8G8R8_UNORM:
    case PixelFormat::B8G8R8A8_SRGB:
    case PixelFormat::A8B8G8R8_SRGB:
        return true;
    default:
        return false;
    }
}

bool TextureCacheRuntime::IsFormatScalable(PixelFormat format) {
    switch (format) {
    case PixelFormat::B8G8R8A8_UNORM:
    case PixelFormat::A8B8G8R8_UNORM:
    case PixelFormat::R16G16B16A16_FLOAT:
    case PixelFormat::R32G32B32A32_FLOAT:
        return true;
    default:
        return false;
    }
}

void TextureCacheRuntime::CopyImage(Image& dst, Image& src,
                                    std::span<const VideoCommon::ImageCopy> copies) {
    if (ENABLE_MSAA_RESOLVE_CONSUME) {
        InvalidateResolveShadow(dst.Handle());
    }
    // As per the size-compatible formats section of vulkan, copy manually via ReinterpretImage
    // these images that aren't size-compatible
    if (BytesPerBlock(src.info.format) != BytesPerBlock(dst.info.format)) {
#ifdef _WIN32
        // On Windows, linear images cause device loss when used in image copies.
        // Tested with TitleID: 0x010067300059A00 (Mario + Rabbids Kingdom Battle)
        if (src.info.type == ImageType::Linear || dst.info.type == ImageType::Linear) {
            return;
        }
#endif
        auto oneCopy = VideoCommon::ImageCopy{
            .src_offset = VideoCommon::Offset3D(0, 0, 0),
            .dst_offset = VideoCommon::Offset3D(0, 0, 0),
            .extent = dst.info.size
        };
        return ReinterpretImage(dst, src, std::span{&oneCopy, 1});
    }
    boost::container::small_vector<VkImageCopy, 16> vk_copies;
    vk_copies.reserve(copies.size());
    const VkImageAspectFlags aspect_mask = dst.AspectMask();
    ASSERT(aspect_mask == src.AspectMask());

    for (const auto& copy : copies) {
        if (copy.src_subresource.base_level < static_cast<s32>(src.host_level_offset) ||
            copy.dst_subresource.base_level < static_cast<s32>(dst.host_level_offset)) {
            continue;
        }
        VkImageCopy vk_copy = MakeImageCopy(copy, aspect_mask);
        vk_copy.srcSubresource.mipLevel -= src.host_level_offset;
        vk_copy.dstSubresource.mipLevel -= dst.host_level_offset;
        vk_copies.push_back(vk_copy);
    }
    if (vk_copies.empty()) {
        return;
    }
    const VkImage dst_image = dst.Handle();
    const VkImage src_image = src.Handle();
    scheduler.RequestOutsideRenderPassOperationContext();
    scheduler.Record([dst_image, src_image, aspect_mask, vk_copies](vk::CommandBuffer cmdbuf) {
        RangedBarrierRange dst_range;
        RangedBarrierRange src_range;
        for (const VkImageCopy& copy : vk_copies) {
            dst_range.AddLayers(copy.dstSubresource);
            src_range.AddLayers(copy.srcSubresource);
        }
        const std::array pre_barriers{
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = src_image,
                .subresourceRange = src_range.SubresourceRange(aspect_mask),
            },
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = dst_image,
                .subresourceRange = dst_range.SubresourceRange(aspect_mask),
            },
        };
        const std::array post_barriers{
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = 0,
                .dstAccessMask = 0,
                .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = src_image,
                .subresourceRange = src_range.SubresourceRange(aspect_mask),
            },
            VkImageMemoryBarrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT |
                                 VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                                 VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                 VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                 VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = dst_image,
                .subresourceRange = dst_range.SubresourceRange(aspect_mask),
            },
        };
        cmdbuf.PipelineBarrier(
                VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT,
                0, nullptr, nullptr, pre_barriers);
        cmdbuf.CopyImage(src_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst_image,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, vk_copies);
        cmdbuf.PipelineBarrier(
                VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                0, nullptr, nullptr, post_barriers);
    });
}

void TextureCacheRuntime::CopyImageMSAA(Image& dst, Image& src,
                                        std::span<const VideoCommon::ImageCopy> copies) {
    const bool msaa_to_non_msaa = src.info.num_samples > 1 && dst.info.num_samples == 1;
    const u32 num_samples = msaa_to_non_msaa ? src.info.num_samples : dst.info.num_samples;
    if (ENABLE_MSAA_RESOLVE_CONSUME && msaa_to_non_msaa && copies.size() == 1 &&
        src.info.format == dst.info.format) {
        const VideoCommon::ImageCopy& copy = copies.front();
        const ResolveShadow* const shadow = GetValidResolveShadow(src.Handle());
        if (shadow != nullptr && shadow->aspect_mask == dst.AspectMask() &&
            copy.src_offset.x == 0 && copy.src_offset.y == 0 &&
            copy.src_subresource.base_level == 0 &&
            static_cast<u32>(copy.extent.width) <= shadow->extent.width &&
            static_cast<u32>(copy.extent.height) <= shadow->extent.height &&
            static_cast<u32>(copy.src_subresource.base_layer + copy.src_subresource.num_layers) <=
                shadow->layers) {
            const VkImageAspectFlags aspect_mask = shadow->aspect_mask;
            VkPipelineStageFlags attachment_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            VkAccessFlags attachment_write = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            VkAccessFlags attachment_read_write =
                VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            if ((aspect_mask & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)) != 0) {
                attachment_stage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                   VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
                attachment_write = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                attachment_read_write = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            }
            const VkImage shadow_image = *shadow->image;
            const VkImage dst_image = dst.Handle();
            const VkImageCopy region{
                .srcSubresource{
                    .aspectMask = aspect_mask,
                    .mipLevel = 0,
                    .baseArrayLayer = static_cast<u32>(copy.src_subresource.base_layer),
                    .layerCount = static_cast<u32>(copy.src_subresource.num_layers),
                },
                .srcOffset = {0, 0, 0},
                .dstSubresource{
                    .aspectMask = aspect_mask,
                    .mipLevel = static_cast<u32>(copy.dst_subresource.base_level),
                    .baseArrayLayer = static_cast<u32>(copy.dst_subresource.base_layer),
                    .layerCount = static_cast<u32>(copy.dst_subresource.num_layers),
                },
                .dstOffset = {copy.dst_offset.x, copy.dst_offset.y, copy.dst_offset.z},
                .extent = {copy.extent.width, copy.extent.height, 1},
            };
            scheduler.RequestOutsideRenderPassOperationContext();
            scheduler.Record([shadow_image, dst_image, region, aspect_mask, attachment_stage,
                              attachment_write,
                              attachment_read_write](vk::CommandBuffer cmdbuf) {
                const std::array pre_barriers{
                    VkImageMemoryBarrier{
                        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                        .pNext = nullptr,
                        .srcAccessMask = attachment_write,
                        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
                        .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
                        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                        .image = shadow_image,
                        .subresourceRange{aspect_mask, 0, VK_REMAINING_MIP_LEVELS, 0,
                                          VK_REMAINING_ARRAY_LAYERS},
                    },
                    VkImageMemoryBarrier{
                        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                        .pNext = nullptr,
                        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | attachment_write |
                                         VK_ACCESS_TRANSFER_WRITE_BIT,
                        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                        .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
                        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                        .image = dst_image,
                        .subresourceRange{aspect_mask, 0, VK_REMAINING_MIP_LEVELS, 0,
                                          VK_REMAINING_ARRAY_LAYERS},
                    },
                };
                const std::array post_barriers{
                    VkImageMemoryBarrier{
                        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                        .pNext = nullptr,
                        .srcAccessMask = 0,
                        .dstAccessMask = 0,
                        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                        .image = shadow_image,
                        .subresourceRange{aspect_mask, 0, VK_REMAINING_MIP_LEVELS, 0,
                                          VK_REMAINING_ARRAY_LAYERS},
                    },
                    VkImageMemoryBarrier{
                        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                        .pNext = nullptr,
                        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                        .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | attachment_read_write |
                                         VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                        .image = dst_image,
                        .subresourceRange{aspect_mask, 0, VK_REMAINING_MIP_LEVELS, 0,
                                          VK_REMAINING_ARRAY_LAYERS},
                    },
                };
                cmdbuf.PipelineBarrier(attachment_stage | VK_PIPELINE_STAGE_TRANSFER_BIT,
                                       VK_PIPELINE_STAGE_TRANSFER_BIT, 0, nullptr, nullptr,
                                       pre_barriers);
                cmdbuf.CopyImage(shadow_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst_image,
                                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, region);
                cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT,
                                       VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, nullptr, nullptr,
                                       post_barriers);
            });
            return;
        }
    }
    const VkImageAspectFlags dst_aspect_mask = dst.AspectMask();
    if ((dst_aspect_mask & VK_IMAGE_ASPECT_DEPTH_BIT) != 0) {
        const bool copies_stencil = (dst_aspect_mask & VK_IMAGE_ASPECT_STENCIL_BIT) != 0 &&
                                    device.IsExtShaderStencilExportSupported();
        blit_image_helper.CopyMSAADepth(render_pass_cache, dst.Handle(), dst.info.format,
                                        src.Handle(), src.info.format, num_samples, copies,
                                        copies_stencil, msaa_to_non_msaa);
        return;
    }
    if ((dst_aspect_mask & VK_IMAGE_ASPECT_COLOR_BIT) == 0) {
        UNIMPLEMENTED_MSG("Copying images with different samples is not supported.");
        return;
    }
    blit_image_helper.CopyMSAA(render_pass_cache, dst.Handle(), dst.info.format, src.Handle(),
                               src.info.format, num_samples, copies, msaa_to_non_msaa);
}

u64 TextureCacheRuntime::GetDeviceLocalMemory() const {
    return device.GetDeviceLocalMemory();
}

u64 TextureCacheRuntime::GetDeviceMemoryUsage() const {
    if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) { // item (7) of the full P8 line (docs/back-thread-split-plan.md 3.38)
        // docs/speed-round.md V4.3 item 6 (statistics only): the heap budget of the same query, for item (7) of the
        // View resolution (P8) line. Called once per frame by TickFrame; the usage returned is the same.
        u64 budget{};
        const u64 usage = device.GetDeviceMemoryUsage(&budget);
        VideoCommon::BackStats::shared.image_memory_budget.store(budget, std::memory_order_relaxed);
        return usage;
    }
    return device.GetDeviceMemoryUsage();
}

u64 TextureCacheRuntime::GetDeviceMemoryBudget() const {
    u64 budget{};
    (void)device.GetDeviceMemoryUsage(&budget);
    return budget;
}

u64 TextureCacheRuntime::GetAllocatorFreeSlackBytes() const {
    const MemoryAllocator::BlockStatistics stats = memory_allocator.GetBlockStatistics();
    return stats.device_local_reserved > stats.device_local_allocated
               ? stats.device_local_reserved - stats.device_local_allocated
               : 0;
}

bool TextureCacheRuntime::CanDownloadMsaa(const VideoCommon::ImageInfo& info) const {
    const VkImageAspectFlags aspect_mask = ImageAspectMask(info.format);
    if ((aspect_mask & VK_IMAGE_ASPECT_COLOR_BIT) != 0) {
        return true;
    }
    if ((aspect_mask & VK_IMAGE_ASPECT_DEPTH_BIT) == 0) {
        return false;
    }
    if ((aspect_mask & VK_IMAGE_ASPECT_STENCIL_BIT) != 0) {
        return device.IsExtShaderStencilExportSupported();
    }
    return true;
}

bool TextureCacheRuntime::CanReportMemoryUsage() const {
    return device.CanReportMemoryUsage();
}

void TextureCacheRuntime::FlushDeferredClear() {
    scheduler.FlushDeferredClear();
}

VkImage TextureCacheRuntime::AcquireMsaaScratchImage(const VkImageCreateInfo& image_ci) {
    const MsaaScratchKey key{
        .format = image_ci.format,
        .type = image_ci.imageType,
        .width = image_ci.extent.width,
        .height = image_ci.extent.height,
        .depth = image_ci.extent.depth,
        .levels = image_ci.mipLevels,
        .layers = image_ci.arrayLayers,
        .usage = image_ci.usage,
        .flags = image_ci.flags,
    };
    for (MsaaScratchImage& scratch : msaa_scratch_images) {
        if (scratch.key != key || !scheduler.IsFree(scratch.tick)) {
            continue;
        }
        scratch.tick = (std::numeric_limits<u64>::max)();
        scratch.unused_frames = 0;
        return *scratch.image;
    }
    MsaaScratchImage scratch{
        .key = key,
        .image = memory_allocator.CreateImage(image_ci),
        .tick = (std::numeric_limits<u64>::max)(),
        .unused_frames = 0,
    };
    const VkImage handle = *scratch.image;
    msaa_scratch_images.push_back(std::move(scratch));
    return handle;
}

void TextureCacheRuntime::ReleaseMsaaScratchImage(VkImage image) {
    for (MsaaScratchImage& scratch : msaa_scratch_images) {
        if (*scratch.image == image) {
            scratch.tick = scheduler.CurrentTick();
            return;
        }
    }
}

bool TextureCacheRuntime::TakesAstcTranscodeRoute(const ImageInfo& info, bool& bc3) {
    if (!IsPixelFormatASTC(info.format) || device.IsOptimalAstcSupported() ||
        IsHugeAstcArray(device, info) ||
        Settings::values.accelerate_astc.GetValue() != Settings::AstcDecodeMode::Gpu ||
        Settings::values.astc_recompression.GetValue() == Settings::AstcRecompression::Uncompressed) {
        return false;
    }
    namespace BackStats = VideoCommon::BackStats;
    if (info.type != ImageType::e2D || info.size.depth != 1) {
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Upload, VideoCommon::BackStatsSelection::Level::Full)) { // the full upload path line (3.38)
            BackStats::Add(BackStats::shared.astc_route_refused[0], 1);
        }
        return false;
    }
    // The image's own format, from the call that creates it: the route encodes exactly that one, and
    // a setting changed since the runtime was built leaves the image off the route.
    const VkFormat format = MaxwellToVK::SurfaceFormat(device, FormatType::Optimal, false, info.format).format;
    const bool is_bc3 = format == VK_FORMAT_BC3_UNORM_BLOCK || format == VK_FORMAT_BC3_SRGB_BLOCK;
    const bool is_bc1 = format == VK_FORMAT_BC1_RGBA_UNORM_BLOCK || format == VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
    if (!bc_encoder_pass || (is_bc3 ? !astc_transcode_bc3 : !is_bc1 || astc_transcode_bc3)) {
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Upload, VideoCommon::BackStatsSelection::Level::Full)) {
            BackStats::Add(BackStats::shared.astc_route_refused[1], 1);
        }
        return false;
    }
    bc3 = is_bc3;
    return true;
}

std::optional<TextureCacheRuntime::AstcTranscodeTemporary>
TextureCacheRuntime::CreateAstcTranscodeTemporary(u32 width, u32 height, u32 levels, u32 layers) {
    // Storage only: the decoder writes it, the encoder reads it; no conversion of gamma on the way
    // (the BC image's sRGB views read the same bytes the CPU path would have produced).
    const VkImageCreateInfo image_ci{
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = {width, height, 1},
        .mipLevels = levels,
        .arrayLayers = layers,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_STORAGE_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    vk::Image image = memory_allocator.TryCreateDedicatedImage(image_ci);
    if (!image) {
        return std::nullopt;
    }
    const u64 bytes = device.GetLogical().GetImageMemoryRequirements(*image).size;
    AstcTranscodeTemporary temporary{
        .image = std::move(image),
        .views = {},
        .width = width,
        .height = height,
        .levels = levels,
        .layers = layers,
        .bytes = bytes,
        .tick = 0,
        .unused_frames = 0,
    };
    temporary.views.reserve(levels);
    for (u32 level = 0; level < levels; ++level) {
        temporary.views.push_back(MakeStorageView(device.GetLogical(), level, *temporary.image,
                                                  VK_FORMAT_R8G8B8A8_UNORM));
    }
    astc_temporary_in_flight_bytes += temporary.bytes;
    return temporary;
}

void TextureCacheRuntime::NoteAstcTemporaryBytes() const {
    namespace BackStats = VideoCommon::BackStats;
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Upload, VideoCommon::BackStatsSelection::Level::Full)) {
        BackStats::Max(BackStats::shared.astc_temporary_in_flight_peak, astc_temporary_in_flight_bytes);
        BackStats::Max(BackStats::shared.astc_temporary_free_peak, astc_temporary_free_bytes);
    }
}

bool TextureCacheRuntime::ReserveAstcTranscode(const Image& image) {
    if (!image.UsesAstcTranscode()) {
        return true;
    }
    if (reserved_transcode) {
        LOG_ERROR(Render_Vulkan, "ASTC transcode: a temporary is still reserved for another upload");
        ASSERT_MSG(false, "ASTC transcode reservation left over");
        CheckAstcTranscodeConsumed();
    }
    const ImageInfo& info = image.info;
    const u32 width = info.size.width;
    const u32 height = info.size.height;
    const u32 levels = static_cast<u32>(info.resources.levels);
    const u32 layers = static_cast<u32>(info.resources.layers);
    // Item 4: the encoder packs the levels tightly in order; the image was sized by
    // converted_size_bytes. A difference would make a short buffer: this upload goes the CPU's way.
    const u64 total = VideoCommon::BcTranscode::TotalBytes(width, height, layers, levels, image.AstcTranscodeBc3());
    if (total != image.converted_size_bytes) {
        static u32 logged{};
        if (logged++ < 16) {
            LOG_ERROR(Render_Vulkan,
                      "ASTC transcode of image {:#x} ({}x{}, {} levels, {} layers): {} BC bytes against a "
                      "converted size of {}; decoded on the CPU",
                      image.gpu_addr, width, height, levels, layers, total, image.converted_size_bytes);
        }
        return false;
    }
    // Item 7: a free temporary of the same shape first (zortos 6d4c595: creating one cost 263 us
    // there). The GPU is done with it; the decode transitions it from UNDEFINED.
    const bool gc_v2 = GcV2Enabled();
    static constexpr u64 GC_V2_MAX_FREE_TRANSCODE_BYTES = 128ULL << 20;
    static constexpr u64 GC_V2_MAX_IN_FLIGHT_TRANSCODE_BYTES = 192ULL << 20;
    const auto ReclaimRetiredTranscodes = [this]() {
        std::erase_if(retiring_transcodes, [this](AstcTranscodeTemporary& t) {
            if (!scheduler.IsFree(t.tick)) {
                return false;
            }
            astc_temporary_in_flight_bytes -= t.bytes;
            if (astc_temporary_free_bytes + t.bytes <= GC_V2_MAX_FREE_TRANSCODE_BYTES) {
                astc_temporary_free_bytes += t.bytes;
                t.unused_frames = 0;
                free_transcodes.push_back(std::move(t));
            }
            return true;
        });
    };
    if (gc_v2 && !retiring_transcodes.empty()) {
        ReclaimRetiredTranscodes();
    }
    std::optional<AstcTranscodeTemporary> temporary;
    auto find_reusable = [&]() {
        return std::ranges::find_if(free_transcodes, [&](const AstcTranscodeTemporary& t) {
            return t.width == width && t.height == height && t.levels == levels && t.layers == layers;
        });
    };
    auto reusable = find_reusable();
    if (gc_v2 && reusable == free_transcodes.end() &&
        astc_temporary_in_flight_bytes >= GC_V2_MAX_IN_FLIGHT_TRANSCODE_BYTES &&
        !retiring_transcodes.empty()) {
        if (unflushed_astc_transcodes > 0) {
            const VideoCommon::LotCensus::SubmitScope census_site{
                VideoCommon::LotCensus::SubmitSite::AstcTexture};
            scheduler.Flush();
            unflushed_astc_transcodes = 0;
            unflushed_astc_transcode_bytes = 0;
        }
        // Reclaim at least the older half of in-flight temporaries in one wait so loading-screen
        // bursts reuse ~10 temporaries instead of allocating gigabytes in a single frame.
        const u64 target_tick = retiring_transcodes[retiring_transcodes.size() / 2].tick;
        scheduler.Wait(target_tick);
        ReclaimRetiredTranscodes();
        reusable = find_reusable();
    }
    if (reusable != free_transcodes.end()) {
        temporary = std::move(*reusable);
        free_transcodes.erase(reusable);
        astc_temporary_free_bytes -= temporary->bytes;
        astc_temporary_in_flight_bytes += temporary->bytes;
        temporary->unused_frames = 0;
    } else {
        if (gc_v2 && astc_temporary_free_bytes >= GC_V2_MAX_FREE_TRANSCODE_BYTES &&
            !free_transcodes.empty()) {
            free_transcodes.clear();
            astc_temporary_free_bytes = 0;
        }
        temporary = CreateAstcTranscodeTemporary(width, height, levels, layers);
        if (!temporary && !free_transcodes.empty()) {
            // Item 5: the free ones go back to the driver and the creation is tried once more.
            free_transcodes.clear();
            astc_temporary_free_bytes = 0;
            temporary = CreateAstcTranscodeTemporary(width, height, levels, layers);
        }
    }
    if (!temporary) {
        // Item 5: always counted and logged (limited), with the statistics off too.
        const u64 failures = VideoCommon::BackStats::shared.astc_transcode_allocation_failures.fetch_add(
                                 1, std::memory_order_relaxed) + 1;
        if (failures <= 16 || std::has_single_bit(failures)) {
            LOG_ERROR(Render_Vulkan,
                      "No memory for the ASTC transcode temporary of image {:#x} ({}x{}, {} levels, {} layers): "
                      "this upload decodes on the CPU, the next one tries the GPU again ({} failures so far)",
                      image.gpu_addr, width, height, levels, layers, failures);
        }
        return false;
    }
    reserved_transcode = std::move(temporary);
    reserved_transcode_owner = &image;
    NoteAstcTemporaryBytes();
    return true;
}

void TextureCacheRuntime::CheckAstcTranscodeConsumed() {
    if (!reserved_transcode) {
        return;
    }
    LOG_ERROR(Render_Vulkan, "ASTC transcode: a reserved temporary was not consumed by its upload");
    ASSERT_MSG(false, "ASTC transcode reservation not consumed");
    // The GPU never saw it: it goes at once.
    astc_temporary_in_flight_bytes -= reserved_transcode->bytes;
    reserved_transcode.reset();
    reserved_transcode_owner = nullptr;
}

void TextureCacheRuntime::TranscodeAstcToBc(Image& image, const StagingBufferRef& map,
                                            std::span<const VideoCommon::SwizzleParameters> swizzles) {
    if (!reserved_transcode || reserved_transcode_owner != &image || !astc_decoder_pass) {
        LOG_ERROR(Render_Vulkan, "ASTC transcode of image {:#x} without its reserved temporary",
                  image.gpu_addr);
        ASSERT_MSG(false, "ASTC transcode without a reservation");
        CheckAstcTranscodeConsumed();
        // The staging buffer holds guest bytes, not converted ones: nothing can be uploaded from it.
        // The image is marked for another upload and left as it is until then.
        image.flags |= VideoCommon::ImageFlagBits::CpuModified;
        TransitionImageLayout(image);
        return;
    }
    AstcTranscodeTemporary temporary = std::move(*reserved_transcode);
    reserved_transcode.reset();
    reserved_transcode_owner = nullptr;

    namespace BcTranscode = VideoCommon::BcTranscode;
    const ImageInfo& info = image.info;
    const bool bc3 = image.AstcTranscodeBc3();
    const u32 width = temporary.width;
    const u32 height = temporary.height;
    const u32 levels = temporary.levels;
    const u32 layers = temporary.layers;

    // Item 3: decode into the temporary. Its previous content does not matter: from UNDEFINED.
    astc_decoder_pass->AssembleInto(
        info, image.guest_size_bytes,
        ASTCDecoderPass::Target{
            .image = *temporary.image,
            .aspect_mask = VK_IMAGE_ASPECT_COLOR_BIT,
            .initialized = false,
            .level_view = [&temporary](s32 level) { return *temporary.views[static_cast<size_t>(level)]; },
        },
        map, swizzles);

    // Item 4: encode every level into one device-local buffer, levels in order, then copy it into
    // the BC image. AssembleInto ended in a barrier that makes the decode visible to compute.
    const u64 total = BcTranscode::TotalBytes(width, height, layers, levels, bc3);
    const StagingBufferRef blocks = staging_buffer_pool.Request(total, MemoryUsage::DeviceLocal);
    boost::container::small_vector<VideoCommon::BufferImageCopy, 16> copies;
    for (u32 level = 0; level < levels; ++level) {
        const u32 level_width = BcTranscode::LevelExtent(width, level);
        const u32 level_height = BcTranscode::LevelExtent(height, level);
        const u64 offset = BcTranscode::LevelOffset(width, height, layers, level, bc3);
        bc_encoder_pass->Encode(*temporary.views[level], level_width, level_height, layers, bc3,
                                blocks.buffer, blocks.offset, total, offset);
        copies.push_back(VideoCommon::BufferImageCopy{
            .buffer_offset = static_cast<size_t>(offset),
            .buffer_size = static_cast<size_t>(BcTranscode::LevelBytes(level_width, level_height, layers, bc3)),
            .buffer_row_length = Common::AlignUp(level_width, 4U),
            .buffer_image_height = Common::AlignUp(level_height, 4U),
            .image_subresource{
                .base_level = static_cast<s32>(level),
                .base_layer = 0,
                .num_layers = static_cast<s32>(layers),
            },
            .image_offset{0, 0, 0},
            .image_extent{level_width, level_height, 1},
        });
    }
    scheduler.Record([](vk::CommandBuffer cmdbuf) {
        const VkMemoryBarrier barrier{
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        };
        cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                               barrier);
    });
    // The copy into the BC image, with its barriers to every later read, as any upload.
    image.UploadMemory(blocks.buffer, blocks.offset, copies);

    // Item 6: the temporary leaves when the tick of the copy is free, taken after it was recorded.
    temporary.tick = scheduler.CurrentTick();
    retiring_transcodes.push_back(std::move(temporary));

    namespace BackStats = VideoCommon::BackStats;
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Upload, VideoCommon::BackStatsSelection::Level::Full)) {
        BackStats::Add(BackStats::shared.astc_gpu_transcodes, 1);
        BackStats::Add(BackStats::shared.astc_gpu_transcode_bytes, image.guest_size_bytes);
    }
    // Batch ASTC transcode submits (8 textures or 16 MiB scratch) instead of flushing per texture.
    unflushed_astc_transcodes += 1;
    unflushed_astc_transcode_bytes += retiring_transcodes.back().bytes;
    if (unflushed_astc_transcodes >= 8 || unflushed_astc_transcode_bytes >= (16ULL << 20)) {
        const VideoCommon::LotCensus::SubmitScope census_site{VideoCommon::LotCensus::SubmitSite::AstcTexture}; // EDEN_LOT_CENSUS (SB1)
        scheduler.Flush();
        unflushed_astc_transcodes = 0;
        unflushed_astc_transcode_bytes = 0;
    }
}

vk::Image TextureCacheRuntime::AcquireOrCreateImage(const VideoCommon::ImageInfo& info,
                                                    std::span<const VkFormat> format_views,
                                                    PooledImageKey& out_key, u64& out_bytes,
                                                    std::optional<VkFormat> format_override) {
    out_bytes = 0;
    if (info.type == ImageType::Buffer) {
        return vk::Image{};
    }
    VkImageCreateInfo image_ci = MakeImageCreateInfo(device, info, format_override);
    const VkImageFormatListCreateInfo image_format_list = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO,
        .pNext = nullptr,
        .viewFormatCount = static_cast<u32>(format_views.size()),
        .pViewFormats = format_views.data(),
    };
    u64 vf_hash = 0;
    if (format_views.size() > 1) {
        image_ci.flags |=
            VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT;

        const bool has_storage_compatible_view =
            std::any_of(format_views.begin(), format_views.end(), [this](VkFormat view_format) {
                return device.IsFormatSupported(view_format, VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT,
                                                FormatType::Optimal);
            });
        if (has_storage_compatible_view) {
            image_ci.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
        }

        if (device.IsKhrImageFormatListSupported()) {
            image_ci.pNext = &image_format_list;
            vf_hash = HashViewFormats(format_views);
        }
    }
    out_key = PooledImageKey{
        .flags = image_ci.flags,
        .image_type = image_ci.imageType,
        .format = image_ci.format,
        .width = image_ci.extent.width,
        .height = image_ci.extent.height,
        .depth = image_ci.extent.depth,
        .mip_levels = image_ci.mipLevels,
        .array_layers = image_ci.arrayLayers,
        .samples = image_ci.samples,
        .tiling = image_ci.tiling,
        .usage = image_ci.usage,
        .view_formats_hash = vf_hash,
    };

    const bool pool_on = ImagePoolEnabled();
    if (pool_on) {
        std::scoped_lock lk{image_pool_mutex};
        if (const auto it = free_image_pool.find(out_key);
            it != free_image_pool.end() && !it->second.empty()) {
            PooledImageEntry entry = std::move(it->second.back());
            it->second.pop_back();
            image_pool_free_bytes -= entry.bytes;
            proven_image_shapes.insert(out_key);
            ++image_pool_hits;
            out_bytes = entry.bytes;
            return std::move(entry.image);
        }
        // Mid-frame reuse: check if a retiring image of the exact shape is already GPU-free.
        for (size_t i = 0; i < retiring_image_pool.size(); ++i) {
            auto& entry = retiring_image_pool[i];
            if (entry.key == out_key && scheduler.IsFree(entry.tick)) {
                vk::Image recycled = std::move(entry.image);
                out_bytes = entry.bytes;
                image_pool_retiring_bytes -= entry.bytes;
                retiring_image_pool[i] = std::move(retiring_image_pool.back());
                retiring_image_pool.pop_back();
                proven_image_shapes.insert(out_key);
                ++image_pool_hits;
                return recycled;
            }
        }
        ++image_pool_misses;
    }

    vk::Image created;
    const bool use_dedicated =
        GcV2Enabled() && EstimateVkImageBytes(image_ci) >= GC_V2_DEDICATED_IMAGE_THRESHOLD_BYTES;
    if (use_dedicated) {
        created = memory_allocator.TryCreateDedicatedImage(image_ci);
        if (!created && pool_on) {
            FlushImagePool();
            created = memory_allocator.TryCreateDedicatedImage(image_ci);
        }
    }
    if (!created) {
        try {
            created = memory_allocator.CreateImage(image_ci);
        } catch (const vk::Exception& e) {
            if (pool_on && (e.GetResult() == VK_ERROR_OUT_OF_DEVICE_MEMORY ||
                            e.GetResult() == VK_ERROR_OUT_OF_HOST_MEMORY)) {
                FlushImagePool();
                created = memory_allocator.CreateImage(image_ci);
            } else {
                throw;
            }
        }
    }
    if (pool_on && created) {
        const u64 req_bytes = device.GetLogical().GetImageMemoryRequirements(*created).size;
        if (req_bytes >= MIN_POOLED_IMAGE_BYTES) {
            out_bytes = req_bytes;
        }
    }
    return created;
}

void TextureCacheRuntime::ReturnPooledImage(const PooledImageKey& key, vk::Image&& image,
                                            u64 bytes) {
    if (!image) {
        return;
    }
    if (!ImagePoolEnabled() || bytes < MIN_POOLED_IMAGE_BYTES ||
        (GcV2Enabled() && image_pool_under_pressure.load(std::memory_order_relaxed))) {
        FreeImageAsync(std::move(image), bytes);
        return;
    }
    {
        std::scoped_lock lk{image_pool_mutex};
        const u64 cap = ImagePoolCapBytes(GetDeviceLocalMemory());
        if (image_pool_free_bytes + image_pool_retiring_bytes + bytes <= cap) {
            image_pool_retiring_bytes += bytes;
            retiring_image_pool.push_back(PooledImageEntry{
                .key = key,
                .image = std::move(image),
                .bytes = bytes,
                .tick = scheduler.CurrentTick(),
                .unused_frames = 0,
            });
            return;
        }
        ++image_pool_evicts;
    }
    FreeImageAsync(std::move(image), bytes);
}

u64 TextureCacheRuntime::FlushImagePool() {
    std::vector<vk::Image> to_destroy;
    u64 freed_bytes = 0;
    {
        std::scoped_lock lk{image_pool_mutex};
        if (free_image_pool.empty()) {
            return 0;
        }
        freed_bytes = image_pool_free_bytes;
        for (auto& [key, list] : free_image_pool) {
            for (auto& entry : list) {
                ++image_pool_evicts;
                to_destroy.push_back(std::move(entry.image));
            }
        }
        free_image_pool.clear();
        image_pool_free_bytes = 0;
    }
    return freed_bytes;
}

void TextureCacheRuntime::TickFrame() {
    static constexpr u32 MAX_UNUSED_SCRATCH_FRAMES = 60;
    // Inventory 7.11.12, items 6 and 7: free transcode temporaries unused for 60 frames are
    // destroyed; then those whose copy the GPU has finished join the free list while it stays
    // within 256 MiB (zortos 6d4c595's numbers, a starting point to measure), and are destroyed
    // otherwise. Their views go with them; the buffer and descriptors are recycled by their owners.
    static constexpr u64 MAX_FREE_TRANSCODE_BYTES = 256ULL << 20;
    const u64 max_free_transcode_bytes = GcV2Enabled() ? (128ULL << 20) : MAX_FREE_TRANSCODE_BYTES;
    std::erase_if(free_transcodes, [this](AstcTranscodeTemporary& temporary) {
        if (++temporary.unused_frames <= MAX_UNUSED_SCRATCH_FRAMES) {
            return false;
        }
        astc_temporary_free_bytes -= temporary.bytes;
        return true;
    });
    std::erase_if(retiring_transcodes, [this, max_free_transcode_bytes](AstcTranscodeTemporary& temporary) {
        if (!scheduler.IsFree(temporary.tick)) {
            return false;
        }
        astc_temporary_in_flight_bytes -= temporary.bytes;
        if (astc_temporary_free_bytes + temporary.bytes <= max_free_transcode_bytes) {
            astc_temporary_free_bytes += temporary.bytes;
            temporary.unused_frames = 0;
            free_transcodes.push_back(std::move(temporary));
        }
        return true;
    });
    NoteAstcTemporaryBytes();
    std::erase_if(msaa_scratch_images, [this](MsaaScratchImage& scratch) {
        if (!scheduler.IsFree(scratch.tick)) {
            scratch.unused_frames = 0;
            return false;
        }
        return ++scratch.unused_frames > MAX_UNUSED_SCRATCH_FRAMES;
    });
    std::erase_if(pending_resolve_shadows, [this](const auto& pending) {
        return scheduler.IsFree(pending.first);
    });
    std::erase_if(pending_byte_addressed_shadows, [this](const PendingByteAddressedShadow& pending) {
        return scheduler.IsFree(pending.tick);
    });
    if (ImagePoolEnabled()) {
        std::vector<std::pair<vk::Image, u64>> to_destroy;
        bool log_stats = false;
        u64 hits_snap = 0;
        u64 misses_snap = 0;
        u64 evicts_snap = 0;
        u64 free_snap = 0;
        u64 retiring_snap = 0;
        {
            std::scoped_lock lk{image_pool_mutex};
            // Promote GPU-finished retiring images into the reusable free pool.
            const u64 cap = ImagePoolCapBytes(GetDeviceLocalMemory());
            size_t write_idx = 0;
            for (size_t i = 0; i < retiring_image_pool.size(); ++i) {
                auto& entry = retiring_image_pool[i];
                if (scheduler.IsFree(entry.tick)) {
                    image_pool_retiring_bytes -= entry.bytes;
                    if (image_pool_free_bytes + entry.bytes <= cap) {
                        image_pool_free_bytes += entry.bytes;
                        entry.unused_frames = 0;
                        const PooledImageKey key = entry.key;
                        free_image_pool[key].push_back(std::move(entry));
                    } else {
                        ++image_pool_evicts;
                        to_destroy.emplace_back(std::move(entry.image), entry.bytes);
                    }
                } else {
                    if (write_idx != i) {
                        retiring_image_pool[write_idx] = std::move(entry);
                    }
                    ++write_idx;
                }
            }
            retiring_image_pool.resize(write_idx);

            // Age out stale free images (proven shapes stay warm up to 1800 frames, or 300 in GC V2).
            const bool gc_v2 = GcV2Enabled();
            const u64 pressure_pct = gc_v2 ? 70ULL : 85ULL;
            const bool vram_high = CanReportMemoryUsage() &&
                                   GetDeviceMemoryUsage() * 100 > GetDeviceLocalMemory() * pressure_pct;
            image_pool_under_pressure.store(vram_high, std::memory_order_relaxed);
            const bool evict_now = vram_high && (gc_v2 || image_pool_free_bytes > (32ULL << 20));
            const u32 proven_ttl = gc_v2 ? GC_V2_PROVEN_IMAGE_POOL_TTL : PROVEN_IMAGE_POOL_TTL;
            const u32 unproven_ttl = gc_v2 ? GC_V2_UNPROVEN_IMAGE_POOL_TTL : UNPROVEN_IMAGE_POOL_TTL;
            for (auto it = free_image_pool.begin(); it != free_image_pool.end();) {
                const u32 ttl = proven_image_shapes.contains(it->first) ? proven_ttl : unproven_ttl;
                auto& list = it->second;
                size_t keep = 0;
                for (size_t i = 0; i < list.size(); ++i) {
                    if (evict_now || ++list[i].unused_frames > ttl) {
                        image_pool_free_bytes -= list[i].bytes;
                        ++image_pool_evicts;
                        to_destroy.emplace_back(std::move(list[i].image), list[i].bytes);
                    } else {
                        if (keep != i) {
                            list[keep] = std::move(list[i]);
                        }
                        ++keep;
                    }
                }
                list.resize(keep);
                if (list.empty()) {
                    it = free_image_pool.erase(it);
                } else {
                    ++it;
                }
            }
            // The [ImagePool] line is a periodic counter line: only with the statistics on (a default log has none).
            if (++image_pool_frame_counter % 600 == 0 && (image_pool_hits + image_pool_misses) > 0 &&
                VideoCommon::BackStats::Enabled()) {
                log_stats = true;
                hits_snap = image_pool_hits;
                misses_snap = image_pool_misses;
                evicts_snap = image_pool_evicts;
                free_snap = image_pool_free_bytes;
                retiring_snap = image_pool_retiring_bytes;
            }
        }
        // Destroy evicted VkImages asynchronously outside the mutex.
        for (auto& [img, bytes] : to_destroy) {
            FreeImageAsync(std::move(img), bytes);
        }
        to_destroy.clear();
        if (log_stats) {
            const u64 total = hits_snap + misses_snap;
            LOG_INFO(Render_Vulkan,
                     "[ImagePool] hits={} misses={} ({:.1f}%) free={:.1f} MiB retiring={:.1f} MiB evicts={}",
                     hits_snap, misses_snap, 100.0 * static_cast<double>(hits_snap) / static_cast<double>(total),
                     static_cast<double>(free_snap) / (1024.0 * 1024.0),
                     static_cast<double>(retiring_snap) / (1024.0 * 1024.0), evicts_snap);
        }
    }
    namespace BackStats = VideoCommon::BackStats;
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Full)) { // item (12) of the full P8 line (3.38)
        // Statistics (docs/perf-ledger.md 6.2, docs/gpu-contract-inventory.md 7.10.19): what the allocator holds,
        // read once per report interval (the report advances the interval), not per frame. The report prints the
        // reading taken at the first frame of the interval it closes.
        const u64 interval = BackStats::shared.image_upload_interval.load(std::memory_order_relaxed);
        if (interval != allocator_stats_interval) {
            allocator_stats_interval = interval;
            const MemoryAllocator::BlockStatistics statistics = memory_allocator.GetBlockStatistics();
            BackStats::shared.allocator_reserved.store(statistics.reserved, std::memory_order_relaxed);
            BackStats::shared.allocator_allocated.store(statistics.allocated, std::memory_order_relaxed);
            BackStats::shared.allocator_device_local_reserved.store(statistics.device_local_reserved,
                                                                   std::memory_order_relaxed);
            BackStats::shared.allocator_device_local_allocated.store(statistics.device_local_allocated,
                                                                    std::memory_order_relaxed);
        }
    }
}

Image::Image(TextureCacheRuntime& runtime_, const ImageInfo& info_, GPUVAddr gpu_addr_,
             VAddr cpu_addr_)
    : VideoCommon::ImageBase(info_, gpu_addr_, cpu_addr_), scheduler{&runtime_.scheduler},
      runtime{&runtime_}, aspect_mask(ImageAspectMask(info.format)) {
    const bool huge_astc = IsHugeAstcArray(runtime->device, info);
    const bool huge_color = !huge_astc && IsHugeColorArray(runtime->device, info);
    if (huge_astc) {
        const ImageInfo host =
            TrimmedHostInfo(runtime->device, runtime->GetDeviceLocalMemory(), info, host_level_offset);
        const VkFormat override_format = VideoCore::Surface::IsPixelFormatSRGB(info.format)
                                             ? VK_FORMAT_A8B8G8R8_SRGB_PACK32
                                             : VK_FORMAT_A8B8G8R8_UNORM_PACK32;
        original_image = MakeImage(runtime->device, runtime->memory_allocator, host,
                                   HugeAstcViewFormats, override_format);
    } else if (huge_color) {
        const ImageInfo host =
            TrimmedHostInfo(runtime->device, runtime->GetDeviceLocalMemory(), info, host_level_offset);
        original_image = MakeImage(runtime->device, runtime->memory_allocator, host,
                                   runtime->ViewFormats(info.format));
    } else {
        original_image = runtime->AcquireOrCreateImage(info, runtime->ViewFormats(info.format),
                                                       original_pool_key, original_pool_bytes);
    }
    if (huge_astc) {
        flags |= VideoCommon::ImageFlagBits::AcceleratedUpload;
        flags |= VideoCommon::ImageFlagBits::Converted;
        flags |= VideoCommon::ImageFlagBits::CostlyLoad;
    } else if (huge_color) {
        flags |= VideoCommon::ImageFlagBits::CostlyLoad;
    } else if (IsPixelFormatASTC(info.format) && !runtime->device.IsOptimalAstcSupported()) {
        switch (Settings::values.accelerate_astc.GetValue()) {
        case Settings::AstcDecodeMode::Gpu:
            if (WillUseAcceleratedAstcDecode(runtime->device, info)) {
                flags |= VideoCommon::ImageFlagBits::AcceleratedUpload;
            } else if (runtime->TakesAstcTranscodeRoute(info, astc_transcode_bc3)) {
                // Inventory 7.11.12, item 1: the upload reads the guest bytes as they are and the GPU
                // decodes and re-compresses them; the image keeps its BC format and no storage view.
                astc_transcode = true;
                flags |= VideoCommon::ImageFlagBits::AcceleratedUpload;
            }
            break;
        case Settings::AstcDecodeMode::CpuAsynchronous:
            flags |= VideoCommon::ImageFlagBits::AsynchronousDecode;
            break;
        default:
            break;
        }
        flags |= VideoCommon::ImageFlagBits::Converted;
        flags |= VideoCommon::ImageFlagBits::CostlyLoad;
    }
    if (IsPixelFormatBCn(info.format) && !runtime->device.IsOptimalBcnSupported()) {
        flags |= VideoCommon::ImageFlagBits::Converted;
        flags |= VideoCommon::ImageFlagBits::CostlyLoad;
    }
    if (runtime->device.HasDebuggingToolAttached()) {
        original_image.SetObjectNameEXT(VideoCommon::Name(*this).c_str());
    }
    current_image = &Image::original_image;
    const s32 host_levels = (std::max)(info.resources.levels - static_cast<s32>(host_level_offset), 1);
    storage_image_views.resize(host_levels);
    if (WillUseAcceleratedAstcDecode(runtime->device, info)) {
        const auto& device = runtime->device.GetLogical();
        const VkFormat storage_format = VK_FORMAT_A8B8G8R8_UNORM_PACK32;
        for (s32 level = 0; level < host_levels; ++level) {
            storage_image_views[level] =
                MakeStorageView(device, level, *original_image, storage_format);
        }
    }
}

Image::Image(const VideoCommon::NullImageParams& params) : VideoCommon::ImageBase{params} {}

Image::~Image() {
    if (ENABLE_MSAA_RESOLVE_CONSUME && runtime != nullptr) {
        if (original_image) {
            runtime->EraseResolveShadow(*original_image);
        }
        if (scaled_image) {
            runtime->EraseResolveShadow(*scaled_image);
        }
    }
    if (runtime != nullptr) {
        // Destroy views and framebuffers before returning the VkImage handles to the pool.
        scale_framebuffer.reset();
        normal_framebuffer.reset();
        scale_view.reset();
        normal_view.reset();
        storage_layer_views.clear();
        storage_image_views.clear();
        if (original_image) {
            if (original_pool_bytes != 0) {
                runtime->ReturnPooledImage(original_pool_key, std::move(original_image),
                                           original_pool_bytes);
            } else {
                runtime->FreeImageAsync(std::move(original_image),
                                        VideoCommon::HostAccountedImageSize(*this));
            }
        }
        if (scaled_image) {
            if (scaled_pool_bytes != 0) {
                runtime->ReturnPooledImage(scaled_pool_key, std::move(scaled_image),
                                           scaled_pool_bytes);
            } else {
                runtime->FreeImageAsync(std::move(scaled_image), guest_size_bytes);
            }
        }
    }
}

void Image::AllocateComputeUnswizzleBuffer(u32 max_slices) {
    using VideoCore::Surface::BytesPerBlock;

    const u32 block_bytes  = BytesPerBlock(info.format); // 8 for BC1, 16 for BC6H
    const u32 block_width  = 4;
    const u32 block_height = 4;

    // BCn is 4x4x1 blocks
    const u32 blocks_x = (info.size.width  + block_width  - 1) / block_width;
    const u32 blocks_y = (info.size.height + block_height - 1) / block_height;
    const u32 blocks_z = (std::min)(max_slices, info.size.depth);

    const u64 block_count =
        static_cast<u64>(blocks_x) *
        static_cast<u64>(blocks_y) *
        static_cast<u64>(blocks_z);

    const VkDeviceSize required_size = block_count * block_bytes;
    if (has_compute_unswizzle_buffer && required_size <= compute_unswizzle_buffer_size) {
        return;
    }

    compute_unswizzle_buffer_size = required_size;

    VkBufferCreateInfo ci{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .size = compute_unswizzle_buffer_size,
        .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                 VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
    };

    compute_unswizzle_buffer =
        runtime->memory_allocator.CreateBuffer(ci, MemoryUsage::DeviceLocal);

    has_compute_unswizzle_buffer = true;
}

void Image::UploadMemory(VkBuffer buffer, VkDeviceSize offset,
                         std::span<const VideoCommon::BufferImageCopy> copies) {
    // TODO: Move this to another API
    if (ENABLE_MSAA_RESOLVE_CONSUME && runtime != nullptr) {
        runtime->InvalidateResolveShadow(Handle());
    }
    const bool is_rescaled = True(flags & ImageFlagBits::Rescaled);
    if (is_rescaled) {
        ScaleDown(true);
    }

    const bool msaa_upload_is_depth = (aspect_mask & VK_IMAGE_ASPECT_DEPTH_BIT) != 0;
    const bool wants_msaa_upload = info.num_samples > 1
        && ((aspect_mask & VK_IMAGE_ASPECT_COLOR_BIT) != 0 || msaa_upload_is_depth);

    if (wants_msaa_upload) {
        const bool msaa_upload_copies_stencil =
            msaa_upload_is_depth && (aspect_mask & VK_IMAGE_ASPECT_STENCIL_BIT) != 0 &&
            runtime->device.IsExtShaderStencilExportSupported();
        VkImageAspectFlags upload_aspect_mask = aspect_mask;
        if (msaa_upload_is_depth) {
            upload_aspect_mask = VK_IMAGE_ASPECT_DEPTH_BIT;
            if (msaa_upload_copies_stencil) {
                upload_aspect_mask |= VK_IMAGE_ASPECT_STENCIL_BIT;
            }
        }
        const VkImageCreateInfo image_ci = MakeMsaaScratchImageCreateInfo(
            runtime->device, info, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        const VkImage temp_vk_image = runtime->AcquireMsaaScratchImage(image_ci);

        scheduler->RequestOutsideRenderPassOperationContext();
        auto vk_copies = TransformBufferImageCopies(copies, offset, upload_aspect_mask);
        const VkBuffer src_buffer = buffer;
        const VkImageAspectFlags vk_aspect_mask = upload_aspect_mask;

        scheduler->Record([src_buffer, temp_vk_image, vk_aspect_mask,
                           vk_copies](vk::CommandBuffer cmdbuf) {
            CopyBufferToImage(cmdbuf, src_buffer, temp_vk_image, vk_aspect_mask, false, vk_copies);
        });

        const auto [samples_x, samples_y] = VideoCommon::SamplesLog2(info.num_samples);
        boost::container::small_vector<VideoCommon::ImageCopy, 16> image_copies;
        image_copies.reserve(copies.size());
        for (const auto& copy : copies) {
            VideoCommon::ImageCopy image_copy{};
            image_copy.src_offset = {0, 0, 0};
            image_copy.dst_offset = {copy.image_offset.x >> samples_x,
                                     copy.image_offset.y >> samples_y, copy.image_offset.z};
            image_copy.src_subresource = copy.image_subresource;
            image_copy.dst_subresource = copy.image_subresource;
            image_copy.extent = {copy.image_extent.width >> samples_x,
                                 copy.image_extent.height >> samples_y, copy.image_extent.depth};
            image_copies.push_back(image_copy);
        }

        if (msaa_upload_is_depth) {
            runtime->blit_image_helper.CopyMSAADepth(runtime->render_pass_cache, Handle(),
                                                     info.format, temp_vk_image, info.format,
                                                     info.num_samples,
                                                     {image_copies.data(), image_copies.size()},
                                                     msaa_upload_copies_stencil, false);
        } else {
            runtime->blit_image_helper.CopyMSAA(runtime->render_pass_cache, Handle(), info.format,
                                                temp_vk_image, info.format, info.num_samples,
                                                {image_copies.data(), image_copies.size()}, false);
        }
        initialized = true;
        runtime->ReleaseMsaaScratchImage(temp_vk_image);

        if (is_rescaled) {
            ScaleUp();
        }
        return;
    }

    if (info.num_samples > 1) {
        if (is_rescaled) {
            ScaleUp();
        }
        return;
    }

    scheduler->RequestOutsideRenderPassOperationContext();
    auto vk_copies = TransformBufferImageCopies(copies, offset, aspect_mask);
    const VkBuffer src_buffer = buffer;
    const VkImage vk_image = *original_image;
    const VkImageAspectFlags vk_aspect_mask = aspect_mask;
    const bool was_initialized = std::exchange(initialized, true);

    scheduler->Record([src_buffer, vk_image, vk_aspect_mask, was_initialized,
                       vk_copies](vk::CommandBuffer cmdbuf) {
        CopyBufferToImage(cmdbuf, src_buffer, vk_image, vk_aspect_mask, was_initialized, vk_copies);
    });

    if (is_rescaled) {
        ScaleUp();
    }
}

void Image::UploadMemory(const StagingBufferRef& map, std::span<const BufferImageCopy> copies) {
    UploadMemory(map.buffer, map.offset, copies);
}

void Image::DownloadMemory(VkBuffer buffer, size_t offset,
                           std::span<const VideoCommon::BufferImageCopy> copies) {
    std::array buffer_handles{
        buffer,
    };
    std::array buffer_offsets{
        offset,
    };
    DownloadMemory(buffer_handles, buffer_offsets, copies);
}

void Image::DownloadMemory(std::span<VkBuffer> buffers_span, std::span<size_t> offsets_span,
                            std::span<const VideoCommon::BufferImageCopy> copies) {
    if (!original_image) {
        LOG_CRITICAL(Render_Vulkan, "Missing image at download: gpu={:#x}, cpu={:#x}, type={}, format={}, flags={:#x}, size={}, dimensions={}x{}",
                     gpu_addr, cpu_addr, static_cast<u32>(info.type), static_cast<u32>(info.format),
                     static_cast<u32>(flags), unswizzled_size_bytes, info.size.width, info.size.height);
    }
    const bool is_rescaled = True(flags & ImageFlagBits::Rescaled);
    if (is_rescaled) {
        ScaleDown();
    }

    if (info.num_samples > 1) {
        if (runtime->CanDownloadMsaa(info)) {
            const bool msaa_download_is_depth =
                (aspect_mask & VK_IMAGE_ASPECT_DEPTH_BIT) != 0;
            const bool msaa_download_copies_stencil =
                msaa_download_is_depth && (aspect_mask & VK_IMAGE_ASPECT_STENCIL_BIT) != 0 &&
                runtime->device.IsExtShaderStencilExportSupported();
            VkImageUsageFlags scratch_usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            if (msaa_download_is_depth) {
                scratch_usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
            } else {
                scratch_usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
            }
            const VkImageCreateInfo image_ci =
                MakeMsaaScratchImageCreateInfo(runtime->device, info, scratch_usage);
            const VkImage temp_vk_image = runtime->AcquireMsaaScratchImage(image_ci);

            const VkImageAspectFlags temp_aspect_mask = aspect_mask;
            const VkAccessFlags attachment_access =
                msaa_download_is_depth ? (VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                          VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT)
                                       : (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                                          VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
            const VkPipelineStageFlags attachment_stage =
                msaa_download_is_depth ? (VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                          VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT)
                                       : VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;

            scheduler->RequestOutsideRenderPassOperationContext();
            scheduler->Record([temp_vk_image, temp_aspect_mask, attachment_access,
                               attachment_stage](vk::CommandBuffer cmdbuf) {
                const VkImageMemoryBarrier init_barrier{
                    .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                    .pNext = nullptr,
                    .srcAccessMask = 0,
                    .dstAccessMask = attachment_access,
                    .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                    .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                    .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                    .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                    .image = temp_vk_image,
                    .subresourceRange{
                        .aspectMask = temp_aspect_mask,
                        .baseMipLevel = 0,
                        .levelCount = VK_REMAINING_MIP_LEVELS,
                        .baseArrayLayer = 0,
                        .layerCount = VK_REMAINING_ARRAY_LAYERS,
                    },
                };
                cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, attachment_stage, 0,
                                       init_barrier);
            });

            boost::container::small_vector<VideoCommon::ImageCopy, 16> image_copies;
            image_copies.reserve(copies.size());
            for (const auto& copy : copies) {
                VideoCommon::ImageCopy image_copy;
                image_copy.src_offset = copy.image_offset;
                image_copy.dst_offset = copy.image_offset;
                image_copy.src_subresource = copy.image_subresource;
                image_copy.dst_subresource = copy.image_subresource;
                image_copy.extent = copy.image_extent;
                image_copies.push_back(image_copy);
            }

            if (msaa_download_is_depth) {
                runtime->blit_image_helper.CopyMSAADepth(
                    runtime->render_pass_cache, temp_vk_image, info.format, Handle(), info.format,
                    info.num_samples, {image_copies.data(), image_copies.size()},
                    msaa_download_copies_stencil, true);
            } else {
                runtime->blit_image_helper.CopyMSAA(runtime->render_pass_cache, temp_vk_image,
                                                    info.format, Handle(), info.format,
                                                    info.num_samples,
                                                    {image_copies.data(), image_copies.size()},
                                                    true);
            }

            boost::container::small_vector<VkBuffer, 8> buffers_vector{};
            boost::container::small_vector<boost::container::small_vector<VkBufferImageCopy, 16>, 8>
                vk_copies;
            for (size_t index = 0; index < buffers_span.size(); index++) {
                buffers_vector.emplace_back(buffers_span[index]);
                vk_copies.emplace_back(
                    TransformBufferImageCopies(copies, offsets_span[index], aspect_mask));
            }

            scheduler->RequestOutsideRenderPassOperationContext();
            scheduler->Record([buffers = std::move(buffers_vector), image = temp_vk_image,
                               aspect_mask_ = aspect_mask, vk_copies](vk::CommandBuffer cmdbuf) {
                const VkImageMemoryBarrier read_barrier{
                    .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                    .pNext = nullptr,
                    .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                    .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
                    .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
                    .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                    .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                    .image = image,
                    .subresourceRange{
                        .aspectMask = aspect_mask_,
                        .baseMipLevel = 0,
                        .levelCount = VK_REMAINING_MIP_LEVELS,
                        .baseArrayLayer = 0,
                        .layerCount = VK_REMAINING_ARRAY_LAYERS,
                    },
                };
                cmdbuf.PipelineBarrier(vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                       0, read_barrier);

                for (size_t index = 0; index < buffers.size(); index++) {
                    cmdbuf.CopyImageToBuffer(image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffers[index],
                                             vk_copies[index]);
                }

                const VkMemoryBarrier memory_write_barrier{
                    .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                    .pNext = nullptr,
                    .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                    .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                };
                const VkImageMemoryBarrier image_write_barrier{
                    .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                    .pNext = nullptr,
                    .srcAccessMask = 0,
                    .dstAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                    .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                    .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                    .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                    .image = image,
                    .subresourceRange{
                        .aspectMask = aspect_mask_,
                        .baseMipLevel = 0,
                        .levelCount = VK_REMAINING_MIP_LEVELS,
                        .baseArrayLayer = 0,
                        .layerCount = VK_REMAINING_ARRAY_LAYERS,
                    },
                };
                cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, vk::PIPELINE_STAGE_GRAPHICS_COMPUTE,
                                       0, memory_write_barrier, nullptr, image_write_barrier);
            });
            runtime->ReleaseMsaaScratchImage(temp_vk_image);
        }
        if (is_rescaled) {
            ScaleUp(true);
        }
        return;
    } else {
        boost::container::small_vector<VkBuffer, 8> buffers_vector{};
        boost::container::small_vector<boost::container::small_vector<VkBufferImageCopy, 16>, 8>
            vk_copies;
        for (size_t index = 0; index < buffers_span.size(); index++) {
            buffers_vector.emplace_back(buffers_span[index]);
            vk_copies.emplace_back(
                TransformBufferImageCopies(copies, offsets_span[index], aspect_mask));
        }
        scheduler->RequestOutsideRenderPassOperationContext();
        scheduler->Record([buffers = std::move(buffers_vector), image = *original_image,
                           aspect_mask_ = aspect_mask, vk_copies](vk::CommandBuffer cmdbuf) {
            const VkImageMemoryBarrier read_barrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = image,
                .subresourceRange{
                    .aspectMask = aspect_mask_,
                    .baseMipLevel = 0,
                    .levelCount = VK_REMAINING_MIP_LEVELS,
                    .baseArrayLayer = 0,
                    .layerCount = VK_REMAINING_ARRAY_LAYERS,
                },
            };
            cmdbuf.PipelineBarrier(vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                   0, read_barrier);

            for (size_t index = 0; index < buffers.size(); index++) {
                cmdbuf.CopyImageToBuffer(image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffers[index],
                                         vk_copies[index]);
            }

            const VkMemoryBarrier memory_write_barrier{
                .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
            };
            const VkImageMemoryBarrier image_write_barrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = 0,
                .dstAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = image,
                .subresourceRange{
                    .aspectMask = aspect_mask_,
                    .baseMipLevel = 0,
                    .levelCount = VK_REMAINING_MIP_LEVELS,
                    .baseArrayLayer = 0,
                    .layerCount = VK_REMAINING_ARRAY_LAYERS,
                },
            };
            cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, vk::PIPELINE_STAGE_GRAPHICS_COMPUTE,
                                   0, memory_write_barrier, nullptr, image_write_barrier);
        });
    }

    if (is_rescaled) {
        ScaleUp(true);
    }
}

void Image::DownloadMemory(const StagingBufferRef& map, std::span<const BufferImageCopy> copies) {
    std::array buffers{
        map.buffer,
    };
    std::array offsets{
        static_cast<size_t>(map.offset),
    };
    DownloadMemory(buffers, offsets, copies);
}

VkImageView Image::StorageImageView(s32 level) noexcept {
    auto& view = storage_image_views[level];
    if (!view) {
        auto format_info =
            MaxwellToVK::SurfaceFormat(runtime->device, FormatType::Optimal, true, info.format);
        if (WillUseAcceleratedAstcDecode(runtime->device, info)) {
            format_info.format = VK_FORMAT_A8B8G8R8_UNORM_PACK32;
        }
        view = MakeStorageView(runtime->device.GetLogical(), level, *(this->*current_image),
                               format_info.format);
    }
    return *view;
}

VkImageView Image::StorageImageLayerView(s32 level, u32 layer) {
    const u32 layers = static_cast<u32>(info.resources.layers);
    if (storage_layer_views.empty()) {
        storage_layer_views.resize(storage_image_views.size() * layers);
    }
    auto& view = storage_layer_views[static_cast<size_t>(level) * layers + layer];
    if (!view) {
        auto format_info =
            MaxwellToVK::SurfaceFormat(runtime->device, FormatType::Optimal, true, info.format);
        if (WillUseAcceleratedAstcDecode(runtime->device, info)) {
            format_info.format = VK_FORMAT_A8B8G8R8_UNORM_PACK32;
        }
        view = MakeStorageView(runtime->device.GetLogical(), level, *(this->*current_image),
                               format_info.format, layer, 1);
    }
    return *view;
}

bool Image::IsRescaled() const noexcept {
    return True(flags & ImageFlagBits::Rescaled);
}

bool Image::ScaleUp(bool ignore) {
    const auto& resolution = runtime->resolution;
    if (!resolution.active || host_level_offset != 0) {
        return false;
    }
    if (True(flags & ImageFlagBits::Rescaled)) {
        return false;
    }
    ASSERT(info.type != ImageType::Linear);
    flags |= ImageFlagBits::Rescaled;
    has_scaled = true;
    if (!scaled_image) {
        const bool is_2d = info.type == ImageType::e2D;
        const u32 scaled_width = resolution.ScaleUp(info.size.width);
        const u32 scaled_height = is_2d ? resolution.ScaleUp(info.size.height) : info.size.height;
        auto scaled_info = info;
        scaled_info.size.width = scaled_width;
        scaled_info.size.height = scaled_height;
        scaled_image = runtime->AcquireOrCreateImage(scaled_info, runtime->ViewFormats(info.format),
                                                     scaled_pool_key, scaled_pool_bytes);
        ignore = false;
    }
    current_image = &Image::scaled_image;
    if (ignore) {
        return true;
    }
    if (aspect_mask == 0) {
        aspect_mask = ImageAspectMask(info.format);
    }
    if (NeedsScaleHelper()) {
        if (!BlitScaleHelper(true)) {
            current_image = &Image::original_image;
            return false;
        }
    } else {
        BlitScale(*scheduler, *original_image, *scaled_image, info, aspect_mask, resolution);
    }
    return true;
}

bool Image::ScaleDown(bool ignore) {
    const auto& resolution = runtime->resolution;
    if (!resolution.active) {
        return false;
    }
    if (False(flags & ImageFlagBits::Rescaled)) {
        return false;
    }
    ASSERT(info.type != ImageType::Linear);
    flags &= ~ImageFlagBits::Rescaled;
    current_image = &Image::original_image;
    if (ignore) {
        return true;
    }
    if (aspect_mask == 0) {
        aspect_mask = ImageAspectMask(info.format);
    }
    if (NeedsScaleHelper()) {
        if (!BlitScaleHelper(false)) {
            current_image = &Image::scaled_image;
            flags |= ImageFlagBits::Rescaled;
            return false;
        }
    } else {
        BlitScale(*scheduler, *scaled_image, *original_image, info, aspect_mask, resolution, false);
    }
    return true;
}

bool Image::BlitScaleHelper(bool scale_up) {
    using namespace VideoCommon;
    static constexpr auto BLIT_OPERATION = Tegra::Engines::Fermi2D::Operation::SrcCopy;
    const bool is_color{aspect_mask == VK_IMAGE_ASPECT_COLOR_BIT};
    const bool is_bilinear{is_color && !IsPixelFormatInteger(info.format)};
    const auto operation = is_bilinear ? Tegra::Engines::Fermi2D::Filter::Bilinear
                                       : Tegra::Engines::Fermi2D::Filter::Point;

    const bool is_2d = info.type == ImageType::e2D;
    const auto& resolution = runtime->resolution;
    const u32 scaled_width = resolution.ScaleUp(info.size.width);
    const u32 scaled_height = is_2d ? resolution.ScaleUp(info.size.height) : info.size.height;
    std::unique_ptr<ImageView>& blit_view = scale_up ? scale_view : normal_view;
    std::optional<Framebuffer>& blit_framebuffer = scale_up ? scale_framebuffer : normal_framebuffer;
    if (!blit_view) {
        const auto view_info = ImageViewInfo(ImageViewType::e2D, info.format);
        blit_view = std::make_unique<ImageView>(*runtime, view_info, NULL_IMAGE_ID, *this);
    }

    const auto [samples_x, samples_y] = VideoCommon::SamplesLog2(info.num_samples);
    const u32 src_width = (scale_up ? info.size.width : scaled_width) >> samples_x;
    const u32 src_height = (scale_up ? info.size.height : scaled_height) >> samples_y;
    const u32 dst_width = (scale_up ? scaled_width : info.size.width) >> samples_x;
    const u32 dst_height = (scale_up ? scaled_height : info.size.height) >> samples_y;
    const Region2D src_region{
        .start = {0, 0},
        .end = {s32(src_width), s32(src_height)},
    };
    const Region2D dst_region{
        .start = {0, 0},
        .end = {s32(dst_width), s32(dst_height)},
    };
    const VkExtent2D extent{
        .width = (std::max)(scaled_width, info.size.width) >> samples_x,
        .height = (std::max)(scaled_height, info.size.height) >> samples_y,
    };

    auto* view_ptr = blit_view.get();
    if (aspect_mask == VK_IMAGE_ASPECT_COLOR_BIT) {
        if (!blit_framebuffer)
            blit_framebuffer.emplace(*runtime, view_ptr, nullptr, extent, scale_up);
        if (info.num_samples > 1) {
            runtime->blit_image_helper.BlitColorMSAA(&*blit_framebuffer, *blit_view,
                dst_region, src_region);
        } else {
            runtime->blit_image_helper.BlitColor(&*blit_framebuffer, *blit_view,
                dst_region, src_region, operation, BLIT_OPERATION);
        }
    } else if ((aspect_mask & VK_IMAGE_ASPECT_DEPTH_BIT) != 0) {
        if (!blit_framebuffer)
            blit_framebuffer.emplace(*runtime, nullptr, view_ptr, extent, scale_up);
        const bool has_stencil = (aspect_mask & VK_IMAGE_ASPECT_STENCIL_BIT) != 0;
        const bool can_blit_stencil =
            has_stencil && runtime->device.IsExtShaderStencilExportSupported();
        if (info.num_samples > 1) {
            runtime->blit_image_helper.BlitDepthStencilMSAA(&*blit_framebuffer, *blit_view,
                dst_region, src_region);
        } else if (can_blit_stencil) {
            runtime->blit_image_helper.BlitDepthStencil(&*blit_framebuffer, *blit_view,
                dst_region, src_region, operation, BLIT_OPERATION);
        } else {
            runtime->blit_image_helper.BlitDepth(&*blit_framebuffer, *blit_view, dst_region,
                                                 src_region);
        }
    } else {
        // TODO: Use helper blits where applicable
        flags &= ~ImageFlagBits::Rescaled;
        LOG_ERROR(Render_Vulkan, "Device does not support scaling format {}", info.format);
        return false;
    }
    return true;
}

bool Image::NeedsScaleHelper() const {
    const auto& device = runtime->device;
    if (info.num_samples > 1) {
        return true;
    }
    static constexpr auto OPTIMAL_FORMAT = FormatType::Optimal;
    const auto vk_format =
        MaxwellToVK::SurfaceFormat(device, OPTIMAL_FORMAT, false, info.format).format;
    const auto blit_usage = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
    const bool needs_blit_helper = !device.IsFormatSupported(vk_format, blit_usage, OPTIMAL_FORMAT);
    return needs_blit_helper;
}

ImageView::ImageView(TextureCacheRuntime& runtime, const VideoCommon::ImageViewInfo& info,
                     ImageId image_id_, Image& image)
    : VideoCommon::ImageViewBase{info, image.info, image_id_, image.gpu_addr},
      device{&runtime.device}, image_handle{image.Handle()},
      samples(ConvertSampleCount(image.info.num_samples)) {
    using Shader::TextureType;

    if (image.host_level_offset != 0) {
        range = HostRange(image, range);
    }
    view_aspect_mask = ImageViewAspectMask(info);
    const VkImageAspectFlags aspect_mask = view_aspect_mask;
    std::array<SwizzleSource, 4> swizzle{
        SwizzleSource::R,
        SwizzleSource::G,
        SwizzleSource::B,
        SwizzleSource::A,
    };
    if (!info.IsRenderTarget()) {
        swizzle = info.Swizzle();
        TryTransformSwizzleIfNeeded(format, swizzle,
                        device->MustEmulateBGR565(),
                        !device->IsExt4444FormatsSupported());
        if ((aspect_mask & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)) != 0) {
            std::ranges::transform(swizzle, swizzle.begin(), ConvertGreenRed);
            SanitizeDepthStencilSwizzle(swizzle, device->SupportsDepthStencilSwizzleOne());
        }
    }
    auto format_info = MaxwellToVK::SurfaceFormat(*device, FormatType::Optimal, true, format);
    if (IsHugeAstcArray(*device, image.info)) {
        const bool srgb = VideoCore::Surface::IsPixelFormatSRGB(format);
        format_info.format = srgb ? VK_FORMAT_A8B8G8R8_SRGB_PACK32
                                  : VK_FORMAT_A8B8G8R8_UNORM_PACK32;
        format_info.attachable = false;
        format_info.storage = !srgb;
    }
    if (device->ApiVersion() >= VK_API_VERSION_1_3) {
        const VkFormatProperties3 properties3 =
            device->GetPhysical().GetFormatProperties3(format_info.format);
        supports_depth_comparison =
            (properties3.optimalTilingFeatures &
             VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_DEPTH_COMPARISON_BIT) != 0;
        supports_minmax_filter = (properties3.optimalTilingFeatures &
                                  VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_FILTER_MINMAX_BIT) != 0;
    } else {
        supports_depth_comparison = true;
        supports_minmax_filter =
            (device->GetPhysical().GetFormatProperties(format_info.format).optimalTilingFeatures &
             VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_MINMAX_BIT) != 0;
    }
    requires_border_color_format = NeedsExplicitBorderColorFormat(format_info.format);
    swizzle_mapping = VkComponentMapping{
        .r = ComponentSwizzle(swizzle[0]),
        .g = ComponentSwizzle(swizzle[1]),
        .b = ComponentSwizzle(swizzle[2]),
        .a = ComponentSwizzle(swizzle[3]),
    };
    has_identity_swizzle = swizzle[0] == SwizzleSource::R && swizzle[1] == SwizzleSource::G &&
                           swizzle[2] == SwizzleSource::B && swizzle[3] == SwizzleSource::A;
    const VkImageUsageFlags requested_view_usage = ImageUsageFlags(format_info, format);
    const VkImageUsageFlags image_usage = image.UsageFlags();
    const VkImageUsageFlags clamped_view_usage = requested_view_usage & image_usage;
    const VkImageViewUsageCreateInfo image_view_usage{
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO,
        .pNext = nullptr,
        .usage = clamped_view_usage,
    };
    const VkImageViewASTCDecodeModeEXT astc_decode_mode{
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_ASTC_DECODE_MODE_EXT,
        .pNext = &image_view_usage,
        .decodeMode = VK_FORMAT_R8G8B8A8_UNORM,
    };
    const void* view_next = &image_view_usage;
    if (device->IsExtAstcDecodeModeSupported() && IsLdrAstcFormat(format_info.format)) {
        view_next = &astc_decode_mode;
    }
    const VkImageViewCreateInfo create_info{
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .pNext = view_next,
        .flags = 0,
        .image = image.Handle(),
        .viewType = VkImageViewType{},
        .format = format_info.format,
        .components = swizzle_mapping,
        .subresourceRange = MakeSubresourceRange(aspect_mask, range),
    };
    const auto create = [&](TextureType tex_type, std::optional<u32> num_layers) {
        VkImageViewCreateInfo ci{create_info};
        ci.viewType = ImageViewType(tex_type);
        if (num_layers) {
            ci.subresourceRange.layerCount = *num_layers;
        }
        vk::ImageView handle = device->GetLogical().CreateImageView(ci);
        if (device->HasDebuggingToolAttached()) {
            handle.SetObjectNameEXT(VideoCommon::Name(*this, gpu_addr).c_str());
        }
        image_views[static_cast<size_t>(tex_type)] = std::move(handle);
    };
    switch (info.type) {
    case VideoCommon::ImageViewType::e1D:
    case VideoCommon::ImageViewType::e1DArray:
        create(TextureType::Color1D, 1);
        create(TextureType::ColorArray1D, std::nullopt);
        render_target = Handle(TextureType::ColorArray1D);
        break;
    case VideoCommon::ImageViewType::e2D:
    case VideoCommon::ImageViewType::e2DArray:
    case VideoCommon::ImageViewType::Rect:
        create(TextureType::Color2D, 1);
        create(TextureType::ColorArray2D, std::nullopt);
        render_target = Handle(Shader::TextureType::ColorArray2D);
        // The sampling instruction, not the header, picks the dimension: native shaders sample
        // six layers of a 2D array as a cube (FE keeps point-light cubes in a layered atlas).
        if (info.type == VideoCommon::ImageViewType::e2DArray && info.range.extent.layers >= 6 &&
            image.info.num_samples == 1 && IsCubeCompatible(*device, image.info)) {
            create(TextureType::ColorCube, 6);
            if (info.range.extent.layers % 6 == 0) {
                create(TextureType::ColorArrayCube, std::nullopt);
            }
        }
        break;
    case VideoCommon::ImageViewType::e3D:
        create(TextureType::Color3D, std::nullopt);
        render_target = Handle(Shader::TextureType::Color3D);
        break;
    case VideoCommon::ImageViewType::Cube:
    case VideoCommon::ImageViewType::CubeArray:
        create(TextureType::Color2D, 1);
        create(TextureType::ColorCube, 6);
        create(TextureType::ColorArrayCube, std::nullopt);
        break;
    case VideoCommon::ImageViewType::Buffer:
        ASSERT(false);
        break;
    }
}

ImageView::ImageView(TextureCacheRuntime& runtime, const VideoCommon::ImageViewInfo& info, ImageId image_id_, Image& image, const SlotVector<Image>& slot_imgs)
    : ImageView{runtime, info, image_id_, image}
{
    slot_images = &slot_imgs;
}

ImageView::ImageView(TextureCacheRuntime& runtime, const VideoCommon::ImageInfo& info,
                     const VideoCommon::ImageViewInfo& view_info, GPUVAddr gpu_addr_)
    : VideoCommon::ImageViewBase{info, view_info, gpu_addr_},
      buffer_size{static_cast<u32>(VideoCommon::CalculateGuestSizeInBytes(info))} {}

ImageView::ImageView(TextureCacheRuntime& runtime, const VideoCommon::NullImageViewParams& params)
    : VideoCommon::ImageViewBase{params}, device{&runtime.device} {
    if (device->HasNullDescriptor()) {
        return;
    }

    // Handle fallback for devices without nullDescriptor
    ImageInfo info{};
    info.format = PixelFormat::A8B8G8R8_UNORM;

    null_image = MakeImage(*device, runtime.memory_allocator, info, {});
    image_handle = *null_image;
    // Without nullDescriptor this stand-in image is what guest "null texture" reads sample. Fresh
    // memory is not guaranteed zero, so clear it.
    {
        runtime.scheduler.RequestOutsideRenderPassOperationContext();
        runtime.scheduler.Record([image = *null_image](vk::CommandBuffer cmdbuf) {
            const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS,
                                                0, VK_REMAINING_ARRAY_LAYERS};
            VkImageMemoryBarrier barrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .srcAccessMask = 0,
                .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = image,
                .subresourceRange = range,
            };
            cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                                   barrier);
            const VkClearColorValue color{.float32 = {0.0f, 0.0f, 0.0f, 0.0f}};
            cmdbuf.ClearColorImage(image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, color, range);
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
            cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0,
                                   barrier);
        });
    }
    for (u32 i = 0; i < Shader::NUM_TEXTURE_TYPES; i++) {
        image_views[i] = MakeView(VK_FORMAT_A8B8G8R8_UNORM_PACK32, VK_IMAGE_ASPECT_COLOR_BIT);
    }
}

ImageView::~ImageView() = default;

VkImageView ImageView::DepthView() {
    if (!image_handle) {
        return VK_NULL_HANDLE;
    }
    if (depth_view) {
        return *depth_view;
    }
    const auto& info = MaxwellToVK::SurfaceFormat(*device, FormatType::Optimal, true, format);
    depth_view = MakeView(info.format, VK_IMAGE_ASPECT_DEPTH_BIT);
    return *depth_view;
}

VkImageView ImageView::StencilView() {
    if (!image_handle) {
        return VK_NULL_HANDLE;
    }
    if (stencil_view) {
        return *stencil_view;
    }
    const auto& info = MaxwellToVK::SurfaceFormat(*device, FormatType::Optimal, true, format);
    stencil_view = MakeView(info.format, VK_IMAGE_ASPECT_STENCIL_BIT);
    return *stencil_view;
}

VkImageView ImageView::ColorView() {
    if (!image_handle) {
        return VK_NULL_HANDLE;
    }
    if (color_view) {
        return *color_view;
    }
    color_view = MakeView(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_ASPECT_COLOR_BIT);
    return *color_view;
}

VkImageView ImageView::StorageView(Shader::TextureType texture_type,
                                   Shader::ImageFormat image_format, bool is_byte_addressed) {
    if (is_byte_addressed) {
        if (texture_type != Shader::TextureType::Color2D ||
            image_format != Shader::ImageFormat::R32_UINT ||
            !Shader::IsByteAddressed32BitColorFormat(static_cast<Shader::TexturePixelFormat>(format)) ||
            (type != VideoCommon::ImageViewType::e2D && type != VideoCommon::ImageViewType::Rect) ||
            samples != VK_SAMPLE_COUNT_1_BIT || range.extent.layers != 1 || range.extent.levels != 1 ||
            size.depth != 1 || size.width == 0 || size.height == 0 || !image_handle) {
            throw Shader::RuntimeError("Unsupported byte-addressed B32 image binding: format {} type {} "
                                       "samples {} layers {} levels {} size {}x{}x{}",
                                       format, type, samples, range.extent.layers,
                                       range.extent.levels, size.width, size.height, size.depth);
        }
        if (!byte_addressed_r32_view) {
            byte_addressed_r32_view =
                MakeView(VK_FORMAT_R32_UINT, VK_IMAGE_ASPECT_COLOR_BIT, texture_type);
        }
        return *byte_addressed_r32_view;
    }
    if (image_handle) {
        if (image_format == Shader::ImageFormat::Typeless) {
            if (!typeless_storage_view) {
                auto info = MaxwellToVK::SurfaceFormat(*device, FormatType::Optimal, true, format);
                typeless_storage_view = MakeView(info.format, VK_IMAGE_ASPECT_COLOR_BIT, texture_type);
            }
            return *typeless_storage_view;
        }
        const bool is_r64 = image_format == Shader::ImageFormat::R64_UINT;
        const bool is_signed = image_format == Shader::ImageFormat::R8_SINT
            || image_format == Shader::ImageFormat::R16_SINT;
        if (!storage_views)
            storage_views.emplace();
        auto& views{is_r64 ? storage_views->r64_unsigneds
                           : (is_signed ? storage_views->signeds : storage_views->unsigneds)};
        auto& view{views[size_t(texture_type)]};
        if (!view)
            view = MakeView(Format(image_format), VK_IMAGE_ASPECT_COLOR_BIT, texture_type);
        return *view;
    }
    return VK_NULL_HANDLE;
}

bool ImageView::IsRescaled() const noexcept {
    return (*slot_images)[image_id].IsRescaled();
}

vk::ImageView ImageView::MakeView(VkFormat vk_format, VkImageAspectFlags aspect_mask,
                                  std::optional<Shader::TextureType> texture_type) {
    VkImageViewType view_type = ImageViewType(type);
    VkImageSubresourceRange subresource_range = MakeSubresourceRange(aspect_mask, range);
    if (texture_type) {
        view_type = ImageViewType(*texture_type);
        switch (view_type) {
        case VK_IMAGE_VIEW_TYPE_1D_ARRAY:
        case VK_IMAGE_VIEW_TYPE_2D_ARRAY:
        case VK_IMAGE_VIEW_TYPE_CUBE_ARRAY:
            break;
        default:
            subresource_range.layerCount = 1;
            break;
        }
    }
    return device->GetLogical().CreateImageView({
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .image = image_handle,
        .viewType = view_type,
        .format = vk_format,
        .components{
            .r = VK_COMPONENT_SWIZZLE_IDENTITY,
            .g = VK_COMPONENT_SWIZZLE_IDENTITY,
            .b = VK_COMPONENT_SWIZZLE_IDENTITY,
            .a = VK_COMPONENT_SWIZZLE_IDENTITY,
        },
        .subresourceRange = subresource_range,
    });
}

static_assert(OomFallback::ErrorOutOfHostMemory == VK_ERROR_OUT_OF_HOST_MEMORY &&
              OomFallback::ErrorOutOfDeviceMemory == VK_ERROR_OUT_OF_DEVICE_MEMORY &&
              OomFallback::ErrorTooManyObjects == VK_ERROR_TOO_MANY_OBJECTS);

CustomBorderColorBudget::~CustomBorderColorBudget() {
    Release();
}

CustomBorderColorBudget::CustomBorderColorBudget(CustomBorderColorBudget&& rhs) noexcept
    : device_ptr{std::exchange(rhs.device_ptr, nullptr)}, held{std::exchange(rhs.held, 0)} {}

CustomBorderColorBudget& CustomBorderColorBudget::operator=(
    CustomBorderColorBudget&& rhs) noexcept {
    if (this != &rhs) {
        Release();
        device_ptr = std::exchange(rhs.device_ptr, nullptr);
        held = std::exchange(rhs.held, 0);
    }
    return *this;
}

bool CustomBorderColorBudget::TryAcquire(const Device& device, size_t count) {
    if (!device.TryReserveCustomBorderColorSamplers(count)) {
        return false;
    }
    device_ptr = &device;
    held += count;
    return true;
}

void CustomBorderColorBudget::GiveBack(size_t count) noexcept {
    if (device_ptr != nullptr && held >= count) {
        device_ptr->ReleaseCustomBorderColorSamplers(count);
        held -= count;
    }
}

void CustomBorderColorBudget::Release() noexcept {
    if (device_ptr != nullptr) {
        device_ptr->ReleaseCustomBorderColorSamplers(held);
    }
    device_ptr = nullptr;
    held = 0;
}

Sampler::~Sampler() {
    // A sampler this one owned must not be lent to a later one once it is gone.
    if (spare_sampler != nullptr) {
        for (const Variant& variant : variants) {
            if (*variant.sampler != VK_NULL_HANDLE) {
                VkSampler expected = *variant.sampler;
                spare_sampler->compare_exchange_strong(expected, VK_NULL_HANDLE);
            }
        }
    }
}

Sampler::Sampler(TextureCacheRuntime& runtime, const Tegra::Texture::TSCEntry& tsc) {
    const auto& device = runtime.device;
    device_ptr = &device;
    spare_sampler = &runtime.spare_sampler;
    border_color = tsc.BorderColor();
    srgb_border_color = tsc.SrgbBorderColor();

    f32 max_anisotropy = std::clamp(tsc.MaxAnisotropy(), 1.0f, 16.0f);
    default_anisotropy = static_cast<f32>(1U << tsc.max_anisotropy);

    VkFilter mag_filter{MaxwellToVK::Sampler::Filter(tsc.mag_filter)};
    VkFilter min_filter{MaxwellToVK::Sampler::Filter(tsc.min_filter)};
    VkSamplerMipmapMode mipmap_mode{MaxwellToVK::Sampler::MipmapMode(tsc.mipmap_filter)};


    const VkSamplerAddressMode wrap_u{
        MaxwellToVK::Sampler::WrapMode(device, tsc.wrap_u, tsc.mag_filter)};
    const VkSamplerAddressMode wrap_v{
        MaxwellToVK::Sampler::WrapMode(device, tsc.wrap_v, tsc.mag_filter)};
    const VkSamplerAddressMode wrap_p{
        MaxwellToVK::Sampler::WrapMode(device, tsc.wrap_p, tsc.mag_filter)};
    const bool samples_border = wrap_u == VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER ||
                                wrap_v == VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER ||
                                wrap_p == VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;

    reduction_mode = MaxwellToVK::SamplerReduction(tsc.reduction_filter);

    has_added_anisotropy = max_anisotropy > default_anisotropy;
    has_linear_filtering = mag_filter == VK_FILTER_LINEAR || min_filter == VK_FILTER_LINEAR ||
                           mipmap_mode == VK_SAMPLER_MIPMAP_MODE_LINEAR;
    has_depth_comparison = tsc.depth_compare_enabled != 0;
    has_minmax_reduction = reduction_mode != VK_SAMPLER_REDUCTION_MODE_WEIGHTED_AVERAGE_EXT;
    has_srgb_border_color = tsc.srgb_conversion != 0 && srgb_border_color != border_color;
    if (has_minmax_reduction && !device.IsExtSamplerFilterMinmaxSupported()) {
        LOG_WARNING(Render_Vulkan, "VK_EXT_sampler_filter_minmax is required");
        has_minmax_reduction = false;
    }
    has_custom_border_colors = samples_border && device.IsCustomBorderColorUsable();
    needs_swizzle_mapping = has_custom_border_colors && device.NeedsBorderColorSwizzleMapping();

    if (has_custom_border_colors && GPU::Logging::IsActive()) {
        GPU::Logging::GPULogger::GetInstance().LogExtensionUsage(
            "VK_EXT_custom_border_color", "Sampler::Sampler");
    }
    if (device.IsExtBorderColorSwizzleSupported() && GPU::Logging::IsActive()) {
        GPU::Logging::GPULogger::GetInstance().LogExtensionUsage(
            "VK_EXT_border_color_swizzle", "Sampler::Sampler");
    }

    f32 min_lod = 0.0f;
    f32 max_lod = 0.25f;
    if (tsc.mipmap_filter != TextureMipmapFilter::None) {
        min_lod = tsc.MinLod();
        max_lod = tsc.MaxLod();
    }
    base_ci = VkSamplerCreateInfo{
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .magFilter = mag_filter,
        .minFilter = min_filter,
        .mipmapMode = mipmap_mode,
        .addressModeU = wrap_u,
        .addressModeV = wrap_v,
        .addressModeW = wrap_p,
        .mipLodBias = tsc.LodBias(),
        .anisotropyEnable = static_cast<VkBool32>(max_anisotropy > 1.0f),
        .maxAnisotropy = max_anisotropy,
        .compareEnable = static_cast<VkBool32>(tsc.depth_compare_enabled),
        .compareOp = MaxwellToVK::Sampler::DepthCompareFunction(tsc.depth_compare_func),
        .minLod = min_lod,
        .maxLod = max_lod,
        .borderColor = VK_BORDER_COLOR_FLOAT_CUSTOM_EXT,
        .unnormalizedCoordinates = VK_FALSE,
    };
    variants.reserve(1);
    Emplace(VariantKey{});
}

Sampler::VariantKey Sampler::MakeKey(const ImageView& image_view, bool is_depth) const noexcept {
    VariantKey key{};
    key.reduce_anisotropy = has_added_anisotropy && !image_view.SupportsAnisotropy();
    key.force_nearest = has_linear_filtering && IsPixelFormatInteger(image_view.format);
    key.drop_reduction = has_minmax_reduction && !image_view.SupportsMinmaxFilter();
    key.drop_custom_border = has_custom_border_colors && image_view.RequiresBorderColorFormat();
    key.srgb_border = has_srgb_border_color && IsPixelFormatSRGB(image_view.format);
    if (needs_swizzle_mapping && !key.drop_custom_border && !image_view.HasIdentitySwizzle()) {
        const VkComponentMapping& mapping = image_view.Swizzle();
        key.swizzle = {mapping.r, mapping.g, mapping.b, mapping.a};
    }
    return key;
}

VkSampler Sampler::Find(const VariantKey& key) const noexcept {
    const auto it = std::ranges::find(variants, key, &Variant::key);
    if (it == variants.end()) {
        return VK_NULL_HANDLE;
    }
    return it->handle;
}

VkSampler Sampler::Emplace(VariantKey key) {
    bool custom_border = has_custom_border_colors && !key.drop_custom_border;
    if (custom_border && !custom_border_color_budget.TryAcquire(*device_ptr, 1)) {
        static bool warned_budget = false;
        if (!warned_budget) {
            warned_budget = true;
        }
        custom_border = false;
        key.drop_custom_border = true;
        key.swizzle = {};
        if (const VkSampler existing = Find(key); existing != VK_NULL_HANDLE) {
            return existing;
        }
    }

    std::array<float, 4> color = border_color;
    if (key.srgb_border) {
        color = srgb_border_color;
    }
    const VkSamplerCustomBorderColorCreateInfoEXT border_ci{
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CUSTOM_BORDER_COLOR_CREATE_INFO_EXT,
        .pNext = nullptr,
        .customBorderColor = std::bit_cast<VkClearColorValue>(color),
        .format = VK_FORMAT_UNDEFINED,
    };
    const VkSamplerBorderColorComponentMappingCreateInfoEXT mapping_ci{
        .sType = VK_STRUCTURE_TYPE_SAMPLER_BORDER_COLOR_COMPONENT_MAPPING_CREATE_INFO_EXT,
        .pNext = &border_ci,
        .components{key.swizzle[0], key.swizzle[1], key.swizzle[2], key.swizzle[3]},
        .srgb = VK_FALSE,
    };
    const void* chain = nullptr;
    if (custom_border) {
        chain = &border_ci;
        if (key.HasSwizzle()) {
            chain = &mapping_ci;
        }
    }
    const VkSamplerReductionModeCreateInfoEXT reduction_ci{
        .sType = VK_STRUCTURE_TYPE_SAMPLER_REDUCTION_MODE_CREATE_INFO_EXT,
        .pNext = chain,
        .reductionMode = reduction_mode,
    };
    if (has_minmax_reduction && !key.drop_reduction) {
        chain = &reduction_ci;
    }

    VkSamplerCreateInfo create_info = base_ci;
    create_info.pNext = chain;
    if (key.force_nearest) {
        create_info.magFilter = VK_FILTER_NEAREST;
        create_info.minFilter = VK_FILTER_NEAREST;
        create_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        create_info.anisotropyEnable = VK_FALSE;
        create_info.maxAnisotropy = 1.0f;
    } else if (key.reduce_anisotropy) {
        create_info.anisotropyEnable = static_cast<VkBool32>(default_anisotropy > 1.0f);
        create_info.maxAnisotropy = default_anisotropy;
    }
    if (!custom_border) {
        create_info.borderColor = ConvertBorderColor(color);
    }
    namespace Fallback = OomFallback;
    try {
        vk::Sampler created = device_ptr->GetLogical().CreateSampler(create_info);
        const VkSampler handle = *created;
        variants.push_back(Variant{.key = key, .sampler = std::move(created), .handle = handle});
        VkSampler expected = VK_NULL_HANDLE;
        spare_sampler->compare_exchange_strong(expected, handle);
        return handle;
    } catch (const vk::Exception& exception) {
        // A4-B1: with no variant yet (the constructor's first Emplace) only the spare can serve, never variants.front().
        const VkSampler borrowed = Fallback::SelectFallbackSampler(
            static_cast<Fallback::Result>(exception.GetResult()), !variants.empty(),
            variants.empty() ? VkSampler{VK_NULL_HANDLE} : variants.front().handle,
            spare_sampler->load(std::memory_order_acquire));
        if (custom_border) {
            custom_border_color_budget.GiveBack(1); // no sampler of this variant was created: the slot is not held
        }
        if (borrowed == VK_NULL_HANDLE) {
            throw;
        }
        static std::atomic<u64> borrows{};
        if (const u64 count = ++borrows; count <= 8 || std::has_single_bit(count)) {
            LOG_ERROR(Render_Vulkan, "Sampler creation failed with {} (driver limit {}): borrowing an existing sampler ({} so far)",
                      string_VkResult(exception.GetResult()), device_ptr->GetMaxSamplerAllocationCount(), count);
        }
        variants.push_back(Variant{.key = key, .sampler = {}, .handle = borrowed});
        return borrowed;
    }
}

VkSampler Sampler::HandleFor(const ImageView& image_view, bool is_depth) {
    VariantKey key = MakeKey(image_view, is_depth);
    if (variants.size() >= MAX_VARIANTS) {
        key.srgb_border = false;
        key.swizzle = {};
    }
    if (const VkSampler existing = Find(key); existing != VK_NULL_HANDLE) {
        return existing;
    }
    return Emplace(key);
}

Framebuffer::Framebuffer(TextureCacheRuntime& runtime, std::span<ImageView*, NUM_RT> color_buffers,
                         ImageView* depth_buffer, const VideoCommon::RenderTargets& key)
    : render_area{VkExtent2D{
          .width = key.size.width,
          .height = key.size.height,
      }} {
    CreateFramebuffer(runtime, color_buffers, depth_buffer, key.is_rescaled);
    if (runtime.device.HasDebuggingToolAttached()) {
        framebuffer.SetObjectNameEXT(VideoCommon::Name(key).c_str());
    }
}

Framebuffer::Framebuffer(TextureCacheRuntime& runtime, ImageView* color_buffer,
                         ImageView* depth_buffer, VkExtent2D extent, bool is_rescaled_)
    : render_area{extent} {
    std::array<ImageView*, NUM_RT> color_buffers{color_buffer};
    CreateFramebuffer(runtime, color_buffers, depth_buffer, is_rescaled_);
}

Framebuffer::~Framebuffer() = default;

void Framebuffer::CreateFramebuffer(TextureCacheRuntime& runtime,
                                    std::span<ImageView*, NUM_RT> color_buffers,
                                    ImageView* depth_buffer, bool is_rescaled_) {
    boost::container::small_vector<VkImageView, NUM_RT * 2 + 2> attachments;
    RenderPassKey renderpass_key{};
    s32 num_layers = 1;

    is_rescaled = is_rescaled_;
    const auto& resolution = runtime.resolution;

    u32 width = (std::numeric_limits<u32>::max)();
    u32 height = (std::numeric_limits<u32>::max)();
    for (size_t index = 0; index < NUM_RT; ++index) {
        const ImageView* const color_buffer = color_buffers[index];
        if (!color_buffer) {
            renderpass_key.color_formats[index] = PixelFormat::Invalid;
            continue;
        }
        width = (std::min)(width, is_rescaled ? resolution.ScaleUp(color_buffer->size.width)
                                            : color_buffer->size.width);
        height = (std::min)(height, is_rescaled ? resolution.ScaleUp(color_buffer->size.height)
                                              : color_buffer->size.height);
        attachments.push_back(color_buffer->RenderTarget());
        renderpass_key.color_formats[index] = color_buffer->format;
        num_layers = (std::max)(num_layers, color_buffer->range.extent.layers);
        images[num_images] = color_buffer->ImageHandle();
        image_ranges[num_images] = MakeSubresourceRange(color_buffer);
        rt_map[index] = num_images;
        samples = color_buffer->Samples();
        ++num_images;
    }
    const size_t num_colors = attachments.size();
    VkImage depth_image = VK_NULL_HANDLE;
    VkImageAspectFlags depth_aspect_mask = 0;
    if (depth_buffer) {
        width = (std::min)(width, is_rescaled ? resolution.ScaleUp(depth_buffer->size.width)
                                            : depth_buffer->size.width);
        height = (std::min)(height, is_rescaled ? resolution.ScaleUp(depth_buffer->size.height)
                                              : depth_buffer->size.height);
        attachments.push_back(depth_buffer->RenderTarget());
        renderpass_key.depth_format = depth_buffer->format;
        num_layers = (std::max)(num_layers, depth_buffer->range.extent.layers);
        images[num_images] = depth_buffer->ImageHandle();
        const VkImageSubresourceRange subresource_range = MakeSubresourceRange(depth_buffer);
        image_ranges[num_images] = subresource_range;
        samples = depth_buffer->Samples();
        ++num_images;
        has_depth = (subresource_range.aspectMask & VK_IMAGE_ASPECT_DEPTH_BIT) != 0;
        has_stencil = (subresource_range.aspectMask & VK_IMAGE_ASPECT_STENCIL_BIT) != 0;
        depth_image = depth_buffer->ImageHandle();
        depth_aspect_mask = subresource_range.aspectMask;
    } else {
        renderpass_key.depth_format = PixelFormat::Invalid;
    }
    renderpass_key.samples = samples;
    const bool do_resolve_color = ENABLE_MSAA_TILER_RESOLVE &&
        samples != VK_SAMPLE_COUNT_1_BIT && num_colors > 0 && runtime.device.IsTiler();
    renderpass_key.resolve_color = do_resolve_color;

    const bool do_resolve_depth_stencil = ENABLE_MSAA_TILER_RESOLVE &&
        samples != VK_SAMPLE_COUNT_1_BIT && depth_image != VK_NULL_HANDLE &&
        runtime.device.IsTiler() &&
        SupportsDepthStencilResolve(runtime.device, renderpass_key.depth_format);
    renderpass_key.resolve_depth_stencil = do_resolve_depth_stencil;

    discard_msaa_color =
        ENABLE_MSAA_RESOLVE_CONSUME && ENABLE_MSAA_COLOR_DISCARD && do_resolve_color;
    discard_msaa_depth_stencil = ENABLE_MSAA_RESOLVE_CONSUME &&
                                 ENABLE_MSAA_DEPTH_STENCIL_DISCARD && do_resolve_depth_stencil;

    renderpass = runtime.render_pass_cache.Get(renderpass_key);
    render_pass_key = renderpass_key;
    render_pass_cache = &runtime.render_pass_cache;
    runtime_ptr = &runtime;
    render_area.width = (std::min)(render_area.width, width);
    render_area.height = (std::min)(render_area.height, height);

    if (do_resolve_color) {
        const u32 layers = static_cast<u32>((std::max)(num_layers, 1));
        for (size_t index = 0; index < NUM_RT; ++index) {
            const PixelFormat format = renderpass_key.color_formats[index];
            if (format == PixelFormat::Invalid) {
                continue;
            }
            const VkFormat vk_format =
                MaxwellToVK::SurfaceFormat(runtime.device, FormatType::Optimal, true, format).format;
            const VkImage msaa_image = images[rt_map[index]];
            attachments.push_back(runtime.GetOrCreateResolveShadow(
                msaa_image, vk_format, render_area, layers, VK_IMAGE_ASPECT_COLOR_BIT));
            resolve_shadow_images[num_resolve_shadows++] = msaa_image;
        }
    }

    if (do_resolve_depth_stencil) {
        const u32 layers = static_cast<u32>((std::max)(num_layers, 1));
        const VkFormat vk_format =
            MaxwellToVK::SurfaceFormat(runtime.device, FormatType::Optimal, true,
                                       renderpass_key.depth_format)
                .format;
        attachments.push_back(runtime.GetOrCreateResolveShadow(depth_image, vk_format, render_area,
                                                               layers, depth_aspect_mask));
        resolve_shadow_images[num_resolve_shadows++] = depth_image;
    }

    num_color_buffers = static_cast<u32>(num_colors);
    framebuffer = runtime.device.GetLogical().CreateFramebuffer({
        .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .renderPass = renderpass,
        .attachmentCount = static_cast<u32>(attachments.size()),
        .pAttachments = attachments.data(),
        .width = render_area.width,
        .height = render_area.height,
        .layers = static_cast<u32>((std::max)(num_layers, 1)),
    });
}

void Framebuffer::MarkResolveShadowsUpToDate() const {
    if (runtime_ptr == nullptr) {
        return;
    }
    for (u32 index = 0; index < num_resolve_shadows; ++index) {
        runtime_ptr->MarkResolveShadowUpToDate(resolve_shadow_images[index]);
    }
}

VkRenderPass Framebuffer::RenderPassVariant(u32 color_clear_mask, bool depth_stencil_clear,
                                            u32 color_discard_mask,
                                            bool depth_stencil_discard) const {
    if (color_clear_mask == 0 && !depth_stencil_clear && color_discard_mask == 0 &&
        !depth_stencil_discard) {
        return renderpass;
    }
    static_assert(NUM_RT <= 8);
    const u32 variant_key = color_clear_mask | (color_discard_mask << 8) |
                            (static_cast<u32>(depth_stencil_clear) << 16) |
                            (static_cast<u32>(depth_stencil_discard) << 17);
    for (u32 index = 0; index < num_memoized_variants; ++index) {
        if (variant_keys[index] == variant_key) {
            return variant_render_passes[index];
        }
    }
    RenderPassKey key = render_pass_key;
    key.color_clear_mask = color_clear_mask;
    key.depth_stencil_clear = depth_stencil_clear;
    key.color_discard_mask = color_discard_mask;
    key.depth_stencil_discard = depth_stencil_discard;
    const VkRenderPass variant = render_pass_cache->Get(key);
    if (num_memoized_variants < variant_keys.size()) {
        variant_keys[num_memoized_variants] = variant_key;
        variant_render_passes[num_memoized_variants] = variant;
        ++num_memoized_variants;
    }
    return variant;
}

void TextureCacheRuntime::AccelerateImageUpload(
    Image& image, const StagingBufferRef& map,
    std::span<const VideoCommon::SwizzleParameters> swizzles,
    u32 z_start, u32 z_count) {

    if (image.UsesAstcTranscode()) {
        return TranscodeAstcToBc(image, map, swizzles);
    }
    if (IsPixelFormatASTC(image.info.format)) {
        return astc_decoder_pass->Assemble(image, map, swizzles);
    }

    if (!Settings::values.gpu_unswizzle_enabled.GetValue() || !bl3d_unswizzle_pass) {
        if (IsPixelFormatBCn(image.info.format) && image.info.type == ImageType::e3D) {
            ASSERT(false && "GPU unswizzle is disabled for BCn 3D texture");
        }
        ASSERT(false);
        return;
    }

    if (bl3d_unswizzle_pass && IsPixelFormatBCn(image.info.format) && image.info.type == ImageType::e3D && image.info.resources.levels == 1 && image.info.resources.layers == 1) {
        return bl3d_unswizzle_pass->Unswizzle(image, map, swizzles, z_start, z_count);
    }

    ASSERT(false);
}

bool TextureCacheRuntime::CanAccelerateImageUploadLayers(const Image& image) const noexcept {
    return !image.UsesAstcTranscode() && IsPixelFormatASTC(image.info.format);
}

void TextureCacheRuntime::AccelerateImageUploadLayers(
    Image& image, const StagingBufferRef& map,
    std::span<const VideoCommon::SwizzleParameters> swizzles, std::span<const u32> layers) {
    astc_decoder_pass->AssembleLayers(image, map, swizzles, layers);
}

void TextureCacheRuntime::TransitionImageLayout(Image& image) {
    if (!image.ExchangeInitialization()) {
        VkImageMemoryBarrier barrier{
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_NONE,
            .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_GENERAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = image.Handle(),
            .subresourceRange{
                .aspectMask = image.AspectMask(),
                .baseMipLevel = 0,
                .levelCount = VK_REMAINING_MIP_LEVELS,
                .baseArrayLayer = 0,
                .layerCount = VK_REMAINING_ARRAY_LAYERS,
            },
        };
        scheduler.RequestOutsideRenderPassOperationContext();
        scheduler.Record([barrier](vk::CommandBuffer cmdbuf) {
            cmdbuf.PipelineBarrier(vk::PIPELINE_STAGE_GRAPHICS_COMPUTE,
                                   vk::PIPELINE_STAGE_GRAPHICS_COMPUTE, 0, barrier);
        });
    }
}

// Ported from zortos293/lichii nx2 (vk_texture_cache.cpp): packs a 16-bit R16_FLOAT image into a
// half-width R32_UINT shadow for byte-addressed 32-bit surface stores (SUST.D.BA.2D).
ByteAddressedShadow TextureCacheRuntime::CreateByteAddressedShadow(const ImageView& view) {
    const auto* image{view.BackingImage()};
    const auto extent{Shader::PackedByteAddressedExtent(view.size.width, view.size.height)};
    if (!image || !extent || view.format != PixelFormat::R16_FLOAT ||
        (view.type != VideoCommon::ImageViewType::e2D &&
         view.type != VideoCommon::ImageViewType::Rect) ||
        view.Samples() != VK_SAMPLE_COUNT_1_BIT || view.range.base.level != 0 ||
        view.range.base.layer != 0 || view.range.extent.layers != 1 ||
        view.range.extent.levels != 1 || view.size.depth != 1 || view.IsRescaled() ||
        image->info.is_sparse || image->info.type != ImageType::e2D ||
        True(image->flags & ImageFlagBits::Sparse) || image->host_level_offset != 0 ||
        image->info.resources.levels != 1 || image->info.resources.layers != 1 ||
        image->info.size != view.size || image->info.format != PixelFormat::R16_FLOAT ||
        view.ImageHandle() != image->Handle() ||
        (image->UsageFlags() &
         (VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT)) !=
            (VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT) ||
        !device.IsFormatSupported(VK_FORMAT_R16_SFLOAT,
                                  VK_FORMAT_FEATURE_TRANSFER_SRC_BIT |
                                      VK_FORMAT_FEATURE_TRANSFER_DST_BIT,
                                  FormatType::Optimal) ||
        !device.IsFormatSupported(VK_FORMAT_R32_UINT,
                                  VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT |
                                      VK_FORMAT_FEATURE_TRANSFER_SRC_BIT |
                                      VK_FORMAT_FEATURE_TRANSFER_DST_BIT,
                                  FormatType::Optimal)) {
        throw Shader::RuntimeError("Unsupported packed R16 byte-addressed image binding");
    }
    PendingByteAddressedShadow pending{
        .tick = (std::numeric_limits<u64>::max)(),
        .image = memory_allocator.CreateImage(VkImageCreateInfo{
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = VK_FORMAT_R32_UINT,
            .extent = {extent->width, extent->height, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                     VK_IMAGE_USAGE_TRANSFER_DST_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = 0,
            .pQueueFamilyIndices = nullptr,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        }),
        .view = {},
        .bridge = memory_allocator.CreateBuffer(
            VkBufferCreateInfo{
                .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .size = u64{view.size.width} * view.size.height * 2,
                .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                .queueFamilyIndexCount = 0,
                .pQueueFamilyIndices = nullptr,
            },
            MemoryUsage::DeviceLocal),
    };
    pending.view = device.GetLogical().CreateImageView(VkImageViewCreateInfo{
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .image = *pending.image,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = VK_FORMAT_R32_UINT,
        .components = {},
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    });
    const ByteAddressedShadow result{
        .original = image->Handle(),
        .packed = *pending.image,
        .view = *pending.view,
        .bridge = *pending.bridge,
        .extent = *extent,
    };
    pending_byte_addressed_shadows.push_back(std::move(pending));
    return result;
}

void TextureCacheRuntime::RetireByteAddressedShadow(const ByteAddressedShadow& shadow) {
    for (auto& pending : pending_byte_addressed_shadows) {
        if (*pending.image == shadow.packed) {
            pending.tick = scheduler.CurrentTick();
            return;
        }
    }
}

void TextureCacheRuntime::CopyByteAddressedShadow(vk::CommandBuffer cmdbuf,
                                                  const ByteAddressedShadow& shadow, bool unpack) {
    const VkImage src{unpack ? shadow.packed : shadow.original};
    const VkImage dst{unpack ? shadow.original : shadow.packed};
    const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    const std::array pre{
        VkImageMemoryBarrier{
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_GENERAL,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = src,
            .subresourceRange = range,
        },
        VkImageMemoryBarrier{
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = unpack ? VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT : 0U,
            .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .oldLayout = unpack ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = dst,
            .subresourceRange = range,
        },
    };
    const VkBufferMemoryBarrier bridge_reuse{
        .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
        .pNext = nullptr,
        .srcAccessMask = unpack ? VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT : 0U,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .buffer = shadow.bridge,
        .offset = 0,
        .size = VK_WHOLE_SIZE,
    };
    cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                           0, {}, bridge_reuse, pre);
    const VkBufferImageCopy src_copy{
        .bufferOffset = 0,
        .bufferRowLength = 0,
        .bufferImageHeight = 0,
        .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageOffset = {0, 0, 0},
        .imageExtent = {shadow.extent.width * (unpack ? 1U : 2U), shadow.extent.height, 1},
    };
    const VkBufferImageCopy dst_copy{
        .bufferOffset = 0,
        .bufferRowLength = 0,
        .bufferImageHeight = 0,
        .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageOffset = {0, 0, 0},
        .imageExtent = {shadow.extent.width * (unpack ? 2U : 1U), shadow.extent.height, 1},
    };
    cmdbuf.CopyImageToBuffer(src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, shadow.bridge, src_copy);
    const VkMemoryBarrier bridge_barrier{
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .pNext = nullptr,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
    };
    cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                           0, bridge_barrier);
    cmdbuf.CopyBufferToImage(shadow.bridge, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, dst_copy);
    const std::array post{
        VkImageMemoryBarrier{
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
            .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_GENERAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = src,
            .subresourceRange = range,
        },
        VkImageMemoryBarrier{
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_GENERAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = dst,
            .subresourceRange = range,
        },
    };
    cmdbuf.PipelineBarrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                           0, {}, {}, post);
}

} // namespace Vulkan

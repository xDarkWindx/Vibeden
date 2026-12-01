// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "video_core/engines/fermi_2d.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/engines/maxwell_dma.h"
#include "video_core/surface.h"
#include "video_core/texture_cache/types.h"

namespace VideoCommon {

using Tegra::Texture::TICEntry;
using VideoCore::Surface::PixelFormat;

// Native descriptors address the selected view directly. The legacy NVN
// layer-base bookkeeping is not an additional array prefix for this ABI.
inline TICEntry TextureViewHeader(TICEntry entry, bool native) {
    if (native) {
        entry.layer_base_0_2.Assign(0);
        entry.layer_base_3_7.Assign(0);
        entry.layer_base_8_10.Assign(0);
    }
    return entry;
}

/// The address of the image a view header names, the texture cache's rule (docs/critical-path-study.md 10.171 item 3):
/// the header's address less its base layer's offset (`layer_stride` is the image's); a buffer entry names no image and
/// keeps its own address. The offset is a u32 product, as CreateImageView always computed it.
[[nodiscard]] constexpr GPUVAddr TextureImageAddress(const TICEntry& config, bool buffer, u32 layer_stride) noexcept {
    if (buffer) {
        return config.Address();
    }
    const u32 layer_offset = config.BaseLayer() * layer_stride;
    return config.Address() - layer_offset;
}

struct ImageInfo {
    ImageInfo() = default;
    explicit ImageInfo(const TICEntry& config) noexcept;
    explicit ImageInfo(const Tegra::Engines::Maxwell3D::Regs::RenderTargetConfig& ct,
                       Tegra::Texture::MsaaMode msaa_mode) noexcept;
    explicit ImageInfo(const Tegra::Engines::Maxwell3D::Regs::Zeta& zt,
                       const Tegra::Engines::Maxwell3D::Regs::ZetaSize& zt_size,
                       Tegra::Texture::MsaaMode msaa_mode) noexcept;
    explicit ImageInfo(const Tegra::Engines::Fermi2D::Surface& config) noexcept;
    explicit ImageInfo(const Tegra::DMA::ImageOperand& config) noexcept;

    PixelFormat format = PixelFormat::Invalid;
    ImageType type = ImageType::e1D;
    SubresourceExtent resources;
    Extent3D size{1, 1, 1};
    union {
        Extent3D block{0, 0, 0};
        u32 pitch;
    };
    u32 layer_stride = 0;
    u32 maybe_unaligned_layer_stride = 0;
    u32 num_samples = 1;
    u32 tile_width_spacing = 0;
    bool native_tiling = false;
    bool rescaleable = false;
    bool downscaleable = false;
    bool forced_flushed = false;
    bool dma_downloaded = false;
    bool is_sparse = false;
};

/// A TIC entry read from guest memory as the texture cache reads it (docs/critical-path-study.md 10.171 item 3 and 10.172
/// item 1): the view header (TextureViewHeader: on native tiling the layer base bits are not a layer prefix), the image
/// info built from that header and the image's address. One helper for the cache (CreateImageView) and the back thread's
/// posted dispatch (TryPostDispatch), so both name the same range: the raw entry asserted Texture3D's BaseLayer() == 0
/// and named another address and size on native titles (10.170).
struct TextureEntryImage {
    TICEntry config;
    ImageInfo info;
    GPUVAddr image_address;
};

[[nodiscard]] inline TextureEntryImage ResolveTextureEntry(const TICEntry& raw_config, bool native) {
    const TICEntry config = TextureViewHeader(raw_config, native);
    const ImageInfo info(config);
    return {config, info, TextureImageAddress(config, info.type == ImageType::Buffer, info.layer_stride)};
}

} // namespace VideoCommon

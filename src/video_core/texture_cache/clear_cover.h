// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>

// "The clear covers the image" (docs/gpu-contract-inventory.md 7.10.8 and 7.10.11, step 1).
//
// A render target that is created because a clear is about to be recorded on it, and that the clear writes whole, does
// not need the bytes the guest memory had: every one of them is overwritten before anything reads the image. The
// texture cache asks this once, when it creates the image, and never again: there is no mark kept on the image.
//
// Any doubt is "does not cover", and the image is then created and uploaded as before. Pure on purpose (only integers,
// no register, no cache): tools/clear-cover-harness builds this file alone.
namespace VideoCommon::ClearCover {

/// The value of the front stencil write mask with which a clear writes every stencil bit.
inline constexpr std::uint32_t WholeStencilMask = 0xFF;

/// What one clear writes, as the backend's Clear is going to record it. The rasterizer fills it from the registers
/// its own Clear reads, before it asks the cache for the render targets.
struct Clear {
    bool color_all_channels{};     ///< R, G, B and A are all written
    std::uint32_t color_index{};   ///< The one color target the clear writes
    bool depth{};                  ///< Z is written
    bool stencil{};                ///< S is written
    std::uint32_t stencil_mask{};  ///< Front stencil write mask
    /// The rectangle the backend limits the clear to, in texels of the unscaled target, half open. Without a limit
    /// the backend gives a rectangle that contains any image; when it cannot tell, or when the clear it records may
    /// not be executed (rasterizer discard, host conditional rendering), an empty one.
    std::int64_t x0{}, y0{}, x1{}, y1{};
    std::uint32_t base_layer{};    ///< First layer the clear reaches
    std::uint32_t layer_count{};   ///< How many
};

/// The area every bound target has, which is what a clear without a scissor reaches (the surface clip and the
/// smallest bound target). The cache fills it; zero when it cannot tell.
struct Area {
    std::uint32_t width{};
    std::uint32_t height{};
};

/// The image about to be created, and where it is bound.
struct Target {
    bool is_depth_stencil{};      ///< Bound as the depth buffer (otherwise as the color target `color_index`)
    std::uint32_t color_index{};
    bool has_depth{};             ///< Aspects of its format
    bool has_stencil{};
    std::uint32_t width{};
    std::uint32_t height{};
    std::uint32_t depth{};        ///< Above 1 for a 3D image
    std::uint32_t levels{};
    std::uint32_t layers{};
    std::uint32_t samples{};
};

enum class Verdict : std::uint8_t {
    Covers,
    ChannelOrAspect, ///< The clear does not write this target, or not every channel or aspect of it
    LayersOrLevels,  ///< More than one level, a 3D image, or a layer the clear does not reach
    Area,            ///< The area leaves texels out, is not known in texels (several samples), or may not be written
    Count,
};

/// Whether the clear writes every byte of every texel of the target.
[[nodiscard]] constexpr Verdict Evaluate(const Clear& clear, const Area& area, const Target& target) {
    if (target.is_depth_stencil) {
        if (!target.has_depth && !target.has_stencil) {
            return Verdict::ChannelOrAspect;
        }
        if (target.has_depth && !clear.depth) {
            return Verdict::ChannelOrAspect;
        }
        if (target.has_stencil && (!clear.stencil || clear.stencil_mask != WholeStencilMask)) {
            return Verdict::ChannelOrAspect;
        }
    } else if (!clear.color_all_channels || clear.color_index != target.color_index) {
        return Verdict::ChannelOrAspect;
    }
    if (target.levels != 1 || target.depth != 1 || target.layers == 0) {
        return Verdict::LayersOrLevels;
    }
    if (clear.base_layer != 0 || clear.layer_count < target.layers) {
        return Verdict::LayersOrLevels;
    }
    if (target.samples != 1 || target.width == 0 || target.height == 0) {
        return Verdict::Area;
    }
    if (clear.x0 > 0 || clear.y0 > 0 || clear.x1 < std::int64_t{target.width} ||
        clear.y1 < std::int64_t{target.height}) {
        return Verdict::Area;
    }
    if (area.width < target.width || area.height < target.height) {
        return Verdict::Area;
    }
    return Verdict::Covers;
}

/// Whether the guest range [inner_begin, inner_end) lies whole inside [outer_begin, outer_end). An empty or inverted
/// range is inside nothing.
[[nodiscard]] constexpr bool RangeInside(std::uint64_t inner_begin, std::uint64_t inner_end,
                                         std::uint64_t outer_begin, std::uint64_t outer_end) {
    return inner_begin < inner_end && outer_begin <= inner_begin && inner_end <= outer_end;
}

/// What the texture cache knows about a registered image that the discard of contained images (7.10.18, step 2) must
/// respect. Booleans only: the cache fills it from the image's flags (ImageFlagBits).
struct Candidate {
    bool sparse{};              ///< Non continuous submemory
    bool remapped{};            ///< Remapped
    bool asynchronous_decode{}; ///< Decoded off thread (AsynchronousDecode)
    bool decoding{};            ///< Work in flight right now (IsDecoding): async decode or the unswizzle queue
};

/// Whether the discard may take this image (and whether step 1 counts it). 7.10-B7: IsDecoding is not
/// AsynchronousDecode. QueueAsyncUnswizzle sets only IsDecoding and keeps the image id in `unswizzle_queue`, which
/// DeleteImage does not purge, so deleting such an image leaves the queue pointing at a freed or reused slot. Any
/// image with work in flight is left alone.
[[nodiscard]] constexpr bool Discardable(const Candidate& image) {
    return !image.sparse && !image.remapped && !image.asynchronous_decode && !image.decoding;
}

} // namespace VideoCommon::ClearCover

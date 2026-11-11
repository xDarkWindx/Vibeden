// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Pure layout of the GPU ASTC -> BC1/BC3 transcode (inventory 7.11.12, item 4): where each level's
// blocks land in the encoder's output buffer and the push constants of bc_encoder.comp. Shared by
// the Vulkan pass and tools/bc-encoder-harness so both serialize the constants the same way.

#pragma once

#include <algorithm>
#include <cstdint>

namespace VideoCommon::BcTranscode {

/// bc_encoder.comp's push constants, in declaration order.
struct EncoderParams {
    std::uint32_t blocks_x;
    std::uint32_t blocks_y;
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t bc3;
    std::uint32_t out_offset; ///< In 8-byte units (one BC1 block, half a BC3 block).
};
static_assert(sizeof(EncoderParams) == 24);

constexpr std::uint32_t BlockBytes(bool bc3) {
    return bc3 ? 16U : 8U;
}

constexpr std::uint32_t LevelExtent(std::uint32_t base, std::uint32_t level) {
    return std::max(base >> level, 1U);
}

/// Bytes of one level, every layer: ceil(w/4) * ceil(h/4) * layers * block bytes. This is the
/// tightly packed BC size the CPU path's converted_size_bytes also counts.
constexpr std::uint64_t LevelBytes(std::uint32_t width, std::uint32_t height, std::uint32_t layers,
                                   bool bc3) {
    return std::uint64_t{(width + 3) / 4} * ((height + 3) / 4) * layers * BlockBytes(bc3);
}

/// Offset of `level` in the output: the sizes of the levels before it, in level order.
constexpr std::uint64_t LevelOffset(std::uint32_t width, std::uint32_t height, std::uint32_t layers,
                                    std::uint32_t level, bool bc3) {
    std::uint64_t offset = 0;
    for (std::uint32_t i = 0; i < level; ++i) {
        offset += LevelBytes(LevelExtent(width, i), LevelExtent(height, i), layers, bc3);
    }
    return offset;
}

/// Total of all levels; the transcode refuses an image whose converted_size_bytes differs.
constexpr std::uint64_t TotalBytes(std::uint32_t width, std::uint32_t height, std::uint32_t layers,
                                   std::uint32_t levels, bool bc3) {
    return LevelOffset(width, height, layers, levels, bc3);
}

/// Constants for one level of `width` x `height` texels whose blocks start `offset_bytes` into the
/// bound output range. The offset is a whole number of BC1 blocks for both formats.
constexpr EncoderParams MakeEncoderParams(std::uint32_t width, std::uint32_t height, bool bc3,
                                          std::uint64_t offset_bytes) {
    return EncoderParams{
        .blocks_x = (width + 3) / 4,
        .blocks_y = (height + 3) / 4,
        .width = width,
        .height = height,
        .bc3 = bc3 ? 1U : 0U,
        .out_offset = static_cast<std::uint32_t>(offset_bytes / 8),
    };
}

} // namespace VideoCommon::BcTranscode

// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstring>
#include <vector>
#include "common/common_types.h"
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/pixfmt.h>
}

namespace FFmpeg {
// The existing native video converter consumes owned, tightly packed Y/Cb/Cr planes.
struct NativeAv1Frame {
    std::array<std::vector<u8>, 3> planes;
    std::array<u32, 3> widths{}, heights{};
    u32 bitdepth{8}, format{}, matrix{};
    bool full_range{};
    u64 submission_id{}, timestamp{};
};

inline bool CopyNativeAv1Frame(const AVFrame& source, NativeAv1Frame& out) {
    const bool nv12 = source.format == AV_PIX_FMT_NV12;
    if (source.width <= 0 || source.height <= 0 ||
        (!nv12 && source.format != AV_PIX_FMT_YUV420P && source.format != AV_PIX_FMT_YUVJ420P))
        return false;
    NativeAv1Frame frame;
    frame.widths = {u32(source.width), (u32(source.width) + 1) / 2, (u32(source.width) + 1) / 2};
    frame.heights = {u32(source.height), (u32(source.height) + 1) / 2, (u32(source.height) + 1) / 2};
    for (u32 plane = 0; plane < (nv12 ? 2U : 3U); ++plane) {
        const s64 stride = source.linesize[plane];
        const u64 row_bytes = u64{frame.widths[plane]} * (nv12 && plane == 1 ? 2 : 1);
        if (!source.data[plane] || u64(stride < 0 ? -stride : stride) < row_bytes) return false;
    }
    for (u32 plane = 0; plane < 3; ++plane) {
        frame.planes[plane].resize(size_t{frame.widths[plane]} * frame.heights[plane]);
        for (u32 row = 0; row < frame.heights[plane]; ++row) {
            auto* dst = frame.planes[plane].data() + size_t{row} * frame.widths[plane];
            const u32 input_plane = nv12 && plane ? 1 : plane;
            const auto* src = source.data[input_plane] + ptrdiff_t{row} * source.linesize[input_plane];
            if (nv12 && plane) {
                // Do not use swscale for an NV12 copy (Eglantine 78743f3 notes lost chroma in FFmpeg 6.1).
                for (u32 x = 0; x < frame.widths[plane]; ++x) dst[x] = src[x * 2 + plane - 1];
            } else {
                std::memcpy(dst, src, frame.widths[plane]);
            }
        }
    }
    frame.matrix = static_cast<u32>(source.colorspace);
    frame.full_range = source.color_range == AVCOL_RANGE_JPEG || source.format == AV_PIX_FMT_YUVJ420P;
    out = std::move(frame);
    return true;
}
} // namespace FFmpeg

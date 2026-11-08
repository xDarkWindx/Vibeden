// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "video_core/host1x/native_av1_frame.h"

namespace FFmpeg {
enum class NativeAv1Backend { Gav1, Ffmpeg, Invalid };
inline NativeAv1Backend ParseNativeAv1Backend(std::string_view value) {
    if (value.empty() || value == "gav1") return NativeAv1Backend::Gav1;
    if (value == "ffmpeg") return NativeAv1Backend::Ffmpeg;
    return NativeAv1Backend::Invalid;
}
// Adapts Eglantine 78743f3's nx2_video_decoder to our existing decode worker and planar output.
// One owner at a time: the worker, or the IPC thread after QuiesceAv1Decoding/worker join.
class NativeAv1Decoder {
public:
    explicit NativeAv1Decoder(bool hardware);
    ~NativeAv1Decoder();
    NativeAv1Decoder(const NativeAv1Decoder&) = delete;
    NativeAv1Decoder& operator=(const NativeAv1Decoder&) = delete;
    bool IsOpen() const;
    const std::string& Description() const;
    const std::string& Error() const;
    bool Decode(std::span<const u8> data, u64 submission, u64 timestamp, bool eos,
                std::vector<NativeAv1Frame>& frames);
    void Reset();
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace FFmpeg

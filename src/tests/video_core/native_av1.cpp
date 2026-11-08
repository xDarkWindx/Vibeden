// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include "video_core/host1x/native_av1_decoder.h"
#include "data/native_av1_fixture.h"
extern "C" {
#include <libavcodec/avcodec.h>
}

namespace {
void CheckClip(FFmpeg::NativeAv1Decoder& decoder) {
    size_t offset = 32;
    for (u32 index = 0; index < 3; ++index) {
        REQUIRE(offset + 12 <= NativeAv1Fixture.size());
        u32 size{};
        for (u32 i = 0; i < 4; ++i) size |= u32{NativeAv1Fixture[offset + i]} << (i * 8);
        offset += 12;
        REQUIRE(offset + size <= NativeAv1Fixture.size());
        std::vector<FFmpeg::NativeAv1Frame> frames;
        REQUIRE(decoder.Decode(std::span{NativeAv1Fixture}.subspan(offset, size), 20 + index, 900 + index * 500, false, frames));
        INFO(decoder.Error());
        REQUIRE(frames.size() == 1);
        const auto& frame = frames.front();
        REQUIRE(frame.submission_id == 20 + index);
        REQUIRE(frame.timestamp == 900 + index * 500);
        REQUIRE(frame.widths == std::array<u32, 3>{64, 32, 32});
        REQUIRE(frame.heights == std::array<u32, 3>{64, 32, 32});
        REQUIRE(frame.bitdepth == 8);
        REQUIRE(frame.format == 0);
        REQUIRE(frame.matrix == 1);
        REQUIRE_FALSE(frame.full_range);
        const std::array<u8, 3> expected{u8(20 + index * 80), u8(35 + index * 35), u8(210 - index * 20)};
        for (u32 p = 0; p < 3; ++p) {
            REQUIRE(frame.planes[p].size() == size_t{frame.widths[p]} * frame.heights[p]);
            REQUIRE(std::all_of(frame.planes[p].begin(), frame.planes[p].end(), [&](u8 b) { return b == expected[p]; }));
        }
        offset += size;
    }
    REQUIRE(offset == NativeAv1Fixture.size());
    std::vector<FFmpeg::NativeAv1Frame> drained;
    REQUIRE(decoder.Decode({}, 99, 9999, true, drained));
    REQUIRE(drained.empty()); // low-delay dav1d must not leave a picture behind the EOS marker
}
}

TEST_CASE("native AV1 backend selection keeps gav1 as default and rejects invalid values", "[native-av1]") {
    using namespace FFmpeg;
    REQUIRE(ParseNativeAv1Backend("") == NativeAv1Backend::Gav1);
    REQUIRE(ParseNativeAv1Backend("gav1") == NativeAv1Backend::Gav1);
    REQUIRE(ParseNativeAv1Backend("ffmpeg") == NativeAv1Backend::Ffmpeg);
    REQUIRE(ParseNativeAv1Backend("FFmpeg") == NativeAv1Backend::Invalid);
    REQUIRE(ParseNativeAv1Backend("ffmpeg ") == NativeAv1Backend::Invalid);
}

TEST_CASE("native AV1 copies planar and NV12 with padding odd dimensions negative strides and colour tags", "[native-av1]") {
    for (bool nv12 : {false, true}) for (bool reverse : {false, true}) {
        std::array<u8, 12> y{1,2,3,99,4,5,6,99,7,8,9,99};
        std::array<u8, 8> uv{21,31,22,32,23,33,24,34};
        std::array<u8, 6> u{21,22,99,23,24,99}, v{31,32,99,33,34,99};
        AVFrame av{};
        av.width = 3; av.height = 3;
        av.format = nv12 ? AV_PIX_FMT_NV12 : AV_PIX_FMT_YUV420P;
        av.colorspace = AVCOL_SPC_BT709;
        av.color_range = AVCOL_RANGE_JPEG;
        av.data[0] = y.data() + (reverse ? 8 : 0);
        av.linesize[0] = reverse ? -4 : 4;
        av.data[1] = nv12 ? uv.data() + (reverse ? 4 : 0) : u.data() + (reverse ? 3 : 0);
        av.linesize[1] = reverse ? (nv12 ? -4 : -3) : (nv12 ? 4 : 3);
        av.data[2] = v.data() + (reverse ? 3 : 0);
        av.linesize[2] = reverse ? -3 : 3;
        FFmpeg::NativeAv1Frame frame;
        REQUIRE(FFmpeg::CopyNativeAv1Frame(av, frame));
        REQUIRE(frame.planes[0] == (reverse ? std::vector<u8>{7,8,9,4,5,6,1,2,3} : std::vector<u8>{1,2,3,4,5,6,7,8,9}));
        REQUIRE(frame.planes[1] == (reverse ? std::vector<u8>{23,24,21,22} : std::vector<u8>{21,22,23,24}));
        REQUIRE(frame.planes[2] == (reverse ? std::vector<u8>{33,34,31,32} : std::vector<u8>{31,32,33,34}));
        REQUIRE(frame.widths == std::array<u32,3>{3,2,2});
        REQUIRE(frame.heights == std::array<u32,3>{3,2,2});
        REQUIRE(frame.matrix == 1);
        REQUIRE(frame.full_range);
    }
}

TEST_CASE("native AV1 refuses invalid layouts without publishing a partial picture", "[native-av1]") {
    std::array<u8, 16> data{};
    AVFrame av{};
    av.width=4; av.height=2; av.format=AV_PIX_FMT_NV12;
    av.data[0]=data.data(); av.data[1]=data.data()+8;
    av.linesize[0]=4; av.linesize[1]=3; // chroma row needs four bytes
    FFmpeg::NativeAv1Frame out;
    out.planes[0]={77};
    REQUIRE_FALSE(FFmpeg::CopyNativeAv1Frame(av,out));
    REQUIRE(out.planes[0] == std::vector<u8>{77});
    av.linesize[1]=4; av.format=AV_PIX_FMT_YUV420P10LE;
    REQUIRE_FALSE(FFmpeg::CopyNativeAv1Frame(av,out));
    av.format=AV_PIX_FMT_NV12; av.height=0;
    REQUIRE_FALSE(FFmpeg::CopyNativeAv1Frame(av,out));
    av.height=2; av.data[1]=nullptr;
    REQUIRE_FALSE(FFmpeg::CopyNativeAv1Frame(av,out));
}

TEST_CASE("native AV1 dav1d decodes real packets with values metadata EOS reset and explicit errors", "[native-av1]") {
    FFmpeg::NativeAv1Decoder decoder{false};
    INFO(decoder.Error());
#ifndef VIBEDEN_TEST_REQUIRES_AV1_PACKAGE
    // O1g-B1: only the ffmpeg-ci-av1 package promises libdav1d. Any other FFmpeg (system, external build, earlier
    // package) may lack it; there the decoder must either open or refuse with a reason, never fail silently.
    REQUIRE((decoder.IsOpen() || !decoder.Error().empty()));
#else
    REQUIRE(decoder.IsOpen());
    REQUIRE(decoder.Description().find("libdav1d") != std::string::npos);
    CheckClip(decoder);
    CheckClip(decoder); // EOS reset, then restart from a keyframe
    decoder.Reset();
    std::vector<FFmpeg::NativeAv1Frame> frames;
    REQUIRE_FALSE(decoder.Decode({},0,0,false,frames));
    REQUIRE_FALSE(decoder.Error().empty());
    const std::array<u8,8> corrupt{255,255,255,255,255,255,255,255};
    REQUIRE_FALSE(decoder.Decode(corrupt,1,2,false,frames));
    REQUIRE_FALSE(decoder.Error().empty());
    REQUIRE(frames.empty());
    decoder.Reset();
    CheckClip(decoder);
#endif
}

TEST_CASE("native AV1 GPU selection reports unavailable hardware or decodes on hardware", "[native-av1]") {
    FFmpeg::NativeAv1Decoder decoder{true};
    if (decoder.IsOpen()) {
        REQUIRE(decoder.Description().find("hardware:") != std::string::npos);
        CheckClip(decoder);
    } else {
        REQUIRE_FALSE(decoder.Error().empty());
    }
}

TEST_CASE("native AV1 package retains the VIC decoders and their hardware configurations", "[native-av1]") {
    for (const auto id : {AV_CODEC_ID_H264, AV_CODEC_ID_VP8, AV_CODEC_ID_VP9}) {
        const auto* codec = avcodec_find_decoder(id);
#ifdef VIBEDEN_TEST_REQUIRES_AV1_PACKAGE
        REQUIRE(codec != nullptr);
        REQUIRE(avcodec_get_hw_config(codec, 0) != nullptr);
#else
        // O1g-B1: hardware configurations depend on the development packages found at build time; here the codec may
        // lack them. A configuration that exists must be well formed.
        if (codec != nullptr) {
            const auto* config = avcodec_get_hw_config(codec, 0);
            CHECK((config == nullptr || config->pix_fmt != AV_PIX_FMT_NONE));
        } else {
            CHECK(codec == nullptr);
        }
#endif
    }
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <cstring>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "core/hle/service/am/service/native_video_codec_name.h"
#include "core/hle/service/am/service/native_video_input_queue.h"

namespace {
using namespace Service::AM;

std::vector<u8> Bytes(std::string_view text, size_t total, bool terminate = true) {
    std::vector<u8> out(total, 0xAA); // padding that is not zero: only the first zero ends the name
    std::memcpy(out.data(), text.data(), std::min(text.size(), total));
    if (terminate && text.size() < total) out[text.size()] = 0;
    return out;
}
} // namespace

TEST_CASE("The codec name is read up to the first zero, with any padding", "[native-video-name]") {
    for (const size_t total : {10U, 11U, 16U, 64U, 256U}) {
        auto av1 = Bytes("video/av1", total);
        if (total > 10) std::fill(av1.begin() + 10, av1.end(), u8{0});
        const auto parsed = ParseVideoCodecName(av1);
        REQUIRE(parsed.codec == VideoCodecName::Av1);
        REQUIRE(parsed.terminated);
        REQUIRE(parsed.text == "video/av1");
    }
    // Junk after the terminator, as a buffer that was not cleared.
    REQUIRE(ParseVideoCodecName(Bytes("video/vp9", 32)).codec == VideoCodecName::Vp9);
}

TEST_CASE("The AV1 synonyms and the other names are recognized", "[native-video-name]") {
    REQUIRE(ParseVideoCodecName(Bytes("video/av01", 16)).codec == VideoCodecName::Av1);
    REQUIRE(ParseVideoCodecName(Bytes("video/av1", 10)).codec == VideoCodecName::Av1);
    REQUIRE(ParseVideoCodecName(Bytes("video/vp8", 10)).codec == VideoCodecName::Vp8);
    REQUIRE(ParseVideoCodecName(Bytes("video/avc", 10)).codec == VideoCodecName::H264);
    REQUIRE(ParseVideoCodecName(Bytes("video/hevc", 11)).codec == VideoCodecName::Hevc);
}

TEST_CASE("Unknown, prefix and extended names are not a codec", "[native-video-name]") {
    for (const char* name : {"", "video/", "video/av", "video/av10", "video/av1x", "video/vp90", "Video/AV1", "audio/av1", "video/h264"}) {
        INFO(name);
        REQUIRE(ParseVideoCodecName(Bytes(name, 32)).codec == VideoCodecName::Unknown);
    }
    REQUIRE(ParseVideoCodecName(std::span<const u8>{}).codec == VideoCodecName::Unknown);
}

TEST_CASE("A name without a terminator is the whole buffer and is reported as such", "[native-video-name]") {
    auto exact = Bytes("video/av1", 9, false);
    const auto parsed = ParseVideoCodecName(exact);
    REQUIRE(parsed.codec == VideoCodecName::Av1);
    REQUIRE_FALSE(parsed.terminated);
    REQUIRE(DescribeVideoCodecBuffer(exact).find("no terminator") != std::string::npos);
    // A longer unterminated buffer that merely starts with a name is not that name.
    auto longer = Bytes("video/av1", 12, false);
    REQUIRE(ParseVideoCodecName(longer).codec == VideoCodecName::Unknown);
}

TEST_CASE("The refusal text carries the name, the first bytes and no raw control characters", "[native-video-name]") {
    const std::vector<u8> weird{'v', 'i', 0x01, 'x', 0};
    const auto text = DescribeVideoCodecBuffer(weird);
    REQUIRE(text.find("name \"vi.x\"") != std::string::npos);
    REQUIRE(text.find("head=766901780" "0") != std::string::npos);
    const auto hevc = DescribeVideoCodecBuffer(Bytes("video/hevc", 12));
    REQUIRE(hevc.find("video/hevc") != std::string::npos);
    REQUIRE(DescribeVideoCodecBuffer(std::span<const u8>{}).find("head=") != std::string::npos);
}

TEST_CASE("The Configure failure text names the result, the reason, the initialization and the buffer", "[native-video-name]") {
    const auto buffer = Bytes("video/hevc", 12);
    const auto text = FormatConfigureFailure(0xA4u, "name not supported", "AV1 (libgav1)", std::span<const u8>{buffer}, "unused");
    REQUIRE(text.find("result=0xa4,") != std::string::npos);
    REQUIRE(text.find("reason: name not supported;") != std::string::npos);
    REQUIRE(text.find("initialization: AV1 (libgav1);") != std::string::npos);
    REQUIRE(text.find("name \"video/hevc\", head=766964656f2f68657663") != std::string::npos);
    REQUIRE(text.find(", 12 bytes") != std::string::npos);
    REQUIRE(text.find("not read") == std::string::npos);
}

TEST_CASE("A Configure failure without a buffer says it was not read, and why", "[native-video-name]") {
    const auto text = FormatConfigureFailure(0x27Au, "not initialized", "none", std::nullopt, "refused before the buffer");
    REQUIRE(text.find("result=0x27a,") != std::string::npos);
    REQUIRE(text.find("reason: not initialized;") != std::string::npos);
    REQUIRE(text.find("initialization: none;") != std::string::npos);
    REQUIRE(text.find("buffer: not read (refused before the buffer)") != std::string::npos);
    REQUIRE(text.find("name \"") == std::string::npos);
    REQUIRE(text.find("bytes") == std::string::npos);
}

TEST_CASE("The Configure failure result is printed in full hexadecimal", "[native-video-name]") {
    for (const auto& [value, expected] : {std::pair<u32, const char*>{0, "0x0,"}, {0x10, "0x10,"}, {0x1, "0x1,"},
                                          {0xFFFFFFFFu, "0xffffffff,"}, {0x80000001u, "0x80000001,"}, {0x20001, "0x20001,"}}) {
        INFO(expected);
        REQUIRE(FormatConfigureFailure(value, "r", "i", std::nullopt, "w").find(expected) != std::string::npos);
    }
}

TEST_CASE("A Configure failure with an empty buffer still reports the buffer", "[native-video-name]") {
    const auto text = FormatConfigureFailure(1, "r", "i", std::span<const u8>{}, "w");
    REQUIRE(text.find("buffer: name \"\"") != std::string::npos);
    REQUIRE(text.find(", 0 bytes") != std::string::npos);
}

TEST_CASE("H.264 extradata detection recognizes Annex B and avcC and refuses MIME or junk", "[native-video-name]") {
    const std::vector<u8> annexb_4{0x00, 0x00, 0x00, 0x01, 0x67, 0x4d, 0x40, 0x28};
    const std::vector<u8> annexb_3{0x00, 0x00, 0x01, 0x67, 0x4d};
    const std::vector<u8> avcc{0x01, 0x4d, 0x40, 0x28, 0xff, 0xe1, 0x00, 0x10};
    REQUIRE(IsH264Extradata(annexb_4));
    REQUIRE(IsH264Extradata(annexb_3));
    REQUIRE(IsH264Extradata(avcc));

    const std::vector<u8> forbidden_bit{0x00, 0x00, 0x00, 0x01, 0x87};
    const std::vector<u8> bad_nal{0x00, 0x00, 0x00, 0x01, 0x00};
    const std::vector<u8> avcc_zero_sps{0x01, 0x4d, 0x40, 0x28, 0xff, 0xe0, 0x00};
    REQUIRE_FALSE(IsH264Extradata(std::span<const u8>{}));
    REQUIRE_FALSE(IsH264Extradata(Bytes("video/vp9", 10)));
    REQUIRE_FALSE(IsH264Extradata(Bytes("video/hevc", 11)));
    REQUIRE_FALSE(IsH264Extradata(forbidden_bit));
    REQUIRE_FALSE(IsH264Extradata(bad_nal));
    REQUIRE_FALSE(IsH264Extradata(avcc_zero_sps));
}

TEST_CASE("NativeVideoInputQueue holds refused packets for callers that ignore busy and deduplicates retries",
          "[native-video-name]") {
    NativeVideoInputQueue q;
    u64 next_id = 1;
    u64 assigned = 0;
    bool promoted = false;
    constexpr u64 MaxBytes = 1 << 20;
    for (u64 i = 0; i < NativeVideoInputQueue::RefuseAt; ++i) {
        REQUIRE(q.Submit({u8(i)}, i * 16667, false, MaxBytes, next_id, assigned, promoted));
        REQUIRE_FALSE(promoted);
        REQUIRE(assigned == i + 1);
    }
    REQUIRE_FALSE(q.HasRoom(MaxBytes));

    // Refused packet is held; retrying the exact same packet after room opens does not duplicate it.
    REQUIRE_FALSE(q.Submit({0xAA, 0xBB}, 900, false, MaxBytes, next_id, assigned, promoted));
    REQUIRE_FALSE(promoted);
    (void)q.Pop();
    REQUIRE(q.HasRoom(MaxBytes));
    REQUIRE(q.Submit({0xAA, 0xBB}, 900, false, MaxBytes, next_id, assigned, promoted));
    REQUIRE_FALSE(promoted);
    REQUIRE(q.PreservedRefusedCount() == 0);
    REQUIRE(q.Size() == NativeVideoInputQueue::RefuseAt);

    // Caller that ignores busy and sends a new packet has the refused packet preserved ahead of it.
    REQUIRE_FALSE(q.Submit({0x11}, 1000, false, MaxBytes, next_id, assigned, promoted));
    REQUIRE_FALSE(q.Submit({0x22}, 1016, false, MaxBytes, next_id, assigned, promoted));
    REQUIRE(promoted);
    REQUIRE(q.PreservedRefusedCount() == 1);
    // EOS is never refused and also flushes the held packet ahead of it.
    REQUIRE(q.Submit({}, 1033, true, MaxBytes, next_id, assigned, promoted));
    REQUIRE(promoted);
    REQUIRE(q.PreservedRefusedCount() == 2);

    std::vector<u64> timestamps;
    while (!q.Empty()) {
        timestamps.push_back(q.Pop().timestamp);
    }
    REQUIRE(q.PendingBytes() == 0);
    REQUIRE(timestamps.size() == NativeVideoInputQueue::RefuseAt + 3);
    REQUIRE(timestamps[timestamps.size() - 3] == 1000);
    REQUIRE(timestamps[timestamps.size() - 2] == 1016);
    REQUIRE(timestamps[timestamps.size() - 1] == 1033);
}

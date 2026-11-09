// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <cstring>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "core/hle/service/am/service/native_video_codec_name.h"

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

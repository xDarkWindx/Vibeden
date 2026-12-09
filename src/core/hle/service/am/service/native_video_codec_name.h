// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "common/common_types.h"

namespace Service::AM {

/// Codecs a game can name in the Configure (101) buffer of the native video decoder. Av1, Vp9, Vp8 and H264
/// are decoded here; Hevc is recognized so that a refusal can say what was asked.
enum class VideoCodecName { Unknown, Av1, Vp9, Vp8, H264, Hevc };

/// Whether a Configure (101) buffer carries raw H.264 codec-specific data (Annex B 3/4-byte start code
/// followed by a valid NAL header, or an avcC decoder configuration record) rather than a MIME name.
/// Ported from zortos293/lichii (nx2, cc549b0, nx2_video_decoder.cpp IsH264Stream).
[[nodiscard]] inline bool IsH264Extradata(std::span<const u8> buffer) {
    if (buffer.size() >= 4 && buffer[0] == 0 && buffer[1] == 0 && buffer[2] == 1) {
        const u8 nal_type = buffer[3] & 0x1Fu;
        return (buffer[3] & 0x80u) == 0 && nal_type >= 1 && nal_type <= 23;
    }
    if (buffer.size() >= 5 && buffer[0] == 0 && buffer[1] == 0 && buffer[2] == 0 && buffer[3] == 1) {
        const u8 nal_type = buffer[4] & 0x1Fu;
        return (buffer[4] & 0x80u) == 0 && nal_type >= 1 && nal_type <= 23;
    }
    if (buffer.size() >= 7 && buffer[0] == 1 && (buffer[4] & 0xFCu) == 0xFCu &&
        (buffer[5] & 0xE0u) == 0xE0u && (buffer[5] & 0x1Fu) > 0) {
        return true;
    }
    return false;
}

struct ParsedVideoCodecName {
    VideoCodecName codec{VideoCodecName::Unknown};
    std::string_view text; ///< the name: up to the first zero byte, or the whole buffer without one
    bool terminated{};     ///< whether a zero byte ended it
};

/// Reads the codec name the way the reference decoders do (up to the first zero byte), so a buffer padded
/// beyond the name, or with a different length than "name\0", still names its codec.
[[nodiscard]] inline ParsedVideoCodecName ParseVideoCodecName(std::span<const u8> buffer) {
    const auto end = std::find(buffer.begin(), buffer.end(), u8{0});
    ParsedVideoCodecName parsed;
    parsed.text = std::string_view{reinterpret_cast<const char*>(buffer.data()),
                                   static_cast<size_t>(end - buffer.begin())};
    parsed.terminated = end != buffer.end();
    if (parsed.text == "video/av1" || parsed.text == "video/av01") {
        parsed.codec = VideoCodecName::Av1;
    } else if (parsed.text == "video/vp9") {
        parsed.codec = VideoCodecName::Vp9;
    } else if (parsed.text == "video/vp8") {
        parsed.codec = VideoCodecName::Vp8;
    } else if (parsed.text == "video/avc") {
        parsed.codec = VideoCodecName::H264;
    } else if (parsed.text == "video/hevc") {
        parsed.codec = VideoCodecName::Hevc;
    }
    return parsed;
}

/// Text for a refusal log: the name as text (non printable bytes as '.') and the first bytes in hex.
[[nodiscard]] inline std::string DescribeVideoCodecBuffer(std::span<const u8> buffer) {
    static constexpr char Hex[] = "0123456789abcdef";
    const auto parsed = ParseVideoCodecName(buffer);
    std::string out = "name \"";
    for (const char c : parsed.text.substr(0, 64)) {
        out += (c >= 0x20 && c < 0x7f) ? c : '.';
    }
    out += "\", head=";
    for (size_t i = 0; i < std::min<size_t>(buffer.size(), 16); ++i) {
        out += Hex[buffer[i] >> 4];
        out += Hex[buffer[i] & 15];
    }
    out += parsed.terminated ? "" : ", no terminator";
    return out;
}

/// The Warning every failed Configure (101) logs, built from what the failing branch knew (V1-B1): the result code, the
/// reason, the initialization the decoder is in, and either the name buffer (name, first bytes, size) or the statement
/// that it was not read and why. Pure, so the text is tested; Configure keeps one exit point that calls it.
[[nodiscard]] inline std::string FormatConfigureFailure(u32 result_raw, std::string_view reason,
                                                        std::string_view initialization,
                                                        std::optional<std::span<const u8>> buffer,
                                                        std::string_view buffer_not_read_because) {
    static constexpr char Hex[] = "0123456789abcdef";
    std::string out = "native video Configure failed: result=0x";
    bool started = false;
    for (int shift = 28; shift >= 0; shift -= 4) {
        const u32 digit = (result_raw >> shift) & 15;
        if (digit != 0 || started || shift == 0) {
            out += Hex[digit];
            started = true;
        }
    }
    out += ", reason: ";
    out += reason;
    out += "; initialization: ";
    out += initialization;
    out += "; buffer: ";
    if (buffer) {
        out += DescribeVideoCodecBuffer(*buffer);
        out += ", ";
        out += std::to_string(buffer->size());
        out += " bytes";
    } else {
        out += "not read (";
        out += buffer_not_read_because;
        out += ")";
    }
    return out;
}

} // namespace Service::AM

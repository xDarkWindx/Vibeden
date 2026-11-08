// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Pure parts of the Switch 2 sound mixer ("audsmx:u") and virtual device ("auddmg:u") services: the arithmetic of the
// stream ring in the game's memory, the range checks that keep the service inside it, the PCM conversion and the
// virtual output device property block. No kernel, memory or sink types here, so the harness in
// tools/nx2-audio-harness builds this header alone. The service objects are in nx2_audio_services.h.
//
// Origin of the protocol facts (command layouts, ring index offsets, property block layout, sample type numbers):
// Eglantine-Community/Eglantine @ 78743f3, src/core/hle/service/audio/nx2_audio_device_manager.h (itself derived from
// the Eden project, GPL-3.0-or-later). Where that file only guessed, the comment here says "assumption". The code is
// written for Vibeden: the checks, the shared stream list and the split between pure and service code are ours.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

#include "common/common_types.h"

namespace Service::Audio::Nx2Sysmix {

// The ring lives in a buffer the game owns. Indices are in frames, modulo (frames + 1): one slot stays empty so a full
// ring is told from an empty one.
constexpr u64 ReadIndexOffset = 0x44;    // written by the system (us)
constexpr u64 WriteIndexOffset = 0x1004; // written by the game
constexpr u64 DataOffset = 0x1040;
constexpr u64 DataOffsetExtendedFlag = 0x80; // assumption: open flag bit 0 moves the data by 0x80
constexpr u64 MinBufferSize = WriteIndexOffset + sizeof(u32);

constexpr u32 MaxFrames = 48000;
constexpr u32 MaxChannels = 8;

// Assumption (reference): sample type 2 is PCM16 and 5 is float32. Any other type is accepted as a stream that is
// drained without producing sound, and says so in the log.
constexpr u32 SampleTypePcm16 = 2;
constexpr u32 SampleTypeFloat32 = 5;

constexpr std::size_t NameSize = 0x100;
constexpr std::size_t PropertyBlockSize = 0x228;

[[nodiscard]] constexpr u32 SampleBytes(u32 sample_type) {
    return sample_type == SampleTypeFloat32 ? 4 : sample_type == SampleTypePcm16 ? 2 : 0;
}

[[nodiscard]] constexpr u64 DataOffsetFor(u32 open_flags) {
    return DataOffset + ((open_flags & 1) ? DataOffsetExtendedFlag : 0);
}

[[nodiscard]] constexpr u32 Capacity(u32 frames) {
    return frames + 1;
}

// What the service needs from CreateStream to touch the ring without leaving the buffer: no address wrap, room for
// both index words, indices 4-byte aligned. The reference documents a 4 KiB alignment of address and size; it is
// not enforced here because refusing a call the game really makes would stop the boot, and nothing below depends on it.
[[nodiscard]] constexpr bool IsBufferUsable(u64 buffer, u64 size) {
    return size >= MinBufferSize && buffer + size >= buffer && (buffer % 4) == 0;
}

// What OpenStream may ask for. When the sample type is known, the whole ring (frames + 1 slots) must fit the buffer.
[[nodiscard]] constexpr bool IsOpenValid(u32 sample_type, u32 channels, u32 frames, u64 data_offset,
                                         u64 buffer_size) {
    if (frames == 0 || frames > MaxFrames || channels == 0 || channels > MaxChannels) {
        return false;
    }
    const u32 bytes = SampleBytes(sample_type);
    return bytes == 0 || data_offset + u64{Capacity(frames)} * channels * bytes <= buffer_size;
}

// The channels a sink gets. Mono is played on both sides.
[[nodiscard]] constexpr bool IsOutputSupported(u32 sample_type, u32 channels, u32 sample_rate) {
    return SampleBytes(sample_type) != 0 && sample_rate == 48000 &&
           (channels == 1 || channels == 2 || channels == 6);
}

[[nodiscard]] constexpr u32 OutputChannels(u32 channels) {
    return channels == 1 ? 2 : channels;
}

[[nodiscard]] constexpr bool AreIndicesValid(u32 write, u32 read, u32 capacity) {
    return write < capacity && read < capacity;
}

[[nodiscard]] constexpr u32 FilledFrames(u32 write, u32 read, u32 capacity) {
    return (write + capacity - read) % capacity;
}

[[nodiscard]] constexpr u32 FreeFrames(u32 filled, u32 capacity) {
    return capacity - 1 - filled;
}

// Whole frames owed for one timer interval; the fraction stays in `accumulator`.
[[nodiscard]] inline u32 TakeOwedFrames(double& accumulator, u32 sample_rate, double interval_seconds) {
    accumulator += sample_rate * interval_seconds;
    const auto owed = static_cast<u32>(accumulator);
    accumulator -= owed;
    return owed;
}

// A read of `count` frames starting at `read` is at most two pieces: up to the end of the ring, then from its start.
struct SplitRead {
    u32 first;
    u32 second;
};

[[nodiscard]] constexpr SplitRead SplitRingRead(u32 read, u32 count, u32 capacity) {
    const u32 first = std::min(count, capacity - read);
    return {first, count - first};
}

// Converts `taken` input frames (interleaved, `channels` wide, PCM16 or float32 as `sample_bytes` says) into `owed`
// frames of interleaved PCM16 for the sink. Frames beyond `taken` stay silent (an underrun plays silence). Returns
// the peak absolute sample of the converted frames, 0 when it is all silence.
inline s32 ConvertFrames(std::span<const u8> input, u32 taken, u32 channels, u32 sample_bytes, u32 owed,
                         std::vector<s16>& out) {
    const u32 output_channels = OutputChannels(channels);
    out.assign(std::size_t{owed} * output_channels, 0);
    s32 peak{};
    for (u32 frame = 0; frame < std::min(taken, owed); ++frame) {
        for (u32 channel = 0; channel < output_channels; ++channel) {
            const std::size_t source = std::size_t{frame} * channels + (channels == 1 ? 0 : channel);
            s16 sample{};
            if (sample_bytes == 4) {
                f32 value{};
                std::memcpy(&value, input.data() + source * 4, 4);
                if (std::isfinite(value)) {
                    const f32 scaled = std::clamp(value, -1.0f, 1.0f) * 32768.0f;
                    sample = static_cast<s16>(std::clamp(scaled, -32768.0f, 32767.0f));
                }
            } else {
                std::memcpy(&sample, input.data() + source * 2, 2);
            }
            out[std::size_t{frame} * output_channels + channel] = sample;
            peak = std::max(peak, std::abs(static_cast<s32>(sample)));
        }
    }
    return peak;
}

// Copies a name into a fixed 0x100-byte field, always leaving a terminating zero.
inline void CopyName(u8* out, std::string_view name) {
    std::memcpy(out, name.data(), std::min(name.size(), NameSize - 1));
}

// Virtual output device property block (command 401). Layout from the reference (the sdk reads the name, the channel
// count and the u64 at 0x218; Switch Sports failed with 2153-1604 when they were zero):
//   0x000 name (as asked)      0x100 u32 type = 3 (assumption)    0x104 u32 = 2 (assumption)
//   0x108 u32 channel count    0x10c u32 sample rate              0x110 physical output name
//   0x218 u64 latency in ns    0x220 u32 device id (CreateStream refuses 0)
// Vibeden plays everything through one stereo 48 kHz sink, so that is what the block says.
constexpr std::string_view VirtualDeviceName = "AudioVirtualOutput0";
constexpr std::string_view PhysicalDeviceName = "AudioTvOutput";
constexpr u32 DeviceChannels = 2;
constexpr u32 DeviceSampleRate = 48000;
constexpr u64 DeviceLatencyNs = 10'000'000;
constexpr u32 DeviceId = 1;

inline void BuildDeviceProperties(std::span<const u8> requested_name, std::array<u8, PropertyBlockSize>& block) {
    block.fill(0);
    std::memcpy(block.data(), requested_name.data(), std::min(requested_name.size(), NameSize - 1));
    const auto put32 = [&](std::size_t offset, u32 value) { std::memcpy(block.data() + offset, &value, 4); };
    put32(0x100, 3);
    put32(0x104, 2);
    put32(0x108, DeviceChannels);
    put32(0x10c, DeviceSampleRate);
    CopyName(block.data() + 0x110, PhysicalDeviceName);
    std::memcpy(block.data() + 0x218, &DeviceLatencyNs, sizeof(DeviceLatencyNs));
    put32(0x220, DeviceId);
}

} // namespace Service::Audio::Nx2Sysmix

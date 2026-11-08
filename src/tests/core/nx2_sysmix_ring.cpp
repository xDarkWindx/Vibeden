// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// O1c (docs/ocarina-plan.md): the pure parts of the Switch 2 sound mixer and virtual device services. The service objects
// (events, timer, sink, game memory) are not here: they need the kernel and compile only in the Windows build.

#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/hle/service/audio/nx2_sysmix_ring.h"

namespace N = Service::Audio::Nx2Sysmix;

namespace {
u32 Get32(const std::array<u8, N::PropertyBlockSize>& block, std::size_t offset) {
    u32 value;
    std::memcpy(&value, block.data() + offset, 4);
    return value;
}
std::span<const u8> Bytes(const std::vector<u8>& v) {
    return {v.data(), v.size()};
}
} // namespace

TEST_CASE("nx2 sysmix: ring fill level wraps modulo frames + 1", "[nx2-audio]") {
    const u32 capacity = N::Capacity(4); // 5 slots, 4 usable
    REQUIRE(N::FilledFrames(0, 0, capacity) == 0);
    REQUIRE(N::FreeFrames(0, capacity) == 4);
    REQUIRE(N::FilledFrames(4, 0, capacity) == 4); // full
    REQUIRE(N::FreeFrames(4, capacity) == 0);
    REQUIRE(N::FilledFrames(1, 3, capacity) == 3); // wrapped: slots 3, 4, 0
    REQUIRE(N::FilledFrames(3, 3, capacity) == 0);
}

TEST_CASE("nx2 sysmix: indices at or past the capacity are invalid", "[nx2-audio]") {
    REQUIRE(N::AreIndicesValid(4, 4, 5));
    REQUIRE_FALSE(N::AreIndicesValid(5, 0, 5));
    REQUIRE_FALSE(N::AreIndicesValid(0, 5, 5));
}

TEST_CASE("nx2 sysmix: a ring read is at most two pieces", "[nx2-audio]") {
    const auto none = N::SplitRingRead(2, 0, 5);
    REQUIRE((none.first == 0 && none.second == 0));
    const auto whole = N::SplitRingRead(1, 3, 5);
    REQUIRE((whole.first == 3 && whole.second == 0));
    const auto edge = N::SplitRingRead(2, 3, 5); // ends exactly at the end of the ring
    REQUIRE((edge.first == 3 && edge.second == 0));
    const auto wrapped = N::SplitRingRead(3, 4, 5);
    REQUIRE((wrapped.first == 2 && wrapped.second == 2));
}

TEST_CASE("nx2 sysmix: the buffer must hold both index words and not wrap", "[nx2-audio]") {
    REQUIRE(N::IsBufferUsable(0x10000, 0x2000));
    REQUIRE(N::IsBufferUsable(0x10000, N::MinBufferSize));
    REQUIRE_FALSE(N::IsBufferUsable(0x10000, N::MinBufferSize - 1));
    REQUIRE_FALSE(N::IsBufferUsable(0x10000, 0));
    REQUIRE_FALSE(N::IsBufferUsable(0x10002, 0x2000)); // index words would be misaligned
    const u64 top = std::numeric_limits<u64>::max() - 0xfff;
    REQUIRE_FALSE(N::IsBufferUsable(top, 0x2000)); // buffer + size wraps
}

TEST_CASE("nx2 sysmix: OpenStream needs the whole ring inside the buffer", "[nx2-audio]") {
    const u64 offset = N::DataOffsetFor(0);
    REQUIRE(offset == 0x1040);
    REQUIRE(N::DataOffsetFor(1) == 0x10c0);
    // 100 frames, stereo PCM16: (100 + 1) * 2 * 2 = 404 bytes after the data offset
    const u64 exact = offset + 404;
    REQUIRE(N::IsOpenValid(N::SampleTypePcm16, 2, 100, offset, exact));
    REQUIRE_FALSE(N::IsOpenValid(N::SampleTypePcm16, 2, 100, offset, exact - 1));
    // float doubles the bytes per sample
    REQUIRE_FALSE(N::IsOpenValid(N::SampleTypeFloat32, 2, 100, offset, exact));
    REQUIRE(N::IsOpenValid(N::SampleTypeFloat32, 2, 100, offset, offset + 808));
    // the flag moves the data, so the same size can stop fitting
    REQUIRE_FALSE(N::IsOpenValid(N::SampleTypePcm16, 2, 100, N::DataOffsetFor(1), exact));
}

TEST_CASE("nx2 sysmix: OpenStream limits", "[nx2-audio]") {
    const u64 big = 1ull << 40;
    REQUIRE_FALSE(N::IsOpenValid(N::SampleTypePcm16, 2, 0, 0x1040, big));
    REQUIRE_FALSE(N::IsOpenValid(N::SampleTypePcm16, 2, N::MaxFrames + 1, 0x1040, big));
    REQUIRE(N::IsOpenValid(N::SampleTypePcm16, 2, N::MaxFrames, 0x1040, big));
    REQUIRE_FALSE(N::IsOpenValid(N::SampleTypePcm16, 0, 100, 0x1040, big));
    REQUIRE_FALSE(N::IsOpenValid(N::SampleTypePcm16, N::MaxChannels + 1, 100, 0x1040, big));
    // an unknown sample type is accepted (drained silently) as long as the shape is sane
    REQUIRE(N::IsOpenValid(7, 2, 100, 0x1040, 0x1100));
    REQUIRE_FALSE(N::IsOutputSupported(7, 2, 48000));
    REQUIRE_FALSE(N::IsOutputSupported(N::SampleTypePcm16, 2, 44100));
    REQUIRE_FALSE(N::IsOutputSupported(N::SampleTypePcm16, 4, 48000));
    REQUIRE(N::IsOutputSupported(N::SampleTypeFloat32, 6, 48000));
}

TEST_CASE("nx2 sysmix: owed frames carry their fraction", "[nx2-audio]") {
    double acc = 0;
    REQUIRE(N::TakeOwedFrames(acc, 48000, 0.005) == 240);
    // 44100 Hz in 5 ms ticks is 220.5 frames: over 200 ticks (one second) nothing may be lost or gained
    acc = 0;
    u64 total = 0;
    for (int i = 0; i < 200; ++i) {
        total += N::TakeOwedFrames(acc, 44100, 0.005);
    }
    REQUIRE(total == 44100);
}

TEST_CASE("nx2 sysmix: PCM16 passes through and the missing frames are silence", "[nx2-audio]") {
    const std::array<s16, 4> in{100, -200, 300, -400}; // two stereo frames
    std::vector<u8> bytes(sizeof(in));
    std::memcpy(bytes.data(), in.data(), sizeof(in));
    std::vector<s16> out;
    const s32 peak = N::ConvertFrames(Bytes(bytes), 2, 2, 2, 3, out);
    REQUIRE(out == std::vector<s16>{100, -200, 300, -400, 0, 0});
    REQUIRE(peak == 400);
}

TEST_CASE("nx2 sysmix: float is clamped, non finite is silence", "[nx2-audio]") {
    const std::array<f32, 6> in{0.5f, -0.5f, 2.0f, -3.0f, std::nanf(""), std::numeric_limits<f32>::infinity()};
    std::vector<u8> bytes(sizeof(in));
    std::memcpy(bytes.data(), in.data(), sizeof(in));
    std::vector<s16> out;
    const s32 peak = N::ConvertFrames(Bytes(bytes), 3, 2, 4, 3, out);
    REQUIRE(out == std::vector<s16>{16384, -16384, 32767, -32768, 0, 0});
    REQUIRE(peak == 32768);
}

TEST_CASE("nx2 sysmix: mono plays on both sides", "[nx2-audio]") {
    // The third sample is a guard: a mutant using channel 1 for mono reads it instead
    // of walking past the input. Only the first two frames are requested below.
    const std::array<s16, 3> in{7, -9, 1234};
    std::vector<u8> bytes(sizeof(in));
    std::memcpy(bytes.data(), in.data(), sizeof(in));
    std::vector<s16> out;
    N::ConvertFrames(Bytes(bytes), 2, 1, 2, 2, out);
    REQUIRE(out == std::vector<s16>{7, 7, -9, -9});
    REQUIRE(N::OutputChannels(1) == 2);
    REQUIRE(N::OutputChannels(6) == 6);
}

TEST_CASE("nx2 sysmix: an all-zero conversion reports no peak", "[nx2-audio]") {
    const std::vector<u8> bytes(8, 0);
    std::vector<s16> out;
    REQUIRE(N::ConvertFrames(Bytes(bytes), 2, 2, 2, 2, out) == 0);
}

TEST_CASE("nx2 sysmix: the device property block carries what the sdk reads", "[nx2-audio]") {
    const std::string asked = "AudioVirtualOutput0";
    const std::vector<u8> name(asked.begin(), asked.end());
    std::array<u8, N::PropertyBlockSize> block;
    block.fill(0xAA); // the builder must not leave stale bytes
    N::BuildDeviceProperties(Bytes(name), block);
    REQUIRE(std::string(reinterpret_cast<const char*>(block.data())) == asked);
    REQUIRE(Get32(block, 0x108) == 2);     // zero channels made a game fail with 2153-1604
    REQUIRE(Get32(block, 0x10c) == 48000);
    REQUIRE(std::string(reinterpret_cast<const char*>(block.data() + 0x110)) == "AudioTvOutput");
    u64 latency;
    std::memcpy(&latency, block.data() + 0x218, 8);
    REQUIRE(latency == N::DeviceLatencyNs);
    REQUIRE(Get32(block, 0x220) != 0); // CreateStream refuses a zero device id
    REQUIRE(block[0x19] == 0);         // padding after the name is zero
}

TEST_CASE("nx2 sysmix: a name longer than the field keeps its terminator", "[nx2-audio]") {
    const std::vector<u8> name(0x180, 'x');
    std::array<u8, N::PropertyBlockSize> block;
    block.fill(0xAA); // Removing the builder's clear must expose known bytes, never indeterminate data.
    N::BuildDeviceProperties(Bytes(name), block);
    REQUIRE(block[N::NameSize - 1] == 0);
    REQUIRE(block[N::NameSize - 2] == 'x');
    REQUIRE(Get32(block, 0x100) == 3); // the next field was not overwritten
}

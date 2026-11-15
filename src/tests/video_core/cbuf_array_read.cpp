// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// The bounded reads of constant buffer texture arrays (video_core/texture_cache/cbuf_array_read.h; docs/native-shader-
// gaps.md S18 D1, S18-B3, S18-D4). The memory past the bound size holds a marker, so a read past it shows.

#include <cstdint>
#include <cstring>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/texture_cache/cbuf_array_read.h"

namespace {
using namespace VideoCommon::CbufArrayRead;

constexpr std::uint8_t Marker = 0xee;

// A constant buffer of `bound` meaningful bytes (byte i holds i + 1), followed by marker bytes the guest did not bind.
std::vector<std::uint8_t> Memory(std::uint64_t bound, std::uint64_t total) {
    std::vector<std::uint8_t> memory(total, Marker);
    for (std::uint64_t i = 0; i < bound; ++i) memory[i] = static_cast<std::uint8_t>(i + 1);
    return memory;
}

std::uint32_t Word(const std::vector<std::uint8_t>& bytes, std::uint64_t offset) {
    std::uint32_t word;
    std::memcpy(&word, bytes.data() + offset, sizeof(word));
    return word;
}

std::vector<std::uint8_t> Block(const std::vector<std::uint8_t>& memory, std::uint64_t offset, std::uint64_t span,
                                std::uint64_t bound, std::uint64_t* past = nullptr) {
    std::vector<std::uint8_t> out(span, 0x55);
    const std::uint64_t zeroed = ReadBlock(out, offset, bound, [&](std::uint64_t at, std::uint8_t* dst, std::uint64_t n) {
        REQUIRE(at + n <= bound); // never a byte past the bound
        std::memcpy(dst, memory.data() + at, n);
    });
    if (past) *past = zeroed;
    return out;
}
} // namespace

TEST_CASE("A handle word reads only when it lies whole inside the bound constant buffer", "[cbuf-array-read]") {
    REQUIRE(WordInside(0, 4));
    REQUIRE(WordInside(60, 64));  // the last word
    REQUIRE_FALSE(WordInside(61, 64)); // partly past (S18-D4)
    REQUIRE_FALSE(WordInside(64, 64)); // the first word past
    REQUIRE_FALSE(WordInside(0, 0));
}

TEST_CASE("A block read copies the whole words inside the bound and zeroes the rest", "[cbuf-array-read]") {
    // An array of 1024 descriptors of stride 8 from byte 8 over a buffer of 64 bytes (the FE's 5 fragments read a
    // 1024-element array over a smaller bank 16).
    const auto memory = Memory(64, 8 + 8 * 1024);
    const std::uint64_t span = (1023ull << 3) + 4;
    std::uint64_t past{};
    const auto block = Block(memory, 8, span, 64, &past);
    REQUIRE(Word(block, 48) == Word(memory, 56)); // the element of the last word inside (bytes 56-59)
    REQUIRE(Word(block, 52) == Word(memory, 60)); // bytes 60-63, inside too
    REQUIRE(Word(block, 56) == 0);                // the first element past the bound
    for (std::uint64_t i = 56; i < span; ++i) REQUIRE(block[i] == 0);
    REQUIRE(past == span - 56);
}

TEST_CASE("A word partly past the bound reads as zero in the block reader as in the scalar one", "[cbuf-array-read]") {
    // Bound size 62: the word at 56 (bytes 56-59) is inside, the one at 60 (bytes 60-63) is not.
    const auto memory = Memory(62, 128);
    const auto block = Block(memory, 0, 68, 62);
    REQUIRE(Word(block, 56) == Word(memory, 56));
    REQUIRE(WordInside(56, 62));
    REQUIRE_FALSE(WordInside(60, 62));
    REQUIRE(Word(block, 60) == 0);
}

TEST_CASE("The sampler block of a separate sampler word follows its own bound", "[cbuf-array-read]") {
    // Texture words in one bank (bound 32) and sampler words in another (bound 16), read as two blocks.
    const auto textures = Memory(32, 64), samplers = Memory(16, 64);
    const auto texture_block = Block(textures, 0, 28, 32), sampler_block = Block(samplers, 0, 28, 16);
    REQUIRE(Word(texture_block, 24) == Word(textures, 24));
    REQUIRE(Word(sampler_block, 8) == Word(samplers, 8));
    REQUIRE(Word(sampler_block, 16) == 0);
    REQUIRE(Word(sampler_block, 24) == 0);
}

TEST_CASE("A changed bound size changes the block, so the memo of decoded arrays decodes it again", "[cbuf-array-read]") {
    const auto memory = Memory(128, 128);
    const auto small = Block(memory, 0, 60, 32), large = Block(memory, 0, 60, 64), again = Block(memory, 0, 60, 32);
    REQUIRE(small != large);
    REQUIRE(small == again);
    REQUIRE(Word(large, 40) == Word(memory, 40));
    REQUIRE(Word(small, 40) == 0);
}

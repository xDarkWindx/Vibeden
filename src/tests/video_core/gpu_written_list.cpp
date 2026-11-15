// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/gpu-produced-data-plan.md 15.13 step 5(c) with 15.15 step 3, against the real video_core/gpu_written_list.h.
// The oracle keeps, per device byte, the value the GPU wrote before the cut (A1) as the events happen; it never looks
// at the provenance nor at what is dirty. The composition must give, for each byte of the entry, A1 where the GPU wrote
// before the cut and the submitted byte elsewhere; without a copy from the submission, memory after the flush.

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/gpu_written_list.h"

namespace {
namespace L = VideoCommon::GpuWrittenList;
using u8 = std::uint8_t;
using u64 = std::uint64_t;

constexpr u64 DeviceBase = 0x100000;
constexpr u64 DeviceSize = 0x10000; // 16 pages

/// A tiny world: guest memory (what the CPU sees), the host GPU's copy of the same bytes, the pages of one GPU address
/// space, the provenance (never erased) and the oracle.
struct World {
    std::vector<u8> memory = std::vector<u8>(DeviceSize);
    std::vector<u8> gpu = std::vector<u8>(DeviceSize);
    std::vector<bool> dirty = std::vector<bool>(DeviceSize);
    std::map<u64, u64> pages; ///< GPU page -> device page
    std::vector<std::pair<u64, u64>> provenance; ///< [start, end), as added; never erased
    std::vector<std::optional<u8>> gpu_before_cut = std::vector<std::optional<u8>>(DeviceSize); ///< the oracle's A1

    /// Every access to the world is checked: a composition that leaves its page fails an assertion, not the process.
    static u64 Index(u64 device) {
        REQUIRE(device >= DeviceBase);
        REQUIRE(device < DeviceBase + DeviceSize);
        return device - DeviceBase;
    }
    u8& Memory(u64 device) {
        return memory[Index(device)];
    }

    void CpuWrite(u64 device, std::initializer_list<u8> bytes) {
        for (u8 b : bytes) {
            Memory(device) = b;
            gpu[device - DeviceBase] = b; // the upload
            ++device;
        }
    }
    /// The GPU writes `bytes` at `device` (before the cut). Memory sees them only after a download.
    void GpuWrite(u64 device, std::initializer_list<u8> bytes) {
        provenance.emplace_back(device, device + bytes.size());
        for (u8 b : bytes) {
            gpu[device - DeviceBase] = b;
            dirty[device - DeviceBase] = true;
            gpu_before_cut[device - DeviceBase] = b;
            ++device;
        }
    }
    /// A download of [device, device + size) (a CPU read, a flush): memory gets the dirty bytes, which become clean.
    void Download(u64 device, u64 size) {
        for (u64 i = device; i < device + size; ++i) {
            if (dirty[Index(i)]) {
                Memory(i) = gpu[Index(i)];
                dirty[Index(i)] = false;
            }
        }
    }

    std::optional<u64> Translate(u64 gpu_page) const {
        const auto it = pages.find(gpu_page);
        return it == pages.end() ? std::nullopt : std::optional<u64>{it->second};
    }
    L::Chunks Split(u64 address, u64 size) const {
        return L::SplitByPage(address, size, [this](u64 page) { return Translate(page); });
    }
    std::vector<u8> Snapshot(u64 address, u64 size) const {
        std::vector<u8> bytes(size);
        for (const L::Chunk& chunk : Split(address, size)) {
            for (u64 i = 0; i < chunk.size; ++i) {
                REQUIRE(chunk.offset + i < size);
                bytes[chunk.offset + i] = chunk.device ? memory[Index(*chunk.device + i)] : 0;
            }
        }
        return bytes;
    }

    /// The front's positive path: flush the entry (download its dirty bytes), then compose.
    std::pair<std::vector<u8>, L::Composed> Read(u64 address, u64 size, const std::vector<u8>& submitted) {
        const L::Chunks chunks = Split(address, size);
        for (const L::Chunk& chunk : chunks) {
            if (chunk.device) {
                Download(*chunk.device, chunk.size);
            }
        }
        std::vector<u8> out(size, 0xEE);
        const L::Composed composed = L::Compose(
            out, submitted, chunks,
            [this](u64 device, u64 length, auto&& func) {
                // Unclipped, in insertion order, overlapping ranges included: the composition clips.
                for (const auto& [start, end] : provenance) {
                    if (start < device + length && device < end) {
                        func(start, end);
                    }
                }
            },
            [this, &out](u64 device, u8* destination, u64 length) {
                REQUIRE(destination >= out.data());
                REQUIRE(destination + length <= out.data() + out.size());
                for (u64 i = 0; i < length; ++i) {
                    destination[i] = memory[Index(device + i)];
                }
            });
        return {std::move(out), composed};
    }

    /// The oracle: A1 where the GPU wrote before the cut, the submitted byte elsewhere.
    std::vector<u8> Expected(u64 address, u64 size, const std::vector<u8>& submitted) const {
        std::vector<u8> bytes = submitted;
        for (const L::Chunk& chunk : Split(address, size)) {
            if (!chunk.device) {
                continue;
            }
            for (u64 i = 0; i < chunk.size; ++i) {
                REQUIRE(chunk.offset + i < size);
                if (const auto a1 = gpu_before_cut[Index(*chunk.device + i)]) {
                    bytes[chunk.offset + i] = *a1;
                }
            }
        }
        return bytes;
    }
};

World Linear() {
    World world;
    for (u64 page = 0; page < DeviceSize; page += L::PageSize) {
        world.pages[0x7000000 + page] = DeviceBase + page;
    }
    return world;
}
constexpr u64 Gpu = 0x7000000;
} // namespace

TEST_CASE("gpu written list: split by page translates each piece", "[gpu-written-list]") {
    World world;
    world.pages[0x5000] = DeviceBase + 0x3000; // out of order on purpose
    world.pages[0x6000] = DeviceBase + 0x1000;
    // 0x7000 not mapped
    const L::Chunks chunks = world.Split(0x5ff8, 0x1010);
    REQUIRE(chunks.size() == 3);
    CHECK(chunks[0].offset == 0);
    CHECK(chunks[0].device == DeviceBase + 0x3ff8);
    CHECK(chunks[0].size == 8);
    CHECK(chunks[1].offset == 8);
    CHECK(chunks[1].device == DeviceBase + 0x1000);
    CHECK(chunks[1].size == 0x1000);
    CHECK(chunks[2].offset == 0x1008);
    CHECK_FALSE(chunks[2].device.has_value());
    CHECK(chunks[2].size == 8);
    // Inside one page: one piece; an empty range: none.
    CHECK(world.Split(0x5010, 0x20).size() == 1);
    CHECK(world.Split(0x5010, 0).empty());
    // Ending exactly at a page border: no empty piece after it.
    CHECK(world.Split(0x5000, 0x1000).size() == 1);
}

TEST_CASE("gpu written list: a partial write takes only the GPU's bytes", "[gpu-written-list]") {
    World world = Linear();
    world.CpuWrite(DeviceBase + 0x100, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16});
    const auto submitted = world.Snapshot(Gpu + 0x100, 16);
    world.GpuWrite(DeviceBase + 0x104, {0xA1, 0xA2, 0xA3});
    const auto [words, composed] = world.Read(Gpu + 0x100, 16, submitted);
    CHECK(words == world.Expected(Gpu + 0x100, 16, submitted));
    CHECK(words == std::vector<u8>{1, 2, 3, 4, 0xA1, 0xA2, 0xA3, 8, 9, 10, 11, 12, 13, 14, 15, 16});
    CHECK(composed.gpu_bytes == 3);
    CHECK(composed.memory_bytes == 0);
}

TEST_CASE("gpu written list: CPU reuse after the submission keeps the submitted words (H0)", "[gpu-written-list]") {
    World world = Linear();
    world.CpuWrite(DeviceBase + 0x200, {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17});
    const auto submitted = world.Snapshot(Gpu + 0x200, 8); // H0
    world.GpuWrite(DeviceBase + 0x202, {0xA1});
    // The game refills the ring for a later frame (H1) where the GPU did not write: legitimate in Fast.
    world.CpuWrite(DeviceBase + 0x204, {0x99, 0x98});
    const auto [words, composed] = world.Read(Gpu + 0x200, 8, submitted);
    CHECK(words == world.Expected(Gpu + 0x200, 8, submitted));
    CHECK(words[4] == 0x14);
    CHECK(words[5] == 0x15);
    CHECK(words[2] == 0xA1);
}

TEST_CASE("gpu written list: the declared limit, CPU rewrites a GPU word after the submission", "[gpu-written-list]") {
    // 15.12: the CPU rewriting a word the GPU wrote, before the consumption, is a declared limit (counted, 6(iv)): the
    // composition reads memory there, which has the CPU's word, not A1. The case pins that behaviour.
    World world = Linear();
    world.CpuWrite(DeviceBase + 0x300, {1, 2, 3, 4});
    const auto submitted = world.Snapshot(Gpu + 0x300, 4);
    world.GpuWrite(DeviceBase + 0x301, {0xA1});
    world.Download(DeviceBase + 0x300, 4); // a CPU read
    world.CpuWrite(DeviceBase + 0x301, {0x77});
    const auto [words, composed] = world.Read(Gpu + 0x300, 4, submitted);
    CHECK(words == std::vector<u8>{1, 0x77, 3, 4});
    CHECK(words != world.Expected(Gpu + 0x300, 4, submitted));
}

TEST_CASE("gpu written list: two producers and overlapping provenance", "[gpu-written-list]") {
    World world = Linear();
    world.CpuWrite(DeviceBase + 0x400, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    const auto submitted = world.Snapshot(Gpu + 0x400, 12);
    world.GpuWrite(DeviceBase + 0x401, {0xB1, 0xB2});
    world.GpuWrite(DeviceBase + 0x408, {0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6}); // past the entry's end
    world.GpuWrite(DeviceBase + 0x402, {0xD2, 0xD3});                         // overlaps the first
    const auto [words, composed] = world.Read(Gpu + 0x400, 12, submitted);
    CHECK(words == world.Expected(Gpu + 0x400, 12, submitted));
    CHECK(words == std::vector<u8>{0, 0xB1, 0xD2, 0xD3, 0, 0, 0, 0, 0xC1, 0xC2, 0xC3, 0xC4});
}

TEST_CASE("gpu written list: several pages, not contiguous in the device space", "[gpu-written-list]") {
    World world;
    world.pages[0x9000] = DeviceBase + 0x5000;
    world.pages[0xA000] = DeviceBase + 0x2000;
    world.CpuWrite(DeviceBase + 0x5ffc, {1, 2, 3, 4});
    world.CpuWrite(DeviceBase + 0x2000, {5, 6, 7, 8});
    const auto submitted = world.Snapshot(0x9ffc, 8);
    REQUIRE(submitted == std::vector<u8>{1, 2, 3, 4, 5, 6, 7, 8});
    world.GpuWrite(DeviceBase + 0x5ffe, {0xA1, 0xA2});
    world.GpuWrite(DeviceBase + 0x2001, {0xB1});
    // Device bytes right after the first page's piece belong to nothing in this entry.
    world.GpuWrite(DeviceBase + 0x6000, {0xFF});
    const auto [words, composed] = world.Read(0x9ffc, 8, submitted);
    CHECK(words == world.Expected(0x9ffc, 8, submitted));
    CHECK(words == std::vector<u8>{1, 2, 0xA1, 0xA2, 5, 0xB1, 7, 8});
    CHECK(composed.gpu_bytes == 3);
}

TEST_CASE("gpu written list: a resumed entry without a copy reads memory after the flush", "[gpu-written-list]") {
    World world = Linear();
    world.CpuWrite(DeviceBase + 0x500, {1, 2, 3, 4, 5, 6, 7, 8});
    world.GpuWrite(DeviceBase + 0x506, {0xA1});
    world.CpuWrite(DeviceBase + 0x501, {0x42}); // memory now, not a submitted word
    const auto [words, composed] = world.Read(Gpu + 0x500, 8, {});
    CHECK(words == std::vector<u8>{1, 0x42, 3, 4, 5, 6, 0xA1, 8});
    CHECK(composed.memory_bytes == 8);
    CHECK(composed.gpu_bytes == 0);
}

TEST_CASE("gpu written list: an unmapped page keeps the copy, or zero without one", "[gpu-written-list]") {
    World world;
    world.pages[0xB000] = DeviceBase + 0x7000;
    world.CpuWrite(DeviceBase + 0x7ffe, {9, 9});
    std::vector<u8> submitted{9, 9, 0x31, 0x32};
    world.GpuWrite(DeviceBase + 0x7fff, {0xA1});
    const auto [words, composed] = world.Read(0xBffe, 4, submitted);
    CHECK(words == std::vector<u8>{9, 0xA1, 0x31, 0x32});
    const auto [resumed, resumed_composed] = world.Read(0xBffe, 4, {});
    CHECK(resumed == std::vector<u8>{9, 0xA1, 0, 0});
    CHECK(resumed_composed.memory_bytes == 2);
}

TEST_CASE("gpu written list: 15.15 bootstrap, a CPU read downloaded A1 before the page was known", "[gpu-written-list]") {
    // A0 submitted; P writes A1; a CPU read downloads it (the dirty state is gone); cut; the list is read: A1.
    World world = Linear();
    world.CpuWrite(DeviceBase + 0x600, {0xA0, 0xA0, 0xA0, 0xA0});
    const auto submitted = world.Snapshot(Gpu + 0x600, 4);
    world.GpuWrite(DeviceBase + 0x600, {0xA1, 0xA1});
    world.Download(DeviceBase + 0x600, 4);
    REQUIRE_FALSE(world.dirty[0x600]);
    const auto [words, composed] = world.Read(Gpu + 0x600, 4, submitted);
    CHECK(words == world.Expected(Gpu + 0x600, 4, submitted));
    CHECK(words == std::vector<u8>{0xA1, 0xA1, 0xA0, 0xA0});
}

TEST_CASE("gpu written list: two regions of one page, consumed by two entries", "[gpu-written-list]") {
    World world = Linear();
    world.CpuWrite(DeviceBase + 0x800, {1, 1, 1, 1});
    world.CpuWrite(DeviceBase + 0x900, {2, 2, 2, 2});
    const auto first = world.Snapshot(Gpu + 0x800, 4);
    const auto second = world.Snapshot(Gpu + 0x900, 4);
    world.GpuWrite(DeviceBase + 0x802, {0xA1});
    world.GpuWrite(DeviceBase + 0x903, {0xB1});
    world.Download(DeviceBase + 0x800, 0x200); // flushed before either entry
    CHECK(world.Read(Gpu + 0x800, 4, first).first == std::vector<u8>{1, 1, 0xA1, 1});
    CHECK(world.Read(Gpu + 0x900, 4, second).first == std::vector<u8>{2, 2, 2, 0xB1});
}

TEST_CASE("gpu written list: a GPU word the CPU rewrote before the submission (false provenance)", "[gpu-written-list]") {
    // 15.15 step 4: the GPU wrote there long ago, the CPU rewrote it before the submission; memory and the copy agree.
    World world = Linear();
    world.GpuWrite(DeviceBase + 0xA00, {0xA1, 0xA2});
    world.Download(DeviceBase + 0xA00, 2);
    world.CpuWrite(DeviceBase + 0xA00, {0x51, 0x52});
    world.gpu_before_cut[0xA00] = std::nullopt; // the oracle: not the GPU's version any more
    world.gpu_before_cut[0xA01] = std::nullopt;
    const auto submitted = world.Snapshot(Gpu + 0xA00, 2);
    const auto [words, composed] = world.Read(Gpu + 0xA00, 2, submitted);
    CHECK(words == std::vector<u8>{0x51, 0x52});
    CHECK(words == world.Expected(Gpu + 0xA00, 2, submitted));
}

TEST_CASE("gpu written list: random entries against the oracle", "[gpu-written-list]") {
    std::mt19937_64 rng{21};
    for (int round = 0; round < 300; ++round) {
        World world;
        // A shuffled page table over the 16 device pages, with one hole.
        std::array<u64, 16> order{};
        for (u64 i = 0; i < order.size(); ++i) {
            order[i] = i;
        }
        std::shuffle(order.begin(), order.end(), rng);
        const u64 hole = rng() % 16;
        for (u64 i = 0; i < order.size(); ++i) {
            if (i != hole) {
                world.pages[0x40000 + i * L::PageSize] = DeviceBase + order[i] * L::PageSize;
            }
        }
        for (u64 i = 0; i < DeviceSize; ++i) {
            world.memory[i] = world.gpu[i] = static_cast<u8>(rng());
        }
        const u64 address = 0x40000 + rng() % (14 * L::PageSize);
        const u64 size = 1 + rng() % (2 * L::PageSize);
        const auto submitted = world.Snapshot(address, size);
        for (int write = 0; write < 4; ++write) {
            const u64 at = DeviceBase + rng() % (DeviceSize - 64);
            const u64 length = 1 + rng() % 48;
            std::vector<u8> bytes(length);
            for (auto& b : bytes) {
                b = static_cast<u8>(rng());
            }
            world.provenance.emplace_back(at, at + length);
            for (u64 i = 0; i < length; ++i) {
                world.gpu[at + i - DeviceBase] = bytes[i];
                world.dirty[at + i - DeviceBase] = true;
                world.gpu_before_cut[at + i - DeviceBase] = bytes[i];
            }
            if (rng() % 2 == 0) {
                world.Download(at, length); // a CPU read in between
            }
        }
        const auto [words, composed] = world.Read(address, size, submitted);
        INFO("round " << round);
        REQUIRE(words == world.Expected(address, size, submitted));
    }
}

TEST_CASE("gpu written list: the consumer needs the policy and a renderer that has it (CL-B7)", "[gpu-written-list]") {
    // docs/gpu-produced-data-plan.md 15.25 item 7: cut with a renderer without the consumer is an effective off.
    STATIC_REQUIRE(L::ConsumerOn(true, true));
    CHECK_FALSE(L::ConsumerOn(true, false));
    CHECK_FALSE(L::ConsumerOn(false, true));
    CHECK_FALSE(L::ConsumerOn(false, false));
}

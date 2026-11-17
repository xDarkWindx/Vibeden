// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/gpu-produced-data-plan.md 15.13 step 5(c) with 15.15 step 3, against the real video_core/gpu_written_list.h.
// The oracle keeps, per device byte, the value the GPU wrote before the cut (A1) as the events happen; it never looks
// at the provenance nor at what is dirty. The composition must give, for each byte of the entry, A1 where the GPU wrote
// before the cut and the submitted byte elsewhere; without a copy from the submission, memory after the flush.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_approx.hpp>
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

// docs/gpu-produced-data-plan.md 15.59 (LW-1): the front's snapshot. Built from the same World as the cases above: the
// list pages (device page indices), the provenance (unclipped, overlapping, in insertion order) and memory after a
// download of every list page, as the buffer cache builds it after the drain.
namespace {
struct SnapshotWorld : World {
    L::ListSnapshot snapshot;

    void Take(u64 epoch, u64 generation, std::initializer_list<u64> device_pages) {
        for (const u64 page : device_pages) {
            Download(DeviceBase + page * L::PageSize, L::PageSize);
        }
        snapshot.Build(
            epoch, generation,
            [&](auto&& func) {
                for (const u64 page : device_pages) {
                    func(DeviceBase + page * L::PageSize, DeviceBase + (page + 1) * L::PageSize);
                }
            },
            [this](u64 device, u64 length, auto&& func) {
                for (const auto& [start, end] : provenance) {
                    if (start < device + length && device < end) {
                        func(start, end);
                    }
                }
            },
            [this](u64 device, u8* destination, u64 length) {
                for (u64 i = 0; i < length; ++i) {
                    destination[i] = memory[Index(device + i)];
                }
            });
    }
    std::vector<u8> FromSnapshot(u64 address, u64 size, const std::vector<u8>& submitted) const {
        std::vector<u8> out(size, 0xEE);
        const L::Chunks chunks = Split(address, size);
        const auto composed = snapshot.ComposeFrom(out, submitted, chunks);
        CHECK(composed.missed_bytes == 0);
        return out;
    }
};

SnapshotWorld LinearSnapshotWorld() {
    SnapshotWorld world;
    for (u64 page = 0; page < DeviceSize; page += L::PageSize) {
        world.pages[Gpu + page] = DeviceBase + page;
    }
    return world;
}
} // namespace

TEST_CASE("gpu written list snapshot: coverage of the entry's pages", "[gpu-written-list]") {
    SnapshotWorld world = LinearSnapshotWorld();
    world.Take(1, 0, {5, 2, 1}); // out of order: the runs are sorted and joined
    CHECK(world.snapshot.Pages() == 3);
    CHECK(world.snapshot.Covers(world.Split(Gpu + 0x1100, 0x40)));
    CHECK(world.snapshot.Covers(world.Split(Gpu + 0x5ff0, 0x10)));
    // Two list pages in a row, one entry across their border.
    CHECK(world.snapshot.Covers(world.Split(Gpu + 0x1ff0, 0x20)));
    // Page 3 is not a list page: an entry that ends there, starts there, or only touches it.
    CHECK_FALSE(world.snapshot.Covers(world.Split(Gpu + 0x2ff0, 0x20)));
    CHECK_FALSE(world.snapshot.Covers(world.Split(Gpu + 0x3000, 0x20)));
    CHECK_FALSE(world.snapshot.Covers(world.Split(Gpu + 0x0ff0, 0x20)));
    CHECK_FALSE(world.snapshot.Covers(world.Split(Gpu + 0x4ff0, 0x20)));
    // A chunk handed whole (not split by page) that runs past the run's end.
    const L::Chunk wide{0, DeviceBase + 0x1800, 0x1000};
    CHECK(world.snapshot.Covers(std::span<const L::Chunk>{&wide, 1}));
    const L::Chunk past{0, DeviceBase + 0x2800, 0x1000};
    CHECK_FALSE(world.snapshot.Covers(std::span<const L::Chunk>{&past, 1}));
    // An unmapped piece has no page to cover.
    world.pages.erase(Gpu + 0x6000);
    CHECK(world.snapshot.Covers(world.Split(Gpu + 0x5ff0, 0x20)));
}

TEST_CASE("gpu written list snapshot: decision order and reasons", "[gpu-written-list]") {
    SnapshotWorld world = LinearSnapshotWorld();
    const L::Chunks inside = world.Split(Gpu + 0x1000, 0x10);
    const L::Chunks outside = world.Split(Gpu + 0x3000, 0x10);
    CHECK(world.snapshot.Decide(0, 0, inside) == L::SnapshotReason::First);
    world.Take(7, 3, {1});
    CHECK(world.snapshot.Valid());
    CHECK(world.snapshot.Epoch() == 7);
    CHECK(world.snapshot.Generation() == 3);
    CHECK(world.snapshot.Decide(7, 3, inside) == L::SnapshotReason::Use);
    CHECK(world.snapshot.Decide(8, 3, inside) == L::SnapshotReason::NewEpoch);
    CHECK(world.snapshot.Decide(7, 4, inside) == L::SnapshotReason::CpuGeneration);
    CHECK(world.snapshot.Decide(7, 3, outside) == L::SnapshotReason::PageOutside);
    // The epoch is looked at before the generation, both before the pages.
    CHECK(world.snapshot.Decide(8, 4, outside) == L::SnapshotReason::NewEpoch);
    CHECK(world.snapshot.Decide(7, 4, outside) == L::SnapshotReason::CpuGeneration);
    world.snapshot.Clear();
    CHECK(world.snapshot.Decide(7, 3, inside) == L::SnapshotReason::First);
}

TEST_CASE("gpu written list snapshot: the version at the cut, not what the GPU wrote after it", "[gpu-written-list]") {
    SnapshotWorld world = LinearSnapshotWorld();
    world.CpuWrite(DeviceBase + 0x1100, {1, 2, 3, 4, 5, 6, 7, 8});
    const auto submitted = world.Snapshot(Gpu + 0x1100, 8);
    world.GpuWrite(DeviceBase + 0x1101, {0xA1, 0xA2});
    world.Take(1, 0, {1});
    CHECK(world.FromSnapshot(Gpu + 0x1100, 8, submitted) == std::vector<u8>{1, 0xA1, 0xA2, 4, 5, 6, 7, 8});
    // After the snapshot (a producer after the cut): the snapshot keeps the cut's version; the drained read sees more.
    world.GpuWrite(DeviceBase + 0x1105, {0xB1});
    CHECK(world.FromSnapshot(Gpu + 0x1100, 8, submitted) == std::vector<u8>{1, 0xA1, 0xA2, 4, 5, 6, 7, 8});
    CHECK(world.Read(Gpu + 0x1100, 8, submitted).first == std::vector<u8>{1, 0xA1, 0xA2, 4, 5, 0xB1, 7, 8});
    // The next cut: a new epoch, a new snapshot, the new write.
    const L::Chunks chunks = world.Split(Gpu + 0x1100, 8);
    REQUIRE(world.snapshot.Decide(2, 0, chunks) == L::SnapshotReason::NewEpoch);
    world.Take(2, 0, {1});
    CHECK(world.FromSnapshot(Gpu + 0x1100, 8, submitted) == std::vector<u8>{1, 0xA1, 0xA2, 4, 5, 0xB1, 7, 8});
}

TEST_CASE("gpu written list snapshot: reused storage, nothing kept from the previous snapshot", "[gpu-written-list]") {
    SnapshotWorld world = LinearSnapshotWorld();
    world.CpuWrite(DeviceBase + 0x1000, {0, 0, 0, 0});
    world.CpuWrite(DeviceBase + 0x2000, {0, 0, 0, 0});
    const auto first = world.Snapshot(Gpu + 0x1000, 4);
    const auto second = world.Snapshot(Gpu + 0x2000, 4);
    world.GpuWrite(DeviceBase + 0x1000, std::initializer_list<u8>{0x11, 0x12, 0x13, 0x14});
    world.GpuWrite(DeviceBase + 0x2000, {0x21, 0x22});
    world.Take(1, 0, {1, 2});
    CHECK(world.snapshot.CopiedBytes() == 6);
    const u8* const storage = world.snapshot.BytesData();
    CHECK(world.FromSnapshot(Gpu + 0x1000, 4, first) == std::vector<u8>{0x11, 0x12, 0x13, 0x14});
    // The GPU rewrites page 2; the new snapshot covers only it, in the same storage.
    world.GpuWrite(DeviceBase + 0x2000, {0x31, 0x32});
    world.Take(2, 0, {2});
    CHECK(world.snapshot.BytesData() == storage);
    CHECK(world.snapshot.CopiedBytes() == 2);
    CHECK(world.snapshot.Pages() == 1);
    CHECK(world.FromSnapshot(Gpu + 0x2000, 4, second) == std::vector<u8>{0x31, 0x32, 0, 0});
    CHECK_FALSE(world.snapshot.Covers(world.Split(Gpu + 0x1000, 4)));
    CHECK(world.snapshot.Decide(2, 0, world.Split(Gpu + 0x1000, 4)) == L::SnapshotReason::PageOutside);
}

TEST_CASE("gpu written list snapshot: composition equal to Compose over the same provenance and memory",
          "[gpu-written-list]") {
    std::mt19937_64 rng{59};
    for (int round = 0; round < 300; ++round) {
        SnapshotWorld world;
        std::array<u64, 16> order{};
        for (u64 i = 0; i < order.size(); ++i) {
            order[i] = i;
        }
        std::shuffle(order.begin(), order.end(), rng);
        for (u64 i = 0; i < order.size(); ++i) {
            world.pages[0x40000 + i * L::PageSize] = DeviceBase + order[i] * L::PageSize;
        }
        for (u64 i = 0; i < DeviceSize; ++i) {
            world.memory[i] = world.gpu[i] = static_cast<u8>(rng());
        }
        const u64 address = 0x40000 + rng() % (14 * L::PageSize);
        const u64 size = 1 + rng() % (2 * L::PageSize);
        const auto submitted = world.Snapshot(address, size);
        for (int write = 0; write < 6; ++write) {
            const u64 at = DeviceBase + rng() % (DeviceSize - 64);
            const u64 length = 1 + rng() % 48;
            world.provenance.emplace_back(at, at + length);
            for (u64 i = 0; i < length; ++i) {
                world.gpu[at + i - DeviceBase] = static_cast<u8>(rng());
                world.dirty[at + i - DeviceBase] = true;
                world.gpu_before_cut[at + i - DeviceBase] = world.gpu[at + i - DeviceBase];
            }
        }
        // Every device page is a list page (the entry's pages are, by the time the front takes the snapshot).
        world.Take(1, 0, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15});
        const L::Chunks chunks = world.Split(address, size);
        REQUIRE(world.snapshot.Decide(1, 0, chunks) == L::SnapshotReason::Use);
        INFO("round " << round);
        const auto from_snapshot = world.FromSnapshot(address, size, submitted);
        REQUIRE(from_snapshot == world.Read(address, size, submitted).first);
        REQUIRE(from_snapshot == world.Expected(address, size, submitted));
    }
}

TEST_CASE("gpu written list snapshot: a CPU retirement between snapshots leaves nothing of the old provenance",
          "[gpu-written-list]") {
    // 15.36: a CPU write the cache applies takes the GPU words out of the provenance, and the entry reads them from the
    // copy of its submission. The generation moves (the cache bumps it there), the front takes a new snapshot, and that
    // snapshot must not keep the old range.
    SnapshotWorld world = LinearSnapshotWorld();
    world.CpuWrite(DeviceBase + 0x1200, {1, 2, 3, 4});
    const auto submitted = world.Snapshot(Gpu + 0x1200, 4);
    world.GpuWrite(DeviceBase + 0x1200, {0xA1, 0xA2, 0xA3, 0xA4});
    world.Take(1, 0, {1});
    CHECK(world.FromSnapshot(Gpu + 0x1200, 4, submitted) == std::vector<u8>{0xA1, 0xA2, 0xA3, 0xA4});
    world.CpuWrite(DeviceBase + 0x1200, {0x77, 0x77, 0x77, 0x77});
    world.provenance.clear(); // the retirement
    REQUIRE(world.snapshot.Decide(1, 1, world.Split(Gpu + 0x1200, 4)) == L::SnapshotReason::CpuGeneration);
    world.Take(1, 1, {1});
    CHECK(world.snapshot.RangeCount() == 0);
    CHECK(world.FromSnapshot(Gpu + 0x1200, 4, submitted) == std::vector<u8>{1, 2, 3, 4});
}

TEST_CASE("gpu written list snapshot: a CPU write noticed before its store is completed after it (15.66, LW-B1)",
          "[gpu-written-list]") {
    // The order of core/memory.cpp: the notice (OnCPUWrite bumps), the snapshot in between (the old byte under the new
    // generation; a partial word keeps its provenance), the store, the completion. After the store the snapshot must
    // not answer in the same cut; one taken after the completion does, with the store.
    SnapshotWorld world = LinearSnapshotWorld();
    world.CpuWrite(DeviceBase + 0x1100, {1, 2, 3, 4});
    const auto submitted = world.Snapshot(Gpu + 0x1100, 4);
    world.GpuWrite(DeviceBase + 0x1100, {0xA1, 0xA2, 0xA3, 0xA4});
    const L::Chunks chunks = world.Split(Gpu + 0x1100, 4);
    REQUIRE_FALSE(L::CpuOverwriteInFlight());
    const u64 before = L::CpuOverwriteGeneration();
    L::NoteCpuOverwriteNotice();
    CHECK(L::CpuOverwriteInFlight());
    CHECK(L::CpuOverwriteGeneration() == before + 1);
    world.Take(1, L::CpuOverwriteGeneration(), {1});
    world.CpuWrite(DeviceBase + 0x1101, {0xC2}); // the store of the partial word (its provenance stays)
    L::CompleteCpuOverwrite();
    CHECK_FALSE(L::CpuOverwriteInFlight());
    CHECK(L::CpuOverwriteGeneration() == before + 2);
    CHECK(world.snapshot.Decide(1, L::CpuOverwriteGeneration(), chunks) == L::SnapshotReason::CpuGeneration);
    world.Take(1, L::CpuOverwriteGeneration(), {1});
    REQUIRE(world.snapshot.Decide(1, L::CpuOverwriteGeneration(), chunks) == L::SnapshotReason::Use);
    CHECK(world.FromSnapshot(Gpu + 0x1100, 4, submitted) == std::vector<u8>{0xA1, 0xC2, 0xA3, 0xA4});
    // A completion with nothing in flight, or a second one, does not move the generation.
    L::CompleteCpuOverwrite();
    L::NoteCpuOverwrite(); // a bump that is not a notice (a retirement, an invalidation) leaves nothing in flight
    L::CompleteCpuOverwrite();
    CHECK(L::CpuOverwriteGeneration() == before + 3);
    // Per thread: a notice on another thread is completed there, not here.
    std::thread([] { L::NoteCpuOverwriteNotice(); }).join();
    CHECK_FALSE(L::CpuOverwriteInFlight());
    L::CompleteCpuOverwrite();
    CHECK(L::CpuOverwriteGeneration() == before + 4);
    std::thread([] {
        L::NoteCpuOverwriteNotice();
        L::CompleteCpuOverwrite();
        CHECK_FALSE(L::CpuOverwriteInFlight());
    }).join();
    CHECK(L::CpuOverwriteGeneration() == before + 6);
}

namespace {
using Decider = L::ListReadDecider;
using Decision = Decider::Decision;

/// The true costs of one scene, in ticks: S one snapshot (with the composition of its entry), E one entry read by the
/// entry path, C one composition from the held snapshot.
struct Costs {
    u64 s;
    u64 e;
    u64 c;
};

/// What one epoch did, as the DmaPusher wiring does it: an entry the held snapshot serves is composed (C); any other
/// asks the decider and is rented (E) or bought (S; the snapshot is then held for the rest of the epoch). The entry at
/// `invalidate_at` finds the snapshot invalid (a page outside it or the CPU generation) and asks again.
struct EpochRun {
    u64 cost{};
    u64 rented{};
    u64 rented_after_buy{};
    bool bought{};
    bool bought_first{};
    // The decider's state once the epoch was opened (at its first entry).
    bool plan_buy_first{};
    bool refreshing{};
    double break_even{};
};

EpochRun RunEpoch(Decider& decider, u64 epoch, const Costs& costs, u64 entries,
                  u64 invalidate_at = std::numeric_limits<u64>::max()) {
    EpochRun run;
    bool held = false;
    for (u64 i = 0; i < entries; ++i) {
        if (held && i != invalidate_at) {
            decider.NoteCompose(costs.c);
            run.cost += costs.c;
            continue;
        }
        const Decision decision = decider.AtEntry(epoch);
        if (i == 0) {
            run.plan_buy_first = decider.PlanBuyFirst();
            run.refreshing = decider.Refreshing();
            run.break_even = decider.BreakEven();
        }
        if (decision == Decision::Rent) {
            run.rented_after_buy += run.bought ? 1 : 0; // one way: once bought, an epoch never rents again
            decider.NoteRent(costs.e);
            run.cost += costs.e;
            ++run.rented;
        } else {
            decider.NoteBuy(costs.s);
            run.cost += costs.s;
            held = true;
            if (!run.bought) {
                run.bought = true;
                run.bought_first = i == 0;
            }
        }
    }
    return run;
}

/// The cost of the epoch under the better of the two fixed choices: rent every entry, or buy at the first.
u64 BestFixed(const Costs& costs, u64 entries) {
    return (std::min)(entries * costs.e, costs.s + (entries - 1) * costs.c);
}

/// The first epoch of a DK-like scene with the snapshot measured at `snapshot` (the bootstrap buys at the ninth entry).
void FirstEpochWithSnapshotAt(Decider& decider, u64 snapshot) {
    bool bought = false;
    for (u64 i = 0; i < 340; ++i) {
        const Decision decision = decider.AtEntry(1);
        if (decision == Decision::Rent) {
            decider.NoteRent(30);
        } else if (!bought) {
            bought = true;
            decider.NoteBuy(snapshot);
        } else {
            decider.NoteCompose(1);
        }
    }
    REQUIRE(bought);
}

// The scenes of docs/gpu-produced-data-plan.md 15.61 to 15.64, in microseconds as ticks.
constexpr Costs DkLike{2200, 30, 1};   // ~340 entries per cut: buying wins
constexpr Costs ZeldaLike{540, 80, 1}; // ~3.5 entries per cut: renting wins
} // namespace

TEST_CASE("gpu written list decider: bootstrap rents up to 8, then buys, and measures both", "[gpu-written-list]") {
    Decider decider;
    CHECK_FALSE(decider.Known());
    CHECK(decider.BreakEven() == 8.0);
    // With nothing measured the first entry rents (E unknown: rent first).
    for (int i = 0; i < 8; ++i) {
        INFO("entry " << i);
        REQUIRE(decider.AtEntry(1) == Decision::Rent);
        decider.NoteRent(30);
        CHECK(decider.BreakEven() == 8.0); // S still unknown
    }
    REQUIRE(decider.AtEntry(1) == Decision::Buy);
    decider.NoteBuy(2200);
    CHECK(decider.Known());
    CHECK(decider.EntryCost() == 30.0);
    CHECK(decider.SnapshotCost() == 2200.0);
    CHECK(decider.BreakEven() == Catch::Approx(2200.0 / 30.0)); // C not measured yet: 0
    // Bought: the rest of the epoch is served by the snapshot; a retake answers Buy again.
    CHECK(decider.AtEntry(1) == Decision::Buy);
    decider.NoteCompose(1);
    CHECK(decider.ComposeCost() == 1.0);
    CHECK(decider.BreakEven() == Catch::Approx(2200.0 / 29.0));
    CHECK(decider.EntriesThisEpoch() == 10);
    // The epoch is counted when the next one opens: bought in the middle.
    (void)decider.AtEntry(2);
    CHECK(decider.GetCounters().bought_mid == 1);
    CHECK(decider.GetCounters().bought_first == 0);
    CHECK(decider.EntriesPerEpoch() == 10.0);
    CHECK(decider.EntriesThisEpoch() == 0);
    // A snapshot cheaper than one entry read: b is clamped to one entry, and an epoch buys at its first entry.
    Decider cheap;
    (void)RunEpoch(cheap, 1, Costs{20, 100, 0}, 12);
    CHECK(cheap.BreakEven() == 1.0);
    CHECK(RunEpoch(cheap, 2, Costs{20, 100, 0}, 12).bought_first);
}

TEST_CASE("gpu written list decider: a DK-like scene buys at the first entry from the second epoch on",
          "[gpu-written-list]") {
    Decider decider;
    const EpochRun first = RunEpoch(decider, 1, DkLike, 340);
    CHECK(first.rented == 8);
    CHECK(first.bought);
    CHECK_FALSE(first.bought_first);
    CHECK(first.cost == 8 * 30 + 2200 + (340 - 9) * 1);
    for (u64 epoch = 2; epoch < 200; ++epoch) {
        INFO("epoch " << epoch);
        const EpochRun run = RunEpoch(decider, epoch, DkLike, 340);
        REQUIRE(run.bought_first);
        CHECK(run.rented == 0);
        CHECK(run.cost == 2200 + 339);
    }
    (void)decider.AtEntry(200);
    CHECK(decider.GetCounters().bought_first == 198);
    CHECK(decider.GetCounters().bought_mid == 1);
    CHECK(decider.GetCounters().rented_only == 0);
    CHECK(decider.GetCounters().refreshes == 0);
    CHECK(decider.GetCounters().regime_changes == 1);
    CHECK(decider.EntriesPerEpoch() == Catch::Approx(340.0));
}

TEST_CASE("gpu written list decider: a Zelda-like scene rents and buys only to refresh S", "[gpu-written-list]") {
    Decider decider;
    for (u64 epoch = 1; epoch <= 1100; ++epoch) {
        INFO("epoch " << epoch);
        const u64 entries = epoch % 2 == 0 ? 3 : 4;
        const EpochRun run = RunEpoch(decider, epoch, ZeldaLike, entries);
        if (epoch % 512 == 0) {
            // The refresh: an epoch that would only rent buys at its first entry (S measured; unknown before 512).
            CHECK(run.refreshing);
            CHECK(run.bought_first);
        } else {
            CHECK_FALSE(run.refreshing);
            CHECK_FALSE(run.bought);
            CHECK(run.cost == entries * 80);
        }
    }
    (void)decider.AtEntry(1101);
    CHECK(decider.GetCounters().bought_first == 2);
    CHECK(decider.GetCounters().bought_mid == 0);
    CHECK(decider.GetCounters().rented_only == 1098);
    CHECK(decider.GetCounters().refreshes == 2);
    CHECK(decider.GetCounters().regime_changes == 0);
    CHECK(decider.EntriesPerEpoch() == Catch::Approx(3.5).margin(0.5));
    CHECK(decider.BreakEven() == Catch::Approx(540.0 / 79.0));
}

TEST_CASE("gpu written list decider: a scene switch is absorbed inside the first epoch of the new scene",
          "[gpu-written-list]") {
    Decider decider;
    u64 epoch = 1;
    for (; epoch <= 600; ++epoch) {
        (void)RunEpoch(decider, epoch, ZeldaLike, epoch % 2 == 0 ? 3 : 4);
    }
    REQUIRE(decider.Known());
    REQUIRE(std::floor(decider.BreakEven()) == 6.0);
    // 3 -> 300 entries: the first long epoch rents floor(b) entries and buys at the next; the next ones at the first.
    const EpochRun long_first = RunEpoch(decider, epoch++, ZeldaLike, 300);
    CHECK(long_first.rented == 6);
    CHECK(long_first.bought);
    CHECK_FALSE(long_first.bought_first);
    CHECK(long_first.cost <= 2 * BestFixed(ZeldaLike, 300));
    for (int i = 0; i < 5; ++i) {
        INFO("long epoch " << i);
        CHECK(RunEpoch(decider, epoch++, ZeldaLike, 300).bought_first);
    }
    // And back to 3: the first short epochs still buy at the first entry (one S each, the prediction is wrong) until
    // n_hat falls under b; then they rent again.
    int buying = 0;
    for (int i = 0; i < 30; ++i) {
        INFO("short epoch " << i);
        const EpochRun run = RunEpoch(decider, epoch++, ZeldaLike, 3);
        if (run.bought_first) {
            CHECK(buying == i); // only a leading run of them
            ++buying;
            CHECK(run.cost <= 2 * BestFixed(ZeldaLike, 3) + ZeldaLike.s);
        } else {
            CHECK_FALSE(run.bought);
        }
    }
    CHECK(buying >= 1);
    CHECK(buying <= 15);
    CHECK_FALSE(decider.PredictsBuyFirst());
    CHECK(decider.GetCounters().regime_changes == 2);
}

TEST_CASE("gpu written list decider: a wild first measure corrects itself", "[gpu-written-list]") {
    {
        // The first entry read costs 50 times the rest (a drain behind a whole frame): renting goes on while S is unknown
        // (b = 8, more than the entries of a cut), each entry is a new sample of E, and E comes back to its value.
        Decider decider;
        REQUIRE(decider.AtEntry(1) == Decision::Rent);
        decider.NoteRent(80 * 50);
        u64 epoch = 1;
        for (int i = 0; i < 100; ++i) {
            (void)RunEpoch(decider, epoch++, ZeldaLike, 3);
        }
        CHECK(decider.EntryCost() == Catch::Approx(80.0).epsilon(0.01));
        for (; epoch <= 1100; ++epoch) {
            INFO("epoch " << epoch);
            CHECK(RunEpoch(decider, epoch, ZeldaLike, 3).bought == (epoch % 512 == 0));
        }
    }
    {
        // The first snapshot costs 4 times its value: b = 8800 / 29 ~ 303, still under the 340 entries of a cut; the
        // epochs buy at the first entry and S is measured again in each of them.
        Decider decider;
        FirstEpochWithSnapshotAt(decider, 4 * 2200);
        CHECK(decider.SnapshotCost() == 8800.0);
        for (u64 epoch = 2; epoch < 80; ++epoch) {
            CHECK(RunEpoch(decider, epoch, DkLike, 340).bought_first);
        }
        CHECK(decider.SnapshotCost() == Catch::Approx(2200.0).epsilon(0.01));
    }
    {
        // A first snapshot 10 times its value puts b (~758) above the 340 entries: the epochs rent (no buy in the middle
        // measures S again) until the refreshes every 512 epochs bring S down. A known limit: only the path in use is
        // measured at every epoch.
        Decider decider;
        FirstEpochWithSnapshotAt(decider, 10 * 2200);
        u64 epoch = 2;
        for (; epoch < 512; ++epoch) {
            REQUIRE_FALSE(RunEpoch(decider, epoch, DkLike, 340).bought);
        }
        u64 first_buy_first = 0;
        for (; epoch < 16 * 512 && first_buy_first == 0; ++epoch) {
            const EpochRun run = RunEpoch(decider, epoch, DkLike, 340);
            if (run.bought_first && !run.refreshing) {
                first_buy_first = epoch;
            }
        }
        CHECK(first_buy_first != 0);
        CHECK(first_buy_first < 10 * 512);
        // From there every epoch buys at the first entry (or refreshes E), and S converges.
        for (int i = 0; i < 100; ++i) {
            const EpochRun run = RunEpoch(decider, epoch++, DkLike, 340);
            CHECK((run.bought_first || run.refreshing));
        }
        CHECK(decider.SnapshotCost() == Catch::Approx(2200.0).epsilon(0.01));
    }
}

TEST_CASE("gpu written list decider: refresh epochs at 256 and 512", "[gpu-written-list]") {
    {
        // Buying at the first entry: every 256th epoch rents first up to b and then buys (E measured again).
        Decider decider;
        for (u64 epoch = 1; epoch <= 1030; ++epoch) {
            INFO("epoch " << epoch);
            const EpochRun run = RunEpoch(decider, epoch, DkLike, 340);
            if (epoch == 1) {
                continue;
            }
            if (epoch % 256 == 0) {
                CHECK(run.refreshing);
                CHECK_FALSE(run.plan_buy_first);
                CHECK(run.rented == 75); // floor(2200 / 29)
                CHECK(run.bought);
                CHECK(run.cost <= 2 * BestFixed(DkLike, 340));
            } else {
                CHECK_FALSE(run.refreshing);
                CHECK(run.bought_first);
            }
        }
        (void)decider.AtEntry(1031);
        CHECK(decider.GetCounters().refreshes == 4);
        CHECK(decider.GetCounters().bought_mid == 5); // the bootstrap and the four refreshes
    }
    {
        // Renting: every 512th epoch buys at the first entry (S measured again); the 256 rule leaves it alone.
        Decider decider;
        for (u64 epoch = 1; epoch <= 1030; ++epoch) {
            INFO("epoch " << epoch);
            const EpochRun run = RunEpoch(decider, epoch, ZeldaLike, 4);
            CHECK(run.refreshing == (epoch % 512 == 0));
            CHECK(run.bought_first == (epoch % 512 == 0));
        }
        (void)decider.AtEntry(1031);
        CHECK(decider.GetCounters().refreshes == 2);
    }
}

TEST_CASE("gpu written list decider: E <= C never buys outside the bootstrap and the refresh", "[gpu-written-list]") {
    for (const Costs costs : {Costs{500, 2, 2}, Costs{500, 1, 3}}) {
        INFO("E " << costs.e << " C " << costs.c);
        Decider decider;
        const EpochRun first = RunEpoch(decider, 1, costs, 20);
        CHECK(first.rented == 8);
        CHECK(first.bought);
        CHECK(decider.BreakEven() == std::numeric_limits<double>::infinity());
        for (u64 epoch = 2; epoch <= 600; ++epoch) {
            INFO("epoch " << epoch);
            const EpochRun run = RunEpoch(decider, epoch, costs, 20);
            CHECK(run.bought == (epoch == 512));
            CHECK(run.rented == (epoch == 512 ? 0u : 20u));
        }
    }
}

TEST_CASE("gpu written list decider: a retake in a bought epoch is a buy, not a new epoch", "[gpu-written-list]") {
    Decider decider;
    for (u64 epoch = 1; epoch <= 3; ++epoch) {
        (void)RunEpoch(decider, epoch, DkLike, 340);
    }
    const EpochRun run = RunEpoch(decider, 4, DkLike, 340, 100);
    CHECK(run.bought_first);
    CHECK(run.cost == 2 * 2200 + 338);
    (void)decider.AtEntry(5);
    CHECK(decider.GetCounters().retakes == 1);
    CHECK(decider.GetCounters().bought_first == 3);
    CHECK(decider.EntriesPerEpoch() == Catch::Approx(340.0));
}

TEST_CASE("gpu written list decider: an epoch with no entry noted is not a sample", "[gpu-written-list]") {
    Decider decider;
    (void)RunEpoch(decider, 1, ZeldaLike, 4);
    REQUIRE(decider.EntriesPerEpoch() == 0.0); // epoch 1 still open
    (void)decider.AtEntry(2);                  // asked, nothing noted (the snapshot could not be taken)
    (void)RunEpoch(decider, 3, ZeldaLike, 4);
    (void)decider.AtEntry(4);
    CHECK(decider.EntriesPerEpoch() == 4.0);
    CHECK(decider.GetCounters().rented_only == 2);
}

TEST_CASE("gpu written list decider: n_hat with alpha 1/4, the costs with alpha 1/8", "[gpu-written-list]") {
    Decider decider;
    (void)RunEpoch(decider, 1, ZeldaLike, 4);
    (void)RunEpoch(decider, 2, ZeldaLike, 8);
    (void)decider.AtEntry(3);
    CHECK(decider.EntriesPerEpoch() == Catch::Approx(4.0 + (8.0 - 4.0) / 4.0));
    Decider costs;
    REQUIRE(costs.AtEntry(1) == Decision::Rent);
    costs.NoteRent(100);
    REQUIRE(costs.AtEntry(1) == Decision::Rent);
    costs.NoteRent(20);
    CHECK(costs.EntryCost() == Catch::Approx(100.0 + (20.0 - 100.0) / 8.0));
}

TEST_CASE("gpu written list decider: an epoch costs at most twice the better fixed choice, plus one S when it bought at "
          "the first entry or one S or E when it refreshed",
          "[gpu-written-list]") {
    std::mt19937_64 rng{20261117};
    for (int sequence = 0; sequence < 60; ++sequence) {
        const Costs costs{std::uniform_int_distribution<u64>{50, 6000}(rng),
                          std::uniform_int_distribution<u64>{5, 300}(rng),
                          std::uniform_int_distribution<u64>{0, 4}(rng)};
        INFO("sequence " << sequence << " S " << costs.s << " E " << costs.e << " C " << costs.c);
        Decider decider;
        u64 epoch = 1;
        u64 checked = 0;
        // Scenes of random length and size, some with a wide spread inside.
        while (epoch < 1500) {
            const u64 scene = std::uniform_int_distribution<u64>{1, 200}(rng);
            const u64 typical = std::uniform_int_distribution<u64>{1, 400}(rng);
            const u64 spread = std::uniform_int_distribution<u64>{0, typical}(rng);
            for (u64 i = 0; i < scene; ++i, ++epoch) {
                const u64 entries =
                    (std::max)(u64{1}, typical - spread / 2 + std::uniform_int_distribution<u64>{0, spread}(rng));
                // The bound needs the true costs: the bootstrap (S or C not measured yet) is left out.
                const bool measured = decider.Known() && decider.ComposeKnown();
                const EpochRun run = RunEpoch(decider, epoch, costs, entries);
                if (!measured) {
                    continue;
                }
                ++checked;
                INFO("epoch " << epoch << " entries " << entries << " b " << run.break_even);
                // A wrong prediction to buy at the first entry costs one S more at most. A refresh costs one S more
                // where b >= 1; where S < E - C, b is clamped to 1 and the refresh still rents one entry: one E more.
                const u64 refresh = run.refreshing ? (std::max)(costs.s, costs.e) : 0;
                const u64 predicted = run.plan_buy_first && !run.refreshing ? costs.s : 0;
                REQUIRE(run.cost <= 2 * BestFixed(costs, entries) + predicted + refresh);
                REQUIRE(run.rented_after_buy == 0);
            }
        }
        CHECK(checked > 1000);
    }
}

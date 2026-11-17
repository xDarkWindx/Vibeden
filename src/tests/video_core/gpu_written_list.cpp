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

namespace {
using Chooser = L::ReadModeChooser;
using Mode = Chooser::Mode;

/// One epoch with `entries` positive entries, each costing the cost of the mode the chooser gave; returns that mode.
Mode RunEpoch(Chooser& chooser, u64 epoch, u64 snapshot_cost, u64 entry_cost, int entries = 4) {
    const Mode mode = chooser.ModeFor(epoch);
    for (int i = 0; i < entries; ++i) {
        CHECK(chooser.ModeFor(epoch) == mode);
        chooser.Note(epoch, mode == Mode::Snapshot ? snapshot_cost : entry_cost);
    }
    return mode;
}
} // namespace

TEST_CASE("gpu written list chooser: starts in the snapshot, then tries the mode never measured", "[gpu-written-list]") {
    Chooser chooser;
    CHECK_FALSE(chooser.Measured(Mode::Snapshot));
    CHECK_FALSE(chooser.Measured(Mode::Entry));
    CHECK(RunEpoch(chooser, 1, 100, 10) == Mode::Snapshot);
    CHECK(chooser.GetCounters().probes == 0);
    // The entry mode was never measured: the next epoch tries it, a probe.
    CHECK(RunEpoch(chooser, 2, 100, 10) == Mode::Entry);
    CHECK(chooser.GetCounters().probes == 1);
    CHECK(chooser.Measured(Mode::Snapshot));
    CHECK(chooser.Average(Mode::Snapshot) == 100.0);
    // An epoch is closed when the next one starts.
    CHECK(RunEpoch(chooser, 3, 100, 10) == Mode::Entry);
    CHECK(chooser.Average(Mode::Entry) == 10.0);
    CHECK(chooser.GetCounters().epochs[0] == 1);
    CHECK(chooser.GetCounters().epochs[1] == 2);
}

TEST_CASE("gpu written list chooser: stays in the cheaper mode and counts the switch", "[gpu-written-list]") {
    Chooser chooser;
    u64 epoch = 1;
    RunEpoch(chooser, epoch++, 500, 100);
    RunEpoch(chooser, epoch++, 500, 100);
    for (int i = 0; i < 20; ++i) {
        CHECK(RunEpoch(chooser, epoch++, 500, 100) == Mode::Entry);
    }
    CHECK(chooser.GetCounters().switches == 1);
    CHECK(chooser.Preferred() == Mode::Entry);

    Chooser snapshot_cheaper;
    epoch = 1;
    RunEpoch(snapshot_cheaper, epoch++, 50, 100);
    RunEpoch(snapshot_cheaper, epoch++, 50, 100);
    for (int i = 0; i < 20; ++i) {
        CHECK(RunEpoch(snapshot_cheaper, epoch++, 50, 100) == Mode::Snapshot);
    }
    CHECK(snapshot_cheaper.GetCounters().switches == 0);

    // A tie keeps the snapshot.
    Chooser tie;
    epoch = 1;
    RunEpoch(tie, epoch++, 100, 100);
    RunEpoch(tie, epoch++, 100, 100);
    for (int i = 0; i < 20; ++i) {
        CHECK(RunEpoch(tie, epoch++, 100, 100) == Mode::Snapshot);
    }
    CHECK(tie.GetCounters().switches == 0);
}

TEST_CASE("gpu written list chooser: one probe of the other mode every 64 epochs of the preferred one",
          "[gpu-written-list]") {
    Chooser chooser;
    u64 epoch = 1;
    // Equal costs: the ratio is 1, the interval the base 64, and a tie keeps the snapshot.
    RunEpoch(chooser, epoch++, 100, 100); // snapshot measured
    RunEpoch(chooser, epoch++, 100, 100); // entry measured (the first probe)
    REQUIRE(chooser.GetCounters().probes == 1);
    for (int round = 0; round < 3; ++round) {
        for (int i = 0; i < 64; ++i) {
            INFO("round " << round << " epoch " << i);
            CHECK(RunEpoch(chooser, epoch++, 100, 100) == Mode::Snapshot);
        }
        CHECK(RunEpoch(chooser, epoch++, 100, 100) == Mode::Entry);
        CHECK(chooser.GetCounters().probes == 2 + static_cast<u64>(round));
    }
}

TEST_CASE("gpu written list chooser: a probe refreshes the average and the preference follows the averages",
          "[gpu-written-list]") {
    Chooser chooser;
    u64 epoch = 1;
    RunEpoch(chooser, epoch++, 100, 100);
    RunEpoch(chooser, epoch++, 100, 100);
    for (int i = 0; i < 64; ++i) {
        RunEpoch(chooser, epoch++, 100, 100);
    }
    // The entry mode became much cheaper: the probe epoch sees it, and the average moves by an eighth of the distance;
    // it is then below the snapshot's, so the next epoch is read per entry (one switch).
    CHECK(RunEpoch(chooser, epoch++, 100, 1) == Mode::Entry);
    CHECK(RunEpoch(chooser, epoch++, 100, 1) == Mode::Entry); // closes the probe epoch
    CHECK(chooser.Average(Mode::Entry) == Catch::Approx(100.0 + (1.0 - 100.0) / 8.0));
    CHECK(chooser.Average(Mode::Snapshot) == 100.0);
    CHECK(chooser.GetCounters().switches == 1);
    // Fed cheap entry samples (the next probe is 64 epochs away; ModeFor is asked by hand), the average falls under 50.
    u64 more = epoch + 1000;
    chooser = Chooser{};
    RunEpoch(chooser, more++, 50, 40);
    RunEpoch(chooser, more++, 50, 40);
    for (int i = 0; i < 5; ++i) {
        CHECK(RunEpoch(chooser, more++, 50, 40) == Mode::Entry);
    }
    CHECK(chooser.Preferred() == Mode::Entry);
}

TEST_CASE("gpu written list chooser: an epoch with no entry is not a sample", "[gpu-written-list]") {
    Chooser chooser;
    // Asked, no entry noted: nothing measured, nothing counted toward a probe.
    CHECK(chooser.ModeFor(1) == Mode::Snapshot);
    CHECK(chooser.ModeFor(2) == Mode::Snapshot);
    CHECK_FALSE(chooser.Measured(Mode::Snapshot));
    CHECK(chooser.Average(Mode::Snapshot) == 0.0);
    RunEpoch(chooser, 3, 80, 40);
    CHECK(chooser.ModeFor(4) == Mode::Entry); // closes epoch 3, tries entry
    CHECK(chooser.Average(Mode::Snapshot) == 80.0);
    // An empty epoch in entry mode leaves it unmeasured: it is tried again, and the snapshot average is untouched.
    CHECK(chooser.ModeFor(5) == Mode::Entry);
    CHECK_FALSE(chooser.Measured(Mode::Entry));
    CHECK(chooser.Average(Mode::Snapshot) == 80.0);
    RunEpoch(chooser, 6, 80, 40);
    RunEpoch(chooser, 7, 80, 40);
    CHECK(chooser.Average(Mode::Entry) == 40.0);
    // Empty epochs between measured ones do not count toward the 64.
    for (u64 e = 100; e < 100 + 200; ++e) {
        const Mode got = chooser.ModeFor(e);
        CHECK(got == chooser.Preferred());
    }
}

TEST_CASE("gpu written list chooser: the mode holds for a whole epoch whatever its entries cost", "[gpu-written-list]") {
    Chooser chooser;
    RunEpoch(chooser, 1, 100, 10);
    RunEpoch(chooser, 2, 100, 10);
    const Mode mode = chooser.ModeFor(3);
    for (int i = 0; i < 100; ++i) {
        chooser.Note(3, i % 2 == 0 ? 1 : 100000);
        REQUIRE(chooser.ModeFor(3) == mode);
    }
    // The cost of the epoch is the sum over its entries divided by their number.
    (void)chooser.ModeFor(4); // closes epoch 3
    const double sample = (50.0 * 1 + 50.0 * 100000) / 100.0;
    const double before = mode == Mode::Entry ? 10.0 : 100.0;
    CHECK(chooser.Average(mode) == Catch::Approx(before + (sample - before) / 8.0));
}

TEST_CASE("gpu written list chooser: the probe interval grows with the gap between the averages, up to 16 times",
          "[gpu-written-list]") {
    // A gap of 10x probes every 640 epochs; a gap beyond 16x is clamped to 1024; a near tie stays at 64.
    const auto probe_gap = [](u64 snapshot_cost, u64 entry_cost) {
        Chooser chooser;
        u64 epoch = 1;
        RunEpoch(chooser, epoch++, snapshot_cost, entry_cost);
        RunEpoch(chooser, epoch++, snapshot_cost, entry_cost);
        const u64 probes_before = chooser.GetCounters().probes;
        u64 since = 0;
        // Epochs run until the next probe; the count of the others in between is the interval.
        for (int guard = 0; guard < 5000; ++guard) {
            const Mode preferred_before = chooser.Preferred();
            (void)preferred_before;
            RunEpoch(chooser, epoch++, snapshot_cost, entry_cost);
            if (chooser.GetCounters().probes != probes_before) {
                return since;
            }
            ++since;
        }
        return u64{5000};
    };
    CHECK(L::ReadModeChooser{}.ProbeEpochs() == 64.0);
    CHECK(probe_gap(100, 105) == 68); // 64 x 1.05, rounded up to whole epochs
    CHECK(probe_gap(100, 1000) == 640);
    CHECK(probe_gap(1000, 100) == 640);
    CHECK(probe_gap(100, 100000) == 1024);
    CHECK(probe_gap(100, 1600) == 1024);
    CHECK(probe_gap(100, 100) == 64);
}

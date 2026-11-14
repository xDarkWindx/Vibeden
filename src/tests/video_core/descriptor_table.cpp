// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// V2.1 (docs/speed-round.md): the REAL video_core/texture_cache/descriptor_table.h, whose Invalidate only marks the
// table and whose next Read clears the bitmap (ported from Frizti/Fritchii dbd9572a, Eglantine), against a frozen copy
// of the class as it was before (4aa2d554, Invalidate cleared the bitmap at once). Random sequences of Read, guest
// memory writes, Invalidate and Synchronize run on both; every Read must give the same (descriptor, is_new), every
// entry must read as read or not read the same way (IsRead against the bitmap the old readers looked at: the
// statistics of VisitImageView and CaptureBank), and the copies of the entries must be the same. Run by
// tools/cq-harness and by tests.exe.

#include <array>
#include <cstring>
#include <random>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/texture_cache/descriptor_table.h"
#include "video_core/textures/texture.h"

namespace {

using Entry = Tegra::Texture::TICEntry;

// The class as of 4aa2d554 (descriptor_table.h), only renamed and with Read a template on the memory manager like the
// real one now is. Do not update it: it is the oracle.
template <typename T>
class FrozenDescriptorTable {
public:
    [[nodiscard]] bool Synchronize(GPUVAddr gpu_addr, u32 limit) noexcept {
        bool ret = !(current_gpu_addr == gpu_addr && current_limit == limit);
        if (ret) {
            Refresh(gpu_addr, limit);
        }
        return ret;
    }

    void Invalidate() noexcept {
        std::ranges::fill(read_descriptors, 0);
    }

    template <class MemoryManager>
    [[nodiscard]] std::pair<T, bool> Read(MemoryManager const& gpu_memory, u32 index) noexcept {
        const GPUVAddr gpu_addr = current_gpu_addr + index * sizeof(T);
        std::pair<T, bool> result;
        const bool one_page = (gpu_addr & Core::Memory::YUZU_PAGEMASK) + sizeof(T) <= Core::Memory::YUZU_PAGESIZE;
        if (const u8* const host = one_page ? gpu_memory.GetPointer(gpu_addr) : nullptr) {
            std::memcpy(std::addressof(result.first), host, sizeof(T));
        } else {
            gpu_memory.ReadBlockUnsafe(gpu_addr, std::addressof(result.first), sizeof(T));
        }
        if ((read_descriptors[index / 64] & (1ULL << (index % 64))) != 0) {
            result.second = result.first != descriptors[index];
        } else {
            read_descriptors[index / 64] |= 1ULL << (index % 64);
            result.second = true;
        }
        if (result.second) {
            descriptors[index] = result.first;
        }
        return result;
    }

    void Refresh(GPUVAddr gpu_addr, u32 limit) noexcept {
        current_gpu_addr = gpu_addr;
        current_limit = limit;
        const size_t num_descriptors = ((limit + 0x80000) & (~0x7ffff)) + 1;
        size_t old_size = read_descriptors.size();
        read_descriptors.resize(Common::DivCeil(num_descriptors, 64U));
        old_size = (std::min)(old_size, read_descriptors.size());
        std::fill(read_descriptors.begin(), read_descriptors.begin() + old_size, 0);
        descriptors.resize(num_descriptors);
    }

    // What VisitImageView's statistics and CaptureBank read before IsRead existed.
    [[nodiscard]] bool BitSet(u32 index) const noexcept {
        return index / 64 < read_descriptors.size() && (read_descriptors[index / 64] & (1ULL << (index % 64))) != 0;
    }

    std::vector<u64> read_descriptors;
    std::vector<T> descriptors;
    GPUVAddr current_gpu_addr{};
    u32 current_limit{};
};

// Guest memory: a flat range at kBase. GetPointer gives no pointer for the odd pages, so both read paths of Read run.
class FakeMemory {
public:
    static constexpr GPUVAddr kBase = 0x10000000;
    static constexpr size_t kSize = 16 * Core::Memory::YUZU_PAGESIZE;

    FakeMemory() : bytes(kSize) {}

    [[nodiscard]] const u8* GetPointer(GPUVAddr addr) const {
        const u64 page = (addr - kBase) >> Core::Memory::YUZU_PAGEBITS;
        return page % 2 == 0 ? bytes.data() + (addr - kBase) : nullptr;
    }

    void ReadBlockUnsafe(GPUVAddr addr, void* dest, std::size_t size) const {
        std::memcpy(dest, bytes.data() + (addr - kBase), size);
    }

    std::vector<u8> bytes;
};

struct Table {
    GPUVAddr address;
    u32 limit;
};

[[nodiscard]] Table RandomTable(std::mt19937& rng) {
    // A base that is not a multiple of the entry size makes some entries straddle a page.
    const u32 limit = std::uniform_int_distribution<u32>{0, 200}(rng);
    const u64 span = (u64{limit} + 1) * sizeof(Entry);
    const u64 offset = std::uniform_int_distribution<u64>{0, FakeMemory::kSize - span}(rng) & ~u64{3};
    return {FakeMemory::kBase + offset, limit};
}

void Run(u32 seed, int steps) {
    std::mt19937 rng{seed};
    FakeMemory memory;
    for (u8& b : memory.bytes) {
        b = static_cast<u8>(rng() % 3); // Few distinct values: rewrites often put back the same entry
    }
    VideoCommon::DescriptorTable<Entry> lazy;
    FrozenDescriptorTable<Entry> eager;
    Table table = RandomTable(rng);
    REQUIRE(lazy.Synchronize(table.address, table.limit) == eager.Synchronize(table.address, table.limit));
    std::uniform_int_distribution<int> op{0, 99};
    for (int step = 0; step < steps; ++step) {
        const int what = op(rng);
        const u32 index = std::uniform_int_distribution<u32>{0, table.limit}(rng);
        if (what < 45) {
            const auto [lazy_entry, lazy_new] = lazy.Read(memory, index);
            const auto [eager_entry, eager_new] = eager.Read(memory, index);
            INFO("seed " << seed << " step " << step << " Read " << index);
            REQUIRE(lazy_new == eager_new);
            REQUIRE(lazy_entry == eager_entry);
        } else if (what < 70) {
            // A guest write over (part of) one entry, sometimes with the bytes it already had.
            const u64 at = table.address - FakeMemory::kBase + u64{index} * sizeof(Entry) +
                           std::uniform_int_distribution<u64>{0, sizeof(Entry) - 1}(rng);
            memory.bytes[at] = static_cast<u8>(rng() % 3);
        } else if (what < 82) {
            lazy.Invalidate();
            eager.Invalidate();
        } else if (what < 88) {
            // The engine's table register: the same table half of the time (no refresh), another one otherwise.
            if (rng() % 2 == 0) {
                table = RandomTable(rng);
            }
            INFO("seed " << seed << " step " << step << " Synchronize");
            REQUIRE(lazy.Synchronize(table.address, table.limit) == eager.Synchronize(table.address, table.limit));
        } else {
            INFO("seed " << seed << " step " << step << " IsRead " << index);
            REQUIRE(lazy.IsRead(index) == eager.BitSet(index));
        }
    }
    // Every entry, at the end: read or not, and the copies the bank capture compares against.
    for (u32 index = 0; index <= table.limit; ++index) {
        INFO("seed " << seed << " end, entry " << index);
        REQUIRE(lazy.IsRead(index) == eager.BitSet(index));
        if (eager.BitSet(index)) {
            REQUIRE(lazy.descriptors[index] == eager.descriptors[index]);
        }
    }
}

TEST_CASE("descriptor table: the deferred clear reads as the old one", "[descriptor-table]") {
    for (u32 seed = 1; seed <= 200; ++seed) {
        Run(seed, 2000);
    }
}

TEST_CASE("descriptor table: an invalidated table reads every entry as new", "[descriptor-table]") {
    FakeMemory memory;
    VideoCommon::DescriptorTable<Entry> table;
    REQUIRE(table.Synchronize(FakeMemory::kBase, 7));
    for (u32 index = 0; index <= 7; ++index) {
        REQUIRE(table.Read(memory, index).second);
        REQUIRE_FALSE(table.Read(memory, index).second);
        REQUIRE(table.IsRead(index));
    }
    table.Invalidate();
    for (u32 index = 0; index <= 7; ++index) {
        // Not read since the invalidation, before and after the first Read clears the bitmap.
        REQUIRE_FALSE(table.IsRead(index));
    }
    REQUIRE(table.Read(memory, 3).second);
    REQUIRE(table.IsRead(3));
    REQUIRE_FALSE(table.IsRead(4));
    REQUIRE(table.Read(memory, 4).second);
    REQUIRE_FALSE(table.Read(memory, 3).second);
}

} // namespace

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

#include "common/alignment.h"
#include "common/common_types.h"
#include "common/div_ceil.h"
#include "core/memory.h"
#include "common/assert.h"
#include "video_core/map_generation.h"
#include "video_core/memory_manager.h"
#include "video_core/rasterizer_interface.h"

namespace VideoCommon {

template <typename T>
class DescriptorTable {
public:
    [[nodiscard]] bool Synchronize(GPUVAddr gpu_addr, u32 limit) noexcept {
        bool ret = !(current_gpu_addr == gpu_addr && current_limit == limit);
        if (ret) {
            Refresh(gpu_addr, limit);
        }
        return ret;
    }

    /// Every entry reads as new on its next Read. The bitmap is cleared on that Read, not here: the texture cache
    /// invalidates every channel's image tables for each image it deletes, dozens of times a frame while its
    /// collector runs (V2.1 of docs/speed-round.md; ported from Frizti/Fritchii dbd9572a, Eglantine).
    void Invalidate() noexcept {
        invalidated = true;
    }

    /// Whether entry `index` was read since the last Invalidate or Refresh, as Read sees it. Readers of the bitmap
    /// other than Read go through here, so the deferred clear is never visible to them.
    [[nodiscard]] bool IsRead(u32 index) const noexcept {
        return !invalidated && index / 64 < read_descriptors.size() &&
               (read_descriptors[index / 64] & (1ULL << (index % 64))) != 0;
    }

    /// Read entry `index` and report whether it is new or changed since the last Read/Invalidate/Refresh.
    /// When unchanged (the common hot-path case), `out_descriptor` is not populated, avoiding a 32-byte copy.
    template <class MemoryManager>
    [[nodiscard]] bool ReadIfChanged(MemoryManager const& gpu_memory, u32 index, T& out_descriptor) noexcept {
        DEBUG_ASSERT(index <= current_limit);
        if (invalidated) [[unlikely]] {
            std::ranges::fill(read_descriptors, 0);
            invalidated = false;
        }
        const GPUVAddr gpu_addr = current_gpu_addr + index * sizeof(T);
        // This runs for every texture and sampler of every draw. An entry within one device page is
        // contiguous in host memory, so a single page lookup replaces the generic block read.
        const bool one_page = (gpu_addr & Core::Memory::YUZU_PAGEMASK) + sizeof(T) <= Core::Memory::YUZU_PAGESIZE;
        const u8* const host = one_page ? ReadHostPointer(gpu_memory, gpu_addr) : nullptr;
        const u64 bit_mask = 1ULL << (index & 63);
        u64& word = read_descriptors[index >> 6];
        if ((word & bit_mask) != 0) [[likely]] {
            if (host != nullptr) [[likely]] {
                if (std::memcmp(host, std::addressof(descriptors[index]), sizeof(T)) == 0) [[likely]] {
                    return false;
                }
                std::memcpy(std::addressof(out_descriptor), host, sizeof(T));
                descriptors[index] = out_descriptor;
                return true;
            }
            gpu_memory.ReadBlockUnsafe(gpu_addr, std::addressof(out_descriptor), sizeof(T));
            if (out_descriptor == descriptors[index]) {
                return false;
            }
            descriptors[index] = out_descriptor;
            return true;
        }
        word |= bit_mask;
        if (host != nullptr) [[likely]] {
            std::memcpy(std::addressof(out_descriptor), host, sizeof(T));
        } else {
            gpu_memory.ReadBlockUnsafe(gpu_addr, std::addressof(out_descriptor), sizeof(T));
        }
        descriptors[index] = out_descriptor;
        return true;
    }

    /// A template on the memory manager so the cloud test reads guest memory through a stand-in
    /// (src/tests/video_core/descriptor_table.cpp); the texture cache passes Tegra::MemoryManager.
    template <class MemoryManager>
    [[nodiscard]] std::pair<T, bool> Read(MemoryManager const& gpu_memory, u32 index) noexcept {
        T descriptor;
        if (ReadIfChanged(gpu_memory, index, descriptor)) {
            return {descriptor, true};
        }
        return {descriptors[index], false};
    }

    void Refresh(GPUVAddr gpu_addr, u32 limit) noexcept {
        current_gpu_addr = gpu_addr;
        current_limit = limit;
        // Mario Brothership reallocates a lot of times, so use aggressive pre-alloc sizes
        // std::vector<T> by default uses quadratic growth, but that isn't even enough to satisfy brothership
        const size_t num_descriptors = ((limit + 0x80000) & (~0x7ffff)) + 1;
        size_t old_size = read_descriptors.size();
        read_descriptors.resize(Common::DivCeil(num_descriptors, 64U));
        old_size = (std::min)(old_size, read_descriptors.size());
        std::fill(read_descriptors.begin(), read_descriptors.begin() + old_size, 0);
        invalidated = false; // The whole bitmap is clear already
        //
        descriptors.resize(num_descriptors);
    }

    struct PageCacheEntry {
        const void* owner{};
        u64 generation{};
        GPUVAddr gpu_page{};
        const u8* host_page{};
    };
    static constexpr size_t PAGE_CACHE_SIZE = 16;

    template <class MemoryManager>
    [[nodiscard]] const u8* ReadHostPointer(MemoryManager const& gpu_memory, GPUVAddr gpu_addr) noexcept {
        if constexpr (requires(const MemoryManager& m) { m.CommandMapGeneration(); }) {
            const GPUVAddr gpu_page = gpu_addr & ~u64{Core::Memory::YUZU_PAGEMASK};
            const u64 offset = gpu_addr & Core::Memory::YUZU_PAGEMASK;
            // Reader protocol (video_core/map_generation.h): read generation before page table lookup,
            // and only cache entries observed while the mapping generation is stable.
            const u64 gen = gpu_memory.CommandMapGeneration();
            auto& slot = page_cache[(gpu_page >> Core::Memory::YUZU_PAGEBITS) & (PAGE_CACHE_SIZE - 1)];
            if (slot.host_page != nullptr && slot.gpu_page == gpu_page && slot.generation == gen &&
                slot.owner == static_cast<const void*>(&gpu_memory)) [[likely]] {
                return slot.host_page + offset;
            }
            const u8* const host_page = gpu_memory.GetPointer(gpu_page);
            if (host_page != nullptr && VideoCommon::MapGeneration::Stable(gen)) {
                slot = {static_cast<const void*>(&gpu_memory), gen, gpu_page, host_page};
            }
            return host_page != nullptr ? host_page + offset : nullptr;
        } else {
            return gpu_memory.GetPointer(gpu_addr);
        }
    }

    std::vector<u64> read_descriptors;
    std::vector<T> descriptors;
    std::array<PageCacheEntry, PAGE_CACHE_SIZE> page_cache{};
    GPUVAddr current_gpu_addr{};
    u32 current_limit{};
    bool invalidated{}; ///< read_descriptors is to be cleared before the next Read (see IsRead)
};

} // namespace VideoCommon

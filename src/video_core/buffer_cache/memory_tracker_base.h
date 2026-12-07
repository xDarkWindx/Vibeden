// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <bit>
#include <deque>
#include <limits>
#include <type_traits>
#include "common/container/unordered_set.h"
#include <utility>

#include "common/alignment.h"
#include "common/common_types.h"
#include "video_core/buffer_cache/word_manager.h"

namespace VideoCommon {

template <typename DeviceTracker>
class MemoryTrackerBase {
    static constexpr size_t MAX_CPU_PAGE_BITS = 34;
    static constexpr size_t HIGHER_PAGE_BITS = 22;
    static constexpr size_t HIGHER_PAGE_SIZE = 1ULL << HIGHER_PAGE_BITS;
    static constexpr size_t HIGHER_PAGE_MASK = HIGHER_PAGE_SIZE - 1ULL;
    static constexpr size_t NUM_HIGH_PAGES = 1ULL << (MAX_CPU_PAGE_BITS - HIGHER_PAGE_BITS);
    static constexpr size_t MANAGER_POOL_SIZE = 32;
    static constexpr size_t WORDS_STACK_NEEDED = HIGHER_PAGE_SIZE / BYTES_PER_WORD;
    using Manager = WordManager<DeviceTracker, WORDS_STACK_NEEDED, HIGHER_PAGE_SIZE>;

public:
    MemoryTrackerBase(DeviceTracker& device_tracker_) : device_tracker{&device_tracker_} {}
    ~MemoryTrackerBase() = default;

    /// docs/draw-path-plan.md 11: from now on every change of the GPU-modified answer is also written to `mirror`
    /// (null: none). Called once by the buffer cache before any region is used; regions that exist are updated. The
    /// mirror starts empty: a clear bit asserts nothing.
    void SetHeldMirror(HeldWriteMirror* mirror) {
        held_mirror = mirror;
        for (Manager* manager : top_tier) {
            if (manager) {
                manager->mirror = mirror;
            }
        }
    }

    /// docs/critical-path-study.md 10.143 (BW1): from now on every site of the managers that changes words revokes the
    /// write states of its pages first, and every change of the protection count makes its pages candidates of the
    /// keeper's outermost release (null: none). Called once by the buffer cache before any region is used.
    void SetWriteStateKeeper(BufferWriteStateKeeper* keeper) {
        write_state_keeper = keeper;
        for (Manager* manager : top_tier) {
            if (manager) {
                manager->write_states = keeper;
            }
        }
    }

    /// BW1: the tracker's bits for the 4 KiB page of `address` into `facts` (has_words stays false when no manager covers
    /// it; none is created).
    void PageWordBits(VAddr address, BufferPageFacts& facts) const noexcept {
        const std::size_t page_index{address >> HIGHER_PAGE_BITS};
        if (page_index >= top_tier.size() || top_tier[page_index] == nullptr) {
            return;
        }
        top_tier[page_index]->PageWordBits(address & HIGHER_PAGE_MASK, facts);
    }

    /// Returns the inclusive CPU modified range in a begin end pair
    [[nodiscard]] std::pair<u64, u64> ModifiedCpuRegion(VAddr query_cpu_addr, u64 query_size) noexcept {
        return IteratePairs<true>(query_cpu_addr, query_size, [](Manager* manager, u64 offset, size_t size) {
            return manager->ModifiedRegion(Type::CPU, offset, size);
        });
    }

    /// Returns the inclusive GPU modified range in a begin end pair
    [[nodiscard]] std::pair<u64, u64> ModifiedGpuRegion(VAddr query_cpu_addr, u64 query_size) noexcept {
        return IteratePairs<false>(query_cpu_addr, query_size, [](Manager* manager, u64 offset, size_t size) {
            return manager->ModifiedRegion(Type::GPU, offset, size);
        });
    }

    /// Returns true if a region has been modified from the CPU
    [[nodiscard]] bool IsRegionCpuModified(VAddr query_cpu_addr, u64 query_size) noexcept {
        return IteratePages<true>(query_cpu_addr, query_size, [](Manager* manager, u64 offset, size_t size) {
            return manager->IsRegionModified(Type::CPU, offset, size);
        });
    }

    /// Exact O(1) check that ForEachUploadRange(query_cpu_addr, query_size) is a complete no-op:
    /// every covered 4 MiB manager already exists and has neither CPU nor Untracked bits set in the range.
    [[nodiscard]] bool IsRangeCpuCleanFast(VAddr query_cpu_addr, u64 query_size) const noexcept {
        if (query_size == 0) [[unlikely]] {
            return true;
        }
        if (query_size > (u64{64} << 20)) [[unlikely]] {
            return false;
        }
        std::size_t page_index{query_cpu_addr >> HIGHER_PAGE_BITS};
        const std::size_t last_index{(query_cpu_addr + query_size - 1) >> HIGHER_PAGE_BITS};
        if (last_index >= top_tier.size()) [[unlikely]] {
            return false;
        }
        if (page_index == last_index) [[likely]] {
            const Manager* const manager = top_tier[page_index];
            return manager != nullptr &&
                   manager->IsRangeCpuClean(query_cpu_addr & HIGHER_PAGE_MASK, query_size);
        }
        u64 page_offset = query_cpu_addr & HIGHER_PAGE_MASK;
        u64 remaining = query_size;
        for (; page_index <= last_index; ++page_index) {
            const Manager* const manager = top_tier[page_index];
            if (manager == nullptr) {
                return false;
            }
            const u64 chunk = (std::min)(HIGHER_PAGE_SIZE - page_offset, remaining);
            if (!manager->IsRangeCpuClean(page_offset, chunk)) {
                return false;
            }
            page_offset = 0;
            remaining -= chunk;
        }
        return true;
    }

    /// Returns true when MarkRegionAsCpuModified over the region would change nothing. Creates no region: a page without
    /// a manager is not asked (docs/draw-path-plan.md 18.2 item 5, statistics only).
    [[nodiscard]] bool IsCpuWriteQuiet(VAddr query_cpu_addr, u64 query_size) noexcept {
        return !IteratePages<false>(query_cpu_addr, query_size, [](Manager* manager, u64 offset, size_t size) {
            return !manager->IsCpuWriteQuiet(offset, size);
        });
    }

    /// Returns true when MarkRegionAsWrittenTracked over the region would change nothing. Creates no region.
    [[nodiscard]] bool IsEngineWriteQuiet(VAddr query_cpu_addr, u64 query_size) noexcept {
        return !IteratePages<false>(query_cpu_addr, query_size, [](Manager* manager, u64 offset, size_t size) {
            return !manager->IsEngineWriteQuiet(offset, size);
        });
    }

    /// Returns true if a region has been modified from the GPU
    [[nodiscard]] bool IsRegionGpuModified(VAddr query_cpu_addr, u64 query_size) noexcept {
        return IteratePages<false>(query_cpu_addr, query_size, [](Manager* manager, u64 offset, size_t size) {
            return manager->IsRegionModified(Type::GPU, offset, size);
        });
    }

    /// Returns true if a region has been marked as Preflushable
    [[nodiscard]] bool IsRegionPreflushable(VAddr query_cpu_addr, u64 query_size) noexcept {
        return IteratePages<false>(query_cpu_addr, query_size, [](Manager* manager, u64 offset, size_t size) {
            return manager->IsRegionModified(Type::Preflushable, offset, size);
        });
    }

    /// Mark region as CPU modified, notifying the device_tracker about this change
    void MarkRegionAsCpuModified(VAddr dirty_cpu_addr, u64 query_size) {
        IteratePages<true>(dirty_cpu_addr, query_size, [](Manager* manager, u64 offset, size_t size) {
            manager->ChangeRegionState(Type::CPU, true, manager->cpu_addr + offset, size);
        });
    }

    /// Mark region CPU-modified for an engine write without unprotecting host pages (skips VirtualProtect pair).
    void MarkRegionAsWrittenTracked(VAddr dirty_cpu_addr, u64 query_size) noexcept {
        IteratePages<false>(dirty_cpu_addr, query_size, [](Manager* manager, u64 offset, size_t size) {
            manager->MarkWrittenTracked(manager->cpu_addr + offset, size);
        });
    }

    /// Unmark region as CPU modified, notifying the device_tracker about this change
    void UnmarkRegionAsCpuModified(VAddr dirty_cpu_addr, u64 query_size) {
        IteratePages<true>(dirty_cpu_addr, query_size, [](Manager* manager, u64 offset, size_t size) {
            manager->ChangeRegionState(Type::CPU, false, manager->cpu_addr + offset, size);
        });
    }

    /// Mark region as modified from the host GPU
    void MarkRegionAsGpuModified(VAddr dirty_cpu_addr, u64 query_size) noexcept {
        IteratePages<true>(dirty_cpu_addr, query_size, [](Manager* manager, u64 offset, size_t size) {
            manager->ChangeRegionState(Type::GPU, true, manager->cpu_addr + offset, size);
        });
    }

    /// Mark region as modified from the host GPU
    void MarkRegionAsPreflushable(VAddr dirty_cpu_addr, u64 query_size) noexcept {
        IteratePages<true>(dirty_cpu_addr, query_size, [](Manager* manager, u64 offset, size_t size) {
            manager->ChangeRegionState(Type::Preflushable, true, manager->cpu_addr + offset, size);
        });
    }

    /// Unmark region as modified from the host GPU
    void UnmarkRegionAsGpuModified(VAddr dirty_cpu_addr, u64 query_size) noexcept {
        IteratePages<true>(dirty_cpu_addr, query_size, [](Manager* manager, u64 offset, size_t size) {
            manager->ChangeRegionState(Type::GPU, false, manager->cpu_addr + offset, size);
        });
    }

    /// Unmark region as modified from the host GPU
    void UnmarkRegionAsPreflushable(VAddr dirty_cpu_addr, u64 query_size) noexcept {
        IteratePages<true>(dirty_cpu_addr, query_size, [](Manager* manager, u64 offset, size_t size) {
            manager->ChangeRegionState(Type::Preflushable, false, manager->cpu_addr + offset, size);
        });
    }

    /// Mark region as modified from the CPU
    /// but don't mark it as modified until FlusHCachedWrites is called.
    void CachedCpuWrite(VAddr dirty_cpu_addr, u64 query_size) {
        IteratePages<true>(dirty_cpu_addr, query_size, [this](Manager* manager, u64 offset, size_t size) {
            const VAddr cpu_address = manager->cpu_addr + offset;
            manager->ChangeRegionState(Type::CachedCPU, true, cpu_address, size);
            cached_pages.insert(u32(cpu_address >> HIGHER_PAGE_BITS));
        });
    }

    /// Flushes cached CPU writes, and notify the device_tracker about the deltas
    void FlushCachedWrites(VAddr query_cpu_addr, u64 query_size) noexcept {
        IteratePages<false>(query_cpu_addr, query_size, [](Manager* manager, [[maybe_unused]] u64 offset, [[maybe_unused]] size_t size) {
            manager->FlushCachedWrites();
        });
    }

    void FlushCachedWrites() noexcept {
        for (auto id : cached_pages) {
            top_tier[id]->FlushCachedWrites();
        }
        cached_pages.clear();
    }

    /// docs/draw-path-plan.md 32.30 item 2 (BC-G1): the sum of the dirty generations of the managers that cover
    /// [query_cpu_addr, query_cpu_addr + query_size), without creating any. False (nothing to compare) when a part of the
    /// range has no manager, the range is empty or larger than 64 MiB.
    [[nodiscard]] bool DirtyGenerationSum(VAddr query_cpu_addr, u64 query_size, u64& out_sum) {
        if (query_size == 0 || query_size > (u64{64} << 20)) [[unlikely]] {
            return false;
        }
        std::size_t page_index{query_cpu_addr >> HIGHER_PAGE_BITS};
        const std::size_t last_index{(query_cpu_addr + query_size - 1) >> HIGHER_PAGE_BITS};
        if (page_index == last_index) [[likely]] {
            if (page_index >= top_tier.size()) [[unlikely]] {
                return false;
            }
            const Manager* const manager = top_tier[page_index];
            if (manager == nullptr) [[unlikely]] {
                return false;
            }
            out_sum = manager->dirty_gen;
            return true;
        }
        u64 sum = 0;
        for (; page_index <= last_index; ++page_index) {
            if (page_index >= top_tier.size() || top_tier[page_index] == nullptr) {
                return false;
            }
            sum += top_tier[page_index]->dirty_gen;
        }
        out_sum = sum;
        return true;
    }

    /// Record a guest write that does not set CPU dirty bits. Only managers already tracking the range are raised.
    void RaiseDirtyGenerationRange(VAddr address, u64 size) {
        constexpr u64 address_limit = u64{1} << MAX_CPU_PAGE_BITS;
        if (size == 0 || address >= address_limit) {
            return;
        }
        const auto first = address >> HIGHER_PAGE_BITS;
        const auto last = (address + (std::min)(size, address_limit - address) - 1) >> HIGHER_PAGE_BITS;
        for (auto page = first; page <= last; ++page) {
            if (auto* const manager = top_tier[page]) {
                manager->RaiseDirtyGeneration();
            }
        }
    }

    /// Call 'func' for each CPU modified range and unmark those pages as CPU modified
    template <typename Func>
    void ForEachUploadRange(VAddr query_cpu_range, u64 query_size, Func&& func) {
        IteratePages<true>(query_cpu_range, query_size, [&func](Manager* manager, u64 offset, size_t size) {
            manager->ForEachModifiedRange(Type::CPU, true, manager->cpu_addr + offset, size, func);
        });
    }

    /// Call 'func' for each GPU modified range and unmark those pages as GPU modified
    template <typename Func>
    void ForEachDownloadRange(VAddr query_cpu_range, u64 query_size, bool clear, Func&& func) {
        IteratePages<false>(query_cpu_range, query_size, [&func, clear](Manager* manager, u64 offset, size_t size) {
            manager->ForEachModifiedRange(Type::GPU, clear, manager->cpu_addr + offset, size, func);
        });
    }

    template <typename Func>
    void ForEachDownloadRangeAndClear(VAddr query_cpu_range, u64 query_size, Func&& func) {
        IteratePages<false>(query_cpu_range, query_size, [&func](Manager* manager, u64 offset, size_t size) {
            manager->ForEachModifiedRange(Type::GPU, true, manager->cpu_addr + offset, size, func);
        });
    }

private:
    template <bool create_region_on_fail, typename Func>
    bool IteratePages(VAddr cpu_address, size_t size, Func&& func) {
        using FuncReturn = typename std::invoke_result<Func, Manager*, u64, size_t>::type;
        static constexpr bool BOOL_BREAK = std::is_same_v<FuncReturn, bool>;
        std::size_t remaining_size{size};
        std::size_t page_index{cpu_address >> HIGHER_PAGE_BITS};
        u64 page_offset{cpu_address & HIGHER_PAGE_MASK};
        while (remaining_size > 0) {
            const std::size_t copy_amount{
                std::min<std::size_t>(HIGHER_PAGE_SIZE - page_offset, remaining_size)};
            auto* manager{top_tier[page_index]};
            if (manager) {
                if constexpr (BOOL_BREAK) {
                    if (func(manager, page_offset, copy_amount)) {
                        return true;
                    }
                } else {
                    func(manager, page_offset, copy_amount);
                }
            } else if constexpr (create_region_on_fail) {
                CreateRegion(page_index);
                manager = top_tier[page_index];
                if constexpr (BOOL_BREAK) {
                    if (func(manager, page_offset, copy_amount)) {
                        return true;
                    }
                } else {
                    func(manager, page_offset, copy_amount);
                }
            }
            page_index++;
            page_offset = 0;
            remaining_size -= copy_amount;
        }
        return false;
    }

    template <bool create_region_on_fail, typename Func>
    std::pair<u64, u64> IteratePairs(VAddr cpu_address, size_t size, Func&& func) {
        std::size_t remaining_size{size};
        std::size_t page_index{cpu_address >> HIGHER_PAGE_BITS};
        u64 page_offset{cpu_address & HIGHER_PAGE_MASK};
        u64 begin = (std::numeric_limits<u64>::max)();
        u64 end = 0;
        while (remaining_size > 0) {
            const std::size_t copy_amount{
                std::min<std::size_t>(HIGHER_PAGE_SIZE - page_offset, remaining_size)};
            auto* manager{top_tier[page_index]};
            const auto execute = [&] {
                auto [new_begin, new_end] = func(manager, page_offset, copy_amount);
                if (new_begin != 0 || new_end != 0) {
                    const u64 base_address = page_index << HIGHER_PAGE_BITS;
                    begin = (std::min)(new_begin + base_address, begin);
                    end = (std::max)(new_end + base_address, end);
                }
            };
            if (manager) {
                execute();
            } else if constexpr (create_region_on_fail) {
                CreateRegion(page_index);
                manager = top_tier[page_index];
                execute();
            }
            page_index++;
            page_offset = 0;
            remaining_size -= copy_amount;
        }
        if (begin < end) {
            return std::make_pair(begin, end);
        } else {
            return std::make_pair(0ULL, 0ULL);
        }
    }

    void CreateRegion(std::size_t page_index) {
        const VAddr base_cpu_addr = page_index << HIGHER_PAGE_BITS;
        top_tier[page_index] = GetNewManager(base_cpu_addr);
    }

    Manager* GetNewManager(VAddr base_cpu_address) {
        if (free_managers.empty()) {
            manager_pool.emplace_back();
            auto& last_pool = manager_pool.back();
            for (size_t i = 0; i < MANAGER_POOL_SIZE; i++) {
                new (&last_pool[i]) Manager(0, *device_tracker);
                free_managers.push_back(&last_pool[i]);
            }
        }
        Manager* new_manager = free_managers.front();
        new_manager->cpu_addr = base_cpu_address;
        new_manager->mirror = held_mirror;
        new_manager->write_states = write_state_keeper;
        new_manager->RaiseDirtyGeneration(); // BC-G1: a manager given a new region never repeats a generation it had
        free_managers.pop_front();
        return new_manager;
    }

    std::array<Manager*, NUM_HIGH_PAGES> top_tier{};
    std::deque<std::array<Manager, MANAGER_POOL_SIZE>> manager_pool;
    std::deque<Manager*> free_managers;
    ::Common::unordered_set<u32> cached_pages;
    DeviceTracker* device_tracker = nullptr;
    HeldWriteMirror* held_mirror = nullptr;
    BufferWriteStateKeeper* write_state_keeper = nullptr;
};

} // namespace VideoCommon

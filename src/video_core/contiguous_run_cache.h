// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <utility>

// docs/speed-round.md V8.3: the memo of MemoryManager::DeviceContiguousSize. A run is a stretch of GPU addresses mapped
// to one contiguous range of device addresses, found by walking the page table. Before V8.3 every run was dropped by
// any change of the address space's mapping (MapGeneration); here a run is dropped only by a change that touches it,
// with a protocol of its own under this cache's mutex:
//   writer (MemoryManager::Map, MapSparse, Unmap, inside the change they already open): BeginChange before the first
//     write of the table, EndChange after the last one. Both drop the runs the change touches; BeginChange marks a
//     change in progress (a count: changes may overlap in time), EndChange clears its mark and bumps the epoch. The
//     second drop finds nothing by this protocol (nothing is kept while a change is in progress); it stays as the
//     design closed it (docs/speed-round.md V8.3), as a guard, and its count is in the statistics.
//   reader: Find; on a miss walk the table with no lock held, then Store with the ticket Find gave. The walk is kept
//     only if no change is in progress at Store and the epoch did not move since Find; its value is returned either
//     way, as before. A change in progress at Find either still is at Store or has ended, and its end moved the epoch.
// Why a hit is never stale: a run a change touches is dropped under the mutex before any write of that change, and a
// run computed while a change was in progress is never kept. A hit before BeginChange saw the table from before.
// "Touches": the changed range is widened outwards to big page boundaries (a change inside a big page changes the
// entry of that big page) and compared as a closed interval with the run, so that a mapping that starts where a
// complete run stopped (which may lengthen it) drops it too.
// What this does not do (inventory 7.9-D22): the walk still reads entries that service threads write without atomics;
// a walk made during a change is not kept, but its value is returned, as before.
// Pure: no emulator header; the caller does the walk and the statistics.
namespace VideoCommon {

struct ContiguousRun {
    std::uint64_t gpu_addr{};
    std::uint64_t device_addr{};
    std::uint64_t size{};
    bool complete{}; ///< The walk stopped at an unmapped page or a discontinuity, not at its length limit.
};

template <std::size_t Capacity = 128>
class ContiguousRunCache {
    static_assert(Capacity != 0);

public:
    /// What a reader takes from Find to Store: the epoch at the miss.
    struct Ticket {
        std::uint64_t epoch{};
    };

    struct FindResult {
        bool hit{};
        std::uint64_t size{}; ///< With a hit: the contiguous size from the address, at most the request
        Ticket ticket{};      ///< Without a hit: give it back to Store with the walk
    };

    enum class StoreResult : std::uint8_t {
        Kept,               ///< Kept in a free or invalid slot
        KeptEvictingValid,  ///< Kept in place of a valid run (round robin)
        NotKeptChange,      ///< A change was in progress or happened during the walk: returned, not kept
        NotKeptEmpty,       ///< An empty run (unmapped start) can never be found again: not kept
    };

    /// The same answer as before V8.3 for a valid run that contains the address: the request when the run reaches it,
    /// what is left of a complete run otherwise; an incomplete run that ends short is not an answer (walk again).
    [[nodiscard]] FindResult Find(std::uint64_t gpu_addr, std::uint64_t max_size) const {
        // Lock-free thread-local 16-entry MTF L1 cache validated against atomic invalidation epoch.
        // Any BeginChange bumps atomic_epoch and increments atomic_changes before mutating page tables,
        // so hits here are never stale (mapping changes occur ~23/s vs ~230k/s reads).
        auto& tl = ThreadLocalCache();
        if (atomic_changes.load(std::memory_order_relaxed) == 0) [[likely]] {
            const std::uint64_t cur_epoch = atomic_epoch.load(std::memory_order_acquire);
            if (tl.instance_id == instance_id && tl.epoch == cur_epoch) [[likely]] {
                for (std::size_t i = 0; i < tl.count; ++i) {
                    const ContiguousRun& run = tl.entries[i];
                    if (gpu_addr < run.gpu_addr || gpu_addr - run.gpu_addr >= run.size) {
                        continue;
                    }
                    const std::uint64_t remaining = run.gpu_addr + run.size - gpu_addr;
                    if (remaining >= max_size || run.complete) {
                        if (i > 0) {
                            std::swap(tl.entries[i], tl.entries[i - 1]);
                        }
                        return {.hit = true, .size = remaining >= max_size ? max_size : remaining};
                    }
                }
            }
        }

        std::scoped_lock lock{mutex};
        const std::uint64_t cur_epoch = atomic_epoch.load(std::memory_order_relaxed);
        const bool can_cache_tl = changes_in_progress == 0;
        for (std::size_t i = 0; i < high_water; ++i) {
            if (gpu_addr < slot_begin[i] || gpu_addr >= slot_end[i]) {
                continue;
            }
            const ContiguousRun& run = slots[i].run;
            const std::uint64_t remaining = run.gpu_addr + run.size - gpu_addr;
            if (remaining >= max_size) {
                if (can_cache_tl) {
                    tl.Insert(instance_id, cur_epoch, run);
                }
                return {.hit = true, .size = max_size};
            }
            if (run.complete) {
                if (can_cache_tl) {
                    tl.Insert(instance_id, cur_epoch, run);
                }
                return {.hit = true, .size = remaining};
            }
        }
        return {.ticket = {.epoch = epoch}};
    }

    [[nodiscard]] StoreResult Store(const Ticket& ticket, const ContiguousRun& run) const {
        std::scoped_lock lock{mutex};
        if (changes_in_progress != 0 || ticket.epoch != epoch) {
            return StoreResult::NotKeptChange;
        }
        if (run.size == 0) {
            return StoreResult::NotKeptEmpty;
        }
        const std::size_t idx = next;
        Slot& slot = slots[idx];
        next = (idx + 1) % Capacity;
        if (idx >= high_water) {
            high_water = idx + 1;
        }
        const bool evicted = slot.valid;
        slot = Slot{.run = run, .valid = true};
        slot_begin[idx] = run.gpu_addr;
        slot_end[idx] = run.gpu_addr + run.size;
        ThreadLocalCache().Insert(instance_id, atomic_epoch.load(std::memory_order_relaxed), run);
        return evicted ? StoreResult::KeptEvictingValid : StoreResult::Kept;
    }

    /// Before the first write of a change of [gpu_addr, gpu_addr + size): returns how many valid runs it dropped.
    std::size_t BeginChange(std::uint64_t gpu_addr, std::uint64_t size, std::uint64_t big_page_size) {
        std::scoped_lock lock{mutex};
        // No epoch bump here: a walk that overlaps this change sees it in progress at Store, or its end's bump.
        ++changes_in_progress;
        atomic_changes.fetch_add(1, std::memory_order_relaxed);
        atomic_epoch.fetch_add(1, std::memory_order_release);
        return DropTouched(gpu_addr, size, big_page_size);
    }

    /// After the last write of the change BeginChange opened, with the same range: returns how many valid runs it
    /// dropped (none expected: nothing is kept while a change is in progress).
    std::size_t EndChange(std::uint64_t gpu_addr, std::uint64_t size, std::uint64_t big_page_size) {
        std::scoped_lock lock{mutex};
        const std::size_t dropped = DropTouched(gpu_addr, size, big_page_size);
        --changes_in_progress;
        ++epoch;
        atomic_epoch.fetch_add(1, std::memory_order_release);
        atomic_changes.fetch_sub(1, std::memory_order_release);
        return dropped;
    }

    /// Whether a change is in progress (BeginChange without its EndChange yet); for tests and assertions.
    [[nodiscard]] bool ChangeInProgress() const {
        std::scoped_lock lock{mutex};
        return changes_in_progress != 0;
    }

    [[nodiscard]] std::size_t ValidRuns() const {
        std::scoped_lock lock{mutex};
        std::size_t count = 0;
        for (const Slot& slot : slots) {
            count += slot.valid ? 1 : 0;
        }
        return count;
    }

    /// Closed-interval test of a run against a change widened to big pages (big_page_size: a power of two).
    [[nodiscard]] static constexpr bool Touches(const ContiguousRun& run, std::uint64_t gpu_addr, std::uint64_t size,
                                                std::uint64_t big_page_size) {
        const std::uint64_t mask = big_page_size - 1;
        const std::uint64_t first = gpu_addr & ~mask;
        const std::uint64_t end = gpu_addr + size;
        const std::uint64_t last = (end + mask) & ~mask; // exclusive end of the change, widened
        return run.gpu_addr <= last && first <= run.gpu_addr + run.size;
    }

private:
    struct Slot {
        ContiguousRun run{};
        bool valid{};
    };

    std::size_t DropTouched(std::uint64_t gpu_addr, std::uint64_t size, std::uint64_t big_page_size) {
        std::size_t dropped = 0;
        for (std::size_t i = 0; i < high_water; ++i) {
            Slot& slot = slots[i];
            if (slot.valid && Touches(slot.run, gpu_addr, size, big_page_size)) {
                slot.valid = false;
                slot_begin[i] = 0;
                slot_end[i] = 0;
                ++dropped;
            }
        }
        return dropped;
    }

    struct ThreadCache {
        static constexpr std::size_t kCapacity = 128;
        std::uint64_t instance_id{};
        std::uint64_t epoch{};
        std::size_t count{};
        std::size_t cursor{};
        std::array<ContiguousRun, kCapacity> entries{};

        void Insert(std::uint64_t id, std::uint64_t ep, const ContiguousRun& run) noexcept {
            if (instance_id != id || epoch != ep) {
                instance_id = id;
                epoch = ep;
                count = 0;
                cursor = 0;
            }
            for (std::size_t i = 0; i < count; ++i) {
                if (entries[i].gpu_addr == run.gpu_addr && entries[i].size == run.size) {
                    entries[i] = run;
                    return;
                }
            }
            if (count < kCapacity) {
                entries[count++] = run;
            } else {
                // Rotate eviction across the cold half so hot MTF entries at the front stay resident.
                const std::size_t victim = (kCapacity / 2) + (cursor++ & ((kCapacity / 2) - 1));
                entries[victim] = run;
            }
        }
    };

    static ThreadCache& ThreadLocalCache() noexcept {
        thread_local ThreadCache cache{};
        return cache;
    }

    static std::uint64_t NextInstanceId() noexcept {
        static std::atomic<std::uint64_t> next_id{1};
        return next_id.fetch_add(1, std::memory_order_relaxed);
    }

    const std::uint64_t instance_id{NextInstanceId()};
    std::atomic<std::uint64_t> atomic_epoch{1};
    std::atomic<std::uint32_t> atomic_changes{0};
    mutable std::mutex mutex;
    mutable std::array<Slot, Capacity> slots{};
    mutable std::array<std::uint64_t, Capacity> slot_begin{};
    mutable std::array<std::uint64_t, Capacity> slot_end{};
    mutable std::size_t high_water{};
    mutable std::size_t next{};
    std::uint64_t epoch{};
    std::size_t changes_in_progress{};
};

} // namespace VideoCommon

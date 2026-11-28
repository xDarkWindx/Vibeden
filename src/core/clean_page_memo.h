// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/critical-path-study.md 10.65.1 piece 4 (EXP35 delta, only with held_write_answer=collect-clean|collect-all): what a guest
// core remembers of the clean pages it queued whole with GPUDirtyMemoryManager::CollectPage, so that the next writes of the
// page between two Gathers skip the rasterizer's question, OnCPUWrite and the Collect (core/memory.cpp, HandleRasterizerWrite).
//
// An entry (page, epoch, gpu_epoch) is good while the core's manager still reads `epoch` in MemoEpoch (no Gather took a clean
// page since the read, so the page is still queued; the read was made before CollectPage) and SessionCleanMemoGpuEpoch still
// reads `gpu_epoch` (no page got its first GPU-written bit and none became a list page since the read, which was made before
// the page was classified as clean). An epoch read while a Gather was in flight is never remembered nor matched.
// Four entries, one per (page >> 12) & 3; a write that crosses a page is never memoized. One per guest core, on its own cache
// lines; the core's own thread is the only one that reads or writes it (the system core's under its guard).
// The xFritchx store memo (FRITCHII_STORE_MEMO=2, core/memory.cpp ~1169) skips by 64 B; not ported: here the grain is 4 B and
// a GPU-modified page keeps the exact Collect, and only a clean page, whole, is memoized (10.65.1).

#include <array>
#include <cstddef>

#include "common/common_types.h"
#include "core/gpu_dirty_memory_manager.h"

namespace Core {

struct alignas(64) CleanPageMemo {
    static constexpr u64 PageSize = GPUDirtyMemoryManager::CleanPageSize;
    static constexpr u64 InFlightMask = GPUDirtyMemoryManager::MemoInFlightMask;
    static constexpr size_t Slots = 4;

    struct Entry {
        u64 page{~u64{0}};
        u64 epoch{};
        u64 gpu_epoch{};
    };

    /// The write [address, address + size) lies inside one 4 KiB page (and is not empty, nor at address 0, which
    /// OnCPUWrite is never asked for).
    [[nodiscard]] static constexpr bool Fits(u64 address, u64 size) {
        return address != 0 && size != 0 && size <= PageSize && (address & (PageSize - 1)) + size <= PageSize;
    }

    [[nodiscard]] static constexpr u64 PageOf(u64 address) {
        return address & ~(PageSize - 1);
    }

    [[nodiscard]] static constexpr size_t SlotOf(u64 page) {
        return static_cast<size_t>((page / PageSize) % Slots);
    }

    /// The page is remembered with these two epochs, read now, and no Gather is in flight.
    [[nodiscard]] bool Hit(u64 page, u64 epoch, u64 gpu_epoch) const {
        if ((epoch & InFlightMask) != 0) {
            return false;
        }
        const Entry& entry = entries[SlotOf(page)];
        return entry.page == page && entry.epoch == epoch && entry.gpu_epoch == gpu_epoch;
    }

    /// After CollectPage(page), with the epochs read before it (and before the page was classified): an epoch read while
    /// a Gather was in flight is not kept.
    void Remember(u64 page, u64 epoch, u64 gpu_epoch) {
        if ((epoch & InFlightMask) != 0) {
            return;
        }
        entries[SlotOf(page)] = Entry{page, epoch, gpu_epoch};
    }

    void Clear() {
        entries = {};
    }

    std::array<Entry, Slots> entries{};
};

} // namespace Core

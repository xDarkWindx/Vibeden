// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <optional>
#include <span>

#include "common/common_types.h"
#include "video_core/render_pages.h"

namespace VideoCommon {

/// BC3-B7 (docs/draw-path-plan.md 32.92 item 3, 32.104): a write the guest memory took behind the CPU dirty bits (the download
/// of a texture cache buffer at a fence, the remap_const store of the DMA engine) is told, per mapped segment, to whoever
/// keeps a generation of that memory (the buffer cache's NoteGuestWrite, the rasterizer's NoteDirectGuestWrite, and through
/// them the uniform keep table). `memory` gives the segments of the GPU range (GetSubmappedRange) and the device address of
/// each (GpuToCpuAddress); a segment with no device address is not told. Pure of everything else, so a test can run it over
/// a model of the memory.
template <typename MemoryManager, typename Note>
void NoteMappedGuestWrite(MemoryManager& memory, GPUVAddr gpu_address, u64 size, Note&& note) {
    for (const auto& [segment_gpu, segment_size] : memory.GetSubmappedRange(gpu_address, size)) {
        if (const auto device_address = memory.GpuToCpuAddress(segment_gpu)) {
            note(*device_address, segment_size);
        }
    }
}

/// Publishes each mapped segment after the store. If the mapping changed at any
/// point through enumeration, the caller must also invalidate conservatively.
template <typename MemoryManager, typename Store, typename Note, typename Fallback>
void NoteMappedGuestWriteChecked(MemoryManager& memory, GPUVAddr gpu_address, u64 size,
                                 Store&& store, Note&& note, Fallback&& fallback) {
    const auto before = memory.CommandMapGeneration();
    store();
    bool translated = size != 0;
    if (translated && RenderPages::GuardStable(before, memory.CommandMapGeneration())) {
        for (const auto& [segment_gpu, segment_size] : memory.GetSubmappedRange(gpu_address, size)) {
            if (const auto address = memory.GpuToCpuAddress(segment_gpu)) {
                note(*address, segment_size);
            } else {
                translated = false;
            }
        }
    } else {
        translated = false;
    }
    if (!translated || !RenderPages::GuardStable(before, memory.CommandMapGeneration())) {
        fallback();
    }
}

/// Publishes an unbound word write (e.g. KeplerCompute QMD Add release) using the exact 1-arg GpuToCpuAddress
/// (preserving the page offset, unlike the 2-arg page-base overload). Falls back to `fallback` if unmapped,
/// non-contiguous across a page boundary, or if the GPU mapping generation changed around the write.
template <typename MemoryManager, typename Store, typename Publish, typename Fallback>
void NoteUnboundWordWriteChecked(MemoryManager& memory, GPUVAddr gpu_address, u64 word_size,
                                 Store&& store, Publish&& publish, Fallback&& fallback) {
    const auto before = memory.CommandMapGeneration();
    store();
    const auto device = memory.GpuToCpuAddress(gpu_address);
    constexpr u64 page_size = u64{1} << RenderPages::kPageBits;
    constexpr u64 page_mask = page_size - 1;
    const bool same_page =
        word_size != 0 && word_size <= page_size && (gpu_address & page_mask) <= page_size - word_size;
    const bool contiguous =
        device && word_size != 0 && (same_page || memory.DeviceContiguousSize(gpu_address, word_size) >= word_size);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (contiguous && RenderPages::GuardStable(before, memory.CommandMapGeneration())) {
        publish(*device);
    } else {
        fallback();
    }
}

/// Returns the starting device address iff `[gpu_address, gpu_address + size)` is non-empty, mapped,
/// and backed by one contiguous device-memory range. Avoids walking the page table when the range
/// fits within a single 4 KiB GPU page.
template <typename MemoryManager>
[[nodiscard]] std::optional<DAddr> TryContiguousInlineDeviceRange(MemoryManager& memory,
                                                                  GPUVAddr gpu_address, u64 size) {
    if (size == 0) {
        return std::nullopt;
    }
    const auto first_device = memory.GpuToCpuAddress(gpu_address);
    if (!first_device) {
        return std::nullopt;
    }
    constexpr u64 page_size = u64{1} << RenderPages::kPageBits;
    constexpr u64 page_mask = page_size - 1;
    const bool same_page = size <= page_size && (gpu_address & page_mask) <= page_size - size;
    if (same_page || memory.DeviceContiguousSize(gpu_address, size) >= size) {
        return first_device;
    }
    return std::nullopt;
}

/// Runs the quiet inline fast path only while one stable GPU mapping generation covers translation,
/// route eligibility (`can_fast_path`), and the render guard (`guard`). If the range is unmapped,
/// non-contiguous, ineligible, or the GPU page table changes before or during `guard`, returns false
/// with no write so the caller re-decides and writes using the current mapping.
template <typename MemoryManager, typename CanFastPath, typename Guard, typename Write>
[[nodiscard]] bool TryQuietInlineWrite(MemoryManager& memory, GPUVAddr gpu_address, u64 size,
                                       CanFastPath&& can_fast_path, Guard&& guard, Write&& write) {
    const auto gen_before = memory.CommandMapGeneration();
    const auto device = TryContiguousInlineDeviceRange(memory, gpu_address, size);
    if (!device) {
        return false;
    }
    std::atomic_thread_fence(std::memory_order_acquire);
    if (!RenderPages::GuardStable(gen_before, memory.CommandMapGeneration())) {
        return false;
    }
    if (!can_fast_path(*device)) {
        return false;
    }
    guard();
    std::atomic_thread_fence(std::memory_order_acquire);
    if (!RenderPages::GuardStable(gen_before, memory.CommandMapGeneration())) {
        return false;
    }
    write(*device);
    return true;
}

/// Walks each mapped contiguous device segment of `[gpu_address, gpu_address + data.size())`, invoking
/// `apply(segment_gpu, segment_device, segment_bytes)`. Single-page and contiguous ranges take one
/// zero-allocation call with no `GetSubmappedRange` walk. Discontinuous, sparse, or remapped ranges
/// resolve and apply only one segment at a time from the unwritten tail `[gpu_address + cursor, ...)`,
/// never carrying future segment translations across `apply(...)` (which may wait on a GPU fence while
/// later pages are remapped).
template <typename MemoryManager, typename Apply>
void ForEachInlineMappedSegment(MemoryManager& memory, GPUVAddr gpu_address, std::span<const u8> data,
                                Apply&& apply) {
    if (data.empty()) {
        return;
    }
    constexpr u64 page_size = u64{1} << RenderPages::kPageBits;
    constexpr u64 page_mask = page_size - 1;
    std::size_t cursor = 0;
    while (cursor < data.size()) {
        const GPUVAddr tail_gpu = gpu_address + cursor;
        const std::size_t tail_size = data.size() - cursor;

        bool emitted = false;
        constexpr int kMaxStableAttempts = 4;
        for (int attempt = 0; attempt < kMaxStableAttempts; ++attempt) {
            const auto seg_gen = memory.CommandMapGeneration();
            if (const auto first_device = memory.GpuToCpuAddress(tail_gpu)) {
                const u64 page_rem = page_size - (tail_gpu & page_mask);
                const u64 run = (tail_size <= page_rem)
                                    ? static_cast<u64>(tail_size)
                                    : (std::min)(static_cast<u64>(tail_size),
                                                 static_cast<u64>(memory.DeviceContiguousSize(tail_gpu, tail_size)));
                std::atomic_thread_fence(std::memory_order_acquire);
                if (!RenderPages::GuardStable(seg_gen, memory.CommandMapGeneration())) {
                    continue;
                }
                if (run == 0) {
                    continue;
                }
                const std::size_t seg_size = static_cast<std::size_t>(run);
                const std::size_t seg_offset = cursor;
                cursor += seg_size;
                apply(tail_gpu, *first_device, data.subspan(seg_offset, seg_size));
                emitted = true;
                break;
            }

            // Unmapped prefix/hole at tail_gpu: locate only the first mapped segment in the unwritten tail.
            GPUVAddr seg_gpu = 0;
            DAddr seg_device = 0;
            std::size_t seg_offset = 0;
            std::size_t seg_size = 0;
            bool found = false;
            for (const auto& [cand_gpu, cand_size] : memory.GetSubmappedRange(tail_gpu, tail_size)) {
                if (cand_size == 0 || cand_gpu < tail_gpu) {
                    continue;
                }
                const u64 rel = cand_gpu - tail_gpu;
                if (rel >= tail_size) {
                    continue;
                }
                const u64 clamped = (std::min)(static_cast<u64>(cand_size), static_cast<u64>(tail_size) - rel);
                const auto cand_device = memory.GpuToCpuAddress(cand_gpu);
                if (!cand_device) {
                    continue;
                }
                seg_gpu = cand_gpu;
                seg_device = *cand_device;
                seg_offset = cursor + static_cast<std::size_t>(rel);
                seg_size = static_cast<std::size_t>(clamped);
                found = true;
                break;
            }
            std::atomic_thread_fence(std::memory_order_acquire);
            if (!RenderPages::GuardStable(seg_gen, memory.CommandMapGeneration())) {
                continue;
            }
            if (!found) {
                return;
            }
            cursor = seg_offset + seg_size;
            apply(seg_gpu, seg_device, data.subspan(seg_offset, seg_size));
            emitted = true;
            break;
        }
        if (emitted) {
            continue;
        }

        // Continuous concurrent remaps: advance one 4 KiB GPU page at a time so no segment crosses a page boundary.
        const std::size_t step =
            (std::min)(tail_size, static_cast<std::size_t>(page_size - (tail_gpu & page_mask)));
        if (const auto page_device = memory.GpuToCpuAddress(tail_gpu)) {
            apply(tail_gpu, *page_device, data.subspan(cursor, step));
        }
        cursor += step;
    }
}

} // namespace VideoCommon

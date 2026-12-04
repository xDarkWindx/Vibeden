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

/// Walks each mapped contiguous device segment of `[gpu_address, gpu_address + data.size())`, invoking
/// `apply(segment_gpu, segment_device, segment_bytes)`. Contiguous ranges take a zero-allocation single
/// call; discontinuous or sparse ranges slice `data` by `segment_gpu - gpu_address` so unmapped holes
/// are skipped without shifting subsequent source bytes.
template <typename MemoryManager, typename Apply>
void ForEachInlineMappedSegment(MemoryManager& memory, GPUVAddr gpu_address, std::span<const u8> data,
                                Apply&& apply) {
    if (data.empty()) {
        return;
    }
    if (const auto device = TryContiguousInlineDeviceRange(memory, gpu_address, data.size())) {
        apply(gpu_address, *device, data);
        return;
    }
    for (const auto& [segment_gpu, segment_size] : memory.GetSubmappedRange(gpu_address, data.size())) {
        if (segment_size == 0 || segment_gpu < gpu_address) {
            continue;
        }
        const u64 offset = segment_gpu - gpu_address;
        if (offset >= data.size()) {
            continue;
        }
        const u64 clamped = (std::min)(static_cast<u64>(segment_size), static_cast<u64>(data.size()) - offset);
        const auto segment_device = memory.GpuToCpuAddress(segment_gpu);
        if (!segment_device) {
            continue;
        }
        apply(segment_gpu, *segment_device,
              data.subspan(static_cast<std::size_t>(offset), static_cast<std::size_t>(clamped)));
    }
}

} // namespace VideoCommon

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/common_types.h"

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

} // namespace VideoCommon

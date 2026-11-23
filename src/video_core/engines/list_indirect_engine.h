// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <span>

#include "common/common_types.h"
#include "common/logging.h"
#include "video_core/back_thread_stats.h"
#include "video_core/gpu_split.h"
#include "video_core/gpu_written_list_indirect.h"
#include "video_core/rasterizer_interface.h"

// docs/critical-path-study.md 8.6, SL-5 (gpu_written_lists=indirect): what the engines' fronts do with the renderer's
// slots, shared by the compute kind (KeplerCompute) and the draw kind (Maxwell3D). Front thread, or the thread that runs
// the engine once the split stopped.
namespace VideoCommon::ListIndirect::EngineSide {

inline void ReleaseSlotNow(SlotTable* table, u32 slot) {
    if (!table->Release(slot)) {
        // Nothing fails in silence (AGENTS.md 5.1): a release without a hold is a bookkeeping error.
        static std::atomic<u32> logged{};
        if (logged.fetch_add(1, std::memory_order_relaxed) < 16) {
            LOG_ERROR(HW_GPU, "[ListIndirect] slot {} released without a hold", slot);
        }
    }
}

/// The front let go of `slot`: the back drops the front's hold after everything sent with its placeholders; at once
/// with the split stopped (the back is gone).
inline void ReleaseSlot(GpuSplit& split, VideoCore::RasterizerInterface* rasterizer, u32 slot) {
    SlotTable* const table = rasterizer->ListSlots();
    if (table == nullptr) {
        return;
    }
    if (!split.Active()) {
        ReleaseSlotNow(table, slot);
        return;
    }
    split.DeferClassified([table, slot] { ReleaseSlotNow(table, slot); });
}

/// The words of `slots` for the front: it drains the split (the back recorded every snapshot sent before) and reads them
/// on the host GPU, as the "cut" path reads an entry. With the split stopped, at once.
inline void ReadSlots(GpuSplit& split, VideoCore::RasterizerInterface* rasterizer, std::span<const u32> slots,
                      std::span<u32> words) {
    // docs/back-thread-split-plan.md 3.38: the medium "Indirect lists" line.
    const u64 read_start = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium) ? BackStats::Stamp() : 0;
    if (split.Active()) {
        split.Drain(BackStats::DrainGpuWrittenList);
    }
    rasterizer->ReadListSlots(slots, words);
    if (read_start != 0) {
        BackStats::Add(BackStats::shared.list_indirect.slots_read, slots.size());
        BackStats::Add(BackStats::shared.list_indirect.read_ticks, BackStats::Stamp() - read_start);
    }
}

inline void NoteReadBack(ReadBack reason) {
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
        BackStats::Add(BackStats::shared.list_indirect.read_back[static_cast<size_t>(reason)], 1);
    }
}

} // namespace VideoCommon::ListIndirect::EngineSide

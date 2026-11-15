// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>

#include "video_core/engines/front_method_class.h"
#include "video_core/macro_read_sim.h"

// docs/draw-path-plan.md 14.1 (MD-0), statistics only: what an executable 3D entry the front just sent does to guest
// memory, as far as the front knows, noted after the entry was committed (so that its position is after any snapshot
// taken before it). `words`: the const_buffer.buffer words of the entry; `regs`: the front's registers after the entry.
// The executable 3D methods that write guest memory (read from Maxwell3D::ProcessMethodCall and the draw manager):
//   const_buffer.buffer[0..15]  an upload of `words` words at the buffer address plus the offset before the increment
//   report_semaphore.query      a report: 16 bytes at the report_semaphore address
//   launch_dma, inline_data     an upload to a range the front does not follow: an unranged writer
//   everything the draw manager handles (draw.begin/end, vertex and index buffers, inline index, instanced draws,
//   draw_texture, clear_surface, topology_override): a draw, which writes render targets, storage and streamout
// The others write no guest memory: wait_for_idle, fragment_barrier, tiled_cache_barrier, invalidate_texture_data_cache
// (caches only), sync_info (a syncpoint), render_enable.mode (a read), clear_report_value (a query counter),
// bind_groups (a binding), shadow_ram_control, load_mme.*, falcon[4] and the native root table methods.
namespace Tegra::Engines::FrontSimNote {

inline void NoteSentMethod(VideoCommon::MacroReadSim::Simulation& sim, const std::uint32_t* regs, std::uint32_t method,
                           std::uint32_t words, std::uint64_t position) {
    constexpr std::uint32_t cb_data = MAXWELL3D_REG_INDEX(const_buffer.buffer);
    if (method >= cb_data && method < cb_data + 16) {
        std::uint64_t address = (std::uint64_t{regs[MAXWELL3D_REG_INDEX(const_buffer.address_high)]} << 32) |
                                regs[MAXWELL3D_REG_INDEX(const_buffer.address_low)];
        address += regs[MAXWELL3D_REG_INDEX(const_buffer.offset)] - std::uint64_t{words} * sizeof(std::uint32_t);
        for (std::uint32_t word = 0; word < words; ++word) {
            sim.NoteUpload(address + std::uint64_t{word} * sizeof(std::uint32_t), position);
        }
    } else if ((FrontMethodClass::Of(method) & FrontMethodClass::OutsideDrawManager) == 0) {
        sim.NoteDraw(position);
    } else if (method == MAXWELL3D_REG_INDEX(report_semaphore.query)) {
        sim.NoteReport((std::uint64_t{regs[MAXWELL3D_REG_INDEX(report_semaphore.address_high)]} << 32) |
                           regs[MAXWELL3D_REG_INDEX(report_semaphore.address_low)],
                       position);
    } else if (method == MAXWELL3D_REG_INDEX(launch_dma) || method == MAXWELL3D_REG_INDEX(inline_data)) {
        sim.NoteUnranged(position);
    }
}

} // namespace Tegra::Engines::FrontSimNote

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstdint>

#include "video_core/engines/maxwell_3d.h"
#include "video_core/native_root_table.h"

// Whether a native macro that ran whole on the split's back (FrontRunOnBack, xDarkWindx/xLichx 9c9a1dfa
// maxwell_3d.cpp BackWritable) may write a 3D method: the front then only loses track of the register's value, which
// ownership can handle. Conservative: in doubt, not back-writable. Rebuilt against OUR engine, not copied:
//  - Executable methods (Maxwell3D::IsMethodExecutable): only those whose effect is on the back alone and that the
//    front neither follows nor notes: the native root table select/load (ProcessMethodCall), bind_groups[0..4]
//    (ProcessCBBind), render_enable.mode (ProcessQueryCondition), clear_report_value (ProcessCounterReset),
//    fragment_barrier, invalidate_texture_data_cache, tiled_cache_barrier (rasterizer calls). Unlike the reference,
//    wait_for_idle is NOT: our front notes it as a host wait (front_sim_note.h, the MD mechanism drops its snapshots).
//    Every other executable method has an effect the front tracks: draws and the draw manager's methods
//    (draw_pending, the instance loop tracker, MD draw notes), const_buffer.buffer (offset advance, upload notes),
//    report_semaphore.query (report note), launch_dma/inline_data (unranged notes), sync_info (a syncpoint the guest
//    sees), shadow_ram_control (fs.control), load_mme.* (the front loads and binds the code), falcon[4]
//    (shadow_scratch).
//  - Plain registers: all, except the ones the front reads to note memory writes or changes on its own, and the one
//    the back changes on its own: const_buffer size/address/offset (upload notes; the back and the front advance the
//    offset), report_semaphore address/payload (report notes), the upload block up to launch_dma (the reference
//    notes its ranges; ours may), load_mme.start_address_ptr (advanced by load_mme.start_address), shadow_scratch[0]
//    (set by falcon[4]), logic_op.enable (cleared by the Vulkan rasterizer on AMD).
//  - 0x154/0x155/0x158: our interpreter consumes them itself (the FIFO DMA read): they never reach the engine.
//    0x156/0x157/0x159/0x15a fail our interpreter: not back-writable.
//  - The macro range (>= 0xE00): never (a macro call from a macro).
namespace Tegra::Engines::MacroBackWritable {

namespace Detail {

inline constexpr std::array<std::uint32_t, 12> BackOnlyExecutable{
    NativeRootTables::SelectorMethod,
    NativeRootTables::LoadMethod,
    MAXWELL3D_REG_INDEX(bind_groups[0].raw_config),
    MAXWELL3D_REG_INDEX(bind_groups[1].raw_config),
    MAXWELL3D_REG_INDEX(bind_groups[2].raw_config),
    MAXWELL3D_REG_INDEX(bind_groups[3].raw_config),
    MAXWELL3D_REG_INDEX(bind_groups[4].raw_config),
    MAXWELL3D_REG_INDEX(render_enable.mode),
    MAXWELL3D_REG_INDEX(clear_report_value),
    MAXWELL3D_REG_INDEX(fragment_barrier),
    MAXWELL3D_REG_INDEX(invalidate_texture_data_cache),
    MAXWELL3D_REG_INDEX(tiled_cache_barrier),
};

/// Plain registers the front reads or changes itself, or the back changes on its own (besides the ranges in Of).
inline constexpr std::array<std::uint32_t, 3> FrontTrackedPlain{
    MAXWELL3D_REG_INDEX(load_mme.start_address_ptr),
    MAXWELL3D_REG_INDEX(shadow_scratch),
    MAXWELL3D_REG_INDEX(logic_op.enable),
};

} // namespace Detail

/// `executable`: Maxwell3D::execution_mask[method] (method < Regs::NUM_REGS; ignored above).
[[nodiscard]] constexpr bool Of(std::uint32_t method, bool executable) {
    if (method == 0x154 || method == 0x155 || method == 0x158) {
        return true; // the FIFO DMA read, inside the interpreter
    }
    if (method >= 0x156 && method <= 0x15a) {
        return false; // fails our interpreter
    }
    if (method >= Maxwell3D::Regs::NUM_REGS) {
        return false;
    }
    constexpr std::uint32_t const_buffer = MAXWELL3D_REG_INDEX(const_buffer);
    constexpr std::uint32_t report = MAXWELL3D_REG_INDEX(report_semaphore);
    constexpr std::uint32_t upload = MAXWELL3D_REG_INDEX(upload);
    constexpr std::uint32_t upload_end = MAXWELL3D_REG_INDEX(launch_dma);
    if (method - const_buffer < 4 || method - report < 4 || method - upload < upload_end - upload) {
        return false;
    }
    if (executable) {
        for (const std::uint32_t allowed : Detail::BackOnlyExecutable) {
            if (method == allowed) {
                return true;
            }
        }
        return false;
    }
    for (const std::uint32_t tracked : Detail::FrontTrackedPlain) {
        if (method == tracked) {
            return false;
        }
    }
    return true;
}

} // namespace Tegra::Engines::MacroBackWritable

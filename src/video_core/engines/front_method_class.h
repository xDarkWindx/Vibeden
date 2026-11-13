// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "video_core/engines/maxwell_3d.h"
#include "video_core/native_root_table.h"

// CQ5 (docs/perf-ledger.md 9.1 and 9.2): the class of each 3D method the front (FrontWrite) and the draw manager ask
// about on every method write, in a one-byte table built at compile time, instead of two out-of-line switches. The
// switches it replaced are kept frozen in src/tests/video_core/front_method_class.cpp, which checks that the table
// gives the same answer for every method below Regs::NUM_REGS. Callers keep the `method < NUM_REGS` guard before the
// lookup.
namespace Tegra::Engines::FrontMethodClass {

using MethodClass = std::uint8_t;

/// The method belongs to the instance loop: it may add an instance to a deferred draw instead of issuing it.
inline constexpr MethodClass InstanceLoop = 1;
/// An executable method that ProcessMethodCall handles itself; the rest go to the draw manager.
inline constexpr MethodClass OutsideDrawManager = 2;

inline constexpr std::size_t Methods = Maxwell3D::Regs::NUM_REGS;

namespace Detail {

inline constexpr std::array<std::uint32_t, 19> InstanceLoopMethods{
    MAXWELL3D_REG_INDEX(draw.begin),
    MAXWELL3D_REG_INDEX(draw.end),
    MAXWELL3D_REG_INDEX(vertex_buffer.first),
    MAXWELL3D_REG_INDEX(vertex_buffer.count),
    MAXWELL3D_REG_INDEX(index_buffer.first),
    MAXWELL3D_REG_INDEX(index_buffer.count),
    MAXWELL3D_REG_INDEX(index_buffer32_first),
    MAXWELL3D_REG_INDEX(index_buffer16_first),
    MAXWELL3D_REG_INDEX(index_buffer8_first),
    MAXWELL3D_REG_INDEX(index_buffer32_subsequent),
    MAXWELL3D_REG_INDEX(index_buffer16_subsequent),
    MAXWELL3D_REG_INDEX(index_buffer8_subsequent),
    MAXWELL3D_REG_INDEX(draw_inline_index),
    MAXWELL3D_REG_INDEX(inline_index_2x16.count),
    MAXWELL3D_REG_INDEX(inline_index_2x16.even),
    MAXWELL3D_REG_INDEX(inline_index_4x8.count),
    MAXWELL3D_REG_INDEX(inline_index_4x8.index0),
    MAXWELL3D_REG_INDEX(vertex_array_instance_first),
    MAXWELL3D_REG_INDEX(vertex_array_instance_subsequent),
};

/// Besides the 16 words of const_buffer.buffer (below).
inline constexpr std::array<std::uint32_t, 22> OutsideDrawManagerMethods{
    NativeRootTables::SelectorMethod,
    NativeRootTables::LoadMethod,
    MAXWELL3D_REG_INDEX(wait_for_idle),
    MAXWELL3D_REG_INDEX(shadow_ram_control),
    MAXWELL3D_REG_INDEX(load_mme.instruction_ptr),
    MAXWELL3D_REG_INDEX(load_mme.instruction),
    MAXWELL3D_REG_INDEX(load_mme.start_address),
    MAXWELL3D_REG_INDEX(falcon[4]),
    MAXWELL3D_REG_INDEX(bind_groups[0].raw_config),
    MAXWELL3D_REG_INDEX(bind_groups[1].raw_config),
    MAXWELL3D_REG_INDEX(bind_groups[2].raw_config),
    MAXWELL3D_REG_INDEX(bind_groups[3].raw_config),
    MAXWELL3D_REG_INDEX(bind_groups[4].raw_config),
    MAXWELL3D_REG_INDEX(report_semaphore.query),
    MAXWELL3D_REG_INDEX(render_enable.mode),
    MAXWELL3D_REG_INDEX(clear_report_value),
    MAXWELL3D_REG_INDEX(sync_info),
    MAXWELL3D_REG_INDEX(launch_dma),
    MAXWELL3D_REG_INDEX(inline_data),
    MAXWELL3D_REG_INDEX(fragment_barrier),
    MAXWELL3D_REG_INDEX(invalidate_texture_data_cache),
    MAXWELL3D_REG_INDEX(tiled_cache_barrier),
};

inline constexpr std::array<MethodClass, Methods> Build() {
    std::array<MethodClass, Methods> table{};
    for (const std::uint32_t method : InstanceLoopMethods) {
        table[method] |= InstanceLoop;
    }
    constexpr std::uint32_t cb_data = MAXWELL3D_REG_INDEX(const_buffer.buffer);
    for (std::uint32_t i = 0; i < 16; ++i) {
        table[cb_data + i] |= OutsideDrawManager;
    }
    for (const std::uint32_t method : OutsideDrawManagerMethods) {
        table[method] |= OutsideDrawManager;
    }
    return table;
}

} // namespace Detail

inline constexpr std::array<MethodClass, Methods> Table = Detail::Build();

/// method < Methods: the caller checks it first.
[[nodiscard]] inline MethodClass Of(std::uint32_t method) noexcept {
    return Table[method];
}

} // namespace Tegra::Engines::FrontMethodClass

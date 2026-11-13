// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// CQ5 (docs/perf-ledger.md 9.2): the one-byte method class table against the two switches it replaced, frozen here as
// they were in maxwell_3d.cpp (FrontHandledOutsideDrawManager) and draw_manager.cpp (IsInstanceLoopMethod) before the
// change. Run by tools/cq-harness and by tests.exe.

#include <cstdint>

#include <catch2/catch_test_macros.hpp>

#include "video_core/engines/front_method_class.h"

namespace Tegra::Engines {
namespace {

bool FrozenIsInstanceLoopMethod(u32 method) {
    switch (method) {
    case MAXWELL3D_REG_INDEX(draw.begin):
    case MAXWELL3D_REG_INDEX(draw.end):
    case MAXWELL3D_REG_INDEX(vertex_buffer.first):
    case MAXWELL3D_REG_INDEX(vertex_buffer.count):
    case MAXWELL3D_REG_INDEX(index_buffer.first):
    case MAXWELL3D_REG_INDEX(index_buffer.count):
    case MAXWELL3D_REG_INDEX(index_buffer32_first):
    case MAXWELL3D_REG_INDEX(index_buffer16_first):
    case MAXWELL3D_REG_INDEX(index_buffer8_first):
    case MAXWELL3D_REG_INDEX(index_buffer32_subsequent):
    case MAXWELL3D_REG_INDEX(index_buffer16_subsequent):
    case MAXWELL3D_REG_INDEX(index_buffer8_subsequent):
    case MAXWELL3D_REG_INDEX(draw_inline_index):
    case MAXWELL3D_REG_INDEX(inline_index_2x16.count):
    case MAXWELL3D_REG_INDEX(inline_index_2x16.even):
    case MAXWELL3D_REG_INDEX(inline_index_4x8.count):
    case MAXWELL3D_REG_INDEX(inline_index_4x8.index0):
    case MAXWELL3D_REG_INDEX(vertex_array_instance_first):
    case MAXWELL3D_REG_INDEX(vertex_array_instance_subsequent):
        return true;
    default:
        return false;
    }
}

bool FrozenFrontHandledOutsideDrawManager(u32 method) {
    constexpr u32 cb_data = MAXWELL3D_REG_INDEX(const_buffer.buffer);
    if (method >= cb_data && method < cb_data + 16) {
        return true;
    }
    switch (method) {
    case NativeRootTables::SelectorMethod:
    case NativeRootTables::LoadMethod:
    case MAXWELL3D_REG_INDEX(wait_for_idle):
    case MAXWELL3D_REG_INDEX(shadow_ram_control):
    case MAXWELL3D_REG_INDEX(load_mme.instruction_ptr):
    case MAXWELL3D_REG_INDEX(load_mme.instruction):
    case MAXWELL3D_REG_INDEX(load_mme.start_address):
    case MAXWELL3D_REG_INDEX(falcon[4]):
    case MAXWELL3D_REG_INDEX(bind_groups[0].raw_config):
    case MAXWELL3D_REG_INDEX(bind_groups[1].raw_config):
    case MAXWELL3D_REG_INDEX(bind_groups[2].raw_config):
    case MAXWELL3D_REG_INDEX(bind_groups[3].raw_config):
    case MAXWELL3D_REG_INDEX(bind_groups[4].raw_config):
    case MAXWELL3D_REG_INDEX(report_semaphore.query):
    case MAXWELL3D_REG_INDEX(render_enable.mode):
    case MAXWELL3D_REG_INDEX(clear_report_value):
    case MAXWELL3D_REG_INDEX(sync_info):
    case MAXWELL3D_REG_INDEX(launch_dma):
    case MAXWELL3D_REG_INDEX(inline_data):
    case MAXWELL3D_REG_INDEX(fragment_barrier):
    case MAXWELL3D_REG_INDEX(invalidate_texture_data_cache):
    case MAXWELL3D_REG_INDEX(tiled_cache_barrier):
        return true;
    default:
        return false;
    }
}

} // Anonymous namespace

TEST_CASE("front method class: the table equals the frozen switches for every method", "[front-method-class]") {
    namespace Class = FrontMethodClass;
    static_assert(Class::Methods == Maxwell3D::Regs::NUM_REGS);
    u32 instance_loop = 0;
    u32 outside = 0;
    u32 mismatches = 0;
    for (u32 method = 0; method < Maxwell3D::Regs::NUM_REGS; ++method) {
        const Class::MethodClass got = Class::Of(method);
        const bool loop = (got & Class::InstanceLoop) != 0;
        const bool out = (got & Class::OutsideDrawManager) != 0;
        if (loop != FrozenIsInstanceLoopMethod(method) || out != FrozenFrontHandledOutsideDrawManager(method) ||
            (got & ~(Class::InstanceLoop | Class::OutsideDrawManager)) != 0) {
            ++mismatches;
            UNSCOPED_INFO("method 0x" << std::hex << method);
        }
        instance_loop += loop ? 1 : 0;
        outside += out ? 1 : 0;
    }
    CHECK(mismatches == 0);
    // The switches' own counts: 19 instance loop cases; 22 cases plus the 16 const_buffer.buffer words outside.
    CHECK(instance_loop == 19);
    CHECK(outside == 22 + 16);
}

} // namespace Tegra::Engines

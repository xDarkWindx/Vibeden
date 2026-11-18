// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// CQ5 (docs/perf-ledger.md 9.2): the one-byte method class table against the two switches it replaced, frozen here as
// they were in maxwell_3d.cpp (FrontHandledOutsideDrawManager) and draw_manager.cpp (IsInstanceLoopMethod) before the
// change. Run by tools/cq-harness and by tests.exe. Also MacroBackWritable (engines/macro_back_writable.h) against the
// frozen executable switch.

#include <algorithm>
#include <array>
#include <cstdint>

#include <catch2/catch_test_macros.hpp>

#include "video_core/engines/front_method_class.h"
#include "video_core/engines/macro_back_writable.h"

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

// docs/draw-path-plan.md 23 (RR1 item 1): the labels of Maxwell3D::ProcessMethodCall and of Maxwell3D::DrawManager::
// ProcessMethodCall as they stand, frozen here. A method with a label there does something besides the shadow RAM and the
// dirty flags, so it must be in execution_mask (IsMethodExecutable, frozen below), or a macro write to it would take the
// short path and lose that something.
bool FrozenActedOnByProcessMethodCall(u32 method) {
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
    // DrawManager::ProcessMethodCall.
    case MAXWELL3D_REG_INDEX(clear_surface):
    case MAXWELL3D_REG_INDEX(draw.begin):
    case MAXWELL3D_REG_INDEX(draw.end):
    case MAXWELL3D_REG_INDEX(vertex_buffer.first):
    case MAXWELL3D_REG_INDEX(vertex_buffer.count):
    case MAXWELL3D_REG_INDEX(index_buffer.first):
    case MAXWELL3D_REG_INDEX(index_buffer.count):
    case MAXWELL3D_REG_INDEX(index_buffer32_subsequent):
    case MAXWELL3D_REG_INDEX(index_buffer16_subsequent):
    case MAXWELL3D_REG_INDEX(index_buffer8_subsequent):
    case MAXWELL3D_REG_INDEX(index_buffer32_first):
    case MAXWELL3D_REG_INDEX(index_buffer16_first):
    case MAXWELL3D_REG_INDEX(index_buffer8_first):
    case MAXWELL3D_REG_INDEX(draw_inline_index):
    case MAXWELL3D_REG_INDEX(inline_index_2x16.even):
    case MAXWELL3D_REG_INDEX(inline_index_4x8.index0):
    case MAXWELL3D_REG_INDEX(vertex_array_instance_first):
    case MAXWELL3D_REG_INDEX(vertex_array_instance_subsequent):
    case MAXWELL3D_REG_INDEX(draw_texture.src_y0):
        return true;
    default:
        return false;
    }
}

// Maxwell3D::IsMethodExecutable below the macro range, frozen (the cases after the macro test).
bool FrozenIsMethodExecutable(u32 method) {
    constexpr u32 cb_data = MAXWELL3D_REG_INDEX(const_buffer.buffer);
    if (method >= cb_data && method < cb_data + 16) {
        return true;
    }
    switch (method) {
    case NativeRootTables::SelectorMethod:
    case NativeRootTables::LoadMethod:
    case MAXWELL3D_REG_INDEX(draw.end):
    case MAXWELL3D_REG_INDEX(draw.begin):
    case MAXWELL3D_REG_INDEX(vertex_buffer.first):
    case MAXWELL3D_REG_INDEX(vertex_buffer.count):
    case MAXWELL3D_REG_INDEX(index_buffer.first):
    case MAXWELL3D_REG_INDEX(index_buffer.count):
    case MAXWELL3D_REG_INDEX(draw_inline_index):
    case MAXWELL3D_REG_INDEX(index_buffer32_subsequent):
    case MAXWELL3D_REG_INDEX(index_buffer16_subsequent):
    case MAXWELL3D_REG_INDEX(index_buffer8_subsequent):
    case MAXWELL3D_REG_INDEX(index_buffer32_first):
    case MAXWELL3D_REG_INDEX(index_buffer16_first):
    case MAXWELL3D_REG_INDEX(index_buffer8_first):
    case MAXWELL3D_REG_INDEX(inline_index_2x16.even):
    case MAXWELL3D_REG_INDEX(inline_index_4x8.index0):
    case MAXWELL3D_REG_INDEX(vertex_array_instance_first):
    case MAXWELL3D_REG_INDEX(vertex_array_instance_subsequent):
    case MAXWELL3D_REG_INDEX(draw_texture.src_y0):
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
    case MAXWELL3D_REG_INDEX(topology_override):
    case MAXWELL3D_REG_INDEX(clear_surface):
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

TEST_CASE("front method class: every method the full CallMethod acts on is executable, so the quiet macro write skips nothing",
          "[front-method-class]") {
    // docs/draw-path-plan.md 23 item 1: execution_mask false => ProcessMethodCall and the draw manager do nothing, and a
    // macro write to it needs only the shadow RAM and the dirty flags. NUM_REGS is the start of the macro range, so no
    // method below it is a macro trigger.
    static_assert(Maxwell3D::Regs::NUM_REGS == 0xE00);
    u32 acted_on = 0;
    u32 missing = 0;
    for (u32 method = 0; method < Maxwell3D::Regs::NUM_REGS; ++method) {
        if (!FrozenActedOnByProcessMethodCall(method)) {
            continue;
        }
        ++acted_on;
        if (!FrozenIsMethodExecutable(method)) {
            ++missing;
            UNSCOPED_INFO("method 0x" << std::hex << method);
        }
    }
    CHECK(missing == 0);
    // The labels of both switches (41) and the 16 const_buffer.buffer words. topology_override is executable and acted on
    // by nothing: the mask is a superset, which is the safe side.
    CHECK(acted_on == 41 + 16);
}

TEST_CASE("macro back-writable: the executable methods with a back-only effect, the plain registers the front tracks",
          "[front-method-class][macro-back-writable]") {
    namespace BW = MacroBackWritable;
    // The executable methods a back macro may write: their effect is on the back alone, and the front neither follows
    // nor notes them. Listed here by name, apart from the header's table.
    const std::array<u32, 12> expected{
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
    constexpr u32 upload = MAXWELL3D_REG_INDEX(upload);
    constexpr u32 upload_end = MAXWELL3D_REG_INDEX(launch_dma);
    u32 executable_allowed = 0;
    u32 unexpected = 0;
    u32 plain_refused = 0;
    for (u32 method = 0; method < Maxwell3D::Regs::NUM_REGS; ++method) {
        if (method >= 0x154 && method <= 0x15a) {
            continue; // the interpreter's DMA methods, below
        }
        const bool executable = FrozenIsMethodExecutable(method);
        const bool allowed = BW::Of(method, executable);
        if (executable) {
            const bool listed = std::find(expected.begin(), expected.end(), method) != expected.end();
            executable_allowed += allowed ? 1 : 0;
            if (allowed != listed) {
                ++unexpected;
                UNSCOPED_INFO("executable method 0x" << std::hex << method);
            }
            // Nothing the draw manager handles, and nothing in the instance loop.
            if (allowed && (!FrozenFrontHandledOutsideDrawManager(method) || FrozenIsInstanceLoopMethod(method))) {
                ++unexpected;
                UNSCOPED_INFO("draw method 0x" << std::hex << method);
            }
        } else {
            plain_refused += allowed ? 0 : 1;
        }
    }
    CHECK(unexpected == 0);
    CHECK(executable_allowed == expected.size());
    // const_buffer size/address/offset (4), report_semaphore address/payload (3; query is executable), the upload block,
    // load_mme.start_address_ptr, shadow_scratch[0], logic_op.enable.
    CHECK(plain_refused == 4 + 3 + (upload_end - upload) + 3);
    // The registers the front reads to note memory writes (front_sim_note.h) or changes itself.
    for (const u32 method : {MAXWELL3D_REG_INDEX(const_buffer.address_high), MAXWELL3D_REG_INDEX(const_buffer.address_low),
                             MAXWELL3D_REG_INDEX(const_buffer.offset), MAXWELL3D_REG_INDEX(report_semaphore.address_high),
                             MAXWELL3D_REG_INDEX(report_semaphore.address_low), MAXWELL3D_REG_INDEX(load_mme.start_address_ptr),
                             MAXWELL3D_REG_INDEX(shadow_scratch), MAXWELL3D_REG_INDEX(logic_op.enable)}) {
        CHECK_FALSE(FrozenIsMethodExecutable(method));
        CHECK_FALSE(BW::Of(method, false));
    }
    // Executable methods with an effect the front tracks.
    for (const u32 method : {MAXWELL3D_REG_INDEX(wait_for_idle), MAXWELL3D_REG_INDEX(sync_info),
                             MAXWELL3D_REG_INDEX(report_semaphore.query), MAXWELL3D_REG_INDEX(launch_dma),
                             MAXWELL3D_REG_INDEX(inline_data), MAXWELL3D_REG_INDEX(shadow_ram_control),
                             MAXWELL3D_REG_INDEX(load_mme.start_address), MAXWELL3D_REG_INDEX(falcon[4]),
                             MAXWELL3D_REG_INDEX(const_buffer.buffer), MAXWELL3D_REG_INDEX(draw.end)}) {
        CHECK(FrozenIsMethodExecutable(method));
        CHECK_FALSE(BW::Of(method, true));
    }
    CHECK(BW::Of(MAXWELL3D_REG_INDEX(viewport_transform), false)); // a plain state register
    // The FIFO DMA read stays inside our interpreter; the other DMA methods fail it; the macro range is never written.
    for (const u32 method : {0x154U, 0x155U, 0x158U}) {
        CHECK(BW::Of(method, false));
    }
    for (const u32 method : {0x156U, 0x157U, 0x159U, 0x15aU}) {
        CHECK_FALSE(BW::Of(method, false));
    }
    CHECK_FALSE(BW::Of(0xE00, true));
    CHECK_FALSE(BW::Of(0xE01, false));
}

} // namespace Tegra::Engines

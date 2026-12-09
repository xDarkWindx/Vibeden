// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include "common/assert.h"
#include "common/bit_util.h"
#include "common/log_budget.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/policy_registry.h"
#include "video_core/dirty_flags.h"
#include "video_core/engines/acquire_answer.h"
#include "video_core/engines/front_instance_loop.h"
#include "video_core/engines/front_method_class.h"
#include "video_core/engines/front_release_notes.h"
#include "video_core/engines/front_sim_note.h"
#include "video_core/engines/list_indirect_engine.h"
#include "video_core/engines/macro_back_writable.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/render_view.h"
#include "video_core/gpu.h"
#include "video_core/back_thread_stats.h"
#include "video_core/draw_path_stats.h"
#include "video_core/gpu_split.h"
#include "video_core/gpu_written_list_indirect_front.h"
#include "video_core/gpu_written_pages.h"
#include "video_core/ring_shortcuts.h"
#include "video_core/macro_read_md_memory.h"
#include "video_core/macro_on_back.h"
#include "video_core/native_macro_hle.h"
#ifdef ARCHITECTURE_x86_64
#include "video_core/macro_turing_jit.h"
#endif
#include "video_core/memory_manager.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/textures/decoders.h"
#include "video_core/textures/texture.h"
#include "video_core/accuracy_parts.h"

namespace Tegra::Engines {

/// First register id that is actually a Macro call.
constexpr u32 MacroRegistersStart = 0xE00;

// Split GPU thread with macros on its front half (gpu_split.h, EDEN_GPU_SPLIT=2; ported from
// Eglantine). The front keeps what macros read: the registers as the back thread will hold them
// when it reaches the same point of the method stream. That is every write the front sends, with
// the shadow RAM applied, plus the few changes the back makes on its own (constant buffer offset,
// shadow_scratch[0] on falcon[4], the macro bind pointer); the front loads and binds the macro
// code itself.
struct Maxwell3D::FrontState {
    std::array<u32, Regs::NUM_REGS> regs{};
    std::array<u32, Regs::NUM_REGS> shadow{};
    Regs::ShadowRamControl control{};
    u32 executing_macro{};
    std::vector<u32> parameters;
    /// A method the draw manager handles was sent since the back last ran DrawDeferred: only
    /// then can it have a deferred draw to issue at the end of a macro.
    bool draw_pending{true};
    /// The back may hold an instanced draw that DrawDeferred has not issued yet. Every state
    /// write outside an instance loop issues it there (ProcessDirtyRegisters), even one that
    /// keeps the register's value, and resets the instance count: such writes are sent then.
    bool instance_pending{true};
    /// The running macro sent a write (the back clears the failure flags after the macro).
    bool macro_wrote{};
    /// C-2: whether the back's draw manager is in an instance loop and its method sink is empty, to leave out
    /// the instance loop writes the back would ignore (front_instance_loop.h). A new state starts with Reset's.
    FrontInstanceLoop::Tracker loop;
    /// docs/speed-round.md V10.3 item 5, statistics only: whether they are on (read once per front state, so that a
    /// write costs a branch on this flag and nothing else with them off), and the macro write runs, published at the
    /// end of each macro into BackStats::shared.macro_writes.
    /// V10.7: only for the full line of the front macro writes (group engine).
    bool stats{VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine,
                                              VideoCommon::BackStatsSelection::Level::Full)};
    VideoCommon::DrawPathStats::MacroRuns runs;
    /// macro_on_back (video_core/macro_on_back.h; always on since E1-B), and its front side: which copies above are the
    /// back's since which ring position, the plan of each macro start, the escapes handled.
    VideoCommon::MacroOnBack::Mode on_back{VideoCommon::MacroOnBack::Mode::On};
    VideoCommon::MacroOnBack::Ownership owner{Regs::NUM_REGS};
    VideoCommon::MacroOnBack::PlanTable plans;
    VideoCommon::MacroOnBack::FrontEscapes escapes;
    u32 verify_count{}; ///< verify checks one call in four
    /// General bytecode-hashed NVN2 Turing MME HLE lookup cache per macro slot.
    std::array<u64, 0x80> hle_generation{};
    std::array<u32, 0x80> hle_start{};
    std::array<bool, 0x80> hle_known{};
    std::array<NativeMacroHle::Id, 0x80> hle_id{};
    u64 hle_hits{};
    u64 hle_declined{};
    u64 hle_unmatched{};
    u64 hle_verified{};
    u64 hle_diffs{};
    u64 hle_last_logged{};
};

// macro_on_back: the back's side (video_core/macro_on_back.h). Created by the front before the first call it queues; it
// lives as long as the engine. Ownership by protocol, not by lock: `valid`, `generation`, `code` and `decoded` (a copy of
// the native macro code) are written by the front only when no queued entry is a back-run call (it waited for
// Ownership::LastEnd()), and read by the back only while it runs one; the publish of the ring orders the two. `jit`,
// `interpreter` and `record` are the back's; the front reads `record` and `escapes.starts` only after a full drain. The
// back never touches the front's MacroEngine (code, decoded code, JIT) nor its interpreter's data RAM.
struct Maxwell3D::BackMacroState {
    bool valid{};
    u64 generation{};
    decltype(MacroEngine::native_code) code{};
    decltype(MacroEngine::native_decoded_code) decoded{};
#ifdef ARCHITECTURE_x86_64
    std::unique_ptr<TuringMacroJit> jit;
#endif
    TuringMacroInterpreter interpreter;
    VideoCommon::MacroOnBack::EscapeLog escapes;
    VideoCommon::MacroOnBack::BackRecord record;
    struct BackHleEntry {
        u32 start{};
        NativeMacroHle::Id id{NativeMacroHle::Id::None};
        bool known{};
    };
    u64 hle_generation{~u64{0}};
    std::array<BackHleEntry, 8> hle_cache{};
};

/// The ring payload of a back-run call; DeferWords packs the call's write set, then its parameters, after it.
struct Maxwell3D::BackCallHead {
    Maxwell3D* engine;
    Core::System* system;
    BackMacroState* back;
    u32 start;
    u32 writes;
    u32 parameters;
    u32 verify;
};

/// What the front's ownership rules (macro_on_back.h ReadRegister, PrepareWrite) need: the split's narrow wait, and the
/// back's register and shadow word, read only after that wait (no later entry writes them: see the rules).
struct Maxwell3D::OwnerEnv {
    Maxwell3D& engine;
    VideoCommon::GpuSplit& split;
    void Wait(u64 position, VideoCommon::MacroOnBack::WaitReason reason) {
        namespace BackStats = VideoCommon::BackStats;
        using Reason = VideoCommon::MacroOnBack::WaitReason;
        const u32 site = reason == Reason::RegisterRead     ? BackStats::DrainBackMacroRead
                         : reason == Reason::ReplayWrite    ? BackStats::DrainBackMacroReplay
                         : reason == Reason::CodeGeneration ? BackStats::DrainBackMacroCode
                                                            : BackStats::DrainBackMacroEscape;
        if (split.WaitUntil(position, site) && BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine, VideoCommon::BackStatsSelection::Level::Full)) {
            const auto index = static_cast<size_t>(reason);
            BackStats::Add(BackStats::shared.macro_on_back.waits[index], 1);
            BackStats::Add(BackStats::shared.macro_on_back.wait_ticks[index], split.LastDrainTicks());
        }
    }
    u32 BackRegister(u32 method) const {
        return engine.regs.reg_array[method];
    }
    u32 BackShadow(u32 method) const {
        return engine.shadow_state.reg_array[method];
    }
};

// What the front reads to note memory writes (front_sim_note.h) or changes on its own is never back-written, so its
// copies stay the front's whatever a back-run call does (macro_back_writable.h; checked here, where the readers are).
static_assert(!MacroBackWritable::Of(MAXWELL3D_REG_INDEX(const_buffer.address_high), false));
static_assert(!MacroBackWritable::Of(MAXWELL3D_REG_INDEX(const_buffer.address_low), false));
static_assert(!MacroBackWritable::Of(MAXWELL3D_REG_INDEX(const_buffer.offset), false));
static_assert(!MacroBackWritable::Of(MAXWELL3D_REG_INDEX(report_semaphore.address_high), false));
static_assert(!MacroBackWritable::Of(MAXWELL3D_REG_INDEX(report_semaphore.address_low), false));
static_assert(!MacroBackWritable::Of(MAXWELL3D_REG_INDEX(load_mme.start_address_ptr), false));
static_assert(!MacroBackWritable::Of(MAXWELL3D_REG_INDEX(shadow_scratch), false));
static_assert(!MacroBackWritable::Of(MAXWELL3D_REG_INDEX(shadow_ram_control), true));
static_assert(!MacroBackWritable::Of(MAXWELL3D_REG_INDEX(load_mme.instruction_ptr), true));

Maxwell3D::Maxwell3D(MemoryManager& memory_manager_)
    : EngineInterface{EngineTypes::Maxwell3D}
    , draw_manager()
    , memory_manager{memory_manager_}
#ifdef ARCHITECTURE_x86_64
    , macro_engine(bool(Settings::values.disable_macro_jit))
#else
    , macro_engine(true)
#endif
    , upload_state{memory_manager, regs.upload}
{
    dirty.flags.flip();
    InitializeRegisterDefaults();
    execution_mask.reset();
    for (size_t i = 0; i < execution_mask.size(); i++)
        execution_mask[i] = IsMethodExecutable(u32(i));
    macro_writes_may_sink = true;
    inline_run_method = MAXWELL3D_REG_INDEX(inline_data);
}

Maxwell3D::~Maxwell3D() = default;

void Maxwell3D::BindRasterizer(VideoCore::RasterizerInterface* rasterizer_) {
    rasterizer = rasterizer_;
    upload_state.BindRasterizer(rasterizer_);
}

void Maxwell3D::InitializeRegisterDefaults() {
    // Initializes registers to their default values - what games expect them to be at boot. This is
    // for certain registers that may not be explicitly set by games.

    // Reset all registers to zero
    std::memset(&regs, 0, sizeof(regs));

    // Depth range near/far is not always set, but is expected to be the default 0.0f, 1.0f. This is
    // needed for ARMS.
    for (auto& viewport : regs.viewports) {
        viewport.depth_range_near = 0.0f;
        viewport.depth_range_far = 1.0f;
    }
    for (auto& viewport : regs.viewport_transform) {
        viewport.swizzle.x.Assign(Regs::ViewportSwizzle::PositiveX);
        viewport.swizzle.y.Assign(Regs::ViewportSwizzle::PositiveY);
        viewport.swizzle.z.Assign(Regs::ViewportSwizzle::PositiveZ);
        viewport.swizzle.w.Assign(Regs::ViewportSwizzle::PositiveW);
    }

    // Doom and Bomberman seems to use the uninitialized registers and just enable blend
    // so initialize blend registers with sane values
    regs.blend.color_op = Regs::Blend::Equation::Add_D3D;
    regs.blend.color_source = Regs::Blend::Factor::One_D3D;
    regs.blend.color_dest = Regs::Blend::Factor::Zero_D3D;
    regs.blend.alpha_op = Regs::Blend::Equation::Add_D3D;
    regs.blend.alpha_source = Regs::Blend::Factor::One_D3D;
    regs.blend.alpha_dest = Regs::Blend::Factor::Zero_D3D;
    for (auto& blend : regs.blend_per_target) {
        blend.color_op = Regs::Blend::Equation::Add_D3D;
        blend.color_source = Regs::Blend::Factor::One_D3D;
        blend.color_dest = Regs::Blend::Factor::Zero_D3D;
        blend.alpha_op = Regs::Blend::Equation::Add_D3D;
        blend.alpha_source = Regs::Blend::Factor::One_D3D;
        blend.alpha_dest = Regs::Blend::Factor::Zero_D3D;
    }
    regs.stencil_front_op.fail = Regs::StencilOp::Op::Keep_D3D;
    regs.stencil_front_op.zfail = Regs::StencilOp::Op::Keep_D3D;
    regs.stencil_front_op.zpass = Regs::StencilOp::Op::Keep_D3D;
    regs.stencil_front_op.func = Regs::ComparisonOp::Always_GL;
    regs.stencil_front_func_mask = 0xFFFFFFFF;
    regs.stencil_front_mask = 0xFFFFFFFF;
    regs.stencil_two_side_enable = 1;
    regs.stencil_back_op.fail = Regs::StencilOp::Op::Keep_D3D;
    regs.stencil_back_op.zfail = Regs::StencilOp::Op::Keep_D3D;
    regs.stencil_back_op.zpass = Regs::StencilOp::Op::Keep_D3D;
    regs.stencil_back_op.func = Regs::ComparisonOp::Always_GL;
    regs.stencil_back_func_mask = 0xFFFFFFFF;
    regs.stencil_back_mask = 0xFFFFFFFF;

    regs.depth_test_func = Regs::ComparisonOp::Always_GL;
    regs.gl_front_face = Regs::FrontFace::CounterClockWise;
    regs.gl_cull_face = Regs::CullFace::Back;

    // TODO(Rodrigo): Most games do not set a point size. I think this is a case of a
    // register carrying a default value. Assume it's OpenGL's default (1).
    regs.point_size = 1.0f;

    // TODO(bunnei): Some games do not initialize the color masks (e.g. Sonic Mania). Assuming a
    // default of enabled fixes rendering here.
    for (auto& color_mask : regs.color_mask) {
        color_mask.R.Assign(1);
        color_mask.G.Assign(1);
        color_mask.B.Assign(1);
        color_mask.A.Assign(1);
    }

    for (auto& format : regs.vertex_attrib_format) {
        format.constant.Assign(1);
    }

    // NVN games expect these values to be enabled at boot
    regs.rasterize_enable = 1;
    regs.color_target_mrt_enable = 1;
    regs.framebuffer_srgb = 1;
    regs.line_width_aliased = 1.0f;
    regs.line_width_smooth = 1.0f;
    regs.gl_front_face = Maxwell3D::Regs::FrontFace::ClockWise;
    regs.polygon_mode_back = Maxwell3D::Regs::PolygonMode::Fill;
    regs.polygon_mode_front = Maxwell3D::Regs::PolygonMode::Fill;

    shadow_state = regs;
}

bool Maxwell3D::IsMethodExecutable(u32 method) {
    if (method >= MacroRegistersStart) {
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
    case MAXWELL3D_REG_INDEX(const_buffer.buffer):
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 1:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 2:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 3:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 4:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 5:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 6:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 7:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 8:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 9:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 10:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 11:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 12:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 13:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 14:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 15:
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

void Maxwell3D::ProcessMacro(Core::System& system, u32 method, const u32* base_start, u32 amount, bool is_last_call) {
    if (executing_macro == 0) {
        // A macro call must begin by writing the macro method's register, not its argument.
        ASSERT((method % 2) == 0 && "Can't start macro execution by writing to the ARGS register");
        executing_macro = method;
    }

    macro_params.insert(macro_params.end(), base_start, base_start + amount);
    macro_segments.emplace_back(current_dma_segment, amount);
    current_macro_dirty |= current_dirty;
    current_dirty = false;

    // Call the macro when there are no more parameters in the command buffer
    if (is_last_call) {
        ConsumeSink(system);
        CallMacroMethod(system, executing_macro, macro_params);
        macro_params.clear();
        macro_segments.clear();
        current_macro_dirty = false;
    }
}

bool Maxwell3D::ReadMacroMemory(GPUVAddr address, std::span<u32> words) {
    if ((address & 3) || !memory_manager.IsFullyMappedRange(address, words.size_bytes())) {
        return false;
    }
    // PD2-E5-M1 (docs/draw-path-plan.md 32.20 item 3): only this read of guest memory may be answered stale by the
    // rasterizer's FlushRegion (policy macro_query_reads=stale); every other read stays exact.
    const VideoCommon::RenderView::MacroQueryReadScope stale_reads;
    memory_manager.ReadBlock(address, words.data(), words.size_bytes());
    return true;
}

void Maxwell3D::RefreshParametersImpl() {
    if (!VideoCommon::IsHighAccuracyPart(VideoCommon::HighAccuracyPart::MacroParameters) &&
        !(GetNativeMacroEngine().native_turing && VideoCommon::NativeMacroRefresh())) {
        return;
    }
    size_t current_index = 0;
    for (auto& segment : macro_segments) {
        if (segment.first == 0) {
            current_index += segment.second;
            continue;
        }
        memory_manager.ReadBlock(segment.first, &macro_params[current_index],
                                 sizeof(u32) * segment.second);
        current_index += segment.second;
    }
}

u32 Maxwell3D::GetMaxCurrentVertices() {
    u32 num_vertices = 0;
    for (size_t index = 0; index < Regs::NumVertexArrays; ++index) {
        const auto& array = regs.vertex_streams[index];
        if (array.enable == 0) {
            continue;
        }
        const auto& attribute = regs.vertex_attrib_format[index];
        if (attribute.constant) {
            num_vertices = (std::max)(num_vertices, 1U);
            continue;
        }
        const auto& limit = regs.vertex_stream_limits[index];
        const GPUVAddr gpu_addr_begin = array.Address();
        const GPUVAddr gpu_addr_end = limit.Address() + 1;
        const u64 stream_size = GetNativeMacroEngine().native_turing
                                    ? regs.NativeVertexStreamSize(index)
                                    : gpu_addr_end - gpu_addr_begin;
        const u32 address_size = static_cast<u32>(std::min<u64>(stream_size, std::numeric_limits<u32>::max()));
        num_vertices = (std::max)(
            num_vertices, address_size / (std::max)(attribute.SizeInBytes(), array.stride.Value()));
        break;
    }
    return num_vertices;
}

size_t Maxwell3D::EstimateIndexBufferSize() {
    GPUVAddr start_address = regs.index_buffer.StartAddress();
    GPUVAddr end_address = regs.index_buffer.EndAddress();
    auto const byte_size = regs.index_buffer.FormatSizeInBytes();
    auto const max_size = 1ull << (byte_size * CHAR_BIT);
    auto const upper_cap = GetMaxCurrentVertices() * 4 * byte_size;
    auto const lower_cap = std::min<size_t>(size_t(end_address - start_address), upper_cap);
    return std::min<size_t>(memory_manager.GetMemoryLayoutSize(start_address, byte_size * max_size) / byte_size, lower_cap);
}

u32 Maxwell3D::ProcessShadowRam(u32 method, u32 argument) {
    // Keep track of the register value in shadow_state when requested.
    auto const c = shadow_state.shadow_ram_control;
    if (c == Regs::ShadowRamControl::Track || c == Regs::ShadowRamControl::TrackWithFilter)
        return shadow_state.reg_array[method] = argument;
    else if (c == Regs::ShadowRamControl::Replay)
        return shadow_state.reg_array[method];
    return argument;
}

void Maxwell3D::ConsumeSinkImpl(Core::System& system) {
    if (!method_sink.empty()) {
        ++view_epoch;
    }
    const bool full_probes = VideoCommon::BackStats::Probes(
        VideoCommon::BackStatsSelection::Group::Engine, VideoCommon::BackStatsSelection::Level::Full);
    const auto apply_quiet = [&](u32 method, u32 value) {
        if (!full_probes && regs.reg_array[method] == value && !draw_manager.HasDeferredDraw()) {
            return;
        }
        ProcessDirtyRegisters(method, value);
    };
    const auto control = shadow_state.shadow_ram_control;
    if (control == Regs::ShadowRamControl::Track || control == Regs::ShadowRamControl::TrackWithFilter) {
        for (auto [method, value] : method_sink) {
            shadow_state.reg_array[method] = value;
            apply_quiet(method, value);
        }
    } else if (control == Regs::ShadowRamControl::Replay) {
        for (auto [method, value] : method_sink)
            apply_quiet(method, shadow_state.reg_array[method]);
    } else {
        for (auto [method, value] : method_sink)
            apply_quiet(method, value);
    }
    method_sink.clear();
}

void Maxwell3D::ApplyQuietMacroWrite(u32 method, u32 value) {
    ++view_epoch; // PD2-SYNC-DIRTY: the render thread's view may differ from the engine from here on
    // CallMethod for a method that executes nothing is these two calls and then ProcessMethodCall, whose switch and the draw
    // manager's find no label for it (src/tests/video_core/front_method_class.cpp pins that every label is executable).
    const u32 resolved = ProcessShadowRam(method, value);
    if (regs.reg_array[method] == resolved && !draw_manager.HasDeferredDraw() &&
        !VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine,
                                        VideoCommon::BackStatsSelection::Level::Full)) {
        return;
    }
    ProcessDirtyRegisters(method, resolved);
}

void Maxwell3D::ApplyQuietMacroWrites(std::span<const u64> packed_writes) {
    if (packed_writes.empty()) {
        return;
    }
    ++view_epoch; // PD2-SYNC-DIRTY: the render thread's view may differ from the engine from here on
    const bool full_probes = VideoCommon::BackStats::Probes(
        VideoCommon::BackStatsSelection::Group::Engine, VideoCommon::BackStatsSelection::Level::Full);
    const auto shadow_ctrl = shadow_state.shadow_ram_control;
    if (full_probes || shadow_ctrl == Regs::ShadowRamControl::Replay) [[unlikely]] {
        for (const u64 write : packed_writes) {
            const u32 method = static_cast<u32>(write >> 32);
            const u32 value = static_cast<u32>(write);
            ProcessDirtyRegisters(method, ProcessShadowRam(method, value));
        }
        return;
    }
    const bool track_shadow = shadow_ctrl == Regs::ShadowRamControl::Track ||
                              shadow_ctrl == Regs::ShadowRamControl::TrackWithFilter;
    auto* const written = written_words;
    bool has_deferred = draw_manager.HasDeferredDraw();
    for (const u64 write : packed_writes) {
        const u32 method = static_cast<u32>(write >> 32);
        const u32 value = static_cast<u32>(write);
        if (has_deferred && !DrawManager::IsInstanceLoopMethod(method)) [[unlikely]] {
            draw_manager.DrawDeferred(*this);
            has_deferred = draw_manager.HasDeferredDraw();
        }
        if (track_shadow) {
            shadow_state.reg_array[method] = value;
        }
        if (method == MAXWELL3D_REG_INDEX(transform_feedback_enabled) && value != 0) [[unlikely]] {
            tfb_active_since_wfi = true;
        }
        u32& reg_slot = regs.reg_array[method];
        if (reg_slot != value) {
            reg_slot = value;
            if (written != nullptr) [[likely]] {
                written->Note(method);
            }
            dirty.SetMethodDirty(method);
        }
    }
}

void Maxwell3D::CallMacroRun(Core::System& system, u32 method, const u32* words, u32 count) {
    if (method != MAXWELL3D_REG_INDEX(inline_data) || count == 0 || executing_macro != 0 ||
        shadow_state.shadow_ram_control == Regs::ShadowRamControl::Replay) {
        EngineInterface::CallMacroRun(system, method, words, count);
        return;
    }
    ++view_epoch;
    if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine,
                                       VideoCommon::BackStatsSelection::Level::Full)) [[unlikely]] {
        for (u32 i = 0; i < count; ++i) {
            ProcessDirtyRegisters(method, ProcessShadowRam(method, words[i]));
        }
    } else {
        // Every word targets the exact same inline_data register and raises the same dirty flags;
        // only the last value persists in regs/shadow_state.
        ProcessDirtyRegisters(method, ProcessShadowRam(method, words[count - 1]));
    }
    upload_state.ProcessDataRun(words, count);
}

void Maxwell3D::NoteDirectWrite(u32 method) {
    ++view_epoch; // PD2-SYNC-DIRTY: the render thread's view may differ from the engine from here on
    if (written_words != nullptr) [[unlikely]] {
        written_words->Note(method);
    }
}

void Maxwell3D::NoteHleMacroFields() {
    ++view_epoch; // PD2-SYNC-DIRTY: the render thread's view may differ from the engine from here on
    if (written_words == nullptr) {
        return;
    }
    const auto note = [this](const auto& field) {
        const auto first = static_cast<std::size_t>(reinterpret_cast<const u8*>(&field) -
                                                    reinterpret_cast<const u8*>(regs.reg_array.data())) /
                           sizeof(u32);
        const std::size_t words = (sizeof(field) + sizeof(u32) - 1) / sizeof(u32);
        for (std::size_t i = 0; i < words; ++i) {
            written_words->Note(static_cast<u32>(first + i));
        }
    };
    // Every field an HLE_* program of macro.cpp assigns (draws, clears, shader binds, constant buffer and upload setups).
    note(regs.vertex_id_base);
    note(regs.global_base_vertex_index);
    note(regs.global_base_instance_index);
    note(regs.clear_surface);
    note(regs.draw);
    note(regs.draw_auto_stride);
    note(regs.draw_auto_byte_count);
    for (const auto& pipeline : regs.pipelines) {
        note(pipeline.offset);
    }
    for (std::size_t i = 24; i < 53; ++i) {
        note(regs.shadow_scratch[i]);
    }
    note(regs.const_buffer.size);
    note(regs.const_buffer.address_high);
    note(regs.const_buffer.address_low);
    note(regs.const_buffer.offset);
    for (const auto& group : regs.bind_groups) {
        note(group.raw_config);
    }
    note(regs.raster_bounding_box);
    note(regs.upload.line_length_in);
    note(regs.upload.line_count);
    note(regs.upload.dest.address_high);
    note(regs.upload.dest.address_low);
    note(regs.transform_feedback_enabled);
    for (const auto& buffer : regs.transform_feedback.buffers) {
        note(buffer.start_offset);
    }
}

void Maxwell3D::ProcessDirtyRegisters(u32 method, u32 argument) {
    // The instances after the first are drawn together once their loop ends, and they must see
    // the state they were begun with: NVN's draw macros reset the base instance (and its copy in
    // c[0][0x644]) right after the loop, before the macro returns. (Eglantine PR #51.)
    if (draw_manager.HasDeferredDraw() && !DrawManager::IsInstanceLoopMethod(method)) [[unlikely]] {
        draw_manager.DrawDeferred(*this);
    }
    if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine, VideoCommon::BackStatsSelection::Level::Full)) [[unlikely]] {
        // D3 (docs/ocarina-walk-design.md 9.3): the write as applied, after the shadow RAM, once (its full line only,
        // docs/back-thread-split-plan.md 3.38).
        VideoCommon::BackStats::NoteRegisterWrite(method, regs.reg_array[method] == argument);
    }
    if (method == MAXWELL3D_REG_INDEX(transform_feedback_enabled) && argument != 0) [[unlikely]] {
        tfb_active_since_wfi = true;
    }
    u32& reg_slot = regs.reg_array[method];
    if (reg_slot != argument) {
        reg_slot = argument;
        if (written_words != nullptr) [[likely]] {
            written_words->Note(method);
        }
    }
    dirty.SetMethodDirty(method);
}

void Maxwell3D::ProcessMethodCall(u32 method, u32 argument, u32 nonshadow_argument, bool is_last_call) {
    if (GetNativeMacroEngine().native_turing && method == MAXWELL3D_REG_INDEX(clear_surface)) {
        LOG_TRACE(HW_GPU, "Native GPU surface clear: value={:#x}", argument);
    }
    switch (method) {
    case NativeRootTables::SelectorMethod:
        if (GetNativeMacroEngine().native_turing) native_root_tables.Select(argument);
        return;
    case NativeRootTables::LoadMethod:
        if (GetNativeMacroEngine().native_turing) {
            if (!native_root_tables.Load(argument)) {
                GetNativeMacroEngine().native_execution_failed = true;
                LOG_ERROR(HW_GPU, "Invalid native root-table upload");
            } else {
                ++view_epoch;
            }
        }
        return;
    case MAXWELL3D_REG_INDEX(wait_for_idle):
        return rasterizer->WaitForIdle();
    case MAXWELL3D_REG_INDEX(shadow_ram_control):
        shadow_state.shadow_ram_control = static_cast<Regs::ShadowRamControl>(nonshadow_argument);
        return;
    // With macros on the split GPU thread's front (FrontWrite), the front loads and binds them.
    case MAXWELL3D_REG_INDEX(load_mme.instruction_ptr):
        if (front_macros) return;
        return GetNativeMacroEngine().ClearCode(regs.load_mme.instruction_ptr);
    case MAXWELL3D_REG_INDEX(load_mme.instruction):
        if (front_macros) return;
        return GetNativeMacroEngine().AddCode(regs.load_mme.instruction_ptr, argument);
    case MAXWELL3D_REG_INDEX(load_mme.start_address):
        if (front_macros) {
            ++regs.load_mme.start_address_ptr;
            NoteDirectWrite(MAXWELL3D_REG_INDEX(load_mme.start_address_ptr));
            return;
        }
        return ProcessMacroBind(argument);
    case MAXWELL3D_REG_INDEX(falcon[4]):
        return ProcessFirmwareCall4();
    case MAXWELL3D_REG_INDEX(const_buffer.buffer):
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 1:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 2:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 3:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 4:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 5:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 6:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 7:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 8:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 9:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 10:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 11:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 12:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 13:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 14:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 15:
        return ProcessCBData(argument);
    case MAXWELL3D_REG_INDEX(bind_groups[0].raw_config):
        return ProcessCBBind(0);
    case MAXWELL3D_REG_INDEX(bind_groups[1].raw_config):
        return ProcessCBBind(1);
    case MAXWELL3D_REG_INDEX(bind_groups[2].raw_config):
        return ProcessCBBind(2);
    case MAXWELL3D_REG_INDEX(bind_groups[3].raw_config):
        return ProcessCBBind(3);
    case MAXWELL3D_REG_INDEX(bind_groups[4].raw_config):
        return ProcessCBBind(4);
    case MAXWELL3D_REG_INDEX(report_semaphore.query):
        return ProcessQueryGet();
    case MAXWELL3D_REG_INDEX(render_enable.mode):
        return ProcessQueryCondition();
    case MAXWELL3D_REG_INDEX(clear_report_value):
        return ProcessCounterReset();
    case MAXWELL3D_REG_INDEX(sync_info):
        return ProcessSyncPoint();
    case MAXWELL3D_REG_INDEX(launch_dma):
        return upload_state.ProcessExec(regs.launch_dma.memory_layout.Value() == Regs::LaunchDMA::Layout::Pitch);
    case MAXWELL3D_REG_INDEX(inline_data):
        upload_state.ProcessData(argument, is_last_call);
        return;
    case MAXWELL3D_REG_INDEX(fragment_barrier):
        return rasterizer->FragmentBarrier();
    case MAXWELL3D_REG_INDEX(invalidate_texture_data_cache):
        rasterizer->InvalidateGPUCache();
        return rasterizer->WaitForIdle();
    case MAXWELL3D_REG_INDEX(tiled_cache_barrier):
        return rasterizer->TiledCacheBarrier();
    default:
        draw_manager.ProcessMethodCall(*this, method, argument);
        break;
    }
}

void Maxwell3D::CallMacroMethod(Core::System& system, u32 method, const std::vector<u32>& parameters) {
    // Reset the current macro.
    executing_macro = 0;

    // Lookup the macro offset
    const u32 entry =
        ((method - MacroRegistersStart) >> 1) % static_cast<u32>(GetNativeMacroPositions().size());

    // Execute the current macro. Its writes are a macro's for the statistics (D3).
    {
        const VideoCommon::BackStats::MacroWriteScope macro_writes;
        GetNativeMacroEngine().Execute(system, *this, GetNativeMacroPositions()[entry], parameters);
    }
    draw_manager.DrawDeferred(*this);
}

void Maxwell3D::CallMethod(Core::System& system, u32 method, u32 method_argument, bool is_last_call) {
    ++view_epoch; // PD2-SYNC-DIRTY: the render thread's view may differ from the engine from here on
    // It is an error to write to a register other than the current macro's ARG register before
    // it has finished execution.
    if (executing_macro != 0) {
        ASSERT(method == executing_macro + 1);
    }

    // Methods after 0xE00 are special, they're actually triggers for some microcode that was
    // uploaded to the GPU during initialization.
    if (method >= MacroRegistersStart) {
        ProcessMacro(system, method, &method_argument, 1, is_last_call);
        return;
    }

    ASSERT(method < Regs::NUM_REGS && "Invalid Maxwell3D register, increase the size of the Regs structure");
    const u32 argument = ProcessShadowRam(method, method_argument);
    ProcessDirtyRegisters(method, argument);
    ProcessMethodCall(method, argument, method_argument, is_last_call);
}

void Maxwell3D::CallMultiMethod(Core::System& system, u32 method, const u32* base_start, u32 amount, u32 methods_pending) {
    // Methods after 0xE00 are special, they're actually triggers for some microcode that was
    // uploaded to the GPU during initialization.
    if (method >= MacroRegistersStart) {
        ++view_epoch;
        ProcessMacro(system, method, base_start, amount, amount == methods_pending);
        return;
    }
    // As in ProcessDirtyRegisters: the paths below write without it.
    if (draw_manager.HasDeferredDraw() && !DrawManager::IsInstanceLoopMethod(method)) [[unlikely]] {
        draw_manager.DrawDeferred(*this);
    }
    switch (method) {
    case MAXWELL3D_REG_INDEX(const_buffer.buffer):
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 1:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 2:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 3:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 4:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 5:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 6:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 7:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 8:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 9:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 10:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 11:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 12:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 13:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 14:
    case MAXWELL3D_REG_INDEX(const_buffer.buffer) + 15:
        ++view_epoch;
        ProcessCBMultiData(base_start, amount);
        break;
    case MAXWELL3D_REG_INDEX(inline_data): {
        ASSERT(methods_pending == amount);
        ++view_epoch;
        upload_state.ProcessData(base_start, amount);
        return;
    }
    case MAXWELL3D_REG_INDEX(draw_inline_index):
    case MAXWELL3D_REG_INDEX(inline_index_2x16.even):
    case MAXWELL3D_REG_INDEX(inline_index_4x8.index0):
        if (shadow_state.shadow_ram_control != Regs::ShadowRamControl::Replay) {
            ++view_epoch;
            ProcessInlineIndexMultiData(method, base_start, amount);
            break;
        }
        [[fallthrough]];
    default:
        for (u32 i = 0; i < amount; i++) {
            CallMethod(system, method, base_start[i], methods_pending - i <= 1);
        }
        break;
    }
}

void Maxwell3D::ProcessMacroUpload(u32 data) {
    GetNativeMacroEngine().AddCode(regs.load_mme.instruction_ptr++, data);
}

void Maxwell3D::ProcessMacroBind(u32 data) {
    // A desynced pushbuffer can hand us a garbage index (Mario Kart World recorded 0x3a400040
    // against a 0x80 entry table); writing it would run past the table, so drop it.
    const std::span<u32> positions{GetNativeMacroPositions()};
    const u32 index{regs.load_mme.start_address_ptr++};
    NoteDirectWrite(MAXWELL3D_REG_INDEX(load_mme.start_address_ptr));
    if (index >= positions.size()) {
        static std::atomic<u32> rejected{};
        if (rejected.fetch_add(1) < 8) {
            LOG_ERROR(HW_GPU, "Macro bind index {:#x} is outside the {} entry table", index,
                      positions.size());
        }
        return;
    }
    positions[index] = data;
}

void Maxwell3D::ProcessFirmwareCall4() {
    LOG_DEBUG(HW_GPU, "(STUBBED) called");

    // Firmware call 4 is a blob that changes some registers depending on its parameters.
    // These registers don't affect emulation and so are stubbed by setting 0xd00 to 1.
    regs.shadow_scratch[0] = 1;
    NoteDirectWrite(MAXWELL3D_REG_INDEX(shadow_scratch));
}

void Maxwell3D::StampQueryResult(Core::System& system, u64 payload, bool long_query) {
    const GPUVAddr sequence_address{regs.report_semaphore.Address()};
    if (long_query) {
        memory_manager.Write<u64>(sequence_address + sizeof(u64), system.GPU().GetTicks());
        memory_manager.Write<u64>(sequence_address, payload);
    } else {
        memory_manager.Write<u32>(sequence_address, static_cast<u32>(payload));
    }
}

void Maxwell3D::ProcessQueryGet() {
    VideoCommon::QueryPropertiesFlags flags{};
    if (regs.report_semaphore.query.short_query == 0) {
        flags |= VideoCommon::QueryPropertiesFlags::HasTimeout;
    }
    const GPUVAddr sequence_address{regs.report_semaphore.Address()};
    const VideoCommon::QueryType query_type =
        static_cast<VideoCommon::QueryType>(regs.report_semaphore.query.report.Value());
    const u32 payload = regs.report_semaphore.payload;
    const u32 subreport = regs.report_semaphore.query.sub_report;
    switch (regs.report_semaphore.query.operation) {
    case Regs::ReportSemaphore::Operation::Release:
        if (regs.report_semaphore.query.short_query != 0) {
            flags |= VideoCommon::QueryPropertiesFlags::IsAFence;
        }
        VideoCommon::BackStats::NoteRelease(sequence_address, VideoCommon::BackStats::Release3D);
        {
            // docs/draw-path-plan.md 27 (the QMD feed): what lands is published for the split's front.
            const Tegra::Engines::AcquireAnswer::PublishScope publish{Tegra::Engines::AcquireAnswer::Producer::Report3D};
            rasterizer->Query(sequence_address, query_type, flags, payload, subreport);
        }
        break;
    case Regs::ReportSemaphore::Operation::Acquire:
        // TODO(Blinkhawk): Under this operation, the GPU waits for the CPU to write a value that
        // matches the current payload.
        UNIMPLEMENTED_MSG("Unimplemented query operation ACQUIRE");
        break;
    case Regs::ReportSemaphore::Operation::ReportOnly: {
        const Tegra::Engines::AcquireAnswer::PublishScope publish{Tegra::Engines::AcquireAnswer::Producer::Report3D};
        rasterizer->Query(sequence_address, query_type, flags, payload, subreport);
    }
        break;
    case Regs::ReportSemaphore::Operation::Trap:
        UNIMPLEMENTED_MSG("Unimplemented query operation TRAP");
        break;
    default:
        UNIMPLEMENTED_MSG("Unknown query operation");
        break;
    }
}

void Maxwell3D::ProcessQueryCondition() {
    host_conditional = rasterizer->AccelerateConditionalRendering();
    if (host_conditional) {
        execute_on = true;
        return;
    }
    const GPUVAddr condition_address{regs.render_enable.Address()};
    switch (regs.render_enable_override) {
    case Regs::RenderEnable::Override::AlwaysRender:
        execute_on = true;
        break;
    case Regs::RenderEnable::Override::NeverRender:
        execute_on = false;
        break;
    case Regs::RenderEnable::Override::UseRenderEnable: {
        switch (regs.render_enable.mode) {
        case Regs::RenderEnable::Mode::True: {
            execute_on = true;
            break;
        }
        case Regs::RenderEnable::Mode::False: {
            execute_on = false;
            break;
        }
        case Regs::RenderEnable::Mode::Conditional: {
            Regs::ReportSemaphore::Compare cmp;
            memory_manager.ReadBlock(condition_address, &cmp, sizeof(cmp));
            execute_on = cmp.initial_sequence != 0U && cmp.initial_mode != 0U;
            break;
        }
        case Regs::RenderEnable::Mode::IfEqual: {
            Regs::ReportSemaphore::Compare cmp;
            memory_manager.ReadBlock(condition_address, &cmp, sizeof(cmp));
            execute_on = cmp.initial_sequence == cmp.current_sequence &&
                         cmp.initial_mode == cmp.current_mode;
            break;
        }
        case Regs::RenderEnable::Mode::IfNotEqual: {
            Regs::ReportSemaphore::Compare cmp;
            memory_manager.ReadBlock(condition_address, &cmp, sizeof(cmp));
            execute_on = cmp.initial_sequence != cmp.current_sequence ||
                         cmp.initial_mode != cmp.current_mode;
            break;
        }
        default: {
            UNIMPLEMENTED_MSG("Uninplemented Condition Mode!");
            execute_on = true;
            break;
        }
        }
        break;
    }
    }
}

void Maxwell3D::ProcessCounterReset() {
    const auto query_type = [clear_report = regs.clear_report_value]() {
        switch (clear_report) {
        case Tegra::Engines::Maxwell3D::Regs::ClearReport::ZPassPixelCount:
            return VideoCommon::QueryType::ZPassPixelCount64;
        case Tegra::Engines::Maxwell3D::Regs::ClearReport::StreamingPrimitivesSucceeded:
            return VideoCommon::QueryType::StreamingPrimitivesSucceeded;
        case Tegra::Engines::Maxwell3D::Regs::ClearReport::PrimitivesGenerated:
            return VideoCommon::QueryType::PrimitivesGenerated;
        case Tegra::Engines::Maxwell3D::Regs::ClearReport::VtgPrimitivesOut:
            return VideoCommon::QueryType::VtgPrimitivesOut;
        default:
            LOG_DEBUG(HW_GPU, "Unimplemented counter reset={}", clear_report);
            return VideoCommon::QueryType::Payload;
        }
    }();
    rasterizer->ResetCounter(query_type);
}

void Maxwell3D::ProcessSyncPoint() {
    if (GetNativeMacroEngine().native_turing) {
        LOG_DEBUG(HW_GPU, "Native 3D syncpoint increment: id={}, raw={:#x}", regs.sync_info.sync_point.Value(), regs.reg_array[MAXWELL3D_REG_INDEX(sync_info)]);
    }
    const u32 sync_point = regs.sync_info.sync_point.Value();
    [[maybe_unused]] const u32 cache_flush = regs.sync_info.clean_l2.Value();
    rasterizer->SignalSyncPoint(sync_point);
}

void Maxwell3D::ProcessCBBind(size_t stage_index) {
    // Bind the buffer currently in CB_ADDRESS to the specified index in the desired shader
    // stage.
    const auto& bind_data = regs.bind_groups[stage_index];
    auto& buffer = state.shader_stages[stage_index].const_buffers[bind_data.shader_slot];
    buffer.enabled = bind_data.valid.Value() != 0;
    buffer.address = regs.const_buffer.Address();
    buffer.size = regs.const_buffer.size;
    state.dirty_cbuf_masks[stage_index] |= u32{1} << bind_data.shader_slot;
    state.dirty_cbuf_stages |= static_cast<u8>(u8{1} << stage_index);

    const bool is_enabled = bind_data.valid.Value() != 0;
    if (!is_enabled) {
        rasterizer->DisableGraphicsUniformBuffer(stage_index, bind_data.shader_slot);
        return;
    }
    const GPUVAddr gpu_addr = regs.const_buffer.Address();
    const u32 size = regs.const_buffer.size;
    rasterizer->BindGraphicsUniformBuffer(stage_index, bind_data.shader_slot, gpu_addr, size);
}

void Maxwell3D::ProcessCBMultiData(const u32* start_base, u32 amount) {
    // Write the input value to the current const buffer at the current position.
    const GPUVAddr buffer_address = regs.const_buffer.Address();
    ASSERT(buffer_address != 0);

    // Don't allow writing past the end of the buffer.
    ASSERT(regs.const_buffer.offset <= regs.const_buffer.size);

    const GPUVAddr address{buffer_address + regs.const_buffer.offset};
    const size_t copy_size = amount * sizeof(u32);
    // docs/draw-path-plan.md 23 (RR1 item 2): inside one page, with the translation of the page kept; everything else, and a
    // page the memo path cannot write, takes the call of before.
    if (!memory_manager.WriteBlockCachedMemo(cb_memo, address, start_base, copy_size, true)) {
        memory_manager.WriteBlockCached(address, start_base, copy_size);
    }
    // UM-1 (docs/unified-memory-plan.md 4.2), statistics only: a write by command. This runs on the thread that applies
    // commands (the back with the split, the only one without), the one that owns the UM-1 table. The range is taken as
    // contiguous in device addresses from its first byte: a few words, so a write crossing a page may name the wrong
    // second page.
    if (VideoCommon::BackStats::UnifiedMemoryProbes()) {
        if (const auto device_addr = memory_manager.GpuToCpuAddress(address)) {
            VideoCommon::BackStats::NoteUnifiedMemoryWrite(*device_addr, copy_size);
        }
    }

    // Increment the current buffer position.
    regs.const_buffer.offset += static_cast<u32>(copy_size);
    if (written_words != nullptr) [[unlikely]] {
        // The one register write outside ProcessDirtyRegisters (it raises no dirty flag): the render view needs it too.
        written_words->Note(MAXWELL3D_REG_INDEX(const_buffer.offset));
    }
}

void Maxwell3D::ProcessCBData(u32 value) {
    ProcessCBMultiData(&value, 1);
}

void Maxwell3D::ProcessInlineIndexMultiData(u32 method, const u32* start_base, u32 amount) {
    if (amount == 0) {
        return;
    }
    const u32 argument = ProcessShadowRam(method, start_base[amount - 1]);
    ProcessDirtyRegisters(method, argument);
    draw_manager.SetInlineIndexBuffer(*this, method, start_base, amount);
}

Texture::TICEntry Maxwell3D::GetTICEntry(u32 tic_index) const {
    const GPUVAddr tic_address_gpu{regs.tex_header.Address() +
                                   tic_index * sizeof(Texture::TICEntry)};
    Texture::TICEntry tic_entry;
    memory_manager.ReadBlockUnsafe(tic_address_gpu, &tic_entry, sizeof(Texture::TICEntry));
    return tic_entry;
}

Texture::TSCEntry Maxwell3D::GetTSCEntry(u32 tsc_index) const {
    const GPUVAddr tsc_address_gpu{regs.tex_sampler.Address() +
                                   tsc_index * sizeof(Texture::TSCEntry)};
    Texture::TSCEntry tsc_entry;
    memory_manager.ReadBlockUnsafe(tsc_address_gpu, &tsc_entry, sizeof(Texture::TSCEntry));
    return tsc_entry;
}

u32 Maxwell3D::GetRegisterValue(u32 method) const {
    ASSERT(method < Regs::NUM_REGS && "Invalid Maxwell3D register");
    return regs.reg_array[method];
}

void Maxwell3D::SetHLEReplacementAttributeType(u32 bank, u32 offset,
                                               HLEReplacementAttributeType name) {
    const u64 key = (static_cast<u64>(bank) << 32) | offset;
    replace_table.emplace(key, name);
}

namespace {

// Executable methods ProcessMethodCall handles itself; the rest go to the draw manager. CQ5: a table lookup (the
// switch it replaced is the oracle of src/tests/video_core/front_method_class.cpp). method < Regs::NUM_REGS.
bool FrontHandledOutsideDrawManager(u32 method) {
    return (FrontMethodClass::Of(method) & FrontMethodClass::OutsideDrawManager) != 0;
}

namespace LI = VideoCommon::ListIndirect;

/// docs/critical-path-study.md 8.6, SL-5: a 3D macro call as LI::DrawFront sees it (its Context). `Write` sends a write
/// of the macro, `Set` a draw parameter read back (a plain method write on the front and the back).
template <typename Write, typename Set>
struct ListDrawContext {
    std::span<const LI::MacroInstruction> code;
    u32 start;
    std::span<const u32> data_ram;
    std::span<const u32> registers;
    LI::SlotTable& slot_table;
    VideoCommon::GpuSplit& split;
    VideoCore::RasterizerInterface* rasterizer;
    const VideoCommon::MacroOnBack::Ownership* owner{};
    const Write& write;
    const Set& set;

    [[nodiscard]] bool IsRegisterBackOwned(u32 method) const {
        return owner != nullptr && owner->RegisterUntil(method) != 0;
    }
    void Emit(u32 method, u32 value) const {
        write(method, value);
    }
    void Release(u32 slot) const {
        LI::EngineSide::ReleaseSlot(split, rasterizer, slot);
    }
    void ReadSlots(std::span<const u32> slots, std::span<u32> words) const {
        LI::EngineSide::ReadSlots(split, rasterizer, slots, words);
    }
    void SetRegister(u32 method, u32 value) const {
        set(method, value);
    }
};

template <typename Write, typename Set>
ListDrawContext(std::span<const LI::MacroInstruction>, u32, std::span<const u32>, std::span<const u32>,
                LI::SlotTable&, VideoCommon::GpuSplit&, VideoCore::RasterizerInterface*,
                const VideoCommon::MacroOnBack::Ownership*, const Write&, const Set&)
    -> ListDrawContext<Write, Set>;

} // Anonymous namespace

// docs/critical-path-study.md 8.6, SL-5, the draw kind (gpu_written_lists=indirect; video_core/gpu_written_list_indirect_
// front.h, DrawFront). The DmaPusher prepares the call of a carried entry; FrontRunMacro runs it tagged, so that the
// vertex count and first vertex hold the slot's placeholders here and on the back, where an array draw takes the words
// from the slot (RasterizerVulkan::DrawCarried). A macro that reads them gets the words, read back first.

LI::FallBack Maxwell3D::FrontTakeListDraw(Core::System& system, VideoCommon::GpuSplit& split, u32 method, u32 slot,
                                          LI::DrawWords& words) {
    static_assert(LI::DrawFirstRegister == MAXWELL3D_REG_INDEX(vertex_buffer.first) &&
                  LI::DrawCountRegister == MAXWELL3D_REG_INDEX(vertex_buffer.count) &&
                  LI::ShadowRamControl3D == MAXWELL3D_REG_INDEX(shadow_ram_control) &&
                  LI::MacroCodeFirst == MAXWELL3D_REG_INDEX(load_mme.instruction_ptr) &&
                  LI::MacroCodeLast == MAXWELL3D_REG_INDEX(load_mme.start_address));
    auto& fs = Front(system, split);
    // The entry holds the call's parameters from its first: none taken yet.
    if (fs.executing_macro != 0 || !fs.parameters.empty()) {
        return LI::FallBack::CallStarted;
    }
    // Under replay the registers would take the shadow words, not the call's; under macro_on_back a back-run call may
    // own the registers the call writes (FrontOwnedRegister).
    if (fs.control == Regs::ShadowRamControl::Replay) {
        return LI::FallBack::ShadowReplay;
    }
    if (fs.on_back != VideoCommon::MacroOnBack::Mode::Off) {
        // Carry indirect list draws under macro_on_back by default (opt-out via EDEN_LIST_DRAW_FRONT=0).
        // Per-register ownership is checked inside DrawFront::DryRun (IsRegisterBackOwned), so unrelated
        // back-owned registers no longer force a synchronous front cut.
        static const bool allow_under_mob = [] {
            const char* const value = std::getenv("EDEN_LIST_DRAW_FRONT");
            const bool on = value == nullptr || value[0] != '0';
            if (!on) {
                LOG_INFO(HW_GPU, "[ListDrawFront] disabled via EDEN_LIST_DRAW_FRONT=0");
            }
            return on;
        }();
        if (!allow_under_mob) {
            return LI::FallBack::MacroOnBack;
        }
    }
    LI::SlotTable* const table = rasterizer->ListSlots();
    const auto positions = GetNativeMacroPositions();
    if (table == nullptr || positions.empty()) {
        return LI::FallBack::NoSlot;
    }
    const u32 start = positions[((method - MacroRegistersStart) >> 1) % positions.size()];
    if (!list_draw_front) {
        list_draw_front = std::make_unique<LI::DrawFront>();
    }
    const auto no_write = [](u32, u32) {};
    const auto set = [&](u32 register_method, u32 value) { FrontWrite(split, fs, register_method, value, true, false); };
    ListDrawContext context{GetNativeMacroEngine().native_decoded_code, start, native_interpreter.dram, fs.regs, *table,
                            split, rasterizer, fs.owner.Any() ? &fs.owner : nullptr, no_write, set};
    LI::ReadBack refusal{};
    return list_draw_front->PrepareCall(context, slot, words, refusal) ? LI::FallBack::Count : LI::FallBack::Refused;
}

template <typename Emit>
bool Maxwell3D::FrontRunCarriedDraw(VideoCommon::GpuSplit& split, FrontState& fs, u32 start,
                                    std::span<const u32>& params, const Emit& emit) {
    if (!list_draw_front->Pending()) {
        return false;
    }
    LI::SlotTable* const table = rasterizer->ListSlots();
    if (table == nullptr) {
        return false;
    }
    list_draw_params.assign(params.begin(), params.end());
    const auto write = [&](u32 method, u32 value) { (void)emit(method, value); };
    const auto set = [&](u32 method, u32 value) { FrontWrite(split, fs, method, value, true, false); };
    ListDrawContext context{GetNativeMacroEngine().native_decoded_code, start, native_interpreter.dram, fs.regs, *table,
                            split, rasterizer, fs.owner.Any() ? &fs.owner : nullptr, write, set};
    bool concretized{};
    LI::ReadBack reason{};
    if (list_draw_front->Run(context, std::span<u32>{list_draw_params}, concretized, reason)) {
        return true;
    }
    if (concretized) {
        LI::EngineSide::NoteReadBack(reason);
        params = std::span<const u32>{list_draw_params};
    }
    return false;
}

void Maxwell3D::FrontConcretizeListDraws(VideoCommon::GpuSplit& split, FrontState& fs, LI::ReadBack reason) {
    LI::SlotTable* const table = rasterizer->ListSlots();
    if (table == nullptr || !list_draw_front || !list_draw_front->Busy()) {
        return;
    }
    const auto no_write = [](u32, u32) {};
    const auto set = [&](u32 method, u32 value) {
        if (fs.control == Regs::ShadowRamControl::Passthrough && method < Regs::NUM_REGS) {
            fs.shadow[method] = value;
        }
        FrontWrite(split, fs, method, value, true, false);
    };
    ListDrawContext context{GetNativeMacroEngine().native_decoded_code, 0, native_interpreter.dram, fs.regs, *table,
                            split, rasterizer, nullptr, no_write, set};
    list_draw_front->ConcretizeAll(context);
    LI::EngineSide::NoteReadBack(reason);
}

void Maxwell3D::FrontListDrawsShadowMode(VideoCommon::GpuSplit& split, FrontState& fs, u32 mode) {
    // Switching shadow_ram_control to Passthrough or Replay does not itself read vertex_buffer.{first,count}
    // from shadow RAM. Only an actual Replay write of a held draw register (checked in FrontWrite) or a
    // Passthrough overwrite of one needs concretization — avoiding ~100/s spurious GPU slot readbacks when
    // Replay/Passthrough is used for unrelated state registers.
    (void)split;
    (void)fs;
    (void)mode;
}

// SL-4 (front_release_notes=all, docs/critical-path-study.md 8.6): what ProcessQueryGet writes on the back for the
// report_semaphore.query words just sent, from the front's copy of the registers (no back-run macro writes them:
// macro_back_writable.h), noted at the position after the entry. A payload release notes its payload; a counter or a
// report-only write notes its words unknown, so an acquire there drains instead of trusting a stale published value.
// Several words write the same address: the last decides the word, and an earlier long report may leave a timestamp
// after a short one, so the 16 bytes are unknown first. Own port of xDarkWindx/xLichx 1d471c6 maxwell_3d.cpp
// FrontNoteReport. Not bound to the device word (C3-B2): the note keeps its translation's generation, which Decide
// compares with the acquire's.
void Maxwell3D::FrontNoteReport(VideoCommon::GpuSplit& split, const u32* registers, u32 amount) {
    namespace AA = AcquireAnswer;
    namespace FRN = FrontReleaseNotes;
    const AA::ReportNote note = AA::ClassifyReportQuery(registers[MAXWELL3D_REG_INDEX(report_semaphore.query)]);
    if (note.kind == AA::ReportNoteKind::None && amount <= 1) {
        return;
    }
    const GPUVAddr address = (GPUVAddr{registers[MAXWELL3D_REG_INDEX(report_semaphore.address_high)]} << 32) |
                             registers[MAXWELL3D_REG_INDEX(report_semaphore.address_low)];
    // The generation before the table (map_generation.h reader protocol), as the puller's notes.
    const AA::Translation translation{memory_manager.GetID(), memory_manager.CommandMapGeneration()};
    const auto device = memory_manager.GpuToCpuAddress(address);
    if (!device) {
        return; // An acquire there does not translate either: it drains
    }
    if (amount > 1) {
        split.NoteUnknownRelease(*device, 16, translation, AA::Producer::Report3D);
    }
    const bool stats = VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium); // the medium "Front release notes" line (3.38)
    if (note.kind == AA::ReportNoteKind::KnownRelease) {
        split.NoteRelease(*device, registers[MAXWELL3D_REG_INDEX(report_semaphore.payload)], note.bytes, translation,
                          AA::Producer::Report3D);
        if (stats) {
            FRN::Count(FRN::SessionCounters().report_known);
        }
    } else if (note.kind == AA::ReportNoteKind::UnknownWrite) {
        split.NoteUnknownRelease(*device, note.bytes, translation, AA::Producer::Report3D);
        if (stats) {
            FRN::Count(FRN::SessionCounters().report_unknown);
        }
    }
}

Maxwell3D::FrontState& Maxwell3D::Front(Core::System& system, VideoCommon::GpuSplit& split) {
    if (!front) [[unlikely]] {
        // Copy the back's state and take the macros over while it is idle (state writes it
        // still holds in its method sink first).
        split.Drain(VideoCommon::BackStats::DrainFront3D);
        ConsumeSink(system);
        front = std::make_unique<FrontState>();
        std::memcpy(front->regs.data(), regs.reg_array.data(), sizeof(front->regs));
        std::memcpy(front->shadow.data(), shadow_state.reg_array.data(), sizeof(front->shadow));
        front->control = shadow_state.shadow_ram_control;
        front->executing_macro = executing_macro;
        front->parameters = std::move(macro_params);
        macro_params.clear();
        macro_segments.clear();
        executing_macro = 0;
        front_macros = true;
        // macro_on_back: the statistics line prints while a front state runs the policy.
        VideoCommon::BackStats::shared.macro_on_back.mode.store(static_cast<u8>(front->on_back),
                                                               std::memory_order_relaxed);
        split.OnStop([this] { LeaveFront(); });
    }
    return *front;
}

void Maxwell3D::ResetFrontInstanceLoop() {
    // A bind changes whether the front reads this engine's methods (FrontRunsMacros): while it does not, they reach
    // the back without the front seeing them (C-2).
    if (front) {
        front->loop.Reset();
    }
}

void Maxwell3D::LeaveFront() {
    if (!front) {
        return;
    }
    if (front->stats) {
        // V10.3 item 5: what the last macro left unpublished (the command stream repeats since it).
        VideoCommon::DrawPathStats::Publish(front->runs, VideoCommon::BackStats::shared.macro_writes);
    }
    if (list_draw_front != nullptr && list_draw_front->Busy()) [[unlikely]] {
        // SL-5: the engine runs its macros on the registers themselves from now on: every carried word is read back
        // (the split is stopped: the slots are read at once) and written where it still is, register and shadow word.
        if (LI::SlotTable* const table = rasterizer->ListSlots()) {
            const auto no_write = [](u32, u32) {};
            const auto set = [this](u32 method, u32 value) {
                const u32 old = regs.reg_array[method];
                regs.reg_array[method] = value;
                if (shadow_state.reg_array[method] == old) {
                    shadow_state.reg_array[method] = value;
                }
                front->regs[method] = value;
            };
            ListDrawContext context{GetNativeMacroEngine().native_decoded_code, 0, native_interpreter.dram,
                                    front->regs, *table, VideoCommon::GpuSplit::Get(), rasterizer, nullptr, no_write,
                                    set};
            list_draw_front->ConcretizeAll(context, std::span<u32>{front->parameters});
            LI::EngineSide::NoteReadBack(LI::ReadBack::Stop);
        }
    }
    // The back thread is gone: hand an unfinished macro call back to ProcessMacro.
    executing_macro = front->executing_macro;
    macro_params = std::move(front->parameters);
    macro_segments.clear();
    if (!macro_params.empty()) {
        macro_segments.emplace_back(GPUVAddr{0}, macro_params.size());
    }
    front.reset();
    front_macros = false;
    VideoCommon::BackStats::shared.macro_on_back.mode.store(0, std::memory_order_relaxed);
}

VideoCommon::DrawPathStats::WriteOutcome Maxwell3D::FrontWrite(VideoCommon::GpuSplit& split, FrontState& fs,
                                                                u32 method, u32 argument, bool is_last_call,
                                                                bool from_macro) {
    using Outcome = VideoCommon::DrawPathStats::WriteOutcome;
    if (method >= Regs::NUM_REGS) [[unlikely]] {
        return Outcome::OutsideRegisters;
    }
    // EXP14 (adapted from Fritchii): unchanged non-executable register writes in the common
    // Track/TrackWithFilter/Passthrough path skip shadow_ram_control mutation, list_draw_front checks,
    // and the FrontMethodClass table read.
    if (!execution_mask[method] && fs.regs[method] == argument && !fs.instance_pending &&
        !fs.owner.Any()) {
        if (((fs.control == Regs::ShadowRamControl::Track ||
              fs.control == Regs::ShadowRamControl::TrackWithFilter) &&
             fs.shadow[method] == argument) ||
            (fs.control == Regs::ShadowRamControl::Passthrough && list_draw_front == nullptr)) {
            return Outcome::NotExecutableRepeat;
        }
    }
    // macro_on_back: a copy below may be a back-run call's; the write takes it over (Replay waits for the shadow word),
    // and the "unchanged" tests below compare stale copies then, so the write is sent. One branch with the policy off.
    bool back_owned = false;
    if (fs.owner.Any()) [[unlikely]] {
        back_owned = FrontTakeOver(split, fs, method);
    }
    // Only concretize a held draw placeholder if Replay actually replays it from shadow RAM, or if
    // Passthrough overwrites the register (which would leave the placeholder orphaned in fs.shadow).
    if ((fs.control == Regs::ShadowRamControl::Replay || fs.control == Regs::ShadowRamControl::Passthrough) &&
        list_draw_front != nullptr &&
        (method == LI::DrawFirstRegister || method == LI::DrawCountRegister) &&
        (list_draw_front->Holds(method, fs.regs[method]) || list_draw_front->Holds(method, fs.shadow[method])))
        [[unlikely]] {
        FrontConcretizeListDraws(split, fs, LI::ReadBack::ShadowMode);
    }
    // As ProcessShadowRam does on the back.
    u32 value = argument;
    bool shadow_kept = true;
    if (fs.control == Regs::ShadowRamControl::Track ||
        fs.control == Regs::ShadowRamControl::TrackWithFilter) {
        shadow_kept = fs.shadow[method] == argument;
        fs.shadow[method] = argument;
    } else if (fs.control == Regs::ShadowRamControl::Replay) {
        value = fs.shadow[method];
    }
    // CQ5: one table read for the method class (the guard above keeps it inside the table).
    const bool instance_loop = (FrontMethodClass::Of(method) & FrontMethodClass::InstanceLoop) != 0;
    Outcome sent = Outcome::ExecutableSent;
    if (!execution_mask[method]) {
        sent = Outcome::NotExecutableSent;
        // Nothing would change on the back: the register holds the value already and the shadow
        // RAM (tracked by default) too. Only dirty flags would be set, for state that is equal.
        if (fs.regs[method] == value && shadow_kept && !fs.instance_pending && !back_owned) {
            return Outcome::NotExecutableRepeat;
        }
        fs.regs[method] = value;
        if (!instance_loop) {
            fs.instance_pending = false; // ProcessDirtyRegisters issues the deferred draw
        }
        fs.loop.NoteNonExecutableSent(from_macro);
    } else {
        // C-2, own port of Frizti/Fritchii bd27dc7 (from zortos293/Lichii#178): draw.end inside an instance loop
        // and vertex_buffer.first/count, with the value the register holds, change nothing on the back
        // (front_instance_loop.h): they are not sent. Nothing else of the front's state changes either.
        if (fs.loop.SkipExecutable(method, value, fs.regs[method], shadow_kept && !back_owned)) {
            if (method == MAXWELL3D_REG_INDEX(draw.end) && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Work, VideoCommon::BackStatsSelection::Level::Medium)) [[unlikely]] {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.draw_end_not_sent, 1);
            }
            // The back would clear the failure flags after the macro as if it had written (FrontRunMacro).
            fs.macro_wrote |= from_macro;
            return Outcome::ExecutableLeftOut;
        }
        // Executable methods outside the instance loop issue a deferred draw on the back too
        // (ProcessDirtyRegisters); the loop's own methods may add instances to one.
        fs.instance_pending = instance_loop;
        fs.regs[method] = value;
        constexpr u32 cb_data = MAXWELL3D_REG_INDEX(const_buffer.buffer);
        switch (method) {
        case MAXWELL3D_REG_INDEX(shadow_ram_control):
            if (list_draw_front != nullptr) [[unlikely]] {
                FrontListDrawsShadowMode(split, fs, argument); // SL-5: before the mode changes, here and on the back
            }
            // The back's mode is shadow_state.shadow_ram_control: the shadow copy of this very
            // register, which a later Replay write reads back.
            fs.control = static_cast<Regs::ShadowRamControl>(argument);
            fs.shadow[method] = argument;
            break;
        case MAXWELL3D_REG_INDEX(load_mme.instruction_ptr):
            GetNativeMacroEngine().ClearCode(fs.regs[MAXWELL3D_REG_INDEX(load_mme.instruction_ptr)]);
            break;
        case MAXWELL3D_REG_INDEX(load_mme.instruction):
            GetNativeMacroEngine().AddCode(fs.regs[MAXWELL3D_REG_INDEX(load_mme.instruction_ptr)], value);
            break;
        case MAXWELL3D_REG_INDEX(load_mme.start_address): {
            const auto positions = GetNativeMacroPositions();
            u32& pointer = fs.regs[MAXWELL3D_REG_INDEX(load_mme.start_address_ptr)];
            if (pointer < positions.size()) {
                positions[pointer] = value;
            }
            ++pointer;
            break;
        }
        case MAXWELL3D_REG_INDEX(falcon[4]):
            fs.regs[MAXWELL3D_REG_INDEX(shadow_scratch)] = 1;
            break;
        default:
            if (method >= cb_data && method < cb_data + 16) {
                fs.regs[MAXWELL3D_REG_INDEX(const_buffer.offset)] += sizeof(u32);
            } else if (!FrontHandledOutsideDrawManager(method)) {
                fs.draw_pending = true;
            }
            break;
        }
    }
    if (from_macro) {
        fs.macro_wrote = true;
        split.MacroWrite(this, method, argument,
                         VideoCommon::RingShortcuts::MarkQuietMacroWrite(sent == Outcome::ExecutableSent));
    } else {
        split.Method(this, method, argument, is_last_call, nullptr);
    }
    if (method == MAXWELL3D_REG_INDEX(report_semaphore.query) && split.AllReleaseNotes()) [[unlikely]] {
        FrontNoteReport(split, fs.regs.data(), 1); // SL-4
    } else if (method == MAXWELL3D_REG_INDEX(inline_data)) [[unlikely]] {
        Upload::Registers upload;
        std::memcpy(&upload, fs.regs.data() + MAXWELL3D_REG_INDEX(upload), sizeof(upload));
        const bool is_pitch = (fs.regs[MAXWELL3D_REG_INDEX(launch_dma)] & 1U) != 0;
        const GPUVAddr dst_gpu = upload.dest.Address();
        u64 size = 0;
        if (is_pitch && upload.line_count != 0 && upload.line_length_in != 0) {
            size = u64{upload.line_count - 1} * upload.dest.pitch + upload.line_length_in;
        } else if (!is_pitch && upload.dest.width != 0 && upload.dest.height != 0) {
            const u32 depth = (std::max)(upload.dest.depth, 1U);
            size = Texture::CalculateSize(true, 1U, upload.dest.width, upload.dest.height, depth,
                                          upload.dest.BlockHeight(), upload.dest.BlockDepth());
        }
        bool ranged = false;
        if (size != 0 && size <= (16ULL << 20)) {
            u64 off = 0;
            for (u32 ext = 0; ext < 16 && off < size; ++ext) {
                const auto dev = memory_manager.GpuToCpuAddress(dst_gpu + off);
                if (!dev) {
                    break;
                }
                const u64 rem = size - off;
                const u64 span = memory_manager.DeviceContiguousSize(dst_gpu + off, rem);
                if (span == 0) {
                    break;
                }
                const u64 chunk = (std::min)(span, rem);
                split.NoteExternalQmdWriteRange(*dev, *dev + chunk);
                off += chunk;
            }
            ranged = (off >= size);
        }
        if (!ranged) {
            split.NoteExternalQmdWriter(0, 4);
        }
    }
    if (split.FrontNotes() && sent == Outcome::ExecutableSent) [[unlikely]] {
        // The value an upload writes is the register after the entry (shadow RAM replay applied), as on the back.
        NoteFrontEntry(split, fs.regs.data(), method, &fs.regs[method], 1);
    }
    return sent;
}

void Maxwell3D::NoteFrontEntry(VideoCommon::GpuSplit& split, const u32* registers, u32 method, const u32* values,
                               u32 words) {
    const u64 position = split.CommandCapturePosition(); // after the entry was committed (draw-path-plan 14.2, deviation 1)
    if (auto* const sim = split.MacroSim(); sim != nullptr) {
        FrontSimNote::NoteSentMethod(*sim, registers, method, words, position);
    }
    if (auto* const md = split.MacroMd(); md != nullptr) {
        VideoCommon::MacroReadMd::MemoryTranslate env{memory_manager};
        FrontSimNote::NoteSentMethod(*md, env, registers, method, values, words, position);
    }
}

void Maxwell3D::FrontCallMethod(Core::System& system, VideoCommon::GpuSplit& split, u32 method,
                                u32 argument, bool is_last_call) {
    auto& fs = Front(system, split);
    if (method >= MacroRegistersStart) {
        if (fs.executing_macro == 0) {
            fs.executing_macro = method;
        }
        fs.parameters.push_back(argument);
        if (is_last_call) {
            FrontRunMacro(system, split, fs, fs.parameters);
        }
        return;
    }
    const auto outcome = FrontWrite(split, fs, method, argument, is_last_call, false);
    if (fs.stats && outcome == VideoCommon::DrawPathStats::WriteOutcome::NotExecutableRepeat) {
        fs.runs.NoteDirectRepeat(); // V10.3 item 5, published with the next macro
    }
}

void Maxwell3D::FrontCallMultiMethod(Core::System& system, VideoCommon::GpuSplit& split,
                                     u32 method, const u32* base_start, u32 amount,
                                     u32 methods_pending) {
    auto& fs = Front(system, split);
    if (method >= MacroRegistersStart) {
        if (fs.executing_macro == 0) {
            fs.executing_macro = method;
        }
        if (fs.parameters.empty() && amount == methods_pending) {
            FrontRunMacro(system, split, fs, std::span<const u32>{base_start, amount});
        } else {
            fs.parameters.insert(fs.parameters.end(), base_start, base_start + amount);
            if (amount == methods_pending) {
                FrontRunMacro(system, split, fs, fs.parameters);
            }
        }
        return;
    }
    if (method >= Regs::NUM_REGS) [[unlikely]] {
        fs.loop.Reset(); // Sent without being read word by word (C-2)
        split.MultiMethod(this, method, base_start, amount, methods_pending, nullptr);
        return;
    }
    if (fs.owner.Any() && amount != 0) [[unlikely]] {
        // macro_on_back: the words below read the shadow word under Replay and write the register (FrontWrite); a
        // multi-word entry is always sent.
        (void)FrontTakeOver(split, fs, method);
    }
    fs.loop.NoteMultiSent();
    // CallMultiMethod issues a deferred draw first for methods outside the instance loop; the
    // loop's methods may add instances to one.
    fs.instance_pending = DrawManager::IsInstanceLoopMethod(method);
    // What CallMultiMethod does to the registers on the back, then one entry for all the words.
    constexpr u32 cb_data = MAXWELL3D_REG_INDEX(const_buffer.buffer);
    const auto tracked = [&fs] {
        return fs.control == Regs::ShadowRamControl::Track ||
               fs.control == Regs::ShadowRamControl::TrackWithFilter;
    };
    if (method >= cb_data && method < cb_data + 16) {
        fs.regs[MAXWELL3D_REG_INDEX(const_buffer.offset)] += amount * sizeof(u32);
    } else if (method == MAXWELL3D_REG_INDEX(inline_data)) {
        // Upload data only.
    } else if ((method == MAXWELL3D_REG_INDEX(draw_inline_index) ||
                method == MAXWELL3D_REG_INDEX(inline_index_2x16.even) ||
                method == MAXWELL3D_REG_INDEX(inline_index_4x8.index0)) &&
               fs.control != Regs::ShadowRamControl::Replay) {
        if (amount != 0) {
            const u32 last = base_start[amount - 1];
            if (tracked()) {
                fs.shadow[method] = last;
            }
            fs.regs[method] = last;
            fs.loop.NoteDrawMode(method, last); // DrawMode::InlineIndex (ProcessInlineIndexMultiData)
        }
        fs.draw_pending = true;
    } else {
        // CallMethod for each word, macro uploads among them (load_mme.instruction). A word may
        // change the shadow RAM mode for the next (a run of SET_SHADOW_RAM_CONTROL writes).
        if (method == MAXWELL3D_REG_INDEX(shadow_ram_control) && list_draw_front != nullptr) [[unlikely]] {
            // SL-5: in the mode before the words (their entry is sent after the read back).
            for (u32 i = 0; i < amount; ++i) {
                FrontListDrawsShadowMode(split, fs, base_start[i]);
            }
        }
        for (u32 i = 0; i < amount; ++i) {
            const u32 argument = base_start[i];
            u32 value = argument;
            if (tracked()) {
                fs.shadow[method] = argument;
            } else if (fs.control == Regs::ShadowRamControl::Replay) {
                value = fs.shadow[method];
            }
            fs.regs[method] = value;
            fs.loop.NoteDrawMode(method, value); // The back runs draw.begin once per word
            if (!execution_mask[method]) {
                continue;
            }
            switch (method) {
            case MAXWELL3D_REG_INDEX(shadow_ram_control):
                fs.control = static_cast<Regs::ShadowRamControl>(argument);
                fs.shadow[method] = argument; // The same word on the back (see FrontWrite)
                break;
            case MAXWELL3D_REG_INDEX(load_mme.instruction_ptr):
                GetNativeMacroEngine().ClearCode(value);
                break;
            case MAXWELL3D_REG_INDEX(load_mme.instruction):
                GetNativeMacroEngine().AddCode(fs.regs[MAXWELL3D_REG_INDEX(load_mme.instruction_ptr)], value);
                break;
            case MAXWELL3D_REG_INDEX(load_mme.start_address): {
                const auto positions = GetNativeMacroPositions();
                u32& pointer = fs.regs[MAXWELL3D_REG_INDEX(load_mme.start_address_ptr)];
                if (pointer < positions.size()) {
                    positions[pointer] = value;
                }
                ++pointer;
                break;
            }
            case MAXWELL3D_REG_INDEX(falcon[4]):
                fs.regs[MAXWELL3D_REG_INDEX(shadow_scratch)] = 1;
                break;
            default:
                if (!FrontHandledOutsideDrawManager(method)) {
                    fs.draw_pending = true;
                }
                break;
            }
        }
    }
    split.MultiMethod(this, method, base_start, amount, methods_pending, nullptr);
    if (method == MAXWELL3D_REG_INDEX(report_semaphore.query) && amount != 0 && split.AllReleaseNotes()) [[unlikely]] {
        FrontNoteReport(split, fs.regs.data(), amount); // SL-4
    } else if (method == MAXWELL3D_REG_INDEX(inline_data) && amount != 0) [[unlikely]] {
        Upload::Registers upload;
        std::memcpy(&upload, fs.regs.data() + MAXWELL3D_REG_INDEX(upload), sizeof(upload));
        const bool is_pitch = (fs.regs[MAXWELL3D_REG_INDEX(launch_dma)] & 1U) != 0;
        const GPUVAddr dst_gpu = upload.dest.Address();
        u64 size = 0;
        if (is_pitch && upload.line_count != 0 && upload.line_length_in != 0) {
            size = u64{upload.line_count - 1} * upload.dest.pitch + upload.line_length_in;
        } else if (!is_pitch && upload.dest.width != 0 && upload.dest.height != 0) {
            const u32 depth = (std::max)(upload.dest.depth, 1U);
            size = Texture::CalculateSize(true, 1U, upload.dest.width, upload.dest.height, depth,
                                          upload.dest.BlockHeight(), upload.dest.BlockDepth());
        }
        bool ranged = false;
        if (size != 0 && size <= (16ULL << 20)) {
            u64 off = 0;
            for (u32 ext = 0; ext < 16 && off < size; ++ext) {
                const auto dev = memory_manager.GpuToCpuAddress(dst_gpu + off);
                if (!dev) {
                    break;
                }
                const u64 rem = size - off;
                const u64 span = memory_manager.DeviceContiguousSize(dst_gpu + off, rem);
                if (span == 0) {
                    break;
                }
                const u64 chunk = (std::min)(span, rem);
                split.NoteExternalQmdWriteRange(*dev, *dev + chunk);
                off += chunk;
            }
            ranged = (off >= size);
        }
        if (!ranged) {
            split.NoteExternalQmdWriter(0, 4);
        }
    }
    if (split.FrontNotes() && execution_mask[method]) [[unlikely]] {
        NoteFrontEntry(split, fs.regs.data(), method, base_start, amount);
    }
}

void Maxwell3D::FrontRunMacro(Core::System& system, VideoCommon::GpuSplit& split,
                              FrontState& fs, std::span<const u32> params) {
    const u32 method = fs.executing_macro;
    fs.executing_macro = 0;
    auto& engine = GetNativeMacroEngine();
    const auto positions = GetNativeMacroPositions();
    const u32 start = positions[((method - MacroRegistersStart) >> 1) % positions.size()];
    // A call prepared for a carried entry holds placeholders as parameters: it runs tagged below, never queued whole to
    // the back (which would run it on the placeholders). Only reachable under EDEN_LIST_DRAW_FRONT with macro_on_back.
    if (fs.on_back != VideoCommon::MacroOnBack::Mode::Off &&
        !(list_draw_front != nullptr && list_draw_front->Pending())) [[unlikely]] {
        if (FrontRunOnBack(system, split, fs, start, params)) {
            return;
        }
    }
    const auto read = [this, &split, &fs](u32 address) {
        if (address >= Regs::NUM_REGS) {
            return 0U;
        }
        if (fs.owner.Any()) [[unlikely]] {
            // With EDEN_LIST_DRAW_FRONT a carried draw parameter may be held while another call owns a register.
            if (list_draw_front != nullptr && list_draw_front->Holds(address, fs.regs[address])) {
                FrontConcretizeListDraws(split, fs, VideoCommon::ListIndirect::ReadBack::DrawRead);
            }
            return FrontOwnedRegister(split, fs, address); // macro_on_back: a back-run call's register
        }
        if (list_draw_front != nullptr) [[unlikely]] {
            // SL-5: a draw parameter that holds a carried word is the word itself to the macro.
            if (list_draw_front->Holds(address, fs.regs[address])) {
                FrontConcretizeListDraws(split, fs, VideoCommon::ListIndirect::ReadBack::DrawRead);
            }
        }
        return fs.regs[address];
    };
    const auto emit = [&](u32 address, u32 value) {
        if (address >= MacroRegistersStart) {
            return false;
        }
        const auto outcome = FrontWrite(split, fs, address, value, true, true);
        if (fs.stats) {
            fs.runs.Note(outcome); // V10.3 item 5
        }
        return true;
    };
    // FIFO DMA reads (indirect draw arguments a culling dispatch wrote, ...) read memory as of
    // their place in the stream: the back executes everything before them first, and the caches
    // that may hold newer words are its state (idle from here until the front sends more).
    // docs/draw-path-plan.md 14.3 and 14.4 (MD): with the policy at verify or snapshot (the default) a read may be answered without the drain;
    // at drain `md` is null and AnswerRead is exactly the drain and the read of before.
    auto* const sim = split.MacroSim(); // MD-0: classifies each read, which still drains
    auto* const md = split.MacroMd();
    // The engine side of the mechanism's read. A local class: it reaches ReadMacroMemory, which is private.
    struct ReadEnv : VideoCommon::MacroReadMd::MemoryTranslate {
        Maxwell3D& engine;
        VideoCommon::GpuSplit& split;
        ReadEnv(Maxwell3D& engine_, VideoCommon::GpuSplit& split_)
            : MemoryTranslate{engine_.memory_manager}, engine{engine_}, split{split_} {}
        // What ReadMacroMemory checks before it reads.
        bool Readable(u64 address, u64 words) {
            return (address & 3) == 0 && engine.memory_manager.IsFullyMappedRange(address, words * sizeof(u32));
        }
        // The guest memory as it is: no flush, no drain (a hit).
        void ReadUnsafe(u64 address, std::span<u32> words) {
            engine.memory_manager.ReadBlockUnsafe(address, words.data(), words.size_bytes());
        }
        void Drain() {
            ++drains;
            waited = split.Drain(VideoCommon::BackStats::DrainMacroMemory);
        }
        // The back is drained here: the front may use the caches (the one place the mechanism does).
        void FlushPages(u64 address, u64 bytes) { engine.memory_manager.FlushRegion(address, bytes); }
        bool ReadSafe(u64 address, std::span<u32> words) { return engine.ReadMacroMemory(address, words); }
        u64 Position() { return split.CommandCapturePosition(); }
        // The back's published position (statistics only, the MD what-if) and the session's GPU-written bit of a device
        // page (every decision that would skip the drain, MD-B1): the two pieces of shared state the front may read (no
        // cache, no scheduler). The bits are fed only with gpu_written_lists=cut (15.13; the split, hence this read, runs only
        // on the Vulkan rasterizer, which has the consumer).
        u64 Consumed() { return split.ConsumedNow(); }
        bool GpuWrittenFed() {
            static const bool lists_cut = Core::Policy::Session().gpu_written_lists_cut;
            return lists_cut;
        }
        bool GpuWritten(u64 device) { return VideoCommon::SessionGpuWrittenPages().Test(device); }
        void OnDifference(u64 address, std::size_t index, u32 candidate, u32 drained) {
            static Common::LogBudget budget{8};
            if (const auto note = budget.Next(); note.log) {
                LOG_WARNING(HW_GPU,
                            "[MacroMemoryReads] verify difference: the macro read at GPU address {:#x} word {}: snapshot "
                            "would have returned {:#010x}, the drained read returned {:#010x}; {} in this session",
                            address, index, candidate, drained, note.total);
            }
        }
        // Statistics only (the FrontRunOnBack what-if): whether AnswerRead drained, and whether that drain waited.
        u32 drains{};
        bool waited{};
    };
    // Statistics only, while the mechanism publishes (read once per macro, so that a read costs one branch with them
    // off): the class of this macro for FrontRunOnBack (macro_effects.h), analysed once per start and code generation.
    const bool by_macro = md != nullptr && md->Publishes();
    std::optional<VideoCommon::MacroReadMd::MacroClass> macro_class;
    const auto classify = [&] {
        namespace Effects = Tegra::MacroEffects;
        const auto effects = Effects::Analyze(engine.native_decoded_code, start);
        const auto verdict = Effects::Classify(effects, [this](u32 written) {
            return MacroBackWritable::Of(written, written < Regs::NUM_REGS && execution_mask[written]);
        });
        if (verdict.eligibility == Effects::Eligibility::NoFifoRead && effects.methods_known) [[unlikely]] {
            // The call read memory, so it emitted 0x158: a sound analysis cannot miss it.
            LOG_ERROR(HW_GPU, "[MacroMemoryReads] macro at {:#x} reads memory but its analysed methods lack 0x158 "
                              "(macro_effects.h is unsound for it)", start);
        }
        static Common::LogBudget budget{32};
        if (const auto note = budget.Next(); note.log && note.total <= 32) { // the first 32 macros of a session
            std::string detail;
            if (verdict.eligibility == Effects::Eligibility::Eligible) {
                detail = "eligible; writes";
                for (const u32 written : effects.methods) {
                    detail += fmt::format(" {:#x}", written);
                }
            } else {
                detail = fmt::format("not eligible: {}", Effects::EligibilityName(verdict.eligibility));
                if (verdict.eligibility == Effects::Eligibility::NotBackWritable) {
                    detail += fmt::format(" (first: {:#x})", verdict.method);
                } else if (verdict.eligibility == Effects::Eligibility::RegisterRead) {
                    detail += effects.register_reads_known ? fmt::format(" (first: {:#x})", verdict.method)
                                                           : std::string{" (computed address)"};
                }
            }
            LOG_INFO(HW_GPU, "[MacroMemoryReads] macro at {:#x} (code generation {}) reads memory; FrontRunOnBack "
                             "what-if (statistics only): {}",
                     start, engine.native_code_generation, detail);
        }
        return verdict;
    };
    const auto memory_read_fn = [&](u64 address, std::span<u32> words) {
        if (sim != nullptr) [[unlikely]] {
            sim->OnRead(address, words.size(), split.CommandCapturePosition());
        }
        ReadEnv env{*this, split};
        const bool answered = VideoCommon::MacroReadMd::AnswerRead(md, env, address, words);
        if (by_macro) [[unlikely]] {
            if (!macro_class) {
                macro_class = md->ClassOfMacro(start, engine.native_code_generation, classify);
            }
            md->NoteMacroRead(*macro_class, env.drains != 0, env.waited ? split.LastDrainTicks() : 0);
        }
        return answered;
    };
    const MemoryReadView memory_read{memory_read_fn};
    auto& dram = native_interpreter.dram;
    static const int hle_mode = [] {
        const char* const env = std::getenv("EDEN_NATIVE_MACRO_HLE");
        return env != nullptr ? std::atoi(env) : 1;
    }();
    NativeMacroHle::Id hle_id = NativeMacroHle::Id::None;
    if (hle_mode != 0) {
        const size_t hle_slot = ((method - MacroRegistersStart) >> 1) % positions.size();
        if (hle_slot < fs.hle_id.size()) [[likely]] {
            if (!fs.hle_known[hle_slot] || fs.hle_generation[hle_slot] != engine.native_code_generation ||
                fs.hle_start[hle_slot] != start) [[unlikely]] {
                fs.hle_known[hle_slot] = true;
                fs.hle_generation[hle_slot] = engine.native_code_generation;
                fs.hle_start[hle_slot] = start;
                const std::span<const u32> code{engine.native_code};
                const u64 hash = NativeMacroHle::HashMacro(code, start);
                const NativeMacroHle::Macro* const found = NativeMacroHle::Find(hash);
                fs.hle_id[hle_slot] = found != nullptr ? found->id : NativeMacroHle::Id::None;
                if (found != nullptr) {
                    LOG_INFO(HW_GPU, "[NativeMacroHle] slot {:#x} (method {:#x}, start {:#x}, len {}) matched {} (hash {:016x})",
                             hle_slot, method, start, NativeMacroHle::MacroLength(code, start), found->name, hash);
                }
            }
            hle_id = fs.hle_id[hle_slot];
        }
    }
    const auto result = [&] {
        // SL-5 (gpu_written_lists=indirect), the draw kind: the call prepared for a carried entry runs tagged.
        if (list_draw_front != nullptr) [[unlikely]] {
            if (FrontRunCarriedDraw(split, fs, start, params, emit)) {
                return TuringMacroInterpreter::Result{true, start, params.size(), {}};
            }
        }
        if (hle_mode == 1 && hle_id != NativeMacroHle::Id::None) [[likely]] {
            static_assert(sizeof(dram) == NativeMacroHle::DataRamWords * sizeof(u32));
            struct FrontHleContext {
                std::span<const u32> params;
                u32* dram;
                const decltype(emit)& emit_fn;
                const MemoryReadView& read_mem;
                const char* error{nullptr};

                [[nodiscard]] u32 Count() const noexcept {
                    return static_cast<u32>(params.size());
                }
                [[nodiscard]] u32 Param(u32 i) const noexcept {
                    return params[i];
                }
                [[nodiscard]] u32* Dram() const noexcept {
                    return dram;
                }
                void Emit(u32 m, u32 v) {
                    if (!emit_fn(m, v) && error == nullptr) {
                        error = "unsupported emitted method";
                    }
                }
                [[nodiscard]] bool ReadMemory(u64 address, std::span<u32> words) const {
                    return static_cast<bool>(read_mem) && read_mem(address, words);
                }
                void Fail(const char* msg) noexcept {
                    if (error == nullptr) {
                        error = msg;
                    }
                }
            } ctx{params, dram.data(), emit, memory_read};
            if (NativeMacroHle::Run(hle_id, ctx)) {
                ++fs.hle_hits;
                const u64 total = fs.hle_hits + fs.hle_declined + fs.hle_unmatched;
                if (total == 100000 || total - fs.hle_last_logged >= 25000000) [[unlikely]] {
                    fs.hle_last_logged = total;
                    LOG_INFO(HW_GPU, "[NativeMacroHle] hits={} declined={} unmatched={}",
                             fs.hle_hits, fs.hle_declined, fs.hle_unmatched);
                }
                return TuringMacroInterpreter::Result{
                    ctx.error == nullptr, start, params.size(),
                    ctx.error != nullptr ? std::string_view{ctx.error} : std::string_view{}};
            }
            ++fs.hle_declined;
        } else if (hle_mode != 0 && hle_id == NativeMacroHle::Id::None) {
            ++fs.hle_unmatched;
        }
        const auto run_jit = [&](const auto& emit_target) {
#ifdef ARCHITECTURE_x86_64
            if (!engine.native_jit) {
                engine.native_jit = std::make_shared<TuringMacroJit>();
            }
            if (engine.native_jit->Prepare(engine.native_code, engine.native_code_generation)) {
                return engine.native_jit->Execute(start, params, std::span<u32>{dram}, read,
                                                  emit_target, memory_read);
            }
#endif
            return native_interpreter.ExecuteDecoded(engine.native_decoded_code, start, params,
                                                     read, emit_target, memory_read);
        };
        if (hle_mode != 2 || hle_id == NativeMacroHle::Id::None ||
            hle_id == NativeMacroHle::Id::ConditionalRender) [[likely]] {
            return run_jit(emit);
        }
        std::array<u32, NativeMacroHle::DataRamWords> dram_before = dram;
        std::vector<u64> jit_writes;
        const auto record_emit = [&](u32 m, u32 v) {
            jit_writes.push_back(u64{m} | (u64{v} << 32));
            return emit(m, v);
        };
        const auto jit_res = run_jit(record_emit);
        if (jit_res.success) {
            std::vector<u64> hle_writes;
            struct VerifyContext {
                std::span<const u32> params;
                u32* dram;
                std::vector<u64>& writes;
                const char* error{nullptr};
                [[nodiscard]] u32 Count() const noexcept { return static_cast<u32>(params.size()); }
                [[nodiscard]] u32 Param(u32 i) const noexcept { return params[i]; }
                [[nodiscard]] u32* Dram() const noexcept { return dram; }
                void Emit(u32 m, u32 v) { writes.push_back(u64{m} | (u64{v} << 32)); }
                [[nodiscard]] bool ReadMemory(u64, std::span<u32>) const noexcept { return false; }
                void Fail(const char* msg) noexcept { error = msg; }
            } vctx{params, dram_before.data(), hle_writes};
            if (NativeMacroHle::Run(hle_id, vctx)) {
                ++fs.hle_verified;
                const bool writes_same = hle_writes == jit_writes;
                const bool dram_same = dram_before == dram;
                if (!writes_same || !dram_same || vctx.error != nullptr) {
                    ++fs.hle_diffs;
                    if (fs.hle_diffs <= 16) {
                        LOG_ERROR(HW_GPU,
                                  "[NativeMacroHle] VERIFY DIFF on {} (method {:#x} start {:#x}): "
                                  "writes_same={} (jit={} hle={}) dram_same={} err={}",
                                  NativeMacroHle::Name(hle_id), method, start, writes_same,
                                  jit_writes.size(), hle_writes.size(), dram_same,
                                  vctx.error != nullptr ? vctx.error : "none");
                    }
                }
                if (fs.hle_verified == 10000 || fs.hle_verified % 250000 == 0) {
                    LOG_INFO(HW_GPU, "[NativeMacroHle] verify: verified={} diffs={}",
                             fs.hle_verified, fs.hle_diffs);
                }
            }
        }
        return jit_res;
    }();
    const size_t consumed = params.size();
    if (!fs.parameters.empty()) {
        fs.parameters.clear();
    }
    if (sim != nullptr) [[unlikely]] {
        VideoCommon::MacroReadSim::Publish(*sim, VideoCommon::BackStats::shared.macro_reads);
    }
    if (md != nullptr && md->Publishes()) [[unlikely]] {
        VideoCommon::MacroReadMd::Publish(*md, VideoCommon::BackStats::shared.macro_md); // 14.3
    }
    if (fs.stats) {
        // V10.3 item 5: the macro's runs end here; its counts go to the report (relaxed atomics, once per macro).
        fs.runs.EndMacro();
        VideoCommon::DrawPathStats::Publish(fs.runs, VideoCommon::BackStats::shared.macro_writes);
    }
    // The end of the macro on the back, as CallMacroMethod and DmaPusher have it on one thread:
    // a failed macro sets the failure flag, which skips the deferred draw it ends with; the
    // deferred draw; then the failure flags clear (a failure its writes caused on the back,
    // e.g. a bad root table upload, also lasts until here).
    if (!result.success) {
        LOG_ERROR(HW_GPU, "Native MME (split front) failed: start={:#x}, pc={:#x}, consumed={}/{}, error={}",
                  start, result.pc, result.consumed, consumed, result.error);
        fs.draw_pending = false;
        fs.instance_pending = false;
        fs.macro_wrote = false;
        fs.loop.NoteSinkConsumed();
        split.DeferClassified([this, system_ptr = &system] { // MD-0: the draw it issues was noted when sent
            ConsumeSink(*system_ptr);
            GetNativeMacroEngine().native_execution_failed = true;
            draw_manager.DrawDeferred(*this);
            VideoCommon::GpuSplit::ClearNativeFailures(this);
        });
    } else if (fs.draw_pending) {
        fs.draw_pending = false;
        fs.instance_pending = false; // FinishFrontMacro issues the deferred draw
        fs.macro_wrote = false;
        fs.loop.NoteSinkConsumed();
        split.DeferClassified([this, system_ptr = &system] { // MD-0: the draw it issues was noted when sent
            FinishFrontMacro(*system_ptr);
            VideoCommon::GpuSplit::ClearNativeFailures(this);
        });
    } else if (fs.macro_wrote) {
        fs.macro_wrote = false;
        split.MacroEnd(this); // MD-0: no memory (no note, as DeferClassified); clears the failure flags on the back
    }
}

void Maxwell3D::FinishFrontMacro(Core::System& system) {
    // What ProcessMacro and CallMacroMethod do around the macro.
    ConsumeSink(system);
    draw_manager.DrawDeferred(*this);
}

// Policy macro_on_back (video_core/macro_on_back.h). Own port of Maxwell3D::FrontRunOnBack, repository xDarkWindx/xLichx,
// commit 9c9a1dfa, src/video_core/engines/maxwell_3d.cpp; the differences are listed in macro_on_back.h.

u32 Maxwell3D::FrontOwnedRegister(VideoCommon::GpuSplit& split, FrontState& fs, u32 method) {
    OwnerEnv env{*this, split};
    return VideoCommon::MacroOnBack::ReadRegister(fs.owner, env, fs.regs, method);
}

bool Maxwell3D::FrontTakeOver(VideoCommon::GpuSplit& split, FrontState& fs, u32 method) {
    OwnerEnv env{*this, split};
    return VideoCommon::MacroOnBack::PrepareWrite(fs.owner, env, fs.shadow, method, static_cast<u32>(fs.control));
}

bool Maxwell3D::FrontRunOnBack(Core::System& system, VideoCommon::GpuSplit& split, FrontState& fs, u32 start,
                               std::span<const u32> params) {
    namespace MOB = VideoCommon::MacroOnBack;
    namespace BackStats = VideoCommon::BackStats;
    auto& engine = GetNativeMacroEngine();
    if (!back_macros) [[unlikely]] {
        back_macros = std::make_unique<BackMacroState>();
    }
    BackMacroState& back = *back_macros;
    if (fs.escapes.Pending(back.escapes)) [[unlikely]] {
        FrontHandleEscapes(split, fs);
    }
    const MOB::Plan& plan = fs.plans.Find(start, engine.native_code_generation, [&] {
        const auto effects = MacroEffects::Analyze(engine.native_decoded_code, start);
        const auto verdict = MacroEffects::Classify(effects, [this](u32 written) {
            return MacroBackWritable::Of(written, written < Regs::NUM_REGS && execution_mask[written]);
        });
        auto made = MOB::MakePlan(effects, verdict, Regs::NUM_REGS);
        if (made.eligibility == MacroEffects::Eligibility::Eligible) {
            static Common::LogBudget budget{32};
            if (const auto note = budget.Next(); note.log) {
                std::string written;
                for (const u32 m : made.writes) {
                    written += fmt::format(" {:#x}", m);
                }
                LOG_INFO(HW_GPU, "[MacroOnBack] macro at {:#x} (code generation {}) runs on the back; it may write{}; "
                                 "{} in this session",
                         start, engine.native_code_generation, written.empty() ? " nothing" : written, note.total);
            }
        }
        return made;
    });
    const auto route = MOB::Decide(fs.on_back, plan, fs.plans.Demoted(start), params.size());
    if (route != MOB::Route::Back) {
        if (route == MOB::Route::TooManyParameters) [[unlikely]] {
            if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine, VideoCommon::BackStatsSelection::Level::Full)) {
                BackStats::Add(BackStats::shared.macro_on_back.refused, 1);
            }
            static Common::LogBudget budget{8};
            if (const auto note = budget.Next(); note.log) {
                LOG_WARNING(HW_GPU, "[MacroOnBack] macro at {:#x} called with {} parameters (more than {}): run on the "
                                    "front; {} in this session",
                            start, params.size(), MOB::MaxParameters, note.total);
            }
        }
        return false;
    }
    if (list_draw_front != nullptr && list_draw_front->Busy()) [[unlikely]] {
        for (const u32 w : plan.writes) {
            if (w == LI::DrawFirstRegister || w == LI::DrawCountRegister) {
                return false;
            }
        }
    }
    // verify: one call in four is checked (FrontVerifyBefore and FrontVerifyAfter, two full drains).
    const bool check = fs.on_back == MOB::Mode::Verify && (fs.verify_count++ % 4) == 0;
    if (check) [[unlikely]] {
        FrontVerifyBefore(split, fs);
    }
    if (MOB::CodeCopyNeeded(back.valid, back.generation, engine.native_code_generation)) {
        // No queued call may run on the copy replaced here.
        if (fs.owner.LastEnd() != 0) {
            OwnerEnv env{*this, split};
            env.Wait(fs.owner.LastEnd(), MOB::WaitReason::CodeGeneration);
        }
        back.code = engine.native_code;
        back.decoded = engine.native_decoded_code;
        back.generation = engine.native_code_generation;
        back.valid = true;
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine, VideoCommon::BackStatsSelection::Level::Full)) {
            BackStats::Add(BackStats::shared.macro_on_back.code_copies, 1);
        }
    }
    const BackCallHead head{this,
                            &system,
                            &back,
                            start,
                            static_cast<u32>(plan.writes.size()),
                            static_cast<u32>(params.size()),
                            check ? 1U : 0U};
    split.DeferWords(&Maxwell3D::RunOnBackThunk, head, plan.writes, params);
    // The registers the call may write are the back's from the end of its entry; shadow_ram_control is never
    // back-written, so the back runs it under the front's current control.
    fs.owner.MarkBack(plan.writes, static_cast<u32>(fs.control), split.CommandCapturePosition());
    if (check) [[unlikely]] {
        FrontVerifyAfter(split, fs, start, plan.writes, params);
    }
    if (!fs.parameters.empty()) {
        fs.parameters.clear();
    }
    // The back's call ends as CallMacroMethod on one thread: the sink consumed first, the deferred draw issued, the
    // failure flags cleared (RunOnBack).
    fs.draw_pending = false;
    fs.instance_pending = false;
    fs.macro_wrote = false;
    fs.loop.NoteSinkConsumed();
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine, VideoCommon::BackStatsSelection::Level::Full)) {
        BackStats::Add(BackStats::shared.macro_on_back.calls, 1);
    }
    return true;
}

void Maxwell3D::RunOnBackThunk(const u64* payload) {
    BackCallHead head;
    std::memcpy(&head, payload, sizeof(head));
    const u32* const words = VideoCommon::GpuSplit::DeferredWords<BackCallHead>(payload);
    head.engine->RunOnBack(*head.system, *head.back, head.start, head.verify != 0,
                           std::span<const u32>{words, head.writes},
                           std::span<const u32>{words + head.writes, head.parameters});
}

void Maxwell3D::RunOnBack(Core::System& system, BackMacroState& back, u32 start, bool verify,
                          std::span<const u32> writes, std::span<const u32> parameters) {
    namespace BackStats = VideoCommon::BackStats;
    // docs/back-thread-split-plan.md 3.38: the full macro_on_back line (its alarm's process totals count apart).
    const bool stats = BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine, VideoCommon::BackStatsSelection::Level::Full);
    const u64 begin = stats ? BackStats::Stamp() : 0;
    // As ProcessMacro on one thread: the writes in the sink come before the call's.
    ConsumeSink(system);
    if (verify) {
        back.record.Clear();
    }
    bool escaped = false;
    u64 reads = 0;
    u64 words_read = 0;
    // The engine's registers at this point of the stream (MacroEngine::Execute's read).
    const auto read = [this](u32 address) {
        return address < Regs::NUM_REGS ? regs.reg_array[address] : 0U;
    };
    const auto emit = [&](u32 address, u32 value) {
        if (address >= MacroRegistersStart) {
            return false;
        }
        // The front lost track only of the analysed set: a write outside it is an escape (resynchronised, demoted).
        escaped |= !VideoCommon::MacroOnBack::InWriteSet(writes, address);
        if (verify) {
            back.record.writes.emplace_back(address, value);
        }
        CallMethod(system, address, value, true);
        return true;
    };
    const auto memory_read_fn = [&](u64 address, std::span<u32> words) {
        // The read of one thread (ReadMacroMemory: a safe ReadBlock, which flushes the words it reads and nothing else) at
        // the same place in the stream: every entry before this call ran, and this thread owns the caches the flush
        // asks. NOT the whole pages, as the snapshot's drained arm flushes to store a page: a report still pending
        // anywhere else on the page made every call wait for the host GPU (run 073925: 147 us per call, 4 FPS).
        const bool ok = ReadMacroMemory(address, words);
        ++reads;
        words_read += words.size();
        if (verify && ok) {
            back.record.words.insert(back.record.words.end(), words.begin(), words.end());
        }
        return ok;
    };
    const MemoryReadView memory_read{memory_read_fn};
    static const int back_hle_mode = [] {
        const char* const env = std::getenv("EDEN_NATIVE_MACRO_HLE");
        return env != nullptr ? std::atoi(env) : 1;
    }();
    NativeMacroHle::Id back_hle_id = NativeMacroHle::Id::None;
    if (back_hle_mode == 1) {
        if (back.hle_generation != back.generation) [[unlikely]] {
            back.hle_generation = back.generation;
            back.hle_cache = {};
        }
        bool found_slot = false;
        for (const auto& e : back.hle_cache) {
            if (e.known && e.start == start) {
                back_hle_id = e.id;
                found_slot = true;
                break;
            }
        }
        if (!found_slot) [[unlikely]] {
            const u64 hash = NativeMacroHle::HashMacro(back.code, start);
            const auto* const found = NativeMacroHle::Find(hash);
            back_hle_id = found != nullptr ? found->id : NativeMacroHle::Id::None;
            for (auto& e : back.hle_cache) {
                if (!e.known) {
                    e = {start, back_hle_id, true};
                    break;
                }
            }
        }
    }
    const auto result = [&] {
        const BackStats::MacroWriteScope macro_writes; // D3: applied as a macro's, as CallMacroMethod's
        static const bool occlusion_no_stall = [] {
            const char* const env = std::getenv("EDEN_OCCLUSION_NO_STALL");
            return env == nullptr || env[0] != '0';
        }();
        if (occlusion_no_stall && !verify && back_hle_id == NativeMacroHle::Id::ConditionalRender &&
            parameters.size() >= 3 && parameters[0] == 0 && !Settings::IsGPULevelHigh() &&
            rasterizer != nullptr) [[likely]] {
            const u64 address = (u64{parameters[1] & 0xffU} << 32) | parameters[2];
            if ((address & 3U) == 0) [[likely]] {
                if (const auto dev_addr = memory_manager.GpuToCpuAddress(address);
                    dev_addr && memory_manager.DeviceContiguousSize(address, 24) >= 24) [[likely]] {
                    using NB = VideoCore::RasterizerInterface::NonBlockingQueryRead;
                    static u64 nb_ready{}, nb_pending{}, nb_fallback{};
                    const NB nb = rasterizer->TryFlushQueryReadNonBlocking(*dev_addr, 24);
                    if (nb == NB::Ready) {
                        std::array<u32, 6> words{};
                        memory_manager.ReadBlockUnsafe(address, words.data(), words.size() * sizeof(u32));
                        ++reads;
                        words_read += words.size();
                        const u32 differ = (words[0] ^ words[4]) | (words[1] ^ words[5]);
                        const bool ok = emit(0x556, differ != 0 ? 1U : 0U);
                        ++nb_ready;
                        const u64 total = nb_ready + nb_pending + nb_fallback;
                        if (total == 10000 || total % 500000 == 0) [[unlikely]] {
                            LOG_INFO(HW_GPU, "[OcclusionNoStall] ready={} pending={} fallback={}",
                                     nb_ready, nb_pending, nb_fallback);
                        }
                        return TuringMacroInterpreter::Result{
                            ok, start, parameters.size(),
                            ok ? std::string_view{} : std::string_view{"unsupported emitted method"}};
                    }
                    if (nb == NB::Pending) {
                        // Matches HostConditionalRenderingCompareValues (!is_gpu_high): an in-flight
                        // occlusion visibility query renders conservatively instead of sleeping GPUBack
                        // in WaitForFenceSeq / CatchUpRender.
                        const bool ok = emit(0x556, 1U);
                        ++nb_pending;
                        const u64 total = nb_ready + nb_pending + nb_fallback;
                        if (total == 10000 || total % 500000 == 0) [[unlikely]] {
                            LOG_INFO(HW_GPU, "[OcclusionNoStall] ready={} pending={} fallback={}",
                                     nb_ready, nb_pending, nb_fallback);
                        }
                        return TuringMacroInterpreter::Result{
                            ok, start, parameters.size(),
                            ok ? std::string_view{} : std::string_view{"unsupported emitted method"}};
                    }
                    ++nb_fallback;
                }
            }
        }
        if (back_hle_id != NativeMacroHle::Id::None) [[likely]] {
            static_assert(sizeof(back.interpreter.dram) == NativeMacroHle::DataRamWords * sizeof(u32));
            struct BackHleContext {
                std::span<const u32> params;
                u32* dram;
                const decltype(emit)& emit_fn;
                const MemoryReadView& read_mem;
                const char* error{nullptr};

                [[nodiscard]] u32 Count() const noexcept {
                    return static_cast<u32>(params.size());
                }
                [[nodiscard]] u32 Param(u32 i) const noexcept {
                    return params[i];
                }
                [[nodiscard]] u32* Dram() const noexcept {
                    return dram;
                }
                void Emit(u32 m, u32 v) {
                    if (!emit_fn(m, v) && error == nullptr) {
                        error = "unsupported emitted method";
                    }
                }
                [[nodiscard]] bool ReadMemory(u64 address, std::span<u32> words) const {
                    return static_cast<bool>(read_mem) && read_mem(address, words);
                }
                void Fail(const char* msg) noexcept {
                    if (error == nullptr) {
                        error = msg;
                    }
                }
            } ctx{parameters, back.interpreter.dram.data(), emit, memory_read};
            if (NativeMacroHle::Run(back_hle_id, ctx)) {
                return TuringMacroInterpreter::Result{
                    ctx.error == nullptr, start, parameters.size(),
                    ctx.error != nullptr ? std::string_view{ctx.error} : std::string_view{}};
            }
        }
#ifdef ARCHITECTURE_x86_64
        if (TuringMacroJitEnabled()) {
            if (!back.jit) {
                back.jit = std::make_unique<TuringMacroJit>();
            }
            if (back.jit->Prepare(back.code, back.generation)) {
                return back.jit->Execute(start, parameters, std::span<u32>{back.interpreter.dram}, read, emit,
                                         memory_read);
            }
        }
#endif
        return back.interpreter.ExecuteDecoded(back.decoded, start, parameters, read, emit, memory_read);
    }();
    if (verify) {
        back.record.success = result.success;
    }
    // The end of CallMacroMethod, then what DmaPusher does after the method on one thread.
    if (!result.success) {
        GetNativeMacroEngine().native_execution_failed = true;
        LOG_ERROR(HW_GPU, "Native MME (split back, macro_on_back) failed: start={:#x}, pc={:#x}, consumed={}/{}, error={}",
                  start, result.pc, result.consumed, parameters.size(), result.error);
    }
    draw_manager.DrawDeferred(*this);
    VideoCommon::GpuSplit::ClearNativeFailures(this);
    if (escaped) [[unlikely]] {
        back.escapes.Note(start);
    }
    if (stats) {
        auto& counters = BackStats::shared.macro_on_back;
        BackStats::Add(counters.reads, reads);
        BackStats::Add(counters.words, words_read);
        BackStats::Add(counters.back_ticks, BackStats::Stamp() - begin);
        BackStats::Add(counters.failures, result.success ? 0 : 1);
    }
}

void Maxwell3D::FrontHandleEscapes(VideoCommon::GpuSplit& split, FrontState& fs) {
    namespace MOB = VideoCommon::MacroOnBack;
    namespace BackStats = VideoCommon::BackStats;
    BackMacroState& back = *back_macros;
    const u64 before = fs.escapes.seen;
    const auto demoted = fs.escapes.Handle(back.escapes, fs.owner, fs.plans, [&] {
        // Everything sent, not only the calls: the escaped write may be to any register.
        if (split.Drain(BackStats::DrainBackMacroEscape) && BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine, VideoCommon::BackStatsSelection::Level::Full)) {
            const auto index = static_cast<size_t>(MOB::WaitReason::Escape);
            BackStats::Add(BackStats::shared.macro_on_back.waits[index], 1);
            BackStats::Add(BackStats::shared.macro_on_back.wait_ticks[index], split.LastDrainTicks());
        }
        // The back is idle: its registers are the truth, except the words still in its method sink, which the
        // front sent and holds already (they apply before the back's next executable entry).
        std::vector<bool> in_sink(Regs::NUM_REGS);
        for (const auto& [method, value] : method_sink) {
            if (method < Regs::NUM_REGS) {
                in_sink[method] = true;
            }
        }
        for (u32 m = 0; m < Regs::NUM_REGS; ++m) {
            if (!in_sink[m]) {
                fs.regs[m] = regs.reg_array[m];
                fs.shadow[m] = shadow_state.reg_array[m];
            }
        }
        fs.control = shadow_state.shadow_ram_control;
        // What the front follows of the back's draw manager is unknown after an unanalysed write.
        fs.draw_pending = true;
        fs.instance_pending = true;
        fs.loop.Reset();
    });
    const u64 escapes = fs.escapes.seen - before;
    BackStats::shared.macro_on_back.escapes_total.fetch_add(escapes, std::memory_order_relaxed);
    BackStats::shared.macro_on_back.demotions_total.fetch_add(demoted.size(), std::memory_order_relaxed);
    for (const u32 start : demoted) {
        LOG_ERROR(HW_GPU,
                  "[MacroOnBack] macro at {:#x} wrote a method outside its analysed set on the back (macro_effects.h is "
                  "unsound for it): the front resynchronised by a full drain and runs it from now on ({} escapes so far)",
                  start, fs.escapes.seen);
    }
    if (demoted.empty()) {
        LOG_ERROR(HW_GPU, "[MacroOnBack] {} escape(s) of macros demoted already: resynchronised by a full drain",
                  escapes);
    }
}

void Maxwell3D::FrontVerifyBefore(VideoCommon::GpuSplit& split, FrontState& fs) {
    namespace MOB = VideoCommon::MacroOnBack;
    namespace BackStats = VideoCommon::BackStats;
    split.Drain(BackStats::DrainBackMacroVerify);
    // The registers back-run calls wrote since the last check, whose copy the front took (or holds): equal to the back's,
    // unless the front still has a newer word for them in the back's method sink.
    std::vector<u32> sink_methods;
    for (const auto& [method, value] : method_sink) {
        sink_methods.push_back(method);
    }
    const auto in_sink = [&](u32 m) {
        return std::find(sink_methods.begin(), sink_methods.end(), m) != sink_methods.end();
    };
    u32 first_method = 0;
    u32 differences = 0;
    for (const u32 m : fs.owner.Touched()) {
        if (in_sink(m)) {
            continue;
        }
        const bool reg_differs = fs.owner.RegisterUntil(m) == 0 && fs.regs[m] != regs.reg_array[m];
        const bool shadow_differs = fs.owner.ShadowUntil(m) == 0 && fs.shadow[m] != shadow_state.reg_array[m];
        if (reg_differs || shadow_differs) {
            first_method = differences == 0 ? m : first_method;
            ++differences;
        }
    }
    if (differences != 0) [[unlikely]] {
        BackStats::Add(BackStats::shared.macro_on_back.differences[static_cast<size_t>(MOB::Difference::View)], 1);
        BackStats::shared.macro_on_back.differences_total.fetch_add(1, std::memory_order_relaxed);
        static Common::LogBudget budget{8};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(HW_GPU, "[MacroOnBack] verify difference: {} register(s) back-run calls wrote differ between the "
                              "front's copy and the back (first {:#x}: front {:#x}, back {:#x}); {} in this session",
                      differences, first_method, fs.regs[first_method], regs.reg_array[first_method], note.total);
        }
    }
    // Every copy the front's again, as it is now on the back: the checked call starts from exact copies.
    fs.owner.ForEachOwned([&](u32 m, u64 reg_until, u64 shadow_until) {
        if (reg_until != 0) {
            fs.regs[m] = regs.reg_array[m];
        }
        if (shadow_until != 0) {
            fs.shadow[m] = shadow_state.reg_array[m];
        }
    });
    fs.owner.Forget();
    fs.owner.ClearTouched();
}

void Maxwell3D::FrontVerifyAfter(VideoCommon::GpuSplit& split, FrontState& fs, u32 start, std::span<const u32> writes,
                                 std::span<const u32> parameters) {
    namespace MOB = VideoCommon::MacroOnBack;
    namespace BackStats = VideoCommon::BackStats;
    split.Drain(BackStats::DrainBackMacroVerify);
    BackMacroState& back = *back_macros;
    auto& engine = GetNativeMacroEngine();
    // The dry run: the front's own code, executor and copies (as before the call: the front changed none since), and
    // the drained read of the same words. The back ran the call and nothing after it, and the call writes no guest
    // memory (macro_back_writable.h), so the words are those the back read.
    const auto control = static_cast<u32>(fs.control);
    MOB::DryRun dry{fs.regs, fs.shadow, control};
    const auto read = [&dry](u32 address) { return dry.Read(address); };
    const auto emit = [&dry](u32 address, u32 value) {
        if (address >= MacroRegistersStart) {
            return false;
        }
        dry.Write(address, value);
        return true;
    };
    const auto memory_read_fn = [&](u64 address, std::span<u32> words) {
        // The back is drained: the front may flush. The same read as the back's: the words, not their pages.
        const bool ok = ReadMacroMemory(address, words);
        if (ok) {
            dry.words.insert(dry.words.end(), words.begin(), words.end());
        }
        return ok;
    };
    const MemoryReadView memory_read{memory_read_fn};
    const auto result = [&] {
#ifdef ARCHITECTURE_x86_64
        if (engine.native_jit && engine.native_jit->Prepare(engine.native_code, engine.native_code_generation)) {
            return engine.native_jit->Execute(start, parameters, std::span<u32>{native_interpreter.dram}, read,
                                              emit, memory_read);
        }
#endif
        return native_interpreter.ExecuteDecoded(engine.native_decoded_code, start, parameters, read, emit,
                                                 memory_read);
    }();
    const auto difference = MOB::CompareCall(
        back.record, result.success, dry, writes, control, [this](u32 m) { return regs.reg_array[m]; },
        [this](u32 m) { return shadow_state.reg_array[m]; });
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Engine, VideoCommon::BackStatsSelection::Level::Full)) {
        BackStats::Add(BackStats::shared.macro_on_back.checks, 1);
    }
    if (difference != MOB::Difference::None) [[unlikely]] {
        BackStats::Add(BackStats::shared.macro_on_back.differences[static_cast<size_t>(difference)], 1);
        BackStats::shared.macro_on_back.differences_total.fetch_add(1, std::memory_order_relaxed);
        static Common::LogBudget budget{8};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(HW_GPU, "[MacroOnBack] verify difference: macro at {:#x} (code generation {}): {} (back: {} words "
                              "read, {} writes, {}; front dry run: {} words, {} writes, {}); {} in this session",
                      start, back.generation, MOB::DifferenceName(difference), back.record.words.size(),
                      back.record.writes.size(), back.record.success ? "ran" : "failed", dry.words.size(),
                      dry.writes.size(), result.success ? "ran" : "failed", note.total);
        }
    }
    // The back is idle: take every register the call wrote.
    for (const u32 m : writes) {
        fs.regs[m] = regs.reg_array[m];
        fs.shadow[m] = shadow_state.reg_array[m];
    }
    fs.owner.Forget();
}

} // namespace Tegra::Engines

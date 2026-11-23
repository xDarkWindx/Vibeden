// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <bitset>
#include <cstdlib>
#include <unordered_set>
#include <utility>
#include "common/assert.h"
#include "common/logging.h"
#include "shader_recompiler/exception.h"
#include "core/core.h"
#include "core/policy_registry.h"
#include "video_core/engines/acquire_answer.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/back_thread_stats.h"
#include "video_core/gpu_split.h"
#include "video_core/gpu_written_pages.h"
#include "video_core/memory_manager.h"
#include "video_core/native_qmd.h"
#include "video_core/render_pages.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/textures/decoders.h"
#ifdef ARCHITECTURE_x86_64
#include "video_core/macro_turing_jit.h"
#endif

namespace Tegra::Engines {

// Split GPU thread with macros on its front half (gpu_split.h, EDEN_GPU_SPLIT=2; ported from
// Eglantine): the front runs compute macros against its own copy of the native registers (which
// hold the last value written to each, on the back too) and loads and binds the compute macro
// code itself.
struct KeplerCompute::FrontState {
    std::array<u32, 0x1000> registers{};
    std::optional<u32> executing_macro;
    std::vector<u32> parameters;
    bool compute_uploaded{};
    u32 bind_pointer{};
    MacroEngine* macro{}; ///< Without a native context: the one macro engine
    /// C3-E2: the QMD addresses that got a PCAS increment or decrement (action 12 or 7) the scheduler keeps as deferred
    /// dependencies of a QMD not loaded yet. An inline QMD written there inherits them, so its releases are not noted;
    /// the inline QMD that loads it takes them over, which erases the entry (the front sees this engine's writes only).
    std::unordered_set<GPUVAddr> deferred_dep_addresses;
};

KeplerCompute::KeplerCompute(MemoryManager& memory_manager_)
    : memory_manager{memory_manager_}
    , upload_state{memory_manager, regs.upload}
{
    execution_mask.reset();
    execution_mask[KEPLER_COMPUTE_REG_INDEX(exec_upload)] = true;
    execution_mask[KEPLER_COMPUTE_REG_INDEX(data_upload)] = true;
    execution_mask[KEPLER_COMPUTE_REG_INDEX(launch)] = true;
}

KeplerCompute::~KeplerCompute() = default;

void KeplerCompute::BindRasterizer(VideoCore::RasterizerInterface* rasterizer_) {
    rasterizer = rasterizer_;
    upload_state.BindRasterizer(rasterizer);
}

void KeplerCompute::ConsumeSinkImpl(Core::System& system) {
    for (auto [method, value] : method_sink) {
        regs.reg_array[method] = value;
    }
    method_sink.clear();
}

bool KeplerCompute::ProcessNativeMethod(Core::System& system, u32 method, u32 argument, bool is_last_call) {
    if (native_context && !front_macros) {
        if (method == 0x45 || method == 0x47) native_compute_uploaded = true;
        native_macro = native_compute_uploaded ? &native_context->compute_engine : &native_context->engine;
        native_macro_positions = native_compute_uploaded ? std::span<u32>{native_context->compute_positions} : std::span<u32>{native_context->positions};
    }
    if (method >= native_registers.size()) {
        LOG_ERROR(HW_GPU, "Native compute method out of range: {:#x}", method);
        return true;
    }
    if (method >= 0xe00) {
        if (!native_executing_macro) {
            if (method & 1) { LOG_ERROR(HW_GPU, "Native compute macro starts on argument method"); return true; }
            native_executing_macro = method;
        }
        native_parameters.push_back(argument);
        if (!is_last_call) return true;
        const u32 entry = ((*native_executing_macro - 0xe00) / 2) % native_macro_positions.size();
        native_executing_macro.reset();
        const auto read = [&](u32 address) {
            return address < native_registers.size() ? native_registers[address] : 0U;
        };
        const auto emit = [&](u32 address, u32 value) {
            static u32 diagnostic_writes{};
            if (diagnostic_writes++ < 4096) LOG_DEBUG(HW_GPU, "Native compute MME emit method={:#x}, value={:#x}", address, value);
            if (address >= 0xe00) return false;
            upload_state.FlushPartial();
            CallMethod(system, address, value, true);
            return true;
        };
        const auto result = [&] {
#ifdef ARCHITECTURE_x86_64
            if (TuringMacroJitEnabled()) {
                if (!native_macro->native_jit) {
                    native_macro->native_jit = std::make_shared<TuringMacroJit>();
                }
                if (native_macro->native_jit->Prepare(native_macro->native_code,
                                                      native_macro->native_code_generation)) {
                    return native_macro->native_jit->Execute(native_macro_positions[entry],
                                                             native_parameters,
                                                             native_interpreter.dram, read, emit);
                }
            }
#endif
            return native_interpreter.ExecuteDecoded(native_macro->native_decoded_code,
                                                     native_macro_positions[entry], native_parameters,
                                                     read, emit);
        }();
        upload_state.FlushPartial();
        if (!result.success) {
            native_macro->native_execution_failed = true;
            LOG_ERROR(HW_GPU, "Native MME failed: compute start={:#x}, pc={:#x}, consumed={}/{}, error={}, parameters={:08x}",
                native_macro_positions[entry], result.pc, result.consumed, native_parameters.size(), result.error,
                fmt::join(native_parameters, ","));
        }
        native_parameters.clear();
        return true;
    }
    native_registers[method] = argument;
    if (method == 0x107) {
        // C3-E2: the targets the front bound for this write (never kept past it, whatever it does).
        const InlineQmdTargets bound_targets = std::exchange(next_inline_qmd_targets, InlineQmdTargets{});
        const GPUVAddr address = ((GPUVAddr{native_registers[0xc6]} << 32) |
            native_registers[0xc7]) << 8;
        const u32 control = native_registers[0xa7];
        if (!memory_manager.IsFullyMappedRange(address, 256)) {
            native_macro->native_execution_failed = true;
            LOG_ERROR(HW_GPU, "Unmapped native inline QMD destination");
            return true;
        }
        rasterizer->AccelerateInlineToMemory(address, 256,
            std::span<const u8>{reinterpret_cast<const u8*>(native_registers.data() + 0xc8), 256});
        if ((control & (1U << 24)) || !(native_registers[0xcc] & (1U << 12))) {
            const u32 previous = native_registers[0xad];
            native_registers[0xad] = static_cast<u32>(address >> 8);
            inline_release_targets = bound_targets;
            ProcessNativeMethod(system, 0xb0, 3, true);
            inline_release_targets = {};
            native_registers[0xad] = previous;
        }
        return true;
    }
    if (front_macros && method >= 0x45 && method <= 0x48) {
        return true; // Loaded and bound by the split GPU thread's front (FrontApply).
    }
    switch (method) {
    case 0x45: native_macro->ClearCode(argument); return true;
    case 0x46: native_macro->AddCode(0, argument); return true;
    case 0x47: native_bind_pointer = argument; return true;
    case 0x48:
        if (native_bind_pointer < native_macro_positions.size()) native_macro_positions[native_bind_pointer++] = argument;
        else LOG_ERROR(HW_GPU, "Native compute macro bind out of bounds");
        return true;
    case 0xae: case 0xaf: case 0xb0: {
        const GPUVAddr qmd_address = GPUVAddr{native_registers[0xad]} << 8;
        auto& scheduler = native_context
            ? native_context->GetQmdScheduler(memory_manager.GetID()) : native_qmd;
        if (method == 0xae || (method == 0xaf && !(argument & 2)) ||
            (method == 0xb0 && ((argument & 15) == 0 || (argument & 15) == 1))) return true;
        const auto error = scheduler.Signal(qmd_address, argument,
            [&](u64 address, NativeQmdScheduler::Descriptor& descriptor) {
                if (!memory_manager.IsFullyMappedRange(address, sizeof(descriptor))) return false;
                // QMD fields can be patched by earlier GPU writes. Fetch the
                // descriptor through the cache-coherent path before scheduling.
                memory_manager.ReadBlock(address, descriptor.data(), sizeof(descriptor));
                return true;
            },
            [&](u64 address, u32 payload, u32 flags) {
                if (!memory_manager.IsFullyMappedRange(address, sizeof(payload))) return false;
                namespace AA = Tegra::Engines::AcquireAnswer;
                // C3-E2 / C3-B2: a release the front noted is bound to the device word it translated, so a remap
                // before the back runs it cannot send it to another page than the word a note names.
                AA::ReleaseTarget target{};
                for (u32 slot = 0; slot < inline_release_targets.count; ++slot) {
                    if (inline_release_targets.gpu_address[slot] == address) {
                        target = {inline_release_targets.device[slot], true};
                        break;
                    }
                }
                if (flags & (1U << 26)) {
                    VideoCommon::BackStats::NoteRelease(address, VideoCommon::BackStats::ReleaseQmdAdd);
                    const AA::PublishScope publish{AA::Producer::QmdAdd}; // docs/draw-path-plan.md 27, the QMD feed
                    auto add_release = [this, address, payload, target] {
                        if (target.bound) {
                            VideoCommon::RenderPages::NoteStreamWrite(&memory_manager, address, sizeof(u32));
                            const u32 bound_value = memory_manager.AddU32AtDevice(target.device, payload);
                            AA::PublishLanded(target.device, bound_value);
                            return;
                        }
                        // The generation around both translations (the write's and ours): the word published is the
                        // word written, or nothing is published (a remap in between).
                        const u64 generation = memory_manager.CommandMapGeneration();
                        const u32 value = memory_manager.Read<u32>(address) + payload;
                        memory_manager.Write<u32>(address, value);
                        if (AA::publishing.active) [[unlikely]] {
                            const auto device = memory_manager.GpuToCpuAddress(address);
                            if (device && VideoCommon::MapGeneration::Stable(generation) &&
                                memory_manager.CommandMapGeneration() == generation) {
                                AA::PublishLanded(*device, value);
                            }
                        }
                    };
                    // SL-2 (release_landing=fenced): behind a fence of its own, landing on the fence thread with the
                    // publication scope of this entry (see QueryCacheBase::CounterReportAt).
                    static const bool release_landing_fenced = Core::Policy::Session().release_landing_fenced;
                    if (release_landing_fenced) {
                        rasterizer->SignalFenceBehind([add_release, scope = AA::publishing] {
                            const auto saved = AA::publishing;
                            AA::publishing = scope;
                            add_release();
                            AA::publishing = saved;
                        });
                    } else {
                        rasterizer->SignalFenceCoalesced(std::move(add_release));
                    }
                } else {
                    VideoCommon::BackStats::NoteRelease(address, VideoCommon::BackStats::ReleaseQmd);
                    const AA::PublishScope publish{AA::Producer::Qmd};
                    AA::Publish(
                        target,
                        [&](u64 device) {
                            return rasterizer->QueryAtDevice(device, VideoCommon::QueryType::Payload,
                                                             VideoCommon::QueryPropertiesFlags::IsAFence, payload, 0);
                        },
                        [&] {
                            rasterizer->Query(address, VideoCommon::QueryType::Payload,
                                              VideoCommon::QueryPropertiesFlags::IsAFence, payload, 0);
                        });
                }
                return true;
            }, [&](const auto& descriptor) { return DispatchNativeCompute(descriptor); });
        if (error.empty()) {
            LOG_DEBUG(HW_GPU, "Native QMD control action={:#x}, QMD={:#x}", argument, qmd_address);
            return true;
        }
        native_macro->native_execution_failed = true;
        // Rate-limited: the first 32, then every 1024th with the running total.
        const auto rate_limited = [&](std::atomic<u64>& total, const char* what) {
            const u64 count = ++total;
            if (count <= 32 || count % 1024 == 0) {
                LOG_ERROR(HW_GPU, "Native QMD failed: {} ({} so far: {})", error, what, count);
            }
        };
        if (error == "native shader dispatch skipped") {
            static std::atomic<u64> skipped_dispatches{};
            rate_limited(skipped_dispatches, "dispatches skipped");
            // The dispatch already completed and released its semaphores. The QMD and macro dumps
            // below write several files per call, which dominates the frame time when a shader is
            // rejected on every dispatch.
            return true;
        }
        if (error == "QMD history limit") {
            // A new QMD address with the scheduler's identity map full: refused before any read, state or
            // release (native_qmd.h). Logged with the same limit and without the per-call dumps.
            static std::atomic<u64> refused_qmds{};
            rate_limited(refused_qmds, "QMDs refused");
            return true;
        }
        LOG_ERROR(HW_GPU, "Native QMD failed: {}", error);
        std::array<u32, 128> qmd{};
        if (memory_manager.IsFullyMappedRange(qmd_address, sizeof(qmd))) {
            memory_manager.ReadBlockUnsafe(qmd_address, qmd.data(), sizeof(qmd));
        }
        LOG_ERROR(HW_GPU, "Native compute dispatch unsupported: method={:#x}, value={:#x}, QMD={:#x}, words={:08x}", method, argument,
                  qmd_address, fmt::join(qmd, ","));
        return true;
    }
    default:
        // The inline upload register block is shared with the older class.
        if (method < Regs::NUM_REGS) regs.reg_array[method] = argument;
        return method != KEPLER_COMPUTE_REG_INDEX(exec_upload) && method != KEPLER_COMPUTE_REG_INDEX(data_upload);
    }
}

void KeplerCompute::CallMethod(Core::System& system, u32 method, u32 method_argument, bool is_last_call) {
    if (native_mode && ProcessNativeMethod(system, method, method_argument, is_last_call)) return;
    if (method >= Regs::NUM_REGS) {
        LOG_ERROR(HW_GPU, "Compute register out of range: {:#x}", method);
        return;
    }

    regs.reg_array[method] = method_argument;

    switch (method) {
    case KEPLER_COMPUTE_REG_INDEX(exec_upload): {
        UploadInfo info{.upload_address = upload_address,
                        .exec_address = upload_state.ExecTargetAddress(),
                        .copy_size = upload_state.GetUploadSize(),
                        .was_dirty = upload_dirty};
        uploads.push_back(info);
        upload_state.ProcessExec(regs.exec_upload.linear != 0);
        break;
    }
    case KEPLER_COMPUTE_REG_INDEX(data_upload): {
        upload_address = current_dma_segment;
        upload_dirty = current_dirty;
        current_dirty = false;
        upload_state.ProcessData(method_argument, is_last_call);
        break;
    }
    case KEPLER_COMPUTE_REG_INDEX(launch): {
        const GPUVAddr launch_desc_loc = regs.launch_desc_loc.Address();

        for (auto& data : uploads) {
            const GPUVAddr offset = data.exec_address - launch_desc_loc;
            if (offset / sizeof(u32) == LAUNCH_REG_INDEX(grid_dim_x)) {
                const bool source_dirty = memory_manager.IsMemoryDirty(data.upload_address, data.copy_size);
                if (data.was_dirty || source_dirty) {
                    indirect_compute = {data.upload_address};
                }
            }
        }
        uploads.clear();
        ProcessLaunch();
        indirect_compute = std::nullopt;
        break;
    }
    default:
        break;
    }
}

void KeplerCompute::CallMultiMethod(Core::System& system, u32 method, const u32* base_start, u32 amount, u32 methods_pending) {
    if (native_mode) {
        for (u32 i = 0; i < amount; ++i) CallMethod(system, method, base_start[i], methods_pending - i <= 1);
        return;
    }
    switch (method) {
    case KEPLER_COMPUTE_REG_INDEX(data_upload):
        upload_address = current_dma_segment;
        upload_dirty = current_dirty;
        current_dirty = false;
        upload_state.ProcessData(base_start, amount);
        return;
    default:
        for (u32 i = 0; i < amount; i++) {
            CallMethod(system, method, base_start[i], methods_pending - i <= 1);
        }
        break;
    }
}

bool KeplerCompute::DispatchNativeCompute(const NativeQmdScheduler::Descriptor& qmd) {
    launch_description = {};
    launch_description.grid_dim_x.Assign(qmd[12]);
    launch_description.grid_dim_y.Assign(qmd[13] & 0xffff);
    launch_description.grid_dim_z.Assign(qmd[14] & 0xffff);
    launch_description.shared_alloc.Assign(qmd[17] & 0x3ffff);
    launch_description.block_dim_x.Assign(qmd[18] >> 16);
    launch_description.block_dim_y.Assign(qmd[19] & 0xffff);
    launch_description.block_dim_z.Assign(qmd[19] >> 16);
    launch_description.const_buffer_enable_mask.Assign(qmd[20] & 0xff);
    launch_description.local_pos_alloc.Assign(qmd[23] & 0xffffff);
    launch_description.local_crs_alloc.Assign(qmd[50] & 0xffffff);
    regs.code_loc.address_low = qmd[48];
    regs.code_loc.address_high = qmd[49] & 0x1ffff;
    for (u32 slot = 0; slot < NumConstBuffers; ++slot) {
        const u32 high = qmd[33 + slot * 2];
        if (high & 0x1ff00) {
            LOG_ERROR(HW_GPU, "Native compute constant address exceeds supported GPU width");
            return false;
        }
        auto& buffer = launch_description.const_buffer_config[slot];
        buffer.address_low = qmd[32 + slot * 2];
        buffer.address_high.Assign(high & 0xff);
        buffer.size.Assign(((high >> 19) & 0x1fff) << 4);
    }
    if (!launch_description.block_dim_x || !launch_description.block_dim_y || !launch_description.block_dim_z)
        return false;
    try {
        rasterizer->DispatchCompute();
    } catch (const Shader::Exception& error) {
        // Rate-limited: the first 32, then every 1024th with the running total.
        static std::atomic<u64> rejected_compute{};
        const u64 count = ++rejected_compute;
        if (count <= 32 || count % 1024 == 0) {
            LOG_CRITICAL(HW_GPU, "Native compute shader rejected: {} (compute rejections so far: {})", error.what(), count);
        }
        return false;
    }
    return true;
}

void KeplerCompute::ProcessLaunch() {
    const GPUVAddr launch_desc_loc = regs.launch_desc_loc.Address();
    memory_manager.ReadBlockUnsafe(launch_desc_loc, &launch_description,
                                   LaunchParams::NUM_LAUNCH_PARAMETERS * sizeof(u32));
    rasterizer->DispatchCompute();
}

Texture::TICEntry KeplerCompute::GetTICEntry(u32 tic_index) const {
    const GPUVAddr tic_address_gpu{regs.tic.Address() + tic_index * sizeof(Texture::TICEntry)};

    Texture::TICEntry tic_entry;
    memory_manager.ReadBlockUnsafe(tic_address_gpu, &tic_entry, sizeof(Texture::TICEntry));
    return tic_entry;
}

Texture::TSCEntry KeplerCompute::GetTSCEntry(u32 tsc_index) const {
    const GPUVAddr tsc_address_gpu{regs.tsc.Address() + tsc_index * sizeof(Texture::TSCEntry)};

    Texture::TSCEntry tsc_entry;
    memory_manager.ReadBlockUnsafe(tsc_address_gpu, &tsc_entry, sizeof(Texture::TSCEntry));
    return tsc_entry;
}

KeplerCompute::FrontState& KeplerCompute::Front(VideoCommon::GpuSplit& split) {
    if (!front) [[unlikely]] {
        // Copy the back's state and take the macros over while it is idle.
        split.Drain(VideoCommon::BackStats::DrainFrontCompute);
        front = std::make_unique<FrontState>();
        front->registers = native_registers;
        front->executing_macro = native_executing_macro;
        front->parameters = std::move(native_parameters);
        native_parameters.clear();
        native_executing_macro.reset();
        front->compute_uploaded = native_compute_uploaded;
        front->bind_pointer = native_bind_pointer;
        front->macro = native_macro;
        front_macros = true;
        split.OnStop([this] { LeaveFront(); });
    }
    return *front;
}

void KeplerCompute::FrontModeChanged(bool context_changed) {
    // SetNativeMacroMode on the front (a subchannel bind, after the back drained). Whether the
    // compute macros were uploaded is the front's to track (the back skips those methods): it
    // only starts over with another context, as SetNativeMacroMode does.
    if (context_changed) {
        front->compute_uploaded = false;
    }
    front->macro = native_macro;
}

void KeplerCompute::LeaveFront() {
    if (!front) {
        return;
    }
    // The back thread is gone: the engine runs its macros itself again.
    native_executing_macro = front->executing_macro;
    native_parameters = std::move(front->parameters);
    native_compute_uploaded = front->compute_uploaded;
    native_bind_pointer = front->bind_pointer;
    native_macro = &FrontMacroEngine(*front);
    native_macro_positions = FrontMacroPositions(*front);
    front.reset();
    front_macros = false;
}

void KeplerCompute::FrontApply(FrontState& fs, u32 method, u32 argument) {
    // As ProcessNativeMethod does with the macro code and bindings.
    if (method == 0x45 || method == 0x47) {
        fs.compute_uploaded = true;
    }
    fs.registers[method] = argument;
    if ((method == 0xb0 && ((argument & 15) == 12 || (argument & 15) == 7)) ||
        (method == 0xaf && (argument & 2) && (argument & 15) == 7)) {
        // C3-E2: a PCAS dependency count change (ProcessNativeMethod runs 0xaf with bit 1 and 0xb0 alike); for a QMD not
        // loaded it is kept as a deferred dependency.
        fs.deferred_dep_addresses.insert(GPUVAddr{fs.registers[0xad]} << 8);
    }
    switch (method) {
    case 0x45:
        FrontMacroEngine(fs).ClearCode(argument);
        break;
    case 0x46:
        FrontMacroEngine(fs).AddCode(0, argument);
        break;
    case 0x47:
        fs.bind_pointer = argument;
        break;
    case 0x48: {
        const auto positions = FrontMacroPositions(fs);
        if (fs.bind_pointer < positions.size()) {
            positions[fs.bind_pointer++] = argument;
        } else {
            LOG_ERROR(HW_GPU, "Native compute macro bind out of bounds");
        }
        break;
    }
    default:
        break;
    }
}

MacroEngine& KeplerCompute::FrontMacroEngine(FrontState& fs) {
    if (native_context) {
        return fs.compute_uploaded ? native_context->compute_engine : native_context->engine;
    }
    return *fs.macro;
}

std::span<u32> KeplerCompute::FrontMacroPositions(FrontState& fs) {
    if (native_context) {
        return fs.compute_uploaded ? std::span<u32>{native_context->compute_positions}
                                   : std::span<u32>{native_context->positions};
    }
    return native_macro_positions;
}

void KeplerCompute::FrontCallMethod(Core::System& system, VideoCommon::GpuSplit& split,
                                    u32 method, u32 argument, bool is_last_call,
                                    const GPUVAddr* segment) {
    auto& fs = Front(split);
    if (method >= fs.registers.size()) {
        split.Method(this, method, argument, is_last_call, segment);
        return;
    }
    if (method >= 0xe00) {
        if (!fs.executing_macro) {
            if (method & 1) {
                LOG_ERROR(HW_GPU, "Native compute macro starts on argument method");
                return;
            }
            fs.executing_macro = method;
        }
        fs.parameters.push_back(argument);
        if (is_last_call) {
            FrontRunMacro(system, split, fs);
        }
        return;
    }
    FrontApply(fs, method, argument);
    if (method == 0x107) {
        const InlineQmdPlan plan = FrontPrepareInlineQmd(split, fs);
        split.Method(this, method, argument, is_last_call, segment);
        FrontCommitInlineQmd(split, plan);
        return;
    }
    split.Method(this, method, argument, is_last_call, segment);
}

void KeplerCompute::FrontCallMultiMethod(Core::System& system, VideoCommon::GpuSplit& split,
                                         u32 method, const u32* base_start, u32 amount,
                                         u32 methods_pending, const GPUVAddr* segment) {
    auto& fs = Front(split);
    if (method >= 0xe00 && method < fs.registers.size()) {
        for (u32 i = 0; i < amount; ++i) {
            FrontCallMethod(system, split, method, base_start[i], methods_pending - i <= 1, segment);
        }
        return;
    }
    if (method == 0x107 && split.ReleaseNotes() != nullptr) {
        // C3-E2: each word may launch an inline QMD whose releases the front notes, one entry per word.
        for (u32 i = 0; i < amount; ++i) {
            FrontCallMethod(system, split, method, base_start[i], methods_pending - i <= 1, segment);
        }
        return;
    }
    if (method < fs.registers.size()) {
        for (u32 i = 0; i < amount; ++i) {
            FrontApply(fs, method, base_start[i]);
        }
    }
    split.MultiMethod(this, method, base_start, amount, methods_pending, segment);
}

KeplerCompute::InlineQmdPlan KeplerCompute::FrontPrepareInlineQmd(VideoCommon::GpuSplit& split, FrontState& fs) {
    InlineQmdPlan plan;
    if (split.ReleaseNotes() == nullptr) {
        return plan;
    }
    // The condition the back launches the QMD by (ProcessNativeMethod, method 0x107): otherwise nothing is released.
    if (!((fs.registers[0xa7] & (1U << 24)) || !(fs.registers[0xcc] & (1U << 12)))) {
        return plan;
    }
    // The back signals the address as a 32-bit page number shifted by 8: a higher one is not the one the registers say.
    if (fs.registers[0xc6] != 0) {
        return plan;
    }
    const GPUVAddr qmd_address = GPUVAddr{fs.registers[0xc7]} << 8;
    const std::span<const u32, 64> words{fs.registers.data() + 0xc8, 64};
    // The 64 words are this engine's own registers: no guest memory is read (C3-B1).
    const auto releases = ExtractInlineQmdReleases(words);
    if (!releases.eligible) {
        // A dependent QMD chained from here may decrement the dependencies of another word the front cannot follow: an
        // inline QMD written at that address later is not noted.
        if ((words[16] & 1) != 0) {
            fs.deferred_dep_addresses.insert(GPUVAddr{words[15]} << 8);
        }
        return plan;
    }
    auto& memory = memory_manager;
    const u64 before = memory.CommandMapGeneration();
    // The scheduler reads the whole 256-byte descriptor from memory; the back refuses an unmapped one before it loads it
    // or releases anything.
    if (!memory.IsFullyMappedRange(qmd_address, 256)) {
        return plan;
    }
    // Dependencies deferred by PCAS the scheduler adds to this QMD's own when it loads it (action 3): the back takes them
    // over now, so the entry is gone after this write; this one's releases wait for them, so they are not noted.
    const bool inherits_deferred = fs.deferred_dep_addresses.erase(qmd_address) != 0;
    if (releases.count == 0 || inherits_deferred) {
        return plan;
    }
    InlineQmdPlan found;
    for (std::size_t i = 0; i < releases.count; ++i) {
        const auto& slot = releases.slots[i];
        const auto device = (slot.destination & 3) == 0 ? memory.GpuToCpuAddress(slot.destination) : std::nullopt;
        // An unaligned word, one that does not translate, the syncpoint shim (read from the syncpoint manager) or one the
        // buffer cache may hold newer: no note for this QMD; an acquire there drains as before.
        if (!device || memory.OverlapsSyncpointShim(slot.destination, sizeof(u32)) ||
            VideoCommon::SessionGpuWrittenPages().Test(*device)) {
            return plan;
        }
        found.targets.gpu_address[i] = slot.destination;
        found.targets.device[i] = *device;
        found.payload[i] = slot.payload;
        found.is_add[i] = slot.is_add;
    }
    found.targets.count = static_cast<u32>(releases.count);
    // C3-B3: the generation again after the lookups; a change in progress or since `before` drops the whole QMD.
    std::atomic_thread_fence(std::memory_order_acquire);
    const u64 after = memory.CommandMapGeneration();
    if (!VideoCommon::MapGeneration::Stable(before) || after != before) {
        return plan;
    }
    found.space = memory.GetID();
    found.generation = before;
    found.active = true;
    // The back binds the releases to these device words when it runs the write; sent right before it, in order.
    const InlineQmdTargets targets = found.targets;
    split.DeferClassified([this, targets] { next_inline_qmd_targets = targets; });
    return found;
}

void KeplerCompute::FrontCommitInlineQmd(VideoCommon::GpuSplit& split, const InlineQmdPlan& plan) {
    if (!plan.active) {
        return;
    }
    const AcquireAnswer::Translation translation{plan.space, plan.generation};
    for (u32 i = 0; i < plan.targets.count; ++i) {
        if (plan.is_add[i]) {
            split.NoteReleaseAdd(plan.targets.device[i], plan.payload[i], translation);
        } else {
            split.NoteRelease(plan.targets.device[i], plan.payload[i], sizeof(u32), translation);
        }
    }
}

void KeplerCompute::FrontRunMacro(Core::System& system, VideoCommon::GpuSplit& split,
                                  FrontState& fs) {
    const auto positions = FrontMacroPositions(fs);
    const u32 start = positions[((*fs.executing_macro - 0xe00) / 2) % positions.size()];
    fs.executing_macro.reset();
    auto& macro = FrontMacroEngine(fs);
    // An inline upload the pushbuffer left unfinished is flushed before the macro's writes and
    // after them, as ProcessNativeMethod's emits do.
    // MD (draw-path-plan 14.3): FlushPartial writes the end of an inline upload to a range the front does not follow.
    split.DeferUnranged([this] { upload_state.FlushPartial(); });
    const auto read = [&fs](u32 address) {
        return address < fs.registers.size() ? fs.registers[address] : 0U;
    };
    const auto emit = [&](u32 address, u32 value) {
        if (address >= 0xe00) {
            return false;
        }
        FrontApply(fs, address, value);
        if (address == 0x107) {
            const InlineQmdPlan plan = FrontPrepareInlineQmd(split, fs);
            split.MacroWrite(this, address, value);
            FrontCommitInlineQmd(split, plan);
            return true;
        }
        split.MacroWrite(this, address, value);
        return true;
    };
    const auto result = [&] {
#ifdef ARCHITECTURE_x86_64
        if (!macro.native_jit) {
            macro.native_jit = std::make_shared<TuringMacroJit>();
        }
        if (macro.native_jit->Prepare(macro.native_code, macro.native_code_generation)) {
            return macro.native_jit->Execute(start, fs.parameters, native_interpreter.dram, read,
                                             emit);
        }
#endif
        return native_interpreter.ExecuteDecoded(macro.native_decoded_code, start, fs.parameters,
                                                 read, emit);
    }();
    split.DeferUnranged([this] {
        upload_state.FlushPartial();
        // A failure the macro's writes caused lasts until it ends, as on one thread.
        VideoCommon::GpuSplit::ClearNativeFailures(this);
    });
    if (!result.success) {
        // On one thread the failure flag only matters to the method's own draws (none here):
        // DmaPusher clears it right after.
        LOG_ERROR(HW_GPU, "Native MME (split front) failed: compute start={:#x}, pc={:#x}, consumed={}/{}, error={}",
                  start, result.pc, result.consumed, fs.parameters.size(), result.error);
    }
    fs.parameters.clear();
}

} // namespace Tegra::Engines

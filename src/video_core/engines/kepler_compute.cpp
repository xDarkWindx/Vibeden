// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <bitset>
#include <cstdlib>
#include <cstring>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include "common/assert.h"
#include "common/logging.h"
#include "shader_recompiler/exception.h"
#include "core/core.h"
#include "core/policy_registry.h"
#include "video_core/buffer_cache/guest_write_notice.h"
#include "video_core/engines/acquire_answer.h"
#include "video_core/engines/front_release_notes.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/engines/list_indirect_engine.h"
#include "video_core/front_qmd.h"
#include "video_core/map_generation.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/back_thread_stats.h"
#include "video_core/gpu_split.h"
#include "video_core/gpu_written_list_indirect_front.h"
#include "video_core/gpu_written_pages.h"
#include "video_core/memory_manager.h"
#include "video_core/native_qmd.h"
#include "video_core/qmd_read.h"
#include "video_core/render_pages.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/textures/decoders.h"
#ifdef ARCHITECTURE_x86_64
#include "video_core/macro_turing_jit.h"
#endif

namespace Tegra::Engines {

// SL-4 (front_release_notes=all): per-engine handle to the shared front QMD view of the back table this engine signals
// (front_qmd.h), plus per-engine compute inline upload tracking. Created at the first entry the front notes.
struct KeplerCompute::FrontQmd {
    VideoCommon::FrontQmdView* view{};
    u64* seen_signals{};
    const NativeMacroContext* cached_ctx{};
    u64 cached_as_id{~u64{0}};
    const NativeQmdScheduler* cached_back{};
    u64 table_id{};
    u64 split_starts{};
    std::optional<std::pair<u64, u64>> upload_range;
    GPUVAddr upload_gpu_addr{};
    u64 upload_device_addr{};
    u64 upload_size{};
    u64 upload_offset{};
    bool upload_contiguous{};
    bool upload_patched{};
    bool upload_pending{}; ///< a data word was sent the back may hold for a partial flush (FrontNoteFlush)
};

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
    std::unique_ptr<FrontQmd> qmd; ///< SL-4, front_release_notes=all only
};

namespace {

namespace LI = VideoCommon::ListIndirect;

/// docs/critical-path-study.md 8.6, SL-5: gpu_written_lists=indirect, read once. Off, the back never looks for
/// placeholders in a grid and the front never holds any.
bool ListIndirectOn() {
    static const bool on = Core::Policy::Session().gpu_written_lists_indirect;
    return on;
}

// SL-5: the slot helpers the 3D engine's front shares (list_indirect_engine.h).
using VideoCommon::ListIndirect::EngineSide::ReleaseSlot;
using VideoCommon::ListIndirect::EngineSide::ReadSlots;

void ReleaseListSlot(VideoCommon::GpuSplit& split, VideoCore::RasterizerInterface* rasterizer, u32 slot) {
    ReleaseSlot(split, rasterizer, slot);
}

void ReadListSlots(VideoCommon::GpuSplit& split, VideoCore::RasterizerInterface* rasterizer,
                   std::span<const u32> slots, std::span<u32> words) {
    ReadSlots(split, rasterizer, slots, words);
}

void NoteListReadBack(LI::ReadBack reason) {
    VideoCommon::ListIndirect::EngineSide::NoteReadBack(reason);
}

/// A compute macro call as LI::ComputeFront sees it (its Context).
template <typename EmitFunc>
struct ListCallContext {
    std::span<const LI::MacroInstruction> code;
    u64 generation;
    u32 start;
    std::vector<u32>& params;
    std::span<u32> data_ram;
    std::span<const u32> registers;
    LI::SlotTable& slot_table;
    VideoCommon::GpuSplit& split;
    VideoCore::RasterizerInterface* rasterizer;
    EngineInterface* engine;
    std::array<u32, 0x1000>& front_registers;
    std::array<u32, 0x1000>& engine_registers; ///< Written directly once the split stopped
    const EmitFunc& emit;

    void Emit(u32 method, u32 value) const {
        emit(method, value);
    }
    void Release(u32 slot) const {
        ReleaseListSlot(split, rasterizer, slot);
    }
    void ReadSlots(std::span<const u32> read, std::span<u32> words) const {
        ReadListSlots(split, rasterizer, read, words);
    }
    void SetRegister(u32 method, u32 value) const {
        front_registers[method] = value;
        if (method == LI::UploadData) {
            return; // The upload's data port: only macros read it back, from the front's copy
        }
        // A grid word (LI::Places): a plain register store on the back.
        if (split.Active()) {
            split.MacroWrite(engine, method, value);
        } else {
            engine_registers[method] = value;
        }
    }
    void SendOwed(u32 placeholder) const {
        // Right after the data word's write in the ring: the back flushed the word already (DefersPartialFlush).
        static_cast<KeplerCompute*>(engine)->FrontSendOwed(split, placeholder);
    }
};

} // Anonymous namespace

KeplerCompute::KeplerCompute(MemoryManager& memory_manager_)
    : EngineInterface{EngineTypes::KeplerCompute}
    , memory_manager{memory_manager_}
    , upload_state{memory_manager, regs.upload}
{
    execution_mask.reset();
    execution_mask[KEPLER_COMPUTE_REG_INDEX(exec_upload)] = true;
    execution_mask[KEPLER_COMPUTE_REG_INDEX(data_upload)] = true;
    inline_run_method = KEPLER_COMPUTE_REG_INDEX(data_upload);
    execution_mask[KEPLER_COMPUTE_REG_INDEX(launch)] = true;
    // QR-1: said once per process.
    static std::atomic<bool> qmd_read_said{false};
    if (!qmd_read_said.exchange(true)) {
        LOG_INFO(HW_GPU,
                 "[QmdRead] the QMD an inline launch (0x107) has just written is served from the engine's registers "
                 "(exact: nothing runs on the back between the write and the read); every other QMD read flushes as "
                 "before (QR-1)");
    }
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

void KeplerCompute::CallMacroRun(Core::System& system, u32 method, const u32* words, u32 count) {
    if (method != KEPLER_COMPUTE_REG_INDEX(data_upload) || count == 0) {
        EngineInterface::CallMacroRun(system, method, words, count);
        return;
    }
    if (native_mode) {
        native_registers[method] = words[count - 1];
    }
    regs.reg_array[method] = words[count - 1];
    upload_address = current_dma_segment;
    upload_dirty = current_dirty;
    current_dirty = false;
    upload_state.ProcessDataRun(words, count);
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
        // SL-4: the front's prediction for the launch below (the 0xb0 it runs takes it); dropped without a launch.
        std::optional<QmdSignalTargets> launch_targets;
        if (next_signal_targets.sent) [[unlikely]] {
            launch_targets.emplace(std::exchange(next_signal_targets, QmdSignalTargets{}));
        }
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
        if (ListIndirectOn()) [[unlikely]] {
            // SL-5: the QMD in memory holds the slot its grid's placeholders name until another is written there.
            if (LI::SlotTable* const table = rasterizer->ListSlots()) {
                table->NoteQmdGrid(address, native_registers[LI::InlineQmdGridFirst],
                                   native_registers[LI::InlineQmdGridFirst + 1], native_registers[LI::InlineQmdGridLast]);
            }
        }
        if ((control & (1U << 24)) || !(native_registers[0xcc] & (1U << 12))) {
            const u32 previous = native_registers[0xad];
            native_registers[0xad] = static_cast<u32>(address >> 8);
            inline_release_targets = bound_targets;
            if (launch_targets) [[unlikely]] {
                next_signal_targets = *launch_targets; // taken by the 0xb0 below, first thing
            }
            // QR-1: the QMD at `address` is the registers' copy for the length of this launch only, whatever the launch
            // does (the guard clears it on every way out).
            struct InlineQmdScope {
                std::optional<u64>& slot;
                InlineQmdScope(std::optional<u64>& slot_, u64 address_) : slot{slot_} {
                    slot = address_;
                }
                ~InlineQmdScope() {
                    slot.reset();
                }
            } const inline_scope{inline_qmd_address, address};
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
        // SL-4: what the front predicted for this signal (never kept past it, whatever it does).
        std::optional<QmdSignalTargets> signal_targets;
        if (next_signal_targets.sent) [[unlikely]] {
            signal_targets.emplace(std::exchange(next_signal_targets, QmdSignalTargets{}));
        }
        u32 release_index = 0;
        const GPUVAddr qmd_address = GPUVAddr{native_registers[0xad]} << 8;
        NativeQmdScheduler* scheduler_ptr = &native_qmd;
        if (native_context) [[likely]] {
            const u64 as_id = memory_manager.GetID();
            if (cached_back_qmd == nullptr || cached_back_ctx != native_context ||
                cached_back_as_id != as_id) [[unlikely]] {
                cached_back_ctx = native_context;
                cached_back_as_id = as_id;
                cached_back_qmd = &native_context->GetQmdScheduler(as_id);
            }
            scheduler_ptr = cached_back_qmd;
        }
        auto& scheduler = *scheduler_ptr;
        if (method == 0xae || (method == 0xaf && !(argument & 2)) ||
            (method == 0xb0 && ((argument & 15) == 0 || (argument & 15) == 1))) return true;
        const auto error = scheduler.Signal(qmd_address, argument,
            [&](u64 address, NativeQmdScheduler::Descriptor& descriptor) {
                if (!memory_manager.IsFullyMappedRange(address, sizeof(descriptor))) return false;
                // QMD fields can be patched by earlier GPU writes. Fetch the
                // descriptor through the cache-coherent path before scheduling.
                // QR-1 (qmd_read=inline, always since E1-B; see video_core/qmd_read.h): the read of the QMD the 0x107 launch
                // running now has just written is served from the registers that wrote it (exact: nothing runs on the back
                // in between); every other read flushes.
                namespace QR = VideoCommon::QmdRead;
                const QR::Scope scope = inline_qmd_address && *inline_qmd_address == address ? QR::Scope::Inline
                                                                                              : QR::Scope::Other;
                QR::Fetch(
                    scope, descriptor, VideoCommon::BackStats::shared.qmd_read,
                    [&](QR::Descriptor& out) {
                        std::memcpy(out.data(), native_registers.data() + 0xc8, sizeof(out));
                    },
                    [&](QR::Descriptor& out) { memory_manager.ReadBlock(address, out.data(), sizeof(out)); });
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
                if (signal_targets) [[unlikely]] {
                    // SL-4: the front's prediction, release by release in the order the scheduling runs them. A release
                    // it did not predict is counted (an error: the front noted another value) and not bound.
                    const u32 i = release_index++;
                    if (i < signal_targets->count) {
                        if (signal_targets->gpu_address[i] == address && signal_targets->payload[i] == payload) {
                            if (signal_targets->bound[i]) {
                                target = {signal_targets->device[i], true};
                            }
                        } else if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
                            Tegra::Engines::FrontReleaseNotes::Count(
                                Tegra::Engines::FrontReleaseNotes::SessionCounters().qmd_mispredicted);
                        }
                    }
                }
                if (flags & (1U << 26)) {
                    VideoCommon::BackStats::NoteRelease(address, VideoCommon::BackStats::ReleaseQmdAdd);
                    const AA::PublishScope publish{AA::Producer::QmdAdd}; // docs/draw-path-plan.md 27, the QMD feed
                    auto add_release = [this, address, payload, target] {
                        if (target.bound) {
                            VideoCommon::RenderPages::NoteStreamWrite(&memory_manager, address, sizeof(u32));
                            const auto uniform_write = rasterizer->BeginExternalUniformWrite();
                            const u32 bound_value = memory_manager.AddU32AtDevice(target.device, payload);
                            rasterizer->NoteExternalUniformWrite(target.device, sizeof(u32));
                            AA::PublishLanded(target.device, bound_value);
                            return;
                        }
                        // F1-B2 (docs/critical-path-study.md 10.135): the guard comes BEFORE the read, as in the bound form
                        // above. An earlier write of the render to this page (a report with a fence that rode a packet)
                        // changes the base of the sum: guarded only at the write below, the sum would be made over the
                        // value from before the render was reached.
                        VideoCommon::RenderPages::NoteStreamWrite(&memory_manager, address, sizeof(u32));
                        // UB2-A (docs/critical-path-study.md 10.223): publish with the exact 1-arg GpuToCpuAddress
                        // so the word's page offset is preserved; fall back to a global uniform epoch if unmapped,
                        // non-contiguous across a page boundary, or remapped around the store.
                        const auto uniform_write = rasterizer->BeginExternalUniformWrite();
                        u32 value = 0;
                        VideoCommon::NoteUnboundWordWriteChecked(
                            memory_manager, address, sizeof(u32),
                            [&] {
                                value = memory_manager.Read<u32>(address) + payload;
                                memory_manager.Write<u32>(address, value);
                            },
                            [&](DAddr device) {
                                rasterizer->NoteExternalUniformWrite(device, sizeof(u32));
                                if (AA::publishing.active) [[unlikely]] {
                                    AA::PublishLanded(device, value);
                                }
                            },
                            [&] { rasterizer->NoteExternalUniformEpoch(); });
                    };
                    // In every release_landing mode it lands as the back runs it unless the fences are delayed (with
                    // fenced too: xDarkWindx/xLichx 1d471c6 front_qmd.h 589-592, FenceLanding(), runs a reduction's
                    // SignalFence operation at once below High; only fence-flagged reports wait for a fence of their own).
                    rasterizer->SignalFenceCoalesced(std::move(add_release));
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
        if (signal_targets && release_index != signal_targets->releases &&
            VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium))
            [[unlikely]] {
            Tegra::Engines::FrontReleaseNotes::Count(
                Tegra::Engines::FrontReleaseNotes::SessionCounters().qmd_mispredicted); // SL-4: another number
        }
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
        // Only the Kepler launch below reads and clears `uploads`; in native mode ProcessNativeMethod takes the launch
        // (0xaf) and the list grew for the whole session (one entry per upload, reallocated as it grew).
        if (!native_mode) {
            UploadInfo info{.upload_address = upload_address,
                            .exec_address = upload_state.ExecTargetAddress(),
                            .copy_size = upload_state.GetUploadSize(),
                            .was_dirty = upload_dirty};
            uploads.push_back(info);
        }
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
        if (method == KEPLER_COMPUTE_REG_INDEX(data_upload) && amount > 0) {
            native_registers[method] = base_start[amount - 1];
            regs.reg_array[method] = base_start[amount - 1];
            upload_address = current_dma_segment;
            upload_dirty = current_dirty;
            current_dirty = false;
            upload_state.ProcessDataRun(base_start, amount);
            return;
        }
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

bool KeplerCompute::DispatchNativeCompute(const NativeQmdScheduler::Descriptor& descriptor) {
    // SL-5: a grid of carried words (one slot's three placeholders in order) is dispatched from the slot on the host
    // GPU; placeholders mixed otherwise are read back here (the back waits for the host GPU; counted).
    const NativeQmdScheduler::Descriptor* source = &descriptor;
    NativeQmdScheduler::Descriptor resolved{};
    if (ListIndirectOn() && LI::AnyPlaceholder(descriptor[12], descriptor[13], descriptor[14]) &&
        rasterizer->ListSlots() != nullptr) [[unlikely]] {
        LI::SlotTable* const table = rasterizer->ListSlots();
        indirect_list_slot = LI::GridSlot(descriptor[12], descriptor[13], descriptor[14]);
        if (indirect_list_slot && !table->Held(*indirect_list_slot)) {
            // The grid names a slot nobody holds: its words may be another entry's. Never expected.
            static std::atomic<u32> logged{};
            if (logged.fetch_add(1, std::memory_order_relaxed) < 16) {
                LOG_ERROR(HW_GPU, "[ListIndirect] a QMD grid names slot {} that no hold keeps: its words are read back",
                          *indirect_list_slot);
            }
            indirect_list_slot.reset();
        }
        if (!indirect_list_slot) {
            resolved = descriptor;
            for (const u32 word : {12U, 13U, 14U}) {
                if (LI::IsPlaceholder(resolved[word])) {
                    const u32 slot = LI::PlaceholderSlot(resolved[word]);
                    std::array<u32, LI::SlotWords> words{};
                    rasterizer->ReadListSlots(std::span<const u32>{&slot, 1}, words);
                    resolved[word] = words[LI::PlaceholderWord(resolved[word])];
                }
            }
            NoteListReadBack(LI::ReadBack::Grid);
            // An empty grid dispatches nothing (NativeQmdScheduler::Signal does not call this for one).
            if (!(resolved[12] && (resolved[13] & 0xffff) && (resolved[14] & 0xffff))) {
                return true;
            }
            source = &resolved;
        }
    }
    const auto& qmd = *source;
    struct ResetListSlot {
        std::optional<u32>& slot;
        ~ResetListSlot() {
            slot.reset();
        }
    } reset_list_slot{indirect_list_slot};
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
        if (front->qmd) {
            front->qmd->view = nullptr; // SL-4: another context, rebind on next FrontQmdOf
            front->qmd->table_id = 0;
        }
    }
    front->macro = native_macro;
}

void KeplerCompute::LeaveFront() {
    if (!front) {
        return;
    }
    if (list_front && list_front->Busy()) [[unlikely]] {
        // SL-5: the engine runs its macros on the words themselves from now on: every carried word is read back.
        if (LI::SlotTable* const table = rasterizer->ListSlots()) {
            auto& macro = FrontMacroEngine(*front);
            const auto no_emit = [](u32, u32) {};
            ListCallContext<decltype(no_emit)> context{macro.native_decoded_code,
                                                       macro.native_code_generation,
                                                       0,
                                                       front->parameters,
                                                       native_interpreter.dram,
                                                       front->registers,
                                                       *table,
                                                       VideoCommon::GpuSplit::Get(),
                                                       rasterizer,
                                                       this,
                                                       front->registers,
                                                       native_registers,
                                                       no_emit};
            list_front->ConcretizeAll(context);
            NoteListReadBack(LI::ReadBack::Stop);
        }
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

namespace {

// SL-4: one FrontQmdView per back NativeQmdScheduler (keyed by its ABA-safe monotonic InstanceId), shared across all
// compute channels on the single GPUFront thread that target the same back table. Reset whenever split.Starts() moves.
struct SharedFrontQmd {
    VideoCommon::FrontQmdView view;
    u64 split_starts{};
    u64 seen_signals{};
};

std::unordered_map<u64, std::unique_ptr<SharedFrontQmd>>& SharedFrontQmds() {
    static std::unordered_map<u64, std::unique_ptr<SharedFrontQmd>> views;
    return views;
}

bool FrontQmdUploadPatchEnabled() {
    static const bool on = [] {
        const char* val = std::getenv("EDEN_QMD_UPLOAD_PATCH");
        const bool enabled = val == nullptr || val[0] != '0';
        LOG_INFO(HW_GPU,
                 "[FrontQmd] EDEN_QMD_UPLOAD_PATCH={} (patch queued inline QMD overlays from contiguous compute data_upload)",
                 enabled ? "on" : "off");
        return enabled;
    }();
    return on;
}

bool FrontQmdGapFixEnabled() {
    static const bool on = [] {
        const char* val = std::getenv("EDEN_QMD_VIEW_GAP_FIX");
        const bool enabled = val == nullptr || val[0] != '0';
        LOG_INFO(HW_GPU,
                 "[FrontQmd] EDEN_QMD_VIEW_GAP_FIX={} (external writer tracking + shared FrontQmdView per back scheduler)",
                 enabled ? "on" : "off");
        return enabled;
    }();
    return on;
}

// SL-4 (front_release_notes=all, docs/critical-path-study.md 8.6): how many QMD signals the compute engines' fronts sent
// to each back table, keyed by what names the table (the native context and the address space, or the engine with its
// scheduler of its own): a view whose count moved without it lost the table to another engine. Front thread only.
std::map<std::pair<const void*, u64>, u64>& FrontSignalCounts() {
    static std::map<std::pair<const void*, u64>, u64> counts;
    return counts;
}

// The line's names follow the view's results past Valued (front_release_notes.h QmdUnvaluedNames).
static_assert(static_cast<std::size_t>(VideoCommon::FrontQmdView::Result::Valued) == 0 &&
              static_cast<std::size_t>(VideoCommon::FrontQmdView::Result::Waited) == 1 &&
              static_cast<std::size_t>(VideoCommon::FrontQmdView::Result::Behind) == 2 &&
              static_cast<std::size_t>(VideoCommon::FrontQmdView::Result::Unreadable) == 3 &&
              static_cast<std::size_t>(VideoCommon::FrontQmdView::Result::ReleasedInto) == 4 &&
              static_cast<std::size_t>(VideoCommon::FrontQmdView::Result::Mappings) == 5 &&
              static_cast<std::size_t>(VideoCommon::FrontQmdView::Result::Shared) == 6);
static_assert(VideoCommon::FrontQmdView::ResultCount == FrontReleaseNotes::QmdUnvaluedNames.size() + 1 &&
              VideoCommon::FrontQmdView::ResultCount <= 8);

// The key of the back table an engine signals: its native context's table of the address space, or its own.
std::pair<const void*, u64> QmdTableKey(const void* context, u64 space, const void* engine) {
    return context != nullptr ? std::pair<const void*, u64>{context, space} : std::pair<const void*, u64>{engine, ~u64{0}};
}

// Whether a PCAS method signals the QMD scheduling, as ProcessNativeMethod filters them.
bool SignalsQmd(u32 method, u32 argument) {
    if (method == 0xaf) {
        return (argument & 2) != 0;
    }
    return method == 0xb0 && (argument & 15) != 0 && (argument & 15) != 1;
}

// What the front's QMD view reads (front_qmd.h Env): the engine's address space as the front sees it now.
struct FrontQmdEnv {
    const MemoryManager& memory;
    u64 consumed;
    bool lists_fed;

    [[nodiscard]] u64 Consumed() const {
        return consumed;
    }
    [[nodiscard]] bool Mapped(u64 address, u64 size) const {
        return memory.IsFullyMappedRange(address, size);
    }
    [[nodiscard]] std::optional<u64> Device(u64 address) const {
        const auto device = memory.GpuToCpuAddress(address);
        return device ? std::optional<u64>{static_cast<u64>(*device)} : std::nullopt;
    }
    [[nodiscard]] bool Readable(u64 device) const {
        // A QMD (256 bytes at a 256-byte boundary) lies in one 4 KiB page.
        return lists_fed && !VideoCommon::SessionGpuWrittenPages().Test(device);
    }
    void Read(u64 address, NativeQmdScheduler::Descriptor& descriptor) const {
        memory.ReadBlockUnsafe(address, descriptor.data(), sizeof(descriptor));
    }
};

// The device range a linear inline upload of the compute engine writes, from the front's registers after exec_upload
// (Upload::State::ProcessExec and ProcessData); none when the front cannot tell it (block linear, over 64 KiB, not mapped
// to one contiguous device range).
std::optional<std::pair<u64, u64>> UploadDeviceRange(const MemoryManager& memory, const u32* registers) {
    Upload::Registers upload;
    std::memcpy(&upload, registers + KEPLER_COMPUTE_REG_INDEX(upload), sizeof(upload));
    if ((registers[KEPLER_COMPUTE_REG_INDEX(exec_upload)] & 1) == 0) {
        return std::nullopt;
    }
    if (upload.line_count == 0 || upload.line_length_in == 0) {
        return std::pair<u64, u64>{0, 0};
    }
    const u64 size = u64{upload.line_count - 1} * upload.dest.pitch + upload.line_length_in;
    if (size > 64 * 1024) {
        return std::nullopt;
    }
    const GPUVAddr begin = upload.dest.Address();
    const auto first = memory.GpuToCpuAddress(begin);
    if (!first) {
        return std::nullopt;
    }
    constexpr u64 PageSize = 0x1000;
    for (GPUVAddr page = (begin & ~(PageSize - 1)) + PageSize; page < begin + size; page += PageSize) {
        const auto device = memory.GpuToCpuAddress(page);
        if (!device || *device != *first + (page - begin)) {
            return std::nullopt;
        }
    }
    return std::pair<u64, u64>{*first, *first + size};
}

} // Anonymous namespace

KeplerCompute::FrontQmd& KeplerCompute::FrontQmdOf(VideoCommon::GpuSplit& split, FrontState& fs) {
    if (!fs.qmd) [[unlikely]] {
        fs.qmd = std::make_unique<FrontQmd>();
    }
    FrontQmd& q = *fs.qmd;
    const NativeQmdScheduler* back_ptr = &native_qmd;
    if (native_context) [[likely]] {
        const u64 as_id = memory_manager.GetID();
        if (q.cached_back == nullptr || q.cached_ctx != native_context ||
            q.cached_as_id != as_id) [[unlikely]] {
            q.cached_ctx = native_context;
            q.cached_as_id = as_id;
            q.cached_back = &native_context->GetQmdScheduler(as_id);
        }
        back_ptr = q.cached_back;
    }
    const auto& back = *back_ptr;
    const u64 tid = back.InstanceId();
    const u64 starts = split.Starts();
    if (q.view == nullptr || q.table_id != tid || q.split_starts != starts) [[unlikely]] {
        auto& table_map = SharedFrontQmds();
        if (table_map.size() > 64) {
            std::erase_if(table_map, [starts](const auto& kv) { return kv.second->split_starts != starts; });
        }
        auto& entry = table_map[tid];
        if (!entry || entry->split_starts != starts) {
            entry = std::make_unique<SharedFrontQmd>();
            entry->split_starts = starts;
        }
        q.view = &entry->view;
        q.seen_signals = &entry->seen_signals;
        q.table_id = tid;
        q.split_starts = starts;
        q.upload_range.reset();
        q.upload_gpu_addr = 0;
        q.upload_device_addr = 0;
        q.upload_size = 0;
        q.upload_offset = 0;
        q.upload_contiguous = false;
        q.upload_patched = false;
        q.upload_pending = false;
    }
    // Retake the back's table once the back ran everything sent (it runs nothing then, and its writes are visible
    // after the acquire load of ConsumedNow): also how a table lost or behind comes back.
    if (!q.view->Current()) {
        const u64 sent = split.CommandCapturePosition();
        if (split.ConsumedNow() >= sent) {
            const u64 generation = memory_manager.CommandMapGeneration();
            if (VideoCommon::MapGeneration::Stable(generation)) {
                q.view->Retake(back, sent, generation, split.ExternalQmdRangeSeq());
                *q.seen_signals = FrontSignalCounts()[QmdTableKey(native_context, memory_manager.GetID(), this)];
                if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
                    FrontReleaseNotes::Count(FrontReleaseNotes::SessionCounters().qmd_retakes);
                }
            }
        }
    }
    return q;
}

void KeplerCompute::FrontSendOwed(VideoCommon::GpuSplit& split, u32 placeholder) {
    const auto land = [this, placeholder] { LandListWord(placeholder); };
    if (!split.AllReleaseNotes()) {
        split.DeferUnranged(land);
        return;
    }
    FrontQmd& q = FrontQmdOf(split, Front(split));
    auto& view = *q.view;
    if (FrontQmdGapFixEnabled()) {
        const auto ranges = split.ExternalQmdRanges();
        view.BeginEntryWithRanges(split.CommandCapturePosition(), split.LastExternalQmdWriterPos(),
                                  split.ExternalQmdRangeSeq(), ranges.data(), ranges.size(), split.ConsumedNow());
    } else {
        view.BeginEntry(split.CommandCapturePosition());
    }
    // LandListWord only overwrites the carried word inside the current upload range, never unrelated QMDs.
    split.DeferUnrangedNoQmd(land);
    const u64 pos = split.CommandCapturePosition();
    view.PlaceUploadRange(q.upload_range, pos);
    q.upload_patched = false;
    view.EndEntry(pos);
}

template <class Send>
void KeplerCompute::FrontNoteFlush(VideoCommon::GpuSplit& split, FrontState& fs, Send&& send) {
    FrontQmd& q = FrontQmdOf(split, fs);
    auto& view = *q.view;
    if (FrontQmdGapFixEnabled()) {
        const auto ranges = split.ExternalQmdRanges();
        view.BeginEntryWithRanges(split.CommandCapturePosition(), split.LastExternalQmdWriterPos(),
                                  split.ExternalQmdRangeSeq(), ranges.data(), ranges.size(), split.ConsumedNow());
    } else {
        view.BeginEntry(split.CommandCapturePosition());
    }
    send();
    // Upload::State::FlushPartial writes what a partial upload held back, inside the current upload.
    if (q.upload_pending) {
        const u64 flush_pos = split.CommandCapturePosition();
        if (q.upload_patched && q.upload_offset != 0) {
            view.ExtendUploadOverlays(q.upload_device_addr, q.upload_offset, split.ConsumedNow(), flush_pos);
        } else {
            view.PlaceUploadRange(q.upload_range, flush_pos);
        }
        q.upload_pending = false;
        q.upload_patched = false;
    }
    view.EndEntry(split.CommandCapturePosition());
}

template <class Send>
void KeplerCompute::FrontNoteEntry(VideoCommon::GpuSplit& split, FrontState& fs, u32 method,
                                   std::span<const u32> words, Send&& send) {
    namespace AA = AcquireAnswer;
    namespace FRN = FrontReleaseNotes;
    using View = VideoCommon::FrontQmdView;
    FrontQmd& q = FrontQmdOf(split, fs);
    View& view = *q.view;
    if (FrontQmdGapFixEnabled()) {
        const auto ranges = split.ExternalQmdRanges();
        view.BeginEntryWithRanges(split.CommandCapturePosition(), split.LastExternalQmdWriterPos(),
                                  split.ExternalQmdRangeSeq(), ranges.data(), ranges.size(), split.ConsumedNow());
    } else {
        view.BeginEntry(split.CommandCapturePosition());
    }
    // docs/back-thread-split-plan.md 3.38: the counters of the medium "Front release notes" line.
    const bool stats = VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium);
    const bool one = words.size() == 1;
    // What the back does at this entry (ProcessNativeMethod): an inline QMD write and maybe its launch, a signal.
    GPUVAddr inline_address = 0;
    bool inline_mapped = false;
    NativeQmdScheduler::Descriptor inline_qmd{};
    bool signal = false;
    GPUVAddr signal_address = 0;
    u32 signal_argument = 0;
    if (one && method == 0x107) {
        inline_address = ((GPUVAddr{fs.registers[0xc6]} << 32) | fs.registers[0xc7]) << 8;
        inline_mapped = memory_manager.IsFullyMappedRange(inline_address, 256);
        std::memcpy(inline_qmd.data(), fs.registers.data() + 0xc8, sizeof(inline_qmd));
        if (inline_mapped && ((fs.registers[0xa7] & (1U << 24)) || !(fs.registers[0xcc] & (1U << 12)))) {
            signal = true;
            // The back signals the address as a 32-bit page number shifted by 8.
            signal_address = GPUVAddr{static_cast<u32>(inline_address >> 8)} << 8;
            signal_argument = 3;
        }
    } else if (one && (method == 0xae || method == 0xaf || method == 0xb0) && SignalsQmd(method, words[0])) {
        signal = true;
        signal_address = GPUVAddr{fs.registers[0xad]} << 8;
        signal_argument = words[0];
    }
    if (!signal) {
        if (method == KEPLER_COMPUTE_REG_INDEX(exec_upload)) {
            q.upload_range = UploadDeviceRange(memory_manager, fs.registers.data());
            Upload::Registers upload;
            std::memcpy(&upload, fs.registers.data() + KEPLER_COMPUTE_REG_INDEX(upload), sizeof(upload));
            const bool linear = (fs.registers[KEPLER_COMPUTE_REG_INDEX(exec_upload)] & 1) != 0;
            const bool packed = linear && (upload.line_count == 1 || upload.dest.pitch == upload.line_length_in);
            q.upload_gpu_addr = upload.dest.Address();
            q.upload_contiguous = packed && q.upload_range.has_value();
            q.upload_device_addr = q.upload_range ? q.upload_range->first : 0;
            q.upload_size = q.upload_range ? (q.upload_range->second - q.upload_range->first) : 0;
            q.upload_offset = 0;
            q.upload_patched = false;
            q.upload_pending = false;
        }
        send();
        const u64 position = split.CommandCapturePosition();
        if (method == KEPLER_COMPUTE_REG_INDEX(data_upload)) {
            // ProcessData writes at the method's last word, or holds the words for a partial flush.
            const u64 chunk_bytes =
                q.upload_contiguous && q.upload_offset < q.upload_size
                    ? (std::min)(static_cast<u64>(words.size()) * sizeof(u32), q.upload_size - q.upload_offset)
                    : 0;
            if (FrontQmdUploadPatchEnabled() && chunk_bytes != 0 && chunk_bytes <= 16384) {
                static const bool lists_fed = Core::Policy::Session().gpu_written_lists_cut;
                const FrontQmdEnv env{memory_manager, split.ConsumedNow(), lists_fed};
                const bool overlaid = view.PatchUploadBytes(
                    env, q.upload_gpu_addr + q.upload_offset, q.upload_device_addr + q.upload_offset,
                    reinterpret_cast<const u8*>(words.data()), chunk_bytes, position);
                q.upload_offset += chunk_bytes;
                q.upload_patched = (q.upload_offset == chunk_bytes) ? overlaid : (q.upload_patched && overlaid);
            } else {
                q.upload_contiguous = false;
                q.upload_patched = false;
                view.PlaceUploadRange(q.upload_range, position);
            }
            q.upload_pending = true;
        } else if (inline_mapped) {
            if (const auto device = memory_manager.GpuToCpuAddress(inline_address)) {
                view.PlaceInline(*device, inline_qmd, position);
            } else {
                view.PlaceUnplaced(position);
            }
        }
        view.EndEntry(position);
        return;
    }
    // Value the signal before its entry is sent (the back cannot have run it): the view's table runs it as the back will.
    u64& signals_sent = FrontSignalCounts()[QmdTableKey(native_context, memory_manager.GetID(), this)];
    const u64 generation = memory_manager.CommandMapGeneration();
    View::Result result = View::Result::Behind;
    if (view.Current() && signals_sent != *q.seen_signals) {
        view.Lose();
        result = View::Result::Shared;
    } else if (!VideoCommon::MapGeneration::Stable(generation)) {
        view.Lose();
        result = View::Result::Mappings;
    } else {
        static const bool lists_fed = Core::Policy::Session().gpu_written_lists_cut;
        const FrontQmdEnv env{memory_manager, split.ConsumedNow(), lists_fed};
        result = view.Value(env, signal_address, signal_argument,
                            signal_address == inline_address && inline_mapped ? &inline_qmd : nullptr, generation);
    }
    // The device words of the releases, translated now (C3-B3: the generation again after the lookups).
    struct Noted {
        std::optional<u64> device;
        bool known;
    };
    std::array<Noted, 64> noted{};
    const auto& releases = view.Releases();
    if (result == View::Result::Valued && releases.size() > noted.size()) {
        view.Lose();
        result = View::Result::Behind; // more than a chain the front follows: not valued
    }
    if (result == View::Result::Valued) {
        for (std::size_t i = 0; i < releases.size(); ++i) {
            const u64 gpu = releases[i].gpu;
            noted[i].device = memory_manager.GpuToCpuAddress(gpu);
            noted[i].known = noted[i].device && (gpu & 3) == 0 &&
                             !memory_manager.OverlapsSyncpointShim(gpu, sizeof(u32)) &&
                             !VideoCommon::SessionGpuWrittenPages().Test(*noted[i].device);
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        if (memory_manager.CommandMapGeneration() != generation) {
            view.Lose();
            result = View::Result::Mappings;
        }
    }
    if (result == View::Result::Valued) {
        // The back binds the releases to the words noted (C3-B2) and checks them against the prediction; sent right
        // before the signal, in order.
        QmdSignalTargets targets{};
        targets.sent = true;
        targets.releases = static_cast<u32>(releases.size());
        for (std::size_t i = 0; i < releases.size() && i < QmdSignalTargets::Capacity; ++i) {
            targets.gpu_address[i] = releases[i].gpu;
            targets.payload[i] = releases[i].payload;
            targets.bound[i] = noted[i].known;
            targets.device[i] = noted[i].known ? *noted[i].device : 0;
            targets.count = static_cast<u32>(i + 1);
        }
        split.DeferClassified([this, targets] { next_signal_targets = targets; });
    }
    send();
    const u64 position = split.CommandCapturePosition();
    ++signals_sent;
    if (inline_mapped) {
        if (const auto device = memory_manager.GpuToCpuAddress(inline_address)) {
            view.PlaceInline(*device, inline_qmd, position);
        } else {
            view.PlaceUnplaced(position);
        }
    }
    if (result == View::Result::Valued) {
        *q.seen_signals = signals_sent;
        const AA::Translation translation{memory_manager.GetID(), generation};
        for (std::size_t i = 0; i < releases.size(); ++i) {
            if (!noted[i].device) {
                continue; // An acquire there does not translate either
            }
            const u64 device = *noted[i].device;
            view.PlaceWrite(device, sizeof(u32), position, 3);
            // Past the targets the back binds: noted unknown, as a word the front cannot name exactly.
            if (!noted[i].known || i >= QmdSignalTargets::Capacity) {
                split.NoteUnknownRelease(device, sizeof(u32), translation, AA::Producer::Qmd);
                if (stats) {
                    FRN::Count(FRN::SessionCounters().qmd_release_unknown);
                }
            } else if (releases[i].IsAdd()) {
                split.NoteReleaseAdd(device, releases[i].payload, translation);
                if (stats) {
                    FRN::Count(FRN::SessionCounters().qmd_release_known);
                }
            } else {
                split.NoteRelease(device, releases[i].payload, sizeof(u32), translation, AA::Producer::Qmd);
                if (stats) {
                    FRN::Count(FRN::SessionCounters().qmd_release_known);
                }
            }
        }
        if (stats) {
            FRN::Count(FRN::SessionCounters().qmd_valued);
        }
    } else {
        // Not valued: its releases are writes the front cannot name, anywhere (QMDs included), until the back ran them.
        if (result == View::Result::Waited) {
            static std::array<u64, 6> wait_reasons{};
            static std::array<u64, 8> wait_tags{};
            static u64 wait_total{};
            const auto r_idx = static_cast<std::size_t>(view.LastWaitReason());
            if (r_idx < wait_reasons.size()) {
                ++wait_reasons[r_idx];
            }
            const auto t_idx = static_cast<std::size_t>(view.LastWaitTag());
            if (t_idx < wait_tags.size()) {
                ++wait_tags[t_idx];
            }
            ++wait_total;
            if (wait_total == 100 || wait_total == 1000 || (wait_total % 5000) == 0) [[unlikely]] {
                LOG_INFO(HW_GPU,
                         "[FrontQmdWaited] total={} unplaced={} large={} cell_write={} cell_coll={} inline_mismatch={} | tags=[0:{} 1:{} 2:{} 3:{} 4:{} 5:{} 6:{} 7:{}] ext_src={}",
                         wait_total, wait_reasons[1], wait_reasons[2], wait_reasons[3], wait_reasons[4],
                         wait_reasons[5], wait_tags[0], wait_tags[1], wait_tags[2], wait_tags[3],
                         wait_tags[4], wait_tags[5], wait_tags[6], wait_tags[7],
                         static_cast<u32>(split.LastExternalQmdWriterSrc()));
            }
        }
        view.NotValued();
        view.PlaceUnplaced(position, 4);
        split.NoteBlindRelease();
        if (stats) {
            FRN::Count(FRN::SessionCounters().qmd_unvalued[static_cast<std::size_t>(result)]);
        }
    }
    view.EndEntry(position);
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
    if (split.AllReleaseNotes()) [[unlikely]] {
        // SL-4: the QMD view places what the entry writes and values a QMD signal (it replaces the inline QMD notes).
        FrontNoteEntry(split, fs, method, std::span<const u32>{&argument, 1},
                       [&] { split.Method(this, method, argument, is_last_call, segment); });
        return;
    }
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
    if ((method == 0xae || method == 0xaf || method == 0xb0) && split.AllReleaseNotes()) [[unlikely]] {
        // SL-4: each word may signal the QMD scheduling, which the front values, one entry per word.
        for (u32 i = 0; i < amount; ++i) {
            FrontCallMethod(system, split, method, base_start[i], methods_pending - i <= 1, segment);
        }
        return;
    }
    if (method < fs.registers.size()) {
        for (u32 i = 0; i < amount; ++i) {
            FrontApply(fs, method, base_start[i]);
        }
        if (split.AllReleaseNotes()) [[unlikely]] {
            FrontNoteEntry(split, fs, method, std::span<const u32>{base_start, amount},
                           [&] { split.MultiMethod(this, method, base_start, amount, methods_pending, segment); });
            return;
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

LI::FallBack KeplerCompute::FrontTakeListWords(VideoCommon::GpuSplit& split, u32 method, u32 count, u32 slot) {
    auto& fs = Front(split);
    // The entry holds the call's parameters from its first: none taken yet.
    if (fs.executing_macro || !fs.parameters.empty()) {
        return LI::FallBack::CallStarted;
    }
    LI::SlotTable* const table = rasterizer->ListSlots();
    const auto positions = FrontMacroPositions(fs);
    if (table == nullptr || positions.empty()) {
        return LI::FallBack::NoSlot;
    }
    const u32 start = positions[((method - 0xe00) / 2) % positions.size()];
    auto& macro = FrontMacroEngine(fs);
    if (!list_front) {
        list_front = std::make_unique<LI::ComputeFront>();
    }
    std::vector<u32> no_params;
    const auto no_emit = [](u32, u32) {};
    ListCallContext<decltype(no_emit)> context{macro.native_decoded_code,
                                               macro.native_code_generation,
                                               start,
                                               no_params,
                                               native_interpreter.dram,
                                               fs.registers,
                                               *table,
                                               split,
                                               rasterizer,
                                               this,
                                               fs.registers,
                                               native_registers,
                                               no_emit};
    LI::ReadBack refusal{};
    return list_front->PrepareCall(context, slot, count, refusal) ? LI::FallBack::Count : LI::FallBack::Refused;
}

void KeplerCompute::LandListWord(u32 placeholder) {
    namespace BackStats = VideoCommon::BackStats;
    const u32 slot = LI::PlaceholderSlot(placeholder);
    const u32 word = LI::PlaceholderWord(placeholder);
    // The front's Places sent only a linear upload of one line: the word went whole to its place as it came.
    if (const std::optional<GPUVAddr> address = upload_state.LastFlushedWord(placeholder);
        address && rasterizer->LandListWord(*address, slot, word)) {
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
            BackStats::Add(BackStats::shared.list_indirect.owed_landed, 1);
        }
        return;
    }
    // Not landed on the host GPU (no buffer, no order, a partial last word): the back reads the slot (it waits for the
    // host GPU) and writes the word itself where the placeholder went, and in the upload's buffer.
    if (!upload_state.LastWordIs(placeholder)) {
        // The word went nowhere (past the end of the upload): nothing owed.
        return;
    }
    std::array<u32, LI::SlotWords> words{};
    rasterizer->ReadListSlots(std::span<const u32>{&slot, 1}, words);
    upload_state.PatchLastWord(placeholder, words[word]);
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Medium)) {
        BackStats::Add(BackStats::shared.list_indirect.owed_written, 1);
        BackStats::Add(BackStats::shared.list_indirect.slots_read, 1);
    }
}

template <typename Macro, typename Emit>
bool KeplerCompute::FrontRunCarried(VideoCommon::GpuSplit& split, FrontState& fs, u32 start, Macro& macro,
                                    const Emit& emit) {
    if (!list_front->Busy()) {
        return false;
    }
    LI::SlotTable* const table = rasterizer->ListSlots();
    if (table == nullptr) {
        return false;
    }
    ListCallContext<Emit> context{macro.native_decoded_code,
                                  macro.native_code_generation,
                                  start,
                                  fs.parameters,
                                  native_interpreter.dram,
                                  fs.registers,
                                  *table,
                                  split,
                                  rasterizer,
                                  this,
                                  fs.registers,
                                  native_registers,
                                  emit};
    bool concretized{};
    LI::ReadBack reason{};
    if (list_front->Run(context, concretized, reason)) {
        return true;
    }
    if (concretized) {
        NoteListReadBack(reason);
    }
    return false;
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
    const bool all_notes = split.AllReleaseNotes();
    if (all_notes) [[unlikely]] {
        FrontNoteFlush(split, fs, [&] { split.DeferUnrangedNoQmd([this] { upload_state.FlushPartial(); }); }); // SL-4
    } else {
        split.DeferUnranged([this] { upload_state.FlushPartial(); });
    }
    const auto read = [&fs](u32 address) {
        return address < fs.registers.size() ? fs.registers[address] : 0U;
    };
    const auto emit = [&](u32 address, u32 value) {
        if (address >= 0xe00) {
            return false;
        }
        FrontApply(fs, address, value);
        if (all_notes) [[unlikely]] {
            FrontNoteEntry(split, fs, address, std::span<const u32>{&value, 1},
                           [&] { split.MacroWrite(this, address, value); }); // SL-4
            return true;
        }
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
        // SL-5 (gpu_written_lists=indirect): a call that takes or may read carried words runs tagged (or reads them
        // back first); without them the macro runs as before.
        if (list_front != nullptr) [[unlikely]] {
            if (FrontRunCarried(split, fs, start, macro, emit)) {
                return TuringMacroInterpreter::Result{true, start, fs.parameters.size(), {}};
            }
        }
#ifdef ARCHITECTURE_x86_64
        // EDEN_MME_JIT=0 sends the front's macros to the interpreter too (the back's path asks the same).
        if (TuringMacroJitEnabled()) {
            if (!macro.native_jit) {
                macro.native_jit = std::make_shared<TuringMacroJit>();
            }
            if (macro.native_jit->Prepare(macro.native_code, macro.native_code_generation)) {
                return macro.native_jit->Execute(start, fs.parameters, native_interpreter.dram, read,
                                                 emit);
            }
        }
#endif
        return native_interpreter.ExecuteDecoded(macro.native_decoded_code, start, fs.parameters,
                                                 read, emit);
    }();
    if (all_notes) [[unlikely]] {
        const auto flush_end_no_qmd = [&] {
            split.DeferUnrangedNoQmd([this] {
                upload_state.FlushPartial();
                // A failure the macro's writes caused lasts until it ends, as on one thread.
                VideoCommon::GpuSplit::ClearNativeFailures(this);
            });
        };
        FrontNoteFlush(split, fs, flush_end_no_qmd); // SL-4
    } else {
        const auto flush_end = [&] {
            split.DeferUnranged([this] {
                upload_state.FlushPartial();
                // A failure the macro's writes caused lasts until it ends, as on one thread.
                VideoCommon::GpuSplit::ClearNativeFailures(this);
            });
        };
        flush_end();
    }
    if (!result.success) {
        // On one thread the failure flag only matters to the method's own draws (none here):
        // DmaPusher clears it right after.
        LOG_ERROR(HW_GPU, "Native MME (split front) failed: compute start={:#x}, pc={:#x}, consumed={}/{}, error={}",
                  start, result.pc, result.consumed, fs.parameters.size(), result.error);
    }
    fs.parameters.clear();
}

} // namespace Tegra::Engines

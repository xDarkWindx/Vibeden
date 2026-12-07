// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <vector>
#include "common/bit_field.h"
#include "common/common_funcs.h"
#include "common/common_types.h"
#include "video_core/engines/engine_interface.h"
#include "video_core/engines/engine_upload.h"
#include "video_core/gpu_written_list_indirect.h"
#include "video_core/macro.h"
#include "video_core/native_qmd.h"
#include "video_core/textures/texture.h"

namespace Core {
class System;
}

namespace Tegra {
class MemoryManager;
}

namespace VideoCommon {
class GpuSplit;
}

namespace VideoCommon::ListIndirect {
class ComputeFront;
}

namespace VideoCore {
class RasterizerInterface;
}

namespace Tegra::Engines {

/**
 * This Engine is known as GK104_Compute. Documentation can be found in:
 * https://github.com/envytools/envytools/blob/master/rnndb/graph/gk104_compute.xml
 * https://cgit.freedesktop.org/mesa/mesa/tree/src/gallium/drivers/nouveau/nvc0/nve4_compute.xml.h
 */

#define KEPLER_COMPUTE_REG_INDEX(field_name)                                                       \
    (offsetof(Tegra::Engines::KeplerCompute::Regs, field_name) / sizeof(u32))

#define LAUNCH_REG_INDEX(field_name)                                                               \
    (offsetof(Tegra::Engines::KeplerCompute::LaunchParams, field_name) / sizeof(u32))

class KeplerCompute final : public EngineInterface {
public:
    explicit KeplerCompute(MemoryManager& memory_manager);
    ~KeplerCompute();

    /// Binds a rasterizer to this engine.
    void BindRasterizer(VideoCore::RasterizerInterface* rasterizer);

    void SetNativeMacroMode(MacroEngine* shared_macro, std::span<u32> positions, NativeMacroContext* context = nullptr) {
        const bool context_changed = native_context != context;
        if (context_changed) native_compute_uploaded = false;
        native_context = context;
        native_mode = shared_macro != nullptr;
        upload_state.SetNativePartialTransfers(native_mode);
        native_macro = shared_macro;
        native_macro_positions = positions;
        if (native_mode) execution_mask.set();
        else {
            execution_mask.reset();
            execution_mask[KEPLER_COMPUTE_REG_INDEX(exec_upload)] = true;
            execution_mask[KEPLER_COMPUTE_REG_INDEX(data_upload)] = true;
            execution_mask[KEPLER_COMPUTE_REG_INDEX(launch)] = true;
        }
        native_failure_flags = context ? NativeFailureFlags{&context->engine.native_execution_failed,
                                                            &context->compute_engine.native_execution_failed}
                                       : NativeFailureFlags{};
        if (front) FrontModeChanged(context_changed);
    }

    static constexpr std::size_t NumConstBuffers = 8;

    struct Regs {
        static constexpr std::size_t NUM_REGS = 0xCF8;

        union {
            struct {
                INSERT_PADDING_WORDS_NOINIT(0x60);

                Upload::Registers upload;

                struct {
                    union {
                        BitField<0, 1, u32> linear;
                    };
                } exec_upload;

                u32 data_upload;

                INSERT_PADDING_WORDS_NOINIT(0x3F);

                struct {
                    u32 address;
                    GPUVAddr Address() const {
                        return GPUVAddr{address} << 8;
                    }
                } launch_desc_loc;

                INSERT_PADDING_WORDS_NOINIT(0x1);

                u32 launch;

                INSERT_PADDING_WORDS_NOINIT(0x4A7);

                struct {
                    u32 address_high;
                    u32 address_low;
                    u32 limit;
                    GPUVAddr Address() const {
                        return (GPUVAddr{address_high} << 32) | GPUVAddr{address_low};
                    }
                } tsc;

                INSERT_PADDING_WORDS_NOINIT(0x3);

                struct {
                    u32 address_high;
                    u32 address_low;
                    u32 limit;
                    GPUVAddr Address() const {
                        return (GPUVAddr{address_high} << 32) | GPUVAddr{address_low};
                    }
                } tic;

                INSERT_PADDING_WORDS_NOINIT(0x22);

                struct {
                    u32 address_high;
                    u32 address_low;
                    GPUVAddr Address() const {
                        return (GPUVAddr{address_high} << 32) | GPUVAddr{address_low};
                    }
                } code_loc;

                INSERT_PADDING_WORDS_NOINIT(0x3FE);

                u32 tex_cb_index;

                INSERT_PADDING_WORDS_NOINIT(0x374);
            };
            std::array<u32, NUM_REGS> reg_array;
        };
    } regs{};

    struct LaunchParams {
        static constexpr std::size_t NUM_LAUNCH_PARAMETERS = 0x40;

        INSERT_PADDING_WORDS(0x8);

        u32 program_start;

        INSERT_PADDING_WORDS(0x2);

        BitField<30, 1, u32> linked_tsc;

        BitField<0, 31, u32> grid_dim_x;
        union {
            BitField<0, 16, u32> grid_dim_y;
            BitField<16, 16, u32> grid_dim_z;
        };

        INSERT_PADDING_WORDS(0x3);

        BitField<0, 18, u32> shared_alloc;

        BitField<16, 16, u32> block_dim_x;
        union {
            BitField<0, 16, u32> block_dim_y;
            BitField<16, 16, u32> block_dim_z;
        };

        union {
            BitField<0, 8, u32> const_buffer_enable_mask;
            BitField<29, 2, u32> cache_layout;
        };

        INSERT_PADDING_WORDS(0x8);

        struct ConstBufferConfig {
            u32 address_low;
            union {
                BitField<0, 8, u32> address_high;
                BitField<15, 17, u32> size;
            };
            GPUVAddr Address() const {
                return (GPUVAddr{address_high.Value()} << 32) | GPUVAddr{address_low};
            }
        };
        std::array<ConstBufferConfig, NumConstBuffers> const_buffer_config;

        union {
            BitField<0, 20, u32> local_pos_alloc;
            BitField<27, 5, u32> barrier_alloc;
        };

        union {
            BitField<0, 20, u32> local_neg_alloc;
            BitField<24, 5, u32> gpr_alloc;
        };

        union {
            BitField<0, 20, u32> local_crs_alloc;
            BitField<24, 5, u32> sass_version;
        };

        INSERT_PADDING_WORDS(0x10);
    } launch_description{};

    struct {
        u32 write_offset = 0;
        u32 copy_size = 0;
        std::vector<u8> inner_buffer;
    } state{};

    static_assert(sizeof(Regs) == Regs::NUM_REGS * sizeof(u32),
                  "KeplerCompute Regs has wrong size");

    static_assert(sizeof(LaunchParams) == LaunchParams::NUM_LAUNCH_PARAMETERS * sizeof(u32),
                  "KeplerCompute LaunchParams has wrong size");

    /// Write the value to the register identified by method.
    void CallMethod(Core::System& system, u32 method, u32 method_argument, bool is_last_call) override;

    /// Write multiple values to the register identified by method.
    void CallMultiMethod(Core::System& system, u32 method, const u32* base_start, u32 amount, u32 methods_pending) override;

    /// inline_upload_runs=run (docs/draw-path-plan.md 32.199): a macro's data_upload word the next ring entry continues.
    /// CallMethod takes such a word as ProcessData(word, false), which only fills the upload's buffer.
    VideoCommon::InlineUploadRuns::Hold HoldMacroWord(u32 method) override {
        return method == KEPLER_COMPUTE_REG_INDEX(data_upload) ? upload_state.TryHoldWord()
                                                               : VideoCommon::InlineUploadRuns::Hold::NotPort;
    }

    std::optional<GPUVAddr> GetIndirectComputeAddress() const {
        return indirect_compute;
    }
    /// docs/critical-path-study.md 8.6, SL-5: the slot the host GPU takes the dispatch being made's grid from (its QMD's
    /// grid is the slot's placeholders), during DispatchNativeCompute only. The grid is then unknown to the CPU, as an
    /// indirect dispatch's.
    std::optional<u32> GetIndirectListSlot() const {
        return indirect_list_slot;
    }

    /// SL-5, the DmaPusher at a GPU-written entry of `count` words that are all the parameters of the call of `method`
    /// about to run: whether the front takes them as `slot`'s placeholders (a dry run of the call leaves them only where
    /// the back takes them over). FallBack::Count when it does; otherwise why not, and nothing was kept.
    [[nodiscard]] VideoCommon::ListIndirect::FallBack FrontTakeListWords(VideoCommon::GpuSplit& split, u32 method,
                                                                       u32 count, u32 slot);
    /// SL-5, the back right after an inline upload data word that is `placeholder`: the slot word lands where the word
    /// went (an owed word).
    void LandListWord(u32 placeholder);
    /// SL-4 + SL-5: notes a deferred LandListWord into the current inline upload range without poisoning all QMDs.
    void FrontSendOwed(VideoCommon::GpuSplit& split, u32 placeholder);

    bool IsNativeMode() const { return native_mode; }

    /// GPU thread split with macros on its front half (gpu_split.h, EDEN_GPU_SPLIT=2), called by
    /// the front instead of CallMethod for native compute engines: runs their macros and macro
    /// uploads against a copy of the native registers and sends every write to the back.
    [[nodiscard]] bool FrontRunsMacros() const { return native_mode; }
    void FrontCallMethod(Core::System& system, VideoCommon::GpuSplit& split, u32 method,
                         u32 argument, bool is_last_call, const GPUVAddr* segment);
    void FrontCallMultiMethod(Core::System& system, VideoCommon::GpuSplit& split, u32 method,
                              const u32* base_start, u32 amount, u32 methods_pending,
                              const GPUVAddr* segment);
    void CallMacroRun(Core::System& system, u32 method, const u32* words, u32 count) override;

private:
    bool DispatchNativeCompute(const NativeQmdScheduler::Descriptor& descriptor);
    bool ProcessNativeMethod(Core::System& system, u32 method, u32 argument, bool is_last_call);
    NativeQmdScheduler native_qmd;
    TuringMacroInterpreter native_interpreter;
    bool native_mode{};
    NativeMacroContext* native_context{};
    const NativeMacroContext* cached_back_ctx{};
    u64 cached_back_as_id{~u64{0}};
    NativeQmdScheduler* cached_back_qmd{};
    bool native_compute_uploaded{};
    MacroEngine* native_macro{};
    std::array<u32, 0x1000> native_registers{};
    std::span<u32> native_macro_positions;
    std::vector<u32> native_parameters;
    std::optional<u32> native_executing_macro;
    u32 native_bind_pointer{};

    // GPU thread split, macros on the front (gpu_split.h).
    struct FrontState;
    FrontState& Front(VideoCommon::GpuSplit& split);
    void FrontApply(FrontState& state, u32 method, u32 argument);
    MacroEngine& FrontMacroEngine(FrontState& state);
    std::span<u32> FrontMacroPositions(FrontState& state);
    void FrontRunMacro(Core::System& system, VideoCommon::GpuSplit& split, FrontState& state);
    /// SL-5: the call FrontRunMacro is about to run, while carried words are about (list_front): true when it ran tagged
    /// (its writes went out through `emit`); false when the caller runs it as before (its carried words read back first
    /// if it would use them otherwise than moving them).
    template <typename Macro, typename Emit>
    bool FrontRunCarried(VideoCommon::GpuSplit& split, FrontState& state, u32 start, Macro& macro, const Emit& emit);
    void FrontModeChanged(bool context_changed);
    void LeaveFront();
    /// C3-E2 (docs/draw-path-plan.md 32.20 item 2): the front's notes of an inline QMD's releases. `Prepare` runs before
    /// the 0x107 write is sent (it queues the bound device targets for the back, ahead of it) and `Commit` right after:
    /// the releases are noted at the position after the entry. Nothing happens without the notes, or for a QMD the
    /// scheduler would not run and release at once.
    struct InlineQmdTargets {
        std::array<u64, 3> gpu_address{}; ///< the release's GPU address, as the scheduler names it
        std::array<u64, 3> device{};      ///< the device address the front translated it to
        u32 count{};
    };
    struct InlineQmdPlan {
        InlineQmdTargets targets;
        std::array<u32, 3> payload{};
        std::array<bool, 3> is_add{};
        u64 space{};
        u64 generation{};
        bool active{};
    };
    [[nodiscard]] InlineQmdPlan FrontPrepareInlineQmd(VideoCommon::GpuSplit& split, FrontState& state);
    void FrontCommitInlineQmd(VideoCommon::GpuSplit& split, const InlineQmdPlan& plan);
    /// The targets the front bound for the 0x107 write the back runs next (set by a deferred call, taken by
    /// ProcessNativeMethod at 0x107), and the ones in force while that QMD's releases run. Back thread only.
    InlineQmdTargets next_inline_qmd_targets{};
    InlineQmdTargets inline_release_targets{};
    /// QR-1 (qmd_read=inline|direct|verify): the GPU address of the QMD the 0x107 launch running now has just written
    /// from native_registers + 0xc8, set only for the length of that launch (a scope guard clears it, early returns
    /// included). A QMD read at this address in that launch is the "inline" scope of video_core/qmd_read.h. Back thread only.
    std::optional<u64> inline_qmd_address{};
    /// SL-4 (front_release_notes=all): what the front predicted for the next QMD signal the back runs (a PCAS method, or
    /// the launch of an inline QMD): the first releases in order, each bound to the device word the front noted
    /// (C3-B2), and how many releases in all. Set by a deferred call right before the signal's entry, taken by
    /// ProcessNativeMethod there; the back counts where it releases otherwise. Back thread only.
    struct QmdSignalTargets {
        static constexpr u32 Capacity = 8;
        std::array<u64, Capacity> gpu_address{};
        std::array<u64, Capacity> device{};
        std::array<u32, Capacity> payload{};
        std::array<bool, Capacity> bound{};
        u32 count{};    ///< slots filled
        u32 releases{}; ///< releases predicted in all
        bool sent{};
    };
    QmdSignalTargets next_signal_targets{};
    /// SL-4: the front's side of a compute entry with front_release_notes=all (kepler_compute.cpp): what it writes is
    /// placed for the front's QMD view, a QMD signal is valued on the view's table and its releases noted. `send` sends
    /// the entry. FrontNoteFlush: a deferred partial upload flush (`send` defers it).
    template <class Send>
    void FrontNoteEntry(VideoCommon::GpuSplit& split, FrontState& state, u32 method, std::span<const u32> words,
                        Send&& send);
    template <class Send>
    void FrontNoteFlush(VideoCommon::GpuSplit& split, FrontState& state, Send&& send);
    struct FrontQmd;
    FrontQmd& FrontQmdOf(VideoCommon::GpuSplit& split, FrontState& state);
    std::unique_ptr<FrontState> front;
    bool front_macros{}; ///< The front owns the macro code and bindings (the back skips them)

    void ProcessLaunch();

    void ConsumeSinkImpl(Core::System& system) override;

    /// Retrieves information about a specific TIC entry from the TIC buffer.
    Texture::TICEntry GetTICEntry(u32 tic_index) const;

    /// Retrieves information about a specific TSC entry from the TSC buffer.
    Texture::TSCEntry GetTSCEntry(u32 tsc_index) const;

    MemoryManager& memory_manager;
    VideoCore::RasterizerInterface* rasterizer = nullptr;
    Upload::State upload_state;
    GPUVAddr upload_address;
    bool upload_dirty{};

    struct UploadInfo {
        GPUVAddr upload_address;
        GPUVAddr exec_address;
        u32 copy_size;
        bool was_dirty;
    };
    std::vector<UploadInfo> uploads;
    std::optional<GPUVAddr> indirect_compute{};
    /// SL-5: the carried words the front's macros hold (front thread only; created at the first carried entry), and the
    /// slot of the dispatch being made (back).
    std::unique_ptr<VideoCommon::ListIndirect::ComputeFront> list_front;
    std::optional<u32> indirect_list_slot{};
};

#define ASSERT_REG_POSITION(field_name, position)                                                  \
    static_assert(offsetof(KeplerCompute::Regs, field_name) == position * 4,                       \
                  "Field " #field_name " has invalid position")

#define ASSERT_LAUNCH_PARAM_POSITION(field_name, position)                                         \
    static_assert(offsetof(KeplerCompute::LaunchParams, field_name) == position * 4,               \
                  "Field " #field_name " has invalid position")

ASSERT_REG_POSITION(upload, 0x60);
ASSERT_REG_POSITION(exec_upload, 0x6C);
ASSERT_REG_POSITION(data_upload, 0x6D);
ASSERT_REG_POSITION(launch, 0xAF);
ASSERT_REG_POSITION(tsc, 0x557);
ASSERT_REG_POSITION(tic, 0x55D);
ASSERT_REG_POSITION(code_loc, 0x582);
ASSERT_REG_POSITION(tex_cb_index, 0x982);
ASSERT_LAUNCH_PARAM_POSITION(program_start, 0x8);
ASSERT_LAUNCH_PARAM_POSITION(grid_dim_x, 0xC);
ASSERT_LAUNCH_PARAM_POSITION(shared_alloc, 0x11);
ASSERT_LAUNCH_PARAM_POSITION(block_dim_x, 0x12);
ASSERT_LAUNCH_PARAM_POSITION(const_buffer_enable_mask, 0x14);
ASSERT_LAUNCH_PARAM_POSITION(const_buffer_config, 0x1D);

#undef ASSERT_REG_POSITION

} // namespace Tegra::Engines

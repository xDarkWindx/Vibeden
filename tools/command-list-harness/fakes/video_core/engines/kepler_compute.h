// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <unordered_set>

#include "video_core/engines/front_macro_fixture.h"
#include "video_core/memory_manager.h"
namespace Tegra::Engines {
class KeplerCompute : public EngineInterface {
public:
    KeplerCompute() : EngineInterface{EngineTypes::KeplerCompute} {}
    // gpu_split.cpp NoteComputeEntryClass ties its constants to these three register indices and to NUM_REGS (the real
    // layout is src/video_core/engines/kepler_compute.h; only the positions the split reads are modelled here).
    struct Regs {
        static constexpr std::size_t NUM_REGS = 0xCF8;
        u32 pad_before_upload[0x6c];
        u32 exec_upload;
        u32 data_upload;
        u32 pad_before_launch[0xaf - 0x6e];
        u32 launch;
        u32 pad_after_launch[NUM_REGS - 0xb0];
    };
    struct FrontState {
        std::array<u32,0x1000> registers{};
        std::optional<u32> executing_macro;
        std::vector<u32> parameters;
        std::unordered_set<GPUVAddr> deferred_dep_addresses;
    } state;
    struct InlineQmdTargets {
        std::array<u64, 3> gpu_address{};
        std::array<u64, 3> device{};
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
    InlineQmdPlan FrontPrepareInlineQmd(VideoCommon::GpuSplit&, FrontState&);
    void FrontCommitInlineQmd(VideoCommon::GpuSplit&, const InlineQmdPlan&);
    InlineQmdTargets next_inline_qmd_targets{};
    // SL-4 (front_release_notes=all, off here): the QMD view's side of an entry; the view is tested by
    // frame-stats-harness (front_qmd.cpp). The entry is sent as the real one sends it.
    template <class Send>
    void FrontNoteEntry(VideoCommon::GpuSplit&, FrontState&, u32, std::span<const u32>, Send&& send) { send(); }
    template <class Send>
    void FrontNoteFlush(VideoCommon::GpuSplit&, FrontState&, Send&& send) { send(); }
    Tegra::MemoryManager memory_manager;
    bool native_mode{true};
    bool IsNativeMode() const { return native_mode; }
    bool FrontRunsMacros() const;
    HarnessMacroEngine macro;
    HarnessUpload upload_state;
    TuringMacroInterpreter native_interpreter;
    std::array<u32,128> positions{};
    std::vector<u32> emitted;
    std::function<void()> before_consume;
    FrontState& Front(VideoCommon::GpuSplit&) { if(before_consume) { auto hook=std::move(before_consume); before_consume={}; hook(); } return state; }
    HarnessMacroEngine& FrontMacroEngine(FrontState&) { return macro; }
    std::span<u32> FrontMacroPositions(FrontState&) { return positions; }
    void FrontApply(FrontState& fs,u32 method,u32 argument) { fs.registers[method]=argument; emitted.push_back(argument); }
    void FrontCallMethod(Core::System&,VideoCommon::GpuSplit&,u32,u32,bool,const GPUVAddr*);
    void FrontCallMultiMethod(Core::System&,VideoCommon::GpuSplit&,u32,const u32*,u32,u32,const GPUVAddr*);
    void FrontRunMacro(Core::System&,VideoCommon::GpuSplit&,FrontState&);
    // SL-5 (gpu_written_lists=indirect): no carried words in the fixture, the macros run as before; the carried path
    // (ComputeFront) is tested by tools/gpu-written-lists-harness.
    void* list_front = nullptr;
    VideoCommon::ListIndirect::FallBack FrontTakeListWords(VideoCommon::GpuSplit&, u32, u32, u32) {
        return VideoCommon::ListIndirect::FallBack::Refused;
    }
    template <class Macro, class Emit>
    bool FrontRunCarried(VideoCommon::GpuSplit&, FrontState&, u32, Macro&, const Emit&) { return false; }
    void CallMethod(Core::System&,u32,u32,bool) override {}
    void CallMultiMethod(Core::System&,u32,const u32*,u32,u32) override {}
};
}
#define KEPLER_COMPUTE_REG_INDEX(field_name) (offsetof(Tegra::Engines::KeplerCompute::Regs, field_name) / sizeof(u32))

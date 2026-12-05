// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "video_core/engines/front_macro_fixture.h"
#include "video_core/memory_manager.h"
// The register layout is the REAL one (CLH-FIX): the front helpers the extracted bodies use (front_instance_loop.h,
// macro_back_writable.h, the macro class tables) name registers by MAXWELL3D_REG_INDEX, and a hand-made layout went stale
// each time one of them did. The real engine class is renamed while its header is read, so that only its Regs are used;
// the fixture's Maxwell3D below is the hardware-free stand-in the harness always had.
#define Maxwell3D RealMaxwell3DForRegs
#include_next "video_core/engines/maxwell_3d.h"
#undef Maxwell3D
#include <memory>
#include "video_core/draw_path_stats.h"
namespace Tegra::Engines {
class Maxwell3D : public EngineInterface {
public:
    using Regs = RealMaxwell3DForRegs::Regs;
    // The state is defined below the pure headers: they name registers through Maxwell3D::Regs, so this class has to be
    // there first (and the state is held by pointer until its members' types are).
    struct FrontState;
    Maxwell3D();
    ~Maxwell3D() override;
    std::unique_ptr<FrontState> state_owner;
    FrontState& state;
    Tegra::MemoryManager memory_manager;
    HarnessMacroEngine macro;
    HarnessDraw draw_manager;
    TuringMacroInterpreter native_interpreter;
    std::array<u32,128> positions{};
    std::bitset<Regs::NUM_REGS> execution_mask;
    std::vector<u32> emitted;
    std::function<void()> before_consume;
    bool FrontRunsMacros();
    FrontState& Front(Core::System&,VideoCommon::GpuSplit&) { if(before_consume) { auto hook=std::move(before_consume); before_consume={}; hook(); } return *state_owner; }
    HarnessMacroEngine& GetNativeMacroEngine() { return macro; }
    std::span<u32> GetNativeMacroPositions() { return positions; }
    void FrontCallMethod(Core::System&,VideoCommon::GpuSplit&,u32,u32,bool);
    void FrontCallMultiMethod(Core::System&,VideoCommon::GpuSplit&,u32,const u32*,u32,u32);
    void FrontRunMacro(Core::System&,VideoCommon::GpuSplit&,FrontState&,std::span<const u32>);
    VideoCommon::DrawPathStats::WriteOutcome FrontWrite(VideoCommon::GpuSplit& split,FrontState& fs,u32 method,u32 value,bool last,bool macro_write);
    // The routing and ring thunk are extracted. The back execution and dry run capture their inputs here.
    struct BackMacroState;
    struct BackCallHead;
    struct OwnerEnv;
    std::unique_ptr<BackMacroState> back_macros;
    std::vector<u32> back_parameters, verify_parameters;
    bool FrontRunOnBack(Core::System&, VideoCommon::GpuSplit&, FrontState&, u32, std::span<const u32>);
    void FrontHandleEscapes(VideoCommon::GpuSplit&, FrontState&) { throw std::runtime_error("unexpected macro escape"); }
    void FrontVerifyBefore(VideoCommon::GpuSplit&, FrontState&) {}
    void FrontVerifyAfter(VideoCommon::GpuSplit&, FrontState&, u32, std::span<const u32>, std::span<const u32> params) {
        verify_parameters.assign(params.begin(), params.end());
    }
    static void RunOnBackThunk(const u64*);
    void RunOnBack(Core::System&, BackMacroState&, u32, bool, std::span<const u32>, std::span<const u32> params) {
        back_parameters.assign(params.begin(), params.end());
    }
    u32 FrontOwnedRegister(VideoCommon::GpuSplit&,FrontState&,u32) { throw std::runtime_error("unexpected macro_on_back"); }
    bool FrontTakeOver(VideoCommon::GpuSplit&,FrontState&,u32) { throw std::runtime_error("unexpected macro_on_back"); }
    static bool FrontHandledOutsideDrawManager(u32) { return false; }
    bool ReadMacroMemory(u64,std::span<u32>) { throw std::runtime_error("unexpected macro DMA"); }
    // SL-5 (gpu_written_lists=indirect), the draw kind: no carried words in the fixture, the macros run as before; the
    // carried path (DrawFront) is tested by tools/gpu-written-lists-harness.
    struct NoDrawFront {
        bool Holds(u32, u32) const { return false; }
        // f6dfbe1a (EDEN_LIST_DRAW_FRONT): FrontRunMacro asks whether a carried call is prepared; never in the fixture.
        bool Pending() const { return false; }
    };
    std::unique_ptr<NoDrawFront> list_draw_front;
    VideoCommon::ListIndirect::FallBack FrontTakeListDraw(Core::System&, VideoCommon::GpuSplit&, u32, u32,
                                                          VideoCommon::ListIndirect::DrawWords&) {
        return VideoCommon::ListIndirect::FallBack::Refused;
    }
    template <class Emit>
    bool FrontRunCarriedDraw(VideoCommon::GpuSplit&, FrontState&, u32, std::span<const u32>&, const Emit&) { return false; }
    void FrontConcretizeListDraws(VideoCommon::GpuSplit&, FrontState&, VideoCommon::ListIndirect::ReadBack) {}
    void FrontListDrawsShadowMode(VideoCommon::GpuSplit&, FrontState&, u32) {}
    // MD: the notes of the front (the real ones are tested by tools/cq-harness and frame-stats-harness).
    void NoteFrontEntry(VideoCommon::GpuSplit&,const u32*,u32,const u32*,u32) {}
    // SL-4: the report notes (front_release_notes=all; the pure parts are tested by frame-stats-harness).
    void FrontNoteReport(VideoCommon::GpuSplit&,const u32*,u32) {}
    void FinishFrontMacro(Core::System&) {}
    // RR1 item 1: a quiet macro write (execution_mask false) is applied as the register store; the fixture records it.
    void ApplyQuietMacroWrite(u32 method, u32 value);
    void ApplyQuietMacroWrites(std::span<const u64> writes);
    struct MacroRunRecord {
        u32 method{};
        std::vector<u32> words;
    };
    std::vector<MacroRunRecord> macro_runs;
    void CallMacroRun(Core::System&, u32 method, const u32* words, u32 count) override {
        macro_runs.push_back(MacroRunRecord{method, {words, words + count}});
    }
    void CallMethod(Core::System&,u32,u32,bool) override {}
    void CallMultiMethod(Core::System&,u32,const u32*,u32,u32) override {}
};
}
#include "video_core/draw_path_stats.h"
#include "video_core/engines/front_instance_loop.h"
#include "video_core/macro_on_back.h"
#include "video_core/engines/macro_back_writable.h"
namespace Tegra::Engines {
struct Maxwell3D::FrontState {
    std::array<u32, Regs::NUM_REGS> regs{}, shadow{};
    Regs::ShadowRamControl control{};
    u32 executing_macro{};
    std::vector<u32> parameters;
    bool draw_pending{true}, instance_pending{true}, macro_wrote{};
    // What the real FrontCallMultiMethod and FrontRunMacro touch (C-2 tracker, V10.3 statistics, macro_on_back):
    // the real types, constructed as the real FrontState constructs them with every policy at the harness default.
    FrontInstanceLoop::Tracker loop;
    bool stats{};
    VideoCommon::DrawPathStats::MacroRuns runs;
    VideoCommon::MacroOnBack::Mode on_back{VideoCommon::MacroOnBack::Mode::Off};
    VideoCommon::MacroOnBack::Ownership owner{Regs::NUM_REGS};
    VideoCommon::MacroOnBack::FrontEscapes escapes;
    VideoCommon::MacroOnBack::PlanTable plans;
    u32 verify_count{};
};
struct Maxwell3D::BackMacroState {
    bool valid{};
    u64 generation{};
    std::vector<u32> code;
    std::vector<TuringMacroInterpreter::Instruction> decoded;
    VideoCommon::MacroOnBack::EscapeLog escapes;
};
struct Maxwell3D::BackCallHead {
    Maxwell3D* engine;
    Core::System* system;
    BackMacroState* back;
    u32 start, writes, parameters, verify;
};
struct Maxwell3D::OwnerEnv {
    Maxwell3D& engine;
    VideoCommon::GpuSplit& split;
    void Wait(u64, VideoCommon::MacroOnBack::WaitReason) { throw std::runtime_error("unexpected ownership wait"); }
};
inline VideoCommon::DrawPathStats::WriteOutcome Maxwell3D::FrontWrite(VideoCommon::GpuSplit& split,FrontState& fs,u32 method,u32 value,bool last,bool macro_write) {
    if (macro_write) { emitted.push_back(value); fs.macro_wrote=true; split.MacroWrite(this,method,value); }
    else split.Method(this,method,value,last,nullptr);
    return VideoCommon::DrawPathStats::WriteOutcome::ExecutableSent;
}
inline Maxwell3D::Maxwell3D() : EngineInterface{EngineTypes::Maxwell3D}, state_owner{std::make_unique<FrontState>()}, state{*state_owner} {
    macro_writes_may_sink = true;
    inline_run_method = MAXWELL3D_REG_INDEX(inline_data);
}
inline Maxwell3D::~Maxwell3D() = default;
inline void Maxwell3D::ApplyQuietMacroWrite(u32 method, u32 value) { state.regs[method] = value; }
inline void Maxwell3D::ApplyQuietMacroWrites(std::span<const u64> writes) {
    for (const u64 write : writes) {
        ApplyQuietMacroWrite(static_cast<u32>(write >> 32), static_cast<u32>(write));
    }
}
}

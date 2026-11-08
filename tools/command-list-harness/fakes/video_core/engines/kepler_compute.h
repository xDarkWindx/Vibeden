// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "video_core/engines/front_macro_fixture.h"
namespace Tegra::Engines {
class KeplerCompute : public EngineInterface {
public:
    struct FrontState {
        std::array<u32,0x1000> registers{};
        std::optional<u32> executing_macro;
        std::vector<u32> parameters;
    } state;
    bool native_mode{true};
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
    void CallMethod(Core::System&,u32,u32,bool) override {}
    void CallMultiMethod(Core::System&,u32,const u32*,u32,u32) override {}
};
}

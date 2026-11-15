// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "video_core/engines/front_macro_fixture.h"
namespace Tegra::Engines {
class Maxwell3D : public EngineInterface {
public:
    struct Regs {
        static constexpr u32 NUM_REGS=0xe00;
        enum class ShadowRamControl { Track, TrackWithFilter, Replay };
        struct { u32 offset, buffer[16]; } const_buffer;
        u32 inline_data, draw_inline_index;
        struct { u32 even; } inline_index_2x16;
        struct { u32 index0; } inline_index_4x8;
        u32 shadow_ram_control;
        struct { u32 instruction_ptr, instruction, start_address, start_address_ptr; } load_mme;
        u32 falcon[5], shadow_scratch;
    };
    struct FrontState {
        std::array<u32, Regs::NUM_REGS> regs{}, shadow{};
        Regs::ShadowRamControl control{};
        u32 executing_macro{};
        std::vector<u32> parameters;
        bool draw_pending{true}, instance_pending{true}, macro_wrote{};
    } state;
    MemoryManager memory_manager;
    HarnessMacroEngine macro;
    HarnessDraw draw_manager;
    TuringMacroInterpreter native_interpreter;
    std::array<u32,128> positions{};
    std::bitset<Regs::NUM_REGS> execution_mask;
    std::vector<u32> emitted;
    std::function<void()> before_consume;
    bool FrontRunsMacros();
    FrontState& Front(Core::System&,VideoCommon::GpuSplit&) { if(before_consume) { auto hook=std::move(before_consume); before_consume={}; hook(); } return state; }
    HarnessMacroEngine& GetNativeMacroEngine() { return macro; }
    std::span<u32> GetNativeMacroPositions() { return positions; }
    void FrontCallMethod(Core::System&,VideoCommon::GpuSplit&,u32,u32,bool);
    void FrontCallMultiMethod(Core::System&,VideoCommon::GpuSplit&,u32,const u32*,u32,u32);
    void FrontRunMacro(Core::System&,VideoCommon::GpuSplit&,FrontState&);
    void FrontWrite(VideoCommon::GpuSplit& split,FrontState& fs,u32 method,u32 value,bool last,bool macro_write) {
        if (macro_write) { emitted.push_back(value); fs.macro_wrote=true; split.MacroWrite(this,method,value); }
        else split.Method(this,method,value,last,nullptr);
    }
    static bool FrontHandledOutsideDrawManager(u32) { return false; }
    bool ReadMacroMemory(u64,std::span<u32>) { throw std::runtime_error("unexpected macro DMA"); }
    // MD: the notes of the front (the real ones are tested by tools/cq-harness and frame-stats-harness).
    void NoteFrontEntry(VideoCommon::GpuSplit&,const u32*,u32,const u32*,u32) {}
    void FinishFrontMacro(Core::System&) {}
    void CallMethod(Core::System&,u32,u32,bool) override {}
    void CallMultiMethod(Core::System&,u32,const u32*,u32,u32) override {}
};
}
#define MAXWELL3D_REG_INDEX(field_name) (offsetof(Tegra::Engines::Maxwell3D::Regs, field_name) / sizeof(u32))

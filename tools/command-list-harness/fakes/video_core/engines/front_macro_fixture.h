// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <bitset>
#include <functional>
#include <optional>
#include <stdexcept>
#include <vector>
#include "video_core/macro_turing.h"
#include "video_core/gpu_split.h"
#include "video_core/engines/engine_interface.h"
namespace Tegra::Engines {
// Storage and hardware collaborators only. Parameter accumulation, macro completion and the
// native interpreter are real production bodies (extract.py); no replacement macro consumer.
struct HarnessMacroEngine {
    bool native_turing{true}, native_execution_failed{};
    u32 native_code_generation{};
    std::vector<u32> native_code;
    std::vector<TuringMacroInterpreter::Instruction> native_decoded_code;
    void ClearCode(u32) { throw std::runtime_error("unexpected macro upload"); }
    void AddCode(u32, u32) { throw std::runtime_error("unexpected macro upload"); }
};
struct HarnessUpload { void FlushPartial() {} };
struct HarnessDraw {
    static bool IsInstanceLoopMethod(u32) { return false; }
    template <typename T> void DrawDeferred(T&) {}
};
using DrawManager = HarnessDraw;
}

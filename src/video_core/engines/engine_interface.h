// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <bitset>
#include <limits>
#include <vector>

#include "common/common_types.h"
#include "video_core/inline_upload_runs.h"

namespace Core {
class System;
}

namespace Tegra::Engines {

enum class EngineTypes : u32 {
    Nv01Timer,
    KeplerCompute,
    Maxwell3D,
    Fermi2D,
    MaxwellDMA,
    KeplerMemory,
};

class EngineInterface {
public:
    virtual ~EngineInterface() = default;

    /// The engine's class, set by each engine's constructor. The build has no RTTI (/GR-, -fno-rtti), so a
    /// dynamic_cast on an engine throws std::__non_rtti_object at run time (N2, docs/critical-path-study.md 10.174).
    const EngineTypes engine_type;

    /// Write the value to the register identified by method.
    virtual void CallMethod(Core::System& system, u32 method, u32 method_argument, bool is_last_call) = 0;

    /// Write multiple values to the register identified by method.
    virtual void CallMultiMethod(Core::System& system, u32 method, const u32* base_start, u32 amount, u32 methods_pending) = 0;

    /// Consecutive macro writes to `inline_run_method`, executed together in order.
    virtual void CallMacroRun(Core::System& system, u32 method, const u32* words, u32 count) {
        for (u32 i = 0; i < count; ++i) {
            CallMethod(system, method, words[i], true);
        }
    }

    /// inline_upload_runs=run (docs/draw-path-plan.md 32.199), the back thread with the GPU thread split: a macro write of
    /// `method` whose next ring entry is the same engine's macro write of the same method, asked right before the call.
    /// Hold: the engine's upload keeps the word, and the call is made as a non-last one; anything else, as before.
    virtual VideoCommon::InlineUploadRuns::Hold HoldMacroWord(u32 method) {
        (void)method;
        return VideoCommon::InlineUploadRuns::Hold::NotPort;
    }

    void ConsumeSink(Core::System& system) {
        if (!method_sink.empty()) {
            ConsumeSinkImpl(system);
        }
    }

    std::bitset<(std::numeric_limits<u16>::max)()> execution_mask{};
    bool macro_writes_may_sink{};
    u32 inline_run_method{~u32{0}};
    std::vector<std::pair<u32, u32>> method_sink{};
    GPUVAddr current_dma_segment;
    bool current_dirty{};
    /// The channel's native macro failure flags (NativeMacroContext), if any. On one GPU thread
    /// DmaPusher clears them after each method; with the GPU thread split (gpu_split.h) the back
    /// thread does, after each method it executes, so a failure skips the same draws.
    using NativeFailureFlags = std::array<bool*, 2>;
    NativeFailureFlags native_failure_flags{};
protected:
    explicit EngineInterface(EngineTypes engine_type_) noexcept : engine_type{engine_type_} {}

    virtual void ConsumeSinkImpl(Core::System& system) {
        for (auto [method, value] : method_sink) {
            CallMethod(system, method, value, true);
        }
        method_sink.clear();
    }
};

} // namespace Tegra::Engines

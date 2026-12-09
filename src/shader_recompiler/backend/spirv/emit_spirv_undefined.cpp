// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstdlib>

#include "common/logging.h"
#include "shader_recompiler/backend/spirv/emit_spirv_instructions.h"
#include "shader_recompiler/backend/spirv/spirv_emit_context.h"

namespace Shader::Backend::SPIRV {
namespace {
// Registers read before any write are zero rather than OpUndef, matching NVIDIA hardware
// semantics (ported from zortos293/lichii emit_spirv_undefined.cpp). Shaders whose glow or
// post-processing pass exits before writing a colour channel can otherwise leave undefined
// register values in output pixels. EDEN_NX2_UNDEF_ZERO=0 restores OpUndef emission.
bool UndefIsZero() {
    static const bool zero = [] {
        const char* const value = std::getenv("EDEN_NX2_UNDEF_ZERO");
        const bool enabled = value == nullptr || value[0] != '0';
        if (!enabled) {
            LOG_INFO(Shader_SPIRV, "EDEN_NX2_UNDEF_ZERO=0: emitting OpUndef for undefined values");
        }
        return enabled;
    }();
    return zero;
}
} // Anonymous namespace

Id EmitUndefU1(EmitContext& ctx) {
    return UndefIsZero() ? ctx.false_value : ctx.OpUndef(ctx.U1);
}

Id EmitUndefU8(EmitContext&) {
    throw NotImplementedException("SPIR-V Instruction {}", __func__);
}

Id EmitUndefU16(EmitContext&) {
    throw NotImplementedException("SPIR-V Instruction {}", __func__);
}

Id EmitUndefU32(EmitContext& ctx) {
    return UndefIsZero() ? ctx.u32_zero_value : ctx.OpUndef(ctx.U32[1]);
}

Id EmitUndefU64(EmitContext&) {
    throw NotImplementedException("SPIR-V Instruction {}", __func__);
}

} // namespace Shader::Backend::SPIRV

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Switch 2 task and mesh programs (B4, docs/native-shader-gaps.md S15.37). The stage buffer accesses are refused until
// the task and mesh emission lands (step 5); no program reaches them before the stages are produced (step 6).

#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/backend/spirv/emit_spirv_instructions.h"
#include "shader_recompiler/backend/spirv/spirv_emit_context.h"
#include "shader_recompiler/exception.h"

namespace Shader::Backend::SPIRV {

Id EmitIsbeRead(EmitContext&, Id) {
    throw NotImplementedException("SPIR-V task and mesh stage buffer read");
}

void EmitIsbeWriteAttribute(EmitContext&, Id, Id) {
    throw NotImplementedException("SPIR-V task and mesh stage buffer attribute write");
}

void EmitIsbeWriteMapU8(EmitContext&, Id, Id) {
    throw NotImplementedException("SPIR-V task and mesh stage buffer map write");
}

void EmitIsbeWriteMapU32(EmitContext&, Id, Id) {
    throw NotImplementedException("SPIR-V task and mesh stage buffer map write");
}

} // namespace Shader::Backend::SPIRV

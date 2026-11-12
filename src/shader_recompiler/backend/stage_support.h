// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "shader_recompiler/exception.h"
#include "shader_recompiler/stage.h"

namespace Shader::Backend {

/// B4 (docs/native-shader-gaps.md S15.37): the Switch 2 task and mesh stages have a SPIR-V backend only. A backend
/// without them refuses at its entry, before any switch over the stage can fall into an older stage's default.
inline void RefuseTaskAndMesh(Stage stage, const char* backend) {
    if (stage == Stage::Task || stage == Stage::Mesh) {
        throw NotImplementedException("{} has no {} stage", backend, stage == Stage::Task ? "task" : "mesh");
    }
}

} // namespace Shader::Backend

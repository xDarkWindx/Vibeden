// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "shader_recompiler/degradation.h"
#include "shader_recompiler/environment.h"
#include "shader_recompiler/frontend/ir/basic_block.h"

namespace Shader::Maxwell {

/// Translates [location_begin, location_end) into `block`. What the translation gives up is recorded in `degradations`
/// (the program's Info::degradations; docs/architecture-plan.md 12.6, R4).
void Translate(Environment& env, IR::Block* block, u32 location_begin, u32 location_end, Degradations& degradations);

} // namespace Shader::Maxwell

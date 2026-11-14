// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>

#include "common/common_types.h"
#include "shader_recompiler/environment.h"
#include "shader_recompiler/frontend/ir/basic_block.h"
#include "shader_recompiler/frontend/ir/value.h"
#include "shader_recompiler/ir_opt/global_memory/storage_info.h"

// Unit 1 of GlobalMemoryToStorageBufferPass (docs/architecture-plan.md 12.6.7, R7): the address of a global memory
// instruction and the constant buffer pointer it comes from, with the NVN bias and without it.
namespace Shader::Optimization::GlobalMemory {

/// The global memory family of an instruction (global_memory_opcodes.h).
bool IsGlobalMemory(const IR::Inst& inst);
bool IsGlobalMemoryWrite(const IR::Inst& inst);

struct LowAddrInfo {
    IR::U32 value;
    s32 imm_offset;
};

std::optional<LowAddrInfo> TrackLowAddress(IR::Inst* inst);

void CollectStorageBuffers(IR::Block& block, IR::Inst& inst, StorageInfo& info, Environment& env,
                           bool table_pointers, bool phase_two);

} // namespace Shader::Optimization::GlobalMemory

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <boost/container/small_vector.hpp>

#include "common/common_types.h"
#include "shader_recompiler/environment.h"
#include "shader_recompiler/frontend/ir/program.h"
#include "shader_recompiler/ir_opt/global_memory/storage_info.h"
#include "shader_recompiler/storage_write_extent.h"

// Unit 3 of GlobalMemoryToStorageBufferPass (docs/architecture-plan.md 12.6.7, R7): the write extent of the stores to
// each storage buffer (docs/gpu-contract-inventory.md 7.9.26).
namespace Shader::Optimization::GlobalMemory {

/// What the stores to one storage buffer prove, together.
struct BufferWriteProof {
    StorageWriteExtent extent;
    StorageWriteProof reason{StorageWriteProof::NotWritten};
    u32 detail{};
};

small_vector<BufferWriteProof, 16> ProveWriteExtents(const StorageInfo& info, Environment& env,
                                                     const IR::Program& program);

} // namespace Shader::Optimization::GlobalMemory

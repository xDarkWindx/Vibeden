// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2021 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstddef>
#include <optional>
#include <unordered_set>

#include <boost/container/small_vector.hpp>

#include "common/common_types.h"
#include "shader_recompiler/frontend/ir/value.h"
#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/ir_opt/global_memory/storage_info.h"
#include "shader_recompiler/shader_info.h"
#include "shader_recompiler/stage.h"

// Unit 2 of GlobalMemoryToStorageBufferPass (docs/architecture-plan.md 12.6.7, R7): pointer arrays and tables, phases 1
// and 2 of M17 (docs/gpu-contract-inventory.md 7.9.42, 7.9.46 and 7.9.48), and the storage buffer budget of a stage.
namespace Shader::Optimization::GlobalMemory {

std::optional<StorageBufferAddr> TableEntryCandidate(const IR::Inst& load);

void CollectPointerSlots(u32 index, const IR::Value& offset, small_vector<StorageBufferAddr, 16>& slots,
                         std::unordered_set<const IR::Inst*>& visited, DynamicLeaf& declared, u32 indirect);

void DynamicTableEntries(const IR::Inst& load, u32& dropped, DynamicLeaf& declared);

size_t StorageBufferLimit(const HostTranslateInfo& host_info, Stage stage);

void BindPhaseTwoCandidates(StorageInfo& info, size_t limit, Info& program_info,
                            bool use_dynamic_pool = false);

} // namespace Shader::Optimization::GlobalMemory

// SPDX-FileCopyrightText: Copyright 2020 yuzu Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>

#include "common/common_types.h"

namespace Common {

struct MemoryInfo {
    u64 TotalPhysicalMemory{};
    u64 TotalSwapMemory{};
};

/**
 * Gets the memory info of the host system
 * @return Reference to a MemoryInfo struct with the physical and swap memory sizes in bytes
 */
[[nodiscard]] const MemoryInfo& GetMemInfo();

#ifdef _WIN32
/// Lote A (docs/architecture-plan.md 14, A6): the commit still available to the system (GlobalMemoryStatusEx
/// ullAvailPageFile), or nothing when the call fails. Allocation free.
[[nodiscard]] std::optional<u64> GetSystemCommitRoom();

/**
 * VirtualAlloc, but at the commit limit (ERROR_COMMITMENT_LIMIT and its kin) it waits 50 ms and tries again for up to 5 s
 * (common/commit_wait.h). Other errors return at once. Returns the VirtualAlloc result; on failure nullptr with the last
 * error left in GetLastError(). `alloc_type` and `protect` are the DWORDs of VirtualAlloc. `quiet`: no log, for callers
 * inside a vectored exception handler.
 */
[[nodiscard]] void* CommitPagesWaiting(void* address, u64 bytes, unsigned long alloc_type, unsigned long protect,
                                       bool quiet = false);

/// Installs (once) the std::new_handler that gives operator new the same wait at the commit limit, then throws
/// std::bad_alloc: a handler that returned without freeing memory would be asked forever. The state is thread_local.
void InstallCommitLimitNewHandler();
#endif

} // namespace Common

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstring>
#include <shared_mutex>
#include <vector>
#include <optional>
#include "common/common_types.h"
namespace Tegra {
class MemoryManager { public:
    std::vector<u8> data = std::vector<u8>(65536);
    std::shared_mutex mutex;
    u64 generation{1};
    unsigned guest_reads{};
    bool IsShuttingDown() const { return false; }
    // docs/draw-path-plan.md 32.202: a native channel (the fixture's channel state is native_abi) unless a case says not.
    bool native_tiling{true};
    bool UsesNativeTiling() const { return native_tiling; }
    std::optional<DAddr> GpuToCpuAddress(u64 a) const { return a; }
    u64 GetID() const { return 1; }
    // Acquire answer (draw-path-plan 30.2): the syncpoint shim is not modelled.
    bool OverlapsSyncpointShim(u64,u64) const noexcept { return false; }
    u64 CommandMapGeneration() const { return generation; }
    std::shared_mutex* CommandMapMutex() { return &mutex; }
    bool IsMemoryDirty(u64,u64) const { return false; }
    // MD (draw-path-plan 14.3): what the front's macro memory read asks of the manager.
    bool IsFullyMappedRange(u64,u64) const { return true; }
    void ReadBlockUnsafe(u64,void*,u64) const {}
    void FlushRegion(u64,u64) const {}
    template<class T> T Read(u64 a) const { T value{}; std::memcpy(&value,data.data()+a,sizeof(T)); return value; }
};
}

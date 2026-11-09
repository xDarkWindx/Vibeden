// SPDX-License-Identifier: GPL-3.0-or-later
// The sinks' Update() reaches PoolMapper; the cleanup tests never call it, so the cloud harness links this stub
// instead of pool_mapper.cpp (which needs fmt 10 and the kernel headers).
#include "audio_core/renderer/memory/pool_mapper.h"

namespace AudioCore::Renderer {
bool PoolMapper::TryAttachBuffer(BehaviorInfo::ErrorInfo&, AddressInfo&, const CpuAddr, const u64) const {
    return false;
}
} // namespace AudioCore::Renderer

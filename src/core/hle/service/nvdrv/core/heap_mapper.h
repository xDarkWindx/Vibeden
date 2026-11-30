// SPDX-FileCopyrightText: 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <memory>

#include "common/common_types.h"
#include "core/device_memory_manager.h"

namespace Tegra::Host1x {
class Host1x;
} // namespace Tegra::Host1x

namespace Service::Nvidia::NvCore {

class HeapMapper {
public:
    HeapMapper(VAddr start_vaddress, DAddr start_daddress, size_t size, Core::Asid asid,
               Tegra::Host1x::Host1x& host1x);
    ~HeapMapper();

    bool IsInBounds(VAddr start, size_t size) const {
        VAddr end = start + size;
        return start >= m_vaddress && end <= (m_vaddress + m_size);
    }

    DAddr Map(VAddr start, size_t size);

    void Unmap(VAddr start, size_t size);

    /// docs/critical-path-study.md 10.23 (E1-A-B2): runs, in order and once, the Unmap requests every live mapper held
    /// since phase 1. Called after phase 4, after the GMMU and VA allocator drains and before the SMMU's (its bodies'
    /// SMMU unmaps run at once then); returns how many ran.
    static std::size_t DrainDeferredUnmaps();

    DAddr GetRegionStart() const {
        return m_daddress;
    }

    size_t GetRegionSize() const {
        return m_size;
    }

private:
    /// Unmap's body, with m_guard held: run at once or by DrainDeferredUnmaps.
    void UnmapLocked(VAddr start, size_t size);

    struct HeapMapperInternal;
    VAddr m_vaddress;
    DAddr m_daddress;
    size_t m_size;
    Core::Asid m_asid;
    std::unique_ptr<HeapMapperInternal> m_internal;
};

} // namespace Service::Nvidia::NvCore

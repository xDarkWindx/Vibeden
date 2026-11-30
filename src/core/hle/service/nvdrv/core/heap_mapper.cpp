// SPDX-FileCopyrightText: 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <mutex>

#include "common/range_sets.h"
#include "common/range_sets.inc"
#include "core/deferred_unmaps.h"
#include "core/hle/service/nvdrv/core/heap_mapper.h"
#include "video_core/host1x/host1x.h"

namespace Service::Nvidia::NvCore {

namespace {
/// docs/critical-path-study.md 10.23: every live mapper (one per session with a preallocated heap), so that the drain
/// reaches each one. Never destroyed: a mapper may outlive the static destructors' order (it is owned by the container).
Core::DeferredUnmapOwners<HeapMapper>& DeferredOwners() {
    static auto* const owners = new Core::DeferredUnmapOwners<HeapMapper>();
    return *owners;
}
} // namespace

struct HeapMapper::HeapMapperInternal {
    HeapMapperInternal(Tegra::Host1x::Host1x& host1x) : m_device_memory{host1x.MemoryManager()} {}
    ~HeapMapperInternal() = default;

    Common::RangeSet<VAddr> m_temporary_set;
    Common::OverlapRangeSet<VAddr> m_mapped_ranges;
    Tegra::MaxwellDeviceMemoryManager& m_device_memory;
    std::mutex m_guard;

    struct DeferredUnmap {
        VAddr start;
        size_t size;
    };
    /// 10.23: the held Unmap requests. Their ranges stay in m_mapped_ranges (and in the SMMU) until the drain, so a Map
    /// of the same VAddr in phase 1 finds them mapped and does not map the same fixed DAddr again.
    Core::DeferredUnmapQueue<DeferredUnmap> m_deferred_unmaps;
};

HeapMapper::HeapMapper(VAddr start_vaddress, DAddr start_daddress, size_t size, Core::Asid asid,
                       Tegra::Host1x::Host1x& host1x)
    : m_vaddress{start_vaddress}, m_daddress{start_daddress}, m_size{size}, m_asid{asid} {
    m_internal = std::make_unique<HeapMapperInternal>(host1x);
    DeferredOwners().Add(this);
}

HeapMapper::~HeapMapper() {
    DeferredOwners().Remove(this);
    // 10.23: a held Unmap left its range in m_mapped_ranges, so the walk below unmaps it once; the request itself is
    // dropped without running (not counted as dropped: its effect is not lost).
    m_internal->m_deferred_unmaps.Discard();
    // Unmap whatever has been mapped.
    m_internal->m_mapped_ranges.ForEach([this](VAddr start_addr, VAddr end_addr, s32 count) {
        const size_t sub_size = end_addr - start_addr;
        const size_t offset = start_addr - m_vaddress;
        m_internal->m_device_memory.Unmap(m_daddress + offset, sub_size);
    });
}

DAddr HeapMapper::Map(VAddr start, size_t size) {
    std::scoped_lock lk(m_internal->m_guard);
    // Add the mapping range to a temporary range set.
    m_internal->m_temporary_set.Clear();
    m_internal->m_temporary_set.Add(start, size);

    // Remove anything that's already mapped from the temporary range set.
    m_internal->m_mapped_ranges.ForEachInRange(
        start, size, [this](VAddr start_addr, VAddr end_addr, s32) {
            m_internal->m_temporary_set.Subtract(start_addr, end_addr - start_addr);
        });

    // Map anything that has not been mapped yet.
    m_internal->m_temporary_set.ForEach([this](VAddr start_addr, VAddr end_addr) {
        const size_t sub_size = end_addr - start_addr;
        const size_t offset = start_addr - m_vaddress;
        m_internal->m_device_memory.Map(m_daddress + offset, m_vaddress + offset, sub_size, m_asid);
    });

    // Add the mapping range to the split map, to register the map and overlaps.
    m_internal->m_mapped_ranges.Add(start, size);
    m_internal->m_temporary_set.Clear();
    return m_daddress + static_cast<DAddr>(start - m_vaddress);
}

void HeapMapper::Unmap(VAddr start, size_t size) {
    std::scoped_lock lk(m_internal->m_guard);
    // 10.23 (E1-A-B2): from phase 1 to the drain the range stays mapped and counted, for a GPFIFO still being fetched;
    // counted in flight while the body runs, so phase 1's entry waits for it.
    const auto body = m_internal->m_deferred_unmaps.DeferOrEnter({start, size});
    if (!body) {
        return;
    }
    UnmapLocked(start, size);
}

std::size_t HeapMapper::DrainDeferredUnmaps() {
    return DeferredOwners().DrainAll([](HeapMapper& mapper) {
        std::scoped_lock lk(mapper.m_internal->m_guard);
        return mapper.m_internal->m_deferred_unmaps.Drain(
            [&mapper](const HeapMapperInternal::DeferredUnmap& request) {
                mapper.UnmapLocked(request.start, request.size);
            });
    });
}

void HeapMapper::UnmapLocked(VAddr start, size_t size) {
    // Just subtract the range and whatever is deleted, unmap it.
    m_internal->m_mapped_ranges.Subtract(start, size, [this](VAddr start_addr, VAddr end_addr) {
        const size_t sub_size = end_addr - start_addr;
        const size_t offset = start_addr - m_vaddress;
        m_internal->m_device_memory.Unmap(m_daddress + offset, sub_size);
    });
}

} // namespace Service::Nvidia::NvCore

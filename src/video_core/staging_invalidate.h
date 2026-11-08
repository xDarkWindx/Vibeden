// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

// Immutable CPU-visibility descriptor of a download staging allocation (inventory 7.7.4/7.7.5).
//
// The descriptor is built once, on the thread that creates the buffer, from allocator facts, and is
// copied by value into every StagingBufferRef. Invalidating before a CPU read then needs neither the
// pool's entry vector nor the allocator (VMA is created EXTERNALLY_SYNCHRONIZED), so the fence thread
// can do it while the preparation thread creates and collects other entries.
//
// Nothing here includes Vulkan or the logger: the Vulkan call and the fatal path are supplied by the
// caller (`Api`), so the same code runs in production and in tools/frame-stats-harness.
namespace VideoCommon {

/// What the allocator reports about one allocation (VmaAllocationInfo2 + memory property flags).
template <class Memory>
struct AllocationFacts {
    Memory memory{};                  ///< the VkDeviceMemory object
    std::uint64_t offset = 0;         ///< of the allocation inside `memory` (0 when dedicated)
    std::uint64_t size = 0;           ///< size of the allocation, not rounded
    std::uint64_t block_size = 0;     ///< size of the whole `memory` object (== size when dedicated)
    std::uint32_t memory_type = 0;
    bool dedicated = false;
    bool host_visible = false;        ///< mapped
    bool coherent = false;            ///< HOST_COHERENT
};

template <class Memory>
struct InvalidateDescriptor {
    enum class State : std::uint8_t {
        Absent,      ///< never built (stream buffer, upload/device-local refs): reading is a bug
        Coherent,    ///< nothing to invalidate
        NonCoherent, ///< invalidate [offset, offset + size) of `memory`
    };

    State state = State::Absent;
    std::uint32_t memory_type = 0;
    Memory memory{};
    std::uint64_t offset = 0; ///< absolute inside `memory` (not StagingBufferRef::offset)
    std::uint64_t size = 0;   ///< rounded to the atom and clamped to the end of `memory`
};

[[nodiscard]] constexpr bool IsPow2(std::uint64_t value) noexcept {
    return value != 0 && (value & (value - 1)) == 0;
}

/// Mirrors VmaAllocator_T::GetFlushOrInvalidateRange of VMA v3.3.0 (vk_mem_alloc.h:14895-14946) for a whole
/// allocation (offset 0, VK_WHOLE_SIZE): the allocation offset is added for a block, the size is rounded up to
/// nonCoherentAtomSize and clamped to the end of the VkDeviceMemory object. VMA aligns every allocation of a
/// non-coherent type to the atom (:10361, asserted at :14943), so the padding up to the next atom is not shared.
/// Returns an Absent descriptor, never a guessed one, when the facts do not satisfy those rules.
template <class Memory>
[[nodiscard]] constexpr InvalidateDescriptor<Memory> MakeInvalidateDescriptor(
    const AllocationFacts<Memory>& facts, std::uint64_t atom) noexcept {
    InvalidateDescriptor<Memory> out;
    if (!facts.host_visible || facts.memory == Memory{} || facts.size == 0 || facts.block_size == 0 ||
        facts.offset > facts.block_size || facts.size > facts.block_size - facts.offset) {
        return out;
    }
    if (facts.dedicated && (facts.offset != 0 || facts.block_size != facts.size)) {
        return out;
    }
    out.memory_type = facts.memory_type;
    if (facts.coherent) {
        out.state = InvalidateDescriptor<Memory>::State::Coherent;
        return out;
    }
    if (!IsPow2(atom) || facts.offset % atom != 0 || facts.size > UINT64_MAX - (atom - 1)) {
        out.memory_type = 0;
        return out;
    }
    std::uint64_t size = (facts.size + atom - 1) / atom * atom;
    const std::uint64_t remaining = facts.block_size - facts.offset;
    if (size > remaining) {
        size = remaining;
    }
    out.state = InvalidateDescriptor<Memory>::State::NonCoherent;
    out.memory = facts.memory;
    out.offset = facts.offset;
    out.size = size;
    return out;
}

/// Makes the data the GPU wrote visible to the CPU. The caller guarantees the GPU work already completed.
/// `Api` provides:
///   std::int64_t InvalidateRange(Memory, std::uint64_t offset, std::uint64_t size)   0 on success
///   [[noreturn]] void Fatal(const char* what, std::int64_t code)                      declared invariant failure
/// An absent or inconsistent descriptor and any API error are fatal: the bytes must never be read or
/// announced as downloaded. There is no default "coherent" and no recovery (architecture plan 12.2 b).
template <class Memory, class Api>
void InvalidateForRead(const InvalidateDescriptor<Memory>& descriptor, Api& api) {
    using State = typename InvalidateDescriptor<Memory>::State;
    switch (descriptor.state) {
    case State::Coherent:
        return;
    case State::NonCoherent: {
        if (descriptor.memory == Memory{} || descriptor.size == 0) {
            api.Fatal("download staging invalidation descriptor is inconsistent", 0);
        }
        const std::int64_t result = api.InvalidateRange(descriptor.memory, descriptor.offset, descriptor.size);
        if (result != 0) {
            api.Fatal("vkInvalidateMappedMemoryRanges failed for a download staging buffer", result);
        }
        return;
    }
    case State::Absent:
        break;
    }
    api.Fatal("download staging invalidation descriptor is absent", 0);
}

} // namespace VideoCommon

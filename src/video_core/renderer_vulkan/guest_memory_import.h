// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// docs/unified-memory-plan.md 4 (UM-0): the pure decisions of the guest_memory_import=probe diagnostic. No Vulkan types, so
// they are tested without a driver (src/tests/video_core/guest_memory_import.cpp, run by tools/policy-harness).

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace Vulkan::GuestMemoryImport {

/// VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, written as Vulkan's number so that a drift of the header is caught by the test.
inline constexpr std::uint32_t kHostVisibleBit = 0x2;

/// Block sizes tried by the probe, in bytes (2 MiB, 64 MiB, 1 GiB).
inline constexpr std::array<std::uint64_t, 3> kBlockSizes{{
    std::uint64_t{2} << 20,
    std::uint64_t{64} << 20,
    std::uint64_t{1} << 30,
}};

/// The memory type to import a host pointer into: an index set in both the buffer's memoryTypeBits and the pointer's
/// memoryTypeBits (vkGetMemoryHostPointerPropertiesEXT), below `property_flags.size()` (the device's type count, at most
/// 32). A host-visible type wins over one that is not; among equals the lowest index. nullopt when the sets do not meet.
[[nodiscard]] constexpr std::optional<std::uint32_t> ChooseImportMemoryType(
    std::uint32_t buffer_type_bits, std::uint32_t pointer_type_bits,
    std::span<const std::uint32_t> property_flags) noexcept {
    const std::uint32_t common = buffer_type_bits & pointer_type_bits;
    const std::size_t count = property_flags.size() < 32 ? property_flags.size() : 32;
    std::optional<std::uint32_t> first;
    for (std::size_t i = 0; i < count; ++i) {
        if ((common & (std::uint32_t{1} << i)) == 0) {
            continue;
        }
        if ((property_flags[i] & kHostVisibleBit) != 0) {
            return static_cast<std::uint32_t>(i);
        }
        if (!first) {
            first = static_cast<std::uint32_t>(i);
        }
    }
    return first;
}

/// Whether a host pointer and a size can be handed to vkAllocateMemory as an imported allocation: both multiples of
/// minImportedHostPointerAlignment (a power of two), a non-zero size.
[[nodiscard]] constexpr bool IsImportable(std::uintptr_t pointer, std::uint64_t size,
                                          std::uint64_t alignment) noexcept {
    if (alignment == 0 || (alignment & (alignment - 1)) != 0 || size == 0) {
        return false;
    }
    return (static_cast<std::uint64_t>(pointer) & (alignment - 1)) == 0 && (size & (alignment - 1)) == 0;
}

/// The first offset at which two byte ranges differ, or `size` when they are equal.
[[nodiscard]] inline std::size_t FirstDifference(const std::uint8_t* a, const std::uint8_t* b,
                                                 std::size_t size) noexcept {
    std::size_t i = 0;
    while (i < size && a[i] == b[i]) {
        ++i;
    }
    return i;
}

} // namespace Vulkan::GuestMemoryImport

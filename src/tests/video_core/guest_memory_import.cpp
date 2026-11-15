// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/unified-memory-plan.md 4 (UM-0): the pure decisions of video_core/renderer_vulkan/guest_memory_import.h. Run by
// tools/policy-harness (the [policy-pure] cases) and by the emulator's test target.

#include <array>
#include <catch2/catch_test_macros.hpp>
#include "video_core/renderer_vulkan/guest_memory_import.h"

namespace GMI = Vulkan::GuestMemoryImport;

TEST_CASE("policy guest_memory_import: the import memory type is in both sets, host visible first", "[policy-pure]") {
    // VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT is 1, HOST_VISIBLE 2, HOST_COHERENT 4.
    const std::array<std::uint32_t, 4> flags{1u, 1u | 2u, 2u | 4u, 2u};
    CHECK(GMI::kHostVisibleBit == 2u);
    // Only type 0 is in both sets and it is not host visible: it is still the answer.
    CHECK(GMI::ChooseImportMemoryType(0b0001, 0b0001, flags) == 0u);
    // Types 0 and 1 are in both sets: the host visible one wins over the lower index.
    CHECK(GMI::ChooseImportMemoryType(0b0011, 0b0011, flags) == 1u);
    // Types 1, 2 and 3 are in both sets and all host visible: the lowest index.
    CHECK(GMI::ChooseImportMemoryType(0b1110, 0b1111, flags) == 1u);
    // The sets are intersected, not united: the buffer takes 0 and 2, the pointer 2 and 3.
    CHECK(GMI::ChooseImportMemoryType(0b0101, 0b1100, flags) == 2u);
    // Several candidates and none host visible: the lowest index, not the last.
    const std::array<std::uint32_t, 3> device_only{1u, 1u, 1u};
    CHECK(GMI::ChooseImportMemoryType(0b111, 0b111, device_only) == 0u);
    CHECK(GMI::ChooseImportMemoryType(0b110, 0b111, device_only) == 1u);
    // Disjoint sets: nothing.
    CHECK_FALSE(GMI::ChooseImportMemoryType(0b0011, 0b1100, flags).has_value());
    CHECK_FALSE(GMI::ChooseImportMemoryType(0, 0xFFFFFFFFu, flags).has_value());
    CHECK_FALSE(GMI::ChooseImportMemoryType(0xFFFFFFFFu, 0, flags).has_value());
    // A bit above the device's type count is not a type.
    CHECK_FALSE(GMI::ChooseImportMemoryType(0b10000, 0b10000, flags).has_value());
    CHECK_FALSE(GMI::ChooseImportMemoryType(0xFFFFFFFFu, 0xFFFFFFFFu, std::span<const std::uint32_t>{}).has_value());
    // More flags than a type mask can hold: only the first 32 are types.
    const std::array<std::uint32_t, 33> many{};
    CHECK(GMI::ChooseImportMemoryType(0xFFFFFFFFu, 0xFFFFFFFFu, many) == 0u);
}

TEST_CASE("policy guest_memory_import: a host pointer is importable only with pointer and size aligned", "[policy-pure]") {
    CHECK(GMI::IsImportable(0x10000, 0x200000, 0x1000));
    CHECK(GMI::IsImportable(0, 0x1000, 0x1000));
    CHECK_FALSE(GMI::IsImportable(0x10800, 0x200000, 0x1000)); // pointer
    CHECK_FALSE(GMI::IsImportable(0x10000, 0x200800, 0x1000)); // size
    CHECK_FALSE(GMI::IsImportable(0x10000, 0, 0x1000));        // empty
    CHECK_FALSE(GMI::IsImportable(0x10000, 0x1000, 0));        // no alignment reported
    CHECK_FALSE(GMI::IsImportable(0x10000, 0x3000, 0x3000));   // not a power of two
    CHECK_FALSE(GMI::IsImportable(0, 4, 3));                   // 4 passes the mask of 3, which is not a power of two
    CHECK(GMI::IsImportable(0x10000, 0x10000, 0x10000));
}

TEST_CASE("policy guest_memory_import: block sizes and the first differing byte", "[policy-pure]") {
    CHECK(GMI::kBlockSizes[0] == 2097152u);
    CHECK(GMI::kBlockSizes[1] == 67108864u);
    CHECK(GMI::kBlockSizes[2] == 1073741824u);
    const std::array<std::uint8_t, 8> a{1, 2, 3, 4, 5, 6, 7, 8};
    auto b = a;
    CHECK(GMI::FirstDifference(a.data(), b.data(), a.size()) == a.size());
    b[5] = 0;
    CHECK(GMI::FirstDifference(a.data(), b.data(), a.size()) == 5u);
    b[0] = 9;
    CHECK(GMI::FirstDifference(a.data(), b.data(), a.size()) == 0u);
    CHECK(GMI::FirstDifference(a.data(), b.data(), 0) == 0u);
}

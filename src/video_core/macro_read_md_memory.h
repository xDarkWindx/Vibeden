// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>

#include "video_core/memory_manager.h"

// docs/draw-path-plan.md 14.3 (MD): the part of the Env of video_core/macro_read_md.h that every note shares, over one
// channel's memory manager: the map generation (the key of the memo), the address space (the key of the snapshots) and
// the translation of a GPU page to its device page. Front thread only; it reads the page table the way the front already does for command
// lists, and the mechanism keeps nothing it derived from it without the generation (video_core/map_generation.h).
namespace VideoCommon::MacroReadMd {

struct MemoryTranslate {
    const Tegra::MemoryManager& memory;

    /// The key of the translation memo: the manager's id in the high bits (the memo is shared by the channels) and the
    /// map generation in the low ones. Read before any walk of the table.
    [[nodiscard]] std::uint64_t Generation() const {
        constexpr unsigned kGenerationBits = 40;
        return (std::uint64_t{memory.GetID()} << kGenerationBits) |
               (memory.CommandMapGeneration() & ((std::uint64_t{1} << kGenerationBits) - 1));
    }
    /// The key of the snapshots: the manager's id alone, so that a snapshot taken through one channel's address space
    /// never matches a read through another's (the device addresses are shared, the mappings are not). The map
    /// generation is not in it (14.4).
    [[nodiscard]] std::uint64_t AddressSpace() const {
        return std::uint64_t{memory.GetID()};
    }
    /// The device address of the GPU page at `gpu` (page aligned), if it is mapped.
    [[nodiscard]] std::optional<std::uint64_t> DevicePage(std::uint64_t gpu) const {
        const std::optional<DAddr> device = memory.GpuToCpuAddress(gpu);
        if (!device) {
            return std::nullopt;
        }
        return std::uint64_t{*device};
    }
};

} // namespace VideoCommon::MacroReadMd

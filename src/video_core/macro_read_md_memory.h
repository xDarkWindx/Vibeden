// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <optional>

#include "video_core/memory_manager.h"

// docs/draw-path-plan.md 14.3 (MD): the part of the Env of video_core/macro_read_md.h that every note shares, over one
// channel's memory manager: the map generation (as the key of the memo and of the snapshots) and the translation of a
// GPU page to its device page. Front thread only; it reads the page table the way the front already does for command
// lists, and the mechanism keeps nothing it derived from it without the generation (video_core/map_generation.h).
namespace VideoCommon::MacroReadMd {

struct MemoryTranslate {
    const Tegra::MemoryManager& memory;

    /// The generation of THIS memory manager: the manager's id in the high bits, so that a snapshot of one channel's
    /// address space never matches a read of another's (the device addresses are shared, the mappings are not). Read
    /// before any walk of the table.
    [[nodiscard]] std::uint64_t Generation() const {
        constexpr unsigned kGenerationBits = 40;
        return (std::uint64_t{memory.GetID()} << kGenerationBits) |
               (memory.CommandMapGeneration() & ((std::uint64_t{1} << kGenerationBits) - 1));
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

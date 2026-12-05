// SPDX-FileCopyrightText: Copyright 2023 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/common_types.h"

namespace VideoCore {

/// docs/critical-path-study.md 10.164 with 10.168 GR-B5 (guest_read_protection=verify): what made a read's area need a
/// flush, compared with the owner map. Image: a GPU-modified image not flushed for a read before. Buffer: GPU-written
/// buffer bytes on the read's own pages. BufferBeside: such bytes only elsewhere in the area (an image's area), which the
/// owner map need not have armed on the read's pages.
enum class FlushFound : u8 { Nothing = 0, Image = 1, Buffer = 2, BufferBeside = 3 };

struct RasterizerDownloadArea {
    VAddr start_address;
    VAddr end_address;
    bool preemtive;
    FlushFound found{FlushFound::Nothing}; ///< kept by GPU::OnCPURead, which turns `preemtive` back on after the flush
    bool buffer_only{}; ///< Verify found no image on any page the read could disarm.
    bool clean_for_disarm{}; ///< A preemptive hit or completed download proved the buffer area clean.

    constexpr void ConfirmBufferDisarm(bool clean) noexcept {
        clean_for_disarm = buffer_only && clean;
    }
};

struct ReadFlushStatus {
    bool textures_checked{};
    bool textures_clean{};
    bool buffers_clean{};
    u64 dropped_required_epoch{};

    /// docs/critical-path-study.md 10.234, 10.237 (GR2-B3): clear the cached read area when read traps are active and
    /// either buffers stayed GPU-modified or a tracked texture check left a GPU-modified image. When textures_checked
    /// is false (Blanket), textures_clean is ignored so valid areas are never discarded on the default path.
    [[nodiscard]] constexpr bool ShouldClearCachedArea(bool read_traps) const noexcept {
        return read_traps && (!buffers_clean || (textures_checked && !textures_clean));
    }
};

struct FinishReadResult {
    bool buffers_clean{};  ///< Whole flush area is clean in BufferCache (safe to disarm/cache whole area).
    bool retry_required{}; ///< A required early entry was dropped while an unlisted Gather ran; retry outside lock.
};

} // namespace VideoCore

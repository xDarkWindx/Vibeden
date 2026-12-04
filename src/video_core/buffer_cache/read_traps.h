// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>

#include "common/alignment.h"
#include "common/common_types.h"
#include "common/range_sets.h"
#include "video_core/rasterizer_download_area.h"

// docs/draw-path-plan.md 32.182 (policy native_read_back=trap, experiment; port of the read traps of xLichx 1d471c6,
// src/video_core/buffer_cache/read_trap_tracker.h and BufferCache::GetFlushArea): the buffer cache's side of the read traps
// of a native channel. A GPU write arms its pages instead of queueing a copy for the next fence; the guest's first read of
// an armed page asks the cache, which forgets the trap (the core now keeps a read area there) and answers whether the read
// must flush. Pure: the cache calls these under its mutex; the tests drive them alone (src/tests/video_core/read_traps.cpp).
namespace VideoCommon::ReadTraps {

/// The page size the traps work in (Core::DEVICE_PAGESIZE, the size of a guest page the core protects).
inline constexpr u64 PAGE_SIZE = 4096;

/// Whether the traps act for a channel: the policy at trap and a native channel (one whose GPU writes are not all copied
/// back at fences, BufferCache::AsyncBufferDownloads false). Other channels keep their copies at fences.
[[nodiscard]] constexpr bool Active(bool policy_trap, bool async_buffer_downloads) {
    return policy_trap && !async_buffer_downloads;
}

/// The pages armed and not read since, by the buffer cache. A page in it has no read area of a core made after its arm
/// (each arm of a new part drops the cores' areas, Core::Memory::RasterizerArmReadTraps), so the next read of it reaches
/// the cache. Arming a page already armed tells the core nothing: a buffer the GPU rewrites every frame and the guest
/// never reads costs one arm.
class Tracker {
public:
    /// Arms the pages of [address, address + size). Calls `arm(part_address, part_size)` for each part that was not armed
    /// yet, in address order, and returns the bytes of those parts.
    template <typename Func>
    u64 Arm(DAddr address, u64 size, Func&& arm) {
        if (size == 0) {
            return 0;
        }
        const DAddr begin = Common::AlignDown(address, PAGE_SIZE);
        const DAddr end = Common::AlignUp(address + size, PAGE_SIZE);
        DAddr next = begin;
        u64 armed = 0;
        ranges.ForEachInRange(begin, end - begin, [&](DAddr lower, DAddr upper) {
            if (lower > next) {
                arm(next, lower - next);
                armed += lower - next;
            }
            next = upper > next ? upper : next;
        });
        if (next < end) {
            arm(next, end - next);
            armed += end - next;
        }
        if (armed != 0) {
            ranges.Add(begin, end - begin);
        }
        return armed;
    }

    /// A read of these pages consumed their traps (the core keeps a read area over them), or they left the cache.
    void Forget(DAddr address, u64 size) {
        if (size == 0 || ranges.Empty()) {
            return;
        }
        const DAddr begin = Common::AlignDown(address, PAGE_SIZE);
        const DAddr end = Common::AlignUp(address + size, PAGE_SIZE);
        ranges.Subtract(begin, end - begin);
    }

    [[nodiscard]] bool Armed(DAddr address, u64 size) const {
        return size != 0 && ranges.Intersects(address, size);
    }

private:
    Common::RangeSet<DAddr> ranges;
};

/// docs/critical-path-study.md 10.164 (verify): a flush of `area` for buffer bytes (`on(start, size)` says where they
/// are) found them on the read's own pages, or only beside them.
template <typename On>
[[nodiscard]] VideoCore::FlushFound FoundOnReadPages(DAddr address, u64 size, const VideoCore::RasterizerDownloadArea& area,
                                                     On&& on) {
    const DAddr begin = Common::AlignDown(address, PAGE_SIZE);
    const DAddr end = Common::AlignUp(address + size, PAGE_SIZE);
    if (area.start_address == begin && area.end_address == end) {
        return VideoCore::FlushFound::Buffer;
    }
    return on(begin, end - begin) ? VideoCore::FlushFound::Buffer : VideoCore::FlushFound::BufferBeside;
}

/// The answer to a guest read of [address, address + size) with the traps active: the texture cache's area when it has
/// one (its own `preemtive` says whether its images need a flush), else the read's pages; the read flushes too when the
/// buffer cache holds GPU writes over that area (`buffer_gpu_modified(start, size)`), which the old path left to the
/// fence. The caller forgets the traps of the whole area: the core keeps it and skips later reads inside. `found` says
/// whether those buffer bytes lie on the read's own pages (one more question, only when the area is wider and flushes;
/// docs/critical-path-study.md 10.164 verify).
template <typename GpuModified>
[[nodiscard]] VideoCore::RasterizerDownloadArea ReadArea(DAddr address, u64 size,
                                                         const std::optional<VideoCore::RasterizerDownloadArea>& texture,
                                                         GpuModified&& buffer_gpu_modified) {
    VideoCore::RasterizerDownloadArea area{
        .start_address = Common::AlignDown(address, PAGE_SIZE),
        .end_address = Common::AlignUp(address + size, PAGE_SIZE),
        .preemtive = true,
    };
    if (texture) {
        area = *texture;
    }
    if (area.preemtive && area.end_address > area.start_address &&
        buffer_gpu_modified(static_cast<DAddr>(area.start_address),
                            static_cast<u64>(area.end_address - area.start_address))) {
        area.preemtive = false;
        area.found = FoundOnReadPages(address, size, area, buffer_gpu_modified);
    }
    return area;
}

} // namespace VideoCommon::ReadTraps

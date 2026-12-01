// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/common_types.h"
#include "common/range_sets.h"

// docs/critical-path-study.md 10.159 SB2-B2, accepted in 10.163 section 3 (a deduced defect, valid on today's path too): the
// fence copies committed and not landed yet (BufferCache::async_downloads) clear the GPU-written mark of their bytes when the
// last of them lands. A GPU write marked over those bytes between the commit and the landing would lose its mark, and the next
// fence, which picks what to copy from the mark, would not copy it. This set holds the bytes rewritten after a commit: the
// landing leaves their mark, and the write's own lot takes them to a later fence. The same idea as ReadDownloads::GpuRewrote
// for the read downloads (and the early copies, which are read downloads).
// Pure: the cache calls these under its mutex; the tests drive them alone (src/tests/video_core/fence_rewrites.cpp).
namespace VideoCommon::FenceRewrites {

class Set {
public:
    /// A GPU write marked over [addr, addr + size): the parts with a fence copy in flight (`in_flight`, an OverlapRangeSet
    /// of the copies committed and not landed) are rewritten after that copy. Returns those bytes.
    template <class InFlight>
    u64 NoteGpuWrite(const InFlight& in_flight, DAddr addr, u64 size) {
        if (size == 0 || in_flight.Empty()) {
            return 0;
        }
        u64 bytes = 0;
        in_flight.ForEachInRange(addr, size, [&](DAddr start, DAddr end, s32 count) {
            if (count > 0) {
                rewritten.Add(start, end - start);
                bytes += end - start;
            }
        });
        return bytes;
    }

    /// A write the copy just recorded does not cover (download_lots=positional: one waiting in a lot after the commit's
    /// position) lies over [addr, addr + size).
    void Add(DAddr addr, u64 size) {
        if (size != 0) {
            rewritten.Add(addr, size);
        }
    }

    /// A fence copy of [addr, addr + size) was recorded now: it copies every write marked there before it.
    void Committed(DAddr addr, u64 size) {
        if (size != 0 && !rewritten.Empty()) {
            rewritten.Subtract(addr, size);
        }
    }

    /// The copies in flight over [addr, addr + size) were dropped (ClearDownload, CollectReadCopiesKept): nothing of them
    /// lands, so nothing is left to keep.
    void Dropped(DAddr addr, u64 size) {
        Committed(addr, size);
    }

    /// The last copy in flight over [start, end) landed: `clean(lower, upper)` for the parts no write rewrote since, which
    /// leave the GPU-written mark. The rewritten parts keep it and are forgotten here. Returns the bytes kept.
    template <class Clean>
    u64 Landed(DAddr start, DAddr end, Clean&& clean) {
        if (end <= start) {
            return 0;
        }
        if (rewritten.Empty() || !rewritten.Intersects(start, end - start)) {
            clean(start, end);
            return 0;
        }
        u64 kept = 0;
        DAddr next = start;
        rewritten.ForEachInRange(start, end - start, [&](DAddr lower, DAddr upper) {
            if (lower > next) {
                clean(next, lower);
            }
            kept += upper - lower;
            next = upper;
        });
        if (next < end) {
            clean(next, end);
        }
        rewritten.Subtract(start, end - start);
        return kept;
    }

    [[nodiscard]] bool Empty() const {
        return rewritten.Empty();
    }

private:
    Common::RangeSet<DAddr> rewritten;
};

} // namespace VideoCommon::FenceRewrites

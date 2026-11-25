// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <deque>
#include <utility>
#include <vector>

#include "common/common_types.h"
#include "common/range_sets.h"

// docs/draw-path-plan.md 32.186 (policy native_read_back=trap-async, experiment; after the asynchronous read-back of xLichx
// 1d471c6, BufferCache::RecordReadDownload, FinishReadDownloads, WriteReadDownloads): the read downloads the GPU side
// submitted without waiting, until the reading guest thread lands them. The GPU side records an entry under the buffer
// cache's mutex and goes on; the reader waits for the entry's tick without the mutex, then lands every entry up to it, in
// order, under the mutex. Between the two, what changes the bytes is told here:
//  - GpuRewrote: the GPU wrote them again after the copy. The copy still lands (the bytes as of the read's operation, as the
//    synchronous download gave them), but they stay GPU-modified, for a later read to download the newer ones.
//  - Replaced: guest memory got newer bytes (a CPU write applied, a synchronous download). They do not land.
// Pure: the cache calls these under its mutex; the tests drive them alone (src/tests/video_core/read_downloads.cpp).
namespace VideoCommon::ReadDownloads {

/// One copy of an entry: guest bytes [addr, addr + size) are at `offset` of the entry's staging span.
struct Copy {
    DAddr addr;
    u64 offset;
    u64 size;
};

template <class Staging>
struct Entry {
    u64 tick{};
    Staging staging{};
    std::vector<Copy> copies;
    /// The bytes that still land.
    Common::RangeSet<DAddr> land;
    /// Of those, the bytes that leave the GPU-modified ranges when they land.
    Common::RangeSet<DAddr> clean;

    void AddCopy(DAddr addr, u64 offset, u64 size) {
        copies.push_back(Copy{addr, offset, size});
        land.Add(addr, size);
        clean.Add(addr, size);
    }
};

template <class Staging>
class Queue {
public:
    /// Moves an entry in. Ticks do not go down (the GPU side submits each entry after the one before); an entry with a lower
    /// tick is refused (false, the entry left as it was), and the caller says it.
    [[nodiscard]] bool Push(Entry<Staging>& entry) {
        if (!entries.empty() && entry.tick < entries.back().tick) {
            return false;
        }
        // Moved from (construction only: RangeSet's move assignment in common/range_sets.inc returns nothing).
        entries.push_back(std::move(entry));
        return true;
    }

    /// The GPU wrote [addr, addr + size) after the copies were taken.
    void GpuRewrote(DAddr addr, u64 size) {
        if (size == 0) {
            return;
        }
        for (Entry<Staging>& entry : entries) {
            entry.clean.Subtract(addr, size);
        }
    }

    /// Guest memory over [addr, addr + size) got newer bytes than the copies. Returns the bytes taken out of the landings.
    u64 Replaced(DAddr addr, u64 size) {
        if (size == 0) {
            return 0;
        }
        u64 taken = 0;
        for (Entry<Staging>& entry : entries) {
            entry.land.ForEachInRange(addr, size, [&taken](DAddr lower, DAddr upper) { taken += upper - lower; });
            entry.land.Subtract(addr, size);
            entry.clean.Subtract(addr, size);
        }
        return taken;
    }

    [[nodiscard]] bool Empty() const {
        return entries.empty();
    }
    [[nodiscard]] std::size_t Size() const {
        return entries.size();
    }
    /// The tick of the newest entry (0 when there is none).
    [[nodiscard]] u64 NewestTick() const {
        return entries.empty() ? 0 : entries.back().tick;
    }

    /// Takes out the entries with a tick up to `tick`, oldest first, each given to `land(entry)`. Returns how many.
    template <class Land>
    std::size_t PopUpTo(u64 tick, Land&& land) {
        std::size_t popped = 0;
        while (!entries.empty() && entries.front().tick <= tick) {
            Entry<Staging> entry = std::move(entries.front());
            entries.pop_front();
            land(entry);
            ++popped;
        }
        return popped;
    }

private:
    std::deque<Entry<Staging>> entries;
};

/// Calls `write(addr, offset, size)` for every piece of the entry's copies that still lands, in copy order, and
/// `clean(addr, size)` for every piece that leaves the GPU-modified ranges. Returns the bytes written.
template <class Staging, class Write, class Clean>
u64 Land(const Entry<Staging>& entry, Write&& write, Clean&& clean) {
    u64 written = 0;
    for (const Copy& copy : entry.copies) {
        entry.land.ForEachInRange(copy.addr, copy.size, [&](DAddr lower, DAddr upper) {
            write(lower, copy.offset + (lower - copy.addr), upper - lower);
            written += upper - lower;
        });
    }
    entry.clean.ForEach([&](DAddr lower, DAddr upper) { clean(lower, upper - lower); });
    return written;
}

} // namespace VideoCommon::ReadDownloads

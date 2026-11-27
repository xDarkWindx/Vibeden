// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstddef>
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
    /// The staging bytes the entry holds until it lands.
    u64 staging_bytes{};
    /// docs/draw-path-plan.md 32.188 (trap-early): recorded right after the work that wrote the bytes, for no read yet.
    bool early{};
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

    /// docs/draw-path-plan.md 32.188 (trap-early): calls `fresh(lower, upper)` for the bytes of [addr, addr + size) that an
    /// entry still lands and cleans (copied after the GPU's last write there, no newer guest bytes since): a read finds
    /// them on their way and needs no copy of its own. Pieces of different entries may overlap.
    template <class Fresh>
    void ForEachFresh(DAddr addr, u64 size, Fresh&& fresh) const {
        if (size == 0) {
            return;
        }
        for (const Entry<Staging>& entry : entries) {
            entry.clean.ForEachInRange(addr, size, fresh);
        }
    }

    /// The newest entry that still lands bytes of [addr, addr + size): its tick (0: none) and whether it is early. Landing
    /// up to that tick lands every entry over the range.
    struct Newest {
        u64 tick{};
        bool early{};
    };
    [[nodiscard]] Newest NewestOver(DAddr addr, u64 size) const {
        Newest newest;
        if (size == 0) {
            return newest;
        }
        for (const Entry<Staging>& entry : entries) {
            if (entry.land.Intersects(addr, size)) {
                newest = Newest{entry.tick, entry.early};
            }
        }
        return newest;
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

/// docs/draw-path-plan.md 32.188 (trap-early): the bound of the early copies' staging. A batch of early copies is recorded
/// only while the frame's early bytes stay within kBytesPerFrame and fewer than kMaxEntries entries (early or not) are in
/// flight; past it the batch is dropped (counted by the cache) and those pages download on their read, as trap-async.
struct EarlyBudget {
    static constexpr u64 kBytesPerFrame = u64{8} << 20;
    static constexpr std::size_t kMaxEntries = 64;
    /// The early bytes recorded since the last NewFrame (never above kBytesPerFrame).
    u64 frame_bytes{};

    [[nodiscard]] bool Admits(u64 bytes, std::size_t entries_in_flight) const {
        return entries_in_flight < kMaxEntries && bytes <= kBytesPerFrame - frame_bytes;
    }
    void Take(u64 bytes) {
        frame_bytes += bytes;
    }
    void NewFrame() {
        frame_bytes = 0;
    }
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

/// What LandGuarded did with an entry (docs/critical-path-study.md 10.37.3, 10.40, 10.42; draw-path-plan.md 32.216 D1).
struct GuardedLanding {
    /// Bytes handed to `write`.
    u64 written{};
    /// Bytes of the landing that lie over CPU writes still held (each byte once), and the lowest address of the first piece.
    u64 over_held{};
    DAddr first_over_held{};
    /// An early entry with any byte over a held write: nothing was written or cleaned, the entry's bytes stay GPU-modified.
    bool dropped{};
    /// With `dropped`: the bytes the entry would have landed.
    u64 dropped_bytes{};
};

/// One held byte range, [lower, upper).
struct HeldRange {
    DAddr lower;
    DAddr upper;
};

/// The held writes (pairs of address and size, any order, may overlap or touch) as sorted ranges that neither overlap nor
/// touch, built once per landing: every byte is then in one range or in none, and counted once.
template <class Held>
[[nodiscard]] std::vector<HeldRange> MergeHeld(const Held& held) {
    std::vector<HeldRange> ranges;
    ranges.reserve(held.size());
    for (const auto& [addr, size] : held) {
        if (size != 0) {
            ranges.push_back(HeldRange{addr, addr + size});
        }
    }
    std::sort(ranges.begin(), ranges.end(), [](const HeldRange& a, const HeldRange& b) { return a.lower < b.lower; });
    std::size_t out = 0;
    for (const HeldRange& range : ranges) {
        if (out != 0 && range.lower <= ranges[out - 1].upper) {
            ranges[out - 1].upper = (std::max)(ranges[out - 1].upper, range.upper);
        } else {
            ranges[out++] = range;
        }
    }
    ranges.resize(out);
    return ranges;
}

/// Calls `visit(lower, upper, held)` for the pieces of [lower, upper) in address order, each wholly held (by one range of
/// `merged`, from MergeHeld) or by none. A binary search for the first range, then one sweep: the copies of an entry are
/// not in address order.
template <class Visit>
void SplitByHeld(DAddr lower, DAddr upper, const std::vector<HeldRange>& merged, Visit&& visit) {
    auto it = std::partition_point(merged.begin(), merged.end(), [lower](const HeldRange& r) { return r.upper <= lower; });
    DAddr cursor = lower;
    for (; it != merged.end() && it->lower < upper; ++it) {
        const DAddr begin = (std::max)(it->lower, cursor);
        const DAddr end = (std::min)(it->upper, upper);
        if (begin > cursor) {
            visit(cursor, begin, false);
        }
        visit(begin, end, true);
        cursor = end;
    }
    if (cursor < upper) {
        visit(cursor, upper, false);
    }
}

/// Land() with the CPU writes still held (GPUDirtyMemoryManager::ForEachHeld) taken into account: a landing outside the sync
/// operation does not apply them first, so its older GPU bytes could go over the guest's newer ones.
///  - `entry.early` with any byte over a held write: the entry is dropped whole (no `write`, no `clean`): its bytes stay
///    GPU-modified, so a read of them goes through the sync operation, which applies the held writes first.
///  - otherwise every piece lands except the bytes over a held write (the guest's newer bytes stay); `clean` as in Land.
/// Residue (10.40, declared): a write a Gather already took and the caches have not applied yet is not in `held`.
template <class Staging, class Held, class Write, class Clean>
GuardedLanding LandGuarded(const Entry<Staging>& entry, const Held& held, Write&& write, Clean&& clean) {
    GuardedLanding result;
    const std::vector<HeldRange> merged = MergeHeld(held);
    const auto count_over_held = [&](DAddr lower, DAddr upper, bool is_held) {
        if (is_held) {
            result.first_over_held = result.over_held == 0 ? lower : result.first_over_held;
            result.over_held += upper - lower;
        }
    };
    if (entry.early && !held.empty()) {
        for (const Copy& copy : entry.copies) {
            entry.land.ForEachInRange(copy.addr, copy.size, [&](DAddr lower, DAddr upper) {
                result.dropped_bytes += upper - lower;
                SplitByHeld(lower, upper, merged, count_over_held);
            });
        }
        if (result.over_held != 0) {
            result.dropped = true;
            result.written = 0;
            return result;
        }
        result = GuardedLanding{};
    }
    for (const Copy& copy : entry.copies) {
        entry.land.ForEachInRange(copy.addr, copy.size, [&](DAddr lower, DAddr upper) {
            SplitByHeld(lower, upper, merged, [&](DAddr piece_lower, DAddr piece_upper, bool is_held) {
                count_over_held(piece_lower, piece_upper, is_held);
                if (!is_held) {
                    write(piece_lower, copy.offset + (piece_lower - copy.addr), piece_upper - piece_lower);
                    result.written += piece_upper - piece_lower;
                }
            });
        });
    }
    entry.clean.ForEach([&](DAddr lower, DAddr upper) { clean(lower, upper - lower); });
    return result;
}

} // namespace VideoCommon::ReadDownloads

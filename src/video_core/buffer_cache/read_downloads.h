// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstddef>
#include <deque>
#include <span>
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

/// High-bit tag in TakeReadDownloadTick()/WaitReadDownloadTick()/LandReadDownloads() distinguishing a
/// dedicated side-queue timeline value from a main-queue tick.
inline constexpr u64 kSideTickBit = u64{1} << 63;

/// One copy of an entry: guest bytes [addr, addr + size) are at `offset` of the entry's staging span.
struct Copy {
    DAddr addr;
    u64 offset;
    u64 size;
};

template <class Staging>
struct Entry {
    u64 tick{};
    u64 side_value{}; ///< Non-zero when copied on the dedicated side queue.
    u64 seq{};        ///< Monotonic insertion sequence across main and side queues.
    bool verify_side{};
    Staging verify_staging{};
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
    /// Bytes of an early entry that a waiting reader already relied on (DownloadMemoryForRead): guarded landings
    /// cannot drop these whole while leaving unrequired bytes dropped.
    Common::RangeSet<DAddr> required;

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
        entry.seq = ++next_seq;
        if (entry.side_value != 0 && !entry.verify_side) {
            if (!side_entries.empty() && entry.side_value < side_entries.back().side_value) {
                return false;
            }
            side_entries.push_back(std::move(entry));
            return true;
        }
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
        for (Entry<Staging>& entry : side_entries) {
            entry.clean.Subtract(addr, size);
        }
    }

    /// Guest memory over [addr, addr + size) got newer bytes than the copies. Returns the bytes taken out of the landings.
    u64 Replaced(DAddr addr, u64 size) {
        if (size == 0) {
            return 0;
        }
        u64 taken = 0;
        const auto strip = [&](Entry<Staging>& entry) {
            entry.land.ForEachInRange(addr, size, [&taken](DAddr lower, DAddr upper) { taken += upper - lower; });
            entry.land.Subtract(addr, size);
            entry.clean.Subtract(addr, size);
            entry.required.Subtract(addr, size);
        };
        for (Entry<Staging>& entry : entries) {
            strip(entry);
        }
        for (Entry<Staging>& entry : side_entries) {
            strip(entry);
        }
        return taken;
    }

    [[nodiscard]] bool Empty() const {
        return entries.empty() && side_entries.empty();
    }
    [[nodiscard]] std::size_t Size() const {
        return entries.size() + side_entries.size();
    }
    /// The tick of the newest main entry (0 when there is none).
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
        for (const Entry<Staging>& entry : side_entries) {
            entry.clean.ForEachInRange(addr, size, fresh);
        }
    }

    /// Like ForEachFresh, and marks the served bytes of each early entry as required by a waiting reader so guarded
    /// landings preserve them instead of dropping the entry whole.
    template <class Fresh>
    void ClaimFresh(DAddr addr, u64 size, Fresh&& fresh) {
        if (size == 0) {
            return;
        }
        const auto claim = [&](Entry<Staging>& entry) {
            entry.clean.ForEachInRange(addr, size, [&](DAddr lower, DAddr upper) {
                if (entry.early) {
                    entry.required.Add(lower, upper - lower);
                }
                fresh(lower, upper);
            });
        };
        for (Entry<Staging>& entry : entries) {
            claim(entry);
        }
        for (Entry<Staging>& entry : side_entries) {
            claim(entry);
        }
    }

    /// The newest entry that still lands bytes of [addr, addr + size): its tick (0: none), whether it is early,
    /// and its side_value if it can be waited/landed via the side queue without an overlapping older main entry.
    struct Newest {
        u64 tick{};
        bool early{};
        u64 side_value{};
    };
    [[nodiscard]] Newest NewestOver(DAddr addr, u64 size) const {
        Newest newest;
        if (size == 0) {
            return newest;
        }
        u64 best_main_seq = 0;
        u64 best_main_tick = 0;
        bool best_main_early = false;
        for (const Entry<Staging>& entry : entries) {
            if (entry.land.Intersects(addr, size)) {
                best_main_seq = entry.seq;
                best_main_tick = entry.tick;
                best_main_early = entry.early;
            }
        }
        u64 best_side_seq = 0;
        u64 best_side_val = 0;
        u64 best_side_tick = 0;
        bool best_side_early = false;
        for (const Entry<Staging>& entry : side_entries) {
            if (entry.land.Intersects(addr, size)) {
                best_side_seq = entry.seq;
                best_side_val = entry.side_value;
                best_side_tick = entry.tick;
                best_side_early = entry.early;
            }
        }
        if (best_side_seq > best_main_seq && best_main_seq == 0) {
            return Newest{best_side_tick, best_side_early, best_side_val};
        }
        if (best_main_seq != 0) {
            return Newest{best_main_tick, best_main_early, 0};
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

    /// Takes out side-queue entries with side_value <= `side_value` that do not overlap any older pending main entry.
    template <class Land>
    std::size_t PopSideUpTo(u64 side_value, Land&& land) {
        std::size_t popped = 0;
        while (!side_entries.empty() && side_entries.front().side_value <= side_value) {
            const Entry<Staging>& front = side_entries.front();
            bool blocked_by_main = false;
            if (!entries.empty()) {
                for (const Entry<Staging>& main_e : entries) {
                    if (main_e.seq >= front.seq) {
                        break;
                    }
                    for (const Copy& c : front.copies) {
                        if (main_e.land.Intersects(c.addr, c.size)) {
                            blocked_by_main = true;
                            break;
                        }
                    }
                    if (blocked_by_main) {
                        break;
                    }
                }
            }
            if (blocked_by_main) {
                break;
            }
            Entry<Staging> entry = std::move(side_entries.front());
            side_entries.pop_front();
            land(entry);
            ++popped;
        }
        return popped;
    }

    [[nodiscard]] bool HasSideEntries() const noexcept {
        return !side_entries.empty();
    }

private:
    std::deque<Entry<Staging>> entries;
    std::deque<Entry<Staging>> side_entries;
    u64 next_seq{};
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
    /// docs/critical-path-study.md 10.47, 10.50, 10.222 and 10.223: the landing ran while an unlisted mid-Gather
    /// (GatheringApplies() > 0, ranges not yet published into `held`) was in flight. With `dropped_pending_apply` an
    /// early entry was dropped whole for it (`dropped` is set too; `over_held` stays 0: the unlisted ranges are unknown);
    /// with `landed_pending_apply` any other entry landed anyway (the bytes it wrote may have gone over the guest's
    /// newer ones), and the cache counts and says so.
    bool dropped_pending_apply{};
    bool landed_pending_apply{};
    /// read_landing=batch only (critical-path-study.md 10.163 item 2, LR1): an early entry dropped whole (`dropped` is set
    /// too) because its batch was marked by another entry: no byte of its own lay over a held write and no unlisted
    /// Gather was in flight. The batch is more conservative than the entry landing, never less; this says what it cost.
    bool dropped_for_batch{};
    /// An early entry that hit a drop guard with complete held+applying ranges (`!pending_apply`) while a waiting reader
    /// relied on `entry.required`: only `entry.land & entry.required` (skipping held and published applying writes in
    /// `merged`) landed, only `entry.clean & entry.required` was cleaned, and unrequired bytes stayed dropped
    /// (`dropped_bytes`).
    bool landed_required_only{};
    /// An early entry with `!entry.required.Empty()` was dropped whole because an unlisted mid-Gather (`pending_apply`)
    /// made its bytes unsafe to write: 0 bytes written or cleaned, so the waiting reader retries outside the cache lock.
    bool dropped_required{};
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
    if (held.empty()) {
        return {};
    }
    std::vector<HeldRange> ranges;
    ranges.reserve(held.size());
    bool sorted = true;
    DAddr prev_lower = 0;
    for (const auto& [addr, size] : held) {
        if (size == 0) {
            continue;
        }
        const DAddr upper = addr + size;
        if (!ranges.empty()) {
            if (addr < prev_lower) {
                sorted = false;
            } else if (addr <= ranges.back().upper) {
                ranges.back().upper = (std::max)(ranges.back().upper, upper);
                continue;
            }
        }
        prev_lower = addr;
        ranges.push_back(HeldRange{addr, upper});
    }
    if (sorted || ranges.size() <= 1) {
        return ranges;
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

/// Lands only `entry.required` of a reader-claimed early entry when a guard with complete held+applying ranges
/// (`!pending_apply`) would otherwise drop it whole: skips every byte in `merged` (both visible held writes and
/// published applying ranges), leaves every unrequired byte untouched, and cleans only `entry.clean & entry.required`.
template <class Staging, class Write, class Clean>
GuardedLanding LandRequiredMerged(const Entry<Staging>& entry, const std::vector<HeldRange>& merged, bool pending_apply,
                                  Write&& write_piece, Clean&& clean_piece) {
    GuardedLanding result;
    result.landed_required_only = true;
    result.landed_pending_apply = pending_apply;
    u64 total_land = 0;
    u64 required_land = 0;
    for (const Copy& copy : entry.copies) {
        entry.land.ForEachInRange(copy.addr, copy.size, [&](DAddr lower, DAddr upper) {
            total_land += upper - lower;
            entry.required.ForEachInRange(lower, upper - lower, [&](DAddr req_lower, DAddr req_upper) {
                required_land += req_upper - req_lower;
                SplitByHeld(req_lower, req_upper, merged, [&](DAddr piece_lower, DAddr piece_upper, bool is_held) {
                    if (is_held) {
                        result.first_over_held = result.over_held == 0 ? piece_lower : result.first_over_held;
                        result.over_held += piece_upper - piece_lower;
                        return;
                    }
                    write_piece(piece_lower, copy.offset + (piece_lower - copy.addr), piece_upper - piece_lower);
                    result.written += piece_upper - piece_lower;
                });
            });
        });
    }
    result.dropped_bytes = total_land >= required_land ? total_land - required_land : 0;
    entry.clean.ForEach([&](DAddr lower, DAddr upper) {
        entry.required.ForEachInRange(lower, upper - lower, [&](DAddr req_lower, DAddr req_upper) {
            clean_piece(req_lower, req_upper - req_lower);
        });
    });
    return result;
}

/// Land() with the CPU writes still held (GPUDirtyMemoryManager::ForEachHeld) taken into account: a landing outside the sync
/// operation does not apply them first, so its older GPU bytes could go over the guest's newer ones.
///  - `entry.early` with any byte over a held write: the entry is dropped whole (no `write`, no `clean`): its bytes stay
///    GPU-modified, so a read of them goes through the sync operation, which applies the held writes first.
///  - otherwise every piece lands except the bytes over a held write (the guest's newer bytes stay); `clean` as in Land.
/// Residue (10.40, declared): a write a Gather already took and the caches have not applied yet is not in `held`.
template <class Staging, class Write, class Clean>
GuardedLanding LandGuardedMerged(const Entry<Staging>& entry, const std::vector<HeldRange>& merged, Write&& write,
                                 Clean&& clean);

template <class Staging, class Held, class Write, class Clean>
GuardedLanding LandGuarded(const Entry<Staging>& entry, const Held& held, Write&& write, Clean&& clean) {
    return LandGuardedMerged(entry, MergeHeld(held), write, clean);
}

/// LandGuarded with the held writes already merged (MergeHeld): the batch landing (read_landing=batch) merges its photo once
/// for every entry of the batch.
template <class Staging, class Write, class Clean>
GuardedLanding LandGuardedMerged(const Entry<Staging>& entry, const std::vector<HeldRange>& merged, Write&& write,
                                 Clean&& clean) {
    GuardedLanding result;
    const auto count_over_held = [&](DAddr lower, DAddr upper, bool is_held) {
        if (is_held) {
            result.first_over_held = result.over_held == 0 ? lower : result.first_over_held;
            result.over_held += upper - lower;
        }
    };
    if (entry.early && !merged.empty()) {
        for (const Copy& copy : entry.copies) {
            entry.land.ForEachInRange(copy.addr, copy.size, [&](DAddr lower, DAddr upper) {
                result.dropped_bytes += upper - lower;
                SplitByHeld(lower, upper, merged, count_over_held);
            });
        }
        if (result.over_held != 0 && !entry.required.Empty()) {
            return LandRequiredMerged(entry, merged, false, std::forward<Write>(write), std::forward<Clean>(clean));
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

/// LandGuarded with `pending_apply` signalling an unlisted mid-Gather in flight (Core::DirtyGuardRegistry::GatheringApplies
/// non-zero around the snapshot; published applying ranges live in `held` via SnapshotApplying; critical-path-study.md
/// 10.47 item 1, 10.222 and 10.223): an unlisted Gather's ranges are not in `held`, so the landing cannot tell which bytes
/// inside `entry` or `entry.required` lie over newer CPU writes.
///  - `entry.early` with `pending_apply`: dropped whole, nothing written or cleaned (even if `entry.required` is non-empty,
///    setting `dropped_required` so the waiting reader retries outside the cache lock); `dropped_pending_apply`.
///  - otherwise as LandGuarded, with `landed_pending_apply` set (a read's landing cannot be dropped: its reader waits for
///    the bytes).
template <class Staging, class Held, class Write, class Clean>
GuardedLanding LandGuarded(const Entry<Staging>& entry, const Held& held, bool pending_apply, Write&& write, Clean&& clean) {
    if (!pending_apply) {
        return LandGuarded(entry, held, write, clean);
    }
    GuardedLanding result;
    if (entry.early) {
        for (const Copy& copy : entry.copies) {
            entry.land.ForEachInRange(copy.addr, copy.size,
                                      [&](DAddr lower, DAddr upper) { result.dropped_bytes += upper - lower; });
        }
        result.dropped_required = !entry.required.Empty();
        result.dropped = true;
        result.dropped_pending_apply = true;
        return result;
    }
    result = LandGuarded(entry, held, write, clean);
    result.landed_pending_apply = true;
    return result;
}

/// What the check after a landing found (critical-path-study.md 10.47 item 2, 10.49): the guest's cores are not stopped, so a CPU
/// write can arrive while the bytes are written. Two answers, counted apart:
///  - `raced`: a piece the landing wrote now lies over a write that is held (ForEachHeld after the landing); `raced_bytes` of them
///    (a byte of two overlapping pieces counts twice). The guest's newer bytes were put under by the landing's older ones.
///  - `gather_during`: a Gather began while the landing wrote (the epoch moved, or an apply is pending) and the landing did not
///    already know of one (`pending_at_landing` false): a write may have been taken in the window, crossed or not. Its volume is
///    what the landing wrote, said by the cache.
struct PostLandCheck {
    bool raced{};
    u64 raced_bytes{};
    bool gather_during{};
    [[nodiscard]] bool Any() const {
        return raced || gather_during;
    }
};

/// `written` and `held_after` are lists of (address, size); `epoch_*` the sum of the managers' GatherEpoch before ForEachHeld and
/// after the landing; `pending_after_write` the PendingApplies read after it.
template <class Written>
PostLandCheck CheckAfterLandingMerged(const Written& written, const std::vector<HeldRange>& merged, bool pending_at_landing,
                                      u64 epoch_before, u64 epoch_after, u32 pending_after_write);

template <class Written, class HeldAfter>
PostLandCheck CheckAfterLanding(const Written& written, const HeldAfter& held_after, bool pending_at_landing, u64 epoch_before,
                                u64 epoch_after, u32 pending_after_write) {
    const std::vector<HeldRange> merged = MergeHeld(held_after);
    return CheckAfterLandingMerged(written, merged, pending_at_landing, epoch_before, epoch_after, pending_after_write);
}

/// CheckAfterLanding with the held writes after the landing already merged (the batch merges its second photo once).
template <class Written>
PostLandCheck CheckAfterLandingMerged(const Written& written, const std::vector<HeldRange>& merged, bool pending_at_landing,
                                      u64 epoch_before, u64 epoch_after, u32 pending_after_write) {
    PostLandCheck check;
    if (!merged.empty()) {
        for (const auto& [addr, size] : written) {
            SplitByHeld(addr, addr + size, merged, [&](DAddr lower, DAddr upper, bool is_held) {
                if (is_held) {
                    check.raced = true;
                    check.raced_bytes += upper - lower;
                }
            });
        }
    }
    check.gather_during = !pending_at_landing && (epoch_after != epoch_before || pending_after_write != 0);
    return check;
}

/// What `observe()` of LandObserved returns: the state after the landing.
template <class Held>
struct PostState {
    Held held;
    u64 epoch{};
    u32 pending{};
};

struct LandedChecked {
    GuardedLanding landing;
    PostLandCheck check;
};

/// The whole landing decision of BufferCache::LandReadDownload, pure: LandGuarded with `pending_apply` (unlisted mid-Gather
/// in flight; published applying ranges are in `held`), and, when something was written, the check after it. `written` (a
/// list of (address, size), empty at the call) gets the pieces `write` was given; `observe()` reads the state after the
/// landing (held + published applying writes, the sum of the managers' GatherEpoch, and any unlisted mid-Gather count) and
/// returns a PostState; `retract(addr, size)` is called for each range of `entry.clean` (clipped to `entry.required` when
/// `landed_required_only`) when an early entry's check finds anything: those bytes are not declared landed as the GPU had
/// them (`early_landed` of the cache).
template <class Staging, class Held, class Written, class Write, class Clean, class Observe, class Retract>
LandedChecked LandObserved(const Entry<Staging>& entry, const Held& held, bool pending_apply, u64 epoch_before, Written& written,
                           Write&& write, Clean&& clean, Observe&& observe, Retract&& retract) {
    LandedChecked out;
    out.landing = LandGuarded(
        entry, held, pending_apply,
        [&](DAddr addr, u64 offset, u64 length) {
            write(addr, offset, length);
            written.emplace_back(addr, length);
        },
        clean);
    if (out.landing.dropped || out.landing.written == 0) {
        return out;
    }
    const auto after = observe();
    out.check = CheckAfterLanding(written, after.held, pending_apply, epoch_before, after.epoch, after.pending);
    if (out.check.Any() && entry.early) {
        if (out.landing.landed_required_only) {
            entry.clean.ForEach([&](DAddr lower, DAddr upper) {
                entry.required.ForEachInRange(lower, upper - lower, [&](DAddr req_lower, DAddr req_upper) {
                    retract(req_lower, req_upper - req_lower);
                });
            });
        } else {
            entry.clean.ForEach([&](DAddr lower, DAddr upper) { retract(lower, upper - lower); });
        }
    }
    return out;
}

/// What LandBatchObserved did (critical-path-study.md 10.163 item 2, LR1, read_landing=batch): one LandedChecked per entry, in
/// the order given, and the marks of the batch.
struct BatchLanding {
    std::vector<LandedChecked> entries;
    /// The photo before showed an apply pending (`pending_apply`) or a byte of some entry over a held write: every early
    /// entry of the batch was dropped whole, every other one landed as LandGuarded lands it with that photo.
    bool marked_before{};
    bool pending_apply{};
    /// The check after found a race or a Gather for some entry: every early entry that wrote left `early_landed`.
    bool marked_after{};
    /// The runs each photo held (before merging; 0 for the second when it was not taken) and whether it was taken (only
    /// when some entry wrote, as LandObserved).
    std::size_t held_before{};
    std::size_t held_after{};
    bool observed{};
};

/// The landing of every entry a call pops, with two photos of the CPU writes held instead of two per entry
/// (critical-path-study.md 10.163 item 2, LR1): the entry landing walks every held write of every manager twice per entry,
/// under the buffer cache's lock, on the thread of the guest that reads. The three windows of LandObserved become windows of
/// the batch:
///  - `photo()` (a PostState: held + published applying CPU writes, the sum of the managers' GatherEpoch, `pending` not 0
///    when an unlisted mid-Gather was active around the snapshot) is taken once, before any entry writes. A batch with an
///    unlisted mid-Gather, or with a byte of any entry over a held/applying write, is marked: with `pending_apply` every
///    early entry is dropped whole (setting `dropped_required` if claimed); with `!pending_apply` an early entry with
///    `!entry.required.Empty()` lands only its required bytes skipping `merged`, while unclaimed early entries are dropped
///    whole (`dropped_for_batch` when only the batch had it); every other entry lands without the held/applying bytes
///    (`landed_pending_apply` with an unlisted mid-Gather);
///  - `observe()` is taken once, after the last entry wrote (only when some entry wrote). Each entry that wrote is checked
///    against it (CheckAfterLanding): a write held at any moment between the two photos is held/applying in the second or
///    moved the epoch (a Gather took it), so the check sees it whatever entry it crossed. Any entry's race or Gather marks
///    the batch: every early entry that wrote has its landed `clean` ranges given to `retract(index, addr, size)`.
/// More conservative than the entry landing, never less, with one cost said: a write that arrives between two entries
/// is not skipped by the later one (the entry landing would see it in that entry's own photo); it is caught by the
/// check after, counted as a race, as a write that arrives during one entry's landing is today.
/// `write(index, addr, offset, size)` and `clean(index, addr, size)` take the entry's index in `entries`.
template <class Staging, class Photo, class Write, class Clean, class Observe, class Retract>
BatchLanding LandBatchObserved(std::span<const Entry<Staging>> entries, Photo&& photo, Write&& write, Clean&& clean,
                               Observe&& observe, Retract&& retract) {
    BatchLanding out;
    if (entries.empty()) {
        return out;
    }
    const auto before = photo();
    const std::vector<HeldRange> merged = MergeHeld(before.held);
    out.held_before = before.held.size();
    out.pending_apply = before.pending != 0;
    // Each entry's own bytes over the photo, before any entry writes: an early entry must know whether a later entry
    // marks the batch.
    std::vector<GuardedLanding> own(entries.size());
    bool over_any = false;
    for (std::size_t index = 0; index < entries.size(); ++index) {
        const Entry<Staging>& entry = entries[index];
        GuardedLanding& counted = own[index];
        for (const Copy& copy : entry.copies) {
            entry.land.ForEachInRange(copy.addr, copy.size, [&](DAddr lower, DAddr upper) {
                counted.dropped_bytes += upper - lower;
                SplitByHeld(lower, upper, merged, [&](DAddr piece_lower, DAddr piece_upper, bool is_held) {
                    if (is_held) {
                        counted.first_over_held = counted.over_held == 0 ? piece_lower : counted.first_over_held;
                        counted.over_held += piece_upper - piece_lower;
                    }
                });
            });
        }
        over_any = over_any || counted.over_held != 0;
    }
    out.marked_before = out.pending_apply || over_any;
    out.entries.resize(entries.size());
    std::vector<std::pair<DAddr, u64>> written;
    std::vector<std::size_t> written_end(entries.size());
    for (std::size_t index = 0; index < entries.size(); ++index) {
        const Entry<Staging>& entry = entries[index];
        GuardedLanding& landing = out.entries[index].landing;
        if (entry.early && out.marked_before) {
            if (!out.pending_apply && !entry.required.Empty()) {
                landing = LandRequiredMerged(
                    entry, merged, false,
                    [&](DAddr addr, u64 offset, u64 length) {
                        write(index, addr, offset, length);
                        written.push_back({addr, length});
                    },
                    [&](DAddr addr, u64 length) { clean(index, addr, length); });
                if (own[index].over_held == 0 && landing.dropped_bytes != 0) {
                    landing.dropped_for_batch = true;
                }
            } else {
                landing.dropped = true;
                landing.dropped_bytes = own[index].dropped_bytes;
                landing.dropped_required = !entry.required.Empty();
                if (out.pending_apply) {
                    // As LandGuarded with `pending_apply`: an unlisted mid-Gather is in flight (over_held stays 0).
                    landing.dropped_pending_apply = true;
                } else if (own[index].over_held != 0) {
                    landing.over_held = own[index].over_held;
                    landing.first_over_held = own[index].first_over_held;
                } else {
                    landing.dropped_for_batch = true;
                }
            }
        } else {
            landing = LandGuardedMerged(
                entry, merged,
                [&](DAddr addr, u64 offset, u64 length) {
                    write(index, addr, offset, length);
                    written.push_back({addr, length});
                },
                [&](DAddr addr, u64 length) { clean(index, addr, length); });
            // Only a read's entry lands with an apply pending (an early one was dropped above).
            landing.landed_pending_apply = out.pending_apply;
        }
        written_end[index] = written.size();
    }
    if (written.empty()) {
        return out;
    }
    const auto second = observe();
    out.observed = true;
    out.held_after = second.held.size();
    const std::vector<HeldRange> merged_after = MergeHeld(second.held);
    std::size_t begin = 0;
    for (std::size_t index = 0; index < entries.size(); ++index) {
        LandedChecked& landed = out.entries[index];
        if (!landed.landing.dropped && landed.landing.written != 0) {
            const std::span<const std::pair<DAddr, u64>> pieces(written.data() + begin, written_end[index] - begin);
            landed.check = CheckAfterLandingMerged(pieces, merged_after, out.pending_apply, before.epoch, second.epoch,
                                                   second.pending);
            out.marked_after = out.marked_after || landed.check.Any();
        }
        begin = written_end[index];
    }
    if (out.marked_after) {
        for (std::size_t index = 0; index < entries.size(); ++index) {
            const GuardedLanding& landing = out.entries[index].landing;
            if (entries[index].early && !landing.dropped && landing.written != 0) {
                if (landing.landed_required_only) {
                    entries[index].clean.ForEach([&](DAddr lower, DAddr upper) {
                        entries[index].required.ForEachInRange(lower, upper - lower,
                                                               [&](DAddr req_lower, DAddr req_upper) {
                                                                   retract(index, req_lower, req_upper - req_lower);
                                                               });
                    });
                } else {
                    entries[index].clean.ForEach(
                        [&](DAddr lower, DAddr upper) { retract(index, lower, upper - lower); });
                }
            }
        }
    }
    return out;
}

} // namespace VideoCommon::ReadDownloads

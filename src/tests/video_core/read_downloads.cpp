// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.186 (native_read_back=trap-async): video_core/buffer_cache/read_downloads.h, the read downloads
// in flight between the GPU side's submission and the reader's landing. Run by tools/policy-harness (-O2, ASan+UBSan).

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <optional>
#include <span>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/range_sets.h"
#include "common/range_sets.inc"
#include "core/gpu_dirty_memory_manager.h"
#include "core/landing_write_gate.h"
#include "video_core/buffer_cache/read_downloads.h"

namespace {
namespace RD = VideoCommon::ReadDownloads;
using Entry = RD::Entry<int>;
using Writes = std::vector<std::tuple<u64, u64, u64>>; // addr, offset, size
using Cleans = std::vector<std::pair<u64, u64>>;

Entry MakeEntry(u64 tick, int staging, std::initializer_list<std::pair<u64, u64>> ranges) {
    Entry entry;
    entry.tick = tick;
    entry.staging = staging;
    u64 offset = 0;
    for (const auto& [addr, size] : ranges) {
        entry.AddCopy(addr, offset, size);
        offset += (size + 63) & ~u64{63};
    }
    return entry;
}

bool PushNew(RD::Queue<int>& queue, Entry entry) {
    return queue.Push(entry);
}

std::pair<Writes, Cleans> LandAll(const Entry& entry) {
    Writes writes;
    Cleans cleans;
    RD::Land(
        entry, [&](u64 addr, u64 offset, u64 size) { writes.emplace_back(addr, offset, size); },
        [&](u64 addr, u64 size) { cleans.emplace_back(addr, size); });
    return {writes, cleans};
}

} // namespace

TEST_CASE("policy native_read_back, read downloads: an untouched entry lands every copy and cleans it", "[policy-pure]") {
    const Entry entry = MakeEntry(5, 1, {{0x1000, 0x10}, {0x3000, 0x20}});
    const auto [writes, cleans] = LandAll(entry);
    CHECK(writes == Writes{{0x1000, 0, 0x10}, {0x3000, 64, 0x20}});
    CHECK(cleans == Cleans{{0x1000, 0x10}, {0x3000, 0x20}});
}

TEST_CASE("policy native_read_back, read downloads: a GPU rewrite still lands, and stays GPU-modified", "[policy-pure]") {
    RD::Queue<int> queue;
    REQUIRE(PushNew(queue, MakeEntry(5, 1, {{0x1000, 0x100}})));
    queue.GpuRewrote(0x1040, 0x40);
    Writes writes;
    Cleans cleans;
    CHECK(queue.PopUpTo(5, [&](const Entry& entry) { std::tie(writes, cleans) = LandAll(entry); }) == 1);
    CHECK(writes == Writes{{0x1000, 0, 0x100}});
    CHECK(cleans == Cleans{{0x1000, 0x40}, {0x1080, 0x80}});
}

TEST_CASE("policy native_read_back, read downloads: replaced bytes do not land, with their offsets kept", "[policy-pure]") {
    RD::Queue<int> queue;
    REQUIRE(PushNew(queue, MakeEntry(5, 1, {{0x1000, 0x100}})));
    REQUIRE(PushNew(queue, MakeEntry(6, 2, {{0x1080, 0x100}})));
    CHECK(queue.Replaced(0x1040, 0x80) == 0x80 + 0x40);
    std::vector<std::pair<Writes, Cleans>> landed;
    CHECK(queue.PopUpTo(6, [&](const Entry& entry) { landed.push_back(LandAll(entry)); }) == 2);
    REQUIRE(landed.size() == 2);
    CHECK(landed[0].first == Writes{{0x1000, 0, 0x40}, {0x10c0, 0xc0, 0x40}});
    CHECK(landed[0].second == Cleans{{0x1000, 0x40}, {0x10c0, 0x40}});
    CHECK(landed[1].first == Writes{{0x10c0, 0x40, 0xc0}});
    CHECK(landed[1].second == Cleans{{0x10c0, 0xc0}});
}

TEST_CASE("policy native_read_back, read downloads: entries land oldest first, only up to the tick waited for",
          "[policy-pure]") {
    RD::Queue<int> queue;
    REQUIRE(PushNew(queue, MakeEntry(3, 1, {{0x1000, 0x10}})));
    REQUIRE(PushNew(queue, MakeEntry(5, 2, {{0x2000, 0x10}})));
    REQUIRE(PushNew(queue, MakeEntry(9, 3, {{0x3000, 0x10}})));
    CHECK(queue.NewestTick() == 9);
    std::vector<int> order;
    CHECK(queue.PopUpTo(5, [&](const Entry& entry) { order.push_back(entry.staging); }) == 2);
    CHECK(order == std::vector<int>{1, 2});
    CHECK(queue.Size() == 1);
    CHECK(queue.PopUpTo(8, [&](const Entry& entry) { order.push_back(entry.staging); }) == 0);
    CHECK(queue.PopUpTo(9, [&](const Entry& entry) { order.push_back(entry.staging); }) == 1);
    CHECK(order == std::vector<int>{1, 2, 3});
    CHECK(queue.Empty());
    CHECK(queue.NewestTick() == 0);
}

TEST_CASE("policy native_read_back, read downloads: an entry whose tick goes down is refused", "[policy-pure]") {
    RD::Queue<int> queue;
    REQUIRE(PushNew(queue, MakeEntry(7, 1, {{0x1000, 0x10}})));
    CHECK(PushNew(queue, MakeEntry(7, 2, {{0x2000, 0x10}})));
    Entry refused = MakeEntry(6, 3, {{0x3000, 0x10}});
    CHECK_FALSE(queue.Push(refused));
    CHECK(queue.Size() == 2);
    // Left as it was: the caller lands it on its own.
    CHECK(refused.staging == 3);
    CHECK(refused.copies.size() == 1);
    CHECK(LandAll(refused).first == Writes{{0x3000, 0, 0x10}});
}

// docs/draw-path-plan.md 32.188 (trap-early): what a read finds on its way, and the bound of the early copies.
TEST_CASE("policy native_read_back, early downloads: a read finds the fresh bytes of the entries, not the rewritten or "
          "replaced ones", "[policy-pure]") {
    RD::Queue<int> queue;
    REQUIRE(PushNew(queue, MakeEntry(5, 1, {{0x1000, 0x100}})));
    REQUIRE(PushNew(queue, MakeEntry(6, 2, {{0x3000, 0x40}})));
    queue.GpuRewrote(0x1040, 0x20);
    CHECK(queue.Replaced(0x10c0, 0x10) == 0x10);
    Cleans fresh;
    queue.ForEachFresh(0x0, 0x4000, [&](u64 lower, u64 upper) { fresh.emplace_back(lower, upper - lower); });
    CHECK(fresh == Cleans{{0x1000, 0x40}, {0x1060, 0x60}, {0x10d0, 0x30}, {0x3000, 0x40}});
    // Clipped to the range asked.
    fresh.clear();
    queue.ForEachFresh(0x1020, 0x50, [&](u64 lower, u64 upper) { fresh.emplace_back(lower, upper - lower); });
    CHECK(fresh == Cleans{{0x1020, 0x20}, {0x1060, 0x10}});
    fresh.clear();
    queue.ForEachFresh(0x1000, 0, [&](u64 lower, u64 upper) { fresh.emplace_back(lower, upper - lower); });
    CHECK(fresh.empty());
}

TEST_CASE("policy native_read_back, early downloads: the newest entry over a range, early or not", "[policy-pure]") {
    RD::Queue<int> queue;
    Entry early = MakeEntry(4, 1, {{0x1000, 0x100}});
    early.early = true;
    REQUIRE(queue.Push(early));
    REQUIRE(PushNew(queue, MakeEntry(7, 2, {{0x1080, 0x100}})));
    CHECK(queue.NewestOver(0x1000, 0x40).tick == 4);
    CHECK(queue.NewestOver(0x1000, 0x40).early);
    CHECK(queue.NewestOver(0x1000, 0x100).tick == 7);
    CHECK_FALSE(queue.NewestOver(0x1000, 0x100).early);
    CHECK(queue.NewestOver(0x2000, 0x100).tick == 0);
    CHECK(queue.NewestOver(0x1000, 0).tick == 0);
    // A GPU rewrite still lands (the tick is still waited for); replaced bytes no longer land.
    queue.GpuRewrote(0x1000, 0x40);
    CHECK(queue.NewestOver(0x1000, 0x40).tick == 4);
    (void)queue.Replaced(0x1000, 0x40);
    CHECK(queue.NewestOver(0x1000, 0x40).tick == 0);
}

TEST_CASE("policy native_read_back, early downloads: the staging bound per frame and in flight", "[policy-pure]") {
    RD::EarlyBudget budget;
    CHECK(budget.Admits(RD::EarlyBudget::kBytesPerFrame, 0));
    CHECK_FALSE(budget.Admits(RD::EarlyBudget::kBytesPerFrame + 1, 0));
    CHECK_FALSE(budget.Admits(1, RD::EarlyBudget::kMaxEntries));
    CHECK(budget.Admits(1, RD::EarlyBudget::kMaxEntries - 1));
    budget.Take(RD::EarlyBudget::kBytesPerFrame - 0x100);
    CHECK(budget.Admits(0x100, 0));
    CHECK_FALSE(budget.Admits(0x101, 0));
    budget.Take(0x100);
    CHECK_FALSE(budget.Admits(1, 0));
    budget.NewFrame();
    CHECK(budget.frame_bytes == 0);
    CHECK(budget.Admits(0x101, 0));
}

namespace {
using Held = std::vector<std::pair<u64, u64>>; // addr, size

struct Landed {
    RD::GuardedLanding result;
    Writes writes;
    Cleans cleans;
};

Landed LandHeld(const Entry& entry, const Held& held) {
    Landed landed;
    landed.result = RD::LandGuarded(
        entry, held, [&](u64 addr, u64 offset, u64 size) { landed.writes.emplace_back(addr, offset, size); },
        [&](u64 addr, u64 size) { landed.cleans.emplace_back(addr, size); });
    return landed;
}
} // namespace

// docs/critical-path-study.md 10.37.3 and 10.42 (D1): a landing that does not apply the held CPU writes first.
TEST_CASE("policy native_read_back, D1: an early entry over a held write is dropped whole", "[policy-pure]") {
    Entry entry = MakeEntry(5, 1, {{0x1000, 0x100}, {0x3000, 0x20}});
    entry.early = true;
    // One byte of the second copy is held (the grain does not matter: any byte drops the entry).
    const Landed landed = LandHeld(entry, Held{{0x3010, 1}});
    CHECK(landed.result.dropped);
    CHECK(landed.writes.empty());
    CHECK(landed.cleans.empty()); // the bytes stay GPU-modified
    CHECK(landed.result.written == 0);
    CHECK(landed.result.over_held == 1);
    CHECK(landed.result.first_over_held == 0x3010);
    CHECK(landed.result.dropped_bytes == 0x120);
}

TEST_CASE("policy native_read_back, D1: an early entry with no held byte over it lands as before", "[policy-pure]") {
    Entry entry = MakeEntry(5, 1, {{0x1000, 0x100}, {0x3000, 0x20}});
    entry.early = true;
    // Held writes beside it, touching its edges but not over it, and none at all.
    for (const Held& held : {Held{}, Held{{0x0f00, 0x100}, {0x1100, 0x100}, {0x2fe0, 0x20}, {0x3020, 0x40}}}) {
        const Landed landed = LandHeld(entry, held);
        CHECK_FALSE(landed.result.dropped);
        CHECK(landed.writes == Writes{{0x1000, 0, 0x100}, {0x3000, 0x100, 0x20}});
        CHECK(landed.cleans == Cleans{{0x1000, 0x100}, {0x3000, 0x20}});
        CHECK(landed.result.written == 0x120);
        CHECK(landed.result.over_held == 0);
    }
}

TEST_CASE("policy native_read_back, D1: a read's entry keeps the held bytes and writes the rest", "[policy-pure]") {
    const Entry entry = MakeEntry(5, 1, {{0x1000, 0x100}, {0x3000, 0x20}});
    // Two held writes inside the first copy (one overlapping the other, listed out of order) and one over the second's edge.
    const Landed landed = LandHeld(entry, Held{{0x1050, 0x20}, {0x1010, 0x10}, {0x1060, 0x20}, {0x2ff0, 0x20}});
    CHECK_FALSE(landed.result.dropped);
    CHECK(landed.writes == Writes{{0x1000, 0, 0x10}, {0x1020, 0x20, 0x30}, {0x1080, 0x80, 0x80}, {0x3010, 0x110, 0x10}});
    CHECK(landed.result.written == 0x10 + 0x30 + 0x80 + 0x10);
    CHECK(landed.result.over_held == 0x10 + 0x30 + 0x10); // 0x1010..0x1020, 0x1050..0x1080 (once), 0x3000..0x3010
    CHECK(landed.result.first_over_held == 0x1010);
    // The ranges still leave the GPU-modified ranges, as Land does.
    CHECK(landed.cleans == Cleans{{0x1000, 0x100}, {0x3000, 0x20}});
}

TEST_CASE("policy native_read_back, D1: nothing held lands as Land does", "[policy-pure]") {
    const Entry entry = MakeEntry(5, 1, {{0x1000, 0x10}, {0x3000, 0x20}});
    const Landed landed = LandHeld(entry, Held{});
    const auto [writes, cleans] = LandAll(entry);
    CHECK(landed.writes == writes);
    CHECK(landed.cleans == cleans);
}

TEST_CASE("policy native_read_back, D1: a dropped entry leaves no fresh bytes for a later read", "[policy-pure]") {
    // The queue gave the entry up when it was popped; nothing of it stays to be found as fresh or as landing.
    RD::Queue<int> queue;
    Entry entry = MakeEntry(5, 1, {{0x1000, 0x100}});
    entry.early = true;
    REQUIRE(queue.Push(entry));
    bool dropped = false;
    CHECK(queue.PopUpTo(5, [&](Entry& popped) { dropped = LandHeld(popped, Held{{0x1080, 4}}).result.dropped; }) == 1);
    CHECK(dropped);
    Cleans fresh;
    queue.ForEachFresh(0x0, 0x4000, [&](u64 lower, u64 upper) { fresh.emplace_back(lower, upper - lower); });
    CHECK(fresh.empty());
    CHECK(queue.NewestOver(0x1000, 0x100).tick == 0);
}

TEST_CASE("policy native_read_back, D1: held writes out of order, overlapping and touching are merged once", "[policy-pure]") {
    // The copies are not in address order. Held: [0x1000, 0x1020) from two touching writes, [0x1050, 0x1068) from two
    // overlapping ones, [0x1070, 0x1090) from two touching ones, and a write of no size.
    const Entry entry = MakeEntry(5, 1, {{0x3000, 0x20}, {0x1000, 0x100}});
    const Held held{{0x1080, 0x10}, {0x1050, 0x10}, {0x1000, 0x10}, {0x1058, 0x10}, {0x1070, 0x10}, {0x1010, 0x10}, {0x1004, 4}, {0x2000, 0}};
    const auto merged = RD::MergeHeld(held);
    REQUIRE(merged.size() == 3);
    CHECK(merged[0].lower == 0x1000);
    CHECK(merged[0].upper == 0x1020);
    CHECK(merged[1].lower == 0x1050);
    CHECK(merged[1].upper == 0x1068);
    CHECK(merged[2].lower == 0x1070);
    CHECK(merged[2].upper == 0x1090);
    const Landed landed = LandHeld(entry, held);
    CHECK_FALSE(landed.result.dropped);
    CHECK(landed.writes == Writes{{0x3000, 0, 0x20}, {0x1020, 0x40 + 0x20, 0x30}, {0x1068, 0x40 + 0x68, 8},
                                  {0x1090, 0x40 + 0x90, 0x70}});
    CHECK(landed.result.written == 0x20 + 0x30 + 8 + 0x70);
    CHECK(landed.result.over_held == 0x20 + 0x18 + 0x20);
    CHECK(landed.result.first_over_held == 0x1000);
    // An early entry over the same writes is dropped, its bytes counted once.
    Entry early = MakeEntry(5, 1, {{0x3000, 0x20}, {0x1000, 0x100}});
    early.early = true;
    const Landed dropped = LandHeld(early, held);
    CHECK(dropped.result.dropped);
    CHECK(dropped.result.over_held == 0x58);
    CHECK(dropped.result.dropped_bytes == 0x120);
}

// docs/critical-path-study.md 10.47 and 10.50 (D1-B1): the three windows of the probe of 10.44, each told apart and counted.
namespace {
struct Observed {
    RD::LandedChecked checked;
    Writes writes;
    Cleans cleans;
    Cleans retracted;
    int observed = 0;
};

// `held_after`, `epoch_*` and `pending_after_write` are what the cache reads after the landing.
Observed LandChecked(const Entry& entry, const Held& held, bool pending_apply, const Held& held_after = {},
                     u64 epoch_before = 7, u64 epoch_after = 7, u32 pending_after_write = 0) {
    Observed out;
    Held written;
    out.checked = RD::LandObserved(
        entry, held, pending_apply, epoch_before, written,
        [&](u64 addr, u64 offset, u64 size) { out.writes.emplace_back(addr, offset, size); },
        [&](u64 addr, u64 size) { out.cleans.emplace_back(addr, size); },
        [&] {
            ++out.observed;
            return RD::PostState<Held>{held_after, epoch_after, pending_after_write};
        },
        [&](u64 addr, u64 size) { out.retracted.emplace_back(addr, size); });
    return out;
}
} // namespace

TEST_CASE("policy native_read_back, D1-B1 window 0: a write visible to ForEachHeld drops an early entry and is not a race",
          "[policy-pure]") {
    Entry entry = MakeEntry(5, 1, {{0x1000, 0x100}});
    entry.early = true;
    const Observed out = LandChecked(entry, Held{{0x1080, 4}}, false);
    CHECK(out.checked.landing.dropped);
    CHECK_FALSE(out.checked.landing.dropped_pending_apply);
    CHECK(out.checked.landing.over_held == 4);
    CHECK(out.writes.empty());
    CHECK(out.observed == 0); // nothing was written: nothing to check
    CHECK_FALSE(out.checked.check.Any());
}

TEST_CASE("policy native_read_back, D1-B1 window 1: a write a Gather took and the caches did not apply drops an early entry",
          "[policy-pure]") {
    Entry entry = MakeEntry(5, 1, {{0x1000, 0x100}, {0x3000, 0x20}});
    entry.early = true;
    // ForEachHeld sees nothing (the Gather took the write): only the pending-apply count tells.
    const Observed out = LandChecked(entry, Held{}, true);
    const RD::GuardedLanding& landing = out.checked.landing;
    CHECK(landing.dropped);
    CHECK(landing.dropped_pending_apply);
    CHECK_FALSE(landing.landed_pending_apply);
    CHECK(landing.dropped_bytes == 0x120);
    CHECK(landing.over_held == 0);
    CHECK(landing.written == 0);
    CHECK(out.writes.empty());
    CHECK(out.cleans.empty()); // the bytes stay GPU-modified, for the read's sync operation
    CHECK(out.observed == 0);
    CHECK(out.retracted.empty());
    CHECK_FALSE(out.checked.check.Any());
    // Without the pending state the same entry lands whole, as before.
    const Observed clear = LandChecked(entry, Held{}, false);
    CHECK_FALSE(clear.checked.landing.dropped);
    CHECK_FALSE(clear.checked.landing.dropped_pending_apply);
    CHECK(clear.checked.landing.written == 0x120);
}

TEST_CASE("policy native_read_back, D1-B1 window 1: a read's entry lands over a pending apply, counted", "[policy-pure]") {
    const Entry entry = MakeEntry(5, 1, {{0x1000, 0x100}, {0x3000, 0x20}});
    const Observed out = LandChecked(entry, Held{{0x1010, 0x10}}, true);
    const RD::GuardedLanding& landing = out.checked.landing;
    CHECK_FALSE(landing.dropped);
    CHECK_FALSE(landing.dropped_pending_apply);
    CHECK(landing.landed_pending_apply);
    CHECK(landing.written == 0x120 - 0x10); // the visible held bytes are still skipped
    CHECK(landing.over_held == 0x10);
    CHECK(out.cleans == Cleans{{0x1000, 0x100}, {0x3000, 0x20}});
    // Not pending: no flag.
    CHECK_FALSE(LandChecked(entry, Held{{0x1010, 0x10}}, false).checked.landing.landed_pending_apply);
}

TEST_CASE("policy native_read_back, D1-B1 window 2: a write that arrives during the landing is a race and leaves early_landed",
          "[policy-pure]") {
    Entry entry = MakeEntry(5, 1, {{0x1000, 0x100}, {0x3000, 0x20}});
    entry.early = true;
    // ForEachHeld saw nothing; after the landing a write lies over [0x3010, 0x3018) and another beside the entry.
    const Observed out = LandChecked(entry, Held{}, false, Held{{0x3010, 8}, {0x5000, 0x40}});
    CHECK_FALSE(out.checked.landing.dropped);
    CHECK(out.checked.landing.written == 0x120);
    CHECK(out.observed == 1);
    CHECK(out.checked.check.raced);
    CHECK(out.checked.check.raced_bytes == 8);
    CHECK_FALSE(out.checked.check.gather_during);
    // The entry's bytes are not declared landed as the GPU had them.
    CHECK(out.retracted == Cleans{{0x1000, 0x100}, {0x3000, 0x20}});
}

TEST_CASE("policy native_read_back, D1-B1 window 2: a Gather that began during the landing is counted apart, crossed or not",
          "[policy-pure]") {
    Entry entry = MakeEntry(5, 1, {{0x1000, 0x100}});
    entry.early = true;
    // The epoch moved, no write held after: the write, if any, was taken by the Gather (it may have been under the entry).
    const Observed epoch = LandChecked(entry, Held{}, false, Held{}, 7, 8, 0);
    CHECK_FALSE(epoch.checked.check.raced);
    CHECK(epoch.checked.check.gather_during);
    CHECK(epoch.checked.check.Any());
    CHECK(epoch.retracted == Cleans{{0x1000, 0x100}});
    // An apply opened and not closed, the epoch the same.
    const Observed pending = LandChecked(entry, Held{}, false, Held{}, 7, 7, 1);
    CHECK_FALSE(pending.checked.check.raced);
    CHECK(pending.checked.check.gather_during);
    CHECK(pending.retracted == Cleans{{0x1000, 0x100}});
    // Both at once: each counter has its own answer.
    const Observed both = LandChecked(entry, Held{}, false, Held{{0x1000, 4}}, 7, 8, 0);
    CHECK(both.checked.check.raced);
    CHECK(both.checked.check.gather_during);
    // Nothing happened: nothing counted, nothing retracted.
    const Observed quiet = LandChecked(entry, Held{}, false, Held{}, 7, 7, 0);
    CHECK_FALSE(quiet.checked.check.Any());
    CHECK(quiet.retracted.empty());
    CHECK(quiet.observed == 1);
}

TEST_CASE("policy native_read_back, D1-B1 window 2: a landing that already knew of a pending apply is not counted twice",
          "[policy-pure]") {
    const Entry entry = MakeEntry(5, 1, {{0x1000, 0x100}});
    const Observed out = LandChecked(entry, Held{}, true, Held{}, 7, 9, 2);
    CHECK(out.checked.landing.landed_pending_apply);
    CHECK_FALSE(out.checked.check.gather_during);
    // A race is still seen in that state.
    CHECK(LandChecked(entry, Held{}, true, Held{{0x1004, 4}}).checked.check.raced);
}

TEST_CASE("policy native_read_back, D1-B1 window 2: a read's entry that races is counted but nothing leaves early_landed",
          "[policy-pure]") {
    const Entry entry = MakeEntry(5, 1, {{0x1000, 0x100}});
    const Observed out = LandChecked(entry, Held{}, false, Held{{0x1000, 0x10}}, 7, 8, 0);
    CHECK(out.checked.check.raced);
    CHECK(out.checked.check.gather_during);
    CHECK(out.retracted.empty()); // only an early entry ever put bytes in early_landed
}

TEST_CASE("policy native_read_back, D1-B1 window 2: a write held before the landing was skipped, so it is not a race",
          "[policy-pure]") {
    const Entry entry = MakeEntry(5, 1, {{0x1000, 0x100}});
    // The same write is held before and after: the landing never wrote over it.
    const Observed out = LandChecked(entry, Held{{0x1010, 0x10}}, false, Held{{0x1010, 0x10}});
    CHECK(out.checked.landing.over_held == 0x10);
    CHECK_FALSE(out.checked.check.raced);
    CHECK(out.checked.check.raced_bytes == 0);
}

TEST_CASE("policy native_read_back, D1-B1 window 2: an entry that wrote nothing is not checked", "[policy-pure]") {
    const Entry entry = MakeEntry(5, 1, {{0x1000, 0x10}});
    // Every byte is held: nothing written, so a Gather during the landing says nothing about it.
    const Observed out = LandChecked(entry, Held{{0x1000, 0x10}}, false, Held{}, 7, 9, 1);
    CHECK(out.checked.landing.written == 0);
    CHECK(out.observed == 0);
    CHECK_FALSE(out.checked.check.Any());
}

// docs/critical-path-study.md 10.163 item 2 (LR1, read_landing=batch): the three windows of LandObserved as windows of a
// batch of entries, with one photo of the held writes before the first entry and one after the last.
namespace {
using IndexedWrites = std::vector<std::tuple<std::size_t, u64, u64, u64>>; // entry, addr, offset, size
using IndexedRanges = std::vector<std::tuple<std::size_t, u64, u64>>;      // entry, addr, size

struct HeldState {
    Held held;
    u64 epoch = 7;
    u32 pending = 0;
};

struct BatchRun {
    RD::BatchLanding landed;
    IndexedWrites writes;
    IndexedRanges cleans;
    IndexedRanges retracted;
    int photos = 0;
    int observed = 0;
};

// `before` is what the photo before reads, `after` what the photo after reads. With `gather_at_first_write` the first
// write stands for a Gather that takes the held writes at that moment (they leave `before` and its epoch moves): a photo
// taken after the first write would not see them.
BatchRun LandBatch(const std::vector<Entry>& entries, HeldState before, const HeldState& after,
                   bool gather_at_first_write = false) {
    BatchRun out;
    out.landed = RD::LandBatchObserved(
        std::span<const Entry>(entries),
        [&] {
            ++out.photos;
            return RD::PostState<Held>{before.held, before.epoch, before.pending};
        },
        [&](std::size_t index, u64 addr, u64 offset, u64 size) {
            if (gather_at_first_write && out.writes.empty()) {
                before.held.clear();
                ++before.epoch;
            }
            out.writes.emplace_back(index, addr, offset, size);
        },
        [&](std::size_t index, u64 addr, u64 size) { out.cleans.emplace_back(index, addr, size); },
        [&] {
            ++out.observed;
            return RD::PostState<Held>{after.held, after.epoch, after.pending};
        },
        [&](std::size_t index, u64 addr, u64 size) { out.retracted.emplace_back(index, addr, size); });
    return out;
}

Entry MakeEarly(u64 tick, std::initializer_list<std::pair<u64, u64>> ranges) {
    Entry entry = MakeEntry(tick, 1, ranges);
    entry.early = true;
    return entry;
}

// A read's entry over [0x1000, 0x1100), two early ones away from it, and an early one over [0x1080, 0x10a0).
std::vector<Entry> FourEntries() {
    std::vector<Entry> entries;
    entries.reserve(4);
    entries.push_back(MakeEntry(5, 1, {{0x1000, 0x100}}));
    entries.push_back(MakeEarly(6, {{0x4000, 0x40}}));
    entries.push_back(MakeEarly(7, {{0x6000, 0x20}, {0x6100, 0x10}}));
    entries.push_back(MakeEarly(8, {{0x1080, 0x20}}));
    return entries;
}

// An early entry, a read's entry and another early entry, apart from each other.
std::vector<Entry> ThreeApart() {
    std::vector<Entry> entries;
    entries.reserve(3);
    entries.push_back(MakeEarly(5, {{0x1000, 0x100}}));
    entries.push_back(MakeEntry(6, 1, {{0x3000, 0x20}}));
    entries.push_back(MakeEarly(7, {{0x5000, 0x40}}));
    return entries;
}
} // namespace

TEST_CASE("policy read_landing=batch, window 0: a write held before marks the batch; every early entry is dropped whole",
          "[policy-pure]") {
    const std::vector<Entry> entries = FourEntries();
    const HeldState held{{{0x1010, 0x10}, {0x1090, 8}}, 7, 0};
    const BatchRun out = LandBatch(entries, held, held);
    CHECK(out.photos == 1);
    CHECK(out.observed == 1); // the read's entry wrote: one check, after the last entry
    CHECK(out.landed.marked_before);
    CHECK_FALSE(out.landed.pending_apply);
    CHECK(out.landed.held_before == 2);
    REQUIRE(out.landed.entries.size() == 4);
    // The read's entry lands without the held bytes, as LandGuarded.
    const RD::GuardedLanding& read = out.landed.entries[0].landing;
    CHECK_FALSE(read.dropped);
    CHECK(read.written == 0x100 - 0x10 - 8);
    CHECK(read.over_held == 0x18);
    CHECK_FALSE(read.landed_pending_apply);
    // The early entries with no byte over a held write are dropped for the batch.
    for (const std::size_t index : {std::size_t{1}, std::size_t{2}}) {
        INFO(index);
        const RD::GuardedLanding& early = out.landed.entries[index].landing;
        CHECK(early.dropped);
        CHECK(early.dropped_for_batch);
        CHECK_FALSE(early.dropped_pending_apply);
        CHECK(early.over_held == 0);
        CHECK(early.written == 0);
    }
    CHECK(out.landed.entries[1].landing.dropped_bytes == 0x40);
    CHECK(out.landed.entries[2].landing.dropped_bytes == 0x30);
    // The one over a held write is dropped for its own bytes.
    const RD::GuardedLanding& own = out.landed.entries[3].landing;
    CHECK(own.dropped);
    CHECK_FALSE(own.dropped_for_batch);
    CHECK(own.over_held == 8);
    CHECK(own.first_over_held == 0x1090);
    CHECK(own.dropped_bytes == 0x20);
    // Nothing of a dropped entry is written or cleaned (its bytes stay GPU-modified).
    for (const auto& written : out.writes) {
        CHECK(std::get<0>(written) == 0);
    }
    CHECK(out.cleans == IndexedRanges{{0, 0x1000, 0x100}});
    // The held writes were skipped, so the same writes after are not a race.
    CHECK_FALSE(out.landed.marked_after);
    CHECK(out.retracted.empty());
}

TEST_CASE("policy read_landing=batch, window 0: the photo is taken before the first entry writes", "[policy-pure]") {
    const std::vector<Entry> entries = FourEntries();
    // The held write over the read's entry is taken by a Gather at the first write; the check after sees the epoch moved.
    const BatchRun out = LandBatch(entries, HeldState{{{0x1010, 0x10}}, 7, 0}, HeldState{{}, 8, 0}, true);
    CHECK(out.photos == 1);
    CHECK(out.landed.marked_before);
    CHECK(out.landed.held_before == 1);
    CHECK(out.landed.entries[0].landing.over_held == 0x10);
    for (const std::size_t index : {std::size_t{1}, std::size_t{2}, std::size_t{3}}) {
        INFO(index);
        CHECK(out.landed.entries[index].landing.dropped);
        CHECK(out.landed.entries[index].landing.dropped_for_batch);
    }
    // The read's entry crossed a Gather: counted on it.
    CHECK(out.landed.entries[0].check.gather_during);
    CHECK(out.landed.marked_after);
    CHECK(out.retracted.empty()); // no early entry wrote
}

TEST_CASE("policy read_landing=batch, window 1: an apply pending drops every early entry and counts every other one",
          "[policy-pure]") {
    const std::vector<Entry> entries = FourEntries();
    // Nothing visible is held; a Gather took writes the caches did not apply. The check after: the epoch moved, an apply
    // still open; the batch already knew of one, so it is not a Gather during the landing.
    const BatchRun out = LandBatch(entries, HeldState{{}, 7, 1}, HeldState{{}, 9, 2});
    CHECK(out.landed.marked_before);
    CHECK(out.landed.pending_apply);
    const RD::GuardedLanding& read = out.landed.entries[0].landing;
    CHECK_FALSE(read.dropped);
    CHECK(read.landed_pending_apply);
    CHECK(read.written == 0x100);
    CHECK_FALSE(out.landed.entries[0].check.gather_during);
    for (const std::size_t index : {std::size_t{1}, std::size_t{2}, std::size_t{3}}) {
        INFO(index);
        const RD::GuardedLanding& early = out.landed.entries[index].landing;
        CHECK(early.dropped);
        CHECK(early.dropped_pending_apply);
        CHECK_FALSE(early.dropped_for_batch);
        CHECK_FALSE(early.landed_pending_apply);
        CHECK(early.over_held == 0);
    }
    CHECK(out.cleans == IndexedRanges{{0, 0x1000, 0x100}});
    CHECK_FALSE(out.landed.marked_after);
    // Without the apply pending, nothing marks the batch and every entry lands whole.
    const BatchRun clear = LandBatch(entries, HeldState{}, HeldState{});
    CHECK_FALSE(clear.landed.marked_before);
    for (const RD::LandedChecked& landed : clear.landed.entries) {
        CHECK_FALSE(landed.landing.dropped);
        CHECK_FALSE(landed.landing.landed_pending_apply);
    }
    CHECK(clear.writes.size() == 5);
}

TEST_CASE("policy read_landing=batch, window 2: a write that arrives during the batch is a race, and every early entry "
          "leaves early_landed",
          "[policy-pure]") {
    const std::vector<Entry> entries = ThreeApart();
    // Nothing held before; after the last entry a write lies over the read's entry, and another beside every entry.
    const BatchRun out = LandBatch(entries, HeldState{}, HeldState{{{0x3010, 8}, {0x9000, 0x40}}, 7, 0});
    CHECK(out.photos == 1);
    CHECK(out.observed == 1);
    CHECK_FALSE(out.landed.marked_before);
    CHECK(out.landed.held_after == 2);
    CHECK(out.writes.size() == 3);
    CHECK_FALSE(out.landed.entries[0].check.raced);
    CHECK(out.landed.entries[1].check.raced);
    CHECK(out.landed.entries[1].check.raced_bytes == 8);
    CHECK_FALSE(out.landed.entries[2].check.raced);
    CHECK(out.landed.marked_after);
    // The early entries did not race themselves; the batch did: their bytes are not declared landed as the GPU had them.
    CHECK(out.retracted == IndexedRanges{{0, 0x1000, 0x100}, {2, 0x5000, 0x40}});
}

TEST_CASE("policy read_landing=batch, window 2: a Gather that began during the batch marks every entry that wrote",
          "[policy-pure]") {
    const std::vector<Entry> entries = ThreeApart();
    for (const HeldState& after : {HeldState{{}, 8, 0}, HeldState{{}, 7, 1}}) {
        const BatchRun out = LandBatch(entries, HeldState{}, after);
        for (const RD::LandedChecked& landed : out.landed.entries) {
            CHECK(landed.check.gather_during);
            CHECK_FALSE(landed.check.raced);
        }
        CHECK(out.landed.marked_after);
        CHECK(out.retracted == IndexedRanges{{0, 0x1000, 0x100}, {2, 0x5000, 0x40}});
    }
    // Nothing happened: nothing counted, nothing retracted, still one check.
    const BatchRun quiet = LandBatch(entries, HeldState{}, HeldState{});
    CHECK_FALSE(quiet.landed.marked_after);
    CHECK(quiet.retracted.empty());
    CHECK(quiet.observed == 1);
}

TEST_CASE("policy read_landing=batch: an unmarked batch writes and cleans what the entry landing does, entry by entry",
          "[policy-pure]") {
    std::vector<Entry> entries;
    entries.reserve(3);
    entries.push_back(MakeEntry(5, 1, {{0x3000, 0x20}, {0x1000, 0x100}}));
    entries.push_back(MakeEarly(6, {{0x1080, 0x40}}));
    entries.push_back(MakeEntry(7, 1, {{0x7000, 0x10}}));
    const BatchRun batch = LandBatch(entries, HeldState{}, HeldState{});
    IndexedWrites writes;
    IndexedRanges cleans;
    for (std::size_t index = 0; index < entries.size(); ++index) {
        const auto [entry_writes, entry_cleans] = LandAll(entries[index]);
        for (const auto& [addr, offset, size] : entry_writes) {
            writes.emplace_back(index, addr, offset, size);
        }
        for (const auto& [addr, size] : entry_cleans) {
            cleans.emplace_back(index, addr, size);
        }
        CHECK(batch.landed.entries[index].landing.written ==
              LandChecked(entries[index], Held{}, false).checked.landing.written);
    }
    CHECK(batch.writes == writes);
    CHECK(batch.cleans == cleans);
    CHECK(batch.photos == 1);
    CHECK(batch.observed == 1);
}

TEST_CASE("policy read_landing=batch: an empty batch takes no photo; a batch that wrote nothing is not checked",
          "[policy-pure]") {
    const BatchRun empty = LandBatch({}, HeldState{}, HeldState{});
    CHECK(empty.photos == 0);
    CHECK(empty.observed == 0);
    CHECK(empty.landed.entries.empty());
    std::vector<Entry> entries;
    entries.reserve(2);
    entries.push_back(MakeEntry(5, 1, {{0x1000, 0x10}}));
    entries.push_back(MakeEarly(6, {{0x4000, 0x10}}));
    // The read's entry is all held (writes nothing) and marks the batch (the early one is dropped): nothing to check.
    const BatchRun held = LandBatch(entries, HeldState{{{0x1000, 0x10}}, 7, 0}, HeldState{{}, 9, 1});
    CHECK(held.photos == 1);
    CHECK(held.observed == 0);
    CHECK(held.writes.empty());
    CHECK_FALSE(held.landed.marked_after);
    CHECK(held.landed.entries[1].landing.dropped_for_batch);
}

TEST_CASE("policy native_read_back, D1/LR1: reader-claimed early entry with published applying ranges vs unlisted "
          "mid-Gather (10.222 and 10.223)",
          "[policy-pure]") {
    static constexpr DAddr base = 0x1000;
    static constexpr u64 entry_size = 0x100;
    static constexpr DAddr reader_addr = 0x1000;
    static constexpr u64 reader_size = 4;
    static constexpr DAddr cpu_other_addr = 0x1080;
    static constexpr u64 cpu_other_size = 4;

    std::vector<u8> staging(entry_size, 0x77);
    staging[0] = 0x11;
    staging[1] = 0x22;
    staging[2] = 0x33;
    staging[3] = 0x44;
    staging[4] = 0x55;
    staging[5] = 0x66;
    staging[6] = 0x77;
    staging[7] = 0x88;
    staging[cpu_other_addr - base + 0] = 0x55;
    staging[cpu_other_addr - base + 1] = 0x56;
    staging[cpu_other_addr - base + 2] = 0x57;
    staging[cpu_other_addr - base + 3] = 0x58;

    const auto make_claimed_queue = [&](DAddr claim_addr = 0, u64 claim_size = 0, u64 total_size = 0) {
        const DAddr eff_addr = claim_addr != 0 ? claim_addr : reader_addr;
        const u64 eff_claim = claim_size != 0 ? claim_size : reader_size;
        const u64 eff_total = total_size != 0 ? total_size : entry_size;
        RD::Queue<int> queue;
        Entry early = MakeEarly(5, {{base, eff_total}});
        REQUIRE(queue.Push(early));
        Cleans claimed;
        queue.ClaimFresh(eff_addr, eff_claim,
                         [&](DAddr lower, DAddr upper) { claimed.emplace_back(lower, upper - lower); });
        CHECK(claimed == Cleans{{eff_addr, eff_claim}});
        return queue;
    };

    const auto make_guest_ram = [&](u64 total_size = 0) {
        const u64 eff_total = total_size != 0 ? total_size : entry_size;
        std::vector<u8> ram(eff_total, 0x00);
        if (eff_total >= (cpu_other_addr - base) + cpu_other_size) {
            ram[cpu_other_addr - base + 0] = 0xAA;
            ram[cpu_other_addr - base + 1] = 0xBB;
            ram[cpu_other_addr - base + 2] = 0xCC;
            ram[cpu_other_addr - base + 3] = 0xDD;
        }
        return ram;
    };

    const auto snapshot_before = [](const Core::DirtyGuardRegistry& registry) {
        RD::PostState<Held> state;
        const u32 gathering_before = registry.GatheringApplies();
        registry.ForEach([&](u64, size_t, const Core::GPUDirtyMemoryManager& manager) {
            state.epoch += manager.GatherEpoch();
            manager.ForEachHeld([&state](PAddr addr, size_t size) { state.held.emplace_back(addr, size); });
        });
        const u32 gathering_after = registry.SnapshotApplying([&state](DAddr addr, u64 size) {
            state.held.emplace_back(addr, size);
        });
        state.pending = (gathering_before != 0 || gathering_after != 0) ? 1 : 0;
        return state;
    };

    const auto snapshot_after = [](const Core::DirtyGuardRegistry& registry) {
        RD::PostState<Held> state;
        registry.ForEach([&](u64, size_t, const Core::GPUDirtyMemoryManager& manager) {
            state.epoch += manager.GatherEpoch();
            manager.ForEachHeld([&state](PAddr addr, size_t size) { state.held.emplace_back(addr, size); });
        });
        state.pending = registry.SnapshotApplying([&state](DAddr addr, u64 size) {
            state.held.emplace_back(addr, size);
        });
        return state;
    };

    SECTION("case 1 (10.222): published Applying partial overlap preserves CPU bytes and delivers disjoint GPU bytes") {
        Core::DirtyGuardRegistry registry;
        std::array<Core::GPUDirtyMemoryManager, 1> managers{Core::GPUDirtyMemoryManager{Core::DirtyGrain::B4, false}};
        const u64 serial = registry.Register(managers);

        // Sub-case A: exact 2-byte overlap [0..2) published in Applying over a 4-byte claimed early entry [0..4).
        {
            const std::vector<std::pair<DAddr, u64>> published{{base, 2}};
            auto apply_guard = registry.BeginGatherApply();
            CHECK(registry.PendingApplies() == 1);
            CHECK(registry.GatheringApplies() == 1);
            apply_guard.PublishRanges(published);
            apply_guard.PublishRanges(published); // idempotent double call
            CHECK(registry.PendingApplies() == 1);
            CHECK(registry.GatheringApplies() == 0);

            auto queue = make_claimed_queue(base, 4, 4);
            std::vector<u8> ram{0xE1, 0xE2, 0x00, 0x00};
            std::vector<Entry> popped;
            REQUIRE(queue.PopUpTo(5, [&](Entry& popped_entry) { popped.push_back(std::move(popped_entry)); }) == 1);
            Cleans cleaned;
            const auto batch = RD::LandBatchObserved(
                std::span<const Entry>(popped.data(), popped.size()), [&] { return snapshot_before(registry); },
                [&](std::size_t, DAddr addr, u64 offset, u64 length) {
                    std::copy_n(staging.data() + offset, length, ram.data() + (addr - base));
                },
                [&](std::size_t, DAddr addr, u64 length) { cleaned.emplace_back(addr, length); },
                [&] { return snapshot_after(registry); }, [](std::size_t, DAddr, u64) {});
            REQUIRE(batch.entries.size() == 1);
            CHECK_FALSE(batch.pending_apply);
            CHECK(batch.marked_before);
            const auto& result = batch.entries[0].landing;
            CHECK_FALSE(result.dropped);
            CHECK_FALSE(result.dropped_required);
            CHECK(result.landed_required_only);
            CHECK(result.written == 2);
            CHECK(result.over_held == 2);
            CHECK(ram == std::vector<u8>{0xE1, 0xE2, 0x33, 0x44});
            CHECK(cleaned == Cleans{{base, 4}});

            // Single-entry LandObserved takes the same decision.
            std::vector<u8> ram_single{0xE1, 0xE2, 0x00, 0x00};
            const auto before = snapshot_before(registry);
            CHECK(before.pending == 0);
            Held written_pieces;
            const auto single = RD::LandObserved(
                popped[0], before.held, before.pending != 0, before.epoch, written_pieces,
                [&](DAddr addr, u64 offset, u64 length) {
                    std::copy_n(staging.data() + offset, length, ram_single.data() + (addr - base));
                },
                [](DAddr, u64) {}, [&] { return snapshot_after(registry); }, [](DAddr, u64) {});
            CHECK_FALSE(single.landing.dropped);
            CHECK(single.landing.landed_required_only);
            CHECK(ram_single == std::vector<u8>{0xE1, 0xE2, 0x33, 0x44});
            CHECK_FALSE(single.check.Any());
        }
        CHECK(registry.PendingApplies() == 0);
        CHECK(registry.GatheringApplies() == 0);

        // Sub-case B: real GPUDirtyMemoryManager Collect + Gather empties ForEachHeld, PublishRanges exposes [0..4)
        // over an 8-byte claimed early entry [0..8).
        {
            managers[0].Collect(base, 4);
            std::vector<std::pair<DAddr, u64>> gathered;
            auto apply_guard = registry.BeginGatherApply();
            std::function<void(PAddr, size_t)> cb = [&](PAddr addr, size_t sz) {
                gathered.emplace_back(static_cast<DAddr>(addr), static_cast<u64>(sz));
            };
            managers[0].Gather(cb);
            size_t held_after_gather = 0;
            managers[0].ForEachHeld([&](PAddr, size_t) { ++held_after_gather; });
            REQUIRE(held_after_gather == 0);
            REQUIRE(gathered == std::vector<std::pair<DAddr, u64>>{{base, 4}});
            apply_guard.PublishRanges(gathered);

            auto queue = make_claimed_queue(base, 8, 8);
            std::vector<u8> ram{0xE1, 0xE2, 0xE3, 0xE4, 0x00, 0x00, 0x00, 0x00};
            std::vector<Entry> popped;
            REQUIRE(queue.PopUpTo(5, [&](Entry& popped_entry) { popped.push_back(std::move(popped_entry)); }) == 1);
            const auto batch = RD::LandBatchObserved(
                std::span<const Entry>(popped.data(), popped.size()), [&] { return snapshot_before(registry); },
                [&](std::size_t, DAddr addr, u64 offset, u64 length) {
                    std::copy_n(staging.data() + offset, length, ram.data() + (addr - base));
                },
                [](std::size_t, DAddr, u64) {}, [&] { return snapshot_after(registry); }, [](std::size_t, DAddr, u64) {});
            CHECK_FALSE(batch.pending_apply);
            CHECK_FALSE(batch.entries[0].landing.dropped);
            CHECK(batch.entries[0].landing.landed_required_only);
            CHECK(batch.entries[0].landing.over_held == 4);
            CHECK(batch.entries[0].landing.written == 4);
            CHECK(ram == std::vector<u8>{0xE1, 0xE2, 0xE3, 0xE4, 0x55, 0x66, 0x77, 0x88});
        }
        registry.Unregister(serial);
    }

    SECTION("case 2: disjoint published Applying batch lands required bytes and keeps unrequired GPU-modified") {
        Core::DirtyGuardRegistry registry;
        std::array<Core::GPUDirtyMemoryManager, 1> managers{Core::GPUDirtyMemoryManager{Core::DirtyGrain::B4, false}};
        const u64 serial = registry.Register(managers);

        managers[0].Collect(base + 8, 2); // rounds to 4 B grain [base + 8, base + 12)
        std::vector<std::pair<DAddr, u64>> gathered;
        auto apply_guard = registry.BeginGatherApply();
        std::function<void(PAddr, size_t)> cb = [&](PAddr addr, size_t sz) {
            gathered.emplace_back(static_cast<DAddr>(addr), static_cast<u64>(sz));
        };
        managers[0].Gather(cb);
        apply_guard.PublishRanges(gathered);

        auto queue = make_claimed_queue(base, 4, 16);
        std::vector<u8> ram(16, 0x00);
        ram[8] = 0xAA;
        ram[9] = 0xBB;
        Common::RangeSet<DAddr> gpu_modified;
        gpu_modified.Add(base, 16);

        std::vector<Entry> popped;
        REQUIRE(queue.PopUpTo(5, [&](Entry& popped_entry) { popped.push_back(std::move(popped_entry)); }) == 1);
        const auto batch = RD::LandBatchObserved(
            std::span<const Entry>(popped.data(), popped.size()), [&] { return snapshot_before(registry); },
            [&](std::size_t, DAddr addr, u64 offset, u64 length) {
                std::copy_n(staging.data() + offset, length, ram.data() + (addr - base));
            },
            [&](std::size_t, DAddr addr, u64 length) { gpu_modified.Subtract(addr, length); },
            [&] { return snapshot_after(registry); }, [](std::size_t, DAddr, u64) {});
        CHECK_FALSE(batch.pending_apply);
        CHECK_FALSE(batch.entries[0].landing.dropped);
        CHECK(batch.entries[0].landing.landed_required_only);
        CHECK(batch.entries[0].landing.written == 4);
        CHECK(batch.entries[0].landing.dropped_bytes == 12);
        CHECK(std::vector<u8>(ram.begin(), ram.begin() + 4) == std::vector<u8>{0x11, 0x22, 0x33, 0x44});
        CHECK(ram[8] == 0xAA);
        CHECK(ram[9] == 0xBB);
        CHECK(ram[4] == 0x00);
        CHECK_FALSE(gpu_modified.Intersects(base, 4));
        CHECK(gpu_modified.Intersects(base + 4, 12));
        Cleans remaining;
        gpu_modified.ForEach([&](DAddr lo, DAddr hi) { remaining.emplace_back(lo, hi - lo); });
        CHECK(remaining == Cleans{{base + 4, 12}});

        registry.Unregister(serial);
    }

    SECTION("case 3 (10.222/10.223): unlisted mid-Gather drops claimed early entry whole and retry delivers remaining GPU bytes") {
        Core::DirtyGuardRegistry registry;
        std::array<Core::GPUDirtyMemoryManager, 1> managers{Core::GPUDirtyMemoryManager{Core::DirtyGrain::B4, false}};
        const u64 serial = registry.Register(managers);

        std::vector<u8> ram_batch{0xE1, 0xE2, 0x00, 0x00};
        Common::RangeSet<DAddr> gpu_modified;
        gpu_modified.Add(base, 4);

        {
            // BeginGatherApply() active, PublishRanges() NOT called yet: GatheringApplies() > 0.
            auto apply_guard = registry.BeginGatherApply();
            CHECK(registry.PendingApplies() == 1);
            CHECK(registry.GatheringApplies() == 1);

            auto queue = make_claimed_queue(base, 4, 4);
            std::vector<Entry> popped;
            REQUIRE(queue.PopUpTo(5, [&](Entry& popped_entry) { popped.push_back(std::move(popped_entry)); }) == 1);

            Cleans cleaned;
            const auto batch = RD::LandBatchObserved(
                std::span<const Entry>(popped.data(), popped.size()), [&] { return snapshot_before(registry); },
                [&](std::size_t, DAddr addr, u64 offset, u64 length) {
                    std::copy_n(staging.data() + offset, length, ram_batch.data() + (addr - base));
                },
                [&](std::size_t, DAddr addr, u64 length) {
                    cleaned.emplace_back(addr, length);
                    gpu_modified.Subtract(addr, length);
                },
                [&] { return snapshot_after(registry); }, [](std::size_t, DAddr, u64) {});
            REQUIRE(batch.entries.size() == 1);
            CHECK(batch.pending_apply);
            CHECK_FALSE(batch.observed);
            const auto& landing = batch.entries[0].landing;
            CHECK(landing.dropped);
            CHECK(landing.dropped_pending_apply);
            CHECK(landing.dropped_required);
            CHECK_FALSE(landing.landed_required_only);
            CHECK(landing.written == 0);
            CHECK(landing.dropped_bytes == 4);
            CHECK(cleaned.empty());
            CHECK(ram_batch == std::vector<u8>{0xE1, 0xE2, 0x00, 0x00});

            // Single-entry LandObserved must also drop whole with dropped_required == true.
            std::vector<u8> ram_single{0xE1, 0xE2, 0x00, 0x00};
            const auto before = snapshot_before(registry);
            CHECK(before.pending != 0);
            Held written_pieces;
            int observe_calls = 0;
            const auto single = RD::LandObserved(
                popped[0], before.held, before.pending != 0, before.epoch, written_pieces,
                [&](DAddr addr, u64 offset, u64 length) {
                    std::copy_n(staging.data() + offset, length, ram_single.data() + (addr - base));
                },
                [&](DAddr addr, u64 length) { cleaned.emplace_back(addr, length); },
                [&] {
                    ++observe_calls;
                    return snapshot_after(registry);
                },
                [](DAddr, u64) {});
            CHECK(single.landing.dropped);
            CHECK(single.landing.dropped_pending_apply);
            CHECK(single.landing.dropped_required);
            CHECK_FALSE(single.landing.landed_required_only);
            CHECK(single.landing.written == 0);
            CHECK(observe_calls == 0);
            CHECK(cleaned.empty());
            CHECK(ram_single == std::vector<u8>{0xE1, 0xE2, 0x00, 0x00});
        }

        // Empty-return guard release: PendingApplies and GatheringApplies return to 0 with zero locks.
        CHECK(registry.PendingApplies() == 0);
        CHECK(registry.GatheringApplies() == 0);

        // Simulate retry outside buffer_cache.mutex: InvalidateGPUCache applies [base, base + 2), canceling it from
        // gpu_modified, then the retry downloads only the remaining [base + 2, base + 4) as a non-early read entry.
        gpu_modified.Subtract(base, 2);
        Cleans to_download;
        gpu_modified.ForEachInRange(base, 4, [&](DAddr lo, DAddr hi) { to_download.emplace_back(lo, hi - lo); });
        REQUIRE(to_download == Cleans{{base + 2, 2}});

        Entry retry_entry;
        retry_entry.tick = 6;
        retry_entry.AddCopy(base + 2, 2, 2);
        std::vector<Entry> retry_batch;
        retry_batch.push_back(std::move(retry_entry));
        const auto retry_landed = RD::LandBatchObserved(
            std::span<const Entry>(retry_batch.data(), retry_batch.size()), [&] { return snapshot_before(registry); },
            [&](std::size_t, DAddr addr, u64 offset, u64 length) {
                std::copy_n(staging.data() + offset, length, ram_batch.data() + (addr - base));
            },
            [&](std::size_t, DAddr addr, u64 length) { gpu_modified.Subtract(addr, length); },
            [&] { return snapshot_after(registry); }, [](std::size_t, DAddr, u64) {});
        CHECK_FALSE(retry_landed.entries[0].landing.dropped);
        CHECK(retry_landed.entries[0].landing.written == 2);
        CHECK(ram_batch == std::vector<u8>{0xE1, 0xE2, 0x33, 0x44});
        CHECK(gpu_modified.Empty());

        registry.Unregister(serial);
    }

    SECTION("case 4 (10.223): short read [0..4) in 4 KiB flush area claims only [0..4) and leaves sibling GPU-modified") {
        constexpr u64 area_size = 4096;
        constexpr u64 cpu_off = 100;
        std::vector<u8> big_staging(area_size, 0x77);
        big_staging[0] = 0x11;
        big_staging[1] = 0x22;
        big_staging[2] = 0x33;
        big_staging[3] = 0x44;
        std::vector<u8> ram(area_size, 0x00);
        ram[cpu_off + 0] = 0xAA;
        ram[cpu_off + 1] = 0xBB;
        ram[cpu_off + 2] = 0xCC;
        ram[cpu_off + 3] = 0xDD;

        Common::RangeSet<DAddr> gpu_modified;
        gpu_modified.Add(base, area_size);

        auto queue = make_claimed_queue(base, 4, area_size);
        std::vector<Entry> popped;
        REQUIRE(queue.PopUpTo(5, [&](Entry& popped_entry) { popped.push_back(std::move(popped_entry)); }) == 1);

        Cleans cleaned;
        const auto batch = RD::LandBatchObserved(
            std::span<const Entry>(popped.data(), popped.size()),
            [] { return RD::PostState<Held>{{{base + cpu_off, 4}}, 7, 0}; },
            [&](std::size_t, DAddr addr, u64 offset, u64 length) {
                std::copy_n(big_staging.data() + offset, length, ram.data() + (addr - base));
            },
            [&](std::size_t, DAddr addr, u64 length) {
                cleaned.emplace_back(addr, length);
                gpu_modified.Subtract(addr, length);
            },
            [] { return RD::PostState<Held>{{{base + cpu_off, 4}}, 7, 0}; }, [](std::size_t, DAddr, u64) {});
        CHECK_FALSE(batch.entries[0].landing.dropped);
        CHECK(batch.entries[0].landing.landed_required_only);
        CHECK(batch.entries[0].landing.written == 4);
        CHECK(batch.entries[0].landing.dropped_bytes == area_size - 4);
        CHECK(std::vector<u8>(ram.begin(), ram.begin() + 4) == std::vector<u8>{0x11, 0x22, 0x33, 0x44});
        CHECK(std::vector<u8>(ram.begin() + cpu_off, ram.begin() + cpu_off + 4) ==
              std::vector<u8>{0xAA, 0xBB, 0xCC, 0xDD});
        CHECK(ram[4] == 0x00);
        CHECK(cleaned == Cleans{{base, 4}});
        CHECK_FALSE(gpu_modified.Intersects(base, 4));
        CHECK(gpu_modified.Intersects(base, area_size)); // area_clean == false
    }

    SECTION("case 5: Gather starting during WriteBlockUnsafe triggers gather_during and retracts required from early_landed") {
        Core::DirtyGuardRegistry registry;
        std::array<Core::GPUDirtyMemoryManager, 1> managers{Core::GPUDirtyMemoryManager{Core::DirtyGrain::B4, false}};
        const u64 serial = registry.Register(managers);
        managers[0].Collect(cpu_other_addr, cpu_other_size);

        auto queue = make_claimed_queue();
        auto ram = make_guest_ram();
        std::vector<Entry> popped;
        REQUIRE(queue.PopUpTo(5, [&](Entry& popped_entry) { popped.push_back(std::move(popped_entry)); }) == 1);

        Cleans cleaned;
        Cleans retracted;
        std::optional<Core::DirtyGuardRegistry::GatherApplyGuard> mid_copy_guard;
        const auto before = snapshot_before(registry);
        CHECK(before.pending == 0);
        Held written_pieces;
        const auto landed = RD::LandObserved(
            popped[0], before.held, before.pending != 0, before.epoch, written_pieces,
            [&](DAddr addr, u64 offset, u64 length) {
                std::copy_n(staging.data() + offset, length, ram.data() + (addr - base));
                // A Gather opens while WriteBlockUnsafe is running.
                if (!mid_copy_guard.has_value()) {
                    mid_copy_guard.emplace(registry);
                }
            },
            [&](DAddr addr, u64 length) { cleaned.emplace_back(addr, length); },
            [&] { return snapshot_after(registry); },
            [&](DAddr addr, u64 length) { retracted.emplace_back(addr, length); });
        CHECK_FALSE(landed.landing.dropped);
        CHECK(landed.landing.landed_required_only);
        CHECK(landed.check.gather_during);
        CHECK(cleaned == Cleans{{reader_addr, reader_size}});
        CHECK(retracted == Cleans{{reader_addr, reader_size}});
        mid_copy_guard.reset();
        CHECK(registry.PendingApplies() == 0);
        CHECK(registry.GatheringApplies() == 0);

        registry.Unregister(serial);
    }

    SECTION("held write overlapping half of the reader range and another part preserves both CPU writes and lands GPU half") {
        auto queue = make_claimed_queue();
        auto ram = make_guest_ram();
        ram[0] = 0xE1;
        ram[1] = 0xE2;
        std::vector<Entry> popped;
        REQUIRE(queue.PopUpTo(5, [&](Entry& popped_entry) { popped.push_back(std::move(popped_entry)); }) == 1);
        Cleans cleaned;
        const Held held_writes{{reader_addr, 2}, {cpu_other_addr, cpu_other_size}};
        const auto landed = RD::LandGuarded(
            popped[0], held_writes, false,
            [&](DAddr addr, u64 offset, u64 length) {
                std::copy_n(staging.data() + offset, length, ram.data() + (addr - base));
            },
            [&](DAddr addr, u64 length) { cleaned.emplace_back(addr, length); });
        CHECK_FALSE(landed.dropped);
        CHECK(landed.landed_required_only);
        CHECK(landed.written == 2);
        CHECK(landed.over_held == 2);
        CHECK(landed.first_over_held == reader_addr);
        CHECK(landed.dropped_bytes == entry_size - reader_size);
        CHECK(std::vector<u8>(ram.begin(), ram.begin() + 4) == std::vector<u8>{0xE1, 0xE2, 0x33, 0x44});
        CHECK(std::vector<u8>(ram.begin() + 0x80, ram.begin() + 0x84) == std::vector<u8>{0xAA, 0xBB, 0xCC, 0xDD});
        CHECK(cleaned == Cleans{{reader_addr, reader_size}});
    }

    SECTION("batch marked by another entry drops unclaimed early entries whole while landing the claimed slice") {
        RD::Queue<int> queue;
        Entry claimed_early = MakeEarly(5, {{base, entry_size}});
        Entry unclaimed_early = MakeEarly(6, {{0x3000, 0x40}});
        Entry blocker = MakeEarly(7, {{0x5000, 0x40}});
        REQUIRE(queue.Push(claimed_early));
        REQUIRE(queue.Push(unclaimed_early));
        REQUIRE(queue.Push(blocker));
        queue.ClaimFresh(reader_addr, reader_size, [](DAddr, DAddr) {});
        std::vector<Entry> popped;
        REQUIRE(queue.PopUpTo(7, [&](Entry& popped_entry) { popped.push_back(std::move(popped_entry)); }) == 3);
        auto ram = make_guest_ram();
        const auto batch = RD::LandBatchObserved(
            std::span<const Entry>(popped.data(), popped.size()),
            [] { return RD::PostState<Held>{{{0x5010, 4}}, 7, 0}; },
            [&](std::size_t entry_idx, DAddr addr, u64 offset, u64 length) {
                REQUIRE(entry_idx == 0);
                std::copy_n(staging.data() + offset, length, ram.data() + (addr - base));
            },
            [](std::size_t, DAddr, u64) {}, [] { return RD::PostState<Held>{{{0x5010, 4}}, 7, 0}; },
            [](std::size_t, DAddr, u64) {});
        CHECK_FALSE(batch.entries[0].landing.dropped);
        CHECK(batch.entries[0].landing.landed_required_only);
        CHECK(batch.entries[0].landing.dropped_for_batch);
        CHECK(batch.entries[0].landing.dropped_bytes == entry_size - reader_size);
        CHECK(std::vector<u8>(ram.begin(), ram.begin() + 4) == std::vector<u8>{0x11, 0x22, 0x33, 0x44});
        CHECK(std::vector<u8>(ram.begin() + 0x80, ram.begin() + 0x84) == std::vector<u8>{0xAA, 0xBB, 0xCC, 0xDD});
        CHECK(batch.entries[1].landing.dropped);
        CHECK(batch.entries[1].landing.dropped_for_batch);
        CHECK_FALSE(batch.entries[1].landing.dropped_required);
        CHECK(batch.entries[2].landing.dropped);
        CHECK(batch.entries[2].landing.over_held == 4);
    }

    SECTION("Replaced clears required bytes and GpuRewrote keeps required bytes uncleaned") {
        auto queue = make_claimed_queue();
        CHECK(queue.Replaced(reader_addr, 2) == 2);
        queue.GpuRewrote(reader_addr + 2, 2);
        std::vector<Entry> popped;
        REQUIRE(queue.PopUpTo(5, [&](Entry& popped_entry) { popped.push_back(std::move(popped_entry)); }) == 1);
        auto ram = make_guest_ram();
        ram[0] = 0xF1;
        ram[1] = 0xF2;
        Cleans cleaned;
        const auto batch = RD::LandBatchObserved(
            std::span<const Entry>(popped.data(), popped.size()),
            [] { return RD::PostState<Held>{{{cpu_other_addr, cpu_other_size}}, 7, 0}; },
            [&](std::size_t, DAddr addr, u64 offset, u64 length) {
                std::copy_n(staging.data() + offset, length, ram.data() + (addr - base));
            },
            [&](std::size_t, DAddr addr, u64 length) { cleaned.emplace_back(addr, length); },
            [] { return RD::PostState<Held>{{{cpu_other_addr, cpu_other_size}}, 7, 0}; },
            [](std::size_t, DAddr, u64) {});
        CHECK_FALSE(batch.entries[0].landing.dropped);
        CHECK(batch.entries[0].landing.landed_required_only);
        CHECK(batch.entries[0].landing.written == 2);
        CHECK(std::vector<u8>(ram.begin(), ram.begin() + 4) == std::vector<u8>{0xF1, 0xF2, 0x33, 0x44});
        CHECK(cleaned.empty()); // GPU rewrote [reader_addr + 2, +4), so it stays GPU-modified
    }
}

// docs/critical-path-study.md 10.224 (D1-B1 permanent root-cause fix): LandingWriteGate + WaitGatheringDone.
namespace {
RD::PostState<Held> SnapshotBeforeWaiting(const Core::DirtyGuardRegistry& registry) {
    RD::PostState<Held> before;
    for (;;) {
        before.held.clear();
        before.epoch = 0;
        if (registry.GatheringApplies() != 0) {
            registry.WaitGatheringDone();
            continue;
        }
        registry.ForEach([&](u64, size_t, const Core::GPUDirtyMemoryManager& manager) {
            before.epoch += manager.GatherEpoch();
            manager.ForEachHeld([&before](PAddr addr, size_t size) { before.held.emplace_back(addr, size); });
        });
        if (registry.SnapshotApplying([&before](DAddr addr, u64 size) { before.held.emplace_back(addr, size); }) ==
            0) {
            break;
        }
        registry.WaitGatheringDone();
    }
    before.pending = 0;
    return before;
}

RD::PostState<Held> SnapshotAfterSimple(const Core::DirtyGuardRegistry& registry) {
    RD::PostState<Held> after;
    registry.ForEach([&](u64, size_t, const Core::GPUDirtyMemoryManager& manager) {
        after.epoch += manager.GatherEpoch();
        manager.ForEachHeld([&after](PAddr addr, size_t size) { after.held.emplace_back(addr, size); });
    });
    after.pending =
        registry.SnapshotApplying([&after](DAddr addr, u64 size) { after.held.emplace_back(addr, size); });
    return after;
}
} // namespace

TEST_CASE("policy native_read_back, D1-B1 landing write gate: during-copy guest write blocks until EndLanding",
          "[policy-pure]") {
    static constexpr DAddr base = 0x1000;
    const std::array<u8, 4> staging{0x11, 0x22, 0x33, 0x44};

    for (const bool use_batch : {false, true}) {
        for (const std::size_t slot : {std::size_t{0}, Core::LandingWriteGate::kSharedSlot}) {
            Core::LandingWriteGate gate;
            Core::DirtyGuardRegistry registry;
            std::array<Core::GPUDirtyMemoryManager, 1> managers{Core::GPUDirtyMemoryManager{Core::DirtyGrain::B4, false}};
            const u64 serial = registry.Register(managers);

            RD::Queue<int> queue;
            Entry early = MakeEarly(5, {{base, 4}});
            REQUIRE(queue.Push(early));
            queue.ClaimFresh(base, 4, [](DAddr, DAddr) {});
            std::vector<Entry> popped;
            REQUIRE(queue.PopUpTo(5, [&](Entry& popped_entry) { popped.push_back(std::move(popped_entry)); }) == 1);

            std::vector<u8> ram{0x00, 0x00, 0x00, 0x00};
            std::atomic<bool> l_mid_copy{false};
            std::atomic<bool> l_in_scope{false};
            std::atomic<bool> w_attempting{false};
            std::atomic<bool> w_entered_while_landing{false};

            std::thread writer([&] {
                while (!l_mid_copy.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }
                w_attempting.store(true, std::memory_order_release);
                gate.BeginGuestWrite(slot);
                w_entered_while_landing.store(l_in_scope.load(std::memory_order_acquire), std::memory_order_release);
                managers[0].Collect(base, 2);
                ram[0] = 0xE1;
                ram[1] = 0xE2;
                gate.EndGuestWrite(slot);
            });

            {
                const Core::LandingWriteGate::LandingScope landing_guard{gate};
                l_in_scope.store(true, std::memory_order_release);
                const auto write_fn = [&](DAddr addr, u64 offset, u64 length) {
                    l_mid_copy.store(true, std::memory_order_release);
                    while (!w_attempting.load(std::memory_order_acquire)) {
                        std::this_thread::yield();
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    std::copy_n(staging.data() + offset, length, ram.data() + (addr - base));
                };
                if (use_batch) {
                    const auto batch = RD::LandBatchObserved(
                        std::span<const Entry>(popped.data(), popped.size()),
                        [&] { return SnapshotBeforeWaiting(registry); },
                        [&](std::size_t, DAddr addr, u64 offset, u64 length) { write_fn(addr, offset, length); },
                        [](std::size_t, DAddr, u64) {}, [&] { return SnapshotAfterSimple(registry); },
                        [](std::size_t, DAddr, u64) {});
                    CHECK_FALSE(batch.entries[0].landing.dropped);
                    CHECK(batch.entries[0].landing.written == 4);
                } else {
                    const auto before = SnapshotBeforeWaiting(registry);
                    Held written_pieces;
                    const auto single = RD::LandObserved(
                        popped[0], before.held, before.pending != 0, before.epoch, written_pieces, write_fn,
                        [](DAddr, u64) {}, [&] { return SnapshotAfterSimple(registry); }, [](DAddr, u64) {});
                    CHECK_FALSE(single.landing.dropped);
                    CHECK(single.landing.written == 4);
                }
                l_in_scope.store(false, std::memory_order_release);
            }

            writer.join();
            CHECK_FALSE(w_entered_while_landing.load(std::memory_order_acquire));
            CHECK(ram == std::vector<u8>{0xE1, 0xE2, 0x33, 0x44});
            registry.Unregister(serial);
        }
    }
}

TEST_CASE("policy native_read_back, D1-B1 landing write gate: BeginLanding drains in-flight guest write before photo",
          "[policy-pure]") {
    static constexpr DAddr base = 0x1000;
    const std::array<u8, 8> staging{0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};

    for (const bool use_batch : {false, true}) {
        for (const std::size_t slot : {std::size_t{0}, Core::LandingWriteGate::kSharedSlot}) {
            Core::LandingWriteGate gate;
            Core::DirtyGuardRegistry registry;
            std::array<Core::GPUDirtyMemoryManager, 1> managers{Core::GPUDirtyMemoryManager{Core::DirtyGrain::B4, false}};
            const u64 serial = registry.Register(managers);

            RD::Queue<int> queue;
            Entry early = MakeEarly(5, {{base, 8}});
            REQUIRE(queue.Push(early));
            queue.ClaimFresh(base, 8, [](DAddr, DAddr) {});
            std::vector<Entry> popped;
            REQUIRE(queue.PopUpTo(5, [&](Entry& popped_entry) { popped.push_back(std::move(popped_entry)); }) == 1);

            std::vector<u8> ram(8, 0x00);
            std::atomic<bool> w_in_gate{false};
            std::atomic<bool> l_entering{false};
            std::atomic<bool> w_finished{false};

            std::thread writer([&] {
                gate.BeginGuestWrite(slot);
                w_in_gate.store(true, std::memory_order_release);
                while (!l_entering.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                managers[0].Collect(base, 4);
                ram[0] = 0xE1;
                ram[1] = 0xE2;
                ram[2] = 0xE3;
                ram[3] = 0xE4;
                w_finished.store(true, std::memory_order_release);
                gate.EndGuestWrite(slot);
            });

            while (!w_in_gate.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            l_entering.store(true, std::memory_order_release);

            bool saw_writer_finished = false;
            {
                const Core::LandingWriteGate::LandingScope landing_guard{gate};
                saw_writer_finished = w_finished.load(std::memory_order_acquire);
                const auto write_fn = [&](DAddr addr, u64 offset, u64 length) {
                    std::copy_n(staging.data() + offset, length, ram.data() + (addr - base));
                };
                if (use_batch) {
                    const auto batch = RD::LandBatchObserved(
                        std::span<const Entry>(popped.data(), popped.size()),
                        [&] { return SnapshotBeforeWaiting(registry); },
                        [&](std::size_t, DAddr addr, u64 offset, u64 length) { write_fn(addr, offset, length); },
                        [](std::size_t, DAddr, u64) {}, [&] { return SnapshotAfterSimple(registry); },
                        [](std::size_t, DAddr, u64) {});
                    CHECK_FALSE(batch.entries[0].landing.dropped);
                    CHECK(batch.entries[0].landing.over_held == 4);
                    CHECK(batch.entries[0].landing.written == 4);
                } else {
                    const auto before = SnapshotBeforeWaiting(registry);
                    Held written_pieces;
                    const auto single = RD::LandObserved(
                        popped[0], before.held, before.pending != 0, before.epoch, written_pieces, write_fn,
                        [](DAddr, u64) {}, [&] { return SnapshotAfterSimple(registry); }, [](DAddr, u64) {});
                    CHECK_FALSE(single.landing.dropped);
                    CHECK(single.landing.over_held == 4);
                    CHECK(single.landing.written == 4);
                }
            }

            writer.join();
            CHECK(saw_writer_finished);
            CHECK(ram == std::vector<u8>{0xE1, 0xE2, 0xE3, 0xE4, 0x55, 0x66, 0x77, 0x88});
            registry.Unregister(serial);
        }
    }
}

TEST_CASE("policy native_read_back, D1-B1 WaitGatheringDone: mid-Gather publishes ranges before landing snapshot",
          "[policy-pure]") {
    static constexpr DAddr base = 0x1000;
    const std::array<u8, 8> staging{0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};

    for (const bool use_batch : {false, true}) {
        Core::LandingWriteGate gate;
        Core::DirtyGuardRegistry registry;
        std::array<Core::GPUDirtyMemoryManager, 1> managers{Core::GPUDirtyMemoryManager{Core::DirtyGrain::B4, false}};
        const u64 serial = registry.Register(managers);

        std::vector<u8> ram{0xE1, 0xE2, 0xE3, 0xE4, 0x00, 0x00, 0x00, 0x00};
        managers[0].Collect(base, 4);

        RD::Queue<int> queue;
        Entry early = MakeEarly(5, {{base, 8}});
        REQUIRE(queue.Push(early));
        queue.ClaimFresh(base, 8, [](DAddr, DAddr) {});
        std::vector<Entry> popped;
        REQUIRE(queue.PopUpTo(5, [&](Entry& popped_entry) { popped.push_back(std::move(popped_entry)); }) == 1);

        std::atomic<bool> g_mid_gather{false};
        std::atomic<bool> l_done{false};

        std::thread gatherer([&] {
            std::vector<std::pair<u64, u64>> gathered;
            auto apply_guard = registry.BeginGatherApply(true);
            std::function<void(PAddr, size_t)> cb = [&](PAddr addr, size_t sz) {
                gathered.emplace_back(static_cast<u64>(addr), static_cast<u64>(sz));
            };
            managers[0].Gather(cb);
            g_mid_gather.store(true, std::memory_order_release);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            apply_guard.PublishRanges(gathered);
            while (!l_done.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
        });

        while (!g_mid_gather.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }

        {
            const Core::LandingWriteGate::LandingScope landing_guard{gate};
            const auto write_fn = [&](DAddr addr, u64 offset, u64 length) {
                std::copy_n(staging.data() + offset, length, ram.data() + (addr - base));
            };
            if (use_batch) {
                const auto batch = RD::LandBatchObserved(
                    std::span<const Entry>(popped.data(), popped.size()),
                    [&] { return SnapshotBeforeWaiting(registry); },
                    [&](std::size_t, DAddr addr, u64 offset, u64 length) { write_fn(addr, offset, length); },
                    [](std::size_t, DAddr, u64) {}, [&] { return SnapshotAfterSimple(registry); },
                    [](std::size_t, DAddr, u64) {});
                CHECK_FALSE(batch.pending_apply);
                CHECK_FALSE(batch.entries[0].landing.dropped);
                CHECK_FALSE(batch.entries[0].landing.dropped_required);
                CHECK(batch.entries[0].landing.over_held == 4);
                CHECK(batch.entries[0].landing.written == 4);
                CHECK(batch.entries[0].landing.dropped_bytes == 0);
            } else {
                const auto before = SnapshotBeforeWaiting(registry);
                CHECK(before.pending == 0);
                Held written_pieces;
                const auto single = RD::LandObserved(
                    popped[0], before.held, before.pending != 0, before.epoch, written_pieces, write_fn,
                    [](DAddr, u64) {}, [&] { return SnapshotAfterSimple(registry); }, [](DAddr, u64) {});
                CHECK_FALSE(single.landing.dropped);
                CHECK_FALSE(single.landing.dropped_required);
                CHECK(single.landing.over_held == 4);
                CHECK(single.landing.written == 4);
                CHECK(single.landing.dropped_bytes == 0);
            }
        }

        l_done.store(true, std::memory_order_release);
        gatherer.join();
        CHECK(ram == std::vector<u8>{0xE1, 0xE2, 0xE3, 0xE4, 0x55, 0x66, 0x77, 0x88});
        CHECK(registry.PendingApplies() == 0);
        CHECK(registry.GatheringApplies() == 0);
        registry.Unregister(serial);
    }

    // Empty Gather early-return wakes a waiting WaitGatheringDone() cleanly, and inactive guard is a no-op.
    {
        Core::DirtyGuardRegistry registry;
        {
            auto inactive = registry.BeginGatherApply(false);
            CHECK(registry.PendingApplies() == 0);
            CHECK(registry.GatheringApplies() == 0);
            const std::vector<std::pair<u64, u64>> dummy{{base, 4}};
            inactive.PublishRanges(dummy);
            CHECK(registry.PendingApplies() == 0);
        }
        std::atomic<bool> started{false};
        std::thread empty_gatherer([&] {
            auto guard = registry.BeginGatherApply(true);
            started.store(true, std::memory_order_release);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            // Exits without PublishRanges (empty cached_writes).
        });
        while (!started.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
        registry.WaitGatheringDone();
        empty_gatherer.join();
        CHECK(registry.PendingApplies() == 0);
        CHECK(registry.GatheringApplies() == 0);
    }
}

TEST_CASE("policy native_read_back, D1-B1 landing write gate: multi-threaded stress preserves guest and GPU halves",
          "[policy-pure]") {
    static constexpr DAddr base = 0x1000;
    static constexpr int kIterations = 200;
    const std::array<u8, 8> staging{0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};

    for (const bool use_batch : {false, true}) {
        for (const std::size_t slot : {std::size_t{0}, Core::LandingWriteGate::kSharedSlot}) {
            Core::LandingWriteGate gate;
            for (int iter = 0; iter < kIterations; ++iter) {
                Core::DirtyGuardRegistry registry;
                std::array<Core::GPUDirtyMemoryManager, 1> managers{
                    Core::GPUDirtyMemoryManager{Core::DirtyGrain::B4, false}};
                const u64 serial = registry.Register(managers);

                RD::Queue<int> queue;
                Entry early = MakeEarly(5, {{base, 8}});
                REQUIRE(queue.Push(early));
                queue.ClaimFresh(base, 8, [](DAddr, DAddr) {});
                std::vector<Entry> popped;
                REQUIRE(queue.PopUpTo(5, [&](Entry& popped_entry) { popped.push_back(std::move(popped_entry)); }) == 1);

                std::vector<u8> ram(8, 0x00);
                std::atomic<bool> go{false};

                std::thread writer([&] {
                    while (!go.load(std::memory_order_acquire)) {
                    }
                    gate.BeginGuestWrite(slot);
                    managers[0].Collect(base, 4);
                    ram[0] = 0xE1;
                    ram[1] = 0xE2;
                    ram[2] = 0xE3;
                    ram[3] = 0xE4;
                    gate.EndGuestWrite(slot);
                });

                std::thread lander([&] {
                    while (!go.load(std::memory_order_acquire)) {
                    }
                    const Core::LandingWriteGate::LandingScope landing_guard{gate};
                    const auto write_fn = [&](DAddr addr, u64 offset, u64 length) {
                        std::copy_n(staging.data() + offset, length, ram.data() + (addr - base));
                    };
                    if (use_batch) {
                        (void)RD::LandBatchObserved(
                            std::span<const Entry>(popped.data(), popped.size()),
                            [&] { return SnapshotBeforeWaiting(registry); },
                            [&](std::size_t, DAddr addr, u64 offset, u64 length) { write_fn(addr, offset, length); },
                            [](std::size_t, DAddr, u64) {}, [&] { return SnapshotAfterSimple(registry); },
                            [](std::size_t, DAddr, u64) {});
                    } else {
                        const auto before = SnapshotBeforeWaiting(registry);
                        Held written_pieces;
                        (void)RD::LandObserved(popped[0], before.held, before.pending != 0, before.epoch,
                                               written_pieces, write_fn, [](DAddr, u64) {},
                                               [&] { return SnapshotAfterSimple(registry); }, [](DAddr, u64) {});
                    }
                });

                go.store(true, std::memory_order_release);
                writer.join();
                lander.join();

                REQUIRE(ram == std::vector<u8>{0xE1, 0xE2, 0xE3, 0xE4, 0x55, 0x66, 0x77, 0x88});
                registry.Unregister(serial);
            }
        }
    }
}


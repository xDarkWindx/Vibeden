// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.186 (native_read_back=trap-async): video_core/buffer_cache/read_downloads.h, the read downloads
// in flight between the GPU side's submission and the reader's landing. Run by tools/policy-harness (-O2, ASan+UBSan).

#include <tuple>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/range_sets.h"
#include "common/range_sets.inc"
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

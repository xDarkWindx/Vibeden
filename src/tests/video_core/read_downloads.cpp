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

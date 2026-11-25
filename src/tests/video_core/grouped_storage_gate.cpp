// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.207 (policy grouped_storage): video_core/buffer_cache/grouped_storage_gate.h. Run by
// tools/frame-stats-harness and its grouped-storage-gate-mutants.py.

#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/buffer_cache/grouped_storage_gate.h"

namespace {
namespace S = VideoCommon::GroupedStorageGate;
using V = S::Verdict;
S::Range R(std::uint64_t gpu, std::uint64_t device, std::uint32_t size, bool contiguous = true) {
    return {.gpu_addr = gpu, .device_addr = device, .size = size, .contiguous = contiguous};
}
V Decide(std::vector<S::Range> ranges) {
    return S::Decide(ranges);
}
} // namespace

TEST_CASE("grouped storage gate: disjoint contiguous bindings and null ones skip the preparation", "[grouped-storage]") {
    CHECK(Decide({}) == V::Skip);
    CHECK(Decide({R(0x10000, 0x80000, 0x1000)}) == V::Skip);
    CHECK(Decide({R(0x10000, 0x80000, 0x1000), R(0x20000, 0x90000, 0x1000), R(0, 0, 0)}) == V::Skip);
    // Adjacent ranges are disjoint (the preparation groups only an overlap), in GPU and in device addresses.
    CHECK(Decide({R(0x10000, 0x80000, 0x1000), R(0x11000, 0x81000, 0x1000)}) == V::Skip);
    // The same range bound twice (two stages): one group of one range.
    CHECK(Decide({R(0x10000, 0x80000, 0x1000), R(0x10000, 0x80000, 0x1000)}) == V::Skip);
    // A null binding is never checked against the others, whatever its contiguity answer.
    CHECK(Decide({R(0, 0, 0x1000, false), R(0x10000, 0x80000, 0x1000)}) == V::Skip);
    CHECK(Decide({R(0x10000, 0, 0, false), R(0x10000, 0x80000, 0x1000)}) == V::Skip);
    // A null binding with a size reaching over another one (GPU address 0) is not compared with it, on either side.
    CHECK(Decide({R(0, 0, 0x20000, false), R(0x10000, 0x80000, 0x1000)}) == V::Skip);
    CHECK(Decide({R(0x10000, 0x80000, 0x1000), R(0, 0, 0x20000, false)}) == V::Skip);
}

TEST_CASE("grouped storage gate: what keeps the preparation", "[grouped-storage]") {
    CHECK(Decide({R(0x10000, 0x80000, 0x1000), R(0x20000, 0x90000, 0x1000, false)}) == V::NotContiguous);
    // A null binding with a device address: FindBuffer could find a buffer the preparation never looks for.
    CHECK(Decide({R(0, 0x80000, 0)}) == V::OddNull);
    CHECK(Decide({R(0x10000, 0x80000, 0)}) == V::OddNull);
    CHECK(Decide({R(0, 0x80000, 0x100)}) == V::OddNull);
    CHECK(Decide({R(0x10000, 0, 0x100)}) == V::OddNull); // not null, but no device address
    const std::uint64_t top = std::numeric_limits<std::uint64_t>::max();
    CHECK(Decide({R(top - 0xff, 0x80000, 0x100)}) == V::Overflow);
    CHECK(Decide({R(top - 0x100, 0x80000, 0x100)}) == V::Skip); // the end is exactly representable
    CHECK(Decide({R(0x10000, top - 0xff, 0x100)}) == V::Overflow);
    // A partial overlap in GPU addresses, and the same GPU range with another size or device address.
    CHECK(Decide({R(0x10000, 0x80000, 0x1000), R(0x10800, 0x80800, 0x1000)}) == V::GpuOverlap);
    CHECK(Decide({R(0x10000, 0x80000, 0x1000), R(0x10fff, 0x80fff, 0x10)}) == V::GpuOverlap);
    CHECK(Decide({R(0x10000, 0x80000, 0x1000), R(0x10000, 0x80000, 0x800)}) == V::GpuOverlap);
    CHECK(Decide({R(0x10000, 0x80000, 0x1000), R(0x10000, 0x90000, 0x1000)}) == V::GpuOverlap);
    // Two GPU views of one device range (also partly): the preparation checks and may throw.
    CHECK(Decide({R(0x10000, 0x80000, 0x1000), R(0x30000, 0x80000, 0x1000)}) == V::DeviceAlias);
    CHECK(Decide({R(0x10000, 0x80000, 0x1000), R(0x30000, 0x80fff, 0x1000)}) == V::DeviceAlias);
    CHECK(Decide({R(0x30000, 0x80fff, 0x1000), R(0x10000, 0x80000, 0x1000)}) == V::DeviceAlias);
    // The pairs are checked past the first binding too.
    CHECK(Decide({R(0x50000, 0xa0000, 0x100), R(0x10000, 0x80000, 0x1000), R(0x30000, 0x80000, 0x1000)}) ==
          V::DeviceAlias);
    CHECK(Decide({R(0x50000, 0xa0000, 0x100), R(0x10000, 0x80000, 0x1000), R(0x10800, 0x80800, 0x10)}) ==
          V::GpuOverlap);
}

TEST_CASE("grouped storage gate: past MaxChecked non-null bindings the preparation runs; null ones do not count",
          "[grouped-storage]") {
    std::vector<S::Range> ranges;
    for (std::size_t i = 0; i < S::MaxChecked; ++i) {
        ranges.push_back(R(0x100000 + i * 0x1000, 0x800000 + i * 0x1000, 0x1000));
    }
    ranges.push_back(R(0, 0, 0));
    CHECK(S::Decide(ranges) == V::Skip);
    ranges.push_back(R(0x900000, 0xf00000, 0x1000));
    CHECK(S::Decide(ranges) == V::TooMany);
}

TEST_CASE("grouped storage gate: the contiguity memo answers only its slot and its key", "[grouped-storage]") {
    S::ContiguityMemo<4> memo;
    const S::ContiguityKey key{.address_space = 1, .generation = 7, .gpu_addr = 0x10000, .size = 0x1000};
    CHECK(memo.Find(0, key) == nullptr);
    CHECK(memo.Find(0, S::ContiguityKey{}) == nullptr); // an empty slot does not answer the all-zero key
    memo.Store(0, key, true);
    REQUIRE(memo.Find(0, key) != nullptr);
    CHECK(*memo.Find(0, key));
    CHECK(memo.Find(1, key) == nullptr);
    CHECK(memo.Find(4, key) == nullptr); // out of range
    memo.Store(4, key, true);            // out of range: nothing kept, nothing written past the end
    CHECK(memo.Find(3, key) == nullptr);
    const auto differs = [&](auto change) {
        S::ContiguityKey other = key;
        change(other);
        return memo.Find(0, other) == nullptr;
    };
    CHECK(differs([](S::ContiguityKey& k) { ++k.address_space; }));
    CHECK(differs([](S::ContiguityKey& k) { k.generation += 2; }));
    CHECK(differs([](S::ContiguityKey& k) { k.gpu_addr += 0x10; }));
    CHECK(differs([](S::ContiguityKey& k) { k.size += 0x10; }));
    memo.Store(1, key, false);
    REQUIRE(memo.Find(1, key) != nullptr);
    CHECK_FALSE(*memo.Find(1, key));
    CHECK(*memo.Find(0, key));
}

TEST_CASE("grouped storage gate: counters by verdict, the line and its take", "[grouped-storage]") {
    S::Counters counters;
    S::Note(counters, V::Skip, false);
    S::Note(counters, V::Skip, false);
    S::Note(counters, V::Skip, true);
    S::Note(counters, V::GpuOverlap, false);
    S::Note(counters, V::NotContiguous, true);
    S::Add(counters.contiguity_hits, 6);
    S::Add(counters.contiguity_walks);
    S::Add(counters.verify_compared, 4);
    S::Add(counters.verify_not_compared);
    S::Add(counters.verify_mismatches);
    const S::Totals t = S::Take(counters);
    CHECK(t.skipped_draws == 2);
    CHECK(t.skipped_dispatches == 1);
    CHECK(t.prepared == 2);
    CHECK(t.verdicts[static_cast<std::size_t>(V::Skip)] == 3);
    CHECK(t.verdicts[static_cast<std::size_t>(V::GpuOverlap)] == 1);
    CHECK(t.verdicts[static_cast<std::size_t>(V::NotContiguous)] == 1);
    CHECK(t.contiguity_hits == 6);
    CHECK(t.contiguity_walks == 1);
    CHECK(t.verify_mismatches == 1);
    const S::Totals empty = S::Take(counters);
    CHECK(empty.skipped_draws == 0);
    CHECK(empty.prepared == 0);
    CHECK(empty.verdicts[static_cast<std::size_t>(V::Skip)] == 0);
    CHECK(empty.verify_mismatches == 0);
    CHECK(S::Format(t, 1.0, S::Mode::Needed) ==
          "Grouped storage (draw-path-plan 32.207): grouped_storage=needed; skipped the preparation for draws 2/s, "
          "dispatches 1/s; prepared 2/s (odd null 0/s, overflow 0/s, not contiguous 1/s, GPU overlap 1/s, device alias "
          "0/s, too many 0/s); contiguity answers kept 6/s, walked 1/s; verify compared 4/s, not compared (a buffer was "
          "deleted) 1/s, mismatches (must be 0) 1 in the window");
    CHECK(S::Format(t, 8.0, S::Mode::Verify).starts_with(
        "Grouped storage (draw-path-plan 32.207): grouped_storage=verify; would skip the preparation for draws 0/s, "
        "dispatches 0/s; prepared 0/s (odd null 0/s,"));
    CHECK(S::Format(t, 0.0, S::Mode::Needed).find("contiguity answers kept 0/s") != std::string::npos);
    CHECK(std::string{S::ModeName(S::Mode::Always)} == "always");
    CHECK(std::string{S::Name(V::DeviceAlias)} == "device alias");
}

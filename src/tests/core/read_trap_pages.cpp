// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.182 (native_read_back=trap): core/read_trap_pages.h, the core's side of the read traps.
// Run by tools/policy-harness (-O2, ASan+UBSan).

#include <set>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/read_trap_pages.h"

namespace {
namespace RT = Core::Memory::ReadTraps;
using Runs = std::vector<std::pair<u64, u64>>;
using PageList = std::vector<u64>;
} // namespace

TEST_CASE("policy native_read_back, read trap pages: the core protects armed pages only without reactive flushing, with fastmem, never under NCE",
          "[policy-pure]") {
    CHECK(RT::SelectiveProtection(true, false, true, false));
    CHECK_FALSE(RT::SelectiveProtection(false, false, true, false)); // policy off: the old path
    CHECK_FALSE(RT::SelectiveProtection(true, true, true, false));   // reactive flushing already traps every read
    CHECK_FALSE(RT::SelectiveProtection(true, false, false, false)); // no fastmem: every cached read is a callback
    CHECK_FALSE(RT::SelectiveProtection(true, false, true, true));   // NCE takes every fault as a write
    // Without selective protection every read of a cached page asks, as today; with it, only those over an armed page.
    CHECK(RT::AsksRasterizer(false, false));
    CHECK(RT::AsksRasterizer(false, true));
    CHECK(RT::AsksRasterizer(true, true));
    CHECK_FALSE(RT::AsksRasterizer(true, false));
}

TEST_CASE("policy native_read_back, read trap pages: arming protects runs of cached pages not armed yet", "[policy-pure]") {
    RT::Pages pages;
    const std::set<u64> uncached{13};
    Runs runs;
    const auto is_cached = [&](u64 page) { return !uncached.contains(page); };
    const auto protect = [&](u64 first, u64 count) { runs.emplace_back(first, count); };
    CHECK(pages.Arm(10, 16, is_cached, protect) == 5);
    CHECK(runs == Runs{{10, 3}, {14, 2}}); // page 13 is not cached: left out, the run splits
    CHECK(pages.Count() == 5);
    CHECK(pages.Armed(10, 11));
    CHECK_FALSE(pages.Armed(13, 14));
    CHECK_FALSE(pages.Armed(16, 100));
    CHECK_FALSE(pages.Armed(0, 10));
    // Armed again with a neighbour: only the neighbour is protected.
    runs.clear();
    CHECK(pages.Arm(9, 12, is_cached, protect) == 1);
    CHECK(runs == Runs{{9, 1}});
    CHECK(pages.Count() == 6);
    // Nothing new: no protection call.
    runs.clear();
    CHECK(pages.Arm(10, 13, is_cached, protect) == 0);
    CHECK(runs.empty());
}

TEST_CASE("policy native_read_back, read trap pages: a read disarms its armed pages and gives each its read permission back", "[policy-pure]") {
    RT::Pages pages;
    pages.Arm(
        20, 25, [](u64) { return true; }, [](u64, u64) {});
    PageList unprotected;
    CHECK(pages.Disarm(21, 23, [&](u64 page) { unprotected.push_back(page); }) == 2);
    CHECK(unprotected == PageList{21, 22});
    CHECK(pages.Count() == 3);
    CHECK_FALSE(pages.Armed(21, 23));
    CHECK(pages.Armed(20, 21));
    CHECK(pages.Armed(23, 25));
    unprotected.clear();
    CHECK(pages.Disarm(0, 20, [&](u64 page) { unprotected.push_back(page); }) == 0);
    CHECK(unprotected.empty());
    // A page cached again with read permission loses it again while it stays armed.
    PageList reprotected;
    CHECK(pages.Reprotect(19, 30, [&](u64 page) { reprotected.push_back(page); }) == 3);
    CHECK(reprotected == PageList{20, 23, 24});
    CHECK(pages.Disarm(0, 100, [](u64) {}) == 3);
    CHECK(pages.Count() == 0);
}

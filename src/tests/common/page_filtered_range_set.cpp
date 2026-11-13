// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// CQ4 (docs/perf-ledger.md 9.2 and 9.3): Common::PageFilteredRangeSet against the plain Common::RangeSet it wraps.
// Run by tools/cq-harness and by tests.exe.

#include <cstdint>
#include <random>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/page_filtered_range_set.h"
#include "common/range_sets.h"
#include "common/range_sets.inc"

namespace {

// The buffer cache's instance: 34-bit device addresses, 4 KiB pages.
using Set = Common::PageFilteredRangeSet<u64, 34>;
using Plain = Common::RangeSet<u64>;
constexpr u64 Page = Set::PageSize;
constexpr u64 Top = u64{1} << 34;

using Spans = std::vector<std::pair<u64, u64>>;

template <typename S>
Spans InRange(const S& set, u64 addr, u64 size) {
    Spans spans;
    set.ForEachInRange(addr, size, [&](u64 start, u64 end) { spans.emplace_back(start, end); });
    return spans;
}

bool PlainTouchesPage(const Plain& plain, u64 page) {
    return plain.Intersects(page * Page, Page);
}

} // Anonymous namespace

TEST_CASE("page filtered range set: the map size is within its ceiling", "[page-filtered-range-set]") {
    STATIC_REQUIRE(Set::MapBytes == 512 * 1024);
    STATIC_REQUIRE(Set::MapBytes <= 1024 * 1024);
}

TEST_CASE("page filtered range set: random Add, Subtract and Clear agree with the plain set",
          "[page-filtered-range-set]") {
    // A window of 48 pages, placed so that it straddles a 64-page word of the map, plus a few pages at the top of the
    // map with spans that reach past it.
    for (const u64 base : {u64{0}, u64{40} * Page, Top - 24 * Page}) {
        std::mt19937_64 rng(0xC04 + base);
        Set set;
        Plain plain;
        const u64 window = 48 * Page;
        const auto pick_span = [&] {
            const u64 addr = base + rng() % window;
            u64 size = 1 + rng() % (3 * Page);
            if (rng() % 8 == 0) {
                size = 1 + rng() % (20 * Page); // long spans that cover pages whole
            }
            return std::pair{addr, size};
        };
        for (int step = 0; step < 4000; ++step) {
            const auto [addr, size] = pick_span();
            const unsigned op = static_cast<unsigned>(rng() % 100);
            if (op < 50) {
                set.Add(addr, size);
                plain.Add(addr, size);
            } else if (op < 99) {
                set.Subtract(addr, size);
                plain.Subtract(addr, size);
            } else {
                set.Clear();
                plain.Clear();
            }
            REQUIRE(set.Empty() == plain.Empty());
            // The map is exact for every page of the map in the window.
            bool pages_agree = true;
            for (u64 page = base / Page; page < (base + window) / Page + 4 && page < Set::MapPages; ++page) {
                if (set.PageMarked(page) != PlainTouchesPage(plain, page)) {
                    pages_agree = false;
                    UNSCOPED_INFO("base " << base << " step " << step << ": page " << page << " marked "
                                          << set.PageMarked(page));
                }
            }
            REQUIRE(pages_agree);
            bool queries_agree = true;
            for (int q = 0; q < 8; ++q) {
                const auto [qa, qs] = pick_span();
                if (set.Intersects(qa, qs) != plain.Intersects(qa, qs)) {
                    queries_agree = false;
                    UNSCOPED_INFO("base " << base << " step " << step << ": Intersects(" << qa << ", " << qs << ")");
                }
            }
            REQUIRE(queries_agree);
            const auto [ra, rs] = pick_span();
            REQUIRE(InRange(set, ra, rs) == InRange(plain, ra, rs));
        }
    }
}

TEST_CASE("page filtered range set: two ranges in one page, one removed, the other is still found",
          "[page-filtered-range-set]") {
    Set set;
    set.Add(0x5000, 16);
    set.Add(0x5100, 16);
    set.Subtract(0x5000, 16);
    bool by_map = true;
    CHECK(set.Intersects(0x5100, 4, by_map));
    CHECK_FALSE(by_map);
    CHECK_FALSE(set.Intersects(0x5000, 16));
    CHECK(set.PageMarked(5));
    // Remove the other one too: the page is clear and the map alone answers.
    set.Subtract(0x5100, 16);
    CHECK_FALSE(set.PageMarked(5));
    CHECK_FALSE(set.Intersects(0x5100, 4, by_map));
    CHECK(by_map);
    // Removing a span that does not reach a range keeps it, and its page.
    set.Add(0x7010, 8);
    set.Subtract(0x7000, 0x10);
    CHECK(set.PageMarked(7));
    CHECK(set.Intersects(0x7010, 1));
}

TEST_CASE("page filtered range set: a query over several pages sees a range in any of them",
          "[page-filtered-range-set]") {
    Set set;
    set.Add(0x3FFF0 + 3 * Page, 4); // only in the fourth page of the query below
    CHECK(set.Intersects(0x3FFF0, 3 * Page + 8));
    CHECK_FALSE(set.Intersects(0x3FFF0, 3 * Page));
    // Across a 64-page word of the map.
    set.Add(64 * Page + 8, 4);
    CHECK(set.Intersects(60 * Page, 4 * Page + 9));
}

TEST_CASE("page filtered range set: negative queries are answered by the map", "[page-filtered-range-set]") {
    Set set;
    bool by_map = false;
    CHECK_FALSE(set.Intersects(0x1000, 4, by_map)); // nothing added yet: no map either
    CHECK(by_map);
    CHECK_FALSE(set.Intersects(0x1000, 0, by_map));
    set.Add(0x10000, 0x100);
    CHECK_FALSE(set.Intersects(0x1000, 4, by_map));
    CHECK(by_map);
    CHECK_FALSE(set.Intersects(0x10100, 4, by_map)); // marked page, past the range: the tree says no
    CHECK_FALSE(by_map);
    CHECK(set.Intersects(0x100FF, 1, by_map));
    CHECK_FALSE(by_map);
    set.Clear();
    CHECK_FALSE(set.PageMarked(0x10));
    CHECK_FALSE(set.Intersects(0x10000, 4, by_map));
    CHECK(by_map);
}

TEST_CASE("page filtered range set: ranges and queries past the map stay exact", "[page-filtered-range-set]") {
    Set set;
    set.Add(Top + 0x20, 8); // wholly past the map
    bool by_map = true;
    CHECK(set.Intersects(Top + 0x24, 1, by_map));
    CHECK_FALSE(by_map);
    CHECK(set.Intersects(Top - 4, 0x30)); // starts inside the map, ends past it
    CHECK_FALSE(set.Intersects(Top + 0x28, 8));
    set.Add(Top - 8, 16); // straddles the top
    CHECK(set.PageMarked(Set::MapPages - 1));
    CHECK(set.Intersects(Top - 1, 1));
    set.Subtract(Top - 8, 16);
    CHECK_FALSE(set.PageMarked(Set::MapPages - 1));
    CHECK(set.Intersects(Top + 0x20, 8));
    // A span up to the top of the address type.
    set.Subtract(Top, ~u64{0} - Top);
    CHECK(set.Empty());
}

TEST_CASE("page filtered range set: a huge sparse Subtract costs no lookup per page", "[page-filtered-range-set]") {
    Set set;
    Plain plain;
    const std::vector<std::pair<u64, u64>> ranges{
        {0x0, 0x10}, {0x12345678, 0x40}, {0x200000000, 0x3000}, {0x2FFFFFFF0, 0x20}, {Top - 0x10, 0x10}};
    for (const auto& [addr, size] : ranges) {
        set.Add(addr, size);
        plain.Add(addr, size);
    }
    // The whole device space, aligned: every page is covered whole and no lookup is needed.
    const u64 before = set.RecomputeLookups();
    set.Subtract(0, Top);
    CHECK(set.RecomputeLookups() - before == 0);
    CHECK(set.Empty());
    for (const auto& [addr, size] : ranges) {
        CHECK_FALSE(set.PageMarked(addr / Page));
        CHECK_FALSE(set.PageMarked((addr + size - 1) / Page));
    }
    // Unaligned at both ends, with ranges left in both end pages: two lookups at most, and both ends stay marked.
    for (const auto& [addr, size] : ranges) {
        set.Add(addr, size);
        plain.Add(addr, size);
    }
    const u64 before_unaligned = set.RecomputeLookups();
    set.Subtract(0x8, Top - 0x10);
    plain.Subtract(0x8, Top - 0x10);
    CHECK(set.RecomputeLookups() - before_unaligned <= 2);
    CHECK(set.PageMarked(0));
    CHECK(set.PageMarked(Set::MapPages - 1));
    CHECK_FALSE(set.PageMarked(0x12345678 / Page));
    CHECK(set.Intersects(0x0, 8));
    CHECK(plain.Intersects(0x0, 8));
    CHECK(set.Intersects(Top - 8, 8));
    CHECK_FALSE(set.Intersects(0x200000000, 0x3000));
}

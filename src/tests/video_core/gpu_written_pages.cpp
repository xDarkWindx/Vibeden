// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/gpu-produced-data-plan.md 15.13 step 2 against the real video_core/gpu_written_pages.h. The first two cases are
// the Lichii's (xDarkWindx/xLichx nx2 87d84d5, src/tests/video_core/gpu_written_pages.cpp) on our interface; the rest
// widen them (word borders, the end of the space, Clear, the memo of ranges).

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <random>
#include <set>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "video_core/gpu_written_pages.h"

namespace {
using VideoCommon::GpuWrittenPages;
using u64 = std::uint64_t;
// kPage, not page: a global named page hides the locals of video_core/render_pages.h and page_ledger.h (C4459, TEST-B1).
constexpr u64 kPage = GpuWrittenPages::PageSize;

std::unique_ptr<GpuWrittenPages> Fresh() {
    auto pages = std::make_unique<GpuWrittenPages>();
    pages->Clear();
    return pages;
}
} // namespace

TEST_CASE("gpu written pages: Any sees every page a write marked", "[gpu-written-pages]") {
    auto pages = Fresh();
    constexpr u64 base = 0x10000000;
    CHECK_FALSE(pages->Any(base, 64 * kPage));

    pages->Mark(base + 3 * kPage + 100, 8);
    CHECK(pages->Any(base + 3 * kPage, 1));
    CHECK(pages->Any(base + 4 * kPage - 1, 1));
    CHECK(pages->Any(base, 3 * kPage + 1));
    CHECK(pages->Any(base + 3 * kPage - 4, 8));
    CHECK(pages->Any(base, 64 * kPage));
    CHECK_FALSE(pages->Any(base, 3 * kPage));
    CHECK_FALSE(pages->Any(base + 4 * kPage, 60 * kPage));
    CHECK_FALSE(pages->Any(base + 3 * kPage, 0));

    pages->Mark(base + 63 * kPage + kPage - 1, 2);
    CHECK(pages->Any(base + 64 * kPage, 1));
    CHECK_FALSE(pages->Any(base + 65 * kPage, kPage));

    // Past the space, or wrapping: cannot be ruled out.
    const u64 space_end = GpuWrittenPages::Pages * kPage;
    CHECK(pages->Any(space_end - 4, 8));
    CHECK(pages->Any(space_end, kPage));
    CHECK(pages->Any(~u64{0} - 3, 8));

    pages->Clear();
    CHECK_FALSE(pages->Any(base, 128 * kPage));
}

TEST_CASE("gpu written pages: Mark sets exactly the pages a range touches", "[gpu-written-pages]") {
    auto pages = Fresh();
    constexpr u64 base = 0x20000000;
    constexpr u64 first_word = base / kPage / 64;
    std::mt19937_64 rng{7};
    for (int round = 0; round < 200; ++round) {
        pages->Clear();
        std::array<u64, 8> expected{};
        for (int write = 0; write < 3; ++write) {
            const u64 offset = rng() % (6 * 64 * kPage);
            const u64 size = 1 + rng() % (2 * 64 * kPage);
            pages->Mark(base + offset, size);
            for (u64 p = offset / kPage; p <= (offset + size - 1) / kPage; ++p) {
                expected[p / 64] |= u64{1} << (p % 64);
            }
        }
        for (u64 word = 0; word < expected.size(); ++word) {
            INFO("round " << round << " word " << word);
            REQUIRE(pages->Word(first_word + word) == expected[word]);
        }
        REQUIRE(pages->Word(first_word - 1) == 0);
        // Any agrees with the oracle page by page.
        for (u64 p = 0; p < expected.size() * 64; ++p) {
            const bool marked = ((expected[p / 64] >> (p % 64)) & 1) != 0;
            REQUIRE(pages->Any(base + p * kPage + (p % 7), 1) == marked);
            REQUIRE(pages->Test(base + p * kPage) == marked);
        }
    }
    // The last three pages of the space; nothing past it.
    pages->Clear();
    pages->Mark((GpuWrittenPages::Pages - 3) * kPage, 16 * kPage);
    CHECK(pages->Word(GpuWrittenPages::Words - 1) == u64{7} << 61);
    CHECK(pages->Word(GpuWrittenPages::Words - 2) == 0);
}

TEST_CASE("gpu written pages: word borders and whole words", "[gpu-written-pages]") {
    auto pages = Fresh();
    constexpr u64 base = 0x40000000; // page index a multiple of 64
    // The last page of a word and the first of the next, one byte each side of the border.
    pages->Mark(base + 64 * kPage - 1, 2);
    CHECK(pages->Word(base / kPage / 64) == u64{1} << 63);
    CHECK(pages->Word(base / kPage / 64 + 1) == 1);
    // A whole word (mask of 64 bits) and the next whole word, from one range.
    pages->Clear();
    pages->Mark(base, 128 * kPage);
    CHECK(pages->Word(base / kPage / 64) == ~u64{0});
    CHECK(pages->Word(base / kPage / 64 + 1) == ~u64{0});
    CHECK(pages->Word(base / kPage / 64 + 2) == 0);
    CHECK(pages->Word(base / kPage / 64 - 1) == 0);
    // A range that ends exactly at a page border does not touch the next page.
    pages->Clear();
    pages->Mark(base + 5 * kPage, kPage);
    CHECK(pages->Test(base + 5 * kPage));
    CHECK_FALSE(pages->Test(base + 6 * kPage));
    CHECK_FALSE(pages->Test(base + 4 * kPage));
    // Marking again an already marked range changes nothing.
    pages->Mark(base + 5 * kPage + 17, 3);
    CHECK(pages->Word(base / kPage / 64) == u64{1} << 5);
    // Size zero marks nothing.
    pages->Mark(base + 9 * kPage, 0);
    CHECK_FALSE(pages->Test(base + 9 * kPage));
}

TEST_CASE("gpu written pages: Mark counts the words of the bitmap it read", "[gpu-written-pages]") {
    // 15.9 item 1 (statistics): one word per 64 pages a range touches, wherever it starts.
    auto pages = Fresh();
    constexpr u64 base = 0x40000000;
    CHECK(pages->Mark(base, 128 * kPage) == 2);
    CHECK(pages->Mark(base + 64 * kPage - 1, 2) == 2);
    CHECK(pages->Mark(base + 3 * kPage, kPage) == 1);
    CHECK(pages->Mark(base + 10 * kPage, 0) == 0);
    CHECK(pages->Mark(GpuWrittenPages::Pages * kPage, kPage) == 0);
    // Already marked: the words are still read (the memo of the caller is what spares them).
    CHECK(pages->Mark(base, 65 * kPage) == 2);
}

TEST_CASE("gpu written pages: the end of the address space", "[gpu-written-pages]") {
    auto pages = Fresh();
    const u64 space_end = GpuWrittenPages::Pages * kPage;
    // Starting past the space: nothing (no device page there).
    pages->Mark(space_end, kPage);
    pages->Mark(~u64{0} - 3, 8);
    for (std::size_t word = GpuWrittenPages::Words - 4; word < GpuWrittenPages::Words; ++word) {
        CHECK(pages->Word(word) == 0);
    }
    CHECK_FALSE(pages->Test(space_end));
    // Starting inside and leaving it: up to the last page; a size that wraps the 64-bit range too.
    pages->Mark(space_end - 4, 8);
    CHECK(pages->Word(GpuWrittenPages::Words - 1) == u64{1} << 63);
    pages->Clear();
    pages->Mark(space_end - 2 * kPage, ~u64{0});
    CHECK(pages->Word(GpuWrittenPages::Words - 1) == u64{3} << 62);
    CHECK(pages->Test(space_end - 1));
    // Page zero, the first bit.
    pages->Clear();
    pages->Mark(0, 1);
    CHECK(pages->Word(0) == 1);
    CHECK(pages->Any(0, kPage));
    CHECK_FALSE(pages->Any(kPage, kPage));
}

TEST_CASE("gpu written pages: All needs every page a range touches; Unmark is the inverse of Mark",
          "[gpu-written-pages]") {
    auto pages = Fresh();
    constexpr u64 base = 0x10000000;
    // A write that crosses two pages needs both bits.
    pages->Mark(base + 5 * kPage, 1);
    CHECK(pages->All(base + 5 * kPage, kPage));
    CHECK(pages->All(base + 5 * kPage + 10, 20));
    CHECK_FALSE(pages->All(base + 5 * kPage + kPage - 4, 8)); // crosses into page 6
    CHECK_FALSE(pages->All(base + 4 * kPage + kPage - 4, 8)); // crosses from page 4
    pages->Mark(base + 6 * kPage, 1);
    CHECK(pages->All(base + 5 * kPage + kPage - 4, 8));
    CHECK(pages->All(base + 5 * kPage, 2 * kPage));
    CHECK_FALSE(pages->All(base + 5 * kPage, 2 * kPage + 1));
    // Nothing asserted for an empty range, past the space or wrapping.
    CHECK_FALSE(pages->All(base + 5 * kPage, 0));
    const u64 space_end = GpuWrittenPages::Pages * kPage;
    pages->Mark(space_end - kPage, kPage);
    CHECK(pages->All(space_end - kPage, kPage));
    CHECK_FALSE(pages->All(space_end - 4, 8));
    CHECK_FALSE(pages->All(~u64{0} - 3, 8));
    // Unmark clears the touched pages only, and only them.
    CHECK(pages->Unmark(base + 5 * kPage + 100, 8) == 1);
    CHECK_FALSE(pages->Test(base + 5 * kPage));
    CHECK(pages->Test(base + 6 * kPage));
    CHECK_FALSE(pages->All(base + 5 * kPage, 2 * kPage));
    CHECK(pages->Unmark(base, 0) == 0);
    CHECK(pages->Unmark(space_end, kPage) == 0);
    pages->Unmark(space_end - 4, ~u64{0});
    CHECK_FALSE(pages->Test(space_end - 1));
    // The word forms.
    pages->UnmarkWord(GpuWrittenPages::Words, ~u64{0}); // past the bitmap: ignored
    pages->MarkWord(0, 0b1010);
    CHECK(pages->Word(0) == 0b1010);
    pages->UnmarkWord(0, 0b0010);
    CHECK(pages->Word(0) == 0b1000);
}

TEST_CASE("gpu written pages: random Mark, Unmark, All and Any agree with a set of pages", "[gpu-written-pages]") {
    auto pages = Fresh();
    std::mt19937_64 rng{23};
    std::set<u64> oracle;
    constexpr u64 window = 300; // pages around a word border
    constexpr u64 base_page = 64 * 1000 - 100;
    for (int step = 0; step < 4000; ++step) {
        const u64 address = (base_page + rng() % window) * kPage + rng() % kPage;
        const u64 size = 1 + rng() % (5 * kPage);
        const u64 first = address / kPage;
        const u64 last = (address + size - 1) / kPage;
        if (rng() % 2 == 0) {
            // The order of the setting RMW does not change the bits (the held-write mirror's list pages use acq_rel).
            pages->Mark(address, size, rng() % 2 == 0 ? std::memory_order_relaxed : std::memory_order_acq_rel);
            for (u64 p = first; p <= last; ++p) {
                oracle.insert(p);
            }
        } else {
            pages->Unmark(address, size);
            for (u64 p = first; p <= last; ++p) {
                oracle.erase(p);
            }
        }
        const u64 q_address = (base_page + rng() % window) * kPage + rng() % kPage;
        const u64 q_size = 1 + rng() % (4 * kPage);
        bool all = true;
        bool any = false;
        for (u64 p = q_address / kPage; p <= (q_address + q_size - 1) / kPage; ++p) {
            all = all && oracle.count(p) != 0;
            any = any || oracle.count(p) != 0;
        }
        REQUIRE(pages->All(q_address, q_size) == all);
        REQUIRE(pages->Any(q_address, q_size) == any);
        REQUIRE(pages->AnySynchronized(q_address, q_size) == any);
    }
}

TEST_CASE("gpu written pages: AnySynchronized answers as Any and writes no bit (LW-B1)", "[gpu-written-pages]") {
    auto pages = Fresh();
    const u64 base = u64{64} * 1000 * kPage; // word 1000
    pages->Mark(base + 63 * kPage, 1, std::memory_order_acq_rel); // the last page of the word
    CHECK_FALSE(pages->AnySynchronized(base, 0));
    CHECK_FALSE(pages->AnySynchronized(base, 63 * kPage));
    CHECK(pages->AnySynchronized(base + 62 * kPage, 2 * kPage));
    CHECK(pages->AnySynchronized(base, 64 * kPage + 1)); // into the next word
    CHECK_FALSE(pages->AnySynchronized(base + 64 * kPage, 3 * kPage));
    CHECK(pages->AnySynchronized(~u64{0} - 10, 20));                          // wraps: the caller cannot rule it out
    CHECK(pages->AnySynchronized(GpuWrittenPages::Pages * kPage - 8, 16));   // leaves the space
    CHECK(pages->Word(1000) == u64{1} << 63);
    CHECK(pages->Word(1001) == 0);
}

TEST_CASE("gpu written pages: Clear forgets everything", "[gpu-written-pages]") {
    auto pages = Fresh();
    std::mt19937_64 rng{11};
    for (int i = 0; i < 64; ++i) {
        pages->Mark(rng() % (GpuWrittenPages::Pages * kPage), 1 + rng() % (8 * kPage));
    }
    pages->Clear();
    for (std::size_t word = 0; word < GpuWrittenPages::Words; ++word) {
        REQUIRE(pages->Word(word) == 0);
    }
}

TEST_CASE("gpu written pages: the session's set is one object", "[gpu-written-pages]") {
    auto& a = VideoCommon::SessionGpuWrittenPages();
    auto& b = VideoCommon::SessionGpuWrittenPages();
    CHECK(&a == &b);
    a.Clear();
    a.Mark(0x1000, 1);
    CHECK(b.Test(0x1000));
    a.Clear();
}

TEST_CASE("range memo: a range is applied once until it is forgotten", "[gpu-written-pages]") {
    VideoCommon::RangeMemo<16> memo;
    CHECK_FALSE(memo.Seen(0x1000, 64));
    CHECK(memo.Seen(0x1000, 64));
    // Same address, other size; same size, other address: distinct ranges.
    CHECK_FALSE(memo.Seen(0x1000, 128));
    CHECK_FALSE(memo.Seen(0x2000, 64));
    // Size zero has nothing to apply.
    CHECK(memo.Seen(0x3000, 0));
    memo.Clear();
    CHECK_FALSE(memo.Seen(0x1000, 128));
    CHECK_FALSE(memo.Seen(0x2000, 64));
}

TEST_CASE("range memo: a collision forgets, never claims a range it did not see", "[gpu-written-pages]") {
    // With four slots, many ranges collide. Seen may only answer true for a range taken before and not evicted: the
    // oracle is the last range stored in the slot, which the test cannot see, so it checks the safe direction only:
    // true implies the range was taken at some point before.
    VideoCommon::RangeMemo<4> memo;
    std::set<std::pair<u64, u64>> taken;
    std::mt19937_64 rng{12};
    for (int i = 0; i < 4000; ++i) {
        const u64 address = (rng() % 32) * 0x100;
        const u64 size = 1 + rng() % 4;
        const bool seen = memo.Seen(address, size);
        if (seen) {
            REQUIRE(taken.contains({address, size}));
        }
        taken.insert({address, size});
        // Asked again at once: now it is there.
        REQUIRE(memo.Seen(address, size));
    }
}

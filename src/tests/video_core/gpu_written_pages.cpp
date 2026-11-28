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
constexpr u64 page = GpuWrittenPages::PageSize;

std::unique_ptr<GpuWrittenPages> Fresh() {
    auto pages = std::make_unique<GpuWrittenPages>();
    pages->Clear();
    return pages;
}
} // namespace

TEST_CASE("gpu written pages: Any sees every page a write marked", "[gpu-written-pages]") {
    auto pages = Fresh();
    constexpr u64 base = 0x10000000;
    CHECK_FALSE(pages->Any(base, 64 * page));

    pages->Mark(base + 3 * page + 100, 8);
    CHECK(pages->Any(base + 3 * page, 1));
    CHECK(pages->Any(base + 4 * page - 1, 1));
    CHECK(pages->Any(base, 3 * page + 1));
    CHECK(pages->Any(base + 3 * page - 4, 8));
    CHECK(pages->Any(base, 64 * page));
    CHECK_FALSE(pages->Any(base, 3 * page));
    CHECK_FALSE(pages->Any(base + 4 * page, 60 * page));
    CHECK_FALSE(pages->Any(base + 3 * page, 0));

    pages->Mark(base + 63 * page + page - 1, 2);
    CHECK(pages->Any(base + 64 * page, 1));
    CHECK_FALSE(pages->Any(base + 65 * page, page));

    // Past the space, or wrapping: cannot be ruled out.
    const u64 space_end = GpuWrittenPages::Pages * page;
    CHECK(pages->Any(space_end - 4, 8));
    CHECK(pages->Any(space_end, page));
    CHECK(pages->Any(~u64{0} - 3, 8));

    pages->Clear();
    CHECK_FALSE(pages->Any(base, 128 * page));
}

TEST_CASE("gpu written pages: Mark sets exactly the pages a range touches", "[gpu-written-pages]") {
    auto pages = Fresh();
    constexpr u64 base = 0x20000000;
    constexpr u64 first_word = base / page / 64;
    std::mt19937_64 rng{7};
    for (int round = 0; round < 200; ++round) {
        pages->Clear();
        std::array<u64, 8> expected{};
        for (int write = 0; write < 3; ++write) {
            const u64 offset = rng() % (6 * 64 * page);
            const u64 size = 1 + rng() % (2 * 64 * page);
            pages->Mark(base + offset, size);
            for (u64 p = offset / page; p <= (offset + size - 1) / page; ++p) {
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
            REQUIRE(pages->Any(base + p * page + (p % 7), 1) == marked);
            REQUIRE(pages->Test(base + p * page) == marked);
        }
    }
    // The last three pages of the space; nothing past it.
    pages->Clear();
    pages->Mark((GpuWrittenPages::Pages - 3) * page, 16 * page);
    CHECK(pages->Word(GpuWrittenPages::Words - 1) == u64{7} << 61);
    CHECK(pages->Word(GpuWrittenPages::Words - 2) == 0);
}

TEST_CASE("gpu written pages: word borders and whole words", "[gpu-written-pages]") {
    auto pages = Fresh();
    constexpr u64 base = 0x40000000; // page index a multiple of 64
    // The last page of a word and the first of the next, one byte each side of the border.
    pages->Mark(base + 64 * page - 1, 2);
    CHECK(pages->Word(base / page / 64) == u64{1} << 63);
    CHECK(pages->Word(base / page / 64 + 1) == 1);
    // A whole word (mask of 64 bits) and the next whole word, from one range.
    pages->Clear();
    pages->Mark(base, 128 * page);
    CHECK(pages->Word(base / page / 64) == ~u64{0});
    CHECK(pages->Word(base / page / 64 + 1) == ~u64{0});
    CHECK(pages->Word(base / page / 64 + 2) == 0);
    CHECK(pages->Word(base / page / 64 - 1) == 0);
    // A range that ends exactly at a page border does not touch the next page.
    pages->Clear();
    pages->Mark(base + 5 * page, page);
    CHECK(pages->Test(base + 5 * page));
    CHECK_FALSE(pages->Test(base + 6 * page));
    CHECK_FALSE(pages->Test(base + 4 * page));
    // Marking again an already marked range changes nothing.
    pages->Mark(base + 5 * page + 17, 3);
    CHECK(pages->Word(base / page / 64) == u64{1} << 5);
    // Size zero marks nothing.
    pages->Mark(base + 9 * page, 0);
    CHECK_FALSE(pages->Test(base + 9 * page));
}

TEST_CASE("gpu written pages: Mark counts the words of the bitmap it read", "[gpu-written-pages]") {
    // 15.9 item 1 (statistics): one word per 64 pages a range touches, wherever it starts.
    auto pages = Fresh();
    constexpr u64 base = 0x40000000;
    CHECK(pages->Mark(base, 128 * page) == 2);
    CHECK(pages->Mark(base + 64 * page - 1, 2) == 2);
    CHECK(pages->Mark(base + 3 * page, page) == 1);
    CHECK(pages->Mark(base + 10 * page, 0) == 0);
    CHECK(pages->Mark(GpuWrittenPages::Pages * page, page) == 0);
    // Already marked: the words are still read (the memo of the caller is what spares them).
    CHECK(pages->Mark(base, 65 * page) == 2);
}

TEST_CASE("gpu written pages: the end of the address space", "[gpu-written-pages]") {
    auto pages = Fresh();
    const u64 space_end = GpuWrittenPages::Pages * page;
    // Starting past the space: nothing (no device page there).
    pages->Mark(space_end, page);
    pages->Mark(~u64{0} - 3, 8);
    for (std::size_t word = GpuWrittenPages::Words - 4; word < GpuWrittenPages::Words; ++word) {
        CHECK(pages->Word(word) == 0);
    }
    CHECK_FALSE(pages->Test(space_end));
    // Starting inside and leaving it: up to the last page; a size that wraps the 64-bit range too.
    pages->Mark(space_end - 4, 8);
    CHECK(pages->Word(GpuWrittenPages::Words - 1) == u64{1} << 63);
    pages->Clear();
    pages->Mark(space_end - 2 * page, ~u64{0});
    CHECK(pages->Word(GpuWrittenPages::Words - 1) == u64{3} << 62);
    CHECK(pages->Test(space_end - 1));
    // Page zero, the first bit.
    pages->Clear();
    pages->Mark(0, 1);
    CHECK(pages->Word(0) == 1);
    CHECK(pages->Any(0, page));
    CHECK_FALSE(pages->Any(page, page));
}

TEST_CASE("gpu written pages: All needs every page a range touches; Unmark is the inverse of Mark",
          "[gpu-written-pages]") {
    auto pages = Fresh();
    constexpr u64 base = 0x10000000;
    // A write that crosses two pages needs both bits.
    pages->Mark(base + 5 * page, 1);
    CHECK(pages->All(base + 5 * page, page));
    CHECK(pages->All(base + 5 * page + 10, 20));
    CHECK_FALSE(pages->All(base + 5 * page + page - 4, 8)); // crosses into page 6
    CHECK_FALSE(pages->All(base + 4 * page + page - 4, 8)); // crosses from page 4
    pages->Mark(base + 6 * page, 1);
    CHECK(pages->All(base + 5 * page + page - 4, 8));
    CHECK(pages->All(base + 5 * page, 2 * page));
    CHECK_FALSE(pages->All(base + 5 * page, 2 * page + 1));
    // Nothing asserted for an empty range, past the space or wrapping.
    CHECK_FALSE(pages->All(base + 5 * page, 0));
    const u64 space_end = GpuWrittenPages::Pages * page;
    pages->Mark(space_end - page, page);
    CHECK(pages->All(space_end - page, page));
    CHECK_FALSE(pages->All(space_end - 4, 8));
    CHECK_FALSE(pages->All(~u64{0} - 3, 8));
    // Unmark clears the touched pages only, and only them.
    CHECK(pages->Unmark(base + 5 * page + 100, 8) == 1);
    CHECK_FALSE(pages->Test(base + 5 * page));
    CHECK(pages->Test(base + 6 * page));
    CHECK_FALSE(pages->All(base + 5 * page, 2 * page));
    CHECK(pages->Unmark(base, 0) == 0);
    CHECK(pages->Unmark(space_end, page) == 0);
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
        const u64 address = (base_page + rng() % window) * page + rng() % page;
        const u64 size = 1 + rng() % (5 * page);
        const u64 first = address / page;
        const u64 last = (address + size - 1) / page;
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
        const u64 q_address = (base_page + rng() % window) * page + rng() % page;
        const u64 q_size = 1 + rng() % (4 * page);
        bool all = true;
        bool any = false;
        for (u64 p = q_address / page; p <= (q_address + q_size - 1) / page; ++p) {
            all = all && oracle.count(p) != 0;
            any = any || oracle.count(p) != 0;
        }
        REQUIRE(pages->All(q_address, q_size) == all);
        REQUIRE(pages->Any(q_address, q_size) == any);
        REQUIRE(pages->AnySynchronized(q_address, q_size) == any);
    }
}

TEST_CASE("gpu written pages: Mark says when a bit went from 0 to 1 (10.65.1 piece 3)", "[gpu-written-pages]") {
    auto pages = Fresh();
    const u64 base = u64{64} * 2000 * page; // word 2000
    bool set_new = false;
    pages->Mark(base + 2 * page, 1, std::memory_order_relaxed, &set_new);
    CHECK(set_new);
    set_new = false;
    pages->Mark(base + 2 * page, page, std::memory_order_relaxed, &set_new); // the same page: nothing new
    CHECK_FALSE(set_new);
    pages->Mark(base, 3 * page, std::memory_order_relaxed, &set_new); // two new pages next to the old one
    CHECK(set_new);
    set_new = false;
    pages->Mark(base, 3 * page, std::memory_order_relaxed, &set_new);
    CHECK_FALSE(set_new);
    pages->Mark(base + 2 * page, 63 * page, std::memory_order_relaxed, &set_new); // new ones in the next word only
    CHECK(set_new);
    set_new = false;
    pages->Mark(base, 0, std::memory_order_relaxed, &set_new); // empty
    CHECK_FALSE(set_new);
    CHECK(pages->Mark(base, page) == 1); // without the flag, as before
}

TEST_CASE("gpu written pages: AnySynchronized answers as Any and writes no bit (LW-B1)", "[gpu-written-pages]") {
    auto pages = Fresh();
    const u64 base = u64{64} * 1000 * page; // word 1000
    pages->Mark(base + 63 * page, 1, std::memory_order_acq_rel); // the last page of the word
    CHECK_FALSE(pages->AnySynchronized(base, 0));
    CHECK_FALSE(pages->AnySynchronized(base, 63 * page));
    CHECK(pages->AnySynchronized(base + 62 * page, 2 * page));
    CHECK(pages->AnySynchronized(base, 64 * page + 1)); // into the next word
    CHECK_FALSE(pages->AnySynchronized(base + 64 * page, 3 * page));
    CHECK(pages->AnySynchronized(~u64{0} - 10, 20));                          // wraps: the caller cannot rule it out
    CHECK(pages->AnySynchronized(GpuWrittenPages::Pages * page - 8, 16));   // leaves the space
    CHECK(pages->Word(1000) == u64{1} << 63);
    CHECK(pages->Word(1001) == 0);
}

TEST_CASE("gpu written pages: Clear forgets everything", "[gpu-written-pages]") {
    auto pages = Fresh();
    std::mt19937_64 rng{11};
    for (int i = 0; i < 64; ++i) {
        pages->Mark(rng() % (GpuWrittenPages::Pages * page), 1 + rng() % (8 * page));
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

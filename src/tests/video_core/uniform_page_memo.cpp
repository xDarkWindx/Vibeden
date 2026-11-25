// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.207 (policy uniform_page_memo): video_core/buffer_cache/uniform_page_memo.h. Run by
// tools/frame-stats-harness and its uniform-page-memo-mutants.py.

#include <cstdint>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "video_core/buffer_cache/uniform_page_memo.h"

namespace {
namespace U = VideoCommon::UniformPageMemo;
constexpr unsigned Grain = 12;
constexpr std::uint64_t Stable = 7; // odd: no change in progress (MapGeneration)
const int channel_a = 1;
const int channel_b = 2;
} // namespace

TEST_CASE("uniform page memo: a translation is answered inside its page, for its address space and generation",
          "[uniform-page-memo]") {
    U::Slot slot;
    const U::PageKey key = U::MakeKey(1, Stable, 0x12345678, Grain);
    CHECK(key.page == 0x12345);
    CHECK_FALSE(slot.Translate(key, 0x12345678, Grain).has_value()); // nothing kept yet
    CHECK_FALSE(slot.Translate(U::PageKey{}, 0, Grain).has_value());  // not even for the all-zero key
    REQUIRE(slot.Keep(key, 0x9000678, 0x12345678, Grain, Stable));
    CHECK(slot.device_page == 0x9000000); // the device address of the page's first byte
    CHECK(U::PageOffset(0x12345678, Grain) == 0x678);
    // The same page: the kept base plus the offset, wherever in the page (the ring slides).
    CHECK(slot.Translate(U::MakeKey(1, Stable, 0x12345000, Grain), 0x12345000, Grain) == 0x9000000);
    CHECK(slot.Translate(U::MakeKey(1, Stable, 0x12345ff0, Grain), 0x12345ff0, Grain) == 0x9000ff0);
    // The next page, another address space or a moved generation: no answer.
    CHECK_FALSE(slot.Translate(U::MakeKey(1, Stable, 0x12346000, Grain), 0x12346000, Grain).has_value());
    CHECK_FALSE(slot.Translate(U::MakeKey(1, Stable, 0x12344ff0, Grain), 0x12344ff0, Grain).has_value());
    CHECK_FALSE(slot.Translate(U::MakeKey(2, Stable, 0x12345678, Grain), 0x12345678, Grain).has_value());
    CHECK_FALSE(slot.Translate(U::MakeKey(1, Stable + 2, 0x12345678, Grain), 0x12345678, Grain).has_value());
    // A coarser grain (a big page) keeps a wider page.
    U::Slot big;
    REQUIRE(big.Keep(U::MakeKey(1, Stable, 0x10000, 16), 0x700000, 0x10000, 16, Stable));
    CHECK(big.Translate(U::MakeKey(1, Stable, 0x1f000, 16), 0x1f000, 16) == 0x70f000);
}

TEST_CASE("uniform page memo: a walk is kept only when the generation was stable before it and did not move",
          "[uniform-page-memo]") {
    U::Slot slot;
    const U::PageKey key = U::MakeKey(1, Stable, 0x5000, Grain);
    REQUIRE(slot.Keep(key, 0x8000, 0x5000, Grain, Stable));
    // A change in progress at the first read (even) forgets the page and keeps nothing.
    const U::PageKey changing = U::MakeKey(1, Stable + 1, 0x5000, Grain);
    CHECK_FALSE(slot.Keep(changing, 0x8000, 0x5000, Grain, Stable + 1));
    CHECK_FALSE(slot.Translate(key, 0x5000, Grain).has_value());
    // A change completed during the walk.
    REQUIRE(slot.Keep(key, 0x8000, 0x5000, Grain, Stable));
    CHECK_FALSE(slot.Keep(key, 0x8000, 0x5000, Grain, Stable + 2));
    CHECK_FALSE(slot.Translate(key, 0x5000, Grain).has_value());
}

TEST_CASE("uniform page memo: the slot's buffer serves only its channel, its epoch, its binding and a range inside it",
          "[uniform-page-memo]") {
    U::Slot slot;
    int asked = 0;
    const auto inside = [&] {
        ++asked;
        return true;
    };
    const auto outside = [&] {
        ++asked;
        return false;
    };
    CHECK(slot.Decide(&channel_a, 4, true, 3, inside) == U::Reuse::NoRecord);
    slot.Record(&channel_a, 4, 3);
    CHECK(slot.Decide(&channel_a, 4, true, 3, inside) == U::Reuse::Kept);
    CHECK(asked == 1);
    CHECK(slot.Decide(&channel_a, 4, true, 3, outside) == U::Reuse::OutOfBounds);
    CHECK(asked == 2);
    // The bounds are asked only when everything else holds.
    CHECK(slot.Decide(&channel_a, 4, false, 3, inside) == U::Reuse::NoRecord);
    CHECK(slot.Decide(&channel_b, 4, true, 3, inside) == U::Reuse::OtherChannel);
    CHECK(slot.Decide(&channel_a, 5, true, 3, inside) == U::Reuse::EpochMoved);
    CHECK(slot.Decide(&channel_a, 4, true, 2, inside) == U::Reuse::OtherBuffer);
    CHECK(asked == 2);
    // A newer record replaces the older one.
    slot.Record(&channel_b, 9, 6);
    CHECK(slot.Decide(&channel_b, 9, true, 6, inside) == U::Reuse::Kept);
    CHECK(slot.Decide(&channel_a, 9, true, 6, inside) == U::Reuse::OtherChannel);
    CHECK(slot.Decide(&channel_b, 4, true, 6, inside) == U::Reuse::EpochMoved);
}

TEST_CASE("uniform page memo: counters, the line and its take", "[uniform-page-memo]") {
    U::Counters counters;
    U::Add(counters.translations_kept, 9);
    U::Add(counters.translations_walked, 3);
    U::Add(counters.walks_not_kept);
    U::Note(counters, U::Reuse::Kept);
    U::Note(counters, U::Reuse::Kept);
    U::Note(counters, U::Reuse::EpochMoved);
    U::Note(counters, U::Reuse::OutOfBounds);
    U::Add(counters.verify_compared, 5);
    U::Add(counters.verify_mismatches);
    const U::Totals t = U::Take(counters);
    CHECK(t.translations_kept == 9);
    CHECK(t.translations_walked == 3);
    CHECK(t.walks_not_kept == 1);
    CHECK(t.reuse[static_cast<std::size_t>(U::Reuse::Kept)] == 2);
    CHECK(t.reuse[static_cast<std::size_t>(U::Reuse::EpochMoved)] == 1);
    CHECK(t.verify_compared == 5);
    const U::Totals empty = U::Take(counters);
    CHECK(empty.translations_kept == 0);
    CHECK(empty.walks_not_kept == 0);
    CHECK(empty.reuse[static_cast<std::size_t>(U::Reuse::Kept)] == 0);
    CHECK(empty.verify_mismatches == 0);
    CHECK(U::Format(t, 1.0, U::Mode::On) ==
          "Uniform page memo (draw-path-plan 32.207): uniform_page_memo=on; translations from the page kept 9/s, walked "
          "3/s (not kept: a mapping change overlapped 1/s); buffers kept 2/s, left to FindBuffer (no record 0/s, other "
          "channel 0/s, epoch moved 1/s, other buffer 0/s, out of bounds 1/s); verify compared 5/s, mismatches (must be "
          "0) 1 in the window");
    CHECK(U::Format(t, 0.0, U::Mode::Verify).starts_with(
        "Uniform page memo (draw-path-plan 32.207): uniform_page_memo=verify; translations from the page kept 0/s"));
    CHECK(std::string{U::ModeName(U::Mode::Off)} == "off");
    CHECK(std::string{U::Name(U::Reuse::OtherChannel)} == "other channel");
}

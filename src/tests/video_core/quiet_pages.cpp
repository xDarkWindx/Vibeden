// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 20.1 (ID): the bitmap and the epoch protocol of video_core/quiet_pages.h. Run by
// tools/frame-stats-harness (the [quiet-pages] cases) and by the emulator's test target.

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include "video_core/quiet_pages.h"

using VideoCommon::QuietPages;
using Range = QuietPages::Range;

namespace {
constexpr std::uint64_t P = QuietPages::PageSize;

std::unique_ptr<QuietPages> Make() {
    return std::make_unique<QuietPages>(); // 512 KiB: not on the stack
}

bool Set(QuietPages& q, std::uint64_t address, std::size_t size) {
    const std::array<Range, 1> ranges{Range{address, size}};
    return q.SetBatch(q.Epoch(), ranges);
}
} // namespace

TEST_CASE("quiet pages: range set and test across word and page boundaries", "[quiet-pages]") {
    auto q = Make();
    CHECK_FALSE(q->AllQuiet(0, P));
    // Pages 60..67 cross the first word boundary.
    REQUIRE(Set(*q, 60 * P, 8 * P));
    CHECK(q->AllQuiet(60 * P, 8 * P));
    CHECK(q->AllQuiet(63 * P + 5, P));      // spans pages 63 and 64
    CHECK(q->AllQuiet(60 * P, 1));          // one byte
    CHECK_FALSE(q->AllQuiet(59 * P, 2 * P)); // page 59 is not set
    CHECK_FALSE(q->AllQuiet(67 * P, 2 * P)); // page 68 is not set
    CHECK_FALSE(q->AllQuiet(60 * P, 9 * P));
    // The last page of a range that ends exactly on a boundary, and one byte past it.
    CHECK(q->AllQuiet(60 * P, 8 * P));
    CHECK_FALSE(q->AllQuiet(60 * P, 8 * P + 1));
    // A range whose last byte is the first byte of a page sets that page too.
    REQUIRE(Set(*q, 300 * P + 7, 3 * P - 7 + 1));
    CHECK(q->AllQuiet(300 * P + 7, 3 * P - 7 + 1));
    CHECK(q->Test(303 * P));
    CHECK_FALSE(q->Test(304 * P));
    // A full word, and a range of more than one word.
    REQUIRE(Set(*q, 128 * P, 200 * P));
    CHECK(q->AllQuiet(128 * P, 200 * P));
    CHECK_FALSE(q->AllQuiet(128 * P, 200 * P + 1));
    CHECK_FALSE(q->AllQuiet(127 * P, 200 * P));
}

TEST_CASE("quiet pages: empty, wrapping and out-of-space ranges answer false and set nothing", "[quiet-pages]") {
    auto q = Make();
    constexpr std::uint64_t end_of_space = QuietPages::Pages * P;
    CHECK_FALSE(q->AllQuiet(0, 0));
    CHECK_FALSE(q->AllQuiet(end_of_space, P));
    CHECK_FALSE(q->AllQuiet(end_of_space - P, 2 * P));
    CHECK_FALSE(q->AllQuiet(~std::uint64_t{0} - 10, 100));
    (void)Set(*q, end_of_space - P, 2 * P); // leaves the space: sets nothing, not even its valid first page
    CHECK_FALSE(q->AnySet(end_of_space - P, P));
    CHECK(Set(*q, 0, 0));
    CHECK_FALSE(q->AllQuiet(0, 0));
    // The last page of the space is valid.
    REQUIRE(Set(*q, end_of_space - P, P));
    CHECK(q->AllQuiet(end_of_space - P, P));
    CHECK_FALSE(q->AllQuiet(std::span<const Range>{}));
}

TEST_CASE("quiet pages: a batch is answered only when every page of every range is quiet", "[quiet-pages]") {
    auto q = Make();
    REQUIRE(Set(*q, 10 * P, 3 * P));
    REQUIRE(Set(*q, 100 * P, P));
    const std::array<Range, 2> both{Range{10 * P, 3 * P}, Range{100 * P, P}};
    CHECK(q->AllQuiet(both));
    // One page of the second range is not quiet: the batch is not answered, whichever range holds it.
    const std::array<Range, 2> second_partly{Range{10 * P, 3 * P}, Range{100 * P, 2 * P}};
    CHECK_FALSE(q->AllQuiet(second_partly));
    const std::array<Range, 2> first_partly{Range{10 * P, 4 * P}, Range{100 * P, P}};
    CHECK_FALSE(q->AllQuiet(first_partly));
    // ANY page quiet is not enough.
    const std::array<Range, 2> one_quiet{Range{50 * P, P}, Range{100 * P, P}};
    CHECK_FALSE(q->AllQuiet(one_quiet));
    CHECK_FALSE(q->AllQuiet(10 * P, 4 * P));
}

TEST_CASE("quiet pages: arming clears the bits of its pages and only those", "[quiet-pages]") {
    auto q = Make();
    REQUIRE(Set(*q, 0, 300 * P));
    const std::uint64_t before = q->Epoch();
    q->Arm(63 * P + 7, 2 * P); // touches pages 63, 64 and 65
    CHECK(q->Epoch() == before + 1);
    CHECK(q->AllQuiet(0, 63 * P));
    CHECK_FALSE(q->AllQuiet(63 * P, P));
    CHECK_FALSE(q->AllQuiet(64 * P, P));
    CHECK_FALSE(q->AllQuiet(65 * P, P));
    CHECK(q->AllQuiet(66 * P, 234 * P));
    CHECK_FALSE(q->AllQuiet(0, 300 * P));
    q->Arm(299 * P + P - 1, 1); // the last byte of the last page
    CHECK_FALSE(q->AllQuiet(299 * P, P));
    CHECK(q->AllQuiet(66 * P, 233 * P));
    const auto stats = q->Take();
    CHECK(stats.bits_set == 300);
    CHECK(stats.bits_cleared == 4);
    CHECK(q->Take().bits_cleared == 0);
}

TEST_CASE("quiet pages: arming between the classification and the set leaves no bit", "[quiet-pages]") {
    auto q = Make();
    const std::uint64_t e0 = q->Epoch(); // the setter reads the epoch, then classifies ...
    q->Arm(5 * P, P);                    // ... an arming site changes the state meanwhile ...
    const std::array<Range, 1> ranges{Range{4 * P, 4 * P}};
    CHECK_FALSE(q->SetBatch(e0, ranges)); // ... and the set must not stand
    CHECK_FALSE(q->AnySet(4 * P, 4 * P));
    CHECK(q->Take().conflicts == 1);
    // An arming that finished BEFORE the epoch was read is part of the state the classification saw.
    q->Arm(5 * P, P);
    CHECK(q->SetBatch(q->Epoch(), ranges));
    CHECK(q->AllQuiet(4 * P, 4 * P));
    CHECK(q->Take().conflicts == 0);
}

TEST_CASE("quiet pages: arming after the check clears the bit", "[quiet-pages]") {
    auto q = Make();
    REQUIRE(Set(*q, 20 * P, 4 * P));
    CHECK(q->AllQuiet(20 * P, 4 * P));
    q->Arm(22 * P, P);
    CHECK_FALSE(q->AllQuiet(20 * P, 4 * P));
    CHECK(q->AllQuiet(20 * P, 2 * P));
    CHECK(q->AllQuiet(23 * P, P));
}

TEST_CASE("quiet pages: the epoch is compared after the set, not before", "[quiet-pages]") {
    // The arming site runs in the seam between the set and the compare: the bits it could not clear (they were not set
    // yet when it ran) must go because the epoch moved. With the compare first the bits would stay.
    auto q = Make();
    const std::uint64_t e0 = q->Epoch();
    const std::array<Range, 1> ranges{Range{7 * P, 3 * P}};
    CHECK_FALSE(q->SetBatch(e0, ranges, [&] {
        // An arming site that started after the setter read e0 and finished before it compares.
        q->Arm(8 * P, P);
        CHECK(q->Epoch() == e0 + 1);
    }));
    CHECK_FALSE(q->AnySet(7 * P, 3 * P));
}

TEST_CASE("quiet pages: an arming site bumps the epoch before it clears", "[quiet-pages]") {
    // A setter that read e0 before the arming runs its whole set and compare in the seam between the arming's epoch++ and
    // its clear. With the clear first the compare would see an unmoved epoch and the bits would stay for good.
    auto q = Make();
    const std::uint64_t e0 = q->Epoch();
    const std::array<Range, 1> ranges{Range{30 * P, 2 * P}};
    q->Arm(30 * P, 2 * P, [&] { CHECK_FALSE(q->SetBatch(e0, ranges)); });
    CHECK_FALSE(q->AnySet(30 * P, 2 * P));
    // And the arming's own clear takes a set that a LATER setter made inside the seam (read e0 after the epoch++).
    q->Arm(30 * P, 2 * P, [&] { CHECK(q->SetBatch(q->Epoch(), ranges)); });
    CHECK_FALSE(q->AnySet(30 * P, 2 * P));
}

TEST_CASE("quiet pages: Arming bumps the epoch once for the words it clears", "[quiet-pages]") {
    auto q = Make();
    REQUIRE(Set(*q, 0, 200 * P));
    const std::uint64_t before = q->Epoch();
    {
        QuietPages::Arming arming{q.get()};
        arming.Word(0, 0); // nothing to clear: no epoch++
        CHECK(q->Epoch() == before);
        arming.Word(1, std::uint64_t{1} << 3);
        CHECK(q->Epoch() == before + 1);
        arming.Word(2, ~std::uint64_t{0});
        arming.Word(QuietPages::Words, ~std::uint64_t{0}); // past the bitmap: ignored
    }
    CHECK(q->Epoch() == before + 1);
    CHECK_FALSE(q->AllQuiet(64 * P + 3 * P, 1));
    CHECK(q->AllQuiet(64 * P, 3 * P));
    CHECK_FALSE(q->AnySet(128 * P, 64 * P));
    CHECK(q->Take().bits_cleared == 1 + 64); // page 67 and the 64 pages of word 2 (all set)
    // An inactive site (no map: the policy is off) does nothing.
    QuietPages::Arming off{nullptr};
    CHECK_FALSE(off.Active());
    off.Word(0, ~std::uint64_t{0});
}

TEST_CASE("quiet pages: a new session clears the bits and the epoch moves", "[quiet-pages]") {
    auto q = Make();
    REQUIRE(Set(*q, 0, 10 * P));
    const std::uint64_t before = q->Epoch();
    q->Clear();
    CHECK_FALSE(q->AnySet(0, 10 * P));
    CHECK(q->Epoch() != before);
    CHECK(q->Take().bits_set == 0);
}

TEST_CASE("quiet pages: arming and setting on two threads never leave a bit the arming had to clear", "[quiet-pages]") {
    // Rounds, both threads released together. The setter reads e0, then sets; the arming site arms the same range. When
    // the setter read e0 before the arming's epoch++ (e0 equals the epoch of the start of the round), the classification
    // it stands for predates the arming: no bit of the range may remain once both are done. Run under ThreadSanitizer.
    auto q = Make();
    constexpr int rounds = 5000;
    const std::array<Range, 1> ranges{Range{70 * P, 130 * P}};
    std::atomic<int> go{0};
    std::atomic<int> finished{0};
    std::atomic<std::uint64_t> e0_seen{0};
    std::thread setter{[&] {
        for (int round = 1; round <= rounds; ++round) {
            while (go.load() < round) {
                std::this_thread::yield();
            }
            const std::uint64_t e0 = q->Epoch();
            e0_seen.store(e0);
            (void)q->SetBatch(e0, ranges);
            finished.fetch_add(1);
        }
    }};
    std::thread arming{[&] {
        for (int round = 1; round <= rounds; ++round) {
            while (go.load() < round) {
                std::this_thread::yield();
            }
            q->Arm(ranges[0].first, ranges[0].second);
            finished.fetch_add(1);
        }
    }};
    int violations = 0;
    int stale_rounds = 0;
    for (int round = 1; round <= rounds; ++round) {
        const std::uint64_t epoch_before = q->Epoch();
        go.store(round);
        while (finished.load() < 2 * round) {
            std::this_thread::yield();
        }
        if (e0_seen.load() == epoch_before) {
            ++stale_rounds;
            if (q->AnySet(ranges[0].first, ranges[0].second)) {
                ++violations;
            }
        }
        // Reset by hand, with nobody running: a plain clear is not an arming (no epoch++ needed here).
        q->Clear();
    }
    setter.join();
    arming.join();
    CHECK(violations == 0);
    INFO("rounds where the setter read before the epoch++: " << stale_rounds);
}

// docs/critical-path-study.md 10.126 (G1, T1): the owner maps follow the general map at the arming sites.
TEST_CASE("quiet pages: an owner's arming site clears the general map and its own", "[quiet-pages]") {
    auto general = std::make_unique<QuietPages>();
    auto owner = std::make_unique<QuietPages>();
    const std::array<Range, 1> page{Range{0x5000, QuietPages::PageSize}};
    REQUIRE(general->SetBatch(general->Epoch(), page));
    REQUIRE(owner->SetBatch(owner->Epoch(), page));
    VideoCommon::ArmOwnerPages(general.get(), owner.get(), 0x5000, 1);
    CHECK_FALSE(general->Test(0x5000));
    CHECK_FALSE(owner->Test(0x5000));
}

TEST_CASE("quiet pages: arming by one owner leaves another owner's map alone", "[quiet-pages]") {
    using VideoCommon::QuietOwner;
    VideoCommon::BeginSessionQuietPages();
    QuietPages* const texture = VideoCommon::SessionOwnerQuietPages(QuietOwner::Texture);
    QuietPages* const shader = VideoCommon::SessionOwnerQuietPages(QuietOwner::Shader);
    REQUIRE(texture != nullptr);
    REQUIRE(shader != nullptr);
    REQUIRE(texture != shader);
    const std::array<Range, 1> page{Range{0x9000, QuietPages::PageSize}};
    REQUIRE(texture->SetBatch(texture->Epoch(), page));
    REQUIRE(shader->SetBatch(shader->Epoch(), page));
    VideoCommon::ArmSessionQuietPages(QuietOwner::Shader, 0x9000, 1);
    CHECK(texture->Test(0x9000));
    CHECK_FALSE(shader->Test(0x9000));
    VideoCommon::ArmSessionQuietPages(QuietOwner::Texture, 0x9000, 1);
    CHECK_FALSE(texture->Test(0x9000));
    VideoCommon::BeginSessionQuietPages(); // leaves the session maps empty for any later case
}

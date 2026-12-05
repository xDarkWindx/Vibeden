// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/texture_cache/framebuffer_view_index.h"

namespace {

struct TestKey {
    std::array<std::uint32_t, 4> views{};

    bool operator==(const TestKey&) const noexcept = default;
};

struct TestKeyHash {
    std::size_t operator()(const TestKey& key) const noexcept {
        std::size_t h = 0;
        for (const std::uint32_t v : key.views) {
            h = (h * 1315423911ULL) ^ std::hash<std::uint32_t>{}(v);
        }
        return h;
    }
};

struct TestKeyWithHash : TestKey {};

} // namespace

template <>
struct std::hash<TestKey> {
    std::size_t operator()(const TestKey& key) const noexcept {
        return TestKeyHash{}(key);
    }
};

namespace {

using TestIndex = VideoCommon::FramebufferViewIndex<TestKey, std::uint32_t, std::uint32_t, 4>;

TEST_CASE("FramebufferViewIndex inserts finds and deduplicates dependencies",
          "[video_core][texture_cache]") {
    TestIndex index;
    const TestKey k1{.views = {10, 0, 10, 20}};
    const std::array<std::uint32_t, 4> deps1{10, 0, 10, 20};
    index.Insert(k1, 1, deps1);

    REQUIRE(index.size() == 1);
    REQUIRE(index.Find(k1) == 1u);
    REQUIRE(index.Find(TestKey{.views = {10, 0, 0, 20}}) == 0u);

    std::vector<std::uint32_t> erased;
    const std::array<std::uint32_t, 3> remove_both{10, 20, 10};
    index.EraseByDependencies(remove_both, [&](std::uint32_t v) { erased.push_back(v); });

    REQUIRE(erased == std::vector<std::uint32_t>{1});
    REQUIRE(index.size() == 0);
    REQUIRE(index.Find(k1) == 0u);
}

TEST_CASE("FramebufferViewIndex swap-and-pop preserves other dependants back-indices",
          "[video_core][texture_cache]") {
    TestIndex index;
    // All three framebuffers depend on view 100 in order [1, 2, 3]; 2 also depends on view 200,
    // 3 also depends on view 300. Removing view 200 erases fb 2 in slot 1 of view 100 and swaps fb 3
    // into slot 1 of view 100. Removing view 300 next must cleanly remove fb 3 from view 100's slot 1
    // (or leave view 100 owning only fb 1).
    const TestKey k1{.views = {100, 101, 0, 0}};
    const TestKey k2{.views = {100, 200, 0, 0}};
    const TestKey k3{.views = {100, 300, 0, 0}};
    const TestKey k4{.views = {100, 400, 0, 0}};
    index.Insert(k1, 1, k1.views);
    index.Insert(k2, 2, k2.views);
    index.Insert(k3, 3, k3.views);
    index.Insert(k4, 4, k4.views);
    REQUIRE(index.size() == 4);

    std::vector<std::uint32_t> erased;
    const std::array<std::uint32_t, 1> rem200{200};
    index.EraseByDependencies(rem200, [&](std::uint32_t v) { erased.push_back(v); });
    REQUIRE(erased == std::vector<std::uint32_t>{2});
    REQUIRE(index.size() == 3);
    REQUIRE(index.Find(k1) == 1u);
    REQUIRE(index.Find(k2) == 0u);
    REQUIRE(index.Find(k3) == 3u);
    REQUIRE(index.Find(k4) == 4u);

    // Erase fb 4 (the swapped-in tail on dep 100's slot 1 in previous step) via dep 400.
    // Wait: fb 4 was at slot 3 of dep 100 when fb 2 was removed, so fb 4 swapped into slot 1;
    // now removing 400 removes slot 1 of dep 100 -> swaps fb 3 (slot 2) into slot 1!
    erased.clear();
    const std::array<std::uint32_t, 1> rem400{400};
    index.EraseByDependencies(rem400, [&](std::uint32_t v) { erased.push_back(v); });
    REQUIRE(erased == std::vector<std::uint32_t>{4});
    REQUIRE(index.size() == 2);
    REQUIRE(index.Find(k3) == 3u);

    // Now erase fb 3 via dep 300; its slot on dep 100 must have updated to 1 (not stale 2!).
    erased.clear();
    const std::array<std::uint32_t, 1> rem300{300};
    index.EraseByDependencies(rem300, [&](std::uint32_t v) { erased.push_back(v); });
    REQUIRE(erased == std::vector<std::uint32_t>{3});
    REQUIRE(index.size() == 1);
    REQUIRE(index.Find(k1) == 1u);
    REQUIRE(index.Find(k3) == 0u);

    // Finally remove shared view 100 -> must erase only remaining fb 1.
    erased.clear();
    const std::array<std::uint32_t, 1> rem100{100};
    index.EraseByDependencies(rem100, [&](std::uint32_t v) { erased.push_back(v); });
    REQUIRE(erased == std::vector<std::uint32_t>{1});
    REQUIRE(index.size() == 0);
    REQUIRE(index.Find(k1) == 0u);
}

TEST_CASE("FramebufferViewIndex supports large shared view churn and reinsertion",
          "[video_core][texture_cache]") {
    TestIndex index;
    constexpr std::uint32_t count = 512;
    for (std::uint32_t i = 1; i <= count; ++i) {
        const TestKey key{.views = {1, i + 10, (i % 4) + 2, 0}};
        index.Insert(key, i, key.views);
    }
    REQUIRE(index.size() == count);

    std::size_t erased_count = 0;
    const std::array<std::uint32_t, 2> rem{2, 3};
    index.EraseByDependencies(rem, [&](std::uint32_t) { ++erased_count; });
    REQUIRE(erased_count == count / 2);
    REQUIRE(index.size() == count / 2);

    // Remaining entries with dep 4 or 5 must all still be removable via shared dep 1.
    erased_count = 0;
    const std::array<std::uint32_t, 1> rem_shared{1};
    index.EraseByDependencies(rem_shared, [&](std::uint32_t) { ++erased_count; });
    REQUIRE(erased_count == count / 2);
    REQUIRE(index.size() == 0);

    const TestKey reused{.views = {1, 2, 11, 0}};
    index.Insert(reused, 999, reused.views);
    REQUIRE(index.size() == 1);
    REQUIRE(index.Find(reused) == 999u);
}

} // namespace

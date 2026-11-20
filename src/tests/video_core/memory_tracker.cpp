// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <memory>
#include <atomic>
#include <bit>
#include <random>
#include <stdexcept>
#include "common/container/unordered_map.h"
#include <tuple>
#include <vector>
#include <optional>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "common/common_types.h"
#include "video_core/buffer_cache/held_write_mirror.h"
#include "video_core/buffer_cache/memory_tracker_base.h"
#include "video_core/quiet_pages.h"
#include "core/device_memory.h"
#include "core/memory.h"
#include "video_core/host1x/gpu_device_memory_manager.h"

namespace {
using Range = std::pair<u64, u64>;

constexpr u64 PAGE = 4096;
constexpr u64 WORD = 4096 * 64;
constexpr u64 HIGH_PAGE_BITS = 22;
constexpr u64 HIGH_PAGE_SIZE = 1ULL << HIGH_PAGE_BITS;

constexpr DAddr c = 16 * HIGH_PAGE_SIZE;

class RasterizerInterface {
public:
    void UpdatePagesCachedCount(DAddr addr, size_t size, s32 delta) {
        ++update_calls;
        calls.emplace_back(addr, size, delta);
        const u64 page_start{addr >> Core::DEVICE_PAGEBITS};
        const u64 page_end{(addr + size + Core::DEVICE_PAGESIZE - 1) >> Core::DEVICE_PAGEBITS};
        for (u64 page = page_start; page < page_end; ++page) {
            int& value = page_table[page];
            value += delta;
            if (value == 0) {
                page_table.erase(page);
            } else if (value < 0) {
                throw std::logic_error{"negative page"};
            }
        }
    }

    /// WordManager::ApplyCollectedRanges publishes every page-count change through this batch call
    /// (word_manager.h:297); only NotifyRasterizer uses UpdatePagesCachedCount. A batch is one API call that
    /// applies each (already coalesced, disjoint) range, like DeviceMemoryManager::UpdatePagesCachedBatch.
    void UpdatePagesCachedBatch(std::span<const std::pair<DAddr, size_t>> ranges, s32 delta) {
        if (ranges.empty()) {
            return;
        }
        const size_t calls_before = update_calls;
        for (const auto& [addr, size] : ranges) {
            UpdatePagesCachedCount(addr, size, delta);
        }
        update_calls = calls_before + 1;
        ++batch_calls;
    }

    [[nodiscard]] size_t BatchCalls() const noexcept { return batch_calls; }

    [[nodiscard]] size_t UpdateCalls() const noexcept { return update_calls; }
    [[nodiscard]] const std::vector<std::tuple<DAddr, u64, int>>& UpdateCallsList() const noexcept { return calls; }

    [[nodiscard]] int Count(DAddr addr) const noexcept {
        const auto it = page_table.find(addr >> Core::DEVICE_PAGEBITS);
        return it == page_table.end() ? 0 : it->second;
    }

    [[nodiscard]] unsigned Count() const noexcept {
        unsigned count = 0;
        for (const auto& [index, value] : page_table) {
            count += value;
        }
        return count;
    }

private:
    ::Common::unordered_map<u64, int> page_table;
    std::vector<std::tuple<DAddr, u64, int>> calls;
    size_t update_calls = 0;
    size_t batch_calls = 0;
};

} // Anonymous namespace

using MemoryTracker = VideoCommon::MemoryTrackerBase<RasterizerInterface>;

TEST_CASE("MemoryTracker: Small region", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    REQUIRE(rasterizer.Count() == 0);
    memory_track->UnmarkRegionAsCpuModified(c, WORD);
    REQUIRE(rasterizer.Count() == WORD / PAGE);
    REQUIRE(memory_track->ModifiedCpuRegion(c, WORD) == Range{0, 0});

    memory_track->MarkRegionAsCpuModified(c + PAGE, 1);
    REQUIRE(memory_track->ModifiedCpuRegion(c, WORD) == Range{c + PAGE * 1, c + PAGE * 2});
}

TEST_CASE("MemoryTracker: Large region", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD * 32);
    memory_track->MarkRegionAsCpuModified(c + 4096, WORD * 4);
    REQUIRE(memory_track->ModifiedCpuRegion(c, WORD + PAGE * 2) == Range{c + PAGE, c + WORD + PAGE * 2});
    REQUIRE(memory_track->ModifiedCpuRegion(c + PAGE * 2, PAGE * 6) == Range{c + PAGE * 2, c + PAGE * 8});
    REQUIRE(memory_track->ModifiedCpuRegion(c, WORD * 32) == Range{c + PAGE, c + WORD * 4 + PAGE});
    REQUIRE(memory_track->ModifiedCpuRegion(c + WORD * 4, PAGE) == Range{c + WORD * 4, c + WORD * 4 + PAGE});
    REQUIRE(memory_track->ModifiedCpuRegion(c + WORD * 3 + PAGE * 63, PAGE) == Range{c + WORD * 3 + PAGE * 63, c + WORD * 4});

    memory_track->MarkRegionAsCpuModified(c + WORD * 5 + PAGE * 6, PAGE);
    memory_track->MarkRegionAsCpuModified(c + WORD * 5 + PAGE * 8, PAGE);
    REQUIRE(memory_track->ModifiedCpuRegion(c + WORD * 5, WORD) == Range{c + WORD * 5 + PAGE * 6, c + WORD * 5 + PAGE * 9});

    memory_track->UnmarkRegionAsCpuModified(c + WORD * 5 + PAGE * 8, PAGE);
    REQUIRE(memory_track->ModifiedCpuRegion(c + WORD * 5, WORD) == Range{c + WORD * 5 + PAGE * 6, c + WORD * 5 + PAGE * 7});

    memory_track->MarkRegionAsCpuModified(c + PAGE, WORD * 31 + PAGE * 63);
    REQUIRE(memory_track->ModifiedCpuRegion(c, WORD * 32) == Range{c + PAGE, c + WORD * 32});

    memory_track->UnmarkRegionAsCpuModified(c + PAGE * 4, PAGE);
    memory_track->UnmarkRegionAsCpuModified(c + PAGE * 6, PAGE);

    memory_track->UnmarkRegionAsCpuModified(c, WORD * 32);
    REQUIRE(memory_track->ModifiedCpuRegion(c, WORD * 32) == Range{0, 0});
}

TEST_CASE("MemoryTracker: Rasterizer counting", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    REQUIRE(rasterizer.Count() == 0);
    memory_track->UnmarkRegionAsCpuModified(c, PAGE);
    REQUIRE(rasterizer.Count() == 1);
    memory_track->MarkRegionAsCpuModified(c, PAGE * 2);
    REQUIRE(rasterizer.Count() == 0);
    memory_track->UnmarkRegionAsCpuModified(c, PAGE);
    memory_track->UnmarkRegionAsCpuModified(c + PAGE, PAGE);
    REQUIRE(rasterizer.Count() == 2);
    memory_track->MarkRegionAsCpuModified(c, PAGE * 2);
    REQUIRE(rasterizer.Count() == 0);
}

TEST_CASE("MemoryTracker: Basic range", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD);
    memory_track->MarkRegionAsCpuModified(c, PAGE);
    int num = 0;
    memory_track->ForEachUploadRange(c, WORD, [&](u64 offset, u64 size) {
        REQUIRE(offset == c);
        REQUIRE(size == PAGE);
        ++num;
    });
    REQUIRE(num == 1U);
}

TEST_CASE("MemoryTracker: Border upload", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD * 2);
    memory_track->MarkRegionAsCpuModified(c + WORD - PAGE, PAGE * 2);
    memory_track->ForEachUploadRange(c, WORD * 2, [](u64 offset, u64 size) {
        REQUIRE(offset == c + WORD - PAGE);
        REQUIRE(size == PAGE * 2);
    });
}

TEST_CASE("MemoryTracker: Border upload range", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD * 2);
    memory_track->MarkRegionAsCpuModified(c + WORD - PAGE, PAGE * 2);
    memory_track->ForEachUploadRange(c + WORD - PAGE, PAGE * 2, [](u64 offset, u64 size) {
        REQUIRE(offset == c + WORD - PAGE);
        REQUIRE(size == PAGE * 2);
    });
    memory_track->MarkRegionAsCpuModified(c + WORD - PAGE, PAGE * 2);
    memory_track->ForEachUploadRange(c + WORD - PAGE, PAGE, [](u64 offset, u64 size) {
        REQUIRE(offset == c + WORD - PAGE);
        REQUIRE(size == PAGE);
    });
    memory_track->ForEachUploadRange(c + WORD, PAGE, [](u64 offset, u64 size) {
        REQUIRE(offset == c + WORD);
        REQUIRE(size == PAGE);
    });
}

TEST_CASE("MemoryTracker: Border upload partial range", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD * 2);
    memory_track->MarkRegionAsCpuModified(c + WORD - PAGE, PAGE * 2);
    memory_track->ForEachUploadRange(c + WORD - 1, 2, [](u64 offset, u64 size) {
        REQUIRE(offset == c + WORD - PAGE);
        REQUIRE(size == PAGE * 2);
    });
    memory_track->MarkRegionAsCpuModified(c + WORD - PAGE, PAGE * 2);
    memory_track->ForEachUploadRange(c + WORD - 1, 1, [](u64 offset, u64 size) {
        REQUIRE(offset == c + WORD - PAGE);
        REQUIRE(size == PAGE);
    });
    memory_track->ForEachUploadRange(c + WORD + 50, 1, [](u64 offset, u64 size) {
        REQUIRE(offset == c + WORD);
        REQUIRE(size == PAGE);
    });
}

TEST_CASE("MemoryTracker: Partial word uploads", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    int num = 0;
    memory_track->ForEachUploadRange(c, WORD, [&](u64 offset, u64 size) {
        REQUIRE(offset == c);
        REQUIRE(size == WORD);
        ++num;
    });
    REQUIRE(num == 1);
    memory_track->ForEachUploadRange(c + WORD, WORD, [&](u64 offset, u64 size) {
        REQUIRE(offset == c + WORD);
        REQUIRE(size == WORD);
        ++num;
    });
    REQUIRE(num == 2);
    memory_track->ForEachUploadRange(c + 0x79000, 0x24000, [&](u64 offset, u64 size) {
        REQUIRE(offset == c + WORD * 2);
        REQUIRE(size == PAGE * 0x1d);
        ++num;
    });
    REQUIRE(num == 3);
}

TEST_CASE("MemoryTracker: Partial page upload", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD);
    int num = 0;
    memory_track->MarkRegionAsCpuModified(c + PAGE * 2, PAGE);
    memory_track->MarkRegionAsCpuModified(c + PAGE * 9, PAGE);
    memory_track->ForEachUploadRange(c, PAGE * 3, [&](u64 offset, u64 size) {
        REQUIRE(offset == c + PAGE * 2);
        REQUIRE(size == PAGE);
        ++num;
    });
    REQUIRE(num == 1);
    memory_track->ForEachUploadRange(c + PAGE * 7, PAGE * 3, [&](u64 offset, u64 size) {
        REQUIRE(offset == c + PAGE * 9);
        REQUIRE(size == PAGE);
        ++num;
    });
    REQUIRE(num == 2);
}

TEST_CASE("MemoryTracker: Partial page upload with multiple words on the right") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD * 9);
    memory_track->MarkRegionAsCpuModified(c + PAGE * 13, WORD * 7);
    int num = 0;
    memory_track->ForEachUploadRange(c + PAGE * 10, WORD * 7, [&](u64 offset, u64 size) {
        REQUIRE(offset == c + PAGE * 13);
        REQUIRE(size == WORD * 7 - PAGE * 3);
        ++num;
    });
    REQUIRE(num == 1);
    memory_track->ForEachUploadRange(c + PAGE, WORD * 8, [&](u64 offset, u64 size) {
        REQUIRE(offset == c + WORD * 7 + PAGE * 10);
        REQUIRE(size == PAGE * 3);
        ++num;
    });
    REQUIRE(num == 2);
}

TEST_CASE("MemoryTracker: Partial page upload with multiple words on the left", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD * 8);
    memory_track->MarkRegionAsCpuModified(c + PAGE * 13, WORD * 7);
    int num = 0;
    memory_track->ForEachUploadRange(c + PAGE * 16, WORD * 7, [&](u64 offset, u64 size) {
        REQUIRE(offset == c + PAGE * 16);
        REQUIRE(size == WORD * 7 - PAGE * 3);
        ++num;
    });
    REQUIRE(num == 1);
    memory_track->ForEachUploadRange(c + PAGE, WORD, [&](u64 offset, u64 size) {
        REQUIRE(offset == c + PAGE * 13);
        REQUIRE(size == PAGE * 3);
        ++num;
    });
    REQUIRE(num == 2);
}

TEST_CASE("MemoryTracker: Partial page upload with multiple words in the middle", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD * 8);
    memory_track->MarkRegionAsCpuModified(c + PAGE * 13, PAGE * 140);
    int num = 0;
    memory_track->ForEachUploadRange(c + PAGE * 16, WORD, [&](u64 offset, u64 size) {
        REQUIRE(offset == c + PAGE * 16);
        REQUIRE(size == WORD);
        ++num;
    });
    REQUIRE(num == 1);
    memory_track->ForEachUploadRange(c, WORD, [&](u64 offset, u64 size) {
        REQUIRE(offset == c + PAGE * 13);
        REQUIRE(size == PAGE * 3);
        ++num;
    });
    REQUIRE(num == 2);
    memory_track->ForEachUploadRange(c, WORD * 8, [&](u64 offset, u64 size) {
        REQUIRE(offset == c + WORD + PAGE * 16);
        REQUIRE(size == PAGE * 73);
        ++num;
    });
    REQUIRE(num == 3);
}

TEST_CASE("MemoryTracker: Empty right bits", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD * 2048);
    memory_track->MarkRegionAsCpuModified(c + WORD - PAGE, PAGE * 2);
    memory_track->ForEachUploadRange(c, WORD * 2048, [](u64 offset, u64 size) {
        REQUIRE(offset == c + WORD - PAGE);
        REQUIRE(size == PAGE * 2);
    });
}

TEST_CASE("MemoryTracker: Out of bound ranges 1", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c - WORD, 3 * WORD);
    memory_track->MarkRegionAsCpuModified(c, PAGE);
    REQUIRE(rasterizer.Count() == (3 * WORD - PAGE) / PAGE);
    int num = 0;
    memory_track->ForEachUploadRange(c - WORD, WORD, [&](u64 offset, u64 size) { ++num; });
    memory_track->ForEachUploadRange(c + WORD, WORD, [&](u64 offset, u64 size) { ++num; });
    memory_track->ForEachUploadRange(c - PAGE, PAGE, [&](u64 offset, u64 size) { ++num; });
    REQUIRE(num == 0);
    memory_track->ForEachUploadRange(c - PAGE, PAGE * 2, [&](u64 offset, u64 size) { ++num; });
    REQUIRE(num == 1);
    memory_track->MarkRegionAsCpuModified(c, WORD);
    REQUIRE(rasterizer.Count() == 2 * WORD / PAGE);
}

TEST_CASE("MemoryTracker: Out of bound ranges 2", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    REQUIRE_NOTHROW(memory_track->UnmarkRegionAsCpuModified(c + 0x22000, PAGE));
    REQUIRE_NOTHROW(memory_track->UnmarkRegionAsCpuModified(c + 0x28000, PAGE));
    REQUIRE(rasterizer.Count() == 2);
    REQUIRE_NOTHROW(memory_track->UnmarkRegionAsCpuModified(c + 0x21100, PAGE - 0x100));
    REQUIRE(rasterizer.Count() == 3);
    REQUIRE_NOTHROW(memory_track->UnmarkRegionAsCpuModified(c - PAGE, PAGE * 2));
    memory_track->UnmarkRegionAsCpuModified(c - PAGE * 3, PAGE * 2);
    memory_track->UnmarkRegionAsCpuModified(c - PAGE * 2, PAGE * 2);
    REQUIRE(rasterizer.Count() == 7);
}

TEST_CASE("MemoryTracker: Out of bound ranges 3", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, 0x310720);
    REQUIRE(rasterizer.Count(c) == 1);
    REQUIRE(rasterizer.Count(c + PAGE) == 1);
    REQUIRE(rasterizer.Count(c + WORD) == 1);
    REQUIRE(rasterizer.Count(c + WORD + PAGE) == 1);
}

TEST_CASE("MemoryTracker: Sparse regions 1", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD);
    memory_track->MarkRegionAsCpuModified(c + PAGE * 1, PAGE);
    memory_track->MarkRegionAsCpuModified(c + PAGE * 3, PAGE * 4);
    memory_track->ForEachUploadRange(c, WORD, [i = 0](u64 offset, u64 size) mutable {
        static constexpr std::array<u64, 2> offsets{c + PAGE, c + PAGE * 3};
        static constexpr std::array<u64, 2> sizes{PAGE, PAGE * 4};
        REQUIRE(offset == offsets.at(i));
        REQUIRE(size == sizes.at(i));
        ++i;
    });
}

TEST_CASE("MemoryTracker: Sparse regions 2", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, PAGE * 0x23);
    REQUIRE(rasterizer.Count() == 0x23);
    memory_track->MarkRegionAsCpuModified(c + PAGE * 0x1B, PAGE);
    memory_track->MarkRegionAsCpuModified(c + PAGE * 0x21, PAGE);
    memory_track->ForEachUploadRange(c, PAGE * 0x23, [i = 0](u64 offset, u64 size) mutable {
        static constexpr std::array<u64, 3> offsets{c + PAGE * 0x1B, c + PAGE * 0x21};
        static constexpr std::array<u64, 3> sizes{PAGE, PAGE};
        REQUIRE(offset == offsets.at(i));
        REQUIRE(size == sizes.at(i));
        ++i;
    });
}

TEST_CASE("MemoryTracker: Single page modified range", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    REQUIRE(memory_track->IsRegionCpuModified(c, PAGE));
    memory_track->UnmarkRegionAsCpuModified(c, PAGE);
    REQUIRE(!memory_track->IsRegionCpuModified(c, PAGE));
}

TEST_CASE("MemoryTracker: Two page modified range", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    REQUIRE(memory_track->IsRegionCpuModified(c, PAGE));
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE, PAGE));
    REQUIRE(memory_track->IsRegionCpuModified(c, PAGE * 2));
    memory_track->UnmarkRegionAsCpuModified(c, PAGE);
    REQUIRE(!memory_track->IsRegionCpuModified(c, PAGE));
}

TEST_CASE("MemoryTracker: Multi word modified ranges", "[video_core]") {
    for (int offset = 0; offset < 4; ++offset) {
        const DAddr address = c + WORD * offset;
        RasterizerInterface rasterizer;
        std::optional<MemoryTracker> memory_track(rasterizer);
        REQUIRE(memory_track->IsRegionCpuModified(address, PAGE));
        REQUIRE(memory_track->IsRegionCpuModified(address + PAGE * 48, PAGE));
        REQUIRE(memory_track->IsRegionCpuModified(address + PAGE * 56, PAGE));

        memory_track->UnmarkRegionAsCpuModified(address + PAGE * 32, PAGE);
        REQUIRE(memory_track->IsRegionCpuModified(address + PAGE, WORD));
        REQUIRE(memory_track->IsRegionCpuModified(address + PAGE * 31, PAGE));
        REQUIRE(!memory_track->IsRegionCpuModified(address + PAGE * 32, PAGE));
        REQUIRE(memory_track->IsRegionCpuModified(address + PAGE * 33, PAGE));
        REQUIRE(memory_track->IsRegionCpuModified(address + PAGE * 31, PAGE * 2));
        REQUIRE(memory_track->IsRegionCpuModified(address + PAGE * 32, PAGE * 2));

        memory_track->UnmarkRegionAsCpuModified(address + PAGE * 33, PAGE);
        REQUIRE(!memory_track->IsRegionCpuModified(address + PAGE * 32, PAGE * 2));
    }
}

TEST_CASE("MemoryTracker: Single page in large region", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD * 16);
    REQUIRE(!memory_track->IsRegionCpuModified(c, WORD * 16));

    memory_track->MarkRegionAsCpuModified(c + WORD * 12 + PAGE * 8, PAGE);
    REQUIRE(memory_track->IsRegionCpuModified(c, WORD * 16));
    REQUIRE(!memory_track->IsRegionCpuModified(c + WORD * 10, WORD * 2));
    REQUIRE(memory_track->IsRegionCpuModified(c + WORD * 11, WORD * 2));
    REQUIRE(memory_track->IsRegionCpuModified(c + WORD * 12, WORD * 2));
    REQUIRE(memory_track->IsRegionCpuModified(c + WORD * 12 + PAGE * 4, PAGE * 8));
    REQUIRE(memory_track->IsRegionCpuModified(c + WORD * 12 + PAGE * 6, PAGE * 8));
    REQUIRE(!memory_track->IsRegionCpuModified(c + WORD * 12 + PAGE * 6, PAGE));
    REQUIRE(memory_track->IsRegionCpuModified(c + WORD * 12 + PAGE * 7, PAGE * 2));
    REQUIRE(memory_track->IsRegionCpuModified(c + WORD * 12 + PAGE * 8, PAGE * 2));
}

TEST_CASE("MemoryTracker: Wrap word regions") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD * 32);
    memory_track->MarkRegionAsCpuModified(c + PAGE * 63, PAGE * 2);
    REQUIRE(memory_track->IsRegionCpuModified(c, WORD * 2));
    REQUIRE(!memory_track->IsRegionCpuModified(c + PAGE * 62, PAGE));
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE * 63, PAGE));
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE * 64, PAGE));
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE * 63, PAGE * 2));
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE * 63, PAGE * 8));
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE * 60, PAGE * 8));

    REQUIRE(!memory_track->IsRegionCpuModified(c + PAGE * 127, WORD * 16));
    memory_track->MarkRegionAsCpuModified(c + PAGE * 127, PAGE);
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE * 127, WORD * 16));
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE * 127, PAGE));
    REQUIRE(!memory_track->IsRegionCpuModified(c + PAGE * 126, PAGE));
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE * 126, PAGE * 2));
    REQUIRE(!memory_track->IsRegionCpuModified(c + PAGE * 128, WORD * 16));
}

TEST_CASE("MemoryTracker: Unaligned page region query") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD);
    memory_track->MarkRegionAsCpuModified(c + 4000, 1000);
    REQUIRE(memory_track->IsRegionCpuModified(c, PAGE));
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE, PAGE));
    REQUIRE(memory_track->IsRegionCpuModified(c + 4000, 1000));
    REQUIRE(memory_track->IsRegionCpuModified(c + 4000, 1));
}

TEST_CASE("MemoryTracker: Cached write") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD);
    memory_track->CachedCpuWrite(c + PAGE, c + PAGE);
    REQUIRE(!memory_track->IsRegionCpuModified(c + PAGE, PAGE));
    memory_track->FlushCachedWrites();
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE, PAGE));
    memory_track->MarkRegionAsCpuModified(c, WORD);
    REQUIRE(rasterizer.Count() == 0);
}

TEST_CASE("MemoryTracker: CPU write quiet query", "[video_core]") {
    // docs/draw-path-plan.md 18.2 item 5: true exactly when MarkRegionAsCpuModified over the region would change nothing.
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD);
    REQUIRE(rasterizer.Count() == WORD / PAGE);
    REQUIRE(!memory_track->IsCpuWriteQuiet(c, PAGE)); // armed: a write would unprotect it
    memory_track->MarkRegionAsCpuModified(c, PAGE);
    REQUIRE(memory_track->IsCpuWriteQuiet(c, PAGE));
    REQUIRE(memory_track->IsCpuWriteQuiet(c, 1));
    REQUIRE(!memory_track->IsCpuWriteQuiet(c, PAGE * 2));         // the second page is still armed
    REQUIRE(!memory_track->IsCpuWriteQuiet(c + PAGE, PAGE));
    REQUIRE(!memory_track->IsCpuWriteQuiet(c + PAGE - 1, 2));     // a byte of each
    // A CPU write held until the flush leaves its CachedCPU bit: the write would clear it.
    memory_track->CachedCpuWrite(c + PAGE * 4, PAGE);
    REQUIRE(!memory_track->IsCpuWriteQuiet(c + PAGE * 4, PAGE));
    memory_track->FlushCachedWrites();
    REQUIRE(memory_track->IsCpuWriteQuiet(c + PAGE * 4, PAGE));
    // A held write on a page that is already CPU-modified: the write would still clear the CachedCPU bit.
    memory_track->CachedCpuWrite(c, PAGE);
    REQUIRE(!memory_track->IsCpuWriteQuiet(c, PAGE));
    memory_track->FlushCachedWrites();
    REQUIRE(memory_track->IsCpuWriteQuiet(c, PAGE));
    // The query does not create a region for memory the tracker never saw, and does not count it.
    const unsigned before = rasterizer.Count();
    REQUIRE(memory_track->IsCpuWriteQuiet(c + 40 * HIGH_PAGE_SIZE, PAGE));
    REQUIRE(rasterizer.Count() == before);
}

TEST_CASE("MemoryTracker: Multiple cached write") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD);
    memory_track->CachedCpuWrite(c + PAGE, PAGE);
    memory_track->CachedCpuWrite(c + PAGE * 3, PAGE);
    REQUIRE(!memory_track->IsRegionCpuModified(c + PAGE, PAGE));
    REQUIRE(!memory_track->IsRegionCpuModified(c + PAGE * 3, PAGE));
    memory_track->FlushCachedWrites();
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE, PAGE));
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE * 3, PAGE));
    memory_track->MarkRegionAsCpuModified(c, WORD);
    REQUIRE(rasterizer.Count() == 0);
}

TEST_CASE("MemoryTracker: Cached write unmarked") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD);
    memory_track->CachedCpuWrite(c + PAGE, PAGE);
    memory_track->UnmarkRegionAsCpuModified(c + PAGE, PAGE);
    REQUIRE(!memory_track->IsRegionCpuModified(c + PAGE, PAGE));
    memory_track->FlushCachedWrites();
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE, PAGE));
    memory_track->MarkRegionAsCpuModified(c, WORD);
    REQUIRE(rasterizer.Count() == 0);
}

TEST_CASE("MemoryTracker: Cached write iterated") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD);
    memory_track->CachedCpuWrite(c + PAGE, PAGE);
    int num = 0;
    memory_track->ForEachUploadRange(c, WORD, [&](u64 offset, u64 size) { ++num; });
    REQUIRE(num == 0);
    REQUIRE(!memory_track->IsRegionCpuModified(c + PAGE, PAGE));
    memory_track->FlushCachedWrites();
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE, PAGE));
    memory_track->MarkRegionAsCpuModified(c, WORD);
    REQUIRE(rasterizer.Count() == 0);
}

TEST_CASE("MemoryTracker: Cached write downloads") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD);
    REQUIRE(rasterizer.Count() == 64);
    memory_track->CachedCpuWrite(c + PAGE, PAGE);
    REQUIRE(rasterizer.Count() == 63);
    memory_track->MarkRegionAsGpuModified(c + PAGE, PAGE);
    int num = 0;
    memory_track->ForEachDownloadRangeAndClear(c, WORD, [&](u64 offset, u64 size) { ++num; });
    REQUIRE(num == 0);
    num = 0;
    memory_track->ForEachUploadRange(c, WORD, [&](u64 offset, u64 size) { ++num; });
    REQUIRE(num == 0);
    REQUIRE(!memory_track->IsRegionCpuModified(c + PAGE, PAGE));
    REQUIRE(memory_track->IsRegionGpuModified(c + PAGE, PAGE));
    memory_track->FlushCachedWrites();
    REQUIRE(memory_track->IsRegionCpuModified(c + PAGE, PAGE));
    REQUIRE(!memory_track->IsRegionGpuModified(c + PAGE, PAGE));
    memory_track->MarkRegionAsCpuModified(c, WORD);
    REQUIRE(rasterizer.Count() == 0);
}

// A CPU write that is cached (CachedCpuWrite) leaves the rasterizer's page count at once: ChangeRegionState sets the
// pages Untracked and publishes the -1 through ApplyCollectedRanges (word_manager.h:129-153), one batch per call. The
// later FlushCachedWrites finds nothing tracked in those pages (CollectChangedRanges selects ~Untracked & cached bits)
// and publishes nothing. The first version of this case expected one batch at the flush, which no state of this tree
// produces (word_manager.h and this file arrive together in 1098cea; the case never passed against them).
TEST_CASE("MemoryTracker: FlushCachedWrites batching", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD * 2);
    REQUIRE(rasterizer.Count() == 128);
    const size_t before = rasterizer.UpdateCalls();
    memory_track->CachedCpuWrite(c + PAGE, PAGE);
    memory_track->CachedCpuWrite(c + PAGE * 2, PAGE);
    memory_track->CachedCpuWrite(c + PAGE * 4, PAGE);
    REQUIRE(rasterizer.UpdateCalls() - before == 3);
    REQUIRE(rasterizer.Count() == 125);
    memory_track->FlushCachedWrites();
    REQUIRE(rasterizer.UpdateCalls() - before == 3); // nothing left to publish at the flush
    REQUIRE(rasterizer.Count() == 125);
    const auto& calls = rasterizer.UpdateCallsList();
    REQUIRE(calls.size() == 4); // the Unmark above plus the three writes
    REQUIRE(calls[1] == std::tuple<DAddr, u64, int>{c + PAGE, PAGE, -1});
    REQUIRE(calls[2] == std::tuple<DAddr, u64, int>{c + PAGE * 2, PAGE, -1});
    REQUIRE(calls[3] == std::tuple<DAddr, u64, int>{c + PAGE * 4, PAGE, -1});
}

TEST_CASE("MemoryTracker: tracker updates are one batch of coalesced ranges", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->UnmarkRegionAsCpuModified(c, WORD);
    memory_track->CachedCpuWrite(c + PAGE, PAGE * 2); // contiguous pages 1-2: a single range
    memory_track->CachedCpuWrite(c + PAGE * 4, PAGE);
    REQUIRE(rasterizer.Count() == 61);
    REQUIRE(rasterizer.UpdateCallsList().at(1) == std::tuple<DAddr, u64, int>{c + PAGE, PAGE * 2, -1});
    const size_t calls_before = rasterizer.UpdateCallsList().size();
    const size_t updates_before = rasterizer.UpdateCalls();
    // Marking the whole word modified releases the pages still tracked: 0, 3 and 5-63, as three ranges in ONE batch.
    memory_track->MarkRegionAsCpuModified(c, WORD);
    REQUIRE(rasterizer.UpdateCalls() - updates_before == 1);
    const auto& calls = rasterizer.UpdateCallsList();
    REQUIRE(calls.size() - calls_before == 3);
    REQUIRE(calls[calls_before] == std::tuple<DAddr, u64, int>{c, PAGE, -1});
    REQUIRE(calls[calls_before + 1] == std::tuple<DAddr, u64, int>{c + PAGE * 3, PAGE, -1});
    REQUIRE(calls[calls_before + 2] == std::tuple<DAddr, u64, int>{c + PAGE * 5, PAGE * 59, -1});
    REQUIRE(rasterizer.Count() == 0);
}

// E1-A (docs/gpu-contract-inventory.md, 7.9.11): WordManager::cpu_hint lets ForEachModifiedRange(CPU, clear) leave at
// once when the manager has no CPU and no Untracked bit. The answer has to be the one of the walk: two managers get the
// same random operations, and the reference has the hint raised by hand before every call, which is the path before the
// hint existed. Everything observable is compared after every operation.
TEST_CASE("MemoryTracker: the CPU hint of a manager changes no answer", "[video_core]") {
    using Manager = VideoCommon::WordManager<RasterizerInterface, HIGH_PAGE_SIZE / WORD, HIGH_PAGE_SIZE>;
    using VideoCommon::Type;
    // The types memory_tracker_base.h passes; Untracked is never a caller's type.
    static constexpr std::array change_types{Type::CPU, Type::GPU, Type::CachedCPU, Type::Preflushable};
    static constexpr std::array walk_types{Type::CPU, Type::GPU, Type::CachedCPU};
    static constexpr std::array query_types{Type::CPU, Type::GPU, Type::Preflushable};
    size_t early_exits = 0;
    size_t emitted_ranges = 0;
    for (const u32 seed : {1u, 2u, 3u, 5u, 8u, 13u, 21u, 34u}) {
        std::mt19937 rng{seed};
        const auto pick = [&rng](u64 bound) { return static_cast<u64>(rng() % bound); };
        RasterizerInterface under_tracker;
        RasterizerInterface reference_tracker;
        Manager under{c, under_tracker};
        Manager reference{c, reference_tracker};
        size_t compared_calls = 0;
        // An offset from the start of the manager (it can be negative) and a size: inside, on the edges, past the end.
        const auto range = [&]() -> std::pair<s64, u64> {
            switch (pick(8)) {
            case 0:
            case 1:
                return {0, HIGH_PAGE_SIZE}; // the whole manager, the only way to reach "nothing dirty"
            case 2:
                return {static_cast<s64>(pick(HIGH_PAGE_SIZE)), 1 + pick(3 * PAGE)};
            case 3:
                return {static_cast<s64>(pick(HIGH_PAGE_SIZE / PAGE) * PAGE), (1 + pick(130)) * PAGE};
            case 4:
                return {-static_cast<s64>(pick(2 * WORD)), 1 + pick(4 * WORD)}; // starts before the manager
            case 5:
                return {static_cast<s64>(HIGH_PAGE_SIZE - pick(2 * WORD)), 1 + pick(4 * WORD)}; // crosses the end
            case 6:
                return {static_cast<s64>(HIGH_PAGE_SIZE + pick(WORD)), 1 + pick(WORD)}; // past the end
            default:
                return {static_cast<s64>(pick(HIGH_PAGE_SIZE / WORD) * WORD), (1 + pick(16)) * WORD};
            }
        };
        for (int step = 0; step < 3000; ++step) {
            const auto [offset, size] = range();
            const VAddr addr = c + static_cast<u64>(offset);
            const u64 query_offset = static_cast<u64>((std::max<s64>)(offset, 0));
            const u64 op = pick(10);
            INFO("seed " << seed << " step " << step << " op " << op << " offset " << offset << " size " << size);
            reference.cpu_hint = true; // forces the walk
            if (op < 3) {
                const Type type = change_types[pick(change_types.size())];
                const bool enable = pick(2) == 0;
                under.ChangeRegionState(type, enable, addr, size);
                reference.cpu_hint = true;
                reference.ChangeRegionState(type, enable, addr, size);
            } else if (op < 7) {
                const Type type = walk_types[pick(walk_types.size())];
                const bool clear = pick(4) != 0;
                if (type == Type::CPU && clear && !under.cpu_hint) {
                    ++early_exits;
                }
                std::vector<Range> under_ranges;
                std::vector<Range> reference_ranges;
                under.ForEachModifiedRange(type, clear, addr, static_cast<s64>(size),
                                           [&](u64 a, u64 s) { under_ranges.emplace_back(a, s); });
                reference.ForEachModifiedRange(type, clear, addr, static_cast<s64>(size),
                                               [&](u64 a, u64 s) { reference_ranges.emplace_back(a, s); });
                REQUIRE(under_ranges == reference_ranges);
                emitted_ranges += reference_ranges.size();
            } else if (op == 7) {
                under.FlushCachedWrites();
                reference.FlushCachedWrites();
            } else if (op == 8) {
                const Type type = query_types[pick(query_types.size())];
                REQUIRE(under.IsRegionModified(type, query_offset, size) ==
                        reference.IsRegionModified(type, query_offset, size));
            } else {
                const Type type = pick(2) == 0 ? Type::CPU : Type::GPU;
                REQUIRE(under.ModifiedRegion(type, query_offset, size) ==
                        reference.ModifiedRegion(type, query_offset, size));
            }
            REQUIRE(under.heap == reference.heap);
            const auto& under_calls = under_tracker.UpdateCallsList();
            const auto& reference_calls = reference_tracker.UpdateCallsList();
            REQUIRE(under_calls.size() == reference_calls.size());
            for (; compared_calls < under_calls.size(); ++compared_calls) {
                REQUIRE(under_calls[compared_calls] == reference_calls[compared_calls]);
            }
            REQUIRE(under_tracker.BatchCalls() == reference_tracker.BatchCalls());
        }
    }
    // Without these the sequences would prove nothing: the exit was taken, and ranges were really emitted.
    REQUIRE(early_exits > 100);
    REQUIRE(emitted_ranges > 1000);
}

namespace {
/// docs/draw-path-plan.md 11 (E2a): the held-write mirror against the tracker's own answer. The model of the buffer cache
/// is the part this file cannot run (ChangeRegister, RegisterGpuWrittenListPages: tools/storage-cache-harness runs the
/// real ChangeRegister): 64 KiB chunks registered and unregistered, pages becoming list pages.
struct MirrorWorld {
    static constexpr u64 WindowPages = 2 * HIGH_PAGE_SIZE / PAGE; // two managers
    static constexpr u64 ChunkPages = 16;                         // 64 KiB, CACHING_PAGESIZE
    static constexpr u64 Chunks = WindowPages / ChunkPages;

    RasterizerInterface rasterizer;
    MemoryTracker tracker{rasterizer};
    std::unique_ptr<VideoCommon::HeldWriteMirror> mirror = std::make_unique<VideoCommon::HeldWriteMirror>();
    std::vector<bool> registered = std::vector<bool>(WindowPages);
    std::vector<bool> listed = std::vector<bool>(WindowPages);

    MirrorWorld() {
        tracker.SetHeldMirror(mirror.get());
    }
    void Register(u64 chunk) {
        mirror->Registered(c + chunk * ChunkPages * PAGE, ChunkPages * PAGE);
        std::fill_n(registered.begin() + chunk * ChunkPages, ChunkPages, true);
    }
    void Unregister(u64 chunk) {
        mirror->Unregistered(c + chunk * ChunkPages * PAGE, ChunkPages * PAGE);
        std::fill_n(registered.begin() + chunk * ChunkPages, ChunkPages, false);
    }
    void ListPages(DAddr addr, u64 size) {
        mirror->ListPages(addr, size);
        for (u64 page = (addr - c) / PAGE; page <= (addr + size - 1 - c) / PAGE; ++page) {
            listed[page] = true;
        }
    }
    /// BufferCache::OnCPUWrite's two questions, as the lock gives them (IsRegionRegistered: any buffer overlapping).
    bool LockedAnswerHeld(DAddr addr, u64 size) {
        bool any_registered = false;
        for (u64 page = (addr - c) / PAGE; page <= (addr + size - 1 - c) / PAGE; ++page) {
            any_registered = any_registered || registered[page];
        }
        return any_registered && tracker.IsRegionGpuModified(addr, size);
    }
    /// The invariant, for every page of the window; returns the pages with the bit.
    u64 CheckEveryPage() {
        u64 held_pages = 0;
        for (u64 page = 0; page < WindowPages; ++page) {
            const DAddr addr = c + page * PAGE;
            REQUIRE(mirror->IsAllowed(addr) == registered[page]);
            REQUIRE(mirror->IsListed(addr) == listed[page]);
            if (mirror->IsHeld(addr)) {
                ++held_pages;
                INFO("page " << page);
                REQUIRE(tracker.IsRegionGpuModified(addr, PAGE));
                REQUIRE(registered[page]);
                REQUIRE_FALSE(listed[page]);
                REQUIRE(LockedAnswerHeld(addr, PAGE));
            }
        }
        return held_pages;
    }
};
} // namespace

TEST_CASE("MemoryTracker mirror: the bit is set by a GPU mark inside a registered buffer, and a write across two pages "
          "needs both bits", "[video_core][held-mirror]") {
    MirrorWorld world;
    auto& t = world.tracker;
    const DAddr first = c + 5 * PAGE;
    // The pages start untracked (CPU-owned): the GPU bit is not an answer until the buffer cache tracks them.
    t.UnmarkRegionAsCpuModified(c, MirrorWorld::WindowPages * PAGE);
    t.MarkRegionAsGpuModified(first, PAGE);
    REQUIRE(t.IsRegionGpuModified(first, PAGE));
    // Not registered yet: no bit, though the tracker says GPU-modified (a clear bit asserts nothing).
    REQUIRE_FALSE(world.mirror->AllHeld(first, PAGE));
    world.Register(0);
    // Registering sets no bit by itself.
    REQUIRE_FALSE(world.mirror->AllHeld(first, PAGE));
    t.MarkRegionAsGpuModified(first, 1);
    REQUIRE(world.mirror->AllHeld(first, PAGE));
    REQUIRE(world.mirror->AllHeld(first + 100, 20));
    // A write across the border of page 5 and 6 needs both.
    REQUIRE_FALSE(world.mirror->AllHeld(first + PAGE - 4, 8));
    t.MarkRegionAsGpuModified(first + PAGE, 1);
    REQUIRE(world.mirror->AllHeld(first + PAGE - 4, 8));
    REQUIRE(world.mirror->AllHeld(first, 2 * PAGE));
    REQUIRE_FALSE(world.mirror->AllHeld(first, 2 * PAGE + 1));
    // Download with clear takes the bits with it; without clear it does not.
    t.ForEachDownloadRange(first, 2 * PAGE, false, [](u64, u64) {});
    REQUIRE(world.mirror->AllHeld(first, 2 * PAGE));
    t.ForEachDownloadRange(first, PAGE, true, [](u64, u64) {});
    REQUIRE_FALSE(world.mirror->AllHeld(first, PAGE));
    REQUIRE(world.mirror->AllHeld(first + PAGE, PAGE));
    t.ForEachDownloadRangeAndClear(first, 2 * PAGE, [](u64, u64) {});
    REQUIRE_FALSE(world.mirror->AllHeld(first + PAGE, PAGE));
    // UnmarkRegionAsGpuModified.
    t.MarkRegionAsGpuModified(first, 2 * PAGE);
    REQUIRE(world.mirror->AllHeld(first, 2 * PAGE));
    t.UnmarkRegionAsGpuModified(first + PAGE, PAGE);
    REQUIRE(world.mirror->AllHeld(first, PAGE));
    REQUIRE_FALSE(world.mirror->AllHeld(first + PAGE, PAGE));
    // The buffer goes away: the bits go with it.
    world.Unregister(0);
    REQUIRE_FALSE(world.mirror->AllHeld(first, PAGE));
    // A list page is never set, and a page that becomes one loses its bit.
    world.Register(0);
    t.MarkRegionAsGpuModified(first, 3 * PAGE);
    REQUIRE(world.mirror->AllHeld(first, 3 * PAGE));
    world.ListPages(first + PAGE, 1);
    REQUIRE(world.mirror->AllHeld(first, PAGE));
    REQUIRE_FALSE(world.mirror->AllHeld(first + PAGE, PAGE));
    REQUIRE(world.mirror->AllHeld(first + 2 * PAGE, PAGE));
    t.MarkRegionAsGpuModified(first + PAGE, PAGE);
    REQUIRE_FALSE(world.mirror->AllHeld(first + PAGE, PAGE));
    REQUIRE(t.IsRegionGpuModified(first + PAGE, PAGE)); // the tracker still says GPU-modified: the mirror is only a subset
    // Out of every registered buffer: never.
    t.MarkRegionAsGpuModified(c + 100 * PAGE, PAGE);
    REQUIRE_FALSE(world.mirror->AllHeld(c + 100 * PAGE, PAGE));
    REQUIRE(world.CheckEveryPage() == 2);
}

TEST_CASE("MemoryTracker mirror: a CPU write that makes pages Untracked takes them out", "[video_core][held-mirror]") {
    MirrorWorld world;
    auto& t = world.tracker;
    const DAddr addr = c + HIGH_PAGE_SIZE - PAGE; // the last page of the first manager, then the first of the second
    t.UnmarkRegionAsCpuModified(c, MirrorWorld::WindowPages * PAGE);
    world.Register(MirrorWorld::Chunks / 2 - 1);
    world.Register(MirrorWorld::Chunks / 2);
    t.MarkRegionAsGpuModified(addr, 2 * PAGE);
    REQUIRE(world.mirror->AllHeld(addr, 2 * PAGE));
    // WriteMemory: MarkRegionAsCpuModified sets the Untracked bits, and the tracker's answer is no longer GPU-modified.
    t.MarkRegionAsCpuModified(addr + PAGE, 1);
    REQUIRE_FALSE(t.IsRegionGpuModified(addr + PAGE, PAGE));
    REQUIRE(world.mirror->AllHeld(addr, PAGE));
    REQUIRE_FALSE(world.mirror->AllHeld(addr + PAGE, PAGE));
    // Cached CPU write: it sets the Untracked bit at once (ChangeRegionState).
    t.CachedCpuWrite(addr, 1);
    REQUIRE_FALSE(t.IsRegionGpuModified(addr, PAGE));
    REQUIRE_FALSE(world.mirror->AllHeld(addr, PAGE));
    // The Untracked bit goes, the cached bit stays pending, the GPU writes again: GPU-modified and held; flushing the
    // cached writes sets Untracked once more, and the page stops being GPU-modified.
    t.UnmarkRegionAsCpuModified(addr, PAGE);
    t.MarkRegionAsGpuModified(addr, PAGE);
    REQUIRE(t.IsRegionGpuModified(addr, PAGE));
    REQUIRE(world.mirror->AllHeld(addr, PAGE));
    t.FlushCachedWrites();
    REQUIRE_FALSE(t.IsRegionGpuModified(addr, PAGE));
    REQUIRE_FALSE(world.mirror->AllHeld(addr, PAGE));
    // The Untracked bits clear again and the GPU bit shows through: the mirror stays clear (it asserts nothing).
    t.UnmarkRegionAsCpuModified(addr, 2 * PAGE);
    REQUIRE(t.IsRegionGpuModified(addr, 2 * PAGE));
    REQUIRE_FALSE(world.mirror->AllHeld(addr, PAGE));
    world.CheckEveryPage();
}

TEST_CASE("MemoryTracker mirror: random marks, downloads, uploads, CPU writes, registrations and list pages never leave a "
          "bit the locked answer would not hold", "[video_core][held-mirror]") {
    u64 steps_with_bits = 0;
    u64 all_held_hits = 0;
    u64 two_page_hits = 0;
    u64 two_page_misses_with_one_bit = 0;
    for (const u32 seed : {1u, 2u, 3u, 5u}) {
        MirrorWorld world;
        auto& t = world.tracker;
        std::mt19937 rng{seed};
        const auto pick = [&rng](u64 bound) { return static_cast<u64>(rng() % bound); };
        t.UnmarkRegionAsCpuModified(c, MirrorWorld::WindowPages * PAGE);
        for (u64 chunk = 0; chunk < MirrorWorld::Chunks; chunk += 3) {
            world.Register(chunk);
        }
        const auto range = [&]() -> std::pair<DAddr, u64> {
            switch (pick(6)) {
            case 0:
                return {c + pick(MirrorWorld::WindowPages - 100) * PAGE + pick(PAGE), 1 + pick(3 * PAGE)};
            case 1:
                return {c + pick(MirrorWorld::WindowPages - 100) * PAGE, (1 + pick(40)) * PAGE};
            case 2: {
                const u64 chunk = pick(MirrorWorld::Chunks - 2);
                return {c + chunk * MirrorWorld::ChunkPages * PAGE, (1 + pick(2)) * MirrorWorld::ChunkPages * PAGE};
            }
            case 3: // crossing the border of the two managers
                return {c + HIGH_PAGE_SIZE - pick(4 * PAGE), 1 + pick(8 * PAGE)};
            case 4: // crossing a word border (64 pages)
                return {c + (1 + pick(30)) * WORD - pick(2 * PAGE), 1 + pick(4 * PAGE)};
            default:
                return {c + pick(MirrorWorld::WindowPages - 4) * PAGE, PAGE};
            }
        };
        for (int step = 0; step < 6000; ++step) {
            const auto [addr, size] = range();
            const u64 op = pick(20);
            INFO("seed " << seed << " step " << step << " op " << op << " addr " << (addr - c) << " size " << size);
            switch (op) {
            case 0:
            case 1:
            case 2:
            case 3:
                t.MarkRegionAsGpuModified(addr, size);
                break;
            case 4:
                t.UnmarkRegionAsGpuModified(addr, size);
                break;
            case 5:
                t.ForEachDownloadRange(addr, size, true, [](u64, u64) {});
                break;
            case 6:
                t.ForEachDownloadRange(addr, size, false, [](u64, u64) {});
                break;
            case 7:
                t.ForEachDownloadRangeAndClear(addr, size, [](u64, u64) {});
                break;
            case 8:
                t.MarkRegionAsCpuModified(addr, size);
                break;
            case 9:
            case 10:
                t.UnmarkRegionAsCpuModified(addr, size);
                break;
            case 11:
                t.CachedCpuWrite(addr, size);
                break;
            case 12:
                t.FlushCachedWrites();
                break;
            case 13:
                t.FlushCachedWrites(addr, size);
                break;
            case 14:
                t.ForEachUploadRange(addr, size, [](u64, u64) {});
                break;
            case 15:
                t.MarkRegionAsPreflushable(addr, size);
                break;
            case 16:
                world.Register(pick(MirrorWorld::Chunks));
                break;
            case 17:
                world.Unregister(pick(MirrorWorld::Chunks));
                break;
            case 18:
                if (pick(8) == 0) {
                    world.ListPages(addr, size);
                }
                break;
            default:
                t.UnmarkRegionAsPreflushable(addr, size);
                break;
            }
            if (world.CheckEveryPage() != 0) {
                ++steps_with_bits;
            }
            // The oracle of the reader: any range whose pages all have the bit is held by the locked answer too.
            const auto [q_addr, q_size] = range();
            if (world.mirror->AllHeld(q_addr, q_size)) {
                ++all_held_hits;
                REQUIRE(world.LockedAnswerHeld(q_addr, q_size));
                if ((q_addr - c) / PAGE != (q_addr + q_size - 1 - c) / PAGE) {
                    ++two_page_hits;
                }
            } else if ((q_addr - c) / PAGE != (q_addr + q_size - 1 - c) / PAGE &&
                       world.mirror->IsHeld(q_addr) != world.mirror->IsHeld(q_addr + q_size - 1)) {
                ++two_page_misses_with_one_bit;
            }
        }
    }
    // Without these the sequences would prove nothing: bits really were set, queries really hit, across pages, and a
    // write whose pages do not all have the bit really was refused.
    REQUIRE(steps_with_bits > 3000);
    REQUIRE(all_held_hits > 300);
    REQUIRE(two_page_hits > 50);
    REQUIRE(two_page_misses_with_one_bit > 50);
}

TEST_CASE("MemoryTracker mirror: a reader thread and a writer thread (run under TSan)",
          "[video_core][held-mirror][held-mirror-tsan]") {
    MirrorWorld world;
    auto& t = world.tracker;
    t.UnmarkRegionAsCpuModified(c, MirrorWorld::WindowPages * PAGE);
    for (u64 chunk = 0; chunk < MirrorWorld::Chunks; chunk += 2) {
        world.Register(chunk);
    }
    std::atomic<bool> stop{false};
    std::atomic<u64> reads{0};
    std::atomic<u64> hits{0};
    std::thread reader{[&] {
        std::mt19937 rng{99};
        while (!stop.load(std::memory_order_relaxed)) {
            const DAddr addr = c + (rng() % (MirrorWorld::WindowPages - 4)) * PAGE + rng() % PAGE;
            if (world.mirror->AllHeld(addr, 1 + rng() % (2 * PAGE))) {
                hits.fetch_add(1, std::memory_order_relaxed);
            }
            reads.fetch_add(1, std::memory_order_relaxed);
        }
    }};
    // The writer: the thread that holds buffer_cache.mutex in the emulator (here only this one touches the tracker).
    std::mt19937 rng{7};
    for (int step = 0; step < 20000; ++step) {
        const DAddr addr = c + (rng() % (MirrorWorld::WindowPages - 40)) * PAGE;
        const u64 size = (1 + rng() % 24) * PAGE;
        switch (rng() % 8) {
        case 0:
        case 1:
        case 2:
            t.MarkRegionAsGpuModified(addr, size);
            break;
        case 3:
            t.ForEachDownloadRangeAndClear(addr, size, [](u64, u64) {});
            break;
        case 4:
            t.MarkRegionAsCpuModified(addr, size);
            break;
        case 5:
            t.UnmarkRegionAsCpuModified(addr, size);
            break;
        case 6:
            world.Unregister(rng() % MirrorWorld::Chunks);
            break;
        default:
            world.Register(rng() % MirrorWorld::Chunks);
            break;
        }
    }
    // Let the reader run against a settled mirror too, then stop it.
    t.UnmarkRegionAsCpuModified(c, 8 * PAGE);
    world.Register(0);
    t.MarkRegionAsGpuModified(c, 8 * PAGE);
    while (reads.load(std::memory_order_relaxed) < 1000) {
        std::this_thread::yield();
    }
    stop.store(true, std::memory_order_relaxed);
    reader.join();
    // Once the writer is quiet the reader's answer is the invariant's.
    REQUIRE(world.mirror->AllHeld(c, 8 * PAGE));
    world.CheckEveryPage();
}

namespace {
/// The session map of docs/draw-path-plan.md 20.1 for the length of one case, and none after it.
struct QuietSession {
    QuietSession() {
        VideoCommon::session_quiet_pages.store(&pages);
    }
    ~QuietSession() {
        VideoCommon::session_quiet_pages.store(nullptr);
    }
    VideoCommon::QuietPages pages;
    // The bits of the pages the setter would find quiet, set as SetBatch does.
    void SetQuiet(u64 address, u64 size) {
        const std::array<VideoCommon::QuietPages::Range, 1> ranges{VideoCommon::QuietPages::Range{address, size}};
        REQUIRE(pages.SetBatch(pages.Epoch(), ranges));
    }
};
} // namespace

TEST_CASE("MemoryTracker quiet pages: every transition out of the quiet state clears the bits first", "[video_core][quiet-pages-tracker]") {
    // docs/draw-path-plan.md 20.1: a page is quiet for the tracker when CPU and Untracked are set and CachedCPU is clear
    // (a fresh manager). The sites that leave that state clear the bits, epoch++ first, before they read guest memory.
    auto session = std::make_unique<QuietSession>();
    auto& pages = session->pages;
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->MarkRegionAsCpuModified(c, 3 * WORD); // creates the managers: all quiet
    session->SetQuiet(c, 3 * WORD);
    REQUIRE(pages.AllQuiet(c, 3 * WORD));
    u64 epoch = pages.Epoch();
    // Becoming quieter changes nothing: enabling CPU, flushing cached writes, GPU marks and GPU downloads.
    memory_track->MarkRegionAsCpuModified(c + PAGE, 5 * PAGE);
    memory_track->MarkRegionAsGpuModified(c + 10 * PAGE, 4 * PAGE);
    memory_track->ForEachDownloadRange(c, 3 * WORD, true, [](u64, u64) {});
    memory_track->UnmarkRegionAsGpuModified(c, 3 * WORD);
    memory_track->FlushCachedWrites();
    CHECK(pages.AllQuiet(c, 3 * WORD));
    CHECK(pages.Epoch() == epoch);
    // UnmarkRegionAsCpuModified takes pages out: only those, in a word that is not the first of its manager.
    memory_track->UnmarkRegionAsCpuModified(c + WORD + 3 * PAGE, 2 * PAGE);
    CHECK(pages.Epoch() == epoch + 1);
    CHECK_FALSE(pages.AnySet(c + WORD + 3 * PAGE, 2 * PAGE));
    CHECK(pages.AllQuiet(c, WORD + 3 * PAGE));
    CHECK(pages.AllQuiet(c + WORD + 5 * PAGE, 2 * WORD - 5 * PAGE));
    // A CPU write held until the flush (CachedCPU) takes its page out.
    memory_track->MarkRegionAsCpuModified(c, 3 * WORD);
    session->SetQuiet(c, 3 * WORD);
    epoch = pages.Epoch();
    memory_track->CachedCpuWrite(c + 2 * WORD + 7 * PAGE, PAGE);
    CHECK(pages.Epoch() == epoch + 1);
    CHECK_FALSE(pages.AnySet(c + 2 * WORD + 7 * PAGE, PAGE));
    CHECK(pages.AllQuiet(c, 2 * WORD + 7 * PAGE));
    CHECK(pages.AllQuiet(c + 2 * WORD + 8 * PAGE, WORD - 8 * PAGE));
    memory_track->FlushCachedWrites(); // back to quiet in the tracker; the bit does not come back by itself
    CHECK_FALSE(pages.AnySet(c + 2 * WORD + 7 * PAGE, PAGE));
    // The upload walk: the bits of a word are gone before the callback reads that word's range, and the epoch moved once
    // for the whole walk.
    memory_track->MarkRegionAsCpuModified(c, 3 * WORD);
    session->SetQuiet(c, 3 * WORD);
    epoch = pages.Epoch();
    unsigned calls = 0;
    memory_track->ForEachUploadRange(c + 5 * PAGE, 2 * WORD, [&](u64 address, u64 size) {
        ++calls;
        CHECK_FALSE(pages.AnySet(address, size));
    });
    CHECK(calls >= 1);
    CHECK(pages.Epoch() == epoch + 1);
    CHECK_FALSE(pages.AnySet(c + 5 * PAGE, 2 * WORD));
    CHECK(pages.AllQuiet(c, 5 * PAGE));
    CHECK(pages.AllQuiet(c + 5 * PAGE + 2 * WORD, WORD - 5 * PAGE));
    // A walk over pages with no CPU bit left changes nothing and moves no epoch.
    epoch = pages.Epoch();
    memory_track->ForEachUploadRange(c + 5 * PAGE, 2 * WORD, [](u64, u64) {});
    CHECK(pages.Epoch() == epoch);
}

TEST_CASE("MemoryTracker quiet pages: the policy off leaves the bits and the epoch alone", "[video_core][quiet-pages-tracker]") {
    VideoCommon::QuietPages pages; // not the session map: the accessor answers null
    REQUIRE(VideoCommon::SessionQuietPages() == nullptr);
    const std::array<VideoCommon::QuietPages::Range, 1> ranges{VideoCommon::QuietPages::Range{c, WORD}};
    REQUIRE(pages.SetBatch(pages.Epoch(), ranges));
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    memory_track->MarkRegionAsCpuModified(c, WORD);
    memory_track->UnmarkRegionAsCpuModified(c, WORD);
    memory_track->CachedCpuWrite(c, PAGE);
    memory_track->ForEachUploadRange(c, WORD, [](u64, u64) {});
    CHECK(pages.AllQuiet(c, WORD));
    CHECK(pages.Epoch() == 0);
}

// BC-G1 (docs/draw-path-plan.md 32.30 item 2): the dirty generation sum of the managers of a range rises at every site
// that can set a CPU or Untracked bit, and at no other; no manager is created to answer.
TEST_CASE("MemoryTracker: the dirty generation sum moves only where a CPU bit can be set", "[video_core]") {
    RasterizerInterface rasterizer;
    std::optional<MemoryTracker> memory_track(rasterizer);
    u64 sum = 0;
    CHECK_FALSE(memory_track->DirtyGenerationSum(c, PAGE, sum)); // no manager yet
    CHECK_FALSE(memory_track->DirtyGenerationSum(c, PAGE, sum));  // and asking did not create one
    memory_track->UnmarkRegionAsCpuModified(c, WORD);             // creates the manager (clean range)
    REQUIRE(memory_track->DirtyGenerationSum(c, PAGE, sum));
    const u64 clean = sum;
    CHECK_FALSE(memory_track->DirtyGenerationSum(c, 0, sum));
    {   // Larger than 64 MiB: refused even with every manager there.
        std::optional<MemoryTracker> wide(rasterizer);
        wide->UnmarkRegionAsCpuModified(c, (u64{64} << 20) + HIGH_PAGE_SIZE);
        u64 wide_sum = 0;
        CHECK(wide->DirtyGenerationSum(c, u64{64} << 20, wide_sum));
        CHECK_FALSE(wide->DirtyGenerationSum(c, (u64{64} << 20) + 1, wide_sum));
    }
    // A range across two managers needs both.
    CHECK_FALSE(memory_track->DirtyGenerationSum(c + HIGH_PAGE_SIZE - PAGE, 2 * PAGE, sum));
    // What does not set a CPU bit does not move it: a GPU mark, an upload walk that clears, a query.
    memory_track->MarkRegionAsGpuModified(c + PAGE, PAGE);
    memory_track->ForEachUploadRange(c, WORD, [](u64, u64) {});
    (void)memory_track->IsRegionCpuModified(c, WORD);
    REQUIRE(memory_track->DirtyGenerationSum(c, PAGE, sum));
    CHECK(sum == clean);
    // A CPU mark moves it, and the next query sees the new value only.
    memory_track->MarkRegionAsCpuModified(c + 2 * PAGE, PAGE);
    REQUIRE(memory_track->DirtyGenerationSum(c, PAGE, sum));
    const u64 after_cpu = sum;
    CHECK(after_cpu > clean);
    // A cached CPU write moves it, and so does flushing the cached writes.
    memory_track->CachedCpuWrite(c + 3 * PAGE, PAGE);
    REQUIRE(memory_track->DirtyGenerationSum(c, PAGE, sum));
    const u64 after_cached = sum;
    CHECK(after_cached > after_cpu);
    memory_track->FlushCachedWrites(c, WORD);
    REQUIRE(memory_track->DirtyGenerationSum(c, PAGE, sum));
    CHECK(sum > after_cached);
    // Two managers: the sum is of both, and a raise in either moves it.
    memory_track->UnmarkRegionAsCpuModified(c + HIGH_PAGE_SIZE, PAGE);
    REQUIRE(memory_track->DirtyGenerationSum(c + HIGH_PAGE_SIZE - PAGE, 2 * PAGE, sum));
    const u64 both = sum;
    memory_track->MarkRegionAsCpuModified(c + HIGH_PAGE_SIZE, PAGE);
    REQUIRE(memory_track->DirtyGenerationSum(c + HIGH_PAGE_SIZE - PAGE, 2 * PAGE, sum));
    CHECK(sum > both);
}

TEST_CASE("DeviceMemoryManager: UpdatePagesCachedBatch basic") {
    Core::DeviceMemory device_memory;
    Tegra::MaxwellDeviceMemoryManager manager(device_memory);
    // The counter update reads registered_processes[asid] for every range (device_memory_manager.inc:576), a deque
    // that stays empty until a process registers: indexing it empty crashed this case (SIGSEGV). Production always has
    // a registered process before it tracks pages. A null process is valid there (the update checks it before using
    // it) and these pages have no CPU backing, so nothing is marked.
    const Core::Asid asid = manager.RegisterProcess(nullptr);
    REQUIRE(asid.id == 0);
    // empty should be a no-op
    std::vector<std::pair<DAddr, size_t>> empty;
    manager.UpdatePagesCachedBatch(empty, 1);

    // small ranges should be accepted and not crash
    std::vector<std::pair<DAddr, size_t>> ranges;
    ranges.emplace_back(0, Core::Memory::YUZU_PAGESIZE);
    ranges.emplace_back(Core::Memory::YUZU_PAGESIZE, Core::Memory::YUZU_PAGESIZE);
    manager.UpdatePagesCachedBatch(ranges, 1);
    SUCCEED("UpdatePagesCachedBatch executed without error");
}

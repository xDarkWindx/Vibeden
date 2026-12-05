// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <array>
#include <memory>
#include <mutex>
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
#include "video_core/buffer_cache/buffer_cache_mutex.h"
#include "video_core/buffer_cache/buffer_write_states.h"
#include "video_core/buffer_cache/held_write_mirror.h"
#include "video_core/buffer_cache/memory_tracker_base.h"
#include "video_core/quiet_pages.h"
#include "core/device_memory.h"
#include "core/gpu_dirty_memory_manager.h"
#include "core/landing_write_gate.h"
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

namespace {
using WriteState = VideoCommon::BufferWriteStates::State;

/// docs/critical-path-study.md 10.143 (BW1): the write states with the real tracker, the real keeper and the real lock
/// type. The buffer cache is modelled as in MirrorWorld (64 KiB chunks registered, list pages) plus the pages of live
/// uniform keeps and a second owner's protection (the texture cache's count on the same page); the classification of a
/// release is the real ClassifyBufferPage over the model's facts and the tracker's words. A "guest core" claims as BW3
/// will: clean -> claimed, then the page's -1.
struct WriteStateWorld {
    static constexpr u64 WindowPages = 2 * HIGH_PAGE_SIZE / PAGE; // two managers
    static constexpr u64 ChunkPages = 16;
    static constexpr u64 Chunks = WindowPages / ChunkPages;

    RasterizerInterface rasterizer;
    MemoryTracker tracker{rasterizer};
    VideoCommon::BufferWriteStates states;
    VideoCommon::BufferWriteStateKeeper keeper{states, this, &ClassifyThunk, &FoldThunk};
    VideoCommon::BufferCacheMutex mutex;
    std::vector<bool> registered = std::vector<bool>(WindowPages);
    std::vector<bool> listed = std::vector<bool>(WindowPages);
    std::vector<bool> pending_download = std::vector<bool>(WindowPages);
    std::vector<bool> kept = std::vector<bool>(WindowPages);
    std::vector<int> other_owner = std::vector<int>(WindowPages); ///< the texture cache's protection count
    std::vector<bool> claimed_by_core = std::vector<bool>(WindowPages);
    bool keep_answered = true;
    std::vector<WriteState> fold_saw; ///< the page's state at each fold, while it applies

    WriteStateWorld() {
        tracker.SetWriteStateKeeper(&keeper);
        mutex.Attach(&keeper);
    }
    static u64 Page(DAddr addr) {
        return addr >> 12;
    }
    static u64 Index(DAddr addr) {
        return (addr - c) / PAGE;
    }
    VideoCommon::BufferPageFacts Facts(DAddr page_addr) {
        VideoCommon::BufferPageFacts facts{};
        const u64 index = Index(page_addr);
        facts.registered = registered[index];
        facts.listed = listed[index];
        facts.has_pending_download = pending_download[index];
        facts.keep_answered = keep_answered;
        facts.keep_may_hold = kept[index];
        tracker.PageWordBits(page_addr, facts);
        return facts;
    }
    static WriteState ClassifyThunk(void* context, u64 page_addr) {
        auto& world = *static_cast<WriteStateWorld*>(context);
        return VideoCommon::ClassifyBufferPage(world.Facts(page_addr));
    }
    /// The buffer cache's fold: WriteMemory over the page with its count change dropped.
    static void FoldThunk(void* context, u64 page_addr) {
        auto& world = *static_cast<WriteStateWorld*>(context);
        const WriteState state = world.states.Get(Page(page_addr));
        world.fold_saw.push_back(state);
        if (state != WriteState::Ask) {
            return; // applied before its transition (a defect the cases report): applying would revoke and fold again
        }
        world.claimed_by_core[Index(page_addr)] = false;
        VideoCommon::DropPageCountChanges drop;
        world.tracker.MarkRegionAsCpuModified(page_addr, PAGE);
    }
    // The sites of the buffer cache that revoke (ChangeRegister, DeleteBuffer, RegisterGpuWrittenListPages, SetUniformKeep).
    void Register(u64 chunk) {
        keeper.Revoke(c + chunk * ChunkPages * PAGE, ChunkPages * PAGE);
        std::fill_n(registered.begin() + chunk * ChunkPages, ChunkPages, true);
    }
    void Unregister(u64 chunk) {
        // DeleteBuffer: the whole buffer CPU-modified (stops tracking), then ChangeRegister<false>.
        tracker.MarkRegionAsCpuModified(c + chunk * ChunkPages * PAGE, ChunkPages * PAGE);
        keeper.Revoke(c + chunk * ChunkPages * PAGE, ChunkPages * PAGE);
        std::fill_n(registered.begin() + chunk * ChunkPages, ChunkPages, false);
    }
    void ListPages(DAddr addr, u64 size) {
        keeper.Revoke(addr, size);
        for (u64 index = Index(addr); index <= Index(addr + size - 1); ++index) {
            listed[index] = true;
        }
    }
    void Keep(DAddr addr, u64 size) {
        keeper.Revoke(addr, size);
        for (u64 index = Index(addr); index <= Index(addr + size - 1); ++index) {
            kept[index] = true;
        }
    }
    void AddPendingDownload(DAddr addr, u64 size) {
        keeper.Revoke(addr, size);
        for (u64 index = Index(addr); index <= Index(addr + size - 1); ++index) {
            pending_download[index] = true;
        }
    }
    void ClearPendingDownload(DAddr addr, u64 size) {
        for (u64 index = Index(addr); index <= Index(addr + size - 1); ++index) {
            pending_download[index] = false;
        }
        keeper.NoteChanged(addr, size);
    }
    void OtherOwnerProtects(DAddr page_addr, int count = 1) {
        rasterizer.UpdatePagesCachedCount(page_addr, PAGE, count);
        other_owner[Index(page_addr)] += count;
    }
    /// BW3's guest core, steps 1 and the -1: true when it took the page.
    bool CoreClaims(DAddr page_addr) {
        if (!CoreClaimsUnpublished(page_addr)) {
            return false;
        }
        states.PublishClaim(0, Page(page_addr));
        return true;
    }
    /// BW3's guest core after Claim and -1, before PublishClaim bumps claimed_epoch.
    bool CoreClaimsUnpublished(DAddr page_addr) {
        if (!states.Claim(Page(page_addr))) {
            return false;
        }
        // Only a clean page is claimed: never one a core holds already (its -1 would be taken twice).
        REQUIRE_FALSE(claimed_by_core[Index(page_addr)]);
        claimed_by_core[Index(page_addr)] = true;
        rasterizer.UpdatePagesCachedCount(page_addr, PAGE, -1);
        return true;
    }
    WriteState StateOf(DAddr addr) const {
        return states.Get(Page(addr));
    }
    /// The protection count of every page: the other owner's, plus one while the tracker tracks the page (Untracked
    /// clear), minus one while a core holds it claimed (its -1, not yet known to the cache).
    void CheckCounts() {
        for (u64 index = 0; index < WindowPages; ++index) {
            const DAddr addr = c + index * PAGE;
            VideoCommon::BufferPageFacts facts{};
            tracker.PageWordBits(addr, facts);
            const int tracked = facts.has_words && !facts.untracked ? 1 : 0;
            INFO("page " << index);
            REQUIRE(rasterizer.Count(addr) == other_owner[index] + tracked - (claimed_by_core[index] ? 1 : 0));
        }
    }
    /// BW2's comparison for every page: a state other than ask is the state the words give now (0 disagreements).
    u64 CheckStates() {
        u64 asserted = 0;
        for (u64 index = 0; index < WindowPages; ++index) {
            const DAddr addr = c + index * PAGE;
            const WriteState state = StateOf(addr);
            if (state == WriteState::Ask || state == WriteState::Claimed) {
                continue;
            }
            ++asserted;
            INFO("page " << index << " state " << int(state));
            REQUIRE(VideoCommon::ClassifyBufferPage(Facts(addr)) == state);
        }
        return asserted;
    }
};
} // namespace

TEST_CASE("BW-F1 preserves publications made after the keeper visited a core ring",
          "[video_core][buffer-write-states]") {
    struct Context {
        VideoCommon::BufferWriteStates states;
        std::vector<u64> folded;
    } context;
    using State = VideoCommon::BufferWriteStates::State;
    VideoCommon::BufferWriteStateKeeper keeper{
        context.states, &context, [](void*, u64) { return State::Ask; }, [](void* opaque, u64 address) {
            auto& model = *static_cast<Context*>(opaque);
            model.folded.push_back(address >> 12);
            if (address == 5 * PAGE) {
                REQUIRE(model.states.Claim(6));
                model.states.PublishClaim(0, 6);
            }
        }};
    REQUIRE(context.states.Put(5, State::Clean));
    REQUIRE(context.states.Put(6, State::Clean));
    REQUIRE(context.states.Claim(5));
    context.states.PublishClaim(1, 5);
    keeper.FoldPendingClaims();
    CHECK(context.folded == std::vector<u64>{5});
    keeper.FoldPendingClaims();
    CHECK(context.folded == std::vector<u64>{5, 6});
    CHECK(context.states.Get(6) == State::Ask);
}

TEST_CASE("Buffer write states: the transitions of the 2-bit map", "[video_core][buffer-write-states]") {
    VideoCommon::BufferWriteStates states;
    REQUIRE(states.Get(5) == WriteState::Ask);
    // A core claims only from clean.
    REQUIRE_FALSE(states.Claim(5));
    REQUIRE(states.Put(5, WriteState::Clean));
    REQUIRE_FALSE(states.Put(5, WriteState::Quiet)); // only from ask
    REQUIRE(states.Get(5) == WriteState::Clean);
    REQUIRE(states.Claim(5));
    REQUIRE_FALSE(states.Claim(5));
    REQUIRE(states.Get(5) == WriteState::Claimed);
    // Put takes only clean or quiet.
    REQUIRE_FALSE(states.Put(6, WriteState::Claimed));
    REQUIRE_FALSE(states.Put(6, WriteState::Ask));
    REQUIRE(states.Put(6, WriteState::Quiet));
    // Neighbours in the word (32 pages) and across its border stay apart.
    REQUIRE(states.Put(31, WriteState::Clean));
    REQUIRE(states.Put(32, WriteState::Quiet));
    REQUIRE(states.Get(4) == WriteState::Ask);
    REQUIRE(states.Get(7) == WriteState::Ask);
    // Revocation: every page of the run to ask, the old states visited after the transition.
    std::vector<std::pair<u64, WriteState>> seen;
    const u64 revoked = states.RevokePages(5, 32, [&](u64 page, WriteState old) {
        REQUIRE(states.Get(page) == WriteState::Ask);
        seen.emplace_back(page, old);
    });
    REQUIRE(revoked == 4);
    REQUIRE(seen == std::vector<std::pair<u64, WriteState>>{
                        {5, WriteState::Claimed}, {6, WriteState::Quiet}, {31, WriteState::Clean}, {32, WriteState::Quiet}});
    for (const u64 page : {5u, 6u, 31u, 32u}) {
        REQUIRE(states.Get(page) == WriteState::Ask);
    }
    // A whole word, a run that stops inside one, and the end of the space.
    for (u64 page = 64; page < 160; ++page) {
        REQUIRE(states.Put(page, WriteState::Clean));
    }
    REQUIRE(states.RevokePages(70, 127, [](u64, WriteState) {}) == 58);
    REQUIRE(states.Get(69) == WriteState::Clean);
    REQUIRE(states.Get(128) == WriteState::Clean);
    REQUIRE(states.RevokePages(64, 200, [](u64, WriteState) {}) == 38);
    constexpr u64 last = VideoCommon::BufferWriteStates::Pages - 1;
    REQUIRE(states.Put(last, WriteState::Quiet));
    REQUIRE_FALSE(states.Put(last + 1, WriteState::Quiet));
    REQUIRE(states.Get(last + 1) == WriteState::Ask);
    REQUIRE(states.RevokePages(last - 3, last + 100, [](u64, WriteState) {}) == 1);
    REQUIRE(states.Get(last) == WriteState::Ask);
}

TEST_CASE("Buffer write states: the classification is the table of 10.143 with BW-B1", "[video_core][buffer-write-states]") {
    using Facts = VideoCommon::BufferPageFacts;
    const auto classify = [](Facts facts) { return VideoCommon::ClassifyBufferPage(facts); };
    Facts clean{.registered = true, .listed = false, .keep_answered = true, .keep_may_hold = false, .has_words = true};
    REQUIRE(classify(clean) == WriteState::Clean);
    // A keep does not stop clean: the fold's WriteMemory ends it, and every bind takes the lock (BW3 folds at the entry).
    Facts clean_keep = clean;
    clean_keep.keep_may_hold = true;
    clean_keep.keep_answered = false;
    REQUIRE(classify(clean_keep) == WriteState::Clean);
    // Any bit of CPU, GPU, CachedCPU or Untracked alone: not clean.
    for (int bit = 0; bit < 4; ++bit) {
        Facts facts = clean;
        (bit == 0 ? facts.cpu : bit == 1 ? facts.gpu : bit == 2 ? facts.cached : facts.untracked) = true;
        INFO("bit " << bit);
        REQUIRE(classify(facts) == WriteState::Ask);
    }
    // CPU and Untracked: quiet, but not with CachedCPU, nor a keep, nor without an answer about keeps (BW-B1).
    Facts quiet = clean;
    quiet.cpu = true;
    quiet.untracked = true;
    REQUIRE(classify(quiet) == WriteState::Quiet);
    Facts quiet_gpu = quiet; // the raw GPU bit under Untracked is not an answer of the tracker
    quiet_gpu.gpu = true;
    REQUIRE(classify(quiet_gpu) == WriteState::Quiet);
    Facts quiet_cached = quiet;
    quiet_cached.cached = true;
    REQUIRE(classify(quiet_cached) == WriteState::Ask);
    Facts quiet_keep = quiet;
    quiet_keep.keep_may_hold = true;
    REQUIRE(classify(quiet_keep) == WriteState::Ask);
    Facts quiet_unanswered = quiet;
    quiet_unanswered.keep_answered = false;
    REQUIRE(classify(quiet_unanswered) == WriteState::Ask);
    // No buffer: quiet with the same two conditions, whatever the words say.
    Facts none{.registered = false, .listed = false, .keep_answered = true, .keep_may_hold = false, .has_words = false};
    REQUIRE(classify(none) == WriteState::Quiet);
    none.keep_may_hold = true;
    REQUIRE(classify(none) == WriteState::Ask);
    // A list page asserts nothing, ever.
    for (Facts facts : {clean, quiet, Facts{.registered = false, .keep_answered = true}}) {
        facts.listed = true;
        REQUIRE(classify(facts) == WriteState::Ask);
    }
    // Registered with no manager over the page: ask.
    Facts no_words = clean;
    no_words.has_words = false;
    REQUIRE(classify(no_words) == WriteState::Ask);
}

TEST_CASE("Buffer write states: the lock's hooks run at the outermost take and release only", "[video_core][buffer-write-states]") {
    WriteStateWorld world;
    auto& t = world.tracker;
    const DAddr page = c + 3 * PAGE;
    world.Register(0);
    {
        std::scoped_lock outer{world.mutex};
        t.UnmarkRegionAsCpuModified(page, PAGE); // the upload's reprotection: +1, a candidate
        {
            std::scoped_lock inner{world.mutex};
            t.UnmarkRegionAsCpuModified(page + PAGE, PAGE);
        }
        // An inner release puts nothing: inside a take a page stays ask.
        REQUIRE(world.StateOf(page) == WriteState::Ask);
        REQUIRE(world.StateOf(page + PAGE) == WriteState::Ask);
        REQUIRE(world.keeper.PeekCounters().takes == 1);
    }
    REQUIRE(world.StateOf(page) == WriteState::Clean);
    REQUIRE(world.StateOf(page + PAGE) == WriteState::Clean);
    REQUIRE(world.StateOf(page + 2 * PAGE) == WriteState::Ask); // never a candidate
    REQUIRE(world.keeper.CandidateRuns() == 0);
    // try_lock and std::lock reach the same hooks.
    REQUIRE(world.mutex.try_lock());
    t.MarkRegionAsCpuModified(page, PAGE); // the write: quiet (no keep)
    REQUIRE(world.StateOf(page) == WriteState::Ask);
    world.mutex.unlock();
    REQUIRE(world.StateOf(page) == WriteState::Quiet);
    std::recursive_mutex other;
    {
        std::scoped_lock both{world.mutex, other};
        t.MarkRegionAsGpuModified(page + PAGE, PAGE);
    }
    REQUIRE(world.StateOf(page + PAGE) == WriteState::Ask); // GPU-written: neither clean nor quiet
    const auto counters = world.keeper.PeekCounters();
    REQUIRE(counters.takes == 3);
    REQUIRE(counters.put_clean == 2);
    REQUIRE(counters.put_quiet == 1);
    // With no keeper the type is the mutex of before: no hook, no state.
    VideoCommon::BufferCacheMutex plain;
    REQUIRE(plain.Keeper() == nullptr);
    {
        std::scoped_lock lock{plain};
        std::scoped_lock again{plain};
    }
    REQUIRE(world.keeper.PeekCounters().takes == 3);
    world.CheckCounts();
    world.CheckStates();
}

TEST_CASE("Buffer write states: each row of the table through the tracker's real sites", "[video_core][buffer-write-states]") {
    WriteStateWorld world;
    auto& t = world.tracker;
    const DAddr base = c + 16 * PAGE; // chunk 1
    const auto under_lock = [&](auto&& body) {
        std::scoped_lock lock{world.mutex};
        body();
    };
    // No buffer, CPU-owned words: a write makes it quiet.
    under_lock([&] { t.MarkRegionAsCpuModified(base, PAGE); });
    REQUIRE(world.StateOf(base) == WriteState::Ask); // no count moved: not a candidate (the page was CPU-owned already)
    world.keeper.NoteChanged(base, PAGE);            // OnCPUWrite's own range is a candidate (BufferCache::OnCPUWrite)
    under_lock([] {});
    REQUIRE(world.StateOf(base) == WriteState::Quiet);
    // Registration revokes; the upload reprotects: clean.
    under_lock([&] {
        world.Register(1);
        REQUIRE(world.StateOf(base) == WriteState::Ask); // revoked inside the take
    });
    REQUIRE(world.StateOf(base) == WriteState::Quiet); // a buffer over CPU-owned words: CPU and Untracked
    under_lock([&] { t.ForEachUploadRange(base, 4 * PAGE, [](u64, u64) {}); }); // the upload: CPU cleared, tracked
    for (u64 i = 0; i < 4; ++i) {
        REQUIRE(world.StateOf(base + i * PAGE) == WriteState::Clean);
    }
    // GPU-written: ask after the release (a GPU bit).
    under_lock([&] { t.MarkRegionAsGpuModified(base, PAGE); });
    REQUIRE(world.StateOf(base) == WriteState::Ask);
    // A cached write: revoked; CachedCPU bit, ask.
    under_lock([&] { t.CachedCpuWrite(base + PAGE, PAGE); });
    REQUIRE(world.StateOf(base + PAGE) == WriteState::Ask);
    // Flushing the cached writes makes it CPU and Untracked with no count moved, and it held no state: not a candidate,
    // it stays ask (conservative). The next write over it (OnCPUWrite's range) makes it quiet.
    under_lock([&] { t.FlushCachedWrites(); });
    REQUIRE(world.StateOf(base + PAGE) == WriteState::Ask);
    under_lock([&] {
        t.MarkRegionAsCpuModified(base + PAGE, PAGE);
        world.keeper.NoteChanged(base + PAGE, PAGE);
    });
    REQUIRE(world.StateOf(base + PAGE) == WriteState::Quiet);
    // BW-B1: a dirty page protected by textures, with a keep, is never quiet; publishing a keep revokes a quiet page.
    world.OtherOwnerProtects(base + 2 * PAGE);
    under_lock([&] {
        world.Keep(base + 2 * PAGE, 2 * PAGE);
        t.MarkRegionAsCpuModified(base + 2 * PAGE, PAGE);
    });
    REQUIRE(world.StateOf(base + 2 * PAGE) == WriteState::Ask);
    REQUIRE(world.StateOf(base + 3 * PAGE) == WriteState::Clean); // tracked and clean: a keep does not stop clean
    under_lock([&] { world.Keep(base + PAGE, PAGE); });
    REQUIRE(world.StateOf(base + PAGE) == WriteState::Ask);
    // Without an answer about keeps (uniform_keep_index=sweep) only clean is put.
    under_lock([&] { t.UnmarkRegionAsCpuModified(base + 5 * PAGE, PAGE); });
    REQUIRE(world.StateOf(base + 5 * PAGE) == WriteState::Clean);
    world.keep_answered = false;
    under_lock([&] { t.MarkRegionAsCpuModified(base + 5 * PAGE, PAGE); });
    REQUIRE(world.StateOf(base + 5 * PAGE) == WriteState::Ask);
    under_lock([&] { t.UnmarkRegionAsCpuModified(base + 5 * PAGE, PAGE); });
    REQUIRE(world.StateOf(base + 5 * PAGE) == WriteState::Clean);
    world.keep_answered = true;
    under_lock([&] { t.MarkRegionAsCpuModified(base + 5 * PAGE, PAGE); });
    REQUIRE(world.StateOf(base + 5 * PAGE) == WriteState::Quiet);
    // A list page: ask, whatever its words.
    under_lock([&] {
        world.ListPages(base + 3 * PAGE, 1);
        t.MarkRegionAsCpuModified(base + 3 * PAGE, PAGE);
    });
    REQUIRE(world.StateOf(base + 3 * PAGE) == WriteState::Ask);
    world.CheckCounts();
    world.CheckStates();
}

TEST_CASE("Buffer write states: the interleavings of 10.143 in one thread", "[video_core][buffer-write-states]") {
    WriteStateWorld world;
    auto& t = world.tracker;
    const DAddr page = c + 5 * PAGE;
    const auto make_clean = [&](DAddr addr) {
        std::scoped_lock lock{world.mutex};
        t.MarkRegionAsCpuModified(addr, PAGE);
        t.UnmarkRegionAsCpuModified(addr, PAGE);
    };
    world.Register(0);
    world.OtherOwnerProtects(page); // a second owner: a count applied twice shows as a wrong count, not as a throw
    make_clean(page);
    REQUIRE(world.StateOf(page) == WriteState::Clean);
    world.CheckCounts();

    SECTION("BW-F1 leaves a clean upload range classified without a revocation") {
        const auto revoked = world.keeper.PeekCounters().revoked;
        const auto classified = world.keeper.PeekCounters().classified;
        {
            std::scoped_lock lock{world.mutex};
            t.ForEachUploadRange(page, PAGE, [](u64, u64) { FAIL("clean page uploaded"); });
        }
        CHECK(world.StateOf(page) == WriteState::Clean);
        CHECK(world.keeper.PeekCounters().revoked == revoked);
        CHECK(world.keeper.PeekCounters().classified == classified);
    }
    SECTION("BW-F1 folds a claim published inside an existing take before the sync memo can hit") {
        std::scoped_lock lock{world.mutex};
        u64 before{};
        REQUIRE(t.DirtyGenerationSum(page, PAGE, before));
        REQUIRE(world.CoreClaims(page));
        REQUIRE(world.StateOf(page) == WriteState::Claimed);
        world.keeper.FoldPendingClaims();
        u64 after{};
        REQUIRE(t.DirtyGenerationSum(page, PAGE, after));
        CHECK(after != before);
        CHECK(world.StateOf(page) == WriteState::Ask);
        CHECK(world.fold_saw == std::vector<WriteState>{WriteState::Ask});
    }
    SECTION("BW-F1 drains a claim before a clean manager can take the early exit") {
        {
            std::scoped_lock lock{world.mutex};
            t.UnmarkRegionAsCpuModified(c, HIGH_PAGE_SIZE);
            t.ForEachUploadRange(c, PAGE, [](u64, u64) {});
        }
        std::scoped_lock lock{world.mutex};
        REQUIRE(world.CoreClaims(page));
        std::vector<Range> uploaded;
        t.ForEachUploadRange(page, PAGE, [&](u64 address, u64 size) { uploaded.emplace_back(address, size); });
        CHECK(uploaded == std::vector<Range>{{page, PAGE}});
    }
    SECTION("1: the core takes, the back consumes before the store") {
        REQUIRE(world.CoreClaims(page));
        world.CheckCounts();
        std::vector<Range> uploaded;
        {
            std::scoped_lock lock{world.mutex};
            t.ForEachUploadRange(page, PAGE, [&](u64 addr, u64 size) {
                // Armed before read: the page left claimed before the upload reads guest memory.
                REQUIRE(world.StateOf(addr) == WriteState::Ask);
                uploaded.emplace_back(addr, size);
            });
        }
        // The fold applied the write first, after its transition: the upload saw the page.
        REQUIRE(world.fold_saw == std::vector<WriteState>{WriteState::Ask});
        REQUIRE(uploaded == std::vector<Range>{{page, PAGE}});
        // The core's after-test (BW3 step 3) finds the page no longer claimed and tells the write again.
        REQUIRE(world.StateOf(page) != WriteState::Claimed);
        world.CheckCounts();
        world.CheckStates();
    }
    SECTION("1, with the walk's hint down: a claimed write is in no word, nor in cpu_hint, until it is folded") {
        {
            std::scoped_lock lock{world.mutex};
            t.UnmarkRegionAsCpuModified(c, HIGH_PAGE_SIZE); // the whole first manager tracked: no CPU or Untracked bit
            t.ForEachUploadRange(c, PAGE, [](u64, u64) {}); // lowers the manager's hint
        }
        REQUIRE(world.StateOf(page) == WriteState::Clean);
        REQUIRE(world.CoreClaims(page));
        std::vector<Range> uploaded;
        {
            std::scoped_lock lock{world.mutex};
            t.ForEachUploadRange(page, PAGE, [&](u64 addr, u64 size) { uploaded.emplace_back(addr, size); });
        }
        REQUIRE(uploaded == std::vector<Range>{{page, PAGE}});
        world.CheckCounts();
        world.CheckStates();
    }
    SECTION("2: the back makes the page GPU-written") {
        REQUIRE(world.CoreClaims(page));
        std::vector<Range> uploaded;
        {
            std::scoped_lock lock{world.mutex};
            t.ForEachUploadRange(page, PAGE, [&](u64 addr, u64 size) { uploaded.emplace_back(addr, size); });
            t.MarkRegionAsGpuModified(page, PAGE);
        }
        REQUIRE(uploaded == std::vector<Range>{{page, PAGE}}); // the window's writes come before the GPU's
        REQUIRE(world.StateOf(page) == WriteState::Ask);
        REQUIRE(t.IsRegionGpuModified(page, PAGE));
        world.CheckCounts();
        world.CheckStates();
    }
    SECTION("3: the buffer goes with the page claimed; and with it clean") {
        const DAddr clean_page = page + PAGE;
        world.OtherOwnerProtects(clean_page);
        make_clean(clean_page);
        REQUIRE(world.CoreClaims(page));
        {
            std::scoped_lock lock{world.mutex};
            world.Unregister(0);
        }
        // The fold made the page Untracked with its count dropped; the removal did not take the count again.
        REQUIRE(world.fold_saw.size() == 1);
        REQUIRE(world.rasterizer.Count(page) == 1);
        REQUIRE(world.rasterizer.Count(clean_page) == 1);
        REQUIRE(world.StateOf(page) == WriteState::Quiet); // no buffer, no keep
        world.CheckCounts();
        world.CheckStates();
    }
    SECTION("4 and 5: the back reads the words in the middle of its take while a core claims") {
        std::scoped_lock lock{world.mutex};
        REQUIRE(world.CoreClaims(page));
        // The back decides as if the write came after its take: the words still say clean.
        REQUIRE_FALSE(t.IsRegionCpuModified(page, PAGE));
        REQUIRE(world.StateOf(page) == WriteState::Claimed);
        world.CheckCounts();
    }
    SECTION("6: a quiet page and the back consuming") {
        {
            std::scoped_lock lock{world.mutex};
            t.MarkRegionAsCpuModified(page, PAGE);
        }
        REQUIRE(world.StateOf(page) == WriteState::Quiet);
        unsigned calls = 0;
        {
            std::scoped_lock lock{world.mutex};
            t.ForEachUploadRange(page, PAGE, [&](u64 addr, u64) {
                ++calls;
                REQUIRE(world.StateOf(addr) == WriteState::Ask); // revoked before the read
            });
        }
        REQUIRE(calls == 1);
        REQUIRE(world.StateOf(page) == WriteState::Clean); // reprotected at the release
        world.CheckCounts();
        world.CheckStates();
    }
    // A claimed page left at a release stays claimed (Put moves only ask); the next revocation folds it.
    if (world.StateOf(page) == WriteState::Claimed) {
        {
            std::scoped_lock lock{world.mutex};
            t.MarkRegionAsGpuModified(page, PAGE);
        }
        REQUIRE(world.fold_saw == std::vector<WriteState>{WriteState::Ask});
        world.CheckCounts();
    }
}

TEST_CASE("Buffer write states: random takes never leave a state the words contradict, and the counts hold",
          "[video_core][buffer-write-states]") {
    u64 asserted = 0;
    u64 folds = 0;
    u64 claims = 0;
    for (const u32 seed : {1u, 2u, 3u}) {
        WriteStateWorld world;
        auto& t = world.tracker;
        std::mt19937 rng{seed};
        const auto pick = [&rng](u64 bound) { return static_cast<u64>(rng() % bound); };
        for (u64 chunk = 0; chunk < WriteStateWorld::Chunks; chunk += 3) {
            world.Register(chunk);
        }
        // A deep second owner: a count applied twice (a mutant) is a wrong count, never a negative one (a throw).
        for (u64 index = 0; index < WriteStateWorld::WindowPages; ++index) {
            world.OtherOwnerProtects(c + index * PAGE, 8);
        }
        const auto range = [&]() -> std::pair<DAddr, u64> {
            switch (pick(4)) {
            case 0:
                return {c + pick(WriteStateWorld::WindowPages - 100) * PAGE + pick(PAGE), 1 + pick(3 * PAGE)};
            case 1:
                return {c + pick(WriteStateWorld::WindowPages - 100) * PAGE, (1 + pick(40)) * PAGE};
            case 2: // crossing the border of the two managers
                return {c + HIGH_PAGE_SIZE - pick(4 * PAGE), 1 + pick(8 * PAGE)};
            default:
                return {c + pick(WriteStateWorld::WindowPages - 4) * PAGE, PAGE};
            }
        };
        for (int take = 0; take < 1500; ++take) {
            // A core claims a few pages without the lock, between takes.
            for (int i = 0; i < 4; ++i) {
                const DAddr addr = c + pick(WriteStateWorld::WindowPages) * PAGE;
                claims += world.CoreClaims(addr) ? 1 : 0;
            }
            {
                std::scoped_lock lock{world.mutex};
                for (int step = 0, steps = 1 + int(pick(4)); step < steps; ++step) {
                    const auto [addr, size] = range();
                    const u64 op = pick(14);
                    INFO("seed " << seed << " take " << take << " op " << op << " addr " << (addr - c) << " size " << size);
                    switch (op) {
                    case 0:
                    case 1:
                        t.MarkRegionAsGpuModified(addr, size);
                        break;
                    case 2:
                        t.ForEachDownloadRange(addr, size, true, [](u64, u64) {});
                        break;
                    case 3:
                        t.MarkRegionAsCpuModified(addr, size);
                        world.keeper.NoteChanged(addr, size);
                        break;
                    case 4:
                    case 5:
                        t.UnmarkRegionAsCpuModified(addr, size);
                        break;
                    case 6:
                        t.CachedCpuWrite(addr, size);
                        break;
                    case 7:
                        t.FlushCachedWrites();
                        break;
                    case 8:
                        t.ForEachUploadRange(addr, size, [](u64, u64) {});
                        break;
                    case 9:
                        world.Register(pick(WriteStateWorld::Chunks));
                        break;
                    case 10:
                        world.Unregister(pick(WriteStateWorld::Chunks));
                        break;
                    case 11:
                        if (pick(8) == 0) {
                            world.ListPages(addr, size);
                        }
                        break;
                    case 12:
                        if (pick(4) == 0) {
                            world.Keep(addr, size);
                        }
                        break;
                    default:
                        t.MarkRegionAsPreflushable(addr, size);
                        break;
                    }
                }
            }
            if (take % 100 == 99) {
                asserted += world.CheckStates();
            }
        }
        world.CheckCounts();
        asserted += world.CheckStates();
        folds += world.fold_saw.size();
        for (const WriteState seen : world.fold_saw) {
            REQUIRE(seen == WriteState::Ask);
        }
    }
    // Without these the sequences would prove nothing: states were put, cores claimed and claims were folded.
    REQUIRE(asserted > 1000);
    REQUIRE(claims > 100);
    REQUIRE(folds > 50);
}

TEST_CASE("Buffer write states: verify compares a write's states with the words of now (BW2)",
          "[video_core][buffer-write-states]") {
    using Would = VideoCommon::WriteComparison::Would;
    WriteStateWorld world;
    auto& t = world.tracker;
    const DAddr base = c + 16 * PAGE; // chunk 1
    const auto compare = [&](DAddr addr, u64 size) {
        return VideoCommon::CompareWriteStates(world.states, addr, size, [&](u64 page_addr) {
            return VideoCommon::ClassifyBufferPage(world.Facts(page_addr));
        });
    };
    world.Register(1);
    {
        std::scoped_lock lock{world.mutex};
        t.UnmarkRegionAsCpuModified(base, 2 * PAGE);          // clean
        t.MarkRegionAsCpuModified(base + 2 * PAGE, 2 * PAGE); // quiet (written)
        world.keeper.NoteChanged(base + 2 * PAGE, 2 * PAGE);
    }
    REQUIRE(world.StateOf(base) == WriteState::Clean);
    REQUIRE(world.StateOf(base + 2 * PAGE) == WriteState::Quiet);
    REQUIRE(world.StateOf(base + 4 * PAGE) == WriteState::Ask);
    // All clean, clean and quiet: the core would take; all quiet: it would skip; any ask page: the lock.
    CHECK(compare(base + 8, 2 * PAGE - 16).would == Would::Take);
    CHECK(compare(base + PAGE, 2 * PAGE).would == Would::Take);
    CHECK(compare(base + 2 * PAGE + 100, PAGE).would == Would::Skip);
    CHECK(compare(base + 3 * PAGE, 2 * PAGE).would == Would::Ask);
    CHECK(compare(base + 4 * PAGE, PAGE).would == Would::Ask);
    CHECK(compare(base, 0).would == Would::Ask);
    CHECK(compare(~u64{0} - 10, 100).would == Would::Ask);
    // A claimed page asks (another core holds it).
    REQUIRE(world.CoreClaims(base));
    CHECK(compare(base, PAGE).would == Would::Ask);
    for (const DAddr addr : {base, base + PAGE, base + 2 * PAGE}) {
        CHECK(compare(addr, PAGE).disagree == 0);
    }
    // A change of the words that no site revoked (a missing revocation): the state disagrees, the first page named.
    world.tracker.SetWriteStateKeeper(nullptr);
    t.MarkRegionAsGpuModified(base + PAGE, PAGE);
    t.UnmarkRegionAsCpuModified(base + 3 * PAGE, PAGE);
    world.tracker.SetWriteStateKeeper(&world.keeper);
    const VideoCommon::WriteComparison wrong = compare(base + PAGE, 3 * PAGE);
    CHECK(wrong.disagree == 2);
    CHECK(wrong.first_disagree == base + PAGE);
    CHECK(wrong.would == Would::Take); // what the states alone would have let the core do
    // A keep published without its revocation: the quiet page disagrees too.
    world.kept[WriteStateWorld::Index(base + 2 * PAGE)] = true;
    CHECK(compare(base + 2 * PAGE, PAGE).disagree == 1);
}

TEST_CASE("BW3: pending downloads block Clean and Quiet classification", "[video_core][buffer-write-states]") {
    using Facts = VideoCommon::BufferPageFacts;
    Facts clean{.registered = true, .listed = false, .has_pending_download = false, .keep_answered = true,
                .keep_may_hold = false, .has_words = true};
    Facts quiet = clean;
    quiet.cpu = true;
    quiet.untracked = true;
    Facts unregistered{.registered = false, .listed = false, .has_pending_download = false, .keep_answered = true,
                       .keep_may_hold = false, .has_words = false};

    REQUIRE(VideoCommon::ClassifyBufferPage(clean) == WriteState::Clean);
    REQUIRE(VideoCommon::ClassifyBufferPage(quiet) == WriteState::Quiet);
    REQUIRE(VideoCommon::ClassifyBufferPage(unregistered) == WriteState::Quiet);
    for (Facts facts : {clean, quiet, unregistered}) {
        facts.has_pending_download = true;
        REQUIRE(VideoCommon::ClassifyBufferPage(facts) == WriteState::Ask);
    }

    WriteStateWorld world;
    auto& t = world.tracker;
    const DAddr base = c + 16 * PAGE; // chunk 1
    const DAddr clean_page = base;
    const DAddr quiet_page = base + PAGE;
    const DAddr unreg_page = c + 32 * PAGE;
    const auto compare = [&](DAddr addr, u64 size) {
        return VideoCommon::CompareWriteStates(world.states, addr, size, [&](u64 page_addr) {
            return VideoCommon::ClassifyBufferPage(world.Facts(page_addr));
        });
    };

    world.Register(1);
    {
        std::scoped_lock lock{world.mutex};
        t.UnmarkRegionAsCpuModified(clean_page, PAGE);
        t.MarkRegionAsCpuModified(quiet_page, PAGE);
        world.keeper.NoteChanged(quiet_page, PAGE);
        world.keeper.NoteChanged(unreg_page, PAGE);
    }
    REQUIRE(world.StateOf(clean_page) == WriteState::Clean);
    REQUIRE(world.StateOf(quiet_page) == WriteState::Quiet);
    REQUIRE(world.StateOf(unreg_page) == WriteState::Quiet);

    // Missing revocation when a pending download overlaps a Quiet or Clean page: CompareWriteStates catches it.
    world.pending_download[WriteStateWorld::Index(quiet_page)] = true;
    const auto quiet_wrong = compare(quiet_page, PAGE);
    CHECK(quiet_wrong.disagree == 1);
    CHECK(quiet_wrong.first_disagree == quiet_page);
    world.pending_download[WriteStateWorld::Index(clean_page)] = true;
    const auto both_wrong = compare(clean_page, 2 * PAGE);
    CHECK(both_wrong.disagree == 2);
    CHECK(both_wrong.first_disagree == clean_page);
    world.pending_download[WriteStateWorld::Index(clean_page)] = false;
    world.pending_download[WriteStateWorld::Index(quiet_page)] = false;

    // Proper revocation on QueueDownload keeps all three pages Ask across outermost release.
    {
        std::scoped_lock lock{world.mutex};
        world.AddPendingDownload(clean_page, 2 * PAGE);
        world.AddPendingDownload(unreg_page, PAGE);
    }
    REQUIRE(world.StateOf(clean_page) == WriteState::Ask);
    REQUIRE(world.StateOf(quiet_page) == WriteState::Ask);
    REQUIRE(world.StateOf(unreg_page) == WriteState::Ask);
    world.CheckStates();

    // Once downloads land and NoteChanged runs, the next release restores Clean/Quiet.
    {
        std::scoped_lock lock{world.mutex};
        world.ClearPendingDownload(clean_page, 2 * PAGE);
        world.ClearPendingDownload(unreg_page, PAGE);
    }
    REQUIRE(world.StateOf(clean_page) == WriteState::Clean);
    REQUIRE(world.StateOf(quiet_page) == WriteState::Quiet);
    REQUIRE(world.StateOf(unreg_page) == WriteState::Quiet);
    world.CheckCounts();
    world.CheckStates();
}

TEST_CASE("BW3: unpublished Claim is folded by ForEachUploadRange and FoldClaimsInRange even with cpu_hint false",
          "[video_core][buffer-write-states]") {
    WriteStateWorld world;
    auto& t = world.tracker;
    const DAddr page = c + 5 * PAGE;
    const DAddr neighbor = c + 6 * PAGE;
    const DAddr memo_page = c + 7 * PAGE;
    world.Register(0);
    world.OtherOwnerProtects(page);
    world.OtherOwnerProtects(neighbor);
    world.OtherOwnerProtects(memo_page);

    // Track the whole first manager and upload once so cpu_hint is lowered to false.
    {
        std::scoped_lock lock{world.mutex};
        t.UnmarkRegionAsCpuModified(c, HIGH_PAGE_SIZE);
        t.ForEachUploadRange(c, PAGE, [](u64, u64) {});
    }
    REQUIRE(world.StateOf(page) == WriteState::Clean);
    REQUIRE(world.StateOf(neighbor) == WriteState::Clean);
    REQUIRE(world.StateOf(memo_page) == WriteState::Clean);

    // Core claims `page` without calling PublishClaim: claimed_epoch does not move, and cpu_hint is still false.
    const u64 epoch_before = world.states.ClaimedEpoch();
    REQUIRE(world.CoreClaimsUnpublished(page));
    REQUIRE(world.StateOf(page) == WriteState::Claimed);
    REQUIRE(world.states.ClaimedEpoch() == epoch_before);

    std::vector<Range> uploaded;
    {
        std::scoped_lock lock{world.mutex};
        t.ForEachUploadRange(page, PAGE, [&](u64 addr, u64 size) {
            REQUIRE(world.StateOf(addr) == WriteState::Ask);
            uploaded.emplace_back(addr, size);
        });
    }
    REQUIRE(uploaded == std::vector<Range>{{page, PAGE}});
    REQUIRE(world.StateOf(page) == WriteState::Clean);
    REQUIRE(world.StateOf(neighbor) == WriteState::Clean); // untouched by range claim fold

    // SynchronizeMemoized path: FoldClaimsInRange folds an unpublished Claim and raises DirtyGenerationSum.
    {
        std::scoped_lock lock{world.mutex};
        u64 gen_before{};
        REQUIRE(t.DirtyGenerationSum(memo_page, PAGE, gen_before));
        REQUIRE(world.CoreClaimsUnpublished(memo_page));
        REQUIRE(world.StateOf(memo_page) == WriteState::Claimed);
        world.keeper.FoldPendingClaims();
        REQUIRE(world.StateOf(memo_page) == WriteState::Claimed); // epoch never moved
        REQUIRE(world.keeper.FoldClaimsInRange(memo_page, PAGE) == 1);
        REQUIRE(world.StateOf(memo_page) == WriteState::Ask);
        REQUIRE(world.StateOf(neighbor) == WriteState::Clean);
        u64 gen_after{};
        REQUIRE(t.DirtyGenerationSum(memo_page, PAGE, gen_after));
        CHECK(gen_after != gen_before);
        t.ForEachUploadRange(memo_page, PAGE, [](u64, u64) {});
    }
    REQUIRE(world.StateOf(memo_page) == WriteState::Clean);
    world.CheckCounts();
    world.CheckStates();
}

TEST_CASE("BW3: Claim racing MarkRegionAsGpuModified never masks GPU bit or classifies Quiet with pending download",
          "[video_core][buffer-write-states]") {
    for (const bool publish : {false, true}) {
        INFO("publish=" << publish);
        WriteStateWorld world;
        auto& t = world.tracker;
        const DAddr page = c + 5 * PAGE;
        world.Register(0);
        world.OtherOwnerProtects(page);
        {
            std::scoped_lock lock{world.mutex};
            t.UnmarkRegionAsCpuModified(page, PAGE);
        }
        REQUIRE(world.StateOf(page) == WriteState::Clean);

        {
            std::scoped_lock lock{world.mutex};
            // Initial SynchronizeBuffer sees a clean page and keeps it Clean.
            t.ForEachUploadRange(page, PAGE, [](u64, u64) { FAIL("clean page unexpectedly uploaded"); });
            REQUIRE(world.StateOf(page) == WriteState::Clean);

            // Race between upload and MarkWrittenBuffer: a guest core claims the page.
            const bool claimed = publish ? world.CoreClaims(page) : world.CoreClaimsUnpublished(page);
            REQUIRE(claimed);
            REQUIRE(world.StateOf(page) == WriteState::Claimed);

            // MarkWrittenBuffer gate: Revoke returns the folded count; caller uploads folded CPU bytes before GPU mark.
            const u64 folded = world.keeper.Revoke(page, PAGE);
            REQUIRE(folded == 1);
            std::vector<Range> uploaded;
            if (folded != 0) {
                t.ForEachUploadRange(page, PAGE, [&](u64 addr, u64 size) { uploaded.emplace_back(addr, size); });
            }
            REQUIRE(uploaded == std::vector<Range>{{page, PAGE}});

            // Mark GPU-modified and queue pending download.
            t.MarkRegionAsGpuModified(page, PAGE);
            world.AddPendingDownload(page, PAGE);

            // GPU bit must NOT be masked by Untracked, and ForEachDownloadRange must emit the page.
            REQUIRE(t.IsRegionGpuModified(page, PAGE));
            std::vector<Range> downloaded;
            t.ForEachDownloadRange(page, PAGE, true, [&](u64 addr, u64 size) { downloaded.emplace_back(addr, size); });
            REQUIRE(downloaded == std::vector<Range>{{page, PAGE}});
        }

        // Pending download still exists after ForEachDownloadRange cleared the raw GPU bit: page must remain Ask.
        REQUIRE(world.StateOf(page) == WriteState::Ask);

        // Even if CPU dirties the page while the download is still pending, it must NOT classify Quiet.
        {
            std::scoped_lock lock{world.mutex};
            t.MarkRegionAsCpuModified(page, PAGE);
            world.keeper.NoteChanged(page, PAGE);
        }
        REQUIRE(world.StateOf(page) == WriteState::Ask);

        // Once the download lands and NoteChanged runs, the page re-classifies cleanly.
        {
            std::scoped_lock lock{world.mutex};
            world.ClearPendingDownload(page, PAGE);
        }
        REQUIRE(world.StateOf(page) == WriteState::Quiet);
        {
            std::scoped_lock lock{world.mutex};
            t.ForEachUploadRange(page, PAGE, [](u64, u64) {});
        }
        REQUIRE(world.StateOf(page) == WriteState::Clean);
        world.CheckCounts();
        world.CheckStates();
    }
}

TEST_CASE("BW3: concurrent core Claim and GPU MarkWrittenBuffer/download race (TSan)",
          "[video_core][buffer-write-states][held-mirror-tsan]") {
    // Thread-safe fake rasterizer modelling DeviceMemoryManager's atomic page protection counts for TSan.
    constexpr u64 BasePage = c >> Core::DEVICE_PAGEBITS;
    constexpr u64 NumPages = 16;
    struct AtomicRasterizer {
        std::array<std::atomic<int>, NumPages> counts{};
        std::atomic<u64> negative_counts{0};

        void UpdatePagesCachedCount(DAddr addr, size_t size, s32 delta) {
            const u64 page_start = addr >> Core::DEVICE_PAGEBITS;
            const u64 page_end = (addr + size + Core::DEVICE_PAGESIZE - 1) >> Core::DEVICE_PAGEBITS;
            for (u64 page = page_start; page < page_end; ++page) {
                const u64 idx = page - BasePage;
                if (idx < NumPages) {
                    const int after = counts[idx].fetch_add(delta, std::memory_order_acq_rel) + delta;
                    if (after < 0) {
                        negative_counts.fetch_add(1, std::memory_order_relaxed);
                    }
                }
            }
        }
        void UpdatePagesCachedBatch(std::span<const std::pair<DAddr, size_t>> ranges, s32 delta) {
            for (const auto& [addr, size] : ranges) {
                UpdatePagesCachedCount(addr, size, delta);
            }
        }
    };

    using AtomicTracker = VideoCommon::MemoryTrackerBase<AtomicRasterizer>;

    struct RaceWorld {
        AtomicRasterizer rasterizer;
        AtomicTracker tracker{rasterizer};
        VideoCommon::BufferWriteStates states;
        VideoCommon::BufferWriteStateKeeper keeper{states, this, &ClassifyThunk, &FoldThunk};
        VideoCommon::BufferCacheMutex mutex;
        bool pending_download = false; // guarded by mutex
        std::atomic<u64> guest_sentinel{0};
        std::atomic<u64> fold_not_ask{0};

        RaceWorld() {
            tracker.SetWriteStateKeeper(&keeper);
            mutex.Attach(&keeper);
        }
        VideoCommon::BufferPageFacts Facts(DAddr page_addr) const {
            VideoCommon::BufferPageFacts facts{};
            facts.registered = true;
            facts.listed = false;
            facts.has_pending_download = pending_download;
            facts.keep_answered = true;
            facts.keep_may_hold = false;
            tracker.PageWordBits(page_addr, facts);
            return facts;
        }
        static WriteState ClassifyThunk(void* context, u64 page_addr) {
            const auto& w = *static_cast<const RaceWorld*>(context);
            return VideoCommon::ClassifyBufferPage(w.Facts(page_addr));
        }
        static void FoldThunk(void* context, u64 page_addr) {
            auto& w = *static_cast<RaceWorld*>(context);
            if (w.states.Get(page_addr >> 12) != WriteState::Ask) {
                w.fold_not_ask.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            VideoCommon::DropPageCountChanges drop;
            w.tracker.MarkRegionAsCpuModified(page_addr, PAGE);
        }
    };

    RaceWorld world;
    const DAddr page_addr = c + 5 * PAGE;
    const u64 page_idx = page_addr >> 12;
    // Second owner (+1) keeps the protection count non-negative across concurrent core -1 / upload +1 interleavings.
    world.rasterizer.UpdatePagesCachedCount(page_addr, PAGE, 1);
    {
        std::scoped_lock lock{world.mutex};
        world.tracker.UnmarkRegionAsCpuModified(page_addr, PAGE);
    }
    REQUIRE(world.states.Get(page_idx) == WriteState::Clean);

    std::atomic<bool> core_started{false};
    std::atomic<bool> stop{false};
    std::atomic<u64> written_seq{0};
    std::atomic<u64> claims_succeeded{0};

    std::thread core_thread{[&] {
        core_started.store(true, std::memory_order_release);
        while (!stop.load(std::memory_order_acquire)) {
            if (world.states.Claim(page_idx)) {
                world.rasterizer.UpdatePagesCachedCount(page_addr, PAGE, -1);
                const u64 seq = written_seq.fetch_add(1, std::memory_order_relaxed) + 1;
                world.guest_sentinel.store(seq, std::memory_order_seq_cst);
                // BW3 step 3: if the cache already folded/revoked before our store, re-notify under the lock.
                if (world.states.Get(page_idx) != WriteState::Claimed) {
                    std::scoped_lock lock{world.mutex};
                    world.tracker.MarkRegionAsCpuModified(page_addr, PAGE);
                    world.keeper.NoteChanged(page_addr, PAGE);
                } else {
                    world.states.PublishClaim(0, page_idx);
                }
                claims_succeeded.fetch_add(1, std::memory_order_relaxed);
            } else {
                std::this_thread::yield();
            }
        }
    }};

    while (!core_started.load(std::memory_order_acquire)) {
        std::this_thread::yield();
    }

    u64 masked_gpu_bits = 0;
    u64 disagreements = 0;
    u64 uploaded_sentinel = 0;
    const auto upload_page = [&] {
        world.tracker.ForEachUploadRange(page_addr, PAGE, [&](u64, u64) {
            uploaded_sentinel = world.guest_sentinel.load(std::memory_order_acquire);
        });
    };

    for (int iter = 0; iter < 300; ++iter) {
        if ((iter & 3) == 0) {
            std::this_thread::yield();
        }
        {
            std::scoped_lock lock{world.mutex};
            upload_page();
            // Open the window between upload and MarkWrittenBuffer so the core thread can Claim concurrently.
            if ((iter & 1) == 0) {
                std::this_thread::yield();
            }
            if (world.keeper.Revoke(page_addr, PAGE) != 0) {
                upload_page();
            }
            world.tracker.MarkRegionAsGpuModified(page_addr, PAGE);
            world.pending_download = true;
            if (!world.tracker.IsRegionGpuModified(page_addr, PAGE)) {
                ++masked_gpu_bits;
            }
            bool emitted = false;
            world.tracker.ForEachDownloadRange(page_addr, PAGE, true, [&](u64 addr, u64 size) {
                if (addr == page_addr && size == PAGE) {
                    emitted = true;
                }
            });
            if (!emitted) {
                ++masked_gpu_bits;
            }
        }
        if (world.states.Get(page_idx) != WriteState::Ask) {
            ++disagreements;
        }
        {
            std::scoped_lock lock{world.mutex};
            const auto cmp = VideoCommon::CompareWriteStates(world.states, page_addr, PAGE, [&](u64 addr) {
                return VideoCommon::ClassifyBufferPage(world.Facts(addr));
            });
            disagreements += cmp.disagree;
            world.pending_download = false;
            world.keeper.NoteChanged(page_addr, PAGE);
            upload_page();
        }
    }

    stop.store(true, std::memory_order_release);
    core_thread.join();

    {
        std::scoped_lock lock{world.mutex};
        upload_page();
        const auto cmp = VideoCommon::CompareWriteStates(world.states, page_addr, PAGE, [&](u64 addr) {
            return VideoCommon::ClassifyBufferPage(world.Facts(addr));
        });
        disagreements += cmp.disagree;
    }

    CHECK(masked_gpu_bits == 0);
    CHECK(disagreements == 0);
    CHECK(world.fold_not_ask.load(std::memory_order_relaxed) == 0);
    CHECK(world.rasterizer.negative_counts.load(std::memory_order_relaxed) == 0);
    CHECK(uploaded_sentinel == written_seq.load(std::memory_order_relaxed));
    CHECK(world.states.Get(page_idx) == WriteState::Clean);
    CHECK(world.rasterizer.counts[page_idx - BasePage].load(std::memory_order_acquire) == 2);
}

TEST_CASE("BW3 self: two-phase completion and same-list GPUBack/terrain-reset consumer boundaries",
          "[video_core][buffer-write-states][bw3-self]") {
    using State = VideoCommon::BufferWriteStates::State;
    VideoCommon::BufferWriteStates states;
    VideoCommon::PendingBufferNotices notices;
    VideoCommon::PendingBufferPhase2B phase2b;
    std::atomic<u64> fallback_published{0};
    VideoCommon::Bw3SelfCounters counters;
    VideoCommon::Bw3ConsumerState consumer;

    constexpr u64 kCleanPage = 0x10;
    constexpr u64 kRevokedPage = 0x11;
    constexpr u64 kQuietPage = 0x12;

    // Seed Clean on kCleanPage/kRevokedPage and Quiet on kQuietPage via Put.
    REQUIRE(states.Put(kCleanPage, State::Clean));
    REQUIRE(states.Put(kRevokedPage, State::Clean));
    REQUIRE(states.Put(kQuietPage, State::Quiet));
    REQUIRE(states.Get(kCleanPage) == State::Clean);
    REQUIRE(states.Get(kRevokedPage) == State::Clean);
    REQUIRE(states.Get(kQuietPage) == State::Quiet);

    // Service thread (core >= NUM_CPU_CORES) or GPU thread never defers.
    CHECK_FALSE(VideoCommon::Bw3TryDeferBeforeStore(
        true, &states, Core::Hardware::NUM_CPU_CORES, false, false, notices, kCleanPage << 12, 64, counters));
    CHECK_FALSE(VideoCommon::Bw3TryDeferBeforeStore(
        true, &states, 0, true, false, notices, kCleanPage << 12, 64, counters));

    // Guest core 0 defers Clean, Revoked-to-be, and Quiet before store without buffer_cache.mutex.
    REQUIRE(VideoCommon::Bw3TryDeferBeforeStore(
        true, &states, 0, false, false, notices, kCleanPage << 12, 64, counters));
    REQUIRE(VideoCommon::Bw3TryDeferBeforeStore(
        true, &states, 0, false, false, notices, (kRevokedPage << 12) + 128, 64, counters));
    REQUIRE(VideoCommon::Bw3TryDeferBeforeStore(
        true, &states, 0, false, false, notices, kQuietPage << 12, 64, counters));
    REQUIRE(notices.count == 3);

    // Simulate concurrent revocation of kRevokedPage during the guest RAM store while inside LandingWriteGate.
    u64 ram_clean = 0xAA55;
    u64 ram_revoked = 0xCAFEBABE;
    (void)states.RevokePages(kRevokedPage, kRevokedPage, [](u64, State) {});
    REQUIRE(states.Get(kRevokedPage) == State::Ask);

    // Phase 2A runs inside LandingWriteGate: claims kCleanPage, skips kQuietPage, collects fallback for kRevokedPage.
    bool gate_held = true;
    std::vector<VideoCommon::Bw3Range> dirty_collected;
    const bool had_fallback = VideoCommon::Bw3CompletePhase2A(
        &states, notices, phase2b,
        [&](std::size_t core, u64 sub_addr, u64 sub_size) {
            CHECK(gate_held);
            CHECK(core == 0);
            dirty_collected.push_back({sub_addr, sub_size});
        },
        fallback_published, counters);
    gate_held = false; // EndGuestWrite happens strictly AFTER Phase 2A

    REQUIRE(had_fallback);
    CHECK(fallback_published.load(std::memory_order_acquire) == 1);
    {
        const auto totals = VideoCommon::TakeBw3SelfCounters(counters);
        CHECK(totals.self_take == 1);
        CHECK(totals.self_skip == 1);
        CHECK(totals.phase2a_fallbacks == 1);
        CHECK(totals.locked_ask == 0);
    }
    REQUIRE(dirty_collected.size() == 1);
    CHECK(dirty_collected[0].address == (kRevokedPage << 12) + 128);
    CHECK(dirty_collected[0].size == 64);

    // Distinct producer cores use isolated CoreSlots (64-byte aligned) and TakeBw3SelfCounters aggregates + clears.
    constexpr u64 kAskPage = 0x13;
    constexpr u64 kCleanPage2 = 0x14;
    VideoCommon::PendingBufferNotices core1_notices;
    VideoCommon::PendingBufferNotices core2_notices;
    VideoCommon::PendingBufferPhase2B core2_phase2b;
    CHECK_FALSE(VideoCommon::Bw3TryDeferBeforeStore(
        true, &states, 1, false, false, core1_notices, kAskPage << 12, 64, counters));
    REQUIRE(states.Put(kCleanPage2, State::Clean));
    REQUIRE(VideoCommon::Bw3TryDeferBeforeStore(
        true, &states, 2, false, false, core2_notices, kCleanPage2 << 12, 64, counters));
    REQUIRE(VideoCommon::Bw3TryDeferBeforeStore(
        true, &states, 2, false, false, core2_notices, kQuietPage << 12, 64, counters));
    CHECK_FALSE(VideoCommon::Bw3CompletePhase2A(
        &states, core2_notices, core2_phase2b, [](std::size_t, u64, u64) {}, fallback_published, counters));
    {
        const auto totals = VideoCommon::TakeBw3SelfCounters(counters);
        CHECK(totals.locked_ask == 1);
        CHECK(totals.self_take == 1);
        CHECK(totals.self_skip == 1);
        CHECK(totals.phase2a_fallbacks == 0);
        const auto cleared = VideoCommon::TakeBw3SelfCounters(counters);
        CHECK(cleared.locked_ask == 0);
        CHECK(cleared.self_take == 0);
        CHECK(cleared.self_skip == 0);
    }

    // SessionBw3SelfActive toggles cleanly across BeginSessionBufferWriteStates(false|true) / End.
    VideoCommon::EndSessionBufferWriteStates();
    CHECK_FALSE(VideoCommon::SessionBw3SelfActive());
    (void)VideoCommon::BeginSessionBufferWriteStates(false);
    CHECK_FALSE(VideoCommon::SessionBw3SelfActive());
    (void)VideoCommon::BeginSessionBufferWriteStates(true);
    CHECK(VideoCommon::SessionBw3SelfActive());
    VideoCommon::EndSessionBufferWriteStates();
    CHECK_FALSE(VideoCommon::SessionBw3SelfActive());

    // Phase 2B uncaches kCleanPage outside the lock and runs metadata finalization once for kRevokedPage.
    std::vector<u64> uncached_pages;
    std::size_t metadata_batches = 0;
    VideoCommon::Bw3DrainPhase2B(
        phase2b,
        [&](u64 p) { uncached_pages.push_back(p); },
        [&](std::span<const VideoCommon::Bw3Range> fb) {
            ++metadata_batches;
            REQUIRE(fb.size() == 1);
            CHECK(fb[0].address == (kRevokedPage << 12) + 128);
        });
    CHECK(uncached_pages == std::vector<u64>{kCleanPage});
    CHECK(metadata_batches == 1);
    CHECK(ram_clean == 0xAA55);

    // Same-list consumer boundary:
    // 1) DrawIndirect lent to render drains on GPUBack (on_render=false) BEFORE LendDraw, and re-entry on R skips.
    u64 applied_revoked_value = 0;
    std::size_t gpuback_drains = 0;
    const auto run_flush = [&](bool on_render) {
        consumer.FlushPending(
            true, on_render, fallback_published, counters, [] {},
            [&] {
                CHECK_FALSE(on_render);
                ++gpuback_drains;
                applied_revoked_value = ram_revoked;
            });
    };
    // GPUBack entry of DrawIndirect before LendDraw:
    VideoCommon::Bw3EnterReenteringConsumer(false, [&] { run_flush(false); });
    CHECK(gpuback_drains == 1);
    CHECK(applied_revoked_value == 0xCAFEBABE);
    // Re-entry of DrawIndirect inside LendDraw on Thread R: zero calls, zero violations.
    VideoCommon::Bw3EnterReenteringConsumer(true, [&] { run_flush(true); });
    CHECK(gpuback_drains == 1);
    CHECK(counters.render_thread_flush_violations.load() == 0);

    // 2) Subsequent DispatchCompute / Draw with no new fallback does 0 Gather / 0 drains.
    run_flush(false);
    CHECK(gpuback_drains == 1);

    // 3) Bananza terrain-reset inline upload on Thread R inside a lent Draw (10.243):
    // Publish a second fallback after list start; Draw entry on GPUBack drains before LendDraw, then terrain reset
    // calls AccelerateInlineToMemory on Thread R without triggering FlushPending or render_thread_flush_violations.
    ram_revoked = 0xDEADBEEF;
    fallback_published.fetch_add(1, std::memory_order_release);
    run_flush(false); // Draw entry on GPUBack before LendDraw
    CHECK(gpuback_drains == 2);
    CHECK(applied_revoked_value == 0xDEADBEEF);
    VideoCommon::Bw3EnterReenteringConsumer(true, [&] { run_flush(true); }); // terrain-reset inline upload on Thread R
    CHECK(gpuback_drains == 2);
    CHECK(counters.render_thread_flush_violations.load() == 0);

    // 4) Normal AccelerateInlineToMemory on GPUBack detects a newly published fallback and drains on GPUBack.
    ram_revoked = 0x12345678;
    fallback_published.fetch_add(1, std::memory_order_release);
    VideoCommon::Bw3EnterReenteringConsumer(false, [&] { run_flush(false); });
    CHECK(gpuback_drains == 3);
    CHECK(applied_revoked_value == 0x12345678);

    // 5) Fallback published before next list's initial InvalidateGPUCache advances applied_epoch without extra drain.
    fallback_published.fetch_add(1, std::memory_order_release);
    consumer.NoteFallbacksApplied(fallback_published.load(std::memory_order_acquire), false);
    run_flush(false);
    CHECK(gpuback_drains == 3);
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

TEST_CASE("HeldWriteMirror: CompleteHeldAnswers gate_used fast path tracks ListPages and Clear",
          "[held-write-mirror]") {
    static_assert(alignof(Core::GPUDirtyMemoryManager) >= 64);

    auto mirror = std::make_unique<VideoCommon::HeldWriteMirror>();
    constexpr u64 kPage = 4096;
    constexpr DAddr kPageA = 0x100000;
    constexpr DAddr kPageB = 0x101000;

    mirror->Registered(kPageA, 2 * kPage);
    mirror->NoteGpuModified(static_cast<std::size_t>((kPageA >> 12) / 64),
                            (u64{1} << ((kPageA >> 12) % 64)) | (u64{1} << ((kPageB >> 12) % 64)));

    // No list pages yet: gate_used=true takes the lock-free has_any_listed=false fast path.
    REQUIRE(mirror->AnswerHeld(kPageA, 4));
    CHECK_FALSE(VideoCommon::HeldWriteMirror::CompleteHeldAnswers(/*gate_used=*/true));

    // Pending held answer recorded before ListPages() must observe listed=true after ListPages + gate drain.
    REQUIRE(mirror->AnswerHeld(kPageA, 4));
    mirror->ListPages(kPageA, kPage);
    Core::SessionLandingWriteGate().DrainInFlightGuestWrites();
    CHECK(VideoCommon::HeldWriteMirror::CompleteHeldAnswers(/*gate_used=*/true));

    // A non-listed page still returns false with has_any_listed=true.
    REQUIRE(mirror->AnswerHeld(kPageB, 4));
    CHECK_FALSE(VideoCommon::HeldWriteMirror::CompleteHeldAnswers(/*gate_used=*/true));

    // Clear() resets has_any_listed so a fresh session returns to the fast path.
    mirror->Clear();
    mirror->Registered(kPageA, kPage);
    mirror->NoteGpuModified(static_cast<std::size_t>((kPageA >> 12) / 64), u64{1} << ((kPageA >> 12) % 64));
    REQUIRE(mirror->AnswerHeld(kPageA, 4));
    CHECK_FALSE(VideoCommon::HeldWriteMirror::CompleteHeldAnswers(/*gate_used=*/true));
}

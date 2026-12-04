// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// BC3-B7 (docs/draw-path-plan.md 32.104): the notice of a guest write behind the CPU dirty bits (the download of a texture cache
// buffer at a fence, the remap_const store of the DMA engine), against a model of the GPU memory's mapping.

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/buffer_cache/guest_write_notice.h"
#include "video_core/buffer_cache/verify_uniform_write_log.h"

namespace {
struct ModelMemory {
    std::vector<std::pair<GPUVAddr, std::size_t>> segments; ///< what GetSubmappedRange answers for the range asked
    GPUVAddr asked_address{};
    u64 asked_size{};
    std::vector<std::pair<GPUVAddr, std::size_t>> GetSubmappedRange(GPUVAddr address, u64 size) {
        asked_address = address;
        asked_size = size;
        return segments;
    }
    /// The GPU address minus 0x1000'0000 is the device one, but the page at 0x2000'0000 is not backed by any.
    std::optional<DAddr> GpuToCpuAddress(GPUVAddr address) const {
        if (address >= 0x2000'0000 && address < 0x2000'1000) {
            return std::nullopt;
        }
        return address - 0x1000'0000;
    }
};
using Notes = std::vector<std::pair<DAddr, u64>>;
} // namespace

TEST_CASE("guest write notice: each mapped segment is told with its device address and its own extent", "[guest-write-notice]") {
    ModelMemory memory;
    memory.segments = {{0x1000'0100, 0x40}, {0x1000'3000, 0x1000}, {0x1000'8000, 3}};
    Notes notes;
    VideoCommon::NoteMappedGuestWrite(memory, 0x1000'0100, 0x40 + 0x1000 + 3, [&](DAddr address, u64 size) {
        notes.emplace_back(address, size);
    });
    CHECK(memory.asked_address == 0x1000'0100); // the range asked is the range written
    CHECK(memory.asked_size == 0x40 + 0x1000 + 3);
    CHECK(notes == Notes{{0x100, 0x40}, {0x3000, 0x1000}, {0x8000, 3}});
}

TEST_CASE("guest write notice: a segment with no device address is not told, the others are", "[guest-write-notice]") {
    ModelMemory memory;
    memory.segments = {{0x2000'0000, 0x100}, {0x1000'5000, 2}, {0x2000'0800, 8}};
    Notes notes;
    VideoCommon::NoteMappedGuestWrite(memory, 0x2000'0000, 0x900, [&](DAddr address, u64 size) {
        notes.emplace_back(address, size);
    });
    CHECK(notes == Notes{{0x5000, 2}});
    ModelMemory none;
    VideoCommon::NoteMappedGuestWrite(none, 0x1000'0000, 16, [&](DAddr, u64) { FAIL("nothing mapped, nothing told"); });
}

TEST_CASE("approximate texture writes cannot prove a concurrent uniform write", "[guest-write-notice]") {
    using Mismatch = VideoCommon::VerifyUniformWriteLog::Mismatch;
    VideoCommon::VerifyUniformWriteLog log;
    constexpr DAddr row = 0x1000;
    constexpr DAddr padding = row + 0x30;
    const u64 drain = log.DrainStage([] {});
    log.PublishWrite(row, row + 0x20, [] { return false; });
    const u64 exact = *log.Read([] {});
    CHECK(log.Classify(drain, exact, row, row + 4) == Mismatch::ConcurrentExternalWrite);
    CHECK(log.Classify(drain, exact, padding, padding + 4) == Mismatch::MissedInvalidation);

    const u64 next_drain = log.DrainStage([] {});
    log.PublishWrite(row, row + 0x80, [] { return false; }, /*approximate=*/true);
    const u64 approximate = *log.Read([] {});
    CHECK(log.Classify(next_drain, approximate, padding, padding + 4) == Mismatch::GlobalEpoch);
    CHECK(log.Classify(next_drain, approximate, row, row + 4) == Mismatch::GlobalEpoch);
    CHECK(log.Classify(next_drain, approximate, row + 0x80, row + 0x84) == Mismatch::MissedInvalidation);
}

TEST_CASE("guest write notice: overlapping query semi-flush, quiet invalidation and inline uploads invalidate a retained "
          "uniform on the same tick",
          "[guest-write-notice]") {
    using Mismatch = VideoCommon::VerifyUniformWriteLog::Mismatch;
    struct RetainedUniformModel {
        struct Slot {
            DAddr addr{};
            u32 size{};
            u64 tick{};
            bool valid{};
        };
        Slot kept{};
        u64 current_tick{1};
        std::vector<std::pair<DAddr, u64>> pending_quiet;
        VideoCommon::VerifyUniformWriteLog verify_log;

        void Bind(DAddr addr, u32 size) {
            kept = Slot{addr, size, current_tick, true};
        }
        void DrainBeforeSecondBind() {
            (void)verify_log.DrainStage([&] {
                for (const auto& [w_addr, w_size] : pending_quiet) {
                    if (kept.valid && kept.addr < w_addr + w_size && w_addr < kept.addr + kept.size) {
                        kept.valid = false;
                    }
                }
                pending_quiet.clear();
            });
        }
        bool CanReuse(DAddr addr, u32 size) {
            DrainBeforeSecondBind();
            return kept.valid && kept.tick == current_tick && kept.addr == addr && kept.size == size;
        }
        void NoteQuiet(DAddr addr, u64 size) {
            if (size != 0) {
                pending_quiet.emplace_back(addr, size);
            }
        }
        void NoteExternal(DAddr addr, u64 size) {
            if (size == 0) {
                return;
            }
            verify_log.PublishWrite(addr, addr + size, [&] {
                pending_quiet.emplace_back(addr, size);
                return false;
            });
        }
    };

    SECTION("SemiFlushQueryDirty 4-byte and 8-byte external writes invalidate retained uniform and record verify scope") {
        for (const u64 write_size : {u64{4}, u64{8}}) {
            RetainedUniformModel model;
            model.Bind(0x2000, 0x100);
            const u64 before = model.verify_log.DrainStage([] {});
            {
                const VideoCommon::VerifyUniformWriteLog::WriteScope scope{&model.verify_log};
                CHECK_FALSE(model.verify_log.Read([] {}).has_value());
                model.NoteExternal(0x2040, write_size);
            }
            const u64 after = *model.verify_log.Read([] {});
            CHECK(model.verify_log.Classify(before, after, 0x2040, 0x2040 + write_size) ==
                  Mismatch::ConcurrentExternalWrite);
            CHECK_FALSE(model.CanReuse(0x2000, 0x100));
        }
    }

    SECTION("InnerInvalidation quiet batch invalidates overlapping retained uniform on the same tick") {
        RetainedUniformModel model;
        model.Bind(0x3000, 0x100);
        const std::vector<std::pair<DAddr, std::size_t>> sequences{{0x1000, 0x40}, {0x3080, 0x10}};
        for (const auto& [addr, size] : sequences) {
            model.NoteQuiet(addr, size);
        }
        CHECK_FALSE(model.CanReuse(0x3000, 0x100));
    }

    SECTION("AccelerateInlineToMemory across a GPU page boundary invalidates the uniform on the second segment") {
        ModelMemory memory;
        // GPU [0x1000'0fe0, +0x40) splits into device [0xfe0, +0x20) and non-contiguous [0x5000, +0x20).
        memory.segments = {{0x1000'0fe0, 0x20}, {0x1000'5000, 0x20}};
        RetainedUniformModel model;
        model.Bind(0x5000, 0x100);
        VideoCommon::NoteMappedGuestWrite(memory, 0x1000'0fe0, 0x40,
                                          [&](DAddr addr, u64 size) { model.NoteQuiet(addr, size); });
        CHECK_FALSE(model.CanReuse(0x5000, 0x100));
    }
}

namespace {
struct UnboundWordMemory {
    static constexpr u64 kPageBits = VideoCommon::RenderPages::kPageBits;
    static constexpr u64 kPageSize = u64{1} << kPageBits;
    static constexpr u64 kPageMask = kPageSize - 1;

    std::vector<std::pair<u64, DAddr>> pages; ///< (gpu_page_index, device_page_base)
    VideoCommon::MapGeneration map_generation;

    void MapPage(GPUVAddr gpu_page_base, DAddr dev_page_base) {
        const u64 page = gpu_page_base >> kPageBits;
        for (auto& [mapped_page, mapped_dev] : pages) {
            if (mapped_page == page) {
                mapped_dev = dev_page_base;
                return;
            }
        }
        pages.emplace_back(page, dev_page_base);
    }

    std::optional<DAddr> FindPageBase(u64 page) const {
        for (const auto& [mapped_page, mapped_dev] : pages) {
            if (mapped_page == page) {
                return mapped_dev;
            }
        }
        return std::nullopt;
    }

    /// Exact 1-arg lookup: preserves the in-page offset.
    std::optional<DAddr> GpuToCpuAddress(GPUVAddr addr) const {
        const auto base = FindPageBase(addr >> kPageBits);
        if (!base) {
            return std::nullopt;
        }
        return *base + (addr & kPageMask);
    }

    /// Mirrors real Tegra::MemoryManager::GpuToCpuAddress(addr, size) (memory_manager.cpp:377), which returns
    /// the first mapped page base without the in-page offset.
    std::optional<DAddr> GpuToCpuAddress(GPUVAddr addr, std::size_t size) const {
        u64 page_index = addr >> kPageBits;
        const u64 page_last = (addr + size + kPageSize - 1) >> kPageBits;
        while (page_index < page_last) {
            if (const auto page_addr = GpuToCpuAddress(page_index << kPageBits)) {
                return page_addr;
            }
            ++page_index;
        }
        return std::nullopt;
    }

    u64 CommandMapGeneration() const {
        return map_generation.Read();
    }

    std::size_t DeviceContiguousSize(GPUVAddr gpu_addr, std::size_t max_size) const {
        if (max_size == 0) {
            return 0;
        }
        const auto first_dev = GpuToCpuAddress(gpu_addr);
        if (!first_dev) {
            return 0;
        }
        std::size_t total =
            std::min<std::size_t>(max_size, static_cast<std::size_t>(kPageSize - (gpu_addr & kPageMask)));
        DAddr expected_dev = *first_dev + total;
        GPUVAddr cursor = gpu_addr + total;
        while (total < max_size) {
            const auto next_dev = GpuToCpuAddress(cursor);
            if (!next_dev || *next_dev != expected_dev) {
                break;
            }
            const std::size_t step = std::min<std::size_t>(max_size - total, static_cast<std::size_t>(kPageSize));
            total += step;
            expected_dev += step;
            cursor += step;
        }
        return total;
    }
};
} // namespace

TEST_CASE("guest write notice: unbound word write publishes exact device offset and guards remap and page boundary",
          "[guest-write-notice]") {

    SECTION("non-page-aligned word publishes exact device address to uniform notice and acquire publish") {
        UnboundWordMemory memory;
        memory.MapPage(0x1000, 0x10000);
        // Confirm the model reproduces the real 1-arg vs 2-arg divergence from memory_manager.cpp:377.
        REQUIRE(memory.GpuToCpuAddress(0x1180) == DAddr{0x10180});
        REQUIRE(memory.GpuToCpuAddress(0x1180, sizeof(u32)) == DAddr{0x10000});

        bool stored = false;
        u32 value = 0;
        Notes uniform_notices;
        std::vector<std::pair<DAddr, u32>> acquire_published;
        int fallbacks = 0;

        VideoCommon::NoteUnboundWordWriteChecked(
            memory, 0x1180, sizeof(u32),
            [&] {
                stored = true;
                value = 41 + 1;
            },
            [&](DAddr device) {
                uniform_notices.emplace_back(device, sizeof(u32));
                acquire_published.emplace_back(device, value);
            },
            [&] { ++fallbacks; });

        CHECK(stored);
        CHECK(uniform_notices == Notes{{0x10180, sizeof(u32)}});
        CHECK(acquire_published == std::vector<std::pair<DAddr, u32>>{{0x10180, 42}});
        CHECK(fallbacks == 0);
    }

    SECTION("mapping generation change during store or in-progress remap falls back") {
        {
            UnboundWordMemory memory;
            memory.MapPage(0x1000, 0x10000);
            bool stored = false;
            std::vector<DAddr> published;
            int fallbacks = 0;

            VideoCommon::NoteUnboundWordWriteChecked(
                memory, 0x1180, sizeof(u32),
                [&] {
                    stored = true;
                    const auto remap = memory.map_generation.Change(); // remap completed during store
                },
                [&](DAddr device) { published.push_back(device); },
                [&] { ++fallbacks; });

            CHECK(stored);
            CHECK(published.empty());
            CHECK(fallbacks == 1);
        }
        {
            UnboundWordMemory memory;
            memory.MapPage(0x1000, 0x10000);
            const auto in_progress = memory.map_generation.Change(); // remap already in progress (unstable generation)
            REQUIRE_FALSE(VideoCommon::MapGeneration::Stable(memory.CommandMapGeneration()));
            bool stored = false;
            std::vector<DAddr> published;
            int fallbacks = 0;

            VideoCommon::NoteUnboundWordWriteChecked(
                memory, 0x1180, sizeof(u32),
                [&] { stored = true; },
                [&](DAddr device) { published.push_back(device); },
                [&] { ++fallbacks; });

            CHECK(stored);
            CHECK(published.empty());
            CHECK(fallbacks == 1);
        }
    }

    SECTION("unaligned word crossing a 4 KiB page boundary publishes only when device pages are contiguous") {
        {
            UnboundWordMemory memory;
            memory.MapPage(0x1000, 0x10000);
            memory.MapPage(0x2000, 0x30000); // discontinuous second page
            REQUIRE(memory.DeviceContiguousSize(0x1ffe, sizeof(u32)) == 2);

            bool stored = false;
            std::vector<DAddr> published;
            int fallbacks = 0;

            VideoCommon::NoteUnboundWordWriteChecked(
                memory, 0x1ffe, sizeof(u32),
                [&] { stored = true; },
                [&](DAddr device) { published.push_back(device); },
                [&] { ++fallbacks; });

            CHECK(stored);
            CHECK(published.empty());
            CHECK(fallbacks == 1);
        }
        {
            UnboundWordMemory memory;
            memory.MapPage(0x1000, 0x10000);
            memory.MapPage(0x2000, 0x11000); // contiguous second page
            REQUIRE(memory.DeviceContiguousSize(0x1ffe, sizeof(u32)) == sizeof(u32));

            bool stored = false;
            std::vector<DAddr> published;
            int fallbacks = 0;

            VideoCommon::NoteUnboundWordWriteChecked(
                memory, 0x1ffe, sizeof(u32),
                [&] { stored = true; },
                [&](DAddr device) { published.push_back(device); },
                [&] { ++fallbacks; });

            CHECK(stored);
            CHECK(published == std::vector<DAddr>{0x10ffe});
            CHECK(fallbacks == 0);
        }
    }

    SECTION("unmapped address falls back without publishing") {
        UnboundWordMemory memory;
        bool stored = false;
        std::vector<DAddr> published;
        int fallbacks = 0;

        VideoCommon::NoteUnboundWordWriteChecked(
            memory, 0x1180, sizeof(u32),
            [&] { stored = true; },
            [&](DAddr device) { published.push_back(device); },
            [&] { ++fallbacks; });

        CHECK(stored);
        CHECK(published.empty());
        CHECK(fallbacks == 1);
    }
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// BC3-B7 (docs/draw-path-plan.md 32.104): the notice of a guest write behind the CPU dirty bits (the download of a texture cache
// buffer at a fence, the remap_const store of the DMA engine), against a model of the GPU memory's mapping.

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <cstring>

#include "video_core/buffer_cache/guest_write_notice.h"
#include "video_core/buffer_cache/uniform_pool_state.h"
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

namespace {
struct InlineMappedMemory {
    static constexpr u64 kPageBits = VideoCommon::RenderPages::kPageBits;
    static constexpr u64 kPageSize = u64{1} << kPageBits;
    static constexpr u64 kPageMask = kPageSize - 1;

    std::map<u64, DAddr> pages; ///< gpu_page_index -> device_page_base
    u64 map_generation{1};      ///< odd = stable, even = remap in progress (MapGeneration protocol)
    mutable std::size_t contiguous_calls{0};
    mutable std::size_t submapped_calls{0};
    mutable std::size_t translate_calls{0};

    u64 CommandMapGeneration() const {
        return map_generation;
    }

    void BeginRemap() {
        ++map_generation;
    }

    void EndRemap() {
        ++map_generation;
    }

    void MapPage(GPUVAddr gpu_page_base, DAddr dev_page_base) {
        pages[gpu_page_base >> kPageBits] = dev_page_base;
    }

    void RemapPage(GPUVAddr gpu_page_base, DAddr dev_page_base) {
        BeginRemap();
        pages[gpu_page_base >> kPageBits] = dev_page_base;
        EndRemap();
    }

    void UnmapPage(GPUVAddr gpu_page_base) {
        BeginRemap();
        pages.erase(gpu_page_base >> kPageBits);
        EndRemap();
    }

    std::optional<DAddr> GpuToCpuAddress(GPUVAddr addr) const {
        ++translate_calls;
        const auto it = pages.find(addr >> kPageBits);
        if (it == pages.end()) {
            return std::nullopt;
        }
        return it->second + (addr & kPageMask);
    }

    std::size_t DeviceContiguousSize(GPUVAddr gpu_addr, std::size_t max_size) const {
        ++contiguous_calls;
        if (max_size == 0) {
            return 0;
        }
        const auto first_dev = GpuToCpuAddress(gpu_addr);
        if (!first_dev) {
            return 0;
        }
        std::size_t total =
            (std::min<std::size_t>)(max_size, static_cast<std::size_t>(kPageSize - (gpu_addr & kPageMask)));
        DAddr expected_dev = *first_dev + total;
        GPUVAddr cursor = gpu_addr + total;
        while (total < max_size) {
            const auto next_dev = GpuToCpuAddress(cursor);
            if (!next_dev || *next_dev != expected_dev) {
                break;
            }
            const std::size_t step = (std::min<std::size_t>)(max_size - total, static_cast<std::size_t>(kPageSize));
            total += step;
            expected_dev += step;
            cursor += step;
        }
        return total;
    }

    std::vector<std::pair<GPUVAddr, std::size_t>> GetSubmappedRange(GPUVAddr gpu_addr, std::size_t size) const {
        ++submapped_calls;
        std::vector<std::pair<GPUVAddr, std::size_t>> result;
        std::optional<std::pair<GPUVAddr, std::size_t>> current;
        std::optional<DAddr> expected_dev;
        GPUVAddr cursor = gpu_addr;
        std::size_t remaining = size;
        while (remaining > 0) {
            const std::size_t step =
                (std::min<std::size_t>)(remaining, static_cast<std::size_t>(kPageSize - (cursor & kPageMask)));
            const auto dev = GpuToCpuAddress(cursor);
            if (!dev) {
                if (current) {
                    result.push_back(*current);
                    current.reset();
                }
                expected_dev.reset();
            } else {
                if (current && expected_dev && *expected_dev == *dev) {
                    current->second += step;
                } else {
                    if (current) {
                        result.push_back(*current);
                    }
                    current = {cursor, step};
                }
                expected_dev = *dev + step;
            }
            cursor += step;
            remaining -= step;
        }
        if (current) {
            result.push_back(*current);
        }
        return result;
    }
};

struct InlineUploadTargetModel {
    static constexpr u64 kPageBits = VideoCommon::RenderPages::kPageBits;
    static constexpr u64 kPageSize = u64{1} << kPageBits;

    struct BufferNotice {
        DAddr device{};
        std::vector<u8> bytes;
        bool operator==(const BufferNotice&) const = default;
    };

    std::map<DAddr, u8> ram;
    std::set<u64> quiet_pages;
    std::vector<std::pair<DAddr, std::size_t>> ram_writes;
    std::vector<BufferNotice> buffer_notices;
    std::vector<std::pair<DAddr, std::size_t>> query_notices;
    std::vector<std::pair<DAddr, std::size_t>> texture_notices;
    std::vector<std::pair<DAddr, std::size_t>> shader_notices;
    std::vector<std::pair<DAddr, std::size_t>> quiet_uniform_notices;
    bool fast_path_taken{false};

    void Prefill(DAddr base, std::size_t size, u8 value) {
        for (std::size_t i = 0; i < size; ++i) {
            ram[base + i] = value;
        }
    }

    void MarkQuietPage(DAddr dev_page_base) {
        quiet_pages.insert(dev_page_base >> kPageBits);
    }

    bool AllQuiet(DAddr addr, std::size_t size) const {
        if (size == 0) {
            return true;
        }
        const u64 first_page = addr >> kPageBits;
        const u64 last_page = (addr + size - 1) >> kPageBits;
        for (u64 page = first_page; page <= last_page; ++page) {
            if (!quiet_pages.contains(page)) {
                return false;
            }
        }
        return true;
    }

    void WriteRam(DAddr device, std::span<const u8> bytes) {
        ram_writes.emplace_back(device, bytes.size());
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            ram[device + i] = bytes[i];
        }
    }

    std::vector<u8> ReadRam(DAddr base, std::size_t size) const {
        std::vector<u8> out(size, 0);
        for (std::size_t i = 0; i < size; ++i) {
            if (const auto it = ram.find(base + i); it != ram.end()) {
                out[i] = it->second;
            }
        }
        return out;
    }

    static bool Overlaps(DAddr a_base, std::size_t a_size, DAddr b_base, std::size_t b_size) {
        return a_size != 0 && b_size != 0 && a_base < b_base + b_size && b_base < a_base + a_size;
    }

    bool AnyNoticeOverlaps(DAddr base, std::size_t size) const {
        for (const auto& [addr, len] : ram_writes) {
            if (Overlaps(addr, len, base, size)) {
                return true;
            }
        }
        for (const auto& notice : buffer_notices) {
            if (Overlaps(notice.device, notice.bytes.size(), base, size)) {
                return true;
            }
        }
        for (const auto& [addr, len] : query_notices) {
            if (Overlaps(addr, len, base, size)) {
                return true;
            }
        }
        for (const auto& [addr, len] : texture_notices) {
            if (Overlaps(addr, len, base, size)) {
                return true;
            }
        }
        for (const auto& [addr, len] : shader_notices) {
            if (Overlaps(addr, len, base, size)) {
                return true;
            }
        }
        for (const auto& [addr, len] : quiet_uniform_notices) {
            if (Overlaps(addr, len, base, size)) {
                return true;
            }
        }
        return false;
    }

    /// Mirrors RasterizerVulkan::AccelerateInlineToMemory's quiet fast path + per-segment slow path.
    template <typename Guard = decltype([] {}), typename OnSegmentWait = decltype([](GPUVAddr, DAddr) {})>
    void RunInlineUpload(InlineMappedMemory& memory, GPUVAddr gpu_address, std::span<const u8> data,
                         Guard&& guard = {}, OnSegmentWait&& on_segment_wait = {}) {
        if (data.empty()) {
            return;
        }
        if (VideoCommon::TryQuietInlineWrite(
                memory, gpu_address, data.size(),
                [&](DAddr inline_device) { return AllQuiet(inline_device, data.size()); }, guard,
                [&](DAddr inline_device) {
                    fast_path_taken = true;
                    WriteRam(inline_device, data);
                    quiet_uniform_notices.emplace_back(inline_device, data.size());
                })) {
            return;
        }
        VideoCommon::ForEachInlineMappedSegment(
            memory, gpu_address, data,
            [&](GPUVAddr seg_gpu, DAddr seg_device, std::span<const u8> seg_bytes) {
                WriteRam(seg_device, seg_bytes);
                if (AllQuiet(seg_device, seg_bytes.size())) {
                    quiet_uniform_notices.emplace_back(seg_device, seg_bytes.size());
                    return;
                }
                // Simulate BufferCache::InlineMemory waiting on a GPU fence for this segment.
                on_segment_wait(seg_gpu, seg_device);
                buffer_notices.push_back(
                    BufferNotice{seg_device, std::vector<u8>(seg_bytes.begin(), seg_bytes.end())});
                query_notices.emplace_back(seg_device, seg_bytes.size());
                texture_notices.emplace_back(seg_device, seg_bytes.size());
                shader_notices.emplace_back(seg_device, seg_bytes.size());
            });
    }
};

std::vector<u8> MakePattern(std::size_t size) {
    std::vector<u8> out(size);
    for (std::size_t i = 0; i < size; ++i) {
        out[i] = static_cast<u8>(((i * 37U) + ((i >> 8) * 13U) + 7U) & 0xFFU);
    }
    return out;
}

std::string InlineSourceOf(const char* override_name, const char* relative) {
    std::string path = __FILE__;
    if (const char* override_path = std::getenv(override_name)) {
        path = override_path;
    } else {
        std::replace(path.begin(), path.end(), '\\', '/');
        const auto cut = path.rfind("src/tests/video_core/");
        REQUIRE(cut != std::string::npos);
        path = path.substr(0, cut) + relative;
    }
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file.good());
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

std::string InlineBetween(const std::string& source, std::string_view head, std::string_view tail) {
    const std::size_t from = source.find(head);
    REQUIRE(from != std::string::npos);
    const std::size_t to = source.find(tail, from + head.size());
    REQUIRE(to != std::string::npos);
    return source.substr(from, to - from);
}
} // namespace

TEST_CASE("guest write notice: contiguous single-page and multi-page inline uploads use one segment fast path",
          "[guest-write-notice]") {
    constexpr u64 kPage = InlineMappedMemory::kPageSize;

    SECTION("empty range returns nullopt and invokes apply zero times") {
        InlineMappedMemory memory;
        memory.MapPage(0x1000'0000, 0x0010'0000);
        CHECK_FALSE(VideoCommon::TryContiguousInlineDeviceRange(memory, 0x1000'0000, 0).has_value());
        int calls = 0;
        VideoCommon::ForEachInlineMappedSegment(memory, 0x1000'0000, std::span<const u8>{},
                                                [&](GPUVAddr, DAddr, std::span<const u8>) { ++calls; });
        CHECK(calls == 0);
        CHECK(memory.submapped_calls == 0);
    }

    SECTION("single-page upload succeeds without walking DeviceContiguousSize or GetSubmappedRange") {
        InlineMappedMemory memory;
        memory.MapPage(0x1000'0000, 0x0010'0000);
        const auto bytes = MakePattern(0x200);

        const auto dev = VideoCommon::TryContiguousInlineDeviceRange(memory, 0x1000'0100, bytes.size());
        REQUIRE(dev.has_value());
        CHECK(*dev == DAddr{0x0010'0100});
        CHECK(memory.contiguous_calls == 0);

        // Exact end-of-page fit also stays on the single-page fast check.
        const auto exact_end = VideoCommon::TryContiguousInlineDeviceRange(memory, 0x1000'0E00, 0x200);
        REQUIRE(exact_end.has_value());
        CHECK(*exact_end == DAddr{0x0010'0E00});
        CHECK(memory.contiguous_calls == 0);

        std::vector<std::pair<GPUVAddr, DAddr>> calls;
        std::vector<u8> seen_bytes;
        VideoCommon::ForEachInlineMappedSegment(
            memory, 0x1000'0100, bytes, [&](GPUVAddr seg_gpu, DAddr seg_dev, std::span<const u8> seg_bytes) {
                calls.emplace_back(seg_gpu, seg_dev);
                seen_bytes.assign(seg_bytes.begin(), seg_bytes.end());
            });
        CHECK(calls == std::vector<std::pair<GPUVAddr, DAddr>>{{0x1000'0100, 0x0010'0100}});
        CHECK(seen_bytes == bytes);
        CHECK(memory.submapped_calls == 0);
    }

    SECTION("contiguous multi-page upload proves contiguity and invokes apply once with all bytes") {
        InlineMappedMemory memory;
        memory.MapPage(0x1000'0000, 0x0010'0000);
        memory.MapPage(0x1000'0000 + kPage, 0x0010'0000 + kPage);
        memory.MapPage(0x1000'0000 + 2 * kPage, 0x0010'0000 + 2 * kPage);
        const auto bytes = MakePattern(0x1800);

        const auto dev = VideoCommon::TryContiguousInlineDeviceRange(memory, 0x1000'0C00, bytes.size());
        REQUIRE(dev.has_value());
        CHECK(*dev == DAddr{0x0010'0C00});
        CHECK(memory.contiguous_calls == 1);

        std::vector<std::pair<GPUVAddr, DAddr>> calls;
        std::vector<u8> seen_bytes;
        VideoCommon::ForEachInlineMappedSegment(
            memory, 0x1000'0C00, bytes, [&](GPUVAddr seg_gpu, DAddr seg_dev, std::span<const u8> seg_bytes) {
                calls.emplace_back(seg_gpu, seg_dev);
                seen_bytes.assign(seg_bytes.begin(), seg_bytes.end());
            });
        CHECK(calls == std::vector<std::pair<GPUVAddr, DAddr>>{{0x1000'0C00, 0x0010'0C00}});
        CHECK(seen_bytes == bytes);
        CHECK(memory.submapped_calls == 0);
    }
}

TEST_CASE("guest write notice: discontinuous 2-page inline upload blocks AllQuiet shortcut and spares adjacent buffer",
          "[guest-write-notice]") {
    constexpr u64 kPage = InlineMappedMemory::kPageSize;
    constexpr GPUVAddr kG1 = 0x1000'0000;
    constexpr GPUVAddr kG2 = kG1 + kPage;
    constexpr DAddr kD1 = 0x0010'0000;
    constexpr DAddr kAdjacent = kD1 + kPage; // innocent adjacent registered buffer
    constexpr DAddr kD2 = 0x0020'0000;       // real active second target page
    static_assert(kD2 != kAdjacent);

    InlineMappedMemory memory;
    memory.MapPage(kG1, kD1);
    memory.MapPage(kG2, kD2);

    const auto payload = MakePattern(kPage); // 0x800 on G1 + 0x800 on G2
    const GPUVAddr upload_gpu = kG1 + 0x800;
    const std::vector<u8> first_half(payload.begin(), payload.begin() + 0x800);
    const std::vector<u8> second_half(payload.begin() + 0x800, payload.end());
    const std::vector<u8> sentinel(kPage, 0xEE);

    SECTION("quiet D1 + quiet adjacent page cannot bypass active D2 via AllQuiet shortcut") {
        InlineUploadTargetModel target;
        target.Prefill(kAdjacent, kPage, 0xEE);
        target.MarkQuietPage(kD1);
        target.MarkQuietPage(kAdjacent);
        // D2 is intentionally NOT quiet (holds the active real target).

        // Confirm the old unguarded AllQuiet(D1 + 0x800, 0x1000) check would have falsely passed.
        REQUIRE(target.AllQuiet(kD1 + 0x800, payload.size()));
        CHECK_FALSE(VideoCommon::TryContiguousInlineDeviceRange(memory, upload_gpu, payload.size()).has_value());

        target.RunInlineUpload(memory, upload_gpu, payload);

        CHECK_FALSE(target.fast_path_taken);
        // Innocent adjacent page receives zero bytes and zero cache invalidations.
        CHECK_FALSE(target.AnyNoticeOverlaps(kAdjacent, kPage));
        CHECK(target.ReadRam(kAdjacent, kPage) == sentinel);

        // D1 receives its exact source slice and quiet uniform notice.
        CHECK(target.ReadRam(kD1 + 0x800, 0x800) == first_half);
        CHECK(target.quiet_uniform_notices == std::vector<std::pair<DAddr, std::size_t>>{{kD1 + 0x800, 0x800}});

        // Active D2 receives its exact source slice and all cache notices.
        CHECK(target.ReadRam(kD2, 0x800) == second_half);
        CHECK(target.buffer_notices == std::vector<InlineUploadTargetModel::BufferNotice>{{kD2, second_half}});
        CHECK(target.query_notices == std::vector<std::pair<DAddr, std::size_t>>{{kD2, 0x800}});
        CHECK(target.texture_notices == std::vector<std::pair<DAddr, std::size_t>>{{kD2, 0x800}});
        CHECK(target.shader_notices == std::vector<std::pair<DAddr, std::size_t>>{{kD2, 0x800}});
    }

    SECTION("non-quiet D1 and D2 each receive their own slice and cache notices while adjacent buffer stays untouched") {
        InlineUploadTargetModel target;
        target.Prefill(kAdjacent, kPage, 0xEE);

        target.RunInlineUpload(memory, upload_gpu, payload);

        CHECK_FALSE(target.fast_path_taken);
        CHECK_FALSE(target.AnyNoticeOverlaps(kAdjacent, kPage));
        CHECK(target.ReadRam(kAdjacent, kPage) == sentinel);

        CHECK(target.ReadRam(kD1 + 0x800, 0x800) == first_half);
        CHECK(target.ReadRam(kD2, 0x800) == second_half);
        CHECK(target.buffer_notices ==
              std::vector<InlineUploadTargetModel::BufferNotice>{{kD1 + 0x800, first_half}, {kD2, second_half}});
        CHECK(target.query_notices == std::vector<std::pair<DAddr, std::size_t>>{{kD1 + 0x800, 0x800}, {kD2, 0x800}});
        CHECK(target.texture_notices ==
              std::vector<std::pair<DAddr, std::size_t>>{{kD1 + 0x800, 0x800}, {kD2, 0x800}});
        CHECK(target.shader_notices ==
              std::vector<std::pair<DAddr, std::size_t>>{{kD1 + 0x800, 0x800}, {kD2, 0x800}});
    }
}

TEST_CASE("guest write notice: inline upload spanning an unmapped gap skips the hole and keeps GPU source offsets",
          "[guest-write-notice]") {
    constexpr u64 kPage = InlineMappedMemory::kPageSize;
    constexpr GPUVAddr kG1 = 0x2000'0000;
    constexpr GPUVAddr kG2 = kG1 + kPage;     // unmapped gap/hole
    constexpr GPUVAddr kG3 = kG1 + 2 * kPage; // mapped after hole
    constexpr DAddr kD1 = 0x0030'0000;
    constexpr DAddr kD1Adjacent = kD1 + kPage;
    constexpr DAddr kD2Sentinel = 0x0040'0000;
    constexpr DAddr kD3 = 0x0050'0000;

    SECTION("hole in the middle skips unmapped G2 and slices D3 at offset G3 - upload_start") {
        InlineMappedMemory memory;
        memory.MapPage(kG1, kD1);
        // kG2 intentionally left unmapped.
        memory.MapPage(kG3, kD3);

        const GPUVAddr upload_gpu = kG1 + 0x800;
        const std::size_t upload_size = 0x1C00; // 0x800 on G1, 0x1000 unmapped hole on G2, 0x400 on G3
        const auto payload = MakePattern(upload_size);
        const std::vector<u8> slice_g1(payload.begin(), payload.begin() + 0x800);
        const std::vector<u8> wrong_contiguous_slice(payload.begin() + 0x800, payload.begin() + 0xC00);
        const std::vector<u8> wrong_zero_slice(payload.begin(), payload.begin() + 0x400);
        const std::vector<u8> slice_g3(payload.begin() + 0x1800, payload.end());
        REQUIRE(slice_g3 != wrong_contiguous_slice);
        REQUIRE(slice_g3 != wrong_zero_slice);

        CHECK_FALSE(VideoCommon::TryContiguousInlineDeviceRange(memory, upload_gpu, upload_size).has_value());

        InlineUploadTargetModel target;
        const std::vector<u8> sentinel(kPage, 0xCC);
        target.Prefill(kD1Adjacent, kPage, 0xCC);
        target.Prefill(kD2Sentinel, kPage, 0xCC);

        target.RunInlineUpload(memory, upload_gpu, payload);

        CHECK_FALSE(target.fast_path_taken);
        CHECK_FALSE(target.AnyNoticeOverlaps(kD1Adjacent, kPage));
        CHECK_FALSE(target.AnyNoticeOverlaps(kD2Sentinel, kPage));
        CHECK(target.ReadRam(kD1Adjacent, kPage) == sentinel);
        CHECK(target.ReadRam(kD2Sentinel, kPage) == sentinel);

        CHECK(target.ReadRam(kD1 + 0x800, 0x800) == slice_g1);
        CHECK(target.ReadRam(kD3, 0x400) == slice_g3);
        CHECK(target.buffer_notices ==
              std::vector<InlineUploadTargetModel::BufferNotice>{{kD1 + 0x800, slice_g1}, {kD3, slice_g3}});
        CHECK(target.query_notices == std::vector<std::pair<DAddr, std::size_t>>{{kD1 + 0x800, 0x800}, {kD3, 0x400}});
        CHECK(target.texture_notices ==
              std::vector<std::pair<DAddr, std::size_t>>{{kD1 + 0x800, 0x800}, {kD3, 0x400}});
        CHECK(target.shader_notices == std::vector<std::pair<DAddr, std::size_t>>{{kD1 + 0x800, 0x800}, {kD3, 0x400}});
    }

    SECTION("unmapped prefix still delivers the trailing mapped page at its GPU offset") {
        InlineMappedMemory memory;
        memory.MapPage(kG2, kD3);

        const GPUVAddr upload_gpu = kG1 + 0x400;
        const std::size_t upload_size = 0x1200; // 0xC00 unmapped on G1, 0x600 mapped on G2 -> D3
        const auto payload = MakePattern(upload_size);
        const std::vector<u8> slice_g2(payload.begin() + 0xC00, payload.end());

        CHECK_FALSE(VideoCommon::TryContiguousInlineDeviceRange(memory, upload_gpu, upload_size).has_value());

        InlineUploadTargetModel target;
        target.RunInlineUpload(memory, upload_gpu, payload);
        CHECK(target.ReadRam(kD3, 0x600) == slice_g2);
        CHECK(target.buffer_notices == std::vector<InlineUploadTargetModel::BufferNotice>{{kD3, slice_g2}});
    }

    SECTION("fully unmapped range delivers zero segments") {
        InlineMappedMemory memory;
        const auto payload = MakePattern(0x100);
        InlineUploadTargetModel target;
        target.RunInlineUpload(memory, kG1, payload);
        CHECK(target.ram_writes.empty());
        CHECK(target.buffer_notices.empty());
    }
}

TEST_CASE("guest write notice: TryQuietInlineWrite re-decides on remap before or during render guard",
          "[guest-write-notice]") {
    constexpr GPUVAddr kG1 = 0x2000'0000ULL;
    constexpr GPUVAddr kG2 = 0x2000'1000ULL;
    constexpr DAddr kDOld = 0x4000'0000ULL;
    constexpr DAddr kDNew = 0x5000'0000ULL;
    constexpr DAddr kDNew2 = 0x6000'0000ULL;

    SECTION("remap during render guard skips old quiet page and writes active new page") {
        InlineMappedMemory memory;
        memory.MapPage(kG1, kDOld);
        const auto payload = MakePattern(0x200);

        InlineUploadTargetModel target;
        target.Prefill(kDOld, 0x1000, 0xA5);
        target.Prefill(kDNew, 0x1000, 0x5A);
        target.MarkQuietPage(kDOld);
        // kDNew is NOT quiet (active cached page): re-decision must notify caches on kDNew.

        int guard_calls = 0;
        target.RunInlineUpload(memory, kG1 + 0x100, payload, [&] {
            ++guard_calls;
            memory.RemapPage(kG1, kDNew);
        });

        CHECK(guard_calls == 1);
        CHECK_FALSE(target.fast_path_taken);
        // Old page untouched in RAM and in every cache/uniform notice.
        CHECK(target.ReadRam(kDOld, 0x1000) == std::vector<u8>(0x1000, 0xA5));
        CHECK_FALSE(target.AnyNoticeOverlaps(kDOld, 0x1000));
        // New page receives the upload bytes and full cache notices.
        CHECK(target.ReadRam(kDNew + 0x100, 0x200) == payload);
        CHECK(target.buffer_notices == std::vector<InlineUploadTargetModel::BufferNotice>{{kDNew + 0x100, payload}});
        CHECK(target.query_notices == std::vector<std::pair<DAddr, std::size_t>>{{kDNew + 0x100, 0x200}});
        CHECK(target.texture_notices == std::vector<std::pair<DAddr, std::size_t>>{{kDNew + 0x100, 0x200}});
        CHECK(target.shader_notices == std::vector<std::pair<DAddr, std::size_t>>{{kDNew + 0x100, 0x200}});
    }

    SECTION("remap during render guard to another quiet page writes new page only") {
        InlineMappedMemory memory;
        memory.MapPage(kG1, kDOld);
        const auto payload = MakePattern(0x100);

        InlineUploadTargetModel target;
        target.Prefill(kDOld, 0x1000, 0xCC);
        target.Prefill(kDNew, 0x1000, 0x33);
        target.MarkQuietPage(kDOld);
        target.MarkQuietPage(kDNew);

        target.RunInlineUpload(memory, kG1, payload, [&] { memory.RemapPage(kG1, kDNew); });

        CHECK_FALSE(target.fast_path_taken);
        CHECK(target.ReadRam(kDOld, 0x1000) == std::vector<u8>(0x1000, 0xCC));
        CHECK_FALSE(target.AnyNoticeOverlaps(kDOld, 0x1000));
        CHECK(target.ReadRam(kDNew, 0x100) == payload);
        CHECK(target.quiet_uniform_notices == std::vector<std::pair<DAddr, std::size_t>>{{kDNew, 0x100}});
    }

    SECTION("remap during render guard from contiguous to discontinuous splits across new pages") {
        InlineMappedMemory memory;
        memory.MapPage(kG1, kDOld);
        memory.MapPage(kG2, kDOld + 0x1000);
        const auto payload = MakePattern(0x1000); // 0x800 on G1, 0x800 on G2
        const std::vector<u8> first_half(payload.begin(), payload.begin() + 0x800);
        const std::vector<u8> second_half(payload.begin() + 0x800, payload.end());

        InlineUploadTargetModel target;
        target.Prefill(kDOld, 0x2000, 0xEE);
        target.Prefill(kDNew, 0x2000, 0x11);
        target.Prefill(kDNew2, 0x1000, 0x22);
        target.MarkQuietPage(kDOld);
        target.MarkQuietPage(kDOld + 0x1000);

        target.RunInlineUpload(memory, kG1 + 0x800, payload, [&] {
            memory.RemapPage(kG1, kDNew);
            memory.RemapPage(kG2, kDNew2);
        });

        CHECK_FALSE(target.fast_path_taken);
        CHECK(target.ReadRam(kDOld, 0x2000) == std::vector<u8>(0x2000, 0xEE));
        CHECK_FALSE(target.AnyNoticeOverlaps(kDOld, 0x2000));
        // Adjacent page after kDNew must remain untouched (discontinuous mapping).
        CHECK(target.ReadRam(kDNew + 0x1000, 0x1000) == std::vector<u8>(0x1000, 0x11));
        CHECK_FALSE(target.AnyNoticeOverlaps(kDNew + 0x1000, 0x1000));
        CHECK(target.ReadRam(kDNew + 0x800, 0x800) == first_half);
        CHECK(target.ReadRam(kDNew2, 0x800) == second_half);
    }

    SECTION("in-progress remap (even generation) refuses quiet fast path before calling guard or write") {
        InlineMappedMemory memory;
        memory.MapPage(kG1, kDOld);
        memory.BeginRemap(); // even generation: change in progress

        bool checked_quiet = false;
        bool guard_called = false;
        bool write_called = false;
        const bool ok = VideoCommon::TryQuietInlineWrite(
            memory, kG1, 0x100,
            [&](DAddr) {
                checked_quiet = true;
                return true;
            },
            [&] { guard_called = true; }, [&](DAddr) { write_called = true; });

        CHECK_FALSE(ok);
        CHECK_FALSE(checked_quiet);
        CHECK_FALSE(guard_called);
        CHECK_FALSE(write_called);
    }

    SECTION("stable single-page quiet fast path stays cheap (no contiguous scan or submap walk)") {
        InlineMappedMemory memory;
        memory.MapPage(kG1, kDOld);
        const auto payload = MakePattern(0x100);

        InlineUploadTargetModel target;
        target.MarkQuietPage(kDOld);
        target.RunInlineUpload(memory, kG1 + 0x80, payload);

        CHECK(target.fast_path_taken);
        CHECK(memory.translate_calls == 1);
        CHECK(memory.contiguous_calls == 0);
        CHECK(memory.submapped_calls == 0);
        CHECK(target.ReadRam(kDOld + 0x80, 0x100) == payload);
        CHECK(target.quiet_uniform_notices == std::vector<std::pair<DAddr, std::size_t>>{{kDOld + 0x80, 0x100}});
    }
}

TEST_CASE("guest write notice: ForEachInlineMappedSegment re-translates unwritten tail after remap during segment wait",
          "[guest-write-notice]") {
    constexpr GPUVAddr kG1 = 0x3000'0000ULL;
    constexpr GPUVAddr kG2 = 0x3000'1000ULL;
    constexpr GPUVAddr kG3 = 0x3000'2000ULL;
    constexpr DAddr kD1 = 0x7000'0000ULL;
    constexpr DAddr kD2Old = 0x8000'0000ULL;
    constexpr DAddr kD2New = 0x9000'0000ULL;
    constexpr DAddr kD3Old = 0xA000'0000ULL;
    constexpr DAddr kD3New = 0xB000'0000ULL;

    SECTION("remap of second page during first segment wait updates new page and leaves old page untouched") {
        InlineMappedMemory memory;
        memory.MapPage(kG1, kD1);
        memory.MapPage(kG2, kD2Old);

        const GPUVAddr upload_gpu = kG1 + 0x800;
        const std::size_t upload_size = 0x1000; // 0x800 on G1, 0x800 on G2
        const auto payload = MakePattern(upload_size);
        const std::vector<u8> first_half(payload.begin(), payload.begin() + 0x800);
        const std::vector<u8> second_half(payload.begin() + 0x800, payload.end());

        InlineUploadTargetModel target;
        target.Prefill(kD1, 0x1000, 0x11);
        target.Prefill(kD2Old, 0x1000, 0xAA);
        target.Prefill(kD2New, 0x1000, 0x55);

        int segment_waits = 0;
        target.RunInlineUpload(
            memory, upload_gpu, payload, [] {},
            [&](GPUVAddr seg_gpu, DAddr seg_device) {
                ++segment_waits;
                if (seg_gpu == upload_gpu) {
                    CHECK(seg_device == kD1 + 0x800);
                    // Mapped -> mapped remap of G2 while segment 1 waits on a GPU fence.
                    memory.RemapPage(kG2, kD2New);
                }
            });

        CHECK(segment_waits == 2);
        CHECK_FALSE(target.fast_path_taken);
        // Segment 1 written once; G1 is never redone after remap.
        CHECK(target.ram_writes == std::vector<std::pair<DAddr, std::size_t>>{{kD1 + 0x800, 0x800}, {kD2New, 0x800}});
        CHECK(target.ReadRam(kD1 + 0x800, 0x800) == first_half);
        // Old destination of G2 completely untouched in RAM and in every cache/uniform notice.
        CHECK(target.ReadRam(kD2Old, 0x1000) == std::vector<u8>(0x1000, 0xAA));
        CHECK_FALSE(target.AnyNoticeOverlaps(kD2Old, 0x1000));
        // New destination of G2 receives the second half and full cache notices.
        CHECK(target.ReadRam(kD2New, 0x800) == second_half);
        CHECK(target.buffer_notices ==
              std::vector<InlineUploadTargetModel::BufferNotice>{{kD1 + 0x800, first_half}, {kD2New, second_half}});
        CHECK(target.query_notices ==
              std::vector<std::pair<DAddr, std::size_t>>{{kD1 + 0x800, 0x800}, {kD2New, 0x800}});
        CHECK(target.texture_notices ==
              std::vector<std::pair<DAddr, std::size_t>>{{kD1 + 0x800, 0x800}, {kD2New, 0x800}});
        CHECK(target.shader_notices ==
              std::vector<std::pair<DAddr, std::size_t>>{{kD1 + 0x800, 0x800}, {kD2New, 0x800}});
    }

    SECTION("remap of second page to quiet page during first segment wait takes quiet notice on new page only") {
        InlineMappedMemory memory;
        memory.MapPage(kG1, kD1);
        memory.MapPage(kG2, kD2Old);

        const auto payload = MakePattern(0x1000);
        const std::vector<u8> first_half(payload.begin(), payload.begin() + 0x800);
        const std::vector<u8> second_half(payload.begin() + 0x800, payload.end());

        InlineUploadTargetModel target;
        target.Prefill(kD2Old, 0x1000, 0xCC);
        target.Prefill(kD2New, 0x1000, 0x33);
        target.MarkQuietPage(kD2New);

        target.RunInlineUpload(
            memory, kG1 + 0x800, payload, [] {},
            [&](GPUVAddr seg_gpu, DAddr) {
                if (seg_gpu == kG1 + 0x800) {
                    memory.RemapPage(kG2, kD2New);
                }
            });

        CHECK(target.ReadRam(kD1 + 0x800, 0x800) == first_half);
        CHECK(target.ReadRam(kD2Old, 0x1000) == std::vector<u8>(0x1000, 0xCC));
        CHECK_FALSE(target.AnyNoticeOverlaps(kD2Old, 0x1000));
        CHECK(target.ReadRam(kD2New, 0x800) == second_half);
        CHECK(target.quiet_uniform_notices == std::vector<std::pair<DAddr, std::size_t>>{{kD2New, 0x800}});
    }

    SECTION("unmap of second page during first segment wait skips second segment without touching old page") {
        InlineMappedMemory memory;
        memory.MapPage(kG1, kD1);
        memory.MapPage(kG2, kD2Old);

        const auto payload = MakePattern(0x1000);
        const std::vector<u8> first_half(payload.begin(), payload.begin() + 0x800);

        InlineUploadTargetModel target;
        target.Prefill(kD2Old, 0x1000, 0xDD);

        target.RunInlineUpload(
            memory, kG1 + 0x800, payload, [] {},
            [&](GPUVAddr seg_gpu, DAddr) {
                if (seg_gpu == kG1 + 0x800) {
                    memory.UnmapPage(kG2);
                }
            });

        CHECK(target.ram_writes == std::vector<std::pair<DAddr, std::size_t>>{{kD1 + 0x800, 0x800}});
        CHECK(target.ReadRam(kD1 + 0x800, 0x800) == first_half);
        CHECK(target.ReadRam(kD2Old, 0x1000) == std::vector<u8>(0x1000, 0xDD));
        CHECK_FALSE(target.AnyNoticeOverlaps(kD2Old, 0x1000));
    }

    SECTION("sparse upload with middle hole remaps trailing page during first segment wait") {
        InlineMappedMemory memory;
        memory.MapPage(kG1, kD1);
        // kG2 unmapped
        memory.MapPage(kG3, kD3Old);

        const GPUVAddr upload_gpu = kG1 + 0x800;
        const std::size_t upload_size = 0x1C00; // 0x800 on G1, 0x1000 hole on G2, 0x400 on G3
        const auto payload = MakePattern(upload_size);
        const std::vector<u8> slice_g1(payload.begin(), payload.begin() + 0x800);
        const std::vector<u8> slice_g3(payload.begin() + 0x1800, payload.end());

        InlineUploadTargetModel target;
        target.Prefill(kD3Old, 0x1000, 0xEE);
        target.Prefill(kD3New, 0x1000, 0x22);

        target.RunInlineUpload(
            memory, upload_gpu, payload, [] {},
            [&](GPUVAddr seg_gpu, DAddr) {
                if (seg_gpu == upload_gpu) {
                    memory.RemapPage(kG3, kD3New);
                }
            });

        CHECK(target.ReadRam(kD1 + 0x800, 0x800) == slice_g1);
        CHECK(target.ReadRam(kD3Old, 0x1000) == std::vector<u8>(0x1000, 0xEE));
        CHECK_FALSE(target.AnyNoticeOverlaps(kD3Old, 0x1000));
        CHECK(target.ReadRam(kD3New, 0x400) == slice_g3);
        CHECK(target.buffer_notices ==
              std::vector<InlineUploadTargetModel::BufferNotice>{{kD1 + 0x800, slice_g1}, {kD3New, slice_g3}});
    }
}

TEST_CASE("guest write notice: Vulkan and OpenGL AccelerateInlineToMemory prove contiguity and walk mapped segments",
          "[guest-write-notice]") {
    const std::string vk_source =
        InlineSourceOf("VIBEDEN_VK_RASTERIZER_SOURCE", "src/video_core/renderer_vulkan/vk_rasterizer.cpp");
    const std::string vk_inline =
        InlineBetween(vk_source, "void RasterizerVulkan::AccelerateInlineToMemory(",
                      "std::optional<FramebufferTextureInfo> RasterizerVulkan::AccelerateDisplay(");

    const std::size_t vk_quiet_pos = vk_inline.find("VideoCommon::TryQuietInlineWrite(");
    const std::size_t vk_all_quiet_pos = vk_inline.find("pages->AllQuiet(inline_device, copy_size)");
    const std::size_t vk_catch_up_pos = vk_inline.find("CatchUpRender(VideoCommon::RenderView::CatchUpSite::BlitCopy);");
    const std::size_t vk_slow_guard_pos =
        vk_inline.find("VideoCommon::RenderPages::NoteStreamWrite(gpu_memory, address, copy_size);", vk_catch_up_pos);
    const std::size_t vk_apply_pos = vk_inline.find("const auto apply_segment =");
    const std::size_t vk_for_each_pos =
        vk_inline.find("VideoCommon::ForEachInlineMappedSegment(*gpu_memory, address, source_bytes, apply_segment);");

    REQUIRE(vk_quiet_pos != std::string::npos);
    REQUIRE(vk_all_quiet_pos != std::string::npos);
    REQUIRE(vk_catch_up_pos != std::string::npos);
    REQUIRE(vk_slow_guard_pos != std::string::npos);
    REQUIRE(vk_apply_pos != std::string::npos);
    REQUIRE(vk_for_each_pos != std::string::npos);
    CHECK(vk_quiet_pos < vk_all_quiet_pos);
    CHECK(vk_catch_up_pos < vk_slow_guard_pos);
    CHECK(vk_slow_guard_pos < vk_apply_pos);
    CHECK(vk_apply_pos < vk_for_each_pos);
    CHECK(vk_inline.find("NoteStreamWrite(", vk_apply_pos) == std::string::npos);
    CHECK(vk_inline.find("device_memory.WriteBlockUnsafe(inline_device, source_bytes.data(), copy_size);") !=
          std::string::npos);
    CHECK(vk_inline.find("NoteQuietUniformWrite(inline_device, copy_size);") != std::string::npos);
    CHECK(vk_inline.find("gpu_memory->GpuToCpuAddress(") == std::string::npos);
    CHECK(vk_inline.find("gpu_memory->WriteBlockUnsafe(") == std::string::npos);

    const std::string gl_source =
        InlineSourceOf("VIBEDEN_GL_RASTERIZER_SOURCE", "src/video_core/renderer_opengl/gl_rasterizer.cpp");
    CHECK(gl_source.find("#include \"video_core/buffer_cache/guest_write_notice.h\"") != std::string::npos);
    const std::string gl_inline =
        InlineBetween(gl_source, "void RasterizerOpenGL::AccelerateInlineToMemory(",
                      "std::optional<FramebufferTextureInfo> RasterizerOpenGL::AccelerateDisplay(");
    CHECK(gl_inline.find("VideoCommon::ForEachInlineMappedSegment(") != std::string::npos);
    CHECK(gl_inline.find("device_memory.WriteBlockUnsafe(seg_device, seg_bytes.data(), seg_size);") !=
          std::string::npos);
    CHECK(gl_inline.find("gpu_memory->GpuToCpuAddress(") == std::string::npos);
    CHECK(gl_inline.find("gpu_memory->WriteBlockUnsafe(") == std::string::npos);
}

TEST_CASE("ExternalUniformPageQueue publishes across all 4 bitmask words, deduplicates, and reports collisions",
          "[external-uniform-queue][guest-write-notice]") {
    VideoCommon::ExternalUniformPageQueue queue;

    // Zero-size is a no-op and does not overflow; wraparound or >0xffff pages report overflow.
    CHECK_FALSE(queue.Publish(0x10000, 0));
    CHECK(queue.Publish(~DAddr{0} - 15, 32));
    CHECK(queue.Publish(0x10000, (u64{0x10000}) << 12));

    std::vector<std::pair<DAddr, u64>> drained;
    queue.Drain([&](DAddr addr, u64 size) { drained.emplace_back(addr, size); });
    CHECK(drained.empty());

    // Publish one range in each of the 4 bitmask words (slots 1, 67, 133, 255) plus a duplicate of slot 67.
    constexpr std::array<std::pair<DAddr, u64>, 4> inputs{{
        {(u64{1} << 12) + 0x20, 0x40},
        {(u64{67} << 12) + 0x100, 0x2000}, // spans 3 pages (0x43100..0x45100)
        {(u64{133} << 12) + 0x0, 0x1000},
        {(u64{255} << 12) + 0x800, 0x900}, // spans 2 pages (0xff800..0x100100)
    }};
    for (const auto& [addr, size] : inputs) {
        CHECK_FALSE(queue.Publish(addr, size));
    }
    // Identical packed (first_page, pages) in an occupied slot is deduplicated without overflow.
    CHECK_FALSE(queue.Publish((u64{67} << 12) + 0x200, 0x1f00));
    // Distinct page aliasing the same slot (67 + 256 = 323) reports collision overflow.
    CHECK(queue.Publish((u64{67 + 256} << 12) + 0x10, 0x40));

    queue.Drain([&](DAddr addr, u64 size) { drained.emplace_back(addr, size); });
    REQUIRE(drained.size() == 4);
    CHECK(drained[0] == std::pair<DAddr, u64>{u64{1} << 12, 0x1000});
    CHECK(drained[1] == std::pair<DAddr, u64>{u64{67} << 12, 0x3000});
    CHECK(drained[2] == std::pair<DAddr, u64>{u64{133} << 12, 0x1000});
    CHECK(drained[3] == std::pair<DAddr, u64>{u64{255} << 12, 0x2000});

    // Second drain is empty, and previously occupied slot can now accept the aliased page without collision.
    drained.clear();
    queue.Drain([&](DAddr addr, u64 size) { drained.emplace_back(addr, size); });
    CHECK(drained.empty());
    CHECK_FALSE(queue.Publish((u64{67 + 256} << 12) + 0x10, 0x40));
    queue.Drain([&](DAddr addr, u64 size) { drained.emplace_back(addr, size); });
    REQUIRE(drained.size() == 1);
    CHECK(drained[0] == std::pair<DAddr, u64>{u64{323} << 12, 0x1000});
}

TEST_CASE("ExternalUniformPageQueue concurrent Publish and Drain never loses a published page",
          "[external-uniform-queue][guest-write-notice]") {
    VideoCommon::ExternalUniformPageQueue queue;
    constexpr int kRounds = 4000;
    std::array<std::atomic<u32>, 256> seen{};
    std::atomic<u64> overflows{0};
    std::atomic<bool> done{false};

    std::thread producer([&] {
        for (int i = 0; i < kRounds; ++i) {
            const u64 page = static_cast<u64>(i & 255);
            if (queue.Publish(page << 12, 64)) {
                overflows.fetch_add(1, std::memory_order_relaxed);
            }
        }
        done.store(true, std::memory_order_release);
    });
    std::thread consumer([&] {
        while (!done.load(std::memory_order_acquire)) {
            queue.Drain([&](DAddr addr, u64 size) {
                if (size == 0x1000 && (addr >> 12) < seen.size()) {
                    seen[addr >> 12].fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        // Final drain after producer finishes must observe every remaining pending slot.
        queue.Drain([&](DAddr addr, u64 size) {
            if (size == 0x1000 && (addr >> 12) < seen.size()) {
                seen[addr >> 12].fetch_add(1, std::memory_order_relaxed);
            }
        });
    });
    producer.join();
    consumer.join();

    CHECK(overflows.load() == 0);
    for (std::size_t p = 0; p < seen.size(); ++p) {
        CHECK(seen[p].load() >= 1);
    }
}

namespace {

/// Stand-in harness driving the real `UniformPoolState`, `CanTryUniformPoolFastPath`, and
/// `ShouldUseFastUniformBuffer` through multi-stage draw binds (10.245, 10.247, 10.248).
struct PoolBindHarness {
    enum class Source : u8 { None, PoolChunk, StagingFallback, CachedGpuBuffer };

    struct BoundDescriptor {
        Source source{Source::None};
        u32 buffer_id{};
        u32 offset{};
        u32 size{};
        std::vector<u8> observed_bytes;
    };

    struct ResolvedBuffer {
        u32 id{};
        DAddr base{};
        u32 size{};
        std::vector<u8> gpu_bytes;
    };

    VideoCommon::UniformPoolState pool;
    std::array<std::vector<u8>, VideoCommon::UniformPoolState::NumChunks> chunk_backing{};
    std::vector<u8> guest_ram;
    ResolvedBuffer real_gpu_buffer{};
    bool region_gpu_modified{false};
    u64 current_tick{1};
    u64 capped_free_tick{0};
    u32 alignment{256};
    u32 skip_cache_size{4096};
    u32 fast_bound_mask{0};
    u32 find_buffer_calls{0};
    u32 pre_resolved_buffer_id{0};

    explicit PoolBindHarness(std::size_t ram_size = 0x20000) : guest_ram(ram_size, 0) {}

    bool AllocateChunk(std::size_t idx) {
        chunk_backing[idx].assign(VideoCommon::UniformPoolState::ChunkSize, 0);
        return true;
    }

    bool IsFree(u64 tick) const noexcept {
        return tick <= capped_free_tick;
    }

    /// Models `DoUpdateGraphicsBuffers -> UpdateUniformBuffers` before any stage binds.
    void ResolveUniformBuffersBeforeBinds(DAddr addr, u32 size) {
        ++find_buffer_calls;
        pre_resolved_buffer_id = real_gpu_buffer.id;
        (void)addr;
        (void)size;
    }

    /// Models an earlier stage binding a writable storage buffer (`MarkWrittenBuffer`):
    /// calls `NoteUniformWrite` (`pool.InvalidateRange`) and marks the range GPU-modified.
    void StageBindWritableStorage(DAddr addr, u32 size, u8 gpu_fill_byte) {
        pool.InvalidateRange(addr, addr + size);
        region_gpu_modified = true;
        const std::size_t off = static_cast<std::size_t>(addr - real_gpu_buffer.base);
        std::fill_n(real_gpu_buffer.gpu_bytes.begin() + static_cast<std::ptrdiff_t>(off), size,
                    gpu_fill_byte);
    }

    /// Models an external CPU write drained before bind (`DrainQuietUniformWrites` / `OnCPUWrite`):
    /// updates guest RAM and calls `NoteUniformWrite`, leaving `region_gpu_modified == false`.
    void ExternalCpuWrite(DAddr addr, u32 size, u8 cpu_fill_byte) {
        std::fill_n(guest_ram.begin() + static_cast<std::ptrdiff_t>(addr), size, cpu_fill_byte);
        pool.InvalidateRange(addr, addr + size);
    }

    /// Models `BindHostGraphicsUniformBuffer` in `UniformKeepReuse::Pool` mode (10.247 item 2).
    BoundDescriptor BindStageUniformPool(u32 binding_index, DAddr addr, u32 size) {
        const bool has_host_buffer = pre_resolved_buffer_id != 0;
        if (VideoCommon::CanTryUniformPoolFastPath(
                /*uniform_pool_enabled=*/true, /*is_pool_mode=*/true, addr, size, has_host_buffer,
                /*descriptors_full_probe=*/false, /*unified_memory_probe=*/false)) {
            if (const auto* entry = pool.FindUniform(addr, size, current_tick)) {
                fast_bound_mask |= 1u << binding_index;
                const auto* begin = chunk_backing[entry->chunk].data() + entry->offset;
                return BoundDescriptor{
                    .source = Source::PoolChunk,
                    .buffer_id = 1000u + entry->chunk,
                    .offset = entry->offset,
                    .size = size,
                    .observed_bytes = std::vector<u8>(begin, begin + size),
                };
            }
        }

        // Miss: fall straight through to the pre-resolved buffer_id (zero late FindBuffer!).
        const u32 offset = static_cast<u32>(addr - real_gpu_buffer.base);
        const bool use_fast_buffer = VideoCommon::ShouldUseFastUniformBuffer(
            has_host_buffer, offset, alignment, size, skip_cache_size,
            [&] { return region_gpu_modified; });
        if (use_fast_buffer) {
            fast_bound_mask |= 1u << binding_index;
            pool.copied_bytes += size;
            const auto alloc = pool.AllocateSpace(
                size, alignment, current_tick,
                [this](u64 tick) { return IsFree(tick); },
                [this](std::size_t idx) { return AllocateChunk(idx); });
            if (!alloc) {
                std::vector<u8> staging(guest_ram.begin() + static_cast<std::ptrdiff_t>(addr),
                                        guest_ram.begin() + static_cast<std::ptrdiff_t>(addr + size));
                return BoundDescriptor{
                    .source = Source::StagingFallback,
                    .buffer_id = 2000u,
                    .offset = 0,
                    .size = size,
                    .observed_bytes = std::move(staging),
                };
            }
            u8* dst = chunk_backing[alloc->chunk].data() + alloc->offset;
            std::memcpy(dst, guest_ram.data() + addr, size);
            (void)pool.InsertUniform(addr, size, alloc->chunk, alloc->offset, current_tick);
            return BoundDescriptor{
                .source = Source::PoolChunk,
                .buffer_id = 1000u + alloc->chunk,
                .offset = alloc->offset,
                .size = size,
                .observed_bytes = std::vector<u8>(dst, dst + size),
            };
        }

        // Classic cached GPU buffer path (`use_fast_buffer == false`).
        fast_bound_mask &= ~(1u << binding_index);
        const auto* begin = real_gpu_buffer.gpu_bytes.data() + offset;
        return BoundDescriptor{
            .source = Source::CachedGpuBuffer,
            .buffer_id = pre_resolved_buffer_id,
            .offset = offset,
            .size = size,
            .observed_bytes = std::vector<u8>(begin, begin + size),
        };
    }
};

} // namespace

TEST_CASE("UniformPoolState P2-A: cross-tick reuse, 2-way 512-slot eviction, and PoolVerify shadow+chunk check",
          "[uniform-pool-p2a][guest-write-notice]") {
    static_assert(VideoCommon::UniformKeepPages::kSlots == 192);
    static_assert(VideoCommon::UniformPoolPages::kSlots == VideoCommon::UniformPoolState::Slots);
    static_assert(VideoCommon::UniformPoolState::Slots == 8192);

    VideoCommon::UniformPoolState pool;
    std::array<std::vector<u8>, VideoCommon::UniformPoolState::NumChunks> chunks_mem{};
    const auto alloc_chunk = [&](std::size_t idx) {
        chunks_mem[idx].assign(VideoCommon::UniformPoolState::ChunkSize, 0);
        return true;
    };
    const auto never_free = [](u64) { return false; };

    // (a) Insert on tick 10, hit on tick 10 (`same_tick_hits`), then hit on tick 25 (`cross_tick_hits`),
    // verifying `chunks[entry.chunk].tick` extends to 25.
    constexpr DAddr addr_a = 0x10f00; // high set index so slots >= 192 are also exercised below
    constexpr u32 size_a = 0x100;
    const auto a0 = pool.AllocateSpace(size_a, 256, /*current_tick=*/10, never_free, alloc_chunk);
    REQUIRE(a0.has_value());
    CHECK(a0->chunk == 1);
    CHECK(a0->offset == 0);
    std::fill_n(chunks_mem[a0->chunk].data() + a0->offset, size_a, u8{0x5A});
    const std::size_t slot_a = pool.InsertUniform(addr_a, size_a, a0->chunk, a0->offset, 10);
    const std::vector<u8> expected_ram(size_a, u8{0x5A});
    pool.SetShadowBytes(slot_a, expected_ram);
    CHECK(pool.chunks[a0->chunk].tick == 10);

    const auto* same_hit = pool.FindUniform(addr_a, size_a, /*current_tick=*/10);
    REQUIRE(same_hit != nullptr);
    CHECK(pool.same_tick_hits == 1);
    CHECK(pool.cross_tick_hits == 0);
    CHECK(pool.hit_bytes == size_a);
    CHECK(pool.chunks[a0->chunk].tick == 10);

    const auto* cross_hit = pool.FindUniform(addr_a, size_a, /*current_tick=*/25);
    REQUIRE(cross_hit != nullptr);
    CHECK(pool.same_tick_hits == 1);
    CHECK(pool.cross_tick_hits == 1);
    CHECK(pool.hit_bytes == 2 * size_a);
    CHECK(pool.chunks[a0->chunk].tick == 25);

    // Verify PoolVerify checks BOTH `shadow_bytes` and `chunks[c].mapped` through shared `VerifyEntryBytes`.
    const std::span<const u8> shadow_a = pool.ShadowBytes(slot_a);
    bool comparable = false;
    CHECK(VideoCommon::UniformPoolState::VerifyEntryBytes(*cross_hit, shadow_a,
                                                          chunks_mem[cross_hit->chunk],
                                                          expected_ram, comparable));
    CHECK(comparable);
    chunks_mem[cross_hit->chunk][cross_hit->offset + 7] ^= 0xFF; // corrupt mapped chunk only
    CHECK_FALSE(VideoCommon::UniformPoolState::VerifyEntryBytes(
        *cross_hit, shadow_a, chunks_mem[cross_hit->chunk], expected_ram, comparable));
    chunks_mem[cross_hit->chunk][cross_hit->offset + 7] ^= 0xFF; // restore
    auto corrupted_shadow = expected_ram;
    corrupted_shadow[3] ^= 0xFF;
    CHECK_FALSE(VideoCommon::UniformPoolState::VerifyEntryBytes(
        *cross_hit, corrupted_shadow, chunks_mem[cross_hit->chunk], expected_ram, comparable));
    const auto short_mapped =
        std::span<const u8>{chunks_mem[cross_hit->chunk]}.first(cross_hit->offset + size_a - 1);
    CHECK_FALSE(VideoCommon::UniformPoolState::VerifyEntryBytes(*cross_hit, shadow_a, short_mapped,
                                                                expected_ram, comparable));
    CHECK(VideoCommon::UniformPoolState::VerifyEntryBytes(*cross_hit, shadow_a,
                                                          chunks_mem[cross_hit->chunk],
                                                          expected_ram, comparable));

    // P2-A-D1: `ShouldUseFastUniformBuffer` short-circuits misaligned / oversized / no-host bindings
    // without invoking the GPU-modified lookup predicate.
    {
        int calls = 0;
        CHECK(VideoCommon::ShouldUseFastUniformBuffer(true, /*offset=*/64, /*alignment=*/256, 256,
                                                      4096, [&] {
                                                          ++calls;
                                                          return true;
                                                      }));
        CHECK(calls == 0);
        CHECK_FALSE(VideoCommon::ShouldUseFastUniformBuffer(true, /*offset=*/0, /*alignment=*/256,
                                                            8192, 4096, [&] {
                                                                ++calls;
                                                                return false;
                                                            }));
        CHECK(calls == 0);
        CHECK_FALSE(VideoCommon::ShouldUseFastUniformBuffer(false, /*offset=*/64, /*alignment=*/256,
                                                            256, 4096, [&] {
                                                                ++calls;
                                                                return false;
                                                            }));
        CHECK(calls == 0);
        CHECK_FALSE(VideoCommon::ShouldUseFastUniformBuffer(true, /*offset=*/256, /*alignment=*/256,
                                                            256, 4096, [&] {
                                                                ++calls;
                                                                return true;
                                                            }));
        CHECK(calls == 1);
        CHECK(VideoCommon::ShouldUseFastUniformBuffer(true, /*offset=*/256, /*alignment=*/256, 256,
                                                      4096, [&] {
                                                          ++calls;
                                                          return false;
                                                      }));
        CHECK(calls == 2);
        CHECK_FALSE(VideoCommon::ShouldUseFastUniformBuffer(
            true, /*offset=*/64, /*alignment=*/256, 256, 4096,
            [&] {
                ++calls;
                return true;
            },
            /*is_opengl=*/true));
        CHECK(calls == 3);
    }

    // 2-way set associativity + slots in upper mask words (slot >= 192 up to 511):
    // Find three distinct addresses hashing to set 250 (slots 500 and 501 > 192).
    std::vector<DAddr> colliding;
    for (DAddr page = 0x20000; colliding.size() < 3; page += 0x1000) {
        for (u32 in_page = 0; in_page < 0x1000 && colliding.size() < 3; in_page += 0x100) {
            const DAddr cand = page + in_page;
            if (VideoCommon::UniformPoolState::SetIndex(cand, 0x80) == 250) {
                colliding.push_back(cand);
                break; // distinct 4 KiB pages so UniformKeepPages ownership is distinct per entry
            }
        }
    }
    REQUIRE(colliding.size() == 3);
    const auto c0 = pool.AllocateSpace(0x80, 256, 26, never_free, alloc_chunk);
    const auto c1 = pool.AllocateSpace(0x80, 256, 26, never_free, alloc_chunk);
    const auto c2 = pool.AllocateSpace(0x80, 256, 26, never_free, alloc_chunk);
    REQUIRE((c0.has_value() && c1.has_value() && c2.has_value()));
    const std::size_t s0 = pool.InsertUniform(colliding[0], 0x80, c0->chunk, c0->offset, 26);
    const std::size_t s1 = pool.InsertUniform(colliding[1], 0x80, c1->chunk, c1->offset, 26);
    CHECK(s0 == 500);
    CHECK(s1 == 501);
    REQUIRE_FALSE(pool.pages.Lost());
    CHECK(pool.evictions == 0);

    // Touch way 0 (`colliding[0]`) so `next_way[250]` points to way 1 (`colliding[1]`).
    REQUIRE(pool.FindUniform(colliding[0], 0x80, 27) != nullptr);
    const std::size_t s2 = pool.InsertUniform(colliding[2], 0x80, c2->chunk, c2->offset, 27);
    CHECK(s2 == 501);
    CHECK(pool.evictions == 1);
    CHECK(pool.FindUniform(colliding[0], 0x80, 27) != nullptr);
    CHECK(pool.FindUniform(colliding[1], 0x80, 27) == nullptr);
    CHECK(pool.FindUniform(colliding[2], 0x80, 27) != nullptr);
    CHECK_FALSE(pool.pages.MayHold(colliding[1], 0x80));
    CHECK(pool.pages.MayHold(colliding[2], 0x80));
}

TEST_CASE("UniformPoolState P2-A: capped_ticks IsFree guard, per-chunk eviction, and ClearLookup safety",
          "[uniform-pool-p2a][guest-write-notice]") {
    using State = VideoCommon::UniformPoolState;
    State pool;
    std::size_t allocated_chunks = 0;
    u64 capped_free_up_to = 0;
    const auto is_free = [&](u64 tick) { return tick <= capped_free_up_to; };
    const auto alloc_chunk = [&](std::size_t) {
        ++allocated_chunks;
        return true;
    };

    Tegra::NativeRootTables owner_rt;
    constexpr u32 kFillChunk = State::ChunkSize - 256;

    // Starting from `active_chunk == 0`, `(active_chunk + 1 + step) % 4` allocates chunks 1, 2, 3, 0
    // at ticks 10, 11, 12, 13 respectively.
    const auto ch0 = pool.AllocateSpace(kFillChunk, 256, 10, is_free, alloc_chunk);
    REQUIRE((ch0.has_value() && ch0->chunk == 1));
    (void)pool.InsertUniform(0x10000, 256, ch0->chunk, 0, 10);
    pool.InsertRootTable(&owner_rt, 24, 0, 256, ch0->chunk, 256);

    const auto ch1 = pool.AllocateSpace(kFillChunk, 256, 11, is_free, alloc_chunk);
    REQUIRE((ch1.has_value() && ch1->chunk == 2));
    (void)pool.InsertUniform(0x20000, 256, ch1->chunk, 0, 11);
    pool.InsertRootTable(&owner_rt, 25, 0, 256, ch1->chunk, 256);

    const auto ch2 = pool.AllocateSpace(kFillChunk, 256, 12, is_free, alloc_chunk);
    REQUIRE((ch2.has_value() && ch2->chunk == 3));
    const auto ch3 = pool.AllocateSpace(kFillChunk, 256, 13, is_free, alloc_chunk);
    REQUIRE((ch3.has_value() && ch3->chunk == 0));
    CHECK(allocated_chunks == 4);

    // (b) All 4 chunks busy under `capped_ticks` (`capped_free_up_to == 9`): refuses recycle,
    // increments `chunk_fallbacks`, and leaves every chunk's offset/tick and entries intact.
    capped_free_up_to = 9;
    const auto busy = pool.AllocateSpace(512, 256, 14, is_free, alloc_chunk);
    CHECK_FALSE(busy.has_value());
    CHECK(pool.chunk_fallbacks == 1);
    CHECK(pool.chunks[ch0->chunk].offset == kFillChunk);
    CHECK(pool.chunks[ch0->chunk].tick == 10);

    // Cross-tick hit on UBO0 at tick 14 extends `ch0->chunk`'s tick from 10 to 14!
    REQUIRE(pool.FindUniform(0x10000, 256, 14) != nullptr);
    CHECK(pool.chunks[ch0->chunk].tick == 14);

    // Advance `capped_free_up_to` to 11: `ch0->chunk` (`tick == 14`) MUST stay protected, while
    // `ch1->chunk` (`tick == 11`) IS free and gets recycled — evicting ONLY `ch1->chunk`'s UBO1 and
    // root bank 25!
    capped_free_up_to = 11;
    const auto recycled = pool.AllocateSpace(512, 256, 15, is_free, alloc_chunk);
    REQUIRE(recycled.has_value());
    CHECK(recycled->chunk == ch1->chunk);
    CHECK(recycled->offset == 0);
    CHECK(pool.chunks[ch1->chunk].offset == 512);
    CHECK(pool.chunks[ch1->chunk].tick == 15);
    CHECK(pool.FindUniform(0x20000, 256, 15) == nullptr);
    CHECK_FALSE(pool.pages.MayHold(0x20000, 256));
    CHECK(pool.FindRootTable(&owner_rt, 25, 0, 256, 15) == nullptr);
    // `ch0->chunk`'s UBO0 and root bank 24 remain live!
    CHECK(pool.FindUniform(0x10000, 256, 15) != nullptr);
    CHECK(pool.FindRootTable(&owner_rt, 24, 0, 256, 15) != nullptr);

    // (c) `ClearLookup()` clears `entries`, `root_tables`, and `pages` while leaving `chunks[c].offset`,
    // `tick`, and `allocated` untouched so in-flight GPU reads are never overwritten.
    pool.ClearLookup();
    CHECK(pool.FindUniform(0x10000, 256, 16) == nullptr);
    CHECK(pool.FindRootTable(&owner_rt, 24, 0, 256, 16) == nullptr);
    CHECK(pool.pages.Pages() == 0);
    CHECK(pool.chunks[ch1->chunk].allocated);
    CHECK(pool.chunks[ch1->chunk].offset == 512);
    CHECK(pool.chunks[ch1->chunk].tick == 15);

    const auto after_clear = pool.AllocateSpace(256, 256, 16, is_free, alloc_chunk);
    REQUIRE(after_clear.has_value());
    CHECK(after_clear->chunk == ch1->chunk);
    CHECK(after_clear->offset == 512); // appends after in-flight bytes at [0, 512), never overwrites 0!
}

TEST_CASE("UniformPoolState P2-A: NativeRootTables generation increments on change only and isolates channels at gen 0",
          "[uniform-pool-p2a][guest-write-notice]") {
    Tegra::NativeRootTables ch_a;
    Tegra::NativeRootTables ch_b;
    CHECK(ch_a.Generation(24) == 0);
    CHECK(ch_b.Generation(24) == 0);
    CHECK(ch_a.Generation(23) == 0); // out-of-range bank

    // Writing 0 over initial 0 does NOT bump generation.
    ch_a.Select(0); // bank index 0 -> bank 24, offset 0
    REQUIRE(ch_a.Load(0));
    CHECK(ch_a.Generation(24) == 0);

    // Writing a new value bumps generation; repeating the same value does NOT bump again.
    ch_a.Select(0);
    REQUIRE(ch_a.Load(0x12345678u));
    CHECK(ch_a.Generation(24) == 1);
    ch_a.Select(0);
    REQUIRE(ch_a.Load(0x12345678u));
    CHECK(ch_a.Generation(24) == 1);
    CHECK(ch_a.Generation(25) == 0);

    // Two distinct channels (`&rt_one != &rt_two`) both at `generation == 0` on bank 24 NEVER alias.
    Tegra::NativeRootTables rt_one;
    Tegra::NativeRootTables rt_two;
    REQUIRE(rt_one.Generation(24) == 0);
    REQUIRE(rt_two.Generation(24) == 0);

    VideoCommon::UniformPoolState pool;
    const auto alloc = pool.AllocateSpace(256, 256, 5, [](u64) { return false; },
                                          [](std::size_t) { return true; });
    REQUIRE(alloc.has_value());
    pool.InsertRootTable(&rt_one, 24, rt_one.Generation(24), 256, alloc->chunk, alloc->offset);

    CHECK(pool.FindRootTable(&rt_one, 24, rt_one.Generation(24), 256, 6) != nullptr);
    CHECK(pool.root_hits == 1);
    CHECK(pool.chunks[alloc->chunk].tick == 6);
    CHECK(pool.FindRootTable(&rt_two, 24, rt_two.Generation(24), 256, 6) == nullptr);
    CHECK(pool.root_hits == 1);
}

TEST_CASE("UniformPoolState P2-A: same-draw stage 0 writable storage binds real GPU buffer on stage 4, while external CPU write recopies RAM",
          "[uniform-pool-p2a][guest-write-notice]") {
    PoolBindHarness h;
    constexpr DAddr kUboAddr = 0x4000;
    constexpr u32 kUboSize = 0x100;
    h.real_gpu_buffer = PoolBindHarness::ResolvedBuffer{
        .id = 42,
        .base = 0x4000,
        .size = 0x1000,
        .gpu_bytes = std::vector<u8>(0x1000, u8{0x11}),
    };
    std::fill_n(h.guest_ram.begin() + kUboAddr, kUboSize, u8{0xAA});

    // Draw 1 (tick 10): cold miss copies `0xAA` from guest RAM into pool chunk 1.
    h.current_tick = 10;
    h.ResolveUniformBuffersBeforeBinds(kUboAddr, kUboSize);
    const auto draw1 = h.BindStageUniformPool(/*binding_index=*/2, kUboAddr, kUboSize);
    CHECK(draw1.source == PoolBindHarness::Source::PoolChunk);
    CHECK(draw1.buffer_id == 1001u);
    CHECK(draw1.observed_bytes == std::vector<u8>(kUboSize, u8{0xAA}));
    CHECK((h.fast_bound_mask & (1u << 2)) != 0);

    // Draw 2 (tick 11): external CPU write updates guest RAM to `0xCC` (`region_gpu_modified == false`)
    // -> pool misses, `use_fast_buffer == true`, re-copies `0xCC` from RAM into the pool!
    h.current_tick = 11;
    h.ResolveUniformBuffersBeforeBinds(kUboAddr, kUboSize);
    h.ExternalCpuWrite(kUboAddr, kUboSize, u8{0xCC});
    const auto draw2 = h.BindStageUniformPool(/*binding_index=*/2, kUboAddr, kUboSize);
    CHECK(draw2.source == PoolBindHarness::Source::PoolChunk);
    CHECK(draw2.observed_bytes == std::vector<u8>(kUboSize, u8{0xCC}));

    // Draw 3 (tick 12): untouched -> cross-tick pool hit directly from chunk 0!
    h.current_tick = 12;
    h.ResolveUniformBuffersBeforeBinds(kUboAddr, kUboSize);
    const auto draw3 = h.BindStageUniformPool(/*binding_index=*/2, kUboAddr, kUboSize);
    CHECK(draw3.source == PoolBindHarness::Source::PoolChunk);
    CHECK(h.pool.cross_tick_hits == 1);
    CHECK(draw3.observed_bytes == std::vector<u8>(kUboSize, u8{0xCC}));

    // Draw 4 (tick 13), TWO-STAGE SAME-DRAW INVALIDATION (10.247 item 3 / 10.248):
    // 1. `UpdateUniformBuffers` resolves `buffer_id = 42` before any stage binds.
    // 2. Stage 0 binds writable storage overlapping `[0x4000, 0x4100)` (`gpu_bytes = 0x77`,
    //    `InvalidateRange` + `region_gpu_modified = true`), while guest RAM still holds stale `0xCC`.
    // 3. Stage 4's top `FindUniform` misses, falls back to pre-resolved `buffer_id = 42` (no late
    //    `FindBuffer`!), sees `gpu_modified && aligned` (`use_fast_buffer == false`), clears
    //    `fast_bound_mask`, and binds the REAL GPU buffer `42` with `0x77` (NEVER pool/RAM `0xCC`)!
    h.current_tick = 13;
    h.ResolveUniformBuffersBeforeBinds(kUboAddr, kUboSize);
    const u32 finds_before_stage_binds = h.find_buffer_calls;
    h.StageBindWritableStorage(kUboAddr, kUboSize, u8{0x77});
    const auto draw4_stage4 = h.BindStageUniformPool(/*binding_index=*/2, kUboAddr, kUboSize);
    CHECK(h.find_buffer_calls == finds_before_stage_binds); // zero late FindBuffer!
    CHECK(draw4_stage4.source == PoolBindHarness::Source::CachedGpuBuffer);
    CHECK(draw4_stage4.buffer_id == 42u);
    CHECK(draw4_stage4.observed_bytes == std::vector<u8>(kUboSize, u8{0x77}));
    CHECK((h.fast_bound_mask & (1u << 2)) == 0);
}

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


// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// BC3-B7 (docs/draw-path-plan.md 32.104): the notice of a guest write behind the CPU dirty bits (the download of a texture cache
// buffer at a fence, the remap_const store of the DMA engine), against a model of the GPU memory's mapping.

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

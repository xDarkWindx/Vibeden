// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.159 SB2-B2 (10.163 section 3): video_core/buffer_cache/fence_rewrites.h, the bytes a GPU write
// marks over a fence copy committed and not landed. The model below replays the cache's order (BufferCache MarkWrittenBuffer,
// QueueDownload, CommitAsyncFlushesHigh, PopAsyncBuffers, ClearDownload) with the real range sets. Run by tools/policy-harness
// (-O2, ASan+UBSan).

#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/range_sets.h"
#include "common/range_sets.inc"
#include "video_core/buffer_cache/fence_rewrites.h"

namespace {
namespace FR = VideoCommon::FenceRewrites;
using Ranges = std::vector<std::pair<u64, u64>>; // [lower, upper)

Ranges All(const Common::RangeSet<DAddr>& set) {
    Ranges out;
    set.ForEach([&](DAddr lower, DAddr upper) { out.emplace_back(lower, upper); });
    return out;
}

/// The buffer cache's fence path, reduced to its sets.
struct Cache {
    Common::RangeSet<DAddr> gpu_modified;
    Common::RangeSet<DAddr> lot;
    Common::OverlapRangeSet<DAddr> in_flight;
    FR::Set rewrites;
    std::vector<Ranges> commits; ///< the copies of each commit, in order
    u64 kept{};

    /// MarkWrittenBuffer: the mark, then QueueDownload (the rewrite note first, then the lot).
    void GpuWrite(u64 addr, u64 size) {
        gpu_modified.Add(addr, size);
        rewrites.NoteGpuWrite(in_flight, addr, size);
        lot.Add(addr, size);
    }
    /// CommitAsyncFlushesHigh: a copy of the lot's marked bytes.
    void Commit() {
        Ranges copies;
        lot.ForEach([&](DAddr lower, DAddr upper) {
            gpu_modified.ForEachInRange(lower, upper - lower, [&](DAddr start, DAddr end) { copies.emplace_back(start, end); });
        });
        lot.Clear();
        for (const auto& [start, end] : copies) {
            in_flight.Add(start, end - start);
            rewrites.Committed(start, end - start);
        }
        commits.push_back(std::move(copies));
    }
    /// PopAsyncBuffers for the oldest commit not landed.
    void Land(std::size_t index) {
        for (const auto& [start, end] : commits.at(index)) {
            in_flight.Subtract(start, end - start, [&](DAddr lower, DAddr upper) {
                kept += rewrites.Landed(lower, upper, [&](DAddr a, DAddr b) { gpu_modified.Subtract(a, b - a); });
            });
        }
    }
    /// ClearDownload: a CPU write over the bytes.
    void CpuWrite(u64 addr, u64 size) {
        rewrites.Dropped(addr, size);
        in_flight.DeleteAll(addr, size);
        lot.Subtract(addr, size);
        gpu_modified.Subtract(addr, size);
    }
};
} // namespace

TEST_CASE("policy fence rewrites (SB2-B2): two writes on the same range, one on each side of the fence", "[policy-pure]") {
    Cache cache;
    cache.GpuWrite(0x1000, 0x100);
    cache.Commit();
    cache.GpuWrite(0x1000, 0x100); // after the commit, before the landing
    cache.Land(0);
    // The copy landed the first write's bytes; the second write keeps its mark, and the next fence copies it.
    CHECK(All(cache.gpu_modified) == Ranges{{0x1000, 0x1100}});
    CHECK(cache.kept == 0x100);
    CHECK(cache.rewrites.Empty());
    cache.Commit();
    REQUIRE(cache.commits.size() == 2);
    CHECK(cache.commits[1] == Ranges{{0x1000, 0x1100}});
    cache.Land(1);
    CHECK(cache.gpu_modified.Empty());
    CHECK(cache.kept == 0x100);
}

TEST_CASE("policy fence rewrites (SB2-B2): an untouched copy clears its mark when it lands", "[policy-pure]") {
    Cache cache;
    cache.GpuWrite(0x1000, 0x100);
    cache.GpuWrite(0x3000, 0x40);
    cache.Commit();
    cache.Land(0);
    CHECK(cache.gpu_modified.Empty());
    CHECK(cache.kept == 0);
    CHECK(cache.rewrites.Empty());
}

TEST_CASE("policy fence rewrites (SB2-B2): a partial rewrite keeps only its own bytes", "[policy-pure]") {
    Cache cache;
    cache.GpuWrite(0x1000, 0x100);
    cache.Commit();
    cache.GpuWrite(0x1040, 0x40);
    cache.GpuWrite(0x2000, 0x40); // outside every copy: nothing to keep
    cache.Land(0);
    CHECK(All(cache.gpu_modified) == Ranges{{0x1040, 0x1080}, {0x2000, 0x2040}});
    CHECK(cache.kept == 0x40);
}

TEST_CASE("policy fence rewrites (SB2-B2): a later commit over the rewrite covers it, older copy landing first",
          "[policy-pure]") {
    Cache cache;
    cache.GpuWrite(0x1000, 0x100);
    cache.Commit();
    cache.GpuWrite(0x1000, 0x100);
    cache.Commit(); // copies the rewrite: the rewrite is no longer pending of a later fence
    cache.Land(0);  // the older copy: a copy still in flight, nothing cleared
    CHECK(All(cache.gpu_modified) == Ranges{{0x1000, 0x1100}});
    cache.Land(1);
    CHECK(cache.gpu_modified.Empty());
    CHECK(cache.kept == 0);
    CHECK(cache.rewrites.Empty());
}

TEST_CASE("policy fence rewrites (SB2-B2): a rewrite after the second commit outlives both landings", "[policy-pure]") {
    Cache cache;
    cache.GpuWrite(0x1000, 0x100);
    cache.Commit();
    cache.GpuWrite(0x1000, 0x100);
    cache.Commit();
    cache.Land(0);
    cache.GpuWrite(0x1000, 0x100); // over the second copy, still in flight
    cache.Land(1);
    CHECK(All(cache.gpu_modified) == Ranges{{0x1000, 0x1100}});
    CHECK(cache.kept == 0x100);
    cache.Commit();
    CHECK(cache.commits[2] == Ranges{{0x1000, 0x1100}});
}

TEST_CASE("policy fence rewrites (SB2-B2): a CPU write drops the copy and what it kept", "[policy-pure]") {
    Cache cache;
    cache.GpuWrite(0x1000, 0x100);
    cache.Commit();
    cache.GpuWrite(0x1000, 0x100);
    cache.CpuWrite(0x1000, 0x100);
    CHECK(cache.rewrites.Empty());
    cache.Land(0); // nothing in flight any more
    CHECK(cache.gpu_modified.Empty());
    // A later write and landing over the same bytes is not held by the dropped rewrite.
    cache.GpuWrite(0x1000, 0x100);
    cache.Commit();
    cache.Land(1);
    CHECK(cache.gpu_modified.Empty());
    CHECK(cache.kept == 0);
}

TEST_CASE("policy fence rewrites (SB2-B2): Add marks a write the copy does not cover", "[policy-pure]") {
    FR::Set set;
    set.Add(0x1000, 0);
    CHECK(set.Empty());
    set.Add(0x1000, 0x20);
    Ranges cleaned;
    const u64 kept = set.Landed(0x0fe0, 0x1040, [&](DAddr a, DAddr b) { cleaned.emplace_back(a, b); });
    CHECK(kept == 0x20);
    CHECK(cleaned == Ranges{{0x0fe0, 0x1000}, {0x1020, 0x1040}});
    CHECK(set.Empty());
}

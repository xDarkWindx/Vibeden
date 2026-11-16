// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 24 (PD-0): video_core/draw_sides.h, the tracker that says whether a draw splits into a texture
// side and a buffer side, and its line. Run by tools/frame-stats-harness (-O2, ThreadSanitizer, ASan+UBSan) and its
// draw-sides-mutants.py. The scopes of back_thread_stats.h only pass the time stamp; here the test passes it.

#include <cstdint>
#include <string>
#include <thread>
#include <catch2/catch_test_macros.hpp>
#include "video_core/draw_sides.h"

namespace {
namespace S = VideoCommon::DrawSides;

bool Contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

// One draw: Begin, the body, End; the window comes back from Take.
struct Draw {
    explicit Draw(S::Path path = S::Path::Graphics) {
        (void)S::tracker.Take();
        S::tracker.BeginDraw(path, now);
    }
    void In(S::Side side, S::Site statement = S::Site::None) {
        S::tracker.SetStatement(statement);
        S::tracker.Switch(side, now += 10);
    }
    void Out() {
        S::tracker.SetStatement(S::Site::None);
        S::tracker.Switch(S::Side::None, now += 10);
    }
    S::Totals End() {
        S::tracker.EndDraw(now += 10);
        return S::tracker.Take();
    }
    std::uint64_t now{1000};
};

const S::PathTotals& G(const S::Totals& totals) {
    return totals.path[static_cast<std::size_t>(S::Path::Graphics)];
}
std::uint64_t Crossings(const S::PathTotals& p) {
    std::uint64_t sum = 0;
    for (const auto n : p.crossing_sites) {
        sum += n;
    }
    return sum;
}
std::size_t I(S::Site site) {
    return static_cast<std::size_t>(site);
}
std::size_t R(S::Reason reason) {
    return static_cast<std::size_t>(reason);
}
} // namespace

TEST_CASE("A draw whose sides only enter their own cache is splittable", "[draw-sides]") {
    Draw clean;
    clean.In(S::Side::Texture);
    S::TextureCacheEntry(S::Site::TcFillImageViews);
    S::SchedulerCall(S::Site::SchedRecord);
    clean.Out();
    clean.In(S::Side::Buffer);
    S::BufferCacheEntry(S::Site::BcUpdateGraphicsBuffers);
    S::SchedulerCall(S::Site::SchedRecord);
    clean.Out();
    const auto totals = clean.End();
    const auto& g = G(totals);
    CHECK(g.draws == 1);
    CHECK(g.splittable == 1);
    CHECK(Crossings(g) == 0);
    for (std::size_t reason = 0; reason < S::ReasonCount; ++reason) {
        CHECK(g.first_reason[reason] == 0);
        CHECK(g.any_reason[reason] == 0);
    }
    CHECK(g.splittable_without_interleave == 1);
    CHECK(g.sched_records[S::Index(S::Side::Texture)] == 1);
    CHECK(g.sched_records[S::Index(S::Side::Buffer)] == 1);
}

TEST_CASE("A buffer cache entry from the texture side, and the reverse, are crossings", "[draw-sides]") {
    Draw a;
    a.In(S::Side::Texture);
    S::BufferCacheEntry(S::Site::BcDownloadMemory);
    S::BufferCacheEntry(S::Site::BcDownloadMemory);
    a.Out();
    auto g = G(a.End());
    CHECK(g.splittable == 0);
    CHECK(g.first_reason[R(S::Reason::BufferCacheFromTexture)] == 1);
    CHECK(g.crossing_sites[I(S::Site::BcDownloadMemory)] == 2);
    CHECK(g.any_reason[R(S::Reason::TextureCacheFromBuffer)] == 0);

    Draw b;
    b.In(S::Side::Buffer);
    S::TextureCacheEntry(S::Site::TcGetImageView);
    b.Out();
    g = G(b.End());
    CHECK(g.first_reason[R(S::Reason::TextureCacheFromBuffer)] == 1);
    CHECK(g.crossing_sites[I(S::Site::TcGetImageView)] == 1);

    // The neutral parts count nothing.
    Draw n;
    S::BufferCacheEntry(S::Site::BcBindHostStageBuffers);
    S::TextureCacheEntry(S::Site::TcFillImageViews);
    g = G(n.End());
    CHECK(g.splittable == 1);
}

TEST_CASE("The first reason is the first in program order; every reason is counted as having happened", "[draw-sides]") {
    Draw draw;
    draw.In(S::Side::Buffer);
    S::TextureCacheEntry(S::Site::TcFillImageViews);
    S::SharedWrite(S::Site::DirtyIndexBuffer);
    draw.Out();
    draw.In(S::Side::Texture);
    S::BufferCacheEntry(S::Site::BcDownloadMemory);
    draw.Out();
    const auto g = G(draw.End());
    CHECK(g.first_reason[R(S::Reason::TextureCacheFromBuffer)] == 1);
    CHECK(g.first_reason[R(S::Reason::SharedStateWrite)] == 0);
    CHECK(g.first_reason[R(S::Reason::BufferCacheFromTexture)] == 0);
    CHECK(g.any_reason[R(S::Reason::TextureCacheFromBuffer)] == 1);
    CHECK(g.any_reason[R(S::Reason::SharedStateWrite)] == 1);
    CHECK(g.any_reason[R(S::Reason::BufferCacheFromTexture)] == 1);
}

TEST_CASE("A Mixed statement is a crossing only if it did work, and it names itself", "[draw-sides]") {
    Draw idle;
    idle.In(S::Side::Mixed, S::Site::MixedPostCopyBarrier);
    idle.Out();
    auto g = G(idle.End());
    CHECK(g.splittable == 1);

    Draw busy;
    busy.In(S::Side::Mixed, S::Site::MixedTextureBufferBinds);
    S::TextureCacheEntry(S::Site::TcGetImageView);
    S::BufferCacheEntry(S::Site::BcBindGraphicsTextureBuffer);
    S::SchedulerCall(S::Site::SchedRecord);
    busy.Out();
    g = G(busy.End());
    CHECK(g.first_reason[R(S::Reason::MixedStatement)] == 1);
    CHECK(g.crossing_sites[I(S::Site::MixedTextureBufferBinds)] == 3);
    CHECK(g.crossing_sites[I(S::Site::TcGetImageView)] == 0);
    CHECK(g.any_reason[R(S::Reason::BufferCacheFromTexture)] == 0);

    // The statement ends with the scope: the next probe is attributed to its own side.
    Draw after;
    after.In(S::Side::Mixed, S::Site::MixedPostCopyBarrier);
    after.Out();
    after.In(S::Side::Texture);
    S::BufferCacheEntry(S::Site::BcDownloadMemory);
    after.Out();
    g = G(after.End());
    CHECK(g.first_reason[R(S::Reason::BufferCacheFromTexture)] == 1);
    CHECK(g.crossing_sites[I(S::Site::BcDownloadMemory)] == 1);
}

TEST_CASE("Writes: shared state is a crossing, the side's own state is only noted (a crossing inside a Mixed statement)", "[draw-sides]") {
    Draw draw;
    draw.In(S::Side::Texture);
    S::SharedWrite(S::Site::DirtyDepthBias);
    S::OwnWrite(S::Site::PipelineHandleCache);
    draw.Out();
    auto g = G(draw.End());
    CHECK(g.first_reason[R(S::Reason::SharedStateWrite)] == 1);
    CHECK(g.crossing_sites[I(S::Site::DirtyDepthBias)] == 1);
    CHECK(g.crossing_sites[I(S::Site::PipelineHandleCache)] == 0);
    CHECK(g.noted_sites[I(S::Site::PipelineHandleCache)] == 1);

    Draw own;
    own.In(S::Side::Texture);
    S::OwnWrite(S::Site::PipelineHandleCache);
    own.Out();
    g = G(own.End());
    CHECK(g.splittable == 1);

    Draw mixed;
    mixed.In(S::Side::Mixed, S::Site::MixedQueueAcquire);
    S::OwnWrite(S::Site::PipelineHandleCache);
    mixed.Out();
    g = G(mixed.End());
    CHECK(g.first_reason[R(S::Reason::MixedStatement)] == 1);
}

TEST_CASE("Descriptor additions: texture then buffer is two runs, a third run is the interleave", "[draw-sides]") {
    Draw two;
    two.In(S::Side::Buffer);
    S::QueueAdd(3);
    S::QueueAdd();
    two.Out();
    two.In(S::Side::Texture);
    S::QueueAdd(5);
    two.Out();
    auto g = G(two.End());
    CHECK(g.splittable == 1);
    CHECK(g.entries[S::Index(S::Side::Buffer)] == 4);
    CHECK(g.entries[S::Index(S::Side::Texture)] == 5);

    Draw three;
    for (int stage = 0; stage < 2; ++stage) {
        three.In(S::Side::Buffer);
        S::QueueAdd(2);
        three.Out();
        three.In(S::Side::Texture);
        S::QueueAdd(2);
        three.Out();
    }
    g = G(three.End());
    CHECK(g.splittable == 0);
    CHECK(g.first_reason[R(S::Reason::DescriptorInterleave)] == 1);
    CHECK(g.splittable_without_interleave == 1);
    CHECK(g.crossing_sites[I(S::Site::QueueInterleave)] == 1); // once, at the third run
    CHECK(g.entries[S::Index(S::Side::Buffer)] == 4);

    // The runs restart with every draw.
    Draw next;
    next.In(S::Side::Texture);
    S::QueueAdd(1);
    next.Out();
    CHECK(G(next.End()).splittable == 1);
}

TEST_CASE("The staging pool used by both sides is one crossing, used by one it is none", "[draw-sides]") {
    Draw one;
    one.In(S::Side::Texture);
    S::PoolUse();
    S::PoolUse();
    one.Out();
    CHECK(G(one.End()).splittable == 1);

    Draw both;
    both.In(S::Side::Texture);
    S::PoolUse();
    both.Out();
    both.In(S::Side::Buffer);
    S::PoolUse();
    S::PoolUse();
    both.Out();
    const auto g = G(both.End());
    CHECK(g.first_reason[R(S::Reason::SharedPool)] == 1);
    CHECK(g.crossing_sites[I(S::Site::StagingPool)] == 1);
}

TEST_CASE("Time is charged to the side that was current; scheduler calls and reads are counted by side", "[draw-sides]") {
    Draw draw;
    draw.now = 1000;
    draw.In(S::Side::Texture); // 10 ticks of neither before
    S::GuestRead();
    S::GuestRead();
    S::SchedulerCall(S::Site::SchedRequestRenderpass);
    draw.now += 100;
    draw.Out();                // texture: 10 + 100... see below
    draw.In(S::Side::Buffer);
    S::GuestRead();
    S::SchedulerCall(S::Site::SchedFinish);
    S::SchedulerCall(S::Site::SchedRecord);
    draw.now += 30;
    draw.Out();
    const auto g = G(draw.End());
    CHECK(g.ticks[S::Index(S::Side::Texture)] == 110);
    CHECK(g.ticks[S::Index(S::Side::Buffer)] == 40);
    CHECK(g.ticks[S::Index(S::Side::None)] == 10 + 10 + 10);
    CHECK(g.guest_reads[S::Index(S::Side::Texture)] == 2);
    CHECK(g.guest_reads[S::Index(S::Side::Buffer)] == 1);
    CHECK(g.sched_other[S::Index(S::Side::Texture)] == 1);
    CHECK(g.sched_other[S::Index(S::Side::Buffer)] == 1);
    CHECK(g.sched_records[S::Index(S::Side::Buffer)] == 1);
    CHECK(g.noted_sites[I(S::Site::SchedFinish)] == 1);
    CHECK(g.splittable == 1); // scheduler calls are not crossings
}

TEST_CASE("A probe outside a draw, or on another thread, counts nothing", "[draw-sides]") {
    (void)S::tracker.Take();
    S::BufferCacheEntry(S::Site::BcWriteMemory);
    S::QueueAdd(9);
    S::GuestRead();
    std::thread([] {
        // Side::None here: the thread-local is the thread's own.
        S::BufferCacheEntry(S::Site::BcWriteMemory);
        S::TextureCacheEntry(S::Site::TcWriteMemory);
        S::QueueAdd(9);
    }).join();
    const auto totals = S::tracker.Take();
    for (const auto& path : totals.path) {
        CHECK(path.draws == 0);
        CHECK(Crossings(path) == 0);
        CHECK(path.entries[S::Index(S::Side::None)] == 0);
    }
    CHECK(S::current_side == S::Side::None);

    // The side is the thread's own: another thread probing while the draw thread is inside a side counts nothing.
    Draw inside;
    inside.In(S::Side::Texture);
    std::thread([] {
        S::BufferCacheEntry(S::Site::BcWriteMemory);
        S::SharedWrite(S::Site::DirtyIndexBuffer);
        S::QueueAdd(4);
        S::GuestRead();
    }).join();
    inside.Out();
    const auto g = G(inside.End());
    CHECK(g.splittable == 1);
    CHECK(g.entries[S::Index(S::Side::Texture)] == 0);
    CHECK(g.guest_reads[S::Index(S::Side::Texture)] == 0);
}

TEST_CASE("Graphics and compute are separate, and Take empties the window", "[draw-sides]") {
    Draw compute(S::Path::Compute);
    compute.In(S::Side::Texture);
    S::BufferCacheEntry(S::Site::BcDownloadMemory);
    compute.Out();
    auto totals = compute.End();
    CHECK(totals.path[static_cast<std::size_t>(S::Path::Compute)].draws == 1);
    CHECK(G(totals).draws == 0);
    CHECK(totals.path[static_cast<std::size_t>(S::Path::Compute)].crossing_sites[I(S::Site::BcDownloadMemory)] == 1);
    CHECK(Crossings(G(totals)) == 0);
    CHECK(totals.path[static_cast<std::size_t>(S::Path::Compute)].ticks[S::Index(S::Side::Texture)] != 0);
    CHECK(G(totals).ticks[S::Index(S::Side::Texture)] == 0);
    CHECK(S::tracker.Take().path[static_cast<std::size_t>(S::Path::Compute)].draws == 0);
    CHECK(S::current_side == S::Side::None);

    // EndDraw ends the sides even if a scope never closed (an exception unwinding past the end).
    Draw open;
    open.In(S::Side::Texture);
    (void)open.End();
    CHECK(S::current_side == S::Side::None);
}

TEST_CASE("The line names the reasons, the times, the counts and the top sites", "[draw-sides]") {
    S::Totals totals;
    auto& g = totals.path[static_cast<std::size_t>(S::Path::Graphics)];
    g.draws = 200;
    g.splittable = 50;
    g.splittable_without_interleave = 120;
    g.first_reason[R(S::Reason::DescriptorInterleave)] = 100;
    g.first_reason[R(S::Reason::SharedStateWrite)] = 50;
    g.ticks[S::Index(S::Side::Texture)] = 2000 * 200;
    g.ticks[S::Index(S::Side::Buffer)] = 1000 * 200;
    g.ticks[S::Index(S::Side::Mixed)] = 500 * 200;
    g.ticks[S::Index(S::Side::None)] = 250 * 200;
    g.sched_records[S::Index(S::Side::Texture)] = 100;
    g.sched_records[S::Index(S::Side::Buffer)] = 400;
    g.entries[S::Index(S::Side::Texture)] = 1000;
    g.entries[S::Index(S::Side::Buffer)] = 600;
    g.guest_reads[S::Index(S::Side::Texture)] = 3000;
    g.crossing_sites[I(S::Site::DirtyDepthBias)] = 40;
    g.crossing_sites[I(S::Site::BcDownloadMemory)] = 400;
    g.crossing_sites[I(S::Site::QueueInterleave)] = 100;
    const std::string line = S::FormatLine(totals, 1000.0, 2.0);
    CHECK(line.rfind("Draw sides (PD-0, draw-path-plan 24): draws 100/s, splittable 25.0%;", 0) == 0);
    CHECK(Contains(line, "descriptor additions interleaved 50/s"));
    CHECK(Contains(line, "shared state write 25/s"));
    CHECK(Contains(line, "splittable if the descriptor interleave is set aside 60.0%"));
    CHECK(Contains(line, "per draw: texture side 2.00 us, buffer side 1.00 us, mixed 0.50 us, neither 0.25 us"));
    CHECK(Contains(line, "scheduler records texture 0.50 buffer 2.00"));
    CHECK(Contains(line, "descriptor entries texture 5.00 buffer 3.00"));
    CHECK(Contains(line, "guest memory reads texture 15.00 buffer 0.00"));
    CHECK(Contains(line, "top crossing sites: BufferCache::DownloadMemory 200/s, descriptor queue interleave 50/s, dirty flags: depth bias 20/s;"));
    CHECK(Contains(line, "compute: no dispatches"));

    auto& c = totals.path[static_cast<std::size_t>(S::Path::Compute)];
    c.draws = 10;
    c.splittable = 10;
    const std::string with_compute = S::FormatLine(totals, 1000.0, 2.0);
    CHECK(Contains(with_compute, "compute: dispatches 5/s, splittable 100.0%"));
    CHECK(Contains(with_compute, "top crossing sites: none"));

    // Nothing in the window: no division by zero.
    const std::string empty = S::FormatLine(S::Totals{}, 0.0, 0.0);
    CHECK(Contains(empty, "draws 0/s, splittable 0.0%"));
    CHECK(Contains(empty, "texture side 0.00 us"));
}

TEST_CASE("The split body counts its draws, the draws that took the legacy body by reason, and the payload check", "[draw-sides]") {
    // docs/draw-path-plan.md 24.3 (PD-1a): the counters are the tracker's, taken with the window and printed on the line.
    (void)S::tracker.Take();
    for (int i = 0; i < 6; ++i) {
        S::tracker.NoteSplitDraw();
    }
    S::tracker.NoteLegacyUnderSplit(S::LegacyReason::TextureBuffers);
    S::tracker.NoteLegacyUnderSplit(S::LegacyReason::TextureBuffers);
    S::tracker.NoteLegacyUnderSplit(S::LegacyReason::RangesDisagree);
    S::tracker.NoteLegacyUnderSplit(S::LegacyReason::RangesDisagree);
    S::tracker.NotePayload(10, 1, 2, 3);
    S::tracker.NotePayload(5, 0, 0, 4);
    S::tracker.NoteFlagConflicts(7);
    auto totals = S::tracker.Take();
    const auto& g = G(totals);
    CHECK(g.split_draws == 6);
    CHECK(g.legacy_under_split[static_cast<std::size_t>(S::LegacyReason::TextureBuffers)] == 2);
    CHECK(g.legacy_under_split[static_cast<std::size_t>(S::LegacyReason::RangesDisagree)] == 2);
    CHECK(g.payload_ranges == 15);
    CHECK(g.payload_short == 1);
    CHECK(g.payload_long == 2);
    CHECK(g.payload_unwritten == 7);
    CHECK(g.flag_conflicts == 7);
    // Compute is not touched, and the window is emptied.
    CHECK(totals.path[static_cast<std::size_t>(S::Path::Compute)].split_draws == 0);
    CHECK(G(S::tracker.Take()).split_draws == 0);

    const std::string line = S::FormatLine(totals, 1000.0, 2.0);
    CHECK(Contains(line, "; split body 3/s; legacy body under split by reason: texture or image buffer descriptors 1/s, "
                         "descriptor ranges disagree with the layout 1/s; payload check: ranges 15, short 1, long 2, unwritten "
                         "entries 7; flag conflicts 7; compute: no dispatches"));
    CHECK(Contains(line, "split body 3/s"));
    CHECK(Contains(line, "texture or image buffer descriptors 1/s"));
    // Nothing in the window: zeros, no division by zero.
    CHECK(Contains(S::FormatLine(S::Totals{}, 0.0, 0.0), "split body 0/s; legacy body under split by reason: texture or image "
                                                         "buffer descriptors 0/s, descriptor ranges disagree with the layout 0/s; "
                                                         "payload check: ranges 0, short 0, long 0, unwritten entries 0; flag "
                                                         "conflicts 0"));
}

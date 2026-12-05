// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.140 (U1): video_core/page_ledger.h, the one owner of the session's per-page structures.
// The session accessors answer the ledger's parts, and the lifecycle's Reset clears all of them. Run by
// tools/frame-stats-harness (-O2, ThreadSanitizer, ASan+UBSan) and its page-ledger-mutants.py.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <thread>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "video_core/buffer_cache/held_write_mirror.h"
#include "video_core/gpu_written_pages.h"
#include "video_core/page_ledger.h"
#include "video_core/quiet_pages.h"
#include "video_core/render_pages.h"
#include "video_core/session_lifecycle.h"

namespace {

using VideoCommon::PageLedger;
using VideoCommon::QuietOwner;
using VideoCommon::QuietPages;

constexpr std::uint64_t Page = 0x1000;

void SetQuiet(QuietPages& pages, std::uint64_t address) {
    const std::array<QuietPages::Range, 1> range{QuietPages::Range{address, Page}};
    REQUIRE(pages.SetBatch(pages.Epoch(), range));
}

/// One bit in every part the ledger has, as their writers set them.
void MarkEveryPart(PageLedger& ledger, std::uint64_t address) {
    SetQuiet(*ledger.Quiet(), address);
    SetQuiet(*ledger.OwnerQuiet(QuietOwner::Texture), address);
    SetQuiet(*ledger.OwnerQuiet(QuietOwner::Shader), address);
    ledger.GpuWritten().Mark(address, Page);
    ledger.GpuReach().Mark(address, Page);
    ledger.HeldMirror()->Registered(address, Page);
    ledger.HeldMirror()->ListPages(address, Page);
    ledger.RenderMarks()->MarkImage(address, Page);
}

/// The ledger's parts handed out as the renderer does when it is built (quiet maps, mirror, render marks).
void HandOut(PageLedger& ledger) {
    ledger.PublishQuiet();
    (void)ledger.AttachHeldWriteMirror();
    (void)ledger.CreateRenderMarks();
}

} // namespace

TEST_CASE("page ledger: every session accessor answers the ledger's part", "[page-ledger]") {
    PageLedger& ledger = VideoCommon::session_page_ledger;
    HandOut(ledger);
    // The quiet maps: the slots the readers load are the ledger's maps, one per owner.
    REQUIRE(ledger.Quiet() != nullptr);
    CHECK(VideoCommon::SessionQuietPages() == ledger.Quiet());
    for (const QuietOwner owner : {QuietOwner::Texture, QuietOwner::Shader}) {
        REQUIRE(ledger.OwnerQuiet(owner) != nullptr);
        CHECK(VideoCommon::SessionOwnerQuietPages(owner) == ledger.OwnerQuiet(owner));
        CHECK(ledger.OwnerQuiet(owner) != ledger.Quiet());
    }
    CHECK(ledger.OwnerQuiet(QuietOwner::Texture) != ledger.OwnerQuiet(QuietOwner::Shader));
    // The arming sites reach the ledger's maps.
    SetQuiet(*ledger.Quiet(), 0x7000);
    SetQuiet(*ledger.OwnerQuiet(QuietOwner::Texture), 0x7000);
    VideoCommon::ArmSessionQuietPages(QuietOwner::Texture, 0x7000, 1);
    CHECK_FALSE(ledger.Quiet()->Test(0x7000));
    CHECK_FALSE(ledger.OwnerQuiet(QuietOwner::Texture)->Test(0x7000));
    // The sticky sets.
    CHECK(&VideoCommon::SessionGpuWrittenPages() == &ledger.GpuWritten());
    CHECK(&VideoCommon::SessionGpuReachPages() == &ledger.GpuReach());
    CHECK(&ledger.GpuWritten() != &ledger.GpuReach());
    // The mirror the buffer cache keeps.
    REQUIRE(ledger.HeldMirror() != nullptr);
    CHECK(ledger.AttachHeldWriteMirror() == ledger.HeldMirror());
    // The render marks: the hook the texture cache's registration reads, armed with the marks the posted draws keep.
    REQUIRE(ledger.RenderMarks() != nullptr);
    auto& hook = VideoCommon::SessionLifecycle::Current().Hooks().render_pages;
    hook.store(ledger.RenderMarks());
    (void)VideoCommon::RenderPages::ImageRegistered(0x9000, 0x100);
    hook.store(nullptr);
    CHECK(ledger.RenderMarks()->AnyImage(0x9000, 1));
    ledger.BeginSession(); // leaves the parts empty for any later case
}

TEST_CASE("page ledger: the lifecycle's Reset clears every part and keeps what is published", "[page-ledger]") {
    PageLedger& ledger = VideoCommon::session_page_ledger;
    VideoCommon::SessionLifecycle lifecycle;
    VideoCommon::AttachSessionPageLedger(lifecycle);
    REQUIRE(lifecycle.Reset());
    HandOut(ledger);
    QuietPages* const quiet = ledger.Quiet();
    QuietPages* const texture = ledger.OwnerQuiet(QuietOwner::Texture);
    VideoCommon::HeldWriteMirror* const mirror = ledger.HeldMirror();
    MarkEveryPart(ledger, 0x5000);
    const std::uint64_t sessions = ledger.Sessions();
    const std::uint64_t creator_clears = ledger.CreatorClears();

    // A session ran its phases: the next Load resets.
    REQUIRE(lifecycle.Begin());
    REQUIRE(lifecycle.Shutdown([] {}, [] {}, [] {}, [] {}));
    REQUIRE(lifecycle.Reset());
    CHECK(ledger.Sessions() == sessions + 1);
    CHECK_FALSE(quiet->Test(0x5000));
    CHECK_FALSE(texture->Test(0x5000));
    CHECK_FALSE(ledger.OwnerQuiet(QuietOwner::Shader)->Test(0x5000));
    CHECK_FALSE(ledger.GpuWritten().Test(0x5000));
    CHECK_FALSE(ledger.GpuReach().Test(0x5000));
    CHECK_FALSE(mirror->IsAllowed(0x5000));
    CHECK_FALSE(mirror->IsListed(0x5000));
    CHECK(ledger.RenderMarks() == nullptr); // dropped: the next session makes new ones
    // What was published stays published, and is the same object (a reader never finds null where it found a map).
    CHECK(VideoCommon::SessionQuietPages() == quiet);
    CHECK(VideoCommon::SessionOwnerQuietPages(QuietOwner::Texture) == texture);

    // The renderer of the next session takes the same parts, empty, and clears nothing itself.
    HandOut(ledger);
    CHECK(ledger.Quiet() == quiet);
    CHECK(ledger.HeldMirror() == mirror);
    CHECK(ledger.CreatorClears() == creator_clears);
    CHECK_FALSE(ledger.RenderMarks()->AnyImage(0x5000, 1));
    ledger.BeginSession();
}

TEST_CASE("page ledger: a refused Reset begins nothing, and each hand-out clears its part, counted", "[page-ledger]") {
    PageLedger& ledger = VideoCommon::session_page_ledger;
    VideoCommon::SessionLifecycle lifecycle;
    VideoCommon::AttachSessionPageLedger(lifecycle);
    REQUIRE(lifecycle.Reset());
    HandOut(ledger);
    MarkEveryPart(ledger, 0x6000);
    const std::uint64_t sessions = ledger.Sessions();
    const std::uint64_t creator_clears = ledger.CreatorClears();

    // A Load over a running session: Reset refuses (a violation), and the running session still owns the parts.
    REQUIRE(lifecycle.Begin());
    CHECK_FALSE(lifecycle.Reset());
    CHECK(ledger.Sessions() == sessions);
    CHECK(ledger.Quiet()->Test(0x6000));
    CHECK(ledger.HeldMirror()->IsAllowed(0x6000));
    CHECK(ledger.RenderMarks()->AnyImage(0x6000, 1));

    // The next renderer's hand-outs clear what they take, as their creators did before the ledger.
    HandOut(ledger);
    CHECK(ledger.CreatorClears() == creator_clears + 3);
    CHECK_FALSE(ledger.Quiet()->Test(0x6000));
    CHECK_FALSE(ledger.OwnerQuiet(QuietOwner::Shader)->Test(0x6000));
    CHECK_FALSE(ledger.HeldMirror()->IsAllowed(0x6000));
    CHECK_FALSE(ledger.RenderMarks()->AnyImage(0x6000, 1));
    ledger.BeginSession();
}

TEST_CASE("page ledger: a lifecycle with no ledger begins none", "[page-ledger]") {
    PageLedger& ledger = VideoCommon::session_page_ledger;
    VideoCommon::SessionLifecycle lifecycle;
    const std::uint64_t sessions = ledger.Sessions();
    ledger.GpuWritten().Mark(0x8000, Page);
    REQUIRE(lifecycle.Reset());
    CHECK(ledger.Sessions() == sessions);
    CHECK(ledger.GpuWritten().Test(0x8000));
    ledger.BeginSession();
}

// docs/critical-path-study.md 10.140 (U2): the pending position, the ledger's second part.

namespace {

using VideoCommon::PendingPositions;
namespace RP = VideoCommon::RenderPages;

constexpr std::uint64_t Turn = std::uint64_t{1} << 32; ///< the first packet number whose u32 is 0 again

} // namespace

TEST_CASE("pending position: the serial maximum only grows, per page, and a played packet is not pending",
          "[page-ledger]") {
    std::atomic<std::uint32_t> slot{};
    CHECK(RP::RaiseSerial(slot, 10));
    CHECK_FALSE(RP::RaiseSerial(slot, 7));  // older: kept at 10
    CHECK_FALSE(RP::RaiseSerial(slot, 10)); // the same packet stores nothing
    CHECK(slot.load() == 10);
    CHECK(RP::RaiseSerial(slot, 11));
    CHECK(slot.load() == 11);

    PendingPositions pending{24}; // 4096 pages of 4 KiB
    pending.Raise(0x5000, 0x10, 10, VideoCommon::PendingKind::All);
    pending.Raise(0x5000, 0x10, 7, VideoCommon::PendingKind::All); // a writer with an older packet (U3's R) never lowers it
    CHECK(pending.PendingUpTo(0x5000, 1, 0) == 10);
    CHECK(pending.PendingUpTo(0x5000, 1, 9) == 10);
    CHECK(pending.PendingUpTo(0x5000, 1, 10) == 0); // R played 10: nothing left to wait for
    CHECK(pending.PendingUpTo(0x5000, 1, 11) == 0);
    CHECK(pending.PendingUpTo(0x6000, 0x1000, 0) == 0); // never written
    CHECK(pending.PendingUpTo(0x5000, 0, 0) == 0);      // an empty range touches nothing
    pending.Raise(0x5000, 0, 20, VideoCommon::PendingKind::All);                       // nor is written
    CHECK(pending.PendingUpTo(0x5000, 1, 0) == 10);
    CHECK(pending.PendingUpTo(std::uint64_t{1} << 30, 0x1000, 0) == 0); // past the space: nothing
    pending.Raise(std::uint64_t{1} << 30, 0x1000, 5, VideoCommon::PendingKind::All);                    // and nothing written
}

TEST_CASE("pending position: a range that crosses pages and chunks, read as its newest page", "[page-ledger]") {
    PendingPositions pending{24};
    pending.Raise(0x3ff0, 0x20, 12, VideoCommon::PendingKind::All); // crosses into the next page
    CHECK(pending.PendingUpTo(0x3000, 1, 0) == 12);
    CHECK(pending.PendingUpTo(0x4000, 1, 0) == 12);
    CHECK(pending.PendingUpTo(0x5000, 1, 0) == 0);
    pending.Raise(0x4000, 0x1000, 15, VideoCommon::PendingKind::All);
    CHECK(pending.PendingUpTo(0x3000, 0x2000, 0) == 15);  // the newest of the range
    CHECK(pending.PendingUpTo(0x3000, 0x2000, 13) == 15); // the first page is played, the second is not
    CHECK(pending.PendingUpTo(0x3000, 0x1000, 13) == 0);
    // Across a chunk (kChunkPages pages): both sides are written and read.
    constexpr std::uint64_t boundary = PendingPositions::kChunkPages << 12;
    pending.Raise(boundary - 0x10, 0x20, 30, VideoCommon::PendingKind::All);
    CHECK(pending.PendingUpTo(boundary - 0x1000, 1, 0) == 30);
    CHECK(pending.PendingUpTo(boundary, 1, 0) == 30);
    CHECK(pending.PendingUpTo(boundary + 0x1000, 1, 0) == 0);
    pending.Raise(boundary + 0x1000, 0x1000, 31, VideoCommon::PendingKind::All);
    CHECK(pending.PendingUpTo(boundary - 0x2000, 0x4000, 30) == 31); // a read across the chunk finds the far side
}

TEST_CASE("pending position: the turn of the u32", "[page-ledger]") {
    PendingPositions pending{24};
    pending.Raise(0x1000, 1, Turn - 2, VideoCommon::PendingKind::All);
    pending.Raise(0x1000, 1, Turn + 3, VideoCommon::PendingKind::All); // truncates to 3: still newer than Turn - 2
    CHECK(pending.PendingUpTo(0x1000, 1, Turn - 5) == Turn + 3);
    CHECK(pending.PendingUpTo(0x1000, 1, Turn + 2) == Turn + 3);
    CHECK(pending.PendingUpTo(0x1000, 1, Turn + 3) == 0);
    pending.Raise(0x1000, 1, Turn - 1, VideoCommon::PendingKind::All); // older across the turn: kept at Turn + 3
    CHECK(pending.PendingUpTo(0x1000, 1, Turn) == Turn + 3);
    // A position written before the turn, read after it.
    pending.Raise(0x2000, 1, Turn - 1, VideoCommon::PendingKind::All);
    CHECK(pending.PendingUpTo(0x2000, 1, Turn - 3) == Turn - 1);
    CHECK(pending.PendingUpTo(0x2000, 1, Turn + 1) == 0);
    // A page never written is no position near a turn either; the packet whose low bits are 0 is recorded as the next.
    CHECK(pending.PendingUpTo(0x3000, 1, Turn - 1) == 0);
    pending.Raise(0x4000, 1, Turn, VideoCommon::PendingKind::All);
    CHECK(pending.PendingUpTo(0x4000, 1, Turn - 1) == Turn + 1);
    CHECK(pending.PendingUpTo(0x4000, 1, Turn + 1) == 0);
}

TEST_CASE("pending position: a page dormant across the turn of the u32 is neither pending nor kept", "[page-ledger]") {
    // 10.146 [D] U3/U4: a page last written at packet 10 and left alone for more than half the u32 space. The plain signed
    // distance would read it as after the reference (a wait for a packet long played) and keep it over a newer write.
    PendingPositions pending{24};
    pending.Raise(0x1000, 1, 10, VideoCommon::PendingKind::All);
    const std::uint64_t later = 10 + (Turn >> 1) + 100;
    CHECK(pending.PendingUpTo(0x1000, 1, later) == 0);
    // The declared leftover: a reference just below the next turn of the dormant value (within kSerialWindow) reads it as
    // pending at 10 + 2^32, on the side of waiting, until the reference passes it.
    CHECK(pending.PendingUpTo(0x1000, 1, 10 + Turn - 100) == 10 + Turn);
    CHECK(pending.PendingUpTo(0x1000, 1, 10 + Turn) == 0);
    CHECK(pending.PendingUpTo(0x1000, 1, 10 + Turn - RP::kSerialWindow - 1) == 0);
    pending.Raise(0x1000, 1, later + 1, VideoCommon::PendingKind::All); // the newer packet replaces the dormant one
    CHECK(pending.PendingUpTo(0x1000, 1, later) == later + 1);
    std::atomic<std::uint32_t> slot{10};
    CHECK(RP::RaiseSerial(slot, later));
    CHECK(slot.load() == static_cast<std::uint32_t>(later));
}

TEST_CASE("pending position: a carried report not posted yet reads past Posted()", "[page-ledger]") {
    // 10.146 [D] U3/U4: TryPostQuery accepts a report at Posted() == 40; it rides in the next packet, 41, which is not
    // posted yet. The page reads 41, above Posted(), so a waiter knows it must post before it waits.
    PendingPositions pending{24};
    constexpr std::uint64_t posted = 40;
    pending.Raise(0x7000, 4, posted + 1, VideoCommon::PendingKind::All);
    CHECK(pending.PendingUpTo(0x7000, 4, 38) == posted + 1);
    CHECK(pending.PendingUpTo(0x7000, 4, posted) == posted + 1); // R played every posted packet: still pending
    pending.Raise(0x7000, 4, posted + 1, VideoCommon::PendingKind::All); // the draw that carries it writes the same number
    CHECK(pending.PendingUpTo(0x7000, 4, posted + 1) == 0);
}

TEST_CASE("pending position: only the chunks a write reaches are made; the ledger makes and drops the part",
          "[page-ledger]") {
    PendingPositions pending; // the 34-bit device space: 16 MiB of positions if made at once
    CHECK(pending.ChunksMade() == 0);
    CHECK(pending.PendingUpTo(0, std::uint64_t{1} << 34, 0) == 0); // a read makes none
    CHECK(pending.ChunksMade() == 0);
    pending.Raise(0x1000, 0x10, 1, VideoCommon::PendingKind::All);
    pending.Raise(0x2000, 0x10, 2, VideoCommon::PendingKind::All); // the same chunk
    CHECK(pending.ChunksMade() == 1);
    pending.Raise((std::uint64_t{1} << 34) - 0x1000, 0x10, 3, VideoCommon::PendingKind::All); // the last page
    CHECK(pending.ChunksMade() == 2);
    CHECK(pending.PendingUpTo((std::uint64_t{1} << 34) - 0x1000, 1, 0) == 3);

    PageLedger& ledger = VideoCommon::session_page_ledger;
    ledger.BeginSession();
    CHECK(ledger.Pending() == nullptr);
    (void)ledger.CreateRenderMarks();
    REQUIRE(ledger.Pending() != nullptr);
    ledger.Pending()->Raise(0x5000, 1, 4, VideoCommon::PendingKind::All);
    const std::uint64_t creator_clears = ledger.CreatorClears();
    (void)ledger.CreateRenderMarks(); // a second hand-out with no begin: new, empty, counted once with the marks
    CHECK(ledger.CreatorClears() == creator_clears + 1);
    CHECK(ledger.Pending()->PendingUpTo(0x5000, 1, 0) == 0);
    ledger.BeginSession();
    CHECK(ledger.Pending() == nullptr);
}

TEST_CASE("pending position: a sticky kind per page; a pending use of kind K is kind K and a position after the "
          "reference",
          "[page-ledger]") {
    namespace PK = VideoCommon::PendingKind;
    PendingPositions pending;
    pending.Raise(0x10000, 0x1000, 20, PK::Pool);
    pending.Raise(0x11000, 0x1000, 21, PK::RenderTarget);
    pending.Raise(0x12000, 0x10, 22, PK::Report);
    pending.Raise(0x13000, 0x1000, 23, PK::Blit);
    pending.Raise(0x14000, 0x1000, 24, PK::Image);
    // By kind, each page answers only for the kinds it took.
    CHECK(pending.PendingUpTo(0x10000, 0x5000, 10, PK::Pool) == 20);
    CHECK(pending.PendingUpTo(0x10000, 0x5000, 10, PK::RenderTarget) == 21);
    CHECK(pending.PendingUpTo(0x10000, 0x5000, 10, PK::Report) == 22);
    CHECK(pending.PendingUpTo(0x10000, 0x5000, 10, PK::Blit) == 23);
    CHECK(pending.PendingUpTo(0x10000, 0x5000, 10, PK::Image) == 24);
    CHECK(pending.PendingUpTo(0x10000, 0x5000, 10, PK::RenderTarget | PK::Blit) == 23);
    CHECK(pending.PendingUpTo(0x10000, 0x5000, 10) == 24); // All: every page, as before the kinds
    CHECK(pending.PendingUpTo(0x10000, 0x1000, 10, PK::Report) == 0);
    // The kind is sticky; the position says until when. A played page is not pending whatever its kind.
    CHECK(pending.PendingUpTo(0x10000, 0x1000, 20, PK::Pool) == 0);
    CHECK(pending.HasKind(0x10000, 0x1000, PK::Pool));
    CHECK_FALSE(pending.HasKind(0x10000, 0x1000, PK::Report));
    CHECK(pending.HasKind(0x12000, 4, PK::Report));
    CHECK_FALSE(pending.HasKind(0x20000, 0x1000, PK::All)); // a chunk never made
    // Over-states, never frees early: a page that held a pool and now holds a report waits for the report's packet
    // when asked about pools too (the position is shared).
    pending.Raise(0x10000, 0x10, 30, PK::Report);
    CHECK(pending.PendingUpTo(0x10000, 0x1000, 25, PK::Pool) == 30);
    CHECK(pending.PendingUpTo(0x10000, 0x1000, 25, PK::Report) == 30);
    CHECK(pending.HasKind(0x10000, 0x1000, PK::Pool | PK::Report));
    // A raise across pages sets the kind on each.
    pending.Raise(0x15ff0, 0x20, 40, PK::RenderTarget);
    CHECK(pending.PendingUpTo(0x16000, 1, 0, PK::RenderTarget) == 40);
    CHECK(pending.HasKind(0x16000, 1, PK::RenderTarget));
}

TEST_CASE("live image: a retire raises its pages with the kind Image", "[page-ledger]") {
    namespace PK = VideoCommon::PendingKind;
    VideoCommon::LiveImagePages live;
    PendingPositions pending;
    VideoCommon::LiveImage::LedgerWriter writer{live, pending, [] { return std::uint64_t{9}; }};
    live.Set(0x30000, 0x2000);
    writer.Raise(VideoCommon::LiveImage::PageRun{0x30, 0x31});
    writer.Clear(VideoCommon::LiveImage::PageRun{0x30, 0x31});
    CHECK(pending.PendingUpTo(0x30000, 0x2000, 0, PK::Image) == 9);
    CHECK(pending.PendingUpTo(0x30000, 0x2000, 0, PK::Pool | PK::RenderTarget | PK::Report | PK::Blit) == 0);
}

TEST_CASE("pending position stress: two writers and a reader (ThreadSanitizer)", "[page-ledger]") {
    PendingPositions pending{24};
    std::atomic<bool> stop{false};
    // R (U3) writes older numbers (at most 100); E writes the newest. R also reads.
    std::thread r([&] {
        std::uint64_t packet = 1;
        while (!stop.load(std::memory_order_relaxed)) {
            pending.Raise((packet % 600) << 12, 0x1000, (std::min<std::uint64_t>)(packet / 2 + 1, 100), VideoCommon::PendingKind::All);
            (void)pending.PendingUpTo(0, 600 << 12, packet / 4);
            ++packet;
        }
    });
    for (std::uint64_t packet = 1; packet <= 20000; ++packet) {
        pending.Raise((packet % 600) << 12, 0x2000, packet, VideoCommon::PendingKind::All);
    }
    stop.store(true);
    r.join();
    CHECK(pending.PendingUpTo(0, 600 << 12, 19999) == 20000);
}

// docs/critical-path-study.md 10.140 (U3), 10.142 (U3-B1), 10.147: the live image and the decision "this page is left
// with no image".
namespace {

using VideoCommon::LiveImagePages;
namespace LI = VideoCommon::LiveImage;

constexpr std::uint64_t Bucket = std::uint64_t{1} << 20; ///< the texture cache's table (YUZU_PAGEBITS 20)

std::vector<LI::PageRun> Uncovered(std::span<const LI::Range> leaving, std::span<const LI::Range> staying,
                                   std::span<const LI::Range> incoming = {}) {
    std::vector<LI::PageRun> scratch;
    std::vector<LI::PageRun> runs;
    LI::ForEachUncoveredRun(leaving, staying, incoming, scratch, [&](const LI::PageRun& run) { runs.push_back(run); });
    return runs;
}

bool SameRuns(const std::vector<LI::PageRun>& runs, std::initializer_list<LI::PageRun> expected) {
    return std::equal(runs.begin(), runs.end(), expected.begin(), expected.end(),
                      [](const LI::PageRun& a, const LI::PageRun& b) { return a.first == b.first && a.last == b.last; });
}

/// A sink over the real ledger parts that checks the order of the steps as they happen: when a page goes off, its
/// position is already raised and the incoming image is already live.
struct CheckingSink {
    LiveImagePages& live;
    PendingPositions& pending;
    std::span<const LI::Range> incoming;
    std::uint64_t played; ///< the reference a reader would use
    std::vector<char> steps{};
    bool position_before_clear = true;
    bool incoming_before_clear = true;

    void Set(const LI::Range& range) {
        steps.push_back('S');
        live.Set(range.address, range.size);
    }
    void Raise(const LI::PageRun& run) {
        steps.push_back('R');
        LI::LedgerWriter writer{live, pending, [&] { return played + 1; }};
        writer.Raise(run);
    }
    void Clear(const LI::PageRun& run) {
        steps.push_back('C');
        const std::uint64_t address = run.first << 12;
        const std::uint64_t size = (run.last - run.first + 1) << 12;
        position_before_clear = position_before_clear && pending.PendingUpTo(address, size, played) != 0;
        for (const LI::Range& range : incoming) {
            incoming_before_clear = incoming_before_clear && live.Any(range.address, range.size);
        }
        live.ClearPages(run.first, run.last);
    }
};

} // namespace

TEST_CASE("live image: set, clear by page and read, across words and past the space", "[page-ledger]") {
    LiveImagePages live{24}; // 4096 pages
    CHECK_FALSE(live.Any(0, std::uint64_t{1} << 24));
    live.Set(0x3f800, 0x2000); // pages 0x3f to 0x41: crosses a word of 64 pages
    CHECK(live.Any(0x3f000, 1));
    CHECK(live.Any(0x40000, 1));
    CHECK(live.Any(0x41000, 1));
    CHECK_FALSE(live.Any(0x3e000, 0x1000));
    CHECK_FALSE(live.Any(0x42000, 0x1000));
    CHECK_FALSE(live.Any(0x3f000, 0)); // an empty range touches nothing
    live.ClearPages(0x40, 0x40);
    CHECK(live.Any(0x3f000, 0x1000));
    CHECK_FALSE(live.Any(0x40000, 0x1000));
    CHECK(live.Any(0x41000, 0x1000));
    live.ClearPages(0x3f, 0x41);
    CHECK_FALSE(live.Any(0, std::uint64_t{1} << 24));
    live.Set(0, 0x40000); // pages 0 to 0x3f: one whole word
    CHECK(live.Any(0x3f000, 1));
    CHECK_FALSE(live.Any(0x40000, 1));
    live.Set((std::uint64_t{1} << 24) - 0x1000, 0x3000); // the last page, and past the space: nothing more
    CHECK(live.Any((std::uint64_t{1} << 24) - 0x1000, 1));
    CHECK_FALSE(live.Any(std::uint64_t{1} << 24, 0x1000));
    live.ClearPages(0, 0xfff);
    CHECK_FALSE(live.Any(0, std::uint64_t{1} << 24));
}

TEST_CASE("live image: a neighbour view that touches a page keeps it; the rest of the leaving view goes",
          "[page-ledger]") {
    // The leaving view: pages 0x10 to 0x12. A neighbour covers the second half of page 0x12 and page 0x13; another ends
    // in the first half of page 0x10.
    const std::array<LI::Range, 1> leaving{LI::Range{0x10000, 0x3000}};
    const std::array<LI::Range, 2> staying{LI::Range{0x12800, 0x1800}, LI::Range{0xf000, 0x1400}};
    CHECK(SameRuns(Uncovered(leaving, staying), {LI::PageRun{0x11, 0x11}}));
    // With no neighbour, every page of the view goes, as one run.
    CHECK(SameRuns(Uncovered(leaving, {}), {LI::PageRun{0x10, 0x12}}));
    // A neighbour inside the view splits it.
    const std::array<LI::Range, 1> inside{LI::Range{0x11100, 0x10}};
    CHECK(SameRuns(Uncovered(leaving, inside), {LI::PageRun{0x10, 0x10}, LI::PageRun{0x12, 0x12}}));
    // A view of the same pages stays: nothing goes.
    CHECK(Uncovered(leaving, leaving).empty());
    // An empty view leaves nothing and covers nothing.
    const std::array<LI::Range, 1> empty{LI::Range{0x11000, 0}};
    CHECK(Uncovered(empty, {}).empty());
    CHECK(SameRuns(Uncovered(leaving, empty), {LI::PageRun{0x10, 0x12}}));
}

TEST_CASE("live image: the same page in two buckets of the cache's table", "[page-ledger]") {
    // The leaving view crosses the 1 MiB boundary of the cache's table; the staying views come from both buckets, and a
    // view that crosses it too is listed in both (it arrives twice).
    const std::uint64_t edge = 3 * Bucket;
    const std::array<LI::Range, 1> leaving{LI::Range{edge - 0x2000, 0x4000}}; // two pages on each side
    const LI::Range crossing{edge - 0x1000, 0x2000};                          // one page on each side of the edge
    const std::array<LI::Range, 2> staying{crossing, crossing};
    const std::uint64_t first = (edge >> 12) - 2;
    CHECK(SameRuns(Uncovered(leaving, staying), {LI::PageRun{first, first}, LI::PageRun{first + 3, first + 3}}));
    // A staying view only in the far bucket covers the far side only.
    const std::array<LI::Range, 1> far{LI::Range{edge, 0x2000}};
    CHECK(SameRuns(Uncovered(leaving, far), {LI::PageRun{first, first + 1}}));
}

TEST_CASE("live image: a sparse image is live by segment, and leaves by segment", "[page-ledger]") {
    LiveImagePages live{24};
    PendingPositions pending{24};
    LI::LedgerWriter writer{live, pending, [] { return std::uint64_t{41}; }};
    // A sparse image of 0x4000 bytes in two segments that translate to unrelated device pages.
    const LI::Range contiguous{0x20000, 0x4000};
    const std::array<LI::Range, 2> segments{LI::Range{0x20000, 0x2000}, LI::Range{0x90000, 0x2000}};
    LI::ForEachImageRange(contiguous, true, segments, [&](const LI::Range& range) { writer.Set(range); });
    CHECK(live.Any(0x20000, 0x2000));
    CHECK(live.Any(0x90000, 0x1000));
    CHECK(live.Any(0x91000, 0x1000));
    CHECK_FALSE(live.Any(0x22000, 0x2000)); // past the first segment: not the image's
    // A plain image takes its contiguous range.
    LI::ForEachImageRange(LI::Range{0x50000, 0x1000}, false, segments,
                          [&](const LI::Range& range) { writer.Set(range); });
    CHECK(live.Any(0x50000, 1));
    // It leaves by segment: both go, the position on each.
    std::vector<LI::PageRun> scratch;
    LI::Retire(writer, segments, {}, {}, scratch);
    CHECK_FALSE(live.Any(0x20000, 0x2000));
    CHECK_FALSE(live.Any(0x90000, 0x2000));
    CHECK(pending.PendingUpTo(0x91000, 1, 40) == 41);
    CHECK(pending.PendingUpTo(0x20000, 1, 40) == 41);
    CHECK(pending.PendingUpTo(0x22000, 0x2000, 40) == 0);
    CHECK(live.Any(0x50000, 1));
}

TEST_CASE("live image: the position is raised before the bit goes, and a swap sets the new image first",
          "[page-ledger]") {
    LiveImagePages live{24};
    PendingPositions pending{24};
    // The old image at pages 0x30 to 0x33 is replaced by a new one at pages 0x32 to 0x35 (JoinImages: the new image is
    // not in the cache's table while the overlaps leave).
    live.Set(0x30000, 0x4000);
    const std::array<LI::Range, 1> leaving{LI::Range{0x30000, 0x4000}};
    const std::array<LI::Range, 1> incoming{LI::Range{0x32000, 0x4000}};
    CheckingSink sink{live, pending, incoming, 20};
    std::vector<LI::PageRun> scratch;
    LI::Retire(sink, leaving, {}, incoming, scratch); // PostedPublished() == 20: the caller gives 21
    CHECK(sink.position_before_clear);
    CHECK(sink.incoming_before_clear);
    CHECK(sink.steps == std::vector<char>{'S', 'R', 'C'});
    CHECK_FALSE(live.Any(0x30000, 0x2000));
    CHECK(live.Any(0x32000, 0x4000)); // the pages both images hold never went off
    CHECK(pending.PendingUpTo(0x30000, 0x2000, 20) == 21);
    CHECK(pending.PendingUpTo(0x32000, 0x4000, 20) == 0); // nor took a position
    CHECK(pending.PendingUpTo(0x30000, 0x2000, 21) == 0); // R past the position: free
}

TEST_CASE("live image: the ledger makes the bits with the marks and drops them at a begin", "[page-ledger]") {
    PageLedger& ledger = VideoCommon::session_page_ledger;
    ledger.BeginSession();
    CHECK(ledger.LiveImages() == nullptr);
    (void)ledger.CreateRenderMarks();
    REQUIRE(ledger.LiveImages() != nullptr);
    ledger.LiveImages()->Set(0x5000, 1);
    (void)ledger.CreateRenderMarks(); // a second hand-out with no begin: new and empty
    REQUIRE(ledger.LiveImages() != nullptr);
    CHECK_FALSE(ledger.LiveImages()->Any(0x5000, 1));
    ledger.BeginSession();
    CHECK(ledger.LiveImages() == nullptr);
}

TEST_CASE("retire position: 0 with no source, the published post counter + 1 with one, 0 again after a begin",
          "[page-ledger]") {
    PageLedger& ledger = VideoCommon::session_page_ledger;
    ledger.BeginSession();
    CHECK(ledger.RetirePosition() == 0); // no render thread: no posted packet to cover
    std::atomic<std::uint64_t> posted_published{41};
    ledger.SetRetireSource(&posted_published);
    CHECK(ledger.RetirePosition() == 42); // the packet the back may be building after the last one published
    posted_published.store(99, std::memory_order_release);
    CHECK(ledger.RetirePosition() == 100); // read at the call, not kept
    ledger.SetRetireSource(nullptr); // the rasterizer stops the render thread
    CHECK(ledger.RetirePosition() == 0);
    ledger.SetRetireSource(&posted_published);
    ledger.BeginSession(); // a session that ends without the rasterizer's clear: the begin drops the source
    CHECK(ledger.RetirePosition() == 0);
}

TEST_CASE("live image stress: the writer retires while a reader reads the bit, then the position (ThreadSanitizer)",
          "[page-ledger]") {
    LiveImagePages live{24};
    PendingPositions pending{24};
    std::atomic<bool> stop{false};
    std::atomic<std::uint64_t> uncovered{0};
    live.Set(0, 64 << 12);
    // The reader, in the consumers' order: a page with no bit must show the position raised before the bit went.
    std::thread reader([&] {
        while (!stop.load(std::memory_order_relaxed)) {
            for (std::uint64_t page = 0; page < 64; ++page) {
                if (!live.Any(page << 12, 1) && pending.PendingUpTo(page << 12, 1, 0) == 0) {
                    uncovered.fetch_add(1, std::memory_order_relaxed);
                }
            }
        }
    });
    std::vector<LI::PageRun> scratch;
    for (std::uint64_t round = 1; round <= 2000; ++round) {
        const std::uint64_t page = round % 64;
        const std::array<LI::Range, 1> leaving{LI::Range{page << 12, 0x1000}};
        const std::array<LI::Range, 1> incoming{LI::Range{page << 12, 0x1000}};
        const std::span<const LI::Range> swap = (round % 2) != 0 ? std::span<const LI::Range>{incoming}
                                                                  : std::span<const LI::Range>{};
        LI::LedgerWriter writer{live, pending, [round] { return round; }};
        LI::Retire(writer, leaving, {}, swap, scratch);
        writer.Set(LI::Range{page << 12, 0x1000});
    }
    stop.store(true);
    reader.join();
    CHECK(uncovered.load() == 0);
}

// docs/critical-path-study.md 10.140 (U3) with 10.151: the texture cache's calls (LiveImage::Arrive and Leave) over a
// model of its registration, the cases of 10.150's findings.

namespace {

/// The texture cache's registration as TextureCache::LiveImageTable shows it: per image its contiguous range (written
/// once, as ImageBase's constructor does), the segments its register recorded (sparse_views) and the GPU mapping now
/// (ForEachSparseSegment), which a remap changes; the table lists the views of the registered images by 1 MiB bucket.
struct ModelCache {
    struct Image {
        LI::Range contiguous;
        bool sparse = false;
        std::vector<LI::Range> now{};
        std::vector<LI::Range> recorded{};
        bool registered = false;
    };
    std::vector<Image> images;

    [[nodiscard]] bool Sparse(int id) const {
        return images[static_cast<std::size_t>(id)].sparse;
    }
    [[nodiscard]] LI::Range Contiguous(int id) const {
        return images[static_cast<std::size_t>(id)].contiguous;
    }
    template <class Visit>
    void ForEachRecordedSegment(int id, Visit&& visit) const {
        for (const LI::Range& segment : images[static_cast<std::size_t>(id)].recorded) {
            visit(segment);
        }
    }
    template <class Visit>
    void ForEachSegmentNow(int id, Visit&& visit) const {
        for (const LI::Range& segment : images[static_cast<std::size_t>(id)].now) {
            visit(segment);
        }
    }
    template <class Visit>
    void ForEachViewInBuckets(const LI::Range& range, Visit&& visit) const {
        const std::uint64_t first = range.address / Bucket;
        const std::uint64_t last = (range.address + range.size - 1) / Bucket;
        for (std::size_t id = 0; id < images.size(); ++id) {
            const Image& image = images[id];
            if (!image.registered) {
                continue;
            }
            const auto list = [&](const LI::Range& view) {
                if (view.address / Bucket <= last && (view.address + view.size - 1) / Bucket >= first) {
                    visit(view, static_cast<int>(id));
                }
            };
            if (image.sparse) {
                std::for_each(image.recorded.begin(), image.recorded.end(), list);
            } else {
                list(image.contiguous);
            }
        }
    }

    /// RegisterImage: the segments are recorded from the mapping now, then the image arrives.
    void Register(PageLedger& ledger, int id, LI::Scratch& scratch) {
        Image& image = images[static_cast<std::size_t>(id)];
        image.recorded = image.sparse ? image.now : std::vector<LI::Range>{};
        image.registered = true;
        std::vector<LI::Range> out;
        LI::Arrive(ledger, *this, id, true, scratch, out);
    }
    /// UnregisterImage: the image leaves while the table still lists it, then the table forgets it.
    void Unregister(PageLedger& ledger, int id, LI::Scratch& scratch, std::span<const LI::Range> incoming = {}) {
        LI::Leave(ledger, *this, id, incoming, scratch);
        images[static_cast<std::size_t>(id)].registered = false;
    }
};

/// The session ledger with its live bits and pending positions, and a render channel whose last published post is
/// `posted`: the retire position is posted + 1.
struct LiveLedger {
    PageLedger& ledger = VideoCommon::session_page_ledger;
    std::atomic<std::uint64_t> posted_published;

    explicit LiveLedger(std::uint64_t posted) : posted_published{posted} {
        ledger.BeginSession();
        (void)ledger.CreateRenderMarks();
        ledger.SetRetireSource(&posted_published);
    }
    ~LiveLedger() {
        ledger.BeginSession();
    }
    LiveLedger(const LiveLedger&) = delete;
    LiveLedger& operator=(const LiveLedger&) = delete;

    [[nodiscard]] bool Live(std::uint64_t address, std::uint64_t size = 1) const {
        return ledger.LiveImages()->Any(address, size);
    }
    /// The position a reader that played nothing finds.
    [[nodiscard]] std::uint64_t Position(std::uint64_t address, std::uint64_t size = 1) const {
        return ledger.Pending()->PendingUpTo(address, size, 0);
    }
};

ModelCache::Image Plain(std::uint64_t address, std::uint64_t size) {
    return ModelCache::Image{LI::Range{address, size}};
}
ModelCache::Image Sparse(std::uint64_t address, std::uint64_t size, std::vector<LI::Range> now) {
    return ModelCache::Image{LI::Range{address, size}, true, std::move(now)};
}

} // namespace

TEST_CASE("texture cache live image: a plain image is live by the range it registered with, and leaves with the "
          "retire position",
          "[page-ledger]") {
    LiveLedger state{41};
    ModelCache cache;
    // 10.150: the address is written only by ImageBase's constructor; the mapping now is not the plain image's range.
    ModelCache::Image image = Plain(0x10000, 0x3000);
    image.now = {LI::Range{0x90000, 0x1000}};
    cache.images.push_back(image);
    LI::Scratch scratch;
    cache.Register(state.ledger, 0, scratch);
    CHECK(state.Live(0x10000, 0x3000));
    CHECK_FALSE(state.Live(0x90000));
    CHECK(state.Position(0x10000, 0x3000) == 0);
    cache.Unregister(state.ledger, 0, scratch);
    for (std::uint64_t page = 0x10000; page < 0x13000; page += 0x1000) {
        CHECK_FALSE(state.Live(page));
        CHECK(state.Position(page) == 42); // PostedPublished() + 1
    }
    CHECK(state.Position(0x90000) == 0);
    CHECK(state.Position(0xf000) == 0);
    CHECK(state.Position(0x13000) == 0);
}

TEST_CASE("texture cache live image: a remapped sparse image stays live by its recorded segments until it leaves, and "
          "leaves by them",
          "[page-ledger]") {
    LiveLedger state{7};
    ModelCache cache;
    // Two segments on unrelated device pages, far from the contiguous range from the first one.
    cache.images.push_back(Sparse(0x200000, 0x8000, {LI::Range{0x200000, 0x1000}, LI::Range{0x5000000, 0x2000}}));
    LI::Scratch scratch;
    cache.Register(state.ledger, 0, scratch);
    CHECK(state.Live(0x200000));
    CHECK(state.Live(0x5001000));
    CHECK_FALSE(state.Live(0x201000)); // the contiguous range past the first segment is not the image's
    // 10.150: UnmapGPUMemory only marks the image Remapped; the GPU now maps other pages there, and the image keeps
    // its pages live (the side of waiting) until it leaves.
    cache.images[0].now = {LI::Range{0x7000000, 0x3000}};
    CHECK(state.Live(0x200000));
    CHECK(state.Live(0x5000000, 0x2000));
    cache.Unregister(state.ledger, 0, scratch);
    // It leaves by the segments its register recorded (sparse_views), not by the mapping now.
    CHECK_FALSE(state.Live(0x200000));
    CHECK_FALSE(state.Live(0x5000000, 0x2000));
    CHECK(state.Position(0x200000) == 8);
    CHECK(state.Position(0x5000000) == 8);
    CHECK(state.Position(0x5001000) == 8);
    CHECK(state.Position(0x7000000, 0x3000) == 0);
}

TEST_CASE("texture cache live image: a view another image keeps in the same bucket holds its pages", "[page-ledger]") {
    LiveLedger state{100};
    ModelCache cache;
    cache.images.push_back(Plain(0x400000, 0x4000)); // leaves
    cache.images.push_back(Plain(0x402800, 0x2000)); // touches pages 0x402 to 0x404
    LI::Scratch scratch;
    cache.Register(state.ledger, 0, scratch);
    cache.Register(state.ledger, 1, scratch);
    cache.Unregister(state.ledger, 0, scratch);
    CHECK_FALSE(state.Live(0x400000, 0x2000));
    CHECK(state.Position(0x400000, 0x2000) == 101);
    CHECK(state.Live(0x402000, 0x2000)); // the other image's pages stay live, with no position
    CHECK(state.Position(0x402000, 0x2000) == 0);
}

TEST_CASE("texture cache live image: the image that leaves is not its own staying view", "[page-ledger]") {
    LiveLedger state{5};
    ModelCache cache;
    cache.images.push_back(Plain(0x600000, 0x2000));
    LI::Scratch scratch;
    cache.Register(state.ledger, 0, scratch);
    cache.Unregister(state.ledger, 0, scratch);
    CHECK_FALSE(state.Live(0x600000, 0x2000));
    CHECK(state.Position(0x600000, 0x2000) == 6);
}

TEST_CASE("texture cache live image: JoinImages' new image is live before the overlaps leave, and holds the pages it "
          "shares with them",
          "[page-ledger]") {
    LiveLedger state{30};
    ModelCache cache;
    cache.images.push_back(Plain(0x800000, 0x4000)); // the overlap
    cache.images.push_back(Plain(0x802000, 0x4000)); // the image JoinImages makes, not registered yet
    LI::Scratch scratch;
    cache.Register(state.ledger, 0, scratch);
    // 10.150: the new image arrives before the loop over the overlaps (not registered: not in the table yet).
    std::vector<LI::Range> incoming;
    LI::Arrive(state.ledger, cache, 1, false, scratch, incoming);
    REQUIRE(incoming.size() == 1);
    CHECK(state.Live(0x804000, 0x2000));
    cache.Unregister(state.ledger, 0, scratch, incoming);
    CHECK_FALSE(state.Live(0x800000, 0x2000));
    CHECK(state.Position(0x800000, 0x2000) == 31);
    CHECK(state.Live(0x802000, 0x2000)); // shared with the new image: never left with no image
    CHECK(state.Position(0x802000, 0x2000) == 0);
    cache.Register(state.ledger, 1, scratch);
    CHECK(state.Live(0x802000, 0x4000));
}

TEST_CASE("texture cache live image: a sparse image JoinImages makes arrives by its mapping now", "[page-ledger]") {
    LiveLedger state{30};
    ModelCache cache;
    cache.images.push_back(Sparse(0xa00000, 0x8000, {LI::Range{0xa00000, 0x1000}, LI::Range{0x6000000, 0x1000}}));
    LI::Scratch scratch;
    std::vector<LI::Range> incoming;
    LI::Arrive(state.ledger, cache, 0, false, scratch, incoming);
    CHECK(incoming.size() == 2);
    CHECK(state.Live(0xa00000));
    CHECK(state.Live(0x6000000));
    CHECK_FALSE(state.Live(0xa01000));
}

TEST_CASE("texture cache live image: a sparse image remapped between JoinImages' arrival and its register drops the "
          "preliminary pages no view holds",
          "[page-ledger]") {
    // 10.159 [D] of U3 (10.163): the preliminary arrival goes by the mapping then, RegisterImage records the mapping now.
    LiveLedger state{60};
    ModelCache cache;
    cache.images.push_back(Plain(0x6100000, 0x1000)); // another image on a page the preliminary mapping reaches
    cache.images.push_back(
        Sparse(0xb00000, 0x8000, {LI::Range{0xb00000, 0x1000}, LI::Range{0x6100000, 0x3000}}));
    LI::Scratch scratch;
    cache.Register(state.ledger, 0, scratch);
    std::vector<LI::Range> preliminary;
    LI::Arrive(state.ledger, cache, 1, false, scratch, preliminary);
    CHECK(state.Live(0x6101000, 0x2000));
    cache.images[1].now = {LI::Range{0xb00000, 0x1000}, LI::Range{0x7000000, 0x1000}}; // a remap in between
    cache.Register(state.ledger, 1, scratch);
    const std::uint64_t epoch = state.ledger.RetireEpoch();
    LI::DropLeftover(state.ledger, cache, preliminary, scratch);
    CHECK(state.ledger.RetireEpoch() == epoch + 2);
    CHECK_FALSE(state.Live(0x6101000, 0x2000)); // held by no registered view: off, with the retire position
    CHECK(state.Position(0x6101000) == 61);
    CHECK(state.Position(0x6102000) == 61);
    CHECK(state.Live(0x6100000)); // the other image's page stays, with no position
    CHECK(state.Position(0x6100000) == 0);
    CHECK(state.Live(0xb00000)); // the segment both mappings share
    CHECK(state.Position(0xb00000) == 0);
    CHECK(state.Live(0x7000000)); // the recorded segment
    // Coverage: the same mapping both times leaves nothing, and moves no epoch.
    LI::DropLeftover(state.ledger, cache, std::vector<LI::Range>{LI::Range{0xb00000, 0x1000}}, scratch);
    CHECK(state.ledger.RetireEpoch() == epoch + 2);
    CHECK(state.Live(0xb00000));
}

TEST_CASE("texture cache live image: with no retire source the page goes off and takes no position; with no live bits "
          "the calls do nothing",
          "[page-ledger]") {
    LiveLedger state{50};
    ModelCache cache;
    cache.images.push_back(Plain(0xc00000, 0x1000));
    LI::Scratch scratch;
    cache.Register(state.ledger, 0, scratch);
    state.ledger.SetRetireSource(nullptr); // the render thread stopped: R played every posted packet
    cache.Unregister(state.ledger, 0, scratch);
    CHECK_FALSE(state.Live(0xc00000));
    CHECK(state.Position(0xc00000) == 0);
    state.ledger.BeginSession(); // render_thread off: no live bits
    std::vector<LI::Range> out{LI::Range{1, 1}};
    LI::Arrive(state.ledger, cache, 0, true, scratch, out);
    CHECK(out.empty());
    cache.Unregister(state.ledger, 0, scratch);
    CHECK(state.ledger.LiveImages() == nullptr);
}

// docs/critical-path-study.md 10.145 (UB1): the owner "uniform keep" and its page index.

namespace {

using VideoCommon::UniformKeepPages;
using Answer = UniformKeepPages::Answer;
using SlotMask = UniformKeepPages::SlotMask;

SlotMask Slots(std::initializer_list<std::size_t> slots) {
    SlotMask mask{};
    for (const std::size_t slot : slots) {
        mask[slot / 64] |= std::uint64_t{1} << (slot % 64);
    }
    return mask;
}

/// The index's answer for a range, with the slots it names.
std::pair<Answer, SlotMask> Ask(const UniformKeepPages& keeps, std::uint64_t address, std::uint64_t size) {
    SlotMask out{};
    const Answer answer = keeps.Candidates(address, size, out);
    return {answer, out};
}

} // namespace

TEST_CASE("uniform keep owner: a keep owns every page it touches, and only those", "[page-ledger]") {
    UniformKeepPages keeps{24}; // 4096 pages
    CHECK_FALSE(keeps.MayHold(0, std::uint64_t{1} << 24));
    keeps.Add(3, 0x10800, 0x1000); // pages 0x10 and 0x11
    CHECK(keeps.MayHold(0x10000, 1));
    CHECK(keeps.MayHold(0x11fff, 1));
    CHECK_FALSE(keeps.MayHold(0x12000, 0x1000));
    CHECK_FALSE(keeps.MayHold(0xf000, 0x1000));
    CHECK_FALSE(keeps.MayHold(0x10000, 0)); // an empty range touches nothing
    CHECK(Ask(keeps, 0x10000, 4) == std::pair{Answer::Some, Slots({3})});
    CHECK(Ask(keeps, 0x11000, 0x1000) == std::pair{Answer::Some, Slots({3})});
    CHECK(Ask(keeps, 0x12000, 0x1000) == std::pair{Answer::None, SlotMask{}});
    CHECK(Ask(keeps, 0x0, 0x10000) == std::pair{Answer::None, SlotMask{}});
    // A write over the whole space, and one that wraps past the end of the address space, still find it.
    CHECK(Ask(keeps, 0, std::uint64_t{1} << 24) == std::pair{Answer::Some, Slots({3})});
    CHECK(Ask(keeps, 0x10000, ~std::uint64_t{0}) == std::pair{Answer::Some, Slots({3})});
    CHECK(keeps.Pages() == 2);
    keeps.Remove(3);
    CHECK_FALSE(keeps.MayHold(0, std::uint64_t{1} << 24));
    CHECK(keeps.Pages() == 0);
    keeps.Remove(3); // a slot with no keep: nothing
    CHECK(keeps.Pages() == 0);
}

TEST_CASE("uniform keep owner: a page two keeps share stays owned until the last one ends", "[page-ledger]") {
    UniformKeepPages keeps{24};
    keeps.Add(3, 0x20000, 0x100);   // page 0x20
    keeps.Add(130, 0x20f00, 0x200); // pages 0x20 and 0x21, in the third word of the mask
    CHECK(Ask(keeps, 0x20000, 1) == std::pair{Answer::Some, Slots({3, 130})});
    CHECK(Ask(keeps, 0x21000, 1) == std::pair{Answer::Some, Slots({130})});
    keeps.Remove(3);
    CHECK(keeps.MayHold(0x20000, 1));
    CHECK(Ask(keeps, 0x20000, 1) == std::pair{Answer::Some, Slots({130})});
    keeps.Add(3, 0x20000, 0x100);
    keeps.Remove(130);
    CHECK(Ask(keeps, 0x20000, 1) == std::pair{Answer::Some, Slots({3})});
    CHECK_FALSE(keeps.MayHold(0x21000, 0x1000));
    keeps.Remove(3);
    CHECK_FALSE(keeps.MayHold(0x20000, 0x2000));
}

TEST_CASE("uniform keep owner: a slot published again leaves its old pages; a zero-sized keep owns none",
          "[page-ledger]") {
    UniformKeepPages keeps{24};
    keeps.Add(7, 0x30000, 0x1000);
    keeps.Add(7, 0x50000, 0x1000); // the same slot, a new address: the old page is free
    CHECK_FALSE(keeps.MayHold(0x30000, 0x1000));
    CHECK(Ask(keeps, 0x50000, 1) == std::pair{Answer::Some, Slots({7})});
    keeps.Add(7, 0x60000, 0); // a zero-sized keep meets no write
    CHECK_FALSE(keeps.MayHold(0, std::uint64_t{1} << 24));
    CHECK_FALSE(keeps.Lost());
}

TEST_CASE("uniform keep owner: a full table, a range past the space or an unknown slot answer doubt until Clear",
          "[page-ledger]") {
    UniformKeepPages keeps{24};
    keeps.Add(1, 0x1000, 0x1000);
    // More pages than the table holds: the index cannot name them all.
    keeps.Add(2, 0x100000, (UniformKeepPages::kMaxPages + 1) << 12);
    CHECK(keeps.Lost());
    CHECK(keeps.MayHold(0x0, 1)); // even where no keep is: in doubt, the caller sweeps
    CHECK(Ask(keeps, 0xfff000, 1).first == Answer::Doubt);
    keeps.Clear();
    CHECK_FALSE(keeps.Lost());
    CHECK_FALSE(keeps.MayHold(0, std::uint64_t{1} << 24));
    CHECK(keeps.Pages() == 0);
    // Past the space (24 bits here).
    keeps.Add(4, (std::uint64_t{1} << 24) - 0x1000, 0x2000);
    CHECK(Ask(keeps, 0, 1).first == Answer::Doubt);
    keeps.Clear();
    CHECK(Ask(keeps, 0, std::uint64_t{1} << 24) == std::pair{Answer::None, SlotMask{}});
    // A slot the mask cannot hold.
    keeps.Add(UniformKeepPages::kSlots, 0x1000, 0x1000);
    CHECK(keeps.MayHold(0x900000, 1));
    keeps.Clear();
    // After a Clear the table takes keeps again as new.
    keeps.Add(9, 0x7000, 0x10);
    CHECK(Ask(keeps, 0x7000, 1) == std::pair{Answer::Some, Slots({9})});
    CHECK(keeps.Pages() == 1);
}

TEST_CASE("uniform keep owner: random keeps against a plain model, page by page", "[page-ledger]") {
    // Many keeps over few pages: the table's chains and the shift on removal are exercised; every page and some ranges
    // are compared with the model after each step.
    UniformKeepPages keeps{24};
    constexpr std::pair<std::uint64_t, std::uint64_t> none{~std::uint64_t{0}, 0}; // meets no range
    std::array<std::pair<std::uint64_t, std::uint64_t>, UniformKeepPages::kSlots> model{}; // first and last page
    model.fill(none);
    std::uint64_t seed = 0x1234567;
    const auto next = [&seed] {
        seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
        return seed >> 33;
    };
    const auto expected = [&](std::uint64_t first_page, std::uint64_t last_page) {
        SlotMask mask{};
        for (std::size_t slot = 0; slot < model.size(); ++slot) {
            if (model[slot].first <= last_page && first_page <= model[slot].second) {
                mask[slot / 64] |= std::uint64_t{1} << (slot % 64);
            }
        }
        return mask;
    };
    std::size_t mismatches = 0;
    for (int step = 0; step < 3000; ++step) {
        const std::size_t slot = next() % UniformKeepPages::kSlots;
        const std::uint64_t op = next() % 16;
        if (step % 500 == 499) { // every keep ends, as at a frame tick
            keeps.Clear();
            model.fill(none);
        } else if (op < 5) {
            keeps.Remove(slot);
            model[slot] = none;
        } else {
            const std::uint64_t address = (next() % 300) * 0x1000 + (next() % 0x1000);
            const std::uint64_t size = 1 + next() % 0x3000;
            keeps.Add(slot, address, size);
            model[slot] = {address >> 12, (address + size - 1) >> 12};
        }
        REQUIRE_FALSE(keeps.Lost());
        for (std::uint64_t page = 0; page < 304; ++page) {
            const SlotMask want = expected(page, page);
            const auto [answer, got] = Ask(keeps, page << 12, 1);
            const bool any = want != SlotMask{};
            if (got != want || answer != (any ? Answer::Some : Answer::None) || keeps.MayHold(page << 12, 1) != any) {
                ++mismatches;
            }
        }
        const std::uint64_t first = next() % 300;
        const std::uint64_t pages = 1 + next() % 70; // across words of the bits
        const SlotMask want = expected(first, first + pages - 1);
        if (Ask(keeps, first << 12, pages << 12).second != want) {
            ++mismatches;
        }
    }
    CHECK(mismatches == 0);
}

TEST_CASE("uniform keep owner: the ledger makes it once, clears it at a begin and at a second hand-out",
          "[page-ledger]") {
    PageLedger& ledger = VideoCommon::session_page_ledger;
    ledger.BeginSession();
    UniformKeepPages* const keeps = ledger.AttachUniformKeepPages();
    REQUIRE(keeps != nullptr);
    CHECK(ledger.UniformKeeps() == keeps);
    keeps->Add(5, 0x9000, 0x10);
    const std::uint64_t clears = ledger.CreatorClears();
    ledger.BeginSession(); // the lifecycle clears it; the next hand-out is fresh
    CHECK(ledger.UniformKeeps() == keeps);
    CHECK_FALSE(keeps->MayHold(0x9000, 1));
    keeps->Add(5, 0x9000, 0x10);
    ledger.BeginSession();
    CHECK(ledger.AttachUniformKeepPages() == keeps);
    CHECK(ledger.CreatorClears() == clears);
    CHECK_FALSE(keeps->MayHold(0x9000, 1));
    keeps->Add(5, 0x9000, 0x10);
    CHECK(ledger.AttachUniformKeepPages() == keeps); // no begin in between: the hand-out clears it, counted
    CHECK(ledger.CreatorClears() == clears + 1);
    CHECK_FALSE(keeps->MayHold(0x9000, 1));
    ledger.BeginSession();
}

TEST_CASE("uniform keep owner: a table near its limit finds every page after half the keeps end", "[page-ledger]") {
    // 192 keeps of 10 pages each, scattered over the whole 34-bit space: 1920 pages, the table near its limit, so many
    // pages sit in probe chains and removing one must shift the chain back for the next lookups.
    UniformKeepPages keeps;
    constexpr std::uint64_t PagesPerKeep = 10;
    std::array<std::uint64_t, UniformKeepPages::kSlots> start{};
    std::uint64_t seed = 0x9e3779b9;
    for (std::size_t slot = 0; slot < UniformKeepPages::kSlots; ++slot) {
        seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
        start[slot] = ((seed >> 30) % ((std::uint64_t{1} << 22) / 16)) * 16; // apart: no two keeps share a page
        keeps.Add(slot, start[slot] << 12, PagesPerKeep * 0x1000);
    }
    REQUIRE_FALSE(keeps.Lost());
    CHECK(keeps.Pages() == UniformKeepPages::kSlots * PagesPerKeep);
    for (std::size_t slot = 1; slot < UniformKeepPages::kSlots; slot += 2) {
        keeps.Remove(slot);
    }
    std::size_t wrong = 0;
    for (std::size_t slot = 0; slot < UniformKeepPages::kSlots; ++slot) {
        for (std::uint64_t page = start[slot]; page < start[slot] + PagesPerKeep; ++page) {
            const auto [answer, got] = Ask(keeps, page << 12, 1);
            const bool live = slot % 2 == 0;
            if (got != (live ? Slots({slot}) : SlotMask{}) || answer != (live ? Answer::Some : Answer::None)) {
                ++wrong;
            }
        }
    }
    CHECK(wrong == 0);
    CHECK(keeps.Pages() == UniformKeepPages::kSlots / 2 * PagesPerKeep);
}

// docs/critical-path-study.md 10.145 (UB1): the decision of uniform_keep_index for one write, over keeps kept as the
// buffer cache keeps them (address, size, live) and the owner they were published to.

namespace {

namespace UKI = VideoCommon::UniformKeepIndex;

struct Keep {
    std::uint64_t address{};
    std::uint32_t size{};
    bool kept{};
};

/// The keeps and their owner, published and ended together, as BufferCache::SetUniformKeep and NoteUniformWrite do.
struct Keeps {
    static constexpr std::size_t Slots = 160; // the buffer cache's: 5 stages of 32
    UniformKeepPages owner{24};
    std::array<Keep, Slots> keeps{};

    void Set(std::size_t slot, std::uint64_t address, std::uint32_t size) {
        keeps[slot] = Keep{address, size, true};
        owner.Add(slot, address, size);
    }
    /// The buffer cache's test: the slot's keep is live and the write's bytes meet it.
    auto Overlaps(std::uint64_t address, std::uint64_t size) const {
        return [this, address, end = address + size](std::size_t slot) {
            const Keep& keep = keeps[slot];
            return keep.kept && keep.address < end && address < keep.address + keep.size;
        };
    }
    UKI::Decision Write(UKI::Mode mode, std::uint64_t address, std::uint64_t size) {
        const UKI::Decision decision = UKI::Decide(mode, owner, address, size, Slots, Overlaps(address, size));
        UKI::ForEachSlot(decision.ended, [&](std::size_t slot) {
            keeps[slot].kept = false;
            owner.Remove(slot);
        });
        return decision;
    }
};

} // namespace

TEST_CASE("uniform keep index: page ends the keeps whose bytes the write meets, found by its pages", "[page-ledger]") {
    Keeps keeps;
    keeps.Set(2, 0x10000, 0x100);   // stage 0, page 0x10
    keeps.Set(37, 0x10800, 0x100);  // stage 1, the same page, other bytes
    keeps.Set(150, 0x11000, 0x200); // stage 4, page 0x11
    // A write on the bytes of slot 37 only: slot 2 shares the page and stays, as the sweep leaves it.
    UKI::Decision decision = keeps.Write(UKI::Mode::Page, 0x10880, 4);
    CHECK(decision.answer == Answer::Some);
    CHECK_FALSE(decision.swept);
    CHECK(decision.ended == Slots({37}));
    CHECK(keeps.keeps[2].kept);
    CHECK_FALSE(keeps.keeps[37].kept);
    // A write over no keep's page: the owner says none and nothing is tested.
    decision = keeps.Write(UKI::Mode::Page, 0x40000, 0x1000);
    CHECK(decision.answer == Answer::None);
    CHECK(decision.ended == SlotMask{});
    // A write across both pages ends both keeps it meets.
    decision = keeps.Write(UKI::Mode::Page, 0x10000, 0x2000);
    CHECK(decision.ended == Slots({2, 150}));
    CHECK_FALSE(keeps.owner.MayHold(0, std::uint64_t{1} << 24));
}

TEST_CASE("uniform keep index: in doubt, page sweeps every slot", "[page-ledger]") {
    Keeps keeps;
    keeps.Set(5, 0x20000, 0x100);
    keeps.owner.Add(UniformKeepPages::kSlots, 0, 1); // a slot the owner cannot name: lost
    const UKI::Decision decision = keeps.Write(UKI::Mode::Page, 0x20000, 4);
    CHECK(decision.answer == Answer::Doubt);
    CHECK(decision.swept);
    CHECK(decision.ended == Slots({5}));
}

TEST_CASE("uniform keep index: page and sweep end the same keeps, write after write", "[page-ledger]") {
    // Two copies of the same keeps; one is written under sweep and the other under page, and they must stay equal.
    Keeps sweep;
    Keeps page;
    std::uint64_t seed = 0xabcdef;
    const auto next = [&seed] {
        seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
        return seed >> 33;
    };
    std::size_t differ = 0;
    std::size_t ended = 0;
    for (int step = 0; step < 4000; ++step) {
        if (next() % 2 == 0) {
            const std::size_t slot = next() % Keeps::Slots;
            const std::uint64_t address = (next() % 64) * 0x400;
            const auto size = static_cast<std::uint32_t>(1 + next() % 0x1800);
            sweep.Set(slot, address, size);
            page.Set(slot, address, size);
            continue;
        }
        const std::uint64_t address = next() % 0x11000;
        const std::uint64_t size = 1 + next() % 0x800;
        const UKI::Decision by_sweep = sweep.Write(UKI::Mode::Sweep, address, size);
        const UKI::Decision by_page = page.Write(UKI::Mode::Page, address, size);
        differ += by_sweep.ended != by_page.ended ? 1 : 0;
        ended += by_sweep.ended != SlotMask{} ? 1 : 0;
    }
    CHECK(differ == 0);
    CHECK(ended > 100); // the writes did end keeps
}

TEST_CASE("uniform keep index: verify sweeps and decides, and an index that lost a keep disagrees", "[page-ledger]") {
    Keeps keeps;
    keeps.Set(4, 0x30000, 0x100);
    keeps.Set(70, 0x31000, 0x100);
    // Agreeing: the write's keeps are the index's.
    UKI::Decision decision = keeps.Write(UKI::Mode::Verify, 0x31000, 4);
    CHECK(decision.swept);
    CHECK(decision.compared);
    CHECK_FALSE(decision.disagree);
    CHECK(decision.ended == Slots({70}));
    // A keep live in the buffer cache that the owner never heard of (what a missed publication would leave).
    keeps.keeps[12] = Keep{0x30010, 8, true};
    decision = keeps.Write(UKI::Mode::Verify, 0x30000, 0x100);
    CHECK(decision.compared);
    CHECK(decision.disagree);
    CHECK(decision.ended == Slots({4, 12})); // the sweep decides: the lost keep ends too
    CHECK_FALSE(keeps.keeps[12].kept);
    // In doubt there is no index set to compare: swept, not compared.
    keeps.Set(6, 0x32000, 0x10);
    keeps.owner.Add(UniformKeepPages::kSlots, 0, 1);
    decision = keeps.Write(UKI::Mode::Verify, 0x32000, 4);
    CHECK(decision.answer == Answer::Doubt);
    CHECK(decision.swept);
    CHECK_FALSE(decision.compared);
    CHECK_FALSE(decision.disagree);
    CHECK(decision.ended == Slots({6}));
}

// docs/critical-path-study.md 10.140 (U4) with 10.142, 10.147 and 10.153: render_marks, the stream-write guard asking the
// ledger. The parts it reads (active report owner, registration shadow, retire epoch) and the pure decisions.

namespace {

namespace RM = VideoCommon::RenderMarks;
using VideoCommon::ActiveReportPages;

/// A ledger read of one page, by hand: what ReadRange and the kept pools would hand the decision.
RM::StreamInputs Inputs(std::uint64_t played, std::uint64_t posted, std::uint64_t position = 0, bool live = false,
                        bool active = false, bool shader = false) {
    RM::StreamInputs in;
    in.played = played;
    in.posted = posted;
    in.position = position;
    in.live_image = live;
    in.active_report = active;
    in.shader = shader;
    return in;
}

/// Parts that record the order ReadRange asks them in.
struct OrderedLive {
    std::vector<char>* order;
    bool live;
    [[nodiscard]] bool Any(std::uint64_t, std::uint64_t) const {
        order->push_back('L');
        return live;
    }
};
struct OrderedPending {
    std::vector<char>* order;
    std::uint64_t position;
    [[nodiscard]] std::uint64_t PendingUpTo(std::uint64_t, std::uint64_t, std::uint64_t) const {
        order->push_back('P');
        return position;
    }
};

} // namespace

TEST_CASE("render marks: the live image is read before the position, and a live image needs no position",
          "[page-ledger]") {
    std::vector<char> order;
    RM::LedgerRead read = RM::ReadRange(OrderedLive{&order, false}, OrderedPending{&order, 9}, 0x1000, 4, 5);
    CHECK(order == std::vector<char>{'L', 'P'});
    CHECK_FALSE(read.live_image);
    CHECK(read.position == 9);
    order.clear();
    read = RM::ReadRange(OrderedLive{&order, true}, OrderedPending{&order, 9}, 0x1000, 4, 5);
    CHECK(order == std::vector<char>{'L'});
    CHECK(read.live_image);
    CHECK(read.position == 0);
    // Over the real parts: a retired page shows its position once its bit is gone.
    LiveImagePages live{24};
    PendingPositions pending{24};
    live.Set(0x4000, 0x1000);
    read = RM::ReadRange(live, pending, 0x4000, 4, 3);
    CHECK(read.live_image);
    std::vector<LI::PageRun> scratch;
    LI::LedgerWriter writer{live, pending, [] { return std::uint64_t{8}; }};
    const std::array<LI::Range, 1> leaving{LI::Range{0x4000, 0x1000}};
    LI::Retire(writer, leaving, {}, {}, scratch);
    read = RM::ReadRange(live, pending, 0x4000, 4, 3);
    CHECK_FALSE(read.live_image);
    CHECK(read.position == 8);
}

TEST_CASE("render marks: a live image, a shader page or an active report wait for everything posted", "[page-ledger]") {
    for (const RM::StreamInputs& in : {Inputs(10, 20, 0, true), Inputs(10, 20, 0, false, false, true),
                                       Inputs(10, 20, 0, false, true), Inputs(10, 20, 12, true)}) {
        const RM::StreamDecision decision = RM::DecideStreamWrite(in);
        CHECK(decision.wait == RM::Wait::All);
        CHECK(decision.up_to == 20);
    }
}

TEST_CASE("render marks: a position waits up to its packet, clipped to the last posted", "[page-ledger]") {
    // A pool or a target of packet 14 with R at 10 and 20 posted: up to 14, not everything.
    RM::StreamDecision decision = RM::DecideStreamWrite(Inputs(10, 20, 14));
    CHECK(decision.wait == RM::Wait::UpTo);
    CHECK(decision.up_to == 14);
    // A position on the last posted packet is everything posted.
    decision = RM::DecideStreamWrite(Inputs(10, 20, 20));
    CHECK(decision.wait == RM::Wait::All);
    CHECK(decision.up_to == 20);
    // Played already: the write runs ahead.
    decision = RM::DecideStreamWrite(Inputs(10, 20, 10));
    CHECK(decision.wait == RM::Wait::None);
    decision = RM::DecideStreamWrite(Inputs(10, 20, 0));
    CHECK(decision.wait == RM::Wait::None);
}

TEST_CASE("render marks: a retire with a packet in preparation waits for everything posted, never for a packet that "
          "does not exist",
          "[page-ledger]") {
    // 10.142 U3-B1: the retire raised the page to PostedPublished() + 1 = 21 while the back prepared packet 21. Before
    // the back posts it, the guard waits for the 20 posted (min); once posted, for 21, the packet that may re-create the
    // image.
    LiveImagePages live{24};
    PendingPositions pending{24};
    live.Set(0x8000, 0x1000);
    std::vector<LI::PageRun> scratch;
    LI::LedgerWriter writer{live, pending, [] { return std::uint64_t{21}; }};
    const std::array<LI::Range, 1> leaving{LI::Range{0x8000, 0x1000}};
    LI::Retire(writer, leaving, {}, {}, scratch);
    RM::StreamInputs in = Inputs(15, 20);
    const RM::LedgerRead read = RM::ReadRange(live, pending, 0x8000, 4, in.played);
    in.live_image = read.live_image;
    in.position = read.position;
    RM::StreamDecision decision = RM::DecideStreamWrite(in);
    CHECK(decision.wait == RM::Wait::All);
    CHECK(decision.up_to == 20); // not 21: WaitPlayed(21) would wait for a packet nobody posted
    in.posted = 21;
    decision = RM::DecideStreamWrite(in);
    CHECK(decision.wait == RM::Wait::All);
    CHECK(decision.up_to == 21);
    in.posted = 25; // later packets use none of the page: up to 21 only
    decision = RM::DecideStreamWrite(in);
    CHECK(decision.wait == RM::Wait::UpTo);
    CHECK(decision.up_to == 21);
}

TEST_CASE("render marks: a carried report not posted yet waits for everything posted", "[page-ledger]") {
    // TryPostQuery raises the report's page to Posted() + 1 = 31 before any packet carries it: the guard waits for the
    // 30 posted and then drains what is carried (the caller's step on Wait::All).
    PendingPositions pending{24};
    pending.Raise(0x9010, 4, 31, VideoCommon::PendingKind::Report);
    RM::StreamInputs in = Inputs(28, 30);
    in.position = pending.PendingUpTo(0x9000, 0x100, in.played);
    const RM::StreamDecision decision = RM::DecideStreamWrite(in);
    CHECK(decision.wait == RM::Wait::All);
    CHECK(decision.up_to == 30);
}

TEST_CASE("render marks: a page dormant across the turn of the u32 does not hold the write", "[page-ledger]") {
    PendingPositions pending{24};
    const std::uint64_t old_packet = 5;
    pending.Raise(0xa000, 4, old_packet, VideoCommon::PendingKind::Report);
    // 2^32 packets later the low bits of packet 5 lie before the reference: dormant, no position.
    std::uint64_t played = (std::uint64_t{1} << 32) + 100;
    RM::StreamInputs in = Inputs(played, played + 40);
    in.position = pending.PendingUpTo(0xa000, 4, played);
    CHECK(in.position == 0);
    CHECK(RM::DecideStreamWrite(in).wait == RM::Wait::None);
    // The declared leftover of the serial window (render_pages.h kSerialWindow): when the low bits land just after the
    // reference, the dormant page reads as pending, on the side of waiting, and only up to that packet.
    played = (std::uint64_t{1} << 32) + 3;
    in = Inputs(played, played + 40);
    in.position = pending.PendingUpTo(0xa000, 4, played);
    CHECK(in.position == played + 2);
    const RM::StreamDecision decision = RM::DecideStreamWrite(in);
    CHECK(decision.wait == RM::Wait::UpTo);
    CHECK(decision.up_to == played + 2);
    CHECK(pending.PendingUpTo(0xa000, 4, played + 2) == 0); // passed once R plays it
}

TEST_CASE("render marks: a report played but not landed holds its page through the active report owner",
          "[page-ledger]") {
    // 10.147 U4-B2: the report's packet was played (no position after played), its value lands with a fence later; the
    // exact flush is off, and the owner is fed anyway.
    ActiveReportPages active;
    active.Add(0xb010, 16);
    RM::StreamInputs in = Inputs(40, 45);
    in.active_report = active.Any(0xb000, 4);
    CHECK(in.active_report);
    CHECK(RM::DecideStreamWrite(in).wait == RM::Wait::All);
    active.Remove(0xb010, 16); // landed
    in.active_report = active.Any(0xb000, 4);
    CHECK_FALSE(in.active_report);
    CHECK(RM::DecideStreamWrite(in).wait == RM::Wait::None);
}

TEST_CASE("active report owner: two reports on a page, by page, past 64 words, and a bucket collision answers active",
          "[page-ledger]") {
    ActiveReportPages active;
    CHECK_FALSE(active.Any(0x10000, 0x1000));
    active.Add(0x10000, 4);
    active.Add(0x10ff0, 16);
    active.Remove(0x10000, 4); // the first lands: the second still holds the page
    CHECK(active.Any(0x10000, 4));
    CHECK(active.Any(0x10800, 4)); // the page, not the word
    // A range of more than 64 words answers by its pages, not "active" by its size.
    CHECK_FALSE(active.Any(0x20000, 0x4000));
    CHECK(active.Any(0xe000, 0x4000)); // reaches page 0x10
    CHECK_FALSE(active.Any(0x11000, 0x1000));
    active.Remove(0x10ff0, 16);
    CHECK_FALSE(active.Any(0x10000, 0x1000));
    // Pages kBuckets apart share a counter: the other answers "active" (on the side of waiting).
    active.Add(0x5000, 4);
    CHECK(active.Any(0x5000 + (ActiveReportPages::kBuckets << 12), 4));
    active.Remove(0x5000, 4);
    // A range over every bucket finds a report anywhere.
    active.Add(0x7000, 4);
    CHECK(active.Any(0x100000000, std::uint64_t{ActiveReportPages::kBuckets} << 13));
    active.Remove(0x7000, 4);
    CHECK_FALSE(active.Any(0x100000000, std::uint64_t{ActiveReportPages::kBuckets} << 13));
}

TEST_CASE("active report owner (U4-B3): a count of active words per page; two words on a page with the exact flush off, "
          "a report across a page, a cancelled one",
          "[page-ledger]") {
    // 10.163 U4-B3: with exact_query_flush=off the owner is fed all the same (render_thread=on), and the guard asks it by
    // page. Two reports on two words of one page are active together; the first to finish must not free the second.
    ActiveReportPages active;
    const auto guard = [&active](std::uint64_t address) {
        RM::StreamInputs in = Inputs(40, 45);
        in.active_report = active.Any(address, 4);
        return RM::DecideStreamWrite(in).wait;
    };
    active.Add(0x30010, 4);  // word A becomes active
    active.Add(0x30ff0, 16); // word B, same page, with its timestamp
    active.Remove(0x30ff0, 16); // B lands first
    CHECK(guard(0x30800) == RM::Wait::All); // A still holds the page
    active.Remove(0x30010, 4); // A is cancelled (dropped as invalidated): its operation finishes all the same
    CHECK(guard(0x30800) == RM::Wait::None);
    // A report whose value and timestamp cross a page counts on both, and frees both when it lands.
    active.Add(0x41ff8, 16);
    CHECK(guard(0x41000) == RM::Wait::All);
    CHECK(guard(0x42000) == RM::Wait::All);
    active.Add(0x42100, 4); // another report on the second page
    active.Remove(0x41ff8, 16);
    CHECK(guard(0x41000) == RM::Wait::None);
    CHECK(guard(0x42000) == RM::Wait::All);
    active.Remove(0x42100, 4);
    CHECK(guard(0x42000) == RM::Wait::None);
}

TEST_CASE("render marks: verify compares the ledger with the sticky guard", "[page-ledger]") {
    // Agreeing: both wait for everything, or both run ahead.
    RM::StreamInputs in = Inputs(10, 20, 0, true);
    RM::Comparison c = RM::Compare(true, false, true, in, RM::DecideStreamWrite(in));
    CHECK_FALSE(c.disagree);
    CHECK_FALSE(c.freed);
    CHECK_FALSE(c.stricter);
    in = Inputs(10, 20);
    c = RM::Compare(false, false, false, in, RM::DecideStreamWrite(in));
    CHECK_FALSE(c.disagree);
    CHECK_FALSE(c.freed);
    // The ledger waits where no sticky mark holds the page: disagree.
    in = Inputs(10, 20, 15);
    c = RM::Compare(false, false, false, in, RM::DecideStreamWrite(in));
    CHECK(c.disagree);
    in = Inputs(10, 20, 0, true); // a live image on a page the sticky image mark never took (a later sparse segment)
    c = RM::Compare(false, false, false, in, RM::DecideStreamWrite(in));
    CHECK(c.disagree);
    // ... unless a render target mark holds it (the guard never asked that mark) or only an active report holds it.
    in = Inputs(10, 20, 15);
    c = RM::Compare(false, true, false, in, RM::DecideStreamWrite(in));
    CHECK_FALSE(c.disagree);
    CHECK(c.stricter);
    CHECK(c.stricter_reason == RM::Stricter::RenderTarget);
    in = Inputs(10, 20, 0, false, true);
    c = RM::Compare(false, false, false, in, RM::DecideStreamWrite(in));
    CHECK_FALSE(c.disagree);
    CHECK(c.stricter);
    CHECK(c.stricter_reason == RM::Stricter::ActiveReport);
    // The sticky guard waits for everything and the ledger less: freed, by reason.
    in = Inputs(10, 20);
    c = RM::Compare(true, false, true, in, RM::DecideStreamWrite(in));
    CHECK(c.freed);
    CHECK(c.reason == RM::Freed::ImageGone);
    c = RM::Compare(true, false, false, in, RM::DecideStreamWrite(in));
    CHECK(c.freed);
    CHECK(c.reason == RM::Freed::Played);
    in = Inputs(10, 20, 14);
    c = RM::Compare(true, false, true, in, RM::DecideStreamWrite(in));
    CHECK(c.freed);
    CHECK(c.reason == RM::Freed::Limited);
    CHECK_FALSE(c.disagree);
}

TEST_CASE("render marks: the registration shadow finds an image R registered for a packet the ledger would not have "
          "waited for",
          "[page-ledger]") {
    PendingPositions registrations{24};
    // R registered an image over page 0xc while playing packet 17; the ledger would have waited up to 14 (or not at all,
    // with R at 12) before writing, and the sticky guard made R play everything up to 20.
    registrations.Raise(0xc000, 0x1000, 17, VideoCommon::PendingKind::All);
    CHECK(RM::ShadowReadAhead(registrations, 0xc100, 4, RM::StreamDecision{RM::Wait::UpTo, 14}));
    CHECK(RM::ShadowReadAhead(registrations, 0xc100, 4, RM::StreamDecision{RM::Wait::None, 12}));
    // Registered for a packet the ledger waits for: its bytes were the ones before the write.
    CHECK_FALSE(RM::ShadowReadAhead(registrations, 0xc100, 4, RM::StreamDecision{RM::Wait::UpTo, 17}));
    CHECK_FALSE(RM::ShadowReadAhead(registrations, 0xd000, 4, RM::StreamDecision{RM::Wait::None, 12}));
}

TEST_CASE("render marks: a report R runs is covered by its page's position at its packet", "[page-ledger]") {
    PendingPositions pending{24};
    pending.Raise(0xe008, 4, 33, VideoCommon::PendingKind::Report); // the back carried it in packet 33
    CHECK(RM::ReportCovered(pending, 0xe008, 4, 33));
    CHECK(RM::ReportCovered(pending, 0xe008, 4, 30)); // a later raise covers an earlier packet too
    CHECK_FALSE(RM::ReportCovered(pending, 0xe008, 4, 34));
    CHECK_FALSE(RM::ReportCovered(pending, 0xf008, 4, 33)); // never raised
    CHECK(RM::ReportCovered(pending, 0xf008, 4, 0));        // not inside a posted packet: nothing to check
}

TEST_CASE("render marks: the ledger makes the active report owner with the marks, the registration shadow on request, "
          "and drops both",
          "[page-ledger]") {
    PageLedger& ledger = VideoCommon::session_page_ledger;
    ledger.BeginSession();
    CHECK(ledger.ActiveReports() == nullptr);
    CHECK(ledger.RegistrationShadow() == nullptr);
    (void)ledger.CreateRenderMarks();
    REQUIRE(ledger.ActiveReports() != nullptr);
    CHECK(ledger.RegistrationShadow() == nullptr); // only render_marks=verify asks for it
    ledger.ActiveReports()->Add(0x3000, 4);
    PendingPositions& shadow = ledger.CreateRegistrationShadow();
    CHECK(ledger.RegistrationShadow() == &shadow);
    (void)ledger.CreateRenderMarks(); // a second hand-out with no begin: new and empty, no shadow
    REQUIRE(ledger.ActiveReports() != nullptr);
    CHECK_FALSE(ledger.ActiveReports()->Any(0x3000, 4));
    CHECK(ledger.RegistrationShadow() == nullptr);
    (void)ledger.CreateRegistrationShadow();
    ledger.BeginSession();
    CHECK(ledger.ActiveReports() == nullptr);
    CHECK(ledger.RegistrationShadow() == nullptr);
}

TEST_CASE("render marks: R's registration inside a posted packet is recorded in the shadow by the image's ranges",
          "[page-ledger]") {
    LiveLedger state{60};
    ModelCache cache;
    cache.images.push_back(Plain(0x400000, 0x2000));
    cache.images.push_back(Sparse(0x600000, 0x4000, {LI::Range{0x600000, 0x1000}, LI::Range{0x900000, 0x1000}}));
    cache.images.push_back(Plain(0x700000, 0x1000));
    LI::Scratch scratch;
    // No shadow (sticky, ledger): nothing recorded, the image goes live as before.
    VideoCommon::RenderPages::playing_packet = 55;
    cache.Register(state.ledger, 2, scratch);
    CHECK(state.Live(0x700000));
    const PendingPositions& shadow = state.ledger.CreateRegistrationShadow();
    cache.Register(state.ledger, 0, scratch);
    cache.Register(state.ledger, 1, scratch);
    VideoCommon::RenderPages::playing_packet = 0;
    CHECK(shadow.PendingUpTo(0x401000, 4, 50) == 55);
    CHECK(shadow.PendingUpTo(0x900000, 4, 50) == 55); // the sparse image's second segment
    CHECK(shadow.PendingUpTo(0x601000, 4, 50) == 0);  // past its first segment: not the image's
    CHECK(shadow.PendingUpTo(0x700000, 4, 50) == 0);
    // Outside a posted packet (a lent draw, E's own registration): not recorded.
    cache.images.push_back(Plain(0x800000, 0x1000));
    cache.Register(state.ledger, 3, scratch);
    CHECK(shadow.PendingUpTo(0x800000, 4, 0) == 0);
    CHECK(state.Live(0x800000));
}

TEST_CASE("retire epoch: opens before the first position and settles after the last clear",
          "[page-ledger]") {
    LiveLedger state{70};
    ModelCache cache;
    cache.images.push_back(Plain(0xa00000, 0x2000));
    cache.images.push_back(Plain(0xa01000, 0x1000)); // a view inside the first one
    LI::Scratch scratch;
    cache.Register(state.ledger, 0, scratch);
    cache.Register(state.ledger, 1, scratch);
    const std::uint64_t before = state.ledger.RetireEpoch();
    cache.Unregister(state.ledger, 1, scratch); // every page stays held by image 0: nothing goes off
    CHECK(state.ledger.RetireEpoch() == before);
    cache.Unregister(state.ledger, 0, scratch); // two pages go off: one move
    CHECK(state.ledger.RetireEpoch() == before + 2);
    // The order inside a retire: the epoch moves before the first position is raised.
    LiveImagePages live{24};
    PendingPositions pending{24};
    std::atomic<std::uint64_t> epoch{2};
    live.Set(0x1000, 0x3000);
    const auto read_position = [] { return std::uint64_t{9}; };
    struct EpochSink {
        LI::LedgerWriter<decltype(read_position)> writer;
        std::atomic<std::uint64_t>* epoch;
        std::vector<std::uint64_t> seen{};
        void Set(const LI::Range& range) {
            writer.Set(range);
        }
        void Raise(const LI::PageRun& run) {
            writer.Raise(run);
            seen.push_back(epoch->load());
        }
        void Clear(const LI::PageRun& run) {
            writer.Clear(run);
        }
        void Finish() noexcept {
            writer.Finish();
        }
    } sink{{live, pending, read_position, &epoch}, &epoch};
    const std::array<LI::Range, 2> leaving{LI::Range{0x1000, 0x1000}, LI::Range{0x3000, 0x1000}};
    std::vector<LI::PageRun> runs;
    LI::Retire(sink, leaving, {}, {}, runs);
    CHECK(sink.seen == std::vector<std::uint64_t>{3, 3});
    CHECK(epoch.load() == 4);
    // A retire with no source (render thread stopped) still moves it: the memo misses, which only marks again.
    LI::LedgerWriter idle{live, pending, [] { return std::uint64_t{0}; }, &epoch};
    const std::array<LI::Range, 1> last{LI::Range{0x2000, 0x1000}};
    LI::Retire(idle, last, {}, {}, runs);
    CHECK(epoch.load() == 6);
}

TEST_CASE("retire epoch settles when a second range cannot publish its position", "[page-ledger]") {
    LiveImagePages live{20};
    PendingPositions pending{20};
    std::atomic<std::uint64_t> epoch{0};
    const auto read_position = [] { return std::uint64_t{11}; };
    struct FailingSink {
        LI::LedgerWriter<decltype(read_position)> writer;
        void Set(const LI::Range& range) { writer.Set(range); }
        void Raise(const LI::PageRun& run) {
            if (run.first == 8) {
                throw std::bad_alloc{};
            }
            writer.Raise(run);
        }
        void Clear(const LI::PageRun& run) { writer.Clear(run); }
        void Finish() noexcept { writer.Finish(); }
    } sink{{live, pending, read_position, &epoch}};
    const std::array ranges{LI::Range{0x4000, 0x1000}, LI::Range{0x8000, 0x1000}};
    for (const auto& range : ranges) {
        sink.Set(range);
    }
    std::vector<LI::PageRun> runs;
    CHECK_THROWS_AS(LI::Retire(sink, ranges, {}, {}, runs), std::bad_alloc);
    CHECK(epoch.load() == 2);
    CHECK_FALSE(live.Any(0x4000, 1));
    CHECK(pending.PendingUpTo(0x4000, 1, 10) == 11);
    CHECK(live.Any(0x8000, 1));

    const auto next_position = [&] {
        CHECK(epoch.load() == 3);
        return std::uint64_t{12};
    };
    LI::LedgerWriter next{live, pending, next_position, &epoch};
    LI::Retire(next, std::span{ranges}.last(1), {}, {}, runs);
    CHECK(epoch.load() == 4);
    CHECK(pending.PendingUpTo(0x8000, 1, 11) == 12);
}

TEST_CASE("live image confirmation requires every page and a valid range", "[page-ledger]") {
    LiveImagePages live{20};
    live.Set(0x3f000, 0x1000);
    live.Set(0x41000, 0x1000);
    CHECK_FALSE(live.All(0x3f000, 0x3000));
    live.Set(0x40000, 0x1000);
    CHECK(live.All(0x3ffff, 0x1002));
    CHECK_FALSE(live.All(0x40000, 0));
    CHECK_FALSE(live.All(0xff000, 0x2000));
    CHECK_FALSE(live.All(UINT64_MAX - 1, 4));
}

TEST_CASE("DC3-F2 reuses translation while live coverage follows the retire epoch", "[page-ledger]") {
    namespace RP = VideoCommon::RenderPages;
    LiveImagePages live{20};
    RP::MarkedRangeCache cache;
    REQUIRE(cache.Prepare(1));
    RP::MarkedRangeCache::Surface surface;
    surface.ranges.push_back({0x4000, 0x2000});
    cache.InsertSurface(1, 0x10000, 0x2000, std::move(surface));
    auto* const hit = cache.Find(1, 0x10000, 0x2000);
    REQUIRE(hit);
    std::uint64_t epoch = 0;
    const auto read_epoch = [&] { return epoch; };
    CHECK_FALSE(RM::ConfirmImageCoverage(*hit, live, 0, read_epoch));
    live.Set(0x4000, 0x2000);
    CHECK(RM::ConfirmImageCoverage(*hit, live, 0, read_epoch));
    epoch = 1;
    CHECK_FALSE(RM::ConfirmImageCoverage(*hit, live, 1, read_epoch));
    CHECK(hit->confirmed_epoch == 0);

    live.ClearPages(4, 4);
    epoch = 2;
    CHECK_FALSE(RM::ConfirmImageCoverage(*hit, live, 2, read_epoch));
    live.Set(0x4000, 0x1000);
    CHECK_FALSE(RM::ConfirmImageCoverage(*hit, live, 2, [&] { return epoch + 2; }));
    CHECK(RM::ConfirmImageCoverage(*hit, live, 2, read_epoch));
    CHECK(hit->confirmed_epoch == 2);
    CHECK_FALSE(cache.Prepare(1));
    CHECK(cache.Find(1, 0x10000, 0x2000) == hit);
}

TEST_CASE("retire epoch: packets that hit the old epoch are covered before the live bit clears",
          "[page-ledger]") {
    LiveLedger state{10};
    ModelCache cache;
    cache.images.push_back(Plain(0x4000, 0x1000));
    LI::Scratch scratch;
    cache.Register(state.ledger, 0, scratch);
    const std::uint64_t old_epoch = state.ledger.RetireEpoch();
    VideoCommon::RenderPages::MarkingKey memo;
    memo.Take(1, 2, old_epoch);

    SECTION("two posts already hit the memo before the writer raises the epoch") {
        for (std::uint64_t packet : {11, 12}) {
            REQUIRE(memo.Same(1, 2, state.ledger.RetireEpoch()));
            state.posted_published.store(packet, std::memory_order_seq_cst);
        }
        cache.Unregister(state.ledger, 0, scratch);
        CHECK(state.Position(0x4000) == 13);
    }

    SECTION("a position sample cannot let two more posts hit the old memo") {
        auto& ledger = state.ledger;
        const auto sample = [&] {
            const std::uint64_t position = ledger.RetirePosition();
            for (std::uint64_t packet : {11, 12}) {
                if (memo.Same(1, 2, ledger.RetireEpoch())) {
                    state.posted_published.store(packet, std::memory_order_seq_cst);
                }
            }
            return position;
        };
        LI::LedgerWriter writer{*ledger.LiveImages(), *ledger.Pending(), sample, ledger.RetireEpochCounter()};
        const std::array leaving{LI::Range{0x4000, 0x1000}};
        LI::Retire(writer, leaving, {}, {}, scratch.runs);
        CHECK_FALSE(state.Live(0x4000));
        CHECK(state.Position(0x4000) >= state.posted_published.load());
    }
}

TEST_CASE("render marks (10.163): the consumers' questions by kind; a pending use of kind K is kind K and a position "
          "after played",
          "[page-ledger]") {
    namespace PK = VideoCommon::PendingKind;
    VideoCommon::LiveImagePages live;
    PendingPositions pending;
    // A report page that once held a pool too: the pool's packet was played, the report's was not.
    pending.Raise(0x50000, 0x1000, 10, PK::Pool);
    pending.Raise(0x50010, 4, 14, PK::Report);
    CHECK(RM::LedgerReportPage(pending, 0x50000, 0x1000));
    // Shared position: the pool question over-states while the report is pending, and frees once it is played.
    CHECK(RM::LedgerPool(pending, 0x50000, 0x1000, 12));
    CHECK_FALSE(RM::LedgerPool(pending, 0x50000, 0x1000, 14));
    CHECK(RM::LedgerReportPage(pending, 0x50000, 0x1000)); // the qualifier is sticky, whatever the position
    CHECK_FALSE(RM::LedgerImage(live, pending, 0x50000, 0x1000, 0)); // never an image nor a target
    CHECK_FALSE(RM::LedgerRenderTarget(pending, 0x50000, 0x1000, 0));
    // A render target: pending until its packet is played; never a pool nor an image.
    pending.Raise(0x60000, 0x2000, 20, PK::RenderTarget);
    CHECK(RM::LedgerRenderTarget(pending, 0x61000, 4, 19));
    CHECK_FALSE(RM::LedgerRenderTarget(pending, 0x61000, 4, 20));
    CHECK_FALSE(RM::LedgerImage(live, pending, 0x60000, 0x2000, 0));
    CHECK_FALSE(RM::LedgerPool(pending, 0x60000, 0x2000, 0));
    CHECK_FALSE(RM::LedgerReportPage(pending, 0x60000, 0x2000));
    pending.Raise(0x90000, 0x1000, 5, PK::Pool); // a pool alone is no report's page
    CHECK_FALSE(RM::LedgerReportPage(pending, 0x90000, 0x1000));
    // A posted copy's surface is both an image and a render target, as the sticky marks NoteBlitSurfaces writes.
    pending.Raise(0x70000, 0x1000, 30, PK::Blit);
    CHECK(RM::LedgerImage(live, pending, 0x70000, 4, 29));
    CHECK(RM::LedgerRenderTarget(pending, 0x70000, 4, 29));
    CHECK_FALSE(RM::LedgerImage(live, pending, 0x70000, 4, 30));
    // An image: live now (whatever the position), or retired for a packet not played yet.
    live.Set(0x80000, 0x1000);
    CHECK(RM::LedgerImage(live, pending, 0x80000, 4, 1000));
    VideoCommon::LiveImage::LedgerWriter writer{live, pending, [] { return std::uint64_t{40}; }};
    writer.Raise(VideoCommon::LiveImage::PageRun{0x80, 0x80});
    writer.Clear(VideoCommon::LiveImage::PageRun{0x80, 0x80});
    CHECK(RM::LedgerImage(live, pending, 0x80000, 4, 39));
    CHECK_FALSE(RM::LedgerImage(live, pending, 0x80000, 4, 40));
    CHECK_FALSE(RM::LedgerRenderTarget(pending, 0x80000, 4, 39)); // a retired image is not a render target
}

TEST_CASE("render marks (10.163): verify compares each consumer; the ledger catching up where sticky goes on disagrees",
          "[page-ledger]") {
    CHECK_FALSE(RM::CompareConsumer(true, true).disagree);
    CHECK_FALSE(RM::CompareConsumer(true, true).freed);
    CHECK_FALSE(RM::CompareConsumer(false, false).disagree);
    CHECK_FALSE(RM::CompareConsumer(false, false).freed);
    CHECK(RM::CompareConsumer(false, true).freed);
    CHECK_FALSE(RM::CompareConsumer(false, true).disagree);
    CHECK(RM::CompareConsumer(true, false).disagree);
    CHECK_FALSE(RM::CompareConsumer(true, false).freed);

    RM::Counters c;
    c.consumer_compared[static_cast<std::size_t>(RM::Consumer::ExactFlush)].store(6);
    c.consumer_freed[static_cast<std::size_t>(RM::Consumer::PayloadOnEngine)].store(4);
    c.consumer_disagree[static_cast<std::size_t>(RM::Consumer::MacroRead)].store(3);
    RM::Snapshot s = RM::Take(c);
    CHECK(s.Alarm());
    CHECK(RM::FormatLine(s, RM::Mode::Verify, 2.0)
              .find("; consumers compared (flush 3/s, payload 0/s, macro 0/s), freed (flush 0/s, payload 2/s, macro "
                    "0/s), disagree (flush 0, payload 0, macro 3; process, each must be 0)") != std::string::npos);
    CHECK(RM::FormatLine(s, RM::Mode::Ledger, 2.0).find("consumers") == std::string::npos);
    s = RM::Take(c); // the rates were taken, the alarm stays
    CHECK(s.consumer_compared[static_cast<std::size_t>(RM::Consumer::ExactFlush)] == 0);
    CHECK(s.consumer_disagree[static_cast<std::size_t>(RM::Consumer::MacroRead)] == 3);
    CHECK(s.Alarm());
}

TEST_CASE("render marks: the line takes the window's rates and keeps the alarms as process totals", "[page-ledger]") {
    RM::Counters c;
    c.waits_all.store(20);
    c.waits_up_to.store(40);
    c.runs_ahead.store(60);
    c.compared.store(10);
    c.freed[static_cast<std::size_t>(RM::Freed::ImageGone)].store(2);
    c.stricter[static_cast<std::size_t>(RM::Stricter::RenderTarget)].store(4);
    c.report_feeds.store(8);
    c.disagree.store(1);
    RM::Snapshot s = RM::Take(c);
    CHECK(s.Alarm());
    const std::string ledger = RM::FormatLine(s, RM::Mode::Ledger, 2.0);
    CHECK(ledger.find("mode=ledger; guard waits all 10/s, up to a position 20/s, runs ahead 30/s") != std::string::npos);
    CHECK(ledger.find("reports fed to the active index with exact_query_flush off 4/s") != std::string::npos);
    CHECK(ledger.find("disagree") == std::string::npos); // verify's part only in verify
    const std::string verify = RM::FormatLine(s, RM::Mode::Verify, 2.0);
    CHECK(verify.find("freed (image gone 1/s, played 0/s, limited 0/s), stricter (render target 2/s, active report "
                      "0/s); disagree 1, shadow_read_ahead 0, uncovered 0") != std::string::npos);
    s = RM::Take(c); // the rates were taken, the alarms stay
    CHECK(s.waits_all == 0);
    CHECK(s.report_feeds == 0);
    CHECK(s.disagree == 1);
    CHECK(s.Alarm());
    CHECK(RM::FormatLine(s, RM::Mode::Sticky, 1.0) ==
          "Render marks: mode=sticky; reports fed to the active index with exact_query_flush off 0/s");
}

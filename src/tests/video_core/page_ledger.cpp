// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/critical-path-study.md 10.140 (U1): video_core/page_ledger.h, the one owner of the session's per-page structures.
// The session accessors answer the ledger's parts, and the lifecycle's Reset clears all of them. Run by
// tools/frame-stats-harness (-O2, ThreadSanitizer, ASan+UBSan) and its page-ledger-mutants.py.

#include <array>
#include <atomic>
#include <cstdint>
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

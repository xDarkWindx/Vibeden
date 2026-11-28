// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 11 items 3 and 5 against the real video_core/held_write_answer.h: what the guest thread asks
// and remembers, with the policy at lock and at mirror.

#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "video_core/buffer_cache/held_write_mirror.h"
#include "video_core/held_write_answer.h"

using VideoCommon::CollectMode;
using VideoCommon::CollectsWithoutLock;
using VideoCommon::HeldMirrorAnswer;
using VideoCommon::HeldWritePlan;
using VideoCommon::PlanHeldWrite;

TEST_CASE("policy held write answer: with the policy at lock the mirror is never read and the plan is the one of before",
          "[policy-pure][held-write-answer]") {
    for (const HeldMirrorAnswer answer : {HeldMirrorAnswer::NoMirror, HeldMirrorAnswer::NotCovered,
                                          HeldMirrorAnswer::Covered, HeldMirrorAnswer::CoveredClean}) {
        int queries = 0;
        const auto query = [&] {
            ++queries;
            return answer;
        };
        // Another page than the last held one: ask the lock, and remember the page if it holds.
        CHECK(PlanHeldWrite(false, false, query) == HeldWritePlan{.ask_locked = true, .remember_page = true});
        // The page this core last had held: no question at all.
        CHECK(PlanHeldWrite(false, true, query) == HeldWritePlan{.ask_locked = false, .remember_page = true});
        CHECK(queries == 0);
    }
}

TEST_CASE("policy held write answer: with the policy at mirror the mirror decides and last_address is not used",
          "[policy-pure][held-write-answer]") {
    for (const bool same_page : {false, true}) {
        INFO("same page as the last held one: " << same_page);
        int queries = 0;
        const auto ask = [&](HeldMirrorAnswer answer) {
            return PlanHeldWrite(true, same_page, [&] {
                ++queries;
                return answer;
            });
        };
        // Covered: held with no lock, and nothing is remembered.
        CHECK(ask(HeldMirrorAnswer::Covered) == HeldWritePlan{.ask_locked = false, .remember_page = false});
        // Not covered: the lock is asked even on the page the core last had held (the mirror is the answer, item 5), and
        // the page is not remembered.
        CHECK(ask(HeldMirrorAnswer::NotCovered) == HeldWritePlan{.ask_locked = true, .remember_page = false});
        CHECK(queries == 2);
        // A renderer with no mirror: planned as with lock.
        CHECK(ask(HeldMirrorAnswer::NoMirror) ==
              HeldWritePlan{.ask_locked = !same_page, .remember_page = true});
        CHECK(queries == 3);
        // 10.65.1 piece 4: collected on a clean page, held as Covered.
        CHECK(ask(HeldMirrorAnswer::CoveredClean) == HeldWritePlan{.ask_locked = false, .remember_page = false});
        CHECK(queries == 4);
    }
}

// EXP35 (docs/critical-path-study.md 10.53 item 2 and 10.54): what each collect mode collects without the lock.
namespace {
struct CollectProbe {
    bool gpu_written{};
    bool listed{};
    int gpu_written_calls{};
    int listed_calls{};
    bool Decide(CollectMode mode, bool lists_active, std::uint64_t address, std::uint64_t size) {
        gpu_written_calls = 0;
        listed_calls = 0;
        return CollectsWithoutLock(
            mode, lists_active, address, size,
            [&] {
                ++gpu_written_calls;
                return gpu_written;
            },
            [&] {
                ++listed_calls;
                return listed;
            });
    }
};
constexpr std::uint64_t Addr = 0x12340000;
} // namespace

TEST_CASE("policy held write answer: lock and mirror never collect, and the queries are not made",
          "[policy-pure][held-write-answer]") {
    for (const bool gpu_written : {false, true}) {
        for (const bool listed : {false, true}) {
            CollectProbe probe{.gpu_written = gpu_written, .listed = listed};
            CHECK_FALSE(probe.Decide(CollectMode::Off, true, Addr, 64));
            CHECK(probe.gpu_written_calls == 0);
            CHECK(probe.listed_calls == 0);
        }
    }
}

TEST_CASE("policy held write answer: collect-clean collects a page that is neither a list page nor written by the GPU, "
          "with the lists on", "[policy-pure][held-write-answer]") {
    CollectProbe probe;
    CHECK(probe.Decide(CollectMode::Clean, true, Addr, 64));
    // Written by the GPU: the lock.
    probe.gpu_written = true;
    CHECK_FALSE(probe.Decide(CollectMode::Clean, true, Addr, 64));
    // A list page: the lock, and the GPU-written bits are not even read.
    probe = CollectProbe{.gpu_written = false, .listed = true};
    CHECK_FALSE(probe.Decide(CollectMode::Clean, true, Addr, 64));
    CHECK(probe.gpu_written_calls == 0);
    // Lists off (nothing marks the GPU-written pages): never.
    probe = CollectProbe{};
    CHECK_FALSE(probe.Decide(CollectMode::Clean, false, Addr, 64));
    CHECK(probe.listed_calls == 0);
    CHECK(probe.gpu_written_calls == 0);
}

TEST_CASE("policy held write answer: collect-all collects any page that is not a list page, GPU-written or not, lists on "
          "or off", "[policy-pure][held-write-answer]") {
    for (const bool lists_active : {false, true}) {
        for (const bool gpu_written : {false, true}) {
            CollectProbe probe{.gpu_written = gpu_written};
            CHECK(probe.Decide(CollectMode::All, lists_active, Addr, 64));
            CHECK(probe.gpu_written_calls == 0); // collect-all never reads the GPU-written pages
            CHECK(probe.listed_calls == 1);
        }
        CollectProbe listed{.listed = true};
        CHECK_FALSE(listed.Decide(CollectMode::All, lists_active, Addr, 64));
    }
}

TEST_CASE("policy held write answer: an empty write or address zero is never collected, in any mode",
          "[policy-pure][held-write-answer]") {
    for (const CollectMode mode : {CollectMode::Clean, CollectMode::All}) {
        CollectProbe probe;
        CHECK_FALSE(probe.Decide(mode, true, Addr, 0));
        CHECK_FALSE(probe.Decide(mode, true, 0, 64));
        CHECK(probe.listed_calls == 0);
        CHECK(probe.gpu_written_calls == 0);
        CHECK(probe.Decide(mode, true, Addr, 1));
    }
}

TEST_CASE("policy held write mirror: a collected write is rechecked after its store, like a held answer (LW-B1)",
          "[policy-pure][held-write-answer]") {
    constexpr std::uint64_t Page = VideoCommon::HeldWriteMirror::PageSize;
    VideoCommon::HeldWriteMirror mirror;
    (void)VideoCommon::HeldWriteMirror::CompleteHeldAnswers(); // nothing pending from another case
    // Collected on a page that stays clean: nothing to bump.
    CHECK_FALSE(mirror.AnyListed(Addr, 64));
    mirror.NoteCollected(Addr, 64);
    CHECK_FALSE(VideoCommon::HeldWriteMirror::CompleteHeldAnswers());
    // The page becomes a list page between the decision and the store: the recheck says so, once.
    mirror.NoteCollected(Addr, 64);
    mirror.ListPages(Addr, Page);
    CHECK(mirror.AnyListed(Addr, 64));
    CHECK(VideoCommon::HeldWriteMirror::CompleteHeldAnswers());
    CHECK_FALSE(VideoCommon::HeldWriteMirror::CompleteHeldAnswers());
    // Another page of the mirror is not a list page.
    CHECK_FALSE(mirror.AnyListed(Addr + 4 * Page, 64));
    // A range past the address space cannot be ruled out.
    CHECK(mirror.AnyListed(~std::uint64_t{0} - 8, 64));
    // More collected writes than the thread keeps: conservative, as for held answers.
    for (int i = 0; i < 6; ++i) {
        mirror.NoteCollected(Addr + 8 * Page + static_cast<std::uint64_t>(i) * Page, 64);
    }
    CHECK(VideoCommon::HeldWriteMirror::CompleteHeldAnswers());
}

// docs/critical-path-study.md 10.65.1 piece 4: which collected page is clean, the whole-page range, and the memo's recheck.
TEST_CASE("policy held write answer: a collected write is on a clean page in collect-clean always, in collect-all only with "
          "the lists on and no GPU-written bit",
          "[policy-pure][held-write-answer]") {
    int calls = 0;
    const auto gpu = [&](bool written) {
        return [&calls, written] {
            ++calls;
            return written;
        };
    };
    CHECK(VideoCommon::CollectedIsClean(CollectMode::Clean, true, gpu(true)));
    CHECK(calls == 0); // collect-clean collected it only clean: not read again
    CHECK(VideoCommon::CollectedIsClean(CollectMode::All, true, gpu(false)));
    CHECK(calls == 1);
    CHECK_FALSE(VideoCommon::CollectedIsClean(CollectMode::All, true, gpu(true)));
    CHECK(calls == 2);
    CHECK_FALSE(VideoCommon::CollectedIsClean(CollectMode::All, false, gpu(false))); // nothing marks the bits
    CHECK(calls == 2);
    CHECK_FALSE(VideoCommon::CollectedIsClean(CollectMode::Off, true, gpu(false)));
    CHECK(calls == 2);
}

TEST_CASE("policy held write answer: only one aligned 4 KiB range is a page held whole", "[policy-pure][held-write-answer]") {
    CHECK(VideoCommon::IsWholeCleanPage(0x12345000, 4096));
    CHECK_FALSE(VideoCommon::IsWholeCleanPage(0x12345800, 4096));
    CHECK_FALSE(VideoCommon::IsWholeCleanPage(0x12345000, 2048)); // a transformation of the 64 B grain
    CHECK_FALSE(VideoCommon::IsWholeCleanPage(0x12345000, 8192));
}

TEST_CASE("policy held write mirror: a write the clean-page memo held is rechecked after its store, kept once while pending, "
          "and a new list page moves the memo's GPU epoch",
          "[policy-pure][held-write-answer]") {
    constexpr std::uint64_t Page = VideoCommon::HeldWriteMirror::PageSize;
    auto mirror = std::make_unique<VideoCommon::HeldWriteMirror>();
    (void)VideoCommon::HeldWriteMirror::CompleteHeldAnswers(); // nothing pending from another case
    CHECK(VideoCommon::HeldWriteMirror::PendingMirror() == nullptr);
    // The miss: the rasterizer kept the write on this thread; the memo takes the mirror from there.
    mirror->NoteCollected(Addr + 0x10, 8);
    CHECK(VideoCommon::HeldWriteMirror::PendingMirror() == mirror.get());
    CHECK_FALSE(VideoCommon::HeldWriteMirror::CompleteHeldAnswers());
    CHECK(VideoCommon::HeldWriteMirror::PendingMirror() == nullptr);
    // The same page kept many times before one completion: once (more than the thread keeps would answer true).
    for (int i = 0; i < 6; ++i) {
        VideoCommon::HeldWriteMirror::NoteCollectedBy(*mirror, Addr, Page);
    }
    CHECK_FALSE(VideoCommon::HeldWriteMirror::CompleteHeldAnswers());
    // Every store completes: the next hit is kept again, and a page listed between the hit and the store is seen.
    VideoCommon::HeldWriteMirror::NoteCollectedBy(*mirror, Addr, Page);
    const auto gpu_epoch = VideoCommon::SessionCleanMemoGpuEpoch().load();
    mirror->ListPages(Addr, Page);
    CHECK(VideoCommon::SessionCleanMemoGpuEpoch().load() == gpu_epoch + 1);
    CHECK(VideoCommon::HeldWriteMirror::CompleteHeldAnswers());
    // Two pages alternating are both kept: a listed second page is seen.
    VideoCommon::HeldWriteMirror::NoteCollectedBy(*mirror, Addr + 4 * Page, Page);
    VideoCommon::HeldWriteMirror::NoteCollectedBy(*mirror, Addr, Page);
    CHECK(VideoCommon::HeldWriteMirror::CompleteHeldAnswers());
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.182 (native_read_back=trap): video_core/buffer_cache/read_traps.h, the buffer cache's side of
// the read traps. Run by tools/policy-harness (-O2, ASan+UBSan).

#include <optional>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/range_sets.h"
#include "common/range_sets.inc"
#include "video_core/buffer_cache/read_traps.h"

namespace {
namespace RT = VideoCommon::ReadTraps;
constexpr u64 Page = RT::PAGE_SIZE;
using Parts = std::vector<std::pair<u64, u64>>;

Parts ArmParts(RT::Tracker& tracker, u64 address, u64 size, u64* bytes = nullptr) {
    Parts parts;
    const u64 armed = tracker.Arm(address, size, [&](u64 part, u64 part_size) { parts.emplace_back(part, part_size); });
    if (bytes != nullptr) {
        *bytes = armed;
    }
    return parts;
}

} // namespace

TEST_CASE("policy native_read_back, read traps: only the traps native channels need, with the policy at trap", "[policy-pure]") {
    CHECK(RT::Active(true, false));
    CHECK_FALSE(RT::Active(true, true));   // other channels copy everything back at fences
    CHECK_FALSE(RT::Active(false, false)); // fence: the old path
    CHECK_FALSE(RT::Active(false, true));
}

TEST_CASE("policy native_read_back, read traps tracker: a GPU write arms its whole pages once, and only the parts not armed yet", "[policy-pure]") {
    RT::Tracker tracker;
    u64 bytes = 0;
    // A write inside one page arms that page.
    CHECK(ArmParts(tracker, 10 * Page + 100, 8, &bytes) == Parts{{10 * Page, Page}});
    CHECK(bytes == Page);
    CHECK(tracker.Armed(10 * Page, 1));
    // The GPU writes it again before any read: nothing to tell the core.
    CHECK(ArmParts(tracker, 10 * Page, Page, &bytes).empty());
    CHECK(bytes == 0);
    // A write over it and its neighbours arms only the neighbours, in order.
    CHECK(ArmParts(tracker, 9 * Page + 1, 2 * Page + 2, &bytes) == Parts{{9 * Page, Page}, {11 * Page, Page}});
    CHECK(bytes == 2 * Page);
    // A hole in the middle of armed pages.
    tracker.Forget(10 * Page + 5, 1);
    CHECK_FALSE(tracker.Armed(10 * Page, Page));
    CHECK(tracker.Armed(9 * Page, Page));
    CHECK(tracker.Armed(11 * Page, Page));
    CHECK(ArmParts(tracker, 8 * Page, 5 * Page, &bytes) == Parts{{8 * Page, Page}, {10 * Page, Page}, {12 * Page, Page}});
    CHECK(bytes == 3 * Page);
    // An empty write arms nothing.
    CHECK(ArmParts(tracker, 40 * Page, 0, &bytes).empty());
    CHECK(bytes == 0);
    CHECK_FALSE(tracker.Armed(40 * Page, Page));
}

TEST_CASE("policy native_read_back, read traps tracker: a read forgets its pages, and the next GPU write arms them again", "[policy-pure]") {
    RT::Tracker tracker;
    ArmParts(tracker, 0, 4 * Page);
    tracker.Forget(Page + 7, Page); // the read touches pages 1 and 2
    CHECK(tracker.Armed(0, Page));
    CHECK_FALSE(tracker.Armed(Page, 2 * Page));
    CHECK(tracker.Armed(3 * Page, Page));
    CHECK(ArmParts(tracker, 0, 4 * Page) == Parts{{Page, 2 * Page}});
    // Forgetting nothing changes nothing.
    tracker.Forget(Page, 0);
    CHECK(tracker.Armed(Page, Page));
}

TEST_CASE("policy native_read_back, read traps answer: the read flushes when the buffer cache holds GPU writes over its area", "[policy-pure]") {
    Parts asked;
    const auto modified = [&asked](bool answer) {
        return [&asked, answer](u64 start, u64 size) {
            asked.emplace_back(start, size);
            return answer;
        };
    };
    // No texture: the read's pages; GPU-modified, so it flushes (the old path answered preemptive here).
    auto area = RT::ReadArea(5 * Page + 12, 8, std::nullopt, modified(true));
    CHECK(area.start_address == 5 * Page);
    CHECK(area.end_address == 6 * Page);
    CHECK_FALSE(area.preemtive);
    CHECK(area.found == VideoCore::FlushFound::Buffer); // on the read's own pages: no second question
    CHECK(asked == Parts{{5 * Page, Page}});
    // Not GPU-modified: nothing to flush. A read across a page boundary takes both pages.
    asked.clear();
    area = RT::ReadArea(5 * Page + Page - 2, 4, std::nullopt, modified(false));
    CHECK(area.start_address == 5 * Page);
    CHECK(area.end_address == 7 * Page);
    CHECK(area.preemtive);
    CHECK(area.found == VideoCore::FlushFound::Nothing);
    CHECK(asked == Parts{{5 * Page, 2 * Page}});
    // A texture area that needs no flush: the buffer cache is asked over the texture's area.
    asked.clear();
    const VideoCore::RasterizerDownloadArea clean{.start_address = 4 * Page, .end_address = 9 * Page, .preemtive = true};
    area = RT::ReadArea(5 * Page, 4, clean, modified(true));
    CHECK(area.start_address == 4 * Page);
    CHECK(area.end_address == 9 * Page);
    CHECK_FALSE(area.preemtive);
    // The area is wider than the read: the read's own page is asked too (docs/critical-path-study.md 10.164 verify).
    CHECK(area.found == VideoCore::FlushFound::Buffer);
    CHECK(asked == Parts{{4 * Page, 5 * Page}, {5 * Page, Page}});
    // GPU-written bytes only beside the read's page, elsewhere in the texture's area.
    asked.clear();
    area = RT::ReadArea(5 * Page, 4, clean, [&asked](u64 start, u64 length) {
        asked.emplace_back(start, length);
        return start != 5 * Page;
    });
    CHECK_FALSE(area.preemtive);
    CHECK(area.found == VideoCore::FlushFound::BufferBeside);
    CHECK(asked == Parts{{4 * Page, 5 * Page}, {5 * Page, Page}});
    asked.clear();
    area = RT::ReadArea(5 * Page, 4, clean, modified(false));
    CHECK(area.preemtive);
    CHECK(area.found == VideoCore::FlushFound::Nothing);
    // A texture area that flushes: it flushes whatever the buffer cache holds (the flush covers both caches).
    asked.clear();
    const VideoCore::RasterizerDownloadArea dirty{.start_address = 4 * Page,
                                                  .end_address = 9 * Page,
                                                  .preemtive = false,
                                                  .found = VideoCore::FlushFound::Image};
    area = RT::ReadArea(5 * Page, 4, dirty, modified(false));
    CHECK(area.start_address == 4 * Page);
    CHECK(area.end_address == 9 * Page);
    CHECK_FALSE(area.preemtive);
    CHECK(area.found == VideoCore::FlushFound::Image); // the texture cache's finding is kept
    CHECK(asked.empty());
}

TEST_CASE("policy native_read_back, GR1-F1: uncache or delete forgets buffer read traps so re-cache and GPU write re-arm",
          "[policy-pure]") {
    RT::Tracker tracker;
    // Empty forget is a no-op.
    tracker.Forget(Page, Page);
    CHECK_FALSE(tracker.Armed(Page, Page));

    // Arm two pages (one representing the buffer page that leaves cache, one representing an untouched neighbor).
    REQUIRE(ArmParts(tracker, 2 * Page + 16, 4) == Parts{{2 * Page, Page}});
    REQUIRE(ArmParts(tracker, 3 * Page + 16, 4) == Parts{{3 * Page, Page}});

    // Buffer page 2 leaves cache (WriteMemory / DeleteBuffer): tracker forgets only page 2.
    tracker.Forget(2 * Page + 64, 12);
    CHECK_FALSE(tracker.Armed(2 * Page, Page));
    CHECK(tracker.Armed(3 * Page, Page));

    // After re-cache, the next GPU write on page 2 re-arms it, while untouched page 3 stays armed without a second arm.
    CHECK(ArmParts(tracker, 2 * Page + 32, 8) == Parts{{2 * Page, Page}});
    CHECK(ArmParts(tracker, 3 * Page + 32, 8).empty());

    // Two distinct device pages (D1, D2) aliased to one virtual page: forgetting D1 alone does not forget D2, so both
    // must be forgotten when their device ranges leave tracking.
    constexpr u64 d1 = 10 * Page;
    constexpr u64 d2 = 20 * Page;
    REQUIRE(ArmParts(tracker, d1, 16) == Parts{{d1, Page}});
    REQUIRE(ArmParts(tracker, d2, 16) == Parts{{d2, Page}});
    tracker.Forget(d1, Page);
    CHECK_FALSE(tracker.Armed(d1, Page));
    CHECK(tracker.Armed(d2, Page));
    CHECK(ArmParts(tracker, d1, 16) == Parts{{d1, Page}});
    tracker.Forget(d2, Page);
    CHECK(ArmParts(tracker, d2, 16) == Parts{{d2, Page}});
}

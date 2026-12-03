// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.182 (native_read_back=trap) and docs/critical-path-study.md 10.164 with 10.168 item 1 (GR1):
// core/read_trap_pages.h, the core's side of the read traps. Run by tools/policy-harness (-O2, ASan+UBSan).

#include <array>
#include <atomic>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "core/read_trap_pages.h"
#include "video_core/rasterizer_download_area.h"

namespace {
namespace RT = Core::Memory::ReadTraps;
using Runs = std::vector<std::pair<u64, u64>>;
using PageList = std::vector<u64>;

/// The storage of the tests: a plain vector of words (the core's is reserved and committed on demand).
struct VectorWords {
    std::vector<std::atomic<u64>> words;
    void Reset(u64 count) {
        words = std::vector<std::atomic<u64>>(count);
    }
    [[nodiscard]] u64 Load(u64 index) const {
        return words[index].load(std::memory_order_acquire);
    }
    std::atomic<u64>& At(u64 index) {
        return words[index];
    }
};
using Map = RT::PageMap<VectorWords>;

constexpr auto all_cached = [](u64) { return true; };
constexpr auto no_protect = [](u64, u64) {};
constexpr auto no_bump = [] {};
} // namespace

TEST_CASE("policy native_read_back, read trap pages: the core protects armed pages only without reactive flushing, with fastmem, never under NCE",
          "[policy-pure]") {
    CHECK(RT::SelectiveProtection(true, false, true, false));
    CHECK_FALSE(RT::SelectiveProtection(false, false, true, false)); // policy off: the old path
    CHECK_FALSE(RT::SelectiveProtection(true, true, true, false));   // reactive flushing already traps every read
    CHECK_FALSE(RT::SelectiveProtection(true, false, false, false)); // no fastmem: every cached read is a callback
    CHECK_FALSE(RT::SelectiveProtection(true, false, true, true));   // NCE takes every fault as a write
    // Without selective protection every read of a cached page asks, as today; with it, only those over an armed page.
    CHECK(RT::AsksRasterizer(false, false));
    CHECK(RT::AsksRasterizer(false, true));
    CHECK(RT::AsksRasterizer(true, true));
    CHECK_FALSE(RT::AsksRasterizer(true, false));
    // A recache that gives cached pages a permission with the traps on reprotects the armed ones (10.168 GR-B2).
    CHECK(RT::ReprotectAfterCache(true, true, true));
    CHECK_FALSE(RT::ReprotectAfterCache(false, true, true)); // no traps: no armed page
    CHECK_FALSE(RT::ReprotectAfterCache(true, false, true)); // uncached: the pages leave the map (PageMap::Clear)
    CHECK_FALSE(RT::ReprotectAfterCache(true, true, false)); // no permission given: nothing to take back
}

TEST_CASE("policy guest_read_protection, mode in effect: anything but blanket needs read traps and reactive flushing; "
          "owner runs as blanket until GR2 (critical-path-study.md 10.164, 10.168 GR-B3 b)",
          "[policy-pure]") {
    using RT::Protection;
    using RT::ProtectionFallback;
    const auto is = [](RT::EffectiveProtection effective, Protection mode, ProtectionFallback fallback) {
        return effective.mode == mode && effective.fallback == fallback;
    };
    for (const bool traps : {false, true}) {
        for (const bool reactive : {false, true}) {
            CHECK(is(RT::DecideProtection(Protection::Blanket, traps, reactive), Protection::Blanket,
                     ProtectionFallback::None));
        }
    }
    CHECK(is(RT::DecideProtection(Protection::Verify, true, true), Protection::Verify, ProtectionFallback::None));
    // native_read_back=fence: no owner arms; said first, whatever reactive flushing is.
    CHECK(is(RT::DecideProtection(Protection::Verify, false, true), Protection::Blanket, ProtectionFallback::NoReadTraps));
    CHECK(is(RT::DecideProtection(Protection::Verify, false, false), Protection::Blanket, ProtectionFallback::NoReadTraps));
    CHECK(is(RT::DecideProtection(Protection::Owner, false, true), Protection::Blanket, ProtectionFallback::NoReadTraps));
    // Reactive flushing off: the selective protection of before runs; no blanket protection to compare against.
    CHECK(is(RT::DecideProtection(Protection::Verify, true, false), Protection::Blanket,
             ProtectionFallback::ReactiveFlushingOff));
    CHECK(is(RT::DecideProtection(Protection::Owner, true, false), Protection::Blanket,
             ProtectionFallback::ReactiveFlushingOff));
    CHECK(is(RT::DecideProtection(Protection::Owner, true, true), Protection::Blanket, ProtectionFallback::OwnerNotYet));
}

TEST_CASE("policy guest_read_protection, verify: a flush found on the read's pages with no armed page is disagree; "
          "beside them it is not (critical-path-study.md 10.168 GR-B5)",
          "[policy-pure]") {
    using RT::Verdict;
    CHECK(RT::JudgeRead(true, false, true) == Verdict::Agree);
    CHECK(RT::JudgeRead(true, false, false) == Verdict::Disagree);
    CHECK(RT::JudgeRead(true, true, false) == Verdict::Disagree); // on the read's pages wins over beside
    CHECK(RT::JudgeRead(false, true, false) == Verdict::Beside);
    CHECK(RT::JudgeRead(false, true, true) == Verdict::Beside);
    CHECK(RT::JudgeRead(false, false, false) == Verdict::NotFound);
    CHECK(RT::JudgeRead(false, false, true) == Verdict::NotFound); // armed and nothing found: a flush more, not a defect
}

TEST_CASE("policy guest_read_protection, read sites: every caller of HandleRasterizerDownload decides through one "
          "helper; blanket and verify keep today's path, owner asks only over an armed page (critical-path-study.md "
          "10.168 GR-B3 a)",
          "[policy-pure]") {
    using RT::Protection;
    using RT::ReadSite;
    constexpr std::array sites{ReadSite::Value, ReadSite::Block, ReadSite::Copy, ReadSite::Acquire,
                               ReadSite::CacheInvalidate};
    int asked = 0;
    const auto armed = [&asked](bool value) {
        return [&asked, value] {
            ++asked;
            return value;
        };
    };
    for (const ReadSite site : sites) {
        INFO(static_cast<int>(site));
        // Owner: the map decides at every site.
        CHECK(RT::SiteAsksRasterizer(Protection::Owner, true, site, armed(true)));
        CHECK_FALSE(RT::SiteAsksRasterizer(Protection::Owner, true, site, armed(false)));
        CHECK_FALSE(RT::SiteAsksRasterizer(Protection::Owner, false, site, armed(false)));
        // Blanket and verify without selective protection: every read asks, and the map is not read.
        for (const Protection mode : {Protection::Blanket, Protection::Verify}) {
            asked = 0;
            CHECK(RT::SiteAsksRasterizer(mode, false, site, armed(false)));
            CHECK(asked == 0);
        }
    }
    // Blanket with selective protection (reactive flushing off): Read<T> asks only over an armed page, as before; the
    // block, copy, acquire and cache sites keep asking every time, as before.
    CHECK(RT::SiteAsksRasterizer(Protection::Blanket, true, ReadSite::Value, armed(true)));
    CHECK_FALSE(RT::SiteAsksRasterizer(Protection::Blanket, true, ReadSite::Value, armed(false)));
    for (const ReadSite site : {ReadSite::Block, ReadSite::Copy, ReadSite::Acquire, ReadSite::CacheInvalidate}) {
        CHECK(RT::SiteAsksRasterizer(Protection::Blanket, true, site, armed(false)));
    }
    CHECK(static_cast<int>(Protection::Blanket) == 0);
    CHECK(static_cast<int>(Protection::Owner) == 1);
    CHECK(static_cast<int>(Protection::Verify) == 2);
}

TEST_CASE("policy guest_read_protection, guest runs: a device range walks to runs of guest pages, skipping pages with "
          "no CPU backing; two runs that are not contiguous stay two (critical-path-study.md 10.178 GR-B6)",
          "[policy-pure]") {
    // Device pages 100..108: 100-102 back guest pages 500-502 of process 1, 103 has no backing, 104-105 back 900-901 of
    // process 1 (not contiguous with 502), 106 backs 902 of process 2, 107 backs 903 of process 2.
    const auto backing = [](u64 device_page) -> std::pair<int, u64> {
        switch (device_page) {
        case 100: return {1, 500};
        case 101: return {1, 501};
        case 102: return {1, 502};
        case 103: return {1, 0};
        case 104: return {1, 900};
        case 105: return {1, 901};
        case 106: return {2, 902};
        case 107: return {2, 903};
        default: return {0, 0};
        }
    };
    std::vector<std::tuple<int, u64, u64>> runs;
    RT::ForEachGuestRun(100, 108, backing, [&](int process, u64 first, u64 count) { runs.emplace_back(process, first, count); });
    // Guest pages, not device pages: disarming the map with the device range would clear pages 100..107 of the process.
    CHECK(runs == std::vector<std::tuple<int, u64, u64>>{{1, 500, 3}, {1, 900, 2}, {2, 902, 2}});
    runs.clear();
    RT::ForEachGuestRun(103, 104, backing, [&](int process, u64 first, u64 count) { runs.emplace_back(process, first, count); });
    CHECK(runs.empty());
    // Guest pages that go backwards are a new run too.
    const auto backwards = [](u64 device_page) { return std::pair<int, u64>{1, 50 - device_page}; };
    RT::ForEachGuestRun(0, 2, backwards, [&](int process, u64 first, u64 count) { runs.emplace_back(process, first, count); });
    CHECK(runs == std::vector<std::tuple<int, u64, u64>>{{1, 50, 1}, {1, 49, 1}});
}

TEST_CASE("policy native_read_back, read trap pages: arming protects runs of cached pages not armed yet", "[policy-pure]") {
    Map map;
    map.Reset(1024);
    const std::set<u64> uncached{13};
    Runs runs;
    const auto is_cached = [&](u64 page) { return !uncached.contains(page); };
    const auto protect = [&](u64 first, u64 count) { runs.emplace_back(first, count); };
    CHECK(map.Arm(10, 16, is_cached, true, protect, no_bump).armed == 5);
    CHECK(runs == Runs{{10, 3}, {14, 2}}); // page 13 is not cached: left out, the run splits
    CHECK(map.Count() == 5);
    CHECK(map.Armed(10, 11));
    CHECK_FALSE(map.Armed(13, 14));
    CHECK_FALSE(map.Armed(16, 100));
    CHECK_FALSE(map.Armed(0, 10));
    // Armed again with a neighbour: only the neighbour is protected.
    runs.clear();
    CHECK(map.Arm(9, 12, is_cached, true, protect, no_bump).armed == 1);
    CHECK(runs == Runs{{9, 1}});
    CHECK(map.Count() == 6);
    // Nothing new: no protection call.
    runs.clear();
    CHECK(map.Arm(10, 13, is_cached, true, protect, no_bump).armed == 0);
    CHECK(runs.empty());
    // In shadow (no protection asked) the bits move and nothing is protected.
    CHECK(map.Arm(100, 103, is_cached, false, protect, no_bump).armed == 3);
    CHECK(runs.empty());
    CHECK(map.Armed(102, 103));
}

TEST_CASE("policy native_read_back, read trap pages: a read disarms its armed pages and gives each its read permission back", "[policy-pure]") {
    Map map;
    map.Reset(1024);
    map.Arm(20, 25, all_cached, true, no_protect, no_bump);
    PageList unprotected;
    CHECK(map.Disarm(21, 23, [&](u64 page) { unprotected.push_back(page); }) == 2);
    CHECK(unprotected == PageList{21, 22});
    CHECK(map.Count() == 3);
    CHECK_FALSE(map.Armed(21, 23));
    CHECK(map.Armed(20, 21));
    CHECK(map.Armed(23, 25));
    unprotected.clear();
    CHECK(map.Disarm(0, 20, [&](u64 page) { unprotected.push_back(page); }) == 0);
    CHECK(unprotected.empty());
    // A page cached again with read permission loses it again while it stays armed.
    PageList reprotected;
    CHECK(map.Reprotect(19, 30, [&](u64 page) { reprotected.push_back(page); }) == 3);
    CHECK(reprotected == PageList{20, 23, 24});
    CHECK(map.Disarm(0, 100, [](u64) {}) == 3);
    CHECK(map.Count() == 0);
}

TEST_CASE("policy guest_read_protection, page map: arming moves the generation, sets the bit, protects, and moves the "
          "generation again, in that order (critical-path-study.md 10.168 GR-B2, arm row)",
          "[policy-pure]") {
    Map map;
    map.Reset(4096);
    std::vector<std::string> events;
    const auto bump = [&] { events.push_back("bump"); };
    const auto protect = [&](u64 first, u64 count) {
        // The bits are set before the protection: a reader that finds the page without read permission asks, and a
        // fault on a page whose bit is still 0 would be served from guest memory.
        CHECK(map.Armed(first, first + count));
        events.push_back("protect " + std::to_string(first) + "+" + std::to_string(count));
    };
    const u64 before = map.Generation();
    const auto result = map.Arm(64, 70, all_cached, true, protect, bump);
    CHECK(result.armed == 6);
    CHECK(events == std::vector<std::string>{"bump", "protect 64+6", "bump"});
    CHECK(map.Generation() != before);
    // Nothing changed: one bump (the GPU write still drops the cores' areas), no protection, no second bump; the map's
    // generation moves anyway (a disarm of an area taken before this arm must be refused).
    events.clear();
    const u64 middle = map.Generation();
    CHECK(map.Arm(64, 70, all_cached, true, protect, bump).armed == 0);
    CHECK(events == std::vector<std::string>{"bump"});
    CHECK(map.Generation() != middle);
    // In shadow: one bump, no protection and no second bump, the bits set.
    events.clear();
    CHECK(map.Arm(200, 202, all_cached, false, protect, bump).armed == 2);
    CHECK(events == std::vector<std::string>{"bump"});
    CHECK(map.Armed(200, 202));
}

TEST_CASE("policy guest_read_protection, page map: a read disarms the bit before the read permission comes back, only "
          "on the pages that changed (10.168 GR-B2, disarm row)",
          "[policy-pure]") {
    Map map;
    map.Reset(4096);
    map.Arm(130, 133, all_cached, true, no_protect, no_bump);
    PageList unprotected;
    CHECK(map.Disarm(128, 140, [&](u64 page) {
        // Read permission on a page whose bit is still 1 would let a fastmem read skip the flush the bit stands for.
        CHECK_FALSE(map.Armed(page, page + 1));
        unprotected.push_back(page);
    }) == 3);
    CHECK(unprotected == PageList{130, 131, 132});
    // Disarming again changes nothing and calls nothing.
    unprotected.clear();
    CHECK(map.Disarm(128, 140, [&](u64 page) { unprotected.push_back(page); }) == 0);
    CHECK(unprotected.empty());
    CHECK(map.Count() == 0);
}

TEST_CASE("policy guest_read_protection, page map: a recache reprotects only the armed pages; leaving the cache clears "
          "bits with no protection call (10.168 GR-B2, recache and uncache rows)",
          "[policy-pure]") {
    Map map;
    map.Reset(4096);
    map.Arm(10, 12, all_cached, true, no_protect, no_bump);
    map.Arm(70, 71, all_cached, true, no_protect, no_bump);
    PageList reprotected;
    CHECK(map.Reprotect(0, 128, [&](u64 page) { reprotected.push_back(page); }) == 3);
    CHECK(reprotected == PageList{10, 11, 70});
    CHECK(map.Count() == 3);
    // Uncached or unmapped: the bits go, the count with them, and a later read finds nothing armed.
    CHECK(map.Clear(11, 71) == 2);
    CHECK(map.Count() == 1);
    CHECK(map.Armed(10, 11));
    CHECK_FALSE(map.Armed(11, 128));
    CHECK(map.Clear(0, 4096) == 1);
    CHECK(map.Count() == 0);
}

TEST_CASE("policy guest_read_protection, page map: the area a read hands back is disarmed only when no arm ran since the "
          "reader took the generation (10.168 GR-B4 item 3, 10.178 GR-B6)",
          "[policy-pure]") {
    Map map;
    map.Reset(4096);
    map.Arm(300, 310, all_cached, false, no_protect, no_bump);
    const u64 seen = map.Generation();
    auto area = map.DisarmArea(300, 305, seen, [](u64) {});
    CHECK_FALSE(area.refused);
    CHECK(area.disarmed == 5);
    CHECK_FALSE(map.Armed(300, 305));
    // An arm since: refused, the pages stay armed (the next read flushes again: one flush more, never one less).
    const u64 stale = map.Generation();
    map.Arm(400, 401, all_cached, false, no_protect, no_bump);
    area = map.DisarmArea(305, 310, stale, [](u64) {});
    CHECK(area.refused);
    CHECK(area.disarmed == 0);
    CHECK(map.Armed(305, 310));
    area = map.DisarmArea(305, 310, map.Generation(), [](u64) {});
    CHECK_FALSE(area.refused);
    CHECK(area.disarmed == 5);
}

TEST_CASE("policy guest_read_protection, page map: words and their edges, and pages past the map are counted, not armed",
          "[policy-pure]") {
    Map map;
    map.Reset(200); // four words, the last one partial
    CHECK(map.PageCount() == 200);
    CHECK(map.Arm(63, 65, all_cached, false, no_protect, no_bump).armed == 2); // across a word edge
    CHECK(map.Armed(63, 64));
    CHECK(map.Armed(64, 65));
    CHECK_FALSE(map.Armed(0, 63));
    CHECK_FALSE(map.Armed(65, 200));
    CHECK(map.Armed(0, 200));
    const auto past = map.Arm(198, 205, all_cached, false, no_protect, no_bump);
    CHECK(past.armed == 2);
    CHECK(past.outside == 5);
    CHECK(map.Armed(199, 300));
    CHECK(map.Arm(500, 510, all_cached, false, no_protect, no_bump).outside == 10);
    CHECK(map.Count() == 4);
    PageList all;
    map.Reprotect(0, 1000, [&](u64 page) { all.push_back(page); });
    CHECK(all == PageList{63, 64, 198, 199});
    // A reset gives a fresh map: nothing armed.
    map.Reset(200);
    CHECK(map.Count() == 0);
    CHECK_FALSE(map.Armed(0, 200));
}

TEST_CASE("GR1-F1 keeps image and incomplete buffer reads armed", "[policy-pure][gr1-f1]") {
    Map map;
    map.Reset(64);
    map.Arm(4, 6, all_cached, false, no_protect, no_bump);
    const auto generation = map.Generation();

    VideoCore::RasterizerDownloadArea image{};
    image.ConfirmBufferDisarm(true);
    CHECK_FALSE(image.clean_for_disarm);
    CHECK(map.Armed(4, 5));

    VideoCore::RasterizerDownloadArea buffer{};
    buffer.buffer_only = true;
    buffer.ConfirmBufferDisarm(false);
    CHECK_FALSE(buffer.clean_for_disarm);
    CHECK(map.Armed(5, 6));

    buffer.ConfirmBufferDisarm(true);
    REQUIRE(buffer.clean_for_disarm);
    const auto result = map.DisarmArea(5, 6, generation, [](u64) {});
    CHECK(result.disarmed == 1);
    CHECK_FALSE(map.Armed(5, 6));
    CHECK(map.Armed(4, 5));
}

TEST_CASE("GR1-F1 rearming an already-armed page rejects an older read confirmation",
          "[policy-pure][gr1-f1]") {
    Map map;
    map.Reset(64);
    map.Arm(4, 5, all_cached, false, no_protect, no_bump);
    const auto old_generation = map.Generation();

    CHECK(map.Arm(4, 5, all_cached, false, no_protect, no_bump).armed == 0);
    const auto result = map.DisarmArea(4, 5, old_generation, [](u64) {});
    CHECK(result.refused);
    CHECK(result.disarmed == 0);
    CHECK(map.Armed(4, 5));
}

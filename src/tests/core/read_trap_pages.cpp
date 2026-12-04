// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.182 (native_read_back=trap) and docs/critical-path-study.md 10.164 with 10.168 item 1 (GR1):
// core/read_trap_pages.h, the core's side of the read traps. Run by tools/policy-harness (-O2, ASan+UBSan).

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "common/alignment.h"
#include "core/read_trap_pages.h"
#include "video_core/buffer_cache/read_traps.h"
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

namespace {
namespace Gr2Model {

constexpr u64 kPageBits = 12;
constexpr u64 kPageSize = u64{1} << kPageBits;

[[nodiscard]] constexpr bool RangesOverlap(DAddr a_begin, std::size_t a_size, DAddr b_begin, std::size_t b_size) {
    if (a_size == 0 || b_size == 0) {
        return false;
    }
    const u64 a_end = a_begin + static_cast<u64>(a_size);
    const u64 b_end = b_begin + static_cast<u64>(b_size);
    return a_begin < b_end && b_begin < a_end;
}

struct ReadOutcome {
    RT::Verdict verdict{RT::Verdict::NotFound};
    bool armed_before{};
    bool owner_would_ask{};
    bool disarmed_area{};
    VideoCore::RasterizerDownloadArea returned_area{};
    VideoCore::RasterizerDownloadArea flush_area{};
};

/// Models Core::Memory::Memory's read-trap state and Verify/Owner interactions using the real PageMap, JudgeRead,
/// SiteAsksRasterizer, and ReprotectAfterCache helpers.
struct MemoryModel {
    Map read_trap_pages{};
    std::vector<bool> cached_pages{};
    bool read_traps_policy{true};
    bool reactive_flushing{true};
    bool fastmem{true};
    bool nce{false};
    RT::Protection guest_read_protection{RT::Protection::Verify};
    u64 read_trap_generation{0};
    VideoCore::RasterizerDownloadArea cached_read_area{};
    u64 cached_read_area_generation{0};
    u64 agree_count{0};
    u64 disagree_image_count{0};
    u64 disagree_buffer_count{0};
    u64 beside_count{0};
    u64 not_found_count{0};
    u64 armed_during_count{0};
    u64 reprotect_count{0};
    u64 disarm_refused_count{0};
    u64 disarm_pages_count{0};
    u64 clear_pages_count{0};

    explicit MemoryModel(u64 virtual_page_count) {
        read_trap_pages.Reset(virtual_page_count);
        cached_pages.assign(static_cast<std::size_t>(virtual_page_count), false);
    }

    [[nodiscard]] bool SelectiveReadTraps() const {
        return RT::SelectiveProtection(read_traps_policy, reactive_flushing, fastmem, nce);
    }

    [[nodiscard]] bool IsCachedPage(u64 vpage) const {
        return vpage < cached_pages.size() && cached_pages[static_cast<std::size_t>(vpage)];
    }

    [[nodiscard]] bool ReadTrapArmed(u64 vaddr, u64 size) const {
        if (size == 0 || read_trap_pages.Count() == 0) {
            return false;
        }
        return read_trap_pages.Armed(vaddr >> kPageBits, ((vaddr + size - 1) >> kPageBits) + 1);
    }

    [[nodiscard]] bool ReadAsksRasterizer(RT::Protection mode, u64 vaddr, u64 size, RT::ReadSite site) const {
        return RT::SiteAsksRasterizer(mode, SelectiveReadTraps(), site, [&] { return ReadTrapArmed(vaddr, size); });
    }

    void RasterizerMarkRegionCached(u64 vaddr, u64 size, bool cached) {
        if (size == 0) {
            return;
        }
        const u64 first_page = vaddr >> kPageBits;
        const u64 end_page = ((vaddr + size - 1) >> kPageBits) + 1;
        // Mirrors memory.cpp:585: recaching with reactive flushing off restores read permission, so armed pages must
        // be reprotected.
        const bool gives_permission = !cached || !reactive_flushing;
        if (RT::ReprotectAfterCache(read_traps_policy, cached, gives_permission) && read_trap_pages.Count() != 0) {
            reprotect_count += read_trap_pages.Reprotect(first_page, end_page, [](u64) {});
        }
        for (u64 page = first_page; page < end_page; ++page) {
            if (page < cached_pages.size()) {
                cached_pages[static_cast<std::size_t>(page)] = cached;
            }
        }
        if (!cached) {
            // Mirrors memory.cpp:648-669 ClearReadTrapPages: pages leaving the cache drop their owner-map arm bits.
            if (guest_read_protection == RT::Protection::Verify && read_trap_pages.Count() != 0) {
                clear_pages_count += read_trap_pages.Clear(first_page, end_page);
            }
        }
    }

    void RasterizerArmReadTraps(u64 vaddr, u64 size, RT::Owner owner) {
        if (size == 0) {
            return;
        }
        const u64 first_page = vaddr >> kPageBits;
        const u64 end_page = ((vaddr + size - 1) >> kPageBits) + 1;
        const bool selective = SelectiveReadTraps();
        if (owner == RT::Owner::Image) {
            if (guest_read_protection != RT::Protection::Verify) {
                return;
            }
            (void)read_trap_pages.Arm(
                first_page, end_page, [&](u64 page) { return IsCachedPage(page); }, false, [](u64, u64) {},
                [&] { ++read_trap_generation; });
            return;
        }
        const bool shadow = !selective && guest_read_protection == RT::Protection::Verify;
        if (!selective && !shadow) {
            ++read_trap_generation;
            return;
        }
        (void)read_trap_pages.Arm(
            first_page, end_page, [&](u64 page) { return IsCachedPage(page); }, selective, [](u64, u64) {},
            [&] { ++read_trap_generation; });
    }

    bool DisarmReadTrapsIfUnchanged(u64 vaddr, u64 size, u64 generation) {
        if (size == 0) {
            return true;
        }
        const u64 first_page = vaddr >> kPageBits;
        const u64 end_page = ((vaddr + size - 1) >> kPageBits) + 1;
        const auto result = read_trap_pages.DisarmArea(first_page, end_page, generation, [](u64) {});
        if (result.refused) {
            ++disarm_refused_count;
            return false;
        }
        disarm_pages_count += result.disarmed;
        return true;
    }

    RT::Verdict VerifyRead(const VideoCore::RasterizerDownloadArea& area, u64 vaddr, u64 size, bool armed_before,
                           u64 generation) {
        const bool is_image = area.found == VideoCore::FlushFound::Image;
        const bool on_read = is_image || area.found == VideoCore::FlushFound::Buffer;
        RT::Verdict verdict = RT::JudgeRead(on_read, area.found == VideoCore::FlushFound::BufferBeside, armed_before);
        if (verdict == RT::Verdict::Disagree && read_trap_pages.Generation() != generation &&
            ReadTrapArmed(vaddr, size)) {
            verdict = RT::Verdict::Agree;
            ++armed_during_count;
        }
        switch (verdict) {
        case RT::Verdict::Agree:
            ++agree_count;
            break;
        case RT::Verdict::Disagree:
            if (is_image) {
                ++disagree_image_count;
            } else {
                ++disagree_buffer_count;
            }
            break;
        case RT::Verdict::Beside:
            ++beside_count;
            break;
        case RT::Verdict::NotFound:
            ++not_found_count;
            break;
        }
        return verdict;
    }

    template <typename DeviceMem, typename OnCpuRead>
    ReadOutcome ReadThroughRasterizer(DeviceMem& dev_mem, DAddr daddr, std::size_t size, u64 vaddr,
                                      OnCpuRead&& on_cpu_read) {
        const u64 read_size = static_cast<u64>(size);
        const bool armed_before = ReadTrapArmed(vaddr, read_size);
        const u64 generation = read_trap_pages.Generation();
        const bool owner_would_ask =
            ReadAsksRasterizer(RT::Protection::Owner, vaddr, read_size, RT::ReadSite::Value);

        if (cached_read_area_generation != read_trap_generation) {
            cached_read_area = {};
            cached_read_area_generation = read_trap_generation;
        }

        const VideoCore::RasterizerDownloadArea area = on_cpu_read(daddr, read_size);
        const RT::Verdict verdict = VerifyRead(area, vaddr, read_size, armed_before, generation);

        if (!area.clean_for_disarm || !DisarmReadTrapsIfUnchanged(vaddr, read_size, generation)) {
            cached_read_area = {};
            return {
                .verdict = verdict,
                .armed_before = armed_before,
                .owner_would_ask = owner_would_ask,
                .disarmed_area = false,
                .returned_area = {},
                .flush_area = area,
            };
        }
        if (area.end_address > area.start_address && read_trap_pages.Count() != 0) {
            dev_mem.DisarmReadTrapArea(static_cast<DAddr>(area.start_address),
                                       static_cast<std::size_t>(area.end_address - area.start_address), this,
                                       generation);
        }
        cached_read_area = area;
        return {
            .verdict = verdict,
            .armed_before = armed_before,
            .owner_would_ask = owner_would_ask,
            .disarmed_area = true,
            .returned_area = area,
            .flush_area = area,
        };
    }
};

/// Models Core::DeviceMemoryManager: per-device-page cache refcounts, arbitrary device->virtual aliasing, and
/// ArmReadTraps/DisarmReadTrapArea via the real ForEachGuestRun.
struct DeviceMemoryModel {
    struct Backing {
        MemoryModel* process{};
        u64 vpage{};
    };

    std::unordered_map<u64, Backing> backing_by_dpage{};
    std::unordered_map<u64, int> cached_counts{};

    void MapDevicePage(u64 dpage, MemoryModel* process, u64 vpage) {
        backing_by_dpage[dpage] = Backing{.process = process, .vpage = vpage};
    }

    void MapDeviceRange(DAddr daddr, u64 size, MemoryModel* process, u64 vaddr) {
        const u64 page_count = Common::DivideUp(size, kPageSize);
        const u64 dpage_base = daddr >> kPageBits;
        const u64 vpage_base = vaddr >> kPageBits;
        for (u64 i = 0; i < page_count; ++i) {
            MapDevicePage(dpage_base + i, process, vpage_base + i);
        }
    }

    [[nodiscard]] Backing LookupBacking(u64 dpage) const {
        if (const auto it = backing_by_dpage.find(dpage); it != backing_by_dpage.end()) {
            return it->second;
        }
        return {};
    }

    void UpdatePagesCachedCount(DAddr addr, std::size_t size, s32 delta) {
        if (size == 0) {
            return;
        }
        const u64 page_begin = addr >> kPageBits;
        const u64 page_end = Common::DivideUp(addr + static_cast<u64>(size), kPageSize);
        MemoryModel* active_process = nullptr;
        u64 uncache_begin = 0;
        u64 uncache_pages = 0;
        u64 cache_begin = 0;
        u64 cache_pages = 0;
        u64 prev_vpage = 0;
        bool has_prev = false;

        const auto release_pending = [&] {
            if (uncache_pages > 0) {
                if (active_process != nullptr) {
                    active_process->RasterizerMarkRegionCached(uncache_begin << kPageBits, uncache_pages << kPageBits,
                                                               false);
                }
                uncache_pages = 0;
            }
            if (cache_pages > 0) {
                if (active_process != nullptr) {
                    active_process->RasterizerMarkRegionCached(cache_begin << kPageBits, cache_pages << kPageBits,
                                                               true);
                }
                cache_pages = 0;
            }
        };

        for (u64 dpage = page_begin; dpage < page_end; ++dpage) {
            const Backing backing = LookupBacking(dpage);
            if (backing.process == nullptr || backing.vpage == 0) {
                release_pending();
                has_prev = false;
                continue;
            }
            if (backing.process != active_process || !has_prev || backing.vpage != prev_vpage + 1) {
                release_pending();
                active_process = backing.process;
            }
            prev_vpage = backing.vpage;
            has_prev = true;

            int& count = cached_counts[dpage];
            count += delta;
            REQUIRE(count >= 0);

            if (count == 0) {
                if (uncache_pages == 0) {
                    uncache_begin = backing.vpage;
                }
                ++uncache_pages;
            } else if (uncache_pages > 0) {
                active_process->RasterizerMarkRegionCached(uncache_begin << kPageBits, uncache_pages << kPageBits,
                                                           false);
                uncache_pages = 0;
            }
            if (count == 1 && delta > 0) {
                if (cache_pages == 0) {
                    cache_begin = backing.vpage;
                }
                ++cache_pages;
            } else if (cache_pages > 0) {
                active_process->RasterizerMarkRegionCached(cache_begin << kPageBits, cache_pages << kPageBits, true);
                cache_pages = 0;
            }
        }
        release_pending();
    }

    void ArmReadTraps(DAddr addr, std::size_t size, RT::Owner owner) {
        if (size == 0) {
            return;
        }
        RT::ForEachGuestRun(
            addr >> kPageBits, Common::DivideUp(addr + static_cast<u64>(size), kPageSize),
            [this](u64 dpage) {
                const Backing b = LookupBacking(dpage);
                return std::pair<MemoryModel*, u64>{b.process, b.vpage};
            },
            [owner](MemoryModel* process, u64 run_begin, u64 run_pages) {
                if (process != nullptr) {
                    process->RasterizerArmReadTraps(run_begin << kPageBits, run_pages << kPageBits, owner);
                }
            });
    }

    void DisarmReadTrapArea(DAddr addr, std::size_t size, const MemoryModel* target_process, u64 generation) {
        if (size == 0 || target_process == nullptr) {
            return;
        }
        RT::ForEachGuestRun(
            addr >> kPageBits, Common::DivideUp(addr + static_cast<u64>(size), kPageSize),
            [this](u64 dpage) {
                const Backing b = LookupBacking(dpage);
                return std::pair<MemoryModel*, u64>{b.process, b.vpage};
            },
            [target_process, generation](MemoryModel* process, u64 run_begin, u64 run_pages) {
                if (process == target_process) {
                    (void)process->DisarmReadTrapsIfUnchanged(run_begin << kPageBits, run_pages << kPageBits,
                                                              generation);
                }
            });
    }
};

/// Models TextureCache<P>'s tracking, modification, flush-area, download, and region-query semantics.
struct TextureCacheModel {
    struct Segment {
        DAddr cpu_addr{};
        std::size_t size{};
    };

    struct Image {
        DAddr cpu_addr{};
        std::size_t size{};
        bool sparse{};
        bool registered{true};
        std::vector<Segment> segments{};
        bool tracked{};
        bool cpu_modified{};
        bool gpu_modified{};
        bool forced_flushed{};
        u64 download_count{};
    };

    DeviceMemoryModel& device_memory;
    bool image_read_traps{true};
    std::vector<Image> images{};

    explicit TextureCacheModel(DeviceMemoryModel& dev_mem) : device_memory{dev_mem} {}

    [[nodiscard]] static bool ImageOverlaps(const Image& image, DAddr addr, std::size_t size) {
        if (!image.sparse) {
            return RangesOverlap(image.cpu_addr, image.size, addr, size);
        }
        for (const Segment& seg : image.segments) {
            if (RangesOverlap(seg.cpu_addr, seg.size, addr, size)) {
                return true;
            }
        }
        return false;
    }

    std::size_t AddImage(DAddr cpu_addr, std::size_t size) {
        const std::size_t id = images.size();
        images.push_back(Image{.cpu_addr = cpu_addr, .size = size, .sparse = false, .registered = true});
        TrackImage(id);
        return id;
    }

    std::size_t AddSparseImage(std::vector<Segment> segments, bool registered = true) {
        const std::size_t id = images.size();
        images.push_back(Image{.sparse = true, .registered = registered, .segments = std::move(segments)});
        TrackImage(id);
        return id;
    }

    void ArmImageReadTraps(std::size_t id) {
        const Image& image = images[id];
        if (!image.sparse) {
            device_memory.ArmReadTraps(image.cpu_addr, image.size, RT::Owner::Image);
            return;
        }
        for (const Segment& seg : image.segments) {
            device_memory.ArmReadTraps(seg.cpu_addr, seg.size, RT::Owner::Image);
        }
    }

    void TrackImage(std::size_t id) {
        Image& image = images[id];
        REQUIRE_FALSE(image.tracked);
        image.tracked = true;
        if (!image.sparse) {
            device_memory.UpdatePagesCachedCount(image.cpu_addr, image.size, 1);
        } else if (image.registered) {
            for (const Segment& seg : image.segments) {
                device_memory.UpdatePagesCachedCount(seg.cpu_addr, seg.size, 1);
            }
        } else {
            for (const Segment& seg : image.segments) {
                device_memory.UpdatePagesCachedCount(seg.cpu_addr, seg.size, 1);
            }
        }
        if (image_read_traps && image.gpu_modified) {
            ArmImageReadTraps(id);
        }
    }

    void UntrackImage(std::size_t id) {
        Image& image = images[id];
        REQUIRE(image.tracked);
        image.tracked = false;
        if (!image.sparse) {
            device_memory.UpdatePagesCachedCount(image.cpu_addr, image.size, -1);
            return;
        }
        for (const Segment& seg : image.segments) {
            device_memory.UpdatePagesCachedCount(seg.cpu_addr, seg.size, -1);
        }
    }

    void WriteMemory(DAddr cpu_addr, std::size_t size) {
        for (std::size_t id = 0; id < images.size(); ++id) {
            Image& image = images[id];
            if (!ImageOverlaps(image, cpu_addr, size) || image.cpu_modified) {
                continue;
            }
            image.cpu_modified = true;
            // Preserves gpu_modified, matching TextureCache<P>::WriteMemory.
            if (image.tracked) {
                UntrackImage(id);
            }
        }
    }

    void RefreshContents(std::size_t id) {
        Image& image = images[id];
        if (!image.cpu_modified) {
            return;
        }
        image.cpu_modified = false;
        TrackImage(id);
    }

    void MarkModification(std::size_t id) {
        Image& image = images[id];
        const bool was_modified = image.gpu_modified;
        image.gpu_modified = true;
        if (image_read_traps && !was_modified) {
            ArmImageReadTraps(id);
        }
    }

    std::optional<VideoCore::RasterizerDownloadArea> GetFlushArea(DAddr cpu_addr, u64 size) {
        std::optional<VideoCore::RasterizerDownloadArea> area{};
        for (Image& image : images) {
            if (!ImageOverlaps(image, cpu_addr, static_cast<std::size_t>(size)) || !image.gpu_modified) {
                continue;
            }
            if (!area) {
                area.emplace();
                area->start_address = cpu_addr;
                area->end_address = cpu_addr + size;
                area->preemtive = true;
            }
            if (!image.sparse) {
                area->start_address = (std::min)(area->start_address, image.cpu_addr);
                area->end_address = (std::max)(area->end_address, image.cpu_addr + static_cast<u64>(image.size));
            } else {
                for (const Segment& seg : image.segments) {
                    if (RangesOverlap(seg.cpu_addr, seg.size, cpu_addr, static_cast<std::size_t>(size))) {
                        area->start_address = (std::min)(area->start_address, seg.cpu_addr);
                        area->end_address = (std::max)(area->end_address, seg.cpu_addr + static_cast<u64>(seg.size));
                    }
                }
            }
            area->preemtive &= image.forced_flushed;
            image.forced_flushed = true;
        }
        if (area && !area->preemtive) {
            area->found = VideoCore::FlushFound::Image;
        }
        return area;
    }

    void DownloadMemory(DAddr cpu_addr, std::size_t size) {
        for (Image& image : images) {
            if (!ImageOverlaps(image, cpu_addr, size) || !image.gpu_modified) {
                continue;
            }
            image.gpu_modified = false;
            ++image.download_count;
        }
    }

    [[nodiscard]] bool HasImageInRegion(DAddr addr, std::size_t size) const {
        for (const Image& image : images) {
            if (ImageOverlaps(image, addr, size)) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool IsRegionGpuModified(DAddr addr, std::size_t size) const {
        for (const Image& image : images) {
            if (image.gpu_modified && ImageOverlaps(image, addr, size)) {
                return true;
            }
        }
        return false;
    }
};

/// Models BufferCache's read-trap flush area via the real VideoCommon::ReadTraps::ReadArea.
struct BufferCacheModel {
    struct Buffer {
        DAddr cpu_addr{};
        std::size_t size{};
        bool gpu_modified{};
        u64 download_count{};
    };

    DeviceMemoryModel& device_memory;
    std::vector<Buffer> buffers{};

    explicit BufferCacheModel(DeviceMemoryModel& dev_mem) : device_memory{dev_mem} {}

    std::size_t AddBuffer(DAddr addr, std::size_t size) {
        const std::size_t id = buffers.size();
        buffers.push_back(Buffer{.cpu_addr = addr, .size = size});
        device_memory.UpdatePagesCachedCount(addr, size, 1);
        return id;
    }

    void MarkGpuModified(std::size_t id) {
        Buffer& buf = buffers[id];
        buf.gpu_modified = true;
        device_memory.ArmReadTraps(buf.cpu_addr, buf.size, RT::Owner::Buffer);
    }

    [[nodiscard]] bool IsRegionGpuModified(DAddr addr, u64 size) const {
        for (const Buffer& buf : buffers) {
            if (buf.gpu_modified && RangesOverlap(buf.cpu_addr, buf.size, addr, static_cast<std::size_t>(size))) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] VideoCore::RasterizerDownloadArea ReadTrapFlushArea(
        DAddr addr, u64 size, const std::optional<VideoCore::RasterizerDownloadArea>& texture_area) const {
        return VideoCommon::ReadTraps::ReadArea(addr, size, texture_area,
                                                [this](DAddr s, u64 sz) { return IsRegionGpuModified(s, sz); });
    }

    bool DownloadMemory(DAddr addr, std::size_t size) {
        for (Buffer& buf : buffers) {
            if (buf.gpu_modified && RangesOverlap(buf.cpu_addr, buf.size, addr, size)) {
                buf.gpu_modified = false;
                ++buf.download_count;
            }
        }
        return !IsRegionGpuModified(addr, static_cast<u64>(size));
    }
};

/// Models RasterizerVulkan::GetFlushArea (vk_rasterizer.cpp:6137-6155) and GPU::OnCPURead (gpu.cpp:464-555).
struct RasterizerModel {
    TextureCacheModel& texture_cache;
    BufferCacheModel& buffer_cache;
    bool verify_guest_read_protection{true};

    RasterizerModel(TextureCacheModel& tex_cache, BufferCacheModel& buf_cache)
        : texture_cache{tex_cache}, buffer_cache{buf_cache} {}

    VideoCore::RasterizerDownloadArea GetFlushArea(DAddr addr, u64 size) {
        const std::optional<VideoCore::RasterizerDownloadArea> texture_area = texture_cache.GetFlushArea(addr, size);
        bool buffer_only = false;
        if (verify_guest_read_protection && !texture_area) {
            const DAddr page_begin = Common::AlignDown(addr, kPageSize);
            const DAddr page_end = Common::AlignUp(addr + size, kPageSize);
            buffer_only = page_end > page_begin &&
                          !texture_cache.HasImageInRegion(page_begin, static_cast<std::size_t>(page_end - page_begin));
        }
        VideoCore::RasterizerDownloadArea area = buffer_cache.ReadTrapFlushArea(addr, size, texture_area);
        area.buffer_only = buffer_only;
        area.ConfirmBufferDisarm(area.preemtive);
        return area;
    }

    VideoCore::RasterizerDownloadArea OnCPURead(DAddr addr, u64 size) {
        VideoCore::RasterizerDownloadArea area = GetFlushArea(addr, size);
        if (area.preemtive) {
            return area;
        }
        area.preemtive = true;
        const std::size_t area_size = static_cast<std::size_t>(area.end_address - area.start_address);
        texture_cache.DownloadMemory(static_cast<DAddr>(area.start_address), area_size);
        const bool buffers_clean = buffer_cache.DownloadMemory(static_cast<DAddr>(area.start_address), area_size);
        const bool textures_clean =
            !texture_cache.IsRegionGpuModified(static_cast<DAddr>(area.start_address), area_size);
        area.ConfirmBufferDisarm(textures_clean && buffers_clean);
        return area;
    }
};

std::string ReadSourceContractFile(const char* override_name, const char* relative_from_repo_root) {
    std::filesystem::path path;
    if (const char* override_path = std::getenv(override_name); override_path != nullptr && override_path[0] != '\0') {
        path = override_path;
    } else {
        path = std::filesystem::path{__FILE__}.parent_path().parent_path().parent_path().parent_path() /
               relative_from_repo_root;
    }
    REQUIRE(std::filesystem::exists(path));
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file.good());
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

std::string ExtractBetween(const std::string& source, std::string_view head, std::string_view tail) {
    const std::size_t from = source.find(head);
    REQUIRE(from != std::string::npos);
    const std::size_t to = source.find(tail, from + head.size());
    REQUIRE(to != std::string::npos);
    return source.substr(from, to - from);
}

std::size_t CountOccurrences(const std::string& text, std::string_view needle) {
    std::size_t count = 0;
    for (std::size_t pos = text.find(needle); pos != std::string::npos; pos = text.find(needle, pos + needle.size())) {
        ++count;
    }
    return count;
}

} // namespace Gr2Model
} // namespace

TEST_CASE("GR1-F1 integrated texture rearm after untrack and refresh", "[policy-pure][gr1-f1]") {
    using namespace Gr2Model;
    MemoryModel memory{256};
    DeviceMemoryModel device_memory;
    TextureCacheModel texture_cache{device_memory};
    BufferCacheModel buffer_cache{device_memory};
    RasterizerModel rasterizer{texture_cache, buffer_cache};

    // Contiguous image cycle: Track -> MarkModification -> WriteMemory(Untrack) -> RefreshContents(Track) ->
    // MarkModification(was_modified == true) -> guest read.
    device_memory.MapDeviceRange(0x10000, 0x2000, &memory, 0x10000);
    const std::size_t img = texture_cache.AddImage(0x10000, 0x2000);
    CHECK(memory.IsCachedPage(0x10));
    CHECK(memory.IsCachedPage(0x11));
    CHECK_FALSE(memory.read_trap_pages.Armed(0x10, 0x12));

    texture_cache.MarkModification(img);
    CHECK(memory.read_trap_pages.Armed(0x10, 0x11));
    CHECK(memory.read_trap_pages.Armed(0x11, 0x12));
    CHECK(memory.read_trap_pages.Count() == 2);

    texture_cache.WriteMemory(0x10000, 0x100);
    CHECK_FALSE(memory.IsCachedPage(0x10));
    CHECK_FALSE(memory.IsCachedPage(0x11));
    CHECK_FALSE(memory.read_trap_pages.Armed(0x10, 0x12));
    CHECK(memory.read_trap_pages.Count() == 0);
    CHECK(memory.clear_pages_count == 2);
    CHECK(texture_cache.images[img].gpu_modified);

    texture_cache.RefreshContents(img);
    CHECK(memory.IsCachedPage(0x10));
    CHECK(memory.IsCachedPage(0x11));
    CHECK(memory.read_trap_pages.Armed(0x10, 0x11));
    CHECK(memory.read_trap_pages.Armed(0x11, 0x12));
    CHECK(memory.read_trap_pages.Count() == 2);

    // Subsequent MarkModification sees was_modified == true and skips ArmImageReadTraps; pages must stay armed.
    texture_cache.MarkModification(img);
    CHECK(memory.read_trap_pages.Count() == 2);
    for (const RT::ReadSite site : {RT::ReadSite::Value, RT::ReadSite::Block, RT::ReadSite::Copy, RT::ReadSite::Acquire,
                                    RT::ReadSite::CacheInvalidate}) {
        CHECK(memory.ReadAsksRasterizer(RT::Protection::Owner, 0x10000, 4, site));
    }

    const ReadOutcome read = memory.ReadThroughRasterizer(
        device_memory, 0x10000, 4, 0x10000, [&](DAddr addr, u64 sz) { return rasterizer.OnCPURead(addr, sz); });
    CHECK(read.armed_before);
    CHECK(read.owner_would_ask);
    CHECK(read.flush_area.found == VideoCore::FlushFound::Image);
    CHECK(read.verdict == RT::Verdict::Agree);
    CHECK(memory.disagree_image_count == 0);
    CHECK(memory.disagree_buffer_count == 0);
    CHECK(texture_cache.images[img].download_count == 1);
    CHECK_FALSE(texture_cache.images[img].gpu_modified);

    // Sparse multi-segment image re-tracking cycle (registered and unregistered segment paths).
    device_memory.MapDeviceRange(0x30000, 0x1000, &memory, 0x30000);
    device_memory.MapDeviceRange(0x50000, 0x1000, &memory, 0x50000);
    const std::size_t sparse_reg =
        texture_cache.AddSparseImage({{.cpu_addr = 0x30000, .size = 0x1000}, {.cpu_addr = 0x50000, .size = 0x1000}},
                                     true);
    texture_cache.MarkModification(sparse_reg);
    CHECK(memory.read_trap_pages.Armed(0x30, 0x31));
    CHECK(memory.read_trap_pages.Armed(0x50, 0x51));

    texture_cache.WriteMemory(0x30000, 0x40);
    CHECK_FALSE(memory.read_trap_pages.Armed(0x30, 0x31));
    CHECK_FALSE(memory.read_trap_pages.Armed(0x50, 0x51));

    texture_cache.RefreshContents(sparse_reg);
    CHECK(memory.read_trap_pages.Armed(0x30, 0x31));
    CHECK(memory.read_trap_pages.Armed(0x50, 0x51));

    texture_cache.MarkModification(sparse_reg);
    const ReadOutcome sparse_read = memory.ReadThroughRasterizer(
        device_memory, 0x50000, 4, 0x50000, [&](DAddr addr, u64 sz) { return rasterizer.OnCPURead(addr, sz); });
    CHECK(sparse_read.armed_before);
    CHECK(sparse_read.owner_would_ask);
    CHECK(sparse_read.flush_area.found == VideoCore::FlushFound::Image);
    CHECK(sparse_read.verdict == RT::Verdict::Agree);
    CHECK(memory.disagree_image_count == 0);
    CHECK(texture_cache.images[sparse_reg].download_count == 1);

    // Unregistered sparse image re-track path also re-arms when gpu_modified is already set.
    device_memory.MapDeviceRange(0x70000, 0x1000, &memory, 0x70000);
    const std::size_t sparse_unreg = texture_cache.AddSparseImage({{.cpu_addr = 0x70000, .size = 0x1000}}, false);
    texture_cache.MarkModification(sparse_unreg);
    CHECK(memory.read_trap_pages.Armed(0x70, 0x71));
    texture_cache.UntrackImage(sparse_unreg);
    CHECK_FALSE(memory.read_trap_pages.Armed(0x70, 0x71));
    texture_cache.TrackImage(sparse_unreg);
    CHECK(memory.read_trap_pages.Armed(0x70, 0x71));
}

TEST_CASE("GR1-F1 integrated short buffer read beside GPU-modified texture on same page", "[policy-pure][gr1-f1]") {
    using namespace Gr2Model;
    MemoryModel memory{256};
    DeviceMemoryModel device_memory;
    TextureCacheModel texture_cache{device_memory};
    BufferCacheModel buffer_cache{device_memory};
    RasterizerModel rasterizer{texture_cache, buffer_cache};

    // Page 0x10 [0x10000, 0x11000): clean buffer [0x10000, 0x10100) + GPU-modified texture [0x10800, 0x11000).
    device_memory.MapDeviceRange(0x10000, 0x1000, &memory, 0x10000);
    (void)buffer_cache.AddBuffer(0x10000, 0x100);
    const std::size_t tex = texture_cache.AddImage(0x10800, 0x800);
    texture_cache.MarkModification(tex);
    REQUIRE(memory.read_trap_pages.Armed(0x10, 0x11));

    // Short 4-byte read in the clean buffer does not overlap the texture bytes, but page 0x10 overlaps the texture.
    CHECK_FALSE(texture_cache.GetFlushArea(0x10000, 4).has_value());
    CHECK(texture_cache.HasImageInRegion(0x10000, 0x1000));

    const ReadOutcome buf_read = memory.ReadThroughRasterizer(
        device_memory, 0x10000, 4, 0x10000, [&](DAddr addr, u64 sz) { return rasterizer.OnCPURead(addr, sz); });
    CHECK(buf_read.flush_area.preemtive);
    CHECK_FALSE(buf_read.flush_area.buffer_only);
    CHECK_FALSE(buf_read.flush_area.clean_for_disarm);
    CHECK_FALSE(buf_read.disarmed_area);
    CHECK(buf_read.returned_area.start_address == 0);
    CHECK(buf_read.returned_area.end_address == 0);
    CHECK(memory.cached_read_area.start_address == 0);
    CHECK(memory.cached_read_area.end_address == 0);
    CHECK(memory.read_trap_pages.Armed(0x10, 0x11));

    // Next, guest reads 4 bytes inside the co-resident GPU-modified texture: page is still armed, so Owner asks and
    // Verify agrees while the texture downloads.
    const ReadOutcome tex_read = memory.ReadThroughRasterizer(
        device_memory, 0x10800, 4, 0x10800, [&](DAddr addr, u64 sz) { return rasterizer.OnCPURead(addr, sz); });
    CHECK(tex_read.armed_before);
    CHECK(tex_read.owner_would_ask);
    CHECK(tex_read.flush_area.found == VideoCore::FlushFound::Image);
    CHECK(tex_read.verdict == RT::Verdict::Agree);
    CHECK(memory.disagree_image_count == 0);
    CHECK(memory.disagree_buffer_count == 0);
    CHECK(texture_cache.images[tex].download_count == 1);
    CHECK_FALSE(texture_cache.images[tex].gpu_modified);

    // Sibling buffer-only page 0x20 [0x20000, 0x21000): no texture on page -> clean buffer read disarms page 0x20.
    device_memory.MapDeviceRange(0x20000, 0x1000, &memory, 0x20000);
    const std::size_t clean_buf = buffer_cache.AddBuffer(0x20000, 0x100);
    device_memory.ArmReadTraps(0x20000, 0x1000, RT::Owner::Buffer);
    REQUIRE(memory.read_trap_pages.Armed(0x20, 0x21));

    const ReadOutcome sibling_read = memory.ReadThroughRasterizer(
        device_memory, 0x20000, 4, 0x20000, [&](DAddr addr, u64 sz) { return rasterizer.OnCPURead(addr, sz); });
    CHECK(sibling_read.flush_area.buffer_only);
    CHECK(sibling_read.flush_area.clean_for_disarm);
    CHECK(sibling_read.disarmed_area);
    CHECK(sibling_read.returned_area.start_address == 0x20000);
    CHECK(sibling_read.returned_area.end_address == 0x21000);
    CHECK_FALSE(memory.read_trap_pages.Armed(0x20, 0x21));

    // Intervening arm on page 0x20 during OnCPURead bumps the generation and refuses disarm, keeping page 0x20 armed.
    buffer_cache.MarkGpuModified(clean_buf);
    REQUIRE(memory.read_trap_pages.Armed(0x20, 0x21));
    const u64 refused_before = memory.disarm_refused_count;
    const ReadOutcome raced_read =
        memory.ReadThroughRasterizer(device_memory, 0x20000, 4, 0x20000, [&](DAddr addr, u64 sz) {
            const auto area = rasterizer.OnCPURead(addr, sz);
            // Concurrent GPU write arrives after the reader took its generation snapshot.
            buffer_cache.MarkGpuModified(clean_buf);
            return area;
        });
    CHECK(raced_read.flush_area.buffer_only);
    CHECK(raced_read.flush_area.clean_for_disarm);
    CHECK_FALSE(raced_read.disarmed_area);
    CHECK(raced_read.returned_area.start_address == 0);
    CHECK(raced_read.returned_area.end_address == 0);
    CHECK(memory.disarm_refused_count == refused_before + 1);
    CHECK(memory.read_trap_pages.Armed(0x20, 0x21));
}

TEST_CASE("GR1-F1 integrated aliased device pages on one virtual page", "[policy-pure][gr1-f1]") {
    using namespace Gr2Model;
    MemoryModel memory{256};
    DeviceMemoryModel device_memory;
    TextureCacheModel texture_cache{device_memory};
    BufferCacheModel buffer_cache{device_memory};
    RasterizerModel rasterizer{texture_cache, buffer_cache};

    // Two distinct device pages D1 (0x40) and D2 (0x60) alias to the same virtual page V (0x18).
    constexpr u64 kD1 = 0x40;
    constexpr u64 kD2 = 0x60;
    constexpr u64 kV = 0x18;
    device_memory.MapDevicePage(kD1, &memory, kV);
    device_memory.MapDevicePage(kD2, &memory, kV);

    const std::size_t img_d1 = texture_cache.AddImage(kD1 << kPageBits, kPageSize);
    const std::size_t img_d2 = texture_cache.AddImage(kD2 << kPageBits, kPageSize);
    texture_cache.MarkModification(img_d1);
    texture_cache.MarkModification(img_d2);
    REQUIRE(memory.IsCachedPage(kV));
    REQUIRE(memory.read_trap_pages.Armed(kV, kV + 1));

    const u64 old_generation = memory.read_trap_pages.Generation();

    // D1 uncaches and clears V in PageMap; D2 is also untracked while preserving GpuModified.
    texture_cache.WriteMemory(kD1 << kPageBits, 0x40);
    CHECK_FALSE(memory.IsCachedPage(kV));
    CHECK_FALSE(memory.read_trap_pages.Armed(kV, kV + 1));
    CHECK(memory.read_trap_pages.Count() == 0);

    texture_cache.WriteMemory(kD2 << kPageBits, 0x40);
    CHECK(texture_cache.images[img_d2].gpu_modified);

    // D2 re-tracks via RefreshContents -> TrackImage: V re-caches, re-arms, and bumps generation.
    texture_cache.RefreshContents(img_d2);
    CHECK(memory.IsCachedPage(kV));
    CHECK(memory.read_trap_pages.Armed(kV, kV + 1));
    CHECK(memory.read_trap_pages.Generation() > old_generation);

    // Any stale DisarmArea using the old generation is refused, both directly and via DeviceMemory::DisarmReadTrapArea.
    const auto stale_direct = memory.read_trap_pages.DisarmArea(kV, kV + 1, old_generation, [](u64) {});
    CHECK(stale_direct.refused);
    CHECK(stale_direct.disarmed == 0);
    CHECK(memory.read_trap_pages.Armed(kV, kV + 1));

    const u64 refused_before = memory.disarm_refused_count;
    device_memory.DisarmReadTrapArea(kD2 << kPageBits, kPageSize, &memory, old_generation);
    CHECK(memory.disarm_refused_count == refused_before + 1);
    CHECK(memory.read_trap_pages.Armed(kV, kV + 1));

    // Reading V through D2 sees armed_before == true and agrees.
    const ReadOutcome read = memory.ReadThroughRasterizer(
        device_memory, kD2 << kPageBits, 4, kV << kPageBits,
        [&](DAddr addr, u64 sz) { return rasterizer.OnCPURead(addr, sz); });
    CHECK(read.armed_before);
    CHECK(read.owner_would_ask);
    CHECK(read.flush_area.found == VideoCore::FlushFound::Image);
    CHECK(read.verdict == RT::Verdict::Agree);
    CHECK(memory.disagree_image_count == 0);
    CHECK(texture_cache.images[img_d2].download_count == 1);

    // Recaching D1 while V stays armed under selective protection reprotects V via ReprotectAfterCache.
    memory.reactive_flushing = false;
    REQUIRE(memory.read_trap_pages.Armed(kV, kV + 1));
    texture_cache.RefreshContents(img_d1);
    CHECK(memory.reprotect_count == 1);
}

TEST_CASE("GR1-F1 source contract: TrackImage rearms GPU-modified images and GetFlushArea checks page-aligned textures",
          "[policy-pure][gr1-f1]") {
    using namespace Gr2Model;

    // TextureCache<P>::TrackImage must re-arm GPU-modified images on every path (no early returns before re-arm,
    // and re-arm runs after UpdatePagesCachedCount).
    const std::string tc_source =
        ReadSourceContractFile("VIBEDEN_TEXTURE_CACHE_SOURCE", "src/video_core/texture_cache/texture_cache.h");
    const std::string track_body =
        ExtractBetween(tc_source, "void TextureCache<P>::TrackImage(ImageBase& image, ImageId image_id) {",
                       "void TextureCache<P>::UntrackImage(ImageBase& image, ImageId image_id) {");

    const std::size_t cond_pos =
        track_body.find("if (image_read_traps && True(image.flags & ImageFlagBits::GpuModified))");
    const std::size_t arm_pos = track_body.find("ArmImageReadTraps(image_id, image);");
    const std::size_t last_update_pos = track_body.rfind("device_memory.UpdatePagesCachedCount(");
    REQUIRE(cond_pos != std::string::npos);
    REQUIRE(arm_pos != std::string::npos);
    REQUIRE(last_update_pos != std::string::npos);
    CHECK(CountOccurrences(track_body, "device_memory.UpdatePagesCachedCount(") == 3);
    CHECK(last_update_pos < cond_pos);
    CHECK(cond_pos < arm_pos);

    const std::string before_arm = track_body.substr(0, arm_pos);
    CHECK(before_arm.find("return;") == std::string::npos);
    CHECK(before_arm.find("return ") == std::string::npos);

    // RasterizerVulkan::GetFlushArea must check page-aligned HasImageInRegion before setting buffer_only.
    const std::string vkr_source =
        ReadSourceContractFile("VIBEDEN_VK_RASTERIZER_SOURCE", "src/video_core/renderer_vulkan/vk_rasterizer.cpp");
    const std::string flush_body =
        ExtractBetween(vkr_source, "VideoCore::RasterizerDownloadArea RasterizerVulkan::GetFlushArea(DAddr addr, u64 size) {",
                       "VideoCore::ReadFlushStatus RasterizerVulkan::FlushRegionForRead(");

    CHECK(flush_body.find("const DAddr page_begin = Common::AlignDown(addr, Core::DEVICE_PAGESIZE);") !=
          std::string::npos);
    CHECK(flush_body.find("const DAddr page_end = Common::AlignUp(addr + size, Core::DEVICE_PAGESIZE);") !=
          std::string::npos);
    CHECK(flush_body.find(
              "buffer_only = page_end > page_begin && !texture_cache.HasImageInRegion(page_begin, page_end - page_begin);") !=
          std::string::npos);
    CHECK(flush_body.find("area.buffer_only = buffer_only;") != std::string::npos);
    CHECK(flush_body.find("area.ConfirmBufferDisarm(area.preemtive);") != std::string::npos);
}

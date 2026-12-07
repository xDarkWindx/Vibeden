// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 32.182 (native_read_back=trap) and docs/critical-path-study.md 10.164 with 10.168 item 1 (GR1):
// core/read_trap_pages.h, the core's side of the read traps. Run by tools/policy-harness (-O2, ASan+UBSan).

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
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

TEST_CASE("policy guest_read_protection, mode in effect: unified Vulkan/traps/RF/fastmem/NCE matrix and "
          "SelectiveProtectionFor (critical-path-study.md 10.164, 10.231, 10.234 GR2-B2, 10.237)",
          "[policy-pure][gr2]") {
    using RT::Protection;
    using RT::ProtectionFallback;
    const auto is = [](RT::EffectiveProtection effective, Protection mode, ProtectionFallback fallback) {
        return effective.mode == mode && effective.fallback == fallback;
    };
    // Blanket always runs as Blanket with Fallback::None regardless of backend, traps, reactive flushing, fastmem, NCE.
    for (const bool traps : {false, true}) {
        for (const bool reactive : {false, true}) {
            for (const bool vulkan : {false, true}) {
                for (const bool fastmem : {false, true}) {
                    for (const bool nce : {false, true}) {
                        CHECK(is(RT::DecideProtection(Protection::Blanket, traps, reactive, vulkan, fastmem, nce),
                                 Protection::Blanket, ProtectionFallback::None));
                    }
                }
            }
        }
    }
    // Non-Vulkan backend (OpenGL/Null): always falls back to Blanket with NonVulkanBackend (takes precedence over traps).
    for (const Protection req : {Protection::Owner, Protection::Verify}) {
        CHECK(is(RT::DecideProtection(req, false, true, false, true, false), Protection::Blanket,
                 ProtectionFallback::NonVulkanBackend));
        CHECK(is(RT::DecideProtection(req, true, true, false, true, false), Protection::Blanket,
                 ProtectionFallback::NonVulkanBackend));
        CHECK(is(RT::DecideProtection(req, false, false, false, false, true), Protection::Blanket,
                 ProtectionFallback::NonVulkanBackend));
    }
    // Vulkan + native_read_back=fence: NoReadTraps wins over reactive flushing / NCE / fastmem.
    CHECK(is(RT::DecideProtection(Protection::Verify, false, true, true, true, false), Protection::Blanket,
             ProtectionFallback::NoReadTraps));
    CHECK(is(RT::DecideProtection(Protection::Verify, false, false, true, true, false), Protection::Blanket,
             ProtectionFallback::NoReadTraps));
    CHECK(is(RT::DecideProtection(Protection::Owner, false, true, true, true, false), Protection::Blanket,
             ProtectionFallback::NoReadTraps));
    // Reactive flushing off: ReactiveFlushingOff for both Owner and Verify.
    CHECK(is(RT::DecideProtection(Protection::Verify, true, false, true, true, false), Protection::Blanket,
             ProtectionFallback::ReactiveFlushingOff));
    CHECK(is(RT::DecideProtection(Protection::Owner, true, false, true, true, false), Protection::Blanket,
             ProtectionFallback::ReactiveFlushingOff));
    // Verify runs on Vulkan + traps + reactive flushing regardless of fastmem or NCE (shadow map only).
    for (const bool fastmem : {false, true}) {
        for (const bool nce : {false, true}) {
            CHECK(is(RT::DecideProtection(Protection::Verify, true, true, true, fastmem, nce), Protection::Verify,
                     ProtectionFallback::None));
        }
    }
    // Owner activates on Vulkan + traps + reactive flushing + fastmem + !NCE; falls back explicitly under NCE / !fastmem.
    CHECK(is(RT::DecideProtection(Protection::Owner, true, true, true, true, false), Protection::Owner,
             ProtectionFallback::None));
    CHECK(is(RT::DecideProtection(Protection::Owner, true, true, true, true, true), Protection::Blanket,
             ProtectionFallback::Nce));
    CHECK(is(RT::DecideProtection(Protection::Owner, true, true, true, false, true), Protection::Blanket,
             ProtectionFallback::Nce));
    CHECK(is(RT::DecideProtection(Protection::Owner, true, true, true, false, false), Protection::Blanket,
             ProtectionFallback::NoFastmem));

    // SelectiveProtectionFor: Owner protects armed pages with reactive_flushing on when active && fastmem && !nce.
    CHECK(RT::SelectiveProtectionFor(Protection::Owner, true, true, true, false));
    CHECK_FALSE(RT::SelectiveProtectionFor(Protection::Owner, false, true, true, false));
    CHECK_FALSE(RT::SelectiveProtectionFor(Protection::Owner, true, true, false, false));
    CHECK_FALSE(RT::SelectiveProtectionFor(Protection::Owner, true, true, true, true));
    CHECK_FALSE(RT::SelectiveProtectionFor(Protection::Verify, true, true, true, false));
    CHECK_FALSE(RT::SelectiveProtectionFor(Protection::Blanket, true, true, true, false));
    CHECK(RT::SelectiveProtectionFor(Protection::Blanket, true, false, true, false));

    // ReadFlushStatus::ShouldClearCachedArea (10.237 GR2-B3): preserves Blanket when textures_checked is false.
    CHECK_FALSE(VideoCore::ReadFlushStatus{.textures_checked = false, .textures_clean = false, .buffers_clean = true}
                    .ShouldClearCachedArea(true));
    CHECK(VideoCore::ReadFlushStatus{.textures_checked = false, .textures_clean = false, .buffers_clean = false}
              .ShouldClearCachedArea(true));
    CHECK(VideoCore::ReadFlushStatus{.textures_checked = true, .textures_clean = false, .buffers_clean = true}
              .ShouldClearCachedArea(true));
    CHECK_FALSE(VideoCore::ReadFlushStatus{.textures_checked = true, .textures_clean = true, .buffers_clean = true}
                    .ShouldClearCachedArea(true));
    CHECK(VideoCore::ReadFlushStatus{.textures_checked = true, .textures_clean = true, .buffers_clean = false}
              .ShouldClearCachedArea(true));
    CHECK_FALSE(VideoCore::ReadFlushStatus{.textures_checked = true, .textures_clean = false, .buffers_clean = false}
                    .ShouldClearCachedArea(false));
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

/// Models Core::Memory::Memory's read-trap state, host permissions, and Verify/Owner interactions using the real
/// PageMap, JudgeRead, SiteAsksRasterizer, SelectiveProtectionFor, and ReprotectAfterCache helpers.
struct MemoryModel {
    enum class HostPerm : u8 { None = 0, Read = 1, ReadWrite = 3 };

    Map read_trap_pages{};
    std::vector<std::atomic<bool>> cached_pages{};
    std::vector<std::atomic<u8>> host_perms{};
    mutable std::mutex read_trap_mutex;
    bool read_traps_policy{true};
    bool reactive_flushing{true};
    bool fastmem{true};
    bool nce{false};
    RT::Protection guest_read_protection{RT::Protection::Verify};
    bool owner_fallback_no_fastmem{false};
    std::atomic<u64> read_trap_generation{0};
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
    u64 image_arms_dropped{0};

    explicit MemoryModel(u64 virtual_page_count)
        : cached_pages(static_cast<std::size_t>(virtual_page_count)),
          host_perms(static_cast<std::size_t>(virtual_page_count)) {
        read_trap_pages.Reset(virtual_page_count);
        for (std::size_t i = 0; i < cached_pages.size(); ++i) {
            cached_pages[i].store(false, std::memory_order_relaxed);
            host_perms[i].store(static_cast<u8>(HostPerm::ReadWrite), std::memory_order_relaxed);
        }
    }

    void ConfigureProtection(RT::Protection requested, bool vulkan, bool traps_selected, bool reactive,
                             bool has_fastmem_arena, bool is_nce) {
        read_traps_policy = vulkan && traps_selected;
        reactive_flushing = reactive;
        fastmem = has_fastmem_arena;
        nce = is_nce;
        const auto eff = RT::DecideProtection(requested, read_traps_policy, reactive_flushing, vulkan, fastmem, nce);
        guest_read_protection = eff.mode;
        owner_fallback_no_fastmem =
            requested == RT::Protection::Owner && eff.fallback == RT::ProtectionFallback::NoFastmem;
    }

    [[nodiscard]] bool SelectiveReadTraps() const {
        return RT::SelectiveProtectionFor(guest_read_protection, read_traps_policy, reactive_flushing, fastmem, nce);
    }

    [[nodiscard]] bool IsCachedPage(u64 vpage) const {
        return vpage < cached_pages.size() && cached_pages[static_cast<std::size_t>(vpage)].load(std::memory_order_acquire);
    }

    [[nodiscard]] HostPerm PermOf(u64 vpage) const {
        return static_cast<HostPerm>(host_perms[static_cast<std::size_t>(vpage)].load(std::memory_order_acquire));
    }

    void SetRangePerm(u64 first_page, u64 end_page, HostPerm perm) {
        for (u64 p = first_page; p < end_page && p < host_perms.size(); ++p) {
            host_perms[static_cast<std::size_t>(p)].store(static_cast<u8>(perm), std::memory_order_release);
        }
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
        if (cached && fastmem) {
            const bool gives_read = !reactive_flushing || SelectiveReadTraps();
            SetRangePerm(first_page, end_page, gives_read ? HostPerm::Read : HostPerm::None);
            if (RT::ReprotectAfterCache(read_traps_policy, true, gives_read)) {
                std::scoped_lock lock{read_trap_mutex};
                if (read_trap_pages.Count() != 0) {
                    reprotect_count += read_trap_pages.Reprotect(first_page, end_page, [this](u64 page) {
                        SetRangePerm(page, page + 1, HostPerm::None);
                    });
                }
            }
        }
        for (u64 page = first_page; page < end_page; ++page) {
            if (page < cached_pages.size()) {
                cached_pages[static_cast<std::size_t>(page)].store(cached, std::memory_order_release);
            }
        }
        if (!cached) {
            // Strict uncache order (10.231, 10.234): PageType -> ClearReadTrapPages under read_trap_mutex -> ReadWrite.
            if (guest_read_protection != RT::Protection::Blanket || SelectiveReadTraps()) {
                std::scoped_lock lock{read_trap_mutex};
                if (read_trap_pages.Count() != 0) {
                    clear_pages_count += read_trap_pages.Clear(first_page, end_page);
                }
            }
            if (fastmem) {
                SetRangePerm(first_page, end_page, HostPerm::ReadWrite);
            }
        }
    }

    void RasterizerArmReadTraps(u64 vaddr, u64 size, RT::Owner owner) {
        if (size == 0 || !read_traps_policy) {
            return;
        }
        const u64 first_page = vaddr >> kPageBits;
        const u64 end_page = ((vaddr + size - 1) >> kPageBits) + 1;
        const bool selective = SelectiveReadTraps();
        if (owner == RT::Owner::Image) {
            if (guest_read_protection != RT::Protection::Verify && guest_read_protection != RT::Protection::Owner) {
                if (!owner_fallback_no_fastmem) {
                    ++image_arms_dropped;
                }
                return;
            }
            std::scoped_lock lock{read_trap_mutex};
            (void)read_trap_pages.Arm(
                first_page, end_page, [&](u64 page) { return IsCachedPage(page); }, selective,
                [this](u64 run_first, u64 run_pages) { SetRangePerm(run_first, run_first + run_pages, HostPerm::None); },
                [&] { read_trap_generation.fetch_add(1, std::memory_order_release); });
            return;
        }
        const bool shadow = !selective && guest_read_protection == RT::Protection::Verify;
        if (!selective && !shadow) {
            read_trap_generation.fetch_add(1, std::memory_order_release);
            return;
        }
        std::scoped_lock lock{read_trap_mutex};
        (void)read_trap_pages.Arm(
            first_page, end_page, [&](u64 page) { return IsCachedPage(page); }, selective,
            [this](u64 run_first, u64 run_pages) { SetRangePerm(run_first, run_first + run_pages, HostPerm::None); },
            [&] { read_trap_generation.fetch_add(1, std::memory_order_release); });
    }

    bool DisarmReadTrapsIfUnchanged(u64 vaddr, u64 size, u64 generation) {
        if (size == 0) {
            return false;
        }
        const u64 first_page = vaddr >> kPageBits;
        const u64 end_page = ((vaddr + size - 1) >> kPageBits) + 1;
        const bool selective = SelectiveReadTraps();
        RT::PageMap<VectorWords>::AreaResult result{};
        {
            std::scoped_lock lock{read_trap_mutex};
            result = read_trap_pages.DisarmArea(first_page, end_page, generation, [this, selective](u64 page) {
                if (selective && IsCachedPage(page)) {
                    SetRangePerm(page, page + 1, HostPerm::Read);
                }
            });
        }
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
    ReadOutcome HandleRasterizerDownloadMulti(DeviceMem& dev_mem, const std::vector<DAddr>& daddrs, std::size_t size,
                                              u64 vaddr, OnCpuRead&& on_cpu_read) {
        const u64 read_size = static_cast<u64>(size);
        const bool track = guest_read_protection == RT::Protection::Owner || guest_read_protection == RT::Protection::Verify;
        const bool verify = guest_read_protection == RT::Protection::Verify;
        const u64 generation = track ? read_trap_pages.Generation() : 0;
        const bool armed_before = track && ReadTrapArmed(vaddr, read_size);
        const bool owner_would_ask =
            ReadAsksRasterizer(RT::Protection::Owner, vaddr, read_size, RT::ReadSite::Value);

        const u64 area_gen = read_trap_generation.load(std::memory_order_acquire);
        if (cached_read_area_generation != area_gen) {
            cached_read_area = {};
            cached_read_area_generation = area_gen;
        }

        std::vector<std::pair<DAddr, std::size_t>> areas_to_disarm;
        bool all_clean = true;
        std::size_t views_checked = 0;
        VideoCore::RasterizerDownloadArea last_area{};
        RT::Verdict last_verdict{RT::Verdict::NotFound};

        for (const DAddr daddr : daddrs) {
            const DAddr end_address = daddr + read_size;
            if (!(track && armed_before) && cached_read_area.start_address <= daddr &&
                end_address <= cached_read_area.end_address) {
                continue;
            }
            const VideoCore::RasterizerDownloadArea area = on_cpu_read(daddr, read_size);
            if (verify) {
                last_verdict = VerifyRead(area, vaddr, read_size, armed_before, generation);
            }
            last_area = area;
            ++views_checked;
            all_clean &= area.clean_for_disarm;
            if (area.clean_for_disarm && area.end_address > area.start_address) {
                areas_to_disarm.emplace_back(static_cast<DAddr>(area.start_address),
                                             static_cast<std::size_t>(area.end_address - area.start_address));
            }
        }

        bool disarmed = false;
        if (track && views_checked != 0) {
            if (all_clean && DisarmReadTrapsIfUnchanged(vaddr, read_size, generation)) {
                disarmed = true;
                if (read_trap_pages.Count() != 0) {
                    for (const auto& [start, len] : areas_to_disarm) {
                        dev_mem.DisarmReadTrapArea(start, len, this, generation);
                    }
                }
                cached_read_area = views_checked == 1 ? last_area : VideoCore::RasterizerDownloadArea{};
            } else {
                cached_read_area = {};
            }
        }
        return {
            .verdict = last_verdict,
            .armed_before = armed_before,
            .owner_would_ask = owner_would_ask,
            .disarmed_area = disarmed,
            .returned_area = disarmed && views_checked == 1 ? last_area : VideoCore::RasterizerDownloadArea{},
            .flush_area = last_area,
        };
    }

    template <typename DeviceMem, typename OnCpuRead>
    ReadOutcome ReadThroughRasterizer(DeviceMem& dev_mem, DAddr daddr, std::size_t size, u64 vaddr,
                                      OnCpuRead&& on_cpu_read) {
        return HandleRasterizerDownloadMulti(dev_mem, {daddr}, size, vaddr, std::forward<OnCpuRead>(on_cpu_read));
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

/// Models TextureCache<P>'s tracking, modification, flush-area, download, and region-query semantics (including GR2-B1/B3).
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
        bool downloadable{true};
        u32 gpu_value{};
        u64 download_count{};
    };

    DeviceMemoryModel& device_memory;
    bool image_read_traps{true};
    mutable std::mutex mutex;
    std::vector<Image> images{};
    std::unordered_map<DAddr, u32> guest_ram{};
    u64 second_reader_empty_count{0};
    std::function<void()> before_swizzle_hook{};

    explicit TextureCacheModel(DeviceMemoryModel& dev_mem) : device_memory{dev_mem} {}

    [[nodiscard]] static bool IsDownloadable(const Image& image) {
        return image.gpu_modified && !image.cpu_modified && image.downloadable;
    }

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

    std::size_t AddImage(DAddr cpu_addr, std::size_t size, bool downloadable = true) {
        const std::size_t id = images.size();
        images.push_back(Image{
            .cpu_addr = cpu_addr, .size = size, .sparse = false, .registered = true, .downloadable = downloadable});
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

    void MarkModification(std::size_t id, u32 new_gpu_value = 0) {
        Image& image = images[id];
        const bool was_modified = image.gpu_modified;
        image.gpu_modified = true;
        image.gpu_value = new_gpu_value;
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
            if (image_read_traps) {
                if (IsDownloadable(image)) {
                    area->preemtive = false;
                }
            } else {
                area->preemtive &= image.forced_flushed;
                image.forced_flushed = true;
            }
        }
        if (area && !area->preemtive) {
            area->found = VideoCore::FlushFound::Image;
        }
        return area;
    }

    void DownloadMemory(DAddr cpu_addr, std::size_t size, bool from_cpu_read = false) {
        std::vector<std::size_t> to_download;
        bool saw_clean_image = false;
        for (std::size_t id = 0; id < images.size(); ++id) {
            const Image& image = images[id];
            if (!ImageOverlaps(image, cpu_addr, size)) {
                continue;
            }
            if (!IsDownloadable(image)) {
                if (!image.gpu_modified && image.forced_flushed) {
                    saw_clean_image = true;
                }
                continue;
            }
            to_download.push_back(id);
        }
        if (to_download.empty()) {
            if (image_read_traps && from_cpu_read && saw_clean_image) {
                ++second_reader_empty_count;
            }
            return;
        }
        for (const std::size_t id : to_download) {
            Image& image = images[id];
            if (before_swizzle_hook) {
                before_swizzle_hook();
            }
            if (!image.sparse) {
                guest_ram[image.cpu_addr] = image.gpu_value;
            }
            ++image.download_count;
            image.gpu_modified = false;
            if (image_read_traps && from_cpu_read) {
                image.forced_flushed = true;
            }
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

/// Models RasterizerVulkan::GetFlushArea, FlushRegionForRead, and GPU::OnCPURead (including GR2-B1/B3).
struct RasterizerModel {
    TextureCacheModel& texture_cache;
    BufferCacheModel& buffer_cache;
    bool track_guest_read_protection{true};
    bool read_traps_policy{true};

    RasterizerModel(TextureCacheModel& tex_cache, BufferCacheModel& buf_cache)
        : texture_cache{tex_cache}, buffer_cache{buf_cache} {}

    VideoCore::RasterizerDownloadArea GetFlushArea(DAddr addr, u64 size) {
        std::optional<VideoCore::RasterizerDownloadArea> texture_area;
        bool buffer_only = false;
        {
            std::scoped_lock lock{texture_cache.mutex};
            texture_area = texture_cache.GetFlushArea(addr, size);
            if (track_guest_read_protection && !texture_area) {
                const DAddr page_begin = Common::AlignDown(addr, kPageSize);
                const DAddr page_end = Common::AlignUp(addr + size, kPageSize);
                buffer_only = page_end > page_begin &&
                              !texture_cache.HasImageInRegion(page_begin, static_cast<std::size_t>(page_end - page_begin));
            }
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
        VideoCore::ReadFlushStatus status{};
        {
            std::scoped_lock lock{texture_cache.mutex};
            texture_cache.DownloadMemory(static_cast<DAddr>(area.start_address), area_size, track_guest_read_protection);
            status.textures_checked = track_guest_read_protection;
            status.textures_clean = track_guest_read_protection &&
                                    !texture_cache.IsRegionGpuModified(static_cast<DAddr>(area.start_address), area_size);
        }
        status.buffers_clean = buffer_cache.DownloadMemory(static_cast<DAddr>(area.start_address), area_size);
        area.ConfirmBufferDisarm(status.textures_clean && status.buffers_clean);
        if (status.ShouldClearCachedArea(read_traps_policy)) {
            area.start_address = 0;
            area.end_address = 0;
        }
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
    std::string content = text.str();
    std::erase(content, '\r');
    return content;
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

TEST_CASE("GR2 concurrent image reads wait for real DownloadMemory completion without double copy "
          "(10.234 GR2-B1, 10.237)",
          "[policy-pure][gr2]") {
    using namespace Gr2Model;
    MemoryModel memory{256};
    memory.ConfigureProtection(RT::Protection::Owner, true, true, true, true, false);
    REQUIRE(memory.guest_read_protection == RT::Protection::Owner);
    REQUIRE(memory.SelectiveReadTraps());

    DeviceMemoryModel device_memory;
    TextureCacheModel texture_cache{device_memory};
    BufferCacheModel buffer_cache{device_memory};
    RasterizerModel rasterizer{texture_cache, buffer_cache};

    device_memory.MapDeviceRange(0x10000, 0x1000, &memory, 0x10000);
    texture_cache.guest_ram[0x10000] = 0x11111111U;
    const std::size_t img = texture_cache.AddImage(0x10000, 0x1000);
    // Clean cached image page in Owner has HostPerm::Read; MarkModification arms it and drops to HostPerm::None.
    CHECK(memory.PermOf(0x10) == MemoryModel::HostPerm::Read);
    texture_cache.MarkModification(img, 0xCAFEBABEU);
    CHECK(memory.read_trap_pages.Armed(0x10, 0x11));
    CHECK(memory.PermOf(0x10) == MemoryModel::HostPerm::None);

    // Subcase 1 (10.234): Reader 1 calls GetFlushArea and queues its sync op; while still queued (before DownloadMemory
    // runs), Reader 2 calls GetFlushArea -> MUST see preemtive=false and queue FIFO behind Reader 1.
    const auto r1_area = rasterizer.GetFlushArea(0x10000, 4);
    CHECK_FALSE(r1_area.preemtive);
    CHECK(r1_area.found == VideoCore::FlushFound::Image);
    CHECK_FALSE(texture_cache.images[img].forced_flushed);

    const auto r2_area = rasterizer.GetFlushArea(0x10000, 4);
    CHECK_FALSE(r2_area.preemtive);
    CHECK(r2_area.found == VideoCore::FlushFound::Image);

    // Reader 1's DownloadMemory pauses before SwizzleImage while Reader 2 enters FIFO behind it on a second thread.
    std::mutex sync_mu;
    std::condition_variable sync_cv;
    bool r1_paused = false;
    bool allow_r1_finish = false;
    texture_cache.before_swizzle_hook = [&] {
        std::unique_lock lk{sync_mu};
        r1_paused = true;
        sync_cv.notify_all();
        sync_cv.wait(lk, [&] { return allow_r1_finish; });
    };

    u32 r1_read_value = 0;
    u32 r2_read_value = 0;
    std::thread reader1([&] {
        {
            std::scoped_lock lock{texture_cache.mutex};
            texture_cache.DownloadMemory(static_cast<DAddr>(r1_area.start_address),
                                         static_cast<std::size_t>(r1_area.end_address - r1_area.start_address), true);
            r1_read_value = texture_cache.guest_ram[0x10000];
        }
    });

    {
        std::unique_lock lk{sync_mu};
        sync_cv.wait(lk, [&] { return r1_paused; });
    }
    // While Reader 1 is suspended before SwizzleImage, guest RAM still holds stale bytes and gpu_modified is still true.
    CHECK(texture_cache.guest_ram[0x10000] == 0x11111111U);
    CHECK(texture_cache.images[img].gpu_modified);

    // Reader 2 executes its queued DownloadMemory behind Reader 1 (blocks on texture_cache.mutex until R1 swizzles).
    std::atomic<bool> r2_done{false};
    std::thread reader2([&] {
        {
            std::scoped_lock lock{texture_cache.mutex};
            texture_cache.DownloadMemory(static_cast<DAddr>(r2_area.start_address),
                                         static_cast<std::size_t>(r2_area.end_address - r2_area.start_address), true);
            r2_read_value = texture_cache.guest_ram[0x10000];
        }
        r2_done.store(true, std::memory_order_release);
    });

    // Release Reader 1; both threads must observe final GPU bytes 0xCAFEBABE, exactly 1 download, 1 second-reader empty pass.
    {
        std::scoped_lock lk{sync_mu};
        allow_r1_finish = true;
        sync_cv.notify_all();
    }
    reader1.join();
    reader2.join();
    texture_cache.before_swizzle_hook = {};

    CHECK(r2_done.load(std::memory_order_acquire));
    CHECK(r1_read_value == 0xCAFEBABEU);
    CHECK(r2_read_value == 0xCAFEBABEU);
    CHECK(texture_cache.images[img].download_count == 1);
    CHECK(texture_cache.second_reader_empty_count == 1);
    CHECK_FALSE(texture_cache.images[img].gpu_modified);
    CHECK(texture_cache.images[img].forced_flushed);

    // Non-downloadable GPU-modified image does not force preemtive=false (avoids futile flush loop), and if flushed via
    // sibling buffer dirty read, FlushRegionForRead reports textures_clean=false so cached area is cleared.
    device_memory.MapDeviceRange(0x20000, 0x1000, &memory, 0x20000);
    const std::size_t non_dl = texture_cache.AddImage(0x20000, 0x1000, false);
    texture_cache.MarkModification(non_dl, 0xDEADBEEFU);
    const auto non_dl_area = rasterizer.GetFlushArea(0x20000, 4);
    CHECK(non_dl_area.preemtive);
    CHECK(non_dl_area.found == VideoCore::FlushFound::Nothing);
    CHECK_FALSE(non_dl_area.clean_for_disarm);
}

TEST_CASE("GR2 image v1 downloaded -> GPU writes v2 + rearm with forced_flushed=true -> stale disarm refused -> "
          "v2 read sees new bytes (10.191, 10.234)",
          "[policy-pure][gr2]") {
    using namespace Gr2Model;
    MemoryModel memory{256};
    memory.ConfigureProtection(RT::Protection::Owner, true, true, true, true, false);
    DeviceMemoryModel device_memory;
    TextureCacheModel texture_cache{device_memory};
    BufferCacheModel buffer_cache{device_memory};
    RasterizerModel rasterizer{texture_cache, buffer_cache};

    device_memory.MapDeviceRange(0x10000, 0x1000, &memory, 0x10000);
    texture_cache.guest_ram[0x10000] = 0x00000000U;
    const std::size_t img = texture_cache.AddImage(0x10000, 0x1000);

    // v1: GPU writes 0xAAAA0001 -> CPU reads -> downloads v1 and sets forced_flushed = true; image page stays armed.
    texture_cache.MarkModification(img, 0xAAAA0001U);
    const u64 gen_v1 = memory.read_trap_pages.Generation();
    const ReadOutcome read_v1 = memory.ReadThroughRasterizer(
        device_memory, 0x10000, 4, 0x10000, [&](DAddr addr, u64 sz) { return rasterizer.OnCPURead(addr, sz); });
    CHECK(read_v1.armed_before);
    CHECK(read_v1.flush_area.found == VideoCore::FlushFound::Image);
    CHECK_FALSE(read_v1.disarmed_area);
    CHECK(texture_cache.guest_ram[0x10000] == 0xAAAA0001U);
    CHECK(texture_cache.images[img].forced_flushed);
    CHECK_FALSE(texture_cache.images[img].gpu_modified);
    CHECK(memory.read_trap_pages.Armed(0x10, 0x11));
    CHECK(memory.PermOf(0x10) == MemoryModel::HostPerm::None);

    // v2: GPU writes 0xBBBB0002 while forced_flushed is already true -> MarkModification re-arms and bumps generation.
    texture_cache.MarkModification(img, 0xBBBB0002U);
    CHECK(memory.read_trap_pages.Generation() > gen_v1);
    CHECK(memory.read_trap_pages.Armed(0x10, 0x11));

    // Any stale v1 disarm is refused by generation and leaves HostPerm::None intact.
    CHECK_FALSE(memory.DisarmReadTrapsIfUnchanged(0x10000, 0x1000, gen_v1));
    CHECK(memory.read_trap_pages.Armed(0x10, 0x11));
    CHECK(memory.PermOf(0x10) == MemoryModel::HostPerm::None);

    // v2 CPU read sees preemtive=false despite forced_flushed==true, downloads v2, and observes 0xBBBB0002.
    const auto v2_flush = rasterizer.GetFlushArea(0x10000, 4);
    CHECK_FALSE(v2_flush.preemtive);
    CHECK(v2_flush.found == VideoCore::FlushFound::Image);
    const ReadOutcome read_v2 = memory.ReadThroughRasterizer(
        device_memory, 0x10000, 4, 0x10000, [&](DAddr addr, u64 sz) { return rasterizer.OnCPURead(addr, sz); });
    CHECK(read_v2.armed_before);
    CHECK(read_v2.flush_area.found == VideoCore::FlushFound::Image);
    CHECK(texture_cache.guest_ram[0x10000] == 0xBBBB0002U);
    CHECK(texture_cache.images[img].download_count == 2);
}

TEST_CASE("GR2 multi-device-address virtual page joint approval and shared views in same process "
          "(10.234 GR2-B1, 10.237)",
          "[policy-pure][gr2]") {
    using namespace Gr2Model;
    MemoryModel memory{256};
    memory.ConfigureProtection(RT::Protection::Owner, true, true, true, true, false);
    MemoryModel other_process{256};
    other_process.ConfigureProtection(RT::Protection::Owner, true, true, true, true, false);

    DeviceMemoryModel device_memory;
    TextureCacheModel texture_cache{device_memory};
    BufferCacheModel buffer_cache{device_memory};
    RasterizerModel rasterizer{texture_cache, buffer_cache};

    // Part 1: Virtual page V (0x18) backed by TWO device addresses D1 (0x40, clean buffer) and D2 (0x60, image).
    constexpr DAddr kD1 = 0x40000;
    constexpr DAddr kD2 = 0x60000;
    constexpr u64 kV = 0x18000;
    device_memory.MapDeviceRange(kD1, kPageSize, &memory, kV);
    device_memory.MapDeviceRange(kD2, kPageSize, &memory, kV);
    const std::size_t buf_d1 = buffer_cache.AddBuffer(kD1, 0x100);
    const std::size_t img_d2 = texture_cache.AddImage(kD2, kPageSize);
    texture_cache.MarkModification(img_d2, 0x12345678U);
    REQUIRE(memory.read_trap_pages.Armed(kV >> kPageBits, (kV >> kPageBits) + 1));
    REQUIRE(memory.PermOf(kV >> kPageBits) == MemoryModel::HostPerm::None);

    // Pre-populate cached_read_area with D1 to prove armed_before=true forbids skipping D1 via current_area.
    memory.cached_read_area = {.start_address = kD1, .end_address = kD1 + kPageSize, .preemtive = true};
    memory.cached_read_area_generation = memory.read_trap_generation.load();
    std::vector<DAddr> visited;
    const ReadOutcome mixed = memory.HandleRasterizerDownloadMulti(
        device_memory, {kD1, kD2}, 4, kV, [&](DAddr daddr, u64 sz) {
            visited.push_back(daddr);
            return rasterizer.OnCPURead(daddr, sz);
        });
    CHECK(visited == std::vector<DAddr>{kD1, kD2}); // neither view skipped while V is armed
    CHECK_FALSE(mixed.disarmed_area);
    CHECK(memory.read_trap_pages.Armed(kV >> kPageBits, (kV >> kPageBits) + 1));
    CHECK(memory.PermOf(kV >> kPageBits) == MemoryModel::HostPerm::None);

    // Now test TWO clean buffer views D3 (0x70) and D4 (0x80) aliasing V2 (0x20): both approve -> V2 restores Read.
    constexpr DAddr kD3 = 0x70000;
    constexpr DAddr kD4 = 0x80000;
    constexpr u64 kV2 = 0x20000;
    device_memory.MapDeviceRange(kD3, kPageSize, &memory, kV2);
    device_memory.MapDeviceRange(kD4, kPageSize, &memory, kV2);
    const std::size_t buf_d3 = buffer_cache.AddBuffer(kD3, 0x100);
    const std::size_t buf_d4 = buffer_cache.AddBuffer(kD4, 0x100);
    buffer_cache.MarkGpuModified(buf_d3);
    buffer_cache.MarkGpuModified(buf_d4);
    REQUIRE(memory.PermOf(kV2 >> kPageBits) == MemoryModel::HostPerm::None);

    // If an intervening arm happens during D4, joint disarm is refused and V2 keeps HostPerm::None.
    const ReadOutcome raced_multi = memory.HandleRasterizerDownloadMulti(
        device_memory, {kD3, kD4}, 4, kV2, [&](DAddr daddr, u64 sz) {
            const auto area = rasterizer.OnCPURead(daddr, sz);
            if (daddr == kD4) {
                buffer_cache.MarkGpuModified(buf_d3);
            }
            return area;
        });
    CHECK_FALSE(raced_multi.disarmed_area);
    CHECK(memory.read_trap_pages.Armed(kV2 >> kPageBits, (kV2 >> kPageBits) + 1));
    CHECK(memory.PermOf(kV2 >> kPageBits) == MemoryModel::HostPerm::None);

    // Without intervening arm, joint approval of D3 and D4 disarms V2 and restores HostPerm::Read.
    const ReadOutcome joint_ok = memory.HandleRasterizerDownloadMulti(
        device_memory, {kD3, kD4}, 4, kV2, [&](DAddr daddr, u64 sz) { return rasterizer.OnCPURead(daddr, sz); });
    CHECK(joint_ok.disarmed_area);
    CHECK_FALSE(memory.read_trap_pages.Armed(kV2 >> kPageBits, (kV2 >> kPageBits) + 1));
    CHECK(memory.PermOf(kV2 >> kPageBits) == MemoryModel::HostPerm::Read);

    // Part 2 (10.237 h): Shared views in the same process: D5 (0x90) backs V_primary (0x30) in `memory`, while V_alias
    // (0x32) in `memory` reads the same physical page -> D5. Neighbor D5+1 page belongs to `other_process`.
    constexpr DAddr kD5 = 0x90000;
    constexpr u64 kVPrimary = 0x30000;
    constexpr u64 kVAlias = 0x32000;
    device_memory.MapDeviceRange(kD5, kPageSize, &memory, kVPrimary);
    device_memory.MapDeviceRange(kD5 + kPageSize, kPageSize, &other_process, 0x30000);
    const std::size_t shared_buf = buffer_cache.AddBuffer(kD5, kPageSize * 2);
    // Mark V_alias cached and armed in `memory` as well (shared virtual view of the same physical page).
    memory.RasterizerMarkRegionCached(kVAlias, kPageSize, true);
    memory.RasterizerArmReadTraps(kVAlias, kPageSize, RT::Owner::Buffer);
    buffer_cache.MarkGpuModified(shared_buf);
    REQUIRE(memory.PermOf(kVPrimary >> kPageBits) == MemoryModel::HostPerm::None);
    REQUIRE(memory.PermOf(kVAlias >> kPageBits) == MemoryModel::HostPerm::None);
    REQUIRE(other_process.PermOf(0x30) == MemoryModel::HostPerm::None);

    // Reading via V_alias resolves D5; joint approval disarms both V_alias and V_primary in `memory`, leaving
    // `other_process` armed (DisarmReadTrapArea filters by target_process == self).
    const ReadOutcome shared_read = memory.HandleRasterizerDownloadMulti(
        device_memory, {kD5}, 4, kVAlias, [&](DAddr daddr, u64 sz) { return rasterizer.OnCPURead(daddr, sz); });
    CHECK(shared_read.disarmed_area);
    CHECK_FALSE(memory.read_trap_pages.Armed(kVAlias >> kPageBits, (kVAlias >> kPageBits) + 1));
    CHECK_FALSE(memory.read_trap_pages.Armed(kVPrimary >> kPageBits, (kVPrimary >> kPageBits) + 1));
    CHECK(memory.PermOf(kVAlias >> kPageBits) == MemoryModel::HostPerm::Read);
    CHECK(memory.PermOf(kVPrimary >> kPageBits) == MemoryModel::HostPerm::Read);
    CHECK(other_process.read_trap_pages.Armed(0x30, 0x31));
    CHECK(other_process.PermOf(0x30) == MemoryModel::HostPerm::None);
    (void)buf_d1;
}

TEST_CASE("GR2 non-app process without fastmem coexists with Owner rasterizer; Blanket preserves generic "
          "DownloadMemory and cached read areas (10.234 GR2-B2, 10.237 GR2-B3)",
          "[policy-pure][gr2]") {
    using namespace Gr2Model;
    // Non-app process without fastmem arena falls back to Blanket with NoFastmem while app process runs Owner.
    MemoryModel app_proc{64};
    app_proc.ConfigureProtection(RT::Protection::Owner, true, true, true, true, false);
    CHECK(app_proc.guest_read_protection == RT::Protection::Owner);
    CHECK_FALSE(app_proc.owner_fallback_no_fastmem);

    MemoryModel sys_proc{64};
    sys_proc.ConfigureProtection(RT::Protection::Owner, true, true, true, false, false);
    CHECK(sys_proc.guest_read_protection == RT::Protection::Blanket);
    CHECK(sys_proc.owner_fallback_no_fastmem);

    // An image arm reaching sys_proc while TextureCache enabled Owner for app_proc is silently ignored (0 dropped alarms).
    sys_proc.RasterizerMarkRegionCached(0x1000, kPageSize, true);
    sys_proc.RasterizerArmReadTraps(0x1000, kPageSize, RT::Owner::Image);
    CHECK(sys_proc.image_arms_dropped == 0);
    CHECK_FALSE(sys_proc.read_trap_pages.Armed(1, 2));

    // Contrast: a process that explicitly asked Blanket MUST still flag an unexpected image arm as dropped!
    MemoryModel blanket_proc{64};
    blanket_proc.ConfigureProtection(RT::Protection::Blanket, true, true, true, true, false);
    blanket_proc.RasterizerMarkRegionCached(0x1000, kPageSize, true);
    blanket_proc.RasterizerArmReadTraps(0x1000, kPageSize, RT::Owner::Image);
    CHECK(blanket_proc.image_arms_dropped == 1);

    // Blanket preservation (10.237 GR2-B3): generic DownloadMemory(from_cpu_read=false) must NOT set forced_flushed,
    // so after a subsequent GPU write the first CPU read returns preemtive=false (never skips the GPU update).
    DeviceMemoryModel dev_mem;
    TextureCacheModel tc_blanket{dev_mem};
    tc_blanket.image_read_traps = false;
    BufferCacheModel bc_blanket{dev_mem};
    RasterizerModel rast_blanket{tc_blanket, bc_blanket};
    rast_blanket.track_guest_read_protection = false;

    dev_mem.MapDeviceRange(0x10000, kPageSize, &blanket_proc, 0x10000);
    const std::size_t img = tc_blanket.AddImage(0x10000, kPageSize);
    tc_blanket.MarkModification(img, 0x11110001U);
    tc_blanket.DownloadMemory(0x10000, kPageSize, false); // generic FlushRegion
    CHECK_FALSE(tc_blanket.images[img].gpu_modified);
    CHECK_FALSE(tc_blanket.images[img].forced_flushed);

    tc_blanket.MarkModification(img, 0x22220002U);
    const auto first_read_area = tc_blanket.GetFlushArea(0x10000, 4);
    REQUIRE(first_read_area.has_value());
    CHECK_FALSE(first_read_area->preemtive); // MUST NOT skip the GPU update!

    // Blanket OnCPURead with buffers_clean=true and textures_checked=false preserves valid raster_area span.
    const std::size_t buf = bc_blanket.AddBuffer(0x20000, kPageSize);
    dev_mem.MapDeviceRange(0x20000, kPageSize, &blanket_proc, 0x20000);
    bc_blanket.MarkGpuModified(buf);
    const auto blanket_read = rast_blanket.OnCPURead(0x20000, 4);
    CHECK(blanket_read.start_address == 0x20000);
    CHECK(blanket_read.end_address == 0x21000);
}

TEST_CASE("GR2 concurrent Uncache x Disarm and Uncache x Arm always leave uncached pages ReadWrite (10.231, 10.234)",
          "[policy-pure][gr2]") {
    using namespace Gr2Model;
    MemoryModel memory{64};
    memory.ConfigureProtection(RT::Protection::Owner, true, true, true, true, false);
    constexpr u64 kPage = 8;
    constexpr u64 kAddr = kPage << kPageBits;

    for (int iter = 0; iter < 64; ++iter) {
        memory.RasterizerMarkRegionCached(kAddr, kPageSize, true);
        memory.RasterizerArmReadTraps(kAddr, kPageSize, RT::Owner::Buffer);
        REQUIRE(memory.IsCachedPage(kPage));
        REQUIRE(memory.read_trap_pages.Armed(kPage, kPage + 1));
        REQUIRE(memory.PermOf(kPage) == MemoryModel::HostPerm::None);

        const u64 gen = memory.read_trap_pages.Generation();
        std::atomic<bool> go{false};
        std::thread uncache_thread([&] {
            while (!go.load(std::memory_order_acquire)) {}
            memory.RasterizerMarkRegionCached(kAddr, kPageSize, false);
        });
        std::thread racer_thread([&] {
            while (!go.load(std::memory_order_acquire)) {}
            if ((iter & 1) == 0) {
                (void)memory.DisarmReadTrapsIfUnchanged(kAddr, kPageSize, gen);
            } else {
                memory.RasterizerArmReadTraps(kAddr, kPageSize, RT::Owner::Buffer);
            }
        });
        go.store(true, std::memory_order_release);
        uncache_thread.join();
        racer_thread.join();

        CHECK_FALSE(memory.IsCachedPage(kPage));
        CHECK_FALSE(memory.read_trap_pages.Armed(kPage, kPage + 1));
        CHECK(memory.read_trap_pages.Count() == 0);
        CHECK(memory.PermOf(kPage) == MemoryModel::HostPerm::ReadWrite);
    }
}

TEST_CASE("GR2 source contracts: TextureCache image completion, RasterizerVulkan, GPU::OnCPURead, and Memory uncache/"
          "joint-disarm invariants (10.231, 10.234, 10.237)",
          "[policy-pure][gr2]") {
    using namespace Gr2Model;

    // 1. TextureCache<P>: DownloadMemory, GetFlushArea, and ImageReadTraps.
    const std::string tc_source =
        ReadSourceContractFile("VIBEDEN_TEXTURE_CACHE_SOURCE", "src/video_core/texture_cache/texture_cache.h");

    const std::string dl_body =
        ExtractBetween(tc_source, "void TextureCache<P>::DownloadMemory(DAddr cpu_addr, size_t size, bool from_cpu_read) {",
                       "void TextureCache<P>::ObserveDiscardedRead(");
    const std::size_t swizzle_call = dl_body.find("swizzle();");
    const std::size_t clear_gpu_mod = dl_body.find("image.flags &= ~ImageFlagBits::GpuModified;");
    const std::size_t forced_guard = dl_body.find("if (image_read_traps && from_cpu_read) {");
    const std::size_t set_forced = dl_body.find("image.info.forced_flushed = true;");
    REQUIRE(swizzle_call != std::string::npos);
    REQUIRE(clear_gpu_mod != std::string::npos);
    REQUIRE(forced_guard != std::string::npos);
    REQUIRE(set_forced != std::string::npos);
    CHECK(swizzle_call < clear_gpu_mod); // GpuModified cleared strictly after SwizzleImage writes final bytes
    CHECK(clear_gpu_mod < forced_guard);
    CHECK(forced_guard < set_forced);
    CHECK(dl_body.find("grp_image_second_reader_empty") != std::string::npos);

    const std::string gfa_body =
        ExtractBetween(tc_source, "TextureCache<P>::GetFlushArea(DAddr cpu_addr,", "void TextureCache<P>::UnmapMemory(");
    const std::size_t trap_branch = gfa_body.find("if (image_read_traps) {");
    const std::size_t dl_check = gfa_body.find("if (IsDownloadable(image)) {", trap_branch);
    const std::size_t else_branch = gfa_body.find("} else {", dl_check);
    const std::size_t forced_in_gfa = gfa_body.find("image.info.forced_flushed", trap_branch);
    REQUIRE(trap_branch != std::string::npos);
    REQUIRE(dl_check != std::string::npos);
    REQUIRE(else_branch != std::string::npos);
    REQUIRE(forced_in_gfa != std::string::npos);
    CHECK(else_branch < forced_in_gfa); // Owner/Verify branch must never touch forced_flushed

    const std::string irt_body =
        ExtractBetween(tc_source, "bool TextureCache<P>::ImageReadTraps() {", "void TextureCache<P>::ArmImageReadTraps(");
    CHECK(irt_body.find("!P::IS_OPENGL") != std::string::npos);
    CHECK(irt_body.find("NativeReadBackOnBackend") != std::string::npos);
    CHECK(irt_body.find("Settings::IsFastmemEnabled()") != std::string::npos);
    CHECK(irt_body.find("Settings::CpuBackend::Nce") != std::string::npos);
    CHECK(irt_body.find("effective.mode == RT::Protection::Verify || effective.mode == RT::Protection::Owner") !=
          std::string::npos);

    // 2. RasterizerVulkan: track_guest_read_protection and FlushRegionForRead.
    const std::string vkr_source =
        ReadSourceContractFile("VIBEDEN_VK_RASTERIZER_SOURCE", "src/video_core/renderer_vulkan/vk_rasterizer.cpp");
    const std::string flush_read_body =
        ExtractBetween(vkr_source, "VideoCore::ReadFlushStatus RasterizerVulkan::FlushRegionForRead(",
                       "query_cache.FlushRegion(addr, size");
    CHECK(flush_read_body.find("texture_cache.DownloadMemory(addr, size, track_guest_read_protection);") !=
          std::string::npos);
    CHECK(flush_read_body.find("status.textures_checked = track_guest_read_protection;") != std::string::npos);
    CHECK(flush_read_body.find("status.textures_clean = track_guest_read_protection && !texture_cache.IsRegionGpuModified(addr, size);") !=
          std::string::npos);

    // 3. GPU::Impl::OnCPURead: uses ReadFlushStatus::ShouldClearCachedArea(read_traps).
    const std::string gpu_source = ReadSourceContractFile("VIBEDEN_GPU_SOURCE", "src/video_core/gpu.cpp");
    const std::string on_cpu_read_body =
        ExtractBetween(gpu_source, "VideoCore::RasterizerDownloadArea OnCPURead(DAddr addr, u64 size) {",
                       "if (read_stats) {");
    CHECK(on_cpu_read_body.find("if (read_status.ShouldClearCachedArea(read_traps))") != std::string::npos);

    // 4. Core::Memory::Impl: strict uncache order, Owner image arming, post-flush joint multi-view disarm.
    const std::string mem_source = ReadSourceContractFile("VIBEDEN_MEMORY_SOURCE", "src/core/memory.cpp");
    const std::string mark_cached_body =
        ExtractBetween(mem_source, "void RasterizerMarkRegionCached(u64 vaddr, u64 size, bool cached) {",
                       "void ClearReadTrapPages(u64 first, u64 end) {");
    const std::size_t uncache_block = mark_cached_body.find("u64 uncached_first = num_pages;");
    REQUIRE(uncache_block != std::string::npos);
    const std::size_t clear_call =
        mark_cached_body.find("ClearReadTrapPages(clear_first, clear_first + clear_count);", uncache_block);
    const std::size_t rw_protect =
        mark_cached_body.find("Common::MemoryPermission::Read | Common::MemoryPermission::Write", uncache_block);
    REQUIRE(clear_call != std::string::npos);
    REQUIRE(rw_protect != std::string::npos);
    CHECK(clear_call < rw_protect);

    const std::string clear_body =
        ExtractBetween(mem_source, "void ClearReadTrapPages(u64 first, u64 end) {", "[[nodiscard]] bool SelectiveReadTraps() const {");
    CHECK(clear_body.find("guest_read_protection == ReadTraps::Protection::Blanket && !SelectiveReadTraps()") !=
          std::string::npos);

    const std::string arm_img_body =
        ExtractBetween(mem_source, "void ArmImageReadTraps(u64 vaddr, u64 size, bool stats) {",
                       "bool DisarmReadTrapsIfUnchanged(");
    CHECK(arm_img_body.find("guest_read_protection != ReadTraps::Protection::Verify &&\n            guest_read_protection != ReadTraps::Protection::Owner") !=
          std::string::npos);
    CHECK(arm_img_body.find("if (owner_fallback_no_fastmem)") != std::string::npos);

    const std::string download_body =
        ExtractBetween(mem_source, "void HandleRasterizerDownload(VAddr v_address, size_t size, const u8* host_ptr = nullptr) {",
                       "void VerifyRead(");
    CHECK(download_body.find("if (read_traps_policy && !tracked.track)") != std::string::npos);
    CHECK(download_body.find("if (!tracked.track) {\n                DisarmReadTraps(") != std::string::npos);
    CHECK(download_body.find("if (!(tracked.track && tracked.armed_before) &&") != std::string::npos);
    CHECK(download_body.find("all_clean_for_disarm &= area.clean_for_disarm;") != std::string::npos);
    CHECK(download_body.find("FinishTrackedDisarm(") != std::string::npos);

    // 5. Selective recache never transiently grants Read to an already-armed page.
    const std::size_t recache_guard = mark_cached_body.find("if (ReadTraps::ReprotectAfterCache(");
    const std::size_t recache_traps = mark_cached_body.find("ProtectCachedRegionWithTraps(protect_vaddr, protect_size, perm);");
    const std::size_t recache_direct = mark_cached_body.find("host_buffer->Protect(protect_vaddr, protect_size, perm);");
    REQUIRE(recache_guard != std::string::npos);
    REQUIRE(recache_traps != std::string::npos);
    REQUIRE(recache_direct != std::string::npos);
    CHECK(recache_guard < recache_traps);
    CHECK(recache_traps < recache_direct);
}

TEST_CASE("GR2 PageMap::ForEachUnarmedRun skips already-armed pages during selective recache",
          "[policy-pure][gr2]") {
    namespace RT = Core::Memory::ReadTraps;
    RT::PageMap<VectorWords> map{};
    map.Reset(16);
    (void)map.Arm(4, 6, [](u64) { return true; }, false, [](u64, u64) {}, [] {});
    (void)map.Arm(9, 10, [](u64) { return true; }, false, [](u64, u64) {}, [] {});

    std::vector<std::pair<u64, u64>> runs;
    map.ForEachUnarmedRun(2, 12, [&](u64 first, u64 count) { runs.emplace_back(first, count); });
    REQUIRE(runs.size() == 3);
    CHECK(runs[0] == std::pair<u64, u64>{2, 2});
    CHECK(runs[1] == std::pair<u64, u64>{6, 3});
    CHECK(runs[2] == std::pair<u64, u64>{10, 2});

    // Empty / inverted range produces no runs; all-armed range produces no runs.
    runs.clear();
    map.ForEachUnarmedRun(5, 5, [&](u64 first, u64 count) { runs.emplace_back(first, count); });
    map.ForEachUnarmedRun(4, 6, [&](u64 first, u64 count) { runs.emplace_back(first, count); });
    CHECK(runs.empty());

    // Pages past PageCount() are unarmed (both straddling and strictly past PageCount()).
    runs.clear();
    map.ForEachUnarmedRun(14, 20, [&](u64 first, u64 count) { runs.emplace_back(first, count); });
    REQUIRE(runs.size() == 1);
    CHECK(runs[0] == std::pair<u64, u64>{14, 6});

    runs.clear();
    map.ForEachUnarmedRun(18, 22, [&](u64 first, u64 count) { runs.emplace_back(first, count); });
    REQUIRE(runs.size() == 1);
    CHECK(runs[0] == std::pair<u64, u64>{18, 4});
}


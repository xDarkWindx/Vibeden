// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <array>
#include <bit>
#include <cstdlib>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <shared_mutex>
#include <stdexcept>
#include <span>
#include <string>
#include <vector>
#include <boost/container/small_vector.hpp>
#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>
#include "common/div_ceil.h"
#include "common/log_budget.h"
#include "common/range_sets.inc"
#include "shader_recompiler/exception.h"
#include "shader_recompiler/storage_write_extent.h"
#include "core/deferred_unmaps.h"
#include "core/gpu_dirty_memory_manager.h"
#include "video_core/back_stats_selection.h"
#include "video_core/back_thread_stats.h"
#include "video_core/buffer_cache/binding_memo.h"
#include "video_core/buffer_cache/cache_buffer_size.h"
#include "video_core/buffer_cache/compute_storage_mask.h"
#include "video_core/buffer_cache/buffer_write_states.h"
#include "video_core/buffer_cache/held_write_mirror.h"
#include "video_core/buffer_cache/storage_buffer_size.h"
#include "video_core/buffer_cache/table_entry.h"
#include "video_core/buffer_cache/buffer_base.h"
#include "video_core/buffer_cache/usage_tracker.h"
#include "video_core/contiguous_run_cache.h"
#include "video_core/draw_sides.h"
#include "video_core/lot_census.h"
#include "video_core/map_generation.h"

namespace VideoCommon::BackStats {
// As back_thread_stats.cpp, with the real parser (docs/back-thread-split-plan.md 3.29): the part `verify` also checks
// every hit of the binding memos (7.9-D24); unset, empty or a leading 0 is off (Core::StatsEnvEnabled).
extern const int mode = [] {
    const char* const value = std::getenv("EDEN_BACK_THREAD_STATS");
    return BackStatsSelection::Mode(BackStatsSelection::FromVariable(value, Core::StatsEnvEnabled(value)));
}();
// docs/speed-round.md V10.7: the probes' lines, from the same selection.
std::uint64_t probe_lines = [] {
    const char* const value = std::getenv("EDEN_BACK_THREAD_STATS");
    return BackStatsSelection::ProbeBits(BackStatsSelection::FromVariable(value, Core::StatsEnvEnabled(value)));
}();
Shared shared;
DrawThread draw_thread;
}
inline std::string report;
inline u64 Take(std::atomic<u64>& n) { return n.exchange(0); }
template<class... Args> void Capture(fmt::format_string<Args...> format,Args&&... args) {
    report=fmt::format(format,std::forward<Args>(args)...);
}
#undef LOG_INFO
#undef LOG_ERROR
#define LOG_INFO(category, ...) Capture(__VA_ARGS__)
// A report line of back_thread_stats.cpp (docs/back-thread-split-plan.md 3.29): captured whatever its level; its alarm is
// compiled and evaluated here too.
#define STATS_LINE(group, level, alarm, ...) ((void)(alarm), Capture(__VA_ARGS__))
// docs/back-thread-split-plan.md 3.38: the short form of an alarm below its level; the extracted blocks take the full
// form here (full_form is true), so this is never reached.
#define STATS_ALARM_ONLY(alarm, ...) ((void)(alarm))
#define LOG_ERROR(...) ((void)0)
#undef LOG_DEBUG
#undef LOG_WARNING
#undef ASSERT_MSG
#define LOG_DEBUG(...) ((void)0)
#define LOG_WARNING(...) ((void)0)
#define ASSERT_MSG(test, ...) do { if (!(test)) throw std::runtime_error("assertion in production recipe"); } while (false)
namespace DrawSides = VideoCommon::DrawSides; // the extracted recipes are spelled inside namespace VideoCommon
#include "recipes.h"

TEST_CASE("Cache aligned native ranges survive real creation and usage near four GiB", "[storage-cache]") {
    using namespace VideoCommon;
    constexpr u64 maximum=0xffffffffULL;
    const u64 limit=EffectiveStorageRangeLimit(u64{1}<<40,CACHING_PAGESIZE);
    REQUIRE(limit < maximum);
    REQUIRE(EffectiveStorageRangeLimit(u64{1}<<27,CACHING_PAGESIZE)==u64{1}<<27);
    for (bool written : {false,true}) {
        for (u64 offset : {u64{0},u64{0x40},u64{0xf000},u64{0xffff}}) {
            INFO("written="<<written<<" offset="<<offset);
            BufferCache<int> cache;
            const DAddr pointer=0x100000000ULL+offset;
            const DAddr aligned=Common::AlignDown(pointer,u64{256});
            auto range=FitNativeStorageRange(maximum,true,pointer-aligned,pointer-aligned,pointer,
                                             Core::DEVICE_PAGESIZE,written,limit);
            REQUIRE(range.clipped);
            REQUIRE(range.binding_size<=limit);
            // This is the real CreateBuffer/ResolveOverlaps/JoinOverlap code, fake allocation only.
            const auto binding=cache.NativeStorageBinding(pointer,0,written,u64{6}<<30);
            REQUIRE(binding.size==range.binding_size);
            REQUIRE(binding.device_addr==aligned);
            const auto id=cache.CreateBuffer(binding.device_addr,binding.size);
            auto& b=cache.slot_buffers[id];
            REQUIRE(b.SizeBytes()!=0);
            REQUIRE(b.SizeBytes()<=maximum);
            REQUIRE(b.IsInBounds(aligned,range.binding_size));
            REQUIRE(b.SizeBytes()==Common::AlignUp(aligned+range.binding_size,CACHING_PAGESIZE)-b.CpuAddr());
            const u32 relative=b.Offset(aligned);
            REQUIRE(u64{relative}+range.binding_size<=b.SizeBytes());
            b.tracker.Reset();
            b.MarkUsage(relative,range.binding_size);
            REQUIRE(b.tracker.IsUsed(relative+range.binding_size-1,1));
            REQUIRE(cache.runtime.allocations==1);
        }
    }
}

TEST_CASE("Cache overlap union fits or refuses before allocation without leaving picked buffers", "[storage-cache]") {
    BufferCache<int> cache;
    const DAddr base=0x100000000ULL;
    const auto left=cache.CreateBuffer(base,0x80000000U);
    const auto right=cache.CreateBuffer(base+0x80000000ULL,0x7fff0000U);
    cache.slot_buffers[right].IncreaseStreamScore(20); // exercise streaming expansion too
    const int allocated=cache.runtime.allocations;
    // One bridge would coalesce ~4 GiB; streaming expansion takes the union past UINT32_MAX.
    REQUIRE_THROWS_AS(cache.CreateBuffer(base+0x7fff0000ULL,0x20000),Shader::RuntimeError);
    REQUIRE(cache.runtime.allocations==allocated);
    REQUIRE(cache.slot_buffers.contains(left));
    REQUIRE(cache.slot_buffers.contains(right));
    REQUIRE_FALSE(cache.slot_buffers[left].IsPicked());
    REQUIRE_FALSE(cache.slot_buffers[right].IsPicked());
    // Without expansion the real union fits exactly in a cache-aligned u32 extent.
    cache.slot_buffers[right].IncreaseStreamScore(-20);
    const auto joined=cache.CreateBuffer(base+0x7fff0000ULL,0x20000);
    REQUIRE(cache.slot_buffers[joined].SizeBytes()==0xffff0000ULL);
    REQUIRE(cache.runtime.joins.size()==2);
    REQUIRE(cache.runtime.joins[1].dst_offset==0x80000000ULL);
    REQUIRE(cache.runtime.joins[1].size==0x7fff0000ULL);
    REQUIRE(cache.slot_buffers[joined].tracker.IsUsed(0xfffeffffULL,1));
    // A mandatory union (without the streaming heuristic) can exceed u32 as well.
    BufferCache<int> huge;
    const auto a=huge.CreateBuffer(base,0x80000000U);
    const auto b=huge.CreateBuffer(base+0x80000000ULL,0x80000000U);
    REQUIRE_THROWS_AS(huge.CreateBuffer(base+0x7fff0000ULL,0x20000),Shader::RuntimeError);
    REQUIRE(huge.runtime.allocations==2);
    REQUIRE_FALSE(huge.slot_buffers[a].IsPicked());
    REQUIRE_FALSE(huge.slot_buffers[b].IsPicked());
    // The old bug: these two descriptors both rounded into a zero-sized u32 allocation.
    for (u32 size : {0xffffffffU,0xfffff000U}) {
        REQUIRE_THROWS_AS(cache.CreateBuffer(base,size),std::overflow_error);
    }
}

TEST_CASE("Download counters measure post filter queue requests and live guest copies", "[storage-cache]") {
    namespace BS=VideoCommon::BackStats;
    BS::shared.buffer_download_queued_bytes=0;
    BS::shared.buffer_download_copied_bytes=0;
    BufferCache<int> cache;
    cache.QueueDownload(0x1000,100); // no CPU reads: no queue
    REQUIRE(BS::shared.buffer_download_queued_bytes==0);
    cache.cpu_read_ranges.Add(0x1010,16);
    cache.cpu_read_ranges.Add(0x1040,8);
    cache.QueueDownload(0x1000,100);
    REQUIRE(BS::shared.buffer_download_queued_bytes==(BS::Enabled()?24:0));
    cache.QueueDownload(0x1000,100); // queued byte requests count twice; the RangeSet coalesces them
    REQUIRE(BS::shared.buffer_download_queued_bytes==(BS::Enabled()?48:0));
    u64 pending=0;
    cache.uncommitted_gpu_modified_ranges.ForEach([&](DAddr a,DAddr b){pending+=b-a;});
    REQUIRE(pending==24);
    cache.full_download=true;
    cache.QueueDownload(0x2000,80);
    REQUIRE(BS::shared.buffer_download_queued_bytes==(BS::Enabled()?128:0));
    // Publication has shrunk the live range; copy only [0x1004,0x100c) and [0x1014,0x1018).
    cache.async_downloads.Add(0x1004,8);
    cache.async_downloads.Add(0x1014,4);
    cache.async_buffers.emplace_back(Async{});
    for (size_t i=0;i<256;++i) cache.async_buffers.front()->bytes[i]=static_cast<u8>(i^0x5a);
    cache.pending_downloads.push_back({{0x1000,13+7,32}});
    cache.PopAsyncBuffers();
    REQUIRE(BS::shared.buffer_download_copied_bytes==(BS::Enabled()?12:0));
    REQUIRE(cache.device_memory.writes.size()==2);
    REQUIRE(cache.device_memory.writes[0].first==0x1004);
    REQUIRE(cache.device_memory.writes[0].second==std::vector<u8>{u8(11^0x5a),u8(12^0x5a),u8(13^0x5a),u8(14^0x5a),u8(15^0x5a),u8(16^0x5a),u8(17^0x5a),u8(18^0x5a)});
    REQUIRE(cache.device_memory.writes[1].second.size()==4);
    cache.PopAsyncBuffers(); // empty: no copies counted again
    cache.async_buffers.push_back(std::nullopt);
    cache.PopAsyncBuffers(); // no buffer: no copies either
    REQUIRE(BS::shared.buffer_download_copied_bytes==(BS::Enabled()?12:0));
}

TEST_CASE("Native dispatch denominator counts recorded native Vulkan and GL commands only", "[storage-cache]") {
    namespace BS=VideoCommon::BackStats;
    using E=VideoCommon::WorkOutcomes::Event;
    BS::shared.native_dispatches=0;
    Engine engine;
    for (E event : {E::DispatchNoPipeline,E::DispatchConfigure,E::DispatchGridLimit,E::DispatchException})
        VkOutcome(event,engine);
    REQUIRE(BS::shared.native_dispatches==0);
    VkOutcome(E::DispatchRecorded,engine); // same callback on direct and indirect Vulkan paths
    VkOutcome(E::DispatchRecorded,engine);
    REQUIRE(BS::shared.native_dispatches==(BS::Enabled()?2:0));
    engine.native=false;
    VkOutcome(E::DispatchRecorded,engine);
    GlRecorded(false,engine);
    GlRecorded(true,engine);
    REQUIRE(BS::shared.native_dispatches==(BS::Enabled()?2:0));
    engine.native=true;
    GlRecorded(false,engine);
    GlRecorded(true,engine);
    REQUIRE(BS::shared.native_dispatches==(BS::Enabled()?4:0));
    if (!BS::Enabled()) REQUIRE(engine.checks==0); // off: gate only, no native-mode query
}

TEST_CASE("A native binding keeps its reach and carries the windows it marks and synchronizes", "[storage-cache]") {
    // Inventory 7.9.19: the real NativeStorageBinding. The size bound is the whole reach; the mark and the per-use
    // synchronization are windows behind the pointer, on by default.
    namespace BS=VideoCommon::BackStats;
    constexpr u64 MiB=u64{1}<<20;
    const u64 on=BS::Enabled()?1:0;
    const DAddr aligned=0x100000000ULL;
    BufferCache<int> cache;
    for (const bool written : {false,true}) {
        const auto binding=cache.NativeStorageBinding(aligned,0,written,u64{34}<<20);
        REQUIRE(binding.size==34*MiB);
        REQUIRE(binding.mark_size==8*MiB);
        REQUIRE(binding.sync_size==8*MiB);
    }
    // An unaligned pointer: the prefix is inside both windows.
    {
        const auto binding=cache.NativeStorageBinding(aligned+48,0,true,u64{34}<<20);
        const u64 prefix=binding.size-34*MiB;
        REQUIRE(prefix>0);
        REQUIRE(binding.mark_size==prefix+8*MiB);
        REQUIRE(binding.sync_size==prefix+8*MiB);
    }
    // A reach under the window: the windows are the whole binding.
    {
        const auto binding=cache.NativeStorageBinding(aligned,0,true,u64{1}<<20);
        REQUIRE(binding.size==1*MiB);
        REQUIRE(binding.mark_size==1*MiB);
        REQUIRE(binding.sync_size==1*MiB);
    }
    // Only a written binding counts marked bytes, and it counts the window, not the reach.
    BS::shared.native_ssbo_marked_bytes=0;
    (void)cache.NativeStorageBinding(aligned,0,false,u64{34}<<20);
    REQUIRE(BS::shared.native_ssbo_marked_bytes==0);
    (void)cache.NativeStorageBinding(aligned,0,true,u64{34}<<20);
    REQUIRE(BS::shared.native_ssbo_marked_bytes==on*8*MiB);
    // The keys set each window on its own; zero is the whole bound size, as 7.9.2.
    cache.native_storage_caps=VideoCommon::ReadNativeStorageCaps("0","16");
    {
        const auto binding=cache.NativeStorageBinding(aligned,0,true,u64{34}<<20);
        REQUIRE(binding.size==34*MiB);
        REQUIRE(binding.mark_size==34*MiB);
        REQUIRE(binding.sync_size==16*MiB);
    }
}

TEST_CASE("Native bindings count their side and are bound whole without a ceiling", "[storage-cache]") {
    // Inventory 7.9.2: the real NativeStorageBinding; since M5 there is no ceiling key, so a binding is never cut.
    namespace BS=VideoCommon::BackStats;
    constexpr u64 MiB=u64{1}<<20;
    const DAddr pointer=0x100000000ULL;
    const auto reset=[] {
        for (auto* counter : {&BS::shared.native_ssbo_read_bindings,&BS::shared.native_ssbo_written_bindings,
                              &BS::shared.native_ssbo_bindings,&BS::shared.native_ssbo_read_bytes,
                              &BS::shared.native_ssbo_written_bytes}) *counter=0;
    };
    const u64 on=BS::Enabled()?1:0;
    reset();
    BufferCache<int> cache;
    REQUIRE(cache.NativeStorageBinding(pointer,0,false,270*MiB).size==270*MiB);
    REQUIRE(BS::shared.native_ssbo_read_bindings==on);
    REQUIRE(BS::shared.native_ssbo_written_bindings==0);
    REQUIRE(cache.NativeStorageBinding(pointer,0,true,270*MiB).size==270*MiB);
    REQUIRE(BS::shared.native_ssbo_read_bindings==on);
    REQUIRE(BS::shared.native_ssbo_written_bindings==on);
    REQUIRE(BS::shared.native_ssbo_bindings==2*on);
    REQUIRE(BS::shared.native_ssbo_read_bytes==on*270*MiB);
    REQUIRE(BS::shared.native_ssbo_written_bytes==on*270*MiB);
    reset();
}

TEST_CASE("Storage report takes all byte stages and native dispatches in one window", "[storage-cache]") {
    namespace BS=VideoCommon::BackStats;
    BS::shared.native_ssbo_bindings=8;
    BS::shared.native_ssbo_written_bytes=16*1024*1024;
    BS::shared.native_ssbo_read_bytes=8*1024*1024;
    BS::shared.buffer_download_queued_bytes=4*1024*1024;
    BS::shared.buffer_download_copied_bytes=2*1024*1024;
    BS::shared.native_dispatches=32;
    BS::shared.native_ssbo_written_bindings=12;
    BS::shared.native_ssbo_read_bindings=20;
    ReportStorage(4);
    REQUIRE(report.find("(3/s written, 5/s read)")!=std::string::npos);
    REQUIRE(report.find("bound range written 4.00 MiB/s")!=std::string::npos);
    REQUIRE(report.find("bound range read 2.00 MiB/s")!=std::string::npos);
    REQUIRE(report.find("native dispatches recorded 8/s")!=std::string::npos);
    REQUIRE(report.find("before coalescing) 1.00 MiB/s")!=std::string::npos);
    REQUIRE(report.find("PopAsyncBuffers) 0.50 MiB/s")!=std::string::npos);
    ReportStorage(4);
    REQUIRE(report.find("(0/s written, 0/s read)")!=std::string::npos);
    REQUIRE(report.find("native dispatches recorded 0/s")!=std::string::npos);
    REQUIRE(report.find("before coalescing) 0.00 MiB/s")!=std::string::npos);
    REQUIRE(report.find("PopAsyncBuffers) 0.00 MiB/s")!=std::string::npos);
}

TEST_CASE("Storage binding synchronizes its window now and the rest once per frame per buffer", "[storage-cache]") {
    // Inventory 7.9.25 (7.9-B4): the real SynchronizeStorageBinding over a recording SynchronizeBuffer. The decision is
    // PlanNativeStorageUse; this checks the ranges the method asks for and the far-sync counter.
    namespace BS=VideoCommon::BackStats;
    constexpr u32 MiB=1U<<20;
    const u64 on=BS::Enabled()?1:0;
    BS::shared.native_ssbo_far_syncs=0;
    BS::shared.native_ssbo_skipped_syncs=0;
    BS::shared.native_ssbo_skipped_bytes=0;
    BufferCache<int> cache;
    const DAddr base=0x100000000ULL;
    const BufferId id=cache.slot_buffers.insert(cache.runtime,base,u64{64}<<20,false);
    Buffer& buffer=cache.slot_buffers[id];
    const auto binding=[&](DAddr addr,u32 size,u32 sync) {
        Binding b; b.device_addr=addr; b.size=size; b.buffer_id=id; b.sync_size=sync; return b;
    };
    using Range=std::pair<DAddr,u32>;
    // First use in a frame: the window, then the rest.
    cache.frame_tick=3;
    auto use=cache.SynchronizeAndMarkStorageBinding(buffer,binding(base,16*MiB,8*MiB),false,false);
    REQUIRE(cache.synchronized==std::vector<Range>{{base,8*MiB},{base+8*MiB,8*MiB}});
    REQUIRE(use.used==16*MiB);
    REQUIRE(BS::shared.native_ssbo_far_syncs==on);
    REQUIRE(BS::shared.native_ssbo_skipped_syncs==0);
    REQUIRE(BS::shared.native_ssbo_skipped_bytes==0);
    // Same frame: only the window; the rest is not asked for again and the counter does not move. The skip is counted
    // (M6): once, with the bytes of the part that was not synchronized.
    cache.synchronized.clear();
    cache.SynchronizeAndMarkStorageBinding(buffer,binding(base,16*MiB,8*MiB),false,false);
    REQUIRE(cache.synchronized==std::vector<Range>{{base,8*MiB}});
    REQUIRE(BS::shared.native_ssbo_far_syncs==on);
    REQUIRE(BS::shared.native_ssbo_skipped_syncs==on);
    REQUIRE(BS::shared.native_ssbo_skipped_bytes==on*8*MiB);
    // Next frame: the rest again.
    cache.synchronized.clear();
    cache.frame_tick=4;
    cache.SynchronizeAndMarkStorageBinding(buffer,binding(base,16*MiB,8*MiB),false,false);
    REQUIRE(cache.synchronized==std::vector<Range>{{base,8*MiB},{base+8*MiB,8*MiB}});
    REQUIRE(BS::shared.native_ssbo_far_syncs==2*on);
    REQUIRE(BS::shared.native_ssbo_skipped_syncs==on);
    REQUIRE(BS::shared.native_ssbo_skipped_bytes==on*8*MiB);
    // A second binding of the same buffer with a crossing rest pays only for what extends the record: [12, 20) MiB.
    cache.synchronized.clear();
    cache.SynchronizeAndMarkStorageBinding(buffer,binding(base+4*MiB,16*MiB,8*MiB),false,false);
    REQUIRE(cache.synchronized==std::vector<Range>{{base+4*MiB,8*MiB},{base+12*MiB,8*MiB}});
    // A binding in another buffer has its own record and synchronizes in the same frame.
    const BufferId other_id=cache.slot_buffers.insert(cache.runtime,base+(u64{1}<<30),u64{64}<<20,false);
    Buffer& other=cache.slot_buffers[other_id];
    cache.synchronized.clear();
    auto other_binding=binding(base+(u64{1}<<30),16*MiB,8*MiB);
    other_binding.buffer_id=other_id;
    cache.SynchronizeAndMarkStorageBinding(other,other_binding,false,false);
    REQUIRE(cache.synchronized.size()==2);
    // A window that is not half the binding: the skipped bytes are `size - sync_now` (12 MiB), not the window (4 MiB).
    cache.frame_tick=5;
    const u64 skipped_before=BS::shared.native_ssbo_skipped_bytes;
    cache.SynchronizeAndMarkStorageBinding(other,binding(base+(u64{1}<<30),16*MiB,4*MiB),false,false);
    cache.SynchronizeAndMarkStorageBinding(other,binding(base+(u64{1}<<30),16*MiB,4*MiB),false,false);
    REQUIRE(BS::shared.native_ssbo_skipped_bytes==skipped_before+on*12*MiB);
    // No window: the whole size now, no rest, no claim.
    cache.synchronized.clear();
    BS::shared.native_ssbo_far_syncs=0;
    BS::shared.native_ssbo_skipped_syncs=0;
    BS::shared.native_ssbo_skipped_bytes=0;
    use=cache.SynchronizeAndMarkStorageBinding(other,binding(base+(u64{1}<<30),16*MiB,0),false,false);
    REQUIRE(cache.synchronized==std::vector<Range>{{base+(u64{1}<<30),16*MiB}});
    REQUIRE(use.sync_rest_size==0);
    REQUIRE(BS::shared.native_ssbo_far_syncs==0);
    REQUIRE(BS::shared.native_ssbo_skipped_syncs==0);
    REQUIRE(BS::shared.native_ssbo_skipped_bytes==0);
    // A window that covers the whole binding has no rest: nothing skipped either.
    cache.SynchronizeAndMarkStorageBinding(other,binding(base+(u64{1}<<30),16*MiB,32*MiB),false,false);
    REQUIRE(BS::shared.native_ssbo_skipped_syncs==0);
    REQUIRE(BS::shared.native_ssbo_skipped_bytes==0);
}

TEST_CASE("Storage windows report carries the skipped synchronizations and the guard text", "[storage-cache]") {
    namespace BS=VideoCommon::BackStats;
    BS::shared.native_ssbo_marked_bytes=8*1024*1024;
    BS::shared.native_ssbo_far_syncs=12;
    BS::shared.native_ssbo_skipped_syncs=20;
    BS::shared.native_ssbo_skipped_bytes=16*1024*1024;
    BS::shared.native_ssbo_multi_range=0;
    // Inventory 7.9.26: what decided the mark of the written compute bindings.
    BS::shared.native_ssbo_extent_marks=28;
    BS::shared.native_ssbo_extent_marked_bytes=6*1024*1024;
    BS::shared.native_ssbo_extent_unproven=36;
    BS::shared.native_ssbo_extent_unresolved=44;
    BS::shared.native_ssbo_mark_syncs=52;
    BS::shared.native_ssbo_mark_sync_bytes=40*1024*1024;
    ReportWindows(4);
    REQUIRE(report.find("past the window (docs/gpu-produced-data-plan.md 15.25 item 2) 13/s, 10.00 MiB/s")!=std::string::npos);
    REQUIRE(BS::shared.native_ssbo_mark_syncs==0);
    REQUIRE(report.find("proven write extent 7/s, 1.50 MiB/s")!=std::string::npos);
    REQUIRE(report.find("no proven extent 9/s")!=std::string::npos);
    REQUIRE(report.find("does not resolve 11/s")!=std::string::npos);
    REQUIRE(BS::shared.native_ssbo_extent_marks==0);
    REQUIRE(BS::shared.native_ssbo_extent_marked_bytes==0);
    REQUIRE(BS::shared.native_ssbo_extent_unproven==0);
    REQUIRE(BS::shared.native_ssbo_extent_unresolved==0);
    REQUIRE(report.find("mark 2.00 MiB/s")!=std::string::npos);
    REQUIRE(report.find("window 3/s")!=std::string::npos);
    REQUIRE(report.find("use 5/s, 4.00 MiB/s")!=std::string::npos);
    REQUIRE(report.find("expected 0")!=std::string::npos);
    REQUIRE(report.find("'written' of the line above")!=std::string::npos);
    REQUIRE(BS::shared.native_ssbo_skipped_syncs==0);
    REQUIRE(BS::shared.native_ssbo_skipped_bytes==0);
}

TEST_CASE("Storage binding records its use and its write mark after the synchronization", "[storage-cache]") {
    // Inventory 7.9.28 (7.9-B4): MarkUsage and MarkWrittenBuffer are part of the real method that both BindHost*StorageBuffers
    // call; the fakes only record. What this cannot see: that each BindHost* calls it with the right needs_sync literal.
    constexpr u32 MiB=1U<<20;
    BufferCache<int> cache;
    const DAddr base=0x100000000ULL;
    const BufferId id=cache.slot_buffers.insert(cache.runtime,base,u64{64}<<20,false);
    Buffer& buffer=cache.slot_buffers[id];
    const auto binding=[&](DAddr addr,u32 size,u32 mark) {
        Binding b; b.device_addr=addr; b.size=size; b.buffer_id=id; b.mark_size=mark; b.sync_size=8*MiB; return b;
    };
    const auto reset=[&] { buffer.usages.clear(); cache.written.clear(); cache.reached.clear(); cache.synchronized.clear(); call_order.clear(); ++cache.frame_tick; };
    // A new frame per sub-case, so that each one asks for its far synchronization again.
    // Written, mark smaller than the bound size: the mark is the window, the use is all the binding binds.
    reset();
    cache.SynchronizeAndMarkStorageBinding(buffer,binding(base+4*MiB,16*MiB,2*MiB),true,false);
    REQUIRE(buffer.usages==std::vector<std::pair<u64,u64>>{{4*MiB,16*MiB}});
    REQUIRE(cache.written.size()==1);
    REQUIRE(cache.written[0].id.index==id.index);
    REQUIRE(cache.written[0].addr==base+4*MiB);
    REQUIRE(cache.written[0].size==2*MiB);
    REQUIRE_FALSE(cache.written[0].needs_sync);
    // docs/gpu-produced-data-plan.md 15.25 item 3: the whole reach goes to the observer set, after the mark.
    REQUIRE(cache.reached==std::vector<std::pair<DAddr,u64>>{{base+4*MiB,16*MiB}});
    REQUIRE(call_order==std::vector<char>{'S','S','U','M','R'});
    // Not written: the use is recorded and nothing is marked.
    reset();
    cache.SynchronizeAndMarkStorageBinding(buffer,binding(base,16*MiB,2*MiB),false,true);
    REQUIRE(buffer.usages==std::vector<std::pair<u64,u64>>{{0,16*MiB}});
    REQUIRE(cache.written.empty());
    REQUIRE(cache.reached.empty());
    REQUIRE(call_order==std::vector<char>{'S','S','U'});
    // needs_sync is handed over as given (compute passes true).
    reset();
    cache.SynchronizeAndMarkStorageBinding(buffer,binding(base,16*MiB,2*MiB),true,true);
    REQUIRE(cache.written.size()==1);
    REQUIRE(cache.written[0].needs_sync);
    // No mark window: the whole size is marked.
    reset();
    cache.SynchronizeAndMarkStorageBinding(buffer,binding(base,16*MiB,0),true,false);
    REQUIRE(cache.written.size()==1);
    REQUIRE(cache.written[0].size==16*MiB);
}

TEST_CASE("A written storage binding synchronizes its mark before marking it", "[storage-cache]") {
    // docs/gpu-produced-data-plan.md 15.25 item 2 (CL-B6) through the real SynchronizeAndMarkStorageBinding: a mark past
    // the synchronization window is synchronized on every use, before the mark, in every frame.
    constexpr u32 MiB=1U<<20;
    BufferCache<int> cache;
    const DAddr base=0x100000000ULL;
    const BufferId id=cache.slot_buffers.insert(cache.runtime,base,u64{64}<<20,false);
    Buffer& buffer=cache.slot_buffers[id];
    const auto binding=[&](u32 size,u32 mark,u32 sync) {
        Binding b; b.device_addr=base; b.size=size; b.buffer_id=id; b.mark_size=mark; b.sync_size=sync; return b;
    };
    using Range=std::pair<DAddr,u32>;
    const auto reset=[&] { cache.written.clear(); cache.synchronized.clear(); call_order.clear(); };
    // Mark 16 MiB (the key at 0, or a proven extent), synchronization 8 MiB: the first use syncs the 16 MiB now.
    namespace BS=VideoCommon::BackStats;
    const u64 on=BS::Enabled()?1:0;
    BS::shared.native_ssbo_mark_syncs=0;
    BS::shared.native_ssbo_mark_sync_bytes=0;
    cache.frame_tick=7;
    reset();
    cache.SynchronizeAndMarkStorageBinding(buffer,binding(16*MiB,0,8*MiB),true,false);
    REQUIRE(BS::shared.native_ssbo_mark_syncs==on);
    REQUIRE(BS::shared.native_ssbo_mark_sync_bytes==on*8*MiB);
    REQUIRE(cache.synchronized==std::vector<Range>{{base,16*MiB}});
    REQUIRE(cache.written.size()==1);
    REQUIRE(cache.written[0].size==16*MiB);
    REQUIRE(call_order==std::vector<char>{'S','U','M','R'});
    // Same frame (15.24: FarSyncRecord already covered it): still the whole mark, before the mark.
    reset();
    cache.SynchronizeAndMarkStorageBinding(buffer,binding(16*MiB,0,8*MiB),true,false);
    REQUIRE(cache.synchronized==std::vector<Range>{{base,16*MiB}});
    REQUIRE(call_order==std::vector<char>{'S','U','M','R'});
    // A mark of 12 MiB: 12 now, the 4 past the mark only as the far rest.
    cache.frame_tick=8;
    reset();
    cache.SynchronizeAndMarkStorageBinding(buffer,binding(16*MiB,12*MiB,8*MiB),true,false);
    REQUIRE(cache.synchronized==std::vector<Range>{{base,12*MiB},{base+12*MiB,4*MiB}});
    reset();
    cache.SynchronizeAndMarkStorageBinding(buffer,binding(16*MiB,12*MiB,8*MiB),true,false);
    REQUIRE(cache.synchronized==std::vector<Range>{{base,12*MiB}});
    REQUIRE(cache.written[0].size==12*MiB);
    // Not written: the synchronization window, as before.
    cache.frame_tick=9;
    reset();
    cache.SynchronizeAndMarkStorageBinding(buffer,binding(16*MiB,0,8*MiB),false,false);
    reset();
    cache.SynchronizeAndMarkStorageBinding(buffer,binding(16*MiB,0,8*MiB),false,false);
    REQUIRE(cache.synchronized==std::vector<Range>{{base,8*MiB}});
    REQUIRE(cache.written.empty());
    // Read uses add nothing to the counter; the two written uses of 16 and the two of 12 MiB do (8 + 8 + 4 + 4 MiB).
    REQUIRE(BS::shared.native_ssbo_mark_syncs==on*4);
    REQUIRE(BS::shared.native_ssbo_mark_sync_bytes==on*24*MiB);
}

TEST_CASE("A compute storage binding marks what its dispatch resolves from the proven write extent", "[storage-cache]") {
    // Inventory 7.9.26 (7.9-B5): the real ComputeStorageBufferBinding -> StorageBufferBinding -> NativeStorageBinding. The
    // engine and the guest memory are data; the block, the grid, the indirect mode and the decision of the mark are the
    // production code, up to the mark_size of the Binding.
    namespace BS=VideoCommon::BackStats;
    using Shader::StorageWriteExtent;
    constexpr u64 MiB=u64{1}<<20;
    const u64 on=BS::Enabled()?1:0;
    const GPUVAddr descriptor=0x7000;
    const GPUVAddr pointer=0x100000000ULL+48;   // the runtime aligns to 256: a prefix of 48 bytes
    const u64 prefix=48;
    BufferCache<int> cache;
    cache.gpu.words[descriptor]=pointer;
    auto& qmd=cache.engine.launch_description;
    const auto reset=[] {
        BS::shared.native_ssbo_extent_marks=0; BS::shared.native_ssbo_extent_marked_bytes=0;
        BS::shared.native_ssbo_extent_unproven=0; BS::shared.native_ssbo_extent_unresolved=0;
    };
    const auto counters=[] {
        return std::array<u64,4>{BS::shared.native_ssbo_extent_marks.load(),BS::shared.native_ssbo_extent_marked_bytes.load(),
                                 BS::shared.native_ssbo_extent_unproven.load(),BS::shared.native_ssbo_extent_unresolved.load()};
    };
    reset();
    // Six different strides and six different dimensions: each one reaches its own term.
    const StorageWriteExtent extent{true,4,{1,10,100},{1000,10000,100000}};
    // The same program and pointer in two dispatches: the mark follows the block and the grid of each.
    qmd={2,3,4,5,6,7};
    auto binding=cache.ComputeStorageBufferBinding(descriptor,0,true,extent);
    REQUIRE(binding.size==prefix+34*MiB);
    REQUIRE(binding.sync_size==prefix+8*MiB);
    REQUIRE(binding.mark_size==prefix+4+1*1+10*2+100*3+1000*4+10000*5+100000*6);
    REQUIRE(counters()==std::array<u64,4>{on,on*binding.mark_size,0,0});
    qmd={4,2,3,3,7,2};
    binding=cache.ComputeStorageBufferBinding(descriptor,0,true,extent);
    REQUIRE(binding.size==prefix+34*MiB);
    REQUIRE(binding.mark_size==prefix+4+1*3+10*1+100*2+1000*2+10000*6+100000*1);
    // Indirect with a group stride: the grid is not known here, so the window, counted as not resolved.
    reset();
    cache.engine.indirect=0x5000;
    binding=cache.ComputeStorageBufferBinding(descriptor,0,true,extent);
    REQUIRE(binding.mark_size==prefix+8*MiB);
    REQUIRE(counters()==std::array<u64,4>{0,0,0,on});
    // Indirect without a group stride: the local proof holds, and the grid fields are not read (zero there would be
    // unknown).
    reset();
    qmd={2,3,4,0,0,0};
    binding=cache.ComputeStorageBufferBinding(descriptor,0,true,StorageWriteExtent{true,4,{1,10,100},{}});
    REQUIRE(binding.mark_size==prefix+4+1+20+300);
    REQUIRE(counters()==std::array<u64,4>{on,on*binding.mark_size,0,0});
    // Direct, a zero grid: nothing resolves.
    reset();
    cache.engine.indirect.reset();
    binding=cache.ComputeStorageBufferBinding(descriptor,0,true,StorageWriteExtent{true,4,{1,10,100},{}});
    REQUIRE(binding.mark_size==prefix+8*MiB);
    REQUIRE(counters()==std::array<u64,4>{0,0,0,on});
    // Direct with a reach past the window: 1920 x 1080 x 8 bytes, the shape of the Ocarina video program. The mark is
    // the reach, more than the 8 MiB window; what is synchronized on each use does not change.
    reset();
    qmd={1920,1,1,1,1080,1};
    const StorageWriteExtent image{true,8,{8,0,0},{0,1920*8,0}};
    binding=cache.ComputeStorageBufferBinding(descriptor,0,true,image);
    REQUIRE(binding.mark_size==prefix+1920*1080*8);
    REQUIRE(binding.mark_size>prefix+8*MiB);
    REQUIRE(binding.sync_size==prefix+8*MiB);
    REQUIRE(binding.size==prefix+34*MiB);
    REQUIRE(counters()==std::array<u64,4>{on,on*binding.mark_size,0,0});
    // A reach past what is bound marks what is bound.
    cache.gpu.mapped_size=4*MiB;
    binding=cache.ComputeStorageBufferBinding(descriptor,0,true,image);
    REQUIRE(binding.size==prefix+4*MiB);
    REQUIRE(binding.mark_size==prefix+4*MiB);
    cache.gpu.mapped_size=34*MiB;
    // No proven extent: the window, counted as unproven.
    reset();
    binding=cache.ComputeStorageBufferBinding(descriptor,0,true,StorageWriteExtent{});
    REQUIRE(binding.mark_size==prefix+8*MiB);
    REQUIRE(counters()==std::array<u64,4>{0,0,on,0});
    // A binding that is not written has no write reach, whatever the extent says, and counts nothing.
    reset();
    binding=cache.ComputeStorageBufferBinding(descriptor,0,false,image);
    REQUIRE(binding.mark_size==prefix+8*MiB);
    REQUIRE(counters()==std::array<u64,4>{0,0,0,0});
    // An NVN dispatch keeps its descriptor length and has no window and no mark of its own.
    cache.engine.native=false;
    cache.gpu.words[descriptor+8]=0x3000;
    binding=cache.ComputeStorageBufferBinding(descriptor,0,true,extent);
    REQUIRE(binding.size==prefix+0x3000);
    REQUIRE(binding.mark_size==0);
    REQUIRE(binding.sync_size==0);
    REQUIRE(counters()==std::array<u64,4>{0,0,0,0});
    // A null pointer binds nothing.
    cache.gpu.words[descriptor]=0;
    REQUIRE(cache.ComputeStorageBufferBinding(descriptor,0,true,extent).size==0);
}

TEST_CASE("A change scope moves the map generation on entry and on exit, also on an early return", "[storage-cache]") {
    // Inventory 7.9.37 (P1): video_core/map_generation.h.
    VideoCommon::MapGeneration generation;
    const u64 start=generation.Read();
    {
        const auto change=generation.Change();
        REQUIRE(generation.Read()==start+1);
    }
    REQUIRE(generation.Read()==start+2);
    const auto early=[&](bool leave) {
        const auto change=generation.Change();
        if (leave) return 1;
        return 2;
    };
    REQUIRE(early(true)==1);
    REQUIRE(generation.Read()==start+4);
    REQUIRE_THROWS_AS([&] { const auto change=generation.Change(); throw std::runtime_error("x"); }(),std::runtime_error);
    REQUIRE(generation.Read()==start+6);
    // A reader that follows the protocol: a value read during a change never matches once the change is over.
    u64 seen{};
    {
        const auto change=generation.Change();
        seen=generation.Read();
    }
    REQUIRE(seen!=generation.Read());
}

TEST_CASE("Map, MapSparse and Unmap change the page table inside one change scope, under the command lock", "[storage-cache]") {
    // Inventory 7.9.37 (P1): the real bodies over a recording page table. Each table operation sees the entry bump and
    // not yet the exit bump; once the writer returns, the generation is past both.
    using Type=FakeMemoryManager::EntryType;
    for (const bool with_mutex : {false,true}) {
        INFO("command map mutex " << with_mutex);
        FakeMemoryManager mm;
        if (with_mutex) mm.command_map_mutex=std::make_unique<std::shared_mutex>();
        u64 before=mm.mapping_generation.Read();
        for (const bool big : {false,true}) {
            mm.ops.clear();
            REQUIRE(mm.Map(0x10000,0x20000,0x1000,PTEKind::PITCH,big)==0x10000);
            REQUIRE(mm.ops.size()==1);
            REQUIRE(mm.ops[0].big==big);
            REQUIRE(mm.ops[0].type==Type::Mapped);
            REQUIRE(mm.ops[0].generation==before+1);
            REQUIRE(mm.ops[0].locked==with_mutex);
            REQUIRE(mm.mapping_generation.Read()==before+2);
            before+=2;
            mm.ops.clear();
            REQUIRE(mm.MapSparse(0x10000,0x1000,big)==0x10000);
            REQUIRE(mm.ops.size()==1);
            REQUIRE(mm.ops[0].type==Type::Reserved);
            REQUIRE(mm.ops[0].generation==before+1);
            REQUIRE(mm.ops[0].locked==with_mutex);
            REQUIRE(mm.mapping_generation.Read()==before+2);
            before+=2;
        }
        mm.ops.clear();
        mm.Unmap(0x10000,0x1000);
        REQUIRE(mm.ops.size()==3); // the rasterizer unmap, then the big and the small table
        for (const auto& op : mm.ops) {
            REQUIRE(op.generation==before+1);
            REQUIRE(op.locked==with_mutex);
        }
        REQUIRE(mm.mapping_generation.Read()==before+2);
        before+=2;
        // An empty unmap changes nothing and does not move the generation.
        mm.ops.clear();
        mm.Unmap(0x10000,0);
        REQUIRE(mm.ops.empty());
        REQUIRE(mm.mapping_generation.Read()==before);
    }
}

TEST_CASE("Map, MapSparse and Unmap drop the contiguous runs they touch, inside their change", "[storage-cache]") {
    // docs/speed-round.md V8.3: the real bodies and the real ContiguousChange over the real memo. Each table operation
    // sees the change in progress and the touching run already dropped; once the writer returns the change is over, a
    // run far away is still there and a run kept across it is refused.
    using Store=VideoCommon::ContiguousRunCache<128>::StoreResult;
    namespace BS=VideoCommon::BackStats;
    const auto run=[](GPUVAddr gpu_addr) {
        return VideoCommon::ContiguousRun{.gpu_addr=gpu_addr,.device_addr=0x80000000+gpu_addr,.size=0x2000,.complete=true};
    };
    const auto keep=[](FakeMemoryManager& mm,const VideoCommon::ContiguousRun& r) {
        const auto found=mm.contiguous_runs.Find(r.gpu_addr,1);
        REQUIRE_FALSE(found.hit);
        REQUIRE(mm.contiguous_runs.Store(found.ticket,r)==Store::Kept);
    };
    for (const bool with_mutex : {false,true}) {
        INFO("command map mutex " << with_mutex);
        FakeMemoryManager mm;
        if (with_mutex) mm.command_map_mutex=std::make_unique<std::shared_mutex>();
        const auto writers=std::array<std::function<void()>,3>{
            [&] { REQUIRE(mm.Map(0x10000,0x20000,0x1000,PTEKind::PITCH,true)==0x10000); },
            [&] { REQUIRE(mm.MapSparse(0x10000,0x1000,false)==0x10000); },
            [&] { mm.Unmap(0x10000,0x1000); }};
        for (size_t writer=0; writer<writers.size(); ++writer) {
            INFO("writer " << writer);
            mm.ops.clear();
            // A run in the same big page as the change (no byte in common) and one far away.
            keep(mm,run(0x18000));
            keep(mm,run(0x400000));
            const u64 changes=BS::shared.contiguous_mapping_changes.load();
            const u64 dropped=BS::shared.contiguous_runs_dropped.load();
            const auto pending=mm.contiguous_runs.Find(0x800000,1); // a walk across the change
            writers[writer]();
            REQUIRE_FALSE(mm.ops.empty());
            for (const auto& op : mm.ops) {
                REQUIRE(op.contiguous_change);
                REQUIRE(op.contiguous_runs_left==1);
            }
            REQUIRE_FALSE(mm.contiguous_runs.ChangeInProgress());
            REQUIRE_FALSE(mm.contiguous_runs.Find(0x18000,1).hit);
            REQUIRE(mm.contiguous_runs.Find(0x400000,1).hit);
            REQUIRE(mm.contiguous_runs.Store(pending.ticket,run(0x800000))==Store::NotKeptChange);
            if (BS::Enabled()) {
                REQUIRE(BS::shared.contiguous_mapping_changes.load()==changes+1);
                REQUIRE(BS::shared.contiguous_runs_dropped.load()==dropped+1);
            } else {
                REQUIRE(BS::shared.contiguous_mapping_changes.load()==changes);
                REQUIRE(BS::shared.contiguous_runs_dropped.load()==dropped);
            }
            // Leave only the far run for the next writer (drop it too).
            mm.contiguous_runs.BeginChange(0x400000,0x1000,mm.big_page_size);
            mm.contiguous_runs.EndChange(0x400000,0x1000,mm.big_page_size);
            REQUIRE(mm.contiguous_runs.ValidRuns()==0);
        }
        // An empty unmap opens no change.
        keep(mm,run(0x10000));
        mm.Unmap(0x10000,0);
        REQUIRE(mm.contiguous_runs.Find(0x10000,1).hit);
    }
}

TEST_CASE("DeviceContiguousSize walks once, then serves the run until a change touches it", "[storage-cache]") {
    // docs/speed-round.md V8.3: the real DeviceContiguousSize and the real writers over the real memo; the walk is a
    // stand-in that says what the table holds (here: 64 KiB contiguous from the address, then a discontinuity).
    namespace BS=VideoCommon::BackStats;
    FakeMemoryManager mm;
    std::function<void()> during_walk;
    mm.walk=[&](GPUVAddr gpu_addr, std::size_t limit) {
        if (during_walk) during_walk();
        const u64 size=(std::min<u64>)(0x10000,limit);
        return VideoCommon::ContiguousRun{.gpu_addr=gpu_addr,.device_addr=0x80000000+gpu_addr,.size=size,
                                          .complete=size<limit};
    };
    const GPUVAddr A=0x100000;
    REQUIRE(mm.DeviceContiguousSize(A,0x4000)==0x4000); // walks to twice the request
    REQUIRE(mm.walks==1);
    REQUIRE(mm.DeviceContiguousSize(A+0x2000,0x6000)==0x6000);
    REQUIRE(mm.walks==1);
    // A change far away does not cost a walk (before V8.3 it dropped every run).
    mm.Map(0x900000,0x20000,0x1000,PTEKind::PITCH,false);
    REQUIRE(mm.DeviceContiguousSize(A,0x4000)==0x4000);
    REQUIRE(mm.walks==1);
    // A change that touches the run (in its big page) does.
    mm.Unmap(A+0x9000,0x1000);
    REQUIRE(mm.DeviceContiguousSize(A,0x4000)==0x4000);
    REQUIRE(mm.walks==2);
    // A walk across a change is returned but not kept: the next call walks again.
    const u64 not_kept=BS::shared.contiguous_walks_not_kept.load();
    during_walk=[&] { mm.Map(0x900000,0x20000,0x1000,PTEKind::PITCH,false); };
    REQUIRE(mm.DeviceContiguousSize(0x300000,0x1000)==0x1000);
    during_walk=nullptr;
    REQUIRE(mm.walks==3);
    REQUIRE(mm.DeviceContiguousSize(0x300000,0x1000)==0x1000);
    REQUIRE(mm.walks==4);
    REQUIRE(mm.DeviceContiguousSize(0x300000,0x1000)==0x1000);
    REQUIRE(mm.walks==4);
    REQUIRE(BS::shared.contiguous_walks_not_kept.load()==not_kept+(BS::Enabled() ? 1 : 0));
    // A full table evicts a valid run, counted.
    const u64 evicted=BS::shared.contiguous_valid_evicted.load();
    for (u64 i=0; i<128; ++i) {
        (void)mm.DeviceContiguousSize(0x10000000+i*0x100000,0x1000);
    }
    REQUIRE(BS::shared.contiguous_valid_evicted.load()==evicted+(BS::Enabled() ? 2 : 0));
}

namespace {
// Inventory 7.9.37 (P2): every counter the native storage binding moves, the process totals as differences.
struct StorageCounters {
    std::array<u64,10> stats{};
    u64 clipped{};
    std::array<u64,static_cast<size_t>(VideoCommon::NativeStorageNull::Count)> nulls{};
    bool operator==(const StorageCounters&) const = default;
};
StorageCounters ReadStorageCounters() {
    namespace BS=VideoCommon::BackStats;
    StorageCounters c;
    c.stats={BS::shared.native_ssbo_bindings.load(),BS::shared.native_ssbo_written_bindings.load(),
             BS::shared.native_ssbo_read_bindings.load(),BS::shared.native_ssbo_written_bytes.load(),
             BS::shared.native_ssbo_read_bytes.load(),BS::shared.native_ssbo_marked_bytes.load(),
             BS::shared.native_ssbo_extent_marks.load(),BS::shared.native_ssbo_extent_marked_bytes.load(),
             BS::shared.native_ssbo_extent_unproven.load(),BS::shared.native_ssbo_extent_unresolved.load()};
    c.clipped=VideoCommon::native_storage_range_clipped.load();
    for (size_t i=0;i<c.nulls.size();++i) c.nulls[i]=VideoCommon::native_storage_null[i].load();
    return c;
}
StorageCounters Difference(const StorageCounters& after,const StorageCounters& before) {
    StorageCounters c;
    for (size_t i=0;i<c.stats.size();++i) c.stats[i]=after.stats[i]-before.stats[i];
    c.clipped=after.clipped-before.clipped;
    for (size_t i=0;i<c.nulls.size();++i) c.nulls[i]=after.nulls[i]-before.nulls[i];
    return c;
}
VideoCommon::NativeWriteReach Reach(VideoCommon::NativeWriteReach::State state,u64 bytes=0) {
    VideoCommon::NativeWriteReach reach; reach.state=state; reach.bytes=bytes; return reach;
}
// A change of the mapping that follows the writer protocol.
template<class F> void Remap(BufferCache<int>& cache,F&& change) {
    const auto scope=cache.gpu.generation.Change();
    change();
}
}

TEST_CASE("The native storage memo gives the same bindings and the same counters as the computation", "[storage-cache]") {
    // Inventory 7.9.37 (P2, 7.9-D19): the same sequence through the real wiring, memo on and memo off (the test-only
    // switch). Bindings and every counter the binding moves must be equal; with the memo, fewer walks.
    using State=VideoCommon::NativeWriteReach::State;
    constexpr u64 MiB=u64{1}<<20;
    const GPUVAddr A=0x100000000ULL, B=0x200000000ULL+48;
    struct Run { std::vector<Binding> bindings; StorageCounters counters; u64 walks; };
    const auto run=[&](bool memo) {
        BufferCache<int> cache;
        cache.binding_memos_enabled=memo;
        cache.gpu.words[0x7000]=A;
        cache.gpu.words[0x7008]=B;
        cache.gpu.words[0x7010]=A+48;
        Run r;
        const StorageCounters before=ReadStorageCounters();
        const auto bind=[&](GPUVAddr desc,bool written,VideoCommon::NativeWriteReach reach,size_t stage,size_t index) {
            r.bindings.push_back(cache.StorageBufferBinding(desc,0,written,true,reach,stage,index));
        };
        for (int i=0;i<3;++i) bind(0x7000,false,{},0,0);
        for (int i=0;i<2;++i) bind(0x7010,true,Reach(State::Resolved,MiB),0,1);
        bind(0x7010,true,Reach(State::Unproven),0,1);
        bind(0x7010,true,Reach(State::Unproven),0,1);
        bind(0x7010,true,Reach(State::Unresolved),0,1);
        for (int i=0;i<2;++i) bind(0x7008,true,Reach(State::Resolved,64*MiB),NUM_STAGES,4);
        Remap(cache,[&] { cache.gpu.mapped_size=u64{6}<<30; }); // past the host limit: clipped
        for (int i=0;i<2;++i) bind(0x7000,true,{},0,0);
        Remap(cache,[&] { cache.gpu.unmapped=true; });
        for (int i=0;i<2;++i) bind(0x7000,false,{},0,0);
        Remap(cache,[&] { cache.gpu.unmapped=false; cache.gpu.device_offset=0x10000; cache.gpu.mapped_size=34*MiB; });
        for (int i=0;i<2;++i) bind(0x7000,false,{},0,0);
        for (GPUVAddr desc : {0x7000,0x7008,0x7000,0x7008}) bind(desc,false,{},2,7);
        r.counters=Difference(ReadStorageCounters(),before);
        r.walks=cache.gpu.contiguous_calls;
        return r;
    };
    const Run off=run(false);
    const Run on=run(true);
    REQUIRE(on.bindings.size()==off.bindings.size());
    for (size_t i=0;i<on.bindings.size();++i) {
        INFO("binding " << i);
        REQUIRE(on.bindings[i]==off.bindings[i]);
    }
    REQUIRE(on.counters==off.counters);
    REQUIRE(off.bindings[3].mark_size==48+MiB); // the resolved reach reaches the mark through the memoized path
    REQUIRE(off.bindings[5].mark_size==48+8*MiB); // unproven: the window
    REQUIRE(on.counters.clipped==2);
    REQUIRE(on.counters.nulls[static_cast<size_t>(VideoCommon::NativeStorageNull::Unmapped)]==2);
    if (VideoCommon::BackStats::Enabled()) REQUIRE(on.counters.stats[0]==off.bindings.size()-2);
    REQUIRE(off.walks==off.bindings.size());
    REQUIRE(on.walks==off.walks-(VideoCommon::BackStats::VerifyBindingMemos()?0:7));
}

TEST_CASE("The native storage memo misses when any field of its key changes and never keeps a null binding", "[storage-cache]") {
    // Inventory 7.9.37 (P2): channel, address space, generation, pointer, is_written, state and bytes of the reach.
    namespace BS=VideoCommon::BackStats;
    using State=VideoCommon::NativeWriteReach::State;
    BufferCache<int> cache;
    BS::shared.native_storage_memo_calls=0;
    BS::shared.native_storage_memo_hits=0;
    BS::shared.native_storage_memo_misses=0;
    const GPUVAddr desc=0x7000;
    cache.gpu.words[desc]=0x100000000ULL;
    VideoCommon::NativeWriteReach reach=Reach(State::Resolved,4096);
    bool written=true;
    const auto bind=[&] { return cache.StorageBufferBinding(desc,0,written,true,reach,1,3); };
    // The computations: the walks, or the misses when every hit is computed again (EDEN_BACK_THREAD_STATS=1,verify).
    const auto walks=[&] { return BS::VerifyBindingMemos() ? BS::shared.native_storage_memo_misses.load() : cache.gpu.contiguous_calls; };
    const Binding first=bind();
    REQUIRE(walks()==1);
    REQUIRE(bind()==first);
    REQUIRE(walks()==1);
    const auto misses_once=[&](const char* field) {
        INFO(field);
        const u64 before=walks();
        (void)bind();
        REQUIRE(walks()==before+1);
        (void)bind();
        REQUIRE(walks()==before+1);
    };
    cache.channel_state=&cache.channel_b;
    misses_once("channel");
    cache.gpu.id=2;
    misses_once("address space");
    Remap(cache,[] {});
    misses_once("generation");
    cache.gpu.words[desc]=0x100000000ULL+256;
    misses_once("pointer");
    written=false;
    misses_once("is_written");
    written=true;
    misses_once("is_written back");
    reach=Reach(State::Unresolved,4096);
    misses_once("reach state");
    reach=Reach(State::Resolved,4096);
    misses_once("reach state back");
    reach=Reach(State::Resolved,8192);
    misses_once("reach bytes");
    if (BS::Enabled()) {
        REQUIRE(BS::shared.native_storage_memo_calls==20);
        REQUIRE(BS::shared.native_storage_memo_misses==10);
        REQUIRE(BS::shared.native_storage_memo_hits==10);
    }
    // A null result is computed, counted and warned on every occurrence.
    Remap(cache,[&] { cache.gpu.unmapped=true; });
    const u64 nulls=VideoCommon::native_storage_null[static_cast<size_t>(VideoCommon::NativeStorageNull::Unmapped)].load();
    const u64 before=walks();
    REQUIRE(bind()==NULL_BINDING);
    REQUIRE(bind()==NULL_BINDING);
    REQUIRE(walks()==before+2);
    REQUIRE(VideoCommon::native_storage_null[static_cast<size_t>(VideoCommon::NativeStorageNull::Unmapped)].load()==nulls+2);
    // And the first binding after it is computed again.
    Remap(cache,[&] { cache.gpu.unmapped=false; });
    (void)bind();
    REQUIRE(walks()==before+3);
}

TEST_CASE("The native storage memo follows the reader protocol of the map generation", "[storage-cache]") {
    // Inventory 7.9.37 (P1/P2): the generation is read before the computation.
    namespace BS=VideoCommon::BackStats;
    BufferCache<int> cache;
    BS::shared.native_storage_memo_misses=0;
    const GPUVAddr desc=0x7000, pointer=0x100000000ULL;
    cache.gpu.words[desc]=pointer;
    const auto bind=[&] { return cache.StorageBufferBinding(desc,0,false,true,{},0,0); };
    const auto walks=[&] { return BS::VerifyBindingMemos() ? BS::shared.native_storage_memo_misses.load() : cache.gpu.contiguous_calls; };
    // A change made in the middle of the computation: the next lookup misses.
    bool once=true;
    cache.gpu.on_contiguous=[&] { if (once) { once=false; Remap(cache,[] {}); } };
    (void)bind();
    REQUIRE(walks()==1);
    (void)bind();
    REQUIRE(walks()==2);
    (void)bind();
    REQUIRE(walks()==2);
    // A change in course when the computation starts and finished after it: the next lookup misses and sees the new
    // mapping.
    {
        const auto scope=std::make_unique<VideoCommon::MapGeneration::ChangeScope>(cache.gpu.generation);
        REQUIRE(bind().device_addr==pointer);
        REQUIRE(walks()==3);
        cache.gpu.device_offset=0x40000;
    }
    REQUIRE(bind().device_addr==pointer+0x40000);
    REQUIRE(walks()==4);
    // A change finished before the read: a miss with the new value, then a hit with it.
    Remap(cache,[&] { cache.gpu.device_offset=0x80000; });
    REQUIRE(bind().device_addr==pointer+0x80000);
    REQUIRE(bind().device_addr==pointer+0x80000);
    REQUIRE(walks()==5);
}

TEST_CASE("With EDEN_BACK_THREAD_STATS=1,verify a native storage memo hit is computed again and a difference is counted", "[storage-cache]") {
    // Inventory 7.9.37 (7.9-D24). A mapping changed without the generation stands for a writer outside the protocol:
    // only the verification sees it; otherwise the kept binding is what the memo gives.
    namespace BS=VideoCommon::BackStats;
    const auto kind=static_cast<size_t>(VideoCommon::BindingMemoKind::NativeStorage);
    BufferCache<int> cache;
    const GPUVAddr desc=0x7000, pointer=0x100000000ULL;
    cache.gpu.words[desc]=pointer;
    const auto bind=[&] { return cache.StorageBufferBinding(desc,0,false,true,{},0,0); };
    REQUIRE(bind().device_addr==pointer);
    const u64 mismatches=VideoCommon::binding_memo_mismatches[kind].load();
    REQUIRE(bind().device_addr==pointer); // an equal hit is no mismatch
    REQUIRE(VideoCommon::binding_memo_mismatches[kind].load()==mismatches);
    cache.gpu.device_offset=0x40000; // outside the protocol
    const Binding hit=bind();
    if (BS::VerifyBindingMemos()) {
        REQUIRE(hit.device_addr==pointer+0x40000);
        REQUIRE(VideoCommon::binding_memo_mismatches[kind].load()==mismatches+1);
        REQUIRE(cache.gpu.contiguous_calls==3);
    } else {
        REQUIRE(hit.device_addr==pointer);
        REQUIRE(VideoCommon::binding_memo_mismatches[kind].load()==mismatches);
        REQUIRE(cache.gpu.contiguous_calls==1);
    }
}

TEST_CASE("Storage report carries the binding memo counters per draw", "[storage-cache]") {
    namespace BS=VideoCommon::BackStats;
    BS::shared.native_storage_memo_calls=800;
    BS::shared.native_storage_memo_hits=600;
    BS::shared.native_storage_memo_misses=200;
    BS::shared.device_contiguous_walks=100;
    BS::shared.storage_resolve_memo_hits=1000;
    BS::shared.storage_resolve_memo_misses=40;
    BS::shared.uniform_memo_hits=300;
    BS::shared.uniform_memo_misses=100;
    // docs/speed-round.md V8.3: the DeviceContiguousSize run memo, per second.
    BS::shared.contiguous_runs_dropped=48;
    BS::shared.contiguous_mapping_changes=20;
    BS::shared.contiguous_valid_evicted=12;
    BS::shared.contiguous_walks_not_kept=8;
    ReportStorage(4,400);
    REQUIRE(report.find("uniform binds hits 0.75, misses 0.25; DeviceContiguousSize runs (V8.3): dropped by mapping "
                        "changes 12/s, mapping changes 5/s, valid runs evicted 3/s, walks not kept (change in progress) "
                        "2/s; uniform bindings unmapped")!=std::string::npos);
    REQUIRE(report.find("native storage calls 2.00, hits 1.50, misses 0.50, DeviceContiguousSize walks 0.25")!=std::string::npos);
    REQUIRE(report.find("storage resolution hits 2.50, misses 0.10")!=std::string::npos);
    REQUIRE(report.find("uniform binds hits 0.75, misses 0.25")!=std::string::npos);
    REQUIRE(report.find("uniform bindings unmapped (bound as null) so far")!=std::string::npos);
    REQUIRE(report.find("memo mismatches so far")!=std::string::npos);
    ReportStorage(4,400);
    REQUIRE(report.find("native storage calls 0.00, hits 0.00, misses 0.00, DeviceContiguousSize walks 0.00")!=std::string::npos);
    REQUIRE(report.find("storage resolution hits 0.00, misses 0.00")!=std::string::npos);
    REQUIRE(report.find("uniform binds hits 0.00, misses 0.00")!=std::string::npos);
    REQUIRE(report.find("dropped by mapping changes 0/s, mapping changes 0/s, valid runs evicted 0/s, walks not kept "
                        "(change in progress) 0/s;")!=std::string::npos);
    ReportStorage(4,0); // no draws: no division
    REQUIRE(report.find("native storage calls 0.00")!=std::string::npos);
}

TEST_CASE("The held-write mirror follows Register and Unregister of a buffer", "[storage-cache][held-mirror]") {
    // docs/draw-path-plan.md 11: the real ChangeRegister. Registering makes the pages of the buffer eligible (and sets no
    // bit); unregistering takes eligibility and the bits of exactly its range; with the policy at `lock` there is no object.
    const DAddr base=0x100000000ULL;
    const u64 size=2*CACHING_PAGESIZE;
    for (const bool mirror_on : {false, true}) {
        INFO("mirror " << mirror_on);
        BufferCache<int> cache;
        if (mirror_on) {
            cache.held_write_mirror=std::make_unique<VideoCommon::HeldWriteMirror>();
        }
        const BufferId id=cache.slot_buffers.insert(cache.runtime,base,size,false);
        const BufferId other=cache.slot_buffers.insert(cache.runtime,base+4*CACHING_PAGESIZE,size,false);
        cache.Register(id);
        cache.Register(other);
        if (!mirror_on) {
            REQUIRE_FALSE(cache.held_write_mirror); // nothing was created, nothing is kept
            cache.Unregister(id);
            continue;
        }
        auto& mirror=*cache.held_write_mirror;
        REQUIRE(mirror.IsAllowed(base));
        REQUIRE(mirror.IsAllowed(base+size-1));
        REQUIRE_FALSE(mirror.IsAllowed(base+size));
        REQUIRE_FALSE(mirror.IsAllowed(base-1));
        REQUIRE(mirror.IsAllowed(base+4*CACHING_PAGESIZE));
        REQUIRE_FALSE(mirror.AllHeld(base,4096)); // registering sets no bit
        // The tracker would set these (NoteGpuModified is what word_manager.h calls); outside a buffer a bit is refused.
        const auto set_pages=[&](DAddr first,u64 pages) {
            for (u64 page=0; page<pages; ++page) {
                const u64 index=(first>>12)+page;
                mirror.NoteGpuModified(index/64,u64{1}<<(index%64));
            }
        };
        set_pages(base,2*(CACHING_PAGESIZE>>12));
        set_pages(base+4*CACHING_PAGESIZE,1);
        set_pages(base+2*CACHING_PAGESIZE,4); // between the two buffers: not registered
        REQUIRE(mirror.AllHeld(base,size));
        REQUIRE(mirror.AllHeld(base+4*CACHING_PAGESIZE,4096));
        REQUIRE_FALSE(mirror.AllHeld(base+2*CACHING_PAGESIZE,4096));
        REQUIRE_FALSE(mirror.AllHeld(base+size-4096,2*4096)); // the second page is past the buffer
        cache.Unregister(id);
        REQUIRE_FALSE(mirror.IsAllowed(base));
        REQUIRE_FALSE(mirror.IsHeld(base));
        REQUIRE_FALSE(mirror.IsHeld(base+size-1));
        REQUIRE(mirror.AllHeld(base+4*CACHING_PAGESIZE,4096)); // the other buffer is untouched
        REQUIRE(mirror.IsAllowed(base+4*CACHING_PAGESIZE));
        // Registered again: eligible, with no bit until the tracker sets one.
        cache.Register(id);
        REQUIRE(mirror.IsAllowed(base));
        REQUIRE_FALSE(mirror.IsHeld(base));
    }
}

TEST_CASE("The storage resolution memo keeps the buffer of a single range while nothing it depends on changes", "[storage-cache]") {
    // Inventory 7.9.37 (P3, 7.9-D21): the real UpdateStorageBuffers/UpdateComputeStorageBuffers -> ResolveStorageBinding
    // -> FindBuffer, with the real ChangeRegister behind the epoch. A miss is shown by the page table: a decoy buffer is
    // put there without the epoch, and only a resolution that runs FindBuffer finds it.
    namespace BS=VideoCommon::BackStats;
    const bool verify=BS::VerifyBindingMemos();
    BufferCache<int> cache;
    BS::shared.storage_resolve_memo_hits=0;
    BS::shared.storage_resolve_memo_misses=0;
    const DAddr base=0x100000000ULL;
    auto& channel=cache.channel_a;
    channel.enabled_storage_buffers[1]=1U<<2;
    Binding& binding=channel.storage_buffers[1][2];
    binding.device_addr=base+0x100; binding.gpu_addr=0x5000100; binding.size=0x1000;
    const auto update=[&] { binding.buffer_id={}; binding.segment_count=7; binding.segment_first=3; binding.segment_offset=1;
                            binding.segment_size=9; binding.segment_written=true; cache.UpdateStorageBuffers(1); return binding.buffer_id; };
    const BufferId first=update();
    REQUIRE(first);
    REQUIRE(cache.runtime.allocations==1);
    const auto decoy=[&] {
        const BufferId id=cache.slot_buffers.insert(cache.runtime,base,0x10000,false);
        cache.page_table[base>>CACHING_PAGEBITS]=id; // outside ChangeRegister: no epoch
        return id;
    };
    const BufferId fake=decoy();
    // A hit: the kept buffer, and the segment fields as a single range leaves them.
    const BufferId again=update();
    REQUIRE(binding.segment_count==0);
    REQUIRE(binding.segment_first==0);
    REQUIRE(binding.segment_offset==0);
    REQUIRE(binding.segment_size==0);
    REQUIRE_FALSE(binding.segment_written);
    const auto kind=static_cast<size_t>(VideoCommon::BindingMemoKind::StorageResolution);
    if (verify) {
        REQUIRE(again==fake); // the resolution wins and the difference is counted
        REQUIRE(VideoCommon::binding_memo_mismatches[kind].load()>=1);
        return;
    }
    REQUIRE(again==first);
    // Each input it depends on makes the next resolution run FindBuffer (and find the decoy), then keep that.
    const auto misses_once=[&](const char* what,auto&& change,auto&& undo) {
        INFO(what);
        cache.page_table[base>>CACHING_PAGEBITS]=first;
        cache.storage_resolve_memo[1][2].Clear();
        REQUIRE(update()==first); // a miss keeps the real buffer
        cache.page_table[base>>CACHING_PAGEBITS]=fake;
        REQUIRE(update()==first); // a hit does not look at the table
        change();
        REQUIRE(update()==fake);  // the change makes it look
        undo();
    };
    const auto none=[] {};
    misses_once("epoch",[&] { (void)cache.CreateBuffer(base+(u64{1}<<30),0x1000); },none);
    misses_once("generation",[&] { Remap(cache,[] {}); },none);
    misses_once("address space",[&] { cache.gpu.id=7; },none);
    misses_once("is_written",[&] { channel.written_storage_buffers[1]^=1U<<2; },none);
    misses_once("size",[&] { binding.size=0x800; },none);
    misses_once("device address",[&] { binding.device_addr=base+0x200; },none);
    misses_once("gpu address",[&] { binding.gpu_addr=0x5000200; },none);
    cache.page_table[base>>CACHING_PAGEBITS]=first;
    // Several ranges are never kept.
    cache.storage_resolve_memo[1][2].Clear();
    cache.forced_segments=2;
    REQUIRE(update()==first);
    REQUIRE(binding.segment_count==2);
    cache.forced_segments=0;
    cache.page_table[base>>CACHING_PAGEBITS]=fake;
    REQUIRE(update()==fake);
    // Accurate GPU fences: FindBuffer waits on every resolution, so the memo is off.
    Settings::accurate_fences=true;
    const int waits=cache.fence_waits;
    (void)update();
    (void)update();
    Settings::accurate_fences=false;
    REQUIRE(cache.fence_waits==waits+2);
    // Grouped storage resolves elsewhere: no buffer here, memo untouched.
    cache.runtime.grouped=true;
    REQUIRE_FALSE(update());
    cache.runtime.grouped=false;
    // Compute has its own row.
    channel.enabled_compute_storage_buffers.Reset();
    channel.enabled_compute_storage_buffers.Set(4);
    Binding& compute=channel.compute_storage_buffers[4];
    compute.device_addr=base+0x100; compute.gpu_addr=0x5000100; compute.size=0x1000;
    cache.page_table[base>>CACHING_PAGEBITS]=first;
    cache.UpdateComputeStorageBuffers();
    REQUIRE(compute.buffer_id==first);
    cache.page_table[base>>CACHING_PAGEBITS]=fake;
    compute.buffer_id={};
    cache.UpdateComputeStorageBuffers();
    REQUIRE(compute.buffer_id==first);
    if (BS::Enabled()) {
        REQUIRE(BS::shared.storage_resolve_memo_hits.load()>=9);
        REQUIRE(BS::shared.storage_resolve_memo_misses.load()>=10);
    }
}

TEST_CASE("The uniform memo keeps the resolved buffer while the range, the mapping and the buffers are unchanged", "[storage-cache]") {
    // Inventory 7.9.37 (P4, 7.9-D21, 7.9-D25): the real BindGraphicsUniformBuffer, DisableGraphicsUniformBuffer and
    // UpdateUniformBuffers over the real FindBuffer. A decoy in the page table shows whether FindBuffer ran.
    namespace BS=VideoCommon::BackStats;
    const bool verify=BS::VerifyBindingMemos();
    BufferCache<int> cache;
    BS::shared.uniform_memo_hits=0;
    BS::shared.uniform_memo_misses=0;
    const GPUVAddr gpu=0x100000000ULL;
    const DAddr base=gpu; // device_offset 0
    auto& channel=cache.channel_a;
    channel.enabled_uniform_buffer_masks[2]=1U<<5;
    const Binding& binding=channel.uniform_buffers[2][5];
    const auto bind=[&] { cache.BindGraphicsUniformBuffer(2,5,gpu+0x40,0x100); };
    const auto update=[&] { channel.dirty_uniform_buffers[2]=0; cache.UpdateUniformBuffers(2); return binding.buffer_id; };
    bind();
    REQUIRE(binding.device_addr==base+0x40);
    REQUIRE(binding.size==0x100);
    const BufferId first=update();
    REQUIRE(first);
    REQUIRE(channel.dirty_uniform_buffers[2]==1U<<5);
    // The update created the buffer (a new epoch): the next bind translates again once.
    bind();
    REQUIRE_FALSE(binding.buffer_id);
    REQUIRE(update()==first);
    if (!verify) { // with the verification every hit runs FindBuffer, which finds the decoy below
    const BufferId fake=cache.slot_buffers.insert(cache.runtime,base,0x10000,false);
    cache.page_table[base>>CACHING_PAGEBITS]=fake; // outside ChangeRegister: no epoch
    // The same range again: a hit keeps the buffer and marks the slot dirty, as an update would.
    channel.dirty_uniform_buffers[2]=0;
    bind();
    REQUIRE(binding.buffer_id==first);
    REQUIRE(channel.dirty_uniform_buffers[2]==1U<<5);
    REQUIRE(update()==first);
    if (BS::Enabled()) {
        REQUIRE(BS::shared.uniform_memo_hits==1);
        REQUIRE(BS::shared.uniform_memo_misses==2);
    }
    // Each input makes the next bind translate again and drop the buffer, so that the update finds the decoy.
    const auto misses_once=[&](const char* what,auto&& change) {
        INFO(what);
        cache.page_table[base>>CACHING_PAGEBITS]=first;
        cache.uniform_bind_memo[2][5].Clear();
        bind();
        REQUIRE(update()==first);
        cache.page_table[base>>CACHING_PAGEBITS]=fake;
        bind();
        REQUIRE(binding.buffer_id==first);
        change();
        bind();
        REQUIRE(update()==fake);
    };
    misses_once("epoch",[&] { (void)cache.CreateBuffer(base+(u64{1}<<30),0x1000); });
    misses_once("generation",[&] { Remap(cache,[] {}); });
    misses_once("address space",[&] { cache.gpu.id=9; });
    misses_once("disable",[&] { cache.DisableGraphicsUniformBuffer(2,5); });
    misses_once("binding changed behind the memo",[&] { channel.uniform_buffers[2][5].device_addr+=0x10; });
    // Another range or size in the slot translates again.
    cache.page_table[base>>CACHING_PAGEBITS]=first;
    cache.uniform_bind_memo[2][5].Clear();
    bind();
    (void)update();
    cache.BindGraphicsUniformBuffer(2,5,gpu+0x80,0x100);
    REQUIRE(binding.device_addr==base+0x80);
    REQUIRE_FALSE(binding.buffer_id);
    cache.BindGraphicsUniformBuffer(2,5,gpu+0x80,0x200);
    REQUIRE(binding.size==0x200);
    REQUIRE_FALSE(binding.buffer_id);
    // Accurate GPU fences: no memo.
    (void)update();
    Settings::accurate_fences=true;
    cache.BindGraphicsUniformBuffer(2,5,gpu+0x80,0x200);
    Settings::accurate_fences=false;
    REQUIRE_FALSE(binding.buffer_id);
    }
    // An address that does not translate: the null binding, counted every time, never kept; a later map recovers.
    const u64 unmapped=VideoCommon::uniform_binding_unmapped.load();
    Remap(cache,[&] { cache.gpu.unmapped=true; });
    bind();
    REQUIRE(binding==NULL_BINDING);
    bind();
    REQUIRE(binding==NULL_BINDING);
    REQUIRE(VideoCommon::uniform_binding_unmapped.load()==unmapped+2);
    Remap(cache,[&] { cache.gpu.unmapped=false; cache.gpu.device_offset=0x20000; });
    bind();
    REQUIRE(binding.device_addr==base+0x20000+0x40);
    // D24: a mapping changed outside the protocol. Only the verification sees it. (The first update creates a buffer:
    // one more bind and update to settle the epoch.)
    (void)update();
    bind();
    (void)update();
    const auto kind=static_cast<size_t>(VideoCommon::BindingMemoKind::Uniform);
    const u64 mismatches=VideoCommon::binding_memo_mismatches[kind].load();
    cache.gpu.device_offset=0x30000;
    bind();
    if (verify) {
        REQUIRE(binding.device_addr==base+0x30000+0x40);
        REQUIRE_FALSE(binding.buffer_id);
        REQUIRE(VideoCommon::binding_memo_mismatches[kind].load()==mismatches+1);
    } else {
        REQUIRE(binding.device_addr==base+0x20000+0x40);
        REQUIRE(VideoCommon::binding_memo_mismatches[kind].load()==mismatches);
    }
}

TEST_CASE("A table entry resolves only through a nonzero holder and a mapped entry, each null with its reason", "[storage-cache]") {
    // Inventory 7.9.42: the pure decision of VideoCommon::ResolveTableEntry.
    using VideoCommon::NativeStorageNull;
    std::map<GPUVAddr,u64> words{{0x1008,0x5000},{0x1010,0}};
    std::set<GPUVAddr> unmapped{0x1018};
    int reads=0;
    const auto resolve=[&](u64 holder,u32 indirect) {
        return VideoCommon::ResolveTableEntry(holder,indirect,
            [&](GPUVAddr a) -> std::optional<DAddr> { if (unmapped.contains(a)) return std::nullopt; return a+0x100; },
            [&](GPUVAddr a) { ++reads; const auto it=words.find(a); return it==words.end()?u64{0xdead}:it->second; });
    };
    const auto ok=resolve(0x1000,8);
    REQUIRE_FALSE(ok.null_reason);
    REQUIRE(ok.entry_addr==0x1008);
    REQUIRE(ok.entry_device_addr==DAddr{0x1108});
    REQUIRE(ok.pointer==0x5000);
    REQUIRE(reads==1);
    const auto holder=resolve(0,8);
    REQUIRE(holder.null_reason==NativeStorageNull::TableHolderNull);
    REQUIRE(holder.pointer==0);
    const auto null_entry=resolve(0x1000,16);
    REQUIRE(null_entry.null_reason==NativeStorageNull::TableEntryNull);
    REQUIRE(reads==2);
    // An entry that is not mapped is never read (a read there asserts and gives 0, a "null entry" by mistake).
    const auto not_mapped=resolve(0x1000,24);
    REQUIRE(not_mapped.null_reason==NativeStorageNull::TableEntryUnmapped);
    REQUIRE_FALSE(not_mapped.entry_device_addr);
    REQUIRE(reads==2);
    // Past the end of the address space.
    const auto wrapped=resolve(~u64{0}-3,8);
    REQUIRE(wrapped.null_reason==NativeStorageNull::TableEntryUnmapped);
    REQUIRE(reads==2);
    REQUIRE(VideoCommon::Name(NativeStorageNull::TableHolderNull)=="table holder null");
    REQUIRE(VideoCommon::Name(NativeStorageNull::TableEntryUnmapped)=="table entry unmapped");
    REQUIRE(VideoCommon::Name(NativeStorageNull::TableEntryNull)=="table entry null");
    REQUIRE(VideoCommon::Name(NativeStorageNull::SlotUnmapped)=="slot unmapped");
}

TEST_CASE("A storage binding behind a pointer table binds the entry as a native pointer and counts its nulls", "[storage-cache]") {
    // Inventory 7.9.42: the real StorageBufferBinding and ComputeStorageBufferBinding with an indirect offset. The entry
    // binds exactly as the same pointer read straight from a constant buffer by a native program, also when the caller
    // says the program is not native (an entry has no NVN size word), and through the memo of its position.
    namespace BS=VideoCommon::BackStats;
    using VideoCommon::NativeStorageNull;
    const GPUVAddr slot=0x7000, direct=0x7100, holder=0x200000000ULL, pointer=0x100000000ULL;
    BufferCache<int> cache;
    cache.gpu.words[slot]=holder;
    cache.gpu.words[holder+8]=pointer;
    cache.gpu.words[holder+16]=0;
    cache.gpu.words[holder+24]=pointer+0x40;
    cache.gpu.words[direct]=pointer;
    cache.gpu.words[direct+8]=pointer;
    cache.gpu.words[direct+16]=pointer+0x40;
    const Binding expected=cache.StorageBufferBinding(direct,0,false,true);
    REQUIRE(expected!=NULL_BINDING);
    const StorageCounters before=ReadStorageCounters();
    const u64 entries=BS::shared.native_table_entry_bindings.load();
    const u64 gpu_written=BS::shared.native_table_entry_gpu_written.load();
    REQUIRE(cache.StorageBufferBinding(slot,0,false,false,{},cache.NO_STORAGE_MEMO,0,8)==expected);
    REQUIRE(cache.StorageBufferBinding(slot,0,false,true,{},1,2,8)==expected);
    REQUIRE(cache.StorageBufferBinding(slot,0,false,true,{},1,2,8)==expected); // a memo hit
    REQUIRE(cache.StorageBufferBinding(slot,0,false,true,{},1,3,24)==cache.StorageBufferBinding(direct+16,0,false,true));
    // Compute: the write reach of the dispatch goes with the entry.
    REQUIRE(cache.ComputeStorageBufferBinding(slot,0,true,{},cache.NO_STORAGE_MEMO,8)==
            cache.ComputeStorageBufferBinding(direct+8,0,true,{}));
    // The write reach goes with the entry too (a resolved reach is the mark).
    using State=VideoCommon::NativeWriteReach::State;
    const Binding reached=cache.StorageBufferBinding(slot,0,true,true,Reach(State::Resolved,4096),cache.NO_STORAGE_MEMO,0,8);
    REQUIRE(reached==cache.StorageBufferBinding(direct,0,true,true,Reach(State::Resolved,4096)));
    REQUIRE(reached.mark_size==4096);
    // Without an indirect offset the slot is the pointer, as before.
    REQUIRE(cache.StorageBufferBinding(slot,0,false,true)!=expected);
    StorageCounters counted=Difference(ReadStorageCounters(),before);
    REQUIRE(counted.nulls==StorageCounters{}.nulls);
    // The nulls, each counted by its reason.
    REQUIRE(cache.StorageBufferBinding(slot,0,false,true,{},1,2,16)==NULL_BINDING);
    cache.gpu.unmapped_at.insert(holder+32);
    REQUIRE(cache.StorageBufferBinding(slot,0,true,true,{},1,2,32)==NULL_BINDING);
    cache.gpu.words[slot]=0;
    REQUIRE(cache.StorageBufferBinding(slot,0,false,true,{},1,2,8)==NULL_BINDING);
    REQUIRE(cache.ComputeStorageBufferBinding(slot,0,false,{},cache.NO_STORAGE_MEMO,8)==NULL_BINDING);
    cache.gpu.words[slot]=holder;
    Remap(cache,[&] { cache.gpu.unmapped_at.insert(pointer); });
    REQUIRE(cache.StorageBufferBinding(slot,0,false,true,{},1,2,8)==NULL_BINDING); // the pointer itself: native reason
    counted=Difference(ReadStorageCounters(),before);
    REQUIRE(counted.nulls[static_cast<size_t>(NativeStorageNull::TableEntryNull)]==1);
    REQUIRE(counted.nulls[static_cast<size_t>(NativeStorageNull::TableEntryUnmapped)]==1);
    REQUIRE(counted.nulls[static_cast<size_t>(NativeStorageNull::TableHolderNull)]==2);
    REQUIRE(counted.nulls[static_cast<size_t>(NativeStorageNull::Unmapped)]==1);
    // An entry in a range the GPU wrote is counted apart (the declared limitation of 7.9.42), with the statistics on.
    Remap(cache,[&] { cache.gpu.unmapped_at.clear(); });
    cache.gpu_modified_ranges.Add(*cache.gpu.GpuToCpuAddress(holder+8),8);
    REQUIRE(cache.StorageBufferBinding(slot,0,false,true,{},1,2,8)==expected);
    REQUIRE(cache.StorageBufferBinding(slot,0,false,true,{},1,3,24)!=NULL_BINDING);
    if (BS::Enabled()) {
        REQUIRE(BS::shared.native_table_entry_bindings.load()==entries+13);
        REQUIRE(BS::shared.native_table_entry_gpu_written.load()==gpu_written+1);
    } else {
        REQUIRE(BS::shared.native_table_entry_bindings.load()==entries);
        REQUIRE(BS::shared.native_table_entry_gpu_written.load()==gpu_written);
    }
}

TEST_CASE("A storage slot whose constant buffer word is not mapped binds null with its own reason", "[storage-cache]") {
    // Inventory 7.9.59: the real StorageBufferBinding and ComputeStorageBufferBinding over FakeGpu::TryRead. An unmapped
    // slot is never read as a zero word: it binds null as SlotUnmapped, on the table, native and NVN paths, and is not
    // counted as a null table holder. A mapped slot, zero or a pointer, binds as before.
    using VideoCommon::HealthSign;
    using VideoCommon::NativeStorageNull;
    // The pure decision.
    REQUIRE(VideoCommon::ResolveSlotWord(std::nullopt).null_reason==NativeStorageNull::SlotUnmapped);
    REQUIRE(VideoCommon::ResolveSlotWord(std::nullopt).value==0);
    REQUIRE_FALSE(VideoCommon::ResolveSlotWord(u64{0}).null_reason);
    REQUIRE(VideoCommon::ResolveSlotWord(u64{0x1234}).value==0x1234);
    REQUIRE_FALSE(VideoCommon::ResolveSlotWord(u64{0x1234}).null_reason);
    const auto sign=[](HealthSign which) { return VideoCommon::TakeHealthSnapshot().signs[static_cast<size_t>(which)]; };
    VideoCommon::BeginHealthSession();
    const GPUVAddr slot=0x7000, direct=0x7100, holder=0x200000000ULL, pointer=0x100000000ULL;
    BufferCache<int> cache;
    cache.gpu.words[slot]=holder;
    cache.gpu.words[holder+8]=pointer;
    cache.gpu.words[direct]=pointer;
    const Binding expected=cache.StorageBufferBinding(direct,0,false,true);
    REQUIRE(expected!=NULL_BINDING);
    const StorageCounters before=ReadStorageCounters();
    const auto nulls=[&](NativeStorageNull reason) {
        return Difference(ReadStorageCounters(),before).nulls[static_cast<size_t>(reason)];
    };
    // A mapped slot with a holder, and one with a pointer: as before, one read of the slot word each.
    u64 reads=cache.gpu.try_reads;
    REQUIRE(cache.StorageBufferBinding(slot,0,false,true,{},1,2,8)==expected);
    REQUIRE(cache.StorageBufferBinding(direct,0,false,true,{},1,3)==expected);
    REQUIRE(cache.gpu.try_reads==reads+2);
    // Not mapped: the table path, a native pointer, the NVN path and compute, each null with the new reason.
    cache.gpu.unmapped_at.insert(slot);
    cache.gpu.unmapped_at.insert(direct);
    REQUIRE(cache.StorageBufferBinding(slot,0,false,true,{},1,2,8)==NULL_BINDING);
    REQUIRE(cache.StorageBufferBinding(slot,0,true,false,{},cache.NO_STORAGE_MEMO,0,8)==NULL_BINDING);
    REQUIRE(cache.StorageBufferBinding(direct,0,false,true,{},1,3)==NULL_BINDING);
    REQUIRE(cache.StorageBufferBinding(direct,0,false,false)==NULL_BINDING);
    REQUIRE(cache.ComputeStorageBufferBinding(slot,0,false,{},cache.NO_STORAGE_MEMO,8)==NULL_BINDING);
    REQUIRE(nulls(NativeStorageNull::SlotUnmapped)==5);
    REQUIRE(nulls(NativeStorageNull::TableHolderNull)==0);
    REQUIRE(sign(HealthSign::NativeNullSlotUnmapped)==5);
    REQUIRE(sign(HealthSign::NativeNullTableHolderNull)==0);
    // Mapped again: the memo of the positions still gives the binding (a null result was never kept).
    cache.gpu.unmapped_at.clear();
    REQUIRE(cache.StorageBufferBinding(slot,0,false,true,{},1,2,8)==expected);
    REQUIRE(cache.StorageBufferBinding(direct,0,false,true,{},1,3)==expected);
    // A mapped slot holding zero is still a null holder, and only that.
    cache.gpu.words[slot]=0;
    REQUIRE(cache.StorageBufferBinding(slot,0,false,true,{},1,2,8)==NULL_BINDING);
    REQUIRE(nulls(NativeStorageNull::TableHolderNull)==1);
    REQUIRE(nulls(NativeStorageNull::SlotUnmapped)==5);
    REQUIRE(sign(HealthSign::NativeNullTableHolderNull)==1);
    // NVN: a size word that is not mapped is read as zero, as before (the same binding as a zero size word), and
    // counted under the slot's reason; the binding is not null.
    const GPUVAddr nvn=0x7200, nvn_zero=0x7300;
    cache.gpu.words[nvn]=pointer;
    cache.gpu.words[nvn+8]=0x1000;
    cache.gpu.words[nvn_zero]=pointer;
    const Binding zero_word=cache.StorageBufferBinding(nvn_zero,0,false,false);
    REQUIRE(zero_word!=NULL_BINDING);
    REQUIRE(nulls(NativeStorageNull::SlotUnmapped)==5);
    cache.gpu.unmapped_at.insert(nvn+8);
    reads=cache.gpu.try_reads;
    REQUIRE(cache.StorageBufferBinding(nvn,0,false,false)==zero_word);
    REQUIRE(cache.gpu.try_reads==reads+2);
    REQUIRE(nulls(NativeStorageNull::SlotUnmapped)==6);
    REQUIRE(sign(HealthSign::NativeNullSlotUnmapped)==6);
    // The [Health] block says the reason by its name.
    const std::vector<std::string> block=VideoCommon::FormatHealth(VideoCommon::TakeHealthSnapshot());
    REQUIRE(std::any_of(block.begin(),block.end(),[](const std::string& line) {
        return line.find("native_null_slot_unmapped=6")!=std::string::npos; }));
}

TEST_CASE("Storage report carries the table entry counters and their null reasons", "[storage-cache]") {
    // Inventory 7.9.42: the "Native storage bindings" line, through the real report block.
    namespace BS=VideoCommon::BackStats;
    using VideoCommon::NativeStorageNull;
    for (auto& total : VideoCommon::native_storage_null) total=0;
    VideoCommon::native_storage_null[static_cast<size_t>(NativeStorageNull::TableHolderNull)]=3;
    VideoCommon::native_storage_null[static_cast<size_t>(NativeStorageNull::TableEntryUnmapped)]=5;
    VideoCommon::native_storage_null[static_cast<size_t>(NativeStorageNull::TableEntryNull)]=7;
    VideoCommon::native_storage_null[static_cast<size_t>(NativeStorageNull::SlotUnmapped)]=11; // inventory 7.9.59
    BS::shared.native_table_entry_bindings=40;
    BS::shared.native_table_entry_gpu_written=8;
    ReportStorage(4);
    INFO(report);
    REQUIRE(report.find("empty range 0, table holder null 3, table entry unmapped 5, table entry null 7, slot unmapped 11;")!=std::string::npos);
    REQUIRE(report.find("table entries (7.9.42) 10/s, of them in GPU-written memory 2/s;")!=std::string::npos);
    ReportStorage(4);
    REQUIRE(report.find("table entries (7.9.42) 0/s, of them in GPU-written memory 0/s;")!=std::string::npos);
    for (auto& total : VideoCommon::native_storage_null) total=0;
}

TEST_CASE("The compute storage mask sets, tests, clears, counts and walks both words in order", "[storage-cache]") {
    // Inventory 7.9.50 point 3: video_core/buffer_cache/compute_storage_mask.h as is.
    using VideoCommon::ComputeStorageMask;
    ComputeStorageMask mask;
    REQUIRE(mask.None());
    REQUIRE(mask.Count()==0);
    const std::vector<u32> set{0,31,32,63,64,100,127};
    for (const u32 index : set) mask.Set(index);
    for (u32 index=0; index<ComputeStorageMask::BITS; ++index) {
        INFO("index "<<index);
        REQUIRE(mask.Test(index)==(std::ranges::find(set,index)!=set.end()));
    }
    REQUIRE(mask.Count()==set.size());
    REQUIRE_FALSE(mask.None());
    std::vector<u32> walked;
    mask.ForEach([&](u32 index) { walked.push_back(index); });
    REQUIRE(walked==set);
    // The written mask: only a written position sets its bit, and a later unwritten one does not clear it.
    ComputeStorageMask written;
    written.SetIf(5,false);
    written.SetIf(70,false);
    REQUIRE(written.None());
    written.SetIf(5,true);
    written.SetIf(70,true);
    written.SetIf(70,false);
    REQUIRE(written.Test(5));
    REQUIRE(written.Test(70));
    REQUIRE(written.Count()==2);
    REQUIRE_FALSE(written==mask);
    ComputeStorageMask copy=mask;
    REQUIRE(copy==mask);
    mask.Reset();
    REQUIRE(mask.None());
    REQUIRE(mask.Count()==0);
    for (const u32 index : set) REQUIRE_FALSE(mask.Test(index));
    walked.clear();
    mask.ForEach([&](u32 index) { walked.push_back(index); });
    REQUIRE(walked.empty());
    // Every position, and the upper word alone.
    for (u32 index=0; index<ComputeStorageMask::BITS; ++index) mask.Set(index);
    REQUIRE(mask.Count()==128);
    mask.ForEach([&](u32 index) { walked.push_back(index); });
    REQUIRE(walked.size()==128);
    for (u32 index=0; index<128; ++index) REQUIRE(walked[index]==index);
    ComputeStorageMask upper;
    upper.Set(64);
    upper.Set(127);
    REQUIRE(upper.Count()==2);
    REQUIRE_FALSE(upper.None());
    REQUIRE_FALSE(upper.Test(0));
    REQUIRE_FALSE(upper.Test(63));
    walked.clear();
    upper.ForEach([&](u32 index) { walked.push_back(index); });
    REQUIRE(walked==std::vector<u32>{64,127});
}

TEST_CASE("A wide compute dispatch is noted by its bindings and nulls, a narrow one not at all", "[storage-cache]") {
    // Inventory 7.9.50 point 7: NoteWideComputeStorage as is.
    using VideoCommon::ComputeStorageMask;
    ComputeStorageMask mask;
    for (u32 index=0; index<32; ++index) mask.Set(index);
    const auto all_null=[](u32) { return true; };
    auto note=VideoCommon::NoteWideComputeStorage(mask,32,all_null);
    REQUIRE_FALSE(note.wide);
    REQUIRE(note.bindings==0);
    REQUIRE(note.nulls==0);
    mask.Set(100);
    note=VideoCommon::NoteWideComputeStorage(mask,32,[](u32 index) { return index==7 || index==100 || index==101; });
    REQUIRE(note.wide);
    REQUIRE(note.bindings==33);
    REQUIRE(note.nulls==2); // 101 is not enabled
}

TEST_CASE("Compute storage positions past 32 bind, resolve and unbind through the real compute path", "[storage-cache]") {
    // Inventory 7.9.50: the real UnbindComputeStorageBuffers, BindComputeStorageBuffer, UpdateComputeStorageBuffers and
    // NoteWideComputeStorageStats over 106 positions (the largest of the five programs), two of them null.
    namespace BS=VideoCommon::BackStats;
    const u64 on=BS::Enabled()?1:0;
    BufferCache<int> cache;
    auto& channel=*cache.channel_state;
    auto& qmd=cache.engine.launch_description;
    const GPUVAddr cbuf=0x9000;
    qmd.const_buffer_enable_mask=1;
    qmd.const_buffer_config[0].address=cbuf;
    constexpr u32 count=106;
    const auto pointer=[](u32 index) { return GPUVAddr{0x200000000ULL}+GPUVAddr{index}*0x100000; };
    for (u32 index=0; index<count; ++index) {
        cache.gpu.words[cbuf+8*index]=(index==40 || index==100) ? 0 : pointer(index);
    }
    const auto bind_program=[&](u32 positions) {
        cache.UnbindComputeStorageBuffers();
        for (u32 index=0; index<positions; ++index) {
            cache.BindComputeStorageBuffer(index,0,8*index,index%3==0,Shader::StorageWriteExtent{},VideoCommon::NO_TABLE_ENTRY);
        }
    };
    bind_program(count);
    REQUIRE(channel.enabled_compute_storage_buffers.Count()==count);
    REQUIRE(channel.enabled_compute_storage_buffers.Test(count-1));
    REQUIRE_FALSE(channel.enabled_compute_storage_buffers.Test(count));
    for (u32 index=0; index<count; ++index) {
        INFO("index "<<index);
        REQUIRE(channel.written_compute_storage_buffers.Test(index)==(index%3==0));
        const Binding& binding=channel.compute_storage_buffers[index];
        if (index==40 || index==100) {
            REQUIRE(binding.device_addr==0);
        } else {
            REQUIRE(binding.device_addr!=0);
            REQUIRE(binding.device_addr<=pointer(index));
            REQUIRE(binding.device_addr+binding.size>pointer(index));
        }
    }
    // A position past the array is refused and changes nothing.
    cache.BindComputeStorageBuffer(128,0,8,true,Shader::StorageWriteExtent{},VideoCommon::NO_TABLE_ENTRY);
    REQUIRE(channel.enabled_compute_storage_buffers.Count()==count);
    REQUIRE(channel.compute_storage_buffers[0].device_addr<=pointer(0));
    REQUIRE(channel.compute_storage_buffers[0].device_addr+channel.compute_storage_buffers[0].size>pointer(0));
    REQUIRE(channel.compute_storage_buffers[0].device_addr+0x100000>pointer(0));
    // The statistics of the dispatch: wide, 106 bindings, 2 null.
    BS::shared.wide_compute_dispatches=0;
    BS::shared.wide_compute_storage_bindings=0;
    BS::shared.wide_compute_storage_nulls=0;
    cache.NoteWideComputeStorageStats();
    REQUIRE(BS::shared.wide_compute_dispatches.load()==on);
    REQUIRE(BS::shared.wide_compute_storage_bindings.load()==on*count);
    REQUIRE(BS::shared.wide_compute_storage_nulls.load()==on*2);
    // Every enabled position resolves in the compute row of the memo, also past 32 and in the upper word.
    cache.UpdateComputeStorageBuffers();
    for (u32 index=0; index<count; ++index) {
        INFO("index "<<index);
        REQUIRE(bool(channel.compute_storage_buffers[index].buffer_id)==(index!=40 && index!=100));
    }
    // A program of 32 is not wide: nothing more is counted, and the positions it does not bind are off.
    bind_program(32);
    REQUIRE(channel.enabled_compute_storage_buffers.Count()==32);
    REQUIRE(channel.written_compute_storage_buffers.Count()==11);
    cache.NoteWideComputeStorageStats();
    REQUIRE(BS::shared.wide_compute_dispatches.load()==on);
    REQUIRE(BS::shared.wide_compute_storage_bindings.load()==on*count);
    // With the driver limit of some Vulkan drivers: what passes it is skipped, the total follows the mask.
    cache.UnbindComputeStorageBuffers();
    cache.runtime.limit_dynamic=true;
    cache.runtime.max_dynamic=50;
    channel.total_compute_storage_buffers=0;
    bind_program(count);
    REQUIRE(channel.enabled_compute_storage_buffers.Count()==50);
    REQUIRE(channel.total_compute_storage_buffers==50);
    REQUIRE_FALSE(channel.enabled_compute_storage_buffers.Test(50));
    cache.BindComputeStorageBuffer(20,0,8*20,false,Shader::StorageWriteExtent{},VideoCommon::NO_TABLE_ENTRY);
    REQUIRE(channel.total_compute_storage_buffers==50); // already enabled
    cache.UnbindComputeStorageBuffers();
    REQUIRE(channel.total_compute_storage_buffers==0);
    REQUIRE(channel.enabled_compute_storage_buffers.None());
    REQUIRE(channel.written_compute_storage_buffers.None());
    cache.runtime.limit_dynamic=false;
}

TEST_CASE("Storage report carries the wide compute dispatches", "[storage-cache]") {
    // Inventory 7.9.50 point 7: the "Native storage bindings" line, through the real report block.
    namespace BS=VideoCommon::BackStats;
    BS::shared.wide_compute_dispatches=8;
    BS::shared.wide_compute_storage_bindings=800;
    BS::shared.wide_compute_storage_nulls=4;
    ReportStorage(4);
    INFO(report);
    REQUIRE(report.find("dispatches with more than 32 storage buffers (7.9.50) 2/s, their storage bindings 200/s, of them "
                        "null 1/s;")!=std::string::npos);
    ReportStorage(4);
    REQUIRE(report.find("dispatches with more than 32 storage buffers (7.9.50) 0/s, their storage bindings 0/s, of them "
                        "null 0/s;")!=std::string::npos);
}

TEST_CASE("The failing storage branches count their health signs and the healthy ones none", "[storage-cache]") {
    // R5 (docs/architecture-plan.md 12.6.6): the real StorageBufferBinding (NVN and native), ApplyNativeStorageEffects
    // and BindGraphicsUniformBuffer. Each sign moves only in its failing branch.
    using VideoCommon::HealthSign;
    constexpr u64 MiB=u64{1}<<20;
    const auto sign=[](HealthSign which) { return VideoCommon::TakeHealthSnapshot().signs[static_cast<size_t>(which)]; };
    const auto total=[] { u64 sum=0; for (const u64 n : VideoCommon::TakeHealthSnapshot().signs) sum+=n; return sum; };
    VideoCommon::BeginHealthSession();
    BufferCache<int> cache;
    cache.binding_memos_enabled=false;
    const GPUVAddr A=0x100000000ULL;
    cache.gpu.words[0x7000]=A;
    cache.gpu.words[0x7008]=0x1000; // an NVN descriptor with its size word
    cache.gpu.words[0x7100]=A;      // one without (the following word reads zero)
    const auto nvn=[&](GPUVAddr desc) { return cache.StorageBufferBinding(desc,0,false,false); };
    const auto native=[&] { return cache.StorageBufferBinding(0x7000,0,false,true); };
    // Healthy: an NVN binding with its size word and a native binding inside the host limit.
    REQUIRE(nvn(0x7000).size!=0);
    REQUIRE(native().size!=0);
    REQUIRE(total()==0);
    // NVN without a size word, more than 8 MiB mapped (the fake maps 34 MiB): bound at 8 MiB, cut.
    REQUIRE(nvn(0x7100).size!=0);
    REQUIRE(sign(HealthSign::NvnNoSizeWord)==1);
    REQUIRE(sign(HealthSign::NvnClippedAtCeiling)==1);
    // Without a size word inside the ceiling: not cut.
    cache.gpu.mapped_size=4*MiB;
    REQUIRE(nvn(0x7100).size!=0);
    REQUIRE(sign(HealthSign::NvnNoSizeWord)==2);
    REQUIRE(sign(HealthSign::NvnClippedAtCeiling)==1);
    // Nothing mapped behind it: the size is zero and the binding null.
    cache.gpu.mapped_size=0;
    REQUIRE(nvn(0x7100).device_addr==0);
    REQUIRE(sign(HealthSign::NvnNullSizeZero)==1);
    REQUIRE(sign(HealthSign::NvnNoSizeWord)==3);
    cache.gpu.mapped_size=34*MiB;
    // Unmapped: the NVN, the native and the uniform bindings are null, each with its sign.
    cache.gpu.unmapped=true;
    REQUIRE(nvn(0x7000).device_addr==0);
    REQUIRE(sign(HealthSign::NvnNullUnmapped)==1);
    REQUIRE(native().device_addr==0);
    REQUIRE(sign(HealthSign::NativeNullUnmapped)==1);
    cache.channel_a.enabled_uniform_buffer_masks[2]=1U<<5;
    cache.BindGraphicsUniformBuffer(2,5,A+0x40,0x100);
    REQUIRE(cache.channel_a.uniform_buffers[2][5].device_addr==0);
    REQUIRE(sign(HealthSign::UniformUnmapped)==1);
    cache.gpu.unmapped=false;
    // Past the host limit: the native binding is clipped.
    cache.gpu.mapped_size=u64{6}<<30;
    REQUIRE(native().size!=0);
    REQUIRE(sign(HealthSign::NativeClipped)==1);
    REQUIRE(total()==9);
}

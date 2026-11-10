// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <array>
#include <cstdlib>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include <boost/container/small_vector.hpp>
#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>
#include "common/range_sets.inc"
#include "shader_recompiler/exception.h"
#include "video_core/back_thread_stats.h"
#include "video_core/buffer_cache/cache_buffer_size.h"
#include "video_core/buffer_cache/storage_buffer_size.h"
#include "video_core/buffer_cache/buffer_base.h"
#include "video_core/buffer_cache/usage_tracker.h"

namespace VideoCommon::BackStats {
extern const int mode = std::getenv("EDEN_BACK_THREAD_STATS") ? 1 : 0;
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
#define LOG_ERROR(...) ((void)0)
#undef LOG_DEBUG
#undef LOG_WARNING
#undef ASSERT_MSG
#define LOG_DEBUG(...) ((void)0)
#define LOG_WARNING(...) ((void)0)
#define ASSERT_MSG(test, ...) do { if (!(test)) throw std::runtime_error("assertion in production recipe"); } while (false)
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
    cache.native_storage_caps=VideoCommon::ReadNativeStorageCaps(nullptr,nullptr,"0","16");
    {
        const auto binding=cache.NativeStorageBinding(aligned,0,true,u64{34}<<20);
        REQUIRE(binding.size==34*MiB);
        REQUIRE(binding.mark_size==34*MiB);
        REQUIRE(binding.sync_size==16*MiB);
    }
}

TEST_CASE("Experiment ceilings cut the native request of their side and count the cut", "[storage-cache]") {
    // Inventory 7.9.11 (E1-C): the real NativeStorageBinding with the ceilings set as the constructor would.
    namespace BS=VideoCommon::BackStats;
    constexpr u64 MiB=u64{1}<<20;
    const DAddr pointer=0x100000000ULL;
    const auto reset=[] {
        for (auto* counter : {&BS::shared.native_ssbo_read_cap_cuts,&BS::shared.native_ssbo_write_cap_cuts,
                              &BS::shared.native_ssbo_read_bindings,&BS::shared.native_ssbo_written_bindings,
                              &BS::shared.native_ssbo_bindings,&BS::shared.native_ssbo_read_bytes,
                              &BS::shared.native_ssbo_written_bytes}) *counter=0;
    };
    const u64 on=BS::Enabled()?1:0;
    reset();
    BufferCache<int> cache;
    cache.native_storage_caps=VideoCommon::ReadNativeStorageCaps("8","16");
    REQUIRE(cache.NativeStorageBinding(pointer,0,false,u64{6}<<30).size==8*MiB);
    REQUIRE(BS::shared.native_ssbo_read_cap_cuts==on);
    REQUIRE(BS::shared.native_ssbo_write_cap_cuts==0);
    REQUIRE(BS::shared.native_ssbo_read_bindings==on);
    REQUIRE(BS::shared.native_ssbo_written_bindings==0);
    REQUIRE(cache.NativeStorageBinding(pointer,0,true,u64{6}<<30).size==16*MiB);
    REQUIRE(BS::shared.native_ssbo_read_cap_cuts==on);
    REQUIRE(BS::shared.native_ssbo_write_cap_cuts==on);
    REQUIRE(BS::shared.native_ssbo_read_bindings==on);
    REQUIRE(BS::shared.native_ssbo_written_bindings==on);
    REQUIRE(BS::shared.native_ssbo_bindings==2*on);
    // An allocation under the ceiling is bound whole and is not a cut.
    REQUIRE(cache.NativeStorageBinding(pointer,0,false,4*MiB).size==4*MiB);
    REQUIRE(cache.NativeStorageBinding(pointer,0,true,16*MiB).size==16*MiB);
    REQUIRE(BS::shared.native_ssbo_read_cap_cuts==on);
    REQUIRE(BS::shared.native_ssbo_write_cap_cuts==on);
    // No key: no ceiling and no cut, at a size far above both.
    reset();
    BufferCache<int> plain;
    REQUIRE(plain.NativeStorageBinding(pointer,0,false,270*MiB).size==270*MiB);
    REQUIRE(plain.NativeStorageBinding(pointer,0,true,270*MiB).size==270*MiB);
    REQUIRE(BS::shared.native_ssbo_read_cap_cuts==0);
    REQUIRE(BS::shared.native_ssbo_write_cap_cuts==0);
    REQUIRE(BS::shared.native_ssbo_read_bindings==on);
    REQUIRE(BS::shared.native_ssbo_written_bindings==on);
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
    BS::shared.native_ssbo_write_cap_cuts=4;
    BS::shared.native_ssbo_read_cap_cuts=8;
    ReportStorage(4);
    REQUIRE(report.find("(3/s written, 5/s read; cut by the experiment ceilings: 1/s written, 2/s read)")!=std::string::npos);
    REQUIRE(report.find("written 4.00 MiB/s")!=std::string::npos);
    REQUIRE(report.find("read 2.00 MiB/s")!=std::string::npos);
    REQUIRE(report.find("native dispatches recorded 8/s")!=std::string::npos);
    REQUIRE(report.find("before coalescing) 1.00 MiB/s")!=std::string::npos);
    REQUIRE(report.find("PopAsyncBuffers) 0.50 MiB/s")!=std::string::npos);
    ReportStorage(4);
    REQUIRE(report.find("(0/s written, 0/s read; cut by the experiment ceilings: 0/s written, 0/s read)")!=std::string::npos);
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
    auto use=cache.SynchronizeStorageBinding(buffer,binding(base,16*MiB,8*MiB));
    REQUIRE(cache.synchronized==std::vector<Range>{{base,8*MiB},{base+8*MiB,8*MiB}});
    REQUIRE(use.used==16*MiB);
    REQUIRE(BS::shared.native_ssbo_far_syncs==on);
    // Same frame: only the window; the rest is not asked for again and the counter does not move.
    cache.synchronized.clear();
    cache.SynchronizeStorageBinding(buffer,binding(base,16*MiB,8*MiB));
    REQUIRE(cache.synchronized==std::vector<Range>{{base,8*MiB}});
    REQUIRE(BS::shared.native_ssbo_far_syncs==on);
    // Next frame: the rest again.
    cache.synchronized.clear();
    cache.frame_tick=4;
    cache.SynchronizeStorageBinding(buffer,binding(base,16*MiB,8*MiB));
    REQUIRE(cache.synchronized==std::vector<Range>{{base,8*MiB},{base+8*MiB,8*MiB}});
    REQUIRE(BS::shared.native_ssbo_far_syncs==2*on);
    // A second binding of the same buffer with a crossing rest pays only for what extends the record: [12, 20) MiB.
    cache.synchronized.clear();
    cache.SynchronizeStorageBinding(buffer,binding(base+4*MiB,16*MiB,8*MiB));
    REQUIRE(cache.synchronized==std::vector<Range>{{base+4*MiB,8*MiB},{base+12*MiB,8*MiB}});
    // A binding in another buffer has its own record and synchronizes in the same frame.
    const BufferId other_id=cache.slot_buffers.insert(cache.runtime,base+(u64{1}<<30),u64{64}<<20,false);
    Buffer& other=cache.slot_buffers[other_id];
    cache.synchronized.clear();
    auto other_binding=binding(base+(u64{1}<<30),16*MiB,8*MiB);
    other_binding.buffer_id=other_id;
    cache.SynchronizeStorageBinding(other,other_binding);
    REQUIRE(cache.synchronized.size()==2);
    // No window: the whole size now, no rest, no claim.
    cache.synchronized.clear();
    BS::shared.native_ssbo_far_syncs=0;
    use=cache.SynchronizeStorageBinding(other,binding(base+(u64{1}<<30),16*MiB,0));
    REQUIRE(cache.synchronized==std::vector<Range>{{base+(u64{1}<<30),16*MiB}});
    REQUIRE(use.sync_rest_size==0);
    REQUIRE(BS::shared.native_ssbo_far_syncs==0);
}

// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/gpu-produced-data-plan.md 15.36 with 15.38: the REAL CPU write hooks of the buffer cache (WriteMemory,
// CachedWriteMemory, OnCPUWrite and NoteCpuWriteApplied, copied unchanged by extract_hooks.py) on a stand-in cache of one
// buffer, with the real GpuWrittenRegistry, the real Compose and the real Core::GPUDirtyMemoryManager (Collect, Gather)
// at the grains 4 and 64. What is a stand-in: the memory tracker and gpu_modified_ranges (one GPU-modified flag per
// byte), the download (GPU-modified bytes go to guest memory), the inline upload (the bytes go to the host buffer), the
// diagnostic hooks and the statistics. Not covered: the rasterizer's wrappers (OnCachedWrites, OnCachedWrite,
// OnCacheInvalidation, TryCacheInvalidation: read in vk_rasterizer.cpp, they call these hooks), the per-page join of
// gpu.cpp (InvalidateGPUCache; it joins ranges already aligned to the grain, so the whole words do not change), the
// locks and the threads.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include <boost/container/small_vector.hpp>
#include <catch2/catch_test_macros.hpp>

#include "common/alignment.h"
#include "common/log_budget.h"
#include "common/scope_exit.h"
#include "core/gpu_dirty_memory_manager.h"
#include "core/read_trap_pages.h"
#include "video_core/back_stats_selection.h"
#include "video_core/buffer_cache/guest_write_notice.h"
#include "video_core/buffer_cache/gpu_written_registry.h"
#include "video_core/buffer_cache/buffer_write_states.h"
#include "video_core/buffer_cache/held_write_mirror.h"
#include "video_core/buffer_cache/list_page_copies.h"
#include "video_core/buffer_cache/read_traps.h"
#include "video_core/draw_sides.h"
#include "video_core/lot_census.h"

// The render thread's names the extracted hooks of vk_rasterizer.cpp use (PD2-E4-B2, render_thread=off here): a catch-up
// that has nothing to wait for, and the lock mark whose only job is to be present.
namespace VideoCommon::RenderView {
enum class CatchUpSite { MemoryFlush, MemoryInvalidate, Other };
/// docs/critical-path-study.md 10.138 (B2a): the verified device range the run lambda of TryPostedBufferOp reads (the
/// fields of render_view.h's).
struct BufferOpDeviceRange {
    std::uint64_t address{};
    std::uint64_t size{};
};
} // namespace VideoCommon::RenderView
namespace VideoCommon::RenderThread {
struct CacheLockMark {
    CacheLockMark() {}
    ~CacheLockMark() {}
};
} // namespace VideoCommon::RenderThread

namespace {
using u8 = std::uint8_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using DAddr = std::uint64_t;
namespace L = VideoCommon::GpuWrittenList;
constexpr u64 Page = 0x1000;
std::uint64_t hook_warnings = 0;
} // namespace

#undef LOG_WARNING
#define LOG_WARNING(log_class, ...) (++hook_warnings)

namespace VideoCommon::BackStats {
struct StubListCounters {
    std::atomic<u64> cpu_reuse{};
    std::atomic<u64> retire_searches{};
    std::atomic<u64> retire_removed{};
    std::atomic<u64> retire_ticks{};
    std::atomic<u64> known_pages{};
    std::atomic<u64> apply_ticks{};
};
struct StubLockCounters {
    std::atomic<u64> count{};
    std::atomic<u64> ticks{};
};
struct StubShared {
    StubListCounters gpu_lists;
    StubLockCounters other_locks;
    std::atomic<u64> cpu_write_unregistered{};
    std::atomic<u64> cpu_write_held{};
    std::atomic<u64> cpu_write_written{};
    std::atomic<u64> delivered_buffer_bytes_total{}; ///< the texture download's (BC3-B7 site)
    std::atomic<u64> dma{}; ///< the time of a posted or staged buffer operation (10.138 B2a site)
};
/// The run lambda of TryPostedBufferOp times the operation: nothing here.
struct ScopedSharedTime {
    explicit ScopedSharedTime(std::atomic<u64>&) {}
};
inline StubShared shared;
/// UM-1 statistics hook of DMACopy and DMAClear: nothing here.
inline void NoteUnifiedMemoryWrite(std::uint64_t, std::uint64_t) {}
inline bool enabled = true;
inline u64 clock = 0;
/// docs/draw-path-plan.md 32.186: the host GPU wait of a guest read's operation (null outside one; never set here).
inline thread_local u64* read_host_ticks{};
[[nodiscard]] inline bool Enabled() {
    return enabled;
}
/// docs/back-thread-split-plan.md 3.38: the probes of a level ask this; here every line counts while `enabled`.
[[nodiscard]] inline bool Probes(BackStatsSelection::Group, BackStatsSelection::Level) {
    return enabled;
}
[[nodiscard]] inline u64 Stamp() {
    return clock += 10;
}
inline void Add(std::atomic<u64>& counter, u64 value) {
    counter.fetch_add(value, std::memory_order_relaxed);
}
class LockTimer {
public:
    explicit LockTimer(StubLockCounters& counters_) : counters{counters_} {}
    void Acquired() const {
        Add(counters.count, 1);
    }

private:
    StubLockCounters& counters;
};
} // namespace VideoCommon::BackStats

namespace VideoCommon::ListDiag {
inline bool BindingPossible() {
    return false;
}
template <typename... Args>
void NoteApplyHook(Args&&...) {}
struct BlkcmpScope {
    BlkcmpScope() {}
    ~BlkcmpScope() {}
};
} // namespace VideoCommon::ListDiag

// BC3-B7 (docs/draw-path-plan.md 32.104): what the extracted writers (InlineMemory, DMAClear, DMACopy, DownloadBufferMemory)
// use besides the members of HookCache: the diagnostics, the settings, the quiet pages and the guest memory scope.
namespace VideoCommon::CmdDiag {
inline void Producer(std::uint64_t, std::uint64_t, const char*, bool) {}
} // namespace VideoCommon::CmdDiag
namespace Settings {
/// docs/critical-path-study.md 10.135 B2-B2: the fence accuracy the stand-in settings answer; a case changes it, also in
/// the middle of an extracted body (HookCache::on_uniform_write).
enum class HookFences { Normal, Balanced, Accurate };
inline HookFences hook_fences = HookFences::Normal;
inline bool IsGPUFenceBehaviorBalanced() {
    return hook_fences == HookFences::Balanced;
}
inline bool IsGPUFenceBehaviorAccurate() {
    return hook_fences == HookFences::Accurate;
}
} // namespace Settings
namespace Tegra::Memory {
enum class GuestMemoryFlags { UnsafeReadWrite };
/// The scope DMACopy opens over the source, then points at the destination: only the two calls matter here.
template <typename T, GuestMemoryFlags Flags>
struct DeviceGuestMemoryScoped {
    template <typename Memory, typename Scratch>
    DeviceGuestMemoryScoped(Memory&, std::uint64_t, std::uint64_t, Scratch*) {}
    void SetAddressAndSize(std::uint64_t, std::uint64_t) {}
};
} // namespace Tegra::Memory
namespace VideoCommon {
/// The download a flush waits for: the stand-in's staging holds the bytes already.
template <typename Runtime, typename Staging, typename Finish>
std::span<const std::uint8_t> ReadDownload(Runtime&, Staging& staging, Finish&&) {
    return staging.mapped_span;
}
} // namespace VideoCommon

namespace {
struct QuietPages {
    void Arm(std::uint64_t, std::uint64_t) {}
};
[[nodiscard]] QuietPages* SessionQuietPages() {
    return nullptr;
}
using GPUVAddr = std::uint64_t;
struct BufferId {
    std::uint32_t index{};
    explicit operator bool() const noexcept {
        return index != 0;
    }
};
constexpr BufferId NULL_BUFFER_ID{0};
struct BufferCopy {
    std::uint64_t src_offset;
    std::uint64_t dst_offset;
    std::uint64_t size;
};
} // namespace

namespace {

/// One buffer at Base, byte by byte.
struct HookCache {
    static constexpr u64 DEVICE_PAGESIZE = Page;
    static constexpr u64 Base = 0x10000000;
    static constexpr u64 Size = 4 * Page;

    std::vector<u8> guest = std::vector<u8>(Size);
    std::vector<u8> host = std::vector<u8>(Size);
    std::vector<bool> gpu_mod = std::vector<bool>(Size); ///< tracker and gpu_modified_ranges
    std::vector<bool> cpu_mod = std::vector<bool>(Size);
    std::unique_ptr<VideoCommon::GpuWrittenPages> pages = std::make_unique<VideoCommon::GpuWrittenPages>();
    std::unique_ptr<VideoCommon::GpuWrittenPages> reach = std::make_unique<VideoCommon::GpuWrittenPages>();
    bool gpu_written_lists = true;
    /// docs/draw-path-plan.md 11: null stands for held_write_answer=lock; a case sets it for mirror.
    std::unique_ptr<VideoCommon::HeldWriteMirror> held_write_mirror;
    /// critical-path-study.md 10.143 (BW1): null stands for cpu_write_buffer_notice=locked (no write state is kept).
    std::unique_ptr<VideoCommon::BufferWriteStateKeeper> write_keeper;
    VideoCommon::GpuWrittenRegistry gpu_written_registry{*pages, *reach};
    /// GR1-F1: real buffer-cache read-trap tracker + shadow core PageMap (4 pages indexed relative to Base).
    struct HookTrapWords {
        std::vector<std::atomic<u64>> words;
        void Reset(u64 count) {
            words = std::vector<std::atomic<u64>>(static_cast<std::size_t>(count));
        }
        [[nodiscard]] u64 Load(u64 idx) const {
            return words[static_cast<std::size_t>(idx)].load(std::memory_order_acquire);
        }
        std::atomic<u64>& At(u64 idx) {
            return words[static_cast<std::size_t>(idx)];
        }
    };
    VideoCommon::ReadTraps::Tracker read_trapped_ranges;
    Core::Memory::ReadTraps::PageMap<HookTrapWords> core_read_traps;
    std::array<bool, Size / Page> page_cached{true, true, true, true};
    bool core_read_traps_ready = false;

    void InitCoreReadTraps() {
        if (!core_read_traps_ready) {
            core_read_traps.Reset(Size / Page);
            core_read_traps_ready = true;
        }
    }
    u64 ArmBufferReadTraps(DAddr addr, u64 size) {
        InitCoreReadTraps();
        return read_trapped_ranges.Arm(addr, size, [this](DAddr part, u64 part_size) {
            const u64 first = (part - Base) / Page;
            const u64 end = first + part_size / Page;
            (void)core_read_traps.Arm(
                first, end, [this](u64 page) { return page < page_cached.size() && page_cached[page]; }, false,
                [](u64, u64) {}, [] {});
        });
    }

    static u64 At(u64 address) {
        REQUIRE(address >= Base);
        REQUIRE(address < Base + Size);
        return address - Base;
    }
    bool AnyGpu(u64 address, u64 size) const {
        for (u64 i = 0; i < size; ++i) {
            if (address + i >= Base && address + i < Base + Size && gpu_mod[address + i - Base]) {
                return true;
            }
        }
        return false;
    }

    // The members the extracted bodies use.
    struct Ranges {
        HookCache* cache;
        void Subtract(u64 address, u64 size) {
            for (u64 i = 0; i < size; ++i) {
                cache->gpu_mod[At(address + i)] = false;
            }
        }
        int Exact() const {
            return 0;
        }
        /// `fn(start, end)` for each run of GPU-modified bytes inside [address, address + size).
        template <typename Fn>
        void ForEachInRange(u64 address, u64 size, Fn&& fn) {
            u64 i = 0;
            while (i < size) {
                if (!cache->gpu_mod[At(address + i)]) {
                    ++i;
                    continue;
                }
                const u64 start = address + i;
                while (i < size && cache->gpu_mod[At(address + i)]) {
                    ++i;
                }
                fn(start, address + i);
            }
        }
        void Add(u64 address, u64 size) {
            for (u64 i = 0; i < size; ++i) {
                cache->gpu_mod[At(address + i)] = true;
            }
        }
    } gpu_modified_ranges{this};
    struct Tracker {
        HookCache* cache;
        void MarkRegionAsCpuModified(u64 address, u64 size) {
            for (u64 i = 0; i < size; ++i) {
                cache->cpu_mod[At(address + i)] = true;
            }
            if (size != 0 && cache->core_read_traps_ready) {
                const u64 first = (Common::AlignDown(address, Page) - Base) / Page;
                const u64 end = (Common::AlignUp(address + size, Page) - Base) / Page;
                for (u64 p = first; p < end && p < cache->page_cached.size(); ++p) {
                    cache->page_cached[p] = false;
                }
                (void)cache->core_read_traps.Clear(first, end);
            }
        }
        bool IsRegionGpuModified(u64 address, u64 size) const {
            return cache->AnyGpu(address, size);
        }
        void MarkRegionAsGpuModified(u64 address, u64 size) {
            cache->gpu_modified_ranges.Add(address, size);
        }
        /// `fn(address, size)` for each run of GPU-modified bytes of the range; the runs are the caller's now.
        template <typename Fn>
        void ForEachDownloadRangeAndClear(u64 address, u64 size, Fn&& fn) {
            std::vector<std::pair<u64, u64>> runs;
            cache->gpu_modified_ranges.ForEachInRange(address, size, [&](u64 start, u64 end) { runs.emplace_back(start, end - start); });
            for (const auto& [start, length] : runs) {
                fn(start, length);
            }
        }
    } memory_tracker{this};
    struct DeviceMemory {
        HookCache* cache;
        void ReadBlockUnsafe(u64 address, u8* out, std::size_t size) const {
            for (std::size_t i = 0; i < size; ++i) {
                out[i] = cache->guest[At(address + i)];
            }
        }
        void WriteBlockUnsafe(u64 address, const u8* data, std::size_t size) {
            for (std::size_t i = 0; i < size; ++i) {
                cache->guest[At(address + i)] = data[i];
            }
        }
    } device_memory{this};
    struct Scratch {
        std::vector<u8> bytes;
        void resize_destructive(std::size_t size) {
            bytes.resize(size);
        }
        u8* data() {
            return bytes.data();
        }
        operator std::span<const u8>() const {
            return bytes;
        }
    } tmp_buffer;
    mutable std::mutex cpu_read_mutex;
    int cpu_read_ranges{};
    /// docs/draw-path-plan.md 32.188 (native_read_back=trap-early): off here, as the policy's default.
    bool read_back_early = false;
    struct EarlyLanded {
        [[nodiscard]] bool Empty() const {
            return true;
        }
        void Subtract(u64, u64) {}
    } early_landed;

    bool AsyncBufferDownloads() const {
        return true;
    }
    bool IsRegionGpuModified(u64 address, u64 size) const {
        return AnyGpu(address, size);
    }
    bool registered = true; ///< false: the buffer is gone (15.40)
    u64 registered_begin = Base;
    u64 registered_end = Base + Size;
    /// Optional list of explicit registered [begin, end) device ranges; empty uses [registered_begin, registered_end).
    std::vector<std::pair<u64, u64>> registered_ranges;
    bool cache_held_without_asking = false; ///< CpuWrite collects without OnCPUWrite (15.59 case)
    bool IsRegionRegistered(u64 address, u64 size) const {
        if (!registered || size == 0) {
            return false;
        }
        if (!registered_ranges.empty()) {
            for (const auto& [begin, end] : registered_ranges) {
                if (address < end && address + size > begin) {
                    return true;
                }
            }
            return false;
        }
        return address < registered_end && address + size > registered_begin;
    }
    void ClearDownload(u64, u64, VideoCommon::LotCensus::ClearSite = VideoCommon::LotCensus::ClearSite::WriteMemory) {}
    // BC3-B7: the members the extracted writers use. One buffer (the whole stand-in) and an identity GPU mapping.
    static constexpr bool USE_MEMORY_MAPS = true;
    struct Buffer {
        HookCache* cache;
        u64 CpuAddr() const { return Base; }
        u64 SizeBytes() const { return Size; }
        u32 Offset(u64 address) const { return static_cast<u32>(At(address)); }
        bool IsInBounds(u64 address, u64 size) const { return address >= Base && address + size <= Base + Size; }
        u64 getWriteTick() const { return 7; } ///< B2-B2: a write the GPU has not finished (Runtime::IsFree)
        /// FindBuffer's test outside a template is not discarded: the stand-in buffer is usable for every lookup.
        bool IsSparseCompatible() const { return true; }
        void MarkUsage(u64, u64) {}
        void ImmediateDownload(u64 offset, std::span<u8> out) {
            for (std::size_t i = 0; i < out.size(); ++i) {
                out[i] = cache->host[offset + i];
            }
        }
    } the_buffer{this};
    struct SlotBuffers {
        HookCache* cache;
        Buffer& operator[](BufferId) { return cache->the_buffer; }
    } slot_buffers{this};
    struct Channel {
        bool has_deleted_buffers{};
    } channel_state_storage;
    Channel* channel_state = &channel_state_storage;
    /// Identity, except the page a case remapped (10.138 B2a: the service moves a translation after the last check), or
    /// an explicit per-page map (10.223: discontinuous virtual-to-device crossings and unmapped holes).
    struct GpuMemory {
        std::optional<std::pair<GPUVAddr, DAddr>> remapped_page;
        bool use_page_map = false;
        std::vector<std::pair<GPUVAddr, DAddr>> page_map;

        std::optional<DAddr> GpuToCpuAddress(GPUVAddr address) const {
            if (use_page_map) {
                const GPUVAddr vpage = Common::AlignDown(address, Page);
                for (const auto& [gpu_page, dev_page] : page_map) {
                    if (gpu_page == vpage) {
                        return dev_page + (address % Page);
                    }
                }
                return std::nullopt;
            }
            if (remapped_page && address / Page == remapped_page->first / Page) {
                return remapped_page->second + address % Page;
            }
            return address;
        }

        std::size_t DeviceContiguousSize(GPUVAddr address, std::size_t max_size) const {
            const std::optional<DAddr> start = GpuToCpuAddress(address);
            if (!start) {
                return 0;
            }
            std::size_t length = 0;
            while (length < max_size) {
                const GPUVAddr current = address + length;
                const std::optional<DAddr> device = GpuToCpuAddress(current);
                if (!device || *device != *start + length) {
                    break;
                }
                length += Page - (current % Page);
            }
            return std::min(length, max_size);
        }

        boost::container::small_vector<std::pair<GPUVAddr, std::size_t>, 32> GetSubmappedRange(
            GPUVAddr address, std::size_t size) const {
            boost::container::small_vector<std::pair<GPUVAddr, std::size_t>, 32> result;
            std::optional<DAddr> expected_dev;
            while (size != 0) {
                const std::size_t piece = std::min<std::size_t>(size, Page - (address % Page));
                const std::optional<DAddr> dev = GpuToCpuAddress(address);
                if (dev) {
                    if (expected_dev && *expected_dev == *dev && !result.empty()) {
                        result.back().second += piece;
                    } else {
                        result.emplace_back(address, piece);
                    }
                    expected_dev = *dev + piece;
                } else {
                    expected_dev = std::nullopt;
                }
                address += piece;
                size -= piece;
            }
            return result;
        }
    } gpu_memory_storage;
    GpuMemory* gpu_memory = &gpu_memory_storage;
    bool list_copy_producer = false;
    // B2-B2: the members the real FindBuffer, SynchronizeBufferWrites and WriteSyncWaits use. Every page of the stand-in
    // is the one buffer's (id 1).
    static constexpr bool IS_OPENGL = false;
    static constexpr u32 CACHING_PAGEBITS = 16;
    static constexpr std::size_t FIND_PAGE_MEMO_SIZE = 256;
    struct FindPageMemoEntry {
        u64 page{~u64{0}};
        u64 epoch{};
        BufferId buffer_id{};
        DAddr buffer_addr{};
        u64 buffer_size{};
        bool sparse_compatible{};
    };
    std::array<FindPageMemoEntry, FIND_PAGE_MEMO_SIZE> find_page_memo{};
    u64 binding_epoch{1};
    struct PageTable {
        BufferId operator[](u64 page) const {
            return page >= (Base >> CACHING_PAGEBITS) && page <= ((Base + Size - 1) >> CACHING_PAGEBITS) ? BufferId{1}
                                                                                                         : NULL_BUFFER_ID;
        }
    } page_table;
    int buffers_created{};
    BufferId CreateBuffer(u64, u32, bool) {
        ++buffers_created;
        return BufferId{1};
    }
    bool buffer_op_no_gpu_wait = false; ///< B2-B2: BufferCache's field (BeginBufferOpNoGpuWait sets it)
    // 10.138 (B2a): what the run lambda of TryPostedBufferOp calls around the operation.
    void BeginBufferOpNoGpuWait() { buffer_op_no_gpu_wait = true; }
    void EndBufferOpNoGpuWait() { buffer_op_no_gpu_wait = false; }
    void BeginListCopyProducer() { list_copy_producer = true; }
    void EndListCopyProducer() { list_copy_producer = false; }
    int listed_copy_records{};
    bool RecordListedPageCopies() {
        ++listed_copy_records;
        return false;
    }
    BufferId FindBuffer(DAddr device_addr, u32 size, bool sparse_compatible);
    void SynchronizeBufferWrites(Buffer& buffer);
    [[nodiscard]] bool WriteSyncWaits(bool balanced_too) const;
    /// B2-B2: runs at NoteUniformWrite, which DMACopy and DMAClear call before FindBuffer: a change of the settings in the
    /// middle of the operation.
    std::function<void()> on_uniform_write;
    void SynchronizeBuffer(Buffer&, u64, u32) {}
    std::vector<std::pair<u64, u64>> queued_downloads;
    void QueueDownload(u64 address, u64 size) { queued_downloads.emplace_back(address, size); }
    void NoteGpuWrite(u64, u64) {}
    std::vector<u8> immediate_storage;
    std::span<u8> ImmediateBuffer(u64 size) {
        immediate_storage.resize(size);
        return immediate_storage;
    }
    struct StagingRef {
        Buffer* buffer{};
        u64 offset{};
        std::span<u8> mapped_span;
    };
    struct Runtime {
        explicit Runtime(HookCache* cache_) : cache{cache_} {}
        HookCache* cache;
        std::vector<u8> staging_bytes;
        StagingRef DownloadStagingBuffer(u64 size) {
            staging_bytes.assign(size, 0);
            return StagingRef{&cache->the_buffer, 0, std::span<u8>{staging_bytes}};
        }
        /// DMACopy's buffer to buffer copy: the stand-in has one buffer and the bytes are not what is checked.
        void CopyBuffer(Buffer&, Buffer&, const std::array<BufferCopy, 1>&, bool) {}
        /// DownloadBufferMemory's copy to the staging: the host bytes of the ranges, at the offsets the body chose.
        void CopyBuffer(Buffer*, Buffer&, std::span<BufferCopy> copies, bool) {
            for (const BufferCopy& copy : copies) {
                for (u64 i = 0; i < copy.size; ++i) {
                    staging_bytes[copy.dst_offset + i] = cache->host[copy.src_offset + i];
                }
            }
        }
        struct ClearRecord {
            u32 offset{};
            u64 size{};
            u32 value{};
        };
        std::vector<ClearRecord> clears;
        void ClearBuffer(Buffer&, u32 offset, u64 size, u32 value) {
            clears.push_back(ClearRecord{offset, size, value});
        }
        /// B2-B2: the scheduler calls of a write synchronization (none may run inside a buffer operation's scope).
        int finishes{};
        int waits{};
        void Finish() { ++finishes; }
        bool IsFree(u64) const { return false; }
        void Wait(u64) { ++waits; }
    } runtime{this};

    std::vector<std::pair<DAddr, u64>> guest_writes;
    void NoteGuestWrite(DAddr addr, u64 size) { guest_writes.emplace_back(addr, size); }
    /// 9126e6a9 (Lote 1): the CPU write hooks tell the keep table about their range; no stand-in for it here.
    void NoteUniformWrite(DAddr, u64) {
        if (on_uniform_write) {
            on_uniform_write();
        }
    }
    void InlineMemoryImplementation(u64 address, std::size_t size, std::span<const u8> bytes) {
        for (std::size_t i = 0; i < size; ++i) {
            host[At(address + i)] = bytes[i];
        }
    }

    // docs/draw-path-plan.md 32.42 (LW-2): the stand-in has no producer copies. It records the mutations the extracted
    // hooks note (CPU writes over list pages) and serves no snapshot page from a copy.
    std::vector<std::pair<u64, VideoCommon::ListPageCopies::MutationKind>> list_mutations;
    void NoteListPageBufferMutation(DAddr device_addr, u64 size, VideoCommon::ListPageCopies::MutationKind kind) {
        if (gpu_written_registry.MeetsListPages(device_addr, size)) {
            list_mutations.emplace_back(device_addr, kind);
        }
    }
    std::vector<std::pair<u64, const u8*>> list_copy_served; ///< always empty here
    bool ServeListPagesFromCopies() {
        return false;
    }
    bool IsListPageServed(u64) const {
        return false;
    }
    void ReadListBytes(u64 address, u8* destination, u64 size) {
        device_memory.ReadBlockUnsafe(address, destination, size);
    }

    void WriteMemory(DAddr device_addr, u64 size);
    void CachedWriteMemory(DAddr device_addr, u64 size);
    bool InlineMemory(DAddr dest_address, std::size_t copy_size, std::span<const u8> inlined_buffer);
    bool DMAClear(GPUVAddr dst_address, u64 amount, u32 value);
    bool DMACopy(GPUVAddr src_address, GPUVAddr dest_address, u64 amount);
    bool DMAClearDevice(DAddr cpu_dst_address, u64 amount, u32 value);
    bool DMACopyDevice(DAddr cpu_src_address, DAddr cpu_dest_address, u64 amount);
    u64 DownloadBufferMemory(Buffer& buffer, DAddr device_addr, u64 size);
    bool OnCPUWrite(DAddr device_addr, u64 size);
    void NoteCpuWriteApplied(DAddr device_addr, u64 size);
    u32 RegisterGpuWrittenListPages(std::span<const VideoCommon::GpuWrittenList::Chunk> chunks);
    VideoCommon::GpuWrittenList::EntryRead ReadGpuWrittenList(std::span<const VideoCommon::GpuWrittenList::Chunk> chunks,
                                                              std::span<const u8> submitted, std::span<u8> out);
    u64 SnapshotGpuWrittenLists(u64 epoch, VideoCommon::GpuWrittenList::ListSnapshot& snapshot);
    std::mutex mutex;
    /// BufferCache::DownloadMemory: what is still GPU-modified goes to guest memory.
    u64 DownloadMemory(u64 address, u64 size) {
        return Download(address, size);
    }

    // The test's side.
    /// A GPU write under a mark: the host bytes, GPU-modified, recorded (as MarkWrittenBuffer -> NoteGpuWrite).
    void GpuWrite(u64 address, std::vector<u8> bytes, u64 mark_address, u64 mark_size) {
        for (u64 i = 0; i < bytes.size(); ++i) {
            host[At(address + i)] = bytes[i];
        }
        for (u64 i = 0; i < mark_size; ++i) {
            gpu_mod[At(mark_address + i)] = true;
        }
        gpu_written_registry.NoteWrite(mark_address, mark_size);
    }
    /// A download (a flush, a CPU read, the positive read): GPU-modified bytes go to guest memory.
    u64 Download(u64 address, u64 size) {
        u64 bytes = 0;
        for (u64 i = 0; i < size; ++i) {
            if (gpu_mod[At(address + i)]) {
                guest[At(address + i)] = host[At(address + i)];
                gpu_mod[At(address + i)] = false;
                ++bytes;
            }
        }
        return bytes;
    }
    /// The guest's CPU writes the bytes; the memory layer asks OnCPUWrite (the real one) and, when it holds the notice,
    /// collects the write in the dirty manager. Returns whether it held.
    bool CpuWrite(Core::GPUDirtyMemoryManager& manager, u64 address, std::vector<u8> bytes) {
        for (u64 i = 0; i < bytes.size(); ++i) {
            guest[At(address + i)] = bytes[i];
        }
        // held_write_answer=lock: a write on the page this core last had held is collected without asking (memory.cpp).
        const bool held = cache_held_without_asking || OnCPUWrite(address, bytes.size());
        if (held) {
            manager.Collect(address, bytes.size());
        }
        VideoCommon::CompleteGuestCpuWrite(); // the memory layer's completion; the store is already in (15.66)
        return held;
    }
    /// The order of Memory::Impl (core/memory.cpp) for a write on a rasterizer page: the notice first
    /// (HandleRasterizerWrite asks the real OnCPUWrite and collects a held one), then the store, then the completion
    /// the memory layer signals after it. `between` is what another thread (the front) does after the notice and
    /// before the store lands.
    template <typename Between>
    bool CpuWriteNoticeFirst(Core::GPUDirtyMemoryManager& manager, u64 address, std::vector<u8> bytes,
                             Between&& between) {
        const bool held = OnCPUWrite(address, bytes.size());
        if (held) {
            manager.Collect(address, bytes.size());
        }
        between();
        for (u64 i = 0; i < bytes.size(); ++i) {
            guest[At(address + i)] = bytes[i];
        }
        VideoCommon::CompleteGuestCpuWrite();
        return held;
    }
    /// The same order with held_write_answer=mirror (15.68): the real mirror answers "held" with no lock, so OnCPUWrite
    /// is not asked; `between` runs after that answer and before the notice is collected, then the store and the
    /// completion of memory.cpp. Returns whether the mirror held (false: the stand-in stops, nothing written).
    template <typename Between>
    bool CpuWriteMirrorFirst(Core::GPUDirtyMemoryManager& manager, u64 address, std::vector<u8> bytes,
                             Between&& between) {
        if (!held_write_mirror->AnswerHeld(address, bytes.size())) {
            return false;
        }
        between();
        manager.Collect(address, bytes.size());
        for (u64 i = 0; i < bytes.size(); ++i) {
            guest[At(address + i)] = bytes[i];
        }
        VideoCommon::CompleteGuestCpuWrite();
        return true;
    }
    /// InvalidateGPUCache: Gather, then CachedWriteMemory for each range (OnCachedWrites).
    std::vector<std::pair<u64, u64>> ApplyHeld(Core::GPUDirtyMemoryManager& manager) {
        std::vector<std::pair<u64, u64>> ranges;
        std::function<void(PAddr, std::size_t)> callback = [&](PAddr address, std::size_t size) {
            ranges.emplace_back(address, size);
        };
        manager.Gather(callback);
        for (const auto& [address, size] : ranges) {
            CachedWriteMemory(address, size);
        }
        return ranges;
    }
    std::vector<std::pair<u64, u64>> Provenance(u64 address, u64 size) const {
        std::vector<std::pair<u64, u64>> out;
        gpu_written_registry.ForEachGpuWritten(address, size, [&](u64 start, u64 end) { out.emplace_back(start, end); });
        return out;
    }
    std::vector<u8> Snapshot(u64 address, u64 size) const {
        return {guest.begin() + static_cast<std::ptrdiff_t>(At(address)),
                guest.begin() + static_cast<std::ptrdiff_t>(At(address) + size)};
    }
    /// BufferCache::ReadGpuWrittenList: list pages, the download, the composition.
    std::vector<u8> Read(u64 address, u64 size, const std::vector<u8>& submitted) {
        const L::Chunk chunk{0, address, size};
        gpu_written_registry.RegisterListPages(std::span<const L::Chunk>{&chunk, 1});
        Download(address, size);
        std::vector<u8> out(size);
        L::Compose(
            out, submitted, std::span<const L::Chunk>{&chunk, 1},
            [this](u64 a, u64 s, auto&& func) { gpu_written_registry.ForEachGpuWritten(a, s, func); },
            [this](u64 a, u8* d, u64 s) { device_memory.ReadBlockUnsafe(a, d, s); });
        return out;
    }
    void RegisterListPage(u64 page) {
        const L::Chunk chunk{0, page, 8};
        gpu_written_registry.RegisterListPages(std::span<const L::Chunk>{&chunk, 1});
    }
};

using Ranges = std::vector<std::pair<u64, u64>>;

/// The rasterizer around the positive read (15.44): the real RasterizerVulkan::ReadGpuWrittenList, with a stand-in for
/// Tegra::GPU whose InvalidateGPUCache gathers the dirty manager and applies each range as OnCachedWrites does (the
/// cache's lock, CachedWriteMemory). It fails a check, instead of deadlocking, when called with the lock held.
struct HookRasterizer {
    struct Gpu {
        HookCache& cache;
        Core::GPUDirtyMemoryManager& manager;
        u64 applications{};
        Ranges applied;
        void InvalidateGPUCache() {
            ++applications;
            const bool lock_free = cache.mutex.try_lock();
            CHECK(lock_free); // OnCachedWrites takes the cache's lock: the caller must not hold it
            if (!lock_free) {
                return;
            }
            std::function<void(PAddr, std::size_t)> callback = [&](PAddr address, std::size_t size) {
                applied.emplace_back(address, size);
                cache.CachedWriteMemory(address, size);
            };
            manager.Gather(callback);
            cache.mutex.unlock();
        }
    };
    HookCache& buffer_cache;
    Gpu gpu;

    void CatchUpRender(VideoCommon::RenderView::CatchUpSite) {}

    HookRasterizer(HookCache& cache, Core::GPUDirtyMemoryManager& manager) : buffer_cache{cache}, gpu{cache, manager, 0, {}} {}

    std::optional<VideoCommon::GpuWrittenList::EntryRead> ReadGpuWrittenList(
        std::span<const VideoCommon::GpuWrittenList::Chunk> chunks, std::span<const u8> submitted, std::span<u8> out);
    std::optional<VideoCommon::GpuWrittenList::SnapshotTaken> TakeGpuWrittenListSnapshot(
        std::span<const VideoCommon::GpuWrittenList::Chunk> chunks, u64 epoch,
        VideoCommon::GpuWrittenList::ListSnapshot& snapshot);

    /// The positive read of one entry at [address, + size).
    std::vector<u8> Read(u64 address, u64 size, const std::vector<u8>& submitted, u32* new_pages = nullptr) {
        const L::Chunk chunk{0, address, size};
        std::vector<u8> out(size);
        const auto read = ReadGpuWrittenList(std::span<const L::Chunk>{&chunk, 1}, submitted, out);
        REQUIRE(read.has_value());
        if (new_pages) {
            *new_pages = read->new_list_pages;
        }
        return out;
    }
};

/// BC3-B7: the same cache with the platform without memory maps, so that DownloadBufferMemory runs its other branch.
struct HookCacheImmediate : HookCache {
    static constexpr bool USE_MEMORY_MAPS = false;
    u64 DownloadBufferMemory(Buffer& buffer, DAddr device_addr, u64 size);
};

namespace DrawSides = VideoCommon::DrawSides; // the extracted hooks are spelled inside namespace VideoCommon
#include "cache_hooks_extracted.inc"

} // namespace

TEST_CASE("cache hooks: a preservation without a CPU write keeps the provenance (CL-B9, the counterexample of 15.35)",
          "[gpu-written-hooks]") {
    // Page already a list page; A0 submitted; the GPU produces A1 under a mark; a flush downloads A1; the preserving
    // invalidation (OnCacheInvalidation, or TryCacheInvalidation on a clean region) calls WriteMemory. No CPU write: the
    // entry takes A1.
    HookCache c;
    const u64 page = HookCache::Base;
    const u64 command = page + 0x30;
    c.guest[HookCache::At(command)] = c.host[HookCache::At(command)] = 0xA0;
    c.RegisterListPage(page);
    const auto submitted = c.Snapshot(command, 4);
    c.GpuWrite(command, {0xA1}, page, Page);
    c.Download(page, Page);
    c.WriteMemory(command, 4);
    CHECK(c.Provenance(page, Page) == Ranges{{page, page + Page}});
    CHECK(c.Read(command, 4, submitted)[0] == 0xA1);
}

TEST_CASE("cache hooks: a CPU write OnCPUWrite does not hold retires the whole words of its exact range (15.36 (a))",
          "[gpu-written-hooks]") {
    for (const auto grain : {Core::DirtyGrain::B4, Core::DirtyGrain::B64}) {
        INFO("grain " << (grain == Core::DirtyGrain::B4 ? 4 : 64));
        HookCache c;
        Core::GPUDirtyMemoryManager manager{grain, false};
        const u64 page = HookCache::Base;
        const u64 command = page + 0x30;
        c.RegisterListPage(page);
        c.GpuWrite(command, {0x61, 0, 0, 0, 0x62}, page, Page);
        c.GpuWrite(page + 0x40, {0x71}, page, Page);
        c.Download(page, Page); // the bytes are no longer GPU-modified: the notices are not held
        const auto submitted = c.Snapshot(command, 0x14);
        REQUIRE_FALSE(c.CpuWrite(manager, command, {0xA1, 0xA1, 0xA1, 0xA1, 0xA2, 0xA2, 0xA2, 0xA2}));
        REQUIRE_FALSE(c.CpuWrite(manager, page + 0x41, {0xB1, 0xB2})); // inside the word 0x40
        CHECK(c.Provenance(page, Page) == Ranges{{page, command}, {command + 8, page + Page}});
        CHECK(c.ApplyHeld(manager).empty());
        const auto words = c.Read(command, 0x14, submitted);
        CHECK(words[0] == 0x61);
        CHECK(words[4] == 0x62);
        CHECK(words[0x10] == 0x71);
        CHECK(words[0x11] == 0xB1);
        CHECK(words[0x12] == 0xB2);
        CHECK(VideoCommon::BackStats::shared.gpu_lists.cpu_reuse.load() != 0);
        // LW-2 (32.42): each applied CPU write over the list page reaches the producer copies as a CPU mutation.
        REQUIRE(c.list_mutations.size() >= 2);
        CHECK(c.list_mutations[0] == std::pair{command, VideoCommon::ListPageCopies::MutationKind::Cpu});
        CHECK(std::ranges::any_of(c.list_mutations, [&](const auto& m) { return m.first == page + 0x41; }));
    }
}

TEST_CASE("cache hooks: held CPU writes retire the words of the applied range, through Collect and Gather (15.36 (b))",
          "[gpu-written-hooks]") {
    // The page is GPU-modified (not downloaded): the notices are held, nothing leaves at the notice, and the application
    // retires the range as the collector rounded it: the word (grain 4) or the 64 bytes (grain 64), for a whole write
    // and for a partial one. The neighbours stay.
    struct Expect {
        Core::DirtyGrain grain;
        Ranges applied;
        Ranges provenance;
    };
    const u64 page = HookCache::Base;
    const Expect cases[] = {
        {Core::DirtyGrain::B4,
         {{page + 0x30, 4}, {page + 0x50, 4}},
         {{page, page + 0x30}, {page + 0x34, page + 0x50}, {page + 0x54, page + Page}}},
        {Core::DirtyGrain::B64, {{page, 0x80}}, {{page + 0x80, page + Page}}}, // the collector joins the two grains
    };
    for (const Expect& expect : cases) {
        INFO("grain " << (expect.grain == Core::DirtyGrain::B4 ? 4 : 64));
        HookCache c;
        Core::GPUDirtyMemoryManager manager{expect.grain, false};
        for (u64 i = 0; i < Page; ++i) {
            c.guest[i] = static_cast<u8>(0x10 + (i & 0x3F));
        }
        c.RegisterListPage(page);
        std::vector<u8> gpu_bytes(0x80);
        for (u64 i = 0; i < gpu_bytes.size(); ++i) {
            gpu_bytes[i] = static_cast<u8>(0x80 + i);
        }
        c.GpuWrite(page, gpu_bytes, page, Page);
        const auto submitted = c.Snapshot(page, 0x80);
        REQUIRE(c.CpuWrite(manager, page + 0x30, {0xC0, 0xC1, 0xC2, 0xC3})); // a whole word
        REQUIRE(c.CpuWrite(manager, page + 0x51, {0xD1}));                   // a partial one
        // Held: nothing leaves at the notice.
        CHECK(c.Provenance(page, Page) == Ranges{{page, page + Page}});
        const auto applied = c.ApplyHeld(manager);
        CHECK(applied == expect.applied);
        CHECK(c.guest_writes == expect.applied);
        CHECK(c.Provenance(page, Page) == expect.provenance);
        // The composition: retired bytes from the submission, the others from memory after the download.
        const auto words = c.Read(page, 0x80, submitted);
        std::vector<u8> expected(0x80);
        for (u64 i = 0; i < 0x80; ++i) {
            bool gpu = false;
            for (const auto& [start, end] : expect.provenance) {
                gpu = gpu || (page + i >= start && page + i < end);
            }
            expected[i] = gpu ? c.guest[i] : submitted[i];
        }
        CHECK(words == expected);
        CHECK(words[0x30] == submitted[0x30]);
        CHECK(words[0x51] == submitted[0x51]);
    }
}

TEST_CASE("cache hooks: a held notice applied after a download retires once, through the delegation (CL-D16)",
          "[gpu-written-hooks]") {
    // Between the notice and its application a download leaves the page without GPU-modified bytes: CachedWriteMemory
    // delegates to WriteMemory, and the retirement happens anyway (before the delegation), once.
    HookCache c;
    Core::GPUDirtyMemoryManager manager{Core::DirtyGrain::B4, false};
    const u64 page = HookCache::Base;
    c.RegisterListPage(page);
    c.GpuWrite(page + 0x30, {0x61}, page, Page);
    REQUIRE(c.CpuWrite(manager, page + 0x30, {0xC0, 0xC1, 0xC2, 0xC3}));
    c.Download(page, Page);
    REQUIRE_FALSE(c.IsRegionGpuModified(page, Page));
    CHECK(c.ApplyHeld(manager) == Ranges{{page + 0x30, 4}});
    CHECK(c.Provenance(page, Page) == Ranges{{page, page + 0x30}, {page + 0x34, page + Page}});
    CHECK(c.cpu_mod[0x30]); // the delegation marked it CPU-modified
}

TEST_CASE("cache hooks: with the policy off nothing is retired", "[gpu-written-hooks]") {
    HookCache c;
    Core::GPUDirtyMemoryManager manager{Core::DirtyGrain::B4, false};
    const u64 page = HookCache::Base;
    c.RegisterListPage(page);
    c.GpuWrite(page, {0x61}, page, Page);
    c.Download(page, Page);
    c.gpu_written_lists = false;
    REQUIRE_FALSE(c.CpuWrite(manager, page, {0xA1, 0xA1, 0xA1, 0xA1}));
    CHECK(c.Provenance(page, Page) == Ranges{{page, page + Page}});
}

TEST_CASE("cache hooks: the statistics count and time only the applied CPU writes that meet a list page (CL-D14)",
          "[gpu-written-hooks]") {
    namespace BackStats = VideoCommon::BackStats;
    auto& lists = BackStats::shared.gpu_lists;
    const auto reset = [&] {
        lists.retire_searches = 0;
        lists.retire_removed = 0;
        lists.retire_ticks = 0;
    };
    reset();
    HookCache c;
    Core::GPUDirtyMemoryManager manager{Core::DirtyGrain::B4, false};
    const u64 page = HookCache::Base;
    c.GpuWrite(page, {0x61}, page, 0x40);
    c.GpuWrite(page + 2 * Page, {0x62}, page + 2 * Page, 0x40);
    c.Download(page, 4 * Page);
    c.RegisterListPage(page);
    // Outside the list page: neither counted nor timed.
    REQUIRE_FALSE(c.CpuWrite(manager, page + 2 * Page, {0xA1, 0xA1, 0xA1, 0xA1}));
    CHECK(lists.retire_searches.load() == 0);
    CHECK(lists.retire_ticks.load() == 0);
    // On the list page, bytes the GPU did not write: searched, nothing retired.
    REQUIRE_FALSE(c.CpuWrite(manager, page + 0x100, {0xB1, 0xB1, 0xB1, 0xB1}));
    CHECK(lists.retire_searches.load() == 1);
    CHECK(lists.retire_removed.load() == 0);
    CHECK(lists.retire_ticks.load() != 0);
    // Over GPU words: searched and retired.
    REQUIRE_FALSE(c.CpuWrite(manager, page, {0xC1, 0xC1, 0xC1, 0xC1}));
    CHECK(lists.retire_searches.load() == 2);
    CHECK(lists.retire_removed.load() == 1);
    // With the statistics off the retirement still happens, uncounted.
    BackStats::enabled = false;
    REQUIRE_FALSE(c.CpuWrite(manager, page + 4, {0xD1, 0xD1, 0xD1, 0xD1}));
    BackStats::enabled = true;
    CHECK(lists.retire_searches.load() == 2);
    CHECK(c.Provenance(page, Page) == Ranges{{page + 8, page + 0x40}});
}

TEST_CASE("cache hooks: a CPU write over a region with no buffer retires too (15.40)", "[gpu-written-hooks]") {
    // The list page kept its provenance after its buffer went; the entry was submitted with the GPU's word; the CPU then
    // writes over a region the cache no longer registers. Not held: the entry takes the word from the submission.
    HookCache c;
    Core::GPUDirtyMemoryManager manager{Core::DirtyGrain::B4, false};
    const u64 page = HookCache::Base;
    const u64 command = page + 0x30;
    c.RegisterListPage(page);
    c.GpuWrite(command, {0x61}, page, Page);
    c.Download(page, Page);
    const auto submitted = c.Snapshot(command, 8);
    c.registered = false;
    REQUIRE_FALSE(c.CpuWrite(manager, command, {0xA1, 0xA1, 0xA1, 0xA1}));
    CHECK(c.Provenance(page, Page) == Ranges{{page, command}, {command + 4, page + Page}});
    CHECK(c.Read(command, 8, submitted)[0] == 0x61);
}

TEST_CASE("cache hooks: the positive read applies held CPU writes before the download, on a known page (15.42)",
          "[gpu-written-hooks]") {
    // A list page modified by the GPU (not downloaded); the entry submitted with A0; the CPU writes A1 after the
    // submission, held (guest memory already has A1). The positive read applies it first: guest memory ends with A1
    // (the download does not put the GPU's older copy over it) and the entry takes A0 from the copy in that word.
    for (const auto grain : {Core::DirtyGrain::B4, Core::DirtyGrain::B64}) {
        INFO("grain " << (grain == Core::DirtyGrain::B4 ? 4 : 64));
        HookCache c;
        Core::GPUDirtyMemoryManager manager{grain, false};
        HookRasterizer rasterizer{c, manager};
        const u64 page = HookCache::Base;
        const u64 command = page + 0x30;
        c.RegisterListPage(page); // known from an earlier entry
        c.guest[HookCache::At(command)] = 0xA0;
        c.GpuWrite(command + 0x40, {0x61}, page, Page); // the GPU's word elsewhere on the page; host[command] stale
        c.host[HookCache::At(command)] = 0x55;
        const auto submitted = c.Snapshot(command, 0x48);
        REQUIRE(c.CpuWrite(manager, command, {0xA1, 0xA1, 0xA1, 0xA1}));
        u32 new_pages = 9;
        const auto words = rasterizer.Read(command, 0x48, submitted, &new_pages);
        CHECK(rasterizer.gpu.applications == 1);
        CHECK(c.guest[HookCache::At(command)] == 0xA1); // A1 kept in guest memory
        CHECK(words[0] == 0xA0);                         // the copy in the retired word
        CHECK(words[0x40] == 0x61);                      // the GPU's word from memory
        CHECK(new_pages == 0);
    }
}

TEST_CASE("cache hooks: the first positive read of a page registers it before applying, and retires as a known page "
          "(15.44, CL-D18)",
          "[gpu-written-hooks]") {
    HookCache c;
    Core::GPUDirtyMemoryManager manager{Core::DirtyGrain::B4, false};
    HookRasterizer rasterizer{c, manager};
    const u64 page = HookCache::Base;
    const u64 command = page + 0x30;
    c.guest[HookCache::At(command)] = 0xA0;
    c.GpuWrite(command + 0x40, {0x61}, page, Page);
    c.host[HookCache::At(command)] = 0x55;
    const auto submitted = c.Snapshot(command, 0x48);
    REQUIRE(c.CpuWrite(manager, command, {0xA1, 0xA1, 0xA1, 0xA1}));
    REQUIRE_FALSE(c.gpu_written_registry.IsListPage(page)); // not a list page yet
    u32 new_pages = 0;
    const auto words = rasterizer.Read(command, 0x48, submitted, &new_pages);
    CHECK(new_pages == 1);
    CHECK(rasterizer.gpu.applied == Ranges{{command, 4}});
    CHECK(c.guest[HookCache::At(command)] == 0xA1);
    CHECK(words[0] == 0xA0);
    CHECK(words[0x40] == 0x61);
}

TEST_CASE("cache hooks: a positive read with nothing held applies an empty lot and composes as before",
          "[gpu-written-hooks]") {
    // The controls of CL-B9: no CPU write, the GPU's word comes from memory after the download.
    HookCache c;
    Core::GPUDirtyMemoryManager manager{Core::DirtyGrain::B4, false};
    HookRasterizer rasterizer{c, manager};
    const u64 page = HookCache::Base;
    const u64 command = page + 0x30;
    c.guest[HookCache::At(command)] = 0xA0;
    const auto submitted = c.Snapshot(command, 4);
    c.GpuWrite(command, {0xA1}, page, Page);
    const auto words = rasterizer.Read(command, 4, submitted);
    CHECK(rasterizer.gpu.applications == 1);
    CHECK(rasterizer.gpu.applied.empty());
    CHECK(VideoCommon::BackStats::shared.gpu_lists.apply_ticks.load() != 0); // timed with the statistics on
    CHECK(words[0] == 0xA1);
    CHECK(c.Provenance(page, Page) == Ranges{{page, page + Page}});
}

TEST_CASE("cache hooks: the pages of a positive read leave the held-write mirror before they become list pages "
          "(draw path plan 11)",
          "[gpu-written-hooks]") {
    // Only with the policy at mirror there is an object; a bit already set on the page goes, a later GPU mark never
    // sets it again (a list page is answered under the lock: the counter of 15.13 step 6(iv) stays exact).
    for (const bool mirror_on : {false, true}) {
        INFO("mirror " << mirror_on);
        HookCache c;
        if (mirror_on) {
            c.held_write_mirror = std::make_unique<VideoCommon::HeldWriteMirror>();
        }
        const u64 page = HookCache::Base;
        const u64 other = page + 2 * Page;
        const auto page_index = [](u64 address) { return address / Page; };
        if (mirror_on) {
            c.held_write_mirror->Registered(page, 4 * Page);
            for (const u64 address : {page, other}) {
                c.held_write_mirror->NoteGpuModified(page_index(address) / 64, u64{1} << (page_index(address) % 64));
            }
            REQUIRE(c.held_write_mirror->AllHeld(page, Page));
            REQUIRE(c.held_write_mirror->AllHeld(other, Page));
        }
        const std::vector<VideoCommon::GpuWrittenList::Chunk> chunks{
            {.offset = 0, .device = page + 0x30, .size = 0x48}};
        CHECK(c.RegisterGpuWrittenListPages(chunks) == 1);
        if (mirror_on) {
            CHECK_FALSE(c.held_write_mirror->AllHeld(page, Page));
            CHECK(c.held_write_mirror->AllHeld(other, Page)); // another page keeps its bit
            c.held_write_mirror->NoteGpuModified(page_index(page) / 64, u64{1} << (page_index(page) % 64));
            CHECK_FALSE(c.held_write_mirror->AllHeld(page, Page));
        }
        CHECK(c.gpu_written_registry.IsListPage(page));
    }
}

// docs/gpu-produced-data-plan.md 15.59 (LW-1): the front's snapshot through the real SnapshotGpuWrittenLists and
// RasterizerVulkan::TakeGpuWrittenListSnapshot, and the CPU-overwrite generation the real hooks bump.
namespace {
u64 Generation() {
    return VideoCommon::GpuWrittenList::CpuOverwriteGeneration();
}
} // namespace

TEST_CASE("cache hooks: the snapshot downloads every list page and composes as the positive read (15.59)",
          "[gpu-written-hooks]") {
    HookCache c;
    Core::GPUDirtyMemoryManager manager{Core::DirtyGrain::B4, false};
    HookRasterizer rasterizer{c, manager};
    const u64 first = HookCache::Base;
    const u64 second = HookCache::Base + 2 * Page;
    c.RegisterListPage(second); // known from an earlier entry
    c.guest[HookCache::At(first + 0x10)] = 0xA0;
    c.guest[HookCache::At(second + 0x10)] = 0xB0;
    const auto first_submitted = c.Snapshot(first + 0x10, 4);
    const auto second_submitted = c.Snapshot(second + 0x10, 4);
    c.GpuWrite(first + 0x10, {0xA1, 0xA2}, first + 0x10, 2);
    c.GpuWrite(second + 0x11, {0xB1}, second + 0x11, 1);
    VideoCommon::GpuWrittenList::ListSnapshot snapshot;
    const VideoCommon::GpuWrittenList::Chunk chunk{0, first + 0x10, 4};
    const auto taken = rasterizer.TakeGpuWrittenListSnapshot(std::span{&chunk, 1}, 5, snapshot);
    REQUIRE(taken.has_value());
    CHECK(taken->new_list_pages == 1);
    CHECK(taken->downloaded_bytes == 3); // the other list page too
    CHECK(rasterizer.gpu.applications == 1);
    CHECK(snapshot.Epoch() == 5);
    CHECK(snapshot.Generation() == Generation());
    CHECK(snapshot.CopiedBytes() == 3);
    CHECK(snapshot.Pages() == 2);
    // The entry on the other list page, from the snapshot, equals the positive read of it.
    const VideoCommon::GpuWrittenList::Chunk other{0, second + 0x10, 4};
    REQUIRE(snapshot.Decide(5, Generation(), std::span{&other, 1}) == VideoCommon::GpuWrittenList::SnapshotReason::Use);
    std::vector<u8> out(4);
    CHECK(snapshot.ComposeFrom(out, second_submitted, std::span{&other, 1}).missed_bytes == 0);
    CHECK(out == std::vector<u8>{0xB0, 0xB1, 0, 0});
    CHECK(out == rasterizer.Read(second + 0x10, 4, second_submitted));
    std::vector<u8> mine(4);
    snapshot.ComposeFrom(mine, first_submitted, std::span{&chunk, 1});
    CHECK(mine == std::vector<u8>{0xA1, 0xA2, 0, 0});
    // A page that is not a list page is outside.
    const VideoCommon::GpuWrittenList::Chunk outside{0, HookCache::Base + Page + 0x10, 4};
    CHECK(snapshot.Decide(5, Generation(), std::span{&outside, 1}) ==
          VideoCommon::GpuWrittenList::SnapshotReason::PageOutside);
}

TEST_CASE("cache hooks: a CPU write over GPU words of a list page moves the generation, elsewhere it does not (15.59)",
          "[gpu-written-hooks]") {
    HookCache c;
    Core::GPUDirtyMemoryManager manager{Core::DirtyGrain::B4, false};
    const u64 page = HookCache::Base;
    c.RegisterListPage(page);
    c.GpuWrite(page + 0x40, {1, 2, 3, 4}, page + 0x40, 4);
    c.Download(page, Page);
    // Not over the GPU's words, and on a page that is not a list page: nothing.
    u64 before = Generation();
    c.CpuWrite(manager, page + 0x80, {9, 9, 9, 9});
    c.CpuWrite(manager, page + Page + 0x40, {9, 9, 9, 9});
    c.ApplyHeld(manager);
    CHECK(Generation() == before);
    // Over them, not held: OnCPUWrite's count and the retirement.
    REQUIRE_FALSE(c.CpuWrite(manager, page + 0x40, {7, 7}));
    CHECK(Generation() > before);
    // An invalidation over the remaining GPU words (WriteMemory without OnCPUWrite: a service, an engine, an unmap).
    before = Generation();
    c.WriteMemory(page + 0x42, 2);
    CHECK(Generation() > before);
    // Over GPU words still to download: OnCPUWrite holds it and counts it at once, before any application.
    c.GpuWrite(page + 0x200, {5, 5, 5, 5}, page + 0x200, 4);
    before = Generation();
    REQUIRE(c.CpuWrite(manager, page + 0x200, {6, 6, 6, 6}));
    CHECK(Generation() > before);
    c.ApplyHeld(manager);
    // A held write applied later (held_write_answer=lock skips OnCPUWrite on the page a core last had held): the
    // retirement at the application moves it, with the statistics on and off.
    for (const bool statistics : {true, false}) {
        INFO("statistics " << statistics);
        VideoCommon::BackStats::enabled = statistics;
        c.GpuWrite(page + 0x100, {5, 5, 5, 5}, page + 0x100, 4);
        before = Generation();
        c.cache_held_without_asking = true;
        c.CpuWrite(manager, page + 0x100, {6, 6, 6, 6});
        c.cache_held_without_asking = false;
        CHECK(Generation() == before);
        c.ApplyHeld(manager);
        CHECK(Generation() > before);
    }
    VideoCommon::BackStats::enabled = true;
    // With the policy off nothing moves.
    c.gpu_written_lists = false;
    before = Generation();
    c.WriteMemory(page + 0x40, 0x100);
    c.CpuWrite(manager, page + 0x40, {8, 8, 8, 8});
    c.ApplyHeld(manager);
    CHECK(Generation() == before);
}

TEST_CASE("cache hooks: held writes applied while the snapshot is taken are in it, not a reason to take it again "
          "(15.59)",
          "[gpu-written-hooks]") {
    HookCache c;
    Core::GPUDirtyMemoryManager manager{Core::DirtyGrain::B4, false};
    HookRasterizer rasterizer{c, manager};
    const u64 page = HookCache::Base;
    const u64 command = page + 0x30;
    c.RegisterListPage(page);
    c.guest[HookCache::At(command)] = 0xA0;
    const auto submitted = c.Snapshot(command, 8);
    c.GpuWrite(command, {0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68}, command, 8);
    c.Download(page, Page);
    c.GpuWrite(command, {0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78}, command, 8); // dirty again
    REQUIRE(c.CpuWrite(manager, command, {0xA1, 0xA1, 0xA1, 0xA1}));                  // held
    VideoCommon::GpuWrittenList::ListSnapshot snapshot;
    const VideoCommon::GpuWrittenList::Chunk chunk{0, command, 8};
    REQUIRE(rasterizer.TakeGpuWrittenListSnapshot(std::span{&chunk, 1}, 1, snapshot).has_value());
    CHECK(rasterizer.gpu.applied == Ranges{{command, 4}});
    CHECK(snapshot.Decide(1, Generation(), std::span{&chunk, 1}) == VideoCommon::GpuWrittenList::SnapshotReason::Use);
    std::vector<u8> out(8);
    snapshot.ComposeFrom(out, submitted, std::span{&chunk, 1});
    CHECK(out == rasterizer.Read(command, 8, submitted));
    CHECK(out[0] == 0xA0); // the retired word: the copy
}

TEST_CASE("cache hooks: a snapshot taken between the notice of a partial CPU write and its store is not used after the "
          "store (15.66, LW-B1)",
          "[gpu-written-hooks]") {
    // memory.cpp notifies before the store: OnCPUWrite moves the generation, the partial word keeps its provenance, and
    // the front can take the snapshot in that window (old byte, new generation). Once the store has landed, the next
    // entry of the same cut must not be composed from that snapshot. Not held (the page was downloaded) and held (the
    // GPU word still to download; the snapshot applies the collected notice before the store too, and the notice moved
    // the generation all the same).
    for (const bool held : {false, true}) {
        INFO("held " << held);
        HookCache c;
        Core::GPUDirtyMemoryManager manager{Core::DirtyGrain::B4, false};
        HookRasterizer rasterizer{c, manager};
        const u64 page = HookCache::Base;
        const u64 command = page + 0x30;
        c.RegisterListPage(page);
        c.guest[HookCache::At(command)] = 0xA0;
        const auto submitted = c.Snapshot(command, 8);
        c.GpuWrite(command, {0x61, 0x62, 0x63, 0x64}, command, 4);
        if (!held) {
            c.Download(page, Page);
        }
        VideoCommon::GpuWrittenList::ListSnapshot snapshot;
        const VideoCommon::GpuWrittenList::Chunk chunk{0, command, 8};
        const bool was_held = c.CpuWriteNoticeFirst(manager, command + 1, {0xC1}, [&] {
            REQUIRE(rasterizer.TakeGpuWrittenListSnapshot(std::span{&chunk, 1}, 1, snapshot).has_value());
        });
        CHECK(was_held == held);
        const auto drained = rasterizer.Read(command, 8, submitted);
        if (!held) {
            // The partial word keeps its provenance (15.36): it still comes from memory, now with the CPU's byte.
            CHECK(c.Provenance(command, 4) == Ranges{{command, command + 4}});
            CHECK(drained[1] == 0xC1);
        } else {
            // Held, the application retires the word as the collector rounded it (grain 4): the entry takes the copy.
            CHECK(c.Provenance(command, 4).empty());
            CHECK(drained[1] == submitted[1]);
        }
        // The same cut, after the store: the snapshot holds the old byte and must not answer.
        const auto reason = snapshot.Decide(1, Generation(), std::span{&chunk, 1});
        CHECK(reason == VideoCommon::GpuWrittenList::SnapshotReason::CpuGeneration);
        if (reason == VideoCommon::GpuWrittenList::SnapshotReason::Use) {
            std::vector<u8> out(8);
            snapshot.ComposeFrom(out, submitted, std::span{&chunk, 1});
            CHECK(out == drained);
        }
        // The retake has the store.
        REQUIRE(rasterizer.TakeGpuWrittenListSnapshot(std::span{&chunk, 1}, 1, snapshot).has_value());
        REQUIRE(snapshot.Decide(1, Generation(), std::span{&chunk, 1}) ==
                VideoCommon::GpuWrittenList::SnapshotReason::Use);
        std::vector<u8> out(8);
        snapshot.ComposeFrom(out, submitted, std::span{&chunk, 1});
        CHECK(out == drained);
    }
}

TEST_CASE("cache hooks: a snapshot taken between the mirror's held answer and the store is not used after the store "
          "(15.68, LW-B1, held_write_answer=mirror)",
          "[gpu-written-hooks]") {
    // The reviewer's order on the default path: the guest's mirror answers "held" (no OnCPUWrite, no notice bump); the
    // front registers the page as a list page, applies the held notices it has (none yet) and takes the snapshot; then
    // the guest collects its notice and stores. The next entry of the same cut must not be composed from that snapshot.
    // Without a registration in between, the same held write leaves the generation alone (only list pages pay).
    for (const bool registered_between : {true, false}) {
        INFO("registered between " << registered_between);
        HookCache c;
        Core::GPUDirtyMemoryManager manager{Core::DirtyGrain::B4, false};
        HookRasterizer rasterizer{c, manager};
        const u64 page = HookCache::Base;
        const u64 command = page + 0x30;
        c.held_write_mirror = std::make_unique<VideoCommon::HeldWriteMirror>();
        c.held_write_mirror->Registered(page, HookCache::Size);
        const u64 index = page / Page;
        c.held_write_mirror->NoteGpuModified(index / 64, u64{1} << (index % 64));
        c.guest[HookCache::At(command)] = 0xA0;
        const auto submitted = c.Snapshot(command, 8);
        c.GpuWrite(command, {0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68}, command, 8); // GPU-modified: held
        VideoCommon::GpuWrittenList::ListSnapshot snapshot;
        const VideoCommon::GpuWrittenList::Chunk chunk{0, command, 8};
        u64 before = 0;
        const bool held = c.CpuWriteMirrorFirst(manager, command, {0xC1, 0xC2, 0xC3, 0xC4}, [&] {
            if (registered_between) {
                REQUIRE(rasterizer.TakeGpuWrittenListSnapshot(std::span{&chunk, 1}, 1, snapshot).has_value());
                CHECK(rasterizer.gpu.applied.empty()); // the notice is not collected yet
            }
            before = Generation();
        });
        REQUIRE(held);
        if (!registered_between) {
            CHECK(Generation() == before);
            CHECK(c.held_write_mirror->AllHeld(page, Page)); // not a list page: still held, nothing to recheck
            continue;
        }
        CHECK_FALSE(c.held_write_mirror->AllHeld(page, Page));
        // After the store, before the notice is gathered: the snapshot has the GPU's word, guest memory the CPU's.
        CHECK(c.guest[HookCache::At(command)] == 0xC1);
        const auto reason = snapshot.Decide(1, Generation(), std::span{&chunk, 1});
        CHECK(reason == VideoCommon::GpuWrittenList::SnapshotReason::CpuGeneration);
        const auto drained = rasterizer.Read(command, 8, submitted);
        if (reason == VideoCommon::GpuWrittenList::SnapshotReason::Use) {
            std::vector<u8> out(8);
            snapshot.ComposeFrom(out, submitted, std::span{&chunk, 1});
            CHECK(out == drained);
        }
        // The retake has the CPU's word (the gathered notice retired it: the copy of the submission).
        REQUIRE(rasterizer.TakeGpuWrittenListSnapshot(std::span{&chunk, 1}, 1, snapshot).has_value());
        REQUIRE(snapshot.Decide(1, Generation(), std::span{&chunk, 1}) ==
                VideoCommon::GpuWrittenList::SnapshotReason::Use);
        std::vector<u8> out(8);
        snapshot.ComposeFrom(out, submitted, std::span{&chunk, 1});
        CHECK(out == drained);
        // A pending answer does not outlive its completion: the next write with no answer does not move it.
        const u64 settled = Generation();
        VideoCommon::CompleteGuestCpuWrite();
        CHECK(Generation() == settled);
    }
}

// ---- docs/critical-path-study.md 10.65.1 piece 2 (LW-B1): the guest's recheck is a fetch_or(0, acq_rel) on the word of
// `listed` (AnySynchronized), the front's mark an acq_rel read-modify-write (ListPages), both on the same word. A store
// buffering litmus with the real HeldWriteMirror: the guest answers held, stores a word and completes its answer; the
// front lists the page and reads the word. Forbidden: the guest misses the list page AND the front misses the store (the
// snapshot would be used with the store lost). On x86 the locked read-modify-write of the guest is what forbids it:
// replaced by a relaxed load, the store waits in the store buffer while the load passes it (the mutant
// `held-recheck-relaxed-load` is killed here). 10.86 kept this path (the fence and acquire-load variant, 10.85
// EXP35-B1, raced on the bytes of the list).

TEST_CASE("LW-B1 recheck: a guest that misses the list page never hides its store from the front (10.65.1 piece 2)",
          "[gpu-written-hooks][lw-b1-fence]") {
    constexpr u64 Rounds = 400'000;
    constexpr u64 First = 0x10000000; // a page per round, all inside the 34-bit space
    auto mirror = std::make_unique<VideoCommon::HeldWriteMirror>();
    std::vector<std::atomic<u32>> word(Rounds);
    std::vector<u8> guest_saw(Rounds);
    std::vector<u32> front_read(Rounds);
    std::atomic<u64> arrived{0};
    u64 answered = 0;
    // Every page of every round is registered and held, so each AnswerHeld of the guest keeps its range for the recheck.
    mirror->Registered(First, Rounds * Page);
    for (u64 w = First / Page / 64; w < (First / Page + Rounds) / 64; ++w) {
        mirror->NoteGpuModified(static_cast<std::size_t>(w), ~0ULL);
    }
    const auto meet = [&arrived](u64 round) {
        arrived.fetch_add(1, std::memory_order_acq_rel);
        while (arrived.load(std::memory_order_acquire) < 2 * (round + 1)) {
        }
    };
    std::thread guest{[&] {
        for (u64 round = 0; round < Rounds; ++round) {
            const u64 page = First + round * Page;
            answered += mirror->AnswerHeld(page + 0x40, 4) ? 1 : 0; // the held answer, before the store
            meet(round);
            word[round].store(1, std::memory_order_relaxed); // the guest's store
            guest_saw[round] = VideoCommon::HeldWriteMirror::CompleteHeldAnswers() ? 1 : 0;
        }
    }};
    std::thread front{[&] {
        for (u64 round = 0; round < Rounds; ++round) {
            const u64 page = First + round * Page;
            meet(round);
            mirror->ListPages(page, Page); // RegisterGpuWrittenListPages, before the snapshot
            front_read[round] = word[round].load(std::memory_order_relaxed); // the snapshot's read
        }
    }};
    guest.join();
    front.join();
    u64 lost = 0;
    u64 front_saw = 0;
    u64 guest_listed = 0;
    for (u64 round = 0; round < Rounds; ++round) {
        lost += (guest_saw[round] == 0 && front_read[round] == 0) ? 1 : 0;
        front_saw += front_read[round] != 0 ? 1 : 0;
        guest_listed += guest_saw[round] != 0 ? 1 : 0;
    }
    INFO("rounds " << Rounds << ", the front saw the store in " << front_saw << ", the guest saw the list page in "
                   << guest_listed << ", both missed in " << lost);
    CHECK(answered == Rounds); // each round kept its range, so the recheck had something to read
    CHECK(lost == 0);
    CHECK(front_saw + guest_listed >= Rounds); // every round ends one way or the other (or both)
}

// ---- BC3-B7 (docs/draw-path-plan.md 32.92 item 3, 32.104): every writer that changes guest memory behind the CPU dirty bits
// tells the uniform keep table, with the address and the extent it wrote. The bodies are the real ones of buffer_cache.h.

namespace {
void GpuModify(HookCache& c, u64 address, u64 size) {
    for (u64 i = 0; i < size; ++i) c.gpu_mod[HookCache::At(address + i)] = true;
}
using Writes = std::vector<std::pair<DAddr, u64>>;
} // namespace

TEST_CASE("keep writers: InlineMemory over GPU-modified bytes notes the range it wrote, and nothing when it does not write",
          "[gpu-written-hooks][keep-writers]") {
    HookCache c;
    const u64 at = HookCache::Base + 0x230;
    const std::vector<u8> bytes{1, 2, 3, 4, 5, 6, 7, 8};
    // Not GPU-modified: the CPU path writes, the body returns false and notes nothing.
    CHECK_FALSE(c.InlineMemory(at, bytes.size(), bytes));
    CHECK(c.guest_writes.empty());
    GpuModify(c, at, 1);
    REQUIRE(c.InlineMemory(at, bytes.size(), bytes));
    CHECK(c.guest_writes == Writes{{at, bytes.size()}});
    CHECK(c.host[HookCache::At(at + 3)] == 4); // and the bytes went to the host buffer
}

TEST_CASE("keep writers: DMAClear notes the bytes of the clear (the amount is in words)", "[gpu-written-hooks][keep-writers]") {
    HookCache c;
    const u64 at = HookCache::Base + 0x340;
    CHECK(c.DMAClear(at, 5, 0));
    CHECK(c.guest_writes == Writes{{at, 5 * sizeof(u32)}});
    HookCache unregistered;
    unregistered.registered = false; // no buffer: the clear is the guest's, nothing of the cache's to note
    CHECK_FALSE(unregistered.DMAClear(at, 5, 0));
    CHECK(unregistered.guest_writes.empty());

    // A buffer that intersects only the last quarter of the clear (past `at + amount` bytes, inside `at + amount * 4`)
    // must still be found, cleared and invalidated.
    HookCache tail;
    constexpr u64 words = 16; // 64 bytes total; last quarter is [at + 48, at + 64)
    tail.registered_begin = at + 3 * words;
    tail.registered_end = at + words * sizeof(u32);
    GpuModify(tail, tail.registered_begin, words);
    REQUIRE(tail.DMAClear(at, words, 0x12345678));
    CHECK_FALSE(tail.AnyGpu(tail.registered_begin, words));
    REQUIRE(tail.runtime.clears.size() == 1);
    CHECK(tail.runtime.clears[0].offset == at - HookCache::Base);
    CHECK(tail.runtime.clears[0].size == words * sizeof(u32));
    CHECK(tail.runtime.clears[0].value == 0x12345678);
    CHECK(tail.guest_writes == Writes{{at, words * sizeof(u32)}});
}

TEST_CASE("keep writers: DMACopy notes the destination, with the amount it copied", "[gpu-written-hooks][keep-writers]") {
    HookCache c;
    const u64 source = HookCache::Base + 0x100;
    const u64 destination = HookCache::Base + 0x520;
    GpuModify(c, source + 4, 8); // some of the source is GPU-modified: the destination becomes so, and is still noted
    CHECK(c.DMACopy(source, destination, 24));
    CHECK(c.guest_writes == Writes{{destination, 24}});
    CHECK(c.queued_downloads == Writes{{destination + 4, 8}});
    HookCache unregistered;
    unregistered.registered = false;
    CHECK_FALSE(unregistered.DMACopy(source, destination, 24));
    CHECK(unregistered.guest_writes.empty());
}

// docs/critical-path-study.md 10.135 B2-B2: a posted or staged DMA buffer operation decided "no GPU wait" once, before its
// scope opened; the real DMACopy, DMAClear and FindBuffer follow the cache's field while it is set, whatever the settings
// say by then, and the settings again once it is cleared.
TEST_CASE("B2-B2: the accuracy changes during a buffer operation and no write synchronization reaches the scheduler",
          "[gpu-written-hooks][b2-b2]") {
    using Settings::HookFences;
    const u64 source = HookCache::Base + 0x100;
    const u64 destination = HookCache::Base + 0x520;
    struct Restore {
        ~Restore() { Settings::hook_fences = HookFences::Normal; }
    } restore;
    for (const HookFences changed_to : {HookFences::Balanced, HookFences::Accurate}) {
        INFO("accuracy during the operation " << static_cast<int>(changed_to));
        HookCache c;
        Settings::hook_fences = HookFences::Normal; // what the decision read
        c.buffer_op_no_gpu_wait = true;
        c.on_uniform_write = [changed_to] { Settings::hook_fences = changed_to; };
        GpuModify(c, source + 4, 8); // GPU-modified source: the copy's destination needs a sync with delayed fences
        CHECK(c.DMACopy(source, destination, 24));
        CHECK(Settings::hook_fences == changed_to); // the change landed inside the body
        CHECK(c.DMAClear(destination, 4, 0));
        CHECK(c.runtime.finishes == 0);
        CHECK(c.runtime.waits == 0);
        // Cleared: the settings again, as before B2 (the path of before reads them).
        c.buffer_op_no_gpu_wait = false;
        c.on_uniform_write = nullptr;
        GpuModify(c, source + 4, 8);
        CHECK(c.DMACopy(source, destination, 24));
        CHECK(c.runtime.finishes == 1); // Balanced or Accurate: the copy of GPU-modified bytes finishes
        // FindBuffer waits for the buffer's writes with Accurate only (one per lookup: source and destination).
        CHECK(c.runtime.waits == (changed_to == HookFences::Accurate ? 2 : 0));
    }
    // Normal fences, field clear: nothing waits (the common path of before).
    HookCache c;
    Settings::hook_fences = HookFences::Normal;
    GpuModify(c, source + 4, 8);
    CHECK(c.DMACopy(source, destination, 24));
    CHECK(c.runtime.finishes == 0);
    CHECK(c.runtime.waits == 0);
}

// docs/critical-path-study.md 10.138 (B2a): the names the run lambda of RasterizerVulkan::TryPostedBufferOp uses, set as
// the decision leaves them on the posted and staged routes: the device ranges it verified (the guard, the list page test
// and the stamp looked at them), and the GPU addresses and the mapping the rasterizer also holds.
struct BufferOpRunSite {
    explicit BufferOpRunSite(HookCache& cache) : buffer_cache{cache}, gpu_memory{cache.gpu_memory} {}
    HookCache& buffer_cache;
    HookCache::GpuMemory* gpu_memory;
    bool copy = false;
    GPUVAddr src_address{};
    GPUVAddr dest_address{};
    u64 amount{};
    u32 value{};
    std::optional<VideoCommon::RenderView::BufferOpDeviceRange> source_range;
    std::optional<VideoCommon::RenderView::BufferOpDeviceRange> dest_range;

    /// The checks, translating as TryPostedBufferOp's resolve_ranges does (the stand-in maps every range contiguously).
    void Verify() {
        if (copy) {
            source_range = VideoCommon::RenderView::BufferOpDeviceRange{*gpu_memory->GpuToCpuAddress(src_address), amount};
        }
        dest_range = VideoCommon::RenderView::BufferOpDeviceRange{*gpu_memory->GpuToCpuAddress(dest_address),
                                                                  copy ? amount : amount * sizeof(u32)};
    }
    bool Run() {
        // IU1 (1e6352aa): the run lambda starts with the inline-upload branch. These cases run DMA operations, so the
        // branch is off; its body (run_inline) is not covered here, and reaching it fails the case.
        const bool inline_upload = false;
        const auto run_inline = []() -> bool {
            FAIL("run_inline reached with inline_upload false");
            return false;
        };
#include "buffer_op_run.inc"
        return run();
    }
};

// The reviewer's probe of 10.137: the mapping moves after the last check (the map's service holds its own lock, not the
// cache's); the operation still touches the device range that was verified, never the new translation.
TEST_CASE("B2a: a remap after the last check leaves a posted or staged buffer operation on the range it verified",
          "[gpu-written-hooks][b2a]") {
    const u64 source = HookCache::Base + 0x100;
    const u64 destination = HookCache::Base + Page + 0x520;
    const u64 moved = HookCache::Base + 3 * Page; // where the remapped page now points, inside the stand-in
    SECTION("clear: the destination moves") {
        HookCache c;
        BufferOpRunSite site{c};
        site.dest_address = destination;
        site.amount = 4;
        site.value = 7;
        site.Verify();
        c.gpu_memory_storage.remapped_page = {{destination, moved}};
        REQUIRE(*c.gpu_memory->GpuToCpuAddress(destination) == moved + destination % Page); // the remap is live
        CHECK(site.Run());
        CHECK(c.guest_writes == Writes{{destination, 16}});
        CHECK_FALSE(c.buffer_op_no_gpu_wait); // cleared after the operation
        // The entry of before translates at the operation, so it follows the remap (the path of before keeps that).
        HookCache before;
        before.gpu_memory_storage.remapped_page = {{destination, moved}};
        CHECK(before.DMAClear(destination, 4, 7));
        CHECK(before.guest_writes == Writes{{moved + destination % Page, 16}});
    }
    SECTION("copy: the destination moves") {
        HookCache c;
        BufferOpRunSite site{c};
        site.copy = true;
        site.src_address = source;
        site.dest_address = destination;
        site.amount = 24;
        site.Verify();
        GpuModify(c, source + 4, 8);
        c.gpu_memory_storage.remapped_page = {{destination, moved}};
        CHECK(site.Run());
        CHECK(c.guest_writes == Writes{{destination, 24}});
        CHECK(c.queued_downloads == Writes{{destination + 4, 8}});
        CHECK(c.listed_copy_records == 1);
        CHECK_FALSE(c.list_copy_producer);
    }
    SECTION("copy: the source moves") {
        HookCache c;
        BufferOpRunSite site{c};
        site.copy = true;
        site.src_address = source;
        site.dest_address = destination;
        site.amount = 24;
        site.Verify();
        GpuModify(c, source + 4, 8); // GPU-modified bytes at the verified source: mirrored to the destination
        c.gpu_memory_storage.remapped_page = {{source, moved}};
        CHECK(site.Run());
        CHECK(c.guest_writes == Writes{{destination, 24}});
        CHECK(c.queued_downloads == Writes{{destination + 4, 8}});
    }
}

TEST_CASE("keep writers: DownloadBufferMemory notes each range it brings to guest memory, in both download branches",
          "[gpu-written-hooks][keep-writers]") {
    const auto run = [](auto& c) {
        const u64 first = HookCache::Base + 0x20;
        const u64 second = HookCache::Base + 0x1100;
        for (u64 i = 0; i < 8; ++i) c.host[HookCache::At(first + i)] = static_cast<u8>(0x10 + i);
        for (u64 i = 0; i < 4; ++i) c.host[HookCache::At(second + i)] = static_cast<u8>(0x80 + i);
        GpuModify(c, first, 8);
        GpuModify(c, second, 4);
        const u64 copied = c.DownloadBufferMemory(c.the_buffer, HookCache::Base, HookCache::Size);
        CHECK(copied == 12);
        CHECK(c.guest_writes == Writes{{first, 8}, {second, 4}});
        CHECK(c.guest[HookCache::At(first + 5)] == 0x15);
        CHECK(c.guest[HookCache::At(second + 3)] == 0x83);
        // Nothing GPU-modified left: nothing to write and nothing noted.
        c.guest_writes.clear();
        CHECK(c.DownloadBufferMemory(c.the_buffer, HookCache::Base, HookCache::Size) == 0);
        CHECK(c.guest_writes.empty());
    };
    SECTION("with memory maps") {
        HookCache c;
        run(c);
    }
    SECTION("without memory maps (immediate download)") {
        HookCacheImmediate c;
        run(c);
    }
}

// ---- BC3-B7 (docs/draw-path-plan.md 32.109): the two writers outside the buffer cache, by their real blocks (extracted unchanged
// by extract_hooks.py): the buffer branch of the texture cache's asynchronous download at a fence, and the remap_const store of
// the DMA engine. What is a stand-in: the GPU memory (pages of 4 KiB, device address = GPU address - GpuBase, one page with
// no device address), the slot of buffer downloads, the staging, the accelerated clear and the rasterizer's notice.

namespace VideoCommon {
namespace {
/// GetSubmappedRange cuts the range at each 4 KiB GPU page; the page at Hole has no device address.
struct SegmentedGpuMemory {
    static constexpr GPUVAddr GpuBase = 0x7'0000'0000;
    static constexpr GPUVAddr Hole = GpuBase + 3 * Page;
    std::vector<std::pair<GPUVAddr, std::size_t>> written; ///< WriteBlockUnsafe's ranges
    u64 generation = 1;
    bool remap_at_hole = false;
    u64 CommandMapGeneration() const { return generation; }
    std::vector<u8> bytes = std::vector<u8>(8 * Page);
    std::vector<std::pair<GPUVAddr, std::size_t>> GetSubmappedRange(GPUVAddr address, u64 size) const {
        std::vector<std::pair<GPUVAddr, std::size_t>> segments;
        while (size != 0) {
            const u64 piece = std::min<u64>(size, Page - address % Page);
            segments.emplace_back(address, piece);
            address += piece;
            size -= piece;
        }
        return segments;
    }
    std::optional<DAddr> GpuToCpuAddress(GPUVAddr address) const {
        if (address >= Hole && address < Hole + Page) {
            return std::nullopt;
        }
        return address - GpuBase;
    }
    void WriteBlockUnsafe(GPUVAddr address, const u8* data, std::size_t size) {
        written.emplace_back(address, size);
        for (std::size_t i = 0; i < size; ++i) {
            bytes.at(address - GpuBase + i) = data[i];
        }
    }

    template <typename Note>
    void WriteBlockUnsafe(GPUVAddr address, const u8* data, std::size_t size, Note&& note) {
        written.emplace_back(address, size);
        for (const auto& [segment, count] : GetSubmappedRange(address, size)) {
            if (const auto device = GpuToCpuAddress(segment)) {
                std::copy_n(data, count, bytes.begin() + *device);
                note(*device, count);
            } else if (remap_at_hole) {
                generation += 2;
            }
            data += count;
        }
    }
};

/// The names the buffer branch of TextureCache<P>::PopAsyncFlushes uses.
struct TextureDownloadSite {
    struct BufferDownload {
        GPUVAddr address;
        std::size_t size;
    };
    struct PendingDownload {
        bool is_swizzle;
        std::uint32_t async_buffer_id;
        std::uint32_t object_id;
    };
    struct DownloadBuffer {
        std::span<u8> mapped_span;
        std::size_t offset;
    };
    struct SlotBufferDownloads {
        std::vector<std::optional<BufferDownload>> slots;
        BufferDownload& operator[](std::uint32_t id) {
            REQUIRE(slots.at(id).has_value());
            return *slots[id];
        }
        void erase(std::uint32_t id) {
            slots.at(id).reset();
        }
    } slot_buffer_downloads;
    SegmentedGpuMemory memory;
    SegmentedGpuMemory* gpu_memory = &memory;
    bool swizzled = false;
    unsigned uniform_epochs = 0;

    template <class NoteGuestWrite>
    void Run(const PendingDownload& download_info, DownloadBuffer& download_buffer,
             [[maybe_unused]] NoteGuestWrite&& note_guest_write) { // unused only by a mutant
        const auto fallback = [&] { ++uniform_epochs; };
        if (download_info.is_swizzle) {
            swizzled = true; // not this site: the swizzle branch writes an image through SwizzleImage
        } else
#include "texture_download_branch.inc"
    }
};

/// The names the remap_const store of MaxwellDMA::Launch uses.
struct RemapConst {
    enum class Swizzle : u32 { SRC_X, SRC_Y, SRC_Z, SRC_W, CONST_A, CONST_B, NO_WRITE };
    Swizzle dst_x;
    u32 component_size_minus_one;
    u32 remap_consta_value;
};
#define ASSERT(condition) REQUIRE((condition))
struct RemapConstSite {
    struct Regs {
        struct {
            u32 remap_enable;
        } launch_dma;
        RemapConst remap_const;
        GPUVAddr offset_out;
        u32 line_length_in;
    } regs{};
    struct Accelerate {
        std::vector<std::pair<GPUVAddr, u32>> clears;
        bool clear_result = true;
        bool BufferClear(GPUVAddr address, u32 amount, u32) {
            clears.emplace_back(address, amount);
            return clear_result;
        }
    };
    struct Rasterizer {
        Accelerate accelerate;
        std::vector<std::pair<DAddr, u64>> notes;
        Accelerate& AccessAccelerateDMA() {
            return accelerate;
        }
        void NoteDirectGuestWrite(DAddr address, u64 size) {
            notes.emplace_back(address, size);
        }
    } rasterizer_storage;
    Rasterizer* rasterizer = &rasterizer_storage;
    struct ReadBuffer {
        std::vector<u8> bytes;
        void resize_destructive(std::size_t size) {
            bytes.resize(size);
        }
        u8* data() {
            return bytes.data();
        }
    } read_buffer;
    SegmentedGpuMemory memory_manager;

    void Run() {
#include "remap_const_branch.inc"
    }
};

/// Same extracted remap_const block of MaxwellDMA::Launch, wired to the real HookCache::DMAClear and its GpuMemory so
/// discontinuous virtual-to-device crossings test the acceleration and RAM fallback together (10.223).
struct HookCacheRemapConstSite {
    explicit HookCacheRemapConstSite(HookCache& cache_) : cache{cache_}, rasterizer_storage{cache_}, memory_manager{cache_} {}
    HookCache& cache;
    struct Regs {
        struct {
            u32 remap_enable;
        } launch_dma;
        RemapConst remap_const;
        GPUVAddr offset_out;
        u32 line_length_in;
    } regs{};
    struct Accelerate {
        explicit Accelerate(HookCache& cache_) : cache{cache_} {}
        HookCache& cache;
        bool last_clear_result = false;
        bool BufferClear(GPUVAddr address, u32 amount, u32 value) {
            last_clear_result = cache.DMAClear(address, amount, value);
            return last_clear_result;
        }
    };
    struct Rasterizer {
        explicit Rasterizer(HookCache& cache_) : accelerate{cache_} {}
        Accelerate accelerate;
        std::vector<std::pair<DAddr, u64>> notes;
        Accelerate& AccessAccelerateDMA() {
            return accelerate;
        }
        void NoteDirectGuestWrite(DAddr address, u64 size) {
            notes.emplace_back(address, size);
        }
    } rasterizer_storage;
    Rasterizer* rasterizer = &rasterizer_storage;
    struct ReadBuffer {
        std::vector<u8> bytes;
        void resize_destructive(std::size_t size) {
            bytes.resize(size);
        }
        u8* data() {
            return bytes.data();
        }
    } read_buffer;
    struct MemoryBridge {
        explicit MemoryBridge(HookCache& cache_) : cache{cache_} {}
        HookCache& cache;
        auto GetSubmappedRange(GPUVAddr address, std::size_t size) const {
            return cache.gpu_memory->GetSubmappedRange(address, size);
        }
        std::optional<DAddr> GpuToCpuAddress(GPUVAddr address) const {
            return cache.gpu_memory->GpuToCpuAddress(address);
        }
        void WriteBlockUnsafe(GPUVAddr address, const u8* data, std::size_t size) {
            std::size_t pos = 0;
            while (pos < size) {
                const std::size_t piece = std::min<std::size_t>(size - pos, Page - ((address + pos) % Page));
                if (const auto dev = GpuToCpuAddress(address + pos)) {
                    for (std::size_t i = 0; i < piece; ++i) {
                        cache.guest[HookCache::At(*dev + i)] = data[pos + i];
                    }
                }
                pos += piece;
            }
        }
    } memory_manager;

    void Run() {
#include "remap_const_branch.inc"
    }
};
#undef ASSERT
} // namespace
} // namespace VideoCommon

namespace {
using VideoCommon::SegmentedGpuMemory;
using Notes = std::vector<std::pair<DAddr, u64>>;
} // namespace

TEST_CASE("keep writers: the texture cache's buffer download notes each mapped segment it wrote, at the fence",
          "[gpu-written-hooks][keep-writers]") {
    using Site = VideoCommon::TextureDownloadSite;
    Site site;
    std::vector<u8> staging(0x3000);
    for (std::size_t i = 0; i < staging.size(); ++i) staging[i] = static_cast<u8>(i * 7);
    Site::DownloadBuffer download_buffer{staging, 0x100};
    // 0x1400 bytes from 0x...0e00: the rest of page 0, all of page 1, the start of page 2.
    const GPUVAddr at = SegmentedGpuMemory::GpuBase + 0xe00;
    site.slot_buffer_downloads.slots.resize(3);
    site.slot_buffer_downloads.slots[2] = Site::BufferDownload{at, 0x1400};
    Notes notes;
    const auto note = [&](DAddr address, u64 size) { notes.emplace_back(address, size); };
    const u64 delivered = VideoCommon::BackStats::shared.delivered_buffer_bytes_total.load();
    site.Run(Site::PendingDownload{false, 0, 2}, download_buffer, note);
    CHECK_FALSE(site.swizzled);
    CHECK(site.memory.written == std::vector<std::pair<GPUVAddr, std::size_t>>{{at, 0x1400}});
    CHECK(site.memory.bytes[at - SegmentedGpuMemory::GpuBase + 5] == staging[0x105]); // from the staging's offset
    CHECK(notes == Notes{{0xe00, 0x200}, {Page, 0x1000}, {2 * Page, 0x200}});
    CHECK_FALSE(site.slot_buffer_downloads.slots[2].has_value()); // the download is done with
    CHECK(VideoCommon::BackStats::shared.delivered_buffer_bytes_total.load() == delivered + 0x1400);

    // A range that runs into the page with no device address: the mapped part is told, the hole is not.
    notes.clear();
    const GPUVAddr into_hole = SegmentedGpuMemory::Hole - 0x80;
    site.slot_buffer_downloads.slots[0] = Site::BufferDownload{into_hole, 0x100};
    site.Run(Site::PendingDownload{false, 0, 0}, download_buffer, note);
    CHECK(notes == Notes{{3 * Page - 0x80, 0x80}});

    CHECK(site.uniform_epochs == 0);

    // Remapping at the hole cannot hide the notice for the neighboring write.
    notes.clear();
    site.memory.remap_at_hole = true;
    site.slot_buffer_downloads.slots[0] = Site::BufferDownload{into_hole, 0x100};
    site.Run(Site::PendingDownload{false, 0, 0}, download_buffer, note);
    CHECK(notes == Notes{{3 * Page - 0x80, 0x80}});
    CHECK(site.uniform_epochs == 1);

    // The swizzle branch is another site: nothing told here.
    notes.clear();
    site.Run(Site::PendingDownload{true, 0, 1}, download_buffer, note);
    CHECK(site.swizzled);
    CHECK(notes.empty());
}

TEST_CASE("keep writers: remap_const notes the bytes it stored for components of 1 and 2 bytes, per mapped segment",
          "[gpu-written-hooks][keep-writers]") {
    const auto run = [](u32 component_size, GPUVAddr at, u32 count, bool clear_result = true) {
        VideoCommon::RemapConstSite site;
        site.rasterizer_storage.accelerate.clear_result = clear_result;
        site.regs.launch_dma.remap_enable = 1;
        site.regs.remap_const.dst_x = VideoCommon::RemapConst::Swizzle::CONST_A;
        site.regs.remap_const.component_size_minus_one = component_size - 1;
        site.regs.remap_const.remap_consta_value = 0xa1b2c3d4;
        site.regs.offset_out = at;
        site.regs.line_length_in = count;
        site.Run();
        return site;
    };
    const GPUVAddr at = SegmentedGpuMemory::GpuBase + 2 * Page - 0x10;
    SECTION("2-byte components across a page: both segments, with the bytes stored") {
        const auto site = run(2, at, 0x20);
        CHECK(site.memory_manager.written == std::vector<std::pair<GPUVAddr, std::size_t>>{{at, 0x40}});
        CHECK(site.rasterizer_storage.notes == Notes{{2 * Page - 0x10, 0x10}, {2 * Page, 0x30}});
        CHECK(site.rasterizer_storage.accelerate.clears.empty());
    }
    SECTION("1-byte components") {
        const auto site = run(1, at, 0x30);
        CHECK(site.rasterizer_storage.notes == Notes{{2 * Page - 0x10, 0x10}, {2 * Page, 0x20}});
    }
    SECTION("4-byte components handled by the accelerated clear already noted in the buffer cache: nothing here") {
        const auto site = run(4, at, 0x8, true);
        CHECK(site.rasterizer_storage.accelerate.clears == std::vector<std::pair<GPUVAddr, u32>>{{at, 0x8}});
        CHECK(site.rasterizer_storage.notes.empty());
    }
    SECTION("4-byte components when BufferClear returns false still write RAM and note every mapped segment") {
        const auto site = run(4, at, 0x8, false);
        CHECK(site.rasterizer_storage.accelerate.clears == std::vector<std::pair<GPUVAddr, u32>>{{at, 0x8}});
        CHECK(site.memory_manager.written == std::vector<std::pair<GPUVAddr, std::size_t>>{{at, 0x20}});
        CHECK(site.memory_manager.bytes[2 * Page - 0x10 + 0] == 0xd4);
        CHECK(site.memory_manager.bytes[2 * Page - 0x10 + 1] == 0xc3);
        CHECK(site.memory_manager.bytes[2 * Page - 0x10 + 2] == 0xb2);
        CHECK(site.memory_manager.bytes[2 * Page - 0x10 + 3] == 0xa1);
        CHECK(site.rasterizer_storage.notes == Notes{{2 * Page - 0x10, 0x10}, {2 * Page, 0x10}});
    }
    SECTION("nothing stored, nothing told") {
        const auto site = run(2, at, 0);
        CHECK(site.rasterizer_storage.notes.empty());
    }
    SECTION("into the page with no device address: only the mapped part") {
        const auto site = run(2, SegmentedGpuMemory::Hole - 0x8, 0x10);
        CHECK(site.rasterizer_storage.notes == Notes{{3 * Page - 0x8, 0x8}});
    }
    SECTION("remap off: not this branch") {
        VideoCommon::RemapConstSite site;
        site.regs.remap_const.dst_x = VideoCommon::RemapConst::Swizzle::CONST_A;
        site.regs.offset_out = at;
        site.regs.line_length_in = 4;
        site.Run();
        CHECK(site.memory_manager.written.empty());
        CHECK(site.rasterizer_storage.notes.empty());
    }
}

// docs/critical-path-study.md 10.223: DMAClear must never accelerate across a device-address discontinuity onto an
// adjacent registered page outside the virtual mapping. Three device pages: A (mapped at vpage0), B = A + Page
// (adjacent to A, registered, NOT mapped), C (non-adjacent, mapped at vpage1).
TEST_CASE("keep writers: DMAClear respects virtual-to-device continuity across page boundaries",
          "[gpu-written-hooks][keep-writers]") {
    constexpr GPUVAddr vpage0 = 0x1000;
    constexpr GPUVAddr vpage1 = 0x2000;
    constexpr GPUVAddr dst = vpage0 + 0xff0; // 16 bytes before the page boundary
    constexpr u32 words = 8;                 // 32 bytes: 16 B on vpage0, 16 B on vpage1
    constexpr u32 fill_value = 0x12345678;
    constexpr DAddr pageA = HookCache::Base;
    constexpr DAddr pageB = HookCache::Base + Page;     // adjacent to A, outside the discontinuous mapping
    constexpr DAddr pageC = HookCache::Base + 3 * Page; // non-adjacent to A and B

    const auto check_le_fill = [](const HookCache& c, DAddr addr, std::size_t bytes) {
        const std::array<u8, 4> pattern{0x78, 0x56, 0x34, 0x12};
        for (std::size_t i = 0; i < bytes; ++i) {
            CHECK(c.guest[HookCache::At(addr + i)] == pattern[i % 4]);
        }
    };
    const auto seed_pageB = [&](HookCache& c) {
        for (std::size_t i = 0; i < 0x20; ++i) {
            c.guest[HookCache::At(pageB + i)] = 0xee;
        }
        GpuModify(c, pageB, 0x20);
    };
    const auto check_pageB_untouched = [&](const HookCache& c) {
        CHECK(c.AnyGpu(pageB, 0x20));
        for (std::size_t i = 0; i < 0x20; ++i) {
            CHECK(c.guest[HookCache::At(pageB + i)] == 0xee);
        }
        for (const auto& clear : c.runtime.clears) {
            const DAddr begin = HookCache::Base + clear.offset;
            const DAddr end = begin + clear.size;
            CHECK_FALSE((begin < pageB + Page && end > pageB));
        }
        for (const auto& [addr, sz] : c.guest_writes) {
            CHECK_FALSE((addr < pageB + Page && addr + sz > pageB));
        }
    };
    const auto run_remap = [&](HookCache& c) {
        VideoCommon::HookCacheRemapConstSite site{c};
        site.regs.launch_dma.remap_enable = 1;
        site.regs.remap_const.dst_x = VideoCommon::RemapConst::Swizzle::CONST_A;
        site.regs.remap_const.component_size_minus_one = 3; // 4-byte components
        site.regs.remap_const.remap_consta_value = fill_value;
        site.regs.offset_out = dst;
        site.regs.line_length_in = words;
        site.Run();
        return site;
    };

    SECTION("a) A unregistered, B registered, C unregistered: B untouched and remap_const notifies A and C") {
        HookCache c;
        c.gpu_memory_storage.use_page_map = true;
        c.gpu_memory_storage.page_map = {{vpage0, pageA}, {vpage1, pageC}};
        c.registered_ranges = {{pageB, pageB + Page}};
        seed_pageB(c);

        const auto site = run_remap(c);
        CHECK_FALSE(site.rasterizer_storage.accelerate.last_clear_result);
        CHECK(c.runtime.clears.empty());
        CHECK(c.guest_writes.empty());
        check_pageB_untouched(c);
        check_le_fill(c, pageA + 0xff0, 16);
        check_le_fill(c, pageC, 16);
        CHECK(site.rasterizer_storage.notes == Notes{{pageA + 0xff0, 16}, {pageC, 16}});
    }

    SECTION("b) A unregistered, B registered, C registered: only C cleared, returns false so remap_const notifies A and C") {
        HookCache c;
        c.gpu_memory_storage.use_page_map = true;
        c.gpu_memory_storage.page_map = {{vpage0, pageA}, {vpage1, pageC}};
        c.registered_ranges = {{pageB, pageB + Page}, {pageC, pageC + Page}};
        seed_pageB(c);
        GpuModify(c, pageC, 16);

        const auto site = run_remap(c);
        CHECK_FALSE(site.rasterizer_storage.accelerate.last_clear_result);
        REQUIRE(c.runtime.clears.size() == 1);
        CHECK(c.runtime.clears[0].offset == pageC - HookCache::Base);
        CHECK(c.runtime.clears[0].size == 16);
        CHECK(c.runtime.clears[0].value == fill_value);
        CHECK(c.guest_writes == Writes{{pageC, 16}});
        CHECK_FALSE(c.AnyGpu(pageC, 16));
        check_pageB_untouched(c);
        check_le_fill(c, pageA + 0xff0, 16);
        check_le_fill(c, pageC, 16);
        CHECK(site.rasterizer_storage.notes == Notes{{pageA + 0xff0, 16}, {pageC, 16}});
    }

    SECTION("c) A registered, B registered, C registered: clears A+0xff0 and C separately, never B, returns true") {
        HookCache c;
        c.gpu_memory_storage.use_page_map = true;
        c.gpu_memory_storage.page_map = {{vpage0, pageA}, {vpage1, pageC}};
        c.registered_ranges = {{pageA, pageA + Page}, {pageB, pageB + Page}, {pageC, pageC + Page}};
        seed_pageB(c);
        GpuModify(c, pageA + 0xff0, 16);
        GpuModify(c, pageC, 16);

        const auto site = run_remap(c);
        CHECK(site.rasterizer_storage.accelerate.last_clear_result);
        REQUIRE(c.runtime.clears.size() == 2);
        CHECK(c.runtime.clears[0].offset == pageA + 0xff0 - HookCache::Base);
        CHECK(c.runtime.clears[0].size == 16);
        CHECK(c.runtime.clears[0].value == fill_value);
        CHECK(c.runtime.clears[1].offset == pageC - HookCache::Base);
        CHECK(c.runtime.clears[1].size == 16);
        CHECK(c.runtime.clears[1].value == fill_value);
        CHECK(c.guest_writes == Writes{{pageA + 0xff0, 16}, {pageC, 16}});
        CHECK_FALSE(c.AnyGpu(pageA + 0xff0, 16));
        CHECK_FALSE(c.AnyGpu(pageC, 16));
        check_pageB_untouched(c);
        CHECK(site.rasterizer_storage.notes.empty());
    }

    SECTION("d) contiguous multi-page range: fast path in bytes clears all 32 B and returns true") {
        HookCache c;
        c.gpu_memory_storage.use_page_map = true;
        c.gpu_memory_storage.page_map = {{vpage0, pageA}, {vpage1, pageB}};
        c.registered_ranges = {{pageB, pageB + Page}};
        GpuModify(c, pageB, 16);

        const auto site = run_remap(c);
        CHECK(site.rasterizer_storage.accelerate.last_clear_result);
        REQUIRE(c.runtime.clears.size() == 1);
        CHECK(c.runtime.clears[0].offset == pageA + 0xff0 - HookCache::Base);
        CHECK(c.runtime.clears[0].size == words * sizeof(u32));
        CHECK(c.runtime.clears[0].value == fill_value);
        CHECK(c.guest_writes == Writes{{pageA + 0xff0, words * sizeof(u32)}});
        CHECK_FALSE(c.AnyGpu(pageB, 16));
        CHECK(site.rasterizer_storage.notes.empty());
    }

    SECTION("edge cases: zero amount, partially unmapped, and unaligned discontinuous segment") {
        HookCache c;
        c.gpu_memory_storage.use_page_map = true;
        c.gpu_memory_storage.page_map = {{vpage0, pageA}}; // vpage1 unmapped
        c.registered_ranges = {{pageA, pageA + Page}};
        CHECK_FALSE(c.DMAClear(dst, 0, fill_value));
        CHECK(c.runtime.clears.empty());
        CHECK_FALSE(c.DMAClear(dst, words, fill_value));
        REQUIRE(c.runtime.clears.size() == 1);
        CHECK(c.runtime.clears[0].offset == pageA + 0xff0 - HookCache::Base);
        CHECK(c.runtime.clears[0].size == 16);

        // Unaligned crossing (2 bytes on A + 14 bytes on C): invalidates both via WriteMemory and returns false.
        HookCache unaligned;
        unaligned.gpu_memory_storage.use_page_map = true;
        unaligned.gpu_memory_storage.page_map = {{vpage0, pageA}, {vpage1, pageC}};
        unaligned.registered_ranges = {{pageA, pageA + Page}, {pageB, pageB + Page}, {pageC, pageC + Page}};
        seed_pageB(unaligned);
        GpuModify(unaligned, pageA + 0xffe, 2);
        GpuModify(unaligned, pageC, 14);
        CHECK_FALSE(unaligned.DMAClear(vpage0 + 0xffe, 4, fill_value));
        CHECK(unaligned.runtime.clears.empty());
        CHECK_FALSE(unaligned.AnyGpu(pageA + 0xffe, 2));
        CHECK_FALSE(unaligned.AnyGpu(pageC, 14));
        check_pageB_untouched(unaligned);
    }
}

TEST_CASE("GR1-F1: WriteMemory forgets read traps before uncaching so re-cache and GPU write re-arm the core map",
          "[gpu-written-hooks][gr1-f1]") {
    HookCache c;
    const u64 page0 = HookCache::Base;
    const u64 page1 = HookCache::Base + Page;

    // GPU writes arm both page 0 and page 1 in the cache tracker and core PageMap.
    REQUIRE(c.ArmBufferReadTraps(page0 + 0x10, 4) == Page);
    REQUIRE(c.ArmBufferReadTraps(page1 + 0x10, 4) == Page);
    CHECK(c.read_trapped_ranges.Armed(page0, Page));
    CHECK(c.read_trapped_ranges.Armed(page1, Page));
    CHECK(c.core_read_traps.Armed(0, 1));
    CHECK(c.core_read_traps.Armed(1, 2));

    // Real BufferCache::WriteMemory on page 1 uncaches page 1 (clearing core PageMap) and forgets page 1's trap.
    c.WriteMemory(page1 + 0x20, 4);
    CHECK_FALSE(c.core_read_traps.Armed(1, 2));
    CHECK_FALSE(c.read_trapped_ranges.Armed(page1, Page));
    CHECK(c.core_read_traps.Armed(0, 1));
    CHECK(c.read_trapped_ranges.Armed(page0, Page));

    // After re-caching page 1, the next GPU write must re-arm core PageMap (without dropping page 0).
    c.page_cached[1] = true;
    CHECK(c.ArmBufferReadTraps(page1 + 0x30, 4) == Page);
    CHECK(c.core_read_traps.Armed(1, 2));
    CHECK(c.ArmBufferReadTraps(page0 + 0x30, 4) == 0);
}

TEST_CASE("HeldWriteMirror::SetHoldAllRegistered holds registered non-list pages across NoteNotGpuModified and preserves "
          "unregistration, list exclusion, and LW-B1 recheck",
          "[gpu-written-hooks][held-write-registered]") {
    using VideoCommon::HeldWriteMirror;
    const u64 page = HookCache::Base;
    const u64 page2 = page + Page;
    const u64 page3 = page + 2 * Page;
    const auto word_of = [](u64 address) { return static_cast<std::size_t>((address / Page) / 64); };
    const auto bit_of = [](u64 address) { return u64{1} << ((address / Page) % 64); };

    HeldWriteMirror mirror;
    mirror.SetHoldAllRegistered(true);
    // A page already marked as a list page before registration must stay unheld.
    mirror.ListPages(page3, Page);
    mirror.Registered(page, 4 * Page);

    CHECK(mirror.AllHeld(page, Page));
    CHECK(mirror.AllHeld(page2, Page));
    CHECK_FALSE(mirror.AllHeld(page3, Page));
    CHECK_FALSE(mirror.IsHeld(page3));

    // NoteNotGpuModified keeps held bits intact under held_write_answer=registered.
    mirror.NoteNotGpuModified(word_of(page), bit_of(page) | bit_of(page2));
    CHECK(mirror.AllHeld(page, Page));
    CHECK(mirror.AllHeld(page2, Page));

    // Unregistered clears allowed and held bits.
    mirror.Unregistered(page2, Page);
    CHECK_FALSE(mirror.AllHeld(page2, Page));
    CHECK(mirror.AllHeld(page, Page));

    // AnswerHeld records held answer and CompleteHeldAnswers detects subsequent ListPages (LW-B1).
    REQUIRE(mirror.AnswerHeld(page + 0x40, 4));
    CHECK_FALSE(HeldWriteMirror::CompleteHeldAnswers());
    REQUIRE(mirror.AnswerHeld(page + 0x40, 4));
    mirror.ListPages(page, Page);
    CHECK_FALSE(mirror.AllHeld(page, Page));
    CHECK(HeldWriteMirror::CompleteHeldAnswers());
}


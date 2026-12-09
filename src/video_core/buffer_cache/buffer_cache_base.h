// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdlib>
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <numeric>
#include <span>
#include <vector>

#include "common/container/unordered_map.h"
#include <boost/container/static_vector.hpp>
#include <boost/container/small_vector.hpp>

#include "common/common_types.h"
#include "common/div_ceil.h"
#include "common/literals.h"
#include "common/log_budget.h"
#include "common/lru_cache.h"
#include "common/page_filtered_range_set.h"
#include "common/range_sets.h"
#include "common/scope_exit.h"
#include "common/settings.h"
#include "common/slot_vector.h"
#include "shader_recompiler/shader_info.h"
#include "core/policy_registry.h"
#include "shader_recompiler/storage_write_extent.h"
#include "video_core/buffer_cache/verify_uniform_write_log.h"
#include "video_core/buffer_cache/buffer_base.h"
#include "video_core/back_thread_stats.h"
#include "video_core/buffer_cache/binding_memo.h"
#include "video_core/buffer_cache/buffer_cache_mutex.h"
#include "video_core/buffer_cache/buffer_write_states.h"
#include "video_core/buffer_cache/compute_storage_mask.h"
#include "video_core/buffer_cache/download_lots.h"
#include "video_core/buffer_cache/fence_rewrites.h"
#include "video_core/buffer_cache/gpu_written_registry.h"
#include "video_core/buffer_cache/held_write_mirror.h"
#include "video_core/buffer_cache/list_page_copies.h"
#include "video_core/buffer_cache/read_downloads.h"
#include "video_core/render_pages.h"
#include "video_core/buffer_cache/read_traps.h"
#include "video_core/buffer_cache/storage_buffer_size.h"
#include "video_core/buffer_cache/storage_range_groups.h"
#include "video_core/buffer_cache/table_entry.h"
#include "video_core/buffer_cache/geometry_binding_memo.h"
#include "video_core/buffer_cache/virtual_range_cache.h"
#include "video_core/control/channel_state_cache.h"
#include "video_core/delayed_destruction_ring.h"
#include "video_core/dirty_flags.h"
#include "video_core/lot_census.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/engines/kepler_compute.h"
#include "video_core/engines/maxwell_3d.h"
#include "video_core/memory_manager.h"
#include "video_core/page_ledger.h"
#include "video_core/surface.h"
#include "video_core/list_diag/cmd.h"
#include "video_core/texture_cache/types.h"

namespace VideoCommon {

using BufferId = Common::SlotId;

using VideoCore::Surface::PixelFormat;
using namespace Common::Literals;

/// EDEN_LOCK_HOLD_CENSUS=2 (docs/critical-path-study.md 10.158 item 1; measurement counter of AGENTS.md 4.1, removed with
/// the census): where the time of one GetFlushArea.trap(buffer) take goes inside ReadTrapFlushArea. The rasterizer's
/// LockHoldCensus::Hold arms `split` on the reading thread for that one take (and only with the key at 2); the stamps below
/// run only while `active`. Off: one thread_local bool read per ReadTrapFlushArea call and nothing else. On: two
/// steady_clock reads around the landing and two or four around the area (the stamps are inside the cache's lock, so they
/// lengthen the take by their own cost, a few tens of ns each).
namespace LockHoldSplit {
struct Split {
    bool active{};  ///< armed by the Hold of the GetFlushArea.trap(buffer) take, cleared by its destructor
    bool entered{}; ///< ReadTrapFlushArea ran inside this take (the take can also leave through the other channels' path)
    u64 land_ns{};  ///< LandDoneReadDownloads, when it ran
    u64 area_ns{};  ///< the early check IsRegionGpuModified before the landing plus ReadTraps::ReadArea (the area itself)
};
inline thread_local Split split{};

[[nodiscard]] inline u64 NowNs() {
    return static_cast<u64>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}
} // namespace LockHoldSplit

#ifdef __APPLE__
constexpr u32 NUM_VERTEX_BUFFERS = 16;
#else
constexpr u32 NUM_VERTEX_BUFFERS = 32;
#endif
constexpr u32 NUM_TRANSFORM_FEEDBACK_BUFFERS = 4;
constexpr u32 NUM_GRAPHICS_UNIFORM_BUFFERS = 32;
constexpr u32 NUM_COMPUTE_UNIFORM_BUFFERS = 8;
// Native Switch 2 compute programs bind up to 18 global memory ranges (Donkey Kong Bananza),
// so 16 was too few. The tracking bitmasks of the graphics stages are u32, which caps this at 32.
constexpr u32 NUM_STORAGE_BUFFERS = 32;
// Inventory 7.9.50 (M17 phase 2, stage B): native compute programs behind pointer arrays and tables bind 66 to 106
// storage buffers. Only compute grows (its masks are ComputeStorageMask); only the Vulkan pipeline cache passes this
// limit to the translator, OpenGL keeps NUM_STORAGE_BUFFERS.
constexpr u32 NUM_COMPUTE_STORAGE_BUFFERS = static_cast<u32>(Shader::Info::MAX_SSBOS);
constexpr u32 NUM_TEXTURE_BUFFERS = 32;
constexpr u32 NUM_STAGES = 5;

static_assert(NUM_GRAPHICS_UNIFORM_BUFFERS <= 32, "fast bitmask must fit u32");
static_assert(NUM_STORAGE_BUFFERS <= 32, "fast bitmask must fit u32");
static_assert(NUM_STORAGE_BUFFERS == Shader::Info::MAX_GRAPHICS_SSBOS,
              "the graphics storage buffers the translator gives are the ones the cache binds");
static_assert(NUM_COMPUTE_STORAGE_BUFFERS == ComputeStorageMask::BITS, "the compute masks hold every position");
static_assert(NUM_COMPUTE_STORAGE_BUFFERS >= NUM_STORAGE_BUFFERS);
// BC-S1: the storage slots of the sync memo are laid out by the numbers above.
static_assert(VideoCommon::GeometryBindingMemo::NumGraphicsStorageStages == NUM_STAGES);
static_assert(VideoCommon::GeometryBindingMemo::GraphicsStorageSlotsPerStage == NUM_STORAGE_BUFFERS);
static_assert(VideoCommon::GeometryBindingMemo::ComputeStorageSlots == NUM_COMPUTE_STORAGE_BUFFERS);

using UniformBufferSizes = std::array<std::array<u32, NUM_GRAPHICS_UNIFORM_BUFFERS>, NUM_STAGES>;
using ComputeUniformBufferSizes = std::array<u32, NUM_COMPUTE_UNIFORM_BUFFERS>;

enum class ObtainBufferSynchronize : u32 {
    NoSynchronize = 0,
    FullSynchronize = 1,
    SynchronizeNoDirty = 2,
};

enum class ObtainBufferOperation : u32 {
    DoNothing = 0,
    MarkAsWritten = 1,
    DiscardWrite = 2,
    MarkQuery = 3,
};

static constexpr BufferId NULL_BUFFER_ID{0};
static constexpr u32 DEFAULT_SKIP_CACHE_SIZE = static_cast<u32>(4_KiB);

struct Binding {
    DAddr device_addr{};
    GPUVAddr gpu_addr{};
    u32 size{};
    BufferId buffer_id;
    u32 segment_first{};
    u32 segment_count{};
    u32 segment_offset{};
    u32 segment_size{};
    bool segment_written{};
    /// Native storage bindings only (inventory 7.9.19), from the start of the binding; zero is the whole size.
    u32 mark_size{}; ///< What a written binding marks as written by the GPU
    u32 sync_size{}; ///< What is synchronized on every use; the rest once per frame

    bool operator==(const Binding&) const = default;
};

struct MultiRangeSegment {
    BufferId buffer_id;
    DAddr device_addr{};
    u32 size{};
};

struct TextureBufferBinding : Binding {
    PixelFormat format;
};

static constexpr Binding NULL_BINDING{
    .device_addr = 0,
    .size = 0,
    .buffer_id = NULL_BUFFER_ID,
};

template <typename Buffer>
struct HostBindings {
    boost::container::static_vector<Buffer*, NUM_VERTEX_BUFFERS> buffers;
    boost::container::static_vector<u64, NUM_VERTEX_BUFFERS> offsets;
    boost::container::static_vector<u64, NUM_VERTEX_BUFFERS> sizes;
    boost::container::static_vector<u64, NUM_VERTEX_BUFFERS> strides;
    u32 min_index{NUM_VERTEX_BUFFERS};
    u32 max_index{0};
};

class BufferCacheChannelInfo : public ChannelInfo {
public:
    BufferCacheChannelInfo() = delete;
    BufferCacheChannelInfo(Tegra::Control::ChannelState& state) noexcept : ChannelInfo(state) {}
    BufferCacheChannelInfo(const BufferCacheChannelInfo& state) = delete;
    BufferCacheChannelInfo& operator=(const BufferCacheChannelInfo&) = delete;

    Binding index_buffer;
    std::array<Binding, NUM_VERTEX_BUFFERS> vertex_buffers;
    std::array<std::array<Binding, NUM_GRAPHICS_UNIFORM_BUFFERS>, NUM_STAGES> uniform_buffers;
    std::array<std::array<Binding, NUM_STORAGE_BUFFERS>, NUM_STAGES> storage_buffers;
    std::array<std::array<TextureBufferBinding, NUM_TEXTURE_BUFFERS>, NUM_STAGES> texture_buffers;
    std::array<Binding, NUM_TRANSFORM_FEEDBACK_BUFFERS> transform_feedback_buffers;
    Binding count_buffer_binding;
    Binding indirect_buffer_binding;

    std::array<Binding, NUM_COMPUTE_UNIFORM_BUFFERS> compute_uniform_buffers;
    std::array<Binding, NUM_COMPUTE_STORAGE_BUFFERS> compute_storage_buffers;
    std::array<TextureBufferBinding, NUM_TEXTURE_BUFFERS> compute_texture_buffers;

    struct DynamicPoolRange {
        u64 base{};
        u64 end{};
    };
    u32 dynamic_storage_pool_size = 0;
    std::array<DynamicPoolRange, Shader::Info::MAX_DYNAMIC_STORAGE_POOL_SLOTS>
        dynamic_storage_pool_meta{};

    std::array<u32, NUM_STAGES> enabled_uniform_buffer_masks{};
    u32 enabled_compute_uniform_buffer_mask = 0;

    const UniformBufferSizes* uniform_buffer_sizes{};
    const ComputeUniformBufferSizes* compute_uniform_buffer_sizes{};

    std::array<u32, NUM_STAGES> enabled_storage_buffers{};
    std::array<u32, NUM_STAGES> written_storage_buffers{};
    ComputeStorageMask enabled_compute_storage_buffers{};
    ComputeStorageMask written_compute_storage_buffers{};

    u32 total_graphics_storage_buffers = 0;
    u32 total_compute_storage_buffers = 0;

    std::array<u32, NUM_STAGES> enabled_texture_buffers{};
    std::array<u32, NUM_STAGES> written_texture_buffers{};
    std::array<u32, NUM_STAGES> image_texture_buffers{};
    u32 enabled_compute_texture_buffers = 0;
    u32 written_compute_texture_buffers = 0;
    u32 image_compute_texture_buffers = 0;

    std::array<u32, NUM_GRAPHICS_UNIFORM_BUFFERS> uniform_cache_hits{};
    std::array<u32, NUM_GRAPHICS_UNIFORM_BUFFERS> uniform_cache_shots{};

    u32 uniform_buffer_skip_cache_size = DEFAULT_SKIP_CACHE_SIZE;

    bool has_deleted_buffers = false;

    std::array<u32, NUM_STAGES> dirty_uniform_buffers{};
    std::array<u32, NUM_STAGES> fast_bound_uniform_buffers{};
    std::array<std::array<u32, NUM_GRAPHICS_UNIFORM_BUFFERS>, NUM_STAGES>
        uniform_buffer_binding_sizes{};
};

template <class P>
class BufferCache : public VideoCommon::ChannelSetupCaches<BufferCacheChannelInfo> {
    // Page size for caching purposes.
    // This is unrelated to the CPU page size and it can be changed as it seems optimal.
#ifdef YUZU_LEGACY
    static constexpr u32 CACHING_PAGEBITS = 12;
#else
    static constexpr u32 CACHING_PAGEBITS = 16;
#endif
    static constexpr u64 CACHING_PAGESIZE = u64{1} << CACHING_PAGEBITS;

    static constexpr bool IS_OPENGL = P::IS_OPENGL;
    static constexpr bool HAS_PERSISTENT_UNIFORM_BUFFER_BINDINGS =
        P::HAS_PERSISTENT_UNIFORM_BUFFER_BINDINGS;
    static constexpr bool HAS_FULL_INDEX_AND_PRIMITIVE_SUPPORT =
        P::HAS_FULL_INDEX_AND_PRIMITIVE_SUPPORT;
    static constexpr bool NEEDS_BIND_UNIFORM_INDEX = P::NEEDS_BIND_UNIFORM_INDEX;
    static constexpr bool NEEDS_BIND_STORAGE_INDEX = P::NEEDS_BIND_STORAGE_INDEX;
    static constexpr bool USE_MEMORY_MAPS = P::USE_MEMORY_MAPS;
    static constexpr bool SEPARATE_IMAGE_BUFFERS_BINDINGS = P::SEPARATE_IMAGE_BUFFER_BINDINGS;
    static constexpr bool USE_MEMORY_MAPS_FOR_UPLOADS = P::USE_MEMORY_MAPS_FOR_UPLOADS;

#ifdef YUZU_LEGACY
    static constexpr s64 TARGET_THRESHOLD = 3_GiB;
#else
    static constexpr s64 TARGET_THRESHOLD = 4_GiB;
#endif

    static constexpr s64 DEFAULT_EXPECTED_MEMORY = 512_MiB;
    static constexpr s64 DEFAULT_CRITICAL_MEMORY = 1_GiB;

    // Debug Flags.

    static constexpr bool DISABLE_DOWNLOADS = true;

    using Maxwell = Tegra::Engines::Maxwell3D::Regs;

    using Runtime = typename P::Runtime;
    using Buffer = typename P::Buffer;
    using Async_Buffer = typename P::Async_Buffer;
    using MemoryTracker = typename P::MemoryTracker;

    struct OverlapResult {
        boost::container::small_vector<BufferId, 16> ids;
        DAddr begin;
        DAddr end;
        bool has_stream_leap = false;
    };

public:
    explicit BufferCache(Tegra::MaxwellDeviceMemoryManager& device_memory_, Runtime& runtime_);

    ~BufferCache();

    void TickFrame();
    // Once the diagnostic copy completes, preserve the ordinary retirement of later users.
    void ReleaseCommandReference() {
        std::scoped_lock lock{mutex};
        if constexpr (requires { runtime.command_pin; }) {
            runtime.command_pin.Release([this](Buffer&& allocation) {
                delayed_destruction_ring.Push(std::move(allocation));
            });
        }
    }
    // Pure lookup, called under mutex. Never creates/uploads a buffer or changes tracking.
    Buffer* CommandReference(DAddr address, u64 size) {
        if (!size || address >= (u64{1} << 34) || size > (u64{1} << 34) - address) return nullptr;
        const auto id = address ? page_table[address >> CACHING_PAGEBITS] : NULL_BUFFER_ID;
        if (!id || !slot_buffers[id].IsInBounds(address, static_cast<u32>(size))) return nullptr;
        return &slot_buffers[id];
    }


    bool BindMultiRangeStorage(const Binding& binding, bool is_written,
                               std::span<const MultiRangeSegment> pool);

    /// UM-1 (docs/unified-memory-plan.md 4.2), statistics only: classifies a binding as the draw uses it (the back/draw
    /// thread, under the cache lock). Asks BackStats::UnifiedMemoryProbes() first: nothing else runs without the line.
    /// `one_range`: false for a binding split in several ranges of the device address space.
    void NoteUnifiedMemoryBinding(VideoCommon::UnifiedMemory::Kind kind, bool has_buffer, DAddr device_addr, u64 size,
                                  bool one_range = true);

    /// Virtual range lookups served from the cache and walked again since the last call.
    std::pair<u64, u64> TakeVirtualRangeCounts() noexcept {
        return virtual_ranges.TakeCounts();
    }

    void PrepareGroupedStorage(std::span<const std::pair<Binding*, bool>> bindings,
                               std::vector<MultiRangeSegment>& pool);

    void ResolveMultiRangeStorage(Binding& binding, bool is_written,
                                  std::vector<MultiRangeSegment>& pool);

    /// Inventory 7.9.37 (P3): FindBuffer and ResolveMultiRangeStorage for one storage binding, from the memo of its
    /// position (`memo_stage` NUM_STAGES: compute) when nothing they depend on changed.
    void ResolveStorageBinding(size_t memo_stage, u32 index, Binding& binding, bool is_written,
                               std::vector<MultiRangeSegment>& pool);

    /// Resolves segments whose buffer was deleted by a join later in the same update.
    void RefreshMultiRangeSegments(std::vector<MultiRangeSegment>& pool);

    void UnmapGPUMemory(size_t as_id, GPUVAddr gpu_addr, size_t size);

    void WriteMemory(DAddr device_addr, u64 size, bool engine_write = false);

    void CachedWriteMemory(DAddr device_addr, u64 size);
    /// Caller holds mutex. A guest write that bypassed the CPU dirty-bit path.
    void NoteGuestWrite(DAddr device_addr, u64 size) {
        memory_tracker.RaiseDirtyGenerationRange(device_addr, size);
        NoteUniformWrite(device_addr, size);
    }

    bool OnCPUWrite(DAddr device_addr, u64 size);

    /// docs/critical-path-study.md 10.143 (BW1): the write states' holder, or null (nothing kept; the default). Under the
    /// cache's lock.
    [[nodiscard]] VideoCommon::BufferWriteStateKeeper* WriteStateKeeper() noexcept {
        return write_keeper.get();
    }
    /// BW1: the facts of the 4 KiB page of `page_addr` for ClassifyBufferPage. Under the cache's lock.
    [[nodiscard]] VideoCommon::BufferPageFacts WritePageFacts(DAddr page_addr);
    /// BW3: true when gpu_modified_ranges, async_downloads, read_downloads, or early_landed overlaps the 4 KiB page.
    /// Under the cache's lock.
    [[nodiscard]] bool HasPendingDownloadInPage(DAddr page_addr) const;
    /// BW2 (cpu_write_buffer_notice=verify): the states of the write's pages against the words of now, counted; a
    /// disagreement is logged. Under the cache's lock, before OnCPUWrite; only with WriteStateKeeper() not null.
    void CompareWriteStates(DAddr device_addr, u64 size);
    /// BW3 (cpu_write_buffer_notice=self, 10.235): Phase 2B CPU-only metadata finalization under the cache's lock for
    /// a subrange whose Phase 2A post-store Claim failed (never records Vulkan commands on the guest core).
    void FinalizeDeferredFallbackMetadata(DAddr sub_addr, u64 sub_size);
    [[nodiscard]] const VideoCommon::BufferWriteStates* WriteStates() const noexcept {
        return write_states;
    }

    /// docs/draw-path-plan.md 11 (E2a), the reader. Any thread, NO lock, relaxed loads: true only if the mirror
    /// (held_write_answer=mirror) has the bit of every page the range touches, which makes the answer of OnCPUWrite
    /// "held" (registered, GPU-modified, not a list page). False with the policy at `lock`, and for anything the mirror
    /// does not assert: the caller then takes the lock and asks OnCPUWrite as before. A true answer is kept on the
    /// calling thread for the recheck after its store (HeldWriteMirror::CompleteHeldAnswers, LW-B1).
    [[nodiscard]] bool HasHeldWriteMirror() const {
        return held_write_mirror != nullptr;
    }
    [[nodiscard]] bool HeldWriteMirrorCovers(DAddr device_addr, u64 size) const {
        return held_write_mirror && held_write_mirror->AnswerHeld(device_addr, size);
    }

    /// The same question without the mirror and without OnCPUWrite's effects (no application, no counters, no
    /// retirement): registered and GPU-modified. Under the cache's lock; what `verify` compares a mirror hit with.
    [[nodiscard]] bool HeldWriteAnswerLocked(DAddr device_addr, u64 size);

    /// Returns the bytes copied back from the GPU (0: nothing there was GPU-modified and still to download).
    u64 DownloadMemory(DAddr device_addr, u64 size);

    /// docs/draw-path-plan.md 32.182 (native_read_back=trap): DownloadMemory for a guest read that took a trap, and with it
    /// the GPU writes over the pages read before (cpu_read_ranges) when a trapped read asked for them since the last one:
    /// the reads that usually follow find nothing left to flush. Port of DownloadMemoryForRead of xLichx 1d471c6 without
    /// its asynchronous submission (still a synchronous download, as DownloadMemory). Returns the bytes copied back.
    u64 DownloadMemoryForRead(DAddr device_addr, u64 size, DAddr required_addr = 0, u64 required_size = 0,
                              bool force_sync = false);

    /// docs/draw-path-plan.md 32.182: whether the read traps act for the current channel (the policy at trap and a native
    /// channel). Under the cache's lock.
    [[nodiscard]] bool ReadTrapsActive() const {
        return VideoCommon::ReadTraps::Active(read_traps_policy, AsyncBufferDownloads());
    }

    /// docs/draw-path-plan.md 32.182: a guest read of [device_addr, device_addr + size) with the traps active, the texture
    /// cache's area (if any) in hand: the read consumes the traps of the area it gets, flushes when the buffer cache holds
    /// GPU writes there (the old path waited for the fence), and its pages join cpu_read_ranges. Under the cache's lock.
    [[nodiscard]] VideoCore::RasterizerDownloadArea ReadTrapFlushArea(
        DAddr device_addr, u64 size, const std::optional<VideoCore::RasterizerDownloadArea>& texture_area);

    /// docs/draw-path-plan.md 32.186 step 2 (trap-async): the tick of the read download the last DownloadMemoryForRead
    /// recorded, taken once (0: none, the read's bytes are in guest memory). Under the cache's lock, by the operation.
    [[nodiscard]] u64 TakeReadDownloadTick() {
        return std::exchange(last_read_download_tick, u64{0});
    }

    /// Monotonic count of landings that dropped a reader-claimed early entry because an unlisted mid-Gather was in
    /// flight (critical-path-study.md 10.222 and 10.223). Read under the cache's mutex.
    [[nodiscard]] u64 DroppedRequiredEpoch() const noexcept {
        return dropped_required_epoch;
    }

    /// Records the exact main-queue tick that render-thread packet `packet` was recorded into (lock-free, from R).
    void RecordPacketTick(u64 packet, u64 tick) noexcept {
        auto& slot = packet_ticks[packet & (kPacketTickSlots - 1)];
        slot.tick.store(tick, std::memory_order_relaxed);
        slot.packet.store(packet, std::memory_order_release);
    }

    /// The reader's side, without the cache's lock: waits for the device to reach `tick` (or side-queue value).
    void WaitReadDownloadTick(u64 tick) {
        if constexpr (!IS_OPENGL && USE_MEMORY_MAPS) {
            if constexpr (requires { runtime.WaitSideCopy(tick); }) {
                if ((tick & VideoCommon::ReadDownloads::kSideTickBit) != 0) {
                    runtime.WaitSideCopy(tick & ~VideoCommon::ReadDownloads::kSideTickBit);
                    return;
                }
            }
            runtime.WaitForHostRead(tick);
        }
    }

    /// The reader's side, under the cache's lock: lands every read download up to `tick` (or side value), oldest first.
    std::size_t LandReadDownloads(u64 tick) {
        if constexpr (!IS_OPENGL && USE_MEMORY_MAPS) {
            const bool is_side = (tick & VideoCommon::ReadDownloads::kSideTickBit) != 0;
            const u64 main_tick = is_side ? runtime.HostReadDoneTick() : tick;
            u64 side_val = 0;
            if constexpr (requires { runtime.SideCopyDoneValue(); }) {
                side_val = is_side ? (tick & ~VideoCommon::ReadDownloads::kSideTickBit)
                                   : (read_downloads.HasSideEntries() ? runtime.SideCopyDoneValue() : u64{0});
            }
            if (read_landing_batch) {
                std::vector<VideoCommon::ReadDownloads::Entry<Async_Buffer>> batch;
                batch.reserve(read_downloads.Size());
                const auto push = [&batch](VideoCommon::ReadDownloads::Entry<Async_Buffer>& entry) {
                    batch.push_back(std::move(entry));
                };
                std::size_t popped = read_downloads.PopUpTo(main_tick, push);
                if (side_val != 0) {
                    popped += read_downloads.PopSideUpTo(side_val, push);
                }
                LandReadDownloadBatch(batch);
                return popped;
            }
            const auto land_one = [this](VideoCommon::ReadDownloads::Entry<Async_Buffer>& entry) {
                LandReadDownload(entry);
            };
            std::size_t popped = read_downloads.PopUpTo(main_tick, land_one);
            if (side_val != 0) {
                popped += read_downloads.PopSideUpTo(side_val, land_one);
            }
            return popped;
        } else {
            return 0;
        }
    }

    /// docs/draw-path-plan.md 32.188 (native_read_back=trap-early; after BufferCache::RecordEarlyDownloads of xLichx
    /// 1d471c6): copies the GPU writes over the pages read before (cpu_read_ranges) noted since the last call into one
    /// deferred staging, as a read download in flight that no reader waits for yet, without submitting. By E with R caught
    /// up (after a dispatch, at TickFrame), under the cache's lock: the work that wrote the bytes is recorded before the
    /// copies. Returns true when it recorded copies: the caller flushes once the locks are released (PD2-E4-B2).
    [[nodiscard]] bool RecordEarlyDownloads();
    /// docs/critical-path-study.md 10.141 DC1 (census of DC3, delta DC3-B3 of 10.142): whether early downloads are
    /// pending (trap-early noted GPU writes over pages read before), whatever RecordEarlyDownloads records or drops.
    /// Changes nothing. Under the cache's lock, by E.
    [[nodiscard]] bool HasEarlyPending() const {
        // download_lots=positional (docs/critical-path-study.md 10.152 SB2): or waiting in a packet's lot.
        return !early_pending.Empty() ||
               (download_lots_positional && lot_ring.HasPending(VideoCommon::DownloadLots::Kind::Early));
    }
    [[nodiscard]] bool DownloadLotsPositional() const noexcept {
        return download_lots_positional;
    }

    /// docs/critical-path-study.md 10.152 SB2 (download_lots=positional): the rasterizer hands its seat probe before the
    /// render thread runs, and takes it back (null) once it is joined; every lot left pending then joins the cache's. Under
    /// the cache's lock (the caller takes it). Returns whether the lots are kept by position from here on.
    bool SetDownloadLotSeat(VideoCommon::DownloadLots::SeatProbe probe, const void* context) {
        if (probe == nullptr) {
            lot_ring.FoldUpTo(VideoCommon::DownloadLots::kEverything, LotCacheOf());
        }
        lot_seat_probe = probe;
        lot_seat_context = context;
        download_lots_positional = download_lots_policy && probe != nullptr;
        return download_lots_positional;
    }

    /// EDEN_UBO_GPU_PAGE_FILTER=1 (experiment): a uniform buffer on pages the session's GPU-written bits never saw skips
    /// the memory tracker's walk. Hole, declared: a buffer copy marks its whole destination GPU-modified in the tracker
    /// but only the source's modified intervals in the bits, so such a destination can read as clean here.
    [[nodiscard]] bool UniformMaybeGpuModified(DAddr device_addr, u64 size) {
        static const bool filter = [] {
            const char* v = std::getenv("EDEN_UBO_GPU_PAGE_FILTER");
            const bool on = v != nullptr && v[0] == '1';
            if (on) {
                LOG_INFO(HW_GPU, "[UniformBuffers] EDEN_UBO_GPU_PAGE_FILTER=1 (experiment): uniform buffers on pages "
                                 "never written by the GPU skip the GPU-modified walk");
            }
            return on;
        }();
        if (filter && gpu_written_lists && !VideoCommon::SessionGpuWrittenPages().Any(device_addr, size)) {
            return false;
        }
        return memory_tracker.IsRegionGpuModified(device_addr, size);
    }

    /// Lands every read download the device already ran, oldest first (any thread, under the cache's lock).
    void LandDoneReadDownloads() {
        if constexpr (!IS_OPENGL && USE_MEMORY_MAPS) {
            if (!read_downloads.Empty()) {
                (void)LandReadDownloads(runtime.HostReadDoneTick());
            }
        }
    }

    /// docs/draw-path-plan.md 32.186: a guest read outside a native channel hands the core `area` too: its traps are
    /// forgotten as ReadTrapFlushArea forgets them, so every area a core keeps had its traps forgotten when it was made.
    /// Under the cache's lock.
    void ForgetReadTraps(const VideoCore::RasterizerDownloadArea& area) {
        if (area.end_address > area.start_address) {
            read_trapped_ranges.Forget(static_cast<DAddr>(area.start_address),
                                       static_cast<u64>(area.end_address - area.start_address));
        }
    }

    /// docs/gpu-produced-data-plan.md 15.44 (CL-D18): the pages of a positive entry become list pages, before the held CPU
    /// writes are applied, so that their application retires on a first read as on a known page. Returns the new pages.
    /// Under the cache's lock, by the front with the back drained (AGENTS.md 4) or by the only GPU thread.
    u32 RegisterGpuWrittenListPages(std::span<const VideoCommon::GpuWrittenList::Chunk> chunks);

    /// docs/gpu-produced-data-plan.md 15.13 step 5 with 15.15: the words of a command list entry in a page the GPU wrote,
    /// after RegisterGpuWrittenListPages and the application of the held CPU writes (15.42): the entry is downloaded
    /// (DownloadMemory) and composed (gpu_written_list.h): the copy from the submission (`submitted`, empty when there is
    /// none) with the provenance's bytes from memory. Same lock and threads as RegisterGpuWrittenListPages.
    VideoCommon::GpuWrittenList::EntryRead ReadGpuWrittenList(std::span<const VideoCommon::GpuWrittenList::Chunk> chunks,
                                                              std::span<const u8> submitted, std::span<u8> out);

    /// docs/gpu-produced-data-plan.md 15.59 (LW-1): the front's snapshot of every known list page, after
    /// RegisterGpuWrittenListPages and the application of the held CPU writes, as ReadGpuWrittenList: downloads what is
    /// dirty over all list pages and fills `snapshot` (cut epoch `epoch`, the CPU-overwrite generation read here) with
    /// the provenance's bytes inside them. Returns the bytes downloaded. Same lock and threads as ReadGpuWrittenList.
    u64 SnapshotGpuWrittenLists(u64 epoch, VideoCommon::GpuWrittenList::ListSnapshot& snapshot);

    /// docs/draw-path-plan.md 32.42 (LW-2 step a): the writes of the method that runs between Begin and End (a compute
    /// dispatch, a DMA copy) are producers whose list pages get a copy (RecordListedPageCopies); every other write over a
    /// list page makes its copy stale. Under the cache's lock, by E (R caught up).
    void BeginListCopyProducer() noexcept {
        list_copy_producer = true;
    }
    void EndListCopyProducer() noexcept {
        list_copy_producer = false;
    }
    /// Records a 4 KiB copy of every list page a producer wrote since the last call, at the current tick. True when it
    /// recorded one: the caller flushes the scheduler right after releasing the cache's lock (PD2-E4-B2), so the copy's
    /// tick is submitted before the front can wait for it. Under the cache's lock, by E.
    [[nodiscard]] bool RecordListedPageCopies();
    /// docs/critical-path-study.md 10.168 item 2 (DC3, option A): whether RecordListedPageCopies has pages to copy. Changes
    /// nothing. Under the cache's lock, by E.
    [[nodiscard]] bool HasPendingListCopies() const {
        if constexpr (LIST_PAGE_COPIES) {
            return list_page_copies.HasPending();
        } else {
            return false;
        }
    }
    /// docs/critical-path-study.md 10.133 B2: whether a buffer operation's write over [device_addr, + size) meets a list
    /// page, i.e. whether it would leave a page copy for RecordListedPageCopies (the test of NoteListPageBufferMutation).
    /// Changes nothing. Under the cache's lock, by E.
    [[nodiscard]] bool MeetsListPages(DAddr device_addr, u64 size) const;
    /// docs/critical-path-study.md 10.135 B2-B2: the decision "no GPU wait" of a posted or staged DMA buffer operation,
    /// valid only while it runs (DMACopy, DMAClear): set and cleared by E under the cache's lock, in the same take. While
    /// set, the write synchronizations of the body (WriteSyncWaits) follow it instead of the fence settings, so a change
    /// of accuracy after the decision cannot make the operation reach the scheduler inside its detached scope. Unset: the
    /// settings, as before.
    void BeginBufferOpNoGpuWait() noexcept {
        buffer_op_no_gpu_wait = true;
    }
    void EndBufferOpNoGpuWait() noexcept {
        buffer_op_no_gpu_wait = false;
    }

    std::optional<VideoCore::RasterizerDownloadArea> GetFlushArea(DAddr device_addr, u64 size);

    bool InlineMemory(DAddr dest_address, size_t copy_size, std::span<const u8> inlined_buffer);
    /// Batched inline upload of the same payload to multiple device addresses under one cache lock, one staging
    /// allocation, and one pre/post copy barrier pair (avoids N locks and N barriers in indirect resets).
    void InlineMemoryBatch(std::span<const DAddr> dest_addresses, std::span<const u8> inlined_buffer,
                           bool defer_active, std::vector<u8>& uploaded_flags);

    void BindGraphicsUniformBuffer(size_t stage, u32 index, GPUVAddr gpu_addr, u32 size);

    void DisableGraphicsUniformBuffer(size_t stage, u32 index);

    /// geometry: false for a mesh draw (B4), which has no index, vertex or transform feedback buffers.
    void UpdateGraphicsBuffers(bool is_indexed, bool geometry = true);

    void UpdateComputeBuffers(bool invalidate_uniforms = true);

    void BindHostGeometryBuffers(bool is_indexed);

    void PrepareGraphicsUniforms();

    void BindHostStageBuffers(size_t stage, bool drain_uniforms = true);

    void BindHostComputeBuffers();

    void SetUniformBuffersState(const std::array<u32, NUM_STAGES>& mask,
                                const UniformBufferSizes* sizes);

    void SetComputeUniformBufferState(u32 mask, const ComputeUniformBufferSizes* sizes);

    void UnbindGraphicsStorageBuffers(size_t stage);

    /// `indirect_offset` other than VideoCommon::NO_TABLE_ENTRY: the buffer pointer is in a table the constant buffer
    /// word points to (inventory 7.9.42, Shader::StorageBufferDescriptor::indirect_offset).
    /// `is_bindless_cbuf`: Ampere cx[URn] packed descriptor ((gpu_va >> 4) in bits [44:0], (size >> 4) in bits [63:45]).
    bool BindGraphicsStorageBuffer(size_t stage, size_t ssbo_index, u32 cbuf_index, u32 cbuf_offset,
                                   bool is_written, u32 indirect_offset, bool is_bindless_cbuf = false);

    void UnbindGraphicsTextureBuffers(size_t stage);

    void BindGraphicsTextureBuffer(size_t stage, size_t tbo_index, GPUVAddr gpu_addr, u32 size,
                                   PixelFormat format, bool is_written, bool is_image);

    void UnbindComputeStorageBuffers();

    /// `write_extent` is the proven write extent of the program for this descriptor (inventory 7.9.26); "unknown" (`{}`)
    /// is what a caller without the proof passes. `indirect_offset` as in BindGraphicsStorageBuffer (inventory 7.9.42).
    void BindComputeStorageBuffer(size_t ssbo_index, u32 cbuf_index, u32 cbuf_offset, bool is_written,
                                  const Shader::StorageWriteExtent& write_extent, u32 indirect_offset,
                                  bool is_bindless_cbuf = false);

    /// Scan all enabled constant buffers named in `arrays`, coalesce contiguous GPU VA runs into up to `pool_size`
    /// storage buffer slots starting at `base_ssbo_index`, and record exact `[base, end)` metadata for the shader.
    void BindComputeDynamicPointerPool(size_t base_ssbo_index, u32 pool_size,
                                       std::span<const Shader::DynamicPointerArray> arrays);

    void UnbindComputeTextureBuffers();

    void BindComputeTextureBuffer(size_t tbo_index, GPUVAddr gpu_addr, u32 size, PixelFormat format,
                                  bool is_written, bool is_image);

    [[nodiscard]] std::pair<Buffer*, u32> ObtainBuffer(GPUVAddr gpu_addr, u32 size,
                                                       ObtainBufferSynchronize sync_info,
                                                       ObtainBufferOperation post_op);

    [[nodiscard]] std::pair<Buffer*, u32> ObtainCPUBuffer(DAddr gpu_addr, u32 size,
                                                          ObtainBufferSynchronize sync_info,
                                                          ObtainBufferOperation post_op);
    void FlushCachedWrites();

    /// Return true when there are uncommitted buffers to be downloaded
    [[nodiscard]] bool HasUncommittedFlushes() const noexcept;
    /// docs/critical-path-study.md 10.178 FN2-D1 (posted_fence=post): HasUncommittedFlushes with the pending lots of
    /// download_lots=positional only up to the calling thread's position (its seat): the render thread playing a posted fence
    /// does not count lots of later packets, so it neither makes a non-stub fence nor submits for them. Under the cache's lock.
    [[nodiscard]] bool HasUncommittedFlushesAtSeat() const;

    void AccumulateFlushes();

    /// Return true when the caller should wait for async downloads
    [[nodiscard]] bool ShouldWaitAsyncFlushes() const noexcept;

    /// Commit asynchronous downloads
    void CommitAsyncFlushes();
    void CommitAsyncFlushesHigh();

    /// Pop asynchronous downloads
    void PopAsyncFlushes();
    void PopAsyncBuffers();

    /// Translate the GPU addresses (false when one is unmapped), then DMACopyDevice / DMAClearDevice.
    bool DMACopy(GPUVAddr src_address, GPUVAddr dest_address, u64 amount);

    bool DMAClear(GPUVAddr src_address, u64 amount, u32 value);

    /// docs/critical-path-study.md 10.138 (B2a): the operation on device addresses already translated, with no
    /// translation of its own: a caller that verified a device range (a posted or staged buffer operation) passes that
    /// range, so the operation touches the pages it checked even if the GPU mapping moved after the check. A clear's
    /// `amount` is in words, as DMAClear's. Under the cache's lock.
    bool DMACopyDevice(DAddr cpu_src_address, DAddr cpu_dest_address, u64 amount);

    bool DMAClearDevice(DAddr cpu_dst_address, u64 amount, u32 value);

    /// Return true when a CPU region is modified from the GPU
    /// Caller holds mutex. Query an existing allocation without creating or synchronizing it.
    [[nodiscard]] Buffer* FindExistingBufferForRead(DAddr addr, u32 size) {
        if (addr == 0 || (addr >> CACHING_PAGEBITS) >= page_table.size()) {
            return nullptr;
        }
        const BufferId id = page_table[addr >> CACHING_PAGEBITS];
        return id && slot_buffers[id].IsInBounds(addr, size) ? &slot_buffers[id] : nullptr;
    }

    template <class Func>
    void ForEachGpuModifiedRange(DAddr addr, u64 size, Func&& visit) {
        gpu_modified_ranges.ForEachInRange(addr, size, std::forward<Func>(visit));
    }

    [[nodiscard]] bool IsRegionGpuModified(DAddr addr, size_t size);

    /// The guest CPU reads [addr, addr + size) (a reactive flush asked for it): without
    /// AsyncBufferDownloads, GPU writes there are still copied back at fences from now on.
    void NoteCpuRead(DAddr addr, size_t size);

    /// docs/draw-path-plan.md 18.2 item 5 and 20.1 (under the cache lock): what WriteMemory over the region would find:
    /// nothing (no range the GPU wrote, and the tracker's pages already CPU-modified and untracked with no cached write;
    /// a page no buffer covers has the state of a fresh manager), a page it would change, or a range the GPU wrote. Asks
    /// without counting and changes nothing.
    enum class WriteImpact : u8 { Quiet, Armed, GpuModified };
    [[nodiscard]] WriteImpact ClassifyWrite(DAddr addr, size_t size);

    /// Return true when a region is registered on the cache
    [[nodiscard]] bool IsRegionRegistered(DAddr addr, size_t size);

    /// docs/speed-round.md V10.3 item 1, statistics only (the draw thread, under the cache locks, after the draw's
    /// buffers were updated): Common::CityHash64 of the graphics bindings as bound now (device address and size, by
    /// stage and slot for the enabled uniform and storage buffers; every vertex binding; the index binding), and the
    /// binding epoch.
    [[nodiscard]] VideoCommon::DrawPathStats::BindingHashes HashDrawBindings() const;

    /// Return true when a CPU region is modified from the CPU
    [[nodiscard]] bool IsRegionCpuModified(DAddr addr, size_t size);

    void SetDrawIndirect(
        const Tegra::Engines::Maxwell3D::DrawManager::IndirectParams* current_draw_indirect_) {
        current_draw_indirect = current_draw_indirect_;
    }

    [[nodiscard]] std::pair<Buffer*, u32> GetDrawIndirectCount();

    [[nodiscard]] std::pair<Buffer*, u32> GetDrawIndirectBuffer();

    template <typename Func>
    void BufferOperations(Func&& func) {
        do {
            channel_state->has_deleted_buffers = false;
            func();
        } while (channel_state->has_deleted_buffers);
    }

    void NoteQuietUniformWrite(DAddr addr, u64 size) {
        NoteHandleSnapWriteNoLock(addr, size);
        if (quiet_uniform_writes_lost) {
            return;
        }
        if (pending_quiet_uniform_writes.size() >= 256) {
            quiet_uniform_writes_lost = true;
            pending_quiet_uniform_writes.clear();
            return;
        }
        pending_quiet_uniform_writes.emplace_back(addr, size);
    }

    [[nodiscard]] VerifyUniformWriteLog::WriteScope BeginExternalUniformWrite() {
        return VerifyUniformWriteLog::WriteScope{verify_uniform_writes.get()};
    }

    /// Called after storing guest bytes, without buffer_cache.mutex.
    void NoteExternalUniformWrite(DAddr addr, u64 size, bool approximate = false) noexcept {
        if (size == 0) {
            return;
        }
        std::atomic_thread_fence(std::memory_order_seq_cst);
        NoteHandleSnapWriteNoLock(addr, size);
        if ((kept_page_filter.load(std::memory_order_relaxed) & KeepPageMask(addr, size)) == 0) {
            return;
        }

        const auto publish = [&] { return PublishExternalUniformPages(addr, size); };
        if (verify_uniform_writes) [[unlikely]] {
            const DAddr end = addr + size;
            verify_uniform_writes->PublishWrite(addr, end, publish, approximate);
        } else {
            publish();
        }
    }

    bool PublishExternalUniformPages(DAddr addr, u64 size) noexcept {
        if (external_uniform_pages.Publish(addr, size)) {
            external_quiet_epoch.fetch_add(1, std::memory_order_release);
            return true;
        }
        return false;
    }

    void PublishUniformKeepPages(DAddr addr, u64 size) noexcept {
        const u64 mask = KeepPageMask(addr, size);
        if ((kept_page_filter.load(std::memory_order_relaxed) & mask) != mask) {
            kept_page_filter.fetch_or(mask, std::memory_order_seq_cst);
        }
    }

    void NoteExternalQuietUniformWrite() noexcept {
        NoteHandleSnapWriteAllNoLock();
        const auto publish = [&] {
            external_quiet_epoch.fetch_add(1, std::memory_order_release);
            return true;
        };
        if (verify_uniform_writes) [[unlikely]] {
            verify_uniform_writes->PublishWrite(0, 0, publish);
        } else {
            publish();
        }
    }

    void InvalidateAllUniformKeeps() noexcept {
        if constexpr (requires { runtime.ClearUniformPoolEntries(); }) {
            if (uniform_pool_enabled) [[likely]] {
                runtime.ClearUniformPoolEntries();
                kept_page_filter.store(0, std::memory_order_relaxed);
            }
        } else if constexpr (requires { runtime.ClearUniformPool(); }) {
            if (uniform_pool_enabled) [[likely]] {
                runtime.ClearUniformPool();
                kept_page_filter.store(0, std::memory_order_relaxed);
            }
        }
        if (kept_uniform_count == 0) {
            return;
        }
        for (auto& stage_slots : uniform_keeps) {
            for (auto& slot : stage_slots) {
                slot.kept = false;
            }
        }
        kept_uniform_count = 0;
        kept_page_filter = 0;
        if (uniform_keep_pages != nullptr) {
            uniform_keep_pages->Clear();
        }
    }

    void ClearUniformKeep(size_t stage, u32 slot) noexcept {
        if (kept_uniform_count == 0) [[likely]] {
            return;
        }
        if (stage >= NUM_STAGES || slot >= NUM_GRAPHICS_UNIFORM_BUFFERS) {
            return;
        }
        auto& k = uniform_keeps[stage][slot];
        if (k.kept) {
            k.kept = false;
            if (uniform_keep_pages != nullptr) {
                uniform_keep_pages->Remove(KeepSlot(stage, slot));
            }
            if (--kept_uniform_count == 0) {
                kept_page_filter = 0;
            }
        }
    }

    /// EDEN_KEEP_PAGE_FILTER=1 (experiment, docs/critical-path-study.md 10.128 E1): a 64-bit filter of the pages that hold a
    /// live uniform keep lets NoteUniformWrite return without the 160-slot sweep when a write touches none of them. It may
    /// only err toward sweeping: bits are added in SetUniformKeep and dropped only when kept_uniform_count reaches zero (a
    /// keep that is replaced or cleared leaves its bits behind, which costs a sweep and never a missed invalidation).
    /// The experiment controls the locked sweep; external writers always consult the atomic filter.
    [[nodiscard]] static bool KeepPageFilterEnabled() {
        static const bool on = [] {
            const char* v = std::getenv("EDEN_KEEP_PAGE_FILTER");
            const bool enabled = v != nullptr && v[0] == '1';
            if (enabled) {
                LOG_INFO(HW_GPU, "[UniformKeep] EDEN_KEEP_PAGE_FILTER=1 (experiment): a write that touches no page of a live "
                                 "keep skips the keep sweep");
            }
            return enabled;
        }();
        return on;
    }

    /// Hash of a byte range to the filter: bit (page & 63) for every 4 KiB page it touches, all ones from 64 pages up (and
    /// on wrap-around), so a wide range always meets any non-empty filter. A zero-sized range counts as its first page.
    [[nodiscard]] static u64 KeepPageMask(DAddr addr, u64 size) noexcept {
        const u64 first = addr >> 12;
        const u64 last = size == 0 ? first : (addr + size - 1) >> 12;
        if (last < first || last - first >= 63) {
            return ~u64{0};
        }
        const u64 pages = last - first + 1;
        return std::rotl((u64{1} << pages) - 1, static_cast<int>(first & 63));
    }

    void SetUniformKeep(size_t stage, u32 slot, DAddr addr, u32 size) noexcept {
        if (stage >= NUM_STAGES || slot >= NUM_GRAPHICS_UNIFORM_BUFFERS) {
            return;
        }
        PublishUniformKeepPages(addr, size);
        auto& k = uniform_keeps[stage][slot];
        if (!k.kept) {
            ++kept_uniform_count;
        }
        k.addr = addr;
        k.size = size;
        k.kept = true;
        if (uniform_keep_pages != nullptr) {
            // 10.145 UB1 with 10.147 BW-B1: the keep's pages are owned in the ledger in the same place, under the same lock,
            // as the keep goes live, so no write asked after this finds the page without its keep.
            uniform_keep_pages->Add(KeepSlot(stage, slot), addr, size);
        }
        if (write_keeper) {
            // 10.147 BW-B1: publishing a keep revokes the write state of its pages, in the same place: a quiet page would
            // let a write skip the keep's invalidation. Classified again at the release (a page with a keep is never quiet).
            write_keeper->Revoke(addr, size);
        }
    }

    [[nodiscard]] u64 HandleSnapEpoch() const noexcept {
        return handle_snap_epoch.load(std::memory_order_acquire);
    }

    [[nodiscard]] u64 HandleSnapEpochSeqCst() const noexcept {
        return handle_snap_epoch.load(std::memory_order_seq_cst);
    }

    static constexpr std::uint64_t kHandleSnapBitmapPages = std::uint64_t{1} << (34 - Core::DEVICE_PAGEBITS);
    static constexpr std::size_t kHandleSnapBitmapWords = static_cast<std::size_t>(kHandleSnapBitmapPages / 64);

    [[nodiscard]] bool HandleSnapBitmapAny(DAddr addr, u64 size) const noexcept {
        if (watched_handle_page_count.load(std::memory_order_relaxed) == 0 || size == 0) [[likely]] {
            return false;
        }
        const auto* const words = handle_snap_bitmap_ptr.load(std::memory_order_acquire);
        if (words == nullptr) [[unlikely]] {
            return false;
        }
        const u64 first = addr >> Core::DEVICE_PAGEBITS;
        if (first >= kHandleSnapBitmapPages) {
            return false;
        }
        const u64 end = addr + size - 1;
        const u64 last = end < addr ? kHandleSnapBitmapPages - 1
                                    : (std::min)(end >> Core::DEVICE_PAGEBITS, kHandleSnapBitmapPages - 1);
        if (first == last) [[likely]] {
            return ((words[first >> 6].load(std::memory_order_relaxed) >> (first & 63)) & 1) != 0;
        }
        for (u64 page = first; page <= last;) {
            const u64 bit_off = page & 63;
            const u64 bits = (std::min)(u64{64} - bit_off, last - page + 1);
            const u64 mask = (bits == 64 ? ~u64{0} : (u64{1} << bits) - 1) << bit_off;
            if ((words[page >> 6].load(std::memory_order_relaxed) & mask) != 0) [[unlikely]] {
                return true;
            }
            page += bits;
        }
        return false;
    }

    void NoteHandleSnapWriteNoLock(DAddr addr, u64 size) noexcept {
        if (HandleSnapBitmapAny(addr, size)) [[unlikely]] {
            handle_snap_epoch.fetch_add(1, std::memory_order_release);
        }
    }

    void NoteHandleSnapWriteAllNoLock() noexcept {
        if (watched_handle_page_count.load(std::memory_order_relaxed) != 0) [[unlikely]] {
            handle_snap_epoch.fetch_add(1, std::memory_order_release);
        }
    }

    /// Caller holds buffer_cache.mutex.
    [[nodiscard]] bool HandleSnapMayHoldPageLocked(DAddr page_addr) const noexcept {
        if (watched_handle_page_count.load(std::memory_order_relaxed) == 0) [[likely]] {
            return false;
        }
        const auto* const words = handle_snap_bitmap_ptr.load(std::memory_order_acquire);
        const u64 page = page_addr >> Core::DEVICE_PAGEBITS;
        if (words == nullptr || page >= kHandleSnapBitmapPages) {
            return false;
        }
        return ((words[page >> 6].load(std::memory_order_relaxed) >> (page & 63)) & 1) != 0;
    }

    /// Caller holds buffer_cache.mutex. Registers write-protection watches on clean handle-table pages so any
    /// guest CPU store traps through OnCPUWrite -> NoteUniformWrite -> InvalidateHandleSnapRangeLocked.
    void WatchHandleSnapPages(std::span<const DAddr> pages) {
        static constexpr std::size_t kMaxWatchedHandlePages = 512;
        if (pages.empty() || pages.size() > kMaxWatchedHandlePages) {
            return;
        }
        auto* words = handle_snap_bitmap_ptr.load(std::memory_order_relaxed);
        if (words == nullptr) [[unlikely]] {
            handle_snap_bitmap_storage = std::make_unique<std::atomic<u64>[]>(kHandleSnapBitmapWords);
            words = handle_snap_bitmap_storage.get();
            handle_snap_bitmap_ptr.store(words, std::memory_order_release);
        }
        if (watched_handle_page_count.load(std::memory_order_relaxed) + pages.size() > kMaxWatchedHandlePages) {
            ClearAllHandleSnapWatchesLocked();
        }
        for (const DAddr raw_page : pages) {
            const u64 page_idx = raw_page >> Core::DEVICE_PAGEBITS;
            if (page_idx >= kHandleSnapBitmapPages) {
                continue;
            }
            const u64 bit = u64{1} << (page_idx & 63);
            if ((words[page_idx >> 6].load(std::memory_order_relaxed) & bit) != 0) {
                continue;
            }
            const DAddr page = page_idx << Core::DEVICE_PAGEBITS;
            if (write_keeper) {
                write_keeper->Revoke(page, Core::DEVICE_PAGESIZE);
            }
            words[page_idx >> 6].fetch_or(bit, std::memory_order_seq_cst);
            watched_handle_page_count.fetch_add(1, std::memory_order_release);
            watched_handle_pages.push_back(page);
            InvalidateWrittenMarkMemo();
            device_memory.UpdatePagesCachedCount(page, Core::DEVICE_PAGESIZE, 1);
        }
    }

    /// Caller holds buffer_cache.mutex. Releases watched handle-table pages overlapping [addr, addr + size) in O(pages).
    void InvalidateHandleSnapRangeLocked(DAddr addr, u64 size) {
        if (watched_handle_page_count.load(std::memory_order_relaxed) == 0 || size == 0) [[likely]] {
            return;
        }
        auto* const words = handle_snap_bitmap_ptr.load(std::memory_order_relaxed);
        if (words == nullptr) [[unlikely]] {
            return;
        }
        const u64 first = addr >> Core::DEVICE_PAGEBITS;
        if (first >= kHandleSnapBitmapPages) {
            return;
        }
        const u64 end = addr + size - 1;
        const u64 last = end < addr ? kHandleSnapBitmapPages - 1
                                    : (std::min)(end >> Core::DEVICE_PAGEBITS, kHandleSnapBitmapPages - 1);
        if (first == last) [[likely]] {
            auto& word = words[first >> 6];
            const u64 bit = u64{1} << (first & 63);
            if ((word.load(std::memory_order_relaxed) & bit) == 0) [[likely]] {
                return;
            }
            word.fetch_and(~bit, std::memory_order_release);
            watched_handle_page_count.fetch_sub(1, std::memory_order_release);
            handle_snap_epoch.fetch_add(1, std::memory_order_release);
            device_memory.UpdatePagesCachedCount(first << Core::DEVICE_PAGEBITS, Core::DEVICE_PAGESIZE, -1);
            return;
        }
        boost::container::small_vector<DAddr, 16> removed;
        for (u64 page = first; page <= last;) {
            const u64 bit_off = page & 63;
            const u64 bits = (std::min)(u64{64} - bit_off, last - page + 1);
            const u64 mask = (bits == 64 ? ~u64{0} : (u64{1} << bits) - 1) << bit_off;
            auto& word = words[page >> 6];
            const u64 hit = word.load(std::memory_order_relaxed) & mask;
            if (hit != 0) [[unlikely]] {
                word.fetch_and(~hit, std::memory_order_release);
                u64 rem = hit;
                const u64 word_base = (page >> 6) << 6;
                while (rem != 0) {
                    const u64 b = static_cast<u64>(std::countr_zero(rem));
                    removed.push_back((word_base + b) << Core::DEVICE_PAGEBITS);
                    rem &= rem - 1;
                }
            }
            page += bits;
        }
        if (removed.empty()) [[likely]] {
            return;
        }
        watched_handle_page_count.fetch_sub(static_cast<u32>(removed.size()), std::memory_order_release);
        handle_snap_epoch.fetch_add(1, std::memory_order_release);
        for (const DAddr page : removed) {
            device_memory.UpdatePagesCachedCount(page, Core::DEVICE_PAGESIZE, -1);
        }
    }

    /// Caller holds buffer_cache.mutex (or destructor).
    void ClearAllHandleSnapWatchesLocked() {
        auto* const words = handle_snap_bitmap_ptr.load(std::memory_order_relaxed);
        if (words == nullptr || watched_handle_pages.empty()) {
            watched_handle_pages.clear();
            return;
        }
        u32 released = 0;
        for (const DAddr page : watched_handle_pages) {
            const u64 page_idx = page >> Core::DEVICE_PAGEBITS;
            const u64 bit = u64{1} << (page_idx & 63);
            if ((words[page_idx >> 6].fetch_and(~bit, std::memory_order_release) & bit) != 0) {
                ++released;
                device_memory.UpdatePagesCachedCount(page, Core::DEVICE_PAGESIZE, -1);
            }
        }
        watched_handle_pages.clear();
        if (released != 0) {
            watched_handle_page_count.fetch_sub(released, std::memory_order_release);
            handle_snap_epoch.fetch_add(1, std::memory_order_release);
        }
    }

    void NoteUniformWrite(DAddr addr, u64 size) noexcept {
        InvalidateHandleSnapRangeLocked(addr, size);
        if (size == 0 || (kept_uniform_count == 0 && !uniform_pool_enabled)) {
            return;
        }
        const DAddr write_end =
            size > (std::numeric_limits<DAddr>::max)() - addr ? (std::numeric_limits<DAddr>::max)()
                                                              : addr + size;
        if constexpr (requires { runtime.InvalidateUniformPoolRange(addr, write_end); }) {
            if (uniform_pool_enabled) [[likely]] {
                runtime.InvalidateUniformPoolRange(addr, write_end);
                return;
            }
        }
        if (uniform_keep_pages != nullptr) {
            NoteUniformWriteByIndex(addr, write_end);
            return;
        }
        if (!verify_uniform_writes && KeepPageFilterEnabled()) {
            if ((KeepPageMask(addr, write_end - addr) & kept_page_filter) == 0) {
                ++keep_filter_skips;
                return;
            }
            ++keep_filter_sweeps;
        }
        for (auto& stage_slots : uniform_keeps) {
            for (auto& k : stage_slots) {
                if (!k.kept) {
                    continue;
                }
                const DAddr keep_end = k.addr + k.size;
                if (k.addr < write_end && addr < keep_end) {
                    k.kept = false;
                    if (--kept_uniform_count == 0) {
                        kept_page_filter = 0;
                        return;
                    }
                }
            }
        }
    }

    /// docs/critical-path-study.md 10.145 (UB1), uniform_keep_index other than sweep: the keeps a write ends, found by the
    /// ledger's uniform keep owner (UniformKeepIndex::Decide) instead of the sweep above. Under buffer_cache.mutex.
    void NoteUniformWriteByIndex(DAddr addr, DAddr write_end) noexcept {
        const auto overlaps = [&](size_t slot) {
            const auto& k = uniform_keeps[slot / NUM_GRAPHICS_UNIFORM_BUFFERS][slot % NUM_GRAPHICS_UNIFORM_BUFFERS];
            return k.kept && k.addr < write_end && addr < k.addr + k.size;
        };
        const UniformKeepIndex::Decision decision = UniformKeepIndex::Decide(
            keep_index_mode, *uniform_keep_pages, addr, write_end - addr, KEEP_SLOTS, overlaps);
        ++keep_index_counts.asked;
        switch (decision.answer) {
        case UniformKeepPages::Answer::None:
            ++keep_index_counts.none;
            break;
        case UniformKeepPages::Answer::Some:
            ++keep_index_counts.some;
            break;
        case UniformKeepPages::Answer::Doubt:
            ++keep_index_counts.doubt;
            break;
        }
        keep_index_counts.compared += decision.compared ? 1 : 0;
        if (decision.disagree) [[unlikely]] {
            ++keep_index_counts.disagree;
            if (!defer_uniform_index_log) {
                LogUniformIndexDisagreement(addr, write_end - addr);
            }
        }
        UniformKeepIndex::ForEachSlot(decision.ended, [&](size_t slot) {
            ++keep_index_counts.ended;
            auto& k = uniform_keeps[slot / NUM_GRAPHICS_UNIFORM_BUFFERS][slot % NUM_GRAPHICS_UNIFORM_BUFFERS];
            k.kept = false;
            uniform_keep_pages->Remove(slot);
            if (--kept_uniform_count == 0) {
                kept_page_filter = 0;
            }
        });
    }

    static void LogUniformIndexDisagreement(DAddr addr, u64 size) {
        static Common::LogBudget budget{20};
        if (const auto note = budget.Next(); note.log) {
            LOG_ERROR(HW_GPU, "[UniformKeepIndex] verify disagree #{}: write addr={:#x} size={:#x}",
                      note.total, addr, size);
        }
    }

    /// docs/critical-path-study.md 10.143 (BW1): the recursive mutex of before, with the hooks of the write states' holder
    /// on the outermost take and release (none attached: one test each).
    VideoCommon::BufferCacheMutex mutex;
    Runtime& runtime;
    bool any_buffer_uploaded = false;

private:
    template <typename Func>
    static void ForEachEnabledBit(u32 enabled_mask, Func&& func) {
        for (u32 index = 0; enabled_mask != 0; ++index, enabled_mask >>= 1) {
            const int disabled_bits = std::countr_zero(enabled_mask);
            index += disabled_bits;
            enabled_mask >>= disabled_bits;
            func(index);
        }
    }

    /// Inventory 7.9.50: the compute storage masks, in the same increasing order.
    template <typename Func>
    static void ForEachEnabledBit(const ComputeStorageMask& enabled_mask, Func&& func) {
        enabled_mask.ForEach(func);
    }

    template <typename Func>
    void ForEachBufferInRange(DAddr device_addr, u64 size, Func&& func) {
        const u64 page_end = Common::DivCeil(device_addr + size, CACHING_PAGESIZE);
        for (u64 page = device_addr >> CACHING_PAGEBITS; page < page_end;) {
            const BufferId buffer_id = page_table[page];
            if (!buffer_id) {
                ++page;
                continue;
            }
            Buffer& buffer = slot_buffers[buffer_id];
            func(buffer_id, buffer);

            const DAddr end_addr = buffer.CpuAddr() + buffer.SizeBytes();
            page = Common::DivCeil(end_addr, CACHING_PAGESIZE);
        }
    }

    static bool IsRangeGranular(DAddr device_addr, size_t size) {
        return (device_addr & ~Core::DEVICE_PAGEMASK) ==
               ((device_addr + size) & ~Core::DEVICE_PAGEMASK);
    }

    void RunGarbageCollector();

    void BindHostIndexBuffer();

    void BindHostVertexBuffers();

    void BindHostDrawIndirectBuffers();

    void BindHostGraphicsUniformBuffers(size_t stage, bool drain_uniforms = true);

    void BindHostGraphicsUniformBuffer(size_t stage, u32 index, u32 binding_index, bool needs_bind,
                                       bool pool_already_checked = false);

    void DrainQuietUniformWrites() noexcept;

    [[nodiscard]] std::optional<DAddr> TranslateBindGpuAddr(GPUVAddr gpu_addr);

    void BindHostGraphicsStorageBuffers(size_t stage);

    void BindHostGraphicsTextureBuffers(size_t stage);

    void BindHostTransformFeedbackBuffers();

    void BindHostVertexBuffer(u32 index, Buffer& buffer, u32 offset, u32 size, u32 stride);

    void BindHostComputeUniformBuffers();

    void BindHostComputeStorageBuffers();

    /// Inventory 7.9.50 point 7: the statistics of one dispatch of a program with more storage buffers than a graphics
    /// stage binds; returns at once with the statistics off.
    void NoteWideComputeStorageStats() const;

    void BindHostComputeTextureBuffers();

    void DoUpdateGraphicsBuffers(bool is_indexed, bool geometry);

    void DoUpdateComputeBuffers();

    void UpdateIndexBuffer();

    void UpdateVertexBuffers();

    void UpdateVertexBuffer(u32 index);
    void UpdateVertexBufferFast(u32 index, bool native, u64 map_gen, size_t as_id);

    void UpdateDrawIndirect();

    void UpdateUniformBuffers(size_t stage);

    void UpdateStorageBuffers(size_t stage);

    void UpdateTextureBuffers(size_t stage);

    void UpdateTransformFeedbackBuffers();

    void UpdateTransformFeedbackBuffer(u32 index);

    void UpdateComputeUniformBuffers();

    void UpdateComputeStorageBuffers();

    void UpdateComputeTextureBuffers();

    void MarkWrittenBuffer(BufferId buffer_id, DAddr device_addr, u32 size, bool needs_sync = false);

    /// docs/gpu-produced-data-plan.md 15.25 item 1: a GPU write the cache recorded as GPU-modified ([device_addr,
    /// + size), the mark) to the registry of GPU writes. With the policy gpu_written_lists=off, nothing.
    void NoteGpuWrite(DAddr device_addr, u64 size);

    /// 15.25 item 3: the whole reach of a written storage binding, to the observer set only. With the policy off, nothing.
    void NoteGpuReach(DAddr device_addr, u64 size);

    /// 15.36 with 15.38: a CPU write the cache applies ([device_addr, + size) as applied) retires the whole GPU words it
    /// covers on list pages. Called from the two origins only: OnCPUWrite when it does not hold the notice, and
    /// CachedWriteMemory (the application of held notices, OnCachedWrites or OnCachedWrite). Never from WriteMemory, which
    /// invalidations and preservations also call (CL-B9). With the policy off, nothing.
    void NoteCpuWriteApplied(DAddr device_addr, u64 size);

    /// docs/draw-path-plan.md 32.42 (LW2-B1): the one point where a change of a buffer's content over a list page reaches
    /// the producer copies. Leaves at once off the list pages (and on OpenGL, which has no consumer).
    void NoteListPageBufferMutation(DAddr device_addr, u64 size, VideoCommon::ListPageCopies::MutationKind kind);

    /// LW3-D3: the stagings of the copies the GPU is done with go back to the pool (`all`: every one, the cache ends).
    void FreeListPageCopies(bool all);

    /// LW-2 step a: fills list_copy_served with the snapshot's pages a copy serves (after the wait of their ticks and the
    /// invalidation of their stagings), counting why the others are downloaded. False when it serves none.
    bool ServeListPagesFromCopies();
    [[nodiscard]] bool IsListPageServed(u64 page) const;
    /// The snapshot's read: a served page from its copy, any other from guest memory (downloaded before).
    void ReadListBytes(u64 address, u8* destination, u64 size);

    [[nodiscard]] BufferId FindBuffer(DAddr device_addr, u32 size, bool sparse_compatible);

    void SynchronizeBufferWrites(Buffer& buffer);

    /// B2-B2: whether a write synchronization waits for the GPU. `balanced_too`: DMACopy's Finish (Balanced or Accurate
    /// fences); FindBuffer's wait is Accurate only. False while a buffer operation runs with its "no GPU wait" decision.
    [[nodiscard]] bool WriteSyncWaits(bool balanced_too) const;

    [[nodiscard]] OverlapResult ResolveOverlaps(DAddr device_addr, u32 wanted_size);

    void JoinOverlap(BufferId new_buffer_id, BufferId overlap_id, bool accumulate_stream_score);

    [[nodiscard]] BufferId CreateBuffer(DAddr device_addr, u32 wanted_size,
                                        bool sparse_compatible);

    void Register(BufferId buffer_id);

    void Unregister(BufferId buffer_id);

    template <bool insert>
    void ChangeRegister(BufferId buffer_id);

    void TouchBuffer(Buffer& buffer, BufferId buffer_id) noexcept;

    bool SynchronizeBuffer(Buffer& buffer, DAddr device_addr, u32 size);

    /// Synchronizes a storage binding before a use: all of it, or for a native binding with a window that window
    /// now and the rest once per frame (inventory 7.9.19).
    VideoCommon::NativeStorageUse SynchronizeAndMarkStorageBinding(size_t storage_slot, Buffer& buffer, const Binding& binding,
                                                                   bool is_written, bool needs_sync);

    void UploadMemory(Buffer& buffer, u64 total_size_bytes, u64 largest_copy,
                      std::span<BufferCopy> copies);

    void ImmediateUploadMemory(Buffer& buffer, u64 largest_copy,
                               std::span<const BufferCopy> copies);

    void MappedUploadMemory(Buffer& buffer, u64 total_size_bytes, std::span<BufferCopy> copies);

    void DownloadBufferMemory(Buffer& buffer_id);

    /// Returns the bytes copied back from the GPU (without the staging alignment).
    u64 DownloadBufferMemory(Buffer& buffer_id, DAddr device_addr, u64 size);

    void DeleteBuffer(BufferId buffer_id, bool do_not_mark = false);

    /// Inventory 7.9.26: the storage binding of a compute dispatch. Resolves the program's write extent with the
    /// block and the grid of the dispatch in course (the grid only when it is not indirect) and hands the result on.
    /// Inventory 7.9.37 (P2): a binding position of the native storage memo, `memo_stage` NUM_STAGES being compute.
    /// NO_STORAGE_MEMO computes without the memo (only the harness binds outside a position).
    static constexpr size_t NO_STORAGE_MEMO = ~size_t{0};

    /// Inventory 7.9.26: the storage binding of a compute dispatch. Resolves the program's write extent with the
    /// block and the grid of the dispatch in course (the grid only when it is not indirect) and hands the result on.
    [[nodiscard]] Binding ComputeStorageBufferBinding(GPUVAddr ssbo_addr, u32 cbuf_index, bool is_written,
                                                      const Shader::StorageWriteExtent& write_extent,
                                                      size_t memo_index = NO_STORAGE_MEMO,
                                                      u32 indirect_offset = VideoCommon::NO_TABLE_ENTRY,
                                                      bool is_bindless_cbuf = false) const;

    /// `ssbo_addr` is where the constant buffer word is. With an `indirect_offset` (inventory 7.9.42) that word is the
    /// holder of a table and the pointer is read from the table entry, then bound as a native pointer.
    [[nodiscard]] Binding StorageBufferBinding(GPUVAddr ssbo_addr, u32 cbuf_index, bool is_written, bool native_pointer,
                                               const VideoCommon::NativeWriteReach& write_reach = {},
                                               size_t memo_stage = NO_STORAGE_MEMO, size_t memo_index = 0,
                                               u32 indirect_offset = VideoCommon::NO_TABLE_ENTRY,
                                               bool is_bindless_cbuf = false) const;

    [[nodiscard]] Binding StorageBufferBindingFromSlot(VideoCommon::SlotWord slot, GPUVAddr ssbo_addr, u32 cbuf_index,
                                                       bool is_written, bool native_pointer,
                                                       const VideoCommon::NativeWriteReach& write_reach = {},
                                                       size_t memo_stage = NO_STORAGE_MEMO, size_t memo_index = 0,
                                                       u32 indirect_offset = VideoCommon::NO_TABLE_ENTRY,
                                                       bool is_bindless_cbuf = false) const;

    /// The native storage binding, computed and with its effects applied (no memo).
    [[nodiscard]] Binding NativeStorageBinding(GPUVAddr gpu_addr, u32 cbuf_index, bool is_written, u64 mapped_size,
                                               const VideoCommon::NativeWriteReach& write_reach = {}) const;

    /// Inventory 7.9.37 (P2): the native storage binding of a position, from its memo when the key is unchanged.
    [[nodiscard]] Binding NativeStorageBindingAt(size_t memo_stage, size_t memo_index, GPUVAddr gpu_addr, u32 cbuf_index,
                                                 bool is_written,
                                                 const VideoCommon::NativeWriteReach& write_reach) const;

    /// The computation of a native storage binding, without effects: they go to `effects` (7.9-D19).
    [[nodiscard]] Binding ComputeNativeStorageBinding(GPUVAddr gpu_addr, bool is_written, u64 mapped_size,
                                                      const VideoCommon::NativeWriteReach& write_reach,
                                                      VideoCommon::NativeStorageEffects& effects) const;

    /// The one place the effects of a native storage binding are applied, computed or from the memo (7.9-D19).
    void ApplyNativeStorageEffects(const VideoCommon::NativeStorageEffects& effects, u32 cbuf_index) const;

    [[nodiscard]] TextureBufferBinding GetTextureBufferBinding(GPUVAddr gpu_addr, u32 size,
                                                               PixelFormat format);

    [[nodiscard]] std::span<const u8> ImmediateBufferWithData(DAddr device_addr, size_t size);

    [[nodiscard]] std::span<u8> ImmediateBuffer(size_t wanted_capacity);

    [[nodiscard]] bool HasFastUniformBufferBound(size_t stage, u32 binding_index) const noexcept;

    [[nodiscard]] Binding& VertexBufferSlot(u32 index);

    [[nodiscard]] const Binding& VertexBufferSlot(u32 index) const;

    void UpdateVertexBufferSlot(u32 index, const Binding& binding);

    /// `site`: the caller, for EDEN_LOT_CENSUS (SB1) only; WriteMemory, the one caller the extracted write hooks compile, is the
    /// default.
    void ClearDownload(DAddr base_addr, u64 size,
                       VideoCommon::LotCensus::ClearSite site = VideoCommon::LotCensus::ClearSite::WriteMemory);

    void InlineMemoryImplementation(DAddr dest_address, size_t copy_size,
                                    std::span<const u8> inlined_buffer);

    /// EDEN_LIST_DIAG part blkcmp (docs/list-diag-design.md, 3.8): reads the old bytes of the GPU of a drawn range
    /// before anything of InlineMemoryImplementation runs. Diagnostic only.
    void BlkcmpCapture(DAddr dest_address, size_t copy_size, std::span<const u8> inlined_buffer);

    /// What BlkcmpCapture's flow (video_core/list_diag/blkcmp_flow.h) asks of this cache and its runtime; defined in buffer_cache.h.
    struct BlkcmpEnv;

    /// What the upload sequences (video_core/buffer_cache/upload_reorder_flow.h) ask of this cache and its runtime; defined in buffer_cache.h.
    struct UploadEnv;

    Tegra::MaxwellDeviceMemoryManager& device_memory;

    Common::SlotVector<Buffer> slot_buffers;
#ifdef YUZU_LEGACY
    static constexpr size_t TICKS_TO_DESTROY = 6;
#else
    static constexpr size_t TICKS_TO_DESTROY = 8;
#endif
    DelayedDestructionRing<Buffer, TICKS_TO_DESTROY> delayed_destruction_ring;

    const Tegra::Engines::Maxwell3D::DrawManager::IndirectParams* current_draw_indirect{};

    u32 last_index_count = 0;

    u32 enabled_vertex_buffers_mask = 0;
    u64 vertex_buffers_serial = 0;
    std::array<Binding, 32> v_buffer{};

    boost::container::small_vector<BufferCopy, 4> upload_copies;

    MemoryTracker memory_tracker;
    /// docs/draw-path-plan.md 11 (E2a): the lock-free copy of the "held" answer of OnCPUWrite, with the policy
    /// held_write_answer=mirror on a backend that has the reader (Vulkan); null with `lock`, and then nothing is kept.
    /// Written under `mutex` (the tracker's words, ChangeRegister, RegisterGpuWrittenListPages), read by guest threads
    /// through HeldWriteMirrorCovers without it. Taken in the constructor, before any other thread can call; owned by the
    /// page ledger (critical-path-study.md 10.140 U1), which outlives this cache.
    VideoCommon::HeldWriteMirror* held_write_mirror{};
    /// docs/draw-path-plan.md 32.30 item 2 (BC-G1): the geometry memos, keyed by the cache's existing `binding_epoch`
    /// below (bumped on CreateBuffer, ChangeRegister and DeleteBuffer).
    VideoCommon::GeometryBindingMemo::UpdateMemo<Binding, 2048> geometry_update_memo;
    VideoCommon::GeometryBindingMemo::SyncMemo<VideoCommon::GeometryBindingMemo::NumSlots, 2048> geometry_sync_memo;
    /// BC-S1: the same for the storage bindings, one slot per (stage, index) and the compute positions after them.
    VideoCommon::GeometryBindingMemo::SyncMemo<VideoCommon::GeometryBindingMemo::NumStorageSlots, 2048> storage_sync_memo;
    /// Same clean-range memo for compute uniform buffers (which bypass the graphics uniform pool).
    VideoCommon::GeometryBindingMemo::SyncMemo<NUM_COMPUTE_UNIFORM_BUFFERS, 128> compute_uniform_sync_memo;
    std::atomic<u64> compute_uniform_sync_hits{};
    std::atomic<u64> compute_uniform_sync_misses{};
    /// BC-G1 and BC-S1: SynchronizeBuffer through the memo `sync_memo` at `slot` .
    /// `hits` and `misses` are the counters of the memo's kind (geometry or storage).
    template <class Memo>
    void SynchronizeMemoized(Memo& sync_memo, std::atomic<u64>& hits, std::atomic<u64>& misses, size_t slot, Buffer& buffer,
                             BufferId buffer_id, DAddr device_addr, u32 size);
    /// BC-G1: the geometry binding of `slot` from the memo, or computed by `compute` (kept when the mapping held still).
    template <class Compute>
    Binding GeometryBinding(size_t slot, VideoCommon::GeometryBindingMemo::UpdateKey key, Compute&& compute);
    /// BC-G1: SynchronizeBuffer for a geometry binding, skipped when the range was left clean and no CPU bit was set since.
    void SynchronizeGeometry(size_t slot, Buffer& buffer, BufferId buffer_id, DAddr device_addr, u32 size);
    Common::RangeSet<DAddr> uncommitted_gpu_modified_ranges;
    /// CQ4 (docs/perf-ledger.md 9.2): the exact set with a bit per 4 KiB page in front of it, so that
    /// IsRegionGpuModified answers the (mostly negative) one-page queries without the tree.
    Common::PageFilteredRangeSet<DAddr, Tegra::MaxwellDeviceMemoryManager::AS_BITS> gpu_modified_ranges;

    /// docs/gpu-produced-data-plan.md 15.13 step 7: the policy gpu_written_lists, read once (cut: true).
    /// 15.25 item 7 (CL-B7): only the Vulkan rasterizer has the consumer (SupportsGpuWrittenLists); without it, no registry.
    const bool gpu_written_lists{
        VideoCommon::GpuWrittenList::ConsumerOn(Core::Policy::Session().gpu_written_lists_cut, !IS_OPENGL)};
    /// 15.13 steps 2 to 4 and 6 with 15.15: bits, provenance, list pages, ranges past a window. The bits are the
    /// session's (video_core/gpu_written_pages.h), cleared where the session begins (core.cpp).
    VideoCommon::GpuWrittenRegistry gpu_written_registry{VideoCommon::SessionGpuWrittenPages(),
                                                         VideoCommon::SessionGpuReachPages()};

    /// docs/draw-path-plan.md 32.42 (LW-2 step a): the producer copies of the list pages, only where the backend has a
    /// download staging with a mapped span and a submitted-tick wait (Vulkan).
    static constexpr bool LIST_PAGE_COPIES = USE_MEMORY_MAPS && !IS_OPENGL;
    using ListCopyStaging = std::conditional_t<LIST_PAGE_COPIES, Async_Buffer, int>;
    VideoCommon::ListPageCopies::Table<ListCopyStaging> list_page_copies;
    bool list_copy_producer{};
    /// B2-B2: BeginBufferOpNoGpuWait to EndBufferOpNoGpuWait, under the cache's lock.
    bool buffer_op_no_gpu_wait{};
    /// The snapshot pages served by a copy during one SnapshotGpuWrittenLists: (page index, the copy's mapped bytes).
    std::vector<std::pair<u64, const u8*>> list_copy_served;

    /// Whether every GPU-written range is copied back to guest memory at the next fence. Switch 2
    /// titles (native tiling) copy back only what their CPU reads (cpu_read_ranges): copying
    /// everything is a large part of each fence's cost, and the reactive flush still brings any
    /// other page the CPU reads. From PokeDinner c3be47da (Eden-NS2 15b48a6615), where copying
    /// everything dropped Pokemon Pokopia from 60 to about 42 frames a second.
    bool AsyncBufferDownloads() const {
        return gpu_memory == nullptr || !gpu_memory->UsesNativeTiling();
    }
    /// Buffer pages the guest CPU reads (NoteCpuRead). Protected by cpu_read_mutex (lock order:
    /// buffer_cache.mutex before cpu_read_mutex when both are held; NoteCpuRead takes only cpu_read_mutex).
    mutable std::mutex cpu_read_mutex;
    Common::RangeSet<DAddr> cpu_read_ranges;
    /// EXP69/EXP81: last frame_tick each cpu_read_ranges page was read (guarded by cpu_read_mutex).
    Common::unordered_map<u64, u64> cpu_read_page_frame;
    std::atomic<u64> cpu_read_frame_tick{0};

    void TouchCpuReadPagesLocked(DAddr begin, u64 size) {
        const u64 now = cpu_read_frame_tick.load(std::memory_order_relaxed);
        const u64 first_page = begin >> Core::DEVICE_PAGEBITS;
        const u64 last_page = (begin + size - 1) >> Core::DEVICE_PAGEBITS;
        for (u64 page = first_page; page <= last_page; ++page) {
            cpu_read_page_frame[page] = now;
        }
    }

    /// Queues the parts of a GPU write to [addr, addr + size) that are copied back at the next
    /// fence.
    void QueueDownload(DAddr addr, u64 size, bool revoke_write_keeper = true,
                       bool* out_had_cpu_read_overlap = nullptr) {
        if (size == 0) {
            return;
        }
        if constexpr (!IS_OPENGL && USE_MEMORY_MAPS) {
            if (side_copy_mode != 0) {
                const u64 pkt = VideoCommon::RenderPages::preparing_packet;
                write_tick_ring[write_tick_head & (kWriteTickSlots - 1)] = WriteTickEntry{
                    .begin = addr,
                    .end = addr + size,
                    .tick = pkt == 0 ? runtime.CurrentTick() : u64{0},
                    .packet = pkt,
                };
                ++write_tick_head;
            }
        }
        if (revoke_write_keeper && write_keeper) {
            // BW3: a page receiving a queued download must immediately leave Clean/Quiet.
            write_keeper->Revoke(addr, size);
        }
        if (!async_downloads.Empty()) [[unlikely]] {
            // docs/critical-path-study.md 10.159 SB2-B2: a GPU write over a fence copy committed and not landed; the landing
            // leaves its mark, and its own lot (below) takes it to a later fence.
            const u64 rewritten = fence_rewrites.NoteGpuWrite(async_downloads, addr, size);
            if (rewritten != 0 && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                               VideoCommon::BackStatsSelection::Level::Medium)) {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.fence_rewrite_bytes, rewritten);
            }
        }
        if (read_back_async && !read_downloads.Empty()) [[unlikely]] {
            // docs/draw-path-plan.md 32.186 (trap-async): a GPU write over a read download in flight; it still lands (the
            // bytes as of its read), and they stay GPU-modified for a later read.
            read_downloads.GpuRewrote(addr, size);
        }
        if (read_back_early && !early_landed.Empty()) [[unlikely]] {
            // docs/draw-path-plan.md 32.188: landed early bytes the GPU writes again no longer stand for the GPU's.
            early_landed.Subtract(addr, size);
        }
        if (read_traps_policy && ReadTrapsActive()) [[unlikely]] {
            if (read_back_early) {
                // docs/draw-path-plan.md 32.188 (trap-early): the parts over pages the guest read before are copied back
                // at the next RecordEarlyDownloads (after the dispatch, or at the frame's end).
                std::scoped_lock cpu_read_lock{cpu_read_mutex};
                cpu_read_ranges.ForEachInRange(addr, size, [this, out_had_cpu_read_overlap](DAddr start, DAddr end) {
                    if (out_had_cpu_read_overlap != nullptr) {
                        *out_had_cpu_read_overlap = true;
                    }
                    AddToLot(VideoCommon::DownloadLots::Kind::Early, start, end - start);
                    VideoCommon::LotCensus::NoteAdd(VideoCommon::LotCensus::Lot::Early); // EDEN_LOT_CENSUS (SB1)
                });
            }
            // docs/draw-path-plan.md 32.182 (native_read_back=trap): no copy at the next fence; the guest's next read of
            // these pages takes a trap and flushes them (GetFlushArea, ReadTrapFlushArea).
            ArmReadTraps(addr, size);
            return;
        }
        if (AsyncBufferDownloads()) {
            AddToLot(VideoCommon::DownloadLots::Kind::Download, addr, size);
            VideoCommon::LotCensus::NoteAdd(VideoCommon::LotCensus::Lot::Download); // EDEN_LOT_CENSUS (SB1)
            if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium storage line (docs/back-thread-split-plan.md 3.38)
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.buffer_download_queued_bytes, size);
            }
            return;
        }
        std::scoped_lock cpu_read_lock{cpu_read_mutex};
        cpu_read_ranges.ForEachInRange(addr, size, [this, out_had_cpu_read_overlap](DAddr start, DAddr end) {
            if (out_had_cpu_read_overlap != nullptr) {
                *out_had_cpu_read_overlap = true;
            }
            AddToLot(VideoCommon::DownloadLots::Kind::Download, start, end - start);
            VideoCommon::LotCensus::NoteAdd(VideoCommon::LotCensus::Lot::Download); // EDEN_LOT_CENSUS (SB1)
            if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.buffer_download_queued_bytes, end - start);
            }
        });
    }
    std::deque<Common::RangeSet<DAddr>> committed_gpu_modified_ranges;

    /// docs/critical-path-study.md 10.152 SB2: download_lots=positional, read once.
    const bool download_lots_policy{Core::Policy::Session().download_lots == Core::Policy::DownloadLots::Positional};
    /// The policy with a seat probe handed by the rasterizer (render_thread=on on Vulkan); under the cache's mutex.
    bool download_lots_positional{};
    VideoCommon::DownloadLots::SeatProbe lot_seat_probe{};
    const void* lot_seat_context{};
    /// The pending lots of the packets the back prepared and no addition or commit folded yet (under the cache's mutex).
    VideoCommon::DownloadLots::Ring<> lot_ring;
    /// A "must be 0" counter of the lots was logged (once per session, under the cache's mutex).
    bool lot_error_logged{};
    /// The cache's lot of `kind`: the fence's (uncommitted_gpu_modified_ranges) or the early copy's (early_pending).
    auto LotCacheOf() {
        return [this](VideoCommon::DownloadLots::Kind kind) -> Common::RangeSet<DAddr>& {
            return kind == VideoCommon::DownloadLots::Kind::Download ? uncommitted_gpu_modified_ranges : early_pending;
        };
    }
    [[nodiscard]] VideoCommon::DownloadLots::Seat LotSeat() const {
        return lot_seat_probe(lot_seat_context);
    }
    /// SB2 rule 1 with SB2-B1: an addition to the lot of `kind`; while the back prepares a posted packet, to its pending lot.
    void AddToLot(VideoCommon::DownloadLots::Kind kind, DAddr addr, u64 size);
    /// SB2 rule 2: a subtraction from the pending lots of `kind` the calling thread reaches (the cache's lot is the caller's).
    void SubtractFromLots(VideoCommon::DownloadLots::Kind kind, DAddr addr, u64 size) {
        if (download_lots_positional && !lot_ring.Empty()) [[unlikely]] {
            lot_ring.Subtract(kind, addr, size, VideoCommon::DownloadLots::SubtractReach(LotSeat()));
        }
    }
    /// SB2 rule 3: the committer (a fence commit, an early copy) takes the pending lots up to its position into the cache's.
    /// Returns that position.
    u64 TakeLots();
    /// SB2-B2 on the positional path: the GPU writes waiting in a lot after `position` over [addr, addr + size), each given
    /// to `rewrote(lower, upper)`; they are not the bytes a copy recorded at `position` takes. Returns their bytes.
    template <class Rewrote>
    u64 ForEachLaterWrite(u64 position, DAddr addr, u64 size, Rewrote&& rewrote) const {
        if (!download_lots_positional || lot_ring.Empty()) [[likely]] {
            return 0;
        }
        u64 bytes = 0;
        lot_ring.ForEachPendingAfter(position, addr, size, [&](DAddr lower, DAddr upper) {
            rewrote(lower, upper);
            bytes += upper - lower;
        });
        return bytes;
    }

    /// docs/draw-path-plan.md 32.182 (native_read_back=trap, read once; the policy is frozen per process). Not on OpenGL
    /// (32.216, D6): its rasterizer does not land what a trap asks for (VideoCore::EffectiveNativeReadBack says it).
    const bool read_traps_policy{!IS_OPENGL && Core::Policy::NativeReadBackTraps(Core::Policy::Session().native_read_back)};
    /// The pages armed and not read since (VideoCommon::ReadTraps::Tracker).
    VideoCommon::ReadTraps::Tracker read_trapped_ranges;
    /// A trapped read flushed since the last DownloadMemoryForRead: that one also takes the pages read before.
    bool download_cpu_read_ranges{};
    /// docs/draw-path-plan.md 32.186 (a): the copies of one read's download, every range and buffer together, with the
    /// staging offsets they take (from 0).
    struct ReadCopy {
        BufferId buffer_id;
        BufferCopy copy;
    };
    struct ReadCopies {
        boost::container::small_vector<ReadCopy, 16> copies;
        u64 total_size_bytes{};
        /// trap-async only: the bytes already taken (nothing is cleared, so a later range would take them again).
        Common::RangeSet<DAddr> taken;
    };
    /// Collects (and clears from the tracking) what DownloadMemory(device_addr, size) would download. Returns its bytes.
    u64 CollectReadCopies(DAddr device_addr, u64 size, ReadCopies& out);
    /// Copies them into one staging buffer, waits once (Finish) and writes them to guest memory. Returns the CopyBuffer
    /// calls (one per run of a buffer's copies), the Finish count DownloadMemory per range had at most.
    u64 LandReadCopies(ReadCopies& copies);
    /// Synchronous read-copy landing for force_sync recovery: waits for Finish outside LandingScope, then writes only
    /// non-CPU-overwritten GPU bytes under LandingScope + WaitGatheringDone and clears tracking.
    u64 LandReadCopiesGuarded(ReadCopies& copies);
    /// docs/draw-path-plan.md 32.186 step 2 (native_read_back=trap-async, read once; with memory maps outside OpenGL):
    /// the read's download is submitted without waiting and landed by the reading guest thread.
    const bool read_back_async{!IS_OPENGL && USE_MEMORY_MAPS &&
                               Core::Policy::NativeReadBackAsync(Core::Policy::Session().native_read_back)};
    /// The read downloads in flight (under the cache's mutex), and the tick of the last one recorded, for the operation
    /// that recorded it (TakeReadDownloadTick).
    VideoCommon::ReadDownloads::Queue<Async_Buffer> read_downloads;
    u64 last_read_download_tick{};
    u64 dropped_required_epoch{};
    /// docs/critical-path-study.md 10.163 item 2 (LR1): read_landing=batch, read once; only where read downloads exist.
    const bool read_landing_batch{read_back_async &&
                                  Core::Policy::Session().read_landing == Core::Policy::ReadLanding::Batch};
    /// docs/draw-path-plan.md 32.188 (native_read_back=trap-early or trap-early-check, read once; only with read_back_async):
    /// GPU writes over the pages read before are copied back early (RecordEarlyDownloads).
    const bool read_back_early{read_back_async &&
                               Core::Policy::NativeReadBackEarly(Core::Policy::Session().native_read_back)};
    /// trap-early-check: every read an early copy served is compared with a synchronous download (CheckEarlyLanded).
    const bool read_back_check{read_back_early && Core::Policy::Session().native_read_back ==
                                                      Core::Policy::NativeReadBack::TrapEarlyCheck};
    /// The GPU-written bytes over pages read before, noted since the last RecordEarlyDownloads (under the cache's mutex).
    Common::RangeSet<DAddr> early_pending;
    /// The bytes early entries landed that no GPU write, CPU write or read took since: what a read finds served by them
    /// (counted; compared by trap-early-check). Bounded by cpu_read_ranges.
    Common::RangeSet<DAddr> early_landed;
    /// The bound of the early copies' staging (read_downloads.h).
    VideoCommon::ReadDownloads::EarlyBudget early_budget;
    /// The staging bytes of the read downloads in flight (for the high-water mark).
    u64 read_download_staging_bytes{};
    /// Dedicated side copy queue mode (EDEN_READ_SIDE_COPY: 0 = off, 1 = on (default), 2 = verify).
    const int side_copy_mode{[] {
        const char* v = std::getenv("EDEN_READ_SIDE_COPY");
        if (v == nullptr) {
            return 1;
        }
        if (v[0] == '0') {
            return 0;
        }
        if (v[0] == '2') {
            return 2;
        }
        return 1;
    }()};
    static constexpr std::size_t kWriteTickSlots = 2048;
    static constexpr std::size_t kPacketTickSlots = 1024;
    struct WriteTickEntry {
        DAddr begin{};
        DAddr end{};
        u64 tick{};
        u64 packet{};
    };
    struct PacketTickSlot {
        std::atomic<u64> packet{0};
        std::atomic<u64> tick{0};
    };
    std::array<WriteTickEntry, kWriteTickSlots> write_tick_ring{};
    u64 write_tick_head{};
    std::array<PacketTickSlot, kPacketTickSlots> packet_ticks{};
    struct SideCopyCounters {
        u64 side_submitted{};
        u64 main_open_tick{};
        u64 main_not_queued{};
        u64 main_no_mark{};
        u64 main_other{};
        u64 verify_ok{};
        u64 verify_mismatches{};
    } side_copy_counters{};
    [[nodiscard]] bool FindNewestWriterTick(const ReadCopies& copies, u64& out_tick) const noexcept {
        const u64 count = (std::min<u64>)(write_tick_head, kWriteTickSlots);
        if (count == 0) {
            return false;
        }
        u64 max_tick = 0;
        for (const ReadCopy& rc : copies.copies) {
            const DAddr b_addr = slot_buffers[rc.buffer_id].CpuAddr();
            const DAddr r_begin = b_addr + rc.copy.src_offset;
            const DAddr r_end = r_begin + rc.copy.size;
            bool found = false;
            for (u64 i = 0; i < count; ++i) {
                const WriteTickEntry& e = write_tick_ring[(write_tick_head - 1 - i) & (kWriteTickSlots - 1)];
                if (e.begin < r_end && r_begin < e.end) {
                    u64 t = e.tick;
                    if (e.packet != 0) {
                        const auto& ps = packet_ticks[e.packet & (kPacketTickSlots - 1)];
                        if (ps.packet.load(std::memory_order_acquire) != e.packet) {
                            return false;
                        }
                        t = ps.tick.load(std::memory_order_relaxed);
                    }
                    if (t > max_tick) {
                        max_tick = t;
                    }
                    found = true;
                    break;
                }
            }
            if (!found) {
                return false;
            }
        }
        out_tick = max_tick;
        return true;
    }
    void VerifySideEntry(VideoCommon::ReadDownloads::Entry<Async_Buffer>& entry);
    /// trap-early-check, by the sync operation: waits for the read downloads over the range, lands them and compares the
    /// early bytes landed there with a synchronous download of the same bytes; a difference is counted and logged.
    void CheckEarlyLanded(DAddr device_addr, u64 size);
    /// Collects what DownloadMemory(device_addr, size) would download, without clearing the tracking: the bytes stay
    /// GPU-modified until they land (as the fence copies). Older fence copies there no longer land.
    u64 CollectReadCopiesKept(DAddr device_addr, u64 size, ReadCopies& out);
    /// Copies them into a deferred staging buffer, submits without waiting and queues the entry. Returns its tick (0:
    /// nothing to copy); `groups`: the CopyBuffer calls. `early` (32.188): an early entry, recorded without submitting
    /// (its tick is the open one; the caller flushes).
    u64 RecordReadDownload(ReadCopies& copies, u64& groups, bool early = false);
    /// Writes an entry whose tick the device reached to guest memory and hands its staging to the death ring.
    void LandReadDownload(VideoCommon::ReadDownloads::Entry<Async_Buffer>& entry);
    /// docs/critical-path-study.md 10.163 item 2 (LR1, read_landing=batch): LandReadDownload for every entry a call popped,
    /// oldest first, with one photo of the CPU writes held before the first and one after the last.
    void LandReadDownloadBatch(std::span<VideoCommon::ReadDownloads::Entry<Async_Buffer>> entries);
    /// The counters and log lines of one entry's landing (LandReadDownload and LandReadDownloadBatch).
    void ReportReadLanding(const VideoCommon::ReadDownloads::Entry<Async_Buffer>& entry,
                           const VideoCommon::ReadDownloads::LandedChecked& landed, bool stats);
    /// Arms the pages of a GPU write not copied back at fences: only the parts not armed yet go to the core.
    void ArmReadTraps(DAddr addr, u64 size) {
        const bool stats = VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                          VideoCommon::BackStatsSelection::Level::Medium);
        const u64 armed = read_trapped_ranges.Arm(addr, size, [this, stats](DAddr part, u64 part_size) {
            device_memory.ArmReadTraps(part, part_size);
            if (stats) {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_trap_parts_armed, 1);
            }
        });
        if (stats && armed != 0) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_trap_bytes_armed, armed);
        }
    }

    // Async Buffers
    Common::OverlapRangeSet<DAddr> async_downloads;
    /// docs/critical-path-study.md 10.159 SB2-B2: the bytes the GPU wrote again over async_downloads (under the cache's mutex).
    VideoCommon::FenceRewrites::Set fence_rewrites;
    std::deque<std::optional<Async_Buffer>> async_buffers;
    std::deque<boost::container::small_vector<BufferCopy, 4>> pending_downloads;
    std::optional<Async_Buffer> current_buffer;

    std::deque<Async_Buffer> async_buffers_death_ring;

    size_t immediate_buffer_capacity = 0;
    Common::ScratchBuffer<u8> immediate_buffer_alloc;

    struct LRUItemParams {
        using ObjectType = BufferId;
        using TickType = u64;
    };
    Common::LeastRecentlyUsedCache<LRUItemParams> lru_cache;
    VirtualRangeCache virtual_ranges;
    // Scratch of the grouped storage path, kept between draws instead of allocated on each.
    std::vector<std::pair<Binding*, bool>> grouped_bindings;
    std::vector<StorageAddressRange> grouped_ranges;
    std::vector<size_t> grouped_order;
    std::vector<StorageRangeGroup> grouped_groups;
    std::vector<std::pair<VirtualSegments, bool>> grouped_physical;
    std::vector<MultiRangeSegment> graphics_segments;
    std::vector<MultiRangeSegment> compute_segments;
    u64 frame_tick = 0;
    u64 total_used_memory = 0;
    /// Experiment ceilings of inventory 7.9.11 (E1-C); set in the constructor and only read afterwards.
    VideoCommon::NativeStorageCaps native_storage_caps;
    /// Inventory 7.9.37 (CQ2): the binding memos are on. Only the storage-cache-harness clears it, to compare the same
    /// sequence with and without them; production never changes it (the memos are exact, so they are no behaviour
    /// choice and have no key).
    bool binding_memos_enabled = true;
    /// Inventory 7.9.37 (P2): the last native storage binding of each position (row NUM_STAGES: compute) and its
    /// effects. Inventory 7.9.50: the rows are NUM_COMPUTE_STORAGE_BUFFERS wide for compute; the graphics rows use
    /// their first NUM_STORAGE_BUFFERS positions, as before. Mutable because the binding methods are const; touched only by the thread that binds.
    struct NativeStorageMemoValue {
        Binding binding;
        VideoCommon::NativeStorageEffects effects;
    };
    /// Cross-slot 2-way L1D-tag-filtered cache backing NativeStorageBindingAt/NativeStorageBinding
    /// when a draw or compute dispatch cycles across >4 storage pointers in the same slot.
    struct NativeStorageGlobalMemo {
        static constexpr size_t kSets = 1024;
        static constexpr size_t kWays = 2;
        struct Entry {
            VideoCommon::NativeStorageMemoKey key{};
            NativeStorageMemoValue value{};
        };
        std::array<std::array<u16, kWays>, kSets> tags{};
        std::array<u8, kSets> replace_way{};
        std::unique_ptr<std::array<std::array<Entry, kWays>, kSets>> entries;

        static u64 HashKey(const VideoCommon::NativeStorageMemoKey& key) noexcept {
            u64 h = key.pointer * 0x9E3779B97F4A7C15ULL;
            h ^= (static_cast<u64>(key.address_space) << 32) ^ (key.generation * 0xBF58476D1CE4E5B9ULL);
            h ^= (key.reach_bytes << 4) ^ (static_cast<u64>(key.reach_state) << 1) ^ (key.is_written ? 1ULL : 0ULL);
            h ^= h >> 30;
            h *= 0x94D049BB133111EBULL;
            return h ^ (h >> 31);
        }

        static u16 MakeTag(u64 h) noexcept {
            const u16 t = static_cast<u16>(h >> 48);
            return t != 0 ? t : u16{1};
        }

        const NativeStorageMemoValue* Find(const VideoCommon::NativeStorageMemoKey& key) const noexcept {
            if (!entries) {
                return nullptr;
            }
            const u64 h = HashKey(key);
            const size_t set = static_cast<size_t>(h) & (kSets - 1);
            const u16 tag = MakeTag(h);
            const auto& set_tags = tags[set];
            if (set_tags[0] == tag && (*entries)[set][0].key == key) {
                return &(*entries)[set][0].value;
            }
            if (set_tags[1] == tag && (*entries)[set][1].key == key) {
                return &(*entries)[set][1].value;
            }
            return nullptr;
        }

        void Store(const VideoCommon::NativeStorageMemoKey& key, const NativeStorageMemoValue& value) {
            if (!entries) {
                entries = std::make_unique<std::array<std::array<Entry, kWays>, kSets>>();
            }
            const u64 h = HashKey(key);
            const size_t set = static_cast<size_t>(h) & (kSets - 1);
            const u16 tag = MakeTag(h);
            auto& set_tags = tags[set];
            auto& set_entries = (*entries)[set];
            if (set_tags[0] == tag && set_entries[0].key == key) {
                set_entries[0].value = value;
                return;
            }
            if (set_tags[1] == tag && set_entries[1].key == key) {
                set_entries[1].value = value;
                return;
            }
            size_t way = (set_tags[0] == 0) ? 0 : ((set_tags[1] == 0) ? 1 : (replace_way[set] ^= 1));
            set_tags[way] = tag;
            set_entries[way] = Entry{key, value};
        }
    };
    mutable std::array<std::array<VideoCommon::BindingMemo<VideoCommon::NativeStorageMemoKey, NativeStorageMemoValue, 4>,
                                  NUM_COMPUTE_STORAGE_BUFFERS>,
                       NUM_STAGES + 1>
        native_storage_memo{};
    mutable NativeStorageGlobalMemo native_storage_global_memo{};
    /// Inventory 7.9.37 (P3): bumped whenever a buffer is registered or unregistered (ChangeRegister: creation, join,
    /// deletion); a buffer id kept by a memo is valid only for the epoch it was found in.
    u64 binding_epoch = 1;
    /// Inventory 7.9.37 (P4): recent BindGraphicsUniformBuffer translations and resolved buffer ids of each (stage, slot).
    struct UniformBindMemoValue {
        DAddr device_addr{};
        BufferId buffer_id{};
    };
    std::array<std::array<VideoCommon::BindingMemo<VideoCommon::UniformBindMemoKey, UniformBindMemoValue, 1>,
                          NUM_GRAPHICS_UNIFORM_BUFFERS>,
               NUM_STAGES>
        uniform_bind_memo{};
    /// Compact 16 KiB 2-way global uniform bind memo (256 sets x 2 ways x 32 B = 1 cache line/set).
    /// O(1) lazy stamp invalidation on (address_space, generation, binding_epoch) changes.
    struct UniformBindGlobalMemo {
        static constexpr size_t NumSets = 512;
        struct Entry {
            GPUVAddr gpu_addr{};
            DAddr device_addr{};
            u32 size{};
            BufferId buffer_id{};
            u32 stamp{};
            u32 pad{};
        };
        static_assert(sizeof(Entry) == 32);
        struct alignas(64) Set {
            Entry ways[2]{};
        };
        static_assert(sizeof(Set) == 64);

        std::array<Set, NumSets> sets{};
        size_t active_as{static_cast<size_t>(-1)};
        u64 active_gen{~u64{0}};
        u64 active_epoch{~u64{0}};
        u32 current_stamp{1};

        static size_t SetIndex(GPUVAddr gpu_addr, u32 size) noexcept {
            const u64 h = (gpu_addr >> 8) ^ (gpu_addr >> 18) ^ (u64{size} * 0x9E3779B97F4A7C15ULL);
            return static_cast<size_t>(h & (NumSets - 1));
        }

        void SyncContext(size_t as_id, u64 gen, u64 epoch) noexcept {
            if (active_as == as_id && active_gen == gen && active_epoch == epoch) [[likely]] {
                return;
            }
            active_as = as_id;
            active_gen = gen;
            active_epoch = epoch;
            if (++current_stamp == 0) [[unlikely]] {
                for (auto& set : sets) {
                    set.ways[0].stamp = 0;
                    set.ways[1].stamp = 0;
                }
                current_stamp = 1;
            }
        }

        [[nodiscard]] const Entry* Find(size_t as_id, u64 gen, u64 epoch, GPUVAddr gpu_addr, u32 size) noexcept {
            SyncContext(as_id, gen, epoch);
            auto& w = sets[SetIndex(gpu_addr, size)].ways;
            const u32 st = current_stamp;
            if (w[0].stamp == st && w[0].gpu_addr == gpu_addr && w[0].size == size) [[likely]] {
                return &w[0];
            }
            if (w[1].stamp == st && w[1].gpu_addr == gpu_addr && w[1].size == size) {
                std::swap(w[0], w[1]);
                return &w[0];
            }
            return nullptr;
        }

        void Store(size_t as_id, u64 gen, u64 epoch, GPUVAddr gpu_addr, u32 size, DAddr device_addr,
                   BufferId buffer_id) noexcept {
            SyncContext(as_id, gen, epoch);
            auto& w = sets[SetIndex(gpu_addr, size)].ways;
            const u32 st = current_stamp;
            if (w[0].stamp == st && w[0].gpu_addr == gpu_addr && w[0].size == size) {
                w[0].device_addr = device_addr;
                w[0].buffer_id = buffer_id;
                return;
            }
            if (w[1].stamp == st && w[1].gpu_addr == gpu_addr && w[1].size == size) {
                w[1].device_addr = device_addr;
                w[1].buffer_id = buffer_id;
                std::swap(w[0], w[1]);
                return;
            }
            w[1] = w[0];
            w[0] = Entry{
                .gpu_addr = gpu_addr,
                .device_addr = device_addr,
                .size = size,
                .buffer_id = buffer_id,
                .stamp = st,
                .pad = 0,
            };
        }

        void PatchBufferId(size_t as_id, u64 gen, u64 epoch, GPUVAddr gpu_addr, u32 size, DAddr device_addr,
                           BufferId buffer_id) noexcept {
            if (active_as != as_id || active_gen != gen || active_epoch != epoch) {
                return;
            }
            auto& w = sets[SetIndex(gpu_addr, size)].ways;
            const u32 st = current_stamp;
            for (auto& e : w) {
                if (e.stamp == st && e.gpu_addr == gpu_addr && e.size == size && e.device_addr == device_addr) {
                    e.buffer_id = buffer_id;
                    return;
                }
            }
        }
    };
    UniformBindGlobalMemo uniform_bind_global_memo{};
    /// 4 KiB L1D-resident 2-way page-granularity uniform bind memo (64 sets x 2 ways x 32 B = 1 cache line/set).
    /// Covers 128 distinct 4 KiB GPU pages (= 512 KiB = up to 2,048 256B UBOs) so sub-page UBO offsets hit
    /// in L1D without re-translating or re-calling FindBuffer when the resolved buffer covers [device_addr, +size).
    struct UniformPageBindMemo {
        static constexpr size_t NumSets = 64;
        struct Entry {
            u64 gpu_page{};
            DAddr device_page{};
            DAddr buffer_end{};
            BufferId buffer_id{};
            u32 stamp{};
        };
        static_assert(sizeof(Entry) == 32);
        struct alignas(64) Set {
            Entry ways[2]{};
        };
        static_assert(sizeof(Set) == 64);

        std::array<Set, NumSets> sets{};
        size_t active_as{static_cast<size_t>(-1)};
        u64 active_gen{~u64{0}};
        u64 active_epoch{~u64{0}};
        u32 current_stamp{1};

        static size_t SetIndex(u64 gpu_page) noexcept {
            return static_cast<size_t>((gpu_page ^ (gpu_page >> 6) ^ (gpu_page >> 12)) & (NumSets - 1));
        }

        void SyncContext(size_t as_id, u64 gen, u64 epoch) noexcept {
            if (active_as == as_id && active_gen == gen && active_epoch == epoch) [[likely]] {
                return;
            }
            active_as = as_id;
            active_gen = gen;
            active_epoch = epoch;
            if (++current_stamp == 0) [[unlikely]] {
                for (auto& set : sets) {
                    set.ways[0].stamp = 0;
                    set.ways[1].stamp = 0;
                }
                current_stamp = 1;
            }
        }

        [[nodiscard]] std::optional<UniformBindMemoValue> Find(size_t as_id, u64 gen, u64 epoch,
                                                               GPUVAddr gpu_addr, u32 size) noexcept {
            SyncContext(as_id, gen, epoch);
            const u64 gpu_page = gpu_addr >> 12;
            auto& w = sets[SetIndex(gpu_page)].ways;
            const u32 st = current_stamp;
            auto make_val = [&](const Entry& e) -> UniformBindMemoValue {
                const DAddr dev_addr = e.device_page + (gpu_addr & 0xFFFULL);
                BufferId bid{};
                if (e.buffer_id && dev_addr <= e.buffer_end && u64{size} <= e.buffer_end - dev_addr) [[likely]] {
                    bid = e.buffer_id;
                }
                return UniformBindMemoValue{dev_addr, bid};
            };
            if (w[0].stamp == st && w[0].gpu_page == gpu_page) [[likely]] {
                return make_val(w[0]);
            }
            if (w[1].stamp == st && w[1].gpu_page == gpu_page) {
                std::swap(w[0], w[1]);
                return make_val(w[0]);
            }
            return std::nullopt;
        }

        void Store(size_t as_id, u64 gen, u64 epoch, GPUVAddr gpu_addr, DAddr device_addr) noexcept {
            SyncContext(as_id, gen, epoch);
            const u64 gpu_page = gpu_addr >> 12;
            const DAddr device_page = device_addr & ~0xFFFULL;
            auto& w = sets[SetIndex(gpu_page)].ways;
            const u32 st = current_stamp;
            if (w[0].stamp == st && w[0].gpu_page == gpu_page) {
                w[0].device_page = device_page;
                return;
            }
            if (w[1].stamp == st && w[1].gpu_page == gpu_page) {
                w[1].device_page = device_page;
                std::swap(w[0], w[1]);
                return;
            }
            w[1] = w[0];
            w[0] = Entry{
                .gpu_page = gpu_page,
                .device_page = device_page,
                .buffer_end = 0,
                .buffer_id = BufferId{},
                .stamp = st,
            };
        }

        void PatchBufferId(size_t as_id, u64 gen, u64 epoch, GPUVAddr gpu_addr, DAddr device_page,
                           BufferId buffer_id, DAddr buffer_end) noexcept {
            if (active_as != as_id || active_gen != gen || active_epoch != epoch) {
                return;
            }
            const u64 gpu_page = gpu_addr >> 12;
            auto& w = sets[SetIndex(gpu_page)].ways;
            const u32 st = current_stamp;
            for (auto& e : w) {
                if (e.stamp == st && e.gpu_page == gpu_page && e.device_page == device_page) {
                    e.buffer_id = buffer_id;
                    e.buffer_end = buffer_end;
                    return;
                }
            }
        }
    };
    UniformPageBindMemo uniform_page_bind_memo{};
    /// L1D-resident page-granularity geometry buffer memo (direct-mapped, 32 B/slot).
    /// Hits across varying per-draw sizes and sub-page start offsets as long as
    /// [device_addr, device_addr + size) stays within the resolved buffer under the same epoch/gen.
    template <size_t NumSlots>
    struct PageRangeMemo {
        static_assert((NumSlots & (NumSlots - 1)) == 0);
        struct Entry {
            u64 gpu_page{};
            DAddr device_page{};
            DAddr buffer_end{};
            BufferId buffer_id{};
            u32 stamp{};
        };
        static_assert(sizeof(Entry) == 32);

        std::array<Entry, NumSlots> slots{};
        size_t active_as{static_cast<size_t>(-1)};
        u64 active_gen{~u64{0}};
        u64 active_epoch{~u64{0}};
        u32 current_stamp{1};

        static size_t SlotIndex(u64 gpu_page) noexcept {
            return static_cast<size_t>((gpu_page ^ (gpu_page >> 6) ^ (gpu_page >> 12)) & (NumSlots - 1));
        }

        void SyncContext(size_t as_id, u64 gen, u64 epoch) noexcept {
            if (active_as == as_id && active_gen == gen && active_epoch == epoch) [[likely]] {
                return;
            }
            active_as = as_id;
            active_gen = gen;
            active_epoch = epoch;
            if (++current_stamp == 0) [[unlikely]] {
                for (auto& e : slots) {
                    e.stamp = 0;
                }
                current_stamp = 1;
            }
        }

        [[nodiscard]] std::optional<Binding> Find(size_t as_id, u64 gen, u64 epoch,
                                                  GPUVAddr gpu_addr, u32 size) noexcept {
            SyncContext(as_id, gen, epoch);
            const u64 gpu_page = gpu_addr >> 12;
            const Entry& e = slots[SlotIndex(gpu_page)];
            if (e.stamp == current_stamp && e.gpu_page == gpu_page) [[likely]] {
                const DAddr dev_addr = e.device_page + (gpu_addr & 0xFFFULL);
                if (e.buffer_id && dev_addr <= e.buffer_end && u64{size} <= e.buffer_end - dev_addr) [[likely]] {
                    return Binding{
                        .device_addr = dev_addr,
                        .size = size,
                        .buffer_id = e.buffer_id,
                    };
                }
            }
            return std::nullopt;
        }

        void Store(size_t as_id, u64 gen, u64 epoch, GPUVAddr gpu_addr, DAddr device_page,
                   BufferId buffer_id, DAddr buffer_end) noexcept {
            SyncContext(as_id, gen, epoch);
            const u64 gpu_page = gpu_addr >> 12;
            slots[SlotIndex(gpu_page)] = Entry{
                .gpu_page = gpu_page,
                .device_page = device_page,
                .buffer_end = buffer_end,
                .buffer_id = buffer_id,
                .stamp = current_stamp,
            };
        }
    };
    PageRangeMemo<32> index_range_memo{};  ///< 1 KiB L1D page memo for UpdateIndexBuffer
    PageRangeMemo<64> vertex_range_memo{}; ///< 2 KiB L1D page memo for UpdateVertexBufferFast
    /// Exact L1D-resident memo for repeated MarkWrittenBuffer calls on the same (device_addr, size) range
    /// while no GPU-modified bit, read trap, write_keeper Put, cpu_read_ranges addition, or list-page copy
    /// changed in between. 64 * 32 B = 2 KiB.
    struct WrittenMarkMemoEntry {
        DAddr addr{};
        u64 epoch{};
        u64 keeper_put_epoch{};
        u32 size{};
        u8 had_cpu_read_overlap{};
        u8 traps_active{};
        u8 pad[2]{};
    };
    static_assert(sizeof(WrittenMarkMemoEntry) == 32);
    static constexpr size_t WRITTEN_MARK_MEMO_SIZE = 64;
    std::array<WrittenMarkMemoEntry, WRITTEN_MARK_MEMO_SIZE> written_mark_memo{};
    std::atomic<u64> written_mark_epoch{1};
    void InvalidateWrittenMarkMemo() noexcept {
        written_mark_epoch.fetch_add(1, std::memory_order_release);
    }
    std::array<std::array<u16, NUM_GRAPHICS_UNIFORM_BUFFERS>, NUM_STAGES> uniform_pool_slot_hints = [] {
        std::array<std::array<u16, NUM_GRAPHICS_UNIFORM_BUFFERS>, NUM_STAGES> hints{};
        for (auto& row : hints) {
            row.fill(static_cast<u16>(0xFFFFu));
        }
        return hints;
    }();
    /// Per-draw vertex-buffer clean-skip state: vb_clean_mask is the bitmask of VB slots already touched on this
    /// frame_tick and synced at (vb_clean_channel, vb_clean_dirty_gen, vb_clean_binding_epoch).
    const ChannelInfo* vb_clean_channel{};
    u32 vb_clean_mask{};
    u64 vb_clean_dirty_gen{~u64{0}};
    u64 vb_clean_binding_epoch{~u64{0}};
    u64 vb_clean_frame_tick{~u64{0}};
    /// Inventory 7.9.37 (P3): the buffer the last resolution of each storage position found when it found a single
    /// range (no segments). Row NUM_STAGES is compute (7.9.50: NUM_COMPUTE_STORAGE_BUFFERS wide, graphics as before).
    std::array<std::array<VideoCommon::BindingMemo<VideoCommon::StorageResolveMemoKey, BufferId, 4>,
                          NUM_COMPUTE_STORAGE_BUFFERS>,
               NUM_STAGES + 1>
        storage_resolve_memo{};
    u64 minimum_memory = 0;
    u64 critical_memory = 0;
    BufferId inline_buffer_id;
#ifdef YUZU_LEGACY
    bool immediately_free = false;
#endif

    static constexpr size_t FIND_PAGE_MEMO_SIZE = 1024;
    static constexpr size_t SINGLE_SEG_MEMO_SIZE = 1024;
    static constexpr size_t BIND_ADDR_MEMO_SETS = 512;
    static constexpr size_t BIND_ADDR_MEMO_WAYS = 2;
    static constexpr size_t BIND_ADDR_MEMO_SIZE = BIND_ADDR_MEMO_SETS * BIND_ADDR_MEMO_WAYS;

    struct FindPageMemoEntry {
        u64 page{~u64{0}};
        u64 epoch{};
        BufferId buffer_id{};
        DAddr buffer_addr{};
        u64 buffer_size{};
        bool sparse_compatible{};
    };
    std::array<FindPageMemoEntry, FIND_PAGE_MEMO_SIZE> find_page_memo{};

    struct SingleSegMemoEntry {
        size_t address_space{};
        u64 generation{};
        u64 binding_epoch{};
        GPUVAddr gpu_addr{};
        DAddr device_addr{};
        BufferId buffer_id{};
        u32 size{};
        bool valid{};
    };
    std::array<SingleSegMemoEntry, SINGLE_SEG_MEMO_SIZE> single_seg_memo{};

    struct BindAddrMemoEntry {
        u64 generation{};
        u64 gpu_page{~u64{0}};
        DAddr cpu_page{};
        u32 address_space{};
        u32 valid{};
    };
    BindAddrMemoEntry last_bind_addr{};
    std::array<BindAddrMemoEntry, BIND_ADDR_MEMO_SIZE> bind_addr_memo{};
    std::array<u8, BIND_ADDR_MEMO_SETS> bind_addr_next_way{};

    struct UniformKeepEntry {
        DAddr addr{};
        u32 size{};
        bool kept{};
    };
    std::array<std::array<UniformKeepEntry, NUM_GRAPHICS_UNIFORM_BUFFERS>, NUM_STAGES>
        uniform_keeps{};
    u32 kept_uniform_count = 0;
    alignas(64) std::atomic<u64> kept_page_filter{0}; ///< Superset of the pages of the live keeps
    /// uniform_keep_index (10.145 UB1): the slots of uniform_keeps as the ledger's owner names them, and the owner (null
    /// with sweep, or where no keep is ever set: OpenGL, uniform_keep_reuse=off). Guarded by mutex, as the keeps.
    static constexpr size_t KEEP_SLOTS = size_t{NUM_STAGES} * NUM_GRAPHICS_UNIFORM_BUFFERS;
    static_assert(KEEP_SLOTS <= UniformKeepPages::kSlots, "every keep slot has a bit in the owner's mask");
    [[nodiscard]] static constexpr size_t KeepSlot(size_t stage, u32 slot) noexcept {
        return stage * NUM_GRAPHICS_UNIFORM_BUFFERS + slot;
    }
    alignas(64) UniformKeepPages* uniform_keep_pages = nullptr;
    /// docs/critical-path-study.md 10.143 (BW1), 10.232 (BW3): the session's never-freed 2-bit write state map (owner
    /// "buffers") and its holder, attached to the lock and tracker when cpu_write_buffer_notice is verify or self; null
    /// otherwise. `write_keep_answered`: the keep question has an answer (BW-B1, 10.176 item 5:
    /// uniform_keep_index=page, or no keep is ever set); without one only clean is put.
    VideoCommon::BufferWriteStates* write_states = nullptr;
    std::unique_ptr<VideoCommon::BufferWriteStateKeeper> write_keeper;
    bool write_keep_answered = false;
    /// BW2: the comparisons since the last [CpuWriteBufferNotice] line, and the disagreements of the session before it.
    struct WriteCompareCounts {
        u64 writes{};
        u64 take{};
        u64 skip{};
        u64 ask{};
        u64 disagree{};
    };
    WriteCompareCounts write_compare{};
    u64 write_disagree_total = 0;
    void ReportWriteStates(bool periodic_lines);
    /// BW1: the keeper's two callbacks (context: this cache).
    static VideoCommon::BufferWriteStates::State ClassifyWritePage(void* context, u64 page_addr);
    static void FoldWritePage(void* context, u64 page_addr);
    UniformKeepIndex::Mode keep_index_mode = UniformKeepIndex::Mode::Sweep;
    /// The writes NoteUniformWriteByIndex asked about, by answer, and what they ended; added to BackStats::shared by
    /// TickFrame (the "Uniform keep index" line). Guarded by mutex.
    struct KeepIndexCounts {
        u64 asked{};
        u64 none{};
        u64 some{};
        u64 doubt{};
        u64 ended{};
        u64 compared{};
        u64 disagree{};
    } keep_index_counts{};
    u64 keep_filter_skips = 0;
    u64 keep_filter_sweeps = 0;
    u64 written_tracked_hits = 0;
    u64 written_tracked_fallbacks = 0;
    std::unique_ptr<std::atomic<u64>[]> handle_snap_bitmap_storage;
    std::atomic<std::atomic<u64>*> handle_snap_bitmap_ptr{nullptr};
    std::atomic<u32> watched_handle_page_count{0};
    std::atomic<u64> handle_snap_epoch{1};
    std::vector<DAddr> watched_handle_pages;
    const void* last_ubo_channel_state = nullptr;
    const void* last_ubo_gpu_memory = nullptr;
    u64 last_ubo_map_gen = 0;
    ExternalUniformPageQueue external_uniform_pages{};
    alignas(64) std::atomic<u64> external_quiet_epoch{0};
    alignas(64) u64 seen_external_quiet_epoch = 0;
    boost::container::small_vector<std::pair<DAddr, u64>, 64> pending_quiet_uniform_writes{};
    bool quiet_uniform_writes_lost = false;
    bool uniform_pool_enabled{};
    bool uniform_pool_fast_policy{};
    std::unique_ptr<VerifyUniformWriteLog> verify_uniform_writes;
    u64 uniform_stage_drain_seq{};
    bool defer_uniform_index_log{};
    u64 ubo_verify_incomplete{};
    u64 ubo_verify_overflow{};
    u64 ubo_verify_global{};
    u64 ubo_verify_concurrent{};
    u64 ubo_verify_checked = 0;
    u64 ubo_verify_mismatches = 0;

    std::array<BufferId, ((1ULL << 34) >> CACHING_PAGEBITS)> page_table;
    Common::ScratchBuffer<u8> tmp_buffer;
};

} // namespace VideoCommon

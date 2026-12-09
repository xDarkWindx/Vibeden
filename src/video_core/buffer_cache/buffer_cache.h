// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

// SPDX-FileCopyrightText: Copyright 2022 yuzu Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <unordered_set>
#include <algorithm>
#include <cstring>
#include <tuple>
#include <chrono>
#include <memory>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string_view>
#include <thread>

#include "common/cityhash.h"
#include "common/log_budget.h"
#include "common/range_sets.inc"
#include "shader_recompiler/exception.h"
#include "video_core/buffer_cache/storage_range_groups.h"
#include "video_core/buffer_cache/storage_buffer_size.h"
#include "video_core/buffer_cache/cache_buffer_size.h"
#include "video_core/back_thread_stats.h"
#include "core/gpu_dirty_memory_manager.h"
#include "core/landing_write_gate.h"
#include "video_core/draw_sides.h"
#include "video_core/render_pages.h"
#include "video_core/draw_split.h"
#include "video_core/texture_cache/discard_watch.h"
#include "video_core/download_staging.h"
#include "video_core/list_diag.h"
#include "video_core/quiet_pages.h"
#include "video_core/buffer_cache/buffer_cache_base.h"
#include "video_core/buffer_cache/uniform_pool_state.h"
#include "video_core/buffer_cache/upload_reorder_flow.h"
#include "video_core/guest_memory.h"
#include "video_core/host1x/gpu_device_memory_manager.h"
#include "video_core/texture_cache/util.h"

namespace VideoCommon {

using Core::DEVICE_PAGESIZE;

template <class P>
BufferCache<P>::BufferCache(Tegra::MaxwellDeviceMemoryManager& device_memory_, Runtime& runtime_)
    : runtime{runtime_}, device_memory{device_memory_}, memory_tracker{device_memory} {
    // Window keys of inventory 7.9.19, read once here; an invalid value throws (std::invalid_argument).
    // Nobody catches it, so the process dies: log the reason (the message names the key) first, then rethrow.
    try {
        native_storage_caps = VideoCommon::ReadNativeStorageCaps(std::getenv("EDEN_NATIVE_SSBO_MARK_WINDOW_MIB"),
                                                                 std::getenv("EDEN_NATIVE_SSBO_SYNC_WINDOW_MIB"));
    } catch (const std::invalid_argument& error) {
        LOG_CRITICAL(HW_GPU, "[NativeStorage] invalid environment key: {}", error.what());
        throw;
    }
    // Always logged: the windows are on without any key (inventory 7.9.19), and a log must say what ran.
    LOG_INFO(HW_GPU,
             "[NativeStorage] windows behind a native pointer: marked as written by the GPU {} MiB, synchronized on "
             "every use {} MiB (0 = the whole bound size, as 7.9.2); the binding itself keeps its whole reach; a "
             "written compute binding with a proven write extent marks that extent (7.9.26); a written binding "
             "synchronizes at least what it marks on every use, and GPU bytes past the mark never reach a command "
             "list (counted; exact: EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0, docs/gpu-produced-data-plan.md 15.25)",
             native_storage_caps.mark_window_bytes >> 20, native_storage_caps.sync_window_bytes >> 20);
    if constexpr (!IS_OPENGL) {
        // docs/draw-path-plan.md 11 (E2a): the mirror (the default since docs/draw-path-plan.md 15) exists only on this
        // non-OpenGL path; with the policy at `lock` no object exists, the tracker has no pointer to one and
        // ChangeRegister tests a null pointer: nothing else changes.
        if (Core::Policy::Session().held_write_answer_mirror) {
            const bool hold_registered =
                Core::Policy::Session().held_write_answer == Core::Policy::HeldWriteAnswer::Registered;
            // 10.140 (U1): the page ledger's mirror, empty here (the session lifecycle cleared it, or it is new).
            held_write_mirror = VideoCommon::session_page_ledger.AttachHeldWriteMirror();
            held_write_mirror->SetHoldAllRegistered(hold_registered);
            memory_tracker.SetHeldMirror(held_write_mirror);
            LOG_INFO(HW_GPU,
                     "[HeldWriteAnswer] held_write_answer={}: a guest write whose 4 KiB pages all carry a bit of the "
                     "lock-free mirror ({}, not a list page) is answered held without the buffer cache lock; anything "
                     "else takes the lock (docs/draw-path-plan.md 11)",
                     hold_registered ? "registered" : "mirror",
                     hold_registered ? "registered" : "GPU-modified, registered");
        }
        // docs/critical-path-study.md 10.145 (UB1): with sweep (the default) no owner exists and NoteUniformWrite tests a
        // null pointer. Keeps are only set on this path, and only with uniform_keep_reuse other than off.
        const auto reuse = Core::Policy::Session().uniform_keep_reuse;
        uniform_pool_enabled = reuse == Core::Policy::UniformKeepReuse::Pool ||
                               reuse == Core::Policy::UniformKeepReuse::PoolVerify;
        uniform_pool_fast_policy = reuse == Core::Policy::UniformKeepReuse::Pool;
        if (uniform_pool_enabled) {
            runtime.EnableUniformPool();
        }
        if (reuse == Core::Policy::UniformKeepReuse::Verify ||
            reuse == Core::Policy::UniformKeepReuse::PoolVerify) {
            verify_uniform_writes = std::make_unique<VerifyUniformWriteLog>();
        }
        const auto keep_index = Core::Policy::Session().uniform_keep_index;
        if (keep_index != Core::Policy::UniformKeepIndex::Sweep) {
            if (Core::Policy::Session().uniform_keep_reuse != Core::Policy::UniformKeepReuse::Off) {
                keep_index_mode = static_cast<UniformKeepIndex::Mode>(keep_index);
                uniform_keep_pages = VideoCommon::session_page_ledger.AttachUniformKeepPages();
                LOG_INFO(HW_GPU,
                         "[UniformKeepIndex] uniform_keep_index={}: {}; an index in doubt sweeps "
                         "(docs/critical-path-study.md 10.145 UB1); EDEN_KEEP_PAGE_FILTER does not act; counters on the "
                         "\"Uniform keep index\" line",
                         keep_index == Core::Policy::UniformKeepIndex::Verify ? "verify" : "page",
                         keep_index == Core::Policy::UniformKeepIndex::Verify
                             ? "every slot is swept and decides, and the keeps the page index would have ended are "
                               "compared (a difference is a disagreement, logged)"
                             : "a guest write asks the ledger's uniform keep owner and tests only the keeps on its pages");
            } else {
                LOG_INFO(HW_GPU, "[UniformKeepIndex] uniform_keep_index is inactive: uniform_keep_reuse=off sets no keep");
            }
        }
    } else if (Core::Policy::Session().uniform_keep_index != Core::Policy::UniformKeepIndex::Sweep) {
        LOG_INFO(HW_GPU, "[UniformKeepIndex] uniform_keep_index is inactive: OpenGL sets no uniform keep");
    }
    // docs/critical-path-study.md 10.143 (BW2) and 10.232 / 10.235 / 10.238 / 10.240 / 10.243 / 10.246 (BW3):
    // cpu_write_buffer_notice=verify|self keeps the write states; locked (the default) makes nothing, and the lock's
    // hooks and the tracker's sites test a null pointer.
    const auto bw_notice_mode = Core::Policy::Session().cpu_write_buffer_notice;
    if (bw_notice_mode == Core::Policy::CpuWriteBufferNotice::Verify ||
        bw_notice_mode == Core::Policy::CpuWriteBufferNotice::Self) {
        if constexpr (!IS_OPENGL) {
            // BW-B1 with 10.176 item 5: quiet needs an answer about keeps, the page index or no keep at all.
            const bool no_keeps =
                Core::Policy::Session().uniform_keep_reuse == Core::Policy::UniformKeepReuse::Off;
            const bool page_index = Core::Policy::Session().uniform_keep_index == Core::Policy::UniformKeepIndex::Page &&
                                    uniform_keep_pages != nullptr;
            write_keep_answered = no_keeps || (page_index && !uniform_pool_enabled);
            write_states = &VideoCommon::BeginSessionBufferWriteStates(
                bw_notice_mode == Core::Policy::CpuWriteBufferNotice::Self);
            write_keeper = std::make_unique<VideoCommon::BufferWriteStateKeeper>(*write_states, this, &ClassifyWritePage,
                                                                                 &FoldWritePage);
            memory_tracker.SetWriteStateKeeper(write_keeper.get());
            mutex.Attach(write_keeper.get());
            const char* const keep_note =
                write_keep_answered
                    ? (no_keeps ? "quiet is put (uniform_keep_reuse=off: no keep is ever set)"
                                : "quiet is put (uniform_keep_index=page answers the keeps of a page)")
                    : "only clean is put: quiet needs uniform_keep_index=page or uniform_keep_reuse=off (BW-B1)";
            if (bw_notice_mode == Core::Policy::CpuWriteBufferNotice::Verify) {
                LOG_INFO(HW_GPU,
                         "[CpuWriteBufferNotice] cpu_write_buffer_notice=verify (diagnostic, docs/critical-path-study.md "
                         "10.143 BW2): guest CPU writes still take the buffer cache lock; the cache keeps a 2-bit write "
                         "state per page (put at the lock's outermost release, revoked where the words change) and every "
                         "OnCPUWrite compares it with the words of now ('disagree' must be 0, logged) and counts the "
                         "writes that would take or skip without the lock; {}; counters on the [CpuWriteBufferNotice] "
                         "line every 600 frames",
                         keep_note);
            } else {
                LOG_INFO(HW_GPU,
                         "[CpuWriteBufferNotice] cpu_write_buffer_notice=self (docs/critical-path-study.md 10.232, "
                         "10.235, 10.238, 10.240, 10.243, 10.246 BW3): guest CPU cores 0..{} ({}-page exclusive SPSC "
                         "claim rings) skip buffer_cache.mutex before the store when all 4 KiB pages are clean or quiet, "
                         "complete post-store Claim/skip or held fallback inside LandingWriteGate (Phase 2A) + CPU-only "
                         "metadata (Phase 2B), and drain same-list fallbacks on GPUBack; {}; counters on the "
                         "[CpuWriteBufferNotice] line every 600 frames",
                         Core::Hardware::NUM_CPU_CORES - 1, VideoCommon::BufferWriteStates::ClaimRingPages, keep_note);
            }
        } else if (bw_notice_mode == Core::Policy::CpuWriteBufferNotice::Self) {
            LOG_INFO(HW_GPU, "[CpuWriteBufferNotice] cpu_write_buffer_notice=self is inactive: Vulkan only; using locked");
        } else {
            LOG_INFO(HW_GPU, "[CpuWriteBufferNotice] cpu_write_buffer_notice=verify is inactive: Vulkan only; nothing is kept");
        }
    }
    // docs/critical-path-study.md 10.163 item 2 (LR1) and 10.171 item 2: the policy read_landing, said once where read
    // downloads exist: batch is the default, entry the path of before.
    if (Core::Policy::Session().read_landing == Core::Policy::ReadLanding::Batch) {
        if (read_landing_batch) {
            LOG_INFO(HW_GPU,
                     "[ReadLanding] read_landing=batch (default since docs/critical-path-study.md 10.171 item 2; select "
                     "read_landing=entry for the path of before): the read downloads a call "
                     "lands take one photo of the CPU writes held before the first and one after the last, not two each; "
                     "a batch with a held write over any entry or an apply pending drops every early entry (counted, "
                     "'dropped for the batch'); counters on the \"Read landing\" line");
        } else {
            LOG_WARNING(HW_GPU, "[ReadLanding] read_landing=batch is inactive: no read download is landed here "
                                "(native_read_back=fence, OpenGL, or no memory maps); nothing changes");
        }
    } else if (read_back_async) {
        LOG_INFO(HW_GPU, "[ReadLanding] read_landing=entry (docs/critical-path-study.md 10.163 LR1): each read download a "
                         "call lands takes its own two photos of the CPU writes held, the path before 10.171 item 2 made "
                         "batch the default");
    }
    if (download_lots_policy && IS_OPENGL) {
        // docs/critical-path-study.md 10.152 SB2: only the Vulkan rasterizer hands a seat (and says the mode itself).
        LOG_WARNING(HW_GPU, "[DownloadLots] download_lots=positional is inactive on OpenGL (no render thread): every "
                            "download goes to the cache's lot, as with direct");
    }
    // docs/draw-path-plan.md 32.30 item 2 (BC-G1, always on since E1-B): the geometry memos, said.
    LOG_INFO(HW_GPU,
             "[GeometryBindMemo] a vertex or index binding is kept for the same registers, mapping and buffers, and a range "
             "left clean is not synchronized again until a CPU bit is set in its pages (not with GPU accuracy high) "
             "(docs/draw-path-plan.md 32.30)");
    // Ensure the first slot is used for the null buffer
    void(slot_buffers.insert(runtime, NullBufferParams{}));
    gpu_modified_ranges.Clear();
    InvalidateWrittenMarkMemo();
    inline_buffer_id = NULL_BUFFER_ID;
#ifdef YUZU_LEGACY
    immediately_free = (Settings::values.vram_usage_mode.GetValue() == Settings::VramUsageMode::Aggressive);
#endif
    if (!runtime.CanReportMemoryUsage()) {
        minimum_memory = DEFAULT_EXPECTED_MEMORY;
        critical_memory = DEFAULT_CRITICAL_MEMORY;
        return;
    }

    const s64 device_local_memory = static_cast<s64>(runtime.GetDeviceLocalMemory());
    const s64 min_spacing_expected = device_local_memory - 1_GiB;
    const s64 min_spacing_critical = device_local_memory - 512_MiB;
    const s64 mem_threshold = (std::min)(device_local_memory, TARGET_THRESHOLD);
    const s64 min_vacancy_expected = (6 * mem_threshold) / 10;
    const s64 min_vacancy_critical = (2 * mem_threshold) / 10;
    minimum_memory = static_cast<u64>(
        (std::max)((std::min)(device_local_memory - min_vacancy_expected, min_spacing_expected),
                 DEFAULT_EXPECTED_MEMORY));
    critical_memory = static_cast<u64>(
        (std::max)((std::min)(device_local_memory - min_vacancy_critical, min_spacing_critical),
                 DEFAULT_CRITICAL_MEMORY));
}

template <class P>
BufferCache<P>::~BufferCache() {
    ClearAllHandleSnapWatchesLocked();
    if (write_keeper) {
        VideoCommon::EndSessionBufferWriteStates();
        mutex.Attach(nullptr);
        memory_tracker.SetWriteStateKeeper(nullptr);
    }
    // LW3-D3: the stagings of the list page copies go back to the pool (the rasterizer destroys the runtime and the
    // pool after the cache).
    FreeListPageCopies(true);
}

template <class P>
void BufferCache<P>::RunGarbageCollector() {
    const bool aggressive_gc = total_used_memory >= critical_memory;
    const u64 ticks_to_destroy = aggressive_gc ? 60 : 120;
    int num_iterations = aggressive_gc ? 64 : 32;
    const auto clean_up = [this, &num_iterations](BufferId buffer_id) {
        if (num_iterations == 0) {
            return true;
        }
        --num_iterations;
        auto& buffer = slot_buffers[buffer_id];
        DownloadBufferMemory(buffer);
        DeleteBuffer(buffer_id);
        return false;
    };
    lru_cache.ForEachItemBelow(frame_tick - ticks_to_destroy, clean_up);
}

template <class P>
void BufferCache<P>::DrainQuietUniformWrites() noexcept {
    external_uniform_pages.Drain([this](DAddr addr, u64 size) { NoteUniformWrite(addr, size); });
    const u64 ext = external_quiet_epoch.load(std::memory_order_acquire);
    const u64 map_gen = gpu_memory ? gpu_memory->CommandMapGeneration() : 0;
    if (ext != seen_external_quiet_epoch || quiet_uniform_writes_lost ||
        channel_state != last_ubo_channel_state || gpu_memory != last_ubo_gpu_memory ||
        map_gen != last_ubo_map_gen) {
        seen_external_quiet_epoch = ext;
        quiet_uniform_writes_lost = false;
        pending_quiet_uniform_writes.clear();
        last_ubo_channel_state = channel_state;
        last_ubo_gpu_memory = gpu_memory;
        last_ubo_map_gen = map_gen;
        InvalidateAllUniformKeeps();
        return;
    }
    for (const auto& [w_addr, w_size] : pending_quiet_uniform_writes) {
        NoteUniformWrite(w_addr, w_size);
    }
    pending_quiet_uniform_writes.clear();
}

template <class P>
std::optional<DAddr> BufferCache<P>::TranslateBindGpuAddr(GPUVAddr gpu_addr) {
    if (gpu_memory->PageBits() < 12) [[unlikely]] {
        return gpu_memory->GpuToCpuAddress(gpu_addr);
    }
    const u32 as_id = static_cast<u32>(gpu_memory->GetID());
    const u64 gen = gpu_memory->CommandMapGeneration();
    const u64 gpu_page = gpu_addr >> 12;
    const u64 page_off = gpu_addr & 0xFFFULL;
    if (last_bind_addr.valid && last_bind_addr.gpu_page == gpu_page &&
        last_bind_addr.generation == gen && last_bind_addr.address_space == as_id) [[likely]] {
        return last_bind_addr.cpu_page + page_off;
    }
    const size_t set_idx = static_cast<size_t>((gpu_page ^ (gpu_page >> 9)) & (BIND_ADDR_MEMO_SETS - 1));
    const size_t base = set_idx * BIND_ADDR_MEMO_WAYS;
    BindAddrMemoEntry& e0 = bind_addr_memo[base];
    if (e0.valid && e0.gpu_page == gpu_page && e0.generation == gen && e0.address_space == as_id) {
        last_bind_addr = e0;
        bind_addr_next_way[set_idx] = 1;
        return e0.cpu_page + page_off;
    }
    BindAddrMemoEntry& e1 = bind_addr_memo[base + 1];
    if (e1.valid && e1.gpu_page == gpu_page && e1.generation == gen && e1.address_space == as_id) {
        last_bind_addr = e1;
        bind_addr_next_way[set_idx] = 0;
        return e1.cpu_page + page_off;
    }
    const std::optional<DAddr> resolved = gpu_memory->GpuToCpuAddress(gpu_addr);
    if (resolved) {
        const u8 way = bind_addr_next_way[set_idx] & 1u;
        bind_addr_next_way[set_idx] = static_cast<u8>(way ^ 1u);
        BindAddrMemoEntry& dst = bind_addr_memo[base + way];
        dst.generation = gen;
        dst.gpu_page = gpu_page;
        dst.cpu_page = *resolved & ~0xFFFULL;
        dst.address_space = as_id;
        dst.valid = 1;
        last_bind_addr = dst;
    }
    return resolved;
}

template <class P>
void BufferCache<P>::TickFrame() {
    // Homebrew console apps don't create or bind any channels, so this will be nullptr.
    if (!channel_state) {
        return;
    }
    InvalidateAllUniformKeeps();
    if (uniform_keep_pages != nullptr) {
        // 10.145 UB1: the frame's counts, once per frame, to the statistics' window.
        auto& shared = VideoCommon::BackStats::shared;
        const auto add = [](std::atomic<u64>& total, u64 value) { total.fetch_add(value, std::memory_order_relaxed); };
        add(shared.keep_index_asked, keep_index_counts.asked);
        add(shared.keep_index_none, keep_index_counts.none);
        add(shared.keep_index_some, keep_index_counts.some);
        add(shared.keep_index_doubt, keep_index_counts.doubt);
        add(shared.keep_index_ended, keep_index_counts.ended);
        add(shared.keep_index_compared, keep_index_counts.compared);
        add(shared.keep_index_disagree, keep_index_counts.disagree);
        keep_index_counts = {};
    }
    runtime.TickFrame(slot_buffers);

    // Calculate hits and shots and move hit bits to the right
    const u32 hits = std::reduce(channel_state->uniform_cache_hits.begin(),
                                 channel_state->uniform_cache_hits.end());
    const u32 shots = std::reduce(channel_state->uniform_cache_shots.begin(),
                                  channel_state->uniform_cache_shots.end());
    std::copy_n(channel_state->uniform_cache_hits.begin(),
                channel_state->uniform_cache_hits.size() - 1,
                channel_state->uniform_cache_hits.begin() + 1);
    std::copy_n(channel_state->uniform_cache_shots.begin(),
                channel_state->uniform_cache_shots.size() - 1,
                channel_state->uniform_cache_shots.begin() + 1);
    channel_state->uniform_cache_hits[0] = 0;
    channel_state->uniform_cache_shots[0] = 0;

    static const u32 skip_cache_size = [] {
        const char* const env = std::getenv("EDEN_SKIP_CACHE_SIZE_KB");
        if (env != nullptr && env[0] != '\0') {
            const int kb = std::atoi(env);
            if (kb >= 0 && kb <= 64) {
                LOG_INFO(HW_GPU, "[BufferCache] EDEN_SKIP_CACHE_SIZE_KB={} ({} bytes)", kb,
                         static_cast<u32>(kb) * 1024u);
                return static_cast<u32>(kb) * 1024u;
            }
        }
        return DEFAULT_SKIP_CACHE_SIZE;
    }();
    const bool skip_preferred = hits * 256 < shots * 251;
    channel_state->uniform_buffer_skip_cache_size = skip_preferred ? skip_cache_size : 0;

    // If we can obtain the memory info, use it instead of the estimate.
    if (runtime.CanReportMemoryUsage()) {
        total_used_memory = runtime.GetDeviceMemoryUsage();
    }
    if (total_used_memory >= minimum_memory) {
        RunGarbageCollector();
    }
    ++frame_tick;
    cpu_read_frame_tick.store(frame_tick, std::memory_order_relaxed);
    // EXP69/EXP81 (adapted from Fritchii): expire stale cpu_read_ranges pages untouched for > read_age_frames
    // every 4 frames so old one-shot/load-screen pages stop generating redundant early readback copies.
    static const u64 read_age_frames = [] {
        const char* val = std::getenv("EDEN_READ_AGE_FRAMES");
        const long long f = (val != nullptr && *val != '\0') ? std::strtoll(val, nullptr, 10) : 16LL;
        const u64 frames = f > 0 ? static_cast<u64>(f) : 0ULL;
        LOG_INFO(HW_GPU, "[ReadAge] EDEN_READ_AGE_FRAMES={} (expire stale cpu_read_ranges pages)", frames);
        return frames;
    }();
    if (read_age_frames != 0 && (frame_tick & 3) == 0) {
        std::scoped_lock cpu_read_lock{cpu_read_mutex};
        if (!cpu_read_page_frame.empty()) {
            for (auto it = cpu_read_page_frame.begin(); it != cpu_read_page_frame.end();) {
                if (frame_tick > it->second && frame_tick - it->second > read_age_frames) {
                    const DAddr page_addr = it->first << Core::DEVICE_PAGEBITS;
                    cpu_read_ranges.Subtract(page_addr, Core::DEVICE_PAGESIZE);
                    it = cpu_read_page_frame.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }
    delayed_destruction_ring.Tick();

    if (read_back_early) {
        // docs/draw-path-plan.md 32.188 (trap-early): the read downloads the device ran land here when no read came for
        // them (their staging goes to the death ring, freed below: the device is done with it and the bytes are out).
        LandDoneReadDownloads();
        early_budget.NewFrame();
    }
    for (auto& buffer : async_buffers_death_ring) {
        runtime.FreeDeferredStagingBuffer(buffer);
    }
    async_buffers_death_ring.clear();
    FreeListPageCopies(false);
    if (verify_uniform_writes && (frame_tick % 60) == 0) {
        LOG_INFO(HW_GPU,
                 "[UniformKeep] verify stats: frame={} checked={} missed_invalidation={} "
                 "concurrent_external_write={} inconclusive_overflow={} inconclusive_global_epoch={} "
                 "inconclusive_incomplete_pub={}",
                 frame_tick, ubo_verify_checked, ubo_verify_mismatches, ubo_verify_concurrent,
                 ubo_verify_overflow, ubo_verify_global, ubo_verify_incomplete);
    }
    // Periodic counter lines print only with the statistics on (EDEN_BACK_THREAD_STATS): a default log carries no line
    // on a timer. The counters keep counting either way; the anomalies these lines carry have budgeted lines of their own.
    const bool periodic_lines = VideoCommon::BackStats::Enabled();
    if constexpr (requires { runtime.LogUniformPool(); }) {
        if (periodic_lines && uniform_pool_enabled && (frame_tick % 60) == 0) {
            runtime.LogUniformPool();
        }
    }
    if (KeepPageFilterEnabled() && (frame_tick % 600) == 0 && keep_filter_skips + keep_filter_sweeps > 0) {
        LOG_INFO(HW_GPU, "[UniformKeep] page filter: frame={} skipped_sweeps={} swept={}", frame_tick, keep_filter_skips,
                 keep_filter_sweeps);
    }
    if (periodic_lines && (frame_tick % 600) == 0 && written_tracked_hits + written_tracked_fallbacks > 0) {
        LOG_INFO(HW_GPU, "[WrittenTracked] frame={} kept_tracked={} fallback_untracked={}", frame_tick,
                 written_tracked_hits, written_tracked_fallbacks);
    }
    if (write_keeper && (frame_tick % 600) == 0) [[unlikely]] {
        ReportWriteStates(periodic_lines);
    }
}

template <class P>
void BufferCache<P>::UnmapGPUMemory(size_t as_id, GPUVAddr gpu_addr, size_t size) {
    if constexpr (requires { runtime.BindMultiRangeStorageBuffer(u64{}, bool{}); }) {
        virtual_ranges.Unmap(as_id, gpu_addr, size);
    }
}

namespace {
[[nodiscard]] bool WrittenTrackedEnabled() noexcept {
    static const bool enabled = [] {
        const char* const env = std::getenv("EDEN_WRITTEN_TRACKED");
        const bool on = env == nullptr || env[0] != '0';
        LOG_INFO(HW_GPU, "[WrittenTracked] EDEN_WRITTEN_TRACKED={} (engine writes keep host page tracking)",
                 on ? "on" : "off");
        return on;
    }();
    return enabled;
}
} // namespace

template <class P>
void BufferCache<P>::WriteMemory(DAddr device_addr, u64 size, bool engine_write) {
    NoteUniformWrite(device_addr, size);
    DrawSides::BufferCacheEntry(DrawSides::Site::BcWriteMemory);
    if (read_back_early && !early_landed.Empty()) [[unlikely]] {
        // docs/draw-path-plan.md 32.188: newer guest bytes over landed early ones (trap-early-check compares no more).
        early_landed.Subtract(device_addr, size);
    }
    NoteListPageBufferMutation(device_addr, size, VideoCommon::ListPageCopies::MutationKind::Cpu); // LW-2 (32.42)
    // docs/gpu-produced-data-plan.md 15.59 (LW-1): an invalidation (a service's write, an engine's write through the
    // memory manager, an unmap) over GPU words of a list page changes what the front's snapshot copied. Not counted by
    // OnCPUWrite; the snapshot is taken again.
    if (gpu_written_lists && gpu_written_registry.CpuWriteOverListWords(device_addr, size)) {
        VideoCommon::GpuWrittenList::NoteCpuOverwrite();
    }
    // EXP85: sticky GPU-written page bitmap skips gpu_modified_ranges lookup on never-GPU-written pages.
    const bool never_gpu_written =
        gpu_written_lists && !VideoCommon::SessionGpuWrittenPages().Any(device_addr, size);
    const bool was_gpu = !never_gpu_written && IsRegionGpuModified(device_addr, size);
    if (was_gpu) {
        ClearDownload(device_addr, size);
        gpu_modified_ranges.Subtract(device_addr, size);
        InvalidateWrittenMarkMemo();
    }
    if (engine_write && WrittenTrackedEnabled() && !was_gpu && !memory_tracker.IsRegionGpuModified(device_addr, size)) {
        // Engine write to non-GPU-modified pages: mark CPU-dirty while keeping host write-protection armed so
        // VirtualProtect(-1)/VirtualProtect(+1) and cross-core TLB shootdowns are skipped.
        ++written_tracked_hits;
        memory_tracker.MarkRegionAsWrittenTracked(device_addr, size);
        return;
    }
    if (engine_write && WrittenTrackedEnabled()) {
        ++written_tracked_fallbacks;
    }
    // GR1-F1: MarkRegionAsCpuModified uncaches pages and clears Memory::read_trap_pages; forget them here so a later
    // re-cache and GPU write re-arms the core's read trap map.
    read_trapped_ranges.Forget(device_addr, size);
    memory_tracker.MarkRegionAsCpuModified(device_addr, size);
}

template <class P>
void BufferCache<P>::CachedWriteMemory(DAddr device_addr, u64 size) {
    if (write_keeper) {
        // BW3 (10.232 item 5, 10.235): fold any unpublished Claim in range with DropPageCountChanges before touching words.
        write_keeper->FoldPendingAndRange(device_addr, size);
    }
    NoteUniformWrite(device_addr, size);
    if (read_back_early && !early_landed.Empty()) [[unlikely]] {
        early_landed.Subtract(device_addr, size); // docs/draw-path-plan.md 32.188, as WriteMemory
    }
    // EDEN_LIST_DIAG (parts pop, blk): observe this application BEFORE anything below subtracts from
    // gpu_modified_ranges or uploads (docs/list-diag-design.md, 4 and 5). Off: the flag, a branch.
    if (VideoCommon::ListDiag::BindingPossible()) [[unlikely]] {
        std::scoped_lock cpu_read_lock{cpu_read_mutex};
        VideoCommon::ListDiag::NoteApplyHook(
            device_addr, size, gpu_modified_ranges.Exact(), cpu_read_ranges, !AsyncBufferDownloads(),
            [this](u64 address, u8* out, size_t length) { device_memory.ReadBlockUnsafe(address, out, length); });
    }
    // docs/gpu-produced-data-plan.md 15.36 with 15.38: the application of held CPU notices (in a batch or alone) retires
    // the GPU words of list pages over the range as applied (rounded to the grain, joined per page). Here and not in
    // WriteMemory, which the branch below delegates to and invalidations also call.
    NoteCpuWriteApplied(device_addr, size);
    // EDEN_LIST_DIAG (part blkcmp): a drawn range that returns below before the upload is counted as "no upload".
    const VideoCommon::ListDiag::BlkcmpScope blkcmp_scope;
    const bool is_dirty = IsRegionRegistered(device_addr, size);
    if (!is_dirty) {
        return;
    }
    DAddr aligned_start = Common::AlignDown(device_addr, DEVICE_PAGESIZE);
    DAddr aligned_end = Common::AlignUp(device_addr + size, DEVICE_PAGESIZE);
    if (!IsRegionGpuModified(aligned_start, aligned_end - aligned_start)) {
        WriteMemory(device_addr, size);
        return;
    }

    tmp_buffer.resize_destructive(size);
    device_memory.ReadBlockUnsafe(device_addr, tmp_buffer.data(), size);

    InlineMemoryImplementation(device_addr, size, tmp_buffer);
    NoteGuestWrite(device_addr, size);
}

template <class P>
bool BufferCache<P>::OnCPUWrite(DAddr device_addr, u64 size) {
    if (write_keeper) {
        // BW3 (10.232 item 5, 10.235): fold any unpublished Claim in range with DropPageCountChanges before WriteMemory.
        write_keeper->FoldPendingAndRange(device_addr, size);
    }
    NoteUniformWrite(device_addr, size);
    namespace BackStats = VideoCommon::BackStats;
    // docs/gpu-produced-data-plan.md 15.13 step 6(iv) with the scope of 15.17: a CPU write (applied or held) over bytes
    // the GPU wrote on a known list page, counted before any retirement. Since 15.36 the whole words it covers leave the
    // provenance when the write is applied (below, or in CachedWriteMemory for a held one): an entry submitted before it
    // reads them from the copy of the submission; a partial word still comes from memory.
    if (gpu_written_lists && gpu_written_registry.CpuWriteOverListWords(device_addr, size)) {
        // 15.59 (LW-1): the front's snapshot of the list pages no longer holds. 15.66 (LW-B1): the store comes after
        // this notice; the memory layer bumps again once it has landed (CompleteCpuOverwrite).
        VideoCommon::GpuWrittenList::NoteCpuOverwriteNotice();
        // CL-D5: the first lines of each session, then every power of two.
        static Common::LogBudget budget{16};
        if (const auto note = budget.Next(); note.log) {
            LOG_WARNING(HW_GPU,
                        "[GpuWrittenLists] CPU write at {:#x} ({} bytes) over GPU words on a known list page; writes "
                        "before a page became a list page are not counted; {} in this session",
                        device_addr, size, note.total);
        }
        if (BackStats::Enabled()) {
            BackStats::Add(BackStats::shared.gpu_lists.cpu_reuse, 1);
        }
    }
    const bool is_dirty = IsRegionRegistered(device_addr, size);
    if (!is_dirty) {
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held, VideoCommon::BackStatsSelection::Level::Full)) { // docs/back-thread-split-plan.md 3.38: a full line
            BackStats::Add(BackStats::shared.cpu_write_unregistered, 1);
        }
        // 15.40: not held either, it goes straight to guest memory; a list page may keep provenance after its buffer went.
        NoteCpuWriteApplied(device_addr, size);
        if (write_keeper) {
            write_keeper->NoteChanged(device_addr, size); // 10.143 (BW1): classified at the release, as below
        }
        return false;
    }
    if (memory_tracker.IsRegionGpuModified(device_addr, size)) {
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held, VideoCommon::BackStatsSelection::Level::Full)) {
            BackStats::Add(BackStats::shared.cpu_write_held, 1);
        }
        return true;
    }
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Held, VideoCommon::BackStatsSelection::Level::Full)) {
        BackStats::Add(BackStats::shared.cpu_write_written, 1);
    }
    // 15.36 with 15.38: not held, applied now with its exact range. A held notice (above) retires nothing until
    // CachedWriteMemory applies it.
    NoteCpuWriteApplied(device_addr, size);
    WriteMemory(device_addr, size);
    if (write_keeper) {
        // 10.143 (BW1): the written pages are classified at the release (quiet when nothing else holds them).
        write_keeper->NoteChanged(device_addr, size);
    }
    return false;
}

template <class P>
bool BufferCache<P>::HasPendingDownloadInPage(DAddr page_addr) const {
    // BW3: a page with any pending GPU download, GPU-modified range, in-flight read download, or unconsumed early
    // landing must never classify Clean or Quiet.
    if (gpu_modified_ranges.Intersects(page_addr, DEVICE_PAGESIZE)) {
        return true;
    }
    if (!async_downloads.Empty()) {
        bool hit = false;
        async_downloads.ForEachInRange(page_addr, DEVICE_PAGESIZE, [&hit](DAddr, DAddr, s32) { hit = true; });
        if (hit) {
            return true;
        }
    }
    if (read_back_early && !early_landed.Empty() && early_landed.Intersects(page_addr, DEVICE_PAGESIZE)) {
        return true;
    }
    if (read_back_async && !read_downloads.Empty() &&
        read_downloads.NewestOver(page_addr, DEVICE_PAGESIZE).tick != 0) {
        return true;
    }
    return false;
}

template <class P>
VideoCommon::BufferPageFacts BufferCache<P>::WritePageFacts(DAddr page_addr) {
    // docs/critical-path-study.md 10.143 (BW1) with BW-B1 and BW3: what OnCPUWrite would find for the page, under the lock.
    VideoCommon::BufferPageFacts facts{};
    facts.registered = IsRegionRegistered(page_addr, DEVICE_PAGESIZE);
    facts.listed = gpu_written_lists && gpu_written_registry.MeetsListPages(page_addr, DEVICE_PAGESIZE);
    facts.has_pending_download = HasPendingDownloadInPage(page_addr);
    facts.keep_answered = write_keep_answered;
    facts.keep_may_hold = uniform_keep_pages != nullptr ? uniform_keep_pages->MayHold(page_addr, DEVICE_PAGESIZE)
                                                        : kept_uniform_count != 0;
    memory_tracker.PageWordBits(page_addr, facts);
    return facts;
}

template <class P>
void BufferCache<P>::CompareWriteStates(DAddr device_addr, u64 size) {
    // docs/critical-path-study.md 10.143 (BW2), cpu_write_buffer_notice=verify: under the lock, before OnCPUWrite.
    const VideoCommon::WriteComparison comparison = VideoCommon::CompareWriteStates(
        *write_states, device_addr, size, [this](u64 page_addr) { return ClassifyWritePage(this, page_addr); });
    ++write_compare.writes;
    switch (comparison.would) {
    case VideoCommon::WriteComparison::Would::Take:
        ++write_compare.take;
        break;
    case VideoCommon::WriteComparison::Would::Skip:
        ++write_compare.skip;
        break;
    case VideoCommon::WriteComparison::Would::Ask:
        ++write_compare.ask;
        break;
    }
    if (comparison.disagree != 0) [[unlikely]] {
        write_compare.disagree += comparison.disagree;
        static Common::LogBudget budget{16};
        if (const auto note = budget.Next(); note.log) {
            const VideoCommon::BufferPageFacts facts = WritePageFacts(comparison.first_disagree);
            LOG_ERROR(HW_GPU,
                      "[CpuWriteBufferNotice] verify disagreement: a guest write at {:#x} ({} bytes) found {} page(s) whose "
                      "write state the words contradict; first {:#x} (registered={} listed={} pending_dl={} keep={} cpu={} "
                      "gpu={} cached={} untracked={}): a revocation site is missing (critical-path-study.md 10.143); {} in "
                      "this session",
                      device_addr, size, comparison.disagree, comparison.first_disagree, facts.registered, facts.listed,
                      facts.has_pending_download, facts.keep_may_hold, facts.cpu, facts.gpu, facts.cached, facts.untracked,
                      note.total);
        }
    }
}

template <class P>
void BufferCache<P>::FinalizeDeferredFallbackMetadata(DAddr sub_addr, u64 sub_size) {
    // docs/critical-path-study.md 10.235 (BW3-B1): Phase 2B CPU-only metadata on a guest core after Phase 2A queued
    // CollectNotice inside LandingWriteGate. Never records Vulkan commands or touches the scheduler.
    if (write_keeper) {
        write_keeper->FoldPendingAndRange(sub_addr, sub_size);
    }
    NoteUniformWrite(sub_addr, sub_size);
    namespace BackStats = VideoCommon::BackStats;
    if (gpu_written_lists && gpu_written_registry.CpuWriteOverListWords(sub_addr, sub_size)) {
        // Post-store epoch bump (10.233 [D], 10.235): does not arm thread-local CpuOverwriteInFlight.
        VideoCommon::GpuWrittenList::NoteCpuOverwrite();
        static Common::LogBudget budget{16};
        if (const auto note = budget.Next(); note.log) {
            LOG_WARNING(HW_GPU,
                        "[GpuWrittenLists] CPU write at {:#x} ({} bytes) over GPU words on a known list page; writes "
                        "before a page became a list page are not counted; {} in this session",
                        sub_addr, sub_size, note.total);
        }
        if (BackStats::Enabled()) {
            BackStats::Add(BackStats::shared.gpu_lists.cpu_reuse, 1);
        }
    }
    if (read_back_early && !early_landed.Empty()) [[unlikely]] {
        early_landed.Subtract(sub_addr, sub_size);
    }
    if (!IsRegionRegistered(sub_addr, sub_size)) {
        NoteCpuWriteApplied(sub_addr, sub_size);
        if (write_keeper) {
            write_keeper->NoteChanged(sub_addr, sub_size);
        }
        return;
    }
    const DAddr aligned_start = Common::AlignDown(sub_addr, DEVICE_PAGESIZE);
    const DAddr aligned_end = Common::AlignUp(sub_addr + sub_size, DEVICE_PAGESIZE);
    if (!IsRegionGpuModified(aligned_start, aligned_end - aligned_start)) {
        NoteCpuWriteApplied(sub_addr, sub_size);
        WriteMemory(sub_addr, sub_size);
        if (write_keeper) {
            write_keeper->NoteChanged(sub_addr, sub_size);
        }
    }
}

template <class P>
void BufferCache<P>::ReportWriteStates(bool periodic_lines) {
    // BW2 / BW3: the [CpuWriteBufferNotice] line every 600 TickFrames (under the lock); window counters restart.
    const bool self_mode =
        Core::Policy::Session().cpu_write_buffer_notice == Core::Policy::CpuWriteBufferNotice::Self;
    if (self_mode && !periodic_lines) {
        // Statistics off: no periodic line and no window to restart (nothing else reads the windows). A claim ring
        // overflow is the one anomaly of the line without a line of its own (the render-thread flush violation logs
        // where it happens), so a window that had one still says it, budgeted. The verify mode keeps its line: it is a
        // diagnostic the user chose.
        const u64 claim_overflows = write_states != nullptr ? write_states->TakeClaimOverflows() : 0;
        if (claim_overflows != 0) [[unlikely]] {
            static Common::LogBudget overflow_budget;
            if (const auto note = overflow_budget.Next(); note.log) {
                LOG_WARNING(HW_GPU,
                            "[CpuWriteBufferNotice] claim ring overflow: {} in the 600 frames before frame {} (window "
                            "#{} with overflows in this session; the drain scanned every page instead)",
                            claim_overflows, frame_tick, note.total);
            }
        }
        return;
    }
    const VideoCommon::BufferWriteStateKeeper::Counters kept = write_keeper->TakeCounters();
    if (self_mode) {
        const VideoCommon::Bw3SelfTotals self_totals =
            VideoCommon::TakeBw3SelfCounters(VideoCommon::SessionBw3SelfCounters());
        const u64 claim_overflows = write_states != nullptr ? write_states->TakeClaimOverflows() : 0;
        LOG_INFO(HW_GPU,
                 "[CpuWriteBufferNotice] self: frame={} self_take={} self_skip={} phase2a_fallbacks={} "
                 "fallback_metadata_locks={} same_list_fallback_drains={} locked_ask={} folded={} claim_overflows={} "
                 "render_flush_violations={}; lock takes={} empty releases={} releases that classified={} "
                 "pages classified={} put clean={} put quiet={} revoked={} release time={:.0f} us",
                 frame_tick, self_totals.self_take, self_totals.self_skip, self_totals.phase2a_fallbacks,
                 self_totals.fallback_metadata_locks, self_totals.same_list_fallback_drains, self_totals.locked_ask,
                 kept.folded, claim_overflows, self_totals.render_thread_flush_violations, kept.takes,
                 kept.empty_releases, kept.releases, kept.classified, kept.put_clean, kept.put_quiet, kept.revoked,
                 static_cast<double>(kept.release_ns) / 1e3);
        return;
    }
    LOG_INFO(HW_GPU,
             "[CpuWriteBufferNotice] verify: frame={} writes compared={} would take={} would skip={} would ask={} "
             "disagree={} (must be 0; {} in the session); lock takes={} empty releases={} releases that classified={} "
             "pages classified={} put clean={} put quiet={} revoked={} folded={} release time={:.0f} us",
             frame_tick, write_compare.writes, write_compare.take, write_compare.skip, write_compare.ask,
             write_compare.disagree, write_disagree_total + write_compare.disagree, kept.takes, kept.empty_releases,
             kept.releases, kept.classified, kept.put_clean, kept.put_quiet, kept.revoked, kept.folded,
             static_cast<double>(kept.release_ns) / 1e3);
    write_disagree_total += write_compare.disagree;
    write_compare = {};
}

template <class P>
VideoCommon::BufferWriteStates::State BufferCache<P>::ClassifyWritePage(void* context, u64 page_addr) {
    using State = VideoCommon::BufferWriteStates::State;
    BufferCache& self = *static_cast<BufferCache*>(context);
    VideoCommon::BufferPageFacts facts{};
    self.memory_tracker.PageWordBits(page_addr, facts);
    if (!self.write_keep_answered) {
        // Without keep_answered, ClassifyBufferPage can only produce State::Clean.
        if (self.HandleSnapMayHoldPageLocked(page_addr)) {
            return State::Ask;
        }
        if (!facts.has_words || facts.cpu || facts.gpu || facts.cached || facts.untracked) {
            return State::Ask;
        }
        if (!self.IsRegionRegistered(page_addr, DEVICE_PAGESIZE)) {
            return State::Ask;
        }
        if (self.gpu_written_lists && self.gpu_written_registry.MeetsListPages(page_addr, DEVICE_PAGESIZE)) {
            return State::Ask;
        }
        if (self.HasPendingDownloadInPage(page_addr)) {
            return State::Ask;
        }
        return State::Clean;
    }
    facts.registered = self.IsRegionRegistered(page_addr, DEVICE_PAGESIZE);
    if (facts.registered) {
        if (!facts.has_words) {
            return State::Ask;
        }
        const bool clean = !facts.cpu && !facts.gpu && !facts.cached && !facts.untracked;
        const bool quiet = facts.cpu && facts.untracked && !facts.cached;
        if (!clean && !quiet) {
            return State::Ask;
        }
    }
    facts.listed = self.gpu_written_lists && self.gpu_written_registry.MeetsListPages(page_addr, DEVICE_PAGESIZE);
    if (facts.listed) {
        return State::Ask;
    }
    facts.has_pending_download = self.HasPendingDownloadInPage(page_addr);
    if (facts.has_pending_download) {
        return State::Ask;
    }
    if (self.HandleSnapMayHoldPageLocked(page_addr)) {
        return State::Ask;
    }
    facts.keep_answered = true;
    facts.keep_may_hold = self.uniform_keep_pages != nullptr
                              ? self.uniform_keep_pages->MayHold(page_addr, DEVICE_PAGESIZE)
                              : self.kept_uniform_count != 0;
    return VideoCommon::ClassifyBufferPage(facts);
}

template <class P>
void BufferCache<P>::FoldWritePage(void* context, u64 page_addr) {
    // 10.143, the fold: the guest core's write, applied as OnCPUWrite applies one it does not hold (WriteMemory whole, so
    // the keeps, early_landed and the rest happen as today), with the tracker's count change of this write dropped: the
    // page's -1 was the core's.
    BufferCache& self = *static_cast<BufferCache*>(context);
    const VideoCommon::DropPageCountChanges drop;
    self.WriteMemory(page_addr, DEVICE_PAGESIZE);
}

template <class P>
bool BufferCache<P>::HeldWriteAnswerLocked(DAddr device_addr, u64 size) {
    // OnCPUWrite's question(s) in order, without effects. A list page is not asked: the mirror never holds one
    // (OnCPUWrite's list counter does not change the answer either).
    if (!IsRegionRegistered(device_addr, size)) {
        return false;
    }
    if (Core::Policy::Session().held_write_answer == Core::Policy::HeldWriteAnswer::Registered) {
        return true;
    }
    return memory_tracker.IsRegionGpuModified(device_addr, size);
}

template <class P>
std::optional<VideoCore::RasterizerDownloadArea> BufferCache<P>::GetFlushArea(DAddr device_addr,
                                                                              u64 size) {
    std::optional<VideoCore::RasterizerDownloadArea> area{};
    area.emplace();
    DAddr device_addr_start_aligned = Common::AlignDown(device_addr, Core::DEVICE_PAGESIZE);
    DAddr device_addr_end_aligned = Common::AlignUp(device_addr + size, Core::DEVICE_PAGESIZE);
    area->start_address = device_addr_start_aligned;
    area->end_address = device_addr_end_aligned;
    if (memory_tracker.IsRegionPreflushable(device_addr, size)) {
        area->preemtive = true;
        return area;
    };
    area->preemtive = !IsRegionGpuModified(device_addr_start_aligned,
                                           device_addr_end_aligned - device_addr_start_aligned);
    memory_tracker.MarkRegionAsPreflushable(device_addr_start_aligned,
                                            device_addr_end_aligned - device_addr_start_aligned);
    return area;
}

template <class P>
u64 BufferCache<P>::DownloadMemory(DAddr device_addr, u64 size) {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcDownloadMemory);
    u64 downloaded = 0;
    ForEachBufferInRange(device_addr, size, [&](BufferId, Buffer& buffer) {
        downloaded += DownloadBufferMemory(buffer, device_addr, size);
    });
    return downloaded;
}

template <class P>
u64 BufferCache<P>::DownloadMemoryForRead(DAddr device_addr, u64 size, DAddr required_addr, u64 required_size,
                                          bool force_sync) {
    const bool stats = VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                      VideoCommon::BackStatsSelection::Level::Medium);
    if constexpr (USE_MEMORY_MAPS) {
        if (force_sync) {
            // Defensive recovery path (docs/critical-path-study.md 10.224): InvalidateGPUCache() ran just before, so we
            // collect remaining GPU-modified bytes synchronously, wait for the host GPU outside LandingScope, then land
            // only non-CPU-overwritten bytes under LandingScope + WaitGatheringDone.
            ReadCopies copies;
            const u64 own = CollectReadCopiesKept(device_addr, size, copies);
            const u64 groups = LandReadCopiesGuarded(copies);
            last_read_download_tick = 0;
            if (stats) {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_flushes, 1);
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_buffer_groups, groups);
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_finishes, groups != 0 ? 1 : 0);
                if (own != 0) {
                    VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_downloads, 1);
                    VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_bytes, own);
                }
            }
            return own;
        }
        // docs/draw-path-plan.md 32.186 (a): one submission and one wait for the read and the pages read before, where
        // DownloadMemory per range waited once per buffer (10 to 26 Finish per read, 32.183). The same bytes as that:
        // each range and buffer is collected (and cleared) as DownloadBufferMemory does, the own range first.
        ReadCopies copies;
        if (read_back_early) {
            // docs/draw-path-plan.md 32.188 (trap-early): what the device already ran lands first (an early copy among
            // them serves the read with no copy of its own); trap-early-check compares the early bytes served here.
            LandDoneReadDownloads();
            if (read_back_check) {
                CheckEarlyLanded(device_addr, size);
            }
        }
        // docs/draw-path-plan.md 32.186 step 2 (trap-async): the same collection without clearing; landed by the reader.
        const auto collect = [&](DAddr start, u64 length) {
            if (read_back_early) {
                // 32.188: bytes an entry in flight brings fresh (an early copy, an earlier read's) are not copied again.
                read_downloads.ForEachFresh(
                    start, length, [&](DAddr lower, DAddr upper) { copies.taken.Add(lower, upper - lower); });
            }
            return read_back_async ? CollectReadCopiesKept(start, length, copies)
                                   : CollectReadCopies(start, length, copies);
        };
        const DAddr req_addr = required_size != 0 ? required_addr : device_addr;
        const u64 req_size = required_size != 0 ? required_size : size;
        if (read_back_early && req_size != 0) {
            // docs/critical-path-study.md 10.223 (D1-B1): claim only the reader's exact requested bytes rather than
            // the whole flush area, so sibling bytes of a larger area stay unrequired and are dropped under a guard.
            read_downloads.ClaimFresh(req_addr, req_size, [](DAddr, DAddr) {});
        }
        const u64 own = collect(device_addr, size);
        u64 before = 0;
        // EXP112 (adapted from Fritchii): when a guest read actually has to submit a GPU download
        // round-trip (`own != 0`), piggyback the contiguous GPU-modified page run around it (up to
        // EDEN_READ_RUN_KB, default 256 KiB) inside the same buffer so burst reads finish in one trip.
        static const u64 read_run_bytes = [] {
            const char* val = std::getenv("EDEN_READ_RUN_KB");
            const long long kb = (val != nullptr && *val != '\0') ? std::strtoll(val, nullptr, 10) : 256LL;
            const u64 bytes = kb > 0 ? static_cast<u64>(kb) * 1024ULL : 0ULL;
            LOG_INFO(HW_GPU, "[ReadRun] EDEN_READ_RUN_KB={} ({} KiB contiguous GPU-modified read-back)",
                     bytes >> 10, bytes >> 10);
            return bytes;
        }();
        if (own != 0 && read_run_bytes > Core::DEVICE_PAGESIZE && size < read_run_bytes) {
            const DAddr begin = Common::AlignDown(device_addr, Core::DEVICE_PAGESIZE);
            const DAddr end = Common::AlignUp(device_addr + size, Core::DEVICE_PAGESIZE);
            DAddr buf_begin = 0;
            DAddr buf_end = 0;
            ForEachBufferInRange(begin, Core::DEVICE_PAGESIZE, [&](BufferId, Buffer& buffer) {
                if (buf_end == 0) {
                    buf_begin = buffer.CpuAddr();
                    buf_end = buf_begin + buffer.SizeBytes();
                }
            });
            if (buf_end == 0) {
                ForEachBufferInRange(begin, end - begin, [&](BufferId, Buffer& buffer) {
                    if (buf_end == 0) {
                        buf_begin = buffer.CpuAddr();
                        buf_end = buf_begin + buffer.SizeBytes();
                    }
                });
            }
            if (buf_end > buf_begin) {
                const auto page_gpu_modified = [&](DAddr page) noexcept -> bool {
                    const DAddr lo = (std::max)(page, buf_begin);
                    const DAddr hi = (std::min)(page + Core::DEVICE_PAGESIZE, buf_end);
                    return lo < hi && gpu_modified_ranges.Intersects(lo, hi - lo);
                };
                DAddr run_begin = begin;
                DAddr run_end = end;
                while (run_end < buf_end && (run_end - run_begin) < read_run_bytes &&
                       page_gpu_modified(run_end)) {
                    run_end += Core::DEVICE_PAGESIZE;
                }
                while (run_begin > buf_begin && run_begin >= Core::DEVICE_PAGESIZE &&
                       (run_end - run_begin) < read_run_bytes &&
                       page_gpu_modified(run_begin - Core::DEVICE_PAGESIZE)) {
                    run_begin -= Core::DEVICE_PAGESIZE;
                }
                if (run_begin < begin) {
                    before += collect(run_begin, begin - run_begin);
                }
                if (run_end > end) {
                    before += collect(end, run_end - end);
                }
            }
        }
        if (download_cpu_read_ranges) {
            download_cpu_read_ranges = false;
            // Collected first: collecting takes the ranges out of gpu_modified_ranges while they are walked otherwise.
            boost::container::small_vector<std::pair<DAddr, u64>, 16> ranges;
            {
                std::scoped_lock cpu_read_lock{cpu_read_mutex};
                cpu_read_ranges.ForEach([&](DAddr lower, DAddr upper) {
                    gpu_modified_ranges.ForEachInRange(lower, upper - lower,
                                                       [&](DAddr start, DAddr end) { ranges.emplace_back(start, end - start); });
                });
            }
            for (const auto& [start, length] : ranges) {
                before += collect(start, length);
            }
        }
        u64 groups = 0;
        u64 finishes = 0;
        if (read_back_async) {
            // 32.188: the newest entry in flight over the read's own bytes, before this read's own entry.
            const auto served = read_back_early ? read_downloads.NewestOver(device_addr, size)
                                                : typename VideoCommon::ReadDownloads::Queue<Async_Buffer>::Newest{};
            if (read_back_early) {
                // Collected now, in flight with this read: no early copy of them later.
                copies.taken.ForEach([this](DAddr lower, DAddr upper) {
                    VideoCommon::LotCensus::NoteSub(VideoCommon::LotCensus::Lot::Early, !early_pending.Empty()); // EDEN_LOT_CENSUS (SB1)
                    early_pending.Subtract(lower, upper - lower);
                    SubtractFromLots(VideoCommon::DownloadLots::Kind::Early, lower, upper - lower); // SB2 rule 2
                });
            }
            last_read_download_tick = RecordReadDownload(copies, groups);
            if (read_back_early) {
                if (own != 0) {
                    if (stats) {
                        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_missed, 1);
                    }
                } else if (served.tick != 0 || served.side_value != 0) {
                    // Served by entries in flight: the reader waits for the newest over its bytes (its own entry, if
                    // the pages read before made one, is newer and lands them too).
                    if (last_read_download_tick == 0) {
                        if (served.side_value != 0) {
                            last_read_download_tick = VideoCommon::ReadDownloads::kSideTickBit | served.side_value;
                        } else {
                            last_read_download_tick = served.tick;
                            if constexpr (requires { runtime.SubmitForHostRead(); }) {
                                if (served.tick >= runtime.CurrentTick()) [[unlikely]] {
                                    // Not submitted yet (the hook that recorded it flushes after its locks; never expected
                                    // here): submitted now, so the reader's wait can end.
                                    (void)runtime.SubmitForHostRead();
                                    if (stats) {
                                        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_late_submits, 1);
                                    }
                                }
                            }
                        }
                    }
                    if (stats) {
                        VideoCommon::BackStats::Add(served.early
                                                        ? VideoCommon::BackStats::shared.read_early_served_in_flight
                                                        : VideoCommon::BackStats::shared.read_early_served_read_entry,
                                                    1);
                    }
                }
            }
        } else {
            groups = LandReadCopies(copies);
            finishes = groups != 0 ? 1 : 0;
        }
        if (stats) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_flushes, 1);
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_buffer_groups, groups);
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_finishes, finishes);
            if (own + before != 0) {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_downloads, 1);
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_bytes, own);
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_batch_bytes, before);
            }
        }
        return own + before;
    }
    (void)required_addr;
    (void)required_size;
    (void)force_sync;
    const u64 own = DownloadMemory(device_addr, size);
    u64 before = 0;
    if (download_cpu_read_ranges) {
        download_cpu_read_ranges = false;
        // Collected first: DownloadMemory takes the ranges out of gpu_modified_ranges while they are walked otherwise.
        boost::container::small_vector<std::pair<DAddr, u64>, 16> ranges;
        {
            std::scoped_lock cpu_read_lock{cpu_read_mutex};
            cpu_read_ranges.ForEach([&](DAddr lower, DAddr upper) {
                gpu_modified_ranges.ForEachInRange(lower, upper - lower,
                                                   [&](DAddr start, DAddr end) { ranges.emplace_back(start, end - start); });
            });
        }
        for (const auto& [start, length] : ranges) {
            before += DownloadMemory(start, length);
        }
    }
    if (stats && own + before != 0) {
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_downloads, 1);
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_bytes, own);
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_batch_bytes, before);
    }
    return own + before;
}

template <class P>
u64 BufferCache<P>::CollectReadCopies(DAddr device_addr, u64 size, ReadCopies& out) {
    // The collection of DownloadBufferMemory(buffer, device_addr, size) for each buffer DownloadMemory visits, line for
    // line (the same tracker walk over the whole range with each buffer's base), without its copy and wait.
    DrawSides::BufferCacheEntry(DrawSides::Site::BcDownloadMemory);
    u64 copied_bytes = 0;
    ForEachBufferInRange(device_addr, size, [&](BufferId buffer_id, Buffer& buffer) {
        memory_tracker.ForEachDownloadRangeAndClear(device_addr, size, [&](u64 device_addr_out, u64 range_size) {
            const DAddr buffer_addr = buffer.CpuAddr();
            const auto add_download = [&](DAddr start, DAddr end) {
                const u64 new_size = end - start;
                out.copies.push_back(ReadCopy{
                    .buffer_id = buffer_id,
                    .copy = BufferCopy{.src_offset = start - buffer_addr, .dst_offset = out.total_size_bytes,
                                       .size = new_size},
                });
                // Align up to avoid cache conflicts, as DownloadBufferMemory
                out.total_size_bytes += Common::AlignUp(new_size, 64);
                copied_bytes += new_size;
            };
            gpu_modified_ranges.ForEachInRange(device_addr_out, range_size, add_download);
            ClearDownload(device_addr_out, range_size, VideoCommon::LotCensus::ClearSite::CollectReadCopies);
            gpu_modified_ranges.Subtract(device_addr_out, range_size);
            InvalidateWrittenMarkMemo();
        });
    });
    return copied_bytes;
}

template <class P>
u64 BufferCache<P>::LandReadCopies(ReadCopies& copies) {
    if (copies.copies.empty()) {
        return 0;
    }
    auto download_staging = runtime.DownloadStagingBuffer(copies.total_size_bytes);
    // One CopyBuffer per run of copies from one buffer (the collection visits a buffer's copies in a row).
    u64 groups = 0;
    for (size_t first = 0; first < copies.copies.size();) {
        size_t end = first;
        const BufferId buffer_id = copies.copies[first].buffer_id;
        boost::container::small_vector<BufferCopy, 4> run;
        Buffer& buffer = slot_buffers[buffer_id];
        while (end < copies.copies.size() && copies.copies[end].buffer_id == buffer_id) {
            BufferCopy copy = copies.copies[end].copy;
            copy.dst_offset += download_staging.offset;
            buffer.MarkUsage(copy.src_offset, copy.size);
            run.push_back(copy);
            ++end;
        }
        if constexpr (requires { runtime.CopyBufferToDownload(download_staging.buffer, buffer, std::span<BufferCopy>(run.data(), run.size())); }) {
            runtime.CopyBufferToDownload(download_staging.buffer, buffer, std::span<BufferCopy>(run.data(), run.size()));
        } else {
            runtime.CopyBuffer(download_staging.buffer, buffer, std::span<BufferCopy>(run.data(), run.size()), true);
        }
        ++groups;
        first = end;
    }
    const u8* const mapped_memory = VideoCommon::ReadDownload(runtime, download_staging, [&] {
        // docs/draw-path-plan.md 32.186: inside a guest read's operation (statistics only), the host GPU wait.
        if (u64* const host_ticks = VideoCommon::BackStats::read_host_ticks; host_ticks != nullptr) [[unlikely]] {
            const u64 start = VideoCommon::BackStats::Stamp();
            runtime.Finish();
            *host_ticks += VideoCommon::BackStats::Stamp() - start;
        } else {
            runtime.Finish();
        }
    }).data();
    for (const ReadCopy& entry : copies.copies) {
        const DAddr copy_device_addr = slot_buffers[entry.buffer_id].CpuAddr() + entry.copy.src_offset;
        device_memory.WriteBlockUnsafe(copy_device_addr, mapped_memory + entry.copy.dst_offset, entry.copy.size);
        NoteGuestWrite(copy_device_addr, entry.copy.size);
    }
    return groups;
}

template <class P>
u64 BufferCache<P>::LandReadCopiesGuarded(ReadCopies& copies) {
    if (copies.copies.empty()) {
        return 0;
    }
    auto download_staging = runtime.DownloadStagingBuffer(copies.total_size_bytes);
    u64 groups = 0;
    for (size_t first = 0; first < copies.copies.size();) {
        size_t end = first;
        const BufferId buffer_id = copies.copies[first].buffer_id;
        boost::container::small_vector<BufferCopy, 4> run;
        Buffer& buffer = slot_buffers[buffer_id];
        while (end < copies.copies.size() && copies.copies[end].buffer_id == buffer_id) {
            BufferCopy copy = copies.copies[end].copy;
            copy.dst_offset += download_staging.offset;
            buffer.MarkUsage(copy.src_offset, copy.size);
            run.push_back(copy);
            ++end;
        }
        if constexpr (requires { runtime.CopyBufferToDownload(download_staging.buffer, buffer, std::span<BufferCopy>(run.data(), run.size())); }) {
            runtime.CopyBufferToDownload(download_staging.buffer, buffer, std::span<BufferCopy>(run.data(), run.size()));
        } else {
            runtime.CopyBuffer(download_staging.buffer, buffer, std::span<BufferCopy>(run.data(), run.size()), true);
        }
        ++groups;
        first = end;
    }
    const u8* const mapped_memory = VideoCommon::ReadDownload(runtime, download_staging, [&] {
        // Host GPU wait runs OUTSIDE LandingScope so guest CPU writes are never stalled on the GPU.
        if (u64* const host_ticks = VideoCommon::BackStats::read_host_ticks; host_ticks != nullptr) [[unlikely]] {
            const u64 start = VideoCommon::BackStats::Stamp();
            runtime.Finish();
            *host_ticks += VideoCommon::BackStats::Stamp() - start;
        } else {
            runtime.Finish();
        }
    }).data();
    namespace RD = VideoCommon::ReadDownloads;
    auto& registry = Core::SessionDirtyGuardRegistry();
    boost::container::small_vector<std::pair<DAddr, u64>, 16> held;
    {
        const Core::LandingWriteGate::LandingScope landing_guard{Core::SessionLandingWriteGate()};
        for (;;) {
            held.clear();
            if (registry.GatheringApplies() != 0) {
                registry.WaitGatheringDone();
                continue;
            }
            registry.ForEach([&](u64, size_t, const Core::GPUDirtyMemoryManager& manager) {
                manager.ForEachHeld([&held](PAddr addr, size_t size) { held.emplace_back(addr, size); });
            });
            if (registry.SnapshotApplying([&held](DAddr addr, u64 size) { held.emplace_back(addr, size); }) == 0) {
                break;
            }
            registry.WaitGatheringDone();
        }
        const std::vector<RD::HeldRange> merged = RD::MergeHeld(held);
        for (const ReadCopy& entry : copies.copies) {
            const DAddr copy_device_addr = slot_buffers[entry.buffer_id].CpuAddr() + entry.copy.src_offset;
            const DAddr copy_end = copy_device_addr + entry.copy.size;
            RD::SplitByHeld(copy_device_addr, copy_end, merged, [&](DAddr piece_lower, DAddr piece_upper, bool is_held) {
                if (!is_held) {
                    device_memory.WriteBlockUnsafe(
                        piece_lower, mapped_memory + entry.copy.dst_offset + (piece_lower - copy_device_addr),
                        piece_upper - piece_lower);
                    NoteGuestWrite(piece_lower, piece_upper - piece_lower);
                }
            });
        }
    }
    for (const ReadCopy& entry : copies.copies) {
        const DAddr copy_device_addr = slot_buffers[entry.buffer_id].CpuAddr() + entry.copy.src_offset;
        ClearDownload(copy_device_addr, entry.copy.size, VideoCommon::LotCensus::ClearSite::CollectReadCopies);
        gpu_modified_ranges.Subtract(copy_device_addr, entry.copy.size);
    }
    if (!copies.copies.empty()) {
        InvalidateWrittenMarkMemo();
    }
    return groups;
}

template <class P>
u64 BufferCache<P>::CollectReadCopiesKept(DAddr device_addr, u64 size, ReadCopies& out) {
    // docs/draw-path-plan.md 32.186 step 2 (trap-async): the bytes CollectReadCopies takes, but the tracking stays (as
    // CommitAsyncFlushesHigh leaves it): the GPU-modified ranges drop them when they land. Each buffer's walk is clamped
    // to the buffer; bytes an earlier range of this read took are left out.
    DrawSides::BufferCacheEntry(DrawSides::Site::BcDownloadMemory);
    u64 copied_bytes = 0;
    const auto add = [&](BufferId buffer_id, DAddr buffer_addr, DAddr start, DAddr end) {
        out.copies.push_back(ReadCopy{
            .buffer_id = buffer_id,
            .copy = BufferCopy{.src_offset = start - buffer_addr, .dst_offset = out.total_size_bytes, .size = end - start},
        });
        out.total_size_bytes += Common::AlignUp(end - start, 64);
        out.taken.Add(start, end - start);
        copied_bytes += end - start;
    };
    ForEachBufferInRange(device_addr, size, [&](BufferId buffer_id, Buffer& buffer) {
        const DAddr buffer_addr = buffer.CpuAddr();
        const DAddr begin = (std::max)(device_addr, buffer_addr);
        const DAddr end = (std::min)(device_addr + size, buffer_addr + buffer.SizeBytes());
        if (begin >= end) {
            return;
        }
        boost::container::small_vector<std::pair<DAddr, DAddr>, 8> pieces;
        memory_tracker.ForEachDownloadRange(begin, end - begin, false, [&](u64 run_addr, u64 run_size) {
            gpu_modified_ranges.ForEachInRange(run_addr, run_size, [&](DAddr start, DAddr stop) {
                // Without what is already taken (collected first: `taken` grows below).
                DAddr next = start;
                out.taken.ForEachInRange(start, stop - start, [&](DAddr lower, DAddr upper) {
                    if (lower > next) {
                        pieces.emplace_back(next, lower);
                    }
                    next = (std::max)(next, upper);
                });
                if (next < stop) {
                    pieces.emplace_back(next, stop);
                }
            });
        });
        for (const auto& [start, stop] : pieces) {
            add(buffer_id, buffer_addr, start, stop);
        }
    });
    // The copies taken at fences there are older: they must not land after these (ClearDownload without its own effect
    // on the read downloads in flight, whose readers still land theirs, older first).
    if (VideoCommon::LotCensus::Enabled()) [[unlikely]] {
        // EDEN_LOT_CENSUS (SB1): the same subtraction as ClearDownload's, made directly (no caller of ClearDownload).
        VideoCommon::LotCensus::NoteClear(VideoCommon::LotCensus::ClearSite::Kept,
                                          !uncommitted_gpu_modified_ranges.Empty() || !committed_gpu_modified_ranges.empty());
        VideoCommon::LotCensus::NoteSub(VideoCommon::LotCensus::Lot::InFlight, !async_downloads.Empty());
    }
    fence_rewrites.Dropped(device_addr, size); // SB2-B2: no fence copy lands here any more
    async_downloads.DeleteAll(device_addr, size);
    uncommitted_gpu_modified_ranges.Subtract(device_addr, size);
    SubtractFromLots(VideoCommon::DownloadLots::Kind::Download, device_addr, size); // SB2 rule 2
    for (auto& interval_set : committed_gpu_modified_ranges) {
        interval_set.Subtract(device_addr, size);
    }
    return copied_bytes;
}

template <class P>
u64 BufferCache<P>::RecordReadDownload(ReadCopies& copies, u64& groups, bool early) {
    groups = 0;
    if constexpr (!IS_OPENGL && USE_MEMORY_MAPS) {
        if (copies.copies.empty()) {
            return 0;
        }
        VideoCommon::ReadDownloads::Entry<Async_Buffer> entry;
        entry.staging = runtime.DownloadStagingBuffer(copies.total_size_bytes, true);
        entry.staging_bytes = copies.total_size_bytes;
        entry.early = early;

        static const bool read_side_early = [] {
            const char* val = std::getenv("EDEN_READ_SIDE_EARLY");
            const bool on = val == nullptr || val[0] != '0';
            LOG_INFO(HW_GPU, "[SideQueue] EDEN_READ_SIDE_EARLY={} (allow early readbacks on SideQueue)",
                     on ? "on" : "off");
            return on;
        }();
        bool do_side = false;
        bool do_main = true;
        u64 side_writer_tick = 0;
        if constexpr (requires { runtime.SideCopyReady(); }) {
            if (side_copy_mode >= 1 && (!early || read_side_early)) {
                const u64 current_tick = runtime.CurrentTick();
                u64 wtick = 0;
                if (!FindNewestWriterTick(copies, wtick)) {
                    ++side_copy_counters.main_no_mark;
                } else if (wtick >= current_tick) {
                    ++side_copy_counters.main_open_tick;
                } else if (wtick > runtime.QueueSubmittedTick()) {
                    ++side_copy_counters.main_not_queued;
                } else if (runtime.SideCopyReady()) {
                    do_side = true;
                    side_writer_tick = wtick;
                    do_main = (side_copy_mode == 2);
                } else {
                    ++side_copy_counters.main_other;
                }
            }
        }

        std::optional<Async_Buffer> verify_staging;
        if (do_side && side_copy_mode == 2) {
            verify_staging = runtime.DownloadStagingBuffer(copies.total_size_bytes, true);
        }

        boost::container::small_vector<typename P::Runtime::SideCopyRegion, 8> side_regions;
        for (size_t first = 0; first < copies.copies.size();) {
            size_t end = first;
            const BufferId buffer_id = copies.copies[first].buffer_id;
            boost::container::small_vector<BufferCopy, 4> run;
            Buffer& buffer = slot_buffers[buffer_id];
            while (end < copies.copies.size() && copies.copies[end].buffer_id == buffer_id) {
                BufferCopy copy = copies.copies[end].copy;
                const u64 rel_dst = copy.dst_offset;
                entry.AddCopy(buffer.CpuAddr() + copy.src_offset, copy.dst_offset, copy.size);
                copy.dst_offset += entry.staging.offset;
                buffer.MarkUsage(copy.src_offset, copy.size);
                if (do_main) {
                    run.push_back(copy);
                }
                if constexpr (requires { runtime.SideCopyReady(); }) {
                    if (do_side) {
                        const Async_Buffer& target = verify_staging ? *verify_staging : entry.staging;
                        side_regions.push_back({
                            .src = buffer.Handle(),
                            .dst = target.buffer,
                            .src_offset = copy.src_offset,
                            .dst_offset = target.offset + rel_dst,
                            .size = copy.size,
                        });
                    }
                }
                ++end;
            }
            if (do_main) {
                if constexpr (requires { runtime.CopyBufferToDownload(entry.staging.buffer, buffer, std::span<BufferCopy>(run.data(), run.size())); }) {
                    runtime.CopyBufferToDownload(entry.staging.buffer, buffer, std::span<BufferCopy>(run.data(), run.size()));
                } else {
                    runtime.CopyBuffer(entry.staging.buffer, buffer, std::span<BufferCopy>(run.data(), run.size()), true);
                }
                ++groups;
            }
            first = end;
        }
        if (download_lots_positional && !lot_ring.Empty()) [[unlikely]] {
            const u64 position = LotSeat().position;
            u64 later = 0;
            for (const VideoCommon::ReadDownloads::Copy& copy : entry.copies) {
                later += ForEachLaterWrite(position, copy.addr, copy.size, [&entry](DAddr lower, DAddr upper) {
                    entry.clean.Subtract(lower, upper - lower);
                });
            }
            if (later != 0 && VideoCommon::BackStats::Enabled()) {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.download_lots_later_bytes, later);
            }
        }
        u64 side_value = 0;
        if constexpr (requires { runtime.SideCopyReady(); }) {
            if (do_side) {
                side_value = runtime.SideCopy(side_writer_tick, side_regions);
                if (side_value != 0) {
                    ++side_copy_counters.side_submitted;
                    entry.side_value = side_value;
                    if (verify_staging) {
                        entry.verify_side = true;
                        entry.verify_staging = *verify_staging;
                    }
                } else {
                    ++side_copy_counters.main_other;
                    if (verify_staging) {
                        async_buffers_death_ring.emplace_back(*verify_staging);
                    }
                    if (!do_main) {
                        // Side submit refused (e.g. main_tick not yet submitted): record on main queue.
                        for (size_t first = 0; first < copies.copies.size();) {
                            size_t end = first;
                            const BufferId buffer_id = copies.copies[first].buffer_id;
                            boost::container::small_vector<BufferCopy, 4> run;
                            Buffer& buffer = slot_buffers[buffer_id];
                            while (end < copies.copies.size() && copies.copies[end].buffer_id == buffer_id) {
                                BufferCopy copy = copies.copies[end].copy;
                                copy.dst_offset += entry.staging.offset;
                                run.push_back(copy);
                                ++end;
                            }
                            if constexpr (requires { runtime.CopyBufferToDownload(entry.staging.buffer, buffer, std::span<BufferCopy>(run.data(), run.size())); }) {
                                runtime.CopyBufferToDownload(entry.staging.buffer, buffer,
                                                             std::span<BufferCopy>(run.data(), run.size()));
                            } else {
                                runtime.CopyBuffer(entry.staging.buffer, buffer,
                                                   std::span<BufferCopy>(run.data(), run.size()), true);
                            }
                            ++groups;
                            first = end;
                        }
                        do_main = true;
                    }
                }
            }
            if (side_copy_mode >= 1 && (!early || read_side_early)) {
                const u64 total_ops = side_copy_counters.side_submitted + side_copy_counters.main_open_tick +
                                      side_copy_counters.main_not_queued + side_copy_counters.main_no_mark +
                                      side_copy_counters.main_other;
                if (total_ops == 1 || (total_ops != 0 && (total_ops & 16383) == 0)) {
                    LOG_INFO(HW_GPU,
                             "[SideQueue] mode={} side={} main_open={} main_not_queued={} main_no_mark={} main_other={} verify_ok={} verify_mismatches={}",
                             side_copy_mode, side_copy_counters.side_submitted, side_copy_counters.main_open_tick,
                             side_copy_counters.main_not_queued, side_copy_counters.main_no_mark,
                             side_copy_counters.main_other, side_copy_counters.verify_ok,
                             side_copy_counters.verify_mismatches);
                }
            }
        }
        const bool side_only = side_value != 0 && !entry.verify_side;
        entry.tick = side_only ? runtime.CurrentTick()
                               : (early ? runtime.CurrentTick() : runtime.SubmitForHostRead());
        const u64 tick = side_only ? (VideoCommon::ReadDownloads::kSideTickBit | side_value) : entry.tick;
        const u64 staging_bytes = entry.staging_bytes;
        InvalidateWrittenMarkMemo();
        if (!read_downloads.Push(entry)) [[unlikely]] {
            static Common::LogBudget budget{8};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(HW_GPU, "[ReadBack] read download tick {} below the newest in flight {}; landed at once; {} in "
                                  "this session", entry.tick, read_downloads.NewestTick(), note.total);
            }
            if (side_only) {
                if constexpr (requires { runtime.WaitSideCopy(side_value); }) {
                    runtime.WaitSideCopy(side_value);
                }
            } else {
                if (early) {
                    (void)runtime.SubmitForHostRead();
                }
                runtime.WaitForHostRead(entry.tick);
            }
            read_download_staging_bytes += staging_bytes;
            LandReadDownload(entry);
            return 0;
        }
        read_download_staging_bytes += staging_bytes;
        if (read_back_early && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                               VideoCommon::BackStatsSelection::Level::Medium)) {
            VideoCommon::BackStats::Max(VideoCommon::BackStats::shared.read_back_staging_max, read_download_staging_bytes);
            VideoCommon::BackStats::Max(VideoCommon::BackStats::shared.read_back_entries_max, read_downloads.Size());
        }
        return tick;
    } else {
        return 0;
    }
}

template <class P>
void BufferCache<P>::VerifySideEntry(VideoCommon::ReadDownloads::Entry<Async_Buffer>& entry) {
    if constexpr (!IS_OPENGL && USE_MEMORY_MAPS) {
        if (!entry.verify_side) {
            return;
        }
        if constexpr (requires { runtime.WaitSideCopy(entry.side_value); }) {
            runtime.WaitSideCopy(entry.side_value);
        }
        const u8* const main_base = VideoCommon::ReadDownload(runtime, entry.staging, [] {}).data();
        const u8* const side_base = VideoCommon::ReadDownload(runtime, entry.verify_staging, [] {}).data();
        bool differed = false;
        for (const VideoCommon::ReadDownloads::Copy& c : entry.copies) {
            if (std::memcmp(main_base + c.offset, side_base + c.offset, c.size) != 0) {
                differed = true;
                ++side_copy_counters.verify_mismatches;
                static Common::LogBudget budget{16};
                if (const auto note = budget.Next(); note.log) {
                    LOG_ERROR(HW_GPU, "[SideQueue] VERIFY MISMATCH: addr={:#x} size={} side_val={} tick={} ({} so far)",
                              c.addr, c.size, entry.side_value, entry.tick, note.total);
                }
                break;
            }
        }
        if (!differed) {
            ++side_copy_counters.verify_ok;
        }
        async_buffers_death_ring.emplace_back(entry.verify_staging);
        entry.verify_side = false;
    }
}

template <class P>
void BufferCache<P>::LandReadDownload(VideoCommon::ReadDownloads::Entry<Async_Buffer>& entry) {
    if constexpr (!IS_OPENGL && USE_MEMORY_MAPS) {
        // The device reached the entry's tick (the reader waited for it, or a later one).
        const u8* const base = VideoCommon::ReadDownload(runtime, entry.staging, [] {}).data();
        // docs/draw-path-plan.md 32.216 (D1), docs/critical-path-study.md 10.37.3, 10.42, 10.47 and 10.50: the CPU writes still
        // held when the entry lands. A landing outside the sync operation (the reader, TickFrame) does not apply them first, so
        // its older bytes would go over the guest's newer ones. Always asked (about 23 to 145 landings a second: four
        // uncontended guards, twice, under the cache's mutex; a manager's guard is a leaf, no Gather callback runs under it).
        // Three windows, each counted (AGENTS.md 5.1; 10.222 and 10.223):
        //  - a write held when ForEachHeld looks, OR already published by an in-flight InvalidateGPUCache (SnapshotApplying):
        //    an early entry is dropped whole unless claimed (`entry.required` lands skipping `held`), any other landing skips
        //    those bytes (VideoCommon::ReadDownloads::LandGuarded);
        //  - an unlisted mid-Gather (GatheringApplies() > 0 around the snapshot, ranges not yet published into `held`): an
        //    early entry is dropped whole (even if claimed, bumping dropped_required_epoch so the reader retries outside the
        //    mutex); any other landing goes on and is counted (its reader waits for the bytes);
        //  - a write that arrives while the bytes are written (the guest's cores are not stopped): a check after the landing
        //    (ReadDownloads::CheckAfterLanding): `raced after check` when a written piece now lies over a held/applying write,
        //    `gather during landing` when a Gather began meanwhile (it may have taken a write, crossed or not). Either way an
        //    early entry's bytes do not enter `early_landed`.
        const bool stats = VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                          VideoCommon::BackStatsSelection::Level::Medium);
        namespace RD = VideoCommon::ReadDownloads;
        auto& registry = Core::SessionDirtyGuardRegistry();
        boost::container::small_vector<std::pair<DAddr, u64>, 16> held;
        boost::container::small_vector<std::pair<DAddr, u64>, 16> written;
        RD::LandedChecked landed;
        {
            const Core::LandingWriteGate::LandingScope landing_guard{Core::SessionLandingWriteGate()};
            u64 epoch_before = 0;
            for (;;) {
                held.clear();
                epoch_before = 0;
                if (registry.GatheringApplies() != 0) {
                    registry.WaitGatheringDone();
                    continue;
                }
                registry.ForEach([&](u64, size_t, const Core::GPUDirtyMemoryManager& manager) {
                    epoch_before += manager.GatherEpoch();
                    manager.ForEachHeld([&held](PAddr addr, size_t size) { held.emplace_back(addr, size); });
                });
                if (registry.SnapshotApplying([&held](DAddr addr, u64 size) { held.emplace_back(addr, size); }) == 0) {
                    break;
                }
                registry.WaitGatheringDone();
            }
            landed = RD::LandObserved(
                entry, held, /*pending_apply=*/false, epoch_before, written,
                [&](DAddr addr, u64 offset, u64 length) {
                    device_memory.WriteBlockUnsafe(addr, base + offset, length);
                    NoteGuestWrite(addr, length);
                },
                [&](DAddr addr, u64 length) {
                    gpu_modified_ranges.Subtract(addr, length);
                    InvalidateWrittenMarkMemo();
                    if (entry.early) {
                        // docs/draw-path-plan.md 32.188: in guest memory as the GPU has them, until a write takes them.
                        early_landed.Add(addr, length);
                    }
                    if (write_keeper) {
                        write_keeper->NoteChanged(addr, length);
                    }
                },
                [&] {
                    RD::PostState<boost::container::small_vector<std::pair<DAddr, u64>, 16>> after;
                    registry.ForEach([&](u64, size_t, const Core::GPUDirtyMemoryManager& manager) {
                        after.epoch += manager.GatherEpoch();
                        manager.ForEachHeld([&after](PAddr addr, size_t size) { after.held.emplace_back(addr, size); });
                    });
                    after.pending = registry.SnapshotApplying([&after](DAddr addr, u64 size) {
                        after.held.emplace_back(addr, size);
                    });
                    return after;
                },
                [&](DAddr addr, u64 length) {
                    // Not declared whole: a read of these bytes does not take them for what the GPU wrote (no comparison).
                    early_landed.Subtract(addr, length);
                });
        }
        if (landed.landing.dropped_required) {
            ++dropped_required_epoch;
        }
        if (landed.landing.landed_required_only) {
            entry.required.ForEach([this](DAddr lower, DAddr upper) { early_landed.Subtract(lower, upper - lower); });
        }
        if (entry.verify_side) [[unlikely]] {
            VerifySideEntry(entry);
        }
        async_buffers_death_ring.emplace_back(entry.staging);
        read_download_staging_bytes -= (std::min)(read_download_staging_bytes, entry.staging_bytes);
        ReportReadLanding(entry, landed, stats);
    }
}

template <class P>
void BufferCache<P>::ReportReadLanding(const VideoCommon::ReadDownloads::Entry<Async_Buffer>& entry,
                                       const VideoCommon::ReadDownloads::LandedChecked& landed, bool stats) {
    // What a landing did, counted and said (the entry landing and read_landing=batch alike).
    namespace RD = VideoCommon::ReadDownloads;
    const RD::GuardedLanding& landing = landed.landing;
    const RD::PostLandCheck& check = landed.check;
    if (landing.dropped) [[unlikely]] {
        // Counted always (nothing is discarded silently, AGENTS.md 5.1); the entry left read_downloads when it was
        // popped and no range of it was cleaned, so the next read finds nothing fresh and the bytes stay GPU-modified.
        if (landing.dropped_for_batch) {
            // read_landing=batch (critical-path-study 10.163 LR1): no byte of its own over a held write; another entry of
            // its batch marked the batch.
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_dropped_for_batch, 1);
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_dropped_for_batch_bytes,
                                        landing.dropped_bytes);
            static Common::LogBudget batch_budget{4};
            if (const auto note = batch_budget.Next(); note.log) {
                LOG_WARNING(HW_GPU,
                            "[ReadBack] an early download (tick {}) dropped: {} bytes, none over a CPU write held, but "
                            "another download of its batch lay over one (read_landing=batch, critical-path-study 10.163 "
                            "LR1); they stay GPU-modified for a read's sync operation; {} in this session",
                            entry.tick, landing.dropped_bytes, note.total);
            }
            return;
        }
        if (landing.dropped_pending_apply) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_dropped_pending_apply, 1);
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_dropped_pending_apply_bytes,
                                        landing.dropped_bytes);
            static Common::LogBudget pending_budget{4};
            if (const auto note = pending_budget.Next(); note.log) {
                LOG_WARNING(HW_GPU,
                            "[ReadBack] an early download (tick {}) dropped: {} bytes, while writes a Gather took were "
                            "not applied to the caches yet; they stay GPU-modified for a read's sync operation "
                            "(critical-path-study 10.47 D1); {} in this session",
                            entry.tick, landing.dropped_bytes, note.total);
            }
            return;
        }
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_dropped_over_held, 1);
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_dropped_over_held_bytes,
                                    landing.dropped_bytes);
        static Common::LogBudget budget{4};
        if (const auto note = budget.Next(); note.log) {
            LOG_WARNING(HW_GPU,
                        "[ReadBack] an early download (tick {}) dropped: {} of its {} bytes lie over CPU writes "
                        "still held, the first at {:#x}; they stay GPU-modified for a read's sync operation "
                        "(draw-path-plan 32.216 D1); {} in this session",
                        entry.tick, landing.over_held, landing.dropped_bytes, landing.first_over_held, note.total);
        }
        return;
    }
    if (landing.landed_required_only && landing.dropped_bytes != 0) [[unlikely]] {
        // Count the unrequired early bytes left GPU-modified when only a waiting reader's claimed slice landed (D1/LR1).
        if (landing.landed_pending_apply) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_dropped_pending_apply, 1);
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_dropped_pending_apply_bytes,
                                        landing.dropped_bytes);
        } else if (landing.dropped_for_batch) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_dropped_for_batch, 1);
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_dropped_for_batch_bytes,
                                        landing.dropped_bytes);
        } else {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_dropped_over_held, 1);
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_dropped_over_held_bytes,
                                        landing.dropped_bytes);
        }
    }
    if (landing.landed_pending_apply) [[unlikely]] {
        // Not an early entry (it cannot be dropped: its reader waits for the bytes): landed while writes a Gather took
        // were not applied, so it may have put older bytes over newer ones.
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_landed_pending_apply, 1);
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_landed_pending_apply_bytes, landing.written);
        static Common::LogBudget pending_budget{4};
        if (const auto note = pending_budget.Next(); note.log) {
            LOG_WARNING(HW_GPU,
                        "[ReadBack] a read download (tick {}) landed {} bytes while writes a Gather took were not "
                        "applied to the caches yet: it may have put older bytes over the guest's newer ones "
                        "(critical-path-study 10.47 D1); {} in this session",
                        entry.tick, landing.written, note.total);
        }
    }
    if (check.raced) [[unlikely]] {
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_raced_after_check, 1);
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_raced_after_check_bytes, check.raced_bytes);
        static Common::LogBudget raced_budget{4};
        if (const auto note = raced_budget.Next(); note.log) {
            LOG_WARNING(HW_GPU,
                        "[ReadBack] a read download (tick {}, {}) landed {} bytes and {} of them now lie over CPU "
                        "writes that arrived during the landing: the guest's newer bytes may be under the GPU's "
                        "(critical-path-study 10.47 D1); {} in this session",
                        entry.tick, entry.early ? "early" : "a read's", landing.written, check.raced_bytes, note.total);
        }
    }
    if (check.gather_during) [[unlikely]] {
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_gather_during, 1);
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_gather_during_bytes, landing.written);
        static Common::LogBudget gather_budget{4};
        if (const auto note = gather_budget.Next(); note.log) {
            LOG_WARNING(HW_GPU,
                        "[ReadBack] a read download (tick {}, {}) landed {} bytes while a Gather ran: a write it took "
                        "may have been under them, crossed or not (critical-path-study 10.47 D1); {} in this session",
                        entry.tick, entry.early ? "early" : "a read's", landing.written, note.total);
        }
    }
    if (stats) {
        VideoCommon::BackStats::Add(entry.early ? VideoCommon::BackStats::shared.read_early_landed_bytes
                                                : VideoCommon::BackStats::shared.read_back_landed_bytes,
                                    landing.written);
    }
    if (landing.over_held != 0) [[unlikely]] {
        // A read's landing (FinishRead): another thread wrote while the device ran. The held bytes were skipped.
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_landed_over_held, 1);
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_landed_over_held_bytes,
                                    landing.over_held);
        static Common::LogBudget budget{4};
        if (const auto note = budget.Next(); note.log) {
            LOG_WARNING(HW_GPU,
                        "[ReadBack] a read download (tick {}, {}) skipped {} bytes over CPU writes still held, "
                        "the first at {:#x}: the guest's newer bytes there were kept (draw-path-plan 32.216 D1); "
                        "{} in this session",
                        entry.tick, entry.early ? "early" : "a read's", landing.over_held, landing.first_over_held,
                        note.total);
        }
    }
}

template <class P>
void BufferCache<P>::LandReadDownloadBatch(std::span<VideoCommon::ReadDownloads::Entry<Async_Buffer>> entries) {
    if constexpr (!IS_OPENGL && USE_MEMORY_MAPS) {
        if (entries.empty()) {
            return;
        }
        // docs/critical-path-study.md 10.163 item 2 (LR1, read_landing=batch): LandReadDownload with the photos of the CPU
        // writes held taken once for every entry the call popped (ReadDownloads::LandBatchObserved), not twice per entry:
        // each photo walks every held write of every manager, under this cache's mutex, on the thread that lands. Same
        // lock, same thread, no new wait: the same reads of the registry (PendingApplies around the first ForEachHeld,
        // once after the second), fewer of them. The three windows of LandReadDownload hold for the batch as a whole.
        const bool stats = VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                          VideoCommon::BackStatsSelection::Level::Medium);
        const u64 batch_start = stats ? VideoCommon::BackStats::Stamp() : 0;
        namespace RD = VideoCommon::ReadDownloads;
        using Held = std::vector<std::pair<DAddr, u64>>;
        auto& registry = Core::SessionDirtyGuardRegistry();
        // The device reached every entry's tick (the reader waited for the newest, or HostReadDoneTick said so).
        boost::container::small_vector<const u8*, 16> bases;
        DAddr batch_min = (std::numeric_limits<DAddr>::max)();
        DAddr batch_max = 0;
        for (const RD::Entry<Async_Buffer>& entry : entries) {
            bases.push_back(VideoCommon::ReadDownload(runtime, entry.staging, [] {}).data());
            for (const RD::Copy& copy : entry.copies) {
                if (copy.size == 0) {
                    continue;
                }
                batch_min = (std::min)(batch_min, copy.addr);
                const DAddr end = copy.size > (std::numeric_limits<DAddr>::max)() - copy.addr
                                      ? (std::numeric_limits<DAddr>::max)()
                                      : copy.addr + copy.size;
                batch_max = (std::max)(batch_max, end);
            }
        }
        const auto overlaps_batch = [batch_min, batch_max](DAddr addr, u64 size) noexcept {
            if (size == 0 || batch_min >= batch_max) {
                return false;
            }
            const DAddr end = size > (std::numeric_limits<DAddr>::max)() - addr
                                  ? (std::numeric_limits<DAddr>::max)()
                                  : addr + size;
            return addr < batch_max && batch_min < end;
        };
        RD::BatchLanding batch;
        {
            const Core::LandingWriteGate::LandingScope landing_guard{Core::SessionLandingWriteGate()};
            batch = RD::LandBatchObserved(
                std::span<const RD::Entry<Async_Buffer>>(entries.data(), entries.size()),
                [&] {
                    RD::PostState<Held> before;
                    for (;;) {
                        before.held.clear();
                        before.epoch = 0;
                        if (registry.GatheringApplies() != 0) {
                            registry.WaitGatheringDone();
                            continue;
                        }
                        registry.ForEach([&](u64, size_t, const Core::GPUDirtyMemoryManager& manager) {
                            before.epoch += manager.GatherEpoch();
                            manager.ForEachHeld([&](PAddr addr, size_t size) {
                                if (overlaps_batch(addr, size)) {
                                    before.held.emplace_back(addr, size);
                                }
                            });
                        });
                        if (registry.SnapshotApplying([&](DAddr addr, u64 size) {
                                if (overlaps_batch(addr, size)) {
                                    before.held.emplace_back(addr, size);
                                }
                            }) == 0) {
                            break;
                        }
                        registry.WaitGatheringDone();
                    }
                    before.pending = 0;
                    return before;
                },
                [&](std::size_t index, DAddr addr, u64 offset, u64 length) {
                    device_memory.WriteBlockUnsafe(addr, bases[index] + offset, length);
                    NoteGuestWrite(addr, length);
                },
                [&](std::size_t index, DAddr addr, u64 length) {
                    gpu_modified_ranges.Subtract(addr, length);
                    InvalidateWrittenMarkMemo();
                    if (entries[index].early) {
                        // docs/draw-path-plan.md 32.188: in guest memory as the GPU has them, until a write takes them.
                        early_landed.Add(addr, length);
                    }
                    if (write_keeper) {
                        write_keeper->NoteChanged(addr, length);
                    }
                },
                [&] {
                    RD::PostState<Held> after;
                    registry.ForEach([&](u64, size_t, const Core::GPUDirtyMemoryManager& manager) {
                        after.epoch += manager.GatherEpoch();
                        manager.ForEachHeld([&](PAddr addr, size_t size) {
                            if (overlaps_batch(addr, size)) {
                                after.held.emplace_back(addr, size);
                            }
                        });
                    });
                    after.pending = registry.SnapshotApplying([&](DAddr addr, u64 size) {
                        if (overlaps_batch(addr, size)) {
                            after.held.emplace_back(addr, size);
                        }
                    });
                    return after;
                },
                [&](std::size_t, DAddr addr, u64 length) {
                    // Not declared whole: a read of these bytes does not take them for what the GPU wrote (no comparison).
                    early_landed.Subtract(addr, length);
                });
        }
        for (std::size_t index = 0; index < entries.size(); ++index) {
            RD::Entry<Async_Buffer>& entry = entries[index];
            if (batch.entries[index].landing.dropped_required) {
                ++dropped_required_epoch;
            }
            if (batch.entries[index].landing.landed_required_only) {
                entry.required.ForEach([this](DAddr lower, DAddr upper) { early_landed.Subtract(lower, upper - lower); });
            }
            if (entry.verify_side) [[unlikely]] {
                VerifySideEntry(entry);
            }
            async_buffers_death_ring.emplace_back(entry.staging);
            read_download_staging_bytes -= (std::min)(read_download_staging_bytes, entry.staging_bytes);
            ReportReadLanding(entry, batch.entries[index], stats);
        }
        if (stats) {
            // The size of a batch, of its photos and its time: what read_landing=batch is measured by (10.163 LR1).
            namespace BS = VideoCommon::BackStats;
            const u64 ticks = BS::Stamp() - batch_start;
            BS::Add(BS::shared.read_landing_batches, 1);
            BS::Add(BS::shared.read_landing_entries, entries.size());
            BS::Max(BS::shared.read_landing_entries_max, entries.size());
            BS::Add(BS::shared.read_landing_photos, batch.observed ? 2 : 1);
            BS::Add(BS::shared.read_landing_held, batch.held_before + batch.held_after);
            BS::Max(BS::shared.read_landing_held_max, (std::max)(batch.held_before, batch.held_after));
            BS::Add(BS::shared.read_landing_ticks, ticks);
            BS::Max(BS::shared.read_landing_ticks_max, ticks);
        }
    }
}

template <class P>
bool BufferCache<P>::RecordEarlyDownloads() {
    if constexpr (!IS_OPENGL && USE_MEMORY_MAPS) {
        if (!read_back_early) {
            return false;
        }
        if (download_lots_positional) [[unlikely]] {
            (void)TakeLots(); // SB2 rule 3: the early copy takes the early lots up to its position
        }
        if (early_pending.Empty()) {
            return false;
        }
        // EDEN_EARLY_LAND_FIRST=1 (experiment, critical-path-study 10.125 X2): the copies the device already ran land
        // before the batch is collected and tested against the bound, so the bound sees the entries really in flight
        // (it counted done ones until TickFrame landed them, just after this call) and the collection skips the bytes
        // they brought. Same lock and thread as TickFrame's landing; HostReadDoneTick only grows, so it lands earlier
        // what TickFrame lands at the end of the same lock hold.
        static const bool land_first = [] {
            const char* v = std::getenv("EDEN_EARLY_LAND_FIRST");
            const bool on = v != nullptr && v[0] == '1';
            if (on) {
                LOG_INFO(HW_GPU, "[ReadBack] EDEN_EARLY_LAND_FIRST=1 (experiment): done read downloads land before the "
                                 "early bound is tested; drops are counted apart by full queue and by bytes");
            }
            return on;
        }();
        if (land_first) {
            LandDoneReadDownloads();
        }
        // docs/draw-path-plan.md 32.188 (xLichx 1d471c6 RecordEarlyDownloads, there over pages learned from reads; here
        // over cpu_read_ranges, as the request): collected first, the collection walks gpu_modified_ranges.
        boost::container::small_vector<std::pair<DAddr, u64>, 16> ranges;
        early_pending.ForEach([&](DAddr lower, DAddr upper) { ranges.emplace_back(lower, upper - lower); });
        VideoCommon::LotCensus::NoteCommit(VideoCommon::LotCensus::Lot::Early, true); // EDEN_LOT_CENSUS (SB1): the early copy takes the lot
        early_pending.Clear();
        ReadCopies copies;
        u64 bytes = 0;
        for (const auto& [start, length] : ranges) {
            // Bytes an entry in flight already brings fresh are not copied again.
            read_downloads.ForEachFresh(start, length,
                                        [&](DAddr lower, DAddr upper) { copies.taken.Add(lower, upper - lower); });
            bytes += CollectReadCopiesKept(start, length, copies);
        }
        if (copies.copies.empty()) {
            return false;
        }
        const bool stats = VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                          VideoCommon::BackStatsSelection::Level::Medium);
        if (!early_budget.Admits(copies.total_size_bytes, read_downloads.Size())) {
            // Past the bound: dropped, counted; the bytes stay GPU-modified and armed, and their read downloads them.
            if (stats) {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_dropped, 1);
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_dropped_bytes, bytes);
                if (land_first) {
                    // The same drop told apart (Admits tests the queue first): the line prints only with the key on.
                    const bool queue_full =
                        read_downloads.Size() >= VideoCommon::ReadDownloads::EarlyBudget::kMaxEntries;
                    auto& counter = queue_full ? VideoCommon::BackStats::shared.read_early_dropped_queue_full
                                               : VideoCommon::BackStats::shared.read_early_dropped_over_bytes;
                    VideoCommon::BackStats::Add(counter, 1);
                }
            }
            return false;
        }
        early_budget.Take(copies.total_size_bytes);
        u64 groups = 0;
        const u64 tick = RecordReadDownload(copies, groups, true);
        if (stats && tick != 0) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_entries, 1);
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_bytes, bytes);
        }
        // Only flush the main queue if the early entry was recorded on the main queue (not SideQueue).
        return tick != 0 && (tick & VideoCommon::ReadDownloads::kSideTickBit) == 0;
    } else {
        return false;
    }
}

template <class P>
void BufferCache<P>::CheckEarlyLanded(DAddr device_addr, u64 size) {
    if constexpr (!IS_OPENGL && USE_MEMORY_MAPS) {
        // docs/draw-path-plan.md 32.188 (trap-early-check; after EDEN_NX2_READ_CHECK of xLichx 1d471c6, smaller: the
        // early bytes a read finds landed are compared with the GPU's bytes now). The entries over the range land first.
        if (const auto newest = read_downloads.NewestOver(device_addr, size);
            newest.tick != 0 || newest.side_value != 0) {
            if (newest.side_value != 0) {
                const u64 token = VideoCommon::ReadDownloads::kSideTickBit | newest.side_value;
                WaitReadDownloadTick(token);
                (void)LandReadDownloads(token);
            } else {
                if (newest.tick >= runtime.CurrentTick()) {
                    (void)runtime.SubmitForHostRead();
                }
                runtime.WaitForHostRead(newest.tick);
                (void)LandReadDownloads(newest.tick);
            }
        }
        if (early_landed.Empty()) {
            return;
        }
        ReadCopies copies;
        early_landed.ForEachInRange(device_addr, size, [&](DAddr lower, DAddr upper) {
            ForEachBufferInRange(lower, upper - lower, [&](BufferId buffer_id, Buffer& buffer) {
                const DAddr buffer_addr = buffer.CpuAddr();
                const DAddr begin = (std::max)(lower, buffer_addr);
                const DAddr end = (std::min)(upper, buffer_addr + buffer.SizeBytes());
                if (begin >= end) {
                    return;
                }
                copies.copies.push_back(ReadCopy{
                    .buffer_id = buffer_id,
                    .copy = BufferCopy{.src_offset = begin - buffer_addr, .dst_offset = copies.total_size_bytes,
                                       .size = end - begin},
                });
                copies.total_size_bytes += Common::AlignUp(end - begin, 64);
            });
        });
        // Compared once: the next read of these bytes finds them taken, as without the check.
        early_landed.Subtract(device_addr, size);
        if (copies.copies.empty()) {
            return;
        }
        auto staging = runtime.DownloadStagingBuffer(copies.total_size_bytes);
        for (const ReadCopy& entry : copies.copies) {
            Buffer& buffer = slot_buffers[entry.buffer_id];
            BufferCopy copy = entry.copy;
            copy.dst_offset += staging.offset;
            buffer.MarkUsage(copy.src_offset, copy.size);
            runtime.CopyBuffer(staging.buffer, buffer, std::span<BufferCopy>(&copy, 1), true);
        }
        const u8* const mapped = VideoCommon::ReadDownload(runtime, staging, [&] { runtime.Finish(); }).data();
        u64 compared = 0;
        u64 differ = 0;
        DAddr first_differ = 0;
        std::vector<u8> guest;
        for (const ReadCopy& entry : copies.copies) {
            const DAddr addr = slot_buffers[entry.buffer_id].CpuAddr() + entry.copy.src_offset;
            guest.resize(entry.copy.size);
            device_memory.ReadBlockUnsafe(addr, guest.data(), entry.copy.size);
            const u8* const gpu = mapped + entry.copy.dst_offset;
            for (u64 i = 0; i < entry.copy.size; ++i) {
                if (guest[i] != gpu[i]) {
                    if (differ == 0) {
                        first_differ = addr + i;
                    }
                    ++differ;
                }
            }
            compared += entry.copy.size;
        }
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_checked, 1);
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_checked_bytes, compared);
        if (differ != 0) {
            // Never silent: counted in the "Read back early" line and logged (the first lines, then every power of two).
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_check_differ_reads, 1);
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_early_check_differ_bytes, differ);
            static Common::LogBudget budget{16};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(HW_GPU,
                          "[ReadBack] trap-early-check: {} of {} early bytes landed in [{:#x}, {:#x}) differ from a "
                          "synchronous download (first at {:#x}); {} reads in this session",
                          differ, compared, device_addr, device_addr + size, first_differ, note.total);
            }
        }
    }
}

template <class P>
VideoCore::RasterizerDownloadArea BufferCache<P>::ReadTrapFlushArea(
    DAddr device_addr, u64 size, const std::optional<VideoCore::RasterizerDownloadArea>& texture_area) {
    // docs/draw-path-plan.md 32.188 (trap-early): the reading guest thread lands what the device already ran (early copies
    // among them) before it asks: GPU-modified bytes they bring are then in guest memory and need no sync operation.
    // EDEN_LOCK_HOLD_CENSUS=2: the stamps of the take's split (buffer_cache_base.h, LockHoldSplit); false in every other case.
    VideoCommon::LockHoldSplit::Split& split = VideoCommon::LockHoldSplit::split;
    const bool stamp = split.active;
    split.entered = stamp;
    bool modified_before_landing = false;
    if (read_back_early && !read_downloads.Empty()) {
        const DAddr page_begin = Common::AlignDown(device_addr, Core::DEVICE_PAGESIZE);
        const DAddr page_end = Common::AlignUp(device_addr + size, Core::DEVICE_PAGESIZE);
        const u64 check_start = stamp ? VideoCommon::LockHoldSplit::NowNs() : 0;
        modified_before_landing = IsRegionGpuModified(page_begin, page_end - page_begin);
        const u64 land_start = stamp ? VideoCommon::LockHoldSplit::NowNs() : 0;
        LandDoneReadDownloads();
        if (stamp) [[unlikely]] {
            const u64 land_end = VideoCommon::LockHoldSplit::NowNs();
            split.area_ns += land_start - check_start;
            split.land_ns += land_end - land_start;
        }
    }
    const u64 area_start = stamp ? VideoCommon::LockHoldSplit::NowNs() : 0;
    VideoCore::RasterizerDownloadArea area =
        VideoCommon::ReadTraps::ReadArea(device_addr, size, texture_area, [this](DAddr start, u64 length) {
            return IsRegionGpuModified(start, length);
        });
    if (stamp) [[unlikely]] {
        split.area_ns += VideoCommon::LockHoldSplit::NowNs() - area_start;
    }
    if (read_back_early && area.preemtive && area.end_address > area.start_address) {
        const DAddr area_begin = static_cast<DAddr>(area.start_address);
        const u64 area_size = static_cast<u64>(area.end_address - area.start_address);
        const bool landed_before = !modified_before_landing && early_landed.Intersects(area_begin, area_size);
        if (modified_before_landing || landed_before) {
            const DAddr req_begin = Common::AlignDown(device_addr, Core::DEVICE_PAGESIZE);
            const DAddr req_end = Common::AlignUp(device_addr + size, Core::DEVICE_PAGESIZE);
            if (req_end > req_begin) {
                std::scoped_lock cpu_read_lock{cpu_read_mutex};
                TouchCpuReadPagesLocked(req_begin, req_end - req_begin);
            }
            if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                               VideoCommon::BackStatsSelection::Level::Medium)) {
                VideoCommon::BackStats::Add(modified_before_landing
                                                ? VideoCommon::BackStats::shared.read_early_served_landed_now
                                                : VideoCommon::BackStats::shared.read_early_served_landed_before,
                                            1);
            }
            if (read_back_check && early_landed.Intersects(area_begin, area_size)) {
                // trap-early-check: the sync operation compares them (CheckEarlyLanded) before the read goes on.
                area.preemtive = false;
                area.found = VideoCommon::ReadTraps::FoundOnReadPages(
                    device_addr, size, area,
                    [this](DAddr start, u64 length) { return early_landed.Intersects(start, length); });
            } else {
                early_landed.Subtract(area_begin, area_size);
            }
        }
    }
    // The core keeps the area and skips later reads inside: the next GPU write there must arm the pages again.
    read_trapped_ranges.Forget(area.start_address, area.end_address - area.start_address);
    InvalidateWrittenMarkMemo();
    if (!area.preemtive) {
        const DAddr begin = Common::AlignDown(device_addr, Core::DEVICE_PAGESIZE);
        const DAddr end = Common::AlignUp(device_addr + size, Core::DEVICE_PAGESIZE);
        {
            std::scoped_lock cpu_read_lock{cpu_read_mutex};
            cpu_read_ranges.Add(begin, end - begin);
            TouchCpuReadPagesLocked(begin, end - begin);
        }
        download_cpu_read_ranges = true;
    }
    return area;
}

template <class P>
void BufferCache<P>::ClearDownload(DAddr device_addr, u64 size, VideoCommon::LotCensus::ClearSite site) {
    if (VideoCommon::LotCensus::Enabled()) [[unlikely]] {
        // EDEN_LOT_CENSUS (SB1): the caller, and what it takes from the download lot and the copies in flight.
        VideoCommon::LotCensus::NoteClear(site, !uncommitted_gpu_modified_ranges.Empty() || !committed_gpu_modified_ranges.empty());
        VideoCommon::LotCensus::NoteSub(VideoCommon::LotCensus::Lot::InFlight, !async_downloads.Empty());
    }
    if (read_back_early && !early_landed.Empty()) [[unlikely]] {
        early_landed.Subtract(device_addr, size); // docs/draw-path-plan.md 32.188: newer bytes than the early ones
    }
    if (read_back_async && !read_downloads.Empty()) [[unlikely]] {
        // docs/draw-path-plan.md 32.186 (trap-async): guest memory gets newer bytes here (a CPU write applied, a
        // synchronous download) or they are discarded: the read downloads in flight do not land them.
        const u64 replaced = read_downloads.Replaced(device_addr, size);
        if (replaced != 0 && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                            VideoCommon::BackStatsSelection::Level::Medium)) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_replaced_bytes, replaced);
        }
    }
    fence_rewrites.Dropped(device_addr, size); // SB2-B2: no fence copy lands here any more
    async_downloads.DeleteAll(device_addr, size);
    uncommitted_gpu_modified_ranges.Subtract(device_addr, size);
    SubtractFromLots(VideoCommon::DownloadLots::Kind::Download, device_addr, size); // SB2 rule 2
    for (auto& interval_set : committed_gpu_modified_ranges) {
        interval_set.Subtract(device_addr, size);
    }
    if (write_keeper) {
        write_keeper->NoteChanged(device_addr, size);
    }
}

template <class P>
bool BufferCache<P>::DMACopy(GPUVAddr src_address, GPUVAddr dest_address, u64 amount) {
    const std::optional<DAddr> cpu_src_address = gpu_memory->GpuToCpuAddress(src_address);
    const std::optional<DAddr> cpu_dest_address = gpu_memory->GpuToCpuAddress(dest_address);
    if (!cpu_src_address || !cpu_dest_address) {
        return false;
    }
    return DMACopyDevice(*cpu_src_address, *cpu_dest_address, amount);
}

template <class P>
bool BufferCache<P>::DMACopyDevice(DAddr cpu_src_address, DAddr cpu_dest_address, u64 amount) {
    // UM-1 (docs/unified-memory-plan.md 4.2), statistics only: a write by command, whether or not the cache copies it.
    VideoCommon::BackStats::NoteUnifiedMemoryWrite(cpu_dest_address, amount);
    const bool source_dirty = IsRegionRegistered(cpu_src_address, amount);
    const bool dest_dirty = IsRegionRegistered(cpu_dest_address, amount);
    if (!source_dirty && !dest_dirty) {
        return false;
    }

    ClearDownload(cpu_dest_address, amount, VideoCommon::LotCensus::ClearSite::DMACopyDevice);
    // End the old keep before resolving buffers and choosing the DMA wait policy.
    NoteUniformWrite(cpu_dest_address, amount);

    BufferId buffer_a;
    BufferId buffer_b;
    do {
        channel_state->has_deleted_buffers = false;
        buffer_a = FindBuffer(cpu_src_address, static_cast<u32>(amount), false);
        buffer_b = FindBuffer(cpu_dest_address, static_cast<u32>(amount), false);
    } while (channel_state->has_deleted_buffers);
    auto& src_buffer = slot_buffers[buffer_a];
    auto& dest_buffer = slot_buffers[buffer_b];
    SynchronizeBuffer(src_buffer, cpu_src_address, static_cast<u32>(amount));
    SynchronizeBuffer(dest_buffer, cpu_dest_address, static_cast<u32>(amount));
    if (write_keeper && write_keeper->Revoke(cpu_dest_address, amount) != 0) [[unlikely]] {
        // BW3: revoke the destination before QueueDownload, CopyBuffer, and MarkRegionAsGpuModified so a concurrent
        // guest Claim cannot be folded by QueueDownload without uploading (leaving Untracked=1 to mask the new GPU
        // bit) or uploaded after CopyBuffer (clobbering the GPU copy).
        SynchronizeBuffer(slot_buffers[buffer_b], cpu_dest_address, static_cast<u32>(amount));
    }
    std::array copies{BufferCopy{
        .src_offset = src_buffer.Offset(cpu_src_address),
        .dst_offset = dest_buffer.Offset(cpu_dest_address),
        .size = amount,
    }};

    boost::container::small_vector<std::pair<DAddr, size_t>, 4> tmp_intervals;
    auto mirror = [&](DAddr base_address, DAddr base_address_end) {
        const u64 size = base_address_end - base_address;
        const DAddr diff = base_address - cpu_src_address;
        const DAddr new_base_address = cpu_dest_address + diff;
        tmp_intervals.push_back({new_base_address, size});
        QueueDownload(new_base_address, size);
    };
    gpu_modified_ranges.ForEachInRange(cpu_src_address, amount, mirror);
    // This subtraction in this order is important for overlapping copies.
    gpu_modified_ranges.Subtract(cpu_dest_address, amount);
    InvalidateWrittenMarkMemo();
    const bool has_new_downloads = tmp_intervals.size() != 0;
    if (!tmp_intervals.empty()) {
        // docs/draw-path-plan.md 20.1: pages that become GPU-modified stop being quiet (WriteMemory over them does work);
        // before the Add, under the cache lock, the whole destination for simplicity.
        if (QuietPages* const quiet = SessionQuietPages()) {
            quiet->Arm(cpu_dest_address, amount);
        }
    }
    for (const auto& pair : tmp_intervals) {
        gpu_modified_ranges.Add(pair.first, pair.second);
        NoteGpuWrite(pair.first, pair.second);
    }
    const auto& copy = copies[0];
    src_buffer.MarkUsage(copy.src_offset, copy.size);
    dest_buffer.MarkUsage(copy.dst_offset, copy.size);
    runtime.CopyBuffer(dest_buffer, src_buffer, copies, true);
    // LW-2 (32.42): CopyBuffer writes the whole destination, whatever the source was.
    NoteListPageBufferMutation(cpu_dest_address, amount,
                               list_copy_producer ? VideoCommon::ListPageCopies::MutationKind::ProducerCopy
                                                  : VideoCommon::ListPageCopies::MutationKind::Draw);
    VideoCommon::CmdDiag::Producer(cpu_dest_address, amount, "buffer-copy", true);
    if (has_new_downloads) {
        memory_tracker.MarkRegionAsGpuModified(cpu_dest_address, amount);
        const bool should_sync = WriteSyncWaits(true);
        if (should_sync) {
            runtime.Finish();
        }
    }

    Tegra::Memory::DeviceGuestMemoryScoped<u8, Tegra::Memory::GuestMemoryFlags::UnsafeReadWrite>
        tmp(device_memory, cpu_src_address, amount, &tmp_buffer);
    tmp.SetAddressAndSize(cpu_dest_address, amount);
    NoteGuestWrite(cpu_dest_address, amount);
    return true;
}

template <class P>
bool BufferCache<P>::DMAClear(GPUVAddr dst_address, u64 amount, u32 value) {
    const size_t size = amount * sizeof(u32);
    if (size == 0) {
        return false;
    }
    const std::optional<DAddr> cpu_dst_address = gpu_memory->GpuToCpuAddress(dst_address);
    if (cpu_dst_address && gpu_memory->DeviceContiguousSize(dst_address, size) >= size) {
        return DMAClearDevice(*cpu_dst_address, amount, value);
    }
    // Discontinuous or partially unmapped GPU range: clear each contiguous mapped segment on its
    // own device address so an adjacent device page outside the mapping is never touched.
    bool all_cleared = true;
    size_t covered = 0;
    for (const auto& [seg_gpu, seg_size] : gpu_memory->GetSubmappedRange(dst_address, size)) {
        const std::optional<DAddr> seg_dev = gpu_memory->GpuToCpuAddress(seg_gpu);
        if (!seg_dev) {
            all_cleared = false;
            continue;
        }
        covered += seg_size;
        if ((seg_size % sizeof(u32)) == 0) {
            all_cleared &= DMAClearDevice(*seg_dev, seg_size / sizeof(u32), value);
        } else {
            WriteMemory(*seg_dev, seg_size);
            all_cleared = false;
        }
    }
    return all_cleared && covered == size;
}

template <class P>
bool BufferCache<P>::DMAClearDevice(DAddr cpu_dst_address, u64 amount, u32 value) {
    const size_t size = amount * sizeof(u32);
    // UM-1 (docs/unified-memory-plan.md 4.2), statistics only: a write by command (amount is in words here).
    VideoCommon::BackStats::NoteUnifiedMemoryWrite(cpu_dst_address, size);
    const bool dest_dirty = IsRegionRegistered(cpu_dst_address, size);
    if (!dest_dirty) {
        return false;
    }

    ClearDownload(cpu_dst_address, size, VideoCommon::LotCensus::ClearSite::DMAClearDevice);
    gpu_modified_ranges.Subtract(cpu_dst_address, size);
    InvalidateWrittenMarkMemo();

    const BufferId buffer = FindBuffer(cpu_dst_address, static_cast<u32>(size), false);
    Buffer& dest_buffer = slot_buffers[buffer];
    const u32 offset = dest_buffer.Offset(cpu_dst_address);
    runtime.ClearBuffer(dest_buffer, offset, size, value);
    NoteGuestWrite(cpu_dst_address, size);
    NoteListPageBufferMutation(cpu_dst_address, size, VideoCommon::ListPageCopies::MutationKind::Clear); // LW-2
    VideoCommon::CmdDiag::Producer(cpu_dst_address, size, "buffer-clear", true);
    dest_buffer.MarkUsage(offset, size);
    return true;
}

template <class P>
std::pair<typename P::Buffer*, u32> BufferCache<P>::ObtainBuffer(GPUVAddr gpu_addr, u32 size,
                                                                 ObtainBufferSynchronize sync_info,
                                                                 ObtainBufferOperation post_op) {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcObtainBuffer);
    const std::optional<DAddr> device_addr = gpu_memory->GpuToCpuAddress(gpu_addr);
    if (!device_addr) {
        return {&slot_buffers[NULL_BUFFER_ID], 0};
    }
    return ObtainCPUBuffer(*device_addr, size, sync_info, post_op);
}

template <class P>
std::pair<typename P::Buffer*, u32> BufferCache<P>::ObtainCPUBuffer(
    DAddr device_addr, u32 size, ObtainBufferSynchronize sync_info, ObtainBufferOperation post_op) {
    const BufferId buffer_id = FindBuffer(device_addr, size, false);
    Buffer& buffer = slot_buffers[buffer_id];

    // synchronize op
    switch (sync_info) {
    case ObtainBufferSynchronize::FullSynchronize:
        SynchronizeBuffer(buffer, device_addr, size);
        break;
    default:
        break;
    }

    switch (post_op) {
    case ObtainBufferOperation::MarkAsWritten:
        MarkWrittenBuffer(buffer_id, device_addr, size);
        break;
    case ObtainBufferOperation::DiscardWrite: {
        NoteUniformWrite(device_addr, size);
        ClearDownload(device_addr, size, VideoCommon::LotCensus::ClearSite::DiscardWrite);
        gpu_modified_ranges.Subtract(device_addr, size);
        InvalidateWrittenMarkMemo();
        // LW-2 (32.42): counted with the GPU writes that are not producers (no kind of its own).
        NoteListPageBufferMutation(device_addr, size, VideoCommon::ListPageCopies::MutationKind::Draw);
        break;
    }
    default:
        break;
    }

    return {&buffer, buffer.Offset(device_addr)};
}

// Inventory 7.9.37 (P4 = CQ2b). Own port of Frizti/Fritchii fritchii-v5.8.4 (4f5c531, buffer_cache.h
// BindGraphicsUniformBuffer and UniformBindMemo), with the map generation of P1 in place of map_serial and without the
// experiment key (the memo is exact). The same GPU range bound again while the mapping (generation, read before the
// translation) and the set of buffers (binding_epoch) are unchanged translates to the same device range, and the buffer
// UpdateUniformBuffers resolved for it is still what FindBuffer gives: the binding keeps its buffer_id and is only
// marked dirty, as UpdateUniformBuffers would. Off with accurate GPU fences (FindBuffer waits there). Declared change
// of 7.9.37: an address that does not translate gives the null binding, counted and warned with a limit; before, the
// empty optional was dereferenced (undefined behaviour). FindBuffer gives the null buffer for that binding as before.
template <class P>
void BufferCache<P>::BindGraphicsUniformBuffer(size_t stage, u32 index, GPUVAddr gpu_addr,
                                               u32 size) {
    namespace BackStats = VideoCommon::BackStats;
    auto& memo = uniform_bind_memo[stage][index];
    Binding& current = channel_state->uniform_buffers[stage][index];
    const bool use_memo = binding_memos_enabled && !Settings::IsGPUFenceBehaviorAccurate();
    const u64 generation = gpu_memory->CommandMapGeneration();
    const VideoCommon::UniformBindMemoKey key{
        .channel = channel_state,
        .address_space = gpu_memory->GetID(),
        .generation = generation,
        .epoch = binding_epoch,
        .gpu_addr = gpu_addr,
        .size = size,
    };
    const UniformBindMemoValue* found = use_memo ? memo.Find(key) : nullptr;
    UniformBindMemoValue global_found_val{};
    if (!found && use_memo) {
        if (gpu_memory->PageBits() >= 12) [[likely]] {
            if (const auto page_hit = uniform_page_bind_memo.Find(key.address_space, generation, binding_epoch,
                                                                  gpu_addr, size)) {
                global_found_val = *page_hit;
                memo.Store(key, global_found_val);
                found = &global_found_val;
            }
        }
        if (!found) {
            if (const auto* g = uniform_bind_global_memo.Find(key.address_space, generation, binding_epoch, gpu_addr, size)) {
                global_found_val = UniformBindMemoValue{g->device_addr, g->buffer_id};
                memo.Store(key, global_found_val);
                found = &global_found_val;
            }
        }
    }
    const bool hit = found != nullptr;
    if (use_memo && BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) {
        BackStats::AddSingleWriter(hit ? BackStats::shared.uniform_memo_hits : BackStats::shared.uniform_memo_misses, 1);
        if (!hit && BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                      VideoCommon::BackStatsSelection::Level::Full)) {
            // V10.3 item 2 (docs/speed-round.md): why it missed (V10.7: only for the line that prints it).
            namespace DrawPathStats = VideoCommon::DrawPathStats;
            DrawPathStats::NoteUniformMiss(BackStats::shared.uniform_misses,
                                           DrawPathStats::ClassifyUniformMiss(memo.StoredKey(), key));
        }
    }
    if (hit) {
        bool keep = true;
        // 7.9-D24 (EDEN_BACK_THREAD_STATS=...,verify): translate and resolve again and compare; the computation wins.
        if (BackStats::VerifyBindingMemos()) {
            const std::optional<DAddr> fresh = gpu_memory->GpuToCpuAddress(gpu_addr);
            const bool same_buffer =
                !found->buffer_id || (fresh && FindBuffer(*fresh, size, false) == found->buffer_id);
            keep = fresh && *fresh == found->device_addr && same_buffer;
            if (!keep && VideoCommon::NoteBindingMemoMismatch(VideoCommon::BindingMemoKind::Uniform)) {
                LOG_ERROR(HW_GPU,
                          "binding memo mismatch ({}), first one: stage {} slot {} gpu_addr={:#x} size={:#x}: kept "
                          "device_addr={:#x} buffer {}, translated {}",
                          VideoCommon::Name(VideoCommon::BindingMemoKind::Uniform), stage, index, gpu_addr, size,
                          found->device_addr, found->buffer_id.index,
                          fresh ? fmt::format("{:#x}", *fresh) : std::string{"nothing"});
            }
        }
        if (keep) {
            if (current.device_addr != found->device_addr || current.size != size) {
                if (!uniform_pool_enabled) [[unlikely]] {
                    ClearUniformKeep(stage, index);
                }
                current = Binding{
                    .device_addr = found->device_addr,
                    .size = size,
                    .buffer_id = found->buffer_id,
                };
            } else if (!current.buffer_id && found->buffer_id) {
                current.buffer_id = found->buffer_id;
            }
            if constexpr (HAS_PERSISTENT_UNIFORM_BUFFER_BINDINGS) {
                channel_state->dirty_uniform_buffers[stage] |= 1U << index;
            }
            return;
        }
    }
    if (!uniform_pool_enabled) [[unlikely]] {
        ClearUniformKeep(stage, index);
    }
    const std::optional<DAddr> device_addr = TranslateBindGpuAddr(gpu_addr);
    if (!device_addr) {
        const u64 total = ++VideoCommon::uniform_binding_unmapped;
        VideoCommon::NoteHealth(VideoCommon::HealthSign::UniformUnmapped);
        if (VideoCommon::ShouldLogUniformUnmapped(total)) {
            LOG_WARNING(HW_GPU,
                        "uniform buffer binding does not translate (total {}): stage {} slot {} gpu_addr={:#x} "
                        "size={:#x}; bound as null",
                        total, stage, index, gpu_addr, size);
        }
        current = NULL_BINDING;
        memo.Clear();
        return;
    }
    current = Binding{
        .device_addr = *device_addr,
        .size = size,
        .buffer_id = BufferId{},
    };
    if (use_memo) {
        memo.Store(key, UniformBindMemoValue{*device_addr, BufferId{}});
        if (VideoCommon::MapGeneration::Stable(generation) && gpu_memory->CommandMapGeneration() == generation) {
            if (gpu_memory->PageBits() >= 12) [[likely]] {
                uniform_page_bind_memo.Store(key.address_space, generation, binding_epoch, gpu_addr, *device_addr);
            }
            uniform_bind_global_memo.Store(key.address_space, generation, binding_epoch, gpu_addr, size, *device_addr,
                                           BufferId{});
        }
    } else {
        memo.Clear();
    }
}

template <class P>
void BufferCache<P>::DisableGraphicsUniformBuffer(size_t stage, u32 index) {
    // Keep uniform_bind_memo[stage][index]: its key carries channel, address_space, map generation,
    // binding_epoch, gpu_addr, and size, and BindGraphicsUniformBuffer updates `current` from NULL_BINDING on hit.
    if (!uniform_pool_enabled) [[unlikely]] {
        ClearUniformKeep(stage, index);
    }
    channel_state->uniform_buffers[stage][index] = NULL_BINDING;
}

template <class P>
void BufferCache<P>::UpdateGraphicsBuffers(bool is_indexed, bool geometry) {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcUpdateGraphicsBuffers);
    do {
        channel_state->has_deleted_buffers = false;
        DoUpdateGraphicsBuffers(is_indexed, geometry);
    } while (channel_state->has_deleted_buffers);
}

template <class P>
void BufferCache<P>::UpdateComputeBuffers(bool invalidate_uniforms) {
    if (invalidate_uniforms || !uniform_pool_enabled) {
        InvalidateAllUniformKeeps();
    }
    DrawSides::BufferCacheEntry(DrawSides::Site::BcUpdateComputeBuffers);
    do {
        channel_state->has_deleted_buffers = false;
        DoUpdateComputeBuffers();
    } while (channel_state->has_deleted_buffers);
}

template <class P>
void BufferCache<P>::BindHostGeometryBuffers(bool is_indexed) {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcBindHostGeometryBuffers);
    if (is_indexed) {
        BindHostIndexBuffer();
    } else if constexpr (!HAS_FULL_INDEX_AND_PRIMITIVE_SUPPORT) {
        const auto& draw_state = maxwell3d->draw_manager.draw_state;
        if (draw_state.topology == Maxwell::PrimitiveTopology::Quads ||
            draw_state.topology == Maxwell::PrimitiveTopology::QuadStrip) {
            runtime.BindQuadIndexBuffer(draw_state.topology, draw_state.vertex_buffer.first,
                                        draw_state.vertex_buffer.count);
        }
    }
    BindHostVertexBuffers();
    BindHostTransformFeedbackBuffers();
    if (current_draw_indirect) {
        BindHostDrawIndirectBuffers();
    }
}

template <class P>
void BufferCache<P>::PrepareGraphicsUniforms() {
    if (verify_uniform_writes) [[unlikely]] {
        const u64 disagreements = keep_index_counts.disagree;
        defer_uniform_index_log = true;
        uniform_stage_drain_seq =
            verify_uniform_writes->DrainStage([&] { DrainQuietUniformWrites(); });
        defer_uniform_index_log = false;
        if (keep_index_counts.disagree != disagreements) {
            LOG_ERROR(HW_GPU, "[UniformKeepIndex] verify disagreements during stage drain: {}",
                      keep_index_counts.disagree - disagreements);
        }
    } else if (Core::Policy::Session().uniform_keep_reuse != Core::Policy::UniformKeepReuse::Off) {
        DrainQuietUniformWrites();
    }
}

template <class P>
void BufferCache<P>::BindHostStageBuffers(size_t stage, bool drain_uniforms) {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcBindHostStageBuffers);
    if (channel_state->enabled_uniform_buffer_masks[stage] != 0) {
        BindHostGraphicsUniformBuffers(stage, drain_uniforms);
    }
    if (channel_state->enabled_storage_buffers[stage] != 0) {
        BindHostGraphicsStorageBuffers(stage);
    }
    if (channel_state->enabled_texture_buffers[stage] != 0) {
        BindHostGraphicsTextureBuffers(stage);
    }
}

template <class P>
void BufferCache<P>::BindHostComputeBuffers() {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcBindHostComputeBuffers);
    BindHostComputeUniformBuffers();
    if (channel_state->dynamic_storage_pool_size > 0) {
        const u32 meta_bytes = channel_state->dynamic_storage_pool_size *
                               static_cast<u32>(sizeof(BufferCacheChannelInfo::DynamicPoolRange));
        const u32 ubo_binding =
            static_cast<u32>(std::popcount(channel_state->enabled_compute_uniform_buffer_mask));
        const std::span<u8> span =
            runtime.BindMappedUniformBuffer(NUM_STAGES, ubo_binding, meta_bytes);
        std::memcpy(span.data(), channel_state->dynamic_storage_pool_meta.data(), meta_bytes);
    }
    BindHostComputeStorageBuffers();
    BindHostComputeTextureBuffers();
    if (any_buffer_uploaded) {
        runtime.PostCopyBarrier();
        any_buffer_uploaded = false;
    }
}

template <class P>
void BufferCache<P>::SetUniformBuffersState(const std::array<u32, NUM_STAGES>& mask,
                                            const UniformBufferSizes* sizes) {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcSetUniformBuffersState);
    if (channel_state->enabled_uniform_buffer_masks != mask) {
        channel_state->fast_bound_uniform_buffers.fill(0);
        if constexpr (HAS_PERSISTENT_UNIFORM_BUFFER_BINDINGS) {
            channel_state->dirty_uniform_buffers.fill(~u32{0});
            channel_state->uniform_buffer_binding_sizes.fill({});
        }
    }
    channel_state->enabled_uniform_buffer_masks = mask;
    channel_state->uniform_buffer_sizes = sizes;
}

template <class P>
void BufferCache<P>::SetComputeUniformBufferState(u32 mask,
                                                  const ComputeUniformBufferSizes* sizes) {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcSetComputeUniformBufferState);
    channel_state->enabled_compute_uniform_buffer_mask = mask;
    channel_state->compute_uniform_buffer_sizes = sizes;
}

template <class P>
void BufferCache<P>::UnbindGraphicsStorageBuffers(size_t stage) {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcUnbindGraphicsStorageBuffers);
    if constexpr (requires { runtime.ShouldLimitDynamicStorageBuffers(); }) {
        if (runtime.ShouldLimitDynamicStorageBuffers()) {
            channel_state->total_graphics_storage_buffers -=
                static_cast<u32>(std::popcount(channel_state->enabled_storage_buffers[stage]));
        }
    }
    channel_state->enabled_storage_buffers[stage] = 0;
    channel_state->written_storage_buffers[stage] = 0;
}

template <class P>
bool BufferCache<P>::BindGraphicsStorageBuffer(size_t stage, size_t ssbo_index, u32 cbuf_index,
                                               u32 cbuf_offset, bool is_written, u32 indirect_offset,
                                               bool is_bindless_cbuf) {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcBindGraphicsStorageBuffer);
    const bool already_enabled =
        ((channel_state->enabled_storage_buffers[stage] >> ssbo_index) & 1U) != 0;
    if constexpr (requires { runtime.ShouldLimitDynamicStorageBuffers(); }) {
        if (runtime.ShouldLimitDynamicStorageBuffers() && !already_enabled) {
            const u32 max_bindings = runtime.GetMaxDynamicStorageBuffers();
            if (channel_state->total_graphics_storage_buffers >= max_bindings) {
                LOG_WARNING(HW_GPU,
                            "Skipping graphics storage buffer {} due to driver limit {}",
                            ssbo_index, max_bindings);
                return false;
            }
        }
    }
    channel_state->enabled_storage_buffers[stage] |= 1U << ssbo_index;
    channel_state->written_storage_buffers[stage] |= (is_written ? 1U : 0U) << ssbo_index;
    if constexpr (requires { runtime.ShouldLimitDynamicStorageBuffers(); }) {
        if (runtime.ShouldLimitDynamicStorageBuffers() && !already_enabled) {
            ++channel_state->total_graphics_storage_buffers;
        }
    }

    const bool native_turing = maxwell3d->GetNativeMacroEngine().native_turing;
    if (native_turing && Tegra::NativeRootTables::IsBank(cbuf_index)) {
        std::optional<u64> root_word;
        if ((cbuf_offset % 4) == 0 && cbuf_offset + sizeof(u64) <= Tegra::NativeRootTables::Size) {
            const u64 lo = maxwell3d->native_root_tables.Read(cbuf_index, cbuf_offset);
            const u64 hi = maxwell3d->native_root_tables.Read(cbuf_index, cbuf_offset + 4);
            root_word = lo | (hi << 32);
        }
        channel_state->storage_buffers[stage][ssbo_index] = StorageBufferBindingFromSlot(
            VideoCommon::ResolveSlotWord(root_word), GPUVAddr{cbuf_offset}, cbuf_index, is_written,
            true, {}, stage, ssbo_index, indirect_offset, is_bindless_cbuf);
        return (channel_state->storage_buffers[stage][ssbo_index].buffer_id != NULL_BUFFER_ID);
    }

    const auto& cbufs = maxwell3d->state.shader_stages[stage];
    const GPUVAddr ssbo_addr = cbufs.const_buffers[cbuf_index].address + cbuf_offset;
    channel_state->storage_buffers[stage][ssbo_index] =
        StorageBufferBinding(ssbo_addr, cbuf_index, is_written,
                             native_turing, {}, stage, ssbo_index, indirect_offset, is_bindless_cbuf);
    return (channel_state->storage_buffers[stage][ssbo_index].buffer_id != NULL_BUFFER_ID);
}

template <class P>
void BufferCache<P>::UnbindGraphicsTextureBuffers(size_t stage) {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcUnbindGraphicsTextureBuffers);
    channel_state->enabled_texture_buffers[stage] = 0;
    channel_state->written_texture_buffers[stage] = 0;
    channel_state->image_texture_buffers[stage] = 0;
}

template <class P>
void BufferCache<P>::BindGraphicsTextureBuffer(size_t stage, size_t tbo_index, GPUVAddr gpu_addr,
                                               u32 size, PixelFormat format, bool is_written,
                                               bool is_image) {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcBindGraphicsTextureBuffer);
    channel_state->enabled_texture_buffers[stage] |= 1U << tbo_index;
    channel_state->written_texture_buffers[stage] |= (is_written ? 1U : 0U) << tbo_index;
    if constexpr (SEPARATE_IMAGE_BUFFERS_BINDINGS) {
        channel_state->image_texture_buffers[stage] |= (is_image ? 1U : 0U) << tbo_index;
    }
    channel_state->texture_buffers[stage][tbo_index] =
        GetTextureBufferBinding(gpu_addr, size, format);
}

template <class P>
void BufferCache<P>::UnbindComputeStorageBuffers() {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcUnbindComputeStorageBuffers);
    if constexpr (requires { runtime.ShouldLimitDynamicStorageBuffers(); }) {
        if (runtime.ShouldLimitDynamicStorageBuffers()) {
            channel_state->total_compute_storage_buffers -=
                channel_state->enabled_compute_storage_buffers.Count();
        }
    }
    channel_state->enabled_compute_storage_buffers.Reset();
    channel_state->written_compute_storage_buffers.Reset();
    channel_state->dynamic_storage_pool_size = 0;
    channel_state->image_compute_texture_buffers = 0;
}

template <class P>
void BufferCache<P>::BindComputeStorageBuffer(size_t ssbo_index, u32 cbuf_index, u32 cbuf_offset, bool is_written,
                                              const Shader::StorageWriteExtent& write_extent, u32 indirect_offset,
                                              bool is_bindless_cbuf) {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcBindComputeStorageBuffer);
    if (ssbo_index >= channel_state->compute_storage_buffers.size()) [[unlikely]] {
        LOG_ERROR(HW_GPU, "Storage buffer index {} exceeds maximum storage buffer count",
                  ssbo_index);
        return;
    }
    const bool already_enabled =
        channel_state->enabled_compute_storage_buffers.Test(static_cast<u32>(ssbo_index));
    if constexpr (requires { runtime.ShouldLimitDynamicStorageBuffers(); }) {
        if (runtime.ShouldLimitDynamicStorageBuffers() && !already_enabled) {
            const u32 max_bindings = runtime.GetMaxDynamicStorageBuffers();
            if (channel_state->total_compute_storage_buffers >= max_bindings) {
                LOG_WARNING(HW_GPU,
                            "Skipping compute storage buffer {} due to driver limit {}",
                            ssbo_index, max_bindings);
                return;
            }
        }
    }
    channel_state->enabled_compute_storage_buffers.Set(static_cast<u32>(ssbo_index));
    channel_state->written_compute_storage_buffers.SetIf(static_cast<u32>(ssbo_index), is_written);
    if constexpr (requires { runtime.ShouldLimitDynamicStorageBuffers(); }) {
        if (runtime.ShouldLimitDynamicStorageBuffers() && !already_enabled) {
            ++channel_state->total_compute_storage_buffers;
        }
    }

    const auto& launch_desc = kepler_compute->launch_description;
    if (((launch_desc.const_buffer_enable_mask >> cbuf_index) & 1) == 0) {
        channel_state->compute_storage_buffers[ssbo_index] = NULL_BINDING;
        static Common::LogBudget budget{8};
        if (const auto note = budget.Next(); note.log) {
            LOG_WARNING(HW_GPU, "Skipped binding SSBO: cbuf index {} is not enabled (total {})",
                        cbuf_index, note.total);
        }
        return;
    }
    ASSERT(((launch_desc.const_buffer_enable_mask >> cbuf_index) & 1) != 0);

    const auto& cbufs = launch_desc.const_buffer_config;
    const GPUVAddr ssbo_addr = cbufs[cbuf_index].Address() + cbuf_offset;
    channel_state->compute_storage_buffers[ssbo_index] =
        ComputeStorageBufferBinding(ssbo_addr, cbuf_index, is_written, write_extent, ssbo_index,
                                    indirect_offset, is_bindless_cbuf);
}

template <class P>
void BufferCache<P>::BindComputeDynamicPointerPool(
    size_t base_ssbo_index, u32 pool_size, std::span<const Shader::DynamicPointerArray> arrays) {
    if (pool_size == 0) {
        channel_state->dynamic_storage_pool_size = 0;
        return;
    }
    if (pool_size > Shader::Info::MAX_DYNAMIC_STORAGE_POOL_SLOTS ||
        base_ssbo_index + pool_size > channel_state->compute_storage_buffers.size()) [[unlikely]] {
        LOG_ERROR(HW_GPU,
                  "Dynamic storage pool ({}+{}) exceeds compute storage buffer capacity {}",
                  base_ssbo_index, pool_size, channel_state->compute_storage_buffers.size());
        channel_state->dynamic_storage_pool_size = 0;
        return;
    }
    channel_state->dynamic_storage_pool_size = pool_size;
    for (u32 s = 0; s < pool_size; ++s) {
        const size_t ssbo_idx = base_ssbo_index + s;
        const bool already_enabled =
            channel_state->enabled_compute_storage_buffers.Test(static_cast<u32>(ssbo_idx));
        channel_state->enabled_compute_storage_buffers.Set(static_cast<u32>(ssbo_idx));
        channel_state->written_compute_storage_buffers.SetIf(static_cast<u32>(ssbo_idx), false);
        if constexpr (requires { runtime.ShouldLimitDynamicStorageBuffers(); }) {
            if (runtime.ShouldLimitDynamicStorageBuffers() && !already_enabled) {
                ++channel_state->total_compute_storage_buffers;
            }
        }
    }

    const auto& launch_desc = kepler_compute->launch_description;
    const auto& cbufs = launch_desc.const_buffer_config;
    static thread_local std::vector<u8> cbuf_bytes;
    static thread_local std::vector<std::pair<GPUVAddr, bool>> ptrs;
    ptrs.clear();

    u32 loaded_cbuf = ~0U;
    u32 loaded_size = 0;
    for (const Shader::DynamicPointerArray& arr : arrays) {
        if (arr.cbuf_index >= cbufs.size() ||
            ((launch_desc.const_buffer_enable_mask >> arr.cbuf_index) & 1U) == 0 ||
            arr.stride == 0) {
            continue;
        }
        if (loaded_cbuf != arr.cbuf_index) {
            loaded_cbuf = arr.cbuf_index;
            const GPUVAddr cb_addr = cbufs[arr.cbuf_index].Address();
            const u32 cb_sz = (std::min)(u32{cbufs[arr.cbuf_index].size}, 0x10000U);
            const u64 mapped = cb_addr != 0 ? gpu_memory->GetMemoryLayoutSize(cb_addr) : 0ULL;
            loaded_size = static_cast<u32>((std::min)(u64{cb_sz}, mapped));
            cbuf_bytes.resize(loaded_size);
            if (loaded_size > 0) {
                gpu_memory->ReadBlockUnsafe(cb_addr, cbuf_bytes.data(), loaded_size);
            }
        }
        for (u32 off = arr.base_offset; off + 8U <= loaded_size; off += arr.stride) {
            u64 raw{};
            std::memcpy(&raw, cbuf_bytes.data() + off, sizeof(raw));
            if (raw == 0) {
                continue;
            }
            if (arr.indirect_offset != VideoCommon::NO_TABLE_ENTRY) {
                const VideoCommon::TableEntry entry = VideoCommon::ResolveTableEntry(
                    raw, arr.indirect_offset,
                    [this](GPUVAddr addr) { return gpu_memory->GpuToCpuAddress(addr); },
                    [this](GPUVAddr addr) { return gpu_memory->Read<u64>(addr); });
                if (entry.null_reason) {
                    continue;
                }
                raw = entry.pointer;
            }
            ptrs.emplace_back(raw, arr.is_written);
        }
    }

    std::ranges::sort(ptrs, [](const auto& a, const auto& b) { return a.first < b.first; });

    u32 slot = 0;
    u32 overflow = 0;
    size_t idx = 0;
    constexpr u64 CLIP_HEADROOM = 1ULL << 20;
    while (idx < ptrs.size()) {
        const GPUVAddr ptr = ptrs[idx].first;
        const bool first_written = ptrs[idx].second;
        VideoCommon::NativeStorageEffects effects;
        Binding binding = ComputeNativeStorageBinding(
            ptr, first_written, gpu_memory->GetMemoryLayoutSize(ptr), {}, effects);
        if (effects.is_null || binding.size == 0) {
            ++idx;
            continue;
        }
        GPUVAddr range_base = binding.gpu_addr;
        GPUVAddr range_end = range_base + binding.size;
        bool any_written = first_written;
        GPUVAddr max_ptr = ptr;
        GPUVAddr max_written_ptr = first_written ? ptr : range_base;
        ++idx;
        const GPUVAddr coalesce_limit =
            (effects.clipped && binding.size > CLIP_HEADROOM) ? (range_end - CLIP_HEADROOM) : range_end;
        while (idx < ptrs.size() && ptrs[idx].first < coalesce_limit) {
            const auto [next_ptr, next_written] = ptrs[idx];
            if (next_ptr > max_ptr) {
                max_ptr = next_ptr;
            }
            if (next_written) {
                any_written = true;
                if (next_ptr > max_written_ptr) {
                    max_written_ptr = next_ptr;
                }
            }
            ++idx;
        }
        if (any_written && !first_written) {
            // Recompute with is_written=true so the bound end does not round past the contiguous run.
            VideoCommon::NativeStorageEffects write_effects;
            const Binding write_binding = ComputeNativeStorageBinding(
                ptr, true, gpu_memory->GetMemoryLayoutSize(ptr), {}, write_effects);
            if (!write_effects.is_null && write_binding.size != 0) {
                binding = write_binding;
                range_base = binding.gpu_addr;
                range_end = range_base + binding.size;
            }
        }
        const u64 needed_sync = (max_ptr - range_base) + native_storage_caps.sync_window_bytes;
        binding.sync_size = static_cast<u32>(
            (std::min)(u64{binding.size}, (std::max)(u64{binding.sync_size}, needed_sync)));
        if (any_written) {
            const u64 needed_mark =
                (max_written_ptr - range_base) + native_storage_caps.mark_window_bytes;
            binding.mark_size = static_cast<u32>(
                (std::min)(u64{binding.size}, (std::max)(u64{binding.mark_size}, needed_mark)));
        }
        if (slot < pool_size) {
            const size_t ssbo_idx = base_ssbo_index + slot;
            channel_state->compute_storage_buffers[ssbo_idx] = binding;
            channel_state->written_compute_storage_buffers.SetIf(static_cast<u32>(ssbo_idx),
                                                                 any_written);
            channel_state->dynamic_storage_pool_meta[slot] = {range_base, range_end};
            ++slot;
        } else {
            ++overflow;
        }
    }
    for (; slot < pool_size; ++slot) {
        const size_t ssbo_idx = base_ssbo_index + slot;
        channel_state->compute_storage_buffers[ssbo_idx] = NULL_BINDING;
        channel_state->written_compute_storage_buffers.SetIf(static_cast<u32>(ssbo_idx), false);
        channel_state->dynamic_storage_pool_meta[slot] = {0ULL, 0ULL};
    }
    if (overflow > 0) {
        static Common::LogBudget overflow_budget{8};
        if (const auto note = overflow_budget.Next(); note.log) {
            LOG_WARNING(HW_GPU,
                        "[DynamicPointerPool] {} coalesced range(s) exceeded pool capacity {} (total {})",
                        overflow, pool_size, note.total);
        }
    }
}

template <class P>
void BufferCache<P>::UnbindComputeTextureBuffers() {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcUnbindComputeTextureBuffers);
    channel_state->enabled_compute_texture_buffers = 0;
    channel_state->written_compute_texture_buffers = 0;
    channel_state->image_compute_texture_buffers = 0;
}

template <class P>
void BufferCache<P>::BindComputeTextureBuffer(size_t tbo_index, GPUVAddr gpu_addr, u32 size,
                                              PixelFormat format, bool is_written, bool is_image) {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcBindComputeTextureBuffer);
    if (tbo_index >= channel_state->compute_texture_buffers.size()) [[unlikely]] {
        LOG_ERROR(HW_GPU, "Texture buffer index {} exceeds maximum texture buffer count",
                  tbo_index);
        return;
    }
    channel_state->enabled_compute_texture_buffers |= 1U << tbo_index;
    channel_state->written_compute_texture_buffers |= (is_written ? 1U : 0U) << tbo_index;
    if constexpr (SEPARATE_IMAGE_BUFFERS_BINDINGS) {
        channel_state->image_compute_texture_buffers |= (is_image ? 1U : 0U) << tbo_index;
    }
    channel_state->compute_texture_buffers[tbo_index] =
        GetTextureBufferBinding(gpu_addr, size, format);
}

template <class P>
void BufferCache<P>::FlushCachedWrites() {
    memory_tracker.FlushCachedWrites();
}

template <class P>
bool BufferCache<P>::HasUncommittedFlushes() const noexcept {
    // download_lots=positional (docs/critical-path-study.md 10.152 SB2): a lot waiting for its packet counts too (a fence
    // with nothing up to its position then copies nothing, as a stub would).
    return !uncommitted_gpu_modified_ranges.Empty() || !committed_gpu_modified_ranges.empty() ||
           (download_lots_positional && lot_ring.HasPending(VideoCommon::DownloadLots::Kind::Download));
}

template <class P>
bool BufferCache<P>::HasUncommittedFlushesAtSeat() const {
    if (!uncommitted_gpu_modified_ranges.Empty() || !committed_gpu_modified_ranges.empty()) {
        return true;
    }
    if (!download_lots_positional || lot_ring.Empty()) {
        return false;
    }
    namespace DL = VideoCommon::DownloadLots;
    return lot_ring.HasPendingUpTo(DL::Kind::Download, DL::SubtractReach(LotSeat()));
}

template <class P>
void BufferCache<P>::AddToLot(VideoCommon::DownloadLots::Kind kind, DAddr addr, u64 size) {
    namespace DL = VideoCommon::DownloadLots;
    if (download_lots_positional) [[unlikely]] {
        const DL::Seat seat = LotSeat();
        if (DL::GoesPending(DL::Mode::Positional, seat)) {
            const DL::AddOutcome outcome = lot_ring.Add(kind, seat.preparing, seat.played, addr, size, LotCacheOf());
            if (VideoCommon::BackStats::Enabled()) {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.download_lots_back_folds, outcome.folded);
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.download_lots_pending_adds,
                                            outcome.added ? 1 : 0);
            }
            if (outcome.added) {
                return;
            }
            // A slot still held by a packet not played: the back waits for its slot before the half, so this must not
            // happen. The addition joins the cache's lot, as with direct (a commit before the packet may copy too early).
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.download_lots_slot_refusals, 1);
            if (!std::exchange(lot_error_logged, true)) {
                LOG_ERROR(HW_GPU, "[DownloadLots] the lot of packet {} found its slot held by a packet not played ({} "
                                  "played): added to the cache's lot; counted as slot refusals (must be 0)",
                          seat.preparing, seat.played);
            }
        }
    }
    LotCacheOf()(kind).Add(addr, size);
}

template <class P>
u64 BufferCache<P>::TakeLots() {
    namespace DL = VideoCommon::DownloadLots;
    const DL::Seat seat = LotSeat();
    if (lot_ring.Empty()) {
        return seat.position;
    }
    const std::uint32_t taken = lot_ring.FoldUpTo(seat.position, LotCacheOf());
    if (VideoCommon::BackStats::Enabled()) {
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.download_lots_taken, taken);
    }
    // Every lot of a packet played by the time of the commit is taken: a position below `played` would leave outputs of
    // the GPU's past to a later fence.
    if (const std::uint32_t left = lot_ring.HeldUpTo(seat.played); left != 0) [[unlikely]] {
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.download_lots_left_played, left);
        if (!std::exchange(lot_error_logged, true)) {
            LOG_ERROR(HW_GPU, "[DownloadLots] a commit at position {} left {} lots of packets played (up to {}); counted "
                              "as played lots left (must be 0)",
                      seat.position, left, seat.played);
        }
    }
    return seat.position;
}

template <class P>
void BufferCache<P>::AccumulateFlushes() {
    if (uncommitted_gpu_modified_ranges.Empty()) {
        return;
    }
    VideoCommon::LotCensus::NoteAccumulate(); // EDEN_LOT_CENSUS (SB1)
    committed_gpu_modified_ranges.emplace_back(std::move(uncommitted_gpu_modified_ranges));
}

template <class P>
bool BufferCache<P>::ShouldWaitAsyncFlushes() const noexcept {
    return (!async_buffers.empty() && async_buffers.front().has_value());
}

template <class P>
void BufferCache<P>::CommitAsyncFlushesHigh() {
    // docs/critical-path-study.md 10.152 SB2 rule 3 (download_lots=positional): the lots up to this commit's position join
    // the cache's; the later ones wait for a later commit.
    const u64 lot_position = download_lots_positional ? TakeLots() : VideoCommon::DownloadLots::kEverything;
    // EDEN_LOT_CENSUS (SB1): who seals the lot, and whether a packet newer than the one the render thread plays is queued.
    VideoCommon::LotCensus::NoteCommit(VideoCommon::LotCensus::Lot::Download,
                                       !uncommitted_gpu_modified_ranges.Empty() || !committed_gpu_modified_ranges.empty());
    AccumulateFlushes();

    if (committed_gpu_modified_ranges.empty()) {
        async_buffers.emplace_back(std::optional<Async_Buffer>{});
        return;
    }

    auto it = committed_gpu_modified_ranges.begin();
    while (it != committed_gpu_modified_ranges.end()) {
        auto& current_intervals = *it;
        auto next_it = std::next(it);
        while (next_it != committed_gpu_modified_ranges.end()) {
            next_it->ForEach([&current_intervals](DAddr start, DAddr end) {
                current_intervals.Subtract(start, end - start);
            });
            next_it++;
        }
        it++;
    }

    boost::container::small_vector<std::pair<BufferCopy, BufferId>, 16> downloads;
    u64 total_size_bytes = 0;
    u64 largest_copy = 0;
    for (const Common::RangeSet<DAddr>& range_set : committed_gpu_modified_ranges) {
        range_set.ForEach([&](DAddr interval_lower, DAddr interval_upper) {
            const std::size_t size = interval_upper - interval_lower;
            const DAddr device_addr = interval_lower;
            ForEachBufferInRange(device_addr, size, [&](BufferId buffer_id, Buffer& buffer) {
                const DAddr buffer_start = buffer.CpuAddr();
                const DAddr buffer_end = buffer_start + buffer.SizeBytes();
                const DAddr new_start = (std::max)(buffer_start, device_addr);
                const DAddr new_end = (std::min)(buffer_end, device_addr + size);
                memory_tracker.ForEachDownloadRange(
                    new_start, new_end - new_start, false,
                    [&](u64 device_addr_out, u64 range_size) {
                        const DAddr buffer_addr = buffer.CpuAddr();
                        const auto add_download = [&](DAddr start, DAddr end) {
                            const u64 new_offset = start - buffer_addr;
                            const u64 new_size = end - start;
                            downloads.push_back({
                                BufferCopy{
                                    .src_offset = new_offset,
                                    .dst_offset = total_size_bytes,
                                    .size = new_size,
                                },
                                buffer_id,
                            });
                            // Align up to avoid cache conflicts
                            constexpr u64 align = 64ULL;
                            constexpr u64 mask = ~(align - 1ULL);
                            total_size_bytes += (new_size + align - 1) & mask;
                            largest_copy = (std::max)(largest_copy, new_size);
                        };

                        gpu_modified_ranges.ForEachInRange(device_addr_out, range_size,
                                                           add_download);
                    });
            });
        });
    }
    committed_gpu_modified_ranges.clear();
    if (downloads.empty()) {
        async_buffers.emplace_back(std::optional<Async_Buffer>{});
        return;
    }
    auto download_staging = runtime.DownloadStagingBuffer(total_size_bytes, true);
    boost::container::small_vector<BufferCopy, 4> normalized_copies;
    runtime.PreCopyBarrier();
    for (auto& [copy, buffer_id] : downloads) {
        copy.dst_offset += download_staging.offset;
        const std::array copies{copy};
        BufferCopy second_copy{copy};
        Buffer& buffer = slot_buffers[buffer_id];
        second_copy.src_offset = static_cast<size_t>(buffer.CpuAddr()) + copy.src_offset;
        const DAddr orig_device_addr = static_cast<DAddr>(second_copy.src_offset);
        async_downloads.Add(orig_device_addr, copy.size);
        InvalidateWrittenMarkMemo();
        fence_rewrites.Committed(orig_device_addr, copy.size); // SB2-B2: this copy takes every write marked before it
        // ... but not one waiting in a lot after this commit's position (download_lots=positional): its mark stays.
        if (const u64 later = ForEachLaterWrite(lot_position, orig_device_addr, copy.size,
                                                [this](DAddr lower, DAddr upper) {
                                                    fence_rewrites.Add(lower, upper - lower);
                                                });
            later != 0 && VideoCommon::BackStats::Enabled()) [[unlikely]] {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.download_lots_later_bytes, later);
        }
        VideoCommon::LotCensus::NoteAdd(VideoCommon::LotCensus::Lot::InFlight); // EDEN_LOT_CENSUS (SB1)
        buffer.MarkUsage(copy.src_offset, copy.size);
        runtime.CopyBuffer(download_staging.buffer, buffer, copies, false);
        normalized_copies.push_back(second_copy);
    }
    runtime.PostCopyBarrier();
    // docs/draw-path-plan.md 32.182: the fence downloads, in any mode, against the reads' downloads of native_read_back.
    if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                       VideoCommon::BackStatsSelection::Level::Medium)) {
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.fence_download_batches, 1);
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.fence_download_bytes, total_size_bytes);
    }
    pending_downloads.emplace_back(std::move(normalized_copies));
    async_buffers.emplace_back(download_staging);
}

template <class P>
void BufferCache<P>::CommitAsyncFlushes() {
    CommitAsyncFlushesHigh();
}

template <class P>
void BufferCache<P>::PopAsyncFlushes() {
    PopAsyncBuffers();
}

template <class P>
void BufferCache<P>::PopAsyncBuffers() {
    if (async_buffers.empty()) {
        return;
    }
    if (!async_buffers.front().has_value()) {
        async_buffers.pop_front();
        return;
    }
    auto& downloads = pending_downloads.front();
    auto& async_buffer = async_buffers.front();
    // The fence manager calls PopAsyncBuffers only after completion.
    u8* base = VideoCommon::ReadDownload(runtime, *async_buffer, [] {}).data();
    const size_t base_offset = async_buffer->offset;
    for (const auto& copy : downloads) {
        const DAddr device_addr = static_cast<DAddr>(copy.src_offset);
        const u64 dst_offset = copy.dst_offset - base_offset;
        const u8* read_mapped_memory = base + dst_offset;
        async_downloads.ForEachInRange(device_addr, copy.size, [&](DAddr start, DAddr end, s32) {
            // EDEN_LIST_DIAG (part pop): a pop over a registered, not yet applied notice. Observed
            // only; the write below is the one of always.
            VideoCommon::ListDiag::NotePopHook(start, end, &read_mapped_memory[start - device_addr]);
            device_memory.WriteBlockUnsafe(start, &read_mapped_memory[start - device_addr],
                                           end - start);
            NoteGuestWrite(start, end - start);
            // docs/back-thread-split-plan.md 3.38: the copies for the medium storage line; the delivered bytes for the
            // D5 alarm, at every level.
            if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.buffer_download_copied_bytes, end - start);
            }
            if (VideoCommon::BackStats::Enabled()) {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.delivered_buffer_bytes_total, end - start);
            }
        });
        VideoCommon::LotCensus::NoteSub(VideoCommon::LotCensus::Lot::InFlight, true); // EDEN_LOT_CENSUS (SB1): the fence delivers its copy
        async_downloads.Subtract(device_addr, copy.size, [&](DAddr start, DAddr end) {
            // docs/critical-path-study.md 10.159 SB2-B2: the bytes the GPU wrote again since the commit keep their mark.
            const u64 kept = fence_rewrites.Landed(start, end, [&](DAddr lower, DAddr upper) {
                gpu_modified_ranges.Subtract(lower, upper - lower);
                InvalidateWrittenMarkMemo();
            });
            if (kept != 0 && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                          VideoCommon::BackStatsSelection::Level::Medium)) {
                VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.fence_rewrite_kept_bytes, kept);
            }
        });
        if (write_keeper) {
            write_keeper->NoteChanged(device_addr, copy.size);
        }
    }
    async_buffers_death_ring.emplace_back(*async_buffer);
    async_buffers.pop_front();
    pending_downloads.pop_front();
}

template <class P>
void BufferCache<P>::NoteCpuRead(DAddr addr, size_t size) {
    if (AsyncBufferDownloads() || size == 0) {
        return;
    }
    std::scoped_lock lock{cpu_read_mutex};
    size_t covered = 0;
    cpu_read_ranges.ForEachInRange(addr, size,
                                   [&](DAddr start, DAddr end) { covered += end - start; });
    if (covered < size) {
        cpu_read_ranges.Add(addr, size);
        InvalidateWrittenMarkMemo();
    }
    const DAddr begin = Common::AlignDown(addr, Core::DEVICE_PAGESIZE);
    const DAddr end = Common::AlignUp(addr + size, Core::DEVICE_PAGESIZE);
    if (end > begin) {
        TouchCpuReadPagesLocked(begin, end - begin);
    }
}

template <class P>
bool BufferCache<P>::IsRegionGpuModified(DAddr addr, size_t size) {
    DrawSides::BufferCacheEntry(DrawSides::Site::BcIsRegionGpuModified);
    // One lookup instead of visiting every range inside (~4% of the GPU thread for title 1's
    // inline uploads once GPU-written ranges are no longer cleared by downloads).
    // CQ4: the page map answers the negative queries; only a marked page goes to the tree.
    bool by_map = false;
    const bool modified = gpu_modified_ranges.Intersects(addr, size, by_map);
    if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Textures, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium tables and ranges line (3.38)
        namespace BackStats = VideoCommon::BackStats;
        BackStats::Add(BackStats::shared.gpu_modified_queries, 1);
        if (by_map) {
            BackStats::Add(BackStats::shared.gpu_modified_by_map, 1);
        }
        if (modified) {
            BackStats::Add(BackStats::shared.gpu_modified_true, 1);
        }
        if ((addr >> 12) == ((addr + (size != 0 ? size - 1 : 0)) >> 12)) {
            BackStats::Add(BackStats::shared.gpu_modified_one_page, 1);
        }
    }
    return modified;
}

template <class P>
VideoCommon::DrawPathStats::BindingHashes BufferCache<P>::HashDrawBindings() const {
    static thread_local std::vector<u64> words;
    const auto take = [] {
        const u64 hash = Common::CityHash64(reinterpret_cast<const char*>(words.data()), words.size() * sizeof(u64));
        words.clear();
        return hash;
    };
    const auto add = [](u64 slot, const Binding& binding) {
        words.push_back(slot);
        words.push_back(binding.device_addr);
        words.push_back(binding.size);
    };
    VideoCommon::DrawPathStats::BindingHashes hashes;
    words.clear();
    for (size_t stage = 0; stage < NUM_STAGES; ++stage) {
        ForEachEnabledBit(channel_state->enabled_uniform_buffer_masks[stage], [&](u32 index) {
            add(stage << 8 | index, channel_state->uniform_buffers[stage][index]);
        });
    }
    hashes.uniform = take();
    for (size_t stage = 0; stage < NUM_STAGES; ++stage) {
        ForEachEnabledBit(channel_state->enabled_storage_buffers[stage], [&](u32 index) {
            add(stage << 8 | index, channel_state->storage_buffers[stage][index]);
        });
    }
    hashes.storage = take();
    for (size_t index = 0; index < NUM_VERTEX_BUFFERS; ++index) {
        add(index, channel_state->vertex_buffers[index]);
    }
    hashes.vertex = take();
    add(0, channel_state->index_buffer);
    hashes.index = take();
    hashes.epoch = binding_epoch;
    return hashes;
}

template <class P>
bool BufferCache<P>::IsRegionRegistered(DAddr addr, size_t size) {
    const DAddr end_addr = addr + size;
    const u64 page_end = Common::DivCeil(end_addr, CACHING_PAGESIZE);
    for (u64 page = addr >> CACHING_PAGEBITS; page < page_end;) {
        const BufferId buffer_id = page_table[page];
        if (!buffer_id) {
            ++page;
            continue;
        }
        Buffer& buffer = slot_buffers[buffer_id];
        const DAddr buf_start_addr = buffer.CpuAddr();
        const DAddr buf_end_addr = buf_start_addr + buffer.SizeBytes();
        if (buf_start_addr < end_addr && addr < buf_end_addr) {
            return true;
        }
        page = Common::DivCeil(end_addr, CACHING_PAGESIZE);
    }
    return false;
}

template <class P>
typename BufferCache<P>::WriteImpact BufferCache<P>::ClassifyWrite(DAddr addr, size_t size) {
    // No test of registration (docs/draw-path-plan.md 20.1): WriteMemory marks the tracker and subtracts GPU ranges on pages
    // no buffer covers too, so "nothing registered" is quiet only when those two say it.
    bool by_map = false;
    if (gpu_modified_ranges.Intersects(addr, size, by_map)) {
        return WriteImpact::GpuModified;
    }
    if (WrittenTrackedEnabled()) {
        return memory_tracker.IsEngineWriteQuiet(addr, size) ? WriteImpact::Quiet : WriteImpact::Armed;
    }
    return memory_tracker.IsCpuWriteQuiet(addr, size) ? WriteImpact::Quiet : WriteImpact::Armed;
}

template <class P>
bool BufferCache<P>::IsRegionCpuModified(DAddr addr, size_t size) {
    return memory_tracker.IsRegionCpuModified(addr, size);
}

template <class P>
void BufferCache<P>::BindHostIndexBuffer() {
    Buffer& buffer = slot_buffers[channel_state->index_buffer.buffer_id];
    TouchBuffer(buffer, channel_state->index_buffer.buffer_id);
    const u32 offset = buffer.Offset(channel_state->index_buffer.device_addr);
    const u32 size = channel_state->index_buffer.size;
    const auto& draw_state = maxwell3d->draw_manager.draw_state;
    // UM-1 (docs/unified-memory-plan.md 4.2), statistics only: an inline index buffer is not read from the game's memory.
    if (VideoCommon::BackStats::UnifiedMemoryProbes()) {
        if (draw_state.inline_index_draw_indexes.empty()) {
            NoteUnifiedMemoryBinding(VideoCommon::UnifiedMemory::Kind::Index,
                                     channel_state->index_buffer.buffer_id != NULL_BUFFER_ID,
                                     channel_state->index_buffer.device_addr, size);
        } else {
            VideoCommon::BackStats::unified_memory.NoteInlineIndex();
        }
    }
    if (draw_state.inline_index_draw_indexes.empty()) {
        SynchronizeGeometry(VideoCommon::GeometryBindingMemo::IndexSlot, buffer, channel_state->index_buffer.buffer_id,
                            channel_state->index_buffer.device_addr, size);
    } else {
        if constexpr (USE_MEMORY_MAPS_FOR_UPLOADS) {
            auto upload_staging = runtime.UploadStagingBuffer(size);
            std::array<BufferCopy, 1> copies{{BufferCopy{.src_offset = upload_staging.offset, .dst_offset = 0, .size = size}}};
            std::memcpy(upload_staging.mapped_span.data(), draw_state.inline_index_draw_indexes.data(), size);
            runtime.CopyBuffer(buffer, upload_staging.buffer, copies, true);
        } else {
            buffer.ImmediateUpload(0, draw_state.inline_index_draw_indexes);
        }
    }
    if constexpr (HAS_FULL_INDEX_AND_PRIMITIVE_SUPPORT) {
        const u32 new_offset = offset + draw_state.index_buffer.first * u32(draw_state.index_buffer.FormatSizeInBytes());
        runtime.BindIndexBuffer(buffer, new_offset, size);
    } else {
        buffer.MarkUsage(offset, size);
        runtime.BindIndexBuffer(draw_state.topology, draw_state.index_buffer.format, draw_state.index_buffer.first, draw_state.index_buffer.count, buffer, offset, size);
    }
}

template <class P>
void BufferCache<P>::BindHostVertexBuffer(u32 index, Buffer& buffer, u32 offset, u32 size,
                                          u32 stride) {
    if constexpr (IS_OPENGL) {
        runtime.BindVertexBuffer(index, buffer, offset, size, stride);
    } else {
        runtime.BindVertexBuffer(index, buffer.Handle(), offset, size, stride);
    }
}

template <class P>
Binding& BufferCache<P>::VertexBufferSlot(u32 index) {
    ASSERT(index < NUM_VERTEX_BUFFERS);
    return v_buffer[index];
}

template <class P>
const Binding& BufferCache<P>::VertexBufferSlot(u32 index) const {
    ASSERT(index < NUM_VERTEX_BUFFERS);
    return v_buffer[index];
}

template <class P>
void BufferCache<P>::UpdateVertexBufferSlot(u32 index, const Binding& binding) {
    Binding& slot = VertexBufferSlot(index);
    if (slot.device_addr != binding.device_addr || slot.size != binding.size) {
        ++vertex_buffers_serial;
    }
    slot = binding;
    if (binding.buffer_id != NULL_BUFFER_ID && binding.size != 0) {
        enabled_vertex_buffers_mask |= (1u << index);
    } else {
        enabled_vertex_buffers_mask &= ~(1u << index);
    }
}

template <class P>
void BufferCache<P>::BindHostVertexBuffers() {

#ifdef __ANDROID__
    const bool use_optimized_vertex_buffers = Settings::values.use_optimized_vertex_buffers.GetValue();
#else
    constexpr bool use_optimized_vertex_buffers = true;
#endif

    if (use_optimized_vertex_buffers) {
        auto& flags = maxwell3d->dirty.flags;
        u32 enabled_mask = enabled_vertex_buffers_mask;
        if (enabled_mask == 0) {
            return;
        }
        const bool um_probes = VideoCommon::BackStats::UnifiedMemoryProbes();
        u32 vb_dirty_mask = ~0u;
        const bool fast_dirty_mask = DrawSplit::current_overlay == nullptr;
        if (fast_dirty_mask) [[likely]] {
            static_assert(Dirty::VertexBuffer31 < 64);
            using Flags = std::remove_reference_t<decltype(flags)>;
            static const Flags kVbDirtyBits{u64{0xFFFFFFFFULL} << Dirty::VertexBuffer0};
            vb_dirty_mask = static_cast<u32>((flags & kVbDirtyBits).to_ullong() >> Dirty::VertexBuffer0);
        }
        u32 clean_slots_mask = 0;
        if (!Settings::IsGPULevelHigh() && !um_probes) [[likely]] {
            const bool in_flight = write_keeper ? write_keeper->HasInFlightClaims() : false;
            if (write_keeper) {
                write_keeper->FoldPendingClaims();
            }
            const u64 cur_dirty_gen = VideoCommon::next_dirty_generation.load(std::memory_order_relaxed);
            if (!in_flight && vb_clean_channel == channel_state && vb_clean_dirty_gen == cur_dirty_gen &&
                vb_clean_binding_epoch == binding_epoch && vb_clean_frame_tick == frame_tick) {
                clean_slots_mask = vb_clean_mask;
            } else {
                vb_clean_channel = channel_state;
                vb_clean_mask = 0;
                vb_clean_dirty_gen = cur_dirty_gen;
                vb_clean_binding_epoch = binding_epoch;
                vb_clean_frame_tick = frame_tick;
            }
            if ((clean_slots_mask & enabled_mask) == enabled_mask) [[likely]] {
                bool any_dirty = false;
                if (fast_dirty_mask) [[likely]] {
                    any_dirty = (vb_dirty_mask & enabled_mask) != 0;
                } else {
                    u32 scan = enabled_mask;
                    while (scan != 0) {
                        const u32 idx = std::countr_zero(scan);
                        scan &= (scan - 1);
                        if (DrawSplit::ReadFlag(flags, Dirty::VertexBuffer0 + idx)) {
                            any_dirty = true;
                            break;
                        }
                    }
                }
                if (!any_dirty) {
                    if (VideoCommon::BackStats::Enabled()) {
                        VideoCommon::BackStats::AddSingleWriter(
                            VideoCommon::BackStats::shared.geometry_bind_memo.sync_hits,
                            static_cast<u64>(std::popcount(enabled_mask)));
                    }
                    return;
                }
            }
        }
        // Default-initialize instead of aggregate `{}` to avoid zeroing 1 KiB of static_vector storage per draw.
        HostBindings<Buffer> bindings;
        u32 last_index = (std::numeric_limits<u32>::max)();
        const auto flush_bindings = [&]() {
            if (bindings.buffers.empty()) {
                return;
            }
            bindings.max_index = bindings.min_index + static_cast<u32>(bindings.buffers.size());
            runtime.BindVertexBuffers(bindings);
            bindings.buffers.clear();
            bindings.offsets.clear();
            bindings.sizes.clear();
            bindings.strides.clear();
            bindings.min_index = NUM_VERTEX_BUFFERS;
            bindings.max_index = 0;
            last_index = (std::numeric_limits<u32>::max)();
        };
        u32 newly_clean_mask = 0;
        while (enabled_mask != 0) {
            const u32 index = std::countr_zero(enabled_mask);
            enabled_mask &= (enabled_mask - 1);
            const u32 bit = 1u << index;
            const bool is_dirty = fast_dirty_mask ? ((vb_dirty_mask & bit) != 0)
                                                  : DrawSplit::ReadFlag(flags, Dirty::VertexBuffer0 + index);
            if ((clean_slots_mask & bit) != 0 && !is_dirty) {
                if (VideoCommon::BackStats::Enabled()) {
                    VideoCommon::BackStats::AddSingleWriter(
                        VideoCommon::BackStats::shared.geometry_bind_memo.sync_hits, 1);
                }
                flush_bindings();
                continue;
            }
            const Binding& binding = VertexBufferSlot(index);
            Buffer& buffer = slot_buffers[binding.buffer_id];
            TouchBuffer(buffer, binding.buffer_id);
            SynchronizeGeometry(index, buffer, binding.buffer_id, binding.device_addr, binding.size);
            newly_clean_mask |= bit;
            // UM-1 (docs/unified-memory-plan.md 4.2), statistics only: every enabled vertex buffer, each draw.
            if (um_probes) [[unlikely]] {
                NoteUnifiedMemoryBinding(VideoCommon::UnifiedMemory::Kind::Vertex, binding.buffer_id != NULL_BUFFER_ID,
                                         binding.device_addr, binding.size);
            }
            if (!is_dirty) {
                flush_bindings();
                continue;
            }
            DrawSplit::WriteFlag(flags, Dirty::VertexBuffer0 + index, false, DrawSides::Site::DirtyVertexBuffers);
            const u32 stride = maxwell3d->regs.vertex_streams[index].stride;
            const u32 offset = buffer.Offset(binding.device_addr);
            buffer.MarkUsage(offset, binding.size);
            if (!bindings.buffers.empty() && index != last_index + 1) {
                flush_bindings();
            }
            if (bindings.buffers.empty()) {
                bindings.min_index = index;
            }
            bindings.buffers.push_back(&buffer);
            bindings.offsets.push_back(offset);
            bindings.sizes.push_back(binding.size);
            bindings.strides.push_back(stride);
            last_index = index;
        }
        flush_bindings();
        if (!Settings::IsGPULevelHigh() && !um_probes) [[likely]] {
            const bool in_flight_after = write_keeper ? write_keeper->HasInFlightClaims() : false;
            if (!in_flight_after) {
                const u64 post_dirty_gen = VideoCommon::next_dirty_generation.load(std::memory_order_relaxed);
                if (vb_clean_channel == channel_state && vb_clean_dirty_gen == post_dirty_gen &&
                    vb_clean_binding_epoch == binding_epoch && vb_clean_frame_tick == frame_tick) {
                    vb_clean_mask |= newly_clean_mask;
                } else {
                    vb_clean_channel = channel_state;
                    vb_clean_mask = enabled_vertex_buffers_mask;
                    vb_clean_dirty_gen = post_dirty_gen;
                    vb_clean_binding_epoch = binding_epoch;
                    vb_clean_frame_tick = frame_tick;
                }
            }
        }
    } else {
        HostBindings<typename P::Buffer> host_bindings;
        bool any_valid{false};
        auto& flags = maxwell3d->dirty.flags;
        for (u32 index = 0; index < NUM_VERTEX_BUFFERS; ++index) {
            const Binding& binding = channel_state->vertex_buffers[index];
            Buffer& buffer = slot_buffers[binding.buffer_id];
            TouchBuffer(buffer, binding.buffer_id);
            SynchronizeBuffer(buffer, binding.device_addr, binding.size);
            if (!DrawSplit::ReadFlag(flags, Dirty::VertexBuffer0 + index)) {
                continue;
            }
            DrawSplit::WriteFlag(flags, Dirty::VertexBuffer0 + index, false, DrawSides::Site::DirtyVertexBuffers);

            host_bindings.min_index = (std::min)(host_bindings.min_index, index);
            host_bindings.max_index = (std::max)(host_bindings.max_index, index);
            any_valid = true;
        }

        if (any_valid) {
            host_bindings.max_index++;
            for (u32 index = host_bindings.min_index; index < host_bindings.max_index; index++) {
                DrawSplit::WriteFlag(flags, Dirty::VertexBuffer0 + index, false, DrawSides::Site::DirtyVertexBuffers);

                const Binding& binding = channel_state->vertex_buffers[index];
                Buffer& buffer = slot_buffers[binding.buffer_id];

                const u32 stride = maxwell3d->regs.vertex_streams[index].stride;
                const u32 offset = buffer.Offset(binding.device_addr);
                buffer.MarkUsage(offset, binding.size);

                host_bindings.buffers.push_back(&buffer);
                host_bindings.offsets.push_back(offset);
                host_bindings.sizes.push_back(binding.size);
                host_bindings.strides.push_back(stride);
            }
            runtime.BindVertexBuffers(host_bindings);
        }
    }
}

template <class P>
void BufferCache<P>::BindHostDrawIndirectBuffers() {
    const auto bind_buffer = [this](const Binding& binding) {
        Buffer& buffer = slot_buffers[binding.buffer_id];
        TouchBuffer(buffer, binding.buffer_id);
        SynchronizeBuffer(buffer, binding.device_addr, binding.size);
    };
    if (current_draw_indirect->include_count) {
        bind_buffer(channel_state->count_buffer_binding);
    }
    bind_buffer(channel_state->indirect_buffer_binding);
}

template <class P>
void BufferCache<P>::BindHostGraphicsUniformBuffers(size_t stage, bool drain_uniforms) {
    if (drain_uniforms) {
        PrepareGraphicsUniforms();
    }
    u32 dirty = ~0U;
    if constexpr (HAS_PERSISTENT_UNIFORM_BUFFER_BINDINGS) {
        dirty = std::exchange(channel_state->dirty_uniform_buffers[stage], 0);
    }
    u32 binding_index = 0;
    const bool native_turing = maxwell3d->GetNativeMacroEngine().native_turing;
    namespace BackStats = VideoCommon::BackStats;
    using BackStatsGroup = VideoCommon::BackStatsSelection::Group;
    using BackStatsLevel = VideoCommon::BackStatsSelection::Level;
    const bool can_pool_fast =
        !IS_OPENGL && uniform_pool_enabled && uniform_pool_fast_policy &&
        !BackStats::Probes(BackStatsGroup::Descriptors, BackStatsLevel::Full) &&
        !BackStats::UnifiedMemoryProbes();
    u64 pool_tick = 0;
    if constexpr (!IS_OPENGL && requires { runtime.CurrentTick(); }) {
        if (can_pool_fast) [[likely]] {
            pool_tick = runtime.CurrentTick();
        }
    }
    const auto& stage_bindings = channel_state->uniform_buffers[stage];
    const auto& stage_sizes = (*channel_state->uniform_buffer_sizes)[stage];
    auto& stage_hints = uniform_pool_slot_hints[stage];
    ForEachEnabledBit(channel_state->enabled_uniform_buffer_masks[stage], [&](u32 index) {
        if constexpr (!IS_OPENGL && requires(DAddr a, u32 s, u64 t, u16& h) {
                          runtime.BindPooledUniform(a, s, t, h);
                      }) {
            if (can_pool_fast && !(native_turing && Tegra::NativeRootTables::IsBank(index))) [[likely]] {
                const Binding& binding = stage_bindings[index];
                const u32 size = (std::min)(binding.size, stage_sizes[index]);
                if (binding.buffer_id != NULL_BUFFER_ID && binding.device_addr != 0 && size != 0) [[likely]] {
                    ++channel_state->uniform_cache_shots[0];
                    if (runtime.BindPooledUniform(binding.device_addr, size, pool_tick,
                                                  stage_hints[index])) [[likely]] {
                        channel_state->fast_bound_uniform_buffers[stage] |= 1u << binding_index;
                        channel_state->uniform_buffer_binding_sizes[stage][binding_index] = size;
                        if constexpr (NEEDS_BIND_UNIFORM_INDEX) {
                            ++binding_index;
                        }
                        return;
                    }
                    const bool needs_bind = ((dirty >> index) & 1) != 0;
                    BindHostGraphicsUniformBuffer(stage, index, binding_index, needs_bind, true);
                    if constexpr (NEEDS_BIND_UNIFORM_INDEX) {
                        ++binding_index;
                    }
                    return;
                }
            }
        }
        const bool needs_bind = ((dirty >> index) & 1) != 0;
        BindHostGraphicsUniformBuffer(stage, index, binding_index, needs_bind, false);
        if constexpr (NEEDS_BIND_UNIFORM_INDEX) {
            ++binding_index;
        }
    });
}

template <class P>
void BufferCache<P>::BindHostGraphicsUniformBuffer(size_t stage, u32 index, u32 binding_index, bool needs_bind,
                                                   bool pool_already_checked) {
    if (!pool_already_checked) {
        ++channel_state->uniform_cache_shots[0];
    }
    if (maxwell3d->GetNativeMacroEngine().native_turing && Tegra::NativeRootTables::IsBank(index)) {
        if (!uniform_pool_enabled) [[unlikely]] {
            ClearUniformKeep(stage, index);
        }
        const auto& words = maxwell3d->native_root_tables.Data(index);
        const std::span<const u8> data{reinterpret_cast<const u8*>(words.data()), sizeof(words)};
        if ((*channel_state->uniform_buffer_sizes)[stage][index] > data.size())
            throw Shader::NotImplementedException("Native root-table access exceeds table size");
        namespace BackStats = VideoCommon::BackStats;
        using BackStatsGroup = VideoCommon::BackStatsSelection::Group;
        using BackStatsLevel = VideoCommon::BackStatsSelection::Level;
        if constexpr (IS_OPENGL) {
            runtime.BindFastUniformBuffer(stage, binding_index, static_cast<u32>(data.size()));
            runtime.PushFastUniformBuffer(stage, binding_index, data);
        } else {
            bool used_root_pool = false;
            if constexpr (requires {
                              runtime.BindOrCopyRootTable(nullptr, u32{}, u64{}, data, false);
                          }) {
                if (uniform_pool_enabled &&
                    !BackStats::Probes(BackStatsGroup::Descriptors, BackStatsLevel::Full)) {
                    const auto keep_mode = Core::Policy::Session().uniform_keep_reuse;
                    runtime.BindOrCopyRootTable(
                        &maxwell3d->native_root_tables, index,
                        maxwell3d->native_root_tables.Generation(index), data,
                        keep_mode == Core::Policy::UniformKeepReuse::PoolVerify);
                    used_root_pool = true;
                }
            }
            if (!used_root_pool) {
                const auto mapped = runtime.BindMappedUniformBuffer(stage, binding_index,
                                                                    static_cast<u32>(data.size()));
                std::memcpy(mapped.data(), data.data(), data.size());
            }
        }
        // V10.3 item 1 (docs/speed-round.md), statistics only: a root table's bytes are copied too; item 2, how many.
        // V10.7: each only when its line prints (item 1, the draw coherence line; item 2, the fast uniform line).
        auto& draw_stats = BackStats::draw_thread;
        if (BackStats::Probes(BackStatsGroup::Storage, BackStatsLevel::Full)) {
            ++draw_stats.uniform_root_calls;
            draw_stats.uniform_root_bytes += data.size();
        }
        if (BackStats::Probes(BackStatsGroup::Descriptors, BackStatsLevel::Full)) {
            draw_stats.uniform_bytes_hash = Common::CityHash64WithSeeds(
                reinterpret_cast<const char*>(data.data()), data.size(), draw_stats.uniform_bytes_hash,
                stage << 8 | index);
        }
        channel_state->fast_bound_uniform_buffers[stage] |= 1u << binding_index;
        channel_state->uniform_buffer_binding_sizes[stage][binding_index] = static_cast<u32>(data.size());
        return;
    }

    const Binding& binding = channel_state->uniform_buffers[stage][index];
    const DAddr device_addr = binding.device_addr;
    const u32 size = (std::min)(binding.size, (*channel_state->uniform_buffer_sizes)[stage][index]);
    const bool has_host_buffer = binding.buffer_id != NULL_BUFFER_ID;
    bool pool_fast_checked = pool_already_checked;
    if constexpr (!IS_OPENGL && requires(DAddr addr, u32 sz) { runtime.BindPooledUniform(addr, sz); }) {
        namespace BackStats = VideoCommon::BackStats;
        using BackStatsGroup = VideoCommon::BackStatsSelection::Group;
        using BackStatsLevel = VideoCommon::BackStatsSelection::Level;
        // P2-A (10.247 item 2): fast-path rebind before slot_buffers/UniformMaybeGpuModified/TouchBuffer.
        // On miss (including same-draw invalidation by an earlier stage's writable storage), fall straight
        // through to the resolved binding.buffer_id so GPU-modified buffers bind the real GPU buffer.
        if (!pool_fast_checked && CanTryUniformPoolFastPath(
                uniform_pool_enabled,
                uniform_pool_fast_policy,
                device_addr, size, has_host_buffer,
                BackStats::Probes(BackStatsGroup::Descriptors, BackStatsLevel::Full),
                BackStats::UnifiedMemoryProbes())) {
            if (runtime.BindPooledUniform(device_addr, size)) {
                channel_state->fast_bound_uniform_buffers[stage] |= 1u << binding_index;
                channel_state->uniform_buffer_binding_sizes[stage][binding_index] = size;
                return;
            }
            pool_fast_checked = true;
        }
    }
    Buffer& buffer = slot_buffers[binding.buffer_id];
    const u32 offset = has_host_buffer ? buffer.Offset(device_addr) : 0;
    const u32 alignment = [&]() -> u32 {
        if constexpr (IS_OPENGL) {
            return 1;
        } else {
            return has_host_buffer ? runtime.GetUniformBufferAlignment() : 1;
        }
    }();
    const bool needs_alignment_stream =
        !IS_OPENGL && has_host_buffer && alignment > 1 && (offset % alignment) != 0;
    const bool use_fast_buffer = ShouldUseFastUniformBuffer(
        has_host_buffer, offset, alignment, size, channel_state->uniform_buffer_skip_cache_size,
        [&] { return UniformMaybeGpuModified(device_addr, size); }, IS_OPENGL);
    // UM-1 (docs/unified-memory-plan.md 4.2), statistics only: the binding as this draw uses it, before the paths split.
    if (VideoCommon::BackStats::UnifiedMemoryProbes()) [[unlikely]] {
        NoteUnifiedMemoryBinding(use_fast_buffer ? VideoCommon::UnifiedMemory::Kind::FastUniform
                                                 : VideoCommon::UnifiedMemory::Kind::CachedUniform,
                                 has_host_buffer, device_addr, size);
    }
    if (use_fast_buffer) {
        if constexpr (IS_OPENGL) {
            if (runtime.HasFastBufferSubData()) {
                TouchBuffer(buffer, binding.buffer_id);
                // Fast path for Nvidia
                const bool should_fast_bind =
                    !HasFastUniformBufferBound(stage, binding_index) ||
                    channel_state->uniform_buffer_binding_sizes[stage][binding_index] != size;
                if (should_fast_bind) {
                    // We only have to bind when the currently bound buffer is not the fast version
                    channel_state->fast_bound_uniform_buffers[stage] |= 1u << binding_index;
                    channel_state->uniform_buffer_binding_sizes[stage][binding_index] = size;
                    runtime.BindFastUniformBuffer(stage, binding_index, size);
                }
                const auto span = ImmediateBufferWithData(device_addr, size);
                runtime.PushFastUniformBuffer(stage, binding_index, span);
                return;
            }
        }
        namespace BackStats = VideoCommon::BackStats;
        using BackStatsGroup = VideoCommon::BackStatsSelection::Group;
        using BackStatsLevel = VideoCommon::BackStatsSelection::Level;
        if constexpr (requires(size_t s, u32 slot, DAddr addr, u32 sz) {
                          runtime.RebindKeptUniform(s, slot, addr, sz);
                      }) {
            const auto keep_mode = Core::Policy::Session().uniform_keep_reuse;
            const bool ubo_opt = keep_mode == Core::Policy::UniformKeepReuse::On;
            const bool ubo_verify = keep_mode == Core::Policy::UniformKeepReuse::Verify;
            const auto verify = [&](auto&& compare) {
                tmp_buffer.resize_destructive(size);
                bool unmapped = false;
                const auto read_end = verify_uniform_writes->Read([&] {
                    device_memory.ReadBlockUnsafe(device_addr, tmp_buffer.data(), size, &unmapped);
                });
                if (unmapped) {
                    LOG_ERROR(HW_Memory, "[UniformKeep] unmapped device read at {:#x}, size={}",
                              device_addr, size);
                }
                if (!read_end) {
                    ++ubo_verify_incomplete;
                } else {
                    bool comparable = false;
                    const bool ok = compare(
                        std::span<const u8>{tmp_buffer.data(), size}, comparable);
                    if (comparable && ok) {
                        ++ubo_verify_checked;
                    } else if (comparable) {
                        using Mismatch = VerifyUniformWriteLog::Mismatch;
                        switch (verify_uniform_writes->Classify(uniform_stage_drain_seq, *read_end,
                                                               device_addr, device_addr + size)) {
                        case Mismatch::ConcurrentExternalWrite:
                            ++ubo_verify_concurrent;
                            break;
                        case Mismatch::Overflow:
                            ++ubo_verify_overflow;
                            break;
                        case Mismatch::GlobalEpoch:
                            ++ubo_verify_global;
                            break;
                        case Mismatch::MissedInvalidation:
                            ++ubo_verify_checked;
                            ++ubo_verify_mismatches;
                            static Common::LogBudget mismatch_budget{20};
                            if (const auto note = mismatch_budget.Next(); note.log) {
                                LOG_ERROR(HW_GPU,
                                          "[UniformKeep] verify mismatch #{}: stage={} slot={} addr={:#x} size={:#x}",
                                          note.total, stage, index, device_addr, size);
                            }
                            break;
                        }
                    }
                }
            };
            if (uniform_pool_enabled && device_addr != 0 && size != 0 &&
                !BackStats::Probes(BackStatsGroup::Descriptors, BackStatsLevel::Full)) [[likely]] {
                channel_state->fast_bound_uniform_buffers[stage] |= 1u << binding_index;
                channel_state->uniform_buffer_binding_sizes[stage][binding_index] = size;
                const bool shadow_mode = keep_mode == Core::Policy::UniformKeepReuse::PoolVerify;
                if (shadow_mode) {
                    if (const auto* pooled = runtime.FindPooledUniform(device_addr, size)) {
                        verify([&](std::span<const u8> bytes, bool& comparable) {
                            return runtime.VerifyPooledUniform(*pooled, bytes, comparable);
                        });
                        TouchBuffer(buffer, binding.buffer_id);
                        const auto upload = runtime.BindMappedUniformBuffer(stage, binding_index, size);
                        device_memory.ReadBlockUnsafe(device_addr, upload.data(), size);
                        return;
                    }
                } else if (!pool_fast_checked && runtime.BindPooledUniform(device_addr, size)) {
                    return;
                }

                TouchBuffer(buffer, binding.buffer_id);
                PublishUniformKeepPages(device_addr, size);
                if (needs_alignment_stream && IsRegionGpuModified(device_addr, size)) [[unlikely]] {
                    // Only a misaligned fast UBO skips UniformMaybeGpuModified and could insert over a GPU-modified
                    // range; invalidate WrittenMarkMemo in that rare case so MarkWrittenBuffer invalidates the pool.
                    InvalidateWrittenMarkMemo();
                }
                std::optional<std::size_t> inserted_slot;
                const auto upload = runtime.CopyPooledUniform(device_addr, size, &inserted_slot);
                if (inserted_slot) {
                    uniform_pool_slot_hints[stage][index] = static_cast<u16>(*inserted_slot);
                }
                if (shadow_mode) {
                    tmp_buffer.resize_destructive(size);
                    device_memory.ReadBlockUnsafe(device_addr, tmp_buffer.data(), size);
                    const std::span<const u8> bytes{tmp_buffer.data(), size};
                    std::memcpy(upload.data(), bytes.data(), size);
                    runtime.RecordPooledUniformShadow(inserted_slot, bytes);
                } else {
                    device_memory.ReadBlockUnsafe(device_addr, upload.data(), size);
                }
                return;
            }
            if ((ubo_opt || ubo_verify) && !BackStats::Probes(BackStatsGroup::Descriptors, BackStatsLevel::Full)) {
                const auto& keep = uniform_keeps[stage][index];
                if (keep.kept && keep.addr == device_addr && keep.size == size) {
                    if (ubo_verify) {
                        verify([&](std::span<const u8> bytes, bool& comparable) {
                            return runtime.VerifyKeptUniform(stage, index, device_addr, bytes, comparable);
                        });
                    } else if (ubo_opt && runtime.RebindKeptUniform(stage, index, device_addr, size)) {
                        channel_state->fast_bound_uniform_buffers[stage] |= 1u << binding_index;
                        channel_state->uniform_buffer_binding_sizes[stage][binding_index] = size;
                        return;
                    }
                }
            }
            TouchBuffer(buffer, binding.buffer_id);
            channel_state->fast_bound_uniform_buffers[stage] |= 1u << binding_index;
            channel_state->uniform_buffer_binding_sizes[stage][binding_index] = size;
            // Stream buffer path to avoid stalling on non-Nvidia drivers or Vulkan
            const bool track_keep = (ubo_opt || ubo_verify) && device_addr != 0 && size > 0;
            const std::span<u8> span = runtime.BindMappedUniformBuffer(
                stage, binding_index, size, track_keep ? device_addr : DAddr{0}, index);
            // V10.3 item 2 (docs/speed-round.md), statistics only: how many copies; V10.7, only for the fast uniform line.
            auto& draw_stats = BackStats::draw_thread;
            if (BackStats::Probes(BackStatsGroup::Storage, BackStatsLevel::Full)) {
                ++draw_stats.uniform_fast_calls;
                draw_stats.uniform_fast_bytes += size;
            }
            if (!BackStats::Probes(BackStatsGroup::Descriptors, BackStatsLevel::Full)) {
                if (track_keep) {
                    PublishUniformKeepPages(device_addr, size);
                }
                if (ubo_verify && track_keep) {
                    tmp_buffer.resize_destructive(size);
                    device_memory.ReadBlockUnsafe(device_addr, tmp_buffer.data(), size);
                    const std::span<const u8> guest_bytes{tmp_buffer.data(), size};
                    std::memcpy(span.data(), guest_bytes.data(), size);
                    runtime.RecordKeptUniformShadow(stage, index, guest_bytes);
                    SetUniformKeep(stage, index, device_addr, size);
                } else {
                    device_memory.ReadBlockUnsafe(device_addr, span.data(), size);
                    if (track_keep) {
                        SetUniformKeep(stage, index, device_addr, size);
                    }
                }
                return;
            }
            if (!uniform_pool_enabled) [[unlikely]] {
                ClearUniformKeep(stage, index);
            }
            // V10.3 item 1, statistics only (V10.7: only for the draw coherence line): the bytes this draw copied, chained
            // by slot. The span is mapped GPU memory (write-combined on the host): reading it back to hash cost hundreds of
            // microseconds per draw, so the bytes are read once into ordinary memory, hashed there and copied to the span.
            static thread_local std::vector<u8> stats_copy;
            stats_copy.resize(size);
            device_memory.ReadBlockUnsafe(device_addr, stats_copy.data(), size);
            std::memcpy(span.data(), stats_copy.data(), size);
            draw_stats.uniform_bytes_hash = Common::CityHash64WithSeeds(
                reinterpret_cast<const char*>(stats_copy.data()), size, draw_stats.uniform_bytes_hash, stage << 8 | index);
            return;
        } else {
            TouchBuffer(buffer, binding.buffer_id);
            channel_state->fast_bound_uniform_buffers[stage] |= 1u << binding_index;
            channel_state->uniform_buffer_binding_sizes[stage][binding_index] = size;
            const std::span<u8> span = runtime.BindMappedUniformBuffer(stage, binding_index, size);
            auto& draw_stats = BackStats::draw_thread;
            if (BackStats::Probes(BackStatsGroup::Storage, BackStatsLevel::Full)) {
                ++draw_stats.uniform_fast_calls;
                draw_stats.uniform_fast_bytes += size;
            }
            if (!BackStats::Probes(BackStatsGroup::Descriptors, BackStatsLevel::Full)) {
                device_memory.ReadBlockUnsafe(device_addr, span.data(), size);
                return;
            }
            static thread_local std::vector<u8> stats_copy;
            stats_copy.resize(size);
            device_memory.ReadBlockUnsafe(device_addr, stats_copy.data(), size);
            std::memcpy(span.data(), stats_copy.data(), size);
            draw_stats.uniform_bytes_hash = Common::CityHash64WithSeeds(
                reinterpret_cast<const char*>(stats_copy.data()), size, draw_stats.uniform_bytes_hash, stage << 8 | index);
            return;
        }
    }
    if (!uniform_pool_enabled) [[unlikely]] {
        ClearUniformKeep(stage, index);
    }
    TouchBuffer(buffer, binding.buffer_id);
    // Classic cached path
    if (SynchronizeBuffer(buffer, device_addr, size)) {
        ++channel_state->uniform_cache_hits[0];
    }
    // Skip binding if it's not needed and if the bound buffer is not the fast version
    // This exists to avoid instances where the fast buffer is bound and a GPU write happens
    needs_bind |= HasFastUniformBufferBound(stage, binding_index);
    if constexpr (HAS_PERSISTENT_UNIFORM_BUFFER_BINDINGS) {
        needs_bind |= channel_state->uniform_buffer_binding_sizes[stage][binding_index] != size;
    }
    if (!needs_bind) {
        return;
    }
    if constexpr (IS_OPENGL) {
        // Mark the index as dirty if offset doesn't match
        const bool is_copy_bind = offset != 0 && !runtime.SupportsNonZeroUniformOffset();
        channel_state->dirty_uniform_buffers[stage] |= (is_copy_bind ? 1U : 0U) << index;
    }
    if constexpr (HAS_PERSISTENT_UNIFORM_BUFFER_BINDINGS) {
        channel_state->uniform_buffer_binding_sizes[stage][binding_index] = size;
    }
    buffer.MarkUsage(offset, size);
    if constexpr (NEEDS_BIND_UNIFORM_INDEX) {
        runtime.BindUniformBuffer(stage, binding_index, buffer, offset, size);
    } else {
        runtime.BindUniformBuffer(buffer, offset, size);
    }
    channel_state->fast_bound_uniform_buffers[stage] &= ~(1u << binding_index);
}

template <class P>
void BufferCache<P>::PrepareGroupedStorage(std::span<const std::pair<Binding*, bool>> bindings,
                                           std::vector<MultiRangeSegment>& pool) {
    if constexpr (requires { runtime.UseGroupedStorage(); }) {
        if (bindings.empty()) {
            return;
        }
        size_t valid_count = 0;
        size_t first_valid = 0;
        bool any_written = false;
        for (size_t i = 0; i < bindings.size(); ++i) {
            auto& [binding, written] = bindings[i];
            if (binding->gpu_addr > std::numeric_limits<u64>::max() - binding->size)
                throw Shader::RuntimeError("Storage address range overflow");
            binding->segment_count = binding->segment_offset = binding->segment_size = 0;
            binding->segment_written = false;
            if (binding->gpu_addr != 0 && binding->size != 0) {
                if (valid_count == 0) {
                    first_valid = i;
                }
                ++valid_count;
                any_written |= written;
            }
        }
        if (valid_count == 0) {
            return;
        }
        const size_t memo_as_id = gpu_memory->GetID();
        const u64 memo_gen = gpu_memory->CommandMapGeneration();
        const auto single_seg_slot = [](GPUVAddr addr, u32 sz) noexcept -> size_t {
            return static_cast<size_t>(((addr >> 8) ^ (addr >> 18) ^ (u64{sz} * 0x9E3779B97F4A7C15ULL)) &
                                       (SINGLE_SEG_MEMO_SIZE - 1));
        };
        const auto try_single_seg_hit = [&](GPUVAddr addr, u32 sz, DAddr& out_dev,
                                            SingleSegMemoEntry*& out_entry) noexcept -> bool {
            SingleSegMemoEntry& entry = single_seg_memo[single_seg_slot(addr, sz)];
            if (entry.valid && entry.address_space == memo_as_id && entry.generation == memo_gen &&
                entry.gpu_addr == addr && entry.size == sz) {
                out_dev = entry.device_addr;
                out_entry = &entry;
                return true;
            }
            out_entry = nullptr;
            return false;
        };
        const auto store_single_seg = [&](GPUVAddr addr, DAddr dev_addr, u32 sz,
                                          BufferId buf_id = NULL_BUFFER_ID,
                                          u64 buf_epoch = 0) noexcept {
            // Reader protocol: keep only when no mapping change was in progress or completed during Query.
            std::atomic_thread_fence(std::memory_order_acquire);
            if (VideoCommon::MapGeneration::Stable(memo_gen) && gpu_memory->CommandMapGeneration() == memo_gen) {
                single_seg_memo[single_seg_slot(addr, sz)] = SingleSegMemoEntry{
                    .address_space = memo_as_id,
                    .generation = memo_gen,
                    .binding_epoch = buf_epoch,
                    .gpu_addr = addr,
                    .device_addr = dev_addr,
                    .buffer_id = buf_id,
                    .size = sz,
                    .valid = true,
                };
            }
        };
        const bool can_reuse_buf_id = binding_memos_enabled && !WriteSyncWaits(false);
        if (valid_count == 1) {
            // Single binding cannot overlap or alias another group: skip sorting, grouping, and alias checks.
            auto& [binding_ptr, written] = bindings[first_valid];
            Binding& binding = *binding_ptr;
            DAddr single_dev = 0;
            SingleSegMemoEntry* hit_entry = nullptr;
            if (try_single_seg_hit(binding.gpu_addr, binding.size, single_dev, hit_entry)) {
                if (can_reuse_buf_id && hit_entry->binding_epoch == binding_epoch &&
                    hit_entry->buffer_id && hit_entry->device_addr == binding.device_addr) {
                    binding.buffer_id = hit_entry->buffer_id;
                    return;
                }
                const BufferId id = FindBuffer(binding.device_addr, binding.size, false);
                binding.buffer_id = id;
                if (can_reuse_buf_id && id && hit_entry->device_addr == binding.device_addr) {
                    hit_entry->binding_epoch = binding_epoch;
                    hit_entry->buffer_id = id;
                }
                return;
            }
            const VirtualSegments* found = virtual_ranges.Query(*gpu_memory, binding.gpu_addr, binding.size);
            if (!found || found->empty()) throw Shader::RuntimeError("Unmapped grouped storage range");
            if (found->size() == 1) {
                const DAddr seg_dev = (*found)[0].device_addr;
                const BufferId id = FindBuffer(binding.device_addr, binding.size, false);
                binding.buffer_id = id;
                const bool cache_buf = can_reuse_buf_id && id && seg_dev == binding.device_addr;
                store_single_seg(binding.gpu_addr, seg_dev, binding.size,
                                 cache_buf ? id : NULL_BUFFER_ID, cache_buf ? binding_epoch : 0);
                return;
            }
            const VirtualSegments segments = *found;
            const u32 first = static_cast<u32>(pool.size());
            for (const VirtualSegment& segment : segments) {
                const BufferId id = FindBuffer(segment.device_addr, segment.size, runtime.PrefersSparseSources());
                if (!id) throw Shader::RuntimeError("Grouped storage segment allocation failed");
                pool.push_back({id, segment.device_addr, segment.size});
            }
            binding.segment_first = first;
            binding.segment_count = static_cast<u32>(segments.size());
            binding.segment_offset = 0;
            binding.segment_size = binding.size;
            binding.segment_written = written;
            return;
        }
        if (valid_count >= 2 && valid_count <= 4) {
            // Fast path for 2..4 storage bindings that are disjoint in GPU VA (and in physical device addr when
            // any is written): skips GroupStorageRanges sorting/vector setup and resolves via single_seg_memo.
            std::array<Binding*, 4> valid_b{};
            std::array<bool, 4> valid_w{};
            std::array<SingleSegMemoEntry*, 4> valid_e{};
            std::array<DAddr, 4> valid_dev{};
            size_t n = 0;
            for (size_t i = first_valid; i < bindings.size(); ++i) {
                Binding* const b = bindings[i].first;
                if (b->gpu_addr != 0 && b->size != 0) {
                    valid_b[n] = b;
                    valid_w[n] = bindings[i].second;
                    ++n;
                }
            }
            bool disjoint_va = true;
            for (size_t i = 0; i < n && disjoint_va; ++i) {
                const u64 i_begin = valid_b[i]->gpu_addr;
                const u64 i_end = i_begin + valid_b[i]->size;
                for (size_t j = i + 1; j < n; ++j) {
                    const u64 j_begin = valid_b[j]->gpu_addr;
                    const u64 j_end = j_begin + valid_b[j]->size;
                    if (i_begin < j_end && j_begin < i_end) {
                        disjoint_va = false;
                        break;
                    }
                }
            }
            if (disjoint_va) {
                bool all_hit = true;
                for (size_t i = 0; i < n; ++i) {
                    if (!try_single_seg_hit(valid_b[i]->gpu_addr, valid_b[i]->size, valid_dev[i], valid_e[i])) {
                        all_hit = false;
                        break;
                    }
                }
                if (all_hit) {
                    bool alias = false;
                    if (any_written) {
                        for (size_t i = 0; i < n && !alias; ++i) {
                            const u64 i_begin = valid_dev[i];
                            const u64 i_end = i_begin + valid_b[i]->size;
                            for (size_t j = i + 1; j < n; ++j) {
                                if (!valid_w[i] && !valid_w[j]) {
                                    continue;
                                }
                                const u64 j_begin = valid_dev[j];
                                const u64 j_end = j_begin + valid_b[j]->size;
                                if (i_begin < j_end && j_begin < i_end) {
                                    alias = true;
                                    break;
                                }
                            }
                        }
                    }
                    if (!alias) {
                        for (size_t i = 0; i < n; ++i) {
                            Binding& b = *valid_b[i];
                            SingleSegMemoEntry* const e = valid_e[i];
                            if (can_reuse_buf_id && e->binding_epoch == binding_epoch && e->buffer_id &&
                                e->device_addr == b.device_addr) {
                                b.buffer_id = e->buffer_id;
                                continue;
                            }
                            const BufferId id = FindBuffer(b.device_addr, b.size, false);
                            b.buffer_id = id;
                            if (can_reuse_buf_id && id && e->device_addr == b.device_addr) {
                                e->binding_epoch = binding_epoch;
                                e->buffer_id = id;
                            }
                        }
                        return;
                    }
                }
            }
        }
        std::vector<StorageAddressRange>& ranges = grouped_ranges;
        ranges.clear();
        for (const auto& [binding, written] : bindings) {
            ranges.push_back({binding->gpu_addr, binding->size});
        }
        const size_t num_groups = GroupStorageRanges(ranges, grouped_order, grouped_groups);
        // Alias checking only ever triggers when at least one group is written and at least two groups exist.
        const bool check_aliases = any_written && num_groups > 1;
        struct SinglePhysical {
            DAddr device_addr;
            u32 size;
            bool written;
        };
        boost::container::small_vector<SinglePhysical, 16> single_physical;
        std::vector<std::pair<VirtualSegments, bool>>& multi_physical = grouped_physical;
        size_t num_multi_physical = 0;
        for (size_t group_index = 0; group_index < num_groups; ++group_index) {
            const StorageRangeGroup& group = grouped_groups[group_index];
            const u64 size = group.end - group.address;
            if (size > std::numeric_limits<u32>::max())
                throw Shader::RuntimeError("Grouped storage range exceeds supported size");
            const u32 size32 = static_cast<u32>(size);
            const bool written = any_written && std::any_of(group.members.begin(), group.members.end(),
                [&](size_t member) { return bindings[member].second; });
            DAddr single_dev = 0;
            SingleSegMemoEntry* hit_entry = nullptr;
            bool is_single = try_single_seg_hit(group.address, size32, single_dev, hit_entry);
            const VirtualSegments* found = nullptr;
            if (!is_single) {
                found = virtual_ranges.Query(*gpu_memory, group.address, size32);
                if (!found || found->empty()) throw Shader::RuntimeError("Unmapped grouped storage range");
                if (found->size() == 1) {
                    single_dev = (*found)[0].device_addr;
                    store_single_seg(group.address, single_dev, size32);
                    is_single = true;
                }
            }
            if (is_single) {
                if (check_aliases) {
                    const u64 b_end = single_dev + size32;
                    for (const SinglePhysical& prev : single_physical) {
                        if (!written && !prev.written) continue;
                        if (prev.device_addr < b_end && single_dev < prev.device_addr + prev.size)
                            throw Shader::RuntimeError("Writable storage aliases across disjoint virtual views");
                    }
                    for (size_t prev_idx = 0; prev_idx < num_multi_physical; ++prev_idx) {
                        const auto& [previous, previous_written] = multi_physical[prev_idx];
                        if (!written && !previous_written) continue;
                        for (const auto& a : previous)
                            if (a.device_addr < b_end && single_dev < a.device_addr + a.size)
                                throw Shader::RuntimeError("Writable storage aliases across disjoint virtual views");
                    }
                    single_physical.push_back({single_dev, size32, written});
                }
                if (group.members.size() == 1) {
                    auto& binding = *bindings[group.members[0]].first;
                    if (hit_entry != nullptr && can_reuse_buf_id &&
                        hit_entry->binding_epoch == binding_epoch && hit_entry->buffer_id &&
                        hit_entry->device_addr == binding.device_addr) {
                        binding.buffer_id = hit_entry->buffer_id;
                    } else {
                        const BufferId id = FindBuffer(binding.device_addr, binding.size, false);
                        binding.buffer_id = id;
                        if (can_reuse_buf_id && id && single_dev == binding.device_addr) {
                            SingleSegMemoEntry& slot = single_seg_memo[single_seg_slot(group.address, size32)];
                            if (slot.valid && slot.address_space == memo_as_id &&
                                slot.generation == memo_gen && slot.gpu_addr == group.address &&
                                slot.size == size32) {
                                slot.binding_epoch = binding_epoch;
                                slot.buffer_id = id;
                            }
                        }
                    }
                } else {
                    for (size_t member : group.members) {
                        auto& binding = *bindings[member].first;
                        DAddr member_dev = 0;
                        SingleSegMemoEntry* member_entry = nullptr;
                        if (can_reuse_buf_id &&
                            try_single_seg_hit(binding.gpu_addr, binding.size, member_dev, member_entry) &&
                            member_entry->binding_epoch == binding_epoch && member_entry->buffer_id &&
                            member_entry->device_addr == binding.device_addr) {
                            binding.buffer_id = member_entry->buffer_id;
                        } else {
                            const BufferId id = FindBuffer(binding.device_addr, binding.size, false);
                            binding.buffer_id = id;
                            if (can_reuse_buf_id && id &&
                                single_dev + (binding.gpu_addr - group.address) == binding.device_addr) {
                                store_single_seg(binding.gpu_addr, binding.device_addr, binding.size, id,
                                                 binding_epoch);
                            }
                        }
                    }
                }
                continue;
            }
            if (check_aliases) {
                for (const SinglePhysical& prev : single_physical) {
                    if (!written && !prev.written) continue;
                    const u64 a_end = prev.device_addr + prev.size;
                    for (const auto& b : *found)
                        if (prev.device_addr < b.device_addr + b.size && b.device_addr < a_end)
                            throw Shader::RuntimeError("Writable storage aliases across disjoint virtual views");
                }
                for (size_t prev_idx = 0; prev_idx < num_multi_physical; ++prev_idx) {
                    const auto& [previous, previous_written] = multi_physical[prev_idx];
                    if (!written && !previous_written) continue;
                    for (const auto& a : previous) for (const auto& b : *found)
                        if (a.device_addr < b.device_addr + b.size && b.device_addr < a.device_addr + a.size)
                            throw Shader::RuntimeError("Writable storage aliases across disjoint virtual views");
                }
                if (num_multi_physical == multi_physical.size()) multi_physical.emplace_back();
                multi_physical[num_multi_physical].first = *found;
                multi_physical[num_multi_physical].second = written;
                ++num_multi_physical;
            }
            const VirtualSegments segments = *found;
            const u32 first = static_cast<u32>(pool.size());
            for (const VirtualSegment& segment : segments) {
                const BufferId id = FindBuffer(segment.device_addr, segment.size, runtime.PrefersSparseSources());
                if (!id) throw Shader::RuntimeError("Grouped storage segment allocation failed");
                pool.push_back({id, segment.device_addr, segment.size});
            }
            for (size_t member : group.members) {
                auto& binding = *bindings[member].first;
                binding.segment_first = first;
                binding.segment_count = static_cast<u32>(segments.size());
                binding.segment_offset = static_cast<u32>(binding.gpu_addr - group.address);
                binding.segment_size = size32;
                binding.segment_written = written;
            }
        }
    }
}

template <class P>
void BufferCache<P>::RefreshMultiRangeSegments(std::vector<MultiRangeSegment>& pool) {
    if constexpr (requires { runtime.BindMultiRangeStorageBuffer(u64{}, bool{}); }) {
        // Resolving one segment can join, and so delete, the buffer of another; repeat until
        // every segment points at a live buffer.
        for (int pass = 0; pass < 16; ++pass) {
            bool resolved = false;
            for (MultiRangeSegment& segment : pool) {
                if (!segment.buffer_id) {
                    segment.buffer_id = FindBuffer(segment.device_addr, segment.size,
                                                   runtime.PrefersSparseSources());
                    resolved = true;
                }
            }
            if (!resolved) {
                return;
            }
        }
    }
}

template <class P>
void BufferCache<P>::ResolveMultiRangeStorage(Binding& binding, bool is_written,
                                              std::vector<MultiRangeSegment>& pool) {
    binding.segment_first = 0;
    binding.segment_count = binding.segment_offset = binding.segment_size = 0;
    binding.segment_written = false;
    if constexpr (requires { runtime.BindMultiRangeStorageBuffer(u64{}, bool{}); }) {
        if (binding.gpu_addr == 0 || binding.size == 0) {
            return;
        }
        if (is_written && !runtime.PrefersSparseSources()) {
            return;
        }
        const size_t memo_as_id = gpu_memory->GetID();
        const u64 memo_gen = gpu_memory->CommandMapGeneration();
        const size_t memo_idx = static_cast<size_t>(
            ((binding.gpu_addr >> 8) ^ (binding.gpu_addr >> 18) ^ (u64{binding.size} * 0x9E3779B97F4A7C15ULL)) &
            (SINGLE_SEG_MEMO_SIZE - 1));
        const SingleSegMemoEntry& entry = single_seg_memo[memo_idx];
        if (entry.valid && entry.address_space == memo_as_id && entry.generation == memo_gen &&
            entry.gpu_addr == binding.gpu_addr && entry.size == binding.size) {
            return;
        }
        const VirtualSegments* found =
            virtual_ranges.Query(*gpu_memory, binding.gpu_addr, binding.size);
        if (!found || found->size() < 2) {
            // Only cache valid single-segment entries so PrepareGroupedStorage can trust a hit is mapped.
            if (found && found->size() == 1) {
                std::atomic_thread_fence(std::memory_order_acquire);
                if (VideoCommon::MapGeneration::Stable(memo_gen) &&
                    gpu_memory->CommandMapGeneration() == memo_gen) {
                    single_seg_memo[memo_idx] = SingleSegMemoEntry{
                        .address_space = memo_as_id,
                        .generation = memo_gen,
                        .gpu_addr = binding.gpu_addr,
                        .device_addr = (*found)[0].device_addr,
                        .size = binding.size,
                        .valid = true,
                    };
                }
            }
            return;
        }
        const VirtualSegments segments = *found;
        const u32 first = static_cast<u32>(pool.size());
        const bool prefer_sparse = runtime.PrefersSparseSources();
        for (const VirtualSegment& segment : segments) {
            const BufferId buffer_id =
                FindBuffer(segment.device_addr, segment.size, prefer_sparse);
            if (!buffer_id) {
                pool.resize(first);
                return;
            }
            pool.push_back(MultiRangeSegment{
                .buffer_id = buffer_id,
                .device_addr = segment.device_addr,
                .size = segment.size,
            });
        }
        binding.segment_first = first;
        binding.segment_count = static_cast<u32>(segments.size());
    }
}

// Inventory 7.9.37 (P3). Own port of Frizti/Fritchii fritchii-v5.8.4 (4f5c531, buffer_cache.h ResolveStorageBinding and
// StorageBindingMemo), with the map generation of P1 in place of map_serial and without the experiment key (the memo is
// exact). What FindBuffer and ResolveMultiRangeStorage depend on: the buffer page table of this cache (binding_epoch),
// the mapping (the generation, read before the lookup), the binding and is_written. Only a single range is kept. Off
// with accurate GPU fences: there FindBuffer waits for the buffer's writes and a hit would skip the wait. Grouped
// storage never gets here (the update returns before).
template <class P>
void BufferCache<P>::ResolveStorageBinding(size_t memo_stage, u32 index, Binding& binding, bool is_written,
                                           std::vector<MultiRangeSegment>& pool) {
    namespace BackStats = VideoCommon::BackStats;
    if (binding.device_addr == 0 && (binding.gpu_addr == 0 || binding.size == 0)) {
        // A disabled slot: FindBuffer answers the null buffer and ResolveMultiRangeStorage leaves no segment, so the
        // memo lookup and its statistics are skipped (the same result).
        binding.buffer_id = NULL_BUFFER_ID;
        binding.segment_first = 0;
        binding.segment_count = binding.segment_offset = binding.segment_size = 0;
        binding.segment_written = false;
        return;
    }
    auto& memo = storage_resolve_memo[memo_stage][index];
    const bool use_memo = binding_memos_enabled && !Settings::IsGPUFenceBehaviorAccurate();
    VideoCommon::StorageResolveMemoKey key{
        .channel = channel_state,
        .address_space = gpu_memory->GetID(),
        .generation = gpu_memory->CommandMapGeneration(),
        .epoch = binding_epoch,
        .device_addr = binding.device_addr,
        .gpu_addr = binding.gpu_addr,
        .size = binding.size,
        .is_written = is_written,
    };
    const BufferId* const found = use_memo ? memo.Find(key) : nullptr;
    const bool hit = found != nullptr;
    const BufferId kept = hit ? *found : BufferId{};
    if (use_memo && BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) {
        BackStats::Add(hit ? BackStats::shared.storage_resolve_memo_hits : BackStats::shared.storage_resolve_memo_misses,
                       1);
    }
    if (hit && !BackStats::VerifyBindingMemos()) {
        // What ResolveMultiRangeStorage leaves on a single range.
        binding.buffer_id = kept;
        binding.segment_first = 0;
        binding.segment_count = binding.segment_offset = binding.segment_size = 0;
        binding.segment_written = false;
        return;
    }
    binding.buffer_id = FindBuffer(binding.device_addr, binding.size, false);
    ResolveMultiRangeStorage(binding, is_written, pool);
    // 7.9-D24 (EDEN_BACK_THREAD_STATS=...,verify): a hit is resolved again and compared; the resolution wins.
    if (hit && (kept != binding.buffer_id || binding.segment_count != 0) &&
        VideoCommon::NoteBindingMemoMismatch(VideoCommon::BindingMemoKind::StorageResolution)) {
        LOG_ERROR(HW_GPU,
                  "binding memo mismatch ({}), first one: position {}/{} device_addr={:#x} size={:#x} {}: kept buffer "
                  "{}, resolved buffer {} with {} segments",
                  VideoCommon::Name(VideoCommon::BindingMemoKind::StorageResolution), memo_stage, index,
                  binding.device_addr, binding.size, is_written ? "written" : "read", kept.index,
                  binding.buffer_id.index, binding.segment_count);
    }
    memo.Clear();
    if (use_memo && binding.segment_count == 0) {
        // The epoch after the lookup: a buffer it created is part of what the memo holds.
        key.epoch = binding_epoch;
        memo.Store(key, binding.buffer_id);
    }
}

template <class P>
bool BufferCache<P>::BindMultiRangeStorage(const Binding& binding, bool is_written,
                                           std::span<const MultiRangeSegment> pool) {
    if constexpr (requires { runtime.BindMultiRangeStorageBuffer(u64{}, bool{}); }) {
        if (binding.segment_count < 2) {
            return false;
        }
        if (binding.segment_first + binding.segment_count > pool.size()) {
            return false;
        }
        for (u32 index = 0; index < binding.segment_count; ++index) {
            const BufferId id = pool[binding.segment_first + index].buffer_id;
            if (!id || !slot_buffers.contains(id)) [[unlikely]] {
                static u32 dead_logs = 0;
                if (dead_logs < 16) {
                    ++dead_logs;
                    LOG_ERROR(HW_GPU, "Multi-range segment points at a deleted buffer_id={}",
                              id.index);
                }
                return false;
            }
        }
        const bool grouped = binding.segment_size != 0;
        is_written |= grouped && binding.segment_written;
        // The counter is a guard. A native binding should not get here (inventory 7.9.21 question 4, and 7.9.22): the
        // windows of inventory 7.9.19 only reach the single-range path, so a native binding is synchronized and marked
        // whole here. A value other than zero points to diverging contiguity criteria or to an old non-native binding.
        if (binding.sync_size != 0 && VideoCommon::BackStats::Enabled()) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.native_ssbo_multi_range, 1);
        }
        const u64 key = (static_cast<u64>(gpu_memory->GetID()) << 48) ^ (binding.gpu_addr - binding.segment_offset);
        runtime.ResetMultiRange();
        for (u32 index = 0; index < binding.segment_count; ++index) {
            const MultiRangeSegment& segment = pool[binding.segment_first + index];
            Buffer& buffer = slot_buffers[segment.buffer_id];
            TouchBuffer(buffer, segment.buffer_id);
            if (SynchronizeBuffer(buffer, segment.device_addr, segment.size)) {
                runtime.InvalidateMultiRange(key);
            }
            const u32 offset = buffer.Offset(segment.device_addr);
            buffer.MarkUsage(offset, segment.size);
            if (is_written) {
                MarkWrittenBuffer(segment.buffer_id, segment.device_addr, segment.size);
            }
            runtime.PushMultiRangeSource(buffer, offset, segment.size);
        }
        if constexpr (requires { runtime.UseGroupedStorage(); }) {
            if (grouped)
                return runtime.BindMultiRangeStorageBuffer(key, is_written, binding.segment_offset, binding.size);
        }
        return runtime.BindMultiRangeStorageBuffer(key, is_written);
    } else {
        return false;
    }
}

template <class P>
void BufferCache<P>::NoteUnifiedMemoryBinding(VideoCommon::UnifiedMemory::Kind kind, bool has_buffer, DAddr device_addr,
                                              u64 size, bool one_range) {
    namespace BackStats = VideoCommon::BackStats;
    namespace UnifiedMemory = VideoCommon::UnifiedMemory;
    if (!BackStats::UnifiedMemoryProbes()) {
        return;
    }
    UnifiedMemory::Binding binding;
    binding.kind = kind;
    binding.has_buffer = has_buffer;
    binding.device_addr = device_addr;
    binding.size = size;
    if (has_buffer && size != 0) {
        // The backing offset is the physical address of the device memory manager (0: unmapped). A range is contiguous
        // in the backing when the manager hands out one host span for it (its continuity runs).
        const u64 backing_offset = device_memory.GetPhysicalRawAddressFromDAddr(device_addr);
        binding.backing_offset = backing_offset;
        binding.contiguous = one_range && backing_offset != 0 && device_memory.GetSpan(device_addr, size) != nullptr;
        binding.gpu_modified = memory_tracker.IsRegionGpuModified(device_addr, size);
    }
    // The device's minimum offset alignments, read where the line needs them (runtime types without them: no minimum).
    u64 uniform_alignment = 1;
    u64 storage_alignment = 1;
    if constexpr (requires { runtime.GetUniformBufferAlignment(); }) {
        uniform_alignment = runtime.GetUniformBufferAlignment();
    }
    if constexpr (requires { runtime.GetStorageBufferAlignment(); }) {
        storage_alignment = runtime.GetStorageBufferAlignment();
    }
    BackStats::unified_memory.SetAlignments(uniform_alignment, storage_alignment);
    binding.min_alignment = UnifiedMemory::IsUniform(kind) ? uniform_alignment : storage_alignment;
    BackStats::unified_memory.Note(binding, BackStats::shared.frame.load(std::memory_order_relaxed));
}

template <class P>
void BufferCache<P>::BindHostGraphicsStorageBuffers(size_t stage) {
    u32 binding_index = 0;
    ForEachEnabledBit(channel_state->enabled_storage_buffers[stage], [&](u32 index) {
        const Binding& binding = channel_state->storage_buffers[stage][index];
        const bool is_written = ((channel_state->written_storage_buffers[stage] >> index) & 1) != 0;
        // UM-1: a native binding carries its sync window (see BindMultiRangeStorage); several segments are a binding
        // that is not one range of the device address space, so it is not contiguous in the backing.
        if (VideoCommon::BackStats::UnifiedMemoryProbes()) {
            const VideoCommon::UnifiedMemory::Kind kind = binding.sync_size != 0
                ? VideoCommon::UnifiedMemory::Kind::NativeStorage
                : VideoCommon::UnifiedMemory::Kind::Storage;
            NoteUnifiedMemoryBinding(kind, binding.buffer_id != NULL_BUFFER_ID || binding.segment_count >= 2,
                                     binding.device_addr, binding.size, binding.segment_count < 2);
        }
        if (BindMultiRangeStorage(binding, is_written, graphics_segments)) {
            return;
        }
        Buffer& buffer = slot_buffers[binding.buffer_id];
        TouchBuffer(buffer, binding.buffer_id);
        const u32 size = binding.size;
        SynchronizeAndMarkStorageBinding(stage * NUM_STORAGE_BUFFERS + index, buffer, binding, is_written, false);
        const u32 offset = buffer.Offset(binding.device_addr);

        if constexpr (NEEDS_BIND_STORAGE_INDEX) {
            runtime.BindStorageBuffer(stage, binding_index, buffer, offset, size, is_written);
            ++binding_index;
        } else {
            runtime.BindStorageBuffer(buffer, offset, size, is_written);
        }
    });
}

template <class P>
void BufferCache<P>::BindHostGraphicsTextureBuffers(size_t stage) {
    ForEachEnabledBit(channel_state->enabled_texture_buffers[stage], [&](u32 index) {
        const TextureBufferBinding& binding = channel_state->texture_buffers[stage][index];
        Buffer& buffer = slot_buffers[binding.buffer_id];
        const u32 size = binding.size;
        SynchronizeBuffer(buffer, binding.device_addr, size);

        const bool is_written = ((channel_state->written_texture_buffers[stage] >> index) & 1) != 0;
        if (is_written) {
            MarkWrittenBuffer(binding.buffer_id, binding.device_addr, size);
        }

        const u32 offset = buffer.Offset(binding.device_addr);
        const PixelFormat format = binding.format;
        buffer.MarkUsage(offset, size);
        if constexpr (SEPARATE_IMAGE_BUFFERS_BINDINGS) {
            if (((channel_state->image_texture_buffers[stage] >> index) & 1) != 0) {
                runtime.BindImageBuffer(buffer, offset, size, format);
            } else {
                runtime.BindTextureBuffer(buffer, offset, size, format);
            }
        } else {
            runtime.BindTextureBuffer(buffer, offset, size, format);
        }
    });
}

template <class P>
void BufferCache<P>::BindHostTransformFeedbackBuffers() {
    if (maxwell3d->regs.transform_feedback_enabled == 0) {
        return;
    }
    HostBindings<typename P::Buffer> host_bindings;
    for (u32 index = 0; index < NUM_TRANSFORM_FEEDBACK_BUFFERS; ++index) {
        const Binding& binding = channel_state->transform_feedback_buffers[index];
        const auto& control = maxwell3d->regs.transform_feedback.controls[index];
        const bool has_layout = control.varying_count != 0 || control.stride != 0;

        Buffer* host_buffer = &slot_buffers[NULL_BUFFER_ID];
        u32 offset = 0;
        u32 size = 0;

        if (has_layout && binding.buffer_id != NULL_BUFFER_ID && binding.size != 0) {
            Buffer& buffer = slot_buffers[binding.buffer_id];
            TouchBuffer(buffer, binding.buffer_id);
            size = binding.size;
            SynchronizeBuffer(buffer, binding.device_addr, size);
            MarkWrittenBuffer(binding.buffer_id, binding.device_addr, size);
            offset = buffer.Offset(binding.device_addr);
            buffer.MarkUsage(offset, size);
            host_buffer = &buffer;
        }

        host_bindings.buffers.push_back(host_buffer);
        host_bindings.offsets.push_back(offset);
        host_bindings.sizes.push_back(size);
    }
    runtime.BindTransformFeedbackBuffers(host_bindings);
}

template <class P>
void BufferCache<P>::BindHostComputeUniformBuffers() {
    if constexpr (HAS_PERSISTENT_UNIFORM_BUFFER_BINDINGS) {
        // Mark all uniform buffers as dirty
        channel_state->dirty_uniform_buffers.fill(~u32{0});
        channel_state->fast_bound_uniform_buffers.fill(0);
    }
    u32 binding_index = 0;
    ForEachEnabledBit(channel_state->enabled_compute_uniform_buffer_mask, [&](u32 index) {
        const Binding& binding = channel_state->compute_uniform_buffers[index];
        Buffer& buffer = slot_buffers[binding.buffer_id];
        TouchBuffer(buffer, binding.buffer_id);
        const u32 size =
            (std::min)(binding.size, (*channel_state->compute_uniform_buffer_sizes)[index]);
        const bool has_host_buffer = binding.buffer_id != NULL_BUFFER_ID;
        const u32 offset = has_host_buffer ? buffer.Offset(binding.device_addr) : 0;
        const bool needs_alignment_stream = [&]() {
            if constexpr (IS_OPENGL) {
                return false;
            } else {
                if (!has_host_buffer) {
                    return false;
                }
                const u32 alignment = runtime.GetUniformBufferAlignment();
                return alignment > 1 && (offset % alignment) != 0;
            }
        }();
        if constexpr (!IS_OPENGL) {
            if (needs_alignment_stream) {
                const std::span<u8> span =
                    runtime.BindMappedUniformBuffer(0, binding_index, size);
                device_memory.ReadBlockUnsafe(binding.device_addr, span.data(), size);
                return;
            }
        }

        SynchronizeMemoized(compute_uniform_sync_memo, compute_uniform_sync_hits, compute_uniform_sync_misses, index,
                            buffer, binding.buffer_id, binding.device_addr, size);

        buffer.MarkUsage(offset, size);
        if constexpr (NEEDS_BIND_UNIFORM_INDEX) {
            runtime.BindComputeUniformBuffer(binding_index, buffer, offset, size);
            ++binding_index;
        } else {
            runtime.BindUniformBuffer(buffer, offset, size);
        }
    });
}

template <class P>
void BufferCache<P>::NoteWideComputeStorageStats() const {
    namespace BackStats = VideoCommon::BackStats;
    if (!BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) {
        return;
    }
    // A null binding is NULL_BINDING (address 0), whatever the reason the binding path counted for it.
    const auto note = VideoCommon::NoteWideComputeStorage(
        channel_state->enabled_compute_storage_buffers, NUM_STORAGE_BUFFERS,
        [&](u32 index) { return channel_state->compute_storage_buffers[index].device_addr == 0; });
    if (!note.wide) {
        return;
    }
    BackStats::Add(BackStats::shared.wide_compute_dispatches, 1);
    BackStats::Add(BackStats::shared.wide_compute_storage_bindings, note.bindings);
    BackStats::Add(BackStats::shared.wide_compute_storage_nulls, note.nulls);
}

template <class P>
void BufferCache<P>::BindHostComputeStorageBuffers() {
    NoteWideComputeStorageStats();
    u32 binding_index = 0;
    ForEachEnabledBit(channel_state->enabled_compute_storage_buffers, [&](u32 index) {
        const Binding& binding = channel_state->compute_storage_buffers[index];
        const bool is_written = channel_state->written_compute_storage_buffers.Test(index);
        if (BindMultiRangeStorage(binding, is_written, compute_segments)) {
            return;
        }
        Buffer& buffer = slot_buffers[binding.buffer_id];
        TouchBuffer(buffer, binding.buffer_id);
        const u32 size = binding.size;
        SynchronizeAndMarkStorageBinding(VideoCommon::GeometryBindingMemo::ComputeStorageSlotBase + index, buffer,
                                         binding, is_written, true);
        const u32 offset = buffer.Offset(binding.device_addr);

        if constexpr (NEEDS_BIND_STORAGE_INDEX) {
            runtime.BindComputeStorageBuffer(binding_index, buffer, offset, size, is_written);
            ++binding_index;
        } else {
            runtime.BindStorageBuffer(buffer, offset, size, is_written);
        }
    });
}

template <class P>
void BufferCache<P>::BindHostComputeTextureBuffers() {
    ForEachEnabledBit(channel_state->enabled_compute_texture_buffers, [&](u32 index) {
        const TextureBufferBinding& binding = channel_state->compute_texture_buffers[index];
        Buffer& buffer = slot_buffers[binding.buffer_id];
        const u32 size = binding.size;
        SynchronizeBuffer(buffer, binding.device_addr, size);

        const bool is_written =
            ((channel_state->written_compute_texture_buffers >> index) & 1) != 0;
        if (is_written) {
            MarkWrittenBuffer(binding.buffer_id, binding.device_addr, size);
        }

        const u32 offset = buffer.Offset(binding.device_addr);
        const PixelFormat format = binding.format;
        buffer.MarkUsage(offset, size);
        if constexpr (SEPARATE_IMAGE_BUFFERS_BINDINGS) {
            if (((channel_state->image_compute_texture_buffers >> index) & 1) != 0) {
                runtime.BindImageBuffer(buffer, offset, size, format);
            } else {
                runtime.BindTextureBuffer(buffer, offset, size, format);
            }
        } else {
            runtime.BindTextureBuffer(buffer, offset, size, format);
        }
    });
}

template <class P>
void BufferCache<P>::DoUpdateGraphicsBuffers(bool is_indexed, bool geometry) {
    graphics_segments.clear();
    BufferOperations([&]() {
        if (is_indexed) {
            UpdateIndexBuffer();
        }
        if (geometry) {
            UpdateVertexBuffers();
            UpdateTransformFeedbackBuffers();
        }
        bool use_grouped_storage = false;
        if constexpr (requires { runtime.UseGroupedStorage(); }) {
            use_grouped_storage = runtime.UseGroupedStorage();
        }
        u32 any_storage = 0;
        for (size_t stage = 0; stage < NUM_STAGES; ++stage) {
            if (channel_state->enabled_uniform_buffer_masks[stage] != 0) {
                UpdateUniformBuffers(stage);
            }
            if (channel_state->enabled_storage_buffers[stage] != 0) {
                any_storage |= channel_state->enabled_storage_buffers[stage];
                if (!use_grouped_storage) {
                    UpdateStorageBuffers(stage);
                }
            }
            if (channel_state->enabled_texture_buffers[stage] != 0) {
                UpdateTextureBuffers(stage);
            }
        }
        if (current_draw_indirect) {
            UpdateDrawIndirect();
        }
        if constexpr (requires { runtime.UseGroupedStorage(); }) {
            if (any_storage != 0 && use_grouped_storage) {
                std::vector<std::pair<Binding*, bool>>& bindings = grouped_bindings;
                bindings.clear();
                for (size_t stage = 0; stage < NUM_STAGES; ++stage)
                    ForEachEnabledBit(channel_state->enabled_storage_buffers[stage], [&](u32 index) {
                        Binding& binding = channel_state->storage_buffers[stage][index];
                        binding.buffer_id = NULL_BUFFER_ID;
                        bindings.emplace_back(&binding,
                            ((channel_state->written_storage_buffers[stage] >> index) & 1) != 0);
                    });
                PrepareGroupedStorage(bindings, graphics_segments);
            }
        }
        if (!graphics_segments.empty()) {
            RefreshMultiRangeSegments(graphics_segments);
        }
    });
}

template <class P>
void BufferCache<P>::DoUpdateComputeBuffers() {
    compute_segments.clear();
    BufferOperations([&]() {
        UpdateComputeUniformBuffers();
        UpdateComputeStorageBuffers();
        UpdateComputeTextureBuffers();
        if constexpr (requires { runtime.UseGroupedStorage(); }) {
            if (!channel_state->enabled_compute_storage_buffers.None() && runtime.UseGroupedStorage()) {
                std::vector<std::pair<Binding*, bool>>& bindings = grouped_bindings;
                bindings.clear();
                ForEachEnabledBit(channel_state->enabled_compute_storage_buffers, [&](u32 index) {
                    bindings.emplace_back(&channel_state->compute_storage_buffers[index],
                        channel_state->written_compute_storage_buffers.Test(index));
                });
                PrepareGroupedStorage(bindings, compute_segments);
            }
        }
        if (!compute_segments.empty()) {
            RefreshMultiRangeSegments(compute_segments);
        }
    });
}

template <class P>
void BufferCache<P>::UpdateIndexBuffer() {
    // We have to check for the dirty flags and index count
    // The index count is currently changed without updating the dirty flags
    const auto& draw_state = maxwell3d->draw_manager.draw_state;
    const auto& index_buffer_ref = draw_state.index_buffer;
    auto& flags = maxwell3d->dirty.flags;
    if (!DrawSplit::ReadFlag(flags, Dirty::IndexBuffer)) {
        return;
    }
    DrawSplit::WriteFlag(flags, Dirty::IndexBuffer, false, DrawSides::Site::DirtyIndexBuffer);
    if (!draw_state.inline_index_draw_indexes.empty()) [[unlikely]] {
        auto inline_index_size = static_cast<u32>(draw_state.inline_index_draw_indexes.size());
        u32 buffer_size = Common::AlignUp(inline_index_size, CACHING_PAGESIZE);
        if (inline_buffer_id == NULL_BUFFER_ID) [[unlikely]] {
            LOG_INFO(HW_GPU, "Creating inline index buffer of {:#x} bytes", buffer_size);
            inline_buffer_id = CreateBuffer(0, buffer_size, false);
        }
        if (slot_buffers[inline_buffer_id].SizeBytes() < buffer_size) [[unlikely]] {
            LOG_INFO(HW_GPU, "Growing inline index buffer to {:#x} bytes", buffer_size);
            // Erasing the slot directly left its page table entries and LRU item behind, so a
            // later CreateBuffer could reuse the slot and join the new buffer with itself.
            DeleteBuffer(inline_buffer_id, true);
            inline_buffer_id = CreateBuffer(0, buffer_size, false);
        }
        channel_state->index_buffer = Binding{
            .device_addr = 0,
            .size = inline_index_size,
            .buffer_id = inline_buffer_id,
        };
        return;
    }

    const GPUVAddr gpu_addr_begin = index_buffer_ref.StartAddress();
    const GPUVAddr gpu_addr_end = index_buffer_ref.EndAddress();
    const u32 draw_size = (index_buffer_ref.count + index_buffer_ref.first) * u32(index_buffer_ref.FormatSizeInBytes());
    const u32 address_size = static_cast<u32>(gpu_addr_end - gpu_addr_begin);
    const u32 clamped_size = (std::min)(address_size, draw_size);
    const u64 map_gen = gpu_memory->CommandMapGeneration();
    const size_t as_id = gpu_memory->GetID();
    const bool use_index_memo =
        binding_memos_enabled && !Settings::IsGPUFenceBehaviorAccurate() && gpu_memory->PageBits() >= 12;
    if (use_index_memo && clamped_size != 0) [[likely]] {
        if (const auto hit = index_range_memo.Find(as_id, map_gen, binding_epoch, gpu_addr_begin, clamped_size)) {
            bool keep = true;
            if (VideoCommon::BackStats::VerifyBindingMemos()) [[unlikely]] {
                const std::optional<DAddr> fresh = gpu_memory->GpuToCpuAddress(gpu_addr_begin);
                keep = fresh && *fresh == hit->device_addr &&
                       FindBuffer(*fresh, clamped_size, false) == hit->buffer_id;
                static std::atomic<bool> logged_index_mismatch{};
                if (!keep && !logged_index_mismatch.exchange(true, std::memory_order_relaxed)) {
                    LOG_ERROR(HW_GPU,
                              "binding memo mismatch (index_range): gpu_addr={:#x} size={:#x}: kept device_addr={:#x} "
                              "buffer {}, translated {}",
                              gpu_addr_begin, clamped_size, hit->device_addr, hit->buffer_id.index,
                              fresh ? fmt::format("{:#x}", *fresh) : std::string{"nothing"});
                }
            }
            if (keep) [[likely]] {
                if (VideoCommon::BackStats::Enabled()) {
                    VideoCommon::BackStats::AddSingleWriter(
                        VideoCommon::BackStats::shared.geometry_bind_memo.update_hits, 1);
                }
                channel_state->index_buffer = *hit;
                return;
            }
        }
    }
    const u64 epoch_before = binding_epoch;
    // BC-G1: every input of the binding below is in the key (the mapping, read before the translation, and the buffers).
    const VideoCommon::GeometryBindingMemo::UpdateKey key{
        .binding_epoch = binding_epoch,
        .map_generation = map_gen,
        .address_space = as_id,
        .gpu_begin = gpu_addr_begin,
        .gpu_end = gpu_addr_end,
        .size = draw_size,
        .enable = true,
    };
    const Binding resolved = GeometryBinding(VideoCommon::GeometryBindingMemo::IndexSlot, key, [&]() -> Binding {
        const std::optional<DAddr> device_addr = TranslateBindGpuAddr(gpu_addr_begin);
        if (clamped_size == 0 || !device_addr) {
            return NULL_BINDING;
        }
        return Binding{
            .device_addr = *device_addr,
            .size = clamped_size,
            .buffer_id = FindBuffer(*device_addr, clamped_size, false),
        };
    });
    channel_state->index_buffer = resolved;
    if (use_index_memo && resolved.buffer_id != NULL_BUFFER_ID && resolved.device_addr != 0 &&
        binding_epoch == epoch_before && VideoCommon::MapGeneration::Stable(map_gen) &&
        gpu_memory->CommandMapGeneration() == map_gen) [[likely]] {
        const Buffer& buf = slot_buffers[resolved.buffer_id];
        const DAddr dev_page = resolved.device_addr & ~0xFFFULL;
        const DAddr buf_end = buf.CpuAddr() + buf.SizeBytes();
        if (buf.CpuAddr() <= dev_page && dev_page <= buf_end) [[likely]] {
            index_range_memo.Store(as_id, map_gen, binding_epoch, gpu_addr_begin, dev_page, resolved.buffer_id, buf_end);
        }
    }
}

template <class P>
void BufferCache<P>::UpdateVertexBuffers() {
    auto& flags = maxwell3d->dirty.flags;
    if (!DrawSplit::ReadFlag(flags, Dirty::VertexBuffers)) {
        return;
    }
    DrawSplit::WriteFlag(flags, Dirty::VertexBuffers, false, DrawSides::Site::DirtyVertexBuffers);

    const bool native = maxwell3d->GetNativeMacroEngine().native_turing;
    const u64 map_gen = gpu_memory->CommandMapGeneration();
    const size_t as_id = gpu_memory->GetID();
    if (DrawSplit::current_overlay == nullptr) [[likely]] {
        static_assert(Dirty::VertexBuffer31 < 64);
        using Flags = std::remove_reference_t<decltype(flags)>;
        static const Flags kVbDirtyBits{u64{0xFFFFFFFFULL} << Dirty::VertexBuffer0};
        u32 dirty_mask = static_cast<u32>((flags & kVbDirtyBits).to_ullong() >> Dirty::VertexBuffer0);
        while (dirty_mask != 0) {
            const u32 index = std::countr_zero(dirty_mask);
            dirty_mask &= (dirty_mask - 1);
            UpdateVertexBufferFast(index, native, map_gen, as_id);
        }
        return;
    }
    for (u32 index = 0; index < NUM_VERTEX_BUFFERS; ++index) {
        if (DrawSplit::ReadFlag(flags, Dirty::VertexBuffer0 + index)) [[unlikely]] {
            UpdateVertexBufferFast(index, native, map_gen, as_id);
        }
    }
}

template <class P>
void BufferCache<P>::UpdateVertexBuffer(u32 index) {
    if (!DrawSplit::ReadFlag(maxwell3d->dirty.flags, Dirty::VertexBuffer0 + index)) {
        return;
    }
    UpdateVertexBufferFast(index, maxwell3d->GetNativeMacroEngine().native_turing,
                           gpu_memory->CommandMapGeneration(), gpu_memory->GetID());
}

template <class P>
void BufferCache<P>::UpdateVertexBufferFast(u32 index, bool native, u64 map_gen, size_t as_id) {
    const auto& array = maxwell3d->regs.vertex_streams[index];
    const auto& limit = maxwell3d->regs.vertex_stream_limits[index];
    const GPUVAddr gpu_addr_begin = array.Address();
    const u64 native_size = native ? maxwell3d->regs.NativeVertexStreamSize(index) : 0;
    if (native && array.enable != 0 && native_size > (std::numeric_limits<u32>::max)()) {
        throw std::runtime_error("Native vertex stream exceeds supported 32-bit buffer size");
    }
    const GPUVAddr gpu_addr_end = native ? gpu_addr_begin + native_size : limit.Address() + 1;
    if (array.enable == 0) {
        // A disabled stream binds nothing whatever its address: no translation (BC-G1, as the reference).
        DrawSplit::WriteFlag(maxwell3d->dirty.flags, Dirty::VertexBuffer0 + index, false,
                             DrawSides::Site::DirtyVertexBuffers);
        channel_state->vertex_buffers[index] = NULL_BINDING;
        UpdateVertexBufferSlot(index, NULL_BINDING);
        return;
    }
    const u32 address_size = static_cast<u32>(gpu_addr_end - gpu_addr_begin);
    const bool use_vertex_memo =
        binding_memos_enabled && !Settings::IsGPUFenceBehaviorAccurate() && gpu_memory->PageBits() >= 12 &&
        address_size != 0 && address_size < 64_MiB && gpu_memory->IsWithinGPUAddressRange(gpu_addr_end);
    if (use_vertex_memo) [[likely]] {
        if (const auto hit = vertex_range_memo.Find(as_id, map_gen, binding_epoch, gpu_addr_begin, address_size)) {
            bool keep = true;
            if (VideoCommon::BackStats::VerifyBindingMemos()) [[unlikely]] {
                const std::optional<DAddr> fresh = gpu_memory->GpuToCpuAddress(gpu_addr_begin);
                keep = fresh && *fresh == hit->device_addr &&
                       FindBuffer(*fresh, address_size, false) == hit->buffer_id;
                static std::atomic<bool> logged_vertex_mismatch{};
                if (!keep && !logged_vertex_mismatch.exchange(true, std::memory_order_relaxed)) {
                    LOG_ERROR(HW_GPU,
                              "binding memo mismatch (vertex_range): slot {} gpu_addr={:#x} size={:#x}: kept "
                              "device_addr={:#x} buffer {}, translated {}",
                              index, gpu_addr_begin, address_size, hit->device_addr, hit->buffer_id.index,
                              fresh ? fmt::format("{:#x}", *fresh) : std::string{"nothing"});
                }
            }
            if (keep) [[likely]] {
                if (VideoCommon::BackStats::Enabled()) {
                    VideoCommon::BackStats::AddSingleWriter(
                        VideoCommon::BackStats::shared.geometry_bind_memo.update_hits, 1);
                }
                channel_state->vertex_buffers[index] = *hit;
                UpdateVertexBufferSlot(index, *hit);
                return;
            }
        }
    }
    const u64 epoch_before = binding_epoch;
    // BC-G1: every input of the binding below is in the key.
    const VideoCommon::GeometryBindingMemo::UpdateKey key{
        .binding_epoch = binding_epoch,
        .map_generation = map_gen,
        .address_space = as_id,
        .gpu_begin = gpu_addr_begin,
        .gpu_end = gpu_addr_end,
        .size = address_size,
        .enable = true,
    };
    const Binding binding = GeometryBinding(index, key, [&]() -> Binding {
        const std::optional<DAddr> device_addr = TranslateBindGpuAddr(gpu_addr_begin);
        u32 size = address_size; // TODO: Analyze stride and number of vertices
        if (size == 0 || !device_addr) {
            return NULL_BINDING;
        }
        if (!gpu_memory->IsWithinGPUAddressRange(gpu_addr_end) || size >= 64_MiB) {
            size = static_cast<u32>(gpu_memory->MaxContinuousRange(gpu_addr_begin, size));
        }
        return Binding{
            .device_addr = *device_addr,
            .size = size,
            .buffer_id = FindBuffer(*device_addr, size, false),
        };
    });
    channel_state->vertex_buffers[index] = binding;
    UpdateVertexBufferSlot(index, binding);
    if (use_vertex_memo && binding.buffer_id != NULL_BUFFER_ID && binding.device_addr != 0 &&
        binding_epoch == epoch_before && VideoCommon::MapGeneration::Stable(map_gen) &&
        gpu_memory->CommandMapGeneration() == map_gen) [[likely]] {
        const Buffer& buf = slot_buffers[binding.buffer_id];
        const DAddr dev_page = binding.device_addr & ~0xFFFULL;
        const DAddr buf_end = buf.CpuAddr() + buf.SizeBytes();
        if (buf.CpuAddr() <= dev_page && dev_page <= buf_end) [[likely]] {
            vertex_range_memo.Store(as_id, map_gen, binding_epoch, gpu_addr_begin, dev_page, binding.buffer_id, buf_end);
        }
    }
}

template <class P>
template <class Compute>
Binding BufferCache<P>::GeometryBinding(size_t slot, VideoCommon::GeometryBindingMemo::UpdateKey key,
                                        Compute&& compute) {
    namespace G = VideoCommon::GeometryBindingMemo;
    namespace BackStats = VideoCommon::BackStats;
    auto& counters = BackStats::shared.geometry_bind_memo;
    const bool stats = BackStats::Enabled();
    const Binding* const kept = geometry_update_memo.FindShared(slot, key);
    if (kept != nullptr) {
        if (stats) {
            BackStats::AddSingleWriter(counters.update_hits, 1);
        }
        // AUD-B1: the wait FindBuffer makes with Accurate fences, which the memo skips (32.53, option b). Declared
        // residue (32.57): this call has no test that kills its removal; msvc-check and the diff's reading prove it.
        if (G::NeedsWriteSync(Settings::IsGPUFenceBehaviorAccurate(), kept->buffer_id != NULL_BUFFER_ID)) {
            SynchronizeBufferWrites(slot_buffers[kept->buffer_id]);
        }
        return *kept;
    }
    const Binding computed = compute();
    if (stats) {
        BackStats::AddSingleWriter(counters.update_misses, 1);
    }
    // Kept for the buffer set as it is now (the computation may have made a buffer), and only when no mapping change
    // overlapped the translation.
    std::atomic_thread_fence(std::memory_order_acquire);
    if (G::TranslationStable(key.map_generation, gpu_memory->CommandMapGeneration())) {
        key.binding_epoch = binding_epoch;
        geometry_update_memo.StoreShared(slot, key, computed);
    }
    return computed;
}

template <class P>
void BufferCache<P>::SynchronizeGeometry(size_t slot, Buffer& buffer, BufferId buffer_id, DAddr device_addr, u32 size) {
    auto& counters = VideoCommon::BackStats::shared.geometry_bind_memo;
    SynchronizeMemoized(geometry_sync_memo, counters.sync_hits, counters.sync_misses, slot, buffer, buffer_id, device_addr,
                        size);
}

// BC-G1 and BC-S1: one protocol for the geometry bindings and the storage bindings, over the memo of each.
template <class P>
template <class Memo>
void BufferCache<P>::SynchronizeMemoized(Memo& sync_memo, std::atomic<u64>& hits, std::atomic<u64>& misses, size_t slot,
                                         Buffer& buffer, BufferId buffer_id, DAddr device_addr, u32 size) {
    namespace G = VideoCommon::GeometryBindingMemo;
    namespace BackStats = VideoCommon::BackStats;
    // Not with GPU accuracy high, where synchronizations follow stricter rules (32.30).
    if (Settings::IsGPULevelHigh()) {
        SynchronizeBuffer(buffer, device_addr, size);
        return;
    }
    const bool stats = BackStats::Enabled();
    if (write_keeper) {
        write_keeper->FoldPendingAndRange(device_addr, size);
    }
    // O(1) exact fast path: next_dirty_generation increments on every manager dirty_gen bump process-wide.
    const u64 global_gen = VideoCommon::next_dirty_generation.load(std::memory_order_relaxed);
    if (sync_memo.FastClean(slot, buffer_id.index, binding_epoch, device_addr, size, global_gen)) [[likely]] {
        if (stats) {
            BackStats::AddSingleWriter(hits, 1);
        }
        return;
    }
    // O(1) exact direct word-manager clean check: bypasses DirtyGenerationSum x2, L2 SyncMemo hash/store
    // pollution, and SynchronizeBuffer completely whenever every covering manager has zero CPU/Untracked bits.
    if (memory_tracker.IsRangeCpuCleanFast(device_addr, size)) [[likely]] {
        if (stats) {
            BackStats::AddSingleWriter(hits, 1);
        }
        return;
    }
    u64 before = 0;
    const bool have_before = memory_tracker.DirtyGenerationSum(device_addr, size, before);
    G::SyncKey key{.buffer_id = buffer_id.index, .binding_epoch = binding_epoch, .device_addr = device_addr,
                   .size = size, .dirty_sum = before};
    if (have_before && sync_memo.CleanShared(slot, key, global_gen)) {
        if (stats) {
            BackStats::AddSingleWriter(hits, 1);
        }
        return;
    }
    SynchronizeBuffer(buffer, device_addr, size);
    if (stats) {
        BackStats::AddSingleWriter(misses, 1);
    }
    // The sync leaves the range without CPU bits; kept when none was set while it ran.
    u64 after = 0;
    const bool have_after = memory_tracker.DirtyGenerationSum(device_addr, size, after);
    if (G::AfterSync(have_before, before, have_after, after) == G::SyncStep::Store) {
        key.dirty_sum = after;
        const u64 post_global_gen = VideoCommon::next_dirty_generation.load(std::memory_order_relaxed);
        sync_memo.StoreShared(slot, key, post_global_gen);
    } else {
        sync_memo.Forget(slot);
    }
}

template <class P>
void BufferCache<P>::UpdateDrawIndirect() {
    const auto update = [this](GPUVAddr gpu_addr, size_t size, Binding& binding,
                               DiscardWatch::Reader reader) {
        const std::optional<DAddr> device_addr = gpu_memory->GpuToCpuAddress(gpu_addr);
        if (!device_addr) {
            binding = NULL_BINDING;
            return;
        }
        // Observation 2 of docs/gpu-contract-inventory.md 7.10.18: the host reads the arguments and the count of
        // an indirect draw from this buffer, which BindHostDrawIndirectBuffers synchronizes from the guest memory.
        DiscardWatch::ObserveDeviceRead(*device_addr, size, reader);
        binding = Binding{
            .device_addr = *device_addr,
            .size = static_cast<u32>(size),
            .buffer_id = FindBuffer(*device_addr, static_cast<u32>(size), false),
        };
    };
    if (current_draw_indirect->include_count) {
        update(current_draw_indirect->count_start_address, sizeof(u32),
               channel_state->count_buffer_binding, DiscardWatch::Reader::DrawIndirectCount);
    }
    update(current_draw_indirect->indirect_start_address, current_draw_indirect->buffer_size,
           channel_state->indirect_buffer_binding, DiscardWatch::Reader::DrawIndirectArguments);
}

template <class P>
void BufferCache<P>::UpdateUniformBuffers(size_t stage) {
    ForEachEnabledBit(channel_state->enabled_uniform_buffer_masks[stage], [&](u32 index) {
        if (maxwell3d->GetNativeMacroEngine().native_turing && Tegra::NativeRootTables::IsBank(index)) return;
        Binding& binding = channel_state->uniform_buffers[stage][index];
        if (binding.buffer_id) {
            // Already updated
            return;
        }
        // Mark as dirty
        if constexpr (HAS_PERSISTENT_UNIFORM_BUFFER_BINDINGS) {
            channel_state->dirty_uniform_buffers[stage] |= 1U << index;
        }
        // Resolve buffer
        const u64 epoch_before = binding_epoch;
        binding.buffer_id = FindBuffer(binding.device_addr, binding.size, false);
        if (binding_epoch == epoch_before && binding.buffer_id != NULL_BUFFER_ID &&
            binding_memos_enabled && !Settings::IsGPUFenceBehaviorAccurate()) {
            const Buffer& resolved_buf = slot_buffers[binding.buffer_id];
            const DAddr resolved_dev_page = binding.device_addr & ~0xFFFULL;
            const DAddr resolved_buf_end = resolved_buf.CpuAddr() + resolved_buf.SizeBytes();
            const bool can_patch_page =
                gpu_memory->PageBits() >= 12 && resolved_buf.CpuAddr() <= resolved_dev_page &&
                resolved_dev_page <= resolved_buf_end;
            uniform_bind_memo[stage][index].PatchMatchingValue([&](const auto& k, auto& v) {
                if (k.epoch == epoch_before && v.device_addr == binding.device_addr &&
                    k.size == binding.size) {
                    v.buffer_id = binding.buffer_id;
                    if (can_patch_page) [[likely]] {
                        uniform_page_bind_memo.PatchBufferId(k.address_space, k.generation, k.epoch, k.gpu_addr,
                                                             resolved_dev_page, binding.buffer_id, resolved_buf_end);
                    }
                    uniform_bind_global_memo.PatchBufferId(k.address_space, k.generation, k.epoch, k.gpu_addr, k.size,
                                                           binding.device_addr, binding.buffer_id);
                    return true;
                }
                return false;
            });
        }
    });
}

template <class P>
void BufferCache<P>::UpdateStorageBuffers(size_t stage) {
    ForEachEnabledBit(channel_state->enabled_storage_buffers[stage], [&](u32 index) {
        // Resolve buffer
        Binding& binding = channel_state->storage_buffers[stage][index];
        if constexpr (requires { runtime.UseGroupedStorage(); }) {
            if (runtime.UseGroupedStorage()) { binding.buffer_id = NULL_BUFFER_ID; return; }
        }
        const bool is_written = ((channel_state->written_storage_buffers[stage] >> index) & 1) != 0;
        ResolveStorageBinding(stage, index, binding, is_written, graphics_segments);
    });
}

template <class P>
void BufferCache<P>::UpdateTextureBuffers(size_t stage) {
    ForEachEnabledBit(channel_state->enabled_texture_buffers[stage], [&](u32 index) {
        Binding& binding = channel_state->texture_buffers[stage][index];
        binding.buffer_id = FindBuffer(binding.device_addr, binding.size, false);
    });
}

template <class P>
void BufferCache<P>::UpdateTransformFeedbackBuffers() {
    if (maxwell3d->regs.transform_feedback_enabled == 0) {
        return;
    }
    for (u32 index = 0; index < NUM_TRANSFORM_FEEDBACK_BUFFERS; ++index) {
        UpdateTransformFeedbackBuffer(index);
    }
}

template <class P>
void BufferCache<P>::UpdateTransformFeedbackBuffer(u32 index) {
    const auto& binding = maxwell3d->regs.transform_feedback.buffers[index];
    const GPUVAddr gpu_addr = binding.Address() + binding.start_offset;
    const u32 size = binding.size;
    const std::optional<DAddr> device_addr = gpu_memory->GpuToCpuAddress(gpu_addr);
    if (binding.enable == 0 || size == 0 || !device_addr) {
        channel_state->transform_feedback_buffers[index] = NULL_BINDING;
        return;
    }
    const BufferId buffer_id = FindBuffer(*device_addr, size, false);
    channel_state->transform_feedback_buffers[index] = Binding{
        .device_addr = *device_addr,
        .size = size,
        .buffer_id = buffer_id,
    };
}

template <class P>
void BufferCache<P>::UpdateComputeUniformBuffers() {
    ForEachEnabledBit(channel_state->enabled_compute_uniform_buffer_mask, [&](u32 index) {
        Binding& binding = channel_state->compute_uniform_buffers[index];
        binding = NULL_BINDING;
        const auto& launch_desc = kepler_compute->launch_description;
        if (((launch_desc.const_buffer_enable_mask >> index) & 1) != 0) {
            const auto& cbuf = launch_desc.const_buffer_config[index];
            const std::optional<DAddr> device_addr = TranslateBindGpuAddr(cbuf.Address());
            if (device_addr) {
                binding.device_addr = *device_addr;
                binding.size = cbuf.size;
            }
        }
        binding.buffer_id = FindBuffer(binding.device_addr, binding.size, false);
    });
}

template <class P>
void BufferCache<P>::UpdateComputeStorageBuffers() {
    ForEachEnabledBit(channel_state->enabled_compute_storage_buffers, [&](u32 index) {
        // Resolve buffer
        Binding& binding = channel_state->compute_storage_buffers[index];
        if constexpr (requires { runtime.UseGroupedStorage(); }) {
            if (runtime.UseGroupedStorage()) { binding.buffer_id = NULL_BUFFER_ID; return; }
        }
        const bool is_written = channel_state->written_compute_storage_buffers.Test(index);
        ResolveStorageBinding(NUM_STAGES, index, binding, is_written, compute_segments);
    });
}

template <class P>
void BufferCache<P>::UpdateComputeTextureBuffers() {
    ForEachEnabledBit(channel_state->enabled_compute_texture_buffers, [&](u32 index) {
        Binding& binding = channel_state->compute_texture_buffers[index];
        binding.buffer_id = FindBuffer(binding.device_addr, binding.size, false);
    });
}

template <class P>
void BufferCache<P>::MarkWrittenBuffer(BufferId buffer_id, DAddr device_addr, u32 size, bool needs_sync) {
    if constexpr (!IS_OPENGL) {
        if (needs_sync) {
            Buffer& buffer = slot_buffers[buffer_id];
            buffer.setWriteTick(runtime.CurrentTick());
        }
    }
    VideoCommon::CmdDiag::Producer(device_addr, size, "storage-binding", false);

    // Exact L1D-resident memo for repeated draw writes to the same (device_addr, size) range: skips
    // redundant 2048-page walks in UniformPool, write_keeper, memory_tracker, quiet_pages, gpu_modified_ranges,
    // ArmReadTraps, gpu_written_registry, and list_page_copies when nothing invalidated the range since.
    // All mutations to early_landed, read_downloads, async_downloads, list_page_copies, watched_handle_pages,
    // cpu_read_ranges, and Type::GPU clears bump written_mark_epoch so hits remain exact under trap-early.
    const bool split_full = VideoCommon::BackStats::Probes(
        VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Full);
    const bool traps_active = read_traps_policy && ReadTrapsActive();
    const bool memo_eligible = size != 0 && !list_copy_producer && !split_full &&
                               (traps_active || !AsyncBufferDownloads());
    const u64 cur_epoch = memo_eligible ? written_mark_epoch.load(std::memory_order_acquire) : 0;
    const u64 cur_put_epoch = (memo_eligible && write_keeper) ? write_keeper->PutEpoch() : 0;
    const size_t memo_slot = static_cast<size_t>(((device_addr >> 12) ^ (device_addr >> 18) ^ (size >> 12)) &
                                                 (WRITTEN_MARK_MEMO_SIZE - 1));
    if (memo_eligible) [[likely]] {
        const WrittenMarkMemoEntry& entry = written_mark_memo[memo_slot];
        if (entry.addr == device_addr && entry.size == size && entry.epoch == cur_epoch &&
            entry.keeper_put_epoch == cur_put_epoch &&
            entry.traps_active == static_cast<u8>(traps_active)) [[likely]] {
            if constexpr (!IS_OPENGL && USE_MEMORY_MAPS) {
                if (side_copy_mode != 0) {
                    const u64 pkt = VideoCommon::RenderPages::preparing_packet;
                    write_tick_ring[write_tick_head & (kWriteTickSlots - 1)] = WriteTickEntry{
                        .begin = device_addr,
                        .end = device_addr + size,
                        .tick = pkt == 0 ? runtime.CurrentTick() : u64{0},
                        .packet = pkt,
                    };
                    ++write_tick_head;
                }
            }
            if (entry.had_cpu_read_overlap != 0) [[unlikely]] {
                if (traps_active) {
                    if (read_back_early) {
                        std::scoped_lock cpu_read_lock{cpu_read_mutex};
                        cpu_read_ranges.ForEachInRange(device_addr, size, [this](DAddr start, DAddr end) {
                            AddToLot(VideoCommon::DownloadLots::Kind::Early, start, end - start);
                            VideoCommon::LotCensus::NoteAdd(VideoCommon::LotCensus::Lot::Early);
                        });
                    }
                } else {
                    std::scoped_lock cpu_read_lock{cpu_read_mutex};
                    cpu_read_ranges.ForEachInRange(device_addr, size, [this](DAddr start, DAddr end) {
                        AddToLot(VideoCommon::DownloadLots::Kind::Download, start, end - start);
                        VideoCommon::LotCensus::NoteAdd(VideoCommon::LotCensus::Lot::Download);
                        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                           VideoCommon::BackStatsSelection::Level::Medium)) {
                            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.buffer_download_queued_bytes,
                                                        end - start);
                        }
                    });
                }
            }
            return;
        }
    }

    NoteUniformWrite(device_addr, size);
    if (write_keeper && write_keeper->Revoke(device_addr, size) != 0) [[unlikely]] {
        // BW3: a guest core claimed a page between SynchronizeBuffer and MarkWrittenBuffer;
        // upload folded CPU bytes and clear CPU/Untracked before marking GPU-modified so
        // Untracked never masks the new GPU bit.
        SynchronizeBuffer(slot_buffers[buffer_id], device_addr, size);
    }
    memory_tracker.MarkRegionAsGpuModified(device_addr, size);
    // docs/draw-path-plan.md 20.1: the range becomes GPU-modified, so a write over it is no longer quiet; before the Add, under
    // the cache lock.
    if (QuietPages* const quiet = SessionQuietPages()) {
        quiet->Arm(device_addr, size);
    }
    gpu_modified_ranges.Add(device_addr, size);
    // write_keeper->Revoke(device_addr, size) already ran above; avoid a second 2048-page scan inside QueueDownload.
    bool had_cpu_read_overlap = false;
    QueueDownload(device_addr, size, false, &had_cpu_read_overlap);
    NoteGpuWrite(device_addr, size);
    // LW-2 (32.42): a compute dispatch's or a DMA's write is a producer (its copy follows); a draw's is not.
    NoteListPageBufferMutation(device_addr, size,
                               list_copy_producer ? VideoCommon::ListPageCopies::MutationKind::ProducerCopy
                                                  : VideoCommon::ListPageCopies::MutationKind::Draw);
    if (memo_eligible) {
        written_mark_memo[memo_slot] = WrittenMarkMemoEntry{
            .addr = device_addr,
            .epoch = written_mark_epoch.load(std::memory_order_acquire),
            .keeper_put_epoch = write_keeper ? write_keeper->PutEpoch() : 0,
            .size = size,
            .had_cpu_read_overlap = static_cast<u8>(had_cpu_read_overlap ? 1 : 0),
            .traps_active = static_cast<u8>(traps_active ? 1 : 0),
        };
    }
}

template <class P>
void BufferCache<P>::NoteGpuWrite(DAddr device_addr, u64 size) {
    if (!gpu_written_lists) {
        return;
    }
    const auto written = gpu_written_registry.NoteWrite(device_addr, size);
    namespace BackStats = VideoCommon::BackStats;
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Full)) { // the full registry line (3.38)
        auto& lists = BackStats::shared.gpu_lists;
        BackStats::Add(written.bits_marked ? lists.bit_marks : lists.bit_marks_saved, 1);
        BackStats::Add(lists.bit_words, written.bit_words);
        BackStats::Add(written.words_added ? lists.word_adds : lists.word_adds_saved, 1);
        if (written.words_added) {
            lists.word_intervals.store(gpu_written_registry.ProvenanceIntervals(), std::memory_order_relaxed);
        }
        // 15.51 (c): the GPU writes that land on pages already read as list pages (a later entry there drains for them).
        if (gpu_written_registry.MeetsListPages(device_addr, size)) {
            BackStats::Add(lists.list_page_writes, 1);
        }
    }
}

template <class P>
void BufferCache<P>::NoteCpuWriteApplied(DAddr device_addr, u64 size) {
    if (!gpu_written_lists) {
        return;
    }
    NoteListPageBufferMutation(device_addr, size, VideoCommon::ListPageCopies::MutationKind::Cpu); // LW-2 (32.42)
    namespace BackStats = VideoCommon::BackStats;
    // 15.36 (CL-D14): only the writes that meet a list page are counted and timed; the others leave at once.
    // 15.59 (LW-1): a retirement changes the provenance the front's snapshot copied (also for a write OnCPUWrite was not
    // asked about: held_write_answer=lock skips the page a core last had held).
    if (!BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Full) || !gpu_written_registry.MeetsListPages(device_addr, size)) {
        if (gpu_written_registry.RetireCpuWrite(device_addr, size).removed) {
            VideoCommon::GpuWrittenList::NoteCpuOverwrite();
            InvalidateWrittenMarkMemo();
        }
        return;
    }
    const u64 start = BackStats::Stamp();
    const auto retired = gpu_written_registry.RetireCpuWrite(device_addr, size);
    auto& lists = BackStats::shared.gpu_lists;
    BackStats::Add(lists.retire_ticks, BackStats::Stamp() - start);
    BackStats::Add(lists.retire_searches, retired.searched ? 1 : 0);
    BackStats::Add(lists.retire_removed, retired.removed ? 1 : 0);
    if (retired.removed) {
        VideoCommon::GpuWrittenList::NoteCpuOverwrite();
        InvalidateWrittenMarkMemo();
    }
}

template <class P>
void BufferCache<P>::NoteGpuReach(DAddr device_addr, u64 size) {
    if (!gpu_written_lists) {
        return;
    }
    const auto reached = gpu_written_registry.NoteReach(device_addr, size);
    namespace BackStats = VideoCommon::BackStats;
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split, VideoCommon::BackStatsSelection::Level::Full)) {
        auto& lists = BackStats::shared.gpu_lists;
        BackStats::Add(reached.marked ? lists.reach_marks : lists.reach_marks_saved, 1);
        BackStats::Add(lists.reach_words, reached.words);
    }
}

template <class P>
u32 BufferCache<P>::RegisterGpuWrittenListPages(std::span<const VideoCommon::GpuWrittenList::Chunk> chunks) {
    // 10.143 (BW1): a list page never holds a write state; revoked before it becomes one.
    if (write_keeper) {
        for (const VideoCommon::GpuWrittenList::Chunk& chunk : chunks) {
            if (chunk.device && chunk.size != 0) {
                write_keeper->Revoke(*chunk.device, chunk.size);
            }
        }
    }
    // docs/draw-path-plan.md 11: a list page is never held without the lock (OnCPUWrite's counter of 15.13 step 6(iv)
    // stays exact): the mirror drops the bits of these pages now and never sets them again.
    if (held_write_mirror) {
        bool any_listed = false;
        for (const VideoCommon::GpuWrittenList::Chunk& chunk : chunks) {
            if (chunk.device && chunk.size != 0) {
                held_write_mirror->ListPages(*chunk.device, chunk.size);
                any_listed = true;
            }
        }
        if (any_listed) {
            // Drain guest writes currently inside LandingWriteGate so CompleteHeldAnswers(true) can read
            // has_any_listed / listed via acquire loads without per-write fetch_or(0) RMW bounce.
            Core::SessionLandingWriteGate().DrainInFlightGuestWrites();
        }
    }
    // The pages become list pages (the CPU reuse counter, the retirement of 15.36 and the indicators).
    const auto pages = gpu_written_registry.RegisterListPages(chunks);
    if (pages.new_pages != 0) {
        InvalidateWrittenMarkMemo();
        if (VideoCommon::BackStats::Enabled()) {
            VideoCommon::BackStats::shared.gpu_lists.known_pages.store(gpu_written_registry.KnownListPages(),
                                                                      std::memory_order_relaxed);
        }
    }
    return pages.new_pages;
}

template <class P>
VideoCommon::GpuWrittenList::EntryRead BufferCache<P>::ReadGpuWrittenList(
    std::span<const VideoCommon::GpuWrittenList::Chunk> chunks, std::span<const u8> submitted, std::span<u8> out) {
    VideoCommon::GpuWrittenList::EntryRead result;
    // 15.13 step 5(b): the download the cache already has (DownloadBufferMemory: copy, ReadDownload with its wait, the
    // write to guest memory), only what is still dirty.
    for (const VideoCommon::GpuWrittenList::Chunk& chunk : chunks) {
        if (chunk.device) {
            result.downloaded_bytes += DownloadMemory(*chunk.device, chunk.size);
        }
    }
    // 15.13 step 5(c) with 15.15 step 3.
    result.composed = VideoCommon::GpuWrittenList::Compose(
        out, submitted, chunks,
        [this](u64 address, u64 size, auto&& func) {
            gpu_written_registry.ForEachGpuWritten(address, size, std::forward<decltype(func)>(func));
        },
        [this](u64 address, u8* destination, u64 size) { device_memory.ReadBlockUnsafe(address, destination, size); });
    return result;
}

template <class P>
u64 BufferCache<P>::SnapshotGpuWrittenLists(u64 epoch, VideoCommon::GpuWrittenList::ListSnapshot& snapshot) {
    u64 downloaded_bytes = 0;
    // docs/draw-path-plan.md 32.42 (LW-2 step a, LW2-B2 exit a): with E drained and R stopped, a page whose producer copy
    // is still its content is read from the copy after the wait of the copy's tick, instead of downloaded with a Finish.
    // The other pages are downloaded as before (and gpu_modified_ranges moves only for them).
    const bool any_served = ServeListPagesFromCopies();
    // docs/gpu-produced-data-plan.md 15.59 (LW-1): what is still dirty over every known list page, not only the entry's,
    // so that the next entries of this cut find their bytes in the snapshot.
    // Batch every unserved list run into ONE staging copy and ONE runtime.Finish() instead of one Finish() per run.
    if constexpr (USE_MEMORY_MAPS) {
        ReadCopies copies;
        gpu_written_registry.ForEachListRun([&](u64 begin, u64 end) {
            if (!any_served) {
                downloaded_bytes += CollectReadCopies(begin, end - begin, copies);
                return;
            }
            // The run without its served pages, joined (as many downloads as gaps between served pages).
            constexpr u64 page_size = VideoCommon::ListPageCopies::PageSize;
            u64 from = begin;
            for (u64 page_addr = begin & ~(page_size - 1); page_addr < end; page_addr += page_size) {
                if (!IsListPageServed(page_addr / page_size)) {
                    continue;
                }
                if (from < page_addr) {
                    downloaded_bytes += CollectReadCopies(from, page_addr - from, copies);
                }
                from = (std::min)(end, page_addr + page_size);
            }
            if (from < end) {
                downloaded_bytes += CollectReadCopies(from, end - from, copies);
            }
        });
        if (!copies.copies.empty()) {
            LandReadCopies(copies);
        }
    } else {
        gpu_written_registry.ForEachListRun([&](u64 begin, u64 end) {
            if (!any_served) {
                downloaded_bytes += DownloadMemory(begin, end - begin);
                return;
            }
            // The run without its served pages, joined (as many downloads as gaps between served pages).
            constexpr u64 page_size = VideoCommon::ListPageCopies::PageSize;
            u64 from = begin;
            for (u64 page_addr = begin & ~(page_size - 1); page_addr < end; page_addr += page_size) {
                if (!IsListPageServed(page_addr / page_size)) {
                    continue;
                }
                if (from < page_addr) {
                    downloaded_bytes += DownloadMemory(from, page_addr - from);
                }
                from = (std::min)(end, page_addr + page_size);
            }
            if (from < end) {
                downloaded_bytes += DownloadMemory(from, end - from);
            }
        });
    }
    // Under the lock, as every bump of the generation: a CPU write over GPU words after this moves it.
    const u64 generation = VideoCommon::GpuWrittenList::CpuOverwriteGeneration();
    snapshot.Build(
        epoch, generation,
        [this](auto&& func) { gpu_written_registry.ForEachListRun(std::forward<decltype(func)>(func)); },
        [this](u64 address, u64 size, auto&& func) {
            gpu_written_registry.ForEachGpuWritten(address, size, std::forward<decltype(func)>(func));
        },
        [this, any_served](u64 address, u8* destination, u64 size) {
            if (!any_served) {
                device_memory.ReadBlockUnsafe(address, destination, size);
                return;
            }
            ReadListBytes(address, destination, size);
        });
    list_copy_served.clear();
    return downloaded_bytes;
}

template <class P>
bool BufferCache<P>::IsListPageServed(u64 page) const {
    const auto it = std::ranges::lower_bound(list_copy_served, page, {}, &std::pair<u64, const u8*>::first);
    return it != list_copy_served.end() && it->first == page;
}

template <class P>
void BufferCache<P>::ReadListBytes(u64 address, u8* destination, u64 size) {
    constexpr u64 page_size = VideoCommon::ListPageCopies::PageSize;
    while (size != 0) {
        const u64 page = address / page_size;
        const u64 offset = address % page_size;
        const u64 length = (std::min)(size, page_size - offset);
        const auto it = std::ranges::lower_bound(list_copy_served, page, {}, &std::pair<u64, const u8*>::first);
        if (it != list_copy_served.end() && it->first == page && it->second != nullptr) {
            std::memcpy(destination, it->second + offset, static_cast<size_t>(length));
        } else {
            device_memory.ReadBlockUnsafe(address, destination, length);
        }
        address += length;
        destination += length;
        size -= length;
    }
}

template <class P>
bool BufferCache<P>::ServeListPagesFromCopies() {
    list_copy_served.clear();
    if constexpr (!LIST_PAGE_COPIES) {
        return false;
    } else {
        namespace C = VideoCommon::ListPageCopies;
        namespace BackStats = VideoCommon::BackStats;
        static_assert(C::NumMutationKinds == std::tuple_size_v<decltype(BackStats::shared.gpu_lists.copy_fallbacks_stale)>);
        if (!gpu_written_lists || list_page_copies.PageCount() == 0) {
            return false;
        }
        if (list_page_copies.CopyCount() == 0 &&
            !BackStats::Probes(VideoCommon::BackStatsSelection::Group::Split,
                               VideoCommon::BackStatsSelection::Level::Full)) [[likely]] {
            return false;
        }
        const bool stats = BackStats::Enabled();
        auto& lists = BackStats::shared.gpu_lists;
        struct Candidate {
            u64 page;
            const ListCopyStaging* staging;
            u64 tick;
            bool cpu_touched_copy;
        };
        boost::container::small_vector<Candidate, 32> candidates;
        gpu_written_registry.ForEachListRun([&](u64 begin, u64 end) {
            for (u64 page_addr = begin & ~(C::PageSize - 1); page_addr < end; page_addr += C::PageSize) {
                // The words the snapshot reads from this page: the provenance, rounded out to whole words.
                C::WordSet gpu_words;
                gpu_written_registry.ForEachGpuWritten(page_addr, C::PageSize, [&](u64 start, u64 stop) {
                    const u64 from = (std::max)(start, page_addr) - page_addr;
                    const u64 to = (std::min)(stop, page_addr + C::PageSize) - page_addr;
                    for (u64 word = from / 4; word < (to + 3) / 4; ++word) {
                        gpu_words.set(static_cast<size_t>(word));
                    }
                });
                if (gpu_words.none()) {
                    continue; // nothing of it goes into the snapshot: downloaded as before
                }
                const u64 page = page_addr / C::PageSize;
                switch (list_page_copies.CanUseCopy(page, gpu_words)) {
                case C::Verdict::Hit: {
                    const auto* const entry = list_page_copies.Find(page);
                    candidates.push_back(Candidate{page, &entry->staging, entry->copy_tick,
                                                   stats && entry->cpu_touched_copy});
                    break;
                }
                case C::Verdict::FallbackUnregistered: // only a reader other than the list one gets it; counted as new
                case C::Verdict::FallbackNew:
                    if (stats) {
                        BackStats::Add(lists.copy_fallbacks_new, 1);
                    }
                    break;
                case C::Verdict::FallbackIncomplete:
                    if (stats) {
                        BackStats::Add(lists.copy_fallbacks_incomplete, 1);
                    }
                    break;
                case C::Verdict::FallbackStale:
                    if (stats) {
                        BackStats::Add(lists.copy_fallbacks_stale[static_cast<size_t>(list_page_copies.StaleKind(page))], 1);
                    }
                    break;
                }
            }
        });
        if (candidates.empty()) {
            return false;
        }
        // Each distinct tick once (typically one per cut): the copy's chunk was flushed by its producer on E, which the
        // drain finished, so only the semaphore is waited (no scheduler wait, no flush, no Finish).
        boost::container::small_vector<u64, 4> ticks;
        boost::container::small_vector<u64, 4> refused;
        for (const Candidate& candidate : candidates) {
            if (std::ranges::find(ticks, candidate.tick) == ticks.end()) {
                ticks.push_back(candidate.tick);
            }
        }
        for (const u64 tick : ticks) {
            if (runtime.IsFree(tick)) {
                continue;
            }
            const u64 start = stats ? BackStats::Stamp() : 0;
            if (!runtime.WaitSubmittedListCopyTick(tick)) {
                refused.push_back(tick);
            }
            if (stats) {
                BackStats::Add(lists.copy_wait_ticks, BackStats::Stamp() - start);
            }
        }
        for (const Candidate& candidate : candidates) {
            if (std::ranges::find(refused, candidate.tick) != refused.end()) {
                if (stats) {
                    BackStats::Add(lists.copy_fallbacks_tick, 1); // downloaded instead
                }
                continue;
            }
            // CL-B4: a download staging that is not host-coherent is invalidated before the host reads it.
            runtime.InvalidateStaging(*candidate.staging);
            list_copy_served.emplace_back(candidate.page, candidate.staging->mapped_span.data());
            if (candidate.cpu_touched_copy) {
                BackStats::Add(lists.copy_hits_after_cpu, 1);
            }
        }
        if (stats) {
            BackStats::Add(lists.copy_hits, list_copy_served.size());
        }
        // The runs come sorted and apart, and the pages of a run in order: the vector is sorted for the lookups.
        return !list_copy_served.empty();
    }
}

template <class P>
bool BufferCache<P>::RecordListedPageCopies() {
    if constexpr (!LIST_PAGE_COPIES) {
        return false;
    } else {
        namespace C = VideoCommon::ListPageCopies;
        const std::vector<u64> pages = list_page_copies.TakePending();
        if (pages.empty()) {
            return false;
        }
        // AUD-D1 (docs/draw-path-plan.md 32.52, 32.53): a copy is the page's content only because its command enters the
        // scheduler after the producer's write. Inside a draw scope (commands go to a packet) or while the render thread
        // plays a posted packet that order does not hold: no copy is recorded (the front downloads), counted.
        bool unordered = VideoCommon::RenderPages::playing_packet != 0;
        if constexpr (requires { runtime.CommandsOpen(); }) {
            unordered = unordered || runtime.CommandsOpen();
        }
        if (unordered) {
            namespace BackStats = VideoCommon::BackStats;
            if (BackStats::Enabled()) {
                BackStats::Add(BackStats::shared.gpu_lists.copy_skipped_unordered, 1);
            }
            // AUD-D8: nothing fails silently; the log does not depend on the statistics (first 8 and powers of two).
            static Common::LogBudget budget{8};
            if (const auto note = budget.Next(); note.log) {
                LOG_ERROR(HW_GPU,
                          "[ListPageCopies] page copies skipped as unordered (playing packet {}, total {}); "
                          "the front downloads those pages instead",
                          VideoCommon::RenderPages::playing_packet, note.total);
            }
            return false;
        }
        struct Recorded {
            u64 page;
            ListCopyStaging staging;
            C::WordSet covered;
            u64 bytes{}; ///< AUD-D3: the bytes of the page the buffers' pieces hold (complete when all of it)
        };
        boost::container::small_vector<Recorded, 8> recorded;
        for (const u64 page : pages) {
            const DAddr page_addr = page * C::PageSize;
            Recorded copy{page, runtime.DownloadStagingBuffer(C::PageSize, true), {}};
            // A page may lie on several buffers: each piece at its place in the staging, its whole words covered.
            ForEachBufferInRange(page_addr, C::PageSize, [&](BufferId, Buffer& buffer) {
                const DAddr begin = (std::max)(page_addr, buffer.CpuAddr());
                const DAddr end = (std::min)(page_addr + C::PageSize, buffer.CpuAddr() + buffer.SizeBytes());
                if (begin >= end) {
                    return;
                }
                std::array copies{BufferCopy{
                    .src_offset = buffer.Offset(begin),
                    .dst_offset = copy.staging.offset + (begin - page_addr),
                    .size = end - begin,
                }};
                buffer.MarkUsage(copies[0].src_offset, copies[0].size);
                runtime.CopyBuffer(copy.staging.buffer, buffer, copies, true);
                copy.bytes += end - begin;
                for (u64 word = (begin - page_addr + 3) / 4; word < (end - page_addr) / 4; ++word) {
                    copy.covered.set(static_cast<size_t>(word));
                }
            });
            recorded.push_back(copy);
        }
        // Read after every copy is recorded: the chunk the producer flushes next holds them all.
        InvalidateWrittenMarkMemo();
        const u64 tick = runtime.CurrentTick();
        u64 kept = 0;
        for (Recorded& copy : recorded) {
            // AUD-D3: a page with a piece on no buffer is incomplete (its words there are not in `covered` either).
            if (list_page_copies.RecordCopy(copy.page, tick, copy.covered, copy.bytes == C::PageSize, copy.staging)) {
                ++kept;
            } else {
                runtime.FreeDeferredStagingBuffer(copy.staging); // not queued by a producer: never expected
            }
        }
        namespace BackStats = VideoCommon::BackStats;
        if (BackStats::Enabled() && kept != 0) {
            BackStats::Add(BackStats::shared.gpu_lists.copy_flushes, 1);
            BackStats::Add(BackStats::shared.gpu_lists.copy_pages, kept);
        }
        return kept != 0;
    }
}

template <class P>
bool BufferCache<P>::MeetsListPages(DAddr device_addr, u64 size) const {
    if constexpr (LIST_PAGE_COPIES) {
        return gpu_written_lists && gpu_written_registry.MeetsListPages(device_addr, size);
    } else {
        (void)device_addr;
        (void)size;
        return false;
    }
}

template <class P>
void BufferCache<P>::NoteListPageBufferMutation(DAddr device_addr, u64 size,
                                                VideoCommon::ListPageCopies::MutationKind kind) {
    if constexpr (LIST_PAGE_COPIES) {
        if (!gpu_written_lists) {
            return;
        }
        gpu_written_registry.ForEachListPieceInRange(device_addr, size, [&](u64 start, u64 end) {
            list_page_copies.NoteMutation(start, end - start, kind);
        });
    }
}

template <class P>
void BufferCache<P>::FreeListPageCopies(bool all) {
    if constexpr (LIST_PAGE_COPIES) {
        if (all) {
            list_page_copies.Clear();
        }
        if (list_page_copies.RetiredCount() == 0) {
            return;
        }
        // FreeDeferred stamps the entry with the current tick, so the pool reuses it only after that tick too.
        auto freed = list_page_copies.CollectRetireable([&](u64 tick) { return all || runtime.IsFree(tick); });
        for (ListCopyStaging& staging : freed) {
            runtime.FreeDeferredStagingBuffer(staging);
        }
    }
}

template <class P>
BufferId BufferCache<P>::FindBuffer(DAddr device_addr, u32 size, bool sparse_compatible) {
    if (device_addr == 0) {
        return NULL_BUFFER_ID;
    }
    const u64 page = device_addr >> CACHING_PAGEBITS;
    BufferId buffer_id{};
    FindPageMemoEntry& entry = find_page_memo[(page ^ (page >> 10)) & (FIND_PAGE_MEMO_SIZE - 1)];
    if (entry.epoch == binding_epoch && entry.page == page) {
        buffer_id = entry.buffer_id;
    } else {
        buffer_id = page_table[page];
        if (buffer_id) {
            const Buffer& buf = slot_buffers[buffer_id];
            bool sparse_compat = true;
            if constexpr (requires { buf.IsSparseCompatible(); }) {
                sparse_compat = buf.IsSparseCompatible();
            }
            entry = FindPageMemoEntry{page, binding_epoch, buffer_id, buf.CpuAddr(), buf.SizeBytes(),
                                      sparse_compat};
        } else {
            entry = FindPageMemoEntry{page, binding_epoch, BufferId{}, 0, 0, false};
        }
    }
    if (buffer_id) {
        if (device_addr >= entry.buffer_addr &&
            device_addr - entry.buffer_addr <= entry.buffer_size &&
            u64{size} <= entry.buffer_size - (device_addr - entry.buffer_addr) &&
            (!sparse_compatible || entry.sparse_compatible)) {
            if (WriteSyncWaits(false)) {
                SynchronizeBufferWrites(slot_buffers[buffer_id]);
            }
            return buffer_id;
        }
    }
    return CreateBuffer(device_addr, size, sparse_compatible);
}

template <class P>
bool BufferCache<P>::WriteSyncWaits(bool balanced_too) const {
    // docs/critical-path-study.md 10.135 B2-B2: the operation decided once, before its scope opened, that it waits for no
    // fence; a second read of the settings here could disagree and reach the scheduler from inside the scope.
    if (buffer_op_no_gpu_wait) {
        return false;
    }
    return Settings::IsGPUFenceBehaviorAccurate() || (balanced_too && Settings::IsGPUFenceBehaviorBalanced());
}

template <class P>
void BufferCache<P>::SynchronizeBufferWrites(Buffer& buffer) {
    if constexpr (!IS_OPENGL) {
        const u64 buffer_tick = buffer.getWriteTick();
        if (!runtime.IsFree(buffer_tick)) {
            runtime.Wait(buffer_tick);
        }
    }
}

template <class P>
typename BufferCache<P>::OverlapResult BufferCache<P>::ResolveOverlaps(DAddr device_addr,
                                                                       u32 wanted_size) {
    static constexpr int STREAM_LEAP_THRESHOLD = 16;
    boost::container::small_vector<BufferId, 16> overlap_ids;
    DAddr begin = device_addr;
    DAddr end = device_addr + wanted_size;
    int stream_score = 0;
    bool has_stream_leap = false;
    auto expand_begin = [&](DAddr add_value) {
        static constexpr DAddr min_page = CACHING_PAGESIZE + Core::DEVICE_PAGESIZE;
        if (add_value > begin - min_page) {
            begin = min_page;
            device_addr = Core::DEVICE_PAGESIZE;
            return;
        }
        begin -= add_value;
        device_addr = begin - CACHING_PAGESIZE;
    };
    auto expand_end = [&](DAddr add_value) {
        static constexpr DAddr max_page = 1ULL << Tegra::MaxwellDeviceMemoryManager::AS_BITS;
        if (add_value > max_page - end) {
            end = max_page;
            return;
        }
        end += add_value;
    };
    if (begin == 0) {
        return OverlapResult{
            .ids = std::move(overlap_ids),
            .begin = begin,
            .end = end,
            .has_stream_leap = has_stream_leap,
        };
    }
    for (; device_addr >> CACHING_PAGEBITS < Common::DivCeil(end, CACHING_PAGESIZE);
         device_addr += CACHING_PAGESIZE) {
        const BufferId overlap_id = page_table[device_addr >> CACHING_PAGEBITS];
        if (!overlap_id) {
            continue;
        }
        // A stale entry points at a deleted slot, at a slot reused by a buffer that is not
        // registered yet, or at a buffer that does not cover this page. Joining it would delete
        // (or unregister) a buffer that does not own the page, so drop the entry instead.
        const bool live = slot_buffers.contains(overlap_id);
        const Buffer* const candidate = live ? &slot_buffers[overlap_id] : nullptr;
        const bool registered = candidate && candidate->getLRUID() != SIZE_MAX;
        const bool covers = candidate && candidate->CpuAddr() <= device_addr &&
                            device_addr < candidate->CpuAddr() + candidate->SizeBytes();
        if (!registered || !covers) [[unlikely]] {
            static u32 stale_logs = 0;
            if (stale_logs < 16) {
                ++stale_logs;
                LOG_ERROR(HW_GPU,
                          "Stale buffer page: device_addr={:#x} buffer_id={} live={} "
                          "registered={} range={:#x}+{:#x}",
                          device_addr, overlap_id.index, live, registered,
                          candidate ? candidate->CpuAddr() : 0,
                          candidate ? candidate->SizeBytes() : 0);
            }
            page_table[device_addr >> CACHING_PAGEBITS] = BufferId{};
            ++binding_epoch;
            continue;
        }
        Buffer& overlap = slot_buffers[overlap_id];
        if (overlap.IsPicked()) {
            continue;
        }
        overlap_ids.push_back(overlap_id);
        overlap.Pick();
        const DAddr overlap_device_addr = overlap.CpuAddr();
        const bool expands_left = overlap_device_addr < begin;
        if (expands_left) {
            begin = overlap_device_addr;
        }
        const DAddr overlap_end = overlap_device_addr + overlap.SizeBytes();
        const bool expands_right = overlap_end > end;
        if (overlap_end > end) {
            end = overlap_end;
        }
        stream_score += overlap.StreamScore();
        if (stream_score > STREAM_LEAP_THRESHOLD && !has_stream_leap) {
            // When this memory region has been joined a bunch of times, we assume it's being used
            // as a stream buffer. Increase the size to skip constantly recreating buffers.
            has_stream_leap = true;
            if (expands_right) {
                expand_begin(CACHING_PAGESIZE * 128);
            }
            if (expands_left) {
                expand_end(CACHING_PAGESIZE * 128);
            }
        }
    }
    return OverlapResult{
        .ids = std::move(overlap_ids),
        .begin = begin,
        .end = end,
        .has_stream_leap = has_stream_leap,
    };
}

template <class P>
void BufferCache<P>::JoinOverlap(BufferId new_buffer_id, BufferId overlap_id,
                                 bool accumulate_stream_score) {
    Buffer& new_buffer = slot_buffers[new_buffer_id];
    Buffer& overlap = slot_buffers[overlap_id];
    if (accumulate_stream_score) {
        new_buffer.IncreaseStreamScore(overlap.StreamScore() + 1);
    }
    boost::container::small_vector<BufferCopy, 10> copies;
    const size_t dst_base_offset = overlap.CpuAddr() - new_buffer.CpuAddr();
    copies.push_back(BufferCopy{
        .src_offset = 0,
        .dst_offset = dst_base_offset,
        .size = overlap.SizeBytes(),
    });
    new_buffer.MarkUsage(copies[0].dst_offset, copies[0].size);
    runtime.CopyBuffer(new_buffer, overlap, copies, true);
#ifdef YUZU_LEGACY
    if (immediately_free)
        runtime.Finish();
#endif
    DeleteBuffer(overlap_id, true);
}

template <class P>
BufferId BufferCache<P>::CreateBuffer(DAddr device_addr, u32 wanted_size,
                                      bool sparse_compatible) {
    ++binding_epoch; // BC-G1: a slot gets a range (and overlapped ones may be joined and deleted)
    const auto requested = VideoCommon::AlignedCacheBufferRange(device_addr, wanted_size, CACHING_PAGESIZE);
    const OverlapResult overlap = ResolveOverlaps(requested.begin, requested.size);
    u32 size;
    try {
        size = VideoCommon::CheckedCacheBufferRange(overlap.begin, overlap.end).size;
    } catch (const std::overflow_error&) {
        // ResolveOverlaps picked these buffers; a refused union must leave the old cache intact and reusable.
        for (const BufferId id : overlap.ids) {
            slot_buffers[id].Unpick();
        }
        LOG_ERROR(HW_GPU, "Buffer cache overlap cannot be represented: begin={:#x} end={:#x}", overlap.begin, overlap.end);
        throw Shader::RuntimeError("Buffer cache overlap exceeds supported 32-bit range");
    }
    const BufferId new_buffer_id =
        slot_buffers.insert(runtime, overlap.begin, size, sparse_compatible);
    auto& new_buffer = slot_buffers[new_buffer_id];
    const size_t size_bytes = new_buffer.SizeBytes();
    runtime.ClearBuffer(new_buffer, 0, size_bytes, 0);
    new_buffer.MarkUsage(0, size_bytes);
    for (const BufferId overlap_id : overlap.ids) {
        JoinOverlap(new_buffer_id, overlap_id, !overlap.has_stream_leap);
    }
    Register(new_buffer_id);
    TouchBuffer(new_buffer, new_buffer_id);
    return new_buffer_id;
}

template <class P>
void BufferCache<P>::Register(BufferId buffer_id) {
    ChangeRegister<true>(buffer_id);
}

template <class P>
void BufferCache<P>::Unregister(BufferId buffer_id) {
    ChangeRegister<false>(buffer_id);
}

template <class P>
template <bool insert>
void BufferCache<P>::ChangeRegister(BufferId buffer_id) {
    // Inventory 7.9.37 (P3): every buffer id a binding memo kept is checked against this.
    ++binding_epoch;
    Buffer& buffer = slot_buffers[buffer_id];
    const auto size = buffer.SizeBytes();
    const DAddr device_addr_begin = buffer.CpuAddr();
    const DAddr device_addr_end = device_addr_begin + size;
    const u64 page_begin = device_addr_begin / CACHING_PAGESIZE;
    const u64 page_end = Common::DivCeil(device_addr_end, CACHING_PAGESIZE);
    if (insert) {
        total_used_memory += Common::AlignUp(size, 1024);
        buffer.setLRUID(lru_cache.Insert(buffer_id, frame_tick));
    } else {
        total_used_memory -= Common::AlignUp(size, 1024);
        if (buffer.getLRUID() != SIZE_MAX) {
            lru_cache.Free(buffer.getLRUID());
            buffer.setLRUID(SIZE_MAX);
        }
    }
    // 10.143 (BW1): the pages change between "no buffer" and "a buffer": their write states go first.
    if (write_keeper) {
        write_keeper->Revoke(device_addr_begin, size);
    }
    // docs/draw-path-plan.md 11: the pages of the buffer become eligible for the held-write mirror, or stop being (and
    // lose their bit). Under the lock, with the page table.
    if (held_write_mirror) {
        if constexpr (insert) {
            held_write_mirror->Registered(device_addr_begin, size);
        } else {
            held_write_mirror->Unregistered(device_addr_begin, size);
        }
    }
    for (u64 page = page_begin; page != page_end; ++page) {
        if constexpr (insert) {
            page_table[page] = buffer_id;
        } else if (page_table[page] == buffer_id) {
            page_table[page] = BufferId{};
        }
    }
}

template <class P>
void BufferCache<P>::TouchBuffer(Buffer& buffer, BufferId buffer_id) noexcept {
    if (buffer_id != NULL_BUFFER_ID && buffer.getLRUID() != SIZE_MAX) {
        if (buffer.LruTouchedTick() == frame_tick) {
            return;
        }
        buffer.SetLruTouchedTick(frame_tick);
        lru_cache.Touch(buffer.getLRUID(), frame_tick);
    }
}

template <class P>
VideoCommon::NativeStorageUse BufferCache<P>::SynchronizeAndMarkStorageBinding(size_t storage_slot, Buffer& buffer,
                                                                                const Binding& binding, bool is_written,
                                                                                bool needs_sync) {
    // Inventory 7.9.19: what a native binding binds past its window is synchronized on its first use of each frame.
    // Until then the shader reads CPU data there as of that synchronization: at most one frame late. The decision
    // (marks, windows, the once-per-frame claim) is VideoCommon::PlanNativeStorageUse, tested in 7.9.25. The use and the
    // write mark follow the synchronization in this order, for both BindHost*StorageBuffers (inventory 7.9.28).
    const VideoCommon::NativeStorageUse use = VideoCommon::PlanNativeStorageUse(
        binding.size, binding.mark_size, binding.sync_size, buffer.Offset(binding.device_addr), frame_tick,
        buffer.far_sync, is_written);
    if (use.sync_rest_size != 0) {
        // The window and the rest are two syncs: no memo for this slot, and the one it holds is stale (BC-S1-D1).
        SynchronizeBuffer(buffer, binding.device_addr, use.sync_now);
        storage_sync_memo.Forget(storage_slot);
        SynchronizeBuffer(buffer, binding.device_addr + use.sync_now, use.sync_rest_size);
        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Full)) { // the full storage windows line (3.38)
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.native_ssbo_far_syncs, 1);
        }
    } else {
        auto& memo_counters = VideoCommon::BackStats::shared.geometry_bind_memo;
        SynchronizeMemoized(storage_sync_memo, memo_counters.storage_sync_hits, memo_counters.storage_sync_misses, storage_slot,
                            buffer, binding.buffer_id, binding.device_addr, use.sync_now);
        if (use.sync_now != binding.size && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Full)) {
            // The part past the window exists and was not synchronized on this use: the relaxation of inventory 7.9.19 acting.
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.native_ssbo_skipped_syncs, 1);
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.native_ssbo_skipped_bytes,
                                        binding.size - use.sync_now);
        }
    }
    if (use.sync_for_mark != 0 && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Full)) {
        // docs/gpu-produced-data-plan.md 15.25 item 2: the walk this rule adds.
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.native_ssbo_mark_syncs, 1);
        VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.native_ssbo_mark_sync_bytes, use.sync_for_mark);
    }
    buffer.MarkUsage(buffer.Offset(binding.device_addr), use.used);
    if (is_written) {
        // A native binding marks its window, not all it binds (inventory 7.9.19); zero is the whole size. The bits and
        // the provenance of the GPU-written command lists get the mark too (docs/gpu-produced-data-plan.md 15.25 item 1).
        MarkWrittenBuffer(binding.buffer_id, binding.device_addr, use.mark, needs_sync);
        // 15.25 item 3: what it binds past the mark, only to observe the accepted limit.
        NoteGpuReach(binding.device_addr, binding.size);
    }
    return use;
}

template <class P>
bool BufferCache<P>::SynchronizeBuffer(Buffer& buffer, DAddr device_addr, u32 size) {
#ifdef __ANDROID__
    const bool use_optimized_vertex_buffers = Settings::values.use_optimized_vertex_buffers.GetValue();
#else
    constexpr bool use_optimized_vertex_buffers = true;
#endif

    if (use_optimized_vertex_buffers) {
        upload_copies.clear();
        u64 total_size_bytes = 0;
        u64 largest_copy = 0;
        const DAddr buffer_start = buffer.cpu_addr_cached;
        const auto add_upload = [&](DAddr start, DAddr end) {
            if (start == end) return;
            const u64 range_size = end - start;
            upload_copies.push_back(BufferCopy{
                .src_offset = total_size_bytes,
                .dst_offset = start - buffer_start,
                .size = range_size,
            });
            total_size_bytes += range_size;
            largest_copy = (std::max)(largest_copy, range_size);
        };
        memory_tracker.ForEachUploadRange(device_addr, size, [&](u64 device_addr_out, u64 range_size) {
            DAddr upload_start = device_addr_out;
            gpu_modified_ranges.ForEachInRange(device_addr_out, range_size, [&](DAddr gpu_start, DAddr gpu_end) {
                add_upload(upload_start, gpu_start);
                upload_start = gpu_end;
            });
            add_upload(upload_start, device_addr_out + range_size);
        });
        if (total_size_bytes == 0) {
            return true;
        }
        const std::span<BufferCopy> copies_span(upload_copies.data(), upload_copies.size());
        UploadMemory(buffer, total_size_bytes, largest_copy, copies_span);
        any_buffer_uploaded = true;
        return false;
    } else {
        boost::container::small_vector<BufferCopy, 4> copies;
        u64 total_size_bytes = 0;
        u64 largest_copy = 0;
        DAddr buffer_start = buffer.CpuAddr();
        memory_tracker.ForEachUploadRange(device_addr, size, [&](u64 device_addr_out, u64 range_size) {
            copies.push_back(BufferCopy{
                .src_offset = total_size_bytes,
                .dst_offset = device_addr_out - buffer_start,
                .size = range_size,
            });
            total_size_bytes += range_size;
            largest_copy = (std::max)(largest_copy, range_size);
        });
        if (total_size_bytes == 0) {
            return true;
        }
        const std::span<BufferCopy> copies_span(copies.data(), copies.size());
        UploadMemory(buffer, total_size_bytes, largest_copy, copies_span);
        return false;
    }
}

template <class P>
void BufferCache<P>::UploadMemory(Buffer& buffer, u64 total_size_bytes, u64 largest_copy,
                                  std::span<BufferCopy> copies) {
    for (const BufferCopy& copy : copies) {
        NoteListPageBufferMutation(buffer.CpuAddr() + copy.dst_offset, copy.size,
                                   VideoCommon::ListPageCopies::MutationKind::Upload); // LW-2 (32.42)
    }
    if constexpr (USE_MEMORY_MAPS_FOR_UPLOADS) {
        MappedUploadMemory(buffer, total_size_bytes, copies);
    } else {
        ImmediateUploadMemory(buffer, largest_copy, copies);
    }
}

template <class P>
void BufferCache<P>::ImmediateUploadMemory([[maybe_unused]] Buffer& buffer,
                                           [[maybe_unused]] u64 largest_copy,
                                           [[maybe_unused]] std::span<const BufferCopy> copies) {
    if constexpr (!USE_MEMORY_MAPS_FOR_UPLOADS) {
        std::span<u8> immediate_buffer;
        for (const BufferCopy& copy : copies) {
            std::span<const u8> upload_span;
            const DAddr device_addr = buffer.CpuAddr() + copy.dst_offset;
            if (IsRangeGranular(device_addr, copy.size)) {
                auto* const ptr = device_memory.GetPointer<u8>(device_addr);
                if (ptr != nullptr) {
                    upload_span = std::span(ptr, copy.size);
                }
            } else {
                if (immediate_buffer.empty()) {
                    immediate_buffer = ImmediateBuffer(largest_copy);
                }
                device_memory.ReadBlockUnsafe(device_addr, immediate_buffer.data(), copy.size);
                upload_span = immediate_buffer.subspan(0, copy.size);
            }
            buffer.ImmediateUpload(copy.dst_offset, upload_span);
        }
    }
}

/// The cache and runtime side of the upload sequences (MappedUploadMemory, InlineMemoryImplementation). Every member does exactly
/// what the same lines did before the extraction; the sequences (video_core/buffer_cache/upload_reorder_flow.h) keep the order of
/// the calls, and the harness runs them against a scripted environment.
template <class P>
struct BufferCache<P>::UploadEnv {
    static constexpr bool kUploadsUseMemoryMaps = USE_MEMORY_MAPS_FOR_UPLOADS;
    using Copy = BufferCopy;

    BufferCache& cache;

    auto UploadStaging(u64 total_size_bytes) {
        return cache.runtime.UploadStagingBuffer(total_size_bytes);
    }

    void ReadGuest(Buffer& buffer, const BufferCopy& copy, u8* dst) {
        const DAddr device_addr = buffer.CpuAddr() + copy.dst_offset;
        cache.device_memory.ReadBlockUnsafe(device_addr, dst, copy.size);
    }

    template <class Copies>
    bool CanReorder(Buffer& buffer, const Copies& copies) {
        return cache.runtime.CanReorderUpload(buffer, copies);
    }

    void NotePermission(bool can_reorder, u64 bytes) {
        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Upload, VideoCommon::BackStatsSelection::Level::Full)) { // the full upload reordering line (3.38)
            VideoCommon::BackStats::NoteReorderPermission(can_reorder, bytes);
        }
    }

    template <class Staging, class Copies>
    void RecordCopy(Buffer& buffer, const Staging& upload_staging, const Copies& copies, bool barrier, bool can_reorder) {
        cache.runtime.CopyBuffer(buffer, upload_staging.buffer, copies, barrier, can_reorder);
    }

    // T4.3 M1: the destination of an upload copy is a use of the buffer in the open submission. Buffer::MarkUsage exists in every
    // backend (a no-op in OpenGL), so this ordinary member keeps the explicit instantiation of BufferCache compiling.
    void MarkWritten(Buffer& buffer, u64 offset, u64 size) {
        buffer.MarkUsage(offset, size);
    }

    // EDEN_LIST_DIAG (part blkcmp): FIRST, before ClearDownload, FindBuffer and SynchronizeBuffer, which can
    // overwrite the bytes to read (docs/list-diag-design.md, 3.8.1). Off: the flag, a branch.
    void BlkcmpFirst(DAddr dest_address, size_t copy_size, std::span<const u8> inlined_buffer) {
        if (VideoCommon::ListDiag::BlkcmpPending(dest_address, copy_size) != nullptr) {
            cache.BlkcmpCapture(dest_address, copy_size, inlined_buffer);
        }
    }

    void ClearDownload(DAddr dest_address, size_t copy_size) {
        cache.ClearDownload(dest_address, copy_size, VideoCommon::LotCensus::ClearSite::InlineMemory);
    }

    void SubtractGpuModified(DAddr dest_address, size_t copy_size) {
        cache.gpu_modified_ranges.Subtract(dest_address, copy_size);
        cache.InvalidateWrittenMarkMemo();
    }

    Buffer& FindBuffer(DAddr dest_address, u32 copy_size) {
        const BufferId buffer_id = cache.FindBuffer(dest_address, copy_size, false);
        return cache.slot_buffers[buffer_id];
    }

    void Synchronize(Buffer& buffer, DAddr dest_address, u32 copy_size) {
        cache.SynchronizeBuffer(buffer, dest_address, copy_size);
    }

    // A member template on purpose: the explicit instantiation of BufferCache (vk_buffer_cache_base.cpp) compiles every
    // ordinary member of this class, and Vulkan's Buffer has no ImmediateUpload. Only the branch without memory maps for
    // uploads calls it (OpenGL), as the discarded `if constexpr` did before the extraction.
    template <class B>
    void ImmediateUpload(B& buffer, u64 offset, std::span<const u8> bytes) {
        buffer.ImmediateUpload(offset, bytes);
    }
};

template <class P>
void BufferCache<P>::MappedUploadMemory([[maybe_unused]] Buffer& buffer,
                                        [[maybe_unused]] u64 total_size_bytes,
                                        [[maybe_unused]] std::span<BufferCopy> copies) {
    if constexpr (USE_MEMORY_MAPS) {
        UploadEnv env{*this};
        VideoCommon::UploadFlow::RunMappedUpload(env, buffer, total_size_bytes, copies);
    }
}

template <class P>
bool BufferCache<P>::InlineMemory(DAddr dest_address, size_t copy_size,
                                  std::span<const u8> inlined_buffer) {
    const bool is_dirty = IsRegionRegistered(dest_address, copy_size);
    if (!is_dirty) {
        return false;
    }
    DAddr aligned_start = Common::AlignDown(dest_address, DEVICE_PAGESIZE);
    DAddr aligned_end = Common::AlignUp(dest_address + copy_size, DEVICE_PAGESIZE);
    if (!IsRegionGpuModified(aligned_start, aligned_end - aligned_start)) {
        return false;
    }

    InlineMemoryImplementation(dest_address, copy_size, inlined_buffer);
    NoteGuestWrite(dest_address, copy_size);

    return true;
}

template <class P>
void BufferCache<P>::InlineMemoryBatch(std::span<const DAddr> dest_addresses, std::span<const u8> inlined_buffer,
                                       bool defer_active, std::vector<u8>& uploaded_flags) {
    const size_t count = dest_addresses.size();
    const size_t copy_size = inlined_buffer.size();
    uploaded_flags.assign(count, 0);
    if (count == 0 || copy_size == 0) {
        return;
    }
    if constexpr (!USE_MEMORY_MAPS) {
        for (size_t i = 0; i < count; ++i) {
            const bool uploaded = InlineMemory(dest_addresses[i], copy_size, inlined_buffer);
            uploaded_flags[i] = static_cast<u8>(uploaded ? 1 : 0);
            if (!uploaded) {
                if (!defer_active) {
                    WriteMemory(dest_addresses[i], copy_size, true);
                } else {
                    NoteUniformWrite(dest_addresses[i], copy_size);
                }
            }
        }
        return;
    } else {
        std::vector<DAddr> gpu_targets;
        gpu_targets.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            const DAddr dest_address = dest_addresses[i];
            const bool is_dirty = IsRegionRegistered(dest_address, copy_size);
            if (!is_dirty) {
                if (!defer_active) {
                    WriteMemory(dest_address, copy_size, true);
                } else {
                    NoteUniformWrite(dest_address, copy_size);
                }
                continue;
            }
            const DAddr aligned_start = Common::AlignDown(dest_address, DEVICE_PAGESIZE);
            const DAddr aligned_end = Common::AlignUp(dest_address + copy_size, DEVICE_PAGESIZE);
            if (!IsRegionGpuModified(aligned_start, aligned_end - aligned_start)) {
                if (!defer_active) {
                    WriteMemory(dest_address, copy_size, true);
                } else {
                    NoteUniformWrite(dest_address, copy_size);
                }
                continue;
            }
            uploaded_flags[i] = 1;
            NoteListPageBufferMutation(dest_address, copy_size, VideoCommon::ListPageCopies::MutationKind::Inline);
            if (read_back_async && !read_downloads.Empty()) [[unlikely]] {
                const u64 replaced = read_downloads.Replaced(dest_address, copy_size);
                if (replaced != 0 && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                                    VideoCommon::BackStatsSelection::Level::Medium)) {
                    VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_replaced_bytes, replaced);
                }
            }
            if (VideoCommon::ListDiag::BlkcmpPending(dest_address, copy_size) != nullptr) [[unlikely]] {
                BlkcmpCapture(dest_address, copy_size, inlined_buffer);
            }
            ClearDownload(dest_address, copy_size, VideoCommon::LotCensus::ClearSite::InlineMemory);
            gpu_modified_ranges.Subtract(dest_address, copy_size);
            const BufferId buffer_id = FindBuffer(dest_address, static_cast<u32>(copy_size), false);
            SynchronizeBuffer(slot_buffers[buffer_id], dest_address, static_cast<u32>(copy_size));
            gpu_targets.push_back(dest_address);
        }
        if (gpu_targets.empty()) {
            return;
        }
        InvalidateWrittenMarkMemo();

        // Re-resolve BufferIds after all FindBuffer calls have settled so buffer merges never leave stale IDs.
        struct BatchCopy {
            BufferId buffer_id;
            u64 dst_offset;
        };
        std::vector<BatchCopy> resolved;
        resolved.reserve(gpu_targets.size());
        for (const DAddr dest_address : gpu_targets) {
            const BufferId buffer_id = FindBuffer(dest_address, static_cast<u32>(copy_size), false);
            const Buffer& buffer = slot_buffers[buffer_id];
            resolved.push_back({buffer_id, buffer.Offset(dest_address)});
        }
        std::sort(resolved.begin(), resolved.end(), [](const BatchCopy& a, const BatchCopy& b) {
            return a.buffer_id.index != b.buffer_id.index ? a.buffer_id.index < b.buffer_id.index
                                                          : a.dst_offset < b.dst_offset;
        });

        auto upload_staging = runtime.UploadStagingBuffer(copy_size);
        std::memcpy(upload_staging.mapped_span.data(), inlined_buffer.data(), copy_size);
        runtime.PreCopyBarrier();
        std::vector<BufferCopy> group_copies;
        for (size_t first = 0; first < resolved.size();) {
            const BufferId bid = resolved[first].buffer_id;
            Buffer& buffer = slot_buffers[bid];
            group_copies.clear();
            u64 last_end = 0;
            bool has_last = false;
            size_t end = first;
            while (end < resolved.size() && resolved[end].buffer_id == bid) {
                const u64 dst_off = resolved[end].dst_offset;
                if (has_last && dst_off == last_end - copy_size) {
                    ++end; // exact duplicate target: skip
                    continue;
                }
                if (has_last && dst_off < last_end) {
                    // Rare overlapping destination: flush current batch first so VkBufferCopy regions stay disjoint.
                    runtime.CopyBuffer(buffer, upload_staging.buffer, group_copies, false, false);
                    group_copies.clear();
                }
                group_copies.push_back(BufferCopy{
                    .src_offset = upload_staging.offset,
                    .dst_offset = dst_off,
                    .size = copy_size,
                });
                buffer.MarkUsage(dst_off, copy_size);
                last_end = dst_off + copy_size;
                has_last = true;
                ++end;
            }
            if (!group_copies.empty()) {
                runtime.CopyBuffer(buffer, upload_staging.buffer, group_copies, false, false);
            }
            first = end;
        }
        runtime.PostCopyBarrier();
        for (const DAddr dest_address : gpu_targets) {
            NoteGuestWrite(dest_address, copy_size);
        }
    }
}

template <class P>
void BufferCache<P>::InlineMemoryImplementation(DAddr dest_address, size_t copy_size,
                                                std::span<const u8> inlined_buffer) {
    NoteListPageBufferMutation(dest_address, copy_size, VideoCommon::ListPageCopies::MutationKind::Inline); // LW-2
    if (read_back_async && !read_downloads.Empty()) [[unlikely]] {
        // docs/draw-path-plan.md 32.186 (trap-async): a held CPU write applied (or inline data) over a read download in
        // flight: guest memory holds the newer bytes, the download does not land them.
        const u64 replaced = read_downloads.Replaced(dest_address, copy_size);
        if (replaced != 0 && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage,
                                                            VideoCommon::BackStatsSelection::Level::Medium)) {
            VideoCommon::BackStats::Add(VideoCommon::BackStats::shared.read_back_replaced_bytes, replaced);
        }
    }
    UploadEnv env{*this};
    VideoCommon::UploadFlow::RunInlineMemory(env, dest_address, copy_size, inlined_buffer);
}

/// The cache and runtime side of the blkcmp flow. Every member does exactly what the same lines did inside BlkcmpCapture before the flow was
/// extracted; the flow (video_core/list_diag/blkcmp_flow.h) keeps the order and the decisions, and the harness runs it against a scripted one.
template <class P>
struct BufferCache<P>::BlkcmpEnv {
    static constexpr bool kUsesMemoryMaps = USE_MEMORY_MAPS;

    BufferCache& cache;
    Buffer* buffer = nullptr;

    /// The buffer by a pure query: the start of FindBuffer, never FindBuffer itself, which can synchronize writes
    /// (SynchronizeBufferWrites) and create a buffer. One buffer must hold the whole range.
    bool FindSingleBuffer(DAddr dest_address, u64 copy_size) {
        buffer = cache.FindExistingBufferForRead(dest_address, static_cast<u32>(copy_size));
        return buffer != nullptr;
    }

    /// Own staging buffer, sized by the sum of the parts with their alignment; not DownloadBufferMemory, which writes the guest and
    /// moves the tracking.
    auto DownloadStaging(u64 total) {
        return cache.runtime.DownloadStagingBuffer(total);
    }

    template <class Staging, class Request>
    void CopyParts(Staging& download_staging, const Request& request, const std::array<u64, VideoCommon::ListDiag::kBlkcmpParts>& offsets) {
        boost::container::small_vector<BufferCopy, VideoCommon::ListDiag::kBlkcmpParts> copies;
        for (unsigned i = 0; i < request.count; ++i) {
            copies.push_back(BufferCopy{
                .src_offset = buffer->Offset(request.parts[i].addr),
                .dst_offset = download_staging.offset + offsets[i],
                .size = request.parts[i].size,
            });
        }
        const std::span<BufferCopy> copies_span(copies.data(), copies.data() + copies.size());
        cache.runtime.CopyBuffer(download_staging.buffer, *buffer, copies_span, true);
    }

    u64 Finish() {
        const auto start = std::chrono::steady_clock::now();
        cache.runtime.Finish();
        return static_cast<u64>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count());
    }

    template <class Staging>
    VideoCommon::ListDiag::StagingState Coherence(const Staging& download_staging) {
        return cache.runtime.StagingCoherence(download_staging);
    }

    template <class Staging>
    void Invalidate(const Staging& download_staging) {
        cache.runtime.InvalidateStaging(download_staging);
    }

    template <class Staging>
    const u8* Mapped(const Staging& download_staging) {
        return download_staging.mapped_span.data();
    }
};

template <class P>
void BufferCache<P>::BlkcmpCapture(DAddr dest_address, size_t copy_size, std::span<const u8> inlined_buffer) {
    BlkcmpEnv env{*this};
    VideoCommon::ListDiag::BlkcmpDiag diag;
    VideoCommon::ListDiag::RunBlkcmp(diag, env, dest_address, copy_size, inlined_buffer);
}

template <class P>
void BufferCache<P>::DownloadBufferMemory(Buffer& buffer) {
    DownloadBufferMemory(buffer, buffer.CpuAddr(), buffer.SizeBytes());
}

template <class P>
u64 BufferCache<P>::DownloadBufferMemory(Buffer& buffer, DAddr device_addr, u64 size) {
    boost::container::small_vector<BufferCopy, 1> copies;
    u64 total_size_bytes = 0;
    u64 largest_copy = 0;
    u64 copied_bytes = 0; // for the caller's statistics (docs/gpu-produced-data-plan.md 15.51 (a))
    memory_tracker.ForEachDownloadRangeAndClear(
        device_addr, size, [&](u64 device_addr_out, u64 range_size) {
            const DAddr buffer_addr = buffer.CpuAddr();
            const auto add_download = [&](DAddr start, DAddr end) {
                const u64 new_offset = start - buffer_addr;
                const u64 new_size = end - start;
                copies.push_back(BufferCopy{
                    .src_offset = new_offset,
                    .dst_offset = total_size_bytes,
                    .size = new_size,
                });
                // Align up to avoid cache conflicts
                constexpr u64 align = 64ULL;
                constexpr u64 mask = ~(align - 1ULL);
                total_size_bytes += (new_size + align - 1) & mask;
                largest_copy = (std::max)(largest_copy, new_size);
                copied_bytes += new_size;
            };

            gpu_modified_ranges.ForEachInRange(device_addr_out, range_size, add_download);
            ClearDownload(device_addr_out, range_size, VideoCommon::LotCensus::ClearSite::DownloadBufferMemory);
            gpu_modified_ranges.Subtract(device_addr_out, range_size);
            InvalidateWrittenMarkMemo();
        });
    if (total_size_bytes == 0) {
        return 0;
    }

    if constexpr (USE_MEMORY_MAPS) {
        auto download_staging = runtime.DownloadStagingBuffer(total_size_bytes);
        const std::span<BufferCopy> copies_span(copies.data(), copies.data() + copies.size());
        for (BufferCopy& copy : copies) {
            // Modify copies to have the staging offset in mind
            copy.dst_offset += download_staging.offset;
            buffer.MarkUsage(copy.src_offset, copy.size);
        }
        runtime.CopyBuffer(download_staging.buffer, buffer, copies_span, true);
        const u8* const mapped_memory = VideoCommon::ReadDownload(runtime, download_staging, [&] {
            // docs/draw-path-plan.md 32.186: inside a guest read's operation (statistics only), the host GPU wait.
            if (u64* const host_ticks = VideoCommon::BackStats::read_host_ticks; host_ticks != nullptr) [[unlikely]] {
                const u64 start = VideoCommon::BackStats::Stamp();
                runtime.Finish();
                *host_ticks += VideoCommon::BackStats::Stamp() - start;
            } else {
                runtime.Finish();
            }
        }).data();
        for (const BufferCopy& copy : copies) {
            const DAddr copy_device_addr = buffer.CpuAddr() + copy.src_offset;
            // Undo the modified offset
            const u64 dst_offset = copy.dst_offset - download_staging.offset;
            const u8* copy_mapped_memory = mapped_memory + dst_offset;
            device_memory.WriteBlockUnsafe(copy_device_addr, copy_mapped_memory, copy.size);
            NoteGuestWrite(copy_device_addr, copy.size);
        }
    } else {
        const std::span<u8> immediate_buffer = ImmediateBuffer(largest_copy);
        for (const BufferCopy& copy : copies) {
            buffer.ImmediateDownload(copy.src_offset, immediate_buffer.subspan(0, copy.size));
            const DAddr copy_device_addr = buffer.CpuAddr() + copy.src_offset;
            device_memory.WriteBlockUnsafe(copy_device_addr, immediate_buffer.data(), copy.size);
            NoteGuestWrite(copy_device_addr, copy.size);
        }
    }
    return copied_bytes;
}

template <class P>
void BufferCache<P>::DeleteBuffer(BufferId buffer_id, bool do_not_mark) {
    ++binding_epoch; // BC-G1: a slot loses its range
    {
        // LW-2 (32.42): the copies over the buffer retire; the pages are stale until a producer writes them again.
        const Buffer& deleted = slot_buffers[buffer_id];
        NoteUniformWrite(deleted.CpuAddr(), deleted.SizeBytes());
        NoteListPageBufferMutation(deleted.CpuAddr(), deleted.SizeBytes(),
                                   VideoCommon::ListPageCopies::MutationKind::Delete);
    }
    if (buffer_id == inline_buffer_id) {
        // The garbage collector can delete the inline index buffer; recreate it on next use.
        inline_buffer_id = NULL_BUFFER_ID;
    }
    if constexpr (requires { runtime.OnBufferDeleted(slot_buffers[buffer_id]); }) {
        runtime.OnBufferDeleted(slot_buffers[buffer_id]);
    }
    bool dirty_index{false};
    boost::container::small_vector<u64, NUM_VERTEX_BUFFERS> dirty_vertex_buffers;
    const auto scalar_replace = [buffer_id](Binding& binding) {
        if (binding.buffer_id == buffer_id) {
            binding.buffer_id = BufferId{};
        }
    };
    const auto replace = [scalar_replace](std::span<Binding> bindings) {
        std::ranges::for_each(bindings, scalar_replace);
    };

    if (channel_state->index_buffer.buffer_id == buffer_id) {
        channel_state->index_buffer.buffer_id = BufferId{};
        dirty_index = true;
    }

    for (u32 index = 0; index < channel_state->vertex_buffers.size(); index++) {
        auto& binding = channel_state->vertex_buffers[index];
        if (binding.buffer_id == buffer_id) {
            binding.buffer_id = BufferId{};
            UpdateVertexBufferSlot(index, binding);
            dirty_vertex_buffers.push_back(index);
        }
    }
    std::ranges::for_each(channel_state->uniform_buffers, replace);
    std::ranges::for_each(channel_state->storage_buffers, replace);
    replace(channel_state->transform_feedback_buffers);
    replace(channel_state->compute_uniform_buffers);
    replace(channel_state->compute_storage_buffers);
    // Multi-range segments hold buffer ids outside the bindings; a join later in the same update
    // can delete a buffer an earlier segment resolved to.
    for (auto* pool : {&graphics_segments, &compute_segments}) {
        for (MultiRangeSegment& segment : *pool) {
            if (segment.buffer_id == buffer_id) {
                segment.buffer_id = BufferId{};
            }
        }
    }

    // Mark the whole buffer as CPU written to stop tracking CPU writes
    if (!do_not_mark) {
        Buffer& buffer = slot_buffers[buffer_id];
        // Cancel any in-flight early/read downloads before pages leave RasterizerCachedMemory.
        ClearDownload(buffer.CpuAddr(), buffer.SizeBytes());
        read_trapped_ranges.Forget(buffer.CpuAddr(), buffer.SizeBytes());
        memory_tracker.MarkRegionAsCpuModified(buffer.CpuAddr(), buffer.SizeBytes());
    }

    Unregister(buffer_id);
    bool command_retained = false;
    if constexpr (requires { runtime.RetainCommandBuffer(slot_buffers[buffer_id]); }) {
        command_retained = runtime.RetainCommandBuffer(slot_buffers[buffer_id]);
    }

#ifdef YUZU_LEGACY
    if (!do_not_mark || !immediately_free)
#endif
        if (!command_retained) delayed_destruction_ring.Push(std::move(slot_buffers[buffer_id]));

    slot_buffers.erase(buffer_id);

    if constexpr (HAS_PERSISTENT_UNIFORM_BUFFER_BINDINGS) {
        channel_state->dirty_uniform_buffers.fill(~u32{0});
        channel_state->uniform_buffer_binding_sizes.fill({});
    }

    auto& flags = maxwell3d->dirty.flags;
    if (dirty_index) {
        DrawSplit::WriteFlag(flags, Dirty::IndexBuffer, true, DrawSides::Site::DirtyBufferDeleted);
    }

    if (dirty_vertex_buffers.size() > 0) {
        DrawSplit::WriteFlag(flags, Dirty::VertexBuffers, true, DrawSides::Site::DirtyBufferDeleted);
        for (auto index : dirty_vertex_buffers) {
            DrawSplit::WriteFlag(flags, Dirty::VertexBuffer0 + index, true, DrawSides::Site::DirtyBufferDeleted);
        }
    }
    channel_state->has_deleted_buffers = true;
}

// Inventory 7.9.26. The write extent comes from the translation; what it amounts to depends on the dispatch, so it is
// resolved here on every binding, with the QMD in course, and nothing is kept. An indirect dispatch reads its group
// counts on the GPU: the cache does not know them, and an extent with a group stride is then unknown.
template <class P>
Binding BufferCache<P>::ComputeStorageBufferBinding(GPUVAddr ssbo_addr, u32 cbuf_index, bool is_written,
                                                    const Shader::StorageWriteExtent& write_extent,
                                                    size_t memo_index, u32 indirect_offset,
                                                    bool is_bindless_cbuf) const {
    using State = VideoCommon::NativeWriteReach::State;
    const bool native_pointer = kepler_compute->IsNativeMode();
    VideoCommon::NativeWriteReach write_reach;
    if (native_pointer && is_written) {
        write_reach.state = State::Unproven;
        if (write_extent.bounded) {
            const auto& launch_desc = kepler_compute->launch_description;
            const std::array<u32, 3> block{launch_desc.block_dim_x, launch_desc.block_dim_y, launch_desc.block_dim_z};
            std::optional<std::array<u32, 3>> grid;
            // SL-5: a grid a list slot holds (docs/critical-path-study.md 8.6) is the host GPU's, as an indirect one.
            if (!kepler_compute->GetIndirectComputeAddress() && !kepler_compute->GetIndirectListSlot()) {
                grid = std::array<u32, 3>{launch_desc.grid_dim_x, launch_desc.grid_dim_y, launch_desc.grid_dim_z};
            }
            const std::optional<u64> bytes = Shader::ResolveStorageWriteExtent(write_extent, block, grid);
            write_reach.state = bytes ? State::Resolved : State::Unresolved;
            write_reach.bytes = bytes.value_or(0);
        }
    }
    // Inventory 7.9.37 (P2): the compute row of the native storage memo is NUM_STAGES.
    const size_t memo_stage = memo_index == NO_STORAGE_MEMO ? NO_STORAGE_MEMO : NUM_STAGES;
    return StorageBufferBinding(ssbo_addr, cbuf_index, is_written, native_pointer, write_reach, memo_stage,
                                memo_index, indirect_offset, is_bindless_cbuf);
}

template <class P>
Binding BufferCache<P>::StorageBufferBinding(GPUVAddr ssbo_addr, u32 cbuf_index, bool is_written, bool native_pointer,
                                             const VideoCommon::NativeWriteReach& write_reach, size_t memo_stage,
                                             size_t memo_index, u32 indirect_offset, bool is_bindless_cbuf) const {
    // The pointer in the cbuf is read on every binding: it is the input that changes without notice.
    // Inventory 7.9.59: the slot word itself can be unmapped (the slots of M17 phase 2 are declared by the program, not
    // by this draw). TryRead is the same single page lookup as Read, without its assert; no value binds null with its
    // own reason (VideoCommon::ResolveSlotWord), never as a zero word.
    const VideoCommon::SlotWord slot = VideoCommon::ResolveSlotWord(gpu_memory->TryRead<u64>(ssbo_addr));
    return StorageBufferBindingFromSlot(slot, ssbo_addr, cbuf_index, is_written, native_pointer,
                                        write_reach, memo_stage, memo_index, indirect_offset, is_bindless_cbuf);
}

template <class P>
Binding BufferCache<P>::StorageBufferBindingFromSlot(VideoCommon::SlotWord slot, GPUVAddr ssbo_addr, u32 cbuf_index,
                                                     bool is_written, bool native_pointer,
                                                     const VideoCommon::NativeWriteReach& write_reach,
                                                     size_t memo_stage, size_t memo_index,
                                                     u32 indirect_offset, bool is_bindless_cbuf) const {
    if (slot.null_reason) {
        VideoCommon::NativeStorageEffects effects{
            .gpu_addr = ssbo_addr,
            .is_written = is_written,
            .reach_state = write_reach.state,
            .is_null = true,
            .null_reason = *slot.null_reason,
        };
        ApplyNativeStorageEffects(effects, cbuf_index);
        return NULL_BINDING;
    }
    if (is_bindless_cbuf) {
        // Ampere cx[URn] bindless constant-buffer descriptor: bits [44:0] = (gpu_va >> 4),
        // bits [63:45] = (size_bytes >> 4). Always read-only; clamp binding size and sync window
        // to the descriptor's declared byte size plus alignment prefix.
        const GPUVAddr bindless_addr = (slot.value & ((u64{1} << 45) - 1)) << 4;
        const u64 bindless_size = (slot.value >> 45) << 4;
        if (bindless_addr == 0 || bindless_size == 0) {
            return NULL_BINDING;
        }
        Binding binding = NativeStorageBindingAt(memo_stage, memo_index, bindless_addr, cbuf_index,
                                                 false, {});
        if (binding.buffer_id != NULL_BUFFER_ID) {
            const u32 alignment = runtime.GetStorageBufferAlignment();
            const u64 prefix = bindless_addr - Common::AlignDown(bindless_addr, alignment);
            const u64 capped = prefix + bindless_size;
            if (capped < binding.size) {
                binding.size = static_cast<u32>(capped);
            }
            if (capped < binding.sync_size) {
                binding.sync_size = static_cast<u32>(capped);
            }
        }
        return binding;
    }
    const GPUVAddr gpu_addr = slot.value;

    if (indirect_offset != VideoCommon::NO_TABLE_ENTRY) {
        // Inventory 7.9.42 (M17 phase 1; ported from zortos293/lichii 87d84d5, BindGraphicsStorageBuffer and
        // BindComputeStorageBuffer): the cbuf word is the holder of a table of pointers; the entry is read from guest
        // memory on every binding, like the holder, and bound as a native pointer (an entry has no NVN size word).
        // Ours: a null holder, an entry that is not mapped and a null entry are counted by reason (the reference binds
        // null silently), and the entry is read only when mapped (VideoCommon::ResolveTableEntry).
        const VideoCommon::TableEntry entry = VideoCommon::ResolveTableEntry(
            gpu_addr, indirect_offset, [this](GPUVAddr addr) { return gpu_memory->GpuToCpuAddress(addr); },
            [this](GPUVAddr addr) { return gpu_memory->Read<u64>(addr); });
        if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) {
            namespace BackStats = VideoCommon::BackStats;
            BackStats::Add(BackStats::shared.native_table_entry_bindings, 1);
            // Declared limitation of 7.9.42: the shader reads the entry from the holder's buffer on the host, the
            // binding from guest memory. They can differ while bytes the GPU wrote there are not downloaded yet.
            if (entry.entry_device_addr && gpu_modified_ranges.Intersects(*entry.entry_device_addr, sizeof(u64))) {
                BackStats::Add(BackStats::shared.native_table_entry_gpu_written, 1);
            }
        }
        if (entry.null_reason) {
            VideoCommon::NativeStorageEffects effects{
                .gpu_addr = entry.null_reason == VideoCommon::NativeStorageNull::TableHolderNull ? ssbo_addr
                                                                                                 : entry.entry_addr,
                .is_written = is_written,
                .reach_state = write_reach.state,
                .is_null = true,
                .null_reason = *entry.null_reason,
            };
            ApplyNativeStorageEffects(effects, cbuf_index);
            return NULL_BINDING;
        }
        return NativeStorageBindingAt(memo_stage, memo_index, entry.pointer, cbuf_index, is_written, write_reach);
    }

    if (gpu_addr == 0) {
        return NULL_BINDING;
    }

    if (native_pointer) {
        return NativeStorageBindingAt(memo_stage, memo_index, gpu_addr, cbuf_index, is_written, write_reach);
    }
    const u64 mapped_size = gpu_memory->GetMemoryLayoutSize(gpu_addr);
    // Inventory 7.9.59: an unmapped size word is read as zero, as before, and counted under the slot's reason; the
    // binding is not null for it (the size falls back below), so the warning says what happened instead.
    const VideoCommon::SlotWord size_word = VideoCommon::ResolveSlotWord(gpu_memory->TryRead<u64>(ssbo_addr + 8));
    if (size_word.null_reason) {
        const auto note = VideoCommon::NoteNativeStorageNull(VideoCommon::native_storage_null, *size_word.null_reason);
        VideoCommon::NoteHealth(VideoCommon::HealthSignOf(*size_word.null_reason));
        if (note.log) {
            LOG_WARNING(HW_GPU,
                        "NVN storage size word not mapped ({}, total {}): cbuf index {} word at {:#x}, read as zero",
                        VideoCommon::Name(*size_word.null_reason), note.total, cbuf_index, ssbo_addr + 8);
        }
    }
    const u64 following_word = size_word.value;
    // R5 (S16.16 M-5): the fallback without a size word is counted inside its own branch only.
    u32 size = static_cast<u32>(
        StorageBufferSize(mapped_size, following_word, false, VideoCommon::NoteNvnStorageFallback));
    // Alignment only applies to the offset of the buffer
    const u32 alignment = runtime.GetStorageBufferAlignment();
    const GPUVAddr aligned_gpu_addr = Common::AlignDown(gpu_addr, alignment);
    const u32 aligned_size = static_cast<u32>(gpu_addr - aligned_gpu_addr) + size;

    const std::optional<DAddr> aligned_device_addr = gpu_memory->GpuToCpuAddress(aligned_gpu_addr);
    if (!aligned_device_addr || size == 0) {
        // R5 (S16.16 M-5): was a debug line; the shader reads zeros and its writes go nowhere, so it is counted by
        // reason and said with a limit.
        const bool unmapped = !aligned_device_addr;
        [[maybe_unused]] const u64 total = VideoCommon::NoteHealth(unmapped ? VideoCommon::HealthSign::NvnNullUnmapped
                                                                            : VideoCommon::HealthSign::NvnNullSizeZero);
        static Common::LogBudget budget;
        if (budget.Next().log) {
            LOG_WARNING(HW_GPU, "NVN storage binding is null ({}, total {}): cbuf index {} gpu_addr={:#x} mapped={:#x}",
                        unmapped ? "unmapped" : "size zero", total, cbuf_index, gpu_addr, mapped_size);
        }
        return NULL_BINDING;
    }
    const std::optional<DAddr> device_addr = gpu_memory->GpuToCpuAddress(gpu_addr);
    ASSERT_MSG(device_addr, "Unaligned storage buffer address not found for cbuf index {}",
               cbuf_index);
    // The end address used for size calculation does not need to be aligned
    const DAddr cpu_end = Common::AlignUp(*device_addr + size, Core::DEVICE_PAGESIZE);

    u32 binding_size = static_cast<u32>(cpu_end - *aligned_device_addr);
    if (is_written) {
        binding_size = aligned_size;
    }
    const Binding binding{
        .device_addr = *aligned_device_addr,
        .gpu_addr = aligned_gpu_addr,
        .size = binding_size,
        .buffer_id = BufferId{},
    };
    return binding;
}

// Inventory 7.9.2: a native pointer binds as much of its device-contiguous allocation as the host can represent. The
// request to DeviceContiguousSize is bounded by the host limit (a longer reach could not be bound anyway, and the walk
// is proportional to it); more mapped than that is reported as a clip, not hidden.
template <class P>
Binding BufferCache<P>::NativeStorageBinding(GPUVAddr gpu_addr, u32 cbuf_index, bool is_written, u64 mapped_size,
                                             const VideoCommon::NativeWriteReach& write_reach) const {
    VideoCommon::NativeStorageEffects effects;
    const Binding binding = ComputeNativeStorageBinding(gpu_addr, is_written, mapped_size, write_reach, effects);
    ApplyNativeStorageEffects(effects, cbuf_index);
    return binding;
}

// Inventory 7.9.37 (P2): the memo of a native storage binding position. The key holds every input of the computation
// that is not fixed for the cache (binding_memo.h says what is left out and why); the generation is read before the
// computation, so a mapping change during it makes the next lookup miss (video_core/map_generation.h). A hit applies
// the recorded effects through the same function as the computation, so the statistics and the clip warning count the
// same with and without the memo. A null result is never kept: it is counted and warned on each occurrence as before.
template <class P>
Binding BufferCache<P>::NativeStorageBindingAt(size_t memo_stage, size_t memo_index, GPUVAddr gpu_addr,
                                               u32 cbuf_index, bool is_written,
                                               const VideoCommon::NativeWriteReach& write_reach) const {
    namespace BackStats = VideoCommon::BackStats;
    const VideoCommon::NativeStorageMemoKey key{
        .channel = channel_state,
        .address_space = gpu_memory->GetID(),
        .generation = gpu_memory->CommandMapGeneration(),
        .pointer = gpu_addr,
        .is_written = is_written,
        .reach_state = write_reach.state,
        .reach_bytes = write_reach.bytes,
    };
    if (memo_stage == NO_STORAGE_MEMO) {
        if (binding_memos_enabled && !BackStats::VerifyBindingMemos()) {
            if (const NativeStorageMemoValue* const ghit = native_storage_global_memo.Find(key)) {
                ApplyNativeStorageEffects(ghit->effects, cbuf_index);
                return ghit->binding;
            }
        }
        VideoCommon::NativeStorageEffects effects;
        const Binding binding = ComputeNativeStorageBinding(gpu_addr, is_written, gpu_memory->GetMemoryLayoutSize(gpu_addr),
                                                            write_reach, effects);
        ApplyNativeStorageEffects(effects, cbuf_index);
        if (!effects.is_null && binding_memos_enabled) {
            native_storage_global_memo.Store(key, NativeStorageMemoValue{binding, effects});
        }
        return binding;
    }
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) { // the medium storage line (3.38)
        BackStats::AddSingleWriter(BackStats::shared.native_storage_memo_calls, 1);
    }
    auto& memo = native_storage_memo[memo_stage][memo_index];
    const NativeStorageMemoValue* hit = binding_memos_enabled ? memo.Find(key) : nullptr;
    bool from_global = false;
    if (!hit && binding_memos_enabled) {
        hit = native_storage_global_memo.Find(key);
        from_global = hit != nullptr;
    }
    if (hit && !BackStats::VerifyBindingMemos()) {
        if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) {
            BackStats::AddSingleWriter(BackStats::shared.native_storage_memo_hits, 1);
        }
        if (from_global) {
            memo.Store(key, *hit);
        }
        ApplyNativeStorageEffects(hit->effects, cbuf_index);
        return hit->binding;
    }
    if (BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) {
        BackStats::AddSingleWriter(hit ? BackStats::shared.native_storage_memo_hits : BackStats::shared.native_storage_memo_misses,
                                   1);
    }
    VideoCommon::NativeStorageEffects effects;
    const Binding binding = ComputeNativeStorageBinding(gpu_addr, is_written, gpu_memory->GetMemoryLayoutSize(gpu_addr),
                                                        write_reach, effects);
    // 7.9-D24 (EDEN_BACK_THREAD_STATS=...,verify): a hit is computed again and compared; the computation wins.
    if (hit && (hit->binding != binding || hit->effects != effects) &&
        VideoCommon::NoteBindingMemoMismatch(VideoCommon::BindingMemoKind::NativeStorage)) {
        LOG_ERROR(HW_GPU,
                  "binding memo mismatch ({}), first one: position {}/{} gpu_addr={:#x} {}: kept device_addr={:#x} "
                  "size={:#x} mark={:#x} sync={:#x} clipped={}, computed device_addr={:#x} size={:#x} mark={:#x} "
                  "sync={:#x} clipped={} null={}",
                  VideoCommon::Name(VideoCommon::BindingMemoKind::NativeStorage), memo_stage, memo_index, gpu_addr,
                  is_written ? "written" : "read", hit->binding.device_addr, hit->binding.size,
                  hit->binding.mark_size, hit->binding.sync_size, hit->effects.clipped, binding.device_addr,
                  binding.size, binding.mark_size, binding.sync_size, effects.clipped, effects.is_null);
    }
    ApplyNativeStorageEffects(effects, cbuf_index);
    if (effects.is_null || !binding_memos_enabled) {
        memo.Clear();
    } else {
        const NativeStorageMemoValue val{binding, effects};
        memo.Store(key, val);
        native_storage_global_memo.Store(key, val);
    }
    return binding;
}

template <class P>
Binding BufferCache<P>::ComputeNativeStorageBinding(GPUVAddr gpu_addr, bool is_written, u64 mapped_size,
                                                    const VideoCommon::NativeWriteReach& write_reach,
                                                    VideoCommon::NativeStorageEffects& effects) const {
    const u64 limit = VideoCommon::EffectiveStorageRangeLimit(runtime.GetMaxStorageBufferRange(), CACHING_PAGESIZE);
    const u64 wanted = StorageBufferSize(mapped_size, 0, true);
    const u64 request = (std::min)(wanted, limit);
    const u64 contiguous = wanted ? gpu_memory->DeviceContiguousSize(gpu_addr, request) : 0;
    effects = VideoCommon::NativeStorageEffects{
        .gpu_addr = gpu_addr,
        .mapped_size = mapped_size,
        .contiguous = contiguous,
        .limit = limit,
        .is_written = is_written,
        .reach_state = write_reach.state,
    };

    // Alignment only applies to the offset of the buffer
    const u32 alignment = runtime.GetStorageBufferAlignment();
    const GPUVAddr aligned_gpu_addr = Common::AlignDown(gpu_addr, alignment);
    const std::optional<DAddr> aligned_device_addr = gpu_memory->GpuToCpuAddress(aligned_gpu_addr);
    // Smell-D2: a null native binding makes the shader read zeros; counted by reason and logged with a limit (both in
    // ApplyNativeStorageEffects).
    const auto null_binding = [&](VideoCommon::NativeStorageNull reason) {
        effects.is_null = true;
        effects.null_reason = reason;
        return NULL_BINDING;
    };
    if (!aligned_device_addr) {
        return null_binding(VideoCommon::NativeStorageNull::Unmapped);
    }
    if (contiguous == 0) {
        return null_binding(VideoCommon::NativeStorageNull::NoContiguousRun);
    }
    std::optional<DAddr> device_addr;
    if (aligned_gpu_addr == gpu_addr) {
        device_addr = aligned_device_addr;
    } else if constexpr (requires { gpu_memory->PageBits(); }) {
        // Alignment is <= page size; when both addresses fall in the same 4 KiB page their physical offset matches.
        if (gpu_memory->PageBits() >= 12 && (aligned_gpu_addr >> 12) == (gpu_addr >> 12)) {
            device_addr = *aligned_device_addr + (gpu_addr - aligned_gpu_addr);
        } else {
            device_addr = gpu_memory->GpuToCpuAddress(gpu_addr);
        }
    } else {
        device_addr = gpu_memory->GpuToCpuAddress(gpu_addr);
    }
    ASSERT_MSG(device_addr, "Unaligned storage buffer address not found for gpu_addr {:#x}", gpu_addr);

    const u64 gpu_prefix = gpu_addr - aligned_gpu_addr;
    const u64 device_prefix = *device_addr >= *aligned_device_addr ? *device_addr - *aligned_device_addr : gpu_prefix;
    const auto range = VideoCommon::FitNativeStorageRange(contiguous, wanted > request && contiguous >= request,
                                                          gpu_prefix, device_prefix, *device_addr,
                                                          Core::DEVICE_PAGESIZE, is_written, limit);
    effects.clipped = range.clipped;
    effects.binding_size = range.binding_size;
    if (range.size == 0) {
        return null_binding(VideoCommon::NativeStorageNull::EmptyRange);
    }
    // Inventory 7.9.19: the binding keeps its reach; the mark and the per-use synchronization cover a window.
    // Inventory 7.9.26: with a resolved write reach the mark is that reach instead (the relaxation of the mark window
    // ends for this binding); what is bound and what is synchronized do not change.
    const u64 prefix = is_written ? gpu_prefix : device_prefix;
    const VideoCommon::NativeStorageMark mark =
        VideoCommon::PlanNativeStorageMark(range.binding_size, prefix, native_storage_caps, write_reach);
    const u64 mark_size = mark.size;
    const u64 sync_size = VideoCommon::NativeStorageWindow(range.binding_size, prefix, native_storage_caps.sync_window_bytes);
    effects.mark_size = mark_size;
    effects.by_extent = mark.by_extent;
    return Binding{
        .device_addr = *aligned_device_addr,
        .gpu_addr = aligned_gpu_addr,
        .size = static_cast<u32>(range.binding_size),
        .buffer_id = BufferId{},
        .mark_size = static_cast<u32>(mark_size),
        .sync_size = static_cast<u32>(sync_size),
    };
}

template <class P>
void BufferCache<P>::ApplyNativeStorageEffects(const VideoCommon::NativeStorageEffects& effects, u32 cbuf_index) const {
    if (effects.clipped) {
        const u64 total = ++VideoCommon::native_storage_range_clipped;
        VideoCommon::NoteHealth(VideoCommon::HealthSign::NativeClipped);
        if (VideoCommon::ShouldLogNativeStorageClip(total)) {
            LOG_WARNING(HW_GPU,
                        "native storage range clipped (total {}): gpu_addr={:#x} mapped={:#x} contiguous={:#x} "
                        "bound={:#x} limit={:#x} {}",
                        total, effects.gpu_addr, effects.mapped_size, effects.contiguous, effects.binding_size,
                        effects.limit, effects.is_written ? "written" : "read");
        }
    }
    if (effects.is_null) {
        const auto note = VideoCommon::NoteNativeStorageNull(VideoCommon::native_storage_null, effects.null_reason);
        VideoCommon::NoteHealth(VideoCommon::HealthSignOf(effects.null_reason));
        if (note.log) {
            LOG_WARNING(HW_GPU,
                        "native storage binding is null ({}, total {}): cbuf index {} gpu_addr={:#x} mapped={:#x} "
                        "contiguous={:#x} {}",
                        VideoCommon::Name(effects.null_reason), note.total, cbuf_index, effects.gpu_addr,
                        effects.mapped_size, effects.contiguous, effects.is_written ? "written" : "read");
        }
        return;
    }
    if (VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Medium)) {
        namespace BackStats = VideoCommon::BackStats;
        BackStats::AddSingleWriter(BackStats::shared.native_ssbo_bindings, 1);
        BackStats::AddSingleWriter(effects.is_written ? BackStats::shared.native_ssbo_written_bindings : BackStats::shared.native_ssbo_read_bindings, 1);
        BackStats::AddSingleWriter(effects.is_written ? BackStats::shared.native_ssbo_written_bytes : BackStats::shared.native_ssbo_read_bytes,
                                   effects.binding_size);
    }
    if (effects.is_written && VideoCommon::BackStats::Probes(VideoCommon::BackStatsSelection::Group::Storage, VideoCommon::BackStatsSelection::Level::Full)) {
        namespace BackStats = VideoCommon::BackStats;
        using State = VideoCommon::NativeWriteReach::State;
        BackStats::Add(BackStats::shared.native_ssbo_marked_bytes, effects.mark_size);
        if (effects.by_extent) {
            BackStats::Add(BackStats::shared.native_ssbo_extent_marks, 1);
            BackStats::Add(BackStats::shared.native_ssbo_extent_marked_bytes, effects.mark_size);
        } else if (effects.reach_state == State::Unproven) {
            BackStats::Add(BackStats::shared.native_ssbo_extent_unproven, 1);
        } else if (effects.reach_state == State::Unresolved) {
            BackStats::Add(BackStats::shared.native_ssbo_extent_unresolved, 1);
        }
    }
}

template <class P>
TextureBufferBinding BufferCache<P>::GetTextureBufferBinding(GPUVAddr gpu_addr, u32 size,
                                                             PixelFormat format) {
    const std::optional<DAddr> device_addr = gpu_memory->GpuToCpuAddress(gpu_addr);
    TextureBufferBinding binding;
    if (!device_addr || size == 0) {
        binding.device_addr = 0;
        binding.size = 0;
        binding.buffer_id = NULL_BUFFER_ID;
        binding.format = PixelFormat::Invalid;
    } else {
        binding.device_addr = *device_addr;
        binding.size = size;
        binding.buffer_id = BufferId{};
        binding.format = format;
    }
    return binding;
}

template <class P>
std::span<const u8> BufferCache<P>::ImmediateBufferWithData(DAddr device_addr, size_t size) {
    u8* const base_pointer = device_memory.GetPointer<u8>(device_addr);
    if (IsRangeGranular(device_addr, size) ||
        base_pointer + size == device_memory.GetPointer<u8>(device_addr + size)) {
        return std::span(base_pointer, size);
    } else {
        const std::span<u8> span = ImmediateBuffer(size);
        device_memory.ReadBlockUnsafe(device_addr, span.data(), size);
        return span;
    }
}

template <class P>
std::span<u8> BufferCache<P>::ImmediateBuffer(size_t wanted_capacity) {
    immediate_buffer_alloc.resize_destructive(wanted_capacity);
    return std::span<u8>(immediate_buffer_alloc.data(), wanted_capacity);
}

template <class P>
bool BufferCache<P>::HasFastUniformBufferBound(size_t stage, u32 binding_index) const noexcept {
    return ((channel_state->fast_bound_uniform_buffers[stage] >> binding_index) & 1u) != 0;
}

template <class P>
std::pair<typename BufferCache<P>::Buffer*, u32> BufferCache<P>::GetDrawIndirectCount() {
    auto& buffer = slot_buffers[channel_state->count_buffer_binding.buffer_id];
    return std::make_pair(&buffer, buffer.Offset(channel_state->count_buffer_binding.device_addr));
}

template <class P>
std::pair<typename BufferCache<P>::Buffer*, u32> BufferCache<P>::GetDrawIndirectBuffer() {
    auto& buffer = slot_buffers[channel_state->indirect_buffer_binding.buffer_id];
    return std::make_pair(&buffer,
                          buffer.Offset(channel_state->indirect_buffer_binding.device_addr));
}

} // namespace VideoCommon
